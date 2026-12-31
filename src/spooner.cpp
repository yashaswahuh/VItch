#include "spooner.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <xinput.h>

#include "safety.hpp"
#include "texture_loader.hpp"

namespace vitch::spooner {

namespace {

constexpr float kPi = 3.1415926535f;
constexpr float kDegToRad = kPi / 180.0f;

int g_lastSpoonerWheel = 0;
bool g_wasSpoonerGrab = false;
ULONGLONG g_lastSpoonerKeyMs = 0;

void SpoonerAnglesToVectors(float pitchDeg, float yawDeg, Vector3& fwd, Vector3& right) {
    const float p = pitchDeg * kDegToRad;
    const float y = yawDeg * kDegToRad;
    const float cp = std::cos(p);
    fwd = Vector3{-std::sin(y) * cp, std::cos(y) * cp, std::sin(p), 0.0f};
    right = Vector3{std::cos(y), std::sin(y), 0.0f, 0.0f};
}

Vector3 CamForward() {
    const Vector3 rot = CAM::GET_GAMEPLAY_CAM_ROT(2);
    const float p = rot.x * kDegToRad;
    const float y = rot.z * kDegToRad;
    const float cp = std::cos(p);
    return Vector3{-std::sin(y) * cp, std::cos(y) * cp, std::sin(p), 0.0f};
}

std::filesystem::path ScenesDir() {
    const auto modDir = assets::GetModuleDir(State().module);
    if (!modDir.empty()) {
        return modDir / "VItch" / "scenes";
    }
    return std::filesystem::path("mods") / "VItch" / "scenes";
}

SpoonerProp* SelectedProp(VItchState& st) {
    if (st.spoonerSelectedIdx < 0 ||
        st.spoonerSelectedIdx >= static_cast<int>(st.spoonerProps.size())) {
        return nullptr;
    }
    auto& p = st.spoonerProps[static_cast<size_t>(st.spoonerSelectedIdx)];
    if (!p.handle.valid() || !ENTITY::DOES_ENTITY_EXIST(p.handle)) return nullptr;
    return &p;
}

void ApplyAttach(const SpoonerProp& p) {
    if (!p.attached || !p.attachedTo.valid() || !ENTITY::DOES_ENTITY_EXIST(p.attachedTo)) return;
    ENTITY::ATTACH_ENTITY_TO_ENTITY(
        p.handle, p.attachedTo, 0,
        p.attachOffset, p.attachRot,
        FALSE, FALSE, FALSE, FALSE, 2);
}

}  // namespace

const std::vector<CuratedProp>& CuratedProps() {
    static const std::vector<CuratedProp> kProps = {
        // Barricades & Road
        {"Traffic Cone",        "prop_am_light_cone_01a",  "Barricades"},
        {"Roadblock Cone",      "prop_roadcone02a",        "Barricades"},
        {"Concrete Barrier",    "prop_barrier_work05",     "Barricades"},
        {"Police Barrier",      "prop_barrier_work06a",    "Barricades"},
        {"Metal Bollard",       "prop_bollard_02a",        "Barricades"},
        {"Road Sign Stop",      "prop_sign_road_01a",      "Barricades"},
        {"Sandbag Wall",        "prop_mb_sandblock_01",    "Barricades"},
        {"Chain Fence",         "prop_fnclink_03a",        "Barricades"},
        // Ramps & Stunts
        {"Stunt Ramp Small",    "prop_mp_ramp_01",         "Ramps"},
        {"Stunt Ramp Medium",   "prop_mp_ramp_02",         "Ramps"},
        {"Stunt Ramp Large",    "prop_mp_ramp_03",         "Ramps"},
        {"Wood Jump Ramp",      "prop_jetski_ramp_01",     "Ramps"},
        {"Container Ramp",      "prop_container_01a",      "Ramps"},
        {"Flatbed Deck",        "prop_dock_bouy_1",        "Ramps"},
        // Lighting & FX
        {"Work Floodlight",     "prop_worklight_03b",      "Lighting"},
        {"Tripod Floodlight",   "prop_worklight_01a",      "Lighting"},
        {"Campfire",            "prop_beach_fire",         "Lighting"},
        {"Street Lamp",         "prop_streetlight_01",     "Lighting"},
        {"Neon Beer Sign",      "prop_beer_neon_01",       "Lighting"},
        {"Studio Spot",         "prop_studio_light_01",    "Lighting"},
        // Furniture & Club
        {"Folding Chair",       "prop_chair_01a",          "Furniture"},
        {"Beach Lounger",       "prop_patio_lounger1",     "Furniture"},
        {"Beach Umbrella",      "prop_parasol_01",         "Furniture"},
        {"Picnic Table",        "prop_table_04",           "Furniture"},
        {"Bar Stool",           "prop_bar_stool_01",       "Furniture"},
        {"Medical Gurney",      "prop_am_gurney_01a",      "Furniture"},
        {"Office Desk",         "prop_office_desk_01",     "Furniture"},
        {"Leather Sofa",        "prop_couch_01",           "Furniture"},
        {"Arcade Cabinet",      "prop_arcade_01a",         "Furniture"},
        {"DJ Turntable",        "prop_dj_deck_01",         "Furniture"},
        // Industrial & Containers
        {"Metal Barrel",        "prop_barrel_02a",         "Industrial"},
        {"Explosive Barrel",    "prop_barrel_exp_01a",     "Industrial"},
        {"Wooden Crate",        "prop_box_wood01a",        "Industrial"},
        {"Ammo Crate",          "prop_box_ammo03a",        "Industrial"},
        {"Wooden Pallet",       "prop_pallet_02a",         "Industrial"},
        {"Cargo Container",     "prop_container_03a",      "Industrial"},
        {"Dumpster",            "prop_dumpster_01a",       "Industrial"},
        {"Generator",           "prop_generator_01a",      "Industrial"},
        {"Scaffolding",         "prop_scafold_01a",        "Industrial"},
        // Beach & Nature
        {"Surfboard",           "prop_surf_board_01",      "Beach"},
        {"Lifeguard Buoy",      "prop_lifebuoy_01",        "Beach"},
        {"Palm Pot",            "prop_pot_plant_05a",      "Beach"},
        {"Cooler Box",          "prop_coolbox_01",         "Beach"},
        {"Beach Ball",          "prop_beachball_02",       "Beach"},
        {"Tiki Torch",          "prop_tiki_torch_01",      "Beach"},
        // Audio & Media
        {"Boombox",             "prop_boombox_01",         "Audio"},
        {"PA Speaker",          "prop_speaker_01",         "Audio"},
        {"TV Monitor",          "prop_tv_flat_01",         "Audio"},
        {"Film Camera",         "prop_v_cam_01",           "Audio"},
        {"Clapperboard",        "prop_clapperboard_01",    "Audio"},
    };
    return kProps;
}

void ToggleSpoonerCam(VItchState& st, bool enable) {
    safety::RunGuarded(ModuleId::Spooner, "spooner-cam-toggle", [&] {
        if (enable == st.spoonerCamActive) return;
        if (enable) {
            if (st.freecamActive) {
                st.freecamActive = false;
                if (st.freecamHandle != 0) {
                    CAM::SET_CAM_ACTIVE(st.freecamHandle, FALSE);
                    CAM::DESTROY_CAM(st.freecamHandle, FALSE);
                    st.freecamHandle = 0;
                }
            }
            st.spoonerCamPos = CAM::GET_GAMEPLAY_CAM_COORD();
            st.spoonerCamRot = CAM::GET_GAMEPLAY_CAM_ROT(2);
            st.spoonerCamHandle = CAM::CREATE_CAMERA(Joaat("DEFAULT_SCRIPTED_CAMERA"), TRUE);
            CAM::SET_CAM_COORD(st.spoonerCamHandle, st.spoonerCamPos, FALSE);
            CAM::SET_CAM_ROT(st.spoonerCamHandle, st.spoonerCamRot, 2, FALSE);
            CAM::SET_CAM_FOV(st.spoonerCamHandle, 68.0f);
            CAM::SET_CAM_ACTIVE(st.spoonerCamHandle, TRUE);
            CAM::RENDER_SCRIPT_CAMS(TRUE, FALSE, 0, TRUE, FALSE, 0);
            st.spoonerCamActive = true;
            st.spoonerGrabbedEntity = Entity{};
            VhMouse m{};
            m.size = sizeof(m);
            if (getMouseState(&m)) g_lastSpoonerWheel = m.wheel;
            showNotification("VItch Spooner Cam ON: LMB/A grab, Wheel dist, G ground, F freeze, X del, H help");
        } else {
            if (st.spoonerCamHandle != 0) {
                CAM::RENDER_SCRIPT_CAMS(FALSE, FALSE, 0, TRUE, FALSE, 0);
                CAM::SET_CAM_ACTIVE(st.spoonerCamHandle, FALSE);
                CAM::DESTROY_CAM(st.spoonerCamHandle, FALSE);
                st.spoonerCamHandle = 0;
            }
            st.spoonerCamActive = false;
            st.spoonerGrabbedEntity = Entity{};
            showNotification("VItch Spooner Cam OFF");
        }
    });
}

void TickSpoonerCam(VItchState& st) {
    if (!st.spoonerCamActive || st.spoonerCamHandle == 0) return;
    safety::RunGuarded(ModuleId::Spooner, "spooner-cam-tick", [&] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        const float dt = std::clamp(MISC::GET_FRAME_TIME(), 0.001f, 0.1f);
        float moveFwd = 0.0f, moveRight = 0.0f, moveUp = 0.0f, speedMult = 1.0f;

        if (!st.deckOpen && !st.paletteOpen) {
            if (keyIsDown('W')) moveFwd += 1.0f;
            if (keyIsDown('S')) moveFwd -= 1.0f;
            if (keyIsDown('D')) moveRight += 1.0f;
            if (keyIsDown('A')) moveRight -= 1.0f;
            if (keyIsDown('E') || keyIsDown(VK_SPACE)) moveUp += 1.0f;
            if (keyIsDown('Q') || keyIsDown(VK_CONTROL)) moveUp -= 1.0f;
            if (keyIsDown(VK_SHIFT)) speedMult = 2.8f;
            if (keyIsDown(VK_MENU)) speedMult = 0.25f;

            const float rotSpeed = 95.0f * dt;
            if (keyIsDown(VK_LEFT))  st.spoonerCamRot.z += rotSpeed;
            if (keyIsDown(VK_RIGHT)) st.spoonerCamRot.z -= rotSpeed;
            if (keyIsDown(VK_UP))    st.spoonerCamRot.x += rotSpeed;
            if (keyIsDown(VK_DOWN))  st.spoonerCamRot.x -= rotSpeed;

            VhPad pad{};
            bool padGrab = false;
            if (getPadState(&pad)) {
                holdGamePad(st.module, "VItchSpooner", VH_PADMASK_LEFT_STICK | VH_PADMASK_RIGHT_STICK | VH_PADMASK_LT | VH_PADMASK_RT);
                auto norm = [](SHORT v) -> float {
                    float f = static_cast<float>(v) / 32767.0f;
                    return (std::fabs(f) < 0.16f) ? 0.0f : f;
                };
                moveFwd += norm(pad.thumbLY);
                moveRight += norm(pad.thumbLX);
                st.spoonerCamRot.z -= norm(pad.thumbRX) * 140.0f * dt;
                st.spoonerCamRot.x += norm(pad.thumbRY) * 105.0f * dt;
                if (pad.rightTrigger > 25) moveUp += static_cast<float>(pad.rightTrigger) / 255.0f;
                if (pad.leftTrigger > 25)  moveUp -= static_cast<float>(pad.leftTrigger) / 255.0f;
                if (pad.buttons & XINPUT_GAMEPAD_LEFT_SHOULDER) speedMult = 2.8f;
                padGrab = (pad.buttons & XINPUT_GAMEPAD_A) != 0;
            }
            st.spoonerCamRot.x = std::clamp(st.spoonerCamRot.x, -85.0f, 85.0f);

            Vector3 fwd{}, right{};
            SpoonerAnglesToVectors(st.spoonerCamRot.x, st.spoonerCamRot.z, fwd, right);
            const float step = st.spoonerCamSpeed * speedMult * dt;
            st.spoonerCamPos.x += (fwd.x * moveFwd + right.x * moveRight) * step;
            st.spoonerCamPos.y += (fwd.y * moveFwd + right.y * moveRight) * step;
            st.spoonerCamPos.z += (fwd.z * moveFwd + moveUp) * step;

            CAM::SET_CAM_COORD(st.spoonerCamHandle, st.spoonerCamPos, FALSE);
            CAM::SET_CAM_ROT(st.spoonerCamHandle, st.spoonerCamRot, 2, FALSE);

            // Mouse wheel distance / rotation + LMB grab
            VhMouse m{};
            m.size = sizeof(m);
            const bool hasMouse = getMouseState(&m) != FALSE;
            const bool grabDown = (hasMouse && (m.buttons & 1u) != 0) || padGrab;

            if (hasMouse) {
                const int dWheel = m.wheel - g_lastSpoonerWheel;
                g_lastSpoonerWheel = m.wheel;
                if (dWheel != 0 && st.spoonerGrabbedEntity.valid() && ENTITY::DOES_ENTITY_EXIST(st.spoonerGrabbedEntity)) {
                    const float notches = static_cast<float>(dWheel) / 120.0f;
                    if (keyIsDown(VK_SHIFT) || keyIsDown(VK_MENU) || keyIsDown(VK_CONTROL)) {
                        Vector3 rot = ENTITY::GET_ENTITY_ROTATION(st.spoonerGrabbedEntity, 2);
                        if (keyIsDown(VK_SHIFT)) rot.z += notches * 10.0f;
                        else if (keyIsDown(VK_MENU)) rot.x += notches * 10.0f;
                        else rot.y += notches * 10.0f;
                        ENTITY::SET_ENTITY_ROTATION(st.spoonerGrabbedEntity, rot, 2, TRUE);
                    } else {
                        st.spoonerGrabDist = std::clamp(st.spoonerGrabDist + notches * 1.25f, 2.5f, 80.0f);
                    }
                }
            }

            if (grabDown && !g_wasSpoonerGrab) {
                const Vector3 to{st.spoonerCamPos.x + fwd.x * 80.0f, st.spoonerCamPos.y + fwd.y * 80.0f, st.spoonerCamPos.z + fwd.z * 80.0f, 0.0f};
                VhRayHit hit{};
                if (raycast(&st.spoonerCamPos, &to, VH_RAY_ALL, me, VH_RAY_THROUGH_GLASS, &hit) == 1 &&
                    hit.entity.valid() && hit.entity != me && ENTITY::DOES_ENTITY_EXIST(hit.entity)) {
                    st.spoonerGrabbedEntity = hit.entity;
                    const float dx = hit.pos.x - st.spoonerCamPos.x;
                    const float dy = hit.pos.y - st.spoonerCamPos.y;
                    const float dz = hit.pos.z - st.spoonerCamPos.z;
                    st.spoonerGrabDist = std::clamp(std::sqrt(dx * dx + dy * dy + dz * dz), 2.5f, 80.0f);
                    ENTITY::FREEZE_ENTITY_POSITION(st.spoonerGrabbedEntity, TRUE);
                }
            } else if (!grabDown && g_wasSpoonerGrab) {
                st.spoonerGrabbedEntity = Entity{};
            }
            g_wasSpoonerGrab = grabDown;

            if (st.spoonerGrabbedEntity.valid() && ENTITY::DOES_ENTITY_EXIST(st.spoonerGrabbedEntity)) {
                const Vector3 dest{
                    st.spoonerCamPos.x + fwd.x * st.spoonerGrabDist,
                    st.spoonerCamPos.y + fwd.y * st.spoonerGrabDist,
                    st.spoonerCamPos.z + fwd.z * st.spoonerGrabDist,
                    0.0f
                };
                ENTITY::SET_ENTITY_COORDS_NO_OFFSET(st.spoonerGrabbedEntity, dest, FALSE, FALSE, FALSE, 0.0f);
            }

            // Quick Spooner hotkeys (G = snap ground, F = toggle freeze, X = delete, H = toggle help)
            const ULONGLONG nowK = GetTickCount64();
            if (nowK - g_lastSpoonerKeyMs >= 260) {
                if (keyIsDown('H')) {
                    st.spoonerShowHelp = !st.spoonerShowHelp;
                    g_lastSpoonerKeyMs = nowK;
                } else if (st.spoonerGrabbedEntity.valid() && ENTITY::DOES_ENTITY_EXIST(st.spoonerGrabbedEntity)) {
                    if (keyIsDown('G')) {
                        const Vector3 cur = ENTITY::GET_ENTITY_COORDS(st.spoonerGrabbedEntity, FALSE);
                        alignas(16) float zBuf[4] = {};
                        alignas(16) float nBuf[4] = {};
                        if (MISC::GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD(Vector3{cur.x, cur.y, cur.z + 2.0f, 0.0f},
                                                                       reinterpret_cast<Any>(zBuf), reinterpret_cast<Any>(nBuf))) {
                            ENTITY::SET_ENTITY_COORDS_NO_OFFSET(st.spoonerGrabbedEntity, Vector3{cur.x, cur.y, zBuf[0], 0.0f}, FALSE, FALSE, FALSE, 0.0f);
                        }
                        g_lastSpoonerKeyMs = nowK;
                    } else if (keyIsDown('F')) {
                        ENTITY::FREEZE_ENTITY_POSITION(st.spoonerGrabbedEntity, FALSE);
                        st.spoonerGrabbedEntity = Entity{};
                        showNotification("VItch Spooner: released & unfroze entity");
                        g_lastSpoonerKeyMs = nowK;
                    } else if (keyIsDown('X')) {
                        char ownerBuf[64] = {};
                        if (entityOwnerGet(st.spoonerGrabbedEntity, ownerBuf, sizeof(ownerBuf)) > 0 && std::strcmp(ownerBuf, "vitch") != 0) {
                            showNotification("VItch Safety: cannot delete another mod's entity");
                        } else {
                            Entity copy = st.spoonerGrabbedEntity;
                            ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&copy));
                            st.spoonerGrabbedEntity = Entity{};
                            showNotification("VItch Spooner: deleted grabbed entity");
                        }
                        g_lastSpoonerKeyMs = nowK;
                    }
                }
            }
        }

