#include "features.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include <xinput.h>

#include "bridge.hpp"
#include "catalog.hpp"
#include "director.hpp"
#include "garage_wardrobe.hpp"
#include "media_phone.hpp"
#include "safety.hpp"
#include "sandbox.hpp"
#include "spooner.hpp"

namespace vitch::features {

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kDegToRad = kPi / 180.0f;
constexpr float kRadToDeg = 180.0f / kPi;
constexpr size_t kMaxOwnedEntities = 32;

// Convert pitch/yaw (degrees, RAGE rotation order) to unit forward & right vectors.
void CamAnglesToVectors(float pitchDeg, float yawDeg, Vector3& forward, Vector3& right) {
    const float p = pitchDeg * kDegToRad;
    const float y = yawDeg * kDegToRad;
    const float cp = std::cos(p);
    forward.x = -std::sin(y) * cp;
    forward.y =  std::cos(y) * cp;
    forward.z =  std::sin(p);
    forward._w = 0.0f;

    right.x = std::cos(y);
    right.y = std::sin(y);
    right.z = 0.0f;
    right._w = 0.0f;
}

bool ProbeGroundZ(float x, float y, float startZ, float& outZ) {
    // CRITICAL GTA VI VM rule (script-vm.md): out-buffers MUST be 16-byte aligned!
    alignas(16) float zBuf[4] = {};
    alignas(16) float nBuf[4] = {};

    auto validZ = [](float z) noexcept {
        return std::isfinite(z) && z > -90.0f && z < 1500.0f;
    };

    static constexpr float kProbeHeights[] = {100.0f, 250.0f, 500.0f, 40.0f, 12.0f, 800.0f};
    if (startZ > -50.0f && startZ < 1000.0f) {
        if (MISC::GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD(Vector3{x, y, startZ + 25.0f, 0.0f},
                                                       reinterpret_cast<Any>(zBuf),
                                                       reinterpret_cast<Any>(nBuf)) && validZ(zBuf[0])) {
            outZ = zBuf[0];
            return true;
        }
    }
    for (float h : kProbeHeights) {
        if (MISC::GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD(Vector3{x, y, h, 0.0f},
                                                       reinterpret_cast<Any>(zBuf),
                                                       reinterpret_cast<Any>(nBuf)) && validZ(zBuf[0])) {
            outZ = zBuf[0];
            return true;
        }
    }

    // Fallback: downward raycast via ViceHook helper.
    const Vector3 from{x, y, 500.0f, 0.0f};
    const Vector3 to{x, y, -100.0f, 0.0f};
    VhRayHit hit{};
    if (raycast(&from, &to, VH_RAY_ALL, Entity{}, VH_RAY_GLASS_STOPS, &hit) == 1 && validZ(hit.pos.z)) {
        outZ = hit.pos.z;
        return true;
    }
    return false;
}

struct WarpSettleState {
    bool streaming = false;
    bool graceActive = false;
    Entity subject{};
    float x = 0.0f;
    float y = 0.0f;
    float hintZ = 20.0f;
    float heading = 0.0f;
    bool hasHeading = false;
    ULONGLONG startMs = 0;
    ULONGLONG graceUntilMs = 0;
};
WarpSettleState g_warpSettle{};

void TickWarpSettle(VItchState& st, ULONGLONG now) {
    const Ped me = PLAYER::PLAYER_PED_ID();
    if (g_warpSettle.streaming) {
        Entity subj = g_warpSettle.subject;
        if (!subj.valid() || !ENTITY::DOES_ENTITY_EXIST(subj)) subj = me;
        if (!subj.valid()) {
            g_warpSettle.streaming = false;
            g_warpSettle.graceActive = false;
            return;
        }

        STREAMING::REQUEST_COLLISION_AT_COORD(Vector3{g_warpSettle.x, g_warpSettle.y, g_warpSettle.hintZ, 0.0f});
        float gz = 0.0f;
        const bool found = ProbeGroundZ(g_warpSettle.x, g_warpSettle.y, g_warpSettle.hintZ, gz);
        const bool timedOut = (now - g_warpSettle.startMs) >= 2500;

        if (found || timedOut) {
            if (found) {
                ENTITY::SET_ENTITY_COORDS_NO_OFFSET(subj, Vector3{g_warpSettle.x, g_warpSettle.y, gz + 1.0f, 0.0f},
                                                    FALSE, FALSE, FALSE, 0.0f);
                if (g_warpSettle.hasHeading) {
                    ENTITY::SET_ENTITY_HEADING(subj, g_warpSettle.heading);
                }
            }
            ENTITY::SET_ENTITY_VELOCITY(subj, Vector3{0.0f, 0.0f, 0.0f, 0.0f});
            ENTITY::FREEZE_ENTITY_POSITION(subj, FALSE);
            g_warpSettle.streaming = false;
            g_warpSettle.graceActive = true;
            g_warpSettle.graceUntilMs = now + 1800;
        }
        return;
    }

    if (g_warpSettle.graceActive && now >= g_warpSettle.graceUntilMs) {
        g_warpSettle.graceActive = false;
        if (!st.godMode && me.valid() && ENTITY::DOES_ENTITY_EXIST(me)) {
            ENTITY::SET_ENTITY_INVINCIBLE(me, FALSE);
        }
    }
}

void PruneTrackedEntities(VItchState& st) {
    auto it = std::remove_if(st.spawnedEntities.begin(), st.spawnedEntities.end(), [](const Entity& e) {
        return !e.valid() || !ENTITY::DOES_ENTITY_EXIST(e);
    });
    st.spawnedEntities.erase(it, st.spawnedEntities.end());

    // Enforce pool hygiene: never approach GTA VI's 98-vehicle / 120-ped script cap.
    while (st.spawnedEntities.size() > kMaxOwnedEntities) {
        Entity oldest = st.spawnedEntities.front();
        st.spawnedEntities.erase(st.spawnedEntities.begin());
        if (oldest.valid() && ENTITY::DOES_ENTITY_EXIST(oldest)) {
            ENTITY::SET_ENTITY_AS_NO_LONGER_NEEDED(reinterpret_cast<Any>(&oldest));
        }
    }
}

// Module-level previous-toggle trackers so TickAll skips SEH frames completely when idle.
bool g_prevGodMode = false;
bool g_prevInvisible = false;
bool g_prevNeverWanted = false;
bool g_prevPoliceIgnore = false;
bool g_prevEveryoneIgnore = false;
bool g_prevNoRagdoll = false;
bool g_prevMoveOverride = false;
bool g_wasJumping = false;
bool g_wasSuperAirborne = false;
ULONGLONG g_lastSuperJumpMs = 0;
ULONGLONG g_lastRegenMs = 0;
ULONGLONG g_lastConsumableMs = 0;
ULONGLONG g_lastNoClipStepMs = 0;
ULONGLONG g_lastAlwaysShoelessMs = 0;

bool g_prevSeatbelt = false;
bool g_prevVehGod = false;
bool g_prevNoBurst = false;
bool g_prevLowGrav = false;
bool g_prevDoorsLocked = false;
bool g_prevSirenTraffic = false;
bool g_prevEnginePower = false;
bool g_wasVehJumpKey = false;
ULONGLONG g_lastAutoRepairMs = 0;
ULONGLONG g_lastVehJumpMs = 0;
ULONGLONG g_lastAutoDriveCheckMs = 0;
ULONGLONG g_lastAimAssistMs = 0;

bool g_prevInfAmmo = false;
bool g_prevInfClip = false;
uint32_t g_lastZeroRecoilWeapon = 0;
ULONGLONG g_lastSpecialShotMs = 0;

bool g_prevFreezeClock = false;
bool g_prevTimeScale = false;
bool g_prevVehFly = false;
int g_prevSirenMode = 0;
int g_prevLightsMode = 0;

void TickPlayer(VItchState& st, bool stickyTick) {
    const bool wantMove = std::fabs(st.moveSpeedMult - 1.0f) > 0.01f;
    const bool edgeChange = (st.godMode != g_prevGodMode) ||
                            (st.invisible != g_prevInvisible) ||
                            (st.neverWanted != g_prevNeverWanted) ||
                            (st.policeIgnore != g_prevPoliceIgnore) ||
                            (st.everyoneIgnore != g_prevEveryoneIgnore) ||
                            (st.noRagdoll != g_prevNoRagdoll) ||
                            (wantMove != g_prevMoveOverride);
    const bool perFrameNeeded = st.noClip || st.superJump || st.walkOnWater || wantMove || st.clearWantedFrames > 0 || edgeChange;
    if (!perFrameNeeded && !stickyTick) return;

    const Ped me = PLAYER::PLAYER_PED_ID();
    if (!me.valid() || !ENTITY::DOES_ENTITY_EXIST(me)) return;

    if (stickyTick || edgeChange) {
        if (st.godMode) {
            ENTITY::SET_ENTITY_INVINCIBLE(me, TRUE);
            g_prevGodMode = true;
        } else if (g_prevGodMode) {
            ENTITY::SET_ENTITY_INVINCIBLE(me, FALSE);
            g_prevGodMode = false;
        }

        if (st.fastHealthRegen && !st.godMode) {
            const ULONGLONG now = GetTickCount64();
            if (now - g_lastRegenMs >= 250) {
                g_lastRegenMs = now;
                const int hp = ENTITY::GET_ENTITY_HEALTH(me);
                const int maxHp = ENTITY::GET_ENTITY_MAX_HEALTH(me, FALSE);
                if (hp > 0 && maxHp > 0 && hp < maxHp) {
                    ENTITY::SET_ENTITY_HEALTH(me, std::min(maxHp, hp + 10), Entity{}, FALSE, FALSE);
                }
            }
        }

        if (st.invisible) {
            ENTITY::SET_ENTITY_VISIBLE(me, FALSE);
            g_prevInvisible = true;
        } else if (g_prevInvisible) {
            ENTITY::SET_ENTITY_VISIBLE(me, TRUE);
            g_prevInvisible = false;
        }

        if (st.infiniteStamina) {
            PED::_RESTORE_PED_STAMINA(me, 100.0f);
        }

        if (st.alwaysCleanPlayer) {
            PED::CLEAR_PED_BLOOD_DAMAGE(me);
            PED::CLEAR_PED_ENV_DIRT(me);
        }

        if (st.neverWanted) {
            PLAYER::SET_MAX_WANTED_LEVEL(0);
            MISC::VI_SET_WANTED_LEVEL_BLOCKED_BY_SCRIPT(me, TRUE);
            PLAYER::CLEAR_PLAYER_WANTED_LEVEL(me);
            PLAYER::VI_RAISE_PLAYER_WANTED_LEVEL(me, 0);
            g_prevNeverWanted = true;
        } else if (g_prevNeverWanted) {
            MISC::VI_SET_WANTED_LEVEL_BLOCKED_BY_SCRIPT(me, FALSE);
            PLAYER::SET_MAX_WANTED_LEVEL(5);
            g_prevNeverWanted = false;
        }

        if (st.policeIgnore) {
            PLAYER::SET_POLICE_IGNORE_PLAYER(me, TRUE);
            g_prevPoliceIgnore = true;
        } else if (g_prevPoliceIgnore) {
            PLAYER::SET_POLICE_IGNORE_PLAYER(me, FALSE);
            g_prevPoliceIgnore = false;
        }

        if (st.everyoneIgnore) {
            PLAYER::SET_EVERYONE_IGNORE_PLAYER(me, TRUE);
            g_prevEveryoneIgnore = true;
        } else if (g_prevEveryoneIgnore) {
            PLAYER::SET_EVERYONE_IGNORE_PLAYER(me, FALSE);
            g_prevEveryoneIgnore = false;
        }

        if (st.noRagdoll) {
            PED::SET_PED_CAN_RAGDOLL(me, FALSE);
            g_prevNoRagdoll = true;
        } else if (g_prevNoRagdoll) {
            PED::SET_PED_CAN_RAGDOLL(me, TRUE);
            g_prevNoRagdoll = false;
        }
    }

    // Super Jump (edge-triggered upward impulse + optional explosive landing)
    if (st.superJump && !st.noClip) {
        const bool jumping = PED::IS_PED_JUMPING(me) != FALSE;
        const bool falling = PED::IS_PED_FALLING(me) != FALSE;
        const ULONGLONG now = GetTickCount64();
        if (jumping && !g_wasJumping && (now - g_lastSuperJumpMs >= 450)) {
            g_lastSuperJumpMs = now;
            g_wasSuperAirborne = true;
            const Vector3 fwd = ENTITY::GET_ENTITY_FORWARD_VECTOR(me);
            const float up = std::clamp(st.superJumpPower, 1.0f, 6.0f) * 3.8f;
            const float fwdScale = std::clamp(st.superJumpForwardMult, 0.0f, 1.2f);
            ENTITY::APPLY_FORCE_TO_ENTITY_CENTER_OF_MASS(
                me, 1, Vector3{fwd.x * (up * fwdScale), fwd.y * (up * fwdScale), up, 0.0f},
                FALSE, FALSE, TRUE, TRUE);
        }
        if (g_wasSuperAirborne && !jumping && !falling && (now - g_lastSuperJumpMs >= 350)) {
            g_wasSuperAirborne = false;
            if (st.superJumpExplosiveLanding) {
                const Vector3 pos = ENTITY::GET_ENTITY_COORDS(me, FALSE);
                const bool wasInv = st.godMode;
                if (!wasInv) ENTITY::SET_ENTITY_INVINCIBLE(me, TRUE);
                FIRE::ADD_EXPLOSION(Vector3{pos.x, pos.y, pos.z - 0.8f, 0.0f}, 2, 0.85f, TRUE, FALSE, 0.45f);
                if (!wasInv) ENTITY::SET_ENTITY_INVINCIBLE(me, FALSE);
            }
        }
        g_wasJumping = jumping;
    } else {
        g_wasJumping = false;
        g_wasSuperAirborne = false;
    }

    // Phone Guard: auto-restore story lead before phone Contacts can crash while model-swapped
    if (stickyTick && st.modelSwapped && st.phoneGuardEnabled && phoneScreenOpen()) {
        garage_wardrobe::RestoreOriginalLead(st, false);
        showNotification("VItch Phone Guard: restored story character before phone opened");
    }

    // Infinite Consumables (Zombix, Adrenaline, etc. via ViceHook giveItem)
    if (stickyTick && st.infiniteConsumables && !st.modelSwapped) {
        const ULONGLONG now = GetTickCount64();
        if (now - g_lastConsumableMs >= 1500) {
            g_lastConsumableMs = now;
            static constexpr uint32_t kConsumables[] = {
                Joaat("item_consumable_zombix"),
                Joaat("item_consumable_adrenaline"),
                Joaat("item_consumable_cigarette"),
                Joaat("item_consumable_cigar"),
                Joaat("item_consumable_vape")
            };
            for (uint32_t itemKey : kConsumables) {
                const int cnt = itemCount(me, itemKey);
                if (cnt >= 0 && cnt < 3) {
                    giveItem(me, itemKey, 3 - cnt);
                }
            }
        }
    }

    // Always Shoeless (keeps footwear categories cleared)
    if (stickyTick && st.alwaysShoeless) {
        const ULONGLONG now = GetTickCount64();
        if (now - g_lastAlwaysShoelessMs >= 900) {
            g_lastAlwaysShoelessMs = now;
            static constexpr uint32_t kFootCats[] = {
                Joaat("shoes"), Joaat("boots"), Joaat("socks"), Joaat("footwear")
            };
            pedWornRemoveCategories(me, kFootCats, 4);
        }
    }

    if (st.clearWantedFrames > 0) {
        PLAYER::SET_MAX_WANTED_LEVEL(0);
        PLAYER::CLEAR_PLAYER_WANTED_LEVEL(me);
        PLAYER::VI_RAISE_PLAYER_WANTED_LEVEL(me, 0);
        --st.clearWantedFrames;
        if (st.clearWantedFrames == 0 && !st.neverWanted) {
            PLAYER::SET_MAX_WANTED_LEVEL(5);
        }
    }

    if (wantMove) {
        PED::SET_PED_MOVE_RATE_OVERRIDE(me, st.moveSpeedMult);
        g_prevMoveOverride = true;
    } else if (g_prevMoveOverride) {
        PED::SET_PED_MOVE_RATE_OVERRIDE(me, 1.0f);
        g_prevMoveOverride = false;
    }

    // Smooth camera-relative NoClip
    if (st.noClip) {
        Entity target = PED::GET_VEHICLE_PED_IS_USING(me, FALSE);
        if (!target.valid()) target = me;

        ENTITY::FREEZE_ENTITY_POSITION(target, TRUE);
        ENTITY::SET_ENTITY_COLLISION(target, FALSE, FALSE, FALSE);

        const Vector3 camRot = CAM::GET_GAMEPLAY_CAM_ROT(2);
        Vector3 fwd{}, right{};
        CamAnglesToVectors(camRot.x, camRot.z, fwd, right);

        float moveFwd = 0.0f;
        float moveRight = 0.0f;
        float moveUp = 0.0f;
        float speedMult = 1.0f;

        if (!st.deckOpen && !st.paletteOpen) {
            if (keyIsDown('W')) moveFwd += 1.0f;
            if (keyIsDown('S')) moveFwd -= 1.0f;
            if (keyIsDown('D')) moveRight += 1.0f;
            if (keyIsDown('A')) moveRight -= 1.0f;
            if (keyIsDown(VK_SPACE)) moveUp += 1.0f;
            if (keyIsDown(VK_CONTROL)) moveUp -= 1.0f;
            if (keyIsDown(VK_SHIFT)) speedMult = 3.0f;

            // Live NoClip speed adjust hotkeys (, / . or Num- / Num+)
            const ULONGLONG nowStep = GetTickCount64();
            if (nowStep - g_lastNoClipStepMs >= 160) {
                if (keyIsDown(VK_OEM_PERIOD) || keyIsDown(VK_ADD)) {
                    st.noClipSpeed = std::clamp(st.noClipSpeed + (st.noClipSpeed < 20.0f ? 2.0f : 6.0f), 4.0f, 120.0f);
                    g_lastNoClipStepMs = nowStep;
                } else if (keyIsDown(VK_OEM_COMMA) || keyIsDown(VK_SUBTRACT)) {
                    st.noClipSpeed = std::clamp(st.noClipSpeed - (st.noClipSpeed <= 20.0f ? 2.0f : 6.0f), 4.0f, 120.0f);
                    g_lastNoClipStepMs = nowStep;
                }
            }

            VhPad pad{};
            if (getPadState(&pad)) {
                auto normStick = [](SHORT v) -> float {
                    float f = static_cast<float>(v) / 32767.0f;
                    return (std::fabs(f) < 0.18f) ? 0.0f : f;
                };
                moveFwd += normStick(pad.thumbLY);
                moveRight += normStick(pad.thumbLX);
                if (pad.rightTrigger > 30) moveUp += static_cast<float>(pad.rightTrigger) / 255.0f;
                if (pad.leftTrigger > 30) moveUp -= static_cast<float>(pad.leftTrigger) / 255.0f;
                if (pad.buttons & XINPUT_GAMEPAD_LEFT_SHOULDER) speedMult = 3.0f;
            }
        }

        const float dt = std::clamp(MISC::GET_FRAME_TIME(), 0.001f, 0.1f);
        const float step = st.noClipSpeed * speedMult * dt;
        Vector3 pos = ENTITY::GET_ENTITY_COORDS(target, FALSE);
        pos.x += (fwd.x * moveFwd + right.x * moveRight) * step;
        pos.y += (fwd.y * moveFwd + right.y * moveRight) * step;
        pos.z += (fwd.z * moveFwd + moveUp) * step;

        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(target, pos, FALSE, FALSE, FALSE, 0.0f);
        ENTITY::SET_ENTITY_HEADING(target, camRot.z * kDegToRad);
    }

    // Walk on Water (on foot, zero cost when off)
    if (st.walkOnWater && !st.noClip) {
        const Vehicle inCar = PED::GET_VEHICLE_PED_IS_USING(me, FALSE);
        if (!inCar.valid()) {
            Vector3 pos = ENTITY::GET_ENTITY_COORDS(me, FALSE);
            alignas(16) float waterBuf[4] = {-1000.0f, 0.0f, 0.0f, 0.0f};
            if (WATER::GET_WATER_HEIGHT_NO_WAVES(pos, reinterpret_cast<Any>(waterBuf)) &&
                pos.z < waterBuf[0] + 1.05f && pos.z > waterBuf[0] - 3.5f) {
                pos.z = waterBuf[0] + 1.05f;
                ENTITY::SET_ENTITY_COORDS_NO_OFFSET(me, pos, FALSE, FALSE, FALSE, 0.0f);
            }
        }
    }
}

void TickVehicle(VItchState& st, bool stickyTick) {
    const bool wantPower = st.vehEnginePower > 1.01f;
    const bool edgeChange = (st.vehSeatbelt != g_prevSeatbelt) ||
                            (st.vehGodMode != g_prevVehGod) ||
                            (st.vehNoBurstTyres != g_prevNoBurst) ||
                            (st.vehLowGravity != g_prevLowGrav) ||
                            (st.vehDoorsLocked != g_prevDoorsLocked) ||
                            (st.vehSirenTraffic != g_prevSirenTraffic) ||
                            (st.vehFlyMode != g_prevVehFly) ||
                            (st.vehSirenMode != g_prevSirenMode) ||
                            (st.vehLightsMode != g_prevLightsMode) ||
                            (wantPower != g_prevEnginePower);
    if (!st.vehHornBoost && !st.vehJump && !st.vehFlyMode && !st.vehNitrousEnabled && !edgeChange && !stickyTick) return;

    const Ped me = PLAYER::PLAYER_PED_ID();
    if (!me.valid() || !ENTITY::DOES_ENTITY_EXIST(me)) return;

    if (stickyTick || edgeChange) {
        if (st.vehSeatbelt) {
            PED::SET_PED_CAN_BE_KNOCKED_OFF_VEHICLE(me, 1);
            g_prevSeatbelt = true;
        } else if (g_prevSeatbelt) {
            PED::SET_PED_CAN_BE_KNOCKED_OFF_VEHICLE(me, 0);
            g_prevSeatbelt = false;
        }
    }

    const Vehicle car = PED::GET_VEHICLE_PED_IS_USING(me, FALSE);
    if (!car.valid() || !ENTITY::DOES_ENTITY_EXIST(car)) {
        // Release engine power / top-speed boost on the car we just exited so it never leaks.
        if (st.lastBoostedVehicle.valid() && ENTITY::DOES_ENTITY_EXIST(st.lastBoostedVehicle)) {
            VEHICLE::SET_VEHICLE_CHEAT_POWER_INCREASE(st.lastBoostedVehicle, 1.0f);
            VEHICLE::MODIFY_VEHICLE_TOP_SPEED(st.lastBoostedVehicle, 0.0f);
            st.lastBoostedVehicle = Vehicle{};
            g_prevEnginePower = false;
        }
        st.lastVehSpeedMps = 0.0f;
        return;
    }

    // If user switched vehicles, clean boost off the previous vehicle and check per-model handling.
    if (st.lastBoostedVehicle.valid() && st.lastBoostedVehicle != car && ENTITY::DOES_ENTITY_EXIST(st.lastBoostedVehicle)) {
        VEHICLE::SET_VEHICLE_CHEAT_POWER_INCREASE(st.lastBoostedVehicle, 1.0f);
        VEHICLE::MODIFY_VEHICLE_TOP_SPEED(st.lastBoostedVehicle, 0.0f);
        st.lastBoostedVehicle = Vehicle{};
    }

    const float curSpeedMps = ENTITY::GET_ENTITY_SPEED(car);
    const Hash carModel = ENTITY::GET_ENTITY_MODEL(car);
    const bool isPlane = VEHICLE::IS_THIS_MODEL_A_PLANE(carModel) != FALSE;
    const bool isBoatOrAir = isPlane ||
                             (VEHICLE::IS_THIS_MODEL_A_BOAT(carModel) != FALSE) ||
                             (VEHICLE::IS_THIS_MODEL_A_HELI(carModel) != FALSE);

    if (stickyTick || edgeChange) {
        if (st.vehGodMode) {
            ENTITY::SET_ENTITY_INVINCIBLE(car, TRUE);
            g_prevVehGod = true;
        } else if (g_prevVehGod) {
            ENTITY::SET_ENTITY_INVINCIBLE(car, FALSE);
            g_prevVehGod = false;
        }

        if (st.vehNoBurstTyres) {
            VEHICLE::SET_VEHICLE_TYRES_CAN_BURST(car, FALSE);
            g_prevNoBurst = true;
        } else if (g_prevNoBurst) {
            VEHICLE::SET_VEHICLE_TYRES_CAN_BURST(car, TRUE);
            g_prevNoBurst = false;
        }

        if (st.vehLowGravity) {
            VEHICLE::SET_VEHICLE_GRAVITY(car, FALSE);
            g_prevLowGrav = true;
        } else if (g_prevLowGrav) {
            VEHICLE::SET_VEHICLE_GRAVITY(car, TRUE);
            g_prevLowGrav = false;
        }

        if (st.vehDoorsLocked) {
            VEHICLE::SET_VEHICLE_DOORS_LOCKED(car, 2);
            g_prevDoorsLocked = true;
        } else if (g_prevDoorsLocked) {
            VEHICLE::SET_VEHICLE_DOORS_LOCKED(car, 1);
            g_prevDoorsLocked = false;
        }

        // Release boost while braking in a plane (Kerosene #404)
        const bool planeBraking = isPlane && keyIsDown('S') && !st.deckOpen && !st.paletteOpen;
        if (wantPower && !planeBraking) {
            VEHICLE::SET_VEHICLE_CHEAT_POWER_INCREASE(car, st.vehEnginePower);
            VEHICLE::MODIFY_VEHICLE_TOP_SPEED(car, (st.vehEnginePower - 1.0f) * 8.0f);
            st.lastBoostedVehicle = car;
            g_prevEnginePower = true;
        } else if (g_prevEnginePower) {
            VEHICLE::SET_VEHICLE_CHEAT_POWER_INCREASE(car, 1.0f);
            VEHICLE::MODIFY_VEHICLE_TOP_SPEED(car, 0.0f);
            st.lastBoostedVehicle = Vehicle{};
            g_prevEnginePower = false;
        }

        // Smart Auto-Repair (v0.4.0 fix): GTA VI vehicle health is 0..1 (Kerosene #256), with 0..1000 fallback
        // plus sudden-impact speed-drop detection so healthy cars are NEVER repaired nonstop.
        if (st.vehAutoRepair) {
            const ULONGLONG now = GetTickCount64();
            if (now - g_lastAutoRepairMs >= 750) {
                const int hp = ENTITY::GET_ENTITY_HEALTH(car);
                const int maxHp = ENTITY::GET_ENTITY_MAX_HEALTH(car, FALSE);
                const float bodyHp = VEHICLE::GET_VEHICLE_BODY_HEALTH(car);
                const float engHp = VEHICLE::GET_VEHICLE_ENGINE_HEALTH(car);
                const bool bodyDamaged = (bodyHp <= 1.05f) ? (bodyHp < 0.985f) : (bodyHp < 985.0f);
                const bool engDamaged = (engHp <= 1.05f) ? (engHp < 0.985f) : (engHp < 985.0f);
                const bool entityDamaged = (maxHp > 10 && hp < maxHp - 5);
                const bool hardImpact = (st.lastVehSpeedMps > 12.0f && (st.lastVehSpeedMps - curSpeedMps) > 7.5f && curSpeedMps < 6.0f);
                if (bodyDamaged || engDamaged || entityDamaged || hardImpact) {
                    VEHICLE::SET_VEHICLE_FIXED(car);
                    VEHICLE::SET_VEHICLE_DIRT_LEVEL(car, 0.0f);
                    g_lastAutoRepairMs = now;
                }
            }
        }

        // Vehicle Always Clean (independent of Auto-Repair)
        if (st.vehAlwaysClean) {
            VEHICLE::SET_VEHICLE_DIRT_LEVEL(car, 0.0f);
            _UNNAMED::VI_RESET_VEHICLE_DIRT(car);
            GRAPHICS::WASH_DECALS_FROM_VEHICLE(car, 1.0f);
        }

        // Infinite Fuel
        if (st.vehInfiniteFuel) {
            _UNNAMED::VI_SET_VEHICLE_FUEL_FRACTION(car, 1.0f);
            VEHICLE::VI_SET_VEHICLE_MIN_FUEL_FRACTION(car, 1.0f);
        }

        if (st.vehAutoFlip && ENTITY::IS_ENTITY_UPSIDEDOWN(car)) {
            VEHICLE::SET_VEHICLE_ON_GROUND_PROPERLY(car, FALSE, 0, FALSE);
        }

        if (st.vehSirenTraffic) {
            vehicleSirenTraffic(car, TRUE);
            g_prevSirenTraffic = true;
        } else if (g_prevSirenTraffic) {
            vehicleSirenTraffic(car, FALSE);
            g_prevSirenTraffic = false;
        }

        if (st.vehSirenMode != g_prevSirenMode || (stickyTick && st.vehSirenMode > 0)) {
            if (st.vehSirenMode == 0) {
                VEHICLE::SET_VEHICLE_SIREN(car, FALSE);
                VEHICLE::SET_VEHICLE_HAS_MUTED_SIRENS(car, FALSE);
            } else if (st.vehSirenMode == 1) {
                VEHICLE::SET_VEHICLE_SIREN(car, TRUE);
                VEHICLE::SET_VEHICLE_HAS_MUTED_SIRENS(car, TRUE);
            } else {
                VEHICLE::SET_VEHICLE_SIREN(car, TRUE);
                VEHICLE::SET_VEHICLE_HAS_MUTED_SIRENS(car, FALSE);
            }
            g_prevSirenMode = st.vehSirenMode;
        }

        if (st.vehLightsMode != g_prevLightsMode || (stickyTick && st.vehLightsMode > 0)) {
            const int flag = (st.vehLightsMode == 1) ? 2 : (st.vehLightsMode == 2) ? 1 : 0;
            VEHICLE::SET_VEHICLE_LIGHTS(car, flag);
            g_prevLightsMode = st.vehLightsMode;
        }

        // Per-model handling auto-load or custom handling re-apply when swapping cars
        if (car != st.lastTunedVehicle) {
            if (st.usePerModelHandling) {
                if (const auto* saved = bridge::FindModelHandling(st, static_cast<uint64_t>(carModel))) {
                    st.vehGrip = saved->grip;
                    st.vehBrake = saved->brake;
                    st.vehTopSpeedCap = saved->speedCap;
                    st.vehSteerLock = saved->steerLock;
                    st.vehMassScale = saved->massScale;
                    ApplyCustomHandling(st);
                } else if (st.vehHandlingDirty) {
                    ApplyCustomHandling(st);
                }
            } else if (st.vehHandlingDirty) {
                ApplyCustomHandling(st);
            }
        }
    }

    st.lastVehSpeedMps = curSpeedMps;

    // Downforce Grip (when vehGrip > 1.05x on road vehicles, speed-scaled downward push)
    if (st.vehGrip > 1.05f && !isBoatOrAir && !st.vehFlyMode && !st.noClip &&
        curSpeedMps > 4.0f && VEHICLE::IS_VEHICLE_ON_ALL_WHEELS(car)) {
        const float dt = std::clamp(MISC::GET_FRAME_TIME(), 0.001f, 0.05f);
        const float spdFrac = std::min(curSpeedMps / 20.0f, 1.0f);
        const float extraG = (st.vehGrip - 1.0f) * 9.81f * spdFrac * dt;
        ENTITY::APPLY_FORCE_TO_ENTITY_CENTER_OF_MASS(
            car, 1, Vector3{0.0f, 0.0f, -extraG, 0.0f},
            FALSE, FALSE, TRUE, TRUE);
    }

    // Brake Power Multiplier (extra braking deceleration when S / LT held at speed)
    if (st.vehBrakePowerMult > 1.05f && !isBoatOrAir && !st.vehFlyMode && !st.deckOpen && !st.paletteOpen && curSpeedMps > 2.5f) {
        bool braking = keyIsDown('S') != FALSE;
        if (!braking) {
            VhPad pad{};
            if (getPadState(&pad) && pad.leftTrigger > 90) braking = true;
        }
        if (braking) {
            const float damp = (st.vehBrakePowerMult >= 5.0f) ? 0.65f : std::clamp(1.0f - (st.vehBrakePowerMult - 1.0f) * 0.055f, 0.72f, 0.96f);
            VEHICLE::SET_VEHICLE_FORWARD_SPEED(car, curSpeedMps * damp, FALSE);
        }
    }

    // Auto-Drive v2: player takeover on WASD / stick, arrival stop, waypoint re-route
    if (st.vehAutoDriveActive) {
        bool manualTakeover = false;
        if (!st.deckOpen && !st.paletteOpen) {
            if (keyIsDown('W') || keyIsDown('A') || keyIsDown('S') || keyIsDown('D')) {
                manualTakeover = true;
            } else {
                VhPad pad{};
                if (getPadState(&pad) &&
                    (std::abs(pad.thumbLX) > 12000 || pad.rightTrigger > 80 || pad.leftTrigger > 80)) {
                    manualTakeover = true;
                }
            }
        }
        if (manualTakeover) {
            StopAutoDrive(st);
        } else if (!st.vehAutoCruise && st.vehAutoDriveHasTarget) {
            const ULONGLONG nowAd = GetTickCount64();
            if (nowAd - g_lastAutoDriveCheckMs >= 400) {
                g_lastAutoDriveCheckMs = nowAd;
                const Vector3 curPos = ENTITY::GET_ENTITY_COORDS(car, FALSE);
                const float dx = st.vehAutoDriveTarget.x - curPos.x;
                const float dy = st.vehAutoDriveTarget.y - curPos.y;
                if ((dx * dx + dy * dy) < 225.0f) {  // Arrived within 15m
                    StopAutoDrive(st);
                    VEHICLE::SET_VEHICLE_FORWARD_SPEED(car, 0.0f, FALSE);
                    showNotification("VItch Auto-Drive: arrived at destination");
                } else if (HUD::IS_WAYPOINT_ACTIVE()) {
                    const Vector3 wp = MAP::_GET_WAYPOINT_COORDS();
                    const float wx = wp.x - st.vehAutoDriveTarget.x;
                    const float wy = wp.y - st.vehAutoDriveTarget.y;
                    if ((wx * wx + wy * wy) > 400.0f) {
                        st.vehAutoDriveTarget = wp;
                        const float spd = std::clamp(st.vehAutoDriveSpeedKmh, 30.0f, 200.0f) / 3.6f;
                        const int style = (st.vehAutoDriveStyleIdx == 0) ? 786603
                                        : (st.vehAutoDriveStyleIdx == 1) ? 786468 : 1074528293;
                        TASK::TASK_VEHICLE_DRIVE_TO_COORD(me, car, wp, spd, 0, carModel, style, 10.0f, 1.0f);
                    }
                }
            }
        }
    }

    // Vehicle Fly Mode (camera-directed hover/fly, KB + controller)
    if (st.vehFlyMode) {
        VEHICLE::SET_VEHICLE_GRAVITY(car, FALSE);
        g_prevVehFly = true;
        float moveFwd = 0.0f, moveRight = 0.0f, moveUp = 0.0f, mult = 1.0f;
        if (!st.deckOpen && !st.paletteOpen) {
            if (keyIsDown('W')) moveFwd += 1.0f;
            if (keyIsDown('S')) moveFwd -= 0.5f;
            if (keyIsDown('D')) moveRight += 0.7f;
            if (keyIsDown('A')) moveRight -= 0.7f;
            if (keyIsDown(VK_SPACE)) moveUp += 0.8f;
            if (keyIsDown(VK_CONTROL)) moveUp -= 0.8f;
            if (keyIsDown(VK_SHIFT)) mult = 2.0f;
            VhPad pad{};
            if (getPadState(&pad)) {
                auto normStick = [](SHORT v) -> float {
                    float f = static_cast<float>(v) / 32767.0f;
                    return (std::fabs(f) < 0.18f) ? 0.0f : f;
                };
                moveFwd += normStick(pad.thumbLY);
                moveRight += normStick(pad.thumbLX) * 0.7f;
                if (pad.rightTrigger > 30) moveUp += static_cast<float>(pad.rightTrigger) / 255.0f;
                if (pad.leftTrigger > 30) moveUp -= static_cast<float>(pad.leftTrigger) / 255.0f;
                if (pad.buttons & XINPUT_GAMEPAD_LEFT_SHOULDER) mult = 2.0f;
            }
        }
        const Vector3 camRot = CAM::GET_GAMEPLAY_CAM_ROT(2);
        Vector3 fwd{}, right{};
        CamAnglesToVectors(camRot.x, camRot.z, fwd, right);
        const float spd = std::clamp(st.vehFlySpeed, 10.0f, 120.0f) * mult;
        const Vector3 vel{
            (fwd.x * moveFwd + right.x * moveRight) * spd,
            (fwd.y * moveFwd + right.y * moveRight) * spd,
            (fwd.z * moveFwd + moveUp) * spd,
            0.0f
        };
        ENTITY::SET_ENTITY_VELOCITY(car, vel);
        ENTITY::SET_ENTITY_HEADING(car, camRot.z * kDegToRad);
    } else if (g_prevVehFly) {
        if (!st.vehLowGravity) VEHICLE::SET_VEHICLE_GRAVITY(car, TRUE);
        g_prevVehFly = false;
    }

    // True Nitrous Boost + Recharge (Shift / Pad RB)
    if (st.vehNitrousEnabled && !st.vehFlyMode) {
        bool nos = false;
        if (!st.deckOpen && !st.paletteOpen) {
            nos = keyIsDown(VK_LSHIFT) != FALSE;
            VhPad pad{};
            if (!nos && getPadState(&pad)) {
                nos = (pad.buttons & XINPUT_GAMEPAD_RIGHT_SHOULDER) != 0;
            }
        }
        const float dt = std::clamp(MISC::GET_FRAME_TIME(), 0.001f, 0.1f);
        if (nos && st.vehNitrousCharge > 1.0f) {
            st.vehNitrousCharge = std::max(0.0f, st.vehNitrousCharge - dt * 28.0f);
            const float cur = ENTITY::GET_ENTITY_SPEED(car);
            VEHICLE::SET_VEHICLE_FORWARD_SPEED(car, std::min(165.0f, cur + dt * 42.0f), FALSE);
        } else if (st.vehNitrousCharge < 100.0f) {
            st.vehNitrousCharge = std::min(100.0f, st.vehNitrousCharge + dt * 16.0f);
        }
    }

    if (st.vehHornBoost && !st.deckOpen && !st.paletteOpen) {
        bool horn = keyIsDown('E') != FALSE;
        VhPad pad{};
        if (!horn && getPadState(&pad)) {
            horn = (pad.buttons & XINPUT_GAMEPAD_LEFT_THUMB) != 0;
        }
        if (horn) {
            const float cur = ENTITY::GET_ENTITY_SPEED(car);
            VEHICLE::SET_VEHICLE_FORWARD_SPEED(car, std::min(155.0f, cur + 1.8f), FALSE);
        }
    }

    if (st.vehJump && !st.deckOpen && !st.paletteOpen) {
        bool jKey = keyIsDown(VK_SPACE) != FALSE;
        VhPad pad{};
        if (!jKey && getPadState(&pad)) {
            jKey = (pad.buttons & XINPUT_GAMEPAD_X) != 0;
        }
        const ULONGLONG now = GetTickCount64();
        if (jKey && !g_wasVehJumpKey && (now - g_lastVehJumpMs >= 550) &&
            VEHICLE::IS_VEHICLE_ON_ALL_WHEELS(car)) {
            g_lastVehJumpMs = now;
            ENTITY::APPLY_FORCE_TO_ENTITY_CENTER_OF_MASS(
                car, 1, Vector3{0.0f, 0.0f, std::clamp(st.vehJumpImpulse, 3.0f, 25.0f), 0.0f},
                FALSE, FALSE, TRUE, TRUE);
        }
        g_wasVehJumpKey = jKey;
    } else {
        g_wasVehJumpKey = false;
    }
}

void TickArsenal(VItchState& st, bool stickyTick) {
    const bool edgeChange = (st.infiniteAmmo != g_prevInfAmmo) || (st.infiniteClip != g_prevInfClip);
    const bool specialGun = (st.gunMode != GunMode::Normal) || st.oneShotKill || st.gravityHeldEntity.valid() || st.aimAssistEnabled;
    if (!edgeChange && !stickyTick && !specialGun) return;

    const Ped me = PLAYER::PLAYER_PED_ID();
    if (!me.valid() || !ENTITY::DOES_ENTITY_EXIST(me)) return;

    if (stickyTick || edgeChange) {
        if (st.infiniteAmmo) {
            WEAPON::VI_SET_PED_INFINITE_AMMO_ALL_WEAPONS(me, TRUE);
            g_prevInfAmmo = true;
        } else if (g_prevInfAmmo) {
            WEAPON::VI_SET_PED_INFINITE_AMMO_ALL_WEAPONS(me, FALSE);
            g_prevInfAmmo = false;
        }

        if (st.infiniteClip) {
            WEAPON::SET_PED_INFINITE_AMMO_CLIP(me, TRUE);
            g_prevInfClip = true;
        } else if (g_prevInfClip) {
            WEAPON::SET_PED_INFINITE_AMMO_CLIP(me, FALSE);
            g_prevInfClip = false;
        }

        if (st.zeroRecoil) {
            VhAmmo list[4] = {};
            const int n = pedAmmo(me, list, 4);
            if (n > 0 && list[0].weapon != 0 && list[0].weapon != g_lastZeroRecoilWeapon) {
                const uint32_t w = list[0].weapon;
                weaponStatSet(w, "accuracy_spread", 0.0f);
                weaponStatSet(w, "recoil_accuracy_max", 0.0f);
                weaponStatSet(w, "recoil_error_time", 0.0f);
                weaponStatSet(w, "recoil_recovery_rate", 100.0f);
                g_lastZeroRecoilWeapon = w;
            }
        } else {
            g_lastZeroRecoilWeapon = 0;
        }
    }

    // ---- Gravity Hold (Telekinesis while aiming; shoot to launch) ----
    if (st.gunMode == GunMode::GravityHold && !st.deckOpen && !st.paletteOpen) {
        const int pidx = PLAYER::GET_PLAYER_INDEX();
        if (PLAYER::IS_PLAYER_FREE_AIMING(pidx)) {
            const Vector3 camPos = CAM::GET_GAMEPLAY_CAM_COORD();
            const Vector3 camRot = CAM::GET_GAMEPLAY_CAM_ROT(2);
            Vector3 fwd{}, right{};
            CamAnglesToVectors(camRot.x, camRot.z, fwd, right);

            if (!st.gravityHeldEntity.valid() || !ENTITY::DOES_ENTITY_EXIST(st.gravityHeldEntity)) {
                st.gravityHeldEntity = Entity{};
                const Vector3 to{camPos.x + fwd.x * 80.0f, camPos.y + fwd.y * 80.0f, camPos.z + fwd.z * 80.0f, 0.0f};
                VhRayHit hit{};
                if (raycast(&camPos, &to, VH_RAY_ALL, me, VH_RAY_THROUGH_GLASS, &hit) == 1 &&
                    hit.entity.valid() && hit.entity != me && ENTITY::DOES_ENTITY_EXIST(hit.entity)) {
                    st.gravityHeldEntity = hit.entity;
                    const float dx = hit.pos.x - camPos.x;
                    const float dy = hit.pos.y - camPos.y;
                    const float dz = hit.pos.z - camPos.z;
                    st.gravityHoldDist = std::clamp(std::sqrt(dx * dx + dy * dy + dz * dz), 4.0f, 35.0f);
                }
            }

            if (st.gravityHeldEntity.valid() && ENTITY::DOES_ENTITY_EXIST(st.gravityHeldEntity)) {
                if (PED::IS_PED_SHOOTING(me)) {
                    ENTITY::SET_ENTITY_VELOCITY(
                        st.gravityHeldEntity,
                        Vector3{fwd.x * 55.0f, fwd.y * 55.0f, fwd.z * 55.0f + 8.0f, 0.0f});
                    st.gravityHeldEntity = Entity{};
                    g_lastSpecialShotMs = GetTickCount64();
                } else {
                    const Vector3 tgt{
                        camPos.x + fwd.x * st.gravityHoldDist,
                        camPos.y + fwd.y * st.gravityHoldDist,
                        camPos.z + fwd.z * st.gravityHoldDist,
                        0.0f
                    };
                    const Vector3 cur = ENTITY::GET_ENTITY_COORDS(st.gravityHeldEntity, FALSE);
                    ENTITY::SET_ENTITY_VELOCITY(
                        st.gravityHeldEntity,
                        Vector3{(tgt.x - cur.x) * 8.0f, (tgt.y - cur.y) * 8.0f, (tgt.z - cur.z) * 8.0f, 0.0f});
                }
            }
        } else if (st.gravityHeldEntity.valid()) {
            st.gravityHeldEntity = Entity{};
        }
    } else if (st.gravityHeldEntity.valid()) {
        st.gravityHeldEntity = Entity{};
    }

    // ---- On-Shot Tactical Gun Modes & One-Shot Kill ----
    const bool needShotRay = (st.gunMode != GunMode::Normal && st.gunMode != GunMode::GravityHold) || st.oneShotKill;
    if (needShotRay && !st.deckOpen && !st.paletteOpen && PED::IS_PED_SHOOTING(me)) {
        const ULONGLONG now = GetTickCount64();
        if (now - g_lastSpecialShotMs >= 130) {
            g_lastSpecialShotMs = now;
            const Vector3 camPos = CAM::GET_GAMEPLAY_CAM_COORD();
            const Vector3 camRot = CAM::GET_GAMEPLAY_CAM_ROT(2);
            Vector3 fwd{}, right{};
            CamAnglesToVectors(camRot.x, camRot.z, fwd, right);
            const Vector3 to{
                camPos.x + fwd.x * 240.0f,
                camPos.y + fwd.y * 240.0f,
                camPos.z + fwd.z * 240.0f,
                0.0f
            };
            VhRayHit hit{};
            if (raycast(&camPos, &to, VH_RAY_ALL, me, VH_RAY_THROUGH_GLASS, &hit) == 1) {
                const bool validHitEnt = hit.entity.valid() && hit.entity != me && ENTITY::DOES_ENTITY_EXIST(hit.entity);

                if (st.oneShotKill && validHitEnt && ENTITY::IS_ENTITY_A_PED(hit.entity)) {
                    ENTITY::SET_ENTITY_HEALTH(hit.entity, 0, me, FALSE, FALSE);
                }

                switch (st.gunMode) {
                    case GunMode::Explosive:
                        FIRE::ADD_EXPLOSION(hit.pos, 2, 1.0f, TRUE, FALSE, 0.35f);
                        break;
                    case GunMode::Teleport:
                        SafeTeleportTo(st, Vector3{hit.pos.x, hit.pos.y, hit.pos.z + 1.0f, 0.0f},
                                       ENTITY::GET_ENTITY_HEADING(me), false, "Teleport Gun");
                        break;
                    case GunMode::Delete:
                        if (validHitEnt) {
                            char ownerBuf[64] = {};
                            if (entityOwnerGet(hit.entity, ownerBuf, sizeof(ownerBuf)) > 0 &&
                                std::strcmp(ownerBuf, "vitch") != 0) {
                                showNotification("VItch Safety: refused Delete Gun on another mod's entity");
                            } else {
                                Entity copy = hit.entity;
                                ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&copy));
                            }
                        }
                        break;
                    case GunMode::PushLaunch:
                        if (validHitEnt) {
                            ENTITY::APPLY_FORCE_TO_ENTITY_CENTER_OF_MASS(
                                hit.entity, 1,
                                Vector3{fwd.x * 38.0f, fwd.y * 38.0f, 16.0f, 0.0f},
                                FALSE, FALSE, TRUE, TRUE);
                        }
                        break;
                    case GunMode::Freeze:
                        if (validHitEnt) {
                            auto it = std::find(st.frozenGunEntities.begin(), st.frozenGunEntities.end(), hit.entity);
                            if (it != st.frozenGunEntities.end()) {
                                ENTITY::FREEZE_ENTITY_POSITION(hit.entity, FALSE);
                                st.frozenGunEntities.erase(it);
                            } else {
                                ENTITY::FREEZE_ENTITY_POSITION(hit.entity, TRUE);
                                if (st.frozenGunEntities.size() < 64) {
                                    st.frozenGunEntities.push_back(hit.entity);
                                }
                            }
                        }
                        break;
                    case GunMode::Ignite:
                        if (validHitEnt) {
                            FIRE::START_ENTITY_FIRE(hit.entity, 0.0f, 0, 0);
                        }
                        break;
                    case GunMode::VehicleGun: {
                        const Vector3 spPos{camPos.x + fwd.x * 6.5f, camPos.y + fwd.y * 6.5f, camPos.z + fwd.z * 6.5f, 0.0f};
                        const Vector3 launchVel{fwd.x * 65.0f, fwd.y * 65.0f, fwd.z * 65.0f + 4.0f, 0.0f};
                        const float hdg = (camRot.z) * kDegToRad;
                        QueueAction("veh-gun-spawn", [spPos, launchVel, hdg] {
                            auto& s = State();
                            Vehicle v{};
                            const uint64_t vehKey = s.favoriteVehicleKey != 0 ? s.favoriteVehicleKey : 0x4892BE1F9E76DE37ULL;
                            if (spawnVehicle(vehKey, spPos, hdg, &v) && v.valid()) {
                                entityOwnerSet(v, "vitch");
                                ENTITY::SET_ENTITY_VELOCITY(v, launchVel);
                                s.spawnedEntities.push_back(v);
                                PruneTrackedEntities(s);
                            }
                        }, true);
                        break;
                    }
                    case GunMode::RagdollGun:
                        if (validHitEnt && ENTITY::IS_ENTITY_A_PED(hit.entity)) {
                            PED::VI_REQUEST_PED_RAGDOLL(hit.entity, 0);
                            ENTITY::APPLY_FORCE_TO_ENTITY_CENTER_OF_MASS(
                                hit.entity, 1, Vector3{fwd.x * 16.0f, fwd.y * 16.0f, 5.0f, 0.0f},
                                FALSE, FALSE, TRUE, TRUE);
                        }
                        break;
                    default:
                        break;
                }
            }
        }
    }

    // ---- Aim Assist (soft/silent aim within screen FOV circle, credited to Kerosene #29) ----
    if (st.aimAssistEnabled && !st.deckOpen && !st.paletteOpen) {
        const int pidx = PLAYER::GET_PLAYER_INDEX();
        if (PLAYER::IS_PLAYER_FREE_AIMING(pidx) && PED::IS_PED_SHOOTING(me)) {
            const ULONGLONG nowAa = GetTickCount64();
            if (nowAa - g_lastAimAssistMs >= 110) {
                g_lastAimAssistMs = nowAa;
                const Vector3 myPos = ENTITY::GET_ENTITY_COORDS(me, FALSE);
                const Vehicle myCar = PED::GET_VEHICLE_PED_IS_USING(me, FALSE);
                Entity nearPeds[24] = {};
                const int n = worldGetNear(VH_WORLD_PEDS, &myPos, 110.0f, nearPeds, 24);
                Entity bestPed{};
                Vector3 bestBone{};
                float bestDistSq = st.aimAssistFov * st.aimAssistFov;

                for (int i = 0; i < n && i < 24; ++i) {
                    const Entity p = nearPeds[i];
                    if (!p.valid() || p == me || !ENTITY::DOES_ENTITY_EXIST(p)) continue;
                    if (PED::IS_PED_DEAD_OR_DYING(p, TRUE)) continue;
                    if (myCar.valid() && PED::GET_VEHICLE_PED_IS_USING(p, FALSE) == myCar) continue;
                    bool isSquad = false;
                    for (const Entity& g : st.squadPeds) {
                        if (g == p) { isSquad = true; break; }
                    }
                    if (isSquad) continue;
                    if (st.aimAssistFilter == 0 && !PED::IS_PED_IN_COMBAT(p, me)) continue;

                    const int boneTag = st.aimAssistHeadshot ? 21030 : 24818;  // SKEL_HEAD : SKEL_SPINE3
                    const Vector3 bp = PED::GET_PED_BONE_COORDS(p, boneTag, Vector3{0.0f, 0.0f, 0.0f, 0.0f});
                    float sx = 0.0f, sy = 0.0f;
                    if (!worldToScreen(&bp, &sx, &sy)) continue;
                    const float dx = sx - 0.5f;
                    const float dy = sy - 0.5f;
                    const float d2 = dx * dx + dy * dy;
                    if (d2 < bestDistSq) {
                        bestDistSq = d2;
                        bestPed = p;
                        bestBone = bp;
                    }
                }

                if (bestPed.valid()) {
                    const Vector3 camPos = CAM::GET_GAMEPLAY_CAM_COORD();
                    const Vector3 dir{bestBone.x - camPos.x, bestBone.y - camPos.y, bestBone.z - camPos.z, 0.0f};
                    const float len = std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z) + 0.001f;
                    const Vector3 from{bestBone.x - (dir.x / len) * 0.6f, bestBone.y - (dir.y / len) * 0.6f, bestBone.z - (dir.z / len) * 0.6f, 0.0f};
                    VhAmmo ammo[2] = {};
                    const uint32_t wHash = (pedAmmo(me, ammo, 2) > 0 && ammo[0].weapon != 0) ? ammo[0].weapon : Joaat("WEAPONSPEC_PISTOL_SERVICE_DEFAULT");
                    MISC::SHOOT_SINGLE_BULLET_BETWEEN_COORDS_IGNORE_ENTITY(
                        from, bestBone, st.oneShotKill ? 500 : 45, TRUE, wHash, me, TRUE, 180.0f, FALSE, me, myCar);
                }
            }
        }
    }
}

