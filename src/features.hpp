#pragma once

#include "vitch_types.hpp"

namespace vitch::features {

// Per-frame module ticks (each runs inside SEH ModuleGuard).
void TickAll(VItchState& st);

// Live telemetry refresh (coords, speed, wheelspin, raycast inspector).
void UpdateTelemetry(VItchState& st);

// ---- Player Actions ----
void HealAndRestorePlayer(VItchState& st);
void GiveArmourVest(VItchState& st);
void FillConsumables(VItchState& st);
void CleanPlayerNow(VItchState& st);
void TriggerDashBoost(VItchState& st);
void ClearWanted(VItchState& st);
void RaiseWanted(VItchState& st);
void AddWalletCash(VItchState& st, int amount);
void RemoveWalletCash(VItchState& st, int64_t amount);
void RemoveModAddedMoney(VItchState& st);
void AddStoryCash250k(VItchState& st);
void DepositCheckingCash(VItchState& st, int amount);
void SaveOutfitSlot(VItchState& st, int slot);
void ApplyOutfitSlot(VItchState& st, int slot);
void ApplyBodyPreset(VItchState& st, int presetIdx);
void ToggleNoClip(VItchState& st, bool enable);
void ToggleBigHead(VItchState& st, bool enable);
void OnPlayerPedOrSaveChanged(VItchState& st, bool fromReload);
void SetCameraViewLock(VItchState& st, int mode);
void LaunchPlayerUp(VItchState& st);

// ---- Vehicle Actions ----
bool SpawnVehicleByKey(VItchState& st, uint64_t modelKey, const char* displayName);
bool SpawnVehicleByName(VItchState& st, const char* modelName);
void RepairAndCleanCurrentVehicle(VItchState& st);
void FlipCurrentVehicle(VItchState& st);
void BoostCurrentVehicle(VItchState& st, float addMetersPerSec);
void InstantStopVehicle(VItchState& st);
void ApplyPaintToCurrentVehicle(VItchState& st, uint32_t rgb, const char* paintName);
void ApplyHandlingPreset(VItchState& st, int presetIdx);
void ApplyCustomHandling(VItchState& st);
void ResetCurrentVehicleHandling(VItchState& st);
void StartAutoDriveToWaypoint(VItchState& st);
void StartAutoCruise(VItchState& st);
void StopAutoDrive(VItchState& st);
void SetVehicleSirenMode(VItchState& st, int mode);
void SetVehicleLightsMode(VItchState& st, int mode);
void StartVehicleEngine(VItchState& st);
void OpenAllDoors(VItchState& st);
void ShutAllDoors(VItchState& st);
void ToggleVehicleWindows(VItchState& st, bool rollDown);
bool RefreshModShopForCurrentVehicle(VItchState& st);
void ToggleVehiclePart(VItchState& st, uint32_t partId, const char* partName);
void ApplyRandomVehicleLook(VItchState& st);
void FullUpgradeCurrentVehicle(VItchState& st);
void RestoreOriginalVehicleParts(VItchState& st);
void InstallVehicleArmour(VItchState& st);
void RemoveVehicleArmour(VItchState& st);
void TogglePoliceSirenKit(VItchState& st);
void RefuelCurrentVehicle(VItchState& st);
void UnlockCurrentVehicle(VItchState& st);
void TriggerEjectorSeat(VItchState& st);
void SaveSelectedAsFavoriteVehicle(VItchState& st);
void SummonFavoriteVehicle(VItchState& st);
void ReleaseVItchEntities(VItchState& st, bool deleteThem);
void DeleteCurrentVehicle(VItchState& st);

// ---- Arsenal Actions ----
const char* GunModeName(GunMode mode) noexcept;
bool GiveWeaponByHash(VItchState& st, uint32_t weaponHash, const char* displayName);
void GiveAllCombatWeapons(VItchState& st);
void GiveTacticalLoadout(VItchState& st);
void GivePresetLoadout(VItchState& st, int presetIdx);
void SaveCurrentLoadout(VItchState& st);
void ApplySavedLoadout(VItchState& st, size_t idx);
void DeleteSavedLoadout(VItchState& st, size_t idx);
bool RefreshWeaponStatLab(VItchState& st);
void SetWeaponLabStat(VItchState& st, const char* statName, float value);
void ApplyWeaponLabAmmo(VItchState& st, int mag, int total);
void ResetWeaponStatLab(VItchState& st);
void CleanupGunFrozenEntities(VItchState& st);
void RefillAllAmmo(VItchState& st);
void RemoveAllAmmo(VItchState& st);
void ApplyWeaponRecoilToggle(VItchState& st, bool zeroRecoil);

// ---- World & Screen Studio Actions ----
void SetTimeOfDay(VItchState& st, int hour, int minute);
void AdvanceTimeHours(VItchState& st, int deltaHours);
void ApplyWeather(VItchState& st, int weatherIdx, bool lock);
void ClearWeatherOverride(VItchState& st);
void TriggerLightning(VItchState& st);
void ClearNearbyDeadPeds(VItchState& st);
void ClearAreaChaos(VItchState& st);
void ClearAreaFiltered(VItchState& st, int mode);  // 0=Vehicles, 1=Peds, 2=Cops, 3=All
void ApplyTimecycleLook(VItchState& st, int lookIdx);
void SetExposureOverride(VItchState& st, bool enable, float value);
void SetSunlightMult(VItchState& st, bool enable, float mult);
void SetSnowLevel(VItchState& st, bool enable, float level);
void ToggleGhostObserver(VItchState& st, bool enable);

// ---- Warp & Map Pin Actions ----
bool SafeTeleportTo(VItchState& st, Vector3 target, float headingRad, bool probeGround, const char* label);
void TeleportToWaypoint(VItchState& st);
void TeleportForward(VItchState& st, float meters);
void TeleportUp(VItchState& st, float meters);
void WarpToNearestVehicle(VItchState& st);
void UndoLastWarp(VItchState& st);
void SaveCurrentBookmark(VItchState& st);
void DeleteBookmark(VItchState& st, int idx);
void DropMapPin(VItchState& st);
void ClearMapPins(VItchState& st);

// ---- Camera, Inspector & Capture Actions ----
void ToggleFreecam(VItchState& st, bool enable);
void TeleportPlayerToFreecam(VItchState& st);
void InspectorTeleportToHit(VItchState& st);
void InspectorFixHitVehicle(VItchState& st);
void InspectorDeleteHitIfOwned(VItchState& st);
void InspectorCloneOutfit(VItchState& st);
void InspectorEnterHitVehicle(VItchState& st);
void InspectorLaunchHit(VItchState& st);
void CaptureCleanScreenshot(VItchState& st);

// ---- Squad / Bodyguard, Escort Convoy & Dual NPC Controller Actions ----
void SpawnBodyguard(VItchState& st);
void SpawnEscortConvoy(VItchState& st);
void DismissEscortConvoy(VItchState& st, bool deleteThem);
void WarpSquadToPlayer(VItchState& st);
void HealSquad(VItchState& st);
void DismissSquad(VItchState& st, bool deleteThem);
bool ResolveNpcControllerTarget(VItchState& st);
void NpcCtrlFreezeToggle(VItchState& st);
void NpcCtrlRecruit(VItchState& st);
void NpcCtrlFlee(VItchState& st);
void NpcCtrlAttackNearby(VItchState& st);
void NpcCtrlCloneToPlayer(VItchState& st);
void NpcCtrlCopyPlayerToNpc(VItchState& st);
void NpcCtrlBecomeModel(VItchState& st);
void NpcCtrlIgnite(VItchState& st);
void NpcCtrlLaunch(VItchState& st);
void NpcCtrlEnterVehicle(VItchState& st);
void NpcCtrlRepairVehicle(VItchState& st);
void NpcCtrlDelete(VItchState& st);

// ---- Safety / Utility Actions ----
void ExportSupportBundle(VItchState& st);
void HotReloadPlugins(VItchState& st);

}  // namespace vitch::features
