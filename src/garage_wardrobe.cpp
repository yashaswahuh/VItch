#include "garage_wardrobe.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "bridge.hpp"
#include "catalog.hpp"
#include "safety.hpp"

namespace vitch::garage_wardrobe {

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kDegToRad = kPi / 180.0f;

void CamAnglesToForward(float pitchDeg, float yawDeg, Vector3& fwd) noexcept {
    const float p = pitchDeg * kDegToRad;
    const float y = yawDeg * kDegToRad;
    const float cp = std::cos(p);
    fwd = Vector3{-std::sin(y) * cp, std::cos(y) * cp, std::sin(p), 0.0f};
}

float ProbeGroundZSimple(float x, float y, float startZ) noexcept {
    alignas(16) float zBuf[4] = {};
    alignas(16) float nBuf[4] = {};
    if (MISC::GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD(Vector3{x, y, startZ + 1.5f, 0.0f},
                                                   reinterpret_cast<Any>(zBuf),
                                                   reinterpret_cast<Any>(nBuf))) {
        return zBuf[0];
    }
    return startZ;
}

}  // namespace

bool IsAnimalName(const std::string& id, const std::string& cat) {
    if (cat == "Animals") return true;
    return id.rfind("a_c_", 0) == 0;
}

bool IsBirdName(const std::string& id) {
    return id.find("bird") != std::string::npos ||
           id.find("gull") != std::string::npos ||
           id.find("crow") != std::string::npos ||
           id.find("hawk") != std::string::npos ||
           id.find("eagle") != std::string::npos ||
           id.find("pigeon") != std::string::npos ||
           id.find("pelican") != std::string::npos ||
           id.find("flamingo") != std::string::npos ||
           id.find("heron") != std::string::npos ||
           id.find("owl") != std::string::npos ||
           id.find("duck") != std::string::npos;
}

// ---- Persistent Vehicle Garage ---------------------------------------------

void SaveCurrentVehicleToGarage(VItchState& st) {
    safety::RunGuarded(ModuleId::Vehicle, "garage-save", [&] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        const Vehicle car = me.valid() ? PED::GET_VEHICLE_PED_IS_USING(me, FALSE) : Vehicle{};
        if (!car.valid() || !ENTITY::DOES_ENTITY_EXIST(car)) {
            showNotification("VItch: enter a vehicle first to save to Garage");
            return;
        }
        if (st.garage.size() >= 64) {
            showNotification("VItch: Garage is full (64 builds max)");
            return;
        }

        const uint64_t modelHash = vh::invoke<uint64_t>(0x6DEF2C9A2589560Cull, car);
        if (modelHash == 0) {
            showNotification("VItch: could not read vehicle model");
            return;
        }

        SavedVehicleBuild build;
        build.modelKey = modelHash;

        // Resolve human-readable name from vehicle catalogue if present
        std::string modelName;
        for (const auto& v : catalog::Vehicles()) {
            if (v.key64 == modelHash || static_cast<uint32_t>(v.key64) == static_cast<uint32_t>(modelHash)) {
                modelName = v.name;
                build.modelKey = v.key64;
                break;
            }
        }
        char label[96];
        if (!modelName.empty()) {
            std::snprintf(label, sizeof(label), "%s #%zu", modelName.c_str(), st.garage.size() + 1);
        } else {
            std::snprintf(label, sizeof(label), "Build #%zu", st.garage.size() + 1);
        }
        build.name = label;

        char plateBuf[16] = {};
        if (vehiclePlateGet(car, plateBuf, sizeof(plateBuf)) && plateBuf[0]) {
            build.plate = plateBuf;
        } else if (st.customPlate != "NONE") {
            build.plate = st.customPlate;
        }

        uint32_t partsBuf[256] = {};
        const int partCount = getVehicleParts(car, partsBuf, 256);
        if (partCount > 0) {
            const int capped = std::min(partCount, 256);
            build.parts.assign(partsBuf, partsBuf + capped);
        }

        build.hasCustomHandling = st.vehHandlingDirty && (car == st.lastTunedVehicle);
        if (build.hasCustomHandling) {
            build.grip = st.vehGrip;
            build.brakeForce = st.vehBrake;
            build.speedCap = st.vehTopSpeedCap;
            build.steerLock = st.vehSteerLock;
            build.tractionBias = st.vehTractionBias;
            build.brakeBias = st.vehBrakeBias;
            build.handbrake = st.vehHandbrake;
            build.upshift = st.vehUpshift;
            build.massScale = st.vehMassScale;
            build.turnCap = st.vehTurnCap;
        }

        st.garage.push_back(std::move(build));
        bridge::SaveGarage(st);

        char msg[128];
        std::snprintf(msg, sizeof(msg), "Saved %s (%zu parts)",
                      st.garage.back().name.c_str(), st.garage.back().parts.size());
        showNotification(msg);
    });
}

void SpawnGarageVehicle(VItchState& st, size_t idx) {
    if (idx >= st.garage.size()) return;
    const SavedVehicleBuild build = st.garage[idx];

    QueueAction("garage-spawn", [build] {
        auto& stRef = State();
        if (build.modelKey == 0) return;

        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid() || !ENTITY::DOES_ENTITY_EXIST(me)) return;

        const Vector3 pos = ENTITY::GET_ENTITY_COORDS(me, FALSE);
        const float heading = ENTITY::GET_ENTITY_HEADING(me);
        const Vector3 spawnPos{
            pos.x - std::sin(heading) * 5.2f,
            pos.y + std::cos(heading) * 5.2f,
            pos.z + 0.4f,
            0.0f
        };

        Vehicle veh{};
        if (!spawnVehicle(build.modelKey, spawnPos, heading, &veh) || !veh.valid()) {
            showNotification("VItch Garage: failed to spawn saved vehicle");
            return;
        }

        // Apply plate immediately before the game bakes it (~1s window)
        if (!build.plate.empty() && build.plate != "NONE") {
            vehiclePlateSet(veh, build.plate.c_str());
        }

        // Re-apply all saved parts (paint, rims, tints, neon, body, performance)
        for (uint32_t pid : build.parts) {
            if (pid != 0) addVehiclePart(veh, pid);
        }

        // Re-apply saved handling snapshot if recorded
        if (build.hasCustomHandling) {
            vehicleHandlingSet(veh, VH_HANDLING_GRIP, std::clamp(build.grip, 0.1f, 9.5f));
            vehicleHandlingSet(veh, VH_HANDLING_BRAKE_FORCE, std::clamp(build.brakeForce, 0.1f, 9.5f));
            vehicleHandlingSet(veh, VH_HANDLING_SPEED_CAP, std::clamp(build.speedCap, 10.0f, 400.0f));
            vehicleHandlingSet(veh, VH_HANDLING_STEERING_LOCK, std::clamp(build.steerLock, 0.1f, 1.50f));
            vehicleHandlingSet(veh, VH_HANDLING_TRACTION_BIAS, std::clamp(build.tractionBias, 0.05f, 0.95f));
            vehicleHandlingSet(veh, VH_HANDLING_BRAKE_BIAS, std::clamp(build.brakeBias, 0.05f, 0.95f));
            vehicleHandlingSet(veh, VH_HANDLING_HANDBRAKE_FORCE, std::clamp(build.handbrake, 0.1f, 9.5f));
            vehicleHandlingSet(veh, VH_HANDLING_UPSHIFT, std::clamp(build.upshift, 0.3f, 2.5f));
            vehicleHandlingSet(veh, VH_HANDLING_TURN_CAP, std::clamp(build.turnCap, 0.5f, 15.0f));
            if (std::fabs(build.massScale - 1.0f) > 0.01f) {
                float baseMass = 1500.0f;
                if (vehicleHandlingGet(veh, VH_HANDLING_MASS, &baseMass) && baseMass > 10.0f) {
                    vehicleHandlingSet(veh, VH_HANDLING_MASS, baseMass * std::clamp(build.massScale, 0.2f, 5.0f));
                }
            }
            stRef.lastTunedVehicle = veh;
        }

        if (stRef.vehDespawnPrev && stRef.lastSpawnedVehicle.valid() &&
            stRef.lastSpawnedVehicle != veh && ENTITY::DOES_ENTITY_EXIST(stRef.lastSpawnedVehicle)) {
            Entity old = stRef.lastSpawnedVehicle;
            ENTITY::SET_ENTITY_AS_NO_LONGER_NEEDED(reinterpret_cast<Any>(&old));
            ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&old));
        }

        entityOwnerSet(veh, "vitch");
        VEHICLE::SET_VEHICLE_ON_GROUND_PROPERLY(veh, FALSE, 0, FALSE);
        VEHICLE::SET_VEHICLE_DIRT_LEVEL(veh, 0.0f);
        stRef.spawnedEntities.push_back(veh);
        stRef.lastSpawnedVehicle = veh;

        if (stRef.vehSpawnInside) {
            PED::SET_PED_INTO_VEHICLE(me, veh, -1);
        }

        char msg[128];
        std::snprintf(msg, sizeof(msg), "Spawned %s", build.name.c_str());
        showNotification(msg);
    }, true);
}

