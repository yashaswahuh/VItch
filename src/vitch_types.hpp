#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

#include <windows.h>
#include "natives.h"

namespace vitch {

// ---- Hashing helpers matching GTA VI / ViceHook conventions ----------------

// 32-bit lowercase Jenkins one-at-a-time hash (weapons, weathers, labels).
inline constexpr uint32_t Joaat(const char* str) noexcept {
    uint32_t hash = 0;
    if (!str) return 0;
    for (; *str; ++str) {
        const char c = (*str >= 'A' && *str <= 'Z') ? static_cast<char>(*str + 32) : *str;
        hash += static_cast<uint8_t>(c);
        hash += hash << 10;
        hash ^= hash >> 6;
    }
    hash += hash << 3;
    hash ^= hash >> 11;
    hash += hash << 15;
    return hash;
}

// Low 64 bits of MurmurHash3 x64_128 (seed 0) of lowercase model name.
// Matches GTA VI 64-bit model keys documented by ViceHook.
inline uint64_t ModelKey64(const char* name) noexcept {
    if (!name) return 0;
    uint8_t buf[128];
    size_t len = 0;
    for (; name[len] && len < sizeof(buf); ++len) {
        char c = name[len];
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
        buf[len] = static_cast<uint8_t>(c);
    }

    auto rotl64 = [](uint64_t x, int8_t r) noexcept -> uint64_t {
        return (x << r) | (x >> (64 - r));
    };
    auto fmix64 = [](uint64_t k) noexcept -> uint64_t {
        k ^= k >> 33;
        k *= 0xff51afd7ed558ccdULL;
        k ^= k >> 33;
        k *= 0xc4ceb9fe1a85ec53ULL;
        k ^= k >> 33;
        return k;
    };

    constexpr uint64_t c1 = 0x87c37b91114253d5ULL;
    constexpr uint64_t c2 = 0x4cf5ad432745937fULL;

    uint64_t h1 = 0;
    uint64_t h2 = 0;
    const size_t nblocks = len / 16;

    for (size_t i = 0; i < nblocks; ++i) {
        uint64_t k1 = 0, k2 = 0;
        std::memcpy(&k1, buf + i * 16, 8);
        std::memcpy(&k2, buf + i * 16 + 8, 8);

        k1 *= c1; k1 = rotl64(k1, 31); k1 *= c2; h1 ^= k1;
        h1 = rotl64(h1, 27); h1 += h2; h1 = h1 * 5 + 0x52dce729ULL;

        k2 *= c2; k2 = rotl64(k2, 33); k2 *= c1; h2 ^= k2;
        h2 = rotl64(h2, 31); h2 += h1; h2 = h2 * 5 + 0x38495ab5ULL;
    }

    const uint8_t* tail = buf + nblocks * 16;
    uint64_t k1 = 0, k2 = 0;
    switch (len & 15) {
        case 15: k2 ^= static_cast<uint64_t>(tail[14]) << 48; [[fallthrough]];
        case 14: k2 ^= static_cast<uint64_t>(tail[13]) << 40; [[fallthrough]];
        case 13: k2 ^= static_cast<uint64_t>(tail[12]) << 32; [[fallthrough]];
        case 12: k2 ^= static_cast<uint64_t>(tail[11]) << 24; [[fallthrough]];
        case 11: k2 ^= static_cast<uint64_t>(tail[10]) << 16; [[fallthrough]];
        case 10: k2 ^= static_cast<uint64_t>(tail[9]) << 8;   [[fallthrough]];
        case 9:  k2 ^= static_cast<uint64_t>(tail[8]);
                 k2 *= c2; k2 = rotl64(k2, 33); k2 *= c1; h2 ^= k2; [[fallthrough]];
        case 8:  k1 ^= static_cast<uint64_t>(tail[7]) << 56; [[fallthrough]];
        case 7:  k1 ^= static_cast<uint64_t>(tail[6]) << 48; [[fallthrough]];
        case 6:  k1 ^= static_cast<uint64_t>(tail[5]) << 40; [[fallthrough]];
        case 5:  k1 ^= static_cast<uint64_t>(tail[4]) << 32; [[fallthrough]];
        case 4:  k1 ^= static_cast<uint64_t>(tail[3]) << 24; [[fallthrough]];
        case 3:  k1 ^= static_cast<uint64_t>(tail[2]) << 16; [[fallthrough]];
        case 2:  k1 ^= static_cast<uint64_t>(tail[1]) << 8;  [[fallthrough]];
        case 1:  k1 ^= static_cast<uint64_t>(tail[0]);
                 k1 *= c1; k1 = rotl64(k1, 31); k1 *= c2; h1 ^= k1;
                 break;
        default: break;
    }

    h1 ^= static_cast<uint64_t>(len);
    h2 ^= static_cast<uint64_t>(len);
    h1 += h2;
    h2 += h1;
    h1 = fmix64(h1);
    h2 = fmix64(h2);
    h1 += h2;
    return h1;
}

// ---- Core Enums & Structs --------------------------------------------------

enum class ModuleId : int {
    Player = 0,
    Vehicle,
    Arsenal,
    World,
    Warp,
    Camera,
    Squad,
    Safety,
    Sandbox,
    Spooner,
    Director,
    Media,
    Count
};

enum class SaveGuardMode : int {
    UnsafeOnly = 0,  // Hold saves only while FreeCam / NoClip / Frozen states active (default)
    Strict     = 1,  // Hold saves whenever ANY toggle/cheat is active
    Off        = 2,  // Never hold saves (user takes responsibility)
};

enum class ThemeId : int {
    Vice     = 0,    // Midnight Vice obsidian + ivory bar + GTA VI coral-magenta & cyan
    Carbon   = 1,    // Matte obsidian + alabaster bar + vermilion
    Titanium = 2,    // Pure graphite + white bar + cool steel
    Leonida  = 3,    // Espresso black + warm cream bar + brushed gold
    Apex     = 4,    // Motorsport slate + crisp white bar + racing emerald
    Count
};

enum class MenuAnchor : int {
    TopLeft     = 0,
    TopRight    = 1,
    BottomLeft  = 2,
    BottomRight = 3,
    Count
};

enum class MenuLevel : int {
    Home       = 0,  // Top-level 8 categories
    Category   = 1,  // Options inside activeTab
    VehClasses = 2,  // Categorized vehicle classes submenu
    VehList    = 3,  // Vehicles inside selected class
    WepClasses = 4,  // Categorized weapon classes submenu
    WepList    = 5,  // Weapons inside selected class
    Landmarks  = 6,  // Verified GTA VI landmarks list
    VehParts   = 7,  // Compatible Vehicle Mod Shop parts for current vehicle
};

enum class SubPage : int {
    None = 0,
    VehGarage,
    PedClasses,
    PedList,
    Wardrobe,
    BodySculptor,
    LoadoutVault,
    WeaponStatLab,
    NpcController,
    SpoonerProps,
    SpoonerEditor,
    SpoonerScenes,
    DirectorDolly,
    DirectorScenarios,
    PoseStudio,
    MediaRadio,
    HostedModPage,
    PluginProfiler,
    SaveBackupBrowser,
    KeybindConflicts,
    CustomHotkeys,
    ConfigProfiles,
    CompanionPhone,
    Favorites,
    ClearArea,
    Diagnostics,
    WardrobeBrowser,
    VehPaintCabin,
    VehHandling,
    WorldSandbox,
    WorldAtmosphere,
    DirectorHudBroadcaster,
};

enum class GunMode : int {
    Normal = 0,
    Explosive,
    Teleport,
    Delete,
    PushLaunch,
    Freeze,
    Ignite,
    GravityHold,
    VehicleGun,
    RagdollGun,
    Count
};

enum class PadToggleCombo : int {
    RbA         = 0, // RB + A (default: never opens weapon wheel)
    R3DpadRight = 1, // Right Stick Click + D-Pad Right
    RbDpadRight = 2, // RB + D-Pad Right
    L3R3        = 3, // Left Stick Click + Right Stick Click
    Count
};

// Modulate the alpha channel of an 0xRRGGBBAA color by scale (0..1).
inline constexpr uint32_t ScaleAlpha(uint32_t rgba, float scale) noexcept {
    const float a = static_cast<float>(rgba & 0xFFu) * scale;
    const uint32_t clamped = a < 0.0f ? 0u : (a > 255.0f ? 255u : static_cast<uint32_t>(a + 0.5f));
    return (rgba & 0xFFFFFF00u) | clamped;
}

struct ThemeColors {
    const char* name;
    uint32_t bgTop;
    uint32_t bgBottom;
    uint32_t railBg;
    uint32_t cardBg;
    uint32_t selBg;        // High-contrast crisp active row highlight bar
    uint32_t selText;      // Crisp text color on active row
    uint32_t accent;
    uint32_t accentSoft;
    uint32_t accentAlt;
    uint32_t textPrimary;
    uint32_t textMuted;
    uint32_t border;
    uint32_t ok;
    uint32_t warn;
    uint32_t danger;
};

struct ModuleFaultState {
    int faults = 0;
    bool disabled = false;
    unsigned long lastCode = 0;
};

struct Capabilities {
    bool probed = false;
    bool hasSpawnVehicle = false;
    bool hasHandling = false;
    bool hasPaint = false;
    bool hasPlate = false;
    bool hasWeaponStats = false;
    bool hasRaycast = false;
    bool hasWorldToScreen = false;
    bool hasSaveGuard = false;
    bool hasSaveBackups = false;
    bool hasMoney = false;
    int nativeCount = 0;
    std::string layerName;
    std::string gameBuild;
    std::string hookBuild;
    std::string patternsSummary;
};

struct CatalogEntry {
    std::string id;       // internal id or display key
    std::string name;     // human readable label
    std::string category; // e.g. "Sports", "Pistol", "Add-on"
    uint64_t key64 = 0;   // 64-bit model key (vehicles/peds)
    uint32_t hash32 = 0;  // 32-bit joaat hash (weapons/weathers)
    bool isAddon = false;
};

struct WarpBookmark {
    std::string name;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float heading = 0.0f;
    bool builtIn = false;
};

struct HandlingPreset {
    const char* name;
    const char* desc;
    float grip;
    float brakeForce;
    float speedCap;
    float steeringLock;
    float massScale;
};

struct SavedVehicleBuild {
    std::string name;
    uint64_t modelKey = 0;
    std::string plate;
    std::vector<uint32_t> parts;
    bool hasCustomHandling = false;
    float grip = 1.0f;
    float brakeForce = 0.45f;
    float speedCap = 150.0f;
    float steerLock = 0.735f;
    float tractionBias = 0.50f;
    float brakeBias = 0.58f;
    float handbrake = 0.50f;
    float upshift = 0.90f;
    float massScale = 1.0f;
    float turnCap = 6.28f;
};

struct SavedOutfitRecord {
    std::string name;
    std::vector<std::array<uint8_t, 12>> keys;
};

struct SavedLoadout {
    std::string name;
    std::vector<uint32_t> weapons;
};

struct SpoonerProp {
    Object handle{};
    uint64_t modelKey = 0;
    std::string name;
    Vector3 pos{};
    Vector3 rot{};
    bool frozen = true;
    bool attached = false;
    Entity attachedTo{};
    Vector3 attachOffset{0.0f, 1.5f, 0.5f, 0.0f};
    Vector3 attachRot{};
};

struct DollyKeyframe {
    Vector3 pos{};
    Vector3 rot{};
    float fov = 65.0f;
};

struct CustomRadioStation {
    std::string id;
    std::string name;
    std::string sourceType = "folder";  // "folder" | "stream"
    std::string source;                 // subfolder/abs path or http(s):// stream URL
    std::string resolvedPath;           // resolved PC folder path (for folder stations)
    std::string iconPath;               // resolved custom icon path on disk (empty = default/logo)
    bool builtin = false;               // true only for VItch FM
    int trackCount = 0;                 // audio file count for folder stations
    int iconRev = 0;                    // bumped when icon changes to bust Android cache
    uint32_t hash = 0;
};

struct HostedModItem {
    int itemIdx = 0;
    int kind = 0;
    std::string label;
    std::vector<std::string> options;
    int value = 0;
    int minVal = 0;
    int maxVal = 100;
    int stepVal = 1;
    int linkPage = 0;
};

struct HostedModPageData {
    int pageId = 0;
    std::string title;
    std::vector<HostedModItem> items;
};

struct PluginProfileRow {
    std::string name;
    float avgMs = 0.0f;
    float peakMs = 0.0f;
    uint32_t errorCode = 0;
    bool setAside = false;
    std::string asideWhy;
};

struct SaveBackupEntry {
    std::string id;
    std::string summary;
};

struct CustomHotkeySlot {
    int vk = 0;
    int actionIdx = 0;
    int claimId = 0;
};

struct WornPieceView {
    uint32_t item = 0;
    uint32_t category = 0;
    std::array<uint8_t, 12> key{};
    bool hasKey = false;
    std::string label;
};

struct BodyControlView {
    uint32_t id = 0;
    float value = 0.0f;
    float origValue = 0.0f;
    std::string label;
};

struct FavoriteEntry {
    std::string kind;   // "cmd", "veh", "wep", "ped", "landmark"
    std::string id;     // stable key or command slug
    std::string label;  // display label
};

struct ModelHandlingRecord {
    uint64_t modelKey = 0;
    float grip = 1.0f;
    float brake = 0.45f;
    float speedCap = 150.0f;
    float steerLock = 0.735f;
    float massScale = 1.0f;
};

struct Telemetry {
    bool validPlayer = false;
    bool inVehicle = false;
    Vector3 pos{};
    float headingDeg = 0.0f;
    int health = 0;
    int maxHealth = 200;
    int armor = 0;
    int wantedLevel = 0;
    float speedKmh = 0.0f;
    int clockHour = 0;
    int clockMinute = 0;
    int ownedEntities = 0;
    int worldVehicles = 0;
    int worldVehiclesMax = 0;
    int worldPeds = 0;
    int worldPedsMax = 0;
    int scriptOwnedVeh = 0;
    int scriptLimitVeh = 0;
    int scriptOwnedPed = 0;
    int scriptLimitPed = 0;
    bool wheelspin = false;
    int engineRpm = 0;
    int redlineRpm = 7000;
    int currentGear = 1;
    int firstForwardGear = 1;
    // Raycast inspector target
    bool hasHit = false;
    Entity hitEntity{};
    Vector3 hitPos{};
    float hitDist = 0.0f;
    uint32_t hitModel = 0;
    int hitHealth = 0;
    float hitSpeedKmh = 0.0f;
    std::string hitOwner;
};

struct PartCatalogEntry {
    uint32_t id = 0;
    std::string name;
    std::string slot;
};

struct ExternalCommand {
    std::string id;
    std::string label;
    std::string category;
    std::string eventName;
    std::string payload;
};

// Pending async / script-fiber work item (never executed inside key handlers!)
struct DeferredAction {
    std::string name;
    std::function<void()> fn;
    bool allowWait = false;  // true for spawnVehicle/spawnPed that call scriptWait (must not run inside __try)
};

// Full runtime state of VItch
struct VItchState {
    HMODULE module = nullptr;
    bool initialized = false;
    bool shuttingDown = false;

