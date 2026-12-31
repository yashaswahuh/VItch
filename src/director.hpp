#pragma once

#include <cstddef>
#include <vector>

#include "vitch_types.hpp"

namespace vitch::director {

struct ScenarioEntry {
    const char* name;
    const char* hashName;
};

struct AnimSceneEntry {
    const char* name;
    const char* sceneName;
};

struct PoseBoneInfo {
    const char* name;
    int tag;
};

const std::vector<ScenarioEntry>& CuratedScenarios();
const std::vector<AnimSceneEntry>& CuratedAnimScenes();
const std::vector<PoseBoneInfo>& PoseBones();

// Zero-idle-cost per-frame tick for Dolly, Orbit Cam, and pending AnimScene enter.
void TickDirector(VItchState& st);

// Keyframe Camera Dolly
void RecordDollyKeyframe(VItchState& st);
void ClearDollyKeyframes(VItchState& st);
void ToggleDollyPlayback(VItchState& st, bool play);

// Orbit Cam
void ToggleOrbitCam(VItchState& st, bool enable);

// Scenarios & AnimScenes (.zas)
void PlayScenario(VItchState& st, size_t idx);
void PlayAnimScene(VItchState& st, size_t idx);
void StopAnimationsAndScenes(VItchState& st);

// Multi-Bone Pose Studio (pedBonesSet)
void ApplyPosePreset(VItchState& st, int presetIdx);
void AdjustPoseBone(VItchState& st, int boneIdx, int axis, float deltaDeg);
void ResetPoseStudio(VItchState& st);

// Cleanup on F8 / unload
void CleanupDirector(VItchState& st);

}  // namespace vitch::director
