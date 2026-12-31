#include "bridge.hpp"

#include "logger.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "companion_server.hpp"
#include "features.hpp"
#include "safety.hpp"
#include "ui.hpp"

namespace vitch::bridge {

namespace {

std::string SanitizeIniToken(const std::string& raw, size_t maxLen) {
    std::string out;
    out.reserve(std::min(raw.size(), maxLen));
    for (char c : raw) {
        if (out.size() >= maxLen) break;
        if (c == '|' || c == ';' || c == '\r' || c == '\n') out.push_back(' ');
        else out.push_back(c);
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out.empty() ? std::string("Item") : out;
}

std::string ExtractJsonField(const char* json, const char* key) {
    if (!json || !key) return {};
    std::string s(json);
    std::string needle = "\"";
    needle += key;
    needle += "\"";
    size_t pos = s.find(needle);
    if (pos == std::string::npos) return {};
    pos = s.find(':', pos + needle.size());
    if (pos == std::string::npos) return {};
    pos = s.find('"', pos + 1);
    if (pos == std::string::npos) return {};
    ++pos;
    std::string out;
    while (pos < s.size()) {
        char c = s[pos++];
        if (c == '\\' && pos < s.size()) {
            out.push_back(s[pos++]);
        } else if (c == '"') {
            break;
        } else {
            out.push_back(c);
        }
    }
    return out;
}

void OnRegisterCmd(const char*, const char* json, void*) {
    if (!json) return;
    ExternalCommand cmd;
    cmd.id = ExtractJsonField(json, "id");
    cmd.label = ExtractJsonField(json, "label");
    cmd.category = ExtractJsonField(json, "category");
    cmd.eventName = ExtractJsonField(json, "event");
    cmd.payload = ExtractJsonField(json, "payload");

    if (cmd.id.empty() || cmd.label.empty() || cmd.eventName.empty()) return;
    if (cmd.category.empty()) cmd.category = "Extension";
    if (cmd.payload.empty()) cmd.payload = "{}";

    auto& list = State().externalCommands;
    for (auto& existing : list) {
        if (existing.id == cmd.id) {
            existing = std::move(cmd);
            return;
        }
    }
    if (list.size() < 64) {
        list.push_back(std::move(cmd));
    }
}

void OnExecCmd(const char*, const char* json, void*) {
    if (!json) return;
    const std::string action = ExtractJsonField(json, "action");
    const std::string arg = ExtractJsonField(json, "arg");
    if (action.empty()) return;

    QueueAction("ext-exec", [action, arg] {
        auto& st = State();
        if (action == "heal") features::HealAndRestorePlayer(st);
        else if (action == "clear_wanted") features::ClearWanted(st);
        else if (action == "repair") features::RepairAndCleanCurrentVehicle(st);
        else if (action == "warp_waypoint") features::TeleportToWaypoint(st);
        else if (action == "sanitize") safety::SanitizeAndRevertAll(st, false);
        else if (action == "backup_saves") safety::TriggerSaveBackup(st);
        else if (action == "spawn" && !arg.empty()) features::SpawnVehicleByName(st, arg.c_str());
        else if (action == "toggle_god") st.godMode = !st.godMode;
        else if (action == "toggle_hud") st.showMicroHud = !st.showMicroHud;
        EmitStateSnapshot(st);
    });
}

void OnPing(const char*, const char*, void*) {
    EmitStateSnapshot(State());
}

void OnSaveStarted(const char*, const char*, void*) {
    modLog("VItch: game autosave started");
}

void OnSaveDone(const char*, const char*, void*) {
    modLog("VItch: game autosave finished cleanly");
}

void OnPhoneSelect(const char*, const char* json, void*) {
    if (!json) return;
    const char* id = std::strstr(json, "\"focused\":");
    const bool home = std::strstr(json, "\"home\":true") != nullptr;
    if (id && home && std::strtoul(id + 10, nullptr, 10) == Joaat("vitch_companion")) {
        State().phoneAppOpen = true;
    }
}

}  // namespace

void LoadConfig(VItchState& st) {
    st.lastConfigVersion = configVersion();

    const int themeIdx = configGetInt("ui", "theme", 0);
    if (themeIdx >= 0 && themeIdx < static_cast<int>(ThemeId::Count)) {
        st.theme = static_cast<ThemeId>(themeIdx);
    }
    st.showMicroHud = configGetBool("ui", "micro_hud", FALSE) != FALSE;
    const int anchorIdx = configGetInt("ui", "menu_anchor", 0);
    if (anchorIdx >= 0 && anchorIdx < static_cast<int>(MenuAnchor::Count)) {
        st.menuAnchor = static_cast<MenuAnchor>(anchorIdx);
    }
    const int opacityPct = configGetInt("ui", "opacity", 94);
    st.uiOpacity = (opacityPct >= 30 && opacityPct <= 100) ? (static_cast<float>(opacityPct) / 100.0f) : 0.94f;
    const int offXPct = configGetInt("ui", "offset_x", 0);
    st.menuOffsetX = (offXPct >= -25 && offXPct <= 25) ? (static_cast<float>(offXPct) / 100.0f) : 0.0f;
    const int offYPct = configGetInt("ui", "offset_y", 0);
    st.menuOffsetY = (offYPct >= -25 && offYPct <= 25) ? (static_cast<float>(offYPct) / 100.0f) : 0.0f;
    const int widthPct = configGetInt("ui", "menu_width", 212);
    st.menuWidth = (widthPct >= 175 && widthPct <= 280) ? (static_cast<float>(widthPct) / 1000.0f) : 0.212f;
    st.showSpeedometer = configGetBool("ui", "speedometer", FALSE) != FALSE;
    st.speedoUseMph = configGetBool("ui", "speedo_mph", FALSE) != FALSE;
    st.showPreviews = configGetBool("ui", "previews", TRUE) != FALSE;
    st.rememberOptions = configGetBool("ui", "remember_options", TRUE) != FALSE;
    st.autoBackupBeforeMods = configGetBool("safety", "auto_backup_mods", TRUE) != FALSE;
    st.showNewBadges = configGetBool("ui", "show_new_badges", TRUE) != FALSE;
    st.seenV040Badges = configGetBool("ui", "seen_v040", FALSE) != FALSE;
    st.menuSounds = configGetBool("ui", "menu_sounds", FALSE) != FALSE;
    const int sndVol = configGetInt("ui", "menu_sound_vol", 45);
    st.menuSoundVolume = (sndVol >= 0 && sndVol <= 100) ? (static_cast<float>(sndVol) / 100.0f) : 0.45f;
    st.freezeTimeInMenu = configGetBool("ui", "freeze_time_menu", FALSE) != FALSE;
    const int menuTs = configGetInt("ui", "menu_time_scale", 15);
    st.menuTimeScale = (menuTs >= 5 && menuTs <= 100) ? (static_cast<float>(menuTs) / 100.0f) : 0.15f;
    st.phoneGuardEnabled = configGetBool("safety", "phone_guard", TRUE) != FALSE;
    st.autoCheckUpdates = configGetBool("meta", "auto_check_updates", TRUE) != FALSE;
    st.logVerbose = configGetBool("meta", "log_verbose", FALSE) != FALSE;
    logger::SetVerbose(st.logVerbose);
    {
        char vbuf[32] = {};
        if (configGetString("meta", "last_seen_version", "", vbuf, sizeof(vbuf)) > 0) {
            st.lastSeenVersion = vbuf;
        }
        st.whatsNewPending = (st.lastSeenVersion != VITCH_VERSION_STR);
    }
    {
        char mbuf[32] = {};
        if (configGetString("money_ledger", "wallet", "0", mbuf, sizeof(mbuf)) > 0) {
            st.modAddedWallet = std::max<int64_t>(0, std::strtoll(mbuf, nullptr, 10));
        }
        if (configGetString("money_ledger", "checking", "0", mbuf, sizeof(mbuf)) > 0) {
            st.modAddedChecking = std::max<int64_t>(0, std::strtoll(mbuf, nullptr, 10));
        }
        if (configGetString("money_ledger", "stash", "0", mbuf, sizeof(mbuf)) > 0) {
            st.modAddedStash = std::max<int64_t>(0, std::strtoll(mbuf, nullptr, 10));
        }
    }
    st.usePerModelHandling = configGetBool("vehicle", "per_model_handling", TRUE) != FALSE;
    const int adSpd = configGetInt("vehicle", "autodrive_speed", 95);
    st.vehAutoDriveSpeedKmh = static_cast<float>(std::clamp(adSpd, 30, 200));
    if (st.rememberOptions && !st.rememberCancelled && st.sessionStartMs == 0) {
        st.rememberPendingRestore = true;
    }

    const int openVk = configGetInt("keys", "deck_vk", VK_F6);
    st.openKeyVk    = (openVk > 0 && openVk < 255) ? openVk : VK_F6;
    const int palVk = configGetInt("keys", "palette_vk", VK_F5);
    st.paletteKeyVk = (palVk > 0 && palVk < 255) ? palVk : VK_F5;
    const int panVk = configGetInt("keys", "panic_vk", VK_F8);
    st.panicKeyVk   = (panVk > 0 && panVk < 255) ? panVk : VK_F8;
    const int comboIdx = configGetInt("keys", "pad_combo", 0);
    if (comboIdx >= 0 && comboIdx < static_cast<int>(PadToggleCombo::Count)) {
        st.padCombo = static_cast<PadToggleCombo>(comboIdx);
    }

    const int sgMode = configGetInt("safety", "save_guard_mode", 0);
    if (sgMode >= 0 && sgMode <= 2) {
        st.saveGuardMode = static_cast<SaveGuardMode>(sgMode);
    }

    char plateBuf[32] = {};
    if (configGetString("vehicle", "plate", "VITCH 6", plateBuf, sizeof(plateBuf)) > 0) {
        st.customPlate = plateBuf;
    }
    st.vehSpawnInside = configGetBool("vehicle", "spawn_inside", TRUE) != FALSE;
    st.vehDespawnPrev = configGetBool("vehicle", "despawn_prev", FALSE) != FALSE;
    st.vehUpgradeOnSpawn = configGetBool("vehicle", "upgrade_on_spawn", FALSE) != FALSE;
    const int pSlot = configGetInt("vehicle", "paint_slot", 1);
    st.vehPaintSlot = (pSlot >= 1 && pSlot <= 5) ? pSlot : 1;

    char favKeyBuf[32] = {};
    if (configGetString("vehicle", "favorite_key", "", favKeyBuf, sizeof(favKeyBuf)) > 0) {
        const uint64_t parsed = std::strtoull(favKeyBuf, nullptr, 16);
        if (parsed != 0) st.favoriteVehicleKey = parsed;
    }
    char favNameBuf[64] = {};
    if (configGetString("vehicle", "favorite_name", "", favNameBuf, sizeof(favNameBuf)) > 0) {
        st.favoriteVehicleName = favNameBuf;
    }

    st.phoneAppEnabled = configGetBool("ui", "phone_app", TRUE) != FALSE;
    st.companionEnabled = configGetBool("companion", "enabled", FALSE) != FALSE;
    const int compPort = configGetInt("companion", "port", 47620);
    st.companionPort = (compPort >= 1024 && compPort <= 65535) ? compPort : 47620;

    // Load user bookmarks
    st.bookmarks.clear();
    const int bmCount = configGetInt("bookmarks", "count", 0);
    for (int i = 0; i < bmCount && i < 64; ++i) {
        char key[32];
        char val[256] = {};
        std::snprintf(key, sizeof(key), "spot_%d", i);
        if (configGetString("bookmarks", key, "", val, sizeof(val)) <= 0) continue;

        // Format: name|x|y|z|heading
        char* p1 = std::strchr(val, '|');
        if (!p1) continue;
        *p1 = '\0';
        float x = 0.0f, y = 0.0f, z = 0.0f, h = 0.0f;
        if (sscanf_s(p1 + 1, "%f|%f|%f|%f", &x, &y, &z, &h) == 4) {
            WarpBookmark bm;
            bm.name = val;
            bm.x = x;
            bm.y = y;
            bm.z = z;
            bm.heading = h;
            bm.builtIn = false;
            st.bookmarks.push_back(std::move(bm));
        }
    }

    // Load Persistent Garage builds ([garage])
    st.garage.clear();
    const int gCount = configGetInt("garage", "count", 0);
    for (int i = 0; i < gCount && i < 64; ++i) {
        char key[32];
        char val[3072] = {};
        std::snprintf(key, sizeof(key), "veh_%d", i);
        if (configGetString("garage", key, "", val, sizeof(val)) <= 0) continue;

        std::string s(val);
        size_t p1 = s.find('|');
        if (p1 == std::string::npos) continue;
        size_t p2 = s.find('|', p1 + 1);
        if (p2 == std::string::npos) continue;
        size_t p3 = s.find('|', p2 + 1);
        if (p3 == std::string::npos) continue;
        size_t p4 = s.find('|', p3 + 1);

        SavedVehicleBuild b;
        b.name = s.substr(0, p1);
        b.modelKey = std::strtoull(s.substr(p1 + 1, p2 - p1 - 1).c_str(), nullptr, 16);
        b.plate = s.substr(p2 + 1, p3 - p2 - 1);
        if (b.modelKey == 0) continue;

        const std::string partsStr = (p4 == std::string::npos) ? s.substr(p3 + 1) : s.substr(p3 + 1, p4 - p3 - 1);
        size_t cur = 0;
        while (cur < partsStr.size()) {
            size_t comma = partsStr.find(',', cur);
            const std::string tok = (comma == std::string::npos) ? partsStr.substr(cur) : partsStr.substr(cur, comma - cur);
            if (!tok.empty()) {
                const uint32_t pid = static_cast<uint32_t>(std::strtoul(tok.c_str(), nullptr, 16));
                if (pid != 0) b.parts.push_back(pid);
            }
            if (comma == std::string::npos) break;
            cur = comma + 1;
        }

        if (p4 != std::string::npos) {
            int hasH = 0;
            if (sscanf_s(s.c_str() + p4 + 1, "%d,%f,%f,%f,%f,%f,%f,%f,%f,%f,%f",
                         &hasH, &b.grip, &b.brakeForce, &b.speedCap, &b.steerLock,
                         &b.tractionBias, &b.brakeBias, &b.handbrake, &b.upshift,
                         &b.massScale, &b.turnCap) == 11) {
                b.hasCustomHandling = (hasH != 0);
            }
        }
        st.garage.push_back(std::move(b));
    }

    // Load Persistent Wardrobe Outfits ([outfits])
    st.savedOutfitRecords.clear();
    const int oCount = configGetInt("outfits", "count", 0);
    for (int i = 0; i < oCount && i < 16; ++i) {
        char key[32];
        char val[3072] = {};
        std::snprintf(key, sizeof(key), "outfit_%d", i);
        if (configGetString("outfits", key, "", val, sizeof(val)) <= 0) continue;

        std::string s(val);
        const size_t sep = s.find('|');
        if (sep == std::string::npos) continue;
        SavedOutfitRecord rec;
        rec.name = s.substr(0, sep);
        size_t cur = sep + 1;
        while (cur < s.size()) {
            size_t comma = s.find(',', cur);
            const std::string tok = (comma == std::string::npos) ? s.substr(cur) : s.substr(cur, comma - cur);
            if (tok.size() == 24) {
                std::array<uint8_t, 12> k{};
                for (size_t b = 0; b < 12; ++b) {
                    char pair[3] = {tok[b * 2], tok[b * 2 + 1], '\0'};
                    k[b] = static_cast<uint8_t>(std::strtoul(pair, nullptr, 16));
                }
                rec.keys.push_back(k);
            }
            if (comma == std::string::npos) break;
            cur = comma + 1;
        }
        if (!rec.keys.empty()) st.savedOutfitRecords.push_back(std::move(rec));
    }

    // Load Weapon Loadout Vault ([loadouts])
    st.savedLoadouts.clear();
    const int lCount = configGetInt("loadouts", "count", 0);
    for (int i = 0; i < lCount && i < 20; ++i) {
        char key[32];
        char val[1024] = {};
        std::snprintf(key, sizeof(key), "kit_%d", i);
        if (configGetString("loadouts", key, "", val, sizeof(val)) <= 0) continue;

        std::string s(val);
        const size_t sep = s.find('|');
        if (sep == std::string::npos) continue;
        SavedLoadout lo;
        lo.name = s.substr(0, sep);
        size_t cur = sep + 1;
        while (cur < s.size()) {
            size_t comma = s.find(',', cur);
            const std::string tok = (comma == std::string::npos) ? s.substr(cur) : s.substr(cur, comma - cur);
            if (!tok.empty()) {
                const uint32_t wh = static_cast<uint32_t>(std::strtoul(tok.c_str(), nullptr, 16));
                if (wh != 0) lo.weapons.push_back(wh);
            }
            if (comma == std::string::npos) break;
            cur = comma + 1;
        }
        if (!lo.weapons.empty()) st.savedLoadouts.push_back(std::move(lo));
    }

    // Load Universal Favorites ([favorites])
    st.favorites.clear();
    const int fCount = configGetInt("favorites", "count", 0);
    for (int i = 0; i < fCount && i < 50; ++i) {
        char key[32];
        char val[256] = {};
        std::snprintf(key, sizeof(key), "fav_%d", i);
        if (configGetString("favorites", key, "", val, sizeof(val)) <= 0) continue;
        std::string s(val);
        const size_t p1 = s.find('|');
        if (p1 == std::string::npos) continue;
        const size_t p2 = s.find('|', p1 + 1);
        if (p2 == std::string::npos) continue;
        FavoriteEntry fe;
        fe.kind = s.substr(0, p1);
        fe.id = s.substr(p1 + 1, p2 - p1 - 1);
        fe.label = s.substr(p2 + 1);
        if (!fe.kind.empty() && !fe.id.empty() && !fe.label.empty()) {
            st.favorites.push_back(std::move(fe));
        }
    }

    // Load Per-Model Handling ([handling_models])
    st.modelHandlings.clear();
    const int mhCount = configGetInt("handling_models", "count", 0);
    for (int i = 0; i < mhCount && i < 64; ++i) {
        char key[32];
        char val[192] = {};
        std::snprintf(key, sizeof(key), "m_%d", i);
        if (configGetString("handling_models", key, "", val, sizeof(val)) <= 0) continue;
        unsigned long long mk = 0;
        ModelHandlingRecord rec{};
        if (sscanf_s(val, "%llx|%f|%f|%f|%f|%f", &mk, &rec.grip, &rec.brake,
                     &rec.speedCap, &rec.steerLock, &rec.massScale) == 6 && mk != 0) {
            rec.modelKey = static_cast<uint64_t>(mk);
            st.modelHandlings.push_back(rec);
        }
    }
}

void SaveConfig(const VItchState& st) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%d", static_cast<int>(st.theme));
    configSet("ui", "theme", buf);
    configSet("ui", "micro_hud", st.showMicroHud ? "1" : "0");
    std::snprintf(buf, sizeof(buf), "%d", static_cast<int>(st.menuAnchor));
    configSet("ui", "menu_anchor", buf);
    std::snprintf(buf, sizeof(buf), "%d", static_cast<int>(st.uiOpacity * 100.0f + 0.5f));
    configSet("ui", "opacity", buf);
    std::snprintf(buf, sizeof(buf), "%d", static_cast<int>(st.menuOffsetX >= 0.0f ? (st.menuOffsetX * 100.0f + 0.5f) : (st.menuOffsetX * 100.0f - 0.5f)));
    configSet("ui", "offset_x", buf);
    std::snprintf(buf, sizeof(buf), "%d", static_cast<int>(st.menuOffsetY >= 0.0f ? (st.menuOffsetY * 100.0f + 0.5f) : (st.menuOffsetY * 100.0f - 0.5f)));
    configSet("ui", "offset_y", buf);
    std::snprintf(buf, sizeof(buf), "%d", static_cast<int>(st.menuWidth * 1000.0f + 0.5f));
    configSet("ui", "menu_width", buf);