    // UI state
    bool deckOpen = false;
    bool paletteOpen = false;
    MenuLevel menuLevel = MenuLevel::Home;
    bool showMicroHud = false;
    bool showCrosshairInspector = false;
    int inputOwnerId = 0;
    int activeTab = 0;
    int selectedIndex = 0;
    int scrollOffset = 0;
    int categorySelected[10] = {};   // remembered row per category (10 Home tabs)
    int categoryScroll[10] = {};     // remembered scroll per category
    SubPage subPage = SubPage::None;
    int subPageSelected = 0;
    int subPageScroll = 0;
    int pedClassIdx = 0;
    int pedSpawnMode = 0;            // 0=Become Model, 1=Spawn Neutral, 2=Bodyguard, 3=Hostile
    int vehClassIndex = 0;           // remembered vehicle class row
    int vehClassScroll = 0;
    int vehItemIndex = 0;            // remembered vehicle row inside class
    int vehItemScroll = 0;
    int wepClassIndex = 0;           // remembered weapon class row
    int wepClassScroll = 0;
    int wepItemIndex = 0;            // remembered weapon row inside class
    int wepItemScroll = 0;
    int landmarkIndex = 0;           // remembered landmark row
    int landmarkScroll = 0;
    int vehPartIndex = 0;            // remembered mod shop part row
    int vehPartScroll = 0;
    int recordKeyVk = VK_F9;         // quick toggle clean recording mode
    ThemeId theme = ThemeId::Vice;
    MenuAnchor menuAnchor = MenuAnchor::TopLeft;
    float uiOpacity = 0.94f;
    float menuOffsetX = 0.0f;
    float menuOffsetY = 0.0f;
    float menuWidth = 0.212f;
    bool cleanRecordingMode = false; // F9: hides all VItch UI/HUD for OBS clips
    bool showSpeedometer = false;    // Minimal bottom-right digital speedometer
    bool speedoUseMph = false;       // false = KM/H, true = MPH
    bool showPreviews = true;        // ViceHook 3D vehicle/weapon thumbnails while browsing
    bool rememberOptions = true;     // Restore safe toggles after 3s on startup
    bool rememberPendingRestore = false;
    bool rememberCancelled = false;
    ULONGLONG sessionStartMs = 0;
    bool showNewBadges = true;       // Show subtle NEW tag on v0.4.0 rows
    bool seenV040Badges = false;
    bool menuSounds = false;         // Optional subtle menu click feedback
    float menuSoundVolume = 0.45f;
    bool freezeTimeInMenu = false;   // Slow/freeze timescale while menu is open
    float menuTimeScale = 0.15f;
    bool phoneGuardEnabled = true;   // Auto-restore story lead before phone opens while model-swapped
    int64_t modAddedWallet = 0;      // Tracks exact wallet cash added by VItch (persisted in VItch.ini)
    int64_t modAddedChecking = 0;    // Tracks exact checking cash added by VItch
    int64_t modAddedStash = 0;       // Tracks exact stash cash added by VItch
    std::vector<FavoriteEntry> favorites;
    std::vector<ModelHandlingRecord> modelHandlings;
    bool usePerModelHandling = true;