void DeleteGarageVehicle(VItchState& st, size_t idx) {
    if (idx >= st.garage.size()) return;
    const std::string removed = st.garage[idx].name;
    st.garage.erase(st.garage.begin() + static_cast<std::ptrdiff_t>(idx));
    bridge::SaveGarage(st);
    char msg[128];
    std::snprintf(msg, sizeof(msg), "Removed %s", removed.c_str());
    showNotification(msg);
}

// ---- Save-Safe Model Changer, Ped Spawner & Animal Abilities ---------------

bool ChangePlayerModel(VItchState& st, uint64_t modelKey, const char* label,
                       bool isAnimal, bool isBird) {
    if (modelKey == 0) return false;
    if (autosaveRunning() == 1) {
        showNotification("VItch: wait for autosave to finish before changing model");
        return false;
    }

    const Ped cur = PLAYER::PLAYER_PED_ID();
    if (!cur.valid() || !ENTITY::DOES_ENTITY_EXIST(cur)) return false;

    if (st.modelSwapped && st.activeModelKey == modelKey &&
        st.activeSwappedPed.valid() && cur == st.activeSwappedPed) {
        char msg[96];
        std::snprintf(msg, sizeof(msg), "Already %s", label ? label : "this model");
        showNotification(msg);
        return true;
    }

    const Vehicle inCar = PED::GET_VEHICLE_PED_IS_USING(cur, FALSE);
    if (inCar.valid() && ENTITY::DOES_ENTITY_EXIST(inCar)) {
        showNotification("Exit vehicle first");
        return false;
    }

    const Vector3 pos = ENTITY::GET_ENTITY_COORDS(cur, FALSE);
    const float heading = ENTITY::GET_ENTITY_HEADING(cur);
    const float gz = ProbeGroundZSimple(pos.x, pos.y, pos.z);
    const Vector3 spawnPos{pos.x, pos.y, gz, 0.0f};

    Ped newPed{};
    if (!spawnPed(modelKey, spawnPos, heading, &newPed) || !newPed.valid()) {
        showNotification("Model unavailable");
        return false;
    }

    // Stash the original lead + model key + outfit on first swap so RestoreOriginalLead ALWAYS recovers.
    const bool wasSwapped = st.modelSwapped;
    Ped prevSwapped{};
    if (!wasSwapped) {
        st.originalLeadPed = cur;
        st.originalLeadModelKey = vh::invoke<uint64_t>(0x6DEF2C9A2589560Cull, cur);
        if (st.originalLeadOutfitId != 0) outfitRelease(st.originalLeadOutfitId);
        st.originalLeadOutfitId = outfitSave(cur);
        ENTITY::SET_ENTITY_AS_MISSION_ENTITY(cur, TRUE, TRUE);
        ENTITY::SET_ENTITY_VISIBLE(cur, FALSE);
        ENTITY::FREEZE_ENTITY_POSITION(cur, TRUE);
        ENTITY::SET_ENTITY_INVINCIBLE(cur, TRUE);
    } else if (st.activeSwappedPed.valid() && st.activeSwappedPed != st.originalLeadPed &&
               ENTITY::DOES_ENTITY_EXIST(st.activeSwappedPed)) {
        prevSwapped = st.activeSwappedPed;
    }

    entityOwnerSet(newPed, "vitch");
    ENTITY::SET_ENTITY_VISIBLE(newPed, TRUE);

    // Engage Save Guard BEFORE switching ped so no autosave or pause save can slip through.
    holdGameSaves(1500);
    holdPauseSave(1500, "Restore original character before saving");
    st.saveGuardEngaged = true;

    _UNNAMED::VI_CHANGE_PLAYER_PED(PLAYER::GET_PLAYER_INDEX(), newPed, FALSE, TRUE, FALSE);
    WAIT(0);

    // Verify the game actually switched the player into newPed; if refused, delete newPed and revert!
    if (PLAYER::PLAYER_PED_ID() != newPed) {
        if (ENTITY::DOES_ENTITY_EXIST(newPed)) {
            Entity failEnt = newPed;
            ENTITY::SET_ENTITY_AS_MISSION_ENTITY(failEnt, TRUE, TRUE);
            ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&failEnt));
        }
        if (!wasSwapped && ENTITY::DOES_ENTITY_EXIST(cur)) {
            ENTITY::FREEZE_ENTITY_POSITION(cur, FALSE);
            ENTITY::SET_ENTITY_VISIBLE(cur, TRUE);
            ENTITY::SET_ENTITY_INVINCIBLE(cur, st.godMode ? TRUE : FALSE);
            if (st.originalLeadOutfitId != 0) {
                outfitRelease(st.originalLeadOutfitId);
                st.originalLeadOutfitId = 0;
            }
            st.originalLeadPed = Ped{};
            st.originalLeadModelKey = 0;
        }
        showNotification("Swap blocked here");
        return false;
    }

    st.modelSwapped = true;
    st.activeSwappedPed = newPed;
    st.activeModelKey = modelKey;
    st.activeModelName = label ? label : "Custom Model";
    st.activeModelIsAnimal = isAnimal;
    st.activeModelIsBird = isBird;

    if (prevSwapped.valid() && prevSwapped != newPed && ENTITY::DOES_ENTITY_EXIST(prevSwapped)) {
        Entity prev = prevSwapped;
        ENTITY::SET_ENTITY_AS_MISSION_ENTITY(prev, TRUE, TRUE);
        ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&prev));
    }

    char msg[128];
    std::snprintf(msg, sizeof(msg), "Model: %s", st.activeModelName.c_str());
    showNotification(msg);
    return true;
}

void BecomeNearestNpc(VItchState& st) {
    const Ped me = PLAYER::PLAYER_PED_ID();
    if (!me.valid() || !ENTITY::DOES_ENTITY_EXIST(me)) return;

    Entity target{};
    if (st.telemetry.hasHit && st.telemetry.hitEntity.valid() &&
        ENTITY::DOES_ENTITY_EXIST(st.telemetry.hitEntity) &&
        ENTITY::IS_ENTITY_A_PED(st.telemetry.hitEntity) &&
        st.telemetry.hitEntity != me) {
        target = st.telemetry.hitEntity;
    } else {
        const Vector3 pos = ENTITY::GET_ENTITY_COORDS(me, FALSE);
        Entity nearPeds[16] = {};
        const int n = worldGetNear(VH_WORLD_PEDS, &pos, 30.0f, nearPeds, 16);
        for (int i = 0; i < n && i < 16; ++i) {
            if (nearPeds[i].valid() && nearPeds[i] != me && nearPeds[i] != st.originalLeadPed &&
                ENTITY::DOES_ENTITY_EXIST(nearPeds[i])) {
                target = nearPeds[i];
                break;
            }
        }
    }

    if (!target.valid()) {
        showNotification("VItch: no nearby NPC within 30m");
        return;
    }

    uint64_t key = vh::invoke<uint64_t>(0x6DEF2C9A2589560Cull, target);
    if (key == 0) {
        showNotification("VItch: could not read NPC model");
        return;
    }

    std::string nm = "Nearest NPC";
    bool isAnimal = false;
    bool isBird = false;
    for (const auto& p : catalog::Peds()) {
        if (p.key64 == key || static_cast<uint32_t>(p.key64) == static_cast<uint32_t>(key)) {
            if (p.key64 != 0) key = p.key64;
            nm = p.name;
            isAnimal = IsAnimalName(p.id, p.category);
            isBird = IsBirdName(p.id);
            break;
        }
    }

    QueueAction("become-npc", [key, nm, isAnimal, isBird] {
        ChangePlayerModel(State(), key, nm.c_str(), isAnimal, isBird);
    }, true);
}

