#include "sandbox.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "safety.hpp"

namespace vitch::sandbox {

namespace {

constexpr float kPi = 3.1415926535f;
constexpr float kDegToRad = kPi / 180.0f;
constexpr int kMaxEntities = 24;

bool g_prevNoCops = false;
bool g_prevNoTrains = false;
bool g_prevNoBoats = false;
bool g_prevFreezeTraffic = false;
ULONGLONG g_lastPhysicsMs = 0;
ULONGLONG g_lastCrowdAiMs = 0;
ULONGLONG g_lastMeleeMs = 0;
ULONGLONG g_lastClockSyncMs = 0;
ULONGLONG g_lastCarRainMs = 0;
ULONGLONG g_lastFireTrailMs = 0;
ULONGLONG g_lastQuakeMs = 0;
bool g_wasFallingForSlam = false;

Vector3 CamForward() {
    const Vector3 rot = CAM::GET_GAMEPLAY_CAM_ROT(2);
    const float pitch = rot.x * kDegToRad;
    const float yaw = rot.z * kDegToRad;
    const float cp = std::cos(pitch);
    return Vector3{-std::sin(yaw) * cp, std::cos(yaw) * cp, std::sin(pitch), 0.0f};
}

void UnfreezeTrackedVehicles(VItchState& st) {
    for (const Entity& v : st.sandboxFrozenVehicles) {
        if (v.valid() && ENTITY::DOES_ENTITY_EXIST(v)) {
            ENTITY::FREEZE_ENTITY_POSITION(v, FALSE);
        }
    }
    st.sandboxFrozenVehicles.clear();
}

void TrackFrozenVehicle(VItchState& st, Entity v) {
    for (const Entity& existing : st.sandboxFrozenVehicles) {
        if (existing == v) return;
    }
    if (st.sandboxFrozenVehicles.size() < 96) {
        st.sandboxFrozenVehicles.push_back(v);
    }
}

void TickSandboxInner(VItchState& st, bool stickyTick) {
    const ULONGLONG now = GetTickCount64();

    // ---- Per-frame density multipliers (only called when non-1.0) ----
    if (std::fabs(st.trafficDensity - 1.0f) > 0.01f) {
        VEHICLE::SET_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(st.trafficDensity);
    }
    if (std::fabs(st.pedDensity - 1.0f) > 0.01f) {
        PED::SET_PED_DENSITY_MULTIPLIER_THIS_FRAME(st.pedDensity);
    }

    // ---- Sticky edge toggles (random cops / trains / boats / atmosphere) ----
    if (stickyTick || (st.noRandomCops != g_prevNoCops)) {
        if (st.noRandomCops) {
            PED::SET_CREATE_RANDOM_COPS(FALSE);
            g_prevNoCops = true;
        } else if (g_prevNoCops) {
            PED::SET_CREATE_RANDOM_COPS(TRUE);
            g_prevNoCops = false;
        }
    }
    if (stickyTick || (st.noRandomTrains != g_prevNoTrains)) {
        if (st.noRandomTrains) {
            VEHICLE::SET_RANDOM_TRAINS(FALSE);
            g_prevNoTrains = true;
        } else if (g_prevNoTrains) {
            VEHICLE::SET_RANDOM_TRAINS(TRUE);
            g_prevNoTrains = false;
        }
    }
    if (stickyTick || (st.noRandomBoats != g_prevNoBoats)) {
        if (st.noRandomBoats) {
            VEHICLE::SET_RANDOM_BOATS(FALSE);
            g_prevNoBoats = true;
        } else if (g_prevNoBoats) {
            VEHICLE::SET_RANDOM_BOATS(TRUE);
            g_prevNoBoats = false;
        }
    }

    if (stickyTick) {
        if (st.rainOverrideActive) MISC::SET_RAIN(st.rainIntensity);
        if (st.windOverrideActive) MISC::SET_WIND_SPEED(st.windSpeed);
        if (st.wetnessOverrideActive) MISC::VI_SET_WETNESS_OVERRIDE(st.wetnessLevel);
        if (st.waveOverrideActive) WATER::SET_CALMED_WAVE_HEIGHT_SCALER(st.waveHeightScale);
    }

    // ---- Follow Real PC Clock (1 Hz) ----
    if (st.followPcClock && (now - g_lastClockSyncMs >= 1000)) {
        g_lastClockSyncMs = now;
        SYSTEMTIME lt{};
        GetLocalTime(&lt);
        CLOCK::SET_CLOCK_TIME(static_cast<int>(lt.wHour), static_cast<int>(lt.wMinute),
                              static_cast<int>(lt.wSecond), FALSE);
    }

    // ---- Unfreeze edge when Freeze Traffic is turned off ----
    if (!st.sandboxFreezeTraffic && g_prevFreezeTraffic) {
        UnfreezeTrackedVehicles(st);
        g_prevFreezeTraffic = false;
    }

    const bool anyWorldToy = st.sandboxBlackHole || st.sandboxVortex ||
                             st.sandboxRepulsor || st.sandboxFreezeTraffic ||
                             st.sandboxStreetRiot || st.sandboxPedsFlee ||
                             st.sandboxSuperPunch || st.sandboxGroundSlam ||
                             st.sandboxGravityInvert || st.sandboxCarRain ||
                             st.sandboxFireTrail || st.sandboxEarthquake;
    if (!anyWorldToy) return;

    const Ped me = PLAYER::PLAYER_PED_ID();
    if (!me.valid() || !ENTITY::DOES_ENTITY_EXIST(me)) return;
    const Vector3 myPos = ENTITY::GET_ENTITY_COORDS(me, FALSE);
    const Vehicle myCar = PED::GET_VEHICLE_PED_IS_USING(me, FALSE);

    // ---- Super Punch (melee shockwave, throttled 250 ms) ----
    if (st.sandboxSuperPunch && (now - g_lastMeleeMs >= 250) && PED::IS_PED_IN_MELEE_COMBAT(me)) {
        g_lastMeleeMs = now;
        const Vector3 fwd = CamForward();
        Entity nearEnts[16] = {};
        const int nPeds = std::max(0, std::min(8, worldGetNear(VH_WORLD_PEDS, &myPos, 5.5f, nearEnts, 8)));
        const int nVehs = std::max(0, std::min(8, worldGetNear(VH_WORLD_VEHICLES, &myPos, 5.5f, nearEnts + nPeds, 8)));
        const int n = nPeds + nVehs;
        for (int i = 0; i < n; ++i) {
            const Entity e = nearEnts[i];
            if (!e.valid() || e == me || e == myCar || !ENTITY::DOES_ENTITY_EXIST(e)) continue;
            ENTITY::APPLY_FORCE_TO_ENTITY_CENTER_OF_MASS(
                e, 1, Vector3{fwd.x * 42.0f, fwd.y * 42.0f, 18.0f, 0.0f},
                FALSE, FALSE, TRUE, TRUE);
        }
    }

    // ---- Physics Toys: Black Hole, Vortex Tornado, Repulsor, Freeze Traffic (throttled 60 ms) ----
    const bool anyPhys = st.sandboxBlackHole || st.sandboxVortex ||
                         st.sandboxRepulsor || st.sandboxFreezeTraffic;
    if (anyPhys && (now - g_lastPhysicsMs >= 60)) {
        g_lastPhysicsMs = now;

        // Focal point for Black Hole / Vortex: camera raycast hit or 25m ahead.
        Vector3 focus = myPos;
        if (st.sandboxBlackHole || st.sandboxVortex) {
            const Vector3 camPos = CAM::GET_GAMEPLAY_CAM_COORD();
            const Vector3 fwd = CamForward();
            const Vector3 to{camPos.x + fwd.x * 45.0f, camPos.y + fwd.y * 45.0f, camPos.z + fwd.z * 45.0f, 0.0f};
            VhRayHit hit{};
            if (raycast(&camPos, &to, VH_RAY_ALL, me, VH_RAY_THROUGH_GLASS, &hit) == 1) {
                focus = Vector3{hit.pos.x, hit.pos.y, hit.pos.z + 2.5f, 0.0f};
            } else {
                focus = Vector3{myPos.x + fwd.x * 24.0f, myPos.y + fwd.y * 24.0f, myPos.z + 4.0f, 0.0f};
            }
        }

        if (st.sandboxFreezeTraffic) {
            g_prevFreezeTraffic = true;
            Entity cars[kMaxEntities] = {};
            const int n = worldGetNear(VH_WORLD_VEHICLES, &myPos, 55.0f, cars, kMaxEntities);
            for (int i = 0; i < n && i < kMaxEntities; ++i) {
                const Entity c = cars[i];
                if (!c.valid() || c == myCar || !ENTITY::DOES_ENTITY_EXIST(c)) continue;
                ENTITY::FREEZE_ENTITY_POSITION(c, TRUE);
                TrackFrozenVehicle(st, c);
            }
        }

        if (st.sandboxBlackHole || st.sandboxVortex || st.sandboxRepulsor) {
            const float radius = (st.sandboxBlackHole || st.sandboxVortex) ? 50.0f : 14.0f;
            const Vector3 queryCenter = (st.sandboxBlackHole || st.sandboxVortex) ? focus : myPos;
            Entity ents[kMaxEntities] = {};
            const int half = kMaxEntities / 2;
            const int nVehs = std::max(0, std::min(half, worldGetNear(VH_WORLD_VEHICLES, &queryCenter, radius, ents, half)));
            const int nPeds = std::max(0, std::min(kMaxEntities - nVehs, worldGetNear(VH_WORLD_PEDS, &queryCenter, radius, ents + nVehs, kMaxEntities - nVehs)));
            const int n = nVehs + nPeds;
            for (int i = 0; i < n; ++i) {
                const Entity e = ents[i];
                if (!e.valid() || e == me || e == myCar || !ENTITY::DOES_ENTITY_EXIST(e)) continue;
                const Vector3 ep = ENTITY::GET_ENTITY_COORDS(e, FALSE);

                if (st.sandboxBlackHole) {
                    const float dx = focus.x - ep.x;
                    const float dy = focus.y - ep.y;
                    const float dz = focus.z - ep.z;
                    const float dist = std::sqrt(dx * dx + dy * dy + dz * dz) + 0.25f;
                    const float pull = std::clamp(22.0f / std::max(dist * 0.15f, 1.0f), 6.0f, 24.0f);
                    ENTITY::SET_ENTITY_VELOCITY(e, Vector3{(dx / dist) * pull, (dy / dist) * pull, (dz / dist) * pull, 0.0f});
                } else if (st.sandboxVortex) {
                    const float dx = focus.x - ep.x;
                    const float dy = focus.y - ep.y;
                    const float r = std::sqrt(dx * dx + dy * dy) + 0.25f;
                    const float nx = dx / r;
                    const float ny = dy / r;
                    // Tangential swirl (-ny, nx) + centripetal pull + upward lift.
                    const float vx = nx * 10.0f - ny * 18.0f;
                    const float vy = ny * 10.0f + nx * 18.0f;
                    const float vz = (ep.z < focus.z + 18.0f) ? 8.5f : -2.0f;
                    ENTITY::SET_ENTITY_VELOCITY(e, Vector3{vx, vy, vz, 0.0f});
                }

                if (st.sandboxRepulsor) {
                    const float dx = ep.x - myPos.x;
                    const float dy = ep.y - myPos.y;
                    const float dz = ep.z - myPos.z;
                    const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
                    if (dist > 0.1f && dist < 14.0f) {
                        const float push = (14.0f - dist) * 2.2f + 8.0f;
                        ENTITY::SET_ENTITY_VELOCITY(e, Vector3{(dx / dist) * push, (dy / dist) * push, 4.5f, 0.0f});
                    }
                }
            }
        }
    }

    // ---- Crowd AI Toys: Street Riot / Peds Flee (throttled 1200 ms, cap 16) ----
    if ((st.sandboxStreetRiot || st.sandboxPedsFlee) && (now - g_lastCrowdAiMs >= 1200)) {
        g_lastCrowdAiMs = now;
        Entity peds[16] = {};
        const int n = worldGetNear(VH_WORLD_PEDS, &myPos, 50.0f, peds, 16);
        for (int i = 0; i < n && i < 16; ++i) {
            const Entity p = peds[i];
            if (!p.valid() || p == me || !ENTITY::DOES_ENTITY_EXIST(p)) continue;
            // Skip player's own squad bodyguards.
            bool isSquad = false;
            for (const Entity& g : st.squadPeds) {
                if (g == p) { isSquad = true; break; }
            }
            if (isSquad) continue;

        if (st.sandboxStreetRiot) {
                TASK::TASK_COMBAT_HATED_TARGETS_AROUND_PED(p, 50.0f);
            } else if (st.sandboxPedsFlee) {
                TASK::TASK_FLEE_PED(p, me, 0, 0);
            }
        }
    }

    // ---- Ground Slam (shockwave on landing from fall/jump) ----
    if (st.sandboxGroundSlam && !myCar.valid()) {
        const bool airborne = (PED::IS_PED_FALLING(me) != FALSE) || (PED::IS_PED_JUMPING(me) != FALSE);
        if (g_wasFallingForSlam && !airborne) {
            TriggerShockwavePulse(st);
        }
        g_wasFallingForSlam = airborne;
    } else {
        g_wasFallingForSlam = false;
    }

    // ---- Gravity Inverter (nearby vehicles & peds gently float upward) ----
    if (st.sandboxGravityInvert && (now - g_lastPhysicsMs < 30 || now - g_lastPhysicsMs >= 60)) {
        Entity ents[kMaxEntities] = {};
        const int nVeh = std::max(0, std::min(12, worldGetNear(VH_WORLD_VEHICLES, &myPos, 45.0f, ents, 12)));
        const int nPed = std::max(0, std::min(12, worldGetNear(VH_WORLD_PEDS, &myPos, 45.0f, ents + nVeh, 12)));
        for (int i = 0; i < nVeh + nPed; ++i) {
            const Entity e = ents[i];
            if (!e.valid() || e == me || e == myCar || !ENTITY::DOES_ENTITY_EXIST(e)) continue;
            bool isSquad = false;
            for (const Entity& g : st.squadPeds) { if (g == e) { isSquad = true; break; } }
            if (isSquad) continue;
            ENTITY::APPLY_FORCE_TO_ENTITY_CENTER_OF_MASS(
                e, 1, Vector3{0.0f, 0.0f, 2.2f, 0.0f}, FALSE, FALSE, TRUE, TRUE);
        }
    }

    // ---- Car Rain (spawns falling cars overhead every 2.2s, bounded by pool cap) ----
    if (st.sandboxCarRain && (now - g_lastCarRainMs >= 2200) && st.spawnedEntities.size() < 24) {
        g_lastCarRainMs = now;
        const float angle = static_cast<float>((now / 100ULL) % 360ULL) * kDegToRad;
        const float dist = 10.0f + static_cast<float>((now / 37ULL) % 18ULL);
        const Vector3 dropPos{myPos.x + std::cos(angle) * dist, myPos.y + std::sin(angle) * dist, myPos.z + 32.0f, 0.0f};
        QueueAction("sandbox-car-rain", [dropPos] {
            auto& s = State();
            if (!s.sandboxCarRain || s.spawnedEntities.size() >= 24) return;
            Vehicle v{};
            const uint64_t vehKey = s.favoriteVehicleKey != 0 ? s.favoriteVehicleKey : 0x4892BE1F9E76DE37ULL;
            if (spawnVehicle(vehKey, dropPos, 0.0f, &v) && v.valid()) {
                entityOwnerSet(v, "vitch");
                ENTITY::SET_ENTITY_VELOCITY(v, Vector3{0.0f, 0.0f, -14.0f, 0.0f});
                s.spawnedEntities.push_back(v);
            }
        }, true);
    }

    // ---- Fire Trail (spawns brief fire behind moving player/car every 350ms) ----
    if (st.sandboxFireTrail && (now - g_lastFireTrailMs >= 350)) {
        const Entity subj = myCar.valid() ? myCar : me;
        if (ENTITY::GET_ENTITY_SPEED(subj) > 2.0f) {
            g_lastFireTrailMs = now;
            const Vector3 behind = ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(subj, Vector3{0.0f, myCar.valid() ? -3.2f : -1.2f, -0.6f, 0.0f});
            FIRE::START_SCRIPT_FIRE(behind, 3.0f, 0, 1.0f, 0);
        }
    }

    // ---- Earthquake (camera shake + jitter on nearby vehicles) ----
    if (st.sandboxEarthquake && (now - g_lastQuakeMs >= 220)) {
        g_lastQuakeMs = now;
        CAM::SHAKE_GAMEPLAY_CAM(0, 0.55f);
        Entity vehs[16] = {};
        const int n = worldGetNear(VH_WORLD_VEHICLES, &myPos, 55.0f, vehs, 16);
        const float jx = ((now % 2) == 0 ? 1.0f : -1.0f) * 2.5f;
        for (int i = 0; i < n && i < 16; ++i) {
            const Entity c = vehs[i];
            if (!c.valid() || c == myCar || !ENTITY::DOES_ENTITY_EXIST(c)) continue;
            ENTITY::APPLY_FORCE_TO_ENTITY_CENTER_OF_MASS(
                c, 1, Vector3{jx, -jx, 2.2f, 0.0f}, FALSE, FALSE, TRUE, TRUE);
        }
    }
}

}  // namespace

void TriggerShockwavePulse(VItchState& st) {
    safety::RunGuarded(ModuleId::Sandbox, "shockwave-pulse", [&] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;
        const Vector3 myPos = ENTITY::GET_ENTITY_COORDS(me, FALSE);
        const Vehicle myCar = PED::GET_VEHICLE_PED_IS_USING(me, FALSE);
        Entity ents[kMaxEntities] = {};
        const int nVeh = std::max(0, std::min(12, worldGetNear(VH_WORLD_VEHICLES, &myPos, 28.0f, ents, 12)));
        const int nPed = std::max(0, std::min(12, worldGetNear(VH_WORLD_PEDS, &myPos, 28.0f, ents + nVeh, 12)));
        int pushed = 0;
        for (int i = 0; i < nVeh + nPed; ++i) {
            const Entity e = ents[i];
            if (!e.valid() || e == me || e == myCar || !ENTITY::DOES_ENTITY_EXIST(e)) continue;
            bool isSquad = false;
            for (const Entity& g : st.squadPeds) { if (g == e) { isSquad = true; break; } }
            if (isSquad) continue;
            const Vector3 ep = ENTITY::GET_ENTITY_COORDS(e, FALSE);
            const float dx = ep.x - myPos.x;
            const float dy = ep.y - myPos.y;
            const float d = std::sqrt(dx * dx + dy * dy) + 0.25f;
            ENTITY::SET_ENTITY_VELOCITY(e, Vector3{(dx / d) * 32.0f, (dy / d) * 32.0f, 14.0f, 0.0f});
            ++pushed;
        }
        CAM::SHAKE_GAMEPLAY_CAM(0, 0.45f);
        char msg[64];
        std::snprintf(msg, sizeof(msg), "VItch: Shockwave blasted %d targets", pushed);
        showNotification(msg);
    });
}