    // Self-tick diagnostic (microseconds, zero overhead)
    float selfTickAvgUs = 0.0f;
    float selfTickPeakUs = 0.0f;

    int openKeyVk = VK_F6;
    int paletteKeyVk = VK_F5;
    int panicKeyVk = VK_F8;
    PadToggleCombo padCombo = PadToggleCombo::RbA;
    int claimDeckId = 0;
    int claimPaletteId = 0;
    int claimPanicId = 0;

    // Palette search input
    std::string paletteQuery;
    int paletteSelection = 0;

    // ---- Player toggles ----
    bool godMode = false;
    bool fastHealthRegen = false;
    bool infiniteStamina = false;
    bool neverWanted = false;
    bool policeIgnore = false;
    bool everyoneIgnore = false;
    bool alwaysCleanPlayer = false;
    bool noRagdoll = false;
    bool invisible = false;
    bool noClip = false;
    bool superJump = false;
    float superJumpPower = 2.5f;
    bool superJumpExplosiveLanding = false;
    float superJumpForwardMult = 0.25f;
    bool infiniteConsumables = false;
    bool alwaysShoeless = false;
    uint32_t preStripOutfitId = 0;
    Ped preStripPed{};
    std::vector<std::array<uint8_t, 12>> preStripOutfitKeys;
    std::vector<VhBodyControl> preStripBodySnapshot;
    bool bigHeadMode = false;
    int clearWantedFrames = 0;
    int wantedRaiseTrack = 0;
    int cameraViewLock = -1;  // -1=auto, 0=third-person, 2=first-person
    float noClipSpeed = 24.0f;
    float moveSpeedMult = 1.0f;
    uint32_t savedOutfits[3] = {0, 0, 0};
    int bodyPresetIdx = 0;
    bool walkOnWater = false;
    bool modelSwapped = false;
    Ped originalLeadPed{};
    uint64_t originalLeadModelKey = 0;
    uint32_t originalLeadOutfitId = 0;
    Ped activeSwappedPed{};
    int stripConfirmAlertId = 0;
    Ped lastTrackedPlayerPed{};
    bool wasGameLoading = false;
    uint64_t activeModelKey = 0;
    std::string activeModelName;
    bool activeModelIsAnimal = false;
    bool activeModelIsBird = false;
    std::vector<SavedOutfitRecord> savedOutfitRecords;
    std::vector<WornPieceView> wornPieces;
    std::vector<WornPieceView> removedWornPieces;
    std::vector<BodyControlView> bodyControls;
    std::unordered_map<uint32_t, float> bodyControlBaselines;
    Ped bodyBaselinePed{};