void RestoreOriginalLead(VItchState& st, bool fromSanitize) {
    if (!st.modelSwapped) return;

    const Ped cur = PLAYER::PLAYER_PED_ID();
    Vector3 pos{};
    float heading = 0.0f;
    if (cur.valid() && ENTITY::DOES_ENTITY_EXIST(cur)) {
        pos = ENTITY::GET_ENTITY_COORDS(cur, FALSE);
        heading = ENTITY::GET_ENTITY_HEADING(cur);
    }

    const float gz = ProbeGroundZSimple(pos.x, pos.y, pos.z);
    const Vector3 restorePos{pos.x, pos.y, gz, 0.0f};
    const bool hasLead = st.originalLeadPed.valid() && ENTITY::DOES_ENTITY_EXIST(st.originalLeadPed);
    Ped restoredPed{};

    if (hasLead) {
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(st.originalLeadPed, restorePos, FALSE, FALSE, FALSE, 0.0f);
        ENTITY::SET_ENTITY_HEADING(st.originalLeadPed, heading);
        ENTITY::FREEZE_ENTITY_POSITION(st.originalLeadPed, FALSE);
        ENTITY::SET_ENTITY_VISIBLE(st.originalLeadPed, TRUE);
        ENTITY::SET_ENTITY_INVINCIBLE(st.originalLeadPed, st.godMode ? TRUE : FALSE);
        _UNNAMED::VI_CHANGE_PLAYER_PED(PLAYER::GET_PLAYER_INDEX(), st.originalLeadPed, FALSE, TRUE, FALSE);
        restoredPed = st.originalLeadPed;
    } else if (!fromSanitize) {
        // Fallback if original ped streamed out: respawn exact saved protagonist model + outfit!
        const uint64_t leadKey = (st.originalLeadModelKey != 0) ? st.originalLeadModelKey : 0x6B13B6B43F959856ULL;
        Ped freshLead{};
        if (spawnPed(leadKey, restorePos, heading, &freshLead) && freshLead.valid()) {
            if (st.originalLeadOutfitId != 0) {
                outfitApply(freshLead, st.originalLeadOutfitId);
            }
            ENTITY::SET_ENTITY_VISIBLE(freshLead, TRUE);
            _UNNAMED::VI_CHANGE_PLAYER_PED(PLAYER::GET_PLAYER_INDEX(), freshLead, FALSE, TRUE, FALSE);
            WAIT(0);
            restoredPed = freshLead;
        }
    }

    if (restoredPed.valid()) {
        if (st.activeSwappedPed.valid() && st.activeSwappedPed != restoredPed &&
            ENTITY::DOES_ENTITY_EXIST(st.activeSwappedPed)) {
            Entity old = st.activeSwappedPed;
            ENTITY::SET_ENTITY_AS_MISSION_ENTITY(old, TRUE, TRUE);
            ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&old));
        }
    } else if (!fromSanitize) {
        showNotification("Could not restore character");
        return;
    }

    if (st.originalLeadOutfitId != 0) {
        outfitRelease(st.originalLeadOutfitId);
        st.originalLeadOutfitId = 0;
    }
    st.modelSwapped = false;
    st.originalLeadPed = Ped{};
    st.originalLeadModelKey = 0;
    st.activeSwappedPed = Ped{};
    st.activeModelKey = 0;
    st.activeModelName.clear();
    st.activeModelIsAnimal = false;
    st.activeModelIsBird = false;

    if (!fromSanitize) {
        showNotification("Character restored");
    }
}

bool SpawnWorldPed(VItchState& st, uint64_t modelKey, const char* label, int behavior) {
    if (modelKey == 0) return false;
    const Ped me = PLAYER::PLAYER_PED_ID();
    if (!me.valid() || !ENTITY::DOES_ENTITY_EXIST(me)) return false;

    const Vector3 pos = ENTITY::GET_ENTITY_COORDS(me, FALSE);
    const float heading = ENTITY::GET_ENTITY_HEADING(me);
    const float sx = pos.x - std::sin(heading) * 3.2f;
    const float sy = pos.y + std::cos(heading) * 3.2f;
    const float gz = ProbeGroundZSimple(sx, sy, pos.z);

    Ped ped{};
    if (!spawnPed(modelKey, Vector3{sx, sy, gz, 0.0f}, heading + kPi, &ped) || !ped.valid()) {
        showNotification("VItch: failed to spawn ped");
        return false;
    }

    entityOwnerSet(ped, "vitch");
    if (behavior == 2) {
        // Friendly Bodyguard
        PED::SET_PED_AS_GROUP_MEMBER(ped, PED::GET_PED_GROUP_INDEX(me));
        ENTITY::SET_ENTITY_INVINCIBLE(ped, st.squadGodMode ? TRUE : FALSE);
        const auto& weps = catalog::SquadWeapons();
        if (!weps.empty()) {
            const int wi = std::clamp(st.selectedSquadWeaponIdx, 0, static_cast<int>(weps.size()) - 1);
            giveWeapon(ped, weps[static_cast<size_t>(wi)].hash);
        }
        st.squadPeds.push_back(ped);
    } else if (behavior == 3) {
        // Hostile
        giveWeapon(ped, 0x63701876U);
        TASK::TASK_COMBAT_HATED_TARGETS_AROUND_PED(ped, 45.0f);
        st.spawnedEntities.push_back(ped);
    } else {
        st.spawnedEntities.push_back(ped);
    }

    char msg[128];
    std::snprintf(msg, sizeof(msg), "VItch: spawned %s", label ? label : "ped");
    showNotification(msg);
    return true;
}

void AnimalJump(VItchState& st) {
    if (!st.modelSwapped || !st.activeModelIsAnimal) {
        showNotification("VItch: switch to an animal model first");
        return;
    }
    safety::RunGuarded(ModuleId::Player, "animal-jump", [] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;
        const Vector3 fwd = ENTITY::GET_ENTITY_FORWARD_VECTOR(me);
        ENTITY::APPLY_FORCE_TO_ENTITY_CENTER_OF_MASS(
            me, 1, Vector3{fwd.x * 4.5f, fwd.y * 4.5f, 7.5f, 0.0f}, FALSE, FALSE, TRUE, TRUE);
    });
}

void AnimalAttackNearest(VItchState& st) {
    if (!st.modelSwapped || !st.activeModelIsAnimal) {
        showNotification("VItch: switch to an animal model first");
        return;
    }
    safety::RunGuarded(ModuleId::Player, "animal-attack", [&] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;
        const Vector3 pos = ENTITY::GET_ENTITY_COORDS(me, FALSE);
        Entity nearPeds[12] = {};
        const int n = worldGetNear(VH_WORLD_PEDS, &pos, 15.0f, nearPeds, 12);
        for (int i = 0; i < n && i < 12; ++i) {
            if (nearPeds[i].valid() && nearPeds[i] != me && nearPeds[i] != st.originalLeadPed &&
                ENTITY::DOES_ENTITY_EXIST(nearPeds[i])) {
                const Vector3 tp = ENTITY::GET_ENTITY_COORDS(nearPeds[i], FALSE);
                const float dx = tp.x - pos.x, dy = tp.y - pos.y, dz = tp.z - pos.z;
                const float d2 = dx * dx + dy * dy + dz * dz;
                if (d2 <= 16.0f) {
                    const int hp = ENTITY::GET_ENTITY_HEALTH(nearPeds[i]);
                    ENTITY::SET_ENTITY_HEALTH(nearPeds[i], std::max(0, hp - 60), me, FALSE, FALSE);
                    ENTITY::APPLY_FORCE_TO_ENTITY_CENTER_OF_MASS(
                        nearPeds[i], 1, Vector3{dx * 2.0f, dy * 2.0f, 3.0f, 0.0f}, FALSE, FALSE, TRUE, TRUE);
                    showNotification("VItch: animal lunge hit!");
                } else {
                    TASK::TASK_COMBAT_HATED_TARGETS_AROUND_PED(me, 15.0f);
                }
                return;
            }
        }
        showNotification("VItch: no nearby target within 15m");
    });
}