void TickWorld(VItchState& st, bool stickyTick) {
    const float effectiveScale = (st.freezeTimeInMenu && st.deckOpen) ? std::clamp(st.menuTimeScale, 0.05f, 1.0f) : st.timeScale;
    const bool wantTimeScale = std::fabs(effectiveScale - 1.0f) > 0.005f;
    if (stickyTick || (st.freezeClock != g_prevFreezeClock)) {
        if (st.freezeClock) {
            CLOCK::PAUSE_CLOCK(TRUE, FALSE);
            CLOCK::SET_CLOCK_TIME(st.frozenHour, st.frozenMinute, 0, FALSE);
            g_prevFreezeClock = true;
        } else if (g_prevFreezeClock) {
            CLOCK::PAUSE_CLOCK(FALSE, FALSE);
            g_prevFreezeClock = false;
        }
    }
    if (wantTimeScale) {
        MISC::SET_TIME_SCALE(effectiveScale);
        g_prevTimeScale = true;
    } else if (g_prevTimeScale) {
        MISC::SET_TIME_SCALE(1.0f);
        g_prevTimeScale = false;
    }
    // Random Weather cycle timer
    if (stickyTick && st.randomWeatherEnabled) {
        const ULONGLONG nowW = GetTickCount64();
        const ULONGLONG intervalMs = static_cast<ULONGLONG>(std::clamp(st.randomWeatherMinutes, 1, 30)) * 60000ULL;
        if (st.lastRandomWeatherMs == 0) {
            st.lastRandomWeatherMs = nowW;
        } else if (nowW - st.lastRandomWeatherMs >= intervalMs) {
            st.lastRandomWeatherMs = nowW;
            const auto& ws = catalog::Weathers();
            if (!ws.empty()) {
                const int nextIdx = static_cast<int>((nowW / 1000ULL) % ws.size());
                ApplyWeather(st, nextIdx, false);
            }
        }
    }
    // Auto-Skip Cutscenes
    if (st.skipCutscenes && AUDIO::VI_IS_CUTSCENE_ACTIVE()) {
        const uint32_t skipHash = Joaat("INPUT_SKIP_CUTSCENE");
        PAD::SET_CONTROL_VALUE_NEXT_FRAME(0, skipHash, 1.0f);
        PAD::SET_CONTROL_VALUE_NEXT_FRAME(2, skipHash, 1.0f);
    }
    if (stickyTick && st.exposureActive) {
        timecycleVarSet(Joaat("postfx_exposure"), st.exposureValue);
    }
    if (stickyTick && st.sunlightActive) {
        timecycleVarSet(Joaat("light_dir_mult"), st.sunlightMult);
    }
    if (stickyTick && st.snowOverrideActive) {
        gameFieldSet(Entity{}, "weather.snow_level", static_cast<double>(st.snowLevel));
    }
    if (st.pendingScreenshotId != 0) {
        const int state = captureScreenState(st.pendingScreenshotId);
        if (state == 1) {
            char msg[160];
            std::snprintf(msg, sizeof(msg), "VItch: saved clean screenshot %s", st.lastScreenshotPath.c_str());
            showNotification(msg);
            st.pendingScreenshotId = 0;
        } else if (state < 0) {
            showNotification("VItch: screenshot capture failed (swapchain unavailable)");
            st.pendingScreenshotId = 0;
        }
    }
}