    // ---- Vehicle toggles & live tuning ----
    bool vehGodMode = false;
    bool vehSeatbelt = false;
    bool vehAutoRepair = false;
    bool vehAlwaysClean = false;
    bool vehInfiniteFuel = false;
    bool vehArmourInstalled = false;
    bool vehSirenKitInstalled = false;
    float vehBrakePowerMult = 1.0f;
    float vehAutoDriveSpeedKmh = 95.0f;
    Vector3 vehAutoDriveTarget{};
    bool vehAutoDriveHasTarget = false;
    Vehicle lastBoostedVehicle{};
    float lastVehSpeedMps = 0.0f;
    bool vehAutoFlip = false;
    bool vehHornBoost = false;
    bool vehJump = false;
    float vehJumpImpulse = 9.0f;
    bool vehLowGravity = false;
    bool vehDoorsLocked = false;
    bool vehNoBurstTyres = false;
    bool vehSirenTraffic = false;
    bool vehSpawnInside = true;
    bool vehDespawnPrev = false;
    bool vehCleanOnSpawn = true;
    bool vehUpgradeOnSpawn = false;
    bool skipCutscenes = false;
    bool vehAutoDriveActive = false;
    bool vehAutoCruise = false;
    int vehAutoDriveStyleIdx = 1;    // 0=Calm, 1=Fast, 2=Reckless
    bool vehFlyMode = false;
    float vehFlySpeed = 40.0f;
    bool vehNitrousEnabled = false;
    float vehNitrousCharge = 100.0f;
    int vehSirenMode = 0;            // 0=Off, 1=Lights Only, 2=Lights + Sound
    int vehLightsMode = 0;           // 0=Normal, 1=Force On, 2=Force Off
    float vehEnginePower = 1.0f;     // 1.0 = stock, up to 25.0x
    float vehMassScale = 1.0f;
    float vehTurnCap = 6.28f;
    float vehLowSpeedTractionLoss = 0.70f;
    float vehWheelMass = 19.0f;
    std::vector<SavedVehicleBuild> garage;
    int vehHandlingPresetIdx = 0;
    int vehPaintIdx = 0;
    int vehPaintSlot = 1;            // 1..5 (Paint 1 = Body)
    int platePresetIdx = 0;
    std::string customPlate = "VITCH 6";
    uint64_t favoriteVehicleKey = 0;
    std::string favoriteVehicleName;
    float vehGrip = 1.0f;
    float vehBrake = 0.65f;
    float vehTopSpeedCap = 150.0f;
    float vehSteerLock = 0.735f;
    float vehTractionBias = 0.50f;
    float vehBrakeBias = 0.58f;
    float vehHandbrake = 0.50f;
    float vehUpshift = 0.90f;
    bool vehHandlingDirty = false;
    Vehicle lastTunedVehicle{};
    Vehicle lastSpawnedVehicle{};
    uint32_t radioStationHash = 0;
    int selectedVehicleIdx = 0;
    // Live Mod Shop cache for current vehicle
    Vehicle modShopVehicle{};
    std::vector<PartCatalogEntry> modShopParts;
    std::vector<uint32_t> modShopOriginalParts;