void AnimalBirdFly(VItchState& st) {
    if (!st.modelSwapped || !st.activeModelIsBird) {
        showNotification("VItch: switch to a bird model first");
        return;
    }
    safety::RunGuarded(ModuleId::Player, "animal-bird-fly", [] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;
        const Vector3 camRot = CAM::GET_GAMEPLAY_CAM_ROT(2);
        Vector3 fwd{};
        CamAnglesToForward(camRot.x, camRot.z, fwd);
        ENTITY::SET_ENTITY_VELOCITY(me, Vector3{fwd.x * 16.0f, fwd.y * 16.0f, std::max(5.5f, fwd.z * 14.0f + 4.0f), 0.0f});
    });
}

namespace {

struct CategoryNameEntry {
    uint32_t hash;
    const char* name;
    bool anatomical;
};

constexpr CategoryNameEntry kKnownCategories[] = {
    // Anatomical / body / hair (protected from Strip Clothes)
    {Joaat("heads"), "Head", true},
    {Joaat("head"), "Head", true},
    {Joaat("face"), "Face", true},
    {Joaat("ears"), "Ears", true},
    {Joaat("scalp"), "Scalp", true},
    {Joaat("bodies_upper"), "Upper Body", true},
    {Joaat("bodies_lower"), "Lower Body", true},
    {Joaat("bodies"), "Body", true},
    {Joaat("body"), "Body", true},
    {Joaat("torsos"), "Torso", true},
    {Joaat("torso"), "Torso", true},
    {Joaat("upper_body"), "Upper Body", true},
    {Joaat("lower_body"), "Lower Body", true},
    {Joaat("arms"), "Arms", true},
    {Joaat("arm"), "Arm", true},
    {Joaat("hands"), "Hands", true},
    {Joaat("hand"), "Hand", true},
    {Joaat("legs"), "Legs", true},
    {Joaat("leg"), "Leg", true},
    {Joaat("skin"), "Skin", true},
    {Joaat("skin_tone"), "Skin Tone", true},
    {Joaat("hair"), "Hair", true},
    {Joaat("hairs"), "Hair", true},
    {Joaat("hairstyle"), "Hair", true},
    {Joaat("hair_style"), "Hair", true},
    {Joaat("hair_000"), "Hair", true},
    {Joaat("beards_complete"), "Beard", true},
    {Joaat("beard"), "Beard", true},
    {Joaat("facial_hair"), "Facial Hair", true},
    {Joaat("mustaches"), "Mustache", true},
    {Joaat("mustache"), "Mustache", true},
    {Joaat("stubble"), "Stubble", true},
    {Joaat("eyebrows"), "Eyebrows", true},
    {Joaat("eyebrow"), "Eyebrows", true},
    {Joaat("eyelashes"), "Eyelashes", true},
    {Joaat("eyelash"), "Eyelashes", true},
    {Joaat("lashes"), "Eyelashes", true},
    {Joaat("eyes"), "Eyes", true},
    {Joaat("eye"), "Eyes", true},
    {Joaat("teeth"), "Teeth", true},
    {Joaat("nails"), "Nails", true},
    {Joaat("fingernails"), "Fingernails", true},
    {Joaat("toenails"), "Toenails", true},
    {Joaat("makeup"), "Makeup", true},
    {Joaat("blush"), "Blush", true},
    {Joaat("lipstick"), "Lipstick", true},
    {Joaat("eyeshadow"), "Eyeshadow", true},
    {Joaat("eyeliner"), "Eyeliner", true},
    {Joaat("blemishes"), "Blemishes", true},
    {Joaat("ageing"), "Ageing", true},
    {Joaat("complexion"), "Complexion", true},
    {Joaat("moles"), "Moles", true},
    {Joaat("freckles"), "Freckles", true},
    {Joaat("sun_damage"), "Sun Damage", true},
    {Joaat("chest_hair"), "Chest Hair", true},
    {Joaat("body_hair"), "Body Hair", true},
    {Joaat("pubic_hair"), "Body Hair", true},
    {Joaat("skeleton"), "Skeleton", true},
    {Joaat("ped_body"), "Body", true},
    {Joaat("base_body"), "Body", true},
    {Joaat("anatomy"), "Body", true},
    {Joaat("tattoo"), "Tattoo", true},
    {Joaat("tattoos"), "Tattoos", true},
    {Joaat("scar"), "Scar", true},
    {Joaat("scars"), "Scars", true},
    {Joaat("overlay"), "Overlay", true},
    {Joaat("overlays"), "Overlays", true},
    {Joaat("ped_head"), "Head", true},
    {Joaat("ped_hair"), "Hair", true},
    {Joaat("ped_torso"), "Torso", true},
    {Joaat("ped_legs"), "Legs", true},
    {Joaat("ped_hands"), "Hands", true},
    {Joaat("ped_arms"), "Arms", true},
    {Joaat("ped_eyes"), "Eyes", true},
    {Joaat("ped_teeth"), "Teeth", true},
    {Joaat("ped_nails"), "Nails", true},
    {Joaat("comp_head"), "Head", true},
    {Joaat("comp_hair"), "Hair", true},
    {Joaat("comp_body"), "Body", true},
    {Joaat("comp_eyes"), "Eyes", true},
    {Joaat("comp_teeth"), "Teeth", true},
    {Joaat("comp_beard"), "Beard", true},
    {Joaat("comp_eyebrows"), "Eyebrows", true},
    {Joaat("comp_eyelashes"), "Eyelashes", true},
    {Joaat("comp_nails"), "Nails", true},
    {Joaat("comp_skin"), "Skin", true},

    // Removable clothing, swimwear, underwear & accessories (RDR2/GTA6 MetaPed + standard)
    {Joaat("shirts_full"), "Shirt", false},
    {Joaat("shirts"), "Shirt", false},
    {Joaat("shirt"), "Shirt", false},
    {Joaat("tops"), "Top", false},
    {Joaat("top"), "Top", false},
    {Joaat("tshirts"), "T-Shirt", false},
    {Joaat("tshirt"), "T-Shirt", false},
    {Joaat("undershirts"), "Undershirt", false},
    {Joaat("undershirt"), "Undershirt", false},
    {Joaat("blouses"), "Blouse", false},
    {Joaat("blouse"), "Blouse", false},
    {Joaat("tanks"), "Tank Top", false},
    {Joaat("tank"), "Tank Top", false},
    {Joaat("tanktops"), "Tank Top", false},
    {Joaat("tanktop"), "Tank Top", false},
    {Joaat("crop_tops"), "Crop Top", false},
    {Joaat("croptops"), "Crop Top", false},
    {Joaat("sweaters"), "Sweater", false},
    {Joaat("sweater"), "Sweater", false},
    {Joaat("hoodies"), "Hoodie", false},
    {Joaat("hoodie"), "Hoodie", false},
    {Joaat("coats"), "Coat", false},
    {Joaat("coat"), "Coat", false},
    {Joaat("coats_closed"), "Coat", false},
    {Joaat("jackets"), "Jacket", false},
    {Joaat("jacket"), "Jacket", false},
    {Joaat("outerwear"), "Outerwear", false},
    {Joaat("vests"), "Vest", false},
    {Joaat("vest"), "Vest", false},
    {Joaat("armour"), "Armour", false},
    {Joaat("armor"), "Armour", false},
    {Joaat("cloaks"), "Cloak", false},
    {Joaat("cloak"), "Cloak", false},
    {Joaat("ponchos"), "Poncho", false},
    {Joaat("poncho"), "Poncho", false},
    {Joaat("dresses"), "Dress", false},
    {Joaat("dress"), "Dress", false},
    {Joaat("skirts"), "Skirt", false},
    {Joaat("skirt"), "Skirt", false},
    {Joaat("jumpsuits"), "Jumpsuit", false},
    {Joaat("jumpsuit"), "Jumpsuit", false},
    {Joaat("rompers"), "Romper", false},
    {Joaat("romper"), "Romper", false},
    {Joaat("overalls"), "Overalls", false},
    {Joaat("onesies"), "Onesie", false},
    {Joaat("onesie"), "Onesie", false},
    {Joaat("suits"), "Suit", false},
    {Joaat("suit"), "Suit", false},
    {Joaat("bra"), "Bra", false},
    {Joaat("bras"), "Bra", false},
    {Joaat("lingerie"), "Lingerie", false},
    {Joaat("lingerie_top"), "Lingerie Top", false},
    {Joaat("lingerie_bottom"), "Lingerie Bottom", false},
    {Joaat("underwear"), "Underwear", false},
    {Joaat("underwear_top"), "Underwear Top", false},
    {Joaat("underwear_bottom"), "Underwear Bottom", false},
    {Joaat("underwear_upper"), "Underwear Top", false},
    {Joaat("underwear_lower"), "Underwear Bottom", false},
    {Joaat("underpants"), "Underwear", false},
    {Joaat("panties"), "Underwear", false},
    {Joaat("panty"), "Underwear", false},
    {Joaat("thong"), "Underwear", false},
    {Joaat("briefs"), "Underwear", false},
    {Joaat("boxers"), "Underwear", false},
    {Joaat("bikini"), "Bikini", false},
    {Joaat("bikinis"), "Bikini", false},
    {Joaat("bikini_top"), "Bikini Top", false},
    {Joaat("bikini_bottom"), "Bikini Bottom", false},
    {Joaat("swimwear"), "Swimwear", false},
    {Joaat("swimwear_top"), "Swimwear Top", false},
    {Joaat("swimwear_bottom"), "Swimwear Bottom", false},
    {Joaat("swimsuit"), "Swimsuit", false},
    {Joaat("swim"), "Swimwear", false},
    {Joaat("swims"), "Swimwear", false},
    {Joaat("swim_top"), "Swim Top", false},
    {Joaat("swim_bottom"), "Swim Bottom", false},
    {Joaat("trunks"), "Swim Trunks", false},
    {Joaat("boardshorts"), "Boardshorts", false},
    {Joaat("intimates"), "Underwear", false},
    {Joaat("intimate"), "Underwear", false},
    {Joaat("modesty"), "Underwear", false},
    {Joaat("sleepwear"), "Sleepwear", false},
    {Joaat("pajamas"), "Pajamas", false},
    {Joaat("robe"), "Robe", false},
    {Joaat("pants"), "Pants", false},
    {Joaat("trousers"), "Trousers", false},
    {Joaat("jeans"), "Jeans", false},
    {Joaat("shorts"), "Shorts", false},
    {Joaat("bottoms"), "Bottoms", false},
    {Joaat("bottom"), "Bottoms", false},
    {Joaat("chaps"), "Chaps", false},
    {Joaat("leggings"), "Leggings", false},
    {Joaat("tights"), "Tights", false},
    {Joaat("stockings"), "Stockings", false},
    {Joaat("hosiery"), "Hosiery", false},
    {Joaat("shoes"), "Shoes", false},
    {Joaat("shoe"), "Shoes", false},
    {Joaat("boots"), "Boots", false},
    {Joaat("boot"), "Boots", false},
    {Joaat("sneakers"), "Sneakers", false},
    {Joaat("sandals"), "Sandals", false},
    {Joaat("heels"), "Heels", false},
    {Joaat("flipflops"), "Flip-Flops", false},
    {Joaat("footwear"), "Footwear", false},
    {Joaat("socks"), "Socks", false},
    {Joaat("sock"), "Socks", false},
    {Joaat("spurs"), "Spurs", false},
    {Joaat("gauntlets"), "Gauntlets", false},
    {Joaat("hats"), "Hat", false},
    {Joaat("hat"), "Hat", false},
    {Joaat("headwear"), "Headwear", false},
    {Joaat("helmets"), "Helmet", false},
    {Joaat("helmet"), "Helmet", false},
    {Joaat("caps"), "Cap", false},
    {Joaat("cap"), "Cap", false},
    {Joaat("beanies"), "Beanie", false},
    {Joaat("beanie"), "Beanie", false},
    {Joaat("hair_accessories"), "Hair Accessory", false},
    {Joaat("glasses"), "Glasses", false},
    {Joaat("sunglasses"), "Sunglasses", false},
    {Joaat("eyewear"), "Eyewear", false},
    {Joaat("goggles"), "Goggles", false},
    {Joaat("eyepatch"), "Eyepatch", false},
    {Joaat("visors"), "Visor", false},
    {Joaat("visor"), "Visor", false},
    {Joaat("masks"), "Mask", false},
    {Joaat("mask"), "Mask", false},
    {Joaat("masks_large"), "Mask", false},
    {Joaat("facemask"), "Face Mask", false},
    {Joaat("bandanas"), "Bandana", false},
    {Joaat("bandana"), "Bandana", false},
    {Joaat("headband"), "Headband", false},
    {Joaat("earrings"), "Earrings", false},
    {Joaat("earring"), "Earrings", false},
    {Joaat("jewelry_earrings"), "Earrings", false},
    {Joaat("necklaces"), "Necklace", false},
    {Joaat("necklace"), "Necklace", false},
    {Joaat("jewelry_necklaces"), "Necklace", false},
    {Joaat("neckwear"), "Neckwear", false},
    {Joaat("neck"), "Neckwear", false},
    {Joaat("neckties"), "Tie", false},
    {Joaat("necktie"), "Tie", false},
    {Joaat("scarves"), "Scarf", false},
    {Joaat("scarf"), "Scarf", false},
    {Joaat("ties"), "Tie", false},
    {Joaat("tie"), "Tie", false},
    {Joaat("bowtie"), "Bowtie", false},
    {Joaat("chains"), "Chain", false},
    {Joaat("chain"), "Chain", false},
    {Joaat("chokers"), "Choker", false},
    {Joaat("choker"), "Choker", false},
    {Joaat("jewelry"), "Jewelry", false},
    {Joaat("jewellery"), "Jewelry", false},
    {Joaat("gloves"), "Gloves", false},
    {Joaat("glove"), "Gloves", false},
    {Joaat("watches"), "Watch", false},
    {Joaat("watch"), "Watch", false},
    {Joaat("wrist"), "Wrist", false},
    {Joaat("bracelets"), "Bracelet", false},
    {Joaat("bracelet"), "Bracelet", false},
    {Joaat("jewelry_bracelets"), "Bracelet", false},
    {Joaat("rings"), "Ring", false},
    {Joaat("ring"), "Ring", false},
    {Joaat("jewelry_rings_right"), "Right Ring", false},
    {Joaat("jewelry_rings_left"), "Left Ring", false},
    {Joaat("anklets"), "Anklet", false},
    {Joaat("anklet"), "Anklet", false},
    {Joaat("piercings"), "Piercing", false},
    {Joaat("piercing"), "Piercing", false},
    {Joaat("belts"), "Belt", false},
    {Joaat("belt"), "Belt", false},
    {Joaat("belt_buckles"), "Belt Buckle", false},
    {Joaat("suspenders"), "Suspenders", false},
    {Joaat("bags"), "Bag", false},
    {Joaat("bag"), "Bag", false},
    {Joaat("backpacks"), "Backpack", false},
    {Joaat("backpack"), "Backpack", false},
    {Joaat("duffel"), "Duffel Bag", false},
    {Joaat("purses"), "Purse", false},
    {Joaat("purse"), "Purse", false},
    {Joaat("satchels"), "Satchel", false},
    {Joaat("satchel"), "Satchel", false},
    {Joaat("holsters_left"), "Left Holster", false},
    {Joaat("holsters_right"), "Right Holster", false},
    {Joaat("holsters_crossdraw"), "Holster", false},
    {Joaat("holster"), "Holster", false},
    {Joaat("loadouts"), "Loadout", false},
    {Joaat("loadout"), "Loadout", false},
    {Joaat("parachute"), "Parachute", false},
    {Joaat("accessories"), "Accessory", false},
    {Joaat("accessory"), "Accessory", false},
    {Joaat("badges"), "Badge", false},
    {Joaat("badge"), "Badge", false},
    {Joaat("clothing_top"), "Top", false},
    {Joaat("clothing_bottom"), "Bottoms", false},
    {Joaat("clothing_shoes"), "Shoes", false},
    {Joaat("clothing_hat"), "Hat", false},
    {Joaat("clothing_glasses"), "Glasses", false},
    {Joaat("clothing_underwear"), "Underwear", false},
    {Joaat("clothing_swimwear"), "Swimwear", false},
    {Joaat("clothing_jacket"), "Jacket", false},
    {Joaat("clothing_shirt"), "Shirt", false},
    {Joaat("clothing_pants"), "Pants", false},
    {Joaat("clothing_shorts"), "Shorts", false},
    {Joaat("clothing_dress"), "Dress", false},
    {Joaat("clothing_bra"), "Bra", false},
    {Joaat("clothing_socks"), "Socks", false},
    {Joaat("clothing_gloves"), "Gloves", false},
    {Joaat("clothing_bag"), "Bag", false},
    {Joaat("clothing_belt"), "Belt", false},
    {Joaat("clothing_accessories"), "Accessory", false},
    {Joaat("clothing_mask"), "Mask", false},
    {Joaat("clothing_jewelry"), "Jewelry", false},
    {Joaat("clothing_watch"), "Watch", false},
    {Joaat("clothing_necklace"), "Necklace", false},
    {Joaat("clothing_earrings"), "Earrings", false},
};

const CategoryNameEntry* FindCategoryEntry(uint32_t cat) noexcept {
    if (cat == 0) return nullptr;
    for (const auto& e : kKnownCategories) {
        if (e.hash == cat) return &e;
    }
    return nullptr;
}

bool IsAnatomicalOrHairCategory(uint32_t cat) noexcept {
    const auto* e = FindCategoryEntry(cat);
    return e != nullptr && e->anatomical;
}

bool IsKnownClothingCategory(uint32_t cat) noexcept {
    const auto* e = FindCategoryEntry(cat);
    return e != nullptr && !e->anatomical;
}

std::string FormatWornPieceLabel(const VhWornKey& piece, int oneBasedIdx) {
    const std::string resolved = catalog::ClothingName(piece.item);
    const auto* cat = FindCategoryEntry(piece.category);
    if (!resolved.empty()) {
        if (cat) return std::string(cat->name) + ": " + resolved;
        return resolved;
    }
    if (cat) {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%s #%02d", cat->name, oneBasedIdx);
        return std::string(buf);
    }
    char buf[64];
    if (catalog::IsClothingCatalogItem(piece.item)) {
        std::snprintf(buf, sizeof(buf), "Clothing #%02d [%04X]", oneBasedIdx, (piece.item >> 16) & 0xFFFFu);
    } else if (piece.hasKey) {
        std::snprintf(buf, sizeof(buf), "Wearable #%02d [%04X]", oneBasedIdx, (piece.item >> 16) & 0xFFFFu);
    } else {
        std::snprintf(buf, sizeof(buf), "Base Mesh #%02d [%04X]", oneBasedIdx, (piece.item >> 16) & 0xFFFFu);
    }
    return std::string(buf);
}

bool IsAnatomicalOrHairName(const std::string& raw) {
    if (raw.empty()) return false;
    std::string s = raw;
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    static constexpr const char* kBlockSubstrings[] = {
        "hair", "beard", "stubble", "eyebrow", "eyelash", "teeth", "nail",
        "tattoo", "makeup", "lipstick", "blush", "eyeshadow", "eyeliner",
        "freckle", "blemish", "complexion", "body_base", "base_body",
        "ped_body", "ped_head", "head_000", "scalp",
    };
    for (const char* sub : kBlockSubstrings) {
        if (s.find(sub) != std::string::npos) return true;
    }
    return false;
}

bool IsRemovableClothingPiece(const VhWornKey& piece) {
    if (piece.item == 0) return false;
    if (IsAnatomicalOrHairCategory(piece.category)) return false;
    if (IsAnatomicalOrHairName(catalog::ClothingName(piece.item))) return false;
    if (IsAnatomicalOrHairName(catalog::ClothingId(piece.item))) return false;
    if (catalog::IsClothingCatalogItem(piece.item)) return true;
    if (IsKnownClothingCategory(piece.category)) return true;
    // Any equippable wardrobe piece (hasKey != 0) that is not an anatomical/hair slot is clothing (incl. story tops, bikinis, underwear).
    if (piece.hasKey != 0) return true;
    return false;
}

void RestoreBodySnapshot(Ped ped, const std::vector<VhBodyControl>& snap) {
    if (!ped.valid() || snap.empty()) return;
    for (const auto& c : snap) {
        pedBodySet(ped, c.id, c.value);
    }
}

}  // namespace

