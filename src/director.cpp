#include "director.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "features.hpp"
#include "safety.hpp"

namespace vitch::director {

namespace {

constexpr float kPi = 3.1415926535f;
constexpr float kDegToRad = kPi / 180.0f;
constexpr float kRadToDeg = 180.0f / kPi;

// ElfHash bone tag formula from ViceHook main.h: (ElfHash(UPPER) % 0xFE8F) + 0x170.
constexpr int BoneTag(const char* upper) noexcept {
    uint32_t h = 0;
    for (const char* p = upper; *p; ++p) {
        h = (h << 4) + static_cast<uint8_t>(*p);
        const uint32_t g = h & 0xF0000000u;
        if (g != 0) h ^= (g >> 24);
        h &= ~g;
    }
    return static_cast<int>((h % 0xFE8Fu) + 0x170u);
}

static_assert(BoneTag("SKEL_HEAD") == 0x5226, "BoneTag SKEL_HEAD mismatch");
static_assert(BoneTag("SKEL_R_FOREARM") == 0xD3AB, "BoneTag SKEL_R_FOREARM mismatch");
static_assert(BoneTag("SKEL_PELVIS") == 0xDB88, "BoneTag SKEL_PELVIS mismatch");
static_assert(BoneTag("SKEL_SPINE_ROOT") == 0x2D31, "BoneTag SKEL_SPINE_ROOT mismatch");

float CatmullRom(float p0, float p1, float p2, float p3, float t) noexcept {
    const float t2 = t * t;
    const float t3 = t2 * t;
    return 0.5f * ((2.0f * p1) +
                   (-p0 + p2) * t +
                   (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3) * t2 +
                   (-p0 + 3.0f * p1 - 3.0f * p2 + p3) * t3);
}

float LerpAngleDeg(float a, float b, float t) noexcept {
    float diff = std::fmod(b - a + 540.0f, 360.0f) - 180.0f;
    return a + diff * t;
}

Ped ResolvePoseTarget(VItchState& st) {
    if (st.poseTargetNpc && st.npcTarget.valid() && st.npcTargetIsPed &&
        ENTITY::DOES_ENTITY_EXIST(st.npcTarget)) {
        st.poseTargetEntity = st.npcTarget;
        return st.npcTarget;
    }
    const Ped me = PLAYER::PLAYER_PED_ID();
    st.poseTargetEntity = me;
    return me;
}

void ApplyAllPoseBones(VItchState& st) {
    const Ped target = ResolvePoseTarget(st);
    if (!target.valid() || !ENTITY::DOES_ENTITY_EXIST(target)) return;

    const auto& bones = PoseBones();
    VhBonePose batch[12] = {};
    const int n = static_cast<int>(std::min<size_t>(bones.size(), 12));
    for (int i = 0; i < n; ++i) {
        batch[i].tag = bones[static_cast<size_t>(i)].tag;
        batch[i].flags = VH_BONE_ROTATION;
        batch[i].rot[0] = st.poseBoneRots[static_cast<size_t>(i * 3 + 0)];
        batch[i].rot[1] = st.poseBoneRots[static_cast<size_t>(i * 3 + 1)];
        batch[i].rot[2] = st.poseBoneRots[static_cast<size_t>(i * 3 + 2)];
        batch[i].scale[0] = 1.0f;
        batch[i].scale[1] = 1.0f;
        batch[i].scale[2] = 1.0f;
    }
    pedBonesSet(target, batch, n, static_cast<int>(sizeof(VhBonePose)));
    st.poseActive = true;
}

void DestroyScriptCam(int& handle) {
    if (handle != 0) {
        CAM::RENDER_SCRIPT_CAMS(FALSE, FALSE, 0, TRUE, FALSE, 0);
        CAM::SET_CAM_ACTIVE(handle, FALSE);
        CAM::DESTROY_CAM(handle, FALSE);
        handle = 0;
    }
}

void TickDirectorInner(VItchState& st) {
    const float dt = std::clamp(MISC::GET_FRAME_TIME(), 0.001f, 0.1f);

    // ---- Keyframe Camera Dolly ----
    if (st.dollyPlaying && st.dollyCamHandle != 0 && st.dollyKeyframes.size() >= 2) {
        st.dollyElapsed += dt;
        const float dur = std::max(st.dollyDurationSec, 1.0f);
        if (st.dollyElapsed >= dur) {
            if (st.dollyLoop) {
                st.dollyElapsed = std::fmod(st.dollyElapsed, dur);
            } else {
                st.dollyPlaying = false;
                DestroyScriptCam(st.dollyCamHandle);
                showNotification("VItch Director: camera dolly finished");
            }
        }
        if (st.dollyPlaying && st.dollyCamHandle != 0) {
            const size_t cnt = st.dollyKeyframes.size();
            const float u = std::clamp(st.dollyElapsed / dur, 0.0f, 1.0f) * static_cast<float>(cnt - 1);
            const size_t i1 = std::min(static_cast<size_t>(u), cnt - 2);
            const size_t i0 = (i1 > 0) ? (i1 - 1) : 0;
            const size_t i2 = i1 + 1;
            const size_t i3 = std::min(i2 + 1, cnt - 1);
            const float t = u - static_cast<float>(i1);

            const auto& k0 = st.dollyKeyframes[i0];
            const auto& k1 = st.dollyKeyframes[i1];
            const auto& k2 = st.dollyKeyframes[i2];
            const auto& k3 = st.dollyKeyframes[i3];

            const Vector3 pos{
                CatmullRom(k0.pos.x, k1.pos.x, k2.pos.x, k3.pos.x, t),
                CatmullRom(k0.pos.y, k1.pos.y, k2.pos.y, k3.pos.y, t),
                CatmullRom(k0.pos.z, k1.pos.z, k2.pos.z, k3.pos.z, t),
                0.0f
            };
            const Vector3 rot{
                LerpAngleDeg(k1.rot.x, k2.rot.x, t),
                LerpAngleDeg(k1.rot.y, k2.rot.y, t),
                LerpAngleDeg(k1.rot.z, k2.rot.z, t),
                0.0f
            };
            const float fov = k1.fov + (k2.fov - k1.fov) * t;

            CAM::SET_CAM_COORD(st.dollyCamHandle, pos, FALSE);
            CAM::SET_CAM_ROT(st.dollyCamHandle, rot, 2, FALSE);
            CAM::SET_CAM_FOV(st.dollyCamHandle, fov);
        }
    }

    // ---- Smooth Orbit Cam ----
    if (st.orbitCamActive && st.orbitCamHandle != 0) {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (me.valid() && ENTITY::DOES_ENTITY_EXIST(me)) {
            const Vehicle car = PED::GET_VEHICLE_PED_IS_USING(me, FALSE);
            const Entity focusEnt = (car.valid() && ENTITY::DOES_ENTITY_EXIST(car)) ? car : me;
            const Vector3 center = ENTITY::GET_ENTITY_COORDS(focusEnt, FALSE);

            st.orbitAngleDeg = std::fmod(st.orbitAngleDeg + st.orbitSpeedDeg * dt, 360.0f);
            const float rad = st.orbitAngleDeg * kDegToRad;
            const Vector3 camPos{
                center.x + std::cos(rad) * st.orbitRadius,
                center.y + std::sin(rad) * st.orbitRadius,
                center.z + st.orbitHeight,
                0.0f
            };
            const float dx = center.x - camPos.x;
            const float dy = center.y - camPos.y;
            const float dz = (center.z + 0.5f) - camPos.z;
            const float horiz = std::sqrt(dx * dx + dy * dy) + 0.001f;
            const float pitch = std::atan2(dz, horiz) * kRadToDeg;
            const float yaw = std::atan2(-dx, dy) * kRadToDeg;

            CAM::SET_CAM_COORD(st.orbitCamHandle, camPos, FALSE);
            CAM::SET_CAM_ROT(st.orbitCamHandle, Vector3{pitch, 0.0f, yaw, 0.0f}, 2, FALSE);
            CAM::SET_CAM_FOV(st.orbitCamHandle, st.freecamFov);
        }
    }

    // ---- Pending AnimScene Enter (waits for bit 2 = playing) ----
    if (st.animScenePendingEnter && st.activeAnimSceneId > 0) {
        const int stateBits = animSceneState(st.activeAnimSceneId, nullptr);
        if (stateBits < 0) {
            st.animScenePendingEnter = false;
            st.activeAnimSceneId = 0;
        } else if ((stateBits & 4) != 0) {
            const Ped me = PLAYER::PLAYER_PED_ID();
            if (me.valid()) {
                animSceneEnter(st.activeAnimSceneId, me, Joaat("ped"));
            }
            st.animScenePendingEnter = false;
        }
    }
}

}  // namespace

const std::vector<ScenarioEntry>& CuratedScenarios() {
    static const std::vector<ScenarioEntry> kScenarios = {
        {"Lean Against Wall",  "WORLD_HUMAN_LEANING"},
        {"Use Smartphone",     "WORLD_HUMAN_STAND_MOBILE"},
        {"Smoke Cigarette",    "WORLD_HUMAN_SMOKING"},
        {"Sit on Ground",      "WORLD_HUMAN_PICNIC"},
        {"Cheer / Celebrate",  "WORLD_HUMAN_CHEERING"},
        {"Party Dance",        "WORLD_HUMAN_PARTYING"},
        {"Guard Stand",        "WORLD_HUMAN_GUARD_STAND"},
        {"Push-Ups / Workout", "WORLD_HUMAN_PUSH_UPS"},
        {"Jog in Place",       "WORLD_HUMAN_JOG_STANDING"},
        {"Cower",              "WORLD_HUMAN_STUPOR"},
    };
    return kScenarios;
}

const std::vector<AnimSceneEntry>& CuratedAnimScenes() {
    static const std::vector<AnimSceneEntry> kScenes = {
        {"Gym Squat (.zas)",       "scripted@activities@gym@squat"},
        {"Gym Bench Press (.zas)", "scripted@activities@gym@bench_press"},
        {"Gym Pull-Up (.zas)",     "scripted@activities@gym@pullup"},
        {"Bar Drink (.zas)",       "scripted@activities@bar@drink"},
    };
    return kScenes;
}

const std::vector<PoseBoneInfo>& PoseBones() {
    static const std::vector<PoseBoneInfo> kBones = {
        {"Head",          BoneTag("SKEL_HEAD")},
        {"Neck",          BoneTag("SKEL_NECK_1")},
        {"Spine Root",    BoneTag("SKEL_SPINE_ROOT")},
        {"Upper Spine",   BoneTag("SKEL_SPINE3")},
        {"L Upper Arm",   BoneTag("SKEL_L_UPPERARM")},
        {"L Forearm",     BoneTag("SKEL_L_FOREARM")},
        {"L Hand",        BoneTag("SKEL_L_HAND")},
        {"R Upper Arm",   BoneTag("SKEL_R_UPPERARM")},
        {"R Forearm",     BoneTag("SKEL_R_FOREARM")},
        {"R Hand",        BoneTag("SKEL_R_HAND")},
        {"L Thigh",       BoneTag("SKEL_L_THIGH")},
        {"R Thigh",       BoneTag("SKEL_R_THIGH")},
    };
    return kBones;
}

void TickDirector(VItchState& st) {
    if (!st.dollyPlaying && !st.orbitCamActive && !st.animScenePendingEnter) return;
    safety::RunGuarded(ModuleId::Director, "tick-director", [&] {
        TickDirectorInner(st);
    });
}

void RecordDollyKeyframe(VItchState& st) {
    if (st.dollyKeyframes.size() >= 16) {
        showNotification("VItch Director: max 16 keyframes reached");
        return;
    }
    safety::RunGuarded(ModuleId::Director, "dolly-record", [&] {
        DollyKeyframe kf;
        if (st.freecamActive) {
            kf.pos = st.freecamPos;
            kf.rot = st.freecamRot;
            kf.fov = st.freecamFov;
        } else {
            kf.pos = CAM::GET_GAMEPLAY_CAM_COORD();
            kf.rot = CAM::GET_GAMEPLAY_CAM_ROT(2);
            kf.fov = st.freecamFov;
        }
        st.dollyKeyframes.push_back(kf);
        char msg[80];
        std::snprintf(msg, sizeof(msg), "VItch Director: recorded Keyframe #%zu", st.dollyKeyframes.size());
        showNotification(msg);
    });
}

void ClearDollyKeyframes(VItchState& st) {
    ToggleDollyPlayback(st, false);
    st.dollyKeyframes.clear();
    showNotification("VItch Director: cleared dolly keyframes");
}

void ToggleDollyPlayback(VItchState& st, bool play) {
    safety::RunGuarded(ModuleId::Director, "dolly-toggle", [&] {
        if (!play) {
            st.dollyPlaying = false;
            st.dollyElapsed = 0.0f;
            DestroyScriptCam(st.dollyCamHandle);
            return;
        }
        if (st.dollyKeyframes.size() < 2) {
            showNotification("VItch Director: record at least 2 keyframes first");
            return;
        }
        if (st.freecamActive) features::ToggleFreecam(st, false);
        if (st.orbitCamActive) ToggleOrbitCam(st, false);
        DestroyScriptCam(st.dollyCamHandle);
        st.dollyCamHandle = CAM::CREATE_CAMERA(Joaat("DEFAULT_SCRIPTED_CAMERA"), TRUE);
        if (st.dollyCamHandle == 0) {
            showNotification("VItch Director: failed to create dolly camera");
            return;
        }
        const auto& k0 = st.dollyKeyframes[0];
        CAM::SET_CAM_COORD(st.dollyCamHandle, k0.pos, FALSE);
        CAM::SET_CAM_ROT(st.dollyCamHandle, k0.rot, 2, FALSE);
        CAM::SET_CAM_FOV(st.dollyCamHandle, k0.fov);
        CAM::SET_CAM_ACTIVE(st.dollyCamHandle, TRUE);
        CAM::RENDER_SCRIPT_CAMS(TRUE, FALSE, 0, TRUE, FALSE, 0);
        st.dollyElapsed = 0.0f;
        st.dollyPlaying = true;
        showNotification("VItch Director: playing keyframe dolly (Save Guard active)");
    });
}

void ToggleOrbitCam(VItchState& st, bool enable) {
    safety::RunGuarded(ModuleId::Director, "orbit-toggle", [&] {
        if (!enable) {
            st.orbitCamActive = false;
            DestroyScriptCam(st.orbitCamHandle);
            return;
        }
        if (st.freecamActive) features::ToggleFreecam(st, false);
        if (st.dollyPlaying) ToggleDollyPlayback(st, false);
        DestroyScriptCam(st.orbitCamHandle);
        st.orbitCamHandle = CAM::CREATE_CAMERA(Joaat("DEFAULT_SCRIPTED_CAMERA"), TRUE);
        if (st.orbitCamHandle == 0) {
            showNotification("VItch Director: failed to create orbit camera");
            return;
        }
        CAM::SET_CAM_ACTIVE(st.orbitCamHandle, TRUE);
        CAM::RENDER_SCRIPT_CAMS(TRUE, FALSE, 0, TRUE, FALSE, 0);
        st.orbitCamActive = true;
        showNotification("VItch Director: Orbit Cam active (Save Guard active)");
    });
}

void PlayScenario(VItchState&, size_t idx) {
    const auto& list = CuratedScenarios();
    if (idx >= list.size()) return;
    safety::RunGuarded(ModuleId::Director, "play-scenario", [&] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;
        TASK::CLEAR_PED_TASKS(me, FALSE, FALSE);
        TASK::TASK_START_SCENARIO_IN_PLACE_HASH(
            me, Joaat(list[idx].hashName), -1, TRUE, 0, 0.0f, FALSE);
        char msg[96];
        std::snprintf(msg, sizeof(msg), "VItch Director: scenario -> %s", list[idx].name);
        showNotification(msg);
    });
}