    // ---- Arsenal toggles & labs ----
    bool infiniteAmmo = false;
    bool infiniteClip = false;
    bool zeroRecoil = false;
    GunMode gunMode = GunMode::Normal;
    bool oneShotKill = false;
    bool aimAssistEnabled = false;
    float aimAssistFov = 0.14f;
    bool aimAssistHeadshot = true;
    int aimAssistFilter = 0;         // 0=Hostiles, 1=Hostiles+Police, 2=All Peds
    bool aimAssistDrawFov = true;
    Entity gravityHeldEntity{};
    float gravityHoldDist = 10.0f;
    std::vector<Entity> frozenGunEntities;
    std::vector<SavedLoadout> savedLoadouts;
    uint32_t statLabWeapon = 0;
    std::string statLabName;
    float statSpread = 0.0f;
    float statRecoilMax = 0.0f;
    float statRecoilTime = 0.0f;
    float statRecoilRecov = 0.0f;
    int statLabMag = 30;
    int statLabTotal = 9999;
    bool statLabLoaded = false;
    int selectedWeaponIdx = 0;

    // ---- World, Living World & Bounded Sandbox ----
    bool freezeClock = false;
    bool followPcClock = false;
    int frozenHour = 12;
    int frozenMinute = 0;
    float timeScale = 1.0f;
    int selectedWeatherIdx = 0;
    bool weatherLocked = false;
    bool nightVision = false;
    bool thermalVision = false;
    int timecycleIdx = 0;
    bool exposureActive = false;
    float exposureValue = 0.0f;
    bool sunlightActive = false;
    float sunlightMult = 1.0f;
    bool snowOverrideActive = false;
    float snowLevel = 0.0f;
    bool rainOverrideActive = false;
    float rainIntensity = 0.0f;
    bool windOverrideActive = false;
    float windSpeed = 0.0f;
    bool wetnessOverrideActive = false;
    float wetnessLevel = 0.0f;
    bool waveOverrideActive = false;
    float waveHeightScale = 1.0f;
    float trafficDensity = 1.0f;
    float pedDensity = 1.0f;
    bool noRandomCops = false;
    bool noRandomTrains = false;
    bool noRandomBoats = false;
    bool sandboxBlackHole = false;
    bool sandboxVortex = false;
    bool sandboxRepulsor = false;
    bool sandboxSuperPunch = false;
    bool sandboxFreezeTraffic = false;
    bool sandboxStreetRiot = false;
    bool sandboxPedsFlee = false;
    bool sandboxGroundSlam = false;
    bool sandboxGravityInvert = false;
    bool sandboxCarRain = false;
    bool sandboxFireTrail = false;
    bool sandboxEarthquake = false;
    bool randomWeatherEnabled = false;
    int randomWeatherMinutes = 5;
    ULONGLONG lastRandomWeatherMs = 0;
    float clearAreaRadius = 60.0f;
    std::vector<Entity> sandboxFrozenVehicles;
    double relationshipValue = 50.0;
    bool relationshipLoaded = false;
    bool ghostObserver = false;

