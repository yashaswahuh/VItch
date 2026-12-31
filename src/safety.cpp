#include "safety.hpp"

#include <cstdio>

#include "director.hpp"
#include "features.hpp"
#include "garage_wardrobe.hpp"
#include "logger.hpp"
#include "media_phone.hpp"
#include "sandbox.hpp"
#include "spooner.hpp"

namespace vitch::safety {

bool SafeCallRaw(void (*fn)(void*), void* ctx, unsigned long* outExceptionCode,
                 const char* moduleName, const char* label, int nextFaultCount) noexcept {
    __try {
        fn(ctx);
        return true;
    } __except (logger::RecordSehFault(moduleName, label, GetExceptionInformation(), nextFaultCount),
                EXCEPTION_EXECUTE_HANDLER) {
        if (outExceptionCode) *outExceptionCode = GetExceptionCode();
        return false;
    }
}

void ProbeCapabilities(VItchState& st) {
    auto& c = st.caps;
    c.probed = true;

    char buf[256] = {};
    if (getLayerName(buf, sizeof(buf)) > 0) c.layerName = buf;
    else c.layerName = "Unknown layer";

    buf[0] = '\0';
    if (getGameBuildName(buf, sizeof(buf)) > 0) c.gameBuild = buf;
    else c.gameBuild = "Unknown build";

    buf[0] = '\0';
    if (getHookBuild(buf, sizeof(buf)) > 0) c.hookBuild = buf;
    else c.hookBuild = "ViceHook";

    buf[0] = '\0';
    if (getPatterns(buf, sizeof(buf)) > 0) c.patternsSummary = buf;

    c.nativeCount = getNativeCount();
    c.hasSpawnVehicle  = getHookFeature("spawnVehicle") == 1;
    c.hasHandling      = getHookFeature("vehicleHandlingSet") == 1;
    c.hasPaint         = getHookFeature("vehiclePaintNearest") == 1;
    c.hasPlate         = getHookFeature("vehiclePlateSet") == 1;
    c.hasWeaponStats   = getHookFeature("weaponStatSet") == 1;
    c.hasRaycast       = getHookFeature("raycast") == 1;
    c.hasWorldToScreen = getHookFeature("worldToScreen") == 1;
    c.hasSaveGuard     = getHookFeature("holdPauseSave") == 1 || getHookFeature("holdGameSaves") == 1;
    c.hasSaveBackups   = getHookFeature("savesBackup") == 1;
    c.hasMoney         = getHookFeature("moneyAdd") == 1;

    char logBuf[512];
    std::snprintf(logBuf, sizeof(logBuf),
                  "VItch v%s ready | Layer: %s | Game: %s | Hook: %s | Natives: %d",
                  VITCH_VERSION_STR, c.layerName.c_str(), c.gameBuild.c_str(),
                  c.hookBuild.c_str(), c.nativeCount);
    modLog(logBuf);
    logLine(logBuf);
    logger::Log(logger::Level::Info, "PROBE", logBuf);
}

bool ComputeSaveRisk(const VItchState& st, std::string& outReason) {
    // Model swap is ALWAYS guarded even if SaveGuardMode == Off to prevent permanent save corruption.
    if (st.modelSwapped) {
        outReason = "VItch Save Guard: restore original character before saving";
        return true;
    }

    if (st.saveGuardMode == SaveGuardMode::Off) {
        outReason.clear();
        return false;
    }

    // States that genuinely risk broken saves (camera detached, no-clip/fly, player invisible)
    // are guarded in UnsafeOnly and Strict modes.
    if (st.vehFlyMode) {
        outReason = "VItch Save Guard: disable Vehicle Fly before saving";
        return true;
    }
    if (st.freecamActive) {
        outReason = "VItch Save Guard: exit Freecam before saving";
        return true;
    }
    if (st.dollyPlaying || st.orbitCamActive) {
        outReason = "VItch Save Guard: stop Director Camera before saving";
        return true;
    }
    if (st.noClip) {
        outReason = "VItch Save Guard: exit NoClip before saving";
        return true;
    }
    if (st.invisible) {
        outReason = "VItch Save Guard: disable Invisible before saving";
        return true;
    }

    if (st.saveGuardMode == SaveGuardMode::Strict) {
        const bool anyCheat = st.godMode || st.fastHealthRegen || st.infiniteStamina ||
                              st.neverWanted || st.policeIgnore || st.everyoneIgnore ||
                              st.alwaysCleanPlayer || st.noRagdoll || st.superJump ||
                              st.walkOnWater || st.infiniteConsumables ||
                              st.bigHeadMode || st.vehGodMode || st.vehAutoRepair ||
                              st.vehHornBoost || st.vehJump || st.vehLowGravity ||
                              st.vehEnginePower > 1.01f || st.infiniteAmmo ||
                              st.infiniteClip || st.zeroRecoil || st.gunMode != GunMode::Normal ||
                              st.oneShotKill || st.freezeClock || st.weatherLocked ||
                              st.sandboxBlackHole || st.sandboxVortex || st.sandboxRepulsor ||
                              st.sandboxSuperPunch || st.sandboxFreezeTraffic ||
                              st.sandboxStreetRiot || st.sandboxPedsFlee ||
                              st.sandboxGroundSlam || st.sandboxGravityInvert ||
                              st.sandboxCarRain || st.sandboxFireTrail || st.sandboxEarthquake ||
                              st.timeScale != 1.0f || st.moveSpeedMult != 1.0f ||
                              st.timecycleIdx != 0 || st.exposureActive ||
                              st.sunlightActive || st.snowOverrideActive ||
                              st.rainOverrideActive || st.windOverrideActive ||
                              st.wetnessOverrideActive || st.waveOverrideActive ||
                              st.thermalVision || st.ghostObserver;
        if (anyCheat) {
            outReason = "VItch Strict Guard: press F8 to clean before saving";
            return true;
        }
    }

    outReason.clear();
    return false;
}

void TickSaveGuard(VItchState& st) {
    // Auto-backup once per session before the first save-affecting mod activates.
    if (st.autoBackupBeforeMods && !st.sessionAutoBackedUp && st.caps.hasSaveBackups) {
        const bool anyModActive = st.modelSwapped || st.godMode || st.noClip || st.vehFlyMode ||
                                  st.freecamActive || st.dollyPlaying || st.orbitCamActive ||
                                  st.invisible || st.neverWanted || st.vehGodMode ||
                                  st.infiniteAmmo || st.oneShotKill || st.gunMode != GunMode::Normal ||
                                  st.sandboxBlackHole || st.sandboxVortex || st.sandboxRepulsor ||
                                  st.sandboxStreetRiot || st.sandboxCarRain || st.sandboxEarthquake;
        if (anyModActive) {
            st.sessionAutoBackedUp = true;
            if (savesBackup() >= 0) {
                showNotification("VItch: Auto-backup saved before mods");
                modLog("VItch: auto-backup created before first mod activation");
            }
        }
    }

    // Zero-allocation fast path when Off and already disarmed (modelSwapped ALWAYS stays guarded).
    if (st.saveGuardMode == SaveGuardMode::Off && !st.modelSwapped && !st.saveGuardEngaged) return;

    static ULONGLONG s_lastHoldRefreshMs = 0;
    static ULONGLONG s_lastEvalMs = 0;
    const ULONGLONG now = GetTickCount64();

    // Fast check before building any string.
    const bool quickUnsafe = st.modelSwapped || st.vehFlyMode || st.freecamActive ||
                             st.dollyPlaying || st.orbitCamActive || st.noClip || st.invisible;
    if (st.saveGuardMode == SaveGuardMode::UnsafeOnly && !quickUnsafe && !st.saveGuardEngaged) {
        return;
    }

    // Throttle steady-state evaluation to ~6 Hz (avoids per-frame string allocations when cheats are active).
    if ((quickUnsafe == st.saveGuardEngaged) && (now - s_lastEvalMs < 150ULL)) {
        return;
    }
    s_lastEvalMs = now;

    std::string reason;
    const bool risky = ComputeSaveRisk(st, reason);
    if (risky) {
        if (!st.saveGuardEngaged || (now - s_lastHoldRefreshMs) >= 400) {
            holdGameSaves(1200);
            holdPauseSave(1200, reason.c_str());
            s_lastHoldRefreshMs = now;
        }
        st.saveGuardEngaged = true;
        st.saveGuardReason = std::move(reason);
    } else if (st.saveGuardEngaged) {
        holdGameSaves(0);
        holdPauseSave(0, nullptr);
        st.saveGuardEngaged = false;
        st.saveGuardReason.clear();
        s_lastHoldRefreshMs = 0;
    }
}

void SanitizeAndRevertAll(VItchState& st, bool fromUnload) {
    // 1. Release input owner immediately so game controls are never stuck.
    if (st.inputOwnerId != 0) {
        inputOwnerPop(st.inputOwnerId);
        st.inputOwnerId = 0;
    }
    st.deckOpen = false;
    st.paletteOpen = false;

    // 1b. If player is currently model-swapped, restore the original protagonist FIRST!
    if (st.modelSwapped) {
        RunGuarded(ModuleId::Safety, "sanitize-restore-lead", [&] {
            garage_wardrobe::RestoreOriginalLead(st, true);
        });
    }

    // 2. Restore player & vehicle native modifications safely (no WAIT calls!).
    RunGuarded(ModuleId::Safety, "sanitize-player", [&] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (me.valid() && ENTITY::DOES_ENTITY_EXIST(me)) {
            ENTITY::SET_ENTITY_INVINCIBLE(me, FALSE);
            ENTITY::SET_ENTITY_VISIBLE(me, TRUE);
            ENTITY::FREEZE_ENTITY_POSITION(me, FALSE);
            ENTITY::SET_ENTITY_COLLISION(me, TRUE, TRUE, FALSE);
            PED::SET_PED_CAN_RAGDOLL(me, TRUE);
            PED::SET_PED_MOVE_RATE_OVERRIDE(me, 1.0f);
            PED::SET_PED_CAN_BE_KNOCKED_OFF_VEHICLE(me, 0);
            pedBoneTransformClear(me, 0);
            pedBoneRotationClear(me, 0);
            cameraViewModeSet(-1);
            PLAYER::SET_POLICE_IGNORE_PLAYER(me, FALSE);
            PLAYER::SET_EVERYONE_IGNORE_PLAYER(me, FALSE);
            PLAYER::SET_MAX_WANTED_LEVEL(5);
            MISC::VI_SET_WANTED_LEVEL_BLOCKED_BY_SCRIPT(me, FALSE);
            WEAPON::SET_PED_INFINITE_AMMO_CLIP(me, FALSE);
            WEAPON::VI_SET_PED_INFINITE_AMMO_ALL_WEAPONS(me, FALSE);

            const Vehicle car = PED::GET_VEHICLE_PED_IS_USING(me, FALSE);
            if (car.valid() && ENTITY::DOES_ENTITY_EXIST(car)) {
                ENTITY::SET_ENTITY_INVINCIBLE(car, FALSE);
                VEHICLE::SET_VEHICLE_TYRES_CAN_BURST(car, TRUE);
                VEHICLE::SET_VEHICLE_GRAVITY(car, TRUE);
                VEHICLE::SET_VEHICLE_DOORS_LOCKED(car, 1);
                VEHICLE::SET_VEHICLE_CHEAT_POWER_INCREASE(car, 1.0f);
                VEHICLE::MODIFY_VEHICLE_TOP_SPEED(car, 0.0f);
                VEHICLE::SET_VEHICLE_SIREN(car, FALSE);
                VEHICLE::SET_VEHICLE_HAS_MUTED_SIRENS(car, FALSE);
                vehicleSirenTraffic(car, FALSE);
            }
            if (st.vehAutoDriveActive || st.vehAutoCruise) {
                TASK::CLEAR_PED_TASKS(me, FALSE, FALSE);
            }
        }
    });

