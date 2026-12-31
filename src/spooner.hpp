#pragma once

#include <cstddef>
#include <vector>

#include "vitch_types.hpp"

namespace vitch::spooner {

struct CuratedProp {
    const char* name;
    const char* model;
    const char* category;
};

const std::vector<CuratedProp>& CuratedProps();

float MoveStepMeters(int idx) noexcept;
float TurnStepDegrees(int idx) noexcept;

// Spawns a prop via spawnObject (allowWait=true) at camera raycast or 4m ahead.
void SpawnPropByName(VItchState& st, const char* modelName, const char* displayName);

// Interactive Crosshair Spooner Camera Mode (v0.4.0)
void ToggleSpoonerCam(VItchState& st, bool enable);
void TickSpoonerCam(VItchState& st);

// Precision editing on st.spoonerProps[st.spoonerSelectedIdx]
void NudgeSelectedPos(VItchState& st, float dx, float dy, float dz);
void NudgeSelectedRot(VItchState& st, float dp, float dr, float dyaw);
void LevelSelectedUpright(VItchState& st);
void SnapSelectedToGround(VItchState& st);
void ToggleSelectedFreeze(VItchState& st);
void CloneSelectedProp(VItchState& st);
void DeleteSelectedProp(VItchState& st);
void UndoLastProp(VItchState& st);
void ClearAllProps(VItchState& st, bool deleteThem);

// Vehicle / Ped Attachment
void AttachSelectedToPlayerOrVehicle(VItchState& st);
void DetachSelectedProp(VItchState& st);
void NudgeAttachOffset(VItchState& st, float dx, float dy, float dz);

// Scene Sets (mods\VItch\scenes\*.vscene)
void RefreshSceneList(VItchState& st);
void SaveSceneSet(VItchState& st);
void LoadSceneSet(VItchState& st, size_t idx);

// Lightweight 3D XYZ axis gizmo (drawn ONLY while Spooner tab is open and a prop is selected)
void DrawSpoonerGizmo(const VItchState& st);

// Cleanup on F8 / unload
void CleanupSpooner(VItchState& st, bool fromUnload);

}  // namespace vitch::spooner
