#include <atomic>
#include <cstdio>

#include "bridge.hpp"
#include "catalog.hpp"
#include "companion_server.hpp"
#include "features.hpp"
#include "garage_wardrobe.hpp"
#include "logger.hpp"
#include "media_phone.hpp"
#include "mod_host.hpp"
#include "safety.hpp"
#include "ui.hpp"
#include "updater.hpp"
#include "vitch_types.hpp"

namespace vitch {

namespace {
VItchState g_state;
}  // namespace

VItchState& State() noexcept { return g_state; }

void QueueAction(const char* name, std::function<void()> fn, bool allowWait) {
    DeferredAction act;
    act.name = name ? name : "action";
    logger::Breadcrumb(act.name.c_str());
    act.fn = std::move(fn);
    act.allowWait = allowWait;
    g_state.deferredQueue.push_back(std::move(act));
}

}  // namespace vitch

namespace {

void OnKeyboard(DWORD key, WORD, BYTE, BOOL, BOOL, BOOL wasDown, BOOL isUp) {
    vitch::ui::OnKeyEvent(key, wasDown, isUp);
}

void OnUnload() {
    auto& st = vitch::State();
    st.shuttingDown = true;
    vitch::companion::StopForUnload(st);
    vitch::mod_host::UnregisterPauseRow(st);
    vitch::ui::Shutdown();
    vitch::safety::SanitizeAndRevertAll(st, true);
    vitch::logger::Shutdown();
}

void OnViceMenuOpenDeck(int, int, int, void*) {
    vitch::QueueAction("vicemenu-open-deck", [] {
        vitch::ui::ToggleDeck(vitch::State());
    });
}

void OnViceMenuOpenPalette(int, int, int, void*) {
    vitch::QueueAction("vicemenu-open-palette", [] {
        vitch::ui::TogglePalette(vitch::State());
    });
}

void OnViceMenuSanitize(int, int, int, void*) {
    vitch::QueueAction("vicemenu-sanitize", [] {
        vitch::safety::SanitizeAndRevertAll(vitch::State(), false);
    });
}

void RegisterOptionalViceMenuShortcuts(HMODULE mod) {
    const int page = menuPageAdd(mod, "VItch");
    if (page <= 0) return;

    VhMenuItem openDeck{};
    openDeck.size = sizeof(openDeck);
    openDeck.kind = VH_ITEM_ACTION;
    openDeck.label = "Open VItch (F6)";
    openDeck.callback = OnViceMenuOpenDeck;
    menuItemAdd(page, &openDeck);

    VhMenuItem openPal{};
    openPal.size = sizeof(openPal);
    openPal.kind = VH_ITEM_ACTION;
    openPal.label = "Search Commands (F5 / Ctrl+K)";
    openPal.callback = OnViceMenuOpenPalette;
    menuItemAdd(page, &openPal);

    VhMenuItem clean{};
    clean.size = sizeof(clean);
    clean.kind = VH_ITEM_ACTION;
    clean.label = "Reset All Cheats (F8)";
    clean.callback = OnViceMenuSanitize;
    menuItemAdd(page, &clean);
}

void RegisterInputClaims(vitch::VItchState& st) {
    int kDeck[1] = {st.openKeyVk};
    int kPal[1] = {st.paletteKeyVk};
    int kPanic[1] = {st.panicKeyVk};
    int kRec[1] = {st.recordKeyVk};
    st.claimDeckId = inputClaim(st.module, "VItch", kDeck, 1, "Toggle VItch Menu");
    st.claimPaletteId = inputClaim(st.module, "VItch", kPal, 1, "Open VItch Command Palette");
    st.claimPanicId = inputClaim(st.module, "VItch", kPanic, 1, "VItch Sanitize & Clean State");
    inputClaim(st.module, "VItch", kRec, 1, "Toggle VItch Clean Recording Mode");
}

void ScriptMain() {
    auto& st = vitch::State();
    st.shuttingDown = false;

    vitch::logger::Init(st.module);
    vitch::updater::CleanupPreviousBinary();

    vitch::catalog::InitDefaults();
    if (!vitch::catalog::VerifyHashMath()) {
        logLine("VItch WARNING: hash self-check mismatch!");
    }

    vitch::bridge::LoadConfig(st);
    vitch::mod_host::LoadHotkeys(st);
    vitch::bridge::RegisterEventBus(st);
    vitch::ui::InitStyles(st.module);
    RegisterInputClaims(st);
    vitch::mod_host::RegisterHotkeyClaims(st);
    RegisterOptionalViceMenuShortcuts(st.module);
    vitch::mod_host::RegisterPauseRow(st);
    vitch::media_phone::ScanAndRegisterRadioStations(st, false);

    // Prime phone state detector only if user opted into the phone companion tile.
    if (st.phoneAppEnabled) {
        phoneScreenOpen();
    }
    if (st.companionEnabled) {
        vitch::companion::Start(st);
    }

    // Probe capabilities & refresh save backup state once ViceHook finishes binding.
    vitch::safety::ProbeCapabilities(st);
    vitch::safety::RefreshSaveBackupStatus(st);
    vitch::bridge::EmitStateSnapshot(st);

    showNotification("VItch v" VITCH_VERSION_STR " loaded (F6 Menu, F5 Search, F8 Reset)");
    if (st.autoCheckUpdates) {
        vitch::updater::CheckForUpdatesAsync(st, true);
    }
    st.initialized = true;

    ULONGLONG lastSlowTick = 0;
    ULONGLONG lastTelemetryTick = 0;
    LARGE_INTEGER qpcFreq{};
    QueryPerformanceFrequency(&qpcFreq);
    const double qpcToUs = (qpcFreq.QuadPart > 0) ? (1000000.0 / static_cast<double>(qpcFreq.QuadPart)) : 0.0;

    for (;;) {
        if (st.shuttingDown) {
            WAIT(100);
            continue;
        }

        LARGE_INTEGER tickStart{};
        QueryPerformanceCounter(&tickStart);

        try {
            // Drain deferred actions queued by hotkeys, ViceMenu, or event bus (safe on script thread).
            if (!st.deferredQueue.empty()) {
                auto pending = std::move(st.deferredQueue);
                st.deferredQueue.clear();
                for (auto& act : pending) {
                    if (!act.fn) continue;
                    if (act.allowWait) {
                        // Spawning calls scriptWait() internally — run directly on script fiber (no __try frame).
                        act.fn();
                    } else {
                        vitch::safety::RunGuarded(vitch::ModuleId::Safety, act.name.c_str(), act.fn);
                    }
                }
            }

            // Detect save reload or protagonist switch so Big Head / bone poses / body baselines never bleed across saves.
            const uint32_t curGs = gameState(nullptr);
            st.lastGameState = curGs;
            const bool isLoading = (curGs & (VH_STATE_LOADING | VH_STATE_NOT_READY)) != 0;
            const bool finishedLoading = st.wasGameLoading && !isLoading;
            st.wasGameLoading = isLoading;
            if (!isLoading) {
                const Ped curPed = PLAYER::PLAYER_PED_ID();
                const bool pedChanged = !st.modelSwapped && curPed.valid() &&
                                        st.lastTrackedPlayerPed.valid() && curPed != st.lastTrackedPlayerPed;
                if (finishedLoading || pedChanged) {
                    vitch::features::OnPlayerPedOrSaveChanged(st, finishedLoading);
                }
                if (curPed.valid()) st.lastTrackedPlayerPed = curPed;
            }

            if (st.stripConfirmAlertId > 0) {
                const int choice = alertPoll(st.stripConfirmAlertId);
                if (choice == 1) {
                    alertClose(st.stripConfirmAlertId);
                    st.stripConfirmAlertId = 0;
                    vitch::garage_wardrobe::TakeOffEverything(st);
                } else if (choice > 1 || choice < 0) {
                    if (choice > 1) alertClose(st.stripConfirmAlertId);
                    st.stripConfirmAlertId = 0;
                }
            }

            // Core feature loops + telemetry + Save Guard
            vitch::bridge::ApplyRememberedOptionsIfReady(st);
            vitch::features::TickAll(st);
            vitch::companion::TickCompanion(st);

            // Only run telemetry native queries when a HUD, speedometer, or inspector actually needs them.
            const ULONGLONG now = GetTickCount64();
            const bool needFastSpeed = !st.cleanRecordingMode && st.showSpeedometer && !st.deckOpen && !st.paletteOpen;
            const bool needTelemetry = needFastSpeed ||
                                       (!st.cleanRecordingMode && (st.showMicroHud || st.showCrosshairInspector)) ||
                                       st.freecamActive;
            const ULONGLONG telemetryInterval = needFastSpeed ? 80ULL : 200ULL;
            if (needTelemetry && (now - lastTelemetryTick >= telemetryInterval)) {
                lastTelemetryTick = now;
                vitch::features::UpdateTelemetry(st);
            }
            vitch::safety::TickSaveGuard(st);

            // Slow periodic checks (every 2s): dynamic catalogues, config hot reload, pool diagnostics
            if (now - lastSlowTick >= 2000) {
                lastSlowTick = now;
                st.lastGameState = gameState(nullptr);
                vitch::catalog::PollDynamicCatalogs();
                vitch::bridge::PollConfigHotReload(st);
                if (st.deckOpen && st.activeTab == 9) {
                    vitch::safety::RefreshSaveBackupStatus(st);
                    poolCapacity(VH_WORLD_VEHICLES, &st.telemetry.worldVehicles, &st.telemetry.worldVehiclesMax);
                    poolCapacity(VH_WORLD_PEDS, &st.telemetry.worldPeds, &st.telemetry.worldPedsMax);
                    scriptSpawnCount(VH_WORLD_VEHICLES, &st.telemetry.scriptOwnedVeh, &st.telemetry.scriptLimitVeh);
                    scriptSpawnCount(VH_WORLD_PEDS, &st.telemetry.scriptOwnedPed, &st.telemetry.scriptLimitPed);
                }
            }

            // Render VItch Menu, Command Palette, Perf Overlay, Speedometer, Micro-HUD & Laser Inspector
            vitch::ui::HandleInputAndRender(st);
        } catch (const std::exception& ex) {
            char msg[192];
            std::snprintf(msg, sizeof(msg), "VItch recovered from exception: %.140s", ex.what());
            modLog(msg);
            vitch::ui::CloseAllOverlays(st);
        } catch (...) {
            modLog("VItch recovered from unknown C++ exception");
            vitch::ui::CloseAllOverlays(st);
        }

        LARGE_INTEGER tickEnd{};
        QueryPerformanceCounter(&tickEnd);
        if (qpcToUs > 0.0) {
            const float us = static_cast<float>(static_cast<double>(tickEnd.QuadPart - tickStart.QuadPart) * qpcToUs);
            if (us >= 0.0f && us < 500000.0f) {
                st.selfTickAvgUs = (st.selfTickAvgUs <= 0.01f) ? us : (st.selfTickAvgUs * 0.92f + us * 0.08f);
                static float s_peakWin = 0.0f;
                static ULONGLONG s_peakReset = 0;
                if (us > s_peakWin) s_peakWin = us;
                const ULONGLONG tNow = GetTickCount64();
                if (tNow - s_peakReset >= 2000) {
                    st.selfTickPeakUs = s_peakWin;
                    s_peakWin = us;
                    s_peakReset = tNow;
                } else if (us > st.selfTickPeakUs) {
                    st.selfTickPeakUs = us;
                }
            }
        }

        WAIT(0);
    }
}

}  // namespace

extern "C" __declspec(dllexport) void ViceHookOnLoad() {
    vitch::mod_host::RegisterPauseRow(vitch::State());
    logLine("VItch v" VITCH_VERSION_STR ": ViceHookOnLoad initialized (read-only game-safe mode)");
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(module);
        vitch::State().module = module;
        unloadHandlerRegister(module, OnUnload);
        keyboardHandlerRegister(OnKeyboard);
        scriptRegister(module, ScriptMain);
    } else if (reason == DLL_PROCESS_DETACH) {
        keyboardHandlerUnregister(OnKeyboard);
        scriptUnregister(module);
    }
    return TRUE;
}