        // Draw crosshair & compact help card (hidden in Clean Recording Mode)
        if (!st.cleanRecordingMode) {
            const uint32_t crossCol = st.spoonerGrabbedEntity.valid() ? 0x3AD69BFF : 0x3AE0FFFF;
            drawLine(0.492f, 0.5f, 0.508f, 0.5f, 0.0018f, crossCol);
            drawLine(0.5f, 0.486f, 0.5f, 0.514f, 0.0018f, crossCol);
            if (st.spoonerShowHelp) {
                drawRect(0.755f, 0.855f, 0.232f, 0.120f, 0x0B0814CC);
                drawText("SPOONER CAM  [H] Hide", 0.765f, 0.862f, 0.014f, 0xFF3E72FF, 0);
                drawText("WASD/Arrows: Fly  |  LMB/A: Grab & Drag", 0.765f, 0.886f, 0.0125f, 0xF1EEF7FF, 0);
                drawText("Wheel: Distance  |  Shift/Alt+Wheel: Rotate", 0.765f, 0.908f, 0.0125f, 0xF1EEF7FF, 0);
                drawText("G: Ground  |  F: Unfreeze  |  X: Delete", 0.765f, 0.930f, 0.0125f, 0x8C859EFF, 0);
            }
        }
    });
}

void SnapSelectedToGround(VItchState& st) {
    safety::RunGuarded(ModuleId::Spooner, "spooner-snap-ground", [&] {
        SpoonerProp* p = SelectedProp(st);
        if (!p) return;
        alignas(16) float zBuf[4] = {};
        alignas(16) float nBuf[4] = {};
        if (MISC::GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD(Vector3{p->pos.x, p->pos.y, p->pos.z + 5.0f, 0.0f},
                                                       reinterpret_cast<Any>(zBuf), reinterpret_cast<Any>(nBuf))) {
            p->pos.z = zBuf[0];
            ENTITY::SET_ENTITY_COORDS_NO_OFFSET(p->handle, p->pos, FALSE, FALSE, FALSE, 0.0f);
            showNotification("VItch Spooner: snapped prop to ground");
        }
    });
}