void TickSquad(VItchState& st) {
    if (st.squadPeds.empty()) return;
    auto it = std::remove_if(st.squadPeds.begin(), st.squadPeds.end(), [](const Entity& p) {
        return !p.valid() || !ENTITY::DOES_ENTITY_EXIST(p);
    });
    st.squadPeds.erase(it, st.squadPeds.end());

    for (const Entity& p : st.squadPeds) {
        ENTITY::SET_ENTITY_INVINCIBLE(p, st.squadGodMode ? TRUE : FALSE);
    }
}

void TickFreecam(VItchState& st) {
    if (!st.freecamActive || st.freecamHandle == 0) return;

    const float dt = std::clamp(MISC::GET_FRAME_TIME(), 0.001f, 0.1f);
    float moveFwd = 0.0f;
    float moveRight = 0.0f;
    float moveUp = 0.0f;
    float speedMult = 1.0f;

    if (!st.deckOpen && !st.paletteOpen) {
        // Keyboard flight
        if (keyIsDown('W')) moveFwd += 1.0f;
        if (keyIsDown('S')) moveFwd -= 1.0f;
        if (keyIsDown('D')) moveRight += 1.0f;
        if (keyIsDown('A')) moveRight -= 1.0f;
        if (keyIsDown('E') || keyIsDown(VK_SPACE)) moveUp += 1.0f;
        if (keyIsDown('Q') || keyIsDown(VK_CONTROL)) moveUp -= 1.0f;
        if (keyIsDown(VK_SHIFT)) speedMult = 3.2f;
        if (keyIsDown(VK_MENU)) speedMult = 0.25f;

        // Arrow keys rotate camera smoothly when using keyboard
        const float rotSpeed = 95.0f * dt;
        if (keyIsDown(VK_LEFT))  st.freecamRot.z += rotSpeed;
        if (keyIsDown(VK_RIGHT)) st.freecamRot.z -= rotSpeed;
        if (keyIsDown(VK_UP))    st.freecamRot.x += rotSpeed;
        if (keyIsDown(VK_DOWN))  st.freecamRot.x -= rotSpeed;

        // Gamepad flight + look
        VhPad pad{};
        if (getPadState(&pad)) {
            auto norm = [](SHORT v) -> float {
                float f = static_cast<float>(v) / 32767.0f;
                return (std::fabs(f) < 0.16f) ? 0.0f : f;
            };
            moveFwd += norm(pad.thumbLY);
            moveRight += norm(pad.thumbLX);
            st.freecamRot.z -= norm(pad.thumbRX) * 140.0f * dt;
            st.freecamRot.x += norm(pad.thumbRY) * 105.0f * dt;
            if (pad.rightTrigger > 25) moveUp += static_cast<float>(pad.rightTrigger) / 255.0f;
            if (pad.leftTrigger > 25)  moveUp -= static_cast<float>(pad.leftTrigger) / 255.0f;
            if (pad.buttons & XINPUT_GAMEPAD_LEFT_SHOULDER) speedMult = 3.2f;
        }

        st.freecamRot.x = std::clamp(st.freecamRot.x, -85.0f, 85.0f);
    }

    Vector3 fwd{}, right{};
    CamAnglesToVectors(st.freecamRot.x, st.freecamRot.z, fwd, right);
    const float step = st.freecamSpeed * speedMult * dt;
    st.freecamPos.x += (fwd.x * moveFwd + right.x * moveRight) * step;
    st.freecamPos.y += (fwd.y * moveFwd + right.y * moveRight) * step;
    st.freecamPos.z += (fwd.z * moveFwd + moveUp) * step;

    CAM::SET_CAM_COORD(st.freecamHandle, st.freecamPos, FALSE);
    CAM::SET_CAM_ROT(st.freecamHandle, st.freecamRot, 2, FALSE);
    CAM::SET_CAM_FOV(st.freecamHandle, st.freecamFov);
}

}  // namespace

void TickAll(VItchState& st) {
    static ULONGLONG s_lastStickyMs = 0;
    const ULONGLONG now = GetTickCount64();
    const bool stickyTick = (now - s_lastStickyMs) >= 100;
    if (stickyTick) s_lastStickyMs = now;

    if (g_warpSettle.streaming || g_warpSettle.graceActive) {
        safety::RunGuarded(ModuleId::Warp, "tick-warp-settle", [&] { TickWarpSettle(st, now); });
    }

    const bool playerActive = st.godMode || g_prevGodMode ||
                              st.fastHealthRegen ||
                              st.invisible || g_prevInvisible ||
                              st.infiniteStamina ||
                              st.alwaysCleanPlayer ||
                              st.superJump ||
                              st.clearWantedFrames > 0 ||
                              st.neverWanted || g_prevNeverWanted ||
                              st.policeIgnore || g_prevPoliceIgnore ||
                              st.everyoneIgnore || g_prevEveryoneIgnore ||
                              st.noRagdoll || g_prevNoRagdoll ||
                              st.walkOnWater ||
                              st.infiniteConsumables ||
                              st.alwaysShoeless ||
                              (st.modelSwapped && st.phoneGuardEnabled) ||
                              std::fabs(st.moveSpeedMult - 1.0f) > 0.01f || g_prevMoveOverride ||
                              st.noClip;
    if (playerActive) {
        safety::RunGuarded(ModuleId::Player, "tick-player", [&] { TickPlayer(st, stickyTick); });
    }

    const bool vehActive = st.vehSeatbelt || g_prevSeatbelt ||
                           st.vehGodMode || g_prevVehGod ||
                           st.vehNoBurstTyres || g_prevNoBurst ||
                           st.vehLowGravity || g_prevLowGrav ||
                           st.vehDoorsLocked || g_prevDoorsLocked ||
                           st.vehAutoRepair || st.vehAlwaysClean || st.vehInfiniteFuel || st.vehAutoFlip ||
                           st.vehHornBoost || st.vehJump ||
                           st.vehFlyMode || g_prevVehFly ||
                           st.vehNitrousEnabled ||
                           st.vehAutoDriveActive ||
                           st.vehGrip > 1.05f || st.vehBrakePowerMult > 1.05f ||
                           st.vehSirenMode != 0 || g_prevSirenMode != 0 ||
                           st.vehLightsMode != 0 || g_prevLightsMode != 0 ||
                           st.vehEnginePower > 1.01f || g_prevEnginePower || st.lastBoostedVehicle.valid() ||
                           st.vehSirenTraffic || g_prevSirenTraffic ||
                           st.vehHandlingDirty || (st.usePerModelHandling && !st.modelHandlings.empty());
    if (vehActive) {
        safety::RunGuarded(ModuleId::Vehicle, "tick-vehicle", [&] { TickVehicle(st, stickyTick); });
    }

    if (st.infiniteAmmo || g_prevInfAmmo || st.infiniteClip || g_prevInfClip ||
        st.zeroRecoil || st.gunMode != GunMode::Normal || st.oneShotKill || st.gravityHeldEntity.valid() ||
        st.aimAssistEnabled) {
        safety::RunGuarded(ModuleId::Arsenal, "tick-arsenal", [&] { TickArsenal(st, stickyTick); });
    }

    if (st.freezeClock || g_prevFreezeClock ||
        std::fabs(st.timeScale - 1.0f) > 0.005f || g_prevTimeScale ||
        (st.freezeTimeInMenu && st.deckOpen) || st.randomWeatherEnabled || st.skipCutscenes ||
        st.exposureActive || st.sunlightActive || st.snowOverrideActive ||
        st.pendingScreenshotId != 0) {
        safety::RunGuarded(ModuleId::World, "tick-world", [&] { TickWorld(st, stickyTick); });
    }
    sandbox::TickSandbox(st, stickyTick);
    spooner::TickSpoonerCam(st);
    if (st.freecamActive) {
        safety::RunGuarded(ModuleId::Camera, "tick-freecam", [&] { TickFreecam(st); });
    }
    director::TickDirector(st);
    if (stickyTick && !st.squadPeds.empty()) {
        safety::RunGuarded(ModuleId::Squad, "tick-squad", [&] { TickSquad(st); });
    }
    media_phone::TickMediaAndPhone(st);
}

void UpdateTelemetry(VItchState& st) {
    safety::RunGuarded(ModuleId::Safety, "telemetry", [&] {
        auto& t = st.telemetry;
        const Ped me = PLAYER::PLAYER_PED_ID();
        t.validPlayer = me.valid() && ENTITY::DOES_ENTITY_EXIST(me);
        t.inVehicle = false;
        t.wheelspin = false;

        if (t.validPlayer) {
            t.pos = ENTITY::GET_ENTITY_COORDS(me, FALSE);
            t.headingDeg = ENTITY::GET_ENTITY_HEADING(me) * kRadToDeg;
            t.health = ENTITY::GET_ENTITY_HEALTH(me);
            t.maxHealth = ENTITY::GET_ENTITY_MAX_HEALTH(me, FALSE);
            if (t.maxHealth <= 0) t.maxHealth = 200;
            t.armor = std::max(0, static_cast<int>(PED::VI_GET_PED_VITAL(me, 1) + 0.5f));
            t.wantedLevel = PLAYER::GET_PLAYER_WANTED_LEVEL(me);

            const Vehicle car = PED::GET_VEHICLE_PED_IS_USING(me, FALSE);
            if (car.valid() && ENTITY::DOES_ENTITY_EXIST(car)) {
                t.inVehicle = true;
                const float spd = ENTITY::GET_ENTITY_SPEED(car);
                t.speedKmh = spd * 3.6f;

                // Pro Tachometer & wheelspin fields (active for in-game Speedometer OR Android Telemetry Cluster)
                if (st.showSpeedometer || st.companionConnected) {
                    VhWheel wheels[8] = {};
                    const int wCount = vehicleWheels(car, wheels, 8);
                    for (int i = 0; i < wCount && i < 8; ++i) {
                        const float ground = std::fabs(wheels[i].rotationSpeed * wheels[i].radius);
                        if (ground > spd + 5.0f) {
                            t.wheelspin = true;
                            break;
                        }
                    }

                    double engSpd = 0.0, redSpd = 0.0, curG = 1.0, firstG = 1.0;
                    if (gameFieldGet(car, "vehicle.engine.speed", &engSpd)) {
                        t.engineRpm = std::clamp(static_cast<int>(engSpd * 9.549 + 0.5), 0, 15000);
                    }
                    if (gameFieldGet(car, "vehicle.engine.redline_speed", &redSpd) && redSpd > 50.0) {
                        t.redlineRpm = std::clamp(static_cast<int>(redSpd * 9.549 + 0.5), 3000, 15000);
                    }
                    if (gameFieldGet(car, "vehicle.gearbox.current_gear", &curG)) {
                        t.currentGear = static_cast<int>(curG);
                    }
                    if (gameFieldGet(car, "vehicle.gearbox.first_forward_gear", &firstG)) {
                        t.firstForwardGear = static_cast<int>(firstG);
                    }
                }
            } else {
                t.speedKmh = ENTITY::GET_ENTITY_SPEED(me) * 3.6f;
            }
        }

        t.clockHour = CLOCK::GET_CLOCK_HOURS();
        t.clockMinute = CLOCK::GET_CLOCK_MINUTES();
        t.ownedEntities = static_cast<int>(st.spawnedEntities.size());

        // Crosshair laser raycast when inspector or freecam is active.
        t.hasHit = false;
        t.hitEntity = Entity{};
        t.hitOwner.clear();
        if (st.showCrosshairInspector || st.freecamActive) {
            const Vector3 camPos = st.freecamActive ? st.freecamPos : CAM::GET_GAMEPLAY_CAM_COORD();
            const Vector3 camRot = st.freecamActive ? st.freecamRot : CAM::GET_GAMEPLAY_CAM_ROT(2);
            Vector3 fwd{}, right{};
            CamAnglesToVectors(camRot.x, camRot.z, fwd, right);
            const Vector3 to{
                camPos.x + fwd.x * 220.0f,
                camPos.y + fwd.y * 220.0f,
                camPos.z + fwd.z * 220.0f,
                0.0f
            };
            VhRayHit hit{};
            if (raycast(&camPos, &to, VH_RAY_ALL, me, VH_RAY_THROUGH_GLASS, &hit) == 1) {
                t.hasHit = true;
                t.hitPos = hit.pos;
                const float dx = hit.pos.x - camPos.x;
                const float dy = hit.pos.y - camPos.y;
                const float dz = hit.pos.z - camPos.z;
                t.hitDist = std::sqrt(dx * dx + dy * dy + dz * dz);
                if (hit.entity.valid() && ENTITY::DOES_ENTITY_EXIST(hit.entity)) {
                    t.hitEntity = hit.entity;
                    t.hitModel = ENTITY::GET_ENTITY_MODEL(hit.entity);
                    t.hitHealth = ENTITY::GET_ENTITY_HEALTH(hit.entity);
                    t.hitSpeedKmh = ENTITY::GET_ENTITY_SPEED(hit.entity) * 3.6f;
                    char ownerBuf[65] = {};
                    if (entityOwnerGet(hit.entity, ownerBuf, sizeof(ownerBuf)) > 0) {
                        t.hitOwner = ownerBuf;
                    }
                }
            }
        }
    });
}

// ---- Player Actions --------------------------------------------------------

void HealAndRestorePlayer(VItchState&) {
    safety::RunGuarded(ModuleId::Player, "heal-player", [] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;
        int maxHp = ENTITY::GET_ENTITY_MAX_HEALTH(me, FALSE);
        if (maxHp <= 0) maxHp = 200;
        ENTITY::SET_ENTITY_HEALTH(me, maxHp, Entity{}, FALSE, FALSE);
        PED::_RESTORE_PED_STAMINA(me, 100.0f);
        PED::CLEAR_PED_BLOOD_DAMAGE(me);
        PED::CLEAR_PED_ENV_DIRT(me);
        showNotification("VItch: health & stamina restored");
    });
}