    // ---- Warp, Map Pins & History ----
    std::vector<WarpBookmark> bookmarks;
    std::vector<WarpBookmark> warpHistory;
    std::vector<int> mapMarkers;
    int selectedBookmarkIdx = 0;

    // ---- Freecam, Director Dolly, Orbit Cam, AnimScenes & Pose Studio ----
    bool freecamActive = false;
    int freecamHandle = 0;
    Vector3 freecamPos{};
    Vector3 freecamRot{}; // pitch, roll, yaw in degrees
    float freecamSpeed = 18.0f;
    float freecamFov = 65.0f;
    std::vector<DollyKeyframe> dollyKeyframes;
    bool dollyPlaying = false;
    bool dollyLoop = false;
    float dollyDurationSec = 10.0f;
    float dollyElapsed = 0.0f;
    int dollyCamHandle = 0;
    bool orbitCamActive = false;
    float orbitRadius = 6.0f;
    float orbitHeight = 2.0f;
    float orbitSpeedDeg = 28.0f;
    float orbitAngleDeg = 0.0f;
    int orbitCamHandle = 0;
    int activeAnimSceneId = 0;
    bool animScenePendingEnter = false;
    bool poseTargetNpc = false;
    Entity poseTargetEntity{};
    bool poseActive = false;
    int poseSelectedBone = 0;
    std::array<float, 36> poseBoneRots{};