    // 3. Restore world & camera state.
    RunGuarded(ModuleId::Safety, "sanitize-world", [&] {
        MISC::SET_TIME_SCALE(1.0f);
        CLOCK::PAUSE_CLOCK(FALSE, FALSE);
        if (st.weatherLocked) {
            MISC::CLEAR_OVERRIDE_WEATHER();
            MISC::CLEAR_WEATHER_TYPE_PERSIST();
        }
        if (st.nightVision) {
            _UNNAMED::SET_NIGHTVISION(FALSE);
        }
        if (st.freecamActive && st.freecamHandle != 0) {
            CAM::RENDER_SCRIPT_CAMS(FALSE, FALSE, 0, TRUE, FALSE, 0);
            CAM::SET_CAM_ACTIVE(st.freecamHandle, FALSE);
            CAM::DESTROY_CAM(st.freecamHandle, FALSE);
            st.freecamHandle = 0;
        }
        vehicleHandlingReset(Vehicle{});
        weaponStatClear(0, nullptr);
        timecycleClear();
        timecycleVarClear(0);
        if (st.snowOverrideActive) {
            gameFieldSet(Entity{}, "weather.snow_level", 0.0);
        }
        if (st.radioStationHash != 0) {
            radioStationRemove(st.radioStationHash);
            st.radioStationHash = 0;
        }
        if (fromUnload) {
            for (uint32_t& oid : st.savedOutfits) {
                if (oid != 0) {
                    outfitRelease(oid);
                    oid = 0;
                }
            }
        }
        if (st.phoneShownLayer != 0) {
            phoneScreenShow(0);
            st.phoneShownLayer = 0;
        }
        for (int m : st.mapMarkers) {
            if (m != 0) mapMarkerRemove(m);
        }
        st.mapMarkers.clear();
    });