void GiveArmourVest(VItchState& st) {
    safety::RunGuarded(ModuleId::Player, "give-armour", [&] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;
        float maxA = PED::VI_GET_PED_VITAL_MAX(me, 1);
        if (maxA < 50.0f) maxA = 150.0f;
        PED::VI_SET_PED_VITAL(me, maxA, 1);
        st.telemetry.armor = static_cast<int>(maxA + 0.5f);
        char msg[64];
        std::snprintf(msg, sizeof(msg), "VItch: armour refilled (%d)", st.telemetry.armor);
        showNotification(msg);
    });
}

void FillConsumables(VItchState&) {
    QueueAction("fill-consumables", [] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;
        struct ConsSpec { uint32_t hash; int target; };
        static constexpr ConsSpec kSpecs[] = {
            {Joaat("item_consumable_zombix"), 5},
            {Joaat("item_consumable_adrenaline"), 3},
            {Joaat("item_consumable_cigarette"), 20},
            {Joaat("item_consumable_cigar"), 3},
            {Joaat("item_consumable_vape"), 3},
        };
        int added = 0;
        for (const auto& s : kSpecs) {
            const int cur = itemCount(me, s.hash);
            const int need = (cur >= 0 && cur < s.target) ? (s.target - cur) : (cur < 0 ? s.target : 0);
            if (need > 0 && giveItem(me, s.hash, need)) ++added;
        }
        char msg[80];
        std::snprintf(msg, sizeof(msg), "VItch: topped up %d consumable stacks", added);
        showNotification(msg);
    }, true);
}

void TriggerDashBoost(VItchState&) {
    safety::RunGuarded(ModuleId::Player, "dash-boost", [] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;
        const Vector3 camRot = CAM::GET_GAMEPLAY_CAM_ROT(2);
        Vector3 fwd{}, right{};
        CamAnglesToVectors(camRot.x, camRot.z, fwd, right);
        ENTITY::APPLY_FORCE_TO_ENTITY_CENTER_OF_MASS(
            me, 1, Vector3{fwd.x * 24.0f, fwd.y * 24.0f, 3.0f, 0.0f},
            FALSE, FALSE, TRUE, TRUE);
    });
}

void CleanPlayerNow(VItchState&) {
    safety::RunGuarded(ModuleId::Player, "clean-player", [] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;
        PED::CLEAR_PED_BLOOD_DAMAGE(me);
        PED::CLEAR_PED_ENV_DIRT(me);
        showNotification("VItch: player cleaned");
    });
}

void ClearWanted(VItchState& st) {
    st.wantedRaiseTrack = 0;
    st.clearWantedFrames = 15;
    safety::RunGuarded(ModuleId::Player, "clear-wanted", [] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;
        PLAYER::SET_MAX_WANTED_LEVEL(0);
        PLAYER::CLEAR_PLAYER_WANTED_LEVEL(me);
        PLAYER::VI_RAISE_PLAYER_WANTED_LEVEL(me, 0);
        // Also wipe post-chase police heat & profiling icons in one click (Kerosene #85 / #394)
        gameFieldSet(Entity{}, "police.heat_tier", 0.0);
        gameFieldSet(Entity{}, "police.known_look.appearance", 0.0);
        gameFieldSet(Entity{}, "police.known_look.clothing", 0.0);
        gameFieldSet(Entity{}, "police.known_look.vehicle", 0.0);
        showNotification("VItch: wanted level & police heat cleared");
    });
}

void RaiseWanted(VItchState& st) {
    st.neverWanted = false;
    st.clearWantedFrames = 0;
    safety::RunGuarded(ModuleId::Player, "raise-wanted", [&] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;
        PLAYER::SET_MAX_WANTED_LEVEL(5);
        MISC::VI_SET_WANTED_LEVEL_BLOCKED_BY_SCRIPT(me, FALSE);
        const int cur = std::max(PLAYER::GET_PLAYER_WANTED_LEVEL(me), st.wantedRaiseTrack);
        const int next = std::min(5, cur + 1);
        st.wantedRaiseTrack = next;
        PLAYER::VI_RAISE_PLAYER_WANTED_LEVEL(me, next);
        char msg[64];
        std::snprintf(msg, sizeof(msg), "VItch: wanted level -> %d", next);
        showNotification(msg);
    });
}

void AddWalletCash(VItchState& st, int amount) {
    safety::RunGuarded(ModuleId::Player, "add-cash", [&st, amount] {
        if (amount < 0) {
            RemoveWalletCash(st, -static_cast<int64_t>(amount));
            return;
        }
        if (moneyAdd(VH_MONEY_WALLET, amount)) {
            st.modAddedWallet += amount;
            bridge::SaveMoneyLedger(st);
            char msg[80];
            std::snprintf(msg, sizeof(msg), "VItch: wallet +$%d (mod ledger: $%lld)",
                          amount, static_cast<long long>(st.modAddedWallet));
            showNotification(msg);
        } else {
            showNotification("VItch: wallet update unavailable on this frame");
        }
    });
}

void RemoveWalletCash(VItchState& st, int64_t amount) {
    if (amount <= 0) return;
    safety::RunGuarded(ModuleId::Player, "remove-cash", [&st, amount] {
        const int64_t cur = moneyGet(VH_MONEY_WALLET);
        if (cur <= 0) {
            showNotification("VItch: wallet is already $0");
            return;
        }
        const int64_t take = std::min<int64_t>(amount, cur);
        if (take <= 0) return;
        if (moneyAdd(VH_MONEY_WALLET, -take)) {
            st.modAddedWallet = std::max<int64_t>(0, st.modAddedWallet - take);
            bridge::SaveMoneyLedger(st);
            char msg[96];
            std::snprintf(msg, sizeof(msg), "VItch: removed $%lld from wallet", static_cast<long long>(take));
            showNotification(msg);
        } else {
            showNotification("VItch: wallet removal unavailable on this frame");
        }
    });
}

void RemoveModAddedMoney(VItchState& st) {
    safety::RunGuarded(ModuleId::Player, "remove-mod-money", [&st] {
        int64_t removedWallet = 0;
        int64_t removedChecking = 0;

        if (st.modAddedWallet > 0) {
            const int64_t cur = moneyGet(VH_MONEY_WALLET);
            const int64_t take = (cur > 0) ? std::min<int64_t>(st.modAddedWallet, cur) : 0;
            if (take > 0 && moneyAdd(VH_MONEY_WALLET, -take)) {
                removedWallet = take;
                st.modAddedWallet = std::max<int64_t>(0, st.modAddedWallet - take);
            }
        }
        // Forward-compatible: attempt bank removal if ViceHook ever supports negative checking deltas.
        if (st.modAddedChecking > 0) {
            const int64_t curChk = moneyGet(VH_MONEY_CHECKING);
            const int64_t takeChk = (curChk > 0) ? std::min<int64_t>(st.modAddedChecking, curChk) : 0;
            if (takeChk > 0 && moneyAdd(VH_MONEY_CHECKING, -takeChk)) {
                removedChecking = takeChk;
                st.modAddedChecking = std::max<int64_t>(0, st.modAddedChecking - takeChk);
            }
        }

        bridge::SaveMoneyLedger(st);
        const int64_t totalRemoved = removedWallet + removedChecking;
        const int64_t bankLeft = st.modAddedChecking + st.modAddedStash;
        char msg[144];
        if (totalRemoved > 0 && bankLeft > 0) {
            std::snprintf(msg, sizeof(msg),
                          "VItch: removed $%lld mod cash (legit kept; $%lld in bank cannot be withdrawn via ViceHook yet)",
                          static_cast<long long>(totalRemoved), static_cast<long long>(bankLeft));
        } else if (totalRemoved > 0) {
            std::snprintf(msg, sizeof(msg),
                          "VItch: removed $%lld mod-added cash (legitimate money untouched)",
                          static_cast<long long>(totalRemoved));
        } else if (bankLeft > 0) {
            std::snprintf(msg, sizeof(msg),
                          "VItch: $0 mod cash in wallet ($%lld in BuckMe/Stash cannot be withdrawn via ViceHook yet)",
                          static_cast<long long>(bankLeft));
        } else {
            std::snprintf(msg, sizeof(msg), "VItch: no mod-added money on ledger");
        }
        showNotification(msg);
    });
}

void AddStoryCash250k(VItchState&) {
    QueueAction("story-cash", [] {
        if (addStoryCash()) {
            auto& s = State();
            s.modAddedWallet += 250000;
            bridge::SaveMoneyLedger(s);
            showNotification("VItch: +$250,000 story cash added");
        } else {
            showNotification("VItch: story cash unavailable on this build/frame");
        }
    }, true);
}

void DepositCheckingCash(VItchState&, int amount) {
    QueueAction("deposit-checking", [amount] {
        if (moneyAdd(VH_MONEY_CHECKING, amount)) {
            auto& s = State();
            if (amount > 0) {
                s.modAddedChecking += amount;
                bridge::SaveMoneyLedger(s);
            }
            char msg[80];
            std::snprintf(msg, sizeof(msg), "VItch: deposited $%d to BuckMe Checking", amount);
            showNotification(msg);
        } else {
            showNotification("VItch: checking deposit unavailable (unlock BuckMe in Ch.1)");
        }
    }, true);
}

void SaveOutfitSlot(VItchState& st, int slot) {
    if (slot < 0 || slot >= 3) return;
    safety::RunGuarded(ModuleId::Player, "save-outfit", [&st, slot] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;
        const uint32_t oid = outfitSave(me);
        if (oid == 0) {
            showNotification("VItch: could not snapshot outfit on this frame");
            return;
        }
        if (st.savedOutfits[slot] != 0) outfitRelease(st.savedOutfits[slot]);
        st.savedOutfits[slot] = oid;
        char msg[64];
        std::snprintf(msg, sizeof(msg), "VItch: saved current outfit to Slot %d", slot + 1);
        showNotification(msg);
    });
}

void ApplyOutfitSlot(VItchState& st, int slot) {
    if (slot < 0 || slot >= 3) return;
    const uint32_t oid = st.savedOutfits[slot];
    if (oid == 0) {
        showNotification("VItch: outfit slot is empty — save one first");
        return;
    }
    QueueAction("apply-outfit", [oid, slot] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;
        if (outfitApply(me, oid)) {
            char msg[64];
            std::snprintf(msg, sizeof(msg), "VItch: applied Outfit Slot %d", slot + 1);
            showNotification(msg);
        } else {
            showNotification("VItch: outfit apply unavailable on this build");
        }
    }, true);
}

namespace {

constexpr int BodyBoneTag(const char* upper) noexcept {
    uint32_t h = 0;
    for (const char* p = upper; *p; ++p) {
        h = (h << 4) + static_cast<uint8_t>(*p);
        const uint32_t g = h & 0xF0000000u;
        if (g != 0) h ^= (g >> 24);
        h &= ~g;
    }
    return static_cast<int>((h % 0xFE8Fu) + 0x170u);
}

static_assert(BodyBoneTag("SKEL_HEAD") == 0x5226, "SKEL_HEAD tag mismatch");
static_assert(BodyBoneTag("SKEL_PELVIS") == 0xDB88, "SKEL_PELVIS tag mismatch");
static_assert(BodyBoneTag("SKEL_SPINE_ROOT") == 0x2D31, "SKEL_SPINE_ROOT tag mismatch");

constexpr int kBodyPresetBones[] = {
    BodyBoneTag("SKEL_PELVIS"),
    BodyBoneTag("SKEL_SPINE_ROOT"),
    BodyBoneTag("SKEL_SPINE1"),
    BodyBoneTag("SKEL_SPINE2"),
    BodyBoneTag("SKEL_SPINE3"),
    BodyBoneTag("SKEL_L_UPPERARM"),
    BodyBoneTag("SKEL_R_UPPERARM"),
    BodyBoneTag("SKEL_L_FOREARM"),
    BodyBoneTag("SKEL_R_FOREARM"),
    BodyBoneTag("SKEL_L_THIGH"),
    BodyBoneTag("SKEL_R_THIGH"),
    BodyBoneTag("SKEL_L_CALF"),
    BodyBoneTag("SKEL_R_CALF"),
};

}  // namespace

void ApplyBodyPreset(VItchState& st, int presetIdx) {
    st.bodyPresetIdx = std::clamp(presetIdx, 0, 3);
    safety::RunGuarded(ModuleId::Player, "body-preset", [&st] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid() || !ENTITY::DOES_ENTITY_EXIST(me)) return;
        static constexpr const char* kNames[4] = {"Default", "Lean", "Athletic", "Heavy"};

        constexpr int kCount = static_cast<int>(sizeof(kBodyPresetBones) / sizeof(kBodyPresetBones[0]));
        VhBonePose batch[kCount] = {};

        // Preset 0 (Default): clear body preset bone transforms (leaving SKEL_HEAD alone if Big Head is ON)
        // and restore any modified pedBody baselines.
        if (st.bodyPresetIdx == 0) {
            for (int i = 0; i < kCount; ++i) {
                batch[i].tag = kBodyPresetBones[i];
                batch[i].flags = VH_BONE_CLEAR | VH_BONE_TRANSFORM;
            }
            pedBonesSet(me, batch, kCount, static_cast<int>(sizeof(VhBonePose)));
            garage_wardrobe::ResetAllBodyControls(st, true);
            showNotification("Body: Default");
            return;
        }

        // Clean, anatomically safe thickness scales per preset (length axis kept 1.0, head/face untouched).
        // Index order matches kBodyPresetBones:
        // 0:Pelvis, 1:SpineRoot, 2:Spine1, 3:Spine2, 4:Spine3, 5-6:UpperArm, 7-8:Forearm, 9-10:Thigh, 11-12:Calf
        static constexpr float kScales[3][kCount] = {
            // 1: Lean
            {0.91f, 0.91f, 0.90f, 0.92f, 0.93f, 0.92f, 0.92f, 0.94f, 0.94f, 0.90f, 0.90f, 0.93f, 0.93f},
            // 2: Athletic
            {0.97f, 0.96f, 0.94f, 1.05f, 1.11f, 1.12f, 1.12f, 1.07f, 1.07f, 1.06f, 1.06f, 1.05f, 1.05f},
            // 3: Heavy
            {1.20f, 1.22f, 1.22f, 1.18f, 1.16f, 1.14f, 1.14f, 1.10f, 1.10f, 1.18f, 1.18f, 1.12f, 1.12f},
        };

        const float* sc = kScales[st.bodyPresetIdx - 1];
        for (int i = 0; i < kCount; ++i) {
            batch[i].tag = kBodyPresetBones[i];
            batch[i].flags = VH_BONE_TRANSFORM;
            // Scale thickness axes symmetrically; keep bone length (X) at 1.0 so limbs never detach or stretch.
            batch[i].scale[0] = 1.0f;
            batch[i].scale[1] = sc[i];
            batch[i].scale[2] = sc[i];
        }
        const int done = pedBonesSet(me, batch, kCount, static_cast<int>(sizeof(VhBonePose)));
        char msg[64];
        if (done > 0) {
            std::snprintf(msg, sizeof(msg), "Body: %s", kNames[st.bodyPresetIdx]);
        } else {
            std::snprintf(msg, sizeof(msg), "Body preset unavailable");
        }
        showNotification(msg);
    });
}

void ToggleNoClip(VItchState& st, bool enable) {
    st.noClip = enable;
    if (!enable) {
        safety::RunGuarded(ModuleId::Player, "noclip-exit", [] {
            const Ped me = PLAYER::PLAYER_PED_ID();
            if (!me.valid()) return;
            Entity target = PED::GET_VEHICLE_PED_IS_USING(me, FALSE);
            if (!target.valid()) target = me;
            ENTITY::FREEZE_ENTITY_POSITION(target, FALSE);
            ENTITY::SET_ENTITY_COLLISION(target, TRUE, TRUE, FALSE);
        });
    }
    showNotification(enable ? "VItch: NoClip ON (Save Guard active)" : "VItch: NoClip OFF");
}

void ToggleBigHead(VItchState& st, bool enable) {
    st.bigHeadMode = enable;
    safety::RunGuarded(ModuleId::Player, "big-head", [&st, enable] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid() || !ENTITY::DOES_ENTITY_EXIST(me)) return;
        constexpr int kSkelHead = BodyBoneTag("SKEL_HEAD");
        if (enable) {
            pedBoneTransformSet(me, kSkelHead, 0.0f, 0.0f, 0.0f, 2.0f, 2.0f, 2.0f);
            showNotification("Big Head ON");
        } else {
            VhBonePose clr{};
            clr.tag = kSkelHead;
            clr.flags = VH_BONE_CLEAR | VH_BONE_TRANSFORM;
            pedBonesSet(me, &clr, 1, static_cast<int>(sizeof(VhBonePose)));
            pedBoneTransformClear(me, kSkelHead);
            showNotification("Big Head OFF");
        }
    });
}

void OnPlayerPedOrSaveChanged(VItchState& st, bool fromReload) {
    safety::RunGuarded(ModuleId::Player, "ped-or-save-change", [&st, fromReload] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (me.valid() && ENTITY::DOES_ENTITY_EXIST(me)) {
            // Clear any ViceHook bone transforms/rotations so Big Head or poses never bleed into a reloaded save.
            pedBoneTransformClear(me, 0);
            pedBoneRotationClear(me, 0);
        }
        st.bigHeadMode = false;
        st.poseActive = false;
        st.poseBoneRots.fill(0.0f);
        if (fromReload || (!st.modelSwapped && st.bodyBaselinePed != me)) {
            garage_wardrobe::ClearTransientAppearanceState(st, true);
        }
    });
}

void SetCameraViewLock(VItchState& st, int mode) {
    st.cameraViewLock = mode;
    safety::RunGuarded(ModuleId::Player, "cam-view-lock", [mode] {
        cameraViewModeSet(mode);
        const char* label = (mode == 0) ? "Third Person" : (mode == 2) ? "First Person" : "Auto (Game Default)";
        char msg[80];
        std::snprintf(msg, sizeof(msg), "VItch: camera view -> %s", label);
        showNotification(msg);
    });
}

void LaunchPlayerUp(VItchState&) {
    safety::RunGuarded(ModuleId::Player, "launch-up", [] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;
        ENTITY::APPLY_FORCE_TO_ENTITY_CENTER_OF_MASS(
            me, 1, Vector3{0.0f, 0.0f, 22.0f, 0.0f}, FALSE, FALSE, TRUE, TRUE);
    });
}

// ---- Vehicle Actions -------------------------------------------------------

bool SpawnVehicleByKey(VItchState& st, uint64_t modelKey, const char* displayName) {
    if (modelKey == 0) return false;
    const std::string nameCopy = displayName ? displayName : "vehicle";

    // Queue onto the top-level script fiber so spawnVehicle's internal scriptWait()
    // never runs inside a __try/__except block or mid-render clipBegin().
    QueueAction("spawn-vehicle", [&st, modelKey, nameCopy] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;

        PruneTrackedEntities(st);
        const float heading = ENTITY::GET_ENTITY_HEADING(me);
        const Vector3 pos = ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(me, Vector3{0.0f, 5.5f, 0.25f, 0.0f});

        Vehicle car{};
        if (!spawnVehicle(modelKey, pos, heading, &car) || !car.valid()) {
            char err[160];
            std::snprintf(err, sizeof(err), "VItch: spawn failed for %s (0x%016llX — see ViceHook.log)",
                          nameCopy.c_str(), static_cast<unsigned long long>(modelKey));
            showNotification(err);
            modLog(err);
            return;
        }

        // Plate MUST be set immediately after spawnVehicle returns!
        if (!st.customPlate.empty() && st.customPlate != "NONE") {
            vehiclePlateSet(car, st.customPlate.c_str());
        }

        safety::RunGuarded(ModuleId::Vehicle, "post-spawn-vehicle", [&] {
            if (st.vehDespawnPrev && st.lastSpawnedVehicle.valid() &&
                st.lastSpawnedVehicle != car && ENTITY::DOES_ENTITY_EXIST(st.lastSpawnedVehicle)) {
                Entity prevCopy = st.lastSpawnedVehicle;
                st.spawnedEntities.erase(
                    std::remove(st.spawnedEntities.begin(), st.spawnedEntities.end(), st.lastSpawnedVehicle),
                    st.spawnedEntities.end());
                ENTITY::SET_ENTITY_AS_MISSION_ENTITY(prevCopy, TRUE, TRUE);
                ENTITY::SET_ENTITY_VISIBLE(prevCopy, FALSE);
                ENTITY::SET_ENTITY_COLLISION(prevCopy, FALSE, FALSE, FALSE);
                ENTITY::SET_ENTITY_COORDS_NO_OFFSET(prevCopy, Vector3{0.0f, 0.0f, -500.0f, 0.0f},
                                                    FALSE, FALSE, FALSE, 0.0f);
                VEHICLE::DELETE_VEHICLE(reinterpret_cast<Any>(&prevCopy));
                if (ENTITY::DOES_ENTITY_EXIST(prevCopy)) {
                    ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&prevCopy));
                }
            }
            st.lastSpawnedVehicle = car;
            entityOwnerSet(car, "vitch");
            st.spawnedEntities.push_back(car);

            if (st.vehCleanOnSpawn) {
                VEHICLE::SET_VEHICLE_DIRT_LEVEL(car, 0.0f);
                _UNNAMED::VI_RESET_VEHICLE_DIRT(car);
            }
            if (st.vehUpgradeOnSpawn) {
                VEHICLE::SET_VEHICLE_TYRES_CAN_BURST(car, FALSE);
                _UNNAMED::VI_SET_VEHICLE_FUEL_FRACTION(car, 1.0f);
                VEHICLE::SET_VEHICLE_FIXED(car);
            }
            VEHICLE::SET_VEHICLE_ON_GROUND_PROPERLY(car, FALSE, 0, FALSE);
            VEHICLE::SET_VEHICLE_ENGINE_ON(car, TRUE, TRUE, FALSE);

            if (st.vehSpawnInside) {
                PED::SET_PED_INTO_VEHICLE(me, car, -1);
            }
        });

        char msg[128];
        std::snprintf(msg, sizeof(msg), "VItch: spawned %s", nameCopy.c_str());
        showNotification(msg);
        modLog(msg);
    }, true);
    return true;
}

bool SpawnVehicleByName(VItchState& st, const char* modelName) {
    if (!modelName || !*modelName) return false;
    // Check catalog first for exact match, else compute MurmurHash3 64-bit key directly.
    for (const auto& v : catalog::Vehicles()) {
        if (_stricmp(v.id.c_str(), modelName) == 0 || _stricmp(v.name.c_str(), modelName) == 0) {
            return SpawnVehicleByKey(st, v.key64, v.name.c_str());
        }
    }
    return SpawnVehicleByKey(st, ModelKey64(modelName), modelName);
}

void RepairAndCleanCurrentVehicle(VItchState&) {
    safety::RunGuarded(ModuleId::Vehicle, "repair-vehicle", [] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;
        const Vehicle car = PED::GET_VEHICLE_PED_IS_USING(me, FALSE);
        if (!car.valid()) {
            showNotification("VItch: get inside a vehicle first");
            return;
        }
        VEHICLE::SET_VEHICLE_FIXED(car);
        VEHICLE::SET_VEHICLE_DIRT_LEVEL(car, 0.0f);
        _UNNAMED::VI_RESET_VEHICLE_DIRT(car);
        GRAPHICS::WASH_DECALS_FROM_VEHICLE(car, 1.0f);
        _UNNAMED::VI_SET_VEHICLE_FUEL_FRACTION(car, 1.0f);
        VEHICLE::SET_VEHICLE_UNDRIVEABLE(car, FALSE);
        VEHICLE::SET_VEHICLE_ENGINE_ON(car, TRUE, TRUE, FALSE);
        showNotification("VItch: vehicle repaired, washed & refueled");
    });
}