void PlayAnimScene(VItchState& st, size_t idx) {
    const auto& list = CuratedAnimScenes();
    if (idx >= list.size()) return;
    safety::RunGuarded(ModuleId::Director, "play-animscene", [&] {
        if (st.activeAnimSceneId > 0) {
            animSceneRelease(st.activeAnimSceneId);
            st.activeAnimSceneId = 0;
        }
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;
        const Vector3 pos = ENTITY::GET_ENTITY_COORDS(me, FALSE);
        const float origin[4] = {pos.x, pos.y, pos.z, ENTITY::GET_ENTITY_HEADING(me)};
        const int id = animSceneMake(Joaat(list[idx].sceneName), origin);
        if (id <= 0) {
            showNotification("VItch Director: animScene unavailable on this build");
            return;
        }
        st.activeAnimSceneId = id;
        animSceneStart(id);
        st.animScenePendingEnter = true;
        char msg[96];
        std::snprintf(msg, sizeof(msg), "VItch Director: starting %s", list[idx].name);
        showNotification(msg);
    });
}

void StopAnimationsAndScenes(VItchState& st) {
    safety::RunGuarded(ModuleId::Director, "stop-anim", [&] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (me.valid() && ENTITY::DOES_ENTITY_EXIST(me)) {
            TASK::CLEAR_PED_TASKS_IMMEDIATELY(me, FALSE, FALSE);
        }
        if (st.activeAnimSceneId > 0) {
            animSceneRelease(st.activeAnimSceneId);
            st.activeAnimSceneId = 0;
        }
        st.animScenePendingEnter = false;
        showNotification("VItch Director: stopped animation / scene");
    });
}