float MoveStepMeters(int idx) noexcept {
    static constexpr float kSteps[4] = {0.05f, 0.25f, 1.0f, 5.0f};
    return kSteps[std::clamp(idx, 0, 3)];
}

float TurnStepDegrees(int idx) noexcept {
    static constexpr float kSteps[4] = {1.0f, 5.0f, 15.0f, 45.0f};
    return kSteps[std::clamp(idx, 0, 3)];
}

void SpawnPropByName(VItchState& st, const char* modelName, const char* displayName) {
    if (!modelName || !modelName[0]) return;
    if (st.spoonerProps.size() >= 64) {
        showNotification("VItch Spooner: prop limit reached (64 max)");
        return;
    }
    const uint64_t key = ModelKey64(modelName);
    const std::string nm = displayName ? displayName : modelName;

    QueueAction("spooner-spawn", [key, nm] {
        auto& s = State();
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;

        Vector3 spawnPos{};
        const Vector3 camPos = CAM::GET_GAMEPLAY_CAM_COORD();
        const Vector3 fwd = CamForward();
        const Vector3 to{camPos.x + fwd.x * 35.0f, camPos.y + fwd.y * 35.0f, camPos.z + fwd.z * 35.0f, 0.0f};
        VhRayHit hit{};
        if (raycast(&camPos, &to, VH_RAY_ALL, me, VH_RAY_THROUGH_GLASS, &hit) == 1) {
            spawnPos = hit.pos;
        } else {
            spawnPos = ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(me, Vector3{0.0f, 4.0f, 0.0f, 0.0f});
        }

        Object obj{};
        if (!spawnObject(key, spawnPos, &obj) || !obj.valid()) {
            char msg[128];
            std::snprintf(msg, sizeof(msg), "VItch Spooner: failed to spawn %s", nm.c_str());
            showNotification(msg);
            return;
        }

        safety::RunGuarded(ModuleId::Spooner, "spooner-post-spawn", [&] {
            entityOwnerSet(obj, "vitch");
            ENTITY::FREEZE_ENTITY_POSITION(obj, TRUE);
            SpoonerProp sp;
            sp.handle = obj;
            sp.modelKey = key;
            sp.name = nm;
            sp.pos = ENTITY::GET_ENTITY_COORDS(obj, FALSE);
            sp.rot = ENTITY::GET_ENTITY_ROTATION(obj, 2);
            sp.frozen = true;
            s.spoonerProps.push_back(std::move(sp));
            s.spoonerSelectedIdx = static_cast<int>(s.spoonerProps.size()) - 1;
            s.spawnedEntities.push_back(obj);
        });

        char msg[128];
        std::snprintf(msg, sizeof(msg), "VItch Spooner: spawned %s (#%zu)", nm.c_str(), s.spoonerProps.size());
        showNotification(msg);
    }, true);
}