    std::snprintf(buf, sizeof(buf), "%d", static_cast<int>(st.padCombo));
    configSet("keys", "pad_combo", buf);
    std::snprintf(buf, sizeof(buf), "%d", static_cast<int>(st.saveGuardMode));
    configSet("safety", "save_guard_mode", buf);

    configSet("vehicle", "plate", st.customPlate.c_str());
    configSet("vehicle", "spawn_inside", st.vehSpawnInside ? "1" : "0");
    configSet("vehicle", "despawn_prev", st.vehDespawnPrev ? "1" : "0");
    configSet("vehicle", "upgrade_on_spawn", st.vehUpgradeOnSpawn ? "1" : "0");
    std::snprintf(buf, sizeof(buf), "%d", st.vehPaintSlot);
    configSet("vehicle", "paint_slot", buf);
    configSet("ui", "speedometer", st.showSpeedometer ? "1" : "0");
    configSet("ui", "speedo_mph", st.speedoUseMph ? "1" : "0");
    configSet("ui", "previews", st.showPreviews ? "1" : "0");
    configSet("ui", "remember_options", st.rememberOptions ? "1" : "0");
    configSet("safety", "auto_backup_mods", st.autoBackupBeforeMods ? "1" : "0");
    configSet("ui", "show_new_badges", st.showNewBadges ? "1" : "0");
    configSet("ui", "seen_v040", st.seenV040Badges ? "1" : "0");
    configSet("ui", "menu_sounds", st.menuSounds ? "1" : "0");
    std::snprintf(buf, sizeof(buf), "%d", static_cast<int>(st.menuSoundVolume * 100.0f + 0.5f));
    configSet("ui", "menu_sound_vol", buf);
    configSet("ui", "freeze_time_menu", st.freezeTimeInMenu ? "1" : "0");
    std::snprintf(buf, sizeof(buf), "%d", static_cast<int>(st.menuTimeScale * 100.0f + 0.5f));
    configSet("ui", "menu_time_scale", buf);
    configSet("safety", "phone_guard", st.phoneGuardEnabled ? "1" : "0");
    configSet("meta", "auto_check_updates", st.autoCheckUpdates ? "1" : "0");
    configSet("meta", "log_verbose", st.logVerbose ? "1" : "0");
    if (!st.lastSeenVersion.empty()) {
        configSet("meta", "last_seen_version", st.lastSeenVersion.c_str());
    }
    configSet("vehicle", "per_model_handling", st.usePerModelHandling ? "1" : "0");
    std::snprintf(buf, sizeof(buf), "%d", static_cast<int>(st.vehAutoDriveSpeedKmh + 0.5f));
    configSet("vehicle", "autodrive_speed", buf);
    char hexBuf[32];
    std::snprintf(hexBuf, sizeof(hexBuf), "%llx", static_cast<unsigned long long>(st.favoriteVehicleKey));
    configSet("vehicle", "favorite_key", hexBuf);
    configSet("vehicle", "favorite_name", st.favoriteVehicleName.c_str());
    configSet("ui", "phone_app", st.phoneAppEnabled ? "1" : "0");
    configSet("companion", "enabled", st.companionEnabled ? "1" : "0");
    std::snprintf(buf, sizeof(buf), "%d", st.companionPort);
    configSet("companion", "port", buf);
    // Sync config version so our own writes don't trigger a redundant hot-reload.
    State().lastConfigVersion = configVersion();
}

void SaveBookmarks(const VItchState& st) {
    char countBuf[16];
    std::snprintf(countBuf, sizeof(countBuf), "%zu", st.bookmarks.size());
    configSet("bookmarks", "count", countBuf);

    for (size_t i = 0; i < st.bookmarks.size(); ++i) {
        const auto& bm = st.bookmarks[i];
        char key[32];
        char val[256];
        std::snprintf(key, sizeof(key), "spot_%zu", i);
        const std::string cleanName = SanitizeIniToken(bm.name, 60);
        std::snprintf(val, sizeof(val), "%s|%.3f|%.3f|%.3f|%.3f",
                      cleanName.c_str(), bm.x, bm.y, bm.z, bm.heading);
        configSet("bookmarks", key, val);
    }
    State().lastConfigVersion = configVersion();
}

void SaveGarage(const VItchState& st) {
    char countBuf[16];
    std::snprintf(countBuf, sizeof(countBuf), "%zu", st.garage.size());
    configSet("garage", "count", countBuf);

    for (size_t i = 0; i < st.garage.size(); ++i) {
        const auto& b = st.garage[i];
        std::string val;
        val.reserve(256 + b.parts.size() * 9);
        char hdr[128];
        const std::string cleanName = SanitizeIniToken(b.name, 48);
        const std::string cleanPlate = SanitizeIniToken(b.plate, 12);
        std::snprintf(hdr, sizeof(hdr), "%s|%llx|%s|",
                      cleanName.c_str(), static_cast<unsigned long long>(b.modelKey), cleanPlate.c_str());
        val += hdr;
        for (size_t j = 0; j < b.parts.size(); ++j) {
            if (j > 0) val.push_back(',');
            char hex[12];
            std::snprintf(hex, sizeof(hex), "%x", b.parts[j]);
            val += hex;
        }
        char hBuf[160];
        std::snprintf(hBuf, sizeof(hBuf), "|%d,%.3f,%.3f,%.1f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f",
                      b.hasCustomHandling ? 1 : 0, b.grip, b.brakeForce, b.speedCap, b.steerLock,
                      b.tractionBias, b.brakeBias, b.handbrake, b.upshift, b.massScale, b.turnCap);
        val += hBuf;

        char key[32];
        std::snprintf(key, sizeof(key), "veh_%zu", i);
        configSet("garage", key, val.c_str());
    }
    State().lastConfigVersion = configVersion();
}

void SaveOutfits(const VItchState& st) {
    char countBuf[16];
    std::snprintf(countBuf, sizeof(countBuf), "%zu", st.savedOutfitRecords.size());
    configSet("outfits", "count", countBuf);

    for (size_t i = 0; i < st.savedOutfitRecords.size(); ++i) {
        const auto& rec = st.savedOutfitRecords[i];
        std::string val = SanitizeIniToken(rec.name, 48);
        val.push_back('|');
        for (size_t j = 0; j < rec.keys.size(); ++j) {
            if (j > 0) val.push_back(',');
            char hex[25];
            for (size_t b = 0; b < 12; ++b) {
                std::snprintf(hex + b * 2, 3, "%02x", rec.keys[j][b]);
            }
            hex[24] = '\0';
            val += hex;
        }
        char key[32];
        std::snprintf(key, sizeof(key), "outfit_%zu", i);
        configSet("outfits", key, val.c_str());
    }
    State().lastConfigVersion = configVersion();
}

void SaveLoadouts(const VItchState& st) {
    char countBuf[16];
    std::snprintf(countBuf, sizeof(countBuf), "%zu", st.savedLoadouts.size());
    configSet("loadouts", "count", countBuf);

    for (size_t i = 0; i < st.savedLoadouts.size(); ++i) {
        const auto& lo = st.savedLoadouts[i];
        std::string val = SanitizeIniToken(lo.name, 48);
        val.push_back('|');
        for (size_t j = 0; j < lo.weapons.size(); ++j) {
            if (j > 0) val.push_back(',');
            char hex[12];
            std::snprintf(hex, sizeof(hex), "%x", lo.weapons[j]);
            val += hex;
        }
        char key[32];
        std::snprintf(key, sizeof(key), "kit_%zu", i);
        configSet("loadouts", key, val.c_str());
    }
    State().lastConfigVersion = configVersion();
}

void SaveRememberedOptions(const VItchState& st) {
    if (!st.rememberOptions) return;
    configSet("remember", "god", st.godMode ? "1" : "0");
    configSet("remember", "fast_regen", st.fastHealthRegen ? "1" : "0");
    configSet("remember", "inf_stamina", st.infiniteStamina ? "1" : "0");
    configSet("remember", "never_wanted", st.neverWanted ? "1" : "0");
    configSet("remember", "police_ignore", st.policeIgnore ? "1" : "0");
    configSet("remember", "everyone_ignore", st.everyoneIgnore ? "1" : "0");
    configSet("remember", "always_clean_player", st.alwaysCleanPlayer ? "1" : "0");
    configSet("remember", "no_ragdoll", st.noRagdoll ? "1" : "0");
    configSet("remember", "super_jump", st.superJump ? "1" : "0");
    configSet("remember", "inf_consumables", st.infiniteConsumables ? "1" : "0");
    configSet("remember", "veh_god", st.vehGodMode ? "1" : "0");
    configSet("remember", "veh_seatbelt", st.vehSeatbelt ? "1" : "0");
    configSet("remember", "veh_auto_repair", st.vehAutoRepair ? "1" : "0");
    configSet("remember", "veh_always_clean", st.vehAlwaysClean ? "1" : "0");
    configSet("remember", "veh_auto_flip", st.vehAutoFlip ? "1" : "0");
    configSet("remember", "veh_no_burst", st.vehNoBurstTyres ? "1" : "0");
    configSet("remember", "veh_inf_fuel", st.vehInfiniteFuel ? "1" : "0");
    configSet("remember", "inf_ammo", st.infiniteAmmo ? "1" : "0");
    configSet("remember", "inf_clip", st.infiniteClip ? "1" : "0");
    configSet("remember", "zero_recoil", st.zeroRecoil ? "1" : "0");
    configSet("remember", "aim_assist", st.aimAssistEnabled ? "1" : "0");
    configSet("remember", "random_weather", st.randomWeatherEnabled ? "1" : "0");
    configSet("remember", "skip_cutscenes", st.skipCutscenes ? "1" : "0");
    State().lastConfigVersion = configVersion();
}

void ApplyRememberedOptionsIfReady(VItchState& st) {
    if (!st.rememberPendingRestore || st.rememberCancelled || !st.rememberOptions) return;
    const ULONGLONG now = GetTickCount64();
    if (st.sessionStartMs == 0) {
        st.sessionStartMs = now;
        return;
    }
    if (now - st.sessionStartMs < 3000) return;

    st.rememberPendingRestore = false;
    int restored = 0;
    auto readBool = [&](const char* key, bool& dst) {
        const bool v = configGetBool("remember", key, FALSE) != FALSE;
        if (v) { dst = true; ++restored; }
    };
    readBool("god", st.godMode);
    readBool("fast_regen", st.fastHealthRegen);
    readBool("inf_stamina", st.infiniteStamina);
    readBool("never_wanted", st.neverWanted);
    readBool("police_ignore", st.policeIgnore);
    readBool("everyone_ignore", st.everyoneIgnore);
    readBool("always_clean_player", st.alwaysCleanPlayer);
    readBool("no_ragdoll", st.noRagdoll);
    readBool("super_jump", st.superJump);
    readBool("inf_consumables", st.infiniteConsumables);
    readBool("veh_god", st.vehGodMode);
    readBool("veh_seatbelt", st.vehSeatbelt);
    readBool("veh_auto_repair", st.vehAutoRepair);
    readBool("veh_always_clean", st.vehAlwaysClean);
    readBool("veh_auto_flip", st.vehAutoFlip);
    readBool("veh_no_burst", st.vehNoBurstTyres);
    readBool("veh_inf_fuel", st.vehInfiniteFuel);
    readBool("inf_ammo", st.infiniteAmmo);
    readBool("inf_clip", st.infiniteClip);
    readBool("zero_recoil", st.zeroRecoil);
    readBool("aim_assist", st.aimAssistEnabled);
    readBool("random_weather", st.randomWeatherEnabled);
    readBool("skip_cutscenes", st.skipCutscenes);
    if (restored > 0) {
        char msg[80];
        std::snprintf(msg, sizeof(msg), "VItch: restored %d remembered options", restored);
        showNotification(msg);
    }
}

void SaveFavorites(const VItchState& st) {
    char countBuf[16];
    std::snprintf(countBuf, sizeof(countBuf), "%zu", st.favorites.size());
    configSet("favorites", "count", countBuf);
    for (size_t i = 0; i < st.favorites.size(); ++i) {
        const auto& f = st.favorites[i];
        char key[32];
        char val[256];
        std::snprintf(key, sizeof(key), "fav_%zu", i);
        const std::string cleanKind = SanitizeIniToken(f.kind, 16);
        const std::string cleanId = SanitizeIniToken(f.id, 64);
        const std::string cleanLabel = SanitizeIniToken(f.label, 96);
        std::snprintf(val, sizeof(val), "%s|%s|%s",
                      cleanKind.c_str(), cleanId.c_str(), cleanLabel.c_str());
        configSet("favorites", key, val);
    }
    State().lastConfigVersion = configVersion();
}

bool IsFavorite(const VItchState& st, const char* kind, const char* id) {
    if (!kind || !id) return false;
    for (const auto& f : st.favorites) {
        if (f.kind == kind && f.id == id) return true;
    }
    return false;
}

bool ToggleFavorite(VItchState& st, const char* kind, const char* id, const char* label) {
    if (!kind || !id || !label) return false;
    for (auto it = st.favorites.begin(); it != st.favorites.end(); ++it) {
        if (it->kind == kind && it->id == id) {
            st.favorites.erase(it);
            SaveFavorites(st);
            return false;
        }
    }
    if (st.favorites.size() >= 50) {
        showNotification("VItch: favorites limit reached (50 max)");
        return false;
    }
    st.favorites.push_back(FavoriteEntry{kind, id, label});
    SaveFavorites(st);
    return true;
}

void SaveModelHandlings(const VItchState& st) {
    char countBuf[16];
    std::snprintf(countBuf, sizeof(countBuf), "%zu", st.modelHandlings.size());
    configSet("handling_models", "count", countBuf);
    for (size_t i = 0; i < st.modelHandlings.size(); ++i) {
        const auto& m = st.modelHandlings[i];
        char key[32];
        char val[192];
        std::snprintf(key, sizeof(key), "m_%zu", i);
        std::snprintf(val, sizeof(val), "%llx|%.3f|%.3f|%.1f|%.3f|%.3f",
                      static_cast<unsigned long long>(m.modelKey),
                      m.grip, m.brake, m.speedCap, m.steerLock, m.massScale);
        configSet("handling_models", key, val);
    }
    State().lastConfigVersion = configVersion();
}

const ModelHandlingRecord* FindModelHandling(const VItchState& st, uint64_t modelKey) {
    if (modelKey == 0) return nullptr;
    for (const auto& m : st.modelHandlings) {
        if (m.modelKey == modelKey) return &m;
    }
    return nullptr;
}

void UpsertModelHandling(VItchState& st, uint64_t modelKey) {
    if (modelKey == 0) return;
    for (auto& m : st.modelHandlings) {
        if (m.modelKey == modelKey) {
            m.grip = st.vehGrip;
            m.brake = st.vehBrake;
            m.speedCap = st.vehTopSpeedCap;
            m.steerLock = st.vehSteerLock;
            m.massScale = st.vehMassScale;
            SaveModelHandlings(st);
            return;
        }
    }
    if (st.modelHandlings.size() >= 64) {
        st.modelHandlings.erase(st.modelHandlings.begin());
    }
    st.modelHandlings.push_back(ModelHandlingRecord{
        modelKey, st.vehGrip, st.vehBrake, st.vehTopSpeedCap, st.vehSteerLock, st.vehMassScale
    });
    SaveModelHandlings(st);
}

void SaveMoneyLedger(const VItchState& st) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%lld", static_cast<long long>(std::max<int64_t>(0, st.modAddedWallet)));
    configSet("money_ledger", "wallet", buf);
    std::snprintf(buf, sizeof(buf), "%lld", static_cast<long long>(std::max<int64_t>(0, st.modAddedChecking)));
    configSet("money_ledger", "checking", buf);
    std::snprintf(buf, sizeof(buf), "%lld", static_cast<long long>(std::max<int64_t>(0, st.modAddedStash)));
    configSet("money_ledger", "stash", buf);
    State().lastConfigVersion = configVersion();
}