    // 4. Release VItch-spawned entities & bodyguard squad cleanly so the game engine
    //    can despawn them without leaving orphaned script handles in the world or save.
    RunGuarded(ModuleId::Safety, "sanitize-entities", [&] {
        for (Entity& e : st.spawnedEntities) {
            if (e.valid() && ENTITY::DOES_ENTITY_EXIST(e)) {
                Entity copy = e;
                ENTITY::SET_ENTITY_AS_NO_LONGER_NEEDED(reinterpret_cast<Any>(&copy));
            }
        }
        st.spawnedEntities.clear();
        for (Entity& p : st.squadPeds) {
            if (p.valid() && ENTITY::DOES_ENTITY_EXIST(p)) {
                Entity copy = p;
                ENTITY::SET_ENTITY_AS_NO_LONGER_NEEDED(reinterpret_cast<Any>(&copy));
            }
        }
        st.squadPeds.clear();
        st.escortVehicles.clear();
        features::CleanupGunFrozenEntities(st);
    });

    // 4b. Clean up all bounded sandbox, spooner, director & media state.
    garage_wardrobe::ResetAllBodyControls(st, true);
    if (fromUnload) {
        garage_wardrobe::ClearTransientAppearanceState(st, true);
    }
    sandbox::CleanupSandbox(st);
    spooner::CleanupSpooner(st, fromUnload);
    director::CleanupDirector(st);
    media_phone::CleanupMediaAndPhone(st, fromUnload);