void NudgeSelectedPos(VItchState& st, float dx, float dy, float dz) {
    safety::RunGuarded(ModuleId::Spooner, "spooner-nudge-pos", [&] {
        SpoonerProp* p = SelectedProp(st);
        if (!p) return;
        if (p->attached) {
            NudgeAttachOffset(st, dx, dy, dz);
            return;
        }
        p->pos.x += dx;
        p->pos.y += dy;
        p->pos.z += dz;
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(p->handle, p->pos, FALSE, FALSE, FALSE, 0.0f);
    });
}

void NudgeSelectedRot(VItchState& st, float dp, float dr, float dyaw) {
    safety::RunGuarded(ModuleId::Spooner, "spooner-nudge-rot", [&] {
        SpoonerProp* p = SelectedProp(st);
        if (!p) return;
        if (p->attached) {
            p->attachRot.x += dp;
            p->attachRot.y += dr;
            p->attachRot.z += dyaw;
            ApplyAttach(*p);
            return;
        }
        p->rot.x += dp;
        p->rot.y += dr;
        p->rot.z += dyaw;
        ENTITY::SET_ENTITY_ROTATION(p->handle, p->rot, 2, TRUE);
    });
}

void LevelSelectedUpright(VItchState& st) {
    safety::RunGuarded(ModuleId::Spooner, "spooner-level", [&] {
        SpoonerProp* p = SelectedProp(st);
        if (!p) return;
        p->rot.x = 0.0f;
        p->rot.y = 0.0f;
        ENTITY::SET_ENTITY_ROTATION(p->handle, p->rot, 2, TRUE);
        showNotification("VItch Spooner: leveled prop upright");
    });
}