void FlipCurrentVehicle(VItchState&) {
    safety::RunGuarded(ModuleId::Vehicle, "flip-vehicle", [] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;
        const Vehicle car = PED::GET_VEHICLE_PED_IS_USING(me, FALSE);
        if (!car.valid()) {
            showNotification("VItch: get inside a vehicle first");
            return;
        }
        VEHICLE::SET_VEHICLE_ON_GROUND_PROPERLY(car, FALSE, 0, FALSE);
        showNotification("VItch: vehicle set upright");
    });
}

void BoostCurrentVehicle(VItchState&, float addMetersPerSec) {
    safety::RunGuarded(ModuleId::Vehicle, "boost-vehicle", [addMetersPerSec] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;
        const Vehicle car = PED::GET_VEHICLE_PED_IS_USING(me, FALSE);
        if (!car.valid()) return;
        const float cur = ENTITY::GET_ENTITY_SPEED(car);
        VEHICLE::SET_VEHICLE_FORWARD_SPEED(car, std::min(160.0f, cur + addMetersPerSec), FALSE);
    });
}

void InstantStopVehicle(VItchState&) {
    safety::RunGuarded(ModuleId::Vehicle, "stop-vehicle", [] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;
        const Vehicle car = PED::GET_VEHICLE_PED_IS_USING(me, FALSE);
        if (!car.valid()) return;
        ENTITY::SET_ENTITY_VELOCITY(car, Vector3{0.0f, 0.0f, 0.0f, 0.0f});
        VEHICLE::SET_VEHICLE_FORWARD_SPEED(car, 0.0f, FALSE);
        showNotification("VItch: instant brake engaged");
    });
}

void SaveSelectedAsFavoriteVehicle(VItchState& st) {
    const auto& vehs = catalog::Vehicles();
    if (vehs.empty()) return;
    const int idx = std::clamp(st.selectedVehicleIdx, 0, static_cast<int>(vehs.size()) - 1);
    st.favoriteVehicleKey = vehs[static_cast<size_t>(idx)].key64;
    st.favoriteVehicleName = vehs[static_cast<size_t>(idx)].name;
    bridge::SaveConfig(st);
    char msg[96];
    std::snprintf(msg, sizeof(msg), "VItch: favorite vehicle set -> %s", st.favoriteVehicleName.c_str());
    showNotification(msg);
}

void SummonFavoriteVehicle(VItchState& st) {
    if (st.favoriteVehicleKey == 0) {
        showNotification("VItch: no favorite vehicle saved yet");
        return;
    }
    SpawnVehicleByKey(st, st.favoriteVehicleKey, st.favoriteVehicleName.c_str());
}

void ApplyPaintToCurrentVehicle(VItchState& st, uint32_t rgb, const char* paintName) {
    const int slot = std::clamp(st.vehPaintSlot, 1, 5);
    safety::RunGuarded(ModuleId::Vehicle, "paint-vehicle", [rgb, paintName, slot] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;
        const Vehicle car = PED::GET_VEHICLE_PED_IS_USING(me, FALSE);
        if (!car.valid()) {
            showNotification("VItch: get inside a vehicle to repaint");
            return;
        }
        if (vehiclePaintNearest(car, slot, rgb, nullptr, nullptr, nullptr)) {
            char msg[96];
            std::snprintf(msg, sizeof(msg), "VItch: painted slot %d -> %s", slot, paintName ? paintName : "custom");
            showNotification(msg);
        }
    });
}

void ApplyHandlingPreset(VItchState& st, int presetIdx) {
    const auto& presets = catalog::HandlingPresets();
    if (presetIdx < 0 || presetIdx >= static_cast<int>(presets.size())) return;
    st.vehHandlingPresetIdx = presetIdx;

    if (presetIdx == 0) {
        ResetCurrentVehicleHandling(st);
        return;
    }

    const auto& p = presets[static_cast<size_t>(presetIdx)];
    st.vehGrip = p.grip;
    st.vehBrake = p.brakeForce;
    st.vehTopSpeedCap = p.speedCap;
    st.vehSteerLock = p.steeringLock;
    st.vehMassScale = p.massScale;
    ApplyCustomHandling(st);

    char msg[96];
    std::snprintf(msg, sizeof(msg), "VItch: handling preset -> %s", p.name);
    showNotification(msg);
}

void ApplyCustomHandling(VItchState& st) {
    safety::RunGuarded(ModuleId::Vehicle, "apply-handling", [&] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        const Vehicle car = me.valid() ? PED::GET_VEHICLE_PED_IS_USING(me, FALSE) : Vehicle{};
        if (!car.valid()) return;

        vehicleHandlingSet(car, VH_HANDLING_GRIP, std::clamp(st.vehGrip, 0.1f, 9.5f));
        vehicleHandlingSet(car, VH_HANDLING_BRAKE_FORCE, std::clamp(st.vehBrake, 0.1f, 9.5f));
        vehicleHandlingSet(car, VH_HANDLING_SPEED_CAP, std::clamp(st.vehTopSpeedCap, 10.0f, 400.0f));
        vehicleHandlingSet(car, VH_HANDLING_STEERING_LOCK, std::clamp(st.vehSteerLock, 0.1f, 1.50f));
        vehicleHandlingSet(car, VH_HANDLING_TRACTION_BIAS, std::clamp(st.vehTractionBias, 0.05f, 0.95f));
        vehicleHandlingSet(car, VH_HANDLING_BRAKE_BIAS, std::clamp(st.vehBrakeBias, 0.05f, 0.95f));
        vehicleHandlingSet(car, VH_HANDLING_HANDBRAKE_FORCE, std::clamp(st.vehHandbrake, 0.1f, 9.5f));
        vehicleHandlingSet(car, VH_HANDLING_UPSHIFT, std::clamp(st.vehUpshift, 0.3f, 2.5f));
        vehicleHandlingSet(car, VH_HANDLING_TURN_CAP, std::clamp(st.vehTurnCap, 0.5f, 15.0f));
        vehicleHandlingSet(car, VH_HANDLING_LOW_SPEED_TRACTION_LOSS, std::clamp(st.vehLowSpeedTractionLoss, 0.1f, 9.0f));
        vehicleHandlingSet(car, VH_HANDLING_WHEEL_MASS, std::clamp(st.vehWheelMass, 5.0f, 250.0f));
        if (std::fabs(st.vehMassScale - 1.0f) > 0.01f) {
            float baseMass = 1500.0f;
            if (vehicleHandlingGet(car, VH_HANDLING_MASS, &baseMass) && baseMass > 10.0f) {
                vehicleHandlingSet(car, VH_HANDLING_MASS, baseMass * std::clamp(st.vehMassScale, 0.2f, 5.0f));
            }
        }
        st.vehHandlingDirty = true;
        st.lastTunedVehicle = car;
        if (st.usePerModelHandling) {
            bridge::UpsertModelHandling(st, static_cast<uint64_t>(ENTITY::GET_ENTITY_MODEL(car)));
        }
    });
}

void ResetCurrentVehicleHandling(VItchState& st) {
    safety::RunGuarded(ModuleId::Vehicle, "reset-handling", [&] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        const Vehicle car = me.valid() ? PED::GET_VEHICLE_PED_IS_USING(me, FALSE) : Vehicle{};
        vehicleHandlingReset(car);
        if (car.valid()) {
            VEHICLE::SET_VEHICLE_CHEAT_POWER_INCREASE(car, 1.0f);
            VEHICLE::MODIFY_VEHICLE_TOP_SPEED(car, 0.0f);
        }
        st.vehHandlingPresetIdx = 0;
        st.vehHandlingDirty = false;
        st.vehEnginePower = 1.0f;
        st.vehGrip = 1.0f;
        st.vehBrake = 0.45f;
        st.vehTopSpeedCap = 150.0f;
        st.vehSteerLock = 0.735f;
        st.vehTractionBias = 0.50f;
        st.vehBrakeBias = 0.58f;
        st.vehHandbrake = 0.50f;
        st.vehUpshift = 0.90f;
        st.vehMassScale = 1.0f;
        st.vehTurnCap = 6.28f;
        st.vehLowSpeedTractionLoss = 0.70f;
        st.vehWheelMass = 19.0f;
        showNotification("VItch: stock vehicle handling restored");
    });
}

void StartAutoDriveToWaypoint(VItchState& st) {
    safety::RunGuarded(ModuleId::Vehicle, "auto-drive", [&] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;
        const Vehicle car = PED::GET_VEHICLE_PED_IS_USING(me, FALSE);
        if (!car.valid()) {
            showNotification("VItch: get inside a vehicle for Auto-Drive");
            return;
        }
        if (!HUD::IS_WAYPOINT_ACTIVE()) {
            showNotification("VItch: place a map waypoint first");
            return;
        }
        const Vector3 wp = MAP::_GET_WAYPOINT_COORDS();
        const float speed = std::clamp(st.vehAutoDriveSpeedKmh, 30.0f, 200.0f) / 3.6f;
        // RAGE driving style flags: 786603 = normal obeying traffic, 786468 = fast/avoid, 1074528293 = reckless
        const int style = (st.vehAutoDriveStyleIdx == 0) ? 786603
                        : (st.vehAutoDriveStyleIdx == 1) ? 786468 : 1074528293;
        TASK::TASK_VEHICLE_DRIVE_TO_COORD(me, car, wp, speed, 0, ENTITY::GET_ENTITY_MODEL(car), style, 10.0f, 1.0f);
        st.vehAutoDriveActive = true;
        st.vehAutoCruise = false;
        st.vehAutoDriveTarget = wp;
        st.vehAutoDriveHasTarget = true;
        char msg[80];
        std::snprintf(msg, sizeof(msg), "VItch: Auto-Drive engaged (%.0f km/h)", st.vehAutoDriveSpeedKmh);
        showNotification(msg);
    });
}

void StartAutoCruise(VItchState& st) {
    safety::RunGuarded(ModuleId::Vehicle, "auto-cruise", [&] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        const Vehicle car = me.valid() ? PED::GET_VEHICLE_PED_IS_USING(me, FALSE) : Vehicle{};
        if (!car.valid()) {
            showNotification("VItch: enter a vehicle for Auto-Cruise");
            return;
        }
        const float speed = std::clamp(st.vehAutoDriveSpeedKmh, 30.0f, 200.0f) / 3.6f;
        const uint32_t style = (st.vehAutoDriveStyleIdx == 0) ? 786603u
                             : (st.vehAutoDriveStyleIdx == 1) ? 786468u : 1074528293u;
        TASK::TASK_VEHICLE_DRIVE_WANDER(me, car, speed, style, FALSE);
        st.vehAutoCruise = true;
        st.vehAutoDriveActive = true;
        st.vehAutoDriveHasTarget = false;
        showNotification("VItch: Auto-Cruise engaged");
    });
}

void StopAutoDrive(VItchState& st) {
    safety::RunGuarded(ModuleId::Vehicle, "stop-auto-drive", [&] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (me.valid()) TASK::CLEAR_PED_TASKS(me, FALSE, FALSE);
        st.vehAutoDriveActive = false;
        st.vehAutoCruise = false;
        st.vehAutoDriveHasTarget = false;
        showNotification("VItch: Auto-Drive disengaged");
    });
}

void SetVehicleSirenMode(VItchState& st, int mode) {
    st.vehSirenMode = std::clamp(mode, 0, 2);
    const char* nm = (st.vehSirenMode == 0) ? "Off" : (st.vehSirenMode == 1) ? "Lights Only" : "Lights + Sound";
    char msg[64];
    std::snprintf(msg, sizeof(msg), "VItch: siren -> %s", nm);
    showNotification(msg);
}

void SetVehicleLightsMode(VItchState& st, int mode) {
    st.vehLightsMode = std::clamp(mode, 0, 2);
    safety::RunGuarded(ModuleId::Vehicle, "veh-lights", [&] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        const Vehicle car = me.valid() ? PED::GET_VEHICLE_PED_IS_USING(me, FALSE) : Vehicle{};
        if (!car.valid()) return;
        const int flag = (st.vehLightsMode == 1) ? 2 : (st.vehLightsMode == 2) ? 1 : 0;
        VEHICLE::SET_VEHICLE_LIGHTS(car, flag);
    });
}

void StartVehicleEngine(VItchState&) {
    safety::RunGuarded(ModuleId::Vehicle, "veh-engine-on", [] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        const Vehicle car = me.valid() ? PED::GET_VEHICLE_PED_IS_USING(me, FALSE) : Vehicle{};
        if (!car.valid()) return;
        VEHICLE::SET_VEHICLE_ENGINE_ON(car, TRUE, TRUE, FALSE);
        showNotification("VItch: engine started");
    });
}

void OpenAllDoors(VItchState&) {
    safety::RunGuarded(ModuleId::Vehicle, "open-doors", [] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        const Vehicle car = me.valid() ? PED::GET_VEHICLE_PED_IS_USING(me, FALSE) : Vehicle{};
        if (!car.valid()) return;
        for (int i = 0; i < 6; ++i) VEHICLE::SET_VEHICLE_DOOR_OPEN(car, i, FALSE, FALSE);
        showNotification("VItch: opened all vehicle doors");
    });
}

void ShutAllDoors(VItchState&) {
    safety::RunGuarded(ModuleId::Vehicle, "shut-doors", [] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        const Vehicle car = me.valid() ? PED::GET_VEHICLE_PED_IS_USING(me, FALSE) : Vehicle{};
        if (!car.valid()) return;
        VEHICLE::SET_VEHICLE_DOORS_SHUT(car, FALSE);
        showNotification("VItch: shut all vehicle doors");
    });
}

void ToggleVehicleWindows(VItchState&, bool rollDown) {
    safety::RunGuarded(ModuleId::Vehicle, "veh-windows", [rollDown] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        const Vehicle car = me.valid() ? PED::GET_VEHICLE_PED_IS_USING(me, FALSE) : Vehicle{};
        if (!car.valid()) return;
        if (rollDown) {
            VEHICLE::ROLL_DOWN_WINDOWS(car);
            showNotification("VItch: windows rolled down");
        } else {
            for (int i = 0; i < 4; ++i) VEHICLE::ROLL_UP_WINDOW(car, i);
            showNotification("VItch: windows rolled up");
        }
    });
}

bool RefreshModShopForCurrentVehicle(VItchState& st) {
    bool ok = false;
    safety::RunGuarded(ModuleId::Vehicle, "modshop-scan", [&] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        const Vehicle car = me.valid() ? PED::GET_VEHICLE_PED_IS_USING(me, FALSE) : Vehicle{};
        if (!car.valid() || !ENTITY::DOES_ENTITY_EXIST(car)) {
            showNotification("VItch: get inside a vehicle to open Mod Shop");
            return;
        }
        if (st.modShopVehicle == car && !st.modShopParts.empty()) {
            ok = true;
            return;
        }
        st.modShopVehicle = car;
        st.modShopParts.clear();
        st.modShopOriginalParts.clear();

        uint32_t orig[128] = {};
        const int origN = getVehicleParts(car, orig, 128);
        for (int i = 0; i < origN && i < 128; ++i) {
            st.modShopOriginalParts.push_back(orig[i]);
        }

        const auto& allParts = catalog::VehicleParts();
        if (allParts.empty()) {
            // Still list currently fitted parts even if vicerpf part catalogue isn't cached yet
            for (uint32_t pid : st.modShopOriginalParts) {
                char nm[32];
                std::snprintf(nm, sizeof(nm), "Fitted Part 0x%08X", pid);
                st.modShopParts.push_back(PartCatalogEntry{pid, nm, "Installed"});
            }
            ok = !st.modShopParts.empty();
            if (!ok) showNotification("VItch: Mod Shop needs ViceHook part catalogue (vicerpf)");
            return;
        }

        st.modShopParts.reserve(128);
        for (const auto& p : allParts) {
            if (vehicleModFits(car, p.id) == 1) {
                PartCatalogEntry enriched = p;
                float rv = 0.0f;
                if (vehiclePartValue(p.id, VH_PART_RIM_SIZE, &rv)) {
                    char suf[32];
                    std::snprintf(suf, sizeof(suf), " (Rim %.2f)", rv);
                    enriched.name += suf;
                } else if (vehiclePartValue(p.id, VH_PART_WHEEL_WIDTH, &rv)) {
                    char suf[32];
                    std::snprintf(suf, sizeof(suf), " (Width %+.2f)", rv);
                    enriched.name += suf;
                }
                st.modShopParts.push_back(std::move(enriched));
                if (st.modShopParts.size() >= 512) break;
            }
        }
        ok = !st.modShopParts.empty();
        if (!ok) {
            showNotification("VItch: no compatible shop parts reported for this vehicle");
        }
    });
    return ok;
}

void ToggleVehiclePart(VItchState&, uint32_t partId, const char* partName) {
    safety::RunGuarded(ModuleId::Vehicle, "toggle-veh-part", [partId, partName] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        const Vehicle car = me.valid() ? PED::GET_VEHICLE_PED_IS_USING(me, FALSE) : Vehicle{};
        if (!car.valid() || partId == 0) return;

        uint32_t cur[128] = {};
        const int n = getVehicleParts(car, cur, 128);
        bool hasIt = false;
        for (int i = 0; i < n && i < 128; ++i) {
            if (cur[i] == partId) { hasIt = true; break; }
        }
        if (hasIt) {
            if (removeVehiclePart(car, partId)) {
                char msg[96];
                std::snprintf(msg, sizeof(msg), "VItch: removed %.56s", partName ? partName : "part");
                showNotification(msg);
            }
        } else {
            if (addVehiclePart(car, partId)) {
                char msg[96];
                std::snprintf(msg, sizeof(msg), "VItch: fitted %.56s", partName ? partName : "part");
                showNotification(msg);
            }
        }
    });
}

void ApplyRandomVehicleLook(VItchState& st) {
    if (!RefreshModShopForCurrentVehicle(st)) return;
    safety::RunGuarded(ModuleId::Vehicle, "random-veh-look", [&] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        const Vehicle car = me.valid() ? PED::GET_VEHICLE_PED_IS_USING(me, FALSE) : Vehicle{};
        if (!car.valid() || st.modShopParts.empty()) return;
        uint32_t seed = static_cast<uint32_t>(GetTickCount64());
        int fitted = 0;
        for (int k = 0; k < 6; ++k) {
            seed = seed * 1664525u + 1013904223u;
            const auto& p = st.modShopParts[seed % st.modShopParts.size()];
            if (addVehiclePart(car, p.id)) ++fitted;
        }
        char msg[80];
        std::snprintf(msg, sizeof(msg), "VItch: fitted %d random compatible parts", fitted);
        showNotification(msg);
    });
}

void RestoreOriginalVehicleParts(VItchState& st) {
    safety::RunGuarded(ModuleId::Vehicle, "restore-veh-parts", [&] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        const Vehicle car = me.valid() ? PED::GET_VEHICLE_PED_IS_USING(me, FALSE) : Vehicle{};
        if (!car.valid() || car != st.modShopVehicle || st.modShopOriginalParts.empty()) {
            showNotification("VItch: no original parts snapshot for this vehicle");
            return;
        }
        uint32_t cur[128] = {};
        const int n = getVehicleParts(car, cur, 128);
        for (int i = 0; i < n && i < 128; ++i) {
            if (std::find(st.modShopOriginalParts.begin(), st.modShopOriginalParts.end(), cur[i]) == st.modShopOriginalParts.end()) {
                removeVehiclePart(car, cur[i]);
            }
        }
        for (uint32_t origId : st.modShopOriginalParts) {
            addVehiclePart(car, origId);
        }
        showNotification("VItch: restored original vehicle parts");
    });
}

void FullUpgradeCurrentVehicle(VItchState& st) {
    if (!RefreshModShopForCurrentVehicle(st)) return;
    safety::RunGuarded(ModuleId::Vehicle, "full-upgrade-veh", [&] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        const Vehicle car = me.valid() ? PED::GET_VEHICLE_PED_IS_USING(me, FALSE) : Vehicle{};
        if (!car.valid()) return;
        // Pick the highest-stage compatible part per performance slot (engine, brake, trans, turbo, susp, armour)
        auto isPerfSlot = [](const std::string& slot, const std::string& name) {
            auto has = [](const std::string& s, const char* kw) {
                for (size_t i = 0; i < s.size(); ++i) {
                    size_t j = 0;
                    while (kw[j] && i + j < s.size() &&
                           std::tolower(static_cast<unsigned char>(s[i + j])) == std::tolower(static_cast<unsigned char>(kw[j]))) ++j;
                    if (!kw[j]) return true;
                }
                return false;
            };
            return has(slot, "engine") || has(slot, "brake") || has(slot, "trans") ||
                   has(slot, "turbo") || has(slot, "susp") || has(slot, "armor") || has(slot, "armour") ||
                   has(name, "turbo") || has(name, "race") || has(name, "stage") || has(name, "ems");
        };
        std::vector<std::string> seenSlots;
        int fitted = 0;
        // Reverse scan picks highest stage/level listed last in catalogue
        for (auto it = st.modShopParts.rbegin(); it != st.modShopParts.rend(); ++it) {
            if (!isPerfSlot(it->slot, it->name)) continue;
            const std::string key = it->slot.empty() ? it->name : it->slot;
            if (std::find(seenSlots.begin(), seenSlots.end(), key) != seenSlots.end()) continue;
            if (addVehiclePart(car, it->id)) {
                seenSlots.push_back(key);
                ++fitted;
            }
        }
        VEHICLE::SET_VEHICLE_FIXED(car);
        char msg[96];
        std::snprintf(msg, sizeof(msg), "VItch: Full Upgrade fitted %d performance parts", fitted);
        showNotification(msg);
    });
}

// Vehicle Armour parts (bulletproof glass, tyre armour, body armour — credited to Kerosene #262)
void InstallVehicleArmour(VItchState& st) {
    safety::RunGuarded(ModuleId::Vehicle, "install-veh-armour", [&] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        const Vehicle car = me.valid() ? PED::GET_VEHICLE_PED_IS_USING(me, FALSE) : Vehicle{};
        if (!car.valid()) { showNotification("VItch: enter a vehicle first"); return; }
        VEHICLE::SET_VEHICLE_TYRES_CAN_BURST(car, FALSE);
        st.vehNoBurstTyres = true;
        int fitted = 0;
        const auto& allParts = catalog::VehicleParts();
        for (const auto& p : allParts) {
            std::string lo = p.name;
            std::transform(lo.begin(), lo.end(), lo.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (lo.find("armour") != std::string::npos || lo.find("armor") != std::string::npos ||
                lo.find("bulletproof") != std::string::npos) {
                if (vehicleModFits(car, p.id) == 1 && addVehiclePart(car, p.id)) ++fitted;
            }
        }
        st.vehArmourInstalled = true;
        char msg[96];
        std::snprintf(msg, sizeof(msg), "VItch: Vehicle Armour installed (%d parts + bulletproof tyres)", fitted);
        showNotification(msg);
    });
}

void RemoveVehicleArmour(VItchState& st) {
    safety::RunGuarded(ModuleId::Vehicle, "remove-veh-armour", [&] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        const Vehicle car = me.valid() ? PED::GET_VEHICLE_PED_IS_USING(me, FALSE) : Vehicle{};
        if (!car.valid()) return;
        uint32_t cur[128] = {};
        const int n = getVehicleParts(car, cur, 128);
        int removed = 0;
        const auto& allParts = catalog::VehicleParts();
        for (int i = 0; i < n && i < 128; ++i) {
            for (const auto& p : allParts) {
                if (p.id != cur[i]) continue;
                std::string lo = p.name;
                std::transform(lo.begin(), lo.end(), lo.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                if (lo.find("armour") != std::string::npos || lo.find("armor") != std::string::npos ||
                    lo.find("bulletproof") != std::string::npos) {
                    if (removeVehiclePart(car, cur[i])) ++removed;
                }
                break;
            }
        }
        st.vehArmourInstalled = false;
        char msg[80];
        std::snprintf(msg, sizeof(msg), "VItch: removed %d armour parts", removed);
        showNotification(msg);
    });
}