// ---- Piece-by-Piece Wardrobe & Persistent Outfits --------------------------

bool RefreshWornPieces(VItchState& st) {
    bool ok = false;
    safety::RunGuarded(ModuleId::Player, "wardrobe-scan", [&] {
        st.wornPieces.clear();
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid() || !ENTITY::DOES_ENTITY_EXIST(me)) return;

        if (!catalog::ClothingCatalogReady()) {
            catalog::PollDynamicCatalogs();
        }

        VhWornKey buf[64] = {};
        const int n = pedWornKeys(me, buf, 64);
        if (n <= 0) {
            showNotification("VItch: could not read worn wardrobe pieces on this ped");
            return;
        }
        const int count = std::min(n, 64);
        st.wornPieces.reserve(static_cast<size_t>(count));
        for (int i = 0; i < count; ++i) {
            WornPieceView v;
            v.item = buf[i].item;
            v.category = buf[i].category;
            v.hasKey = buf[i].hasKey != 0;
            std::memcpy(v.key.data(), buf[i].key, 12);
            v.label = FormatWornPieceLabel(buf[i], i + 1);
            st.wornPieces.push_back(std::move(v));
        }
        ok = !st.wornPieces.empty();
    });
    return ok;
}

void RemoveWornPiece(VItchState&, uint32_t item) {
    if (item == 0) return;
    QueueAction("wardrobe-remove", [item] {
        auto& stRef = State();
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid() || !ENTITY::DOES_ENTITY_EXIST(me)) return;

        // Snapshot full pre-strip outfit if not yet saved, so Put Back always recovers even non-keyed pieces.
        if (stRef.preStripOutfitId == 0 || stRef.preStripPed != me) {
            if (stRef.preStripOutfitId != 0) outfitRelease(stRef.preStripOutfitId);
            stRef.preStripOutfitId = outfitSave(me);
            stRef.preStripPed = me;
        }

        // Capture full piece record (with 12-byte key) before removing so EquipRemovedPiece can re-add it.
        WornPieceView captured{};
        bool foundCaptured = false;
        for (const auto& wp : stRef.wornPieces) {
            if (wp.item == item) {
                captured = wp;
                foundCaptured = true;
                break;
            }
        }
        if (!foundCaptured) {
            VhWornKey buf[64] = {};
            const int n = pedWornKeys(me, buf, 64);
            const int count = (n > 0) ? std::min(n, 64) : 0;
            for (int i = 0; i < count; ++i) {
                if (buf[i].item == item) {
                    captured.item = buf[i].item;
                    captured.category = buf[i].category;
                    captured.hasKey = buf[i].hasKey != 0;
                    std::memcpy(captured.key.data(), buf[i].key, 12);
                    captured.label = FormatWornPieceLabel(buf[i], i + 1);
                    foundCaptured = true;
                    break;
                }
            }
        }

        bool removed = (pedWornRemove(me, item) != FALSE);
        // Fallback: if game refuses item-level removal (e.g. underwear/locked slot), try category-level removal.
        if (!removed && foundCaptured && captured.category != 0) {
            const uint32_t cat = captured.category;
            if (pedWornRemoveCategories(me, &cat, 1)) {
                removed = true;
            }
        }
        if (removed) {
            if (foundCaptured) {
                auto it = std::find_if(stRef.removedWornPieces.begin(), stRef.removedWornPieces.end(),
                                       [item](const WornPieceView& p) { return p.item == item; });
                if (it == stRef.removedWornPieces.end()) {
                    stRef.removedWornPieces.push_back(captured);
                } else {
                    *it = captured;
                }
            }
            showNotification("Piece removed");
            RefreshWornPieces(stRef);
        } else {
            char msg[96];
            std::snprintf(msg, sizeof(msg), "Locked: %s",
                          foundCaptured ? captured.label.c_str() : "piece");
            showNotification(msg);
        }
    }, true);
}