void PollConfigHotReload(VItchState& st) {
    const int ver = configVersion();
    if (ver != st.lastConfigVersion) {
        const bool prevComp = st.companionEnabled;
        const int prevPort = st.companionPort;
        LoadConfig(st);
        if (st.companionEnabled != prevComp || (st.companionEnabled && st.companionPort != prevPort)) {
            if (companion::IsRunning()) companion::Stop(st);
            if (st.companionEnabled) companion::Start(st);
        }
        ui::InvalidateAllLayers();
    }
}

void RegisterEventBus(VItchState& st) {
    eventSubscribe(st.module, "vitch:register_cmd", OnRegisterCmd, nullptr);
    eventSubscribe(st.module, "vitch:exec", OnExecCmd, nullptr);
    eventSubscribe(st.module, "vitch:ping", OnPing, nullptr);
    eventSubscribe(st.module, "save_started", OnSaveStarted, nullptr);
    eventSubscribe(st.module, "save_done", OnSaveDone, nullptr);
    eventSubscribe(st.module, "phone_select", OnPhoneSelect, nullptr);
}

void EmitStateSnapshot(const VItchState& st) {
    char json[512];
    std::snprintf(json, sizeof(json),
                  "{\"version\":\"%s\",\"deck\":%s,\"palette\":%s,\"saveGuard\":%s,\"god\":%s,\"noclip\":%s,\"freecam\":%s}",
                  VITCH_VERSION_STR,
                  st.deckOpen ? "true" : "false",
                  st.paletteOpen ? "true" : "false",
                  st.saveGuardEngaged ? "true" : "false",
                  st.godMode ? "true" : "false",
                  st.noClip ? "true" : "false",
                  st.freecamActive ? "true" : "false");
    eventEmit("vitch:state", json);
}

}  // namespace vitch::bridge
