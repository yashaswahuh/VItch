#pragma once

#include "vitch_types.hpp"

namespace vitch::catalog {

struct PaintPreset {
    const char* name;
    uint32_t rgb;
};

struct WeatherPreset {
    const char* name;
    const char* internalName;
    uint32_t hash;
};

struct TimecyclePreset {
    const char* name;
    const char* modifierName;
    uint32_t hash;
    float strength;
};

// Initialize built-in verified fallback lists (available immediately on frame 1,
// even without vicerpf installed).
void InitDefaults();

// Non-blocking poll of ViceHook's dynamic game catalogues (catalogGet).
// Call occasionally from scriptMain (e.g. once per second until loaded).
void PollDynamicCatalogs();

struct VehicleClassGroup {
    std::string name;
    std::vector<size_t> indices;  // indices into Vehicles()
};

struct WeaponClassGroup {
    std::string name;
    bool combatDefault = true;
    std::vector<size_t> indices;  // indices into Weapons()
};

struct LandmarkEntry {
    const char* name;
    float x, y, z;
};

struct PedClassGroup {
    std::string name;
    std::vector<size_t> indices;  // indices into Peds()
};

struct SquadWeaponPreset {
    const char* name;
    uint32_t hash;
};

const std::vector<CatalogEntry>& Vehicles();
const std::vector<VehicleClassGroup>& VehicleClasses();
const std::vector<CatalogEntry>& Weapons();
const std::vector<WeaponClassGroup>& WeaponClasses();
const std::vector<LandmarkEntry>& Landmarks();
const std::vector<CatalogEntry>& SquadPeds();
const std::vector<CatalogEntry>& Peds();
const std::vector<PedClassGroup>& PedClasses();
std::string ClothingName(uint32_t itemHash);
std::string ClothingId(uint32_t itemHash);
bool IsClothingCatalogItem(uint32_t itemHash);
bool ClothingCatalogReady();
const std::vector<SquadWeaponPreset>& SquadWeapons();
const std::vector<PartCatalogEntry>& VehicleParts();
const std::vector<PaintPreset>& Paints();
const std::vector<const char*>& PlatePresets();
const std::vector<WeatherPreset>& Weathers();
const std::vector<TimecyclePreset>& Timecycles();
const std::vector<HandlingPreset>& HandlingPresets();

bool DynamicVehiclesLoaded();
bool DynamicWeaponsLoaded();
bool DynamicPartsLoaded();
uint32_t CatalogVersion() noexcept;

// Self-check that ModelKey64 matches ViceHook's documented Banshee key (0x4892BE1F9E76DE37).
bool VerifyHashMath();

}  // namespace vitch::catalog