void EquipRemovedPiece(VItchState&, uint32_t item) {
    if (item == 0) return;
    QueueAction("wardrobe-equip", [item] {
        auto& stRef = State();
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid() || !ENTITY::DOES_ENTITY_EXIST(me)) return;

        auto it = std::find_if(stRef.removedWornPieces.begin(), stRef.removedWornPieces.end(),
                               [item](const WornPieceView& p) { return p.item == item; });
        if (it == stRef.removedWornPieces.end()) {
            showNotification("Piece not found");
            return;
        }
        const WornPieceView target = *it;
        if (!target.hasKey) {
            showNotification("Use Put Back for this piece");
            return;
        }
        if (pedWornEquip(me, target.key.data())) {
            stRef.removedWornPieces.erase(it);
            RefreshWornPieces(stRef);
            char msg[80];
            std::snprintf(msg, sizeof(msg), "Equipped %s", target.label.c_str());
            showNotification(msg);
        } else {
            showNotification("Could not re-equip (use Put Back)");
        }
    }, true);
}

void TakeOffEverything(VItchState&) {
    QueueAction("wardrobe-strip", [] {
        auto& stRef = State();
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid() || !ENTITY::DOES_ENTITY_EXIST(me)) return;

        if (!catalog::ClothingCatalogReady()) {
            catalog::PollDynamicCatalogs();
        }

        VhWornKey buf[64] = {};
        const int n = pedWornKeys(me, buf, 64);
        if (n <= 0) {
            showNotification("VItch Wardrobe: no worn pieces detected");
            return;
        }
        const int count = std::min(n, 64);

        // Save full native outfit + body controls ONCE before stripping so Put Back restores 100% identically.
        if (stRef.preStripOutfitId == 0 || stRef.preStripPed != me) {
            if (stRef.preStripOutfitId != 0) {
                outfitRelease(stRef.preStripOutfitId);
                stRef.preStripOutfitId = 0;
            }
            stRef.preStripOutfitId = outfitSave(me);
            stRef.preStripPed = me;
            stRef.preStripOutfitKeys.clear();
            for (int i = 0; i < count; ++i) {
                if (buf[i].hasKey) {
                    std::array<uint8_t, 12> k{};
                    std::memcpy(k.data(), buf[i].key, 12);
                    stRef.preStripOutfitKeys.push_back(k);
                }
            }
            stRef.preStripBodySnapshot.clear();
            VhBodyControl bodyBuf[128] = {};
            const int bn = pedBody(me, bodyBuf, 128);
            if (bn > 0) {
                const int bCount = std::min(bn, 128);
                stRef.preStripBodySnapshot.assign(bodyBuf, bodyBuf + bCount);
            }
        }

        // Partition removable clothing pieces; never touch body meshes, head, or hair.
        std::vector<uint32_t> removableItems;
        std::vector<uint32_t> candidateCats;
        std::vector<uint32_t> protectedCats;
        for (int i = 0; i < count; ++i) {
            if (IsRemovableClothingPiece(buf[i])) {
                removableItems.push_back(buf[i].item);
                if (buf[i].category != 0 &&
                    std::find(candidateCats.begin(), candidateCats.end(), buf[i].category) == candidateCats.end()) {
                    candidateCats.push_back(buf[i].category);
                }
            } else if (buf[i].category != 0) {
                protectedCats.push_back(buf[i].category);
            }
        }

        if (removableItems.empty()) {
            showNotification("Nothing left to strip");
            return;
        }

        // Batch-remove categories that contain ONLY clothing pieces in one clean rebuild.
        std::vector<uint32_t> safeCats;
        for (uint32_t cat : candidateCats) {
            if (std::find(protectedCats.begin(), protectedCats.end(), cat) == protectedCats.end()) {
                safeCats.push_back(cat);
            }
        }

        int removed = 0;
        if (!safeCats.empty()) {
            const int catCount = static_cast<int>(std::min<size_t>(safeCats.size(), 64));
            pedWornRemoveCategories(me, safeCats.data(), catCount);
        }

        // Remove any remaining clothing items (e.g., category==0 or shared category).
        VhWornKey afterBuf[64] = {};
        const int afterN = pedWornKeys(me, afterBuf, 64);
        const int afterCount = (afterN > 0) ? std::min(afterN, 64) : 0;
        for (int i = 0; i < afterCount; ++i) {
            if (IsRemovableClothingPiece(afterBuf[i]) && pedWornRemove(me, afterBuf[i].item)) {
                ++removed;
            }
        }

        // Compute total stripped pieces by comparing before/after removable count.
        VhWornKey finalBuf[64] = {};
        const int finalN = pedWornKeys(me, finalBuf, 64);
        int remainingRemovable = 0;
        if (finalN > 0) {
            const int fc = std::min(finalN, 64);
            for (int i = 0; i < fc; ++i) {
                if (IsRemovableClothingPiece(finalBuf[i])) ++remainingRemovable;
            }
        }
        const int totalStripped = std::max(removed, static_cast<int>(removableItems.size()) - remainingRemovable);

        // Preserve exact body/chest proportions if the game's clothing rebuild perturbed pedBody.
        RestoreBodySnapshot(me, stRef.preStripBodySnapshot);

        RefreshWornPieces(stRef);
        RefreshBodyControls(stRef);
        char logMsg[160];
        std::snprintf(logMsg, sizeof(logMsg),
                      "VItch Wardrobe strip: scanned=%d removable=%zu stripped=%d remaining=%d outfitId=%u",
                      count, removableItems.size(), totalStripped, remainingRemovable, stRef.preStripOutfitId);
        modLog(logMsg);
        char msg[64];
        std::snprintf(msg, sizeof(msg), "Stripped %d items", totalStripped);
        showNotification(msg);
    }, true);
}

