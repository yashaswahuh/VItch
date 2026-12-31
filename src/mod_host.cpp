#include "mod_host.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "bridge.hpp"
#include "companion_protocol.hpp"
#include "features.hpp"
#include "safety.hpp"
#include "sandbox.hpp"

namespace vitch::mod_host {

namespace {

constexpr int kActionCount = 12;
constexpr const char* kActionNames[kActionCount] = {
    "Heal Player",
    "Clear Wanted & Heat",
    "Repair & Clean Car",
    "Speed Boost (+25 m/s)",
    "Warp to Waypoint",
    "Summon Favorite Car",
    "Toggle God Mode",
    "Toggle NoClip",
    "Toggle Freecam",
    "Toggle Vehicle Fly",
    "Toggle Speedometer",
    "Clean Screenshot",
};

constexpr int kPresetVkCount = 17;
constexpr int kPresetVks[kPresetVkCount] = {
    0, VK_F1, VK_F2, VK_F3, VK_F4, VK_F7, VK_F10, VK_F11, VK_F12,
    VK_NUMPAD0, VK_NUMPAD1, VK_NUMPAD2, VK_NUMPAD3, VK_NUMPAD4,
    VK_INSERT, VK_HOME, VK_END
};

void ExecuteHotkeyAction(VItchState& st, int actionIdx) {
    switch (actionIdx) {
        case 0: features::HealAndRestorePlayer(st); break;
        case 1: features::ClearWanted(st); sandbox::ClearPoliceHeat(st); break;
        case 2: features::RepairAndCleanCurrentVehicle(st); break;
        case 3: features::BoostCurrentVehicle(st, 25.0f); break;
        case 4: features::TeleportToWaypoint(st); break;
        case 5: features::SummonFavoriteVehicle(st); break;
        case 6: st.godMode = !st.godMode; showNotification(st.godMode ? "VItch: God Mode ON" : "VItch: God Mode OFF"); break;
        case 7: features::ToggleNoClip(st, !st.noClip); break;
        case 8: features::ToggleFreecam(st, !st.freecamActive); break;
        case 9: st.vehFlyMode = !st.vehFlyMode; showNotification(st.vehFlyMode ? "VItch: Vehicle Fly ON" : "VItch: Vehicle Fly OFF"); break;
        case 10: st.showSpeedometer = !st.showSpeedometer; bridge::SaveConfig(st); break;
        case 11: features::CaptureCleanScreenshot(st); break;
        default: break;
    }
}

void OnPauseRowPicked(int, void*) {
    // Runs on UI thread — keep instant, queue any script work if needed.
}

}  // namespace

void RefreshHostedModPagesIfDirty(VItchState& st) {
    const uint32_t ver = menuRegistryVersion();
    if (ver == st.lastMenuRegVersion) return;
    st.lastMenuRegVersion = ver;
    st.hostedModPages.clear();

    int ids[64] = {};
    const int n = menuPageList(ids, 64);
    for (int i = 0; i < n && i < 64; ++i) {
        const int pid = ids[i];
        char title[128] = {};
        const int itemCount = menuPageInfo(pid, title, sizeof(title));
        if (itemCount < 0) continue;
        // Skip VItch's own shortcut page so we don't recurse into ourselves.
        if (std::strcmp(title, "VItch") == 0) continue;

        HostedModPageData page;
        page.pageId = pid;
        page.title = title[0] ? title : ("Mod Page #" + std::to_string(pid));

        for (int idx = 0; idx < itemCount && idx < 128; ++idx) {
            VhMenuItem raw{};
            raw.size = sizeof(raw);
            char lbl[128] = {};
            char opts[512] = {};
            if (menuItemInfo(pid, idx, &raw, lbl, sizeof(lbl), opts, sizeof(opts)) < 0) continue;

            HostedModItem item;
            item.itemIdx = idx;
            item.kind = raw.kind;
            item.label = lbl[0] ? lbl : ("Item #" + std::to_string(idx));
            item.value = raw.value;
            item.minVal = raw.min;
            item.maxVal = raw.max;
            item.stepVal = (raw.step > 0) ? raw.step : 1;
            item.linkPage = raw.link;

            if (opts[0]) {
                std::string s(opts);
                size_t cur = 0;
                while (cur <= s.size()) {
                    size_t nl = s.find('\n', cur);
                    if (nl == std::string::npos) {
                        item.options.push_back(s.substr(cur));
                        break;
                    }
                    item.options.push_back(s.substr(cur, nl - cur));
                    cur = nl + 1;
                }
            }
            page.items.push_back(std::move(item));
        }
        st.hostedModPages.push_back(std::move(page));
    }
}

void UseHostedItem(VItchState& st, int pageId, int itemIdx, int newValue) {
    safety::RunGuarded(ModuleId::Safety, "mod-host-use", [&] {
        menuItemUse(pageId, itemIdx, newValue);
        st.lastMenuRegVersion = 0xFFFFFFFFu;  // force immediate UI refresh on next render
    });
}

void RefreshPluginProfiler(VItchState& st) {
    st.pluginRows.clear();
    const int n = getPluginCount();
    for (int i = 0; i < n && i < 64; ++i) {
        char name[128] = {};
        uint32_t err = 0;
        if (getPluginInfo(i, name, sizeof(name), &err) <= 0) continue;
        PluginProfileRow row;
        row.name = name;
        row.errorCode = err;
        float peak = 0.0f;
        row.avgMs = getPluginTime(i, &peak);
        row.peakMs = peak;
        char why[160] = {};
        if (getModAside(name, why, sizeof(why)) > 0) {
            row.setAside = true;
            row.asideWhy = why;
        }
        st.pluginRows.push_back(std::move(row));
    }
}

void ReenableSetAsidePlugin(VItchState& st, size_t rowIdx) {
    if (rowIdx >= st.pluginRows.size()) return;
    const std::string name = st.pluginRows[rowIdx].name;
    const int rc = turnPluginOn(name.c_str());
    char msg[128];
    std::snprintf(msg, sizeof(msg),
                  rc ? "VItch: re-enabled %s (reload plugins to apply)" : "VItch: could not re-enable %s",
                  name.c_str());
    showNotification(msg);
    RefreshPluginProfiler(st);
}

void RefreshSaveBackups(VItchState& st) {
    st.saveBackupEntries.clear();
    char buf[4096] = {};
    if (savesList(buf, sizeof(buf)) <= 0) return;

    std::string s(buf);
    size_t cur = 0;
    while (cur < s.size()) {
        size_t nl = s.find('\n', cur);
        std::string line = (nl == std::string::npos) ? s.substr(cur) : s.substr(cur, nl - cur);
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (!line.empty()) {
            SaveBackupEntry e;
            // ViceHook savesList returns one JSON object per line: {"id":"...","time":...}
            std::string jsonId = companion::proto::ExtractJsonString(line, "id");
            if (!jsonId.empty()) {
                e.id = std::move(jsonId);
                std::string lbl = companion::proto::ExtractJsonString(line, "label");
                if (lbl.empty()) lbl = companion::proto::ExtractJsonString(line, "reason");
                std::string ts = companion::proto::ExtractJsonString(line, "time");
                e.summary = e.id;
                if (!lbl.empty()) e.summary += " | " + lbl;
                else if (!ts.empty()) e.summary += " | " + ts;
            } else {
                size_t sp = line.find_first_of(" \t|");
                e.id = (sp == std::string::npos) ? line : line.substr(0, sp);
                e.summary = line;
            }
            if (!e.id.empty()) st.saveBackupEntries.push_back(std::move(e));
        }
        if (nl == std::string::npos) break;
        cur = nl + 1;
    }
}

void QueueSaveBackupRestore(VItchState& st, size_t idx) {
    if (idx >= st.saveBackupEntries.size()) return;
    const auto& entry = st.saveBackupEntries[idx];
    if (st.pendingRestoreId != entry.id) {
        st.pendingRestoreId = entry.id;
        showNotification("VItch Safety: press Enter AGAIN to confirm restore queue");
        return;
    }
    const int rc = savesRestore(entry.id.c_str());
    st.pendingRestoreId.clear();
    safety::RefreshSaveBackupStatus(st);
    showNotification(rc ? "VItch: save restore queued for next game launch"
                        : "VItch: save restore rejected by ViceHook");
}

void CancelQueuedSaveRestore(VItchState& st) {
    st.pendingRestoreId.clear();
    const int rc = savesCancel();
    safety::RefreshSaveBackupStatus(st);
    showNotification(rc ? "VItch: canceled queued save restore" : "VItch: no queued save restore");
}

void RefreshKeybindConflicts(VItchState& st) {
    st.keybindConflictLines.clear();
    char buf[4096] = {};
    if (inputClaimsText(buf, sizeof(buf)) <= 0) return;

    std::string s(buf);
    size_t cur = 0;
    while (cur < s.size() && st.keybindConflictLines.size() < 48) {
        size_t nl = s.find('\n', cur);
        std::string line = (nl == std::string::npos) ? s.substr(cur) : s.substr(cur, nl - cur);
        while (!line.empty() && line.back() == '\r') line.pop_back();
        if (!line.empty()) st.keybindConflictLines.push_back(std::move(line));
        if (nl == std::string::npos) break;
        cur = nl + 1;
    }
}

void RefreshUpdates(VItchState& st, bool triggerCheck) {
    st.updateStatusLines.clear();
    if (triggerCheck) {
        if (updatesState() != 1) updatesAnswer(TRUE);
        updatesCheck();
    }
    VhUpdate list[16] = {};
    const int n = updatesList(list, 16);
    if (n <= 0) {
        st.updateStatusLines.push_back(updatesState() == 1 ? "Checking / no releases reported yet"
                                                           : "Opt-in update check disabled");
        return;
    }
    for (int i = 0; i < n && i < 16; ++i) {
        char line[160];
        std::snprintf(line, sizeof(line), "%s: %s -> %s%s",
                      list[i].name, list[i].current,
                      list[i].latest[0] ? list[i].latest : "?",
                      list[i].newer ? " [UPDATE]" : " [OK]");
        st.updateStatusLines.push_back(line);
    }
}

const char* HotkeyActionName(int actionIdx) noexcept {
    if (actionIdx < 0 || actionIdx >= kActionCount) return "Heal Player";
    return kActionNames[actionIdx];
}

int HotkeyActionCount() noexcept { return kActionCount; }

const char* VkShortName(int vk) noexcept {
    switch (vk) {
        case 0:          return "Unbound";
        case VK_F1:      return "F1";
        case VK_F2:      return "F2";
        case VK_F3:      return "F3";
        case VK_F4:      return "F4";
        case VK_F7:      return "F7";
        case VK_F10:     return "F10";
        case VK_F11:     return "F11";
        case VK_F12:     return "F12";
        case VK_NUMPAD0: return "Num 0";
        case VK_NUMPAD1: return "Num 1";
        case VK_NUMPAD2: return "Num 2";
        case VK_NUMPAD3: return "Num 3";
        case VK_NUMPAD4: return "Num 4";
        case VK_INSERT:  return "Insert";
        case VK_HOME:    return "Home";
        case VK_END:     return "End";
        default:         return "Key";
    }
}

void LoadHotkeys(VItchState& st) {
    for (size_t i = 0; i < st.customHotkeys.size(); ++i) {
        char kVk[24], kAct[24];
        std::snprintf(kVk, sizeof(kVk), "slot_%zu_vk", i);
        std::snprintf(kAct, sizeof(kAct), "slot_%zu_act", i);
        st.customHotkeys[i].vk = configGetInt("hotkeys", kVk, 0);
        st.customHotkeys[i].actionIdx = std::clamp(configGetInt("hotkeys", kAct, static_cast<int>(i % kActionCount)), 0, kActionCount - 1);
    }
}

void SaveHotkeys(VItchState& st) {
    for (size_t i = 0; i < st.customHotkeys.size(); ++i) {
        char kVk[24], kAct[24], v1[16], v2[16];
        std::snprintf(kVk, sizeof(kVk), "slot_%zu_vk", i);
        std::snprintf(kAct, sizeof(kAct), "slot_%zu_act", i);
        std::snprintf(v1, sizeof(v1), "%d", st.customHotkeys[i].vk);
        std::snprintf(v2, sizeof(v2), "%d", st.customHotkeys[i].actionIdx);
        configSet("hotkeys", kVk, v1);
        configSet("hotkeys", kAct, v2);
    }
    st.lastConfigVersion = configVersion();
    RegisterHotkeyClaims(st);
}

void RegisterHotkeyClaims(VItchState& st) {
    for (auto& slot : st.customHotkeys) {
        if (slot.claimId > 0) {
            inputRelease(slot.claimId);
            slot.claimId = 0;
        }
        if (slot.vk != 0) {
            int k[1] = {slot.vk};
            slot.claimId = inputClaim(st.module, "VItch", k, 1, HotkeyActionName(slot.actionIdx));
        }
    }
}

bool TryDispatchCustomHotkey(VItchState& st, DWORD vk) {
    if (vk == 0 || st.deckOpen || st.paletteOpen) return false;
    for (const auto& slot : st.customHotkeys) {
        if (slot.vk != 0 && static_cast<DWORD>(slot.vk) == vk) {
            const int act = slot.actionIdx;
            QueueAction("custom-hotkey", [act] { ExecuteHotkeyAction(State(), act); });
            return true;
        }
    }
    return false;
}

void CycleSlotVk(VItchState& st, size_t slot, int delta) {
    if (slot >= st.customHotkeys.size()) return;
    int curIdx = 0;
    for (int i = 0; i < kPresetVkCount; ++i) {
        if (kPresetVks[i] == st.customHotkeys[slot].vk) { curIdx = i; break; }
    }
    curIdx = (curIdx + delta + kPresetVkCount) % kPresetVkCount;
    st.customHotkeys[slot].vk = kPresetVks[curIdx];
    SaveHotkeys(st);
}

void CycleSlotAction(VItchState& st, size_t slot, int delta) {
    if (slot >= st.customHotkeys.size()) return;
    st.customHotkeys[slot].actionIdx = (st.customHotkeys[slot].actionIdx + delta + kActionCount) % kActionCount;
    SaveHotkeys(st);
}

void SaveConfigProfile(VItchState& st, int slot) {
    slot = std::clamp(slot, 0, 7);
    char sec[24];
    std::snprintf(sec, sizeof(sec), "profile_%d", slot + 1);
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%d", static_cast<int>(st.theme));
    configSet(sec, "theme", buf);
    configSet(sec, "god", st.godMode ? "1" : "0");
    configSet(sec, "never_wanted", st.neverWanted ? "1" : "0");
    configSet(sec, "inf_stamina", st.infiniteStamina ? "1" : "0");
    configSet(sec, "veh_god", st.vehGodMode ? "1" : "0");
    configSet(sec, "veh_seatbelt", st.vehSeatbelt ? "1" : "0");
    configSet(sec, "inf_ammo", st.infiniteAmmo ? "1" : "0");
    configSet(sec, "speedo", st.showSpeedometer ? "1" : "0");
    st.lastConfigVersion = configVersion();
    st.activeProfileIdx = slot;
    char msg[80];
    std::snprintf(msg, sizeof(msg), "VItch: saved Profile %d to VItch.ini", slot + 1);
    showNotification(msg);
}

void LoadConfigProfile(VItchState& st, int slot) {
    slot = std::clamp(slot, 0, 7);
    char sec[24];
    std::snprintf(sec, sizeof(sec), "profile_%d", slot + 1);
    const int th = configGetInt(sec, "theme", static_cast<int>(st.theme));
    if (th >= 0 && th < static_cast<int>(ThemeId::Count)) st.theme = static_cast<ThemeId>(th);
    st.godMode = configGetBool(sec, "god", FALSE) != FALSE;
    st.neverWanted = configGetBool(sec, "never_wanted", FALSE) != FALSE;
    st.infiniteStamina = configGetBool(sec, "inf_stamina", FALSE) != FALSE;
    st.vehGodMode = configGetBool(sec, "veh_god", FALSE) != FALSE;
    st.vehSeatbelt = configGetBool(sec, "veh_seatbelt", FALSE) != FALSE;
    st.infiniteAmmo = configGetBool(sec, "inf_ammo", FALSE) != FALSE;
    st.showSpeedometer = configGetBool(sec, "speedo", FALSE) != FALSE;
    st.activeProfileIdx = slot;
    char msg[80];
    std::snprintf(msg, sizeof(msg), "VItch: loaded Profile %d", slot + 1);
    showNotification(msg);
}

void RegisterPauseRow(VItchState& st) {
    if (st.pauseRowId > 0) return;
    st.pauseRowId = pauseRowAdd(
        "VItch Trainer",
        "VItch v" VITCH_VERSION_STR " (Save-Safe Mode)  |  F6: Menu  |  F5: Search  |  F8: Clean Reset  |  F9: Clean OBS Mode",
        OnPauseRowPicked, nullptr);
}

void UnregisterPauseRow(VItchState& st) {
    if (st.pauseRowId > 0) {
        pauseRowRemove(st.pauseRowId);
        st.pauseRowId = 0;
    }
}

}  // namespace vitch::mod_host