void TickSandbox(VItchState& st, bool stickyTick) {
    const bool active = std::fabs(st.trafficDensity - 1.0f) > 0.01f ||
                        std::fabs(st.pedDensity - 1.0f) > 0.01f ||
                        st.noRandomCops || g_prevNoCops ||
                        st.noRandomTrains || g_prevNoTrains ||
                        st.noRandomBoats || g_prevNoBoats ||
                        st.rainOverrideActive || st.windOverrideActive ||
                        st.wetnessOverrideActive || st.waveOverrideActive ||
                        st.followPcClock ||
                        st.sandboxBlackHole || st.sandboxVortex ||
                        st.sandboxRepulsor || st.sandboxSuperPunch ||
                        st.sandboxFreezeTraffic || g_prevFreezeTraffic ||
                        st.sandboxStreetRiot || st.sandboxPedsFlee ||
                        st.sandboxGroundSlam || st.sandboxGravityInvert ||
                        st.sandboxCarRain || st.sandboxFireTrail || st.sandboxEarthquake;
    if (!active) return;

    safety::RunGuarded(ModuleId::Sandbox, "tick-sandbox", [&] {
        TickSandboxInner(st, stickyTick);
    });
}

void CleanupSandbox(VItchState& st) {
    safety::RunGuarded(ModuleId::Sandbox, "cleanup-sandbox", [&] {
        UnfreezeTrackedVehicles(st);
        if (st.rainOverrideActive) MISC::SET_RAIN(-1.0f);
        if (st.windOverrideActive) MISC::SET_WIND_SPEED(-1.0f);
        if (st.wetnessOverrideActive) MISC::VI_SET_WETNESS_OVERRIDE(-1.0f);
        if (st.waveOverrideActive) WATER::SET_CALMED_WAVE_HEIGHT_SCALER(1.0f);
        if (st.thermalVision) GRAPHICS::SET_SEETHROUGH(FALSE);
        if (st.noRandomCops || g_prevNoCops) PED::SET_CREATE_RANDOM_COPS(TRUE);
        if (st.noRandomTrains || g_prevNoTrains) VEHICLE::SET_RANDOM_TRAINS(TRUE);
        if (st.noRandomBoats || g_prevNoBoats) VEHICLE::SET_RANDOM_BOATS(TRUE);
    });

    g_prevNoCops = false;
    g_prevNoTrains = false;
    g_prevNoBoats = false;
    g_prevFreezeTraffic = false;

    st.followPcClock = false;
    st.thermalVision = false;
    st.rainOverrideActive = false;
    st.rainIntensity = 0.0f;
    st.windOverrideActive = false;
    st.windSpeed = 0.0f;
    st.wetnessOverrideActive = false;
    st.wetnessLevel = 0.0f;
    st.waveOverrideActive = false;
    st.waveHeightScale = 1.0f;
    st.trafficDensity = 1.0f;
    st.pedDensity = 1.0f;
    st.noRandomCops = false;
    st.noRandomTrains = false;
    st.noRandomBoats = false;
    st.sandboxBlackHole = false;
    st.sandboxVortex = false;
    st.sandboxRepulsor = false;
    st.sandboxSuperPunch = false;
    st.sandboxFreezeTraffic = false;
    st.sandboxStreetRiot = false;
    st.sandboxPedsFlee = false;
    st.sandboxGroundSlam = false;
    st.sandboxGravityInvert = false;
    st.sandboxCarRain = false;
    st.sandboxFireTrail = false;
    st.sandboxEarthquake = false;
}