    // ---- Spooner / Prop & Scene Builder ----
    std::vector<SpoonerProp> spoonerProps;
    int spoonerSelectedIdx = -1;
    int spoonerMoveStepIdx = 1;  // 0=0.05m, 1=0.25m, 2=1.0m, 3=5.0m
    int spoonerTurnStepIdx = 2;  // 0=1deg, 1=5deg, 2=15deg, 3=45deg
    bool spoonerDrawGizmo = true;
    bool spoonerCamActive = false;
    int spoonerCamHandle = 0;
    Vector3 spoonerCamPos{};
    Vector3 spoonerCamRot{};
    float spoonerCamSpeed = 16.0f;
    Entity spoonerGrabbedEntity{};
    float spoonerGrabDist = 8.0f;
    bool spoonerShowHelp = true;
    int spoonerPropCategoryIdx = 0;
    std::vector<std::string> spoonerSceneFiles;

    bool espVehicles = false;
    bool espPeds = false;
    float espRange = 120.0f;
    int pendingScreenshotId = 0;
    std::string lastScreenshotPath;

    // ---- Squad / Bodyguards, Escort Convoy & NPC Controller ----
    std::vector<Entity> squadPeds;
    std::vector<Entity> escortVehicles;
    bool squadCloneOutfit = true;
    bool squadGodMode = true;
    int selectedSquadModelIdx = 0;
    int selectedSquadWeaponIdx = 0;
    Entity npcTarget{};
    bool npcTargetFromAim = false;
    bool npcTargetIsPed = false;
    bool npcTargetIsVeh = false;
    bool npcTargetFrozen = false;
    std::string npcTargetOwner;
    std::string npcTargetLabel;

    // ---- Media: Multi-Station Radio, 3D Boombox & Interactive Phone App ----
    std::vector<CustomRadioStation> radioStations;
    int activeRadioStationIdx = -1;
    float radioStreamVolume = 0.75f;
    bool radioStreamPlaying = false;
    bool radioStreamForcePlay = false;
    std::string radioStreamActiveId;
    std::vector<std::wstring> boomboxTracks;
    int boomboxTrackIdx = 0;
    int boomboxHandle = 0;
    bool boomboxAttachToVehicle = true;
    Vector3 boomboxWorldPos{};
    float boomboxVolume = 0.80f;
    float boomboxRange = 45.0f;
    std::string boomboxTrackName;

    bool phoneAppEnabled = true;
    bool phoneAppRegistered = false;
    bool phoneAppOpen = false;
    int phoneAppSelected = 0;
    int phoneNameLayer = 0;
    int phoneScreenLayer = 0;
    int phoneShownLayer = 0;
    std::string phoneCommsCall = "No active call";
    int phoneUnreadThreads = 0;
    int phoneTotalThreads = 0;
    int phoneReminderCount = 0;

    // ---- Android Companion Phone Bridge (Opt-In LAN HTTP/SSE + UDP Discovery) ----
    bool companionEnabled = false;
    int companionPort = 47620;
    bool companionConnected = false;
    bool companionPairingActive = false;
    std::string companionPairingCode;
    int companionPairingRemainingSec = 0;
    std::string companionDeviceName;
    std::string companionLocalIp;
    int companionScreenshotId = 0;
    std::string companionScreenshotFile;

    // ---- Native ViceHook Mod Host, System Manager, Hotkeys & Profiles ----
    uint32_t lastMenuRegVersion = 0xFFFFFFFFu;
    std::vector<HostedModPageData> hostedModPages;
    int activeHostedPageId = 0;
    std::vector<PluginProfileRow> pluginRows;
    std::vector<SaveBackupEntry> saveBackupEntries;
    std::string pendingRestoreId;
    std::vector<std::string> keybindConflictLines;
    std::vector<std::string> updateStatusLines;
    std::array<CustomHotkeySlot, 16> customHotkeys{};
    int activeProfileIdx = 0;
    int pauseRowId = 0;

    // ---- Safety & Save Guard ----
    SaveGuardMode saveGuardMode = SaveGuardMode::UnsafeOnly;
    bool saveGuardEngaged = false;
    std::string saveGuardReason;
    bool autoBackupBeforeMods = true;
    bool sessionAutoBackedUp = false;
    int lastSaveState = VH_SAVES_IDLE;
    std::string saveBackupSummary = "Idle";
    int lastConfigVersion = -1;
    uint32_t lastGameState = 0;