// 3-part Police Siren Kit without police plate so custom plates stay intact (credited to Kerosene #70 / #270)
void TogglePoliceSirenKit(VItchState& st) {
    safety::RunGuarded(ModuleId::Vehicle, "toggle-siren-kit", [&] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        const Vehicle car = me.valid() ? PED::GET_VEHICLE_PED_IS_USING(me, FALSE) : Vehicle{};
        if (!car.valid()) { showNotification("VItch: enter a vehicle first"); return; }
        static constexpr uint32_t kSirenParts[3] = {0x4FD248B1u, 0xE98F6CA0u, 0xECEABCD5u};
        uint32_t cur[128] = {};
        const int n = getVehicleParts(car, cur, 128);
        bool hasAny = false;
        for (int i = 0; i < n && i < 128; ++i) {
            for (uint32_t sp : kSirenParts) {
                if (cur[i] == sp) { hasAny = true; break; }
            }
        }
        if (hasAny) {
            for (uint32_t sp : kSirenParts) removeVehiclePart(car, sp);
            vehicleSirenTraffic(car, FALSE);
            st.vehSirenKitInstalled = false;
            showNotification("VItch: Police Siren Kit removed");
        } else {
            int ok = 0;
            for (uint32_t sp : kSirenParts) {
                if (addVehiclePart(car, sp)) ++ok;
            }
            vehicleSirenTraffic(car, TRUE);
            st.vehSirenKitInstalled = (ok > 0);
            showNotification(ok > 0 ? "VItch: Police Siren Kit fitted (horn toggles siren)"
                                    : "VItch: siren kit parts unavailable on this build");
        }
    });
}

void RefuelCurrentVehicle(VItchState&) {
    safety::RunGuarded(ModuleId::Vehicle, "refuel-veh", [] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        const Vehicle car = me.valid() ? PED::GET_VEHICLE_PED_IS_USING(me, FALSE) : Vehicle{};
        if (!car.valid()) { showNotification("VItch: enter a vehicle first"); return; }
        _UNNAMED::VI_SET_VEHICLE_FUEL_FRACTION(car, 1.0f);
        showNotification("VItch: vehicle refueled to 100%");
    });
}

void UnlockCurrentVehicle(VItchState&) {
    safety::RunGuarded(ModuleId::Vehicle, "unlock-veh", [] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;
        Vehicle car = PED::GET_VEHICLE_PED_IS_USING(me, FALSE);
        if (!car.valid()) {
            const Vector3 pos = ENTITY::GET_ENTITY_COORDS(me, FALSE);
            Entity nearVeh[4] = {};
            if (worldGetNear(VH_WORLD_VEHICLES, &pos, 10.0f, nearVeh, 4) > 0 && nearVeh[0].valid()) {
                car = nearVeh[0];
            }
        }
        if (!car.valid() || !ENTITY::DOES_ENTITY_EXIST(car)) {
            showNotification("VItch: no vehicle inside or within 10m");
            return;
        }
        VEHICLE::SET_VEHICLE_DOORS_LOCKED(car, 1);
        VEHICLE::SET_VEHICLE_NEEDS_TO_BE_HOTWIRED(car, FALSE);
        VEHICLE::SET_VEHICLE_UNDRIVEABLE(car, FALSE);
        VEHICLE::SET_VEHICLE_ENGINE_ON(car, TRUE, TRUE, FALSE);
        showNotification("VItch: vehicle unlocked & hotwired");
    });
}

void TriggerEjectorSeat(VItchState& st) {
    safety::RunGuarded(ModuleId::Vehicle, "ejector-seat", [&] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;
        const Vehicle car = PED::GET_VEHICLE_PED_IS_USING(me, FALSE);
        if (!car.valid()) { showNotification("VItch: get inside a vehicle first"); return; }
        const Vector3 pos = ENTITY::GET_ENTITY_COORDS(car, FALSE);
        TASK::CLEAR_PED_TASKS_IMMEDIATELY(me, FALSE, FALSE);
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(me, Vector3{pos.x, pos.y, pos.z + 2.4f, 0.0f}, FALSE, FALSE, FALSE, 0.0f);
        if (!st.godMode) ENTITY::SET_ENTITY_INVINCIBLE(me, TRUE);
        ENTITY::SET_ENTITY_VELOCITY(me, Vector3{0.0f, 0.0f, 38.0f, 0.0f});
        showNotification("VItch: Ejector Seat launched!");
    });
}

void HardDeleteVehicleEntity(Ped me, Vehicle myCar, Entity& copy) {
    if (me.valid() && myCar.valid() && copy == myCar) {
        const Vector3 p = ENTITY::GET_ENTITY_COORDS(me, FALSE);
        TASK::CLEAR_PED_TASKS_IMMEDIATELY(me, FALSE, FALSE);
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(me, Vector3{p.x + 2.0f, p.y, p.z + 0.5f, 0.0f},
                                            FALSE, FALSE, FALSE, 0.0f);
    }
    // Detach, hide, disable collision, and move far underground before deleting so
    // the game's vehicle-persistence manager never re-streams it floating at the spawn spot.
    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(copy, TRUE, TRUE);
    ENTITY::SET_ENTITY_VISIBLE(copy, FALSE);
    ENTITY::SET_ENTITY_COLLISION(copy, FALSE, FALSE, FALSE);
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(copy, Vector3{0.0f, 0.0f, -500.0f, 0.0f},
                                        FALSE, FALSE, FALSE, 0.0f);
    VEHICLE::DELETE_VEHICLE(reinterpret_cast<Any>(&copy));
    if (ENTITY::DOES_ENTITY_EXIST(copy)) {
        ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&copy));
    }
    if (ENTITY::DOES_ENTITY_EXIST(copy)) {
        ENTITY::SET_ENTITY_AS_NO_LONGER_NEEDED(reinterpret_cast<Any>(&copy));
    }
}

void ReleaseVItchEntities(VItchState& st, bool deleteThem) {
    safety::RunGuarded(ModuleId::Vehicle, "cleanup-entities", [&] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        const Vehicle myCar = me.valid() ? PED::GET_VEHICLE_PED_IS_USING(me, FALSE) : Vehicle{};

        int count = 0;
        for (Entity& e : st.spawnedEntities) {
            if (!e.valid() || !ENTITY::DOES_ENTITY_EXIST(e)) continue;
            Entity copy = e;
            if (deleteThem) {
                if (ENTITY::IS_ENTITY_A_VEHICLE(copy)) {
                    HardDeleteVehicleEntity(me, myCar, copy);
                } else {
                    if (ENTITY::IS_ENTITY_ATTACHED(copy)) ENTITY::DETACH_ENTITY(copy, TRUE, TRUE);
                    ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&copy));
                }
            } else {
                ENTITY::SET_ENTITY_AS_NO_LONGER_NEEDED(reinterpret_cast<Any>(&copy));
            }
            ++count;
        }
        st.spawnedEntities.clear();
        st.escortVehicles.clear();
        st.spoonerProps.clear();
        st.spoonerSelectedIdx = -1;
        char msg[80];
        std::snprintf(msg, sizeof(msg), "VItch: %s %d spawned entities",
                      deleteThem ? "deleted" : "released", count);
        showNotification(msg);
    });
}

void DeleteCurrentVehicle(VItchState& st) {
    safety::RunGuarded(ModuleId::Vehicle, "delete-current-vehicle", [&] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;
        Vehicle car = PED::GET_VEHICLE_PED_IS_USING(me, FALSE);
        if (!car.valid()) {
            const Vector3 pos = ENTITY::GET_ENTITY_COORDS(me, FALSE);
            Entity nearVeh[4] = {};
            if (worldGetNear(VH_WORLD_VEHICLES, &pos, 8.0f, nearVeh, 4) > 0 && nearVeh[0].valid()) {
                car = nearVeh[0];
            }
        }
        if (!car.valid() || !ENTITY::DOES_ENTITY_EXIST(car)) {
            showNotification("VItch: no vehicle inside or within 8m");
            return;
        }
        Entity copy = car;
        st.spawnedEntities.erase(
            std::remove(st.spawnedEntities.begin(), st.spawnedEntities.end(), car),
            st.spawnedEntities.end());
        HardDeleteVehicleEntity(me, PED::GET_VEHICLE_PED_IS_USING(me, FALSE), copy);
        showNotification("VItch: vehicle deleted");
    });
}

// ---- Arsenal Actions -------------------------------------------------------

const char* GunModeName(GunMode mode) noexcept {
    switch (mode) {
        case GunMode::Normal:      return "Normal";
        case GunMode::Explosive:   return "Explosive";
        case GunMode::Teleport:    return "Teleport";
        case GunMode::Delete:      return "Delete";
        case GunMode::PushLaunch:  return "Push / Launch";
        case GunMode::Freeze:      return "Freeze";
        case GunMode::Ignite:      return "Ignite";
        case GunMode::GravityHold: return "Gravity Hold";
        case GunMode::VehicleGun:  return "Vehicle Gun";
        case GunMode::RagdollGun:  return "Ragdoll Gun";
        default:                   return "Normal";
    }
}

bool GiveWeaponByHash(VItchState&, uint32_t weaponHash, const char* displayName) {
    if (weaponHash == 0) return false;
    const std::string nm = displayName ? displayName : "weapon";
    // giveWeapon calls scriptWait() internally — must run on script fiber with no __try frame.
    QueueAction("give-weapon", [weaponHash, nm] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;
        const bool ok = giveWeapon(me, weaponHash) != FALSE;
        char msg[128];
        std::snprintf(msg, sizeof(msg), ok ? "VItch: equipped %s" : "VItch: weapon %s unavailable",
                      nm.c_str());
        showNotification(msg);
    }, true);
    return true;
}

void GiveAllCombatWeapons(VItchState&) {
    // giveWeapon calls scriptWait() internally — queue on script fiber with allowWait=true.
    QueueAction("give-all-weapons", [] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;
        const auto& weps = catalog::Weapons();
        const auto& classes = catalog::WeaponClasses();
        int given = 0;
        for (const auto& cls : classes) {
            if (!cls.combatDefault) continue;
            for (size_t idx : cls.indices) {
                if (idx < weps.size() && giveWeapon(me, weps[idx].hash32)) {
                    ++given;
                }
            }
        }
        char msg[96];
        std::snprintf(msg, sizeof(msg), "VItch: equipped %d combat weapons", given);
        showNotification(msg);
    }, true);
}

void GiveTacticalLoadout(VItchState& st) {
    GivePresetLoadout(st, 1);
}

void GivePresetLoadout(VItchState&, int presetIdx) {
    QueueAction("preset-loadout", [presetIdx] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;
        const char* name = "Assault";
        std::vector<uint32_t> kit;
        switch (presetIdx) {
            case 0:  // Street
                name = "Street";
                kit = {0x63701876U, 0x3B209582U, 0x29E48687U, 0x4969611CU, 0x517AB3F0U};
                break;
            case 2:  // Sniper
                name = "Sniper";
                kit = {0x5875B5DCU, 0xE685E32FU, 0xF6F083A9U, 0x2F824957U, 0x82ACE2D4U};
                break;
            case 3:  // Heavy
                name = "Heavy";
                kit = {0x298D4E30U, 0x8A47693CU, 0xD1882243U, 0x7115D13AU, 0x1FEF3CBDU, 0xC24E18BFU, 0x25EAE03CU};
                break;
            default:  // Assault (Tactical)
                name = "Assault";
                kit = {0x63701876U, 0x9B877501U, 0x298D4E30U, 0x8A47693CU, 0xF6F083A9U, 0xC24E18BFU};
                break;
        }
        int cnt = 0;
        for (uint32_t h : kit) {
            if (giveWeapon(me, h)) ++cnt;
        }
        char msg[96];
        std::snprintf(msg, sizeof(msg), "VItch: equipped %s Loadout (%d weapons)", name, cnt);
        showNotification(msg);
    }, true);
}

void SaveCurrentLoadout(VItchState& st) {
    if (st.savedLoadouts.size() >= 20) {
        showNotification("VItch: Loadout Vault full (20 max)");
        return;
    }
    safety::RunGuarded(ModuleId::Arsenal, "save-loadout", [&] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;
        VhAmmo list[32] = {};
        const int n = pedAmmo(me, list, 32);
        if (n <= 0) {
            showNotification("VItch: no equipped weapons found to save");
            return;
        }
        SavedLoadout lo;
        char nm[32];
        std::snprintf(nm, sizeof(nm), "Loadout #%zu", st.savedLoadouts.size() + 1);
        lo.name = nm;
        for (int i = 0; i < n && i < 32; ++i) {
            if (list[i].weapon != 0) lo.weapons.push_back(list[i].weapon);
        }
        if (lo.weapons.empty()) return;
        const size_t wCnt = lo.weapons.size();
        st.savedLoadouts.push_back(std::move(lo));
        bridge::SaveLoadouts(st);
        char msg[96];
        std::snprintf(msg, sizeof(msg), "VItch: saved %s (%zu weapons)", nm, wCnt);
        showNotification(msg);
    });
}

void ApplySavedLoadout(VItchState& st, size_t idx) {
    if (idx >= st.savedLoadouts.size()) return;
    const auto lo = st.savedLoadouts[idx];
    QueueAction("apply-loadout", [lo] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;
        int cnt = 0;
        for (uint32_t h : lo.weapons) {
            if (giveWeapon(me, h)) ++cnt;
        }
        char msg[96];
        std::snprintf(msg, sizeof(msg), "VItch: equipped %s (%d weapons)", lo.name.c_str(), cnt);
        showNotification(msg);
    }, true);
}

void DeleteSavedLoadout(VItchState& st, size_t idx) {
    if (idx >= st.savedLoadouts.size()) return;
    const std::string nm = st.savedLoadouts[idx].name;
    st.savedLoadouts.erase(st.savedLoadouts.begin() + static_cast<ptrdiff_t>(idx));
    bridge::SaveLoadouts(st);
    char msg[96];
    std::snprintf(msg, sizeof(msg), "VItch: deleted %s", nm.c_str());
    showNotification(msg);
}

bool RefreshWeaponStatLab(VItchState& st) {
    bool ok = false;
    safety::RunGuarded(ModuleId::Arsenal, "refresh-wep-lab", [&] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;
        VhAmmo list[8] = {};
        const int n = pedAmmo(me, list, 8);
        if (n <= 0 || list[0].weapon == 0) {
            st.statLabLoaded = false;
            showNotification("VItch: hold or equip a firearm first");
            return;
        }
        st.statLabWeapon = list[0].weapon;
        st.statLabMag = list[0].rounds > 0 ? list[0].rounds : (list[0].magazineSize > 0 ? list[0].magazineSize : 30);
        st.statLabTotal = list[0].total > 0 ? list[0].total : 500;
        st.statLabName = "Active Weapon";
        for (const auto& w : catalog::Weapons()) {
            if (w.hash32 == st.statLabWeapon) {
                st.statLabName = w.name;
                break;
            }
        }
        float v = 0.0f;
        if (weaponStatGet(st.statLabWeapon, "accuracy_spread", &v)) st.statSpread = v;
        if (weaponStatGet(st.statLabWeapon, "recoil_accuracy_max", &v)) st.statRecoilMax = v;
        if (weaponStatGet(st.statLabWeapon, "recoil_error_time", &v)) st.statRecoilTime = v;
        if (weaponStatGet(st.statLabWeapon, "recoil_recovery_rate", &v)) st.statRecoilRecov = v;
        st.statLabLoaded = true;
        ok = true;
    });
    return ok;
}

void SetWeaponLabStat(VItchState& st, const char* statName, float value) {
    if (!st.statLabLoaded || st.statLabWeapon == 0 || !statName) return;
    const float clamped = std::clamp(value, 0.0f, 100.0f);
    safety::RunGuarded(ModuleId::Arsenal, "set-wep-stat", [&] {
        if (weaponStatSet(st.statLabWeapon, statName, clamped)) {
            if (std::strcmp(statName, "accuracy_spread") == 0) st.statSpread = clamped;
            else if (std::strcmp(statName, "recoil_accuracy_max") == 0) st.statRecoilMax = clamped;
            else if (std::strcmp(statName, "recoil_error_time") == 0) st.statRecoilTime = clamped;
            else if (std::strcmp(statName, "recoil_recovery_rate") == 0) st.statRecoilRecov = clamped;
        }
    });
}

void ApplyWeaponLabAmmo(VItchState& st, int mag, int total) {
    if (!st.statLabLoaded || st.statLabWeapon == 0) return;
    st.statLabMag = std::clamp(mag, 0, 999);
    st.statLabTotal = std::clamp(std::max(total, st.statLabMag), 0, 100000);
    safety::RunGuarded(ModuleId::Arsenal, "set-wep-ammo", [&] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;
        const BOOL ok = pedAmmoSet(me, st.statLabWeapon, st.statLabMag, st.statLabTotal);
        showNotification(ok ? "VItch: updated weapon magazine & reserve ammo"
                            : "VItch: pedAmmoSet rejected range or weapon not out");
    });
}

void ResetWeaponStatLab(VItchState& st) {
    safety::RunGuarded(ModuleId::Arsenal, "reset-wep-lab", [&] {
        weaponStatClear(st.statLabWeapon, nullptr);
        RefreshWeaponStatLab(st);
        showNotification("VItch: restored stock stats for weapon");
    });
}

void CleanupGunFrozenEntities(VItchState& st) {
    for (const Entity& e : st.frozenGunEntities) {
        if (e.valid() && ENTITY::DOES_ENTITY_EXIST(e)) {
            ENTITY::FREEZE_ENTITY_POSITION(e, FALSE);
        }
    }
    st.frozenGunEntities.clear();
    st.gravityHeldEntity = Entity{};
}

void RefillAllAmmo(VItchState&) {
    safety::RunGuarded(ModuleId::Arsenal, "refill-ammo", [] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;
        VhAmmo list[32] = {};
        const int n = pedAmmo(me, list, 32);
        int filled = 0;
        for (int i = 0; i < n && i < 32; ++i) {
            const int mag = list[i].magazineSize > 0 ? list[i].magazineSize : 30;
            if (pedAmmoSet(me, list[i].weapon, mag, 9999)) ++filled;
        }
        char msg[80];
        std::snprintf(msg, sizeof(msg), "VItch: refilled ammo for %d active weapons", filled);
        showNotification(msg);
    });
}

void RemoveAllAmmo(VItchState&) {
    safety::RunGuarded(ModuleId::Arsenal, "remove-ammo", [] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;
        VhAmmo list[32] = {};
        const int n = pedAmmo(me, list, 32);
        int emptied = 0;
        for (int i = 0; i < n && i < 32; ++i) {
            if (pedAmmoSet(me, list[i].weapon, 0, 0)) ++emptied;
        }
        char msg[80];
        std::snprintf(msg, sizeof(msg), "VItch: emptied ammo on %d weapons", emptied);
        showNotification(msg);
    });
}

void ApplyWeaponRecoilToggle(VItchState& st, bool zeroRecoil) {
    st.zeroRecoil = zeroRecoil;
    safety::RunGuarded(ModuleId::Arsenal, "weapon-recoil", [zeroRecoil] {
        if (!zeroRecoil) {
            weaponStatClear(0, nullptr);
            showNotification("VItch: stock weapon recoil restored");
            return;
        }
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;
        VhAmmo list[32] = {};
        const int n = pedAmmo(me, list, 32);
        for (int i = 0; i < n && i < 32; ++i) {
            weaponStatSet(list[i].weapon, "accuracy_spread", 0.0f);
            weaponStatSet(list[i].weapon, "recoil_accuracy_max", 0.0f);
            weaponStatSet(list[i].weapon, "recoil_error_time", 0.0f);
            weaponStatSet(list[i].weapon, "recoil_recovery_rate", 100.0f);
        }
        showNotification("VItch: laser accuracy active (auto-reverts on unload)");
    });
}

// ---- World Actions ---------------------------------------------------------

void SetTimeOfDay(VItchState& st, int hour, int minute) {
    hour = ((hour % 24) + 24) % 24;
    minute = ((minute % 60) + 60) % 60;
    st.frozenHour = hour;
    st.frozenMinute = minute;
    safety::RunGuarded(ModuleId::World, "set-time", [hour, minute] {
        CLOCK::SET_CLOCK_TIME(hour, minute, 0, FALSE);
        char msg[64];
        std::snprintf(msg, sizeof(msg), "VItch: clock set to %02d:%02d", hour, minute);
        showNotification(msg);
    });
}

void AdvanceTimeHours(VItchState& st, int deltaHours) {
    const int curH = CLOCK::GET_CLOCK_HOURS();
    const int curM = CLOCK::GET_CLOCK_MINUTES();
    SetTimeOfDay(st, curH + deltaHours, curM);
}

void ApplyWeather(VItchState& st, int weatherIdx, bool lock) {
    const auto& weathers = catalog::Weathers();
    if (weatherIdx < 0 || weatherIdx >= static_cast<int>(weathers.size())) return;
    st.selectedWeatherIdx = weatherIdx;
    st.weatherLocked = lock;
    const auto& w = weathers[static_cast<size_t>(weatherIdx)];
    safety::RunGuarded(ModuleId::World, "set-weather", [&] {
        MISC::SET_WEATHER_TYPE(w.hash, TRUE, TRUE, TRUE, 0.0f, lock ? TRUE : FALSE, FALSE);
        char msg[80];
        std::snprintf(msg, sizeof(msg), "VItch: weather -> %s", w.name);
        showNotification(msg);
    });
}

void ClearWeatherOverride(VItchState& st) {
    st.weatherLocked = false;
    safety::RunGuarded(ModuleId::World, "clear-weather", [] {
        MISC::CLEAR_OVERRIDE_WEATHER();
        MISC::CLEAR_WEATHER_TYPE_PERSIST();
        showNotification("VItch: dynamic game weather restored");
    });
}

void TriggerLightning(VItchState&) {
    safety::RunGuarded(ModuleId::World, "lightning", [] {
        MISC::FORCE_LIGHTNING_FLASH();
    });
}

void ClearNearbyDeadPeds(VItchState&) {
    safety::RunGuarded(ModuleId::World, "clear-dead-peds", [] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;
        const Vector3 pos = ENTITY::GET_ENTITY_COORDS(me, FALSE);
        PED::VI_CLEAR_AREA_OF_DEAD_PEDS(pos, 150.0f, FALSE, FALSE, FALSE);
        showNotification("VItch: cleared nearby fallen peds");
    });
}

void ClearAreaChaos(VItchState&) {
    safety::RunGuarded(ModuleId::World, "clear-area-chaos", [] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;
        const Vector3 pos = ENTITY::GET_ENTITY_COORDS(me, FALSE);
        MISC::CLEAR_AREA(pos, 120.0f, 0);
        PED::VI_CLEAR_AREA_OF_DEAD_PEDS(pos, 150.0f, FALSE, FALSE, FALSE);
        showNotification("VItch: cleared area within 120m");
    });
}