void SetRainIntensity(VItchState& st, bool enable, float intensity) {
    st.rainOverrideActive = enable;
    st.rainIntensity = std::clamp(intensity, 0.0f, 1.0f);
    safety::RunGuarded(ModuleId::Sandbox, "set-rain", [&] {
        MISC::SET_RAIN(st.rainOverrideActive ? st.rainIntensity : -1.0f);
    });
}

void SetWindSpeed(VItchState& st, bool enable, float speed) {
    st.windOverrideActive = enable;
    st.windSpeed = std::clamp(speed, 0.0f, 12.0f);
    safety::RunGuarded(ModuleId::Sandbox, "set-wind", [&] {
        MISC::SET_WIND_SPEED(st.windOverrideActive ? st.windSpeed : -1.0f);
    });
}

void SetWetnessLevel(VItchState& st, bool enable, float level) {
    st.wetnessOverrideActive = enable;
    st.wetnessLevel = std::clamp(level, 0.0f, 1.0f);
    safety::RunGuarded(ModuleId::Sandbox, "set-wetness", [&] {
        MISC::VI_SET_WETNESS_OVERRIDE(st.wetnessOverrideActive ? st.wetnessLevel : -1.0f);
    });
}

void SetWaveHeightScale(VItchState& st, bool enable, float scale) {
    st.waveOverrideActive = enable;
    st.waveHeightScale = std::clamp(scale, 0.0f, 5.0f);
    safety::RunGuarded(ModuleId::Sandbox, "set-waves", [&] {
        WATER::SET_CALMED_WAVE_HEIGHT_SCALER(st.waveOverrideActive ? st.waveHeightScale : 1.0f);
    });
}