void ToggleSelectedFreeze(VItchState& st) {
    safety::RunGuarded(ModuleId::Spooner, "spooner-freeze", [&] {
        SpoonerProp* p = SelectedProp(st);
        if (!p) return;
        p->frozen = !p->frozen;
        ENTITY::FREEZE_ENTITY_POSITION(p->handle, p->frozen ? TRUE : FALSE);
    });
}

void CloneSelectedProp(VItchState& st) {
    SpoonerProp* p = SelectedProp(st);
    if (!p) return;
    if (st.spoonerProps.size() >= 64) {
        showNotification("VItch Spooner: prop limit reached (64 max)");
        return;
    }
    const uint64_t key = p->modelKey;
    const std::string nm = p->name;
    const Vector3 pos{p->pos.x + 1.0f, p->pos.y, p->pos.z, 0.0f};
    const Vector3 rot = p->rot;
    const bool frozen = p->frozen;

    QueueAction("spooner-clone", [key, nm, pos, rot, frozen] {
        auto& s = State();
        Object obj{};
        if (!spawnObject(key, pos, &obj) || !obj.valid()) return;
        safety::RunGuarded(ModuleId::Spooner, "spooner-post-clone", [&] {
            entityOwnerSet(obj, "vitch");
            ENTITY::SET_ENTITY_COORDS_NO_OFFSET(obj, pos, FALSE, FALSE, FALSE, 0.0f);
            ENTITY::SET_ENTITY_ROTATION(obj, rot, 2, TRUE);
            ENTITY::FREEZE_ENTITY_POSITION(obj, frozen ? TRUE : FALSE);
            SpoonerProp sp;
            sp.handle = obj;
            sp.modelKey = key;
            sp.name = nm;
            sp.pos = pos;
            sp.rot = rot;
            sp.frozen = frozen;
            s.spoonerProps.push_back(std::move(sp));
            s.spoonerSelectedIdx = static_cast<int>(s.spoonerProps.size()) - 1;
            s.spawnedEntities.push_back(obj);
        });
        showNotification("VItch Spooner: cloned prop");
    }, true);
}

