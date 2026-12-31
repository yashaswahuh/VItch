#pragma once

#include "vitch_types.hpp"

namespace vitch::sandbox {

// Bounded, zero-idle-cost tick for World Sandbox toys, living-world density,
// atmosphere overrides, and PC-clock sync.
void TickSandbox(VItchState& st, bool stickyTick);

// Unfreezes tracked vehicles and restores all atmosphere/vision/traffic flags.
void CleanupSandbox(VItchState& st);

// One-shot radial shockwave blast around player
void TriggerShockwavePulse(VItchState& st);

// Atmosphere setters
void SetRainIntensity(VItchState& st, bool enable, float intensity);
void SetWindSpeed(VItchState& st, bool enable, float speed);
void SetWetnessLevel(VItchState& st, bool enable, float level);
void SetWaveHeightScale(VItchState& st, bool enable, float scale);
void SetThermalVision(VItchState& st, bool enable);

// Police Heat & Relationship gameField controls
void ClearPoliceHeat(VItchState& st);
void WipePoliceKnownLook(VItchState& st);
void RefreshRelationshipValue(VItchState& st);
void SetRelationshipValue(VItchState& st, double value);

}  // namespace vitch::sandbox