// Mode: 0=Vehicles, 1=Peds, 2=Cops/Hostiles, 3=All (respects player, current car, squad, other mods' entities)
void ClearAreaFiltered(VItchState& st, int mode) {
    safety::RunGuarded(ModuleId::World, "clear-area-filtered", [&] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;
        const Vector3 pos = ENTITY::GET_ENTITY_COORDS(me, FALSE);
        const Vehicle myCar = PED::GET_VEHICLE_PED_IS_USING(me, FALSE);
        const float r = std::clamp(st.clearAreaRadius, 20.0f, 150.0f);
        int cleared = 0;

        auto isProtected = [&](Entity e) -> bool {
            if (!e.valid() || e == me || e == myCar) return true;
            for (const Entity& g : st.squadPeds) { if (g == e) return true; }
            for (const Entity& ev : st.escortVehicles) { if (ev == e) return true; }
            char ownerBuf[64] = {};
            if (entityOwnerGet(e, ownerBuf, sizeof(ownerBuf)) > 0 && std::strcmp(ownerBuf, "vitch") != 0) {
                return true;
            }
            return false;
        };

        if (mode == 0 || mode == 3) {
            Entity vehs[64] = {};
            const int n = worldGetNear(VH_WORLD_VEHICLES, &pos, r, vehs, 64);
            for (int i = 0; i < n && i < 64; ++i) {
                if (isProtected(vehs[i]) || !ENTITY::DOES_ENTITY_EXIST(vehs[i])) continue;
                Entity copy = vehs[i];
                ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&copy));
                ++cleared;
            }
        }
        if (mode == 1 || mode == 2 || mode == 3) {
            Entity peds[64] = {};
            const int n = worldGetNear(VH_WORLD_PEDS, &pos, r, peds, 64);
            for (int i = 0; i < n && i < 64; ++i) {
                if (isProtected(peds[i]) || !ENTITY::DOES_ENTITY_EXIST(peds[i])) continue;
                if (mode == 2 && !PED::IS_PED_IN_COMBAT(peds[i], me)) continue;
                Entity copy = peds[i];
                ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&copy));
                ++cleared;
            }
        }
        if (mode == 3) {
            PED::VI_CLEAR_AREA_OF_DEAD_PEDS(pos, r, FALSE, FALSE, FALSE);
        }

        const char* kindName = (mode == 0) ? "vehicles" : (mode == 1) ? "peds" : (mode == 2) ? "hostiles/cops" : "entities";
        char msg[96];
        std::snprintf(msg, sizeof(msg), "VItch: cleared %d %s within %.0fm", cleared, kindName, r);
        showNotification(msg);
    });
}

void SetSunlightMult(VItchState& st, bool enable, float mult) {
    st.sunlightActive = enable;
    st.sunlightMult = std::clamp(mult, 0.0f, 4.0f);
    safety::RunGuarded(ModuleId::World, "sunlight-mult", [&] {
        if (st.sunlightActive) {
            timecycleVarSet(Joaat("light_dir_mult"), st.sunlightMult);
        } else {
            timecycleVarClear(Joaat("light_dir_mult"));
            showNotification("VItch: stock sunlight restored");
        }
    });
}

void SetSnowLevel(VItchState& st, bool enable, float level) {
    st.snowOverrideActive = enable;
    st.snowLevel = std::clamp(level, 0.0f, 1.0f);
    safety::RunGuarded(ModuleId::World, "snow-level", [&] {
        gameFieldSet(Entity{}, "weather.snow_level", st.snowOverrideActive ? static_cast<double>(st.snowLevel) : 0.0);
        if (!st.snowOverrideActive) showNotification("VItch: stock snow level restored");
    });
}

void ToggleGhostObserver(VItchState& st, bool enable) {
    st.ghostObserver = enable;
    if (enable) {
        st.invisible = true;
        st.policeIgnore = true;
        st.everyoneIgnore = true;
        safety::RunGuarded(ModuleId::Camera, "ghost-freeze", [] {
            const Ped me = PLAYER::PLAYER_PED_ID();
            if (me.valid()) ENTITY::FREEZE_ENTITY_POSITION(me, TRUE);
        });
        ToggleFreecam(st, true);
        showNotification("VItch: Ghost Observer ON (invisible, ignored, freecam)");
    } else {
        ToggleFreecam(st, false);
        st.invisible = false;
        st.policeIgnore = false;
        st.everyoneIgnore = false;
        safety::RunGuarded(ModuleId::Camera, "ghost-unfreeze", [] {
            const Ped me = PLAYER::PLAYER_PED_ID();
            if (me.valid()) {
                ENTITY::FREEZE_ENTITY_POSITION(me, FALSE);
                ENTITY::SET_ENTITY_VISIBLE(me, TRUE);
                PLAYER::SET_POLICE_IGNORE_PLAYER(me, FALSE);
                PLAYER::SET_EVERYONE_IGNORE_PLAYER(me, FALSE);
            }
        });
        showNotification("VItch: Ghost Observer OFF");
    }
}

// ---- Warp Actions ----------------------------------------------------------

bool SafeTeleportTo(VItchState& st, Vector3 target, float headingRad, bool probeGround, const char* label) {
    bool moved = false;
    safety::RunGuarded(ModuleId::Warp, "safe-teleport", [&] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;

        Entity subject = PED::GET_VEHICLE_PED_IS_USING(me, FALSE);
        if (!subject.valid()) subject = me;

        // Record breadcrumb for instant Undo!
        WarpBookmark prev;
        prev.name = label ? label : "Previous";
        const Vector3 cur = ENTITY::GET_ENTITY_COORDS(subject, FALSE);
        prev.x = cur.x;
        prev.y = cur.y;
        prev.z = cur.z;
        prev.heading = ENTITY::GET_ENTITY_HEADING(subject);
        st.warpHistory.push_back(prev);
        if (st.warpHistory.size() > 24) st.warpHistory.erase(st.warpHistory.begin());

        Vector3 dest = target;
        const ULONGLONG now = GetTickCount64();
        bool deferSettle = false;
        if (probeGround) {
            STREAMING::REQUEST_COLLISION_AT_COORD(dest);
            float gz = 0.0f;
            if (ProbeGroundZ(dest.x, dest.y, dest.z, gz)) {
                dest.z = gz + 1.0f;
            } else {
                // Distant chunk: hold frozen above terrain while collision streams in, then snap safely to ground.
                dest.z = (target.z > 2.0f && target.z < 500.0f) ? (target.z + 25.0f) : 120.0f;
                deferSettle = true;
            }
        }

        // Brief fall-damage grace so landing never kills the player.
        ENTITY::SET_ENTITY_INVINCIBLE(me, TRUE);
        if (deferSettle) {
            ENTITY::FREEZE_ENTITY_POSITION(subject, TRUE);
            g_warpSettle.streaming = true;
            g_warpSettle.graceActive = false;
            g_warpSettle.subject = subject;
            g_warpSettle.x = target.x;
            g_warpSettle.y = target.y;
            g_warpSettle.hintZ = target.z;
            g_warpSettle.heading = headingRad;
            g_warpSettle.hasHeading = std::isfinite(headingRad);
            g_warpSettle.startMs = now;
        } else {
            if (g_warpSettle.streaming && g_warpSettle.subject.valid()) {
                ENTITY::FREEZE_ENTITY_POSITION(g_warpSettle.subject, FALSE);
            }
            g_warpSettle.streaming = false;
            g_warpSettle.graceActive = true;
            g_warpSettle.graceUntilMs = now + 1500;
        }

        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(subject, dest, FALSE, FALSE, FALSE, 0.0f);
        if (std::isfinite(headingRad)) {
            ENTITY::SET_ENTITY_HEADING(subject, headingRad);
        }
        ENTITY::SET_ENTITY_VELOCITY(subject, Vector3{0.0f, 0.0f, 0.0f, 0.0f});
        moved = true;

        char msg[128];
        std::snprintf(msg, sizeof(msg), "VItch: warped to %s (%.0f, %.0f, %.0f)",
                      label ? label : "target", dest.x, dest.y, dest.z);
        showNotification(msg);
    });
    return moved;
}

void TeleportToWaypoint(VItchState& st) {
    safety::RunGuarded(ModuleId::Warp, "warp-waypoint", [&] {
        if (!HUD::IS_WAYPOINT_ACTIVE()) {
            showNotification("VItch: place a map waypoint first");
            return;
        }
        const Vector3 wp = MAP::_GET_WAYPOINT_COORDS();
        SafeTeleportTo(st, Vector3{wp.x, wp.y, wp.z, 0.0f},
                       ENTITY::GET_ENTITY_HEADING(PLAYER::PLAYER_PED_ID()),
                       true, "Map Waypoint");
    });
}

void TeleportForward(VItchState& st, float meters) {
    safety::RunGuarded(ModuleId::Warp, "warp-forward", [&] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;
        Entity subject = PED::GET_VEHICLE_PED_IS_USING(me, FALSE);
        if (!subject.valid()) subject = me;
        const Vector3 dest = ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(subject, Vector3{0.0f, meters, 0.25f, 0.0f});
        SafeTeleportTo(st, dest, ENTITY::GET_ENTITY_HEADING(subject), false, "Forward Blink");
    });
}

void TeleportUp(VItchState& st, float meters) {
    safety::RunGuarded(ModuleId::Warp, "warp-up", [&] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;
        Entity subject = PED::GET_VEHICLE_PED_IS_USING(me, FALSE);
        if (!subject.valid()) subject = me;
        Vector3 dest = ENTITY::GET_ENTITY_COORDS(subject, FALSE);
        dest.z += meters;
        SafeTeleportTo(st, dest, ENTITY::GET_ENTITY_HEADING(subject), false, "Vertical Boost");
    });
}

void UndoLastWarp(VItchState& st) {
    if (st.warpHistory.empty()) {
        showNotification("VItch: warp history is empty");
        return;
    }
    const WarpBookmark prev = st.warpHistory.back();
    st.warpHistory.pop_back();
    safety::RunGuarded(ModuleId::Warp, "warp-undo", [&] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;
        Entity subject = PED::GET_VEHICLE_PED_IS_USING(me, FALSE);
        if (!subject.valid()) subject = me;
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(subject, Vector3{prev.x, prev.y, prev.z, 0.0f}, FALSE, FALSE, FALSE, 0.0f);
        ENTITY::SET_ENTITY_HEADING(subject, prev.heading);
        ENTITY::SET_ENTITY_VELOCITY(subject, Vector3{0.0f, 0.0f, 0.0f, 0.0f});
        showNotification("VItch: returned to previous location");
    });
}

void SaveCurrentBookmark(VItchState& st) {
    const Ped me = PLAYER::PLAYER_PED_ID();
    if (!me.valid()) return;
    const Vector3 pos = ENTITY::GET_ENTITY_COORDS(me, FALSE);
    const float h = ENTITY::GET_ENTITY_HEADING(me);
    WarpBookmark bm;
    char nameBuf[64];
    std::snprintf(nameBuf, sizeof(nameBuf), "Spot #%zu (%.0f, %.0f)", st.bookmarks.size() + 1, pos.x, pos.y);
    bm.name = nameBuf;
    bm.x = pos.x;
    bm.y = pos.y;
    bm.z = pos.z;
    bm.heading = h;
    bm.builtIn = false;
    st.bookmarks.push_back(bm);
    bridge::SaveBookmarks(st);
    showNotification("VItch: bookmark saved to VItch.ini");
}

void DeleteBookmark(VItchState& st, int idx) {
    if (idx < 0 || idx >= static_cast<int>(st.bookmarks.size())) return;
    if (st.bookmarks[static_cast<size_t>(idx)].builtIn) {
        showNotification("VItch: built-in bookmarks cannot be deleted");
        return;
    }
    st.bookmarks.erase(st.bookmarks.begin() + idx);
    if (st.selectedBookmarkIdx >= static_cast<int>(st.bookmarks.size())) {
        st.selectedBookmarkIdx = std::max(0, static_cast<int>(st.bookmarks.size()) - 1);
    }
    bridge::SaveBookmarks(st);
    showNotification("VItch: bookmark removed");
}

// ---- Camera & Inspector Actions --------------------------------------------

void ToggleFreecam(VItchState& st, bool enable) {
    safety::RunGuarded(ModuleId::Camera, "toggle-freecam", [&] {
        if (enable && !st.freecamActive) {
            if (st.dollyPlaying) director::ToggleDollyPlayback(st, false);
            if (st.orbitCamActive) director::ToggleOrbitCam(st, false);
            st.freecamPos = CAM::GET_GAMEPLAY_CAM_COORD();
            st.freecamRot = CAM::GET_GAMEPLAY_CAM_ROT(2);
            st.freecamFov = CAM::GET_GAMEPLAY_CAM_FOV();
            if (st.freecamFov < 20.0f || st.freecamFov > 120.0f) st.freecamFov = 65.0f;

            const int cam = CAM::CREATE_CAMERA(Joaat("DEFAULT_SCRIPTED_CAMERA"), TRUE);
            if (cam != 0) {
                CAM::SET_CAM_COORD(cam, st.freecamPos, FALSE);
                CAM::SET_CAM_ROT(cam, st.freecamRot, 2, FALSE);
                CAM::SET_CAM_FOV(cam, st.freecamFov);
                CAM::SET_CAM_ACTIVE(cam, TRUE);
                CAM::RENDER_SCRIPT_CAMS(TRUE, FALSE, 0, TRUE, FALSE, 0);
                st.freecamHandle = cam;
                st.freecamActive = true;
                showNotification("VItch: Freecam ON (WASD/Arrows or Pad; Save Guard active)");
            } else {
                showNotification("VItch: camera creation unavailable on this frame");
            }
        } else if (!enable && st.freecamActive) {
            if (st.freecamHandle != 0) {
                CAM::RENDER_SCRIPT_CAMS(FALSE, FALSE, 0, TRUE, FALSE, 0);
                CAM::SET_CAM_ACTIVE(st.freecamHandle, FALSE);
                CAM::DESTROY_CAM(st.freecamHandle, FALSE);
                st.freecamHandle = 0;
            }
            st.freecamActive = false;
            showNotification("VItch: Freecam OFF");
        }
    });
}

void TeleportPlayerToFreecam(VItchState& st) {
    if (!st.freecamActive) {
        showNotification("VItch: enable Freecam first");
        return;
    }
    const Vector3 dest = st.freecamPos;
    const float yawRad = st.freecamRot.z * kDegToRad;
    ToggleFreecam(st, false);
    SafeTeleportTo(st, dest, yawRad, true, "Freecam Position");
}

void InspectorTeleportToHit(VItchState& st) {
    if (!st.telemetry.hasHit) {
        showNotification("VItch: enable Laser Inspector and aim at a surface");
        return;
    }
    SafeTeleportTo(st, Vector3{st.telemetry.hitPos.x, st.telemetry.hitPos.y, st.telemetry.hitPos.z + 1.0f, 0.0f},
                   ENTITY::GET_ENTITY_HEADING(PLAYER::PLAYER_PED_ID()), false, "Crosshair Target");
}

void InspectorFixHitVehicle(VItchState& st) {
    if (!st.telemetry.hitEntity.valid()) {
        showNotification("VItch: aim at a vehicle with Laser Inspector first");
        return;
    }
    safety::RunGuarded(ModuleId::Camera, "inspector-fix", [&] {
        if (!ENTITY::DOES_ENTITY_EXIST(st.telemetry.hitEntity) ||
            !ENTITY::IS_ENTITY_A_VEHICLE(st.telemetry.hitEntity)) {
            showNotification("VItch: aimed entity is not a vehicle");
            return;
        }
        VEHICLE::SET_VEHICLE_FIXED(st.telemetry.hitEntity);
        VEHICLE::SET_VEHICLE_DIRT_LEVEL(st.telemetry.hitEntity, 0.0f);
        showNotification("VItch: repaired targeted vehicle");
    });
}

void InspectorDeleteHitIfOwned(VItchState& st) {
    if (!st.telemetry.hitEntity.valid()) {
        showNotification("VItch: no entity under crosshair");
        return;
    }
    // Safety rule: only delete entities tagged by VItch so we NEVER break story/mission NPCs!
    if (st.telemetry.hitOwner != "vitch") {
        showNotification("VItch Safety: refusing to delete non-VItch entity (story-safe)");
        return;
    }
    safety::RunGuarded(ModuleId::Camera, "inspector-delete", [&] {
        Entity e = st.telemetry.hitEntity;
        ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&e));
        showNotification("VItch: deleted VItch-owned entity");
    });
}

void InspectorCloneOutfit(VItchState& st) {
    if (!st.telemetry.hitEntity.valid()) {
        showNotification("VItch: aim at an NPC with Aim Inspector first");
        return;
    }
    const Entity target = st.telemetry.hitEntity;
    QueueAction("inspector-clone-outfit", [target] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid() || !ENTITY::DOES_ENTITY_EXIST(target)) return;
        if (!ENTITY::IS_ENTITY_A_PED(target)) {
            showNotification("VItch: aimed entity is not an NPC");
            return;
        }
        const uint32_t oid = outfitSave(target);
        if (!oid) {
            showNotification("VItch: target has no copyable outfit");
            return;
        }
        const BOOL ok = outfitApply(me, oid);
        outfitRelease(oid);
        showNotification(ok ? "VItch: copied aimed NPC outfit" : "VItch: could not apply NPC outfit");
    }, true);
}

void InspectorEnterHitVehicle(VItchState& st) {
    if (!st.telemetry.hitEntity.valid()) {
        showNotification("VItch: aim at a vehicle first");
        return;
    }
    safety::RunGuarded(ModuleId::Camera, "inspector-enter-veh", [&] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid() || !ENTITY::DOES_ENTITY_EXIST(st.telemetry.hitEntity)) return;
        if (!ENTITY::IS_ENTITY_A_VEHICLE(st.telemetry.hitEntity)) {
            showNotification("VItch: aimed entity is not a vehicle");
            return;
        }
        PED::SET_PED_INTO_VEHICLE(me, st.telemetry.hitEntity, -1);
        showNotification("VItch: entered aimed vehicle");
    });
}

void InspectorLaunchHit(VItchState& st) {
    if (!st.telemetry.hitEntity.valid()) {
        showNotification("VItch: aim at an entity first");
        return;
    }
    safety::RunGuarded(ModuleId::Camera, "inspector-launch", [&] {
        if (!ENTITY::DOES_ENTITY_EXIST(st.telemetry.hitEntity)) return;
        ENTITY::APPLY_FORCE_TO_ENTITY_CENTER_OF_MASS(
            st.telemetry.hitEntity, 1, Vector3{0.0f, 0.0f, 22.0f, 0.0f},
            FALSE, FALSE, TRUE, TRUE);
        showNotification("VItch: launched aimed entity");
    });
}

// ---- Screen Studio, Map Pins, Capture, Squad & Phone Companion -------------

void ApplyTimecycleLook(VItchState& st, int lookIdx) {
    const auto& looks = catalog::Timecycles();
    if (lookIdx < 0 || lookIdx >= static_cast<int>(looks.size())) return;
    st.timecycleIdx = lookIdx;
    const auto l = looks[static_cast<size_t>(lookIdx)];
    // timecycleSet may call scriptWait() internally — run on script fiber with allowWait=true.
    QueueAction("timecycle-look", [lookIdx, l] {
        if (lookIdx == 0 || l.hash == 0) {
            timecycleClear();
            showNotification("VItch: screen look restored to stock");
        } else if (timecycleSet(l.hash, l.strength)) {
            char msg[96];
            std::snprintf(msg, sizeof(msg), "VItch: screen look -> %s", l.name);
            showNotification(msg);
        } else {
            showNotification("VItch: screen look unavailable on this build");
        }
    }, true);
}

void SetExposureOverride(VItchState& st, bool enable, float value) {
    st.exposureActive = enable;
    st.exposureValue = std::clamp(value, -4.0f, 4.0f);
    safety::RunGuarded(ModuleId::World, "exposure-override", [&] {
        if (st.exposureActive) {
            timecycleVarSet(Joaat("postfx_exposure"), st.exposureValue);
        } else {
            timecycleVarClear(Joaat("postfx_exposure"));
            showNotification("VItch: stock exposure restored");
        }
    });
}

void WarpToNearestVehicle(VItchState& st) {
    safety::RunGuarded(ModuleId::Warp, "warp-nearest-veh", [&] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;
        const Vector3 pos = ENTITY::GET_ENTITY_COORDS(me, FALSE);
        Entity cars[8] = {};
        const int found = worldGetNear(VH_WORLD_VEHICLES, &pos, 150.0f, cars, 8);
        if (found <= 0) {
            showNotification("VItch: no nearby vehicle with script handle found");
            return;
        }
        const Vehicle cur = PED::GET_VEHICLE_PED_IS_USING(me, FALSE);
        for (int i = 0; i < found && i < 8; ++i) {
            if (!cars[i].valid() || cars[i] == cur) continue;
            if (VEHICLE::IS_VEHICLE_SEAT_FREE(cars[i], -1)) {
                PED::SET_PED_INTO_VEHICLE(me, cars[i], -1);
                showNotification("VItch: warped into nearest vehicle");
                return;
            }
            const Vector3 cpos = ENTITY::GET_ENTITY_COORDS(cars[i], FALSE);
            SafeTeleportTo(st, Vector3{cpos.x, cpos.y, cpos.z + 1.5f, 0.0f},
                           ENTITY::GET_ENTITY_HEADING(cars[i]), false, "Nearest Vehicle");
            return;
        }
        showNotification("VItch: no other vehicle within 150m");
    });
}

void DropMapPin(VItchState& st) {
    safety::RunGuarded(ModuleId::Warp, "drop-map-pin", [&] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;
        const Vector3 pos = ENTITY::GET_ENTITY_COORDS(me, FALSE);
        const int id = mapMarkerAdd(pos, VH_MARKER_SAFEHOUSE);
        if (id > 0) {
            mapMarkerColour(id, VH_MARKER_COLOUR_PINK);
            st.mapMarkers.push_back(id);
            showNotification("VItch: dropped custom map pin (auto-clears on F8/unload)");
        } else {
            showNotification("VItch: map pin unavailable on this build");
        }
    });
}

void ClearMapPins(VItchState& st) {
    safety::RunGuarded(ModuleId::Warp, "clear-map-pins", [&] {
        for (int id : st.mapMarkers) {
            if (id > 0) mapMarkerRemove(id);
        }
        st.mapMarkers.clear();
        showNotification("VItch: cleared custom map pins");
    });
}

void CaptureCleanScreenshot(VItchState& st) {
    safety::RunGuarded(ModuleId::Camera, "capture-screenshot", [&] {
        static int s_shotCounter = 1;
        char name[96];
        std::snprintf(name, sizeof(name), "VItch_shot_%04llu_%02d.png",
                      static_cast<unsigned long long>(GetTickCount64() % 10000ULL), s_shotCounter++);
        const int id = captureScreen(name, FALSE);
        if (id > 0) {
            st.pendingScreenshotId = id;
            st.lastScreenshotPath = name;
        } else {
            showNotification("VItch: clean screenshot unavailable on this renderer");
        }
    });
}