    // ---- Updates, Logging & What's New ----
    bool autoCheckUpdates = true;
    bool logVerbose = false;
    bool updateChecking = false;
    bool updateAvailable = false;
    bool updateInstalling = false;
    bool updateInstalledRestartPending = false;
    std::string updateLatestVersion;
    std::string updateDownloadUrl;
    std::string updateStatusText = "Not checked";
    std::string lastSeenVersion;
    bool whatsNewPending = false;
    bool showWhatsNewCard = false;

    // ---- Runtime metadata & fault isolation ----
    Capabilities caps;
    Telemetry telemetry;
    ModuleFaultState moduleFaults[static_cast<int>(ModuleId::Count)];
    std::vector<Entity> spawnedEntities;
    std::vector<ExternalCommand> externalCommands;
    std::vector<DeferredAction> deferredQueue;
};

inline constexpr const char* ModuleName(ModuleId id) noexcept {
    switch (id) {
        case ModuleId::Player:  return "Player";
        case ModuleId::Vehicle: return "Vehicle";
        case ModuleId::Arsenal: return "Arsenal";
        case ModuleId::World:   return "World";
        case ModuleId::Warp:    return "Warp";
        case ModuleId::Camera:  return "Camera";
        case ModuleId::Squad:   return "Squad";
        case ModuleId::Safety:   return "Safety";
        case ModuleId::Sandbox:  return "Sandbox";
        case ModuleId::Spooner:  return "Spooner";
        case ModuleId::Director: return "Director";
        case ModuleId::Media:    return "Media";
        default:                 return "Unknown";
    }
}

inline const ThemeColors& GetTheme(ThemeId id) noexcept {
    static constexpr ThemeColors kThemes[] = {
        // Vice (Signature VItch + GTA VI: Midnight Vice + Sunset Coral-Magenta + Ocean Cyan)
        {
            "Vice",
            0x0B0814F5, 0x08070EF8, 0x07060CF8, 0x130E20EE,
            0xF6F2FAFF, 0x0B0814FF,
            0xFF3E72FF, 0xFF3E722A, 0x3AE0FFFF, 0xF1EEF7FF, 0x8C859EFF,
            0x282138FF, 0x3AD69BFF, 0xFFAE44FF, 0xFF3E5EFF
        },
        // Carbon (Matte obsidian + alabaster inverted bar + Vice Vermilion)
        {
            "Carbon",
            0x0B0C0EF6, 0x090A0CF8, 0x07080AF8, 0x121418EE,
            0xF2F0EBFF, 0x0B0C0EFF,
            0xE8453CFF, 0xE8453C2A, 0xF2F0EBFF, 0xECEAE4FF, 0x868B96FF,
            0x252830FF, 0x39C982FF, 0xE6A23CFF, 0xE8453CFF
        },
        // Titanium (Pure charcoal + razor white bar + cool brushed steel)
        {
            "Titanium",
            0x0D0F12F6, 0x0A0B0EF8, 0x08090BF8, 0x15181EEE,
            0xFFFFFFFF, 0x0B0D10FF,
            0x9FB2C9FF, 0x9FB2C928, 0xDCE4EEFF, 0xEDF0F5FF, 0x838B97FF,
            0x262A34FF, 0x45D08AFF, 0xE5A840FF, 0xE54D58FF
        },
        // Leonida (Espresso black + warm champagne cream bar + brushed sunset gold)
        {
            "Leonida",
            0x0E0C0AF6, 0x0A0908F8, 0x080706F8, 0x171410EE,
            0xF4EFE6FF, 0x0E0C0AFF,
            0xE8A642FF, 0xE8A6422A, 0xFFD080FF, 0xF2EDE4FF, 0x948B7EFF,
            0x2E2922FF, 0x44C782FF, 0xF0AE45FF, 0xE04E54FF
        },
        // Apex (Motorsport dark slate + crisp white bar + racing emerald)
        {
            "Apex",
            0x0A0E0CF6, 0x080B0AF8, 0x060908F8, 0x111916EE,
            0xEEF5F1FF, 0x0A0E0CFF,
            0x2EC486FF, 0x2EC48628, 0x8CE3BEFF, 0xECF4F0FF, 0x7E9289FF,
            0x1F2E28FF, 0x2EC486FF, 0xE8AE46FF, 0xE64F5AFF
        },
    };
    const int idx = static_cast<int>(id);
    if (idx < 0 || idx >= static_cast<int>(ThemeId::Count)) return kThemes[0];
    return kThemes[idx];
}

// Global singleton state accessor
VItchState& State() noexcept;

// Helper to enqueue a safe script-thread action
void QueueAction(const char* name, std::function<void()> fn, bool allowWait = false);

}  // namespace vitch
