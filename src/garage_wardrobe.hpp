#pragma once

#include <cstddef>
#include <cstdint>

#include "vitch_types.hpp"

namespace vitch::garage_wardrobe {

// ---- Persistent Vehicle Garage (Phase 1) ----
void SaveCurrentVehicleToGarage(VItchState& st);
void SpawnGarageVehicle(VItchState& st, size_t idx);
void DeleteGarageVehicle(VItchState& st, size_t idx);

// ---- Save-Safe Model Changer, Ped Spawner & Animal Abilities (Phase 2) ----
bool IsAnimalName(const std::string& id, const std::string& cat);
bool IsBirdName(const std::string& id);
bool ChangePlayerModel(VItchState& st, uint64_t modelKey, const char* label,
                       bool isAnimal = false, bool isBird = false);
void BecomeNearestNpc(VItchState& st);
void RestoreOriginalLead(VItchState& st, bool fromSanitize = false);
bool SpawnWorldPed(VItchState& st, uint64_t modelKey, const char* label, int behavior);

void AnimalJump(VItchState& st);
void AnimalAttackNearest(VItchState& st);
void AnimalBirdFly(VItchState& st);

// ---- Piece-by-Piece Wardrobe & Persistent Outfits (Phase 2) ----
bool RefreshWornPieces(VItchState& st);
void RemoveWornPiece(VItchState& st, uint32_t item);
void EquipRemovedPiece(VItchState& st, uint32_t item);
void TakeOffEverything(VItchState& st);
void PutClothesBack(VItchState& st);
void CopyNearestNpcOutfit(VItchState& st);
void SavePersistentOutfit(VItchState& st);
void ApplyPersistentOutfit(VItchState& st, size_t idx);
void DeletePersistentOutfit(VItchState& st, size_t idx);

// ---- Live Body Sculptor (Phase 2) ----
void EnsureBodyBaselines(VItchState& st, Ped ped);
bool RefreshBodyControls(VItchState& st);
void AdjustBodyControl(VItchState& st, size_t idx, float delta);
void ResetAllBodyControls(VItchState& st, bool silent = false);
void ClearTransientAppearanceState(VItchState& st, bool releaseOutfit);

}  // namespace vitch::garage_wardrobe