void SpawnBodyguard(VItchState& st) {
    if (st.squadPeds.size() >= 6) {
        showNotification("VItch: squad cap reached (6 max for stability)");
        return;
    }

    // Queue onto top-level script fiber so spawnPed/spawnPedOutfit's scriptWait()
    // never runs inside __try/__except or mid-render.
    QueueAction("spawn-bodyguard", [&st] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;

        const auto& models = catalog::SquadPeds();
        if (models.empty()) return;
        const int idx = std::clamp(st.selectedSquadModelIdx, 0, static_cast<int>(models.size()) - 1);
        const auto m = models[static_cast<size_t>(idx)];

        const float angle = static_cast<float>(st.squadPeds.size()) * 1.1f;
        const Vector3 pos = ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(
            me, Vector3{std::sin(angle) * 2.5f, 2.5f + std::cos(angle) * 1.2f, 0.2f, 0.0f});
        const float hdg = ENTITY::GET_ENTITY_HEADING(me);

        Ped guard{};
        if (st.squadCloneOutfit) {
            const uint32_t outfit = outfitSave(me);
            if (outfit) {
                spawnPedOutfit(m.key64, pos, hdg, outfit, &guard);
                outfitRelease(outfit);
            } else {
                spawnPed(m.key64, pos, hdg, &guard);
            }
        } else {
            spawnPed(m.key64, pos, hdg, &guard);
        }

        if (!guard.valid()) {
            showNotification("VItch: failed to spawn bodyguard (see ViceHook.log)");
            return;
        }

        // giveWeapon calls scriptWait() internally — call directly on script fiber outside __try.
        const auto& sw = catalog::SquadWeapons();
        const int wIdx = sw.empty() ? 0 : std::clamp(st.selectedSquadWeaponIdx, 0, static_cast<int>(sw.size()) - 1);
        giveWeapon(guard, sw.empty() ? 0x63701876U : sw[static_cast<size_t>(wIdx)].hash);

        safety::RunGuarded(ModuleId::Squad, "post-spawn-guard", [&] {
            entityOwnerSet(guard, "vitch");
            ENTITY::SET_ENTITY_INVINCIBLE(guard, st.squadGodMode ? TRUE : FALSE);
            PED::SET_PED_KEEP_TASK(guard, TRUE);
            TASK::TASK_FOLLOW_TO_OFFSET_OF_ENTITY(
                guard, me, Vector3{std::sin(angle) * 2.0f, -2.5f, 0.0f, 0.0f},
                3.0f, -1, 2.5f, TRUE, FALSE, FALSE, FALSE, FALSE);
            st.squadPeds.push_back(guard);
        });

        char msg[96];
        std::snprintf(msg, sizeof(msg), "VItch: deployed %s (Squad %zu/6)", m.name.c_str(), st.squadPeds.size());
        showNotification(msg);
    }, true);
}

void WarpSquadToPlayer(VItchState& st) {
    safety::RunGuarded(ModuleId::Squad, "warp-squad", [&] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid() || st.squadPeds.empty()) {
            showNotification("VItch: no active bodyguards in squad");
            return;
        }
        int moved = 0;
        for (size_t i = 0; i < st.squadPeds.size(); ++i) {
            Entity p = st.squadPeds[i];
            if (!p.valid() || !ENTITY::DOES_ENTITY_EXIST(p)) continue;
            const float ox = (static_cast<float>(i % 3) - 1.0f) * 2.0f;
            const float oy = -2.5f - static_cast<float>(i / 3) * 1.8f;
            const Vector3 pos = ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(me, Vector3{ox, oy, 0.2f, 0.0f});
            ENTITY::SET_ENTITY_COORDS_NO_OFFSET(p, pos, FALSE, FALSE, FALSE, 0.0f);
            TASK::TASK_FOLLOW_TO_OFFSET_OF_ENTITY(
                p, me, Vector3{ox, oy, 0.0f, 0.0f},
                3.0f, -1, 2.5f, TRUE, FALSE, FALSE, FALSE, FALSE);
            ++moved;
        }
        char msg[80];
        std::snprintf(msg, sizeof(msg), "VItch: rallied %d bodyguards to your position", moved);
        showNotification(msg);
    });
}

void HealSquad(VItchState& st) {
    safety::RunGuarded(ModuleId::Squad, "heal-squad", [&] {
        int healed = 0;
        for (const Entity& p : st.squadPeds) {
            if (!p.valid() || !ENTITY::DOES_ENTITY_EXIST(p)) continue;
            int maxHp = ENTITY::GET_ENTITY_MAX_HEALTH(p, FALSE);
            if (maxHp <= 0) maxHp = 200;
            ENTITY::SET_ENTITY_HEALTH(p, maxHp, Entity{}, FALSE, FALSE);
            PED::CLEAR_PED_BLOOD_DAMAGE(p);
            ++healed;
        }
        char msg[80];
        std::snprintf(msg, sizeof(msg), "VItch: healed %d squad bodyguards", healed);
        showNotification(msg);
    });
}

void DismissSquad(VItchState& st, bool deleteThem) {
    safety::RunGuarded(ModuleId::Squad, "dismiss-squad", [&] {
        int count = 0;
        for (Entity& p : st.squadPeds) {
            if (p.valid() && ENTITY::DOES_ENTITY_EXIST(p)) {
                Entity copy = p;
                if (deleteThem) ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&copy));
                else ENTITY::SET_ENTITY_AS_NO_LONGER_NEEDED(reinterpret_cast<Any>(&copy));
                ++count;
            }
        }
        st.squadPeds.clear();
        for (Entity& v : st.escortVehicles) {
            if (v.valid() && ENTITY::DOES_ENTITY_EXIST(v)) {
                Entity copy = v;
                if (deleteThem) ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&copy));
                else ENTITY::SET_ENTITY_AS_NO_LONGER_NEEDED(reinterpret_cast<Any>(&copy));
            }
        }
        st.escortVehicles.clear();
        char msg[80];
        std::snprintf(msg, sizeof(msg), "VItch: %s %d bodyguards",
                      deleteThem ? "deleted" : "dismissed", count);
        showNotification(msg);
    });
}

void SpawnEscortConvoy(VItchState& st) {
    if (st.escortVehicles.size() >= 3) {
        showNotification("VItch: escort convoy cap reached (3 vehicles max)");
        return;
    }
    QueueAction("spawn-escort-convoy", [&st] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;

        const size_t slot = st.escortVehicles.size();
        const float ox = (slot % 2 == 0) ? -4.5f : 4.5f;
        const float oy = -7.0f - static_cast<float>(slot) * 5.0f;
        const Vector3 pos = ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(me, Vector3{ox, oy, 0.5f, 0.0f});
        const float hdg = ENTITY::GET_ENTITY_HEADING(me);

        // Use player's favorite vehicle key or default Banshee/SUV for escort.
        const uint64_t vehKey = st.favoriteVehicleKey != 0 ? st.favoriteVehicleKey : 0x4892BE1F9E76DE37ULL;
        Vehicle escortVeh{};
        spawnVehicle(vehKey, pos, hdg, &escortVeh);
        if (!escortVeh.valid()) {
            showNotification("VItch: failed to spawn escort vehicle");
            return;
        }

        const auto& models = catalog::SquadPeds();
        const int idx = models.empty() ? 0 : std::clamp(st.selectedSquadModelIdx, 0, static_cast<int>(models.size()) - 1);
        const uint64_t pedKey = models.empty() ? 0 : models[static_cast<size_t>(idx)].key64;

        Ped driver{};
        if (pedKey != 0) {
            spawnPed(pedKey, Vector3{pos.x, pos.y, pos.z + 1.5f, 0.0f}, hdg, &driver);
        }

        if (driver.valid()) {
            const auto& sw = catalog::SquadWeapons();
            const int wIdx = sw.empty() ? 0 : std::clamp(st.selectedSquadWeaponIdx, 0, static_cast<int>(sw.size()) - 1);
            giveWeapon(driver, sw.empty() ? 0x298D4E30U : sw[static_cast<size_t>(wIdx)].hash);
        }

        safety::RunGuarded(ModuleId::Squad, "post-spawn-escort", [&] {
            entityOwnerSet(escortVeh, "vitch");
            VEHICLE::SET_VEHICLE_FIXED(escortVeh);
            VEHICLE::SET_VEHICLE_DIRT_LEVEL(escortVeh, 0.0f);
            ENTITY::SET_ENTITY_INVINCIBLE(escortVeh, st.squadGodMode ? TRUE : FALSE);
            st.escortVehicles.push_back(escortVeh);
            st.spawnedEntities.push_back(escortVeh);

            if (driver.valid()) {
                entityOwnerSet(driver, "vitch");
                ENTITY::SET_ENTITY_INVINCIBLE(driver, st.squadGodMode ? TRUE : FALSE);
                PED::SET_PED_INTO_VEHICLE(driver, escortVeh, -1);
                PED::SET_PED_KEEP_TASK(driver, TRUE);

                const Vehicle playerCar = PED::GET_VEHICLE_PED_IS_USING(me, FALSE);
                if (playerCar.valid() && ENTITY::DOES_ENTITY_EXIST(playerCar)) {
                    TASK::TASK_VEHICLE_ESCORT(driver, escortVeh, playerCar, -1, 42.0f, 0x2C000000u, 8.0f);
                } else {
                    TASK::TASK_FOLLOW_TO_OFFSET_OF_ENTITY(
                        driver, me, Vector3{ox, oy, 0.0f, 0.0f},
                        3.0f, -1, 4.0f, TRUE, FALSE, FALSE, FALSE, FALSE);
                }
                st.squadPeds.push_back(driver);
            }
        });

        char msg[96];
        std::snprintf(msg, sizeof(msg), "VItch: deployed Armed Escort (%zu/3)", st.escortVehicles.size());
        showNotification(msg);
    }, true);
}

void DismissEscortConvoy(VItchState& st, bool deleteThem) {
    safety::RunGuarded(ModuleId::Squad, "dismiss-escort", [&] {
        int count = 0;
        for (Entity& v : st.escortVehicles) {
            if (v.valid() && ENTITY::DOES_ENTITY_EXIST(v)) {
                Entity copy = v;
                if (deleteThem) ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&copy));
                else ENTITY::SET_ENTITY_AS_NO_LONGER_NEEDED(reinterpret_cast<Any>(&copy));
                ++count;
            }
        }
        st.escortVehicles.clear();
        char msg[80];
        std::snprintf(msg, sizeof(msg), "VItch: %s %d escort vehicles",
                      deleteThem ? "deleted" : "released", count);
        showNotification(msg);
    });
}

// ---- Dual Aim + Nearest-NPC Entity Controller ------------------------------

bool ResolveNpcControllerTarget(VItchState& st) {
    bool found = false;
    safety::RunGuarded(ModuleId::Squad, "resolve-npc-target", [&] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid() || !ENTITY::DOES_ENTITY_EXIST(me)) return;
        const Vehicle myCar = PED::GET_VEHICLE_PED_IS_USING(me, FALSE);

        Entity target{};
        bool fromAim = false;

        // 1. Try camera raycast first (120m)
        const Vector3 camPos = CAM::GET_GAMEPLAY_CAM_COORD();
        const Vector3 camRot = CAM::GET_GAMEPLAY_CAM_ROT(2);
        Vector3 fwd{}, right{};
        CamAnglesToVectors(camRot.x, camRot.z, fwd, right);
        const Vector3 to{camPos.x + fwd.x * 120.0f, camPos.y + fwd.y * 120.0f, camPos.z + fwd.z * 120.0f, 0.0f};
        VhRayHit hit{};
        if (raycast(&camPos, &to, VH_RAY_ALL, me, VH_RAY_THROUGH_GLASS, &hit) == 1 &&
            hit.entity.valid() && hit.entity != me && hit.entity != myCar &&
            ENTITY::DOES_ENTITY_EXIST(hit.entity)) {
            target = hit.entity;
            fromAim = true;
        }

        // 2. Fallback to nearest ped, then nearest vehicle within 25m (worldGetNear takes an enum, not bitflags).
        if (!target.valid()) {
            const Vector3 pos = ENTITY::GET_ENTITY_COORDS(me, FALSE);
            Entity nearEnts[16] = {};
            const int nPeds = std::max(0, std::min(16, worldGetNear(VH_WORLD_PEDS, &pos, 25.0f, nearEnts, 16)));
            for (int i = 0; i < nPeds; ++i) {
                if (nearEnts[i].valid() && nearEnts[i] != me && nearEnts[i] != myCar &&
                    nearEnts[i] != st.originalLeadPed && ENTITY::DOES_ENTITY_EXIST(nearEnts[i])) {
                    target = nearEnts[i];
                    break;
                }
            }
            if (!target.valid()) {
                const int nVehs = std::max(0, std::min(16, worldGetNear(VH_WORLD_VEHICLES, &pos, 25.0f, nearEnts, 16)));
                for (int i = 0; i < nVehs; ++i) {
                    if (nearEnts[i].valid() && nearEnts[i] != me && nearEnts[i] != myCar &&
                        ENTITY::DOES_ENTITY_EXIST(nearEnts[i])) {
                        target = nearEnts[i];
                        break;
                    }
                }
            }
        }

        st.npcTarget = target;
        st.npcTargetFromAim = fromAim;
        st.npcTargetFrozen = false;
        st.npcTargetOwner.clear();
        if (!target.valid()) {
            st.npcTargetIsPed = false;
            st.npcTargetIsVeh = false;
            st.npcTargetLabel = "No target within 25m";
            return;
        }

        st.npcTargetIsPed = ENTITY::IS_ENTITY_A_PED(target) != FALSE;
        st.npcTargetIsVeh = ENTITY::IS_ENTITY_A_VEHICLE(target) != FALSE;
        char ownerBuf[64] = {};
        if (entityOwnerGet(target, ownerBuf, sizeof(ownerBuf)) > 0) {
            st.npcTargetOwner = ownerBuf;
        }
        const char* kind = st.npcTargetIsPed ? "NPC" : (st.npcTargetIsVeh ? "Vehicle" : "Entity");
        char lbl[96];
        std::snprintf(lbl, sizeof(lbl), "%s (%s%s%s)",
                      kind, fromAim ? "Aimed" : "Nearest",
                      st.npcTargetOwner.empty() ? "" : " | mod:",
                      st.npcTargetOwner.c_str());
        st.npcTargetLabel = lbl;
        found = true;
    });
    return found;
}

void NpcCtrlFreezeToggle(VItchState& st) {
    if (!st.npcTarget.valid() || !ENTITY::DOES_ENTITY_EXIST(st.npcTarget)) {
        if (!ResolveNpcControllerTarget(st)) { showNotification("VItch: no target found"); return; }
    }
    safety::RunGuarded(ModuleId::Squad, "npc-freeze", [&] {
        st.npcTargetFrozen = !st.npcTargetFrozen;
        ENTITY::FREEZE_ENTITY_POSITION(st.npcTarget, st.npcTargetFrozen ? TRUE : FALSE);
        if (st.npcTargetFrozen) {
            if (std::find(st.frozenGunEntities.begin(), st.frozenGunEntities.end(), st.npcTarget) == st.frozenGunEntities.end()) {
                st.frozenGunEntities.push_back(st.npcTarget);
            }
        }
        showNotification(st.npcTargetFrozen ? "VItch: froze target entity" : "VItch: unfroze target entity");
    });
}

void NpcCtrlRecruit(VItchState& st) {
    if (!st.npcTarget.valid() || !ENTITY::DOES_ENTITY_EXIST(st.npcTarget)) {
        if (!ResolveNpcControllerTarget(st)) { showNotification("VItch: no target found"); return; }
    }
    if (!st.npcTargetIsPed) {
        showNotification("VItch: target is not an NPC");
        return;
    }
    const Entity target = st.npcTarget;
    QueueAction("npc-recruit", [target] {
        auto& s = State();
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid() || !ENTITY::DOES_ENTITY_EXIST(target)) return;
        const auto& sw = catalog::SquadWeapons();
        const int wIdx = sw.empty() ? 0 : std::clamp(s.selectedSquadWeaponIdx, 0, static_cast<int>(sw.size()) - 1);
        giveWeapon(target, sw.empty() ? 0x63701876U : sw[static_cast<size_t>(wIdx)].hash);
        safety::RunGuarded(ModuleId::Squad, "npc-recruit-post", [&] {
            entityOwnerSet(target, "vitch");
            ENTITY::SET_ENTITY_INVINCIBLE(target, s.squadGodMode ? TRUE : FALSE);
            PED::SET_PED_KEEP_TASK(target, TRUE);
            TASK::TASK_FOLLOW_TO_OFFSET_OF_ENTITY(
                target, me, Vector3{2.0f, -2.5f, 0.0f, 0.0f},
                3.0f, -1, 2.5f, TRUE, FALSE, FALSE, FALSE, FALSE);
            if (std::find(s.squadPeds.begin(), s.squadPeds.end(), target) == s.squadPeds.end()) {
                s.squadPeds.push_back(target);
            }
            s.npcTargetOwner = "vitch";
            showNotification("VItch: armed & recruited target NPC into squad");
        });
    }, true);
}

void NpcCtrlFlee(VItchState& st) {
    if (!st.npcTarget.valid() || !ENTITY::DOES_ENTITY_EXIST(st.npcTarget)) {
        if (!ResolveNpcControllerTarget(st)) return;
    }
    if (!st.npcTargetIsPed) { showNotification("VItch: target is not an NPC"); return; }
    safety::RunGuarded(ModuleId::Squad, "npc-flee", [&] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;
        TASK::CLEAR_PED_TASKS(st.npcTarget, FALSE, FALSE);
        TASK::TASK_FLEE_PED(st.npcTarget, me, 0, 0);
        showNotification("VItch: ordered NPC to flee");
    });
}

void NpcCtrlAttackNearby(VItchState& st) {
    if (!st.npcTarget.valid() || !ENTITY::DOES_ENTITY_EXIST(st.npcTarget)) {
        if (!ResolveNpcControllerTarget(st)) return;
    }
    if (!st.npcTargetIsPed) { showNotification("VItch: target is not an NPC"); return; }
    safety::RunGuarded(ModuleId::Squad, "npc-attack", [&] {
        TASK::CLEAR_PED_TASKS(st.npcTarget, FALSE, FALSE);
        TASK::TASK_COMBAT_HATED_TARGETS_AROUND_PED(st.npcTarget, 50.0f);
        showNotification("VItch: ordered NPC to attack nearby targets");
    });
}

void NpcCtrlCloneToPlayer(VItchState& st) {
    if (!st.npcTarget.valid() || !ENTITY::DOES_ENTITY_EXIST(st.npcTarget)) {
        if (!ResolveNpcControllerTarget(st)) return;
    }
    if (!st.npcTargetIsPed) { showNotification("VItch: target is not an NPC"); return; }
    const Entity target = st.npcTarget;
    QueueAction("npc-clone-to-player", [target] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid() || !ENTITY::DOES_ENTITY_EXIST(target)) return;
        const uint32_t oid = outfitSave(target);
        if (!oid) { showNotification("VItch: NPC has no copyable outfit"); return; }
        const BOOL ok = outfitApply(me, oid);
        outfitRelease(oid);
        showNotification(ok ? "VItch: cloned NPC outfit onto player" : "VItch: could not apply outfit");
    }, true);
}

void NpcCtrlCopyPlayerToNpc(VItchState& st) {
    if (!st.npcTarget.valid() || !ENTITY::DOES_ENTITY_EXIST(st.npcTarget)) {
        if (!ResolveNpcControllerTarget(st)) return;
    }
    if (!st.npcTargetIsPed) { showNotification("VItch: target is not an NPC"); return; }
    const Entity target = st.npcTarget;
    QueueAction("npc-clone-from-player", [target] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid() || !ENTITY::DOES_ENTITY_EXIST(target)) return;
        const uint32_t oid = outfitSave(me);
        if (!oid) { showNotification("VItch: could not capture player outfit"); return; }
        const BOOL ok = outfitApply(target, oid);
        outfitRelease(oid);
        showNotification(ok ? "VItch: applied your outfit onto target NPC" : "VItch: could not dress NPC");
    }, true);
}

void NpcCtrlBecomeModel(VItchState& st) {
    if (!st.npcTarget.valid() || !ENTITY::DOES_ENTITY_EXIST(st.npcTarget)) {
        if (!ResolveNpcControllerTarget(st)) return;
    }
    if (!st.npcTargetIsPed) { showNotification("VItch: target is not an NPC"); return; }
    uint64_t key = vh::invoke<uint64_t>(0x6DEF2C9A2589560Cull, st.npcTarget);
    if (key == 0) { showNotification("VItch: could not read NPC model"); return; }
    std::string nm = "Target NPC";
    for (const auto& p : catalog::Peds()) {
        if (p.key64 == key || static_cast<uint32_t>(p.key64) == static_cast<uint32_t>(key)) {
            if (p.key64 != 0) key = p.key64;
            nm = p.name;
            break;
        }
    }
    QueueAction("npc-become-model", [key, nm] {
        garage_wardrobe::ChangePlayerModel(State(), key, nm.c_str(), false, false);
    }, true);
}

void NpcCtrlIgnite(VItchState& st) {
    if (!st.npcTarget.valid() || !ENTITY::DOES_ENTITY_EXIST(st.npcTarget)) {
        if (!ResolveNpcControllerTarget(st)) return;
    }
    safety::RunGuarded(ModuleId::Squad, "npc-ignite", [&] {
        FIRE::START_ENTITY_FIRE(st.npcTarget, 0.0f, 0, 0);
        showNotification("VItch: ignited target entity");
    });
}

void NpcCtrlLaunch(VItchState& st) {
    if (!st.npcTarget.valid() || !ENTITY::DOES_ENTITY_EXIST(st.npcTarget)) {
        if (!ResolveNpcControllerTarget(st)) return;
    }
    safety::RunGuarded(ModuleId::Squad, "npc-launch", [&] {
        ENTITY::APPLY_FORCE_TO_ENTITY_CENTER_OF_MASS(
            st.npcTarget, 1, Vector3{0.0f, 0.0f, 24.0f, 0.0f},
            FALSE, FALSE, TRUE, TRUE);
        showNotification("VItch: launched target entity");
    });
}

void NpcCtrlEnterVehicle(VItchState& st) {
    if (!st.npcTarget.valid() || !ENTITY::DOES_ENTITY_EXIST(st.npcTarget)) {
        if (!ResolveNpcControllerTarget(st)) return;
    }
    if (!st.npcTargetIsVeh) { showNotification("VItch: target is not a vehicle"); return; }
    safety::RunGuarded(ModuleId::Squad, "npc-enter-veh", [&] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;
        PED::SET_PED_INTO_VEHICLE(me, st.npcTarget, -1);
        showNotification("VItch: entered target vehicle");
    });
}

void NpcCtrlRepairVehicle(VItchState& st) {
    if (!st.npcTarget.valid() || !ENTITY::DOES_ENTITY_EXIST(st.npcTarget)) {
        if (!ResolveNpcControllerTarget(st)) return;
    }
    if (!st.npcTargetIsVeh) { showNotification("VItch: target is not a vehicle"); return; }
    safety::RunGuarded(ModuleId::Squad, "npc-repair-veh", [&] {
        VEHICLE::SET_VEHICLE_FIXED(st.npcTarget);
        VEHICLE::SET_VEHICLE_DIRT_LEVEL(st.npcTarget, 0.0f);
        showNotification("VItch: repaired target vehicle");
    });
}

void NpcCtrlDelete(VItchState& st) {
    if (!st.npcTarget.valid() || !ENTITY::DOES_ENTITY_EXIST(st.npcTarget)) {
        if (!ResolveNpcControllerTarget(st)) return;
    }
    if (!st.npcTargetOwner.empty() && st.npcTargetOwner != "vitch") {
        showNotification("VItch Safety: target belongs to another mod (refusing delete)");
        return;
    }
    safety::RunGuarded(ModuleId::Squad, "npc-delete", [&] {
        Entity copy = st.npcTarget;
        ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&copy));
        st.npcTarget = Entity{};
        st.npcTargetLabel = "Deleted";
        showNotification("VItch: deleted target entity");
    });
}

void ExportSupportBundle(VItchState&) {
    safety::RunGuarded(ModuleId::Safety, "support-bundle", [] {
        char path[260] = {};
        if (supportBundle(path, sizeof(path)) && path[0]) {
            char msg[320];
            std::snprintf(msg, sizeof(msg), "VItch: support zip saved -> %s", path);
            showNotification(msg);
            modLog(msg);
        } else {
            showNotification("VItch: could not write support zip");
        }
    });
}

void HotReloadPlugins(VItchState&) {
    showNotification("VItch: triggering safe plugin reload...");
    pluginsReload();
}

}  // namespace vitch::features