void PutClothesBack(VItchState&) {
    QueueAction("wardrobe-restore-clothes", [] {
        auto& stRef = State();
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid() || !ENTITY::DOES_ENTITY_EXIST(me)) return;

        const bool hasNativeOutfit = (stRef.preStripOutfitId != 0 && stRef.preStripPed == me);
        const bool hasFallbackKeys = (!stRef.preStripOutfitKeys.empty() && stRef.preStripPed == me);
        if (!hasNativeOutfit && !hasFallbackKeys) {
            showNotification("No saved outfit to restore");
            return;
        }

        stRef.alwaysShoeless = false;
        bool ok = false;
        if (hasNativeOutfit) {
            ok = (outfitApply(me, stRef.preStripOutfitId) != FALSE);
            if (ok) {
                outfitRelease(stRef.preStripOutfitId);
                stRef.preStripOutfitId = 0;
                stRef.preStripPed = Ped{};
                stRef.preStripOutfitKeys.clear();
            }
        }

        if (!ok && hasFallbackKeys) {
            int restored = 0;
            for (const auto& k : stRef.preStripOutfitKeys) {
                if (pedWornEquip(me, k.data())) ++restored;
            }
            ok = restored > 0;
            if (ok) {
                stRef.preStripOutfitKeys.clear();
                stRef.preStripPed = Ped{};
            }
        }

        // Restore exact pre-strip body/chest proportions.
        RestoreBodySnapshot(me, stRef.preStripBodySnapshot);
        if (ok) {
            stRef.preStripBodySnapshot.clear();
            stRef.removedWornPieces.clear();
        }

        RefreshWornPieces(stRef);
        RefreshBodyControls(stRef);
        showNotification(ok ? "Clothes restored" : "Restore failed");
    }, true);
}

void CopyNearestNpcOutfit(VItchState&) {
    QueueAction("wardrobe-copy-npc", [] {
        auto& stRef = State();
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;
        const Vector3 pos = ENTITY::GET_ENTITY_COORDS(me, FALSE);
        Entity nearPeds[16] = {};
        const int n = worldGetNear(VH_WORLD_PEDS, &pos, 25.0f, nearPeds, 16);
        Ped donor{};
        for (int i = 0; i < n && i < 16; ++i) {
            if (nearPeds[i].valid() && nearPeds[i] != me && ENTITY::DOES_ENTITY_EXIST(nearPeds[i])) {
                donor = nearPeds[i];
                break;
            }
        }
        if (!donor.valid()) {
            showNotification("VItch Wardrobe: no nearby NPC within 25m");
            return;
        }
        const uint32_t oid = outfitSave(donor);
        if (oid == 0) {
            showNotification("VItch Wardrobe: could not snapshot NPC outfit");
            return;
        }
        const BOOL ok = outfitApply(me, oid);
        outfitRelease(oid);
        RefreshWornPieces(stRef);
        showNotification(ok ? "VItch Wardrobe: copied nearest NPC outfit"
                            : "VItch Wardrobe: NPC outfit incompatible with current body");
    }, true);
}