void ApplyPosePreset(VItchState& st, int presetIdx) {
    safety::RunGuarded(ModuleId::Director, "pose-preset", [&] {
        st.poseBoneRots.fill(0.0f);
        auto setBone = [&](int boneIdx, float rx, float ry, float rz) {
            st.poseBoneRots[static_cast<size_t>(boneIdx * 3 + 0)] = rx;
            st.poseBoneRots[static_cast<size_t>(boneIdx * 3 + 1)] = ry;
            st.poseBoneRots[static_cast<size_t>(boneIdx * 3 + 2)] = rz;
        };
        const char* name = "Reset";
        switch (presetIdx) {
            case 0:  // Salute
                name = "Salute";
                setBone(7, 0.0f, -65.0f, 35.0f);   // R Upper Arm
                setBone(8, 0.0f, 0.0f, 115.0f);    // R Forearm
                setBone(0, 0.0f, 5.0f, -8.0f);     // Head
                break;
            case 1:  // Hands Up
                name = "Hands Up";
                setBone(4, 0.0f, -80.0f, -20.0f);  // L Upper Arm
                setBone(5, 0.0f, 0.0f, 75.0f);     // L Forearm
                setBone(7, 0.0f, -80.0f, 20.0f);   // R Upper Arm
                setBone(8, 0.0f, 0.0f, 75.0f);     // R Forearm
                break;
            case 2:  // Arms Crossed
                name = "Arms Crossed";
                setBone(4, 25.0f, -15.0f, 45.0f);
                setBone(5, 0.0f, 0.0f, 95.0f);
                setBone(7, -25.0f, -15.0f, -45.0f);
                setBone(8, 0.0f, 0.0f, 95.0f);
                break;
            case 3:  // Hero Pose
                name = "Hero Pose";
                setBone(3, -8.0f, 0.0f, 0.0f);     // Upper Spine
                setBone(0, 10.0f, 0.0f, 12.0f);    // Head
                setBone(4, 0.0f, -25.0f, -35.0f);
                setBone(5, 0.0f, 0.0f, 60.0f);
                setBone(7, 0.0f, -25.0f, 35.0f);
                setBone(8, 0.0f, 0.0f, 60.0f);
                break;
            default:  // Chill Lean
                name = "Chill Lean";
                setBone(2, 0.0f, 8.0f, 0.0f);
                setBone(0, 5.0f, -10.0f, 15.0f);
                setBone(7, 0.0f, -15.0f, 20.0f);
                break;
        }
        ApplyAllPoseBones(st);
        char msg[80];
        std::snprintf(msg, sizeof(msg), "VItch Pose Studio: applied %s", name);
        showNotification(msg);
    });
}