    // 5. Reset toggle flags.
    st.rememberPendingRestore = false;
    st.rememberCancelled = true;
    st.godMode = false;
    st.fastHealthRegen = false;
    st.infiniteStamina = false;
    st.neverWanted = false;
    st.policeIgnore = false;
    st.everyoneIgnore = false;
    st.alwaysCleanPlayer = false;
    st.noRagdoll = false;
    st.invisible = false;
    st.noClip = false;
    st.superJump = false;
    st.superJumpExplosiveLanding = false;
    st.infiniteConsumables = false;
    st.alwaysShoeless = false;
    st.bigHeadMode = false;
    st.clearWantedFrames = 0;
    st.wantedRaiseTrack = 0;
    st.cameraViewLock = -1;
    st.moveSpeedMult = 1.0f;
    st.walkOnWater = false;

    st.vehGodMode = false;
    st.vehSeatbelt = false;
    st.vehAutoRepair = false;
    st.vehAlwaysClean = false;
    st.vehInfiniteFuel = false;
    st.vehBrakePowerMult = 1.0f;
    st.vehAutoFlip = false;
    st.vehHornBoost = false;
    st.vehJump = false;
    st.vehLowGravity = false;
    st.vehDoorsLocked = false;
    st.vehNoBurstTyres = false;
    st.vehSirenTraffic = false;
    st.vehAutoDriveActive = false;
    st.vehAutoCruise = false;
    st.vehFlyMode = false;
    st.vehNitrousEnabled = false;
    st.vehNitrousCharge = 100.0f;
    st.vehSirenMode = 0;
    st.vehLightsMode = 0;
    st.vehEnginePower = 1.0f;
    st.vehMassScale = 1.0f;
    st.vehTurnCap = 6.28f;
    st.vehLowSpeedTractionLoss = 0.70f;
    st.vehWheelMass = 19.0f;
    st.vehHandlingPresetIdx = 0;
    st.vehHandlingDirty = false;
    st.vehGrip = 1.0f;
    st.vehBrake = 0.45f;
    st.vehTopSpeedCap = 150.0f;
    st.vehSteerLock = 0.735f;
    st.vehTractionBias = 0.50f;
    st.vehBrakeBias = 0.58f;
    st.vehHandbrake = 0.50f;
    st.vehUpshift = 0.90f;