void SetThermalVision(VItchState& st, bool enable) {
    st.thermalVision = enable;
    safety::RunGuarded(ModuleId::Sandbox, "set-thermal", [&] {
        GRAPHICS::SET_SEETHROUGH(st.thermalVision ? TRUE : FALSE);
    });
}

void ClearPoliceHeat(VItchState&) {
    safety::RunGuarded(ModuleId::Sandbox, "clear-police-heat", [] {
        const BOOL ok = gameFieldSet(Entity{}, "police.heat_tier", 0.0);
        showNotification(ok ? "VItch: cleared post-wanted police heat"
                            : "VItch: police.heat_tier unavailable on this build");
    });
}

void WipePoliceKnownLook(VItchState&) {
    safety::RunGuarded(ModuleId::Sandbox, "wipe-police-look", [] {
        const BOOL a = gameFieldSet(Entity{}, "police.known_look.appearance", 0.0);
        const BOOL c = gameFieldSet(Entity{}, "police.known_look.clothing", 0.0);
        const BOOL v = gameFieldSet(Entity{}, "police.known_look.vehicle", 0.0);
        showNotification((a || c || v) ? "VItch: wiped police description (face, clothes, car)"
                                       : "VItch: police known_look fields unavailable");
    });
}

void RefreshRelationshipValue(VItchState& st) {
    safety::RunGuarded(ModuleId::Sandbox, "get-relationship", [&] {
        double val = 50.0;
        if (gameFieldGet(Entity{}, "relationship.value", &val)) {
            st.relationshipValue = std::clamp(val, 0.0, 100.0);
            st.relationshipLoaded = true;
        }
    });
}

void SetRelationshipValue(VItchState& st, double value) {
    st.relationshipValue = std::clamp(value, 0.0, 100.0);
    st.relationshipLoaded = true;
    safety::RunGuarded(ModuleId::Sandbox, "set-relationship", [&] {
        const BOOL ok = gameFieldSet(Entity{}, "relationship.value", st.relationshipValue);
        if (!ok) {
            showNotification("VItch: relationship.value unavailable on this build");
        }
    });
}

}  // namespace vitch::sandbox