void SavePersistentOutfit(VItchState& st) {
    safety::RunGuarded(ModuleId::Player, "outfit-persist-save", [&] {
        if (st.savedOutfitRecords.size() >= 16) {
            showNotification("VItch Wardrobe: 16 saved outfits max");
            return;
        }
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;

        VhWornKey buf[64] = {};
        const int n = pedWornKeys(me, buf, 64);
        if (n <= 0) {
            showNotification("VItch Wardrobe: no equippable keys found on current ped");
            return;
        }

        SavedOutfitRecord rec;
        char nm[48];
        std::snprintf(nm, sizeof(nm), "Outfit #%zu", st.savedOutfitRecords.size() + 1);
        rec.name = nm;
        const int count = std::min(n, 64);
        for (int i = 0; i < count; ++i) {
            if (buf[i].hasKey) {
                std::array<uint8_t, 12> k{};
                std::memcpy(k.data(), buf[i].key, 12);
                rec.keys.push_back(k);
            }
        }
        if (rec.keys.empty()) {
            showNotification("VItch Wardrobe: current ped has no persistent clothing keys");
            return;
        }

        st.savedOutfitRecords.push_back(std::move(rec));
        bridge::SaveOutfits(st);
        char msg[96];
        std::snprintf(msg, sizeof(msg), "VItch Wardrobe: saved %s (%zu pieces)",
                      st.savedOutfitRecords.back().name.c_str(),
                      st.savedOutfitRecords.back().keys.size());
        showNotification(msg);
    });
}

void ApplyPersistentOutfit(VItchState& st, size_t idx) {
    if (idx >= st.savedOutfitRecords.size()) return;
    const SavedOutfitRecord rec = st.savedOutfitRecords[idx];
    QueueAction("outfit-persist-apply", [rec] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;
        int applied = 0;
        for (const auto& k : rec.keys) {
            if (pedWornEquip(me, k.data())) ++applied;
        }
        char msg[96];
        std::snprintf(msg, sizeof(msg), "VItch Wardrobe: applied %s (%d/%zu pieces)",
                      rec.name.c_str(), applied, rec.keys.size());
        showNotification(msg);
    }, true);
}

void DeletePersistentOutfit(VItchState& st, size_t idx) {
    if (idx >= st.savedOutfitRecords.size()) return;
    const std::string nm = st.savedOutfitRecords[idx].name;
    st.savedOutfitRecords.erase(st.savedOutfitRecords.begin() + static_cast<std::ptrdiff_t>(idx));
    bridge::SaveOutfits(st);
    char msg[96];
    std::snprintf(msg, sizeof(msg), "VItch Wardrobe: deleted %s", nm.c_str());
    showNotification(msg);
}

// ---- Live Body Sculptor ----------------------------------------------------

static std::string ResolveBodyControlLabel(uint32_t id, int oneBasedIdx) {
    static constexpr const char* kKnownMorphs[] = {
        "fat", "muscle", "skinny", "weight", "fitness", "bulk", "strength",
        "chest", "waist", "hips", "belly", "stomach", "abs", "torso", "back",
        "shoulders", "neck", "arms", "biceps", "triceps", "forearms",
        "legs", "thighs", "calves", "glutes", "butt",
        "head", "face", "jaw", "chin", "cheeks", "nose", "brow", "eyes", "lips", "ears",
        "upper_body", "lower_body", "body_fat", "body_muscle", "body_skinny", "body_weight",
        "ped_fat", "ped_muscle", "ped_skinny", "mp_fat", "mp_muscle",
    };
    for (const char* name : kKnownMorphs) {
        if (Joaat(name) == id) {
            std::string pretty(name);
            bool cap = true;
            for (char& c : pretty) {
                if (c == '_') { c = ' '; cap = true; }
                else if (cap && c >= 'a' && c <= 'z') { c = static_cast<char>(c - 32); cap = false; }
                else { cap = false; }
            }
            return pretty;
        }
    }
    char gxt[96] = {};
    if (textLabelGet(id, gxt, static_cast<int>(sizeof(gxt))) > 0 && gxt[0] != '\0') {
        return std::string(gxt);
    }
    char lbl[40];
    std::snprintf(lbl, sizeof(lbl), "Morph #%02d [%04X]", oneBasedIdx, (id >> 16) & 0xFFFFu);
    return std::string(lbl);
}

void EnsureBodyBaselines(VItchState& st, Ped ped) {
    if (!ped.valid() || !ENTITY::DOES_ENTITY_EXIST(ped)) return;
    if (st.bodyBaselinePed != ped) {
        st.bodyControlBaselines.clear();
        st.bodyBaselinePed = ped;
    }
    VhBodyControl buf[128] = {};
    const int n = pedBody(ped, buf, 128);
    if (n <= 0) return;
    const int count = std::min(n, 128);
    for (int i = 0; i < count; ++i) {
        // Record true unmodified baseline once per ped; never overwrite on re-scan.
        st.bodyControlBaselines.try_emplace(buf[i].id, buf[i].value);
    }
}

bool RefreshBodyControls(VItchState& st) {
    bool ok = false;
    safety::RunGuarded(ModuleId::Player, "body-scan", [&] {
        st.bodyControls.clear();
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid() || !ENTITY::DOES_ENTITY_EXIST(me)) return;

        EnsureBodyBaselines(st, me);

        VhBodyControl buf[128] = {};
        const int n = pedBody(me, buf, 128);
        if (n <= 0) {
            showNotification("VItch: no live body controls available on this ped");
            return;
        }
        const int count = std::min(n, 128);
        st.bodyControls.reserve(static_cast<size_t>(count));
        for (int i = 0; i < count; ++i) {
            BodyControlView v;
            v.id = buf[i].id;
            v.value = buf[i].value;
            auto it = st.bodyControlBaselines.find(v.id);
            v.origValue = (it != st.bodyControlBaselines.end()) ? it->second : buf[i].value;
            v.label = ResolveBodyControlLabel(v.id, i + 1);
            st.bodyControls.push_back(std::move(v));
        }
        ok = !st.bodyControls.empty();
    });
    return ok;
}

void AdjustBodyControl(VItchState& st, size_t idx, float delta) {
    if (idx >= st.bodyControls.size()) return;
    safety::RunGuarded(ModuleId::Player, "body-adjust", [&] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid() || !ENTITY::DOES_ENTITY_EXIST(me)) return;
        EnsureBodyBaselines(st, me);
        auto& c = st.bodyControls[idx];
        const float next = std::clamp(c.value + delta, -2.0f, 2.0f);
        if (pedBodySet(me, c.id, next)) {
            c.value = next;
        } else {
            showNotification("Locked by animation");
        }
    });
}

void ResetAllBodyControls(VItchState& st, bool silent) {
    safety::RunGuarded(ModuleId::Player, "body-reset", [&] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid() || !ENTITY::DOES_ENTITY_EXIST(me)) return;
        if (!st.bodyControlBaselines.empty() && st.bodyBaselinePed == me) {
            for (const auto& kv : st.bodyControlBaselines) {
                pedBodySet(me, kv.first, kv.second);
            }
        }
        for (auto& c : st.bodyControls) {
            auto it = st.bodyControlBaselines.find(c.id);
            const float orig = (it != st.bodyControlBaselines.end()) ? it->second : c.origValue;
            pedBodySet(me, c.id, orig);
            c.value = orig;
            c.origValue = orig;
        }
        st.bodyPresetIdx = 0;
        if (!silent) {
            showNotification("Body proportions reset");
        }
    });
}

void ClearTransientAppearanceState(VItchState& st, bool releaseOutfit) {
    if (releaseOutfit && st.preStripOutfitId != 0) {
        outfitRelease(st.preStripOutfitId);
    }
    st.preStripOutfitId = 0;
    st.preStripPed = Ped{};
    st.preStripOutfitKeys.clear();
    st.preStripBodySnapshot.clear();
    st.bodyControlBaselines.clear();
    st.bodyBaselinePed = Ped{};
    st.bodyControls.clear();
    st.bodyPresetIdx = 0;
    st.wornPieces.clear();
    st.removedWornPieces.clear();
}

}  // namespace vitch::garage_wardrobe