    st.infiniteAmmo = false;
    st.infiniteClip = false;
    st.zeroRecoil = false;
    st.gunMode = GunMode::Normal;
    st.oneShotKill = false;
    st.aimAssistEnabled = false;
    st.gravityHeldEntity = Entity{};

    st.freezeClock = false;
    st.timeScale = 1.0f;
    st.weatherLocked = false;
    st.randomWeatherEnabled = false;
    st.nightVision = false;
    st.timecycleIdx = 0;
    st.exposureActive = false;
    st.exposureValue = 0.0f;
    st.sunlightActive = false;
    st.sunlightMult = 1.0f;
    st.snowOverrideActive = false;
    st.snowLevel = 0.0f;
    st.ghostObserver = false;
    st.cleanRecordingMode = false;
    st.freecamActive = false;
    st.espVehicles = false;
    st.espPeds = false;
    st.showCrosshairInspector = false;

    // 6. Release save holds now that game state is 100% clean.
    if (st.saveGuardEngaged) {
        holdGameSaves(0);
        holdPauseSave(0, nullptr);
        st.saveGuardEngaged = false;
        st.saveGuardReason.clear();
    }

    modLog(fromUnload ? "VItch: unload cleanup completed cleanly"
                      : "VItch: all cheats reverted; game state clean for saving");
    if (!fromUnload) {
        showNotification("VItch: all cheats cleared — safe to save");
    }
}

void ResetModuleFaults(VItchState& st) {
    for (auto& mf : st.moduleFaults) {
        mf.faults = 0;
        mf.disabled = false;
        mf.lastCode = 0;
    }
    showNotification("VItch: module fault counters reset");
}

void TriggerSaveBackup(VItchState& st) {
    const int ok = savesBackup();
    RefreshSaveBackupStatus(st);
    if (ok) {
        showNotification("VItch: save backup started");
        modLog("VItch: user triggered save backup via ViceHook");
    } else {
        showNotification("VItch: save backup unavailable (see Safety tab)");
    }
}

void RefreshSaveBackupStatus(VItchState& st) {
    st.lastSaveState = savesState();
    char info[512] = {};
    savesInfo(info, sizeof(info));
    switch (st.lastSaveState) {
        case VH_SAVES_OFF:       st.saveBackupSummary = "Off (save folder not detected)"; break;
        case VH_SAVES_IDLE:      st.saveBackupSummary = "Ready (ViceHook auto-backups active)"; break;
        case VH_SAVES_BUSY:      st.saveBackupSummary = "Backing up saves..."; break;
        case VH_SAVES_PENDING:   st.saveBackupSummary = "Restore queued for next launch"; break;
        case VH_SAVES_FINISHING: st.saveBackupSummary = "Finishing previous restore"; break;
        case VH_SAVES_ASKING:    st.saveBackupSummary = "Restore needs confirmation"; break;
        default:                 st.saveBackupSummary = "Unknown"; break;
    }
    if (info[0]) {
        // Append the 3rd status line from savesInfo if non-empty.
        int nl = 0;
        const char* third = nullptr;
        for (const char* p = info; *p; ++p) {
            if (*p == '\n') {
                ++nl;
                if (nl == 2) { third = p + 1; break; }
            }
        }
        if (third && *third && *third != '\r' && *third != '\n') {
            std::string tail(third);
            while (!tail.empty() && (tail.back() == '\r' || tail.back() == '\n')) tail.pop_back();
            if (!tail.empty()) {
                st.saveBackupSummary += " | " + tail;
            }
        }
    }
}

}  // namespace vitch::safety