void DeleteSelectedProp(VItchState& st) {
    safety::RunGuarded(ModuleId::Spooner, "spooner-delete", [&] {
        if (st.spoonerSelectedIdx < 0 ||
            st.spoonerSelectedIdx >= static_cast<int>(st.spoonerProps.size())) {
            return;
        }
        auto& p = st.spoonerProps[static_cast<size_t>(st.spoonerSelectedIdx)];
        if (p.handle.valid() && ENTITY::DOES_ENTITY_EXIST(p.handle)) {
            if (p.attached) ENTITY::DETACH_ENTITY(p.handle, TRUE, TRUE);
            Entity copy = p.handle;
            ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&copy));
        }
        st.spoonerProps.erase(st.spoonerProps.begin() + st.spoonerSelectedIdx);
        st.spoonerSelectedIdx = st.spoonerProps.empty()
            ? -1
            : std::min(st.spoonerSelectedIdx, static_cast<int>(st.spoonerProps.size()) - 1);
        showNotification("VItch Spooner: deleted selected prop");
    });
}

void UndoLastProp(VItchState& st) {
    if (st.spoonerProps.empty()) return;
    st.spoonerSelectedIdx = static_cast<int>(st.spoonerProps.size()) - 1;
    DeleteSelectedProp(st);
}