void AdjustPoseBone(VItchState& st, int boneIdx, int axis, float deltaDeg) {
    if (boneIdx < 0 || boneIdx >= 12 || axis < 0 || axis > 2) return;
    safety::RunGuarded(ModuleId::Director, "pose-adjust", [&] {
        float& val = st.poseBoneRots[static_cast<size_t>(boneIdx * 3 + axis)];
        val = std::clamp(val + deltaDeg, -180.0f, 180.0f);
        ApplyAllPoseBones(st);
    });
}

void ResetPoseStudio(VItchState& st) {
    safety::RunGuarded(ModuleId::Director, "pose-reset", [&] {
        st.poseBoneRots.fill(0.0f);
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (me.valid() && ENTITY::DOES_ENTITY_EXIST(me)) {
            pedBoneRotationClear(me, 0);
            pedBoneTransformClear(me, 0);
        }
        if (st.poseTargetEntity.valid() && st.poseTargetEntity != me &&
            ENTITY::DOES_ENTITY_EXIST(st.poseTargetEntity)) {
            pedBoneRotationClear(st.poseTargetEntity, 0);
            pedBoneTransformClear(st.poseTargetEntity, 0);
        }
        st.poseActive = false;
        showNotification("VItch Pose Studio: cleared all bone poses");
    });
}

void CleanupDirector(VItchState& st) {
    safety::RunGuarded(ModuleId::Director, "cleanup-director", [&] {
        st.dollyPlaying = false;
        st.dollyElapsed = 0.0f;
        DestroyScriptCam(st.dollyCamHandle);
        st.orbitCamActive = false;
        DestroyScriptCam(st.orbitCamHandle);
        if (st.activeAnimSceneId > 0) {
            animSceneRelease(st.activeAnimSceneId);
            st.activeAnimSceneId = 0;
        }
        st.animScenePendingEnter = false;
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (me.valid() && ENTITY::DOES_ENTITY_EXIST(me)) {
            pedBoneRotationClear(me, 0);
            pedBoneTransformClear(me, 0);
        }
        if (st.poseTargetEntity.valid() && st.poseTargetEntity != me &&
            ENTITY::DOES_ENTITY_EXIST(st.poseTargetEntity)) {
            pedBoneRotationClear(st.poseTargetEntity, 0);
            pedBoneTransformClear(st.poseTargetEntity, 0);
        }
        st.poseBoneRots.fill(0.0f);
        st.poseActive = false;
    });
}

}  // namespace vitch::director