void ClearAllProps(VItchState& st, bool deleteThem) {
    safety::RunGuarded(ModuleId::Spooner, "spooner-clear", [&] {
        int count = 0;
        for (auto& p : st.spoonerProps) {
            if (p.handle.valid() && ENTITY::DOES_ENTITY_EXIST(p.handle)) {
                if (p.attached) ENTITY::DETACH_ENTITY(p.handle, TRUE, TRUE);
                ENTITY::FREEZE_ENTITY_POSITION(p.handle, FALSE);
                Entity copy = p.handle;
                if (deleteThem) ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&copy));
                else ENTITY::SET_ENTITY_AS_NO_LONGER_NEEDED(reinterpret_cast<Any>(&copy));
                ++count;
            }
        }
        st.spoonerProps.clear();
        st.spoonerSelectedIdx = -1;
        char msg[80];
        std::snprintf(msg, sizeof(msg), "VItch Spooner: cleared %d props", count);
        showNotification(msg);
    });
}

void AttachSelectedToPlayerOrVehicle(VItchState& st) {
    safety::RunGuarded(ModuleId::Spooner, "spooner-attach", [&] {
        SpoonerProp* p = SelectedProp(st);
        if (!p) { showNotification("VItch Spooner: select a prop first"); return; }
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;
        const Vehicle car = PED::GET_VEHICLE_PED_IS_USING(me, FALSE);
        p->attachedTo = (car.valid() && ENTITY::DOES_ENTITY_EXIST(car)) ? car : me;
        p->attached = true;
        p->frozen = false;
        ENTITY::FREEZE_ENTITY_POSITION(p->handle, FALSE);
        ApplyAttach(*p);
        showNotification(car.valid() ? "VItch Spooner: attached prop to current vehicle"
                                     : "VItch Spooner: attached prop to player");
    });
}

void DetachSelectedProp(VItchState& st) {
    safety::RunGuarded(ModuleId::Spooner, "spooner-detach", [&] {
        SpoonerProp* p = SelectedProp(st);
        if (!p || !p->attached) return;
        ENTITY::DETACH_ENTITY(p->handle, TRUE, TRUE);
        p->attached = false;
        p->attachedTo = Entity{};
        p->pos = ENTITY::GET_ENTITY_COORDS(p->handle, FALSE);
        p->rot = ENTITY::GET_ENTITY_ROTATION(p->handle, 2);
        showNotification("VItch Spooner: detached prop");
    });
}

void NudgeAttachOffset(VItchState& st, float dx, float dy, float dz) {
    safety::RunGuarded(ModuleId::Spooner, "spooner-attach-offset", [&] {
        SpoonerProp* p = SelectedProp(st);
        if (!p || !p->attached) return;
        p->attachOffset.x += dx;
        p->attachOffset.y += dy;
        p->attachOffset.z += dz;
        ApplyAttach(*p);
    });
}

void RefreshSceneList(VItchState& st) {
    st.spoonerSceneFiles.clear();
    std::error_code ec;
    const auto dir = ScenesDir();
    if (!std::filesystem::exists(dir, ec)) return;
    for (const auto& ent : std::filesystem::directory_iterator(dir, ec)) {
        if (ent.is_regular_file() && ent.path().extension() == ".vscene") {
            st.spoonerSceneFiles.push_back(ent.path().stem().string());
        }
    }
    std::sort(st.spoonerSceneFiles.begin(), st.spoonerSceneFiles.end());
}

void SaveSceneSet(VItchState& st) {
    if (st.spoonerProps.empty()) {
        showNotification("VItch Spooner: spawn at least one prop before saving");
        return;
    }
    std::error_code ec;
    const auto dir = ScenesDir();
    std::filesystem::create_directories(dir, ec);
    RefreshSceneList(st);
    char fname[64] = {};
    std::filesystem::path fullPath;
    for (size_t idx = 1; idx <= 999; ++idx) {
        std::snprintf(fname, sizeof(fname), "scene_%02zu.vscene", idx);
        fullPath = dir / fname;
        if (!std::filesystem::exists(fullPath, ec)) break;
    }
    std::ofstream out(fullPath, std::ios::out | std::ios::trunc);
    if (!out) {
        showNotification("VItch Spooner: failed to write scene file");
        return;
    }
    for (const auto& p : st.spoonerProps) {
        char line[256];
        std::snprintf(line, sizeof(line), "%llx|%.48s|%.3f|%.3f|%.3f|%.2f|%.2f|%.2f|%d\n",
                      static_cast<unsigned long long>(p.modelKey), p.name.c_str(),
                      p.pos.x, p.pos.y, p.pos.z, p.rot.x, p.rot.y, p.rot.z, p.frozen ? 1 : 0);
        out << line;
    }
    out.close();
    RefreshSceneList(st);
    char msg[128];
    std::snprintf(msg, sizeof(msg), "VItch Spooner: saved %s (%zu props)", fname, st.spoonerProps.size());
    showNotification(msg);
}

void LoadSceneSet(VItchState& st, size_t idx) {
    if (idx >= st.spoonerSceneFiles.size()) return;
    const std::string stem = st.spoonerSceneFiles[idx];
    const auto fullPath = ScenesDir() / (stem + ".vscene");

    struct SavedEntry {
        uint64_t key = 0;
        std::string name;
        Vector3 pos{};
        Vector3 rot{};
        bool frozen = true;
    };
    std::vector<SavedEntry> entries;
    std::ifstream in(fullPath);
    if (!in) {
        showNotification("VItch Spooner: failed to read scene file");
        return;
    }
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        size_t p1 = line.find('|');
        if (p1 == std::string::npos) continue;
        size_t p2 = line.find('|', p1 + 1);
        if (p2 == std::string::npos) continue;
        SavedEntry e;
        e.key = std::strtoull(line.substr(0, p1).c_str(), nullptr, 16);
        e.name = line.substr(p1 + 1, p2 - p1 - 1);
        int frz = 1;
        if (e.key != 0 &&
            sscanf_s(line.c_str() + p2 + 1, "%f|%f|%f|%f|%f|%f|%d",
                     &e.pos.x, &e.pos.y, &e.pos.z, &e.rot.x, &e.rot.y, &e.rot.z, &frz) == 7) {
            e.frozen = (frz != 0);
            entries.push_back(std::move(e));
        }
    }
    if (entries.empty()) {
        showNotification("VItch Spooner: scene file is empty");
        return;
    }

    QueueAction("spooner-load-scene", [entries, stem] {
        auto& s = State();
        int loaded = 0;
        for (const auto& e : entries) {
            if (s.spoonerProps.size() >= 64) break;
            Object obj{};
            if (!spawnObject(e.key, e.pos, &obj) || !obj.valid()) continue;
            safety::RunGuarded(ModuleId::Spooner, "spooner-load-item", [&] {
                entityOwnerSet(obj, "vitch");
                ENTITY::SET_ENTITY_COORDS_NO_OFFSET(obj, e.pos, FALSE, FALSE, FALSE, 0.0f);
                ENTITY::SET_ENTITY_ROTATION(obj, e.rot, 2, TRUE);
                ENTITY::FREEZE_ENTITY_POSITION(obj, e.frozen ? TRUE : FALSE);
                SpoonerProp sp;
                sp.handle = obj;
                sp.modelKey = e.key;
                sp.name = e.name;
                sp.pos = e.pos;
                sp.rot = e.rot;
                sp.frozen = e.frozen;
                s.spoonerProps.push_back(std::move(sp));
                s.spawnedEntities.push_back(obj);
                ++loaded;
            });
        }
        if (!s.spoonerProps.empty()) {
            s.spoonerSelectedIdx = static_cast<int>(s.spoonerProps.size()) - 1;
        }
        char msg[128];
        std::snprintf(msg, sizeof(msg), "VItch Spooner: loaded %s (%d props)", stem.c_str(), loaded);
        showNotification(msg);
    }, true);
}

void DrawSpoonerGizmo(const VItchState& st) {
    // Zero-overhead guard: only draw while Spooner tab is open and a prop is selected.
    if (!st.spoonerDrawGizmo || !st.deckOpen || st.cleanRecordingMode) return;
    if (st.activeTab != 5 || st.spoonerSelectedIdx < 0 ||
        st.spoonerSelectedIdx >= static_cast<int>(st.spoonerProps.size())) {
        return;
    }
    const auto& p = st.spoonerProps[static_cast<size_t>(st.spoonerSelectedIdx)];
    if (!p.handle.valid() || !ENTITY::DOES_ENTITY_EXIST(p.handle)) return;

    const Vector3 o = ENTITY::GET_ENTITY_COORDS(p.handle, FALSE);
    float ox = 0.0f, oy = 0.0f;
    if (!worldToScreen(&o, &ox, &oy)) return;

    const Vector3 ax{o.x + 1.4f, o.y, o.z, 0.0f};
    const Vector3 ay{o.x, o.y + 1.4f, o.z, 0.0f};
    const Vector3 az{o.x, o.y, o.z + 1.4f, 0.0f};
    float tx = 0.0f, ty = 0.0f;
    if (worldToScreen(&ax, &tx, &ty)) drawLine(ox, oy, tx, ty, 0.0022f, 0xFF3B5CFF);  // X = Red
    if (worldToScreen(&ay, &tx, &ty)) drawLine(ox, oy, tx, ty, 0.0022f, 0x3AD69BFF);  // Y = Green
    if (worldToScreen(&az, &tx, &ty)) drawLine(ox, oy, tx, ty, 0.0022f, 0x3AE0FFFF);  // Z = Cyan/Blue
}

void CleanupSpooner(VItchState& st, bool fromUnload) {
    if (st.spoonerCamActive) ToggleSpoonerCam(st, false);
    if (st.spoonerProps.empty()) return;
    ClearAllProps(st, !fromUnload);
}

}  // namespace vitch::spooner
