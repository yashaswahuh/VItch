#include "ui.hpp"
#include "logger.hpp"
#include "updater.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>

#include <shellapi.h>
#include <xinput.h>

#include "bridge.hpp"
#include "catalog.hpp"
#include "companion_server.hpp"
#include "director.hpp"
#include "features.hpp"
#include "garage_wardrobe.hpp"
#include "media_phone.hpp"
#include "mod_host.hpp"
#include "qr_mini.hpp"
#include "safety.hpp"
#include "sandbox.hpp"
#include "spooner.hpp"
#include "texture_loader.hpp"

namespace vitch::ui {

namespace {

enum class RowKind {
    Action,
    Submenu,
    Toggle,
    Slider,
    Choice,
    SectionHeader,
    Info,
};

struct DeckRow {
    RowKind kind = RowKind::Action;
    std::string label;
    std::string desc;
    std::string valueText;
    bool toggleVal = false;
    float sliderNorm = 0.0f;  // 0..1
    bool warnBadge = false;
    std::string previewKind;
    std::string previewKeyHex;
    std::string previewName;
    std::function<void()> onActivate;
    std::function<void(int)> onStep;  // -1 left, +1 right
};

struct PaletteEntry {
    std::string title;
    std::string tag;
    int score = 0;
    std::function<void()> run;
};

struct QueuedKey {
    DWORD vk = 0;
    bool isPress = false;
};

std::mutex g_keyMutex;
std::vector<QueuedKey> g_keyQueue;
std::atomic<bool> g_hasQueuedKeys{false};

// Cached pad edge + hold-to-repeat state
WORD g_prevPadButtons = 0;
int g_padRepeatDirY = 0;
int g_padRepeatDirX = 0;
ULONGLONG g_padRepeatNextY = 0;
ULONGLONG g_padRepeatNextX = 0;
bool g_prevLT = false;
bool g_prevRT = false;

// Cached window aspect ratio (updated at most every 2s so ultrawide monitors never stretch the UI)
float g_aspectRatio = 16.0f / 9.0f;
ULONGLONG g_lastAspectCheckMs = 0;

void RefreshAspectRatio() {
    const ULONGLONG now = GetTickCount64();
    if (now - g_lastAspectCheckMs < 2000) return;
    g_lastAspectCheckMs = now;
    HWND fg = GetForegroundWindow();
    if (!fg) return;
    RECT rc{};
    if (GetClientRect(fg, &rc)) {
        const int w = rc.right - rc.left;
        const int h = rc.bottom - rc.top;
        if (w >= 640 && h >= 360) {
            g_aspectRatio = std::clamp(static_cast<float>(w) / static_cast<float>(h), 1.25f, 3.60f);
        }
    }
}

// Scale a 16:9 horizontal width into current window aspect so physical size stays identical on 21:9 / 32:9.
inline float ScaleX(float w16x9) noexcept {
    return w16x9 * ((16.0f / 9.0f) / g_aspectRatio);
}

// Track what kind of input owner is active (Deck allows WASD pass-through; Palette locks full keyboard).
bool g_ownerBlocksAllKeys = false;
bool g_mouseReleasedForMenu = false;
bool g_hadSavedClipRect = false;
RECT g_savedClipRect{};
int g_showCursorDelta = 0;

bool IsOwnGameWindowForeground(HWND* outHwnd = nullptr) {
    HWND fg = GetForegroundWindow();
    if (!fg) return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    if (pid != GetCurrentProcessId()) return false;
    if (outHwnd) *outHwnd = fg;
    return true;
}

void ReleaseMouseForMenu() {
    if (g_mouseReleasedForMenu) return;
    RECT curClip{};
    g_hadSavedClipRect = false;
    if (GetClipCursor(&curClip)) {
        const int vW = GetSystemMetrics(SM_CXVIRTUALSCREEN);
        const int vH = GetSystemMetrics(SM_CYVIRTUALSCREEN);
        const int clipW = curClip.right - curClip.left;
        const int clipH = curClip.bottom - curClip.top;
        if (clipW > 0 && clipH > 0 && (clipW < vW - 4 || clipH < vH - 4)) {
            g_savedClipRect = curClip;
            g_hadSavedClipRect = true;
        }
    }
    ClipCursor(nullptr);
    for (int i = 0; i < 8; ++i) {
        const int cnt = ShowCursor(TRUE);
        ++g_showCursorDelta;
        if (cnt >= 0) break;
    }
    g_mouseReleasedForMenu = true;
}

void CaptureMouseAfterMenu() {
    if (!g_mouseReleasedForMenu) return;
    while (g_showCursorDelta > 0) {
        ShowCursor(FALSE);
        --g_showCursorDelta;
    }
    HWND fg = nullptr;
    if (IsOwnGameWindowForeground(&fg) && g_hadSavedClipRect) {
        ClipCursor(&g_savedClipRect);
        const int cx = (g_savedClipRect.left + g_savedClipRect.right) / 2;
        const int cy = (g_savedClipRect.top + g_savedClipRect.bottom) / 2;
        SetCursorPos(cx, cy);
    }
    g_hadSavedClipRect = false;
    g_mouseReleasedForMenu = false;
}

void SyncInputOwner(VItchState& st) {
    const bool wantOpen = st.deckOpen || st.paletteOpen;
    const bool wantBlockAll = st.paletteOpen;
    if (wantOpen && (st.inputOwnerId == 0 || g_ownerBlocksAllKeys != wantBlockAll)) {
        if (st.inputOwnerId != 0) {
            inputOwnerPop(st.inputOwnerId);
            st.inputOwnerId = 0;
        }
        // Block mouse clicks/wheel (VH_BLOCK_MOUSE) without VH_BLOCK_MOUSE_POINTER so the OS cursor
        // stays freely released while VItch is open, and keep WASD pass-through when Deck is open.
        const uint32_t mask = wantBlockAll
            ? (VH_BLOCK_KEYBOARD | VH_BLOCK_PAD_NAV | VH_BLOCK_MOUSE)
            : (VH_BLOCK_PAD_NAV | VH_BLOCK_MOUSE);
        st.inputOwnerId = inputOwnerPush(st.module, "VItch", mask);
        g_ownerBlocksAllKeys = wantBlockAll;
    } else if (!wantOpen && st.inputOwnerId != 0) {
        inputOwnerPop(st.inputOwnerId);
        st.inputOwnerId = 0;
        g_ownerBlocksAllKeys = false;
    }

    if (wantOpen) {
        ReleaseMouseForMenu();
    } else {
        CaptureMouseAfterMenu();
    }
}

void BlockDeckNavigationKeys() {
    static constexpr int kMenuKeys[] = {
        VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT,
        VK_RETURN, VK_BACK, VK_ESCAPE, VK_TAB,
        VK_PRIOR, VK_NEXT, VK_HOME, VK_END,
        VK_NUMPAD8, VK_NUMPAD2, VK_NUMPAD4, VK_NUMPAD6, VK_NUMPAD5, VK_NUMPAD0,
        'Q', 'E', VK_OEM_2, VK_OEM_MINUS
    };
    for (int vk : kMenuKeys) {
        blockGameKey(vk);
    }
}

void CancelAccidentalCover() {
    safety::RunGuarded(ModuleId::Player, "cancel-rb-cover", [] {
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid() || !ENTITY::DOES_ENTITY_EXIST(me)) return;
        const Vehicle car = PED::GET_VEHICLE_PED_IS_USING(me, FALSE);
        if (car.valid()) return;
        if (PED::IS_PED_GOING_INTO_COVER(me) || PED::VI_CHECK_PED_COVER_STATUS(me, 0)) {
            TASK::CLEAR_PED_TASKS(me, FALSE, FALSE);
        }
    });
}

// ---- Cached ViceHook overlay layers (1 layerDraw/frame when static!) -------

int g_deckLayer = 0;
bool g_deckDirty = true;
uint64_t g_deckStateSig = 0;

int g_paletteLayer = 0;
bool g_paletteDirty = true;
std::string g_cachedPaletteQuery;
bool g_paletteCacheValid = false;
std::vector<PaletteEntry> g_cachedPalette;
int g_cachedPaletteTotalMatches = 0;

int g_microHudLayer = 0;
std::string g_microHudLastText;
bool g_microHudLastGuard = false;
int g_microHudLastTheme = -1;
int g_microHudLastOpPct = -1;

int g_speedoLayer = 0;
int g_speedoLastInt = -1;
bool g_speedoLastMph = false;
bool g_speedoLastSpin = false;
int g_speedoLastGear = -99;
int g_speedoLastRpmBucket = -1;
int g_speedoLastNosBucket = -1;
int g_speedoLastTheme = -1;
int g_speedoLastOpPct = -1;

// Crisp VItch GTA VI brand header texture (loaded once from VItch\VItch_header.png)
int g_headerLogoTex = -1;

// Active thumbnail preview (drawn outside cached layer so async thumbGet settles immediately)
std::string g_previewKind;
std::string g_previewKeyHex;
std::string g_previewName;
float g_lastPanelX = 0.0f;
float g_lastPanelY = 0.0f;
float g_lastPanelW = 0.0f;

void InvalidateDeck() noexcept {
    g_deckDirty = true;
}

void InvalidatePalette(bool rebuildResults = false) noexcept {
    g_paletteDirty = true;
    if (rebuildResults) g_paletteCacheValid = false;
}

// ---- Architectural sharp primitives (ZERO rounded Tailwind-card slop!) -----

// Sharp 1px hairline framed slab — solid clean background, crisp architectural edges.
void DrawSharpSlab(float x, float y, float w, float h, uint32_t topFill, uint32_t botFill, uint32_t border) {
    if (topFill == botFill) {
        drawRect(x, y, w, h, topFill);
    } else {
        drawGradient(x, y, w, h, topFill, botFill, 0, 0.0f, 0.0f);
    }
    if (border & 0xFFu) {
        const float bw = ScaleX(0.00075f);
        const float bh = 0.0012f;
        drawRect(x, y, w, bh, border);
        drawRect(x, y + h - bh, w, bh, border);
        drawRect(x, y, bw, h, border);
        drawRect(x + w - bw, y, bw, h, border);
    }
}

// Render crisp GTA VI VItch brand logo texture (embedded + disk), fallback typographic lockup only if unavailable.
void DrawVItchWordmark(float x, float y, float size, const ThemeColors& th) {
    if (g_headerLogoTex >= 0) {
        const float imgH = size * 1.24f;
        const float imgW = (imgH * 3.0f) / std::max(0.5f, g_aspectRatio);
        drawImage(g_headerLogoTex, x, y - size * 0.12f, imgW, 0.0f, 1.0f);
        return;
    }
    drawTextFont("VI", x, y, size, th.accent, 0, 2);
    const float viW = getTextWidthFont("VI", size, 2);
    drawTextFont("tch", x + viW - ScaleX(0.0004f), y, size, th.textPrimary, 0, 2);
}

bool TabHasFault(const VItchState& st, int tab) noexcept {
    auto isOff = [&](ModuleId id) noexcept -> bool {
        const size_t idx = static_cast<size_t>(id);
        return idx < static_cast<size_t>(ModuleId::Count) && st.moduleFaults[idx].disabled;
    };
    switch (tab) {
        case 0: return isOff(ModuleId::Player);
        case 1: return isOff(ModuleId::Vehicle);
        case 2: return isOff(ModuleId::Arsenal);
        case 3: return isOff(ModuleId::World) || isOff(ModuleId::Sandbox);
        case 4: return isOff(ModuleId::Warp);
        case 5: return isOff(ModuleId::Spooner);
        case 6: return isOff(ModuleId::Director) || isOff(ModuleId::Camera) || isOff(ModuleId::Media);
        case 7: return isOff(ModuleId::Squad);
        case 8: return isOff(ModuleId::Safety);
        case 9: return isOff(ModuleId::Safety);
        default: return false;
    }
}

// Helper: case-insensitive fuzzy substring match (stack-only, zero heap allocs)
int FuzzyScore(const std::string& haystack, const std::string& needle) {
    if (needle.empty()) return 10;
    const size_t nLen = needle.size();
    const size_t hLen = haystack.size();
    if (nLen > hLen) return 0;

    char hBuf[160];
    char nBuf[64];
    const size_t hc = std::min(hLen, sizeof(hBuf) - 1);
    const size_t nc = std::min(nLen, sizeof(nBuf) - 1);
    for (size_t i = 0; i < hc; ++i) hBuf[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(haystack[i])));
    hBuf[hc] = '\0';
    for (size_t i = 0; i < nc; ++i) nBuf[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(needle[i])));
    nBuf[nc] = '\0';

    const char* exact = std::strstr(hBuf, nBuf);
    if (exact) {
        return (exact == hBuf) ? 100 : 75;
    }

    size_t hi = 0;
    int consecutive = 0;
    int score = 15;
    for (size_t ni = 0; ni < nc; ++ni) {
        const char* found = std::strchr(hBuf + hi, nBuf[ni]);
        if (!found) return 0;
        const size_t idx = static_cast<size_t>(found - hBuf);
        if (idx == hi) {
            ++consecutive;
            score += 4 * consecutive;
        } else {
            consecutive = 0;
            score += 1;
        }
        hi = idx + 1;
    }
    return score;
}

const char* AnchorName(MenuAnchor a) {
    switch (a) {
        case MenuAnchor::TopLeft:     return "Top-Left";
        case MenuAnchor::TopRight:    return "Top-Right";
        case MenuAnchor::BottomLeft:  return "Bottom-Left";
        case MenuAnchor::BottomRight: return "Bottom-Right";
        default:                      return "Top-Left";
    }
}

const char* PadComboName(PadToggleCombo c) {
    switch (c) {
        case PadToggleCombo::RbA:         return "RB + A";
        case PadToggleCombo::R3DpadRight: return "R3 + D-Right";
        case PadToggleCombo::RbDpadRight: return "RB + D-Right";
        case PadToggleCombo::L3R3:        return "L3 + R3";
        default:                          return "RB + A";
    }
}

const char* SaveGuardModeName(SaveGuardMode m) {
    switch (m) {
        case SaveGuardMode::UnsafeOnly: return "Unsafe Only";
        case SaveGuardMode::Strict:     return "Strict";
        case SaveGuardMode::Off:        return "Off";
        default:                        return "Unsafe Only";
    }
}

const char* AutoDriveStyleName(int idx) {
    switch (idx) {
        case 0: return "Calm";
        case 1: return "Fast";
        case 2: return "Reckless";
        default: return "Fast";
    }
}

const char* BodyPresetName(int idx) {
    switch (idx) {
        case 0: return "Default";
        case 1: return "Lean";
        case 2: return "Athletic";
        case 3: return "Heavy";
        default: return "Default";
    }
}

int CountCategoryActive(const VItchState& st, int tab) {
    switch (tab) {
        case 0:
            return (st.godMode ? 1 : 0) + (st.fastHealthRegen ? 1 : 0) +
                   (st.infiniteStamina ? 1 : 0) + (st.neverWanted ? 1 : 0) +
                   (st.policeIgnore ? 1 : 0) + (st.everyoneIgnore ? 1 : 0) +
                   (st.alwaysCleanPlayer ? 1 : 0) + (st.noRagdoll ? 1 : 0) +
                   (st.noClip ? 1 : 0) + (st.superJump ? 1 : 0) +
                   (st.invisible ? 1 : 0) + (st.bigHeadMode ? 1 : 0) +
                   (st.walkOnWater ? 1 : 0) + (st.modelSwapped ? 1 : 0) +
                   (std::fabs(st.moveSpeedMult - 1.0f) > 0.01f ? 1 : 0) +
                   (st.cameraViewLock != -1 ? 1 : 0);
        case 1:
            return (st.vehGodMode ? 1 : 0) + (st.vehSeatbelt ? 1 : 0) +
                   (st.vehAutoRepair ? 1 : 0) + (st.vehAutoFlip ? 1 : 0) +
                   (st.vehHornBoost ? 1 : 0) + (st.vehJump ? 1 : 0) +
                   (st.vehFlyMode ? 1 : 0) + (st.vehNitrousEnabled ? 1 : 0) +
                   (st.vehSirenMode > 0 ? 1 : 0) +
                   (st.vehLowGravity ? 1 : 0) + (st.vehDoorsLocked ? 1 : 0) +
                   (st.vehNoBurstTyres ? 1 : 0) + (st.vehSirenTraffic ? 1 : 0) +
                   (st.vehEnginePower > 1.01f ? 1 : 0) + (st.vehAutoDriveActive ? 1 : 0) +
                   (st.radioStationHash != 0 ? 1 : 0) + (st.vehHandlingDirty ? 1 : 0);
        case 2:
            return (st.infiniteAmmo ? 1 : 0) + (st.infiniteClip ? 1 : 0) +
                   (st.zeroRecoil ? 1 : 0) + (st.gunMode != GunMode::Normal ? 1 : 0) +
                   (st.oneShotKill ? 1 : 0);
        case 3:
            return (st.freezeClock ? 1 : 0) + (st.followPcClock ? 1 : 0) +
                   (st.weatherLocked ? 1 : 0) + (st.nightVision ? 1 : 0) +
                   (st.thermalVision ? 1 : 0) + (st.timecycleIdx != 0 ? 1 : 0) +
                   (st.exposureActive ? 1 : 0) + (st.sunlightActive ? 1 : 0) +
                   (st.snowOverrideActive ? 1 : 0) + (st.rainOverrideActive ? 1 : 0) +
                   (st.windOverrideActive ? 1 : 0) + (st.wetnessOverrideActive ? 1 : 0) +
                   (st.waveOverrideActive ? 1 : 0) +
                   (std::fabs(st.timeScale - 1.0f) > 0.005f ? 1 : 0) +
                   (std::fabs(st.trafficDensity - 1.0f) > 0.01f ? 1 : 0) +
                   (std::fabs(st.pedDensity - 1.0f) > 0.01f ? 1 : 0) +
                   (st.noRandomCops ? 1 : 0) + (st.noRandomTrains ? 1 : 0) + (st.noRandomBoats ? 1 : 0) +
                   (st.sandboxBlackHole ? 1 : 0) + (st.sandboxVortex ? 1 : 0) +
                   (st.sandboxRepulsor ? 1 : 0) + (st.sandboxSuperPunch ? 1 : 0) +
                   (st.sandboxFreezeTraffic ? 1 : 0) + (st.sandboxStreetRiot ? 1 : 0) +
                   (st.sandboxPedsFlee ? 1 : 0);
        case 4:
            return static_cast<int>(st.mapMarkers.size());
        case 5:
            return static_cast<int>(st.spoonerProps.size());
        case 6:
            return (st.freecamActive ? 1 : 0) + (st.dollyPlaying ? 1 : 0) +
                   (st.orbitCamActive ? 1 : 0) + (st.poseActive ? 1 : 0) +
                   (st.ghostObserver ? 1 : 0) + (st.espVehicles ? 1 : 0) +
                   (st.espPeds ? 1 : 0) + (st.showCrosshairInspector ? 1 : 0);
        case 7:
            return static_cast<int>(st.squadPeds.size() + st.escortVehicles.size());
        case 8:
            return static_cast<int>(st.hostedModPages.size() + st.externalCommands.size());
        case 9:
            return (st.showSpeedometer ? 1 : 0) + (st.showMicroHud ? 1 : 0) + (st.phoneAppEnabled ? 1 : 0);
        default:
            return 0;
    }
}

int CountTotalActiveCheats(const VItchState& st) {
    int total = 0;
    for (int t = 0; t < 8; ++t) total += CountCategoryActive(st, t);
    return total;
}

uint64_t ComputeDeckSignature(const VItchState& st) {
    uint64_t h = 14695981039346656037ULL;
    auto mix = [&](uint64_t v) {
        h ^= v;
        h *= 1099511628211ULL;
    };
    mix(static_cast<uint64_t>(st.menuLevel));
    mix(static_cast<uint64_t>(st.subPage));
    mix(static_cast<uint64_t>(st.pedClassIdx));
    mix(static_cast<uint64_t>(st.pedSpawnMode));
    mix(static_cast<uint64_t>(st.garage.size()));
    mix(static_cast<uint64_t>(st.savedOutfitRecords.size()));
    mix(static_cast<uint64_t>(st.savedLoadouts.size()));
    mix(static_cast<uint64_t>(st.gunMode));
    mix(static_cast<uint64_t>(st.statLabWeapon));
    mix(static_cast<uint64_t>(st.escortVehicles.size()));
    mix(static_cast<uint64_t>(st.spoonerProps.size()));
    mix(static_cast<uint64_t>(st.spoonerSelectedIdx + 2));
    mix(static_cast<uint64_t>(st.spoonerMoveStepIdx * 8 + st.spoonerTurnStepIdx));
    mix(static_cast<uint64_t>(st.dollyKeyframes.size()));
    mix(static_cast<uint64_t>(st.poseSelectedBone));
    mix(static_cast<uint64_t>(st.radioStations.size()));
    mix(static_cast<uint64_t>(st.boomboxHandle));
    mix(static_cast<uint64_t>(st.hostedModPages.size()));
    mix(static_cast<uint64_t>(st.activeHostedPageId));
    mix(static_cast<uint64_t>(st.lastMenuRegVersion));
    mix(static_cast<uint64_t>(st.pluginRows.size()));
    mix(static_cast<uint64_t>(st.saveBackupEntries.size()));
    mix(static_cast<uint64_t>(st.pendingRestoreId.size()));
    mix(static_cast<uint64_t>(st.keybindConflictLines.size()));
    mix(static_cast<uint64_t>(st.updateStatusLines.size()));
    mix(static_cast<uint64_t>(st.activeProfileIdx));
    mix(st.dollyPlaying ? 1ULL : 0ULL);
    mix(st.orbitCamActive ? 1ULL : 0ULL);
    mix(st.poseActive ? 1ULL : 0ULL);
    mix(static_cast<uint64_t>(st.npcTargetLabel.size()));
    mix(st.npcTargetFrozen ? 1ULL : 0ULL);
    mix(static_cast<uint64_t>(static_cast<int>(st.relationshipValue * 10.0)));
    mix(static_cast<uint64_t>(st.wornPieces.size()));
    mix(static_cast<uint64_t>(st.bodyControls.size()));
    mix(st.modelSwapped ? 1ULL : 0ULL);
    mix(static_cast<uint64_t>(st.activeTab));
    mix(static_cast<uint64_t>(st.selectedIndex));
    mix(static_cast<uint64_t>(st.scrollOffset));
    mix(static_cast<uint64_t>(st.vehClassIndex));
    mix(static_cast<uint64_t>(st.vehClassScroll));
    mix(static_cast<uint64_t>(st.vehItemIndex));
    mix(static_cast<uint64_t>(st.vehItemScroll));
    mix(static_cast<uint64_t>(st.wepClassIndex));
    mix(static_cast<uint64_t>(st.wepClassScroll));
    mix(static_cast<uint64_t>(st.wepItemIndex));
    mix(static_cast<uint64_t>(st.wepItemScroll));
    mix(static_cast<uint64_t>(st.landmarkIndex));
    mix(static_cast<uint64_t>(st.landmarkScroll));
    mix(static_cast<uint64_t>(st.vehPartIndex));
    mix(static_cast<uint64_t>(st.vehPartScroll));
    mix(static_cast<uint64_t>(st.theme));
    mix(static_cast<uint64_t>(st.menuAnchor));
    mix(static_cast<uint64_t>(static_cast<int>(st.uiOpacity * 100.0f + 0.5f)));
    mix(static_cast<uint64_t>(static_cast<int>(st.menuWidth * 1000.0f + 0.5f)));
    mix(static_cast<uint64_t>(static_cast<int>((st.menuOffsetX + 1.0f) * 1000.0f)));
    mix(static_cast<uint64_t>(static_cast<int>((st.menuOffsetY + 1.0f) * 1000.0f)));
    mix(static_cast<uint64_t>(static_cast<int>(g_aspectRatio * 100.0f)));
    mix(static_cast<uint64_t>(st.padCombo));
    mix(static_cast<uint64_t>(st.saveGuardMode));
    mix(st.saveGuardEngaged ? 1ULL : 0ULL);
    mix(static_cast<uint64_t>(CountTotalActiveCheats(st)));
    mix(static_cast<uint64_t>(st.bookmarks.size()));
    mix(static_cast<uint64_t>(st.squadPeds.size()));
    mix(st.favoriteVehicleKey);
    if (st.activeTab == 3 && st.menuLevel == MenuLevel::Category) {
        mix(static_cast<uint64_t>(st.telemetry.clockHour * 60 + st.telemetry.clockMinute));
    }
    if (st.activeTab == 9 && st.menuLevel == MenuLevel::Category) {
        mix(static_cast<uint64_t>(static_cast<int>(st.selfTickAvgUs)));
        mix(static_cast<uint64_t>(st.telemetry.worldVehicles * 1000 + st.telemetry.scriptOwnedVeh));
    }
    if (st.subPage == SubPage::CompanionPhone) {
        mix(st.companionEnabled ? 1ULL : 0ULL);
        mix(st.companionPairingActive ? 1ULL : 0ULL);
        mix(static_cast<uint64_t>(st.companionPairingRemainingSec));
        mix(st.companionConnected ? 1ULL : 0ULL);
        mix(static_cast<uint64_t>(st.companionPort));
        for (char c : st.companionPairingCode) mix(static_cast<unsigned char>(c));
        for (char c : st.companionDeviceName) mix(static_cast<unsigned char>(c));
        for (char c : st.companionLocalIp) mix(static_cast<unsigned char>(c));
    }
    return h;
}

bool IsSelectable(const std::vector<DeckRow>& rows, int idx) {
    if (idx < 0 || idx >= static_cast<int>(rows.size())) return false;
    const RowKind k = rows[static_cast<size_t>(idx)].kind;
    return k != RowKind::SectionHeader && k != RowKind::Info;
}

int EnsureSelectable(const std::vector<DeckRow>& rows, int idx, int preferDir = 1) {
    const int n = static_cast<int>(rows.size());
    if (n <= 0) return 0;
    idx = std::clamp(idx, 0, n - 1);
    if (IsSelectable(rows, idx)) return idx;
    for (int step = 1; step < n; ++step) {
        int cand = (idx + step * preferDir + n) % n;
        if (IsSelectable(rows, cand)) return cand;
    }
    return 0;
}

int StepSelectable(const std::vector<DeckRow>& rows, int cur, int dir) {
    const int n = static_cast<int>(rows.size());
    if (n <= 0) return 0;
    for (int step = 1; step <= n; ++step) {
        int cand = (cur + step * dir + n) % n;
        if (IsSelectable(rows, cand)) return cand;
    }
    return 0;
}

int PageSelectable(const std::vector<DeckRow>& rows, int cur, int delta) {
    const int n = static_cast<int>(rows.size());
    if (n <= 0) return 0;
    int target = std::clamp(cur + delta, 0, n - 1);
    return EnsureSelectable(rows, target, delta >= 0 ? 1 : -1);
}

// Build interactive rows for the currently active category tab.
// NOTE: Row 0 of Tab 0 (Heal Player) and Row 0 of Tab 1 (Spawn Vehicle) stay at index 0 for vhsim tests!
std::vector<DeckRow> BuildTabRows(VItchState& st) {
    std::vector<DeckRow> rows;
    rows.reserve(36);

    auto addSection = [&](std::string title) {
        DeckRow r;
        r.kind = RowKind::SectionHeader;
        r.label = std::move(title);
        rows.push_back(std::move(r));
    };
    auto addInfo = [&](std::string label, std::string val) {
        DeckRow r;
        r.kind = RowKind::Info;
        r.label = std::move(label);
        r.valueText = std::move(val);
        rows.push_back(std::move(r));
    };
    auto addAction = [&](std::string label, std::string desc, std::function<void()> fn, bool warn = false) {
        DeckRow r;
        r.kind = RowKind::Action;
        r.label = std::move(label);
        r.desc = std::move(desc);
        r.warnBadge = warn;
        r.onActivate = std::move(fn);
        rows.push_back(std::move(r));
    };
    auto addSubmenu = [&](std::string label, std::string desc, std::string countBadge, std::function<void()> fn) {
        DeckRow r;
        r.kind = RowKind::Submenu;
        r.label = std::move(label);
        r.desc = std::move(desc);
        r.valueText = std::move(countBadge);
        r.onActivate = std::move(fn);
        rows.push_back(std::move(r));
    };
    auto addToggle = [&](std::string label, std::string desc, bool val, std::function<void()> fn, bool warn = false) {
        DeckRow r;
        r.kind = RowKind::Toggle;
        r.label = std::move(label);
        r.desc = std::move(desc);
        r.toggleVal = val;
        r.warnBadge = warn;
        r.onActivate = std::move(fn);
        r.onStep = [cb = r.onActivate](int) { if (cb) cb(); };
        rows.push_back(std::move(r));
    };
    auto addSlider = [&](std::string label, std::string desc, std::string valTxt, float norm, std::function<void(int)> step) {
        DeckRow r;
        r.kind = RowKind::Slider;
        r.label = std::move(label);
        r.desc = std::move(desc);
        r.valueText = std::move(valTxt);
        r.sliderNorm = std::clamp(norm, 0.0f, 1.0f);
        r.onStep = std::move(step);
        r.onActivate = [s = r.onStep] { if (s) s(1); };
        rows.push_back(std::move(r));
    };
    auto addChoice = [&](std::string label, std::string desc, std::string valTxt,
                         std::function<void()> act, std::function<void(int)> step) {
        DeckRow r;
        r.kind = RowKind::Choice;
        r.label = std::move(label);
        r.desc = std::move(desc);
        r.valueText = std::move(valTxt);
        r.onActivate = std::move(act);
        r.onStep = std::move(step);
        rows.push_back(std::move(r));
    };

    char buf[96];

    // ---- Dedicated SubPages (Garage, Model Changer / Ped Spawner, Wardrobe, Body Sculptor) ----
    if (st.subPage == SubPage::VehGarage) {
        addAction("Save Current Vehicle to Garage",
                  "Saves model, plate, all installed parts & custom handling to VItch.ini",
                  [&] { garage_wardrobe::SaveCurrentVehicleToGarage(st); });
        addSection("SAVED BUILDS (" + std::to_string(st.garage.size()) + " / 64)");
        if (st.garage.empty()) {
            addInfo("Garage Empty", "Customize a car and select Save Current");
        } else {
            for (size_t i = 0; i < st.garage.size(); ++i) {
                const auto& b = st.garage[i];
                char sub[64];
                std::snprintf(sub, sizeof(sub), "%zu parts%s", b.parts.size(),
                              b.hasCustomHandling ? " + Tune" : "");
                DeckRow r;
                r.kind = RowKind::Choice;
                r.label = b.name;
                r.desc = "Enter spawns build (parts + plate + handling) | Left deletes build";
                r.valueText = sub;
                if (b.modelKey != 0) {
                    char hexKey[20];
                    std::snprintf(hexKey, sizeof(hexKey), "%016llx",
                                  static_cast<unsigned long long>(b.modelKey));
                    r.previewKind = "vehicle";
                    r.previewKeyHex = hexKey;
                    r.previewName = b.name;
                }
                r.onActivate = [&st, i] { garage_wardrobe::SpawnGarageVehicle(st, i); };
                r.onStep = [&st, i](int d) {
                    if (d < 0) garage_wardrobe::DeleteGarageVehicle(st, i);
                    else garage_wardrobe::SpawnGarageVehicle(st, i);
                };
                rows.push_back(std::move(r));
            }
        }
        return rows;
    }

    if (st.subPage == SubPage::PedClasses) {
        static constexpr const char* kPedModes[4] = {
            "Become Model", "Spawn Neutral", "Spawn Bodyguard", "Spawn Hostile"
        };
        st.pedSpawnMode = std::clamp(st.pedSpawnMode, 0, 3);
        addChoice("Action Mode", "Choose whether picking a ped transforms you or spawns an NPC",
                  kPedModes[st.pedSpawnMode],
                  [&] { st.pedSpawnMode = (st.pedSpawnMode + 1) % 4; },
                  [&](int d) { st.pedSpawnMode = (st.pedSpawnMode + d + 4) % 4; });
        if (st.modelSwapped) {
            addAction("Restore Original Character (" + st.activeModelName + ")",
                      "Return to your original character",
                      [&] {
                          QueueAction("restore-lead", [] { garage_wardrobe::RestoreOriginalLead(State(), false); }, true);
                      }, true);
        }
        addAction("Become Nearest / Aimed NPC",
                  "Transform into the ped you aim at or nearest within 30m (Save-Guarded)",
                  [&] { garage_wardrobe::BecomeNearestNpc(st); }, true);
        if (st.modelSwapped && st.activeModelIsAnimal) {
            addSection("ANIMAL ABILITIES");
            addAction("Animal Hop / Jump", "Perform an animal lunge jump",
                      [&] { garage_wardrobe::AnimalJump(st); });
            addAction("Animal Attack Nearest", "Lunge / bite nearest ped within 15m",
                      [&] { garage_wardrobe::AnimalAttackNearest(st); });
            if (st.activeModelIsBird) {
                addAction("Bird Fly Burst", "Take off and fly toward camera direction",
                          [&] { garage_wardrobe::AnimalBirdFly(st); });
            }
        }
        addSection("PED & ANIMAL CATEGORIES");
        const auto& classes = catalog::PedClasses();
        for (size_t i = 0; i < classes.size(); ++i) {
            addSubmenu(classes[i].name, "Browse models in " + classes[i].name,
                       std::to_string(classes[i].indices.size()),
                       [&st, i] {
                           st.pedClassIdx = static_cast<int>(i);
                           st.subPage = SubPage::PedList;
                           st.selectedIndex = 0;
                           st.scrollOffset = 0;
                       });
        }
        return rows;
    }

    if (st.subPage == SubPage::PedList) {
        const auto& classes = catalog::PedClasses();
        const auto& allPeds = catalog::Peds();
        if (classes.empty()) {
            st.subPage = SubPage::PedClasses;
            return rows;
        }
        st.pedClassIdx = std::clamp(st.pedClassIdx, 0, static_cast<int>(classes.size()) - 1);
        const auto& grp = classes[static_cast<size_t>(st.pedClassIdx)];
        addSection(grp.name + " (" + std::to_string(grp.indices.size()) + ")");
        const bool isAnimCat = (grp.name == "Animals");
        for (size_t idx : grp.indices) {
            const auto& p = allPeds[idx];
            DeckRow r;
            r.kind = RowKind::Action;
            r.label = p.name;
            r.desc = (st.pedSpawnMode == 0)
                ? ("Transform into " + p.id + " (Save Guard auto-locks; F8 restores lead)")
                : ("Spawn " + p.id + " ahead of player");
            r.warnBadge = (st.pedSpawnMode == 0);
            if (isAnimCat && p.key64 != 0) {
                char hexKey[20];
                std::snprintf(hexKey, sizeof(hexKey), "%016llx",
                              static_cast<unsigned long long>(p.key64));
                r.previewKind = "ped";
                r.previewKeyHex = hexKey;
                r.previewName = p.name;
            }
            const uint64_t key = p.key64;
            const std::string nm = p.name;
            const std::string pid = p.id;
            const bool isBird = isAnimCat && (pid.find("bird") != std::string::npos ||
                                              pid.find("gull") != std::string::npos ||
                                              pid.find("crow") != std::string::npos ||
                                              pid.find("hawk") != std::string::npos ||
                                              pid.find("eagle") != std::string::npos ||
                                              pid.find("pigeon") != std::string::npos ||
                                              pid.find("pelican") != std::string::npos ||
                                              pid.find("flamingo") != std::string::npos);
            r.onActivate = [&st, key, nm, isAnimCat, isBird] {
                const int mode = st.pedSpawnMode;
                QueueAction("ped-act", [key, nm, isAnimCat, isBird, mode] {
                    if (mode == 0) {
                        garage_wardrobe::ChangePlayerModel(State(), key, nm.c_str(), isAnimCat, isBird);
                    } else {
                        garage_wardrobe::SpawnWorldPed(State(), key, nm.c_str(), mode);
                    }
                }, true);
            };
            rows.push_back(std::move(r));
        }
        return rows;
    }

    if (st.subPage == SubPage::Wardrobe) {
        addAction("Save Current Outfit (Persistent)",
                  "Saves all worn 12-byte clothing keys to VItch.ini (survives restarts)",
                  [&] { garage_wardrobe::SavePersistentOutfit(st); });
        addAction("Copy Nearest NPC Outfit", "Wear the outfit of the closest NPC within 25m",
                  [&] { garage_wardrobe::CopyNearestNpcOutfit(st); });
        addAction("Take Off Everything [18+]", "18+ | Strips all clothes from your character (asks confirmation)",
                  [&] {
                      if (st.stripConfirmAlertId > 0) {
                          alertClose(st.stripConfirmAlertId);
                          st.stripConfirmAlertId = 0;
                      }
                      const int id = alertOpen(
                          "Strip All Clothes [18+]",
                          "This strips your character of all their clothes.\nAre you sure you want to continue?",
                          "Yes, Strip All\nCancel");
                      if (id > 0) {
                          st.stripConfirmAlertId = id;
                      } else {
                          garage_wardrobe::TakeOffEverything(st);
                      }
                  }, true);
        addAction("Put Clothes Back", "Restore pre-strip outfit",
                  [&] { garage_wardrobe::PutClothesBack(st); });
        addToggle("Always Shoeless", "Automatically removes footwear/socks whenever equipped",
                  st.alwaysShoeless, [&] { st.alwaysShoeless = !st.alwaysShoeless; });
        addAction("Refresh Worn Pieces", "Re-scan clothing currently equipped on your character",
                  [&] { garage_wardrobe::RefreshWornPieces(st); });
        addSection("PERSISTENT OUTFITS (" + std::to_string(st.savedOutfitRecords.size()) + " / 16)");
        if (st.savedOutfitRecords.empty()) {
            addInfo("No Saved Outfits", "Select Save Current Outfit above");
        } else {
            for (size_t i = 0; i < st.savedOutfitRecords.size(); ++i) {
                const auto& rec = st.savedOutfitRecords[i];
                addChoice(rec.name, "Enter equips outfit | Left deletes outfit",
                          std::to_string(rec.keys.size()) + " pcs",
                          [&st, i] { garage_wardrobe::ApplyPersistentOutfit(st, i); },
                          [&st, i](int d) {
                              if (d < 0) garage_wardrobe::DeletePersistentOutfit(st, i);
                              else garage_wardrobe::ApplyPersistentOutfit(st, i);
                          });
            }
        }
        if (!st.removedWornPieces.empty()) {
            addSection("REMOVED PIECES — ENTER TO RE-ADD (" + std::to_string(st.removedWornPieces.size()) + ")");
            for (const auto& rp : st.removedWornPieces) {
                const uint32_t item = rp.item;
                addAction("Add Back: " + rp.label, "Re-equip this removed piece via native pedWornEquip",
                          [&st, item] { garage_wardrobe::EquipRemovedPiece(st, item); });
            }
        }
        addSection("CURRENTLY WORN PIECES (" + std::to_string(st.wornPieces.size()) + ")");
        for (const auto& wp : st.wornPieces) {
            const uint32_t item = wp.item;
            addAction("Remove: " + wp.label, "Take off this piece via native pedWornRemove",
                      [&st, item] { garage_wardrobe::RemoveWornPiece(st, item); });
        }
        return rows;
    }

    if (st.subPage == SubPage::BodySculptor) {
        addAction("Reset All Body Proportions", "Restore all scanned pedBody controls to original values",
                  [&] { garage_wardrobe::ResetAllBodyControls(st); });
        addSection("LIVE BODY CONTROLS (" + std::to_string(st.bodyControls.size()) + ")");
        for (size_t i = 0; i < st.bodyControls.size(); ++i) {
            const auto& c = st.bodyControls[i];
            std::snprintf(buf, sizeof(buf), "%+.2f", c.value);
            addSlider(c.label, "Left/Right adjusts live morph value via native pedBodySet",
                      buf, (c.value + 2.0f) / 4.0f,
                      [&st, i](int d) { garage_wardrobe::AdjustBodyControl(st, i, d * 0.15f); });
        }
        return rows;
    }

    if (st.subPage == SubPage::LoadoutVault) {
        addAction("Save Current Weapons to Vault",
                  "Saves all equipped weapons (pedAmmo) to VItch.ini (max 20 slots)",
                  [&] { features::SaveCurrentLoadout(st); });
        addSection("INSTANT PRESET KITS");
        addAction("Street Kit", "Pistol, SMG, Bat, Combat Knife & Molotov",
                  [&] { features::GivePresetLoadout(st, 0); });
        addAction("Assault Kit", "Pistol, SMG, Rifle, Shotgun, Sniper & Frag",
                  [&] { features::GivePresetLoadout(st, 1); });
        addAction("Sniper Kit", "Pistol, Carbine, Dual Snipers & Flashbang",
                  [&] { features::GivePresetLoadout(st, 2); });
        addAction("Heavy Kit", "Rifle, Shotgun, LMG, Grenade/AT Launchers & Stickies",
                  [&] { features::GivePresetLoadout(st, 3); });
        addSection("SAVED LOADOUTS (" + std::to_string(st.savedLoadouts.size()) + " / 20)");
        if (st.savedLoadouts.empty()) {
            addInfo("Vault Empty", "Equip weapons and select Save Current above");
        } else {
            for (size_t i = 0; i < st.savedLoadouts.size(); ++i) {
                const auto& lo = st.savedLoadouts[i];
                addChoice(lo.name, "Enter equips loadout | Left deletes loadout",
                          std::to_string(lo.weapons.size()) + " weps",
                          [&st, i] { features::ApplySavedLoadout(st, i); },
                          [&st, i](int d) {
                              if (d < 0) features::DeleteSavedLoadout(st, i);
                              else features::ApplySavedLoadout(st, i);
                          });
            }
        }
        return rows;
    }

    if (st.subPage == SubPage::WeaponStatLab) {
        addAction("Scan Active Weapon", "Load live stats & ammo for your equipped firearm",
                  [&] { features::RefreshWeaponStatLab(st); });
        if (!st.statLabLoaded) {
            addInfo("No Weapon Loaded", "Hold a firearm and click Scan Active Weapon");
            return rows;
        }
        addInfo("Editing Weapon", st.statLabName);
        std::snprintf(buf, sizeof(buf), "%.2f", st.statSpread);
        addSlider("Accuracy Spread", "Bullet scatter (0 = laser tight)",
                  buf, st.statSpread / 10.0f,
                  [&](int d) { features::SetWeaponLabStat(st, "accuracy_spread", st.statSpread + d * 0.25f); });
        std::snprintf(buf, sizeof(buf), "%.2f", st.statRecoilMax);
        addSlider("Recoil Max Bloom", "Maximum reticle bloom during fire",
                  buf, st.statRecoilMax / 10.0f,
                  [&](int d) { features::SetWeaponLabStat(st, "recoil_accuracy_max", st.statRecoilMax + d * 0.25f); });
        std::snprintf(buf, sizeof(buf), "%.2f", st.statRecoilTime);
        addSlider("Recoil Error Time", "Duration before reticle settles",
                  buf, st.statRecoilTime / 5.0f,
                  [&](int d) { features::SetWeaponLabStat(st, "recoil_error_time", st.statRecoilTime + d * 0.10f); });
        std::snprintf(buf, sizeof(buf), "%.1f", st.statRecoilRecov);
        addSlider("Recoil Recovery Rate", "How fast aim snaps back (higher = faster)",
                  buf, st.statRecoilRecov / 100.0f,
                  [&](int d) { features::SetWeaponLabStat(st, "recoil_recovery_rate", st.statRecoilRecov + d * 2.5f); });
        addSection("CUSTOM AMMO (pedAmmoSet)");
        std::snprintf(buf, sizeof(buf), "%d", st.statLabMag);
        addSlider("Magazine Rounds", "Rounds loaded in active magazine",
                  buf, static_cast<float>(st.statLabMag) / 200.0f,
                  [&](int d) { features::ApplyWeaponLabAmmo(st, st.statLabMag + d * 5, st.statLabTotal); });
        std::snprintf(buf, sizeof(buf), "%d", st.statLabTotal);
        addSlider("Total Reserve Ammo", "Total carried rounds (up to 100,000)",
                  buf, static_cast<float>(st.statLabTotal) / 10000.0f,
                  [&](int d) { features::ApplyWeaponLabAmmo(st, st.statLabMag, st.statLabTotal + d * 250); });
        addAction("Reset Weapon Stock Stats", "Restore factory spread and recoil for this weapon",
                  [&] { features::ResetWeaponStatLab(st); });
        return rows;
    }

    if (st.subPage == SubPage::NpcController) {
        addAction("Scan Target (Aim or Nearest 25m)",
                  "Locks onto aimed entity or closest NPC/vehicle within 25m",
                  [&] { features::ResolveNpcControllerTarget(st); });
        addInfo("Locked Target", st.npcTargetLabel.empty() ? "None (click Scan)" : st.npcTargetLabel);
        if (!st.npcTargetOwner.empty()) {
            addInfo("Mod Owner Badge", st.npcTargetOwner);
        }
        addSection("ENTITY & NPC ACTIONS");
        addToggle("Freeze Target", "Lock or release target entity position (clears on F8)",
                  st.npcTargetFrozen, [&] { features::NpcCtrlFreezeToggle(st); });
        addAction("Arm & Recruit to Squad", "Equip target NPC and recruit into your bodyguard squad",
                  [&] { features::NpcCtrlRecruit(st); });
        addAction("Order Flee", "Make target NPC run away from you",
                  [&] { features::NpcCtrlFlee(st); });
        addAction("Order Attack Nearby", "Make target NPC fight nearby targets",
                  [&] { features::NpcCtrlAttackNearby(st); });
        addAction("Clone NPC Outfit -> Me", "Copy target NPC's outfit onto your character",
                  [&] { features::NpcCtrlCloneToPlayer(st); });
        addAction("Copy My Outfit -> NPC", "Dress target NPC in your current outfit",
                  [&] { features::NpcCtrlCopyPlayerToNpc(st); });
        addAction("Become Target Model", "Transform into target NPC's model (Save-Guarded)",
                  [&] { features::NpcCtrlBecomeModel(st); }, true);
        addAction("Ignite Target", "Set target entity on fire",
                  [&] { features::NpcCtrlIgnite(st); });
        addAction("Launch Target Up", "Apply upward physics impulse to target",
                  [&] { features::NpcCtrlLaunch(st); });
        addAction("Enter Target Vehicle", "Warp into driver seat if target is a vehicle",
                  [&] { features::NpcCtrlEnterVehicle(st); });
        addAction("Repair Target Vehicle", "Fix and wash target vehicle",
                  [&] { features::NpcCtrlRepairVehicle(st); });
        addAction("Delete Target (Mod-Safe)", "Deletes target unless owned by another mod",
                  [&] { features::NpcCtrlDelete(st); }, true);
        return rows;
    }

    if (st.subPage == SubPage::SpoonerProps) {
        addSection("CURATED GTA VI PROPS (RAYCAST PLACEMENT)");
        for (const auto& cp : spooner::CuratedProps()) {
            const char* mdl = cp.model;
            const char* nm = cp.name;
            addAction(cp.name, std::string(cp.category) + " | Spawns at crosshair or 4m ahead",
                      [&st, mdl, nm] { spooner::SpawnPropByName(st, mdl, nm); });
        }
        return rows;
    }

    if (st.subPage == SubPage::SpoonerEditor) {
        if (st.spoonerProps.empty()) {
            addInfo("No Props Spawned", "Spawn a prop from Curated Props first");
            return rows;
        }
        st.spoonerSelectedIdx = std::clamp(st.spoonerSelectedIdx, 0, static_cast<int>(st.spoonerProps.size()) - 1);
        const auto& sp = st.spoonerProps[static_cast<size_t>(st.spoonerSelectedIdx)];
        std::snprintf(buf, sizeof(buf), "#%d / %zu", st.spoonerSelectedIdx + 1, st.spoonerProps.size());
        addChoice("Selected Prop", sp.name + (sp.attached ? " [Attached]" : ""), buf,
                  [&] { st.spoonerSelectedIdx = (st.spoonerSelectedIdx + 1) % static_cast<int>(st.spoonerProps.size()); },
                  [&](int d) {
                      const int n = static_cast<int>(st.spoonerProps.size());
                      st.spoonerSelectedIdx = (st.spoonerSelectedIdx + d + n) % n;
                  });
        const float mStep = spooner::MoveStepMeters(st.spoonerMoveStepIdx);
        const float tStep = spooner::TurnStepDegrees(st.spoonerTurnStepIdx);
        std::snprintf(buf, sizeof(buf), "%.2f m", mStep);
        addChoice("Move Step", "Precision step for X / Y / Z nudge", buf,
                  [&] { st.spoonerMoveStepIdx = (st.spoonerMoveStepIdx + 1) % 4; },
                  [&](int d) { st.spoonerMoveStepIdx = (st.spoonerMoveStepIdx + d + 4) % 4; });
        std::snprintf(buf, sizeof(buf), "%.0f deg", tStep);
        addChoice("Turn Step", "Precision step for Pitch / Roll / Yaw", buf,
                  [&] { st.spoonerTurnStepIdx = (st.spoonerTurnStepIdx + 1) % 4; },
                  [&](int d) { st.spoonerTurnStepIdx = (st.spoonerTurnStepIdx + d + 4) % 4; });

        addSection(sp.attached ? "ATTACH OFFSET & ROTATION" : "POSITION & ROTATION");
        const Vector3 curP = sp.attached ? sp.attachOffset : sp.pos;
        const Vector3 curR = sp.attached ? sp.attachRot : sp.rot;
        std::snprintf(buf, sizeof(buf), "%.2f", curP.x);
        addSlider("Move X (Red)", "Left/Right nudges X axis", buf, 0.5f,
                  [&](int d) { spooner::NudgeSelectedPos(st, d * spooner::MoveStepMeters(st.spoonerMoveStepIdx), 0.0f, 0.0f); });
        std::snprintf(buf, sizeof(buf), "%.2f", curP.y);
        addSlider("Move Y (Green)", "Left/Right nudges Y axis", buf, 0.5f,
                  [&](int d) { spooner::NudgeSelectedPos(st, 0.0f, d * spooner::MoveStepMeters(st.spoonerMoveStepIdx), 0.0f); });
        std::snprintf(buf, sizeof(buf), "%.2f", curP.z);
        addSlider("Move Z (Blue)", "Left/Right nudges Z axis", buf, 0.5f,
                  [&](int d) { spooner::NudgeSelectedPos(st, 0.0f, 0.0f, d * spooner::MoveStepMeters(st.spoonerMoveStepIdx)); });
        std::snprintf(buf, sizeof(buf), "%.0f deg", curR.x);
        addSlider("Pitch", "Left/Right tilts pitch", buf, 0.5f,
                  [&](int d) { spooner::NudgeSelectedRot(st, d * spooner::TurnStepDegrees(st.spoonerTurnStepIdx), 0.0f, 0.0f); });
        std::snprintf(buf, sizeof(buf), "%.0f deg", curR.y);
        addSlider("Roll", "Left/Right tilts roll", buf, 0.5f,
                  [&](int d) { spooner::NudgeSelectedRot(st, 0.0f, d * spooner::TurnStepDegrees(st.spoonerTurnStepIdx), 0.0f); });
        std::snprintf(buf, sizeof(buf), "%.0f deg", curR.z);
        addSlider("Yaw", "Left/Right rotates heading", buf, 0.5f,
                  [&](int d) { spooner::NudgeSelectedRot(st, 0.0f, 0.0f, d * spooner::TurnStepDegrees(st.spoonerTurnStepIdx)); });

        addSection("ATTACH & ACTIONS");
        addAction(sp.attached ? "Detach Prop" : "Attach to My Vehicle / Ped",
                  "Attach prop to your current car or character (detaches on F8)",
                  [&] {
                      if (sp.attached) spooner::DetachSelectedProp(st);
                      else spooner::AttachSelectedToPlayerOrVehicle(st);
                  });
        addToggle("Freeze Prop", "Lock prop in place in the world", sp.frozen,
                  [&] { spooner::ToggleSelectedFreeze(st); });
        addAction("Level Upright", "Zero pitch and roll cleanly",
                  [&] { spooner::LevelSelectedUpright(st); });
        addAction("Clone Selected Prop", "Duplicate this prop 1m away",
                  [&] { spooner::CloneSelectedProp(st); });
        addAction("Delete Selected Prop", "Remove this prop from the world",
                  [&] { spooner::DeleteSelectedProp(st); }, true);
        return rows;
    }

    if (st.subPage == SubPage::SpoonerScenes) {
        addAction("Save Current Scene (.vscene)",
                  "Saves all spawned props to mods\\VItch\\scenes\\scene_NN.vscene",
                  [&] { spooner::SaveSceneSet(st); });
        addAction("Refresh Scene List", "Rescan mods\\VItch\\scenes\\",
                  [&] { spooner::RefreshSceneList(st); });
        addSection("SAVED SCENES (" + std::to_string(st.spoonerSceneFiles.size()) + ")");
        if (st.spoonerSceneFiles.empty()) {
            addInfo("No Scene Files", "Build a scene and click Save Current above");
        } else {
            for (size_t i = 0; i < st.spoonerSceneFiles.size(); ++i) {
                addAction("Load: " + st.spoonerSceneFiles[i],
                          "Spawns all props from this .vscene file",
                          [&st, i] { spooner::LoadSceneSet(st, i); });
            }
        }
        return rows;
    }

    if (st.subPage == SubPage::DirectorDolly) {
        addSection("KEYFRAME CAMERA DOLLY (SPLINE)");
        std::snprintf(buf, sizeof(buf), "Record Keyframe (%zu / 16)", st.dollyKeyframes.size());
        addAction(buf, "Captures current Freecam or gameplay camera pos, rot & FOV",
                  [&] { director::RecordDollyKeyframe(st); });
        addToggle("Play Keyframe Dolly", "Smooth Catmull-Rom spline camera flight (Save-Guarded)",
                  st.dollyPlaying, [&] { director::ToggleDollyPlayback(st, !st.dollyPlaying); }, true);
        addToggle("Loop Dolly", "Continuously loop camera flight",
                  st.dollyLoop, [&] { st.dollyLoop = !st.dollyLoop; });
        std::snprintf(buf, sizeof(buf), "%.0f s", st.dollyDurationSec);
        addSlider("Dolly Duration", "Total flight time across all keyframes (3s - 60s)",
                  buf, (st.dollyDurationSec - 3.0f) / 57.0f,
                  [&](int d) { st.dollyDurationSec = std::clamp(st.dollyDurationSec + d * 2.0f, 3.0f, 60.0f); });
        addAction("Clear Keyframes", "Remove all recorded dolly keyframes",
                  [&] { director::ClearDollyKeyframes(st); });

        addSection("SMOOTH ORBIT CAM");
        addToggle("Orbit Cam", "Smooth circular orbit around player or current vehicle (Save-Guarded)",
                  st.orbitCamActive, [&] { director::ToggleOrbitCam(st, !st.orbitCamActive); }, true);
        std::snprintf(buf, sizeof(buf), "%.1f m", st.orbitRadius);
        addSlider("Orbit Radius", "Distance from focus entity (2m - 25m)",
                  buf, (st.orbitRadius - 2.0f) / 23.0f,
                  [&](int d) { st.orbitRadius = std::clamp(st.orbitRadius + d * 1.0f, 2.0f, 25.0f); });
        std::snprintf(buf, sizeof(buf), "%.1f m", st.orbitHeight);
        addSlider("Orbit Height", "Vertical camera offset (-2m - 12m)",
                  buf, (st.orbitHeight + 2.0f) / 14.0f,
                  [&](int d) { st.orbitHeight = std::clamp(st.orbitHeight + d * 0.5f, -2.0f, 12.0f); });
        std::snprintf(buf, sizeof(buf), "%.0f deg/s", st.orbitSpeedDeg);
        addSlider("Orbit Speed", "Angular rotation speed (-90 to +90 deg/s)",
                  buf, (st.orbitSpeedDeg + 90.0f) / 180.0f,
                  [&](int d) { st.orbitSpeedDeg = std::clamp(st.orbitSpeedDeg + d * 6.0f, -90.0f, 90.0f); });
        return rows;
    }

    if (st.subPage == SubPage::DirectorScenarios) {
        addAction("Stop Current Animation / Scene",
                  "Immediately clears ped tasks and releases active .zas AnimScene",
                  [&] { director::StopAnimationsAndScenes(st); });
        addSection("ON-FOOT SCENARIOS");
        const auto& scens = director::CuratedScenarios();
        for (size_t i = 0; i < scens.size(); ++i) {
            addAction(scens[i].name, scens[i].hashName,
                      [&st, i] { director::PlayScenario(st, i); });
        }
        addSection("NATIVE .ZAS ANIMSCENES");
        const auto& scenes = director::CuratedAnimScenes();
        for (size_t i = 0; i < scenes.size(); ++i) {
            addAction(scenes[i].name, scenes[i].sceneName,
                      [&st, i] { director::PlayAnimScene(st, i); });
        }
        return rows;
    }

    if (st.subPage == SubPage::PoseStudio) {
        addChoice("Pose Target", "Apply multi-bone poses to Player or Locked NPC",
                  st.poseTargetNpc ? "Locked NPC" : "Player",
                  [&] { st.poseTargetNpc = !st.poseTargetNpc; },
                  [&](int) { st.poseTargetNpc = !st.poseTargetNpc; });
        addAction("Reset All Bone Poses", "Restore natural skeleton animation (pedBoneRotationClear)",
                  [&] { director::ResetPoseStudio(st); });

        addSection("PHOTO MODE POSE PRESETS (pedBonesSet)");
        addAction("Salute", "Apply multi-bone Salute pose", [&] { director::ApplyPosePreset(st, 0); });
        addAction("Hands Up", "Apply multi-bone Hands Up pose", [&] { director::ApplyPosePreset(st, 1); });
        addAction("Arms Crossed", "Apply multi-bone Arms Crossed pose", [&] { director::ApplyPosePreset(st, 2); });
        addAction("Hero Pose", "Apply multi-bone Hero pose", [&] { director::ApplyPosePreset(st, 3); });
        addAction("Chill Lean", "Apply multi-bone Chill Lean pose", [&] { director::ApplyPosePreset(st, 4); });

        addSection("LIVE BONE SLIDERS");
        const auto& bones = director::PoseBones();
        st.poseSelectedBone = std::clamp(st.poseSelectedBone, 0, static_cast<int>(bones.size()) - 1);
        addChoice("Active Bone", "Select which skeleton bone to rotate live",
                  bones[static_cast<size_t>(st.poseSelectedBone)].name,
                  [&] { st.poseSelectedBone = (st.poseSelectedBone + 1) % static_cast<int>(bones.size()); },
                  [&](int d) {
                      const int n = static_cast<int>(bones.size());
                      st.poseSelectedBone = (st.poseSelectedBone + d + n) % n;
                  });
        const float rx = st.poseBoneRots[static_cast<size_t>(st.poseSelectedBone * 3 + 0)];
        const float ry = st.poseBoneRots[static_cast<size_t>(st.poseSelectedBone * 3 + 1)];
        const float rz = st.poseBoneRots[static_cast<size_t>(st.poseSelectedBone * 3 + 2)];
        std::snprintf(buf, sizeof(buf), "%.0f deg", rx);
        addSlider("Bone Rot X", "Rotate selected bone around X axis", buf, (rx + 180.0f) / 360.0f,
                  [&](int d) { director::AdjustPoseBone(st, st.poseSelectedBone, 0, d * 5.0f); });
        std::snprintf(buf, sizeof(buf), "%.0f deg", ry);
        addSlider("Bone Rot Y", "Rotate selected bone around Y axis", buf, (ry + 180.0f) / 360.0f,
                  [&](int d) { director::AdjustPoseBone(st, st.poseSelectedBone, 1, d * 5.0f); });
        std::snprintf(buf, sizeof(buf), "%.0f deg", rz);
        addSlider("Bone Rot Z", "Rotate selected bone around Z axis", buf, (rz + 180.0f) / 360.0f,
                  [&](int d) { director::AdjustPoseBone(st, st.poseSelectedBone, 2, d * 5.0f); });
        return rows;
    }

    if (st.subPage == SubPage::MediaRadio) {
        addSection("CUSTOM RADIO & IRL STREAMS");
        addAction("Rescan & Reload Stations",
                  "Reloads VItch FM, stations.json (IRL streams & custom folders), and VItch\\radio\\ subfolders",
                  [&] { media_phone::ScanAndRegisterRadioStations(st); });
        addAction("Remove Custom Radio Stations", "Unregister all VItch wheel stations & stop streams",
                  [&] { media_phone::RemoveAllRadioStations(st); });
        for (size_t i = 0; i < st.radioStations.size(); ++i) {
            const auto& rs = st.radioStations[i];
            std::string desc;
            if (rs.sourceType == "stream") {
                desc = (st.radioStreamPlaying && st.radioStreamActiveId == rs.id)
                    ? ("IRL Stream [LIVE] - " + rs.source)
                    : ("IRL Stream - " + rs.source);
            } else {
                desc = "Local Folder (" + std::to_string(rs.trackCount) + " track" +
                       (rs.trackCount == 1 ? "" : "s") + ") - " + rs.resolvedPath;
            }
            addAction("Tune: " + rs.name, desc,
                      [&st, i] { media_phone::TuneRadioStation(st, i); });
        }
        std::snprintf(buf, sizeof(buf), "%.0f%%", st.radioStreamVolume * 100.0f);
        addSlider("IRL Stream Volume", "Volume for live internet radio streams (0% - 100%)",
                  buf, st.radioStreamVolume,
                  [&](int d) { media_phone::SetRadioStreamVolume(st, st.radioStreamVolume + d * 0.05f); });
        if (st.radioStreamPlaying) {
            addAction("Stop Active IRL Stream", "Stop live internet radio playback",
                      [&] { media_phone::StopRadioStream(st); });
        }
        addInfo("Add Custom Radios", "Use VItch Android app or edit mods\\VItch\\radio\\stations.json");

        addSection("3D SPATIAL BOOMBOX / CAR SPEAKER");
        addAction("Play on Car / Player (3D)",
                  "Streams track from mods\\VItch\\radio\\ attached to your vehicle/ped",
                  [&] { media_phone::StartBoombox(st, true); });
        addAction("Drop World Boombox Here (3D)",
                  "Plays spatial 3D audio fixed at your current world coordinates",
                  [&] { media_phone::StartBoombox(st, false); });
        addAction("Next Boombox Track",
                  st.boomboxTrackName.empty() ? "Skip to next track" : ("Now: " + st.boomboxTrackName),
                  [&] { media_phone::NextBoomboxTrack(st); });
        addAction("Stop Boombox", "Stop active 3D spatial audio playback",
                  [&] { media_phone::StopBoombox(st); });
        std::snprintf(buf, sizeof(buf), "%.0f%%", st.boomboxVolume * 100.0f);
        addSlider("Boombox Volume", "3D audio volume (0% - 100%)", buf, st.boomboxVolume,
                  [&](int d) { media_phone::SetBoomboxVolume(st, st.boomboxVolume + d * 0.05f); });
        std::snprintf(buf, sizeof(buf), "%.0f m", st.boomboxRange);
        addSlider("Boombox Range", "Audible 3D falloff distance (15m - 80m)",
                  buf, (st.boomboxRange - 15.0f) / 65.0f,
                  [&](int d) { media_phone::SetBoomboxRange(st, st.boomboxRange + d * 5.0f); });

        addSection("INTERACTIVE PHONE & COMMS FEED");
        addAction("Refresh Phone Comms Feed", "Read live phoneCall, phoneThreads & phoneReminders",
                  [&] { media_phone::RefreshPhoneComms(st); });
        addInfo("Phone Call", st.phoneCommsCall);
        std::snprintf(buf, sizeof(buf), "%d total (%d unread) | %d reminders",
                      st.phoneTotalThreads, st.phoneUnreadThreads, st.phoneReminderCount);
        addInfo("SMS & Reminders", buf);
        return rows;
    }

    if (st.subPage == SubPage::CompanionPhone) {
        addSection("ANDROID COMPANION SERVER");
        addToggle("Enable Phone Server",
                  "Opt-in LAN HTTP/SSE server for VItch Android Phone app (zero overhead when OFF)",
                  st.companionEnabled, [&] {
                      st.companionEnabled = !st.companionEnabled;
                      if (st.companionEnabled) {
                          companion::Start(st);
                      } else {
                          companion::Stop(st);
                      }
                      bridge::SaveConfig(st);
                  });
        addAction("Generate 6-Digit Pairing Code",
                  "Starts server and generates a single-use 120s code for the Android app",
                  [&] {
                      companion::BeginPairing(st);
                      bridge::SaveConfig(st);
                  });
        if (st.companionPairingActive && st.companionPairingCode.size() == 6) {
            char codeFmt[48];
            std::snprintf(codeFmt, sizeof(codeFmt), "%.3s %.3s  (%ds)",
                          st.companionPairingCode.c_str(),
                          st.companionPairingCode.c_str() + 3,
                          st.companionPairingRemainingSec);
            addInfo("One-Time Code", codeFmt);
        } else {
            addInfo("One-Time Code", "Inactive (select Generate above)");
        }
        char addrFmt[64];
        std::snprintf(addrFmt, sizeof(addrFmt), "%s:%d",
                      st.companionLocalIp.empty() ? "Stopped" : st.companionLocalIp.c_str(),
                      st.companionPort);
        addInfo("LAN Address", st.companionEnabled ? addrFmt : "Server OFF");
        addInfo("Linked Device", st.companionConnected
                                     ? (st.companionDeviceName.empty() ? "Android Phone" : st.companionDeviceName)
                                     : "None");
        if (st.companionConnected) {
            addAction("Disconnect Android Device", "Revoke active mobile session token immediately",
                      [&] { companion::DisconnectClient(st); });
        }
        addSection("USB ADB FALLBACK");
        addInfo("USB Command", "adb reverse tcp:47620 tcp:47620");
        return rows;
    }

    if (st.subPage == SubPage::Favorites) {
        addSection("PINNED FAVORITES (" + std::to_string(st.favorites.size()) + " / 50)");
        if (st.favorites.empty()) {
            addInfo("No Favorites Yet", "Press = on any vehicle, weapon, or landmark to pin it");
        } else {
            for (size_t i = 0; i < st.favorites.size(); ++i) {
                const auto f = st.favorites[i];
                addChoice(f.label, "Enter activates | Left removes from Favorites",
                          f.kind,
                          [&st, f] {
                              if (f.kind == "veh") {
                                  const uint64_t k = std::strtoull(f.id.c_str(), nullptr, 16);
                                  if (k != 0) features::SpawnVehicleByKey(st, k, f.label.c_str());
                              } else if (f.kind == "wep") {
                                  const uint32_t h = static_cast<uint32_t>(std::strtoul(f.id.c_str(), nullptr, 16));
                                  if (h != 0) features::GiveWeaponByHash(st, h, f.label.c_str());
                              } else if (f.kind == "landmark") {
                                  const size_t idx = static_cast<size_t>(std::strtoull(f.id.c_str(), nullptr, 10));
                                  const auto& lms = catalog::Landmarks();
                                  if (idx < lms.size()) {
                                      const auto& lm = lms[idx];
                                      features::SafeTeleportTo(st, Vector3{lm.x, lm.y, lm.z, 0.0f},
                                                               0.0f, true, lm.name);
                                  }
                              }
                          },
                          [&st, f](int d) {
                              if (d < 0) {
                                  bridge::ToggleFavorite(st, f.kind.c_str(), f.id.c_str(), f.label.c_str());
                                  showNotification("VItch: removed from Favorites");
                              }
                          });
            }
        }
        return rows;
    }

    if (st.subPage == SubPage::ClearArea) {
        addSection("CLEAR AREA (SAFE FILTERED)");
        std::snprintf(buf, sizeof(buf), "%.0f m", st.clearAreaRadius);
        addSlider("Clear Radius", "Radius around player (20m - 150m)", buf,
                  (st.clearAreaRadius - 20.0f) / 130.0f,
                  [&](int d) { st.clearAreaRadius = std::clamp(st.clearAreaRadius + d * 10.0f, 20.0f, 150.0f); });
        addAction("Clear Nearby Vehicles", "Deletes nearby vehicles (keeps yours & other mods' cars)",
                  [&] { features::ClearAreaFiltered(st, 0); });
        addAction("Clear Nearby Peds", "Deletes nearby peds (keeps player & bodyguards)",
                  [&] { features::ClearAreaFiltered(st, 1); });
        addAction("Clear Hostiles & Cops", "Deletes nearby combat peds & cops only",
                  [&] { features::ClearAreaFiltered(st, 2); });
        addAction("Clear Everything Nearby", "Clears vehicles, peds & fallen bodies safely",
                  [&] { features::ClearAreaFiltered(st, 3); }, true);
        return rows;
    }

    if (st.subPage == SubPage::VehPaintCabin) {
        addSection("PAINT, PLATE & VISUAL KITS");
        addAction("Random Custom Look", "Fit random compatible visual parts on current vehicle",
                  [&] { features::ApplyRandomVehicleLook(st); });
        addAction("Restore Original Parts", "Revert current vehicle back to its original parts",
                  [&] { features::RestoreOriginalVehicleParts(st); });
        addAction("Install Vehicle Armour Kit", "Fits bulletproof glass, tyres & compatible body armour parts",
                  [&] { features::InstallVehicleArmour(st); });
        addAction("Remove Vehicle Armour", "Removes fitted armour parts from current vehicle",
                  [&] { features::RemoveVehicleArmour(st); });
        addAction(st.vehSirenKitInstalled ? "Remove Police Siren Kit" : "Install Police Siren Kit",
                  "3-part siren kit (keeps custom license plate intact)",
                  [&] { features::TogglePoliceSirenKit(st); });

        std::snprintf(buf, sizeof(buf), "Slot %d", st.vehPaintSlot);
        addChoice("Paint Slot", "Choose paint slot (1 = Body, 2..5 = Trim/Accent/Wheels)",
                  buf,
                  [&] { st.vehPaintSlot = (st.vehPaintSlot % 5) + 1; bridge::SaveConfig(st); },
                  [&](int d) { st.vehPaintSlot = ((st.vehPaintSlot - 1 + d + 5) % 5) + 1; bridge::SaveConfig(st); });

        const auto& paints = catalog::Paints();
        st.vehPaintIdx = std::clamp(st.vehPaintIdx, 0, static_cast<int>(paints.size()) - 1);
        addChoice("Paint Finish", "Left/Right picks finish, Enter applies to selected paint slot",
                  paints[static_cast<size_t>(st.vehPaintIdx)].name,
                  [&] {
                      const auto& p = catalog::Paints()[static_cast<size_t>(st.vehPaintIdx)];
                      features::ApplyPaintToCurrentVehicle(st, p.rgb, p.name);
                  },
                  [&](int d) {
                      const int n = static_cast<int>(catalog::Paints().size());
                      st.vehPaintIdx = (st.vehPaintIdx + d + n) % n;
                  });

        const auto& plates = catalog::PlatePresets();
        st.platePresetIdx = std::clamp(st.platePresetIdx, 0, static_cast<int>(plates.size()) - 1);
        auto applyPlate = [&](int delta) {
            const int n = static_cast<int>(catalog::PlatePresets().size());
            st.platePresetIdx = (st.platePresetIdx + delta + n) % n;
            st.customPlate = catalog::PlatePresets()[static_cast<size_t>(st.platePresetIdx)];
            bridge::SaveConfig(st);
            if (st.customPlate != "NONE") {
                safety::RunGuarded(ModuleId::Vehicle, "set-plate-now", [&] {
                    const Ped me = PLAYER::PLAYER_PED_ID();
                    const Vehicle car = me.valid() ? PED::GET_VEHICLE_PED_IS_USING(me, FALSE) : Vehicle{};
                    if (car.valid()) vehiclePlateSet(car, st.customPlate.c_str());
                });
            }
        };
        addChoice("License Plate", "Plate text applied to spawned & current vehicles",
                  st.customPlate,
                  [applyPlate] { applyPlate(1); },
                  [applyPlate](int d) { applyPlate(d); });

        addSection("LIGHTS, SIREN, DOORS & WINDOWS");
        static constexpr const char* kSirenNames[3] = {"Off", "Lights Only", "Lights + Sound"};
        st.vehSirenMode = std::clamp(st.vehSirenMode, 0, 2);
        addChoice("Police Siren", "Control emergency siren lights & audio",
                  kSirenNames[st.vehSirenMode],
                  [&] { features::SetVehicleSirenMode(st, (st.vehSirenMode + 1) % 3); },
                  [&](int d) { features::SetVehicleSirenMode(st, (st.vehSirenMode + d + 3) % 3); });
        static constexpr const char* kLightNames[3] = {"Normal", "Force On", "Force Off"};
        st.vehLightsMode = std::clamp(st.vehLightsMode, 0, 2);
        addChoice("Headlights", "Override vehicle headlights",
                  kLightNames[st.vehLightsMode],
                  [&] { features::SetVehicleLightsMode(st, (st.vehLightsMode + 1) % 3); },
                  [&](int d) { features::SetVehicleLightsMode(st, (st.vehLightsMode + d + 3) % 3); });
        addAction("Start Engine", "Force current vehicle engine on",
                  [&] { features::StartVehicleEngine(st); });
        addToggle("Lock Doors", "Lock current vehicle doors",
                  st.vehDoorsLocked, [&] {
                      st.vehDoorsLocked = !st.vehDoorsLocked;
                      if (!st.vehDoorsLocked) {
                          const Ped me = PLAYER::PLAYER_PED_ID();
                          const Vehicle car = me.valid() ? PED::GET_VEHICLE_PED_IS_USING(me, FALSE) : Vehicle{};
                          if (car.valid()) VEHICLE::SET_VEHICLE_DOORS_LOCKED(car, 1);
                      }
                  });
        addToggle("Silent Siren", "Nearby traffic yields as if siren is active", st.vehSirenTraffic,
                  [&] {
                      st.vehSirenTraffic = !st.vehSirenTraffic;
                      if (!st.vehSirenTraffic) {
                          const Ped me = PLAYER::PLAYER_PED_ID();
                          const Vehicle car = me.valid() ? PED::GET_VEHICLE_PED_IS_USING(me, FALSE) : Vehicle{};
                          if (car.valid()) vehicleSirenTraffic(car, FALSE);
                      }
                  });
        addAction("Open All Doors", "Open doors, hood, and trunk on current vehicle",
                  [&] { features::OpenAllDoors(st); });
        addAction("Shut All Doors", "Close all doors on current vehicle",
                  [&] { features::ShutAllDoors(st); });
        addAction("Roll Down Windows", "Roll down all vehicle windows",
                  [&] { features::ToggleVehicleWindows(st, true); });
        addAction("Roll Up Windows", "Roll up all vehicle windows",
                  [&] { features::ToggleVehicleWindows(st, false); });
        return rows;
    }

    if (st.subPage == SubPage::VehHandling) {
        addSection("PERFORMANCE & HANDLING TUNER");
        std::snprintf(buf, sizeof(buf), "%.1fx", st.vehEnginePower);
        addSlider("Engine Power", "Engine torque & top-speed multiplier (1.0x = stock)",
                  buf, (st.vehEnginePower - 1.0f) / 24.0f,
                  [&](int d) { st.vehEnginePower = std::clamp(st.vehEnginePower + d * 1.0f, 1.0f, 25.0f); });

        const auto& presets = catalog::HandlingPresets();
        st.vehHandlingPresetIdx = std::clamp(st.vehHandlingPresetIdx, 0, static_cast<int>(presets.size()) - 1);
        addChoice("Handling Preset", presets[static_cast<size_t>(st.vehHandlingPresetIdx)].desc,
                  presets[static_cast<size_t>(st.vehHandlingPresetIdx)].name,
                  [&] { features::ApplyHandlingPreset(st, st.vehHandlingPresetIdx); },
                  [&](int d) {
                      const int n = static_cast<int>(catalog::HandlingPresets().size());
                      st.vehHandlingPresetIdx = (st.vehHandlingPresetIdx + d + n) % n;
                      features::ApplyHandlingPreset(st, st.vehHandlingPresetIdx);
                  });

        std::snprintf(buf, sizeof(buf), "%.2f", st.vehGrip);
        addSlider("Tire Grip", "Traction multiplier for current vehicle",
                  buf, (st.vehGrip - 0.2f) / 3.8f,
                  [&](int d) {
                      st.vehGrip = std::clamp(st.vehGrip + d * 0.15f, 0.2f, 4.0f);
                      features::ApplyCustomHandling(st);
                  });
        std::snprintf(buf, sizeof(buf), "%.2f", st.vehBrake);
        addSlider("Brake Force", "Braking strength",
                  buf, (st.vehBrake - 0.1f) / 2.4f,
                  [&](int d) {
                      st.vehBrake = std::clamp(st.vehBrake + d * 0.1f, 0.1f, 2.5f);
                      features::ApplyCustomHandling(st);
                  });
        std::snprintf(buf, sizeof(buf), "%.1fx", st.vehBrakePowerMult);
        addSlider("Brake Power Boost", "Extra braking deceleration (1.0x stock - 5.0x instant)",
                  buf, (st.vehBrakePowerMult - 1.0f) / 4.0f,
                  [&](int d) { st.vehBrakePowerMult = std::clamp(st.vehBrakePowerMult + d * 0.5f, 1.0f, 5.0f); });
        std::snprintf(buf, sizeof(buf), "%.0f m/s", st.vehTopSpeedCap);
        addSlider("Top Speed Cap", "Physics speed cap (m/s)",
                  buf, (st.vehTopSpeedCap - 40.0f) / 260.0f,
                  [&](int d) {
                      st.vehTopSpeedCap = std::clamp(st.vehTopSpeedCap + d * 15.0f, 40.0f, 300.0f);
                      features::ApplyCustomHandling(st);
                  });
        std::snprintf(buf, sizeof(buf), "%.0f deg", st.vehSteerLock * (180.0f / 3.14159265f));
        addSlider("Steering Lock", "Maximum front wheel steering angle",
                  buf, (st.vehSteerLock - 0.35f) / 1.05f,
                  [&](int d) {
                      st.vehSteerLock = std::clamp(st.vehSteerLock + d * 0.06f, 0.35f, 1.40f);
                      features::ApplyCustomHandling(st);
                  });
        std::snprintf(buf, sizeof(buf), "%.0f%% F", st.vehTractionBias * 100.0f);
        addSlider("Traction Bias", "Front/rear grip balance (lower = tail-happy RWD)",
                  buf, (st.vehTractionBias - 0.10f) / 0.80f,
                  [&](int d) {
                      st.vehTractionBias = std::clamp(st.vehTractionBias + d * 0.05f, 0.10f, 0.90f);
                      features::ApplyCustomHandling(st);
                  });
        std::snprintf(buf, sizeof(buf), "%.2f r/s", st.vehTurnCap);
        addSlider("Turn Rate Cap", "Maximum yaw rotation rate (rad/s)",
                  buf, (st.vehTurnCap - 1.0f) / 14.0f,
                  [&](int d) {
                      st.vehTurnCap = std::clamp(st.vehTurnCap + d * 0.5f, 1.0f, 15.0f);
                      features::ApplyCustomHandling(st);
                  });
        std::snprintf(buf, sizeof(buf), "%.2f", st.vehLowSpeedTractionLoss);
        addSlider("Wheelspin Loss", "Low-speed traction loss (higher = easier burnouts/drifts)",
                  buf, (st.vehLowSpeedTractionLoss - 0.1f) / 4.9f,
                  [&](int d) {
                      st.vehLowSpeedTractionLoss = std::clamp(st.vehLowSpeedTractionLoss + d * 0.2f, 0.1f, 5.0f);
                      features::ApplyCustomHandling(st);
                  });
        std::snprintf(buf, sizeof(buf), "%.0f kg", st.vehWheelMass);
        addSlider("Wheel Mass", "Per-wheel rotational mass (lower = snappier launch)",
                  buf, (st.vehWheelMass - 5.0f) / 95.0f,
                  [&](int d) {
                      st.vehWheelMass = std::clamp(st.vehWheelMass + d * 5.0f, 5.0f, 100.0f);
                      features::ApplyCustomHandling(st);
                  });
        addToggle("Per-Model Handling Memory", "Auto-saves & restores custom handling per vehicle model",
                  st.usePerModelHandling, [&] { st.usePerModelHandling = !st.usePerModelHandling; bridge::SaveConfig(st); });
        addAction("Reset Stock Handling", "Restore factory physics & engine power",
                  [&] { features::ResetCurrentVehicleHandling(st); });
        return rows;
    }

    if (st.subPage == SubPage::WorldSandbox) {
        addSection("BOUNDED SANDBOX TOYS (0 US IDLE)");
        addToggle("Black Hole", "Pulls nearby peds & cars toward aim point (<=50m, cap 24)",
                  st.sandboxBlackHole, [&] {
                      st.sandboxBlackHole = !st.sandboxBlackHole;
                      if (st.sandboxBlackHole) st.sandboxVortex = false;
                  });
        addToggle("Vortex Tornado", "Swirling cyclone funnel around aim point (<=50m, cap 24)",
                  st.sandboxVortex, [&] {
                      st.sandboxVortex = !st.sandboxVortex;
                      if (st.sandboxVortex) st.sandboxBlackHole = false;
                  });
        addToggle("Repulsor Shield", "14m outward forcefield around player",
                  st.sandboxRepulsor, [&] { st.sandboxRepulsor = !st.sandboxRepulsor; });
        addToggle("Super Punch", "Melee hits launch nearby peds & vehicles",
                  st.sandboxSuperPunch, [&] { st.sandboxSuperPunch = !st.sandboxSuperPunch; });
        addToggle("Freeze Nearby Traffic", "Freezes cars within 55m (auto-unfreezes on disable/F8)",
                  st.sandboxFreezeTraffic, [&] { st.sandboxFreezeTraffic = !st.sandboxFreezeTraffic; });
        addToggle("Street Riot", "Nearby peds fight each other (leaves squad alone)",
                  st.sandboxStreetRiot, [&] {
                      st.sandboxStreetRiot = !st.sandboxStreetRiot;
                      if (st.sandboxStreetRiot) st.sandboxPedsFlee = false;
                  });
        addToggle("Peds Flee", "Nearby pedestrians panic and flee from you",
                  st.sandboxPedsFlee, [&] {
                      st.sandboxPedsFlee = !st.sandboxPedsFlee;
                      if (st.sandboxPedsFlee) st.sandboxStreetRiot = false;
                  });
        addAction("Shockwave Pulse", "One-shot radial blast launching nearby peds & vehicles",
                  [&] { sandbox::TriggerShockwavePulse(st); });
        addToggle("Ground Slam", "Landing from any fall or jump triggers a radial shockwave",
                  st.sandboxGroundSlam, [&] { st.sandboxGroundSlam = !st.sandboxGroundSlam; });
        addToggle("Gravity Inverter", "Nearby vehicles & peds gently float skyward",
                  st.sandboxGravityInvert, [&] { st.sandboxGravityInvert = !st.sandboxGravityInvert; });
        addToggle("Car Rain", "Drops vehicles from the sky safely within pool limits",
                  st.sandboxCarRain, [&] { st.sandboxCarRain = !st.sandboxCarRain; });
        addToggle("Fire Trail", "Leaves a trail of fire behind you while moving",
                  st.sandboxFireTrail, [&] { st.sandboxFireTrail = !st.sandboxFireTrail; });
        addToggle("Earthquake", "Camera tremor & physical jolt on nearby vehicles",
                  st.sandboxEarthquake, [&] { st.sandboxEarthquake = !st.sandboxEarthquake; });
        return rows;
    }

    if (st.subPage == SubPage::WorldAtmosphere) {
        addSection("LIVING WORLD & POLICE FIELDS");
        std::snprintf(buf, sizeof(buf), "%.1fx", st.trafficDensity);
        addSlider("Traffic Density", "Ambient vehicle traffic multiplier (0.0x - 2.0x)",
                  buf, st.trafficDensity / 2.0f,
                  [&](int d) { st.trafficDensity = std::clamp(st.trafficDensity + d * 0.2f, 0.0f, 2.0f); });
        std::snprintf(buf, sizeof(buf), "%.1fx", st.pedDensity);
        addSlider("Ped Density", "Ambient pedestrian multiplier (0.0x - 2.0x)",
                  buf, st.pedDensity / 2.0f,
                  [&](int d) { st.pedDensity = std::clamp(st.pedDensity + d * 0.2f, 0.0f, 2.0f); });
        addToggle("No Random Cops", "Disable ambient police patrols",
                  st.noRandomCops, [&] { st.noRandomCops = !st.noRandomCops; });
        addToggle("No Random Trains", "Disable ambient trains",
                  st.noRandomTrains, [&] { st.noRandomTrains = !st.noRandomTrains; });
        addToggle("No Random Boats", "Disable ambient boats",
                  st.noRandomBoats, [&] { st.noRandomBoats = !st.noRandomBoats; });
        addAction("Clear Police Heat", "Clears lingering post-wanted police.heat_tier",
                  [&] { sandbox::ClearPoliceHeat(st); });
        addAction("Wipe Police Description", "Clears police known face, clothing & vehicle flags",
                  [&] { sandbox::WipePoliceKnownLook(st); });
        if (!st.relationshipLoaded) sandbox::RefreshRelationshipValue(st);
        std::snprintf(buf, sizeof(buf), "%.0f / 100", st.relationshipValue);
        addSlider("Jason & Lucia Bond", "Live relationship.value field (0..100)",
                  buf, static_cast<float>(st.relationshipValue / 100.0),
                  [&](int d) { sandbox::SetRelationshipValue(st, st.relationshipValue + d * 5.0); });

        addSection("VISUAL STUDIO & ATMOSPHERE");
        addToggle("Night Vision", "Toggle native night vision", st.nightVision,
                  [&] {
                      st.nightVision = !st.nightVision;
                      _UNNAMED::SET_NIGHTVISION(st.nightVision ? TRUE : FALSE);
                  });
        addToggle("Thermal Vision", "Toggle native heat-signature vision (SET_SEETHROUGH)",
                  st.thermalVision, [&] { sandbox::SetThermalVision(st, !st.thermalVision); });
        std::snprintf(buf, sizeof(buf), st.rainOverrideActive ? "%.0f%%" : "Auto", st.rainIntensity * 100.0f);
        addSlider("Rain Intensity", "Override rain level (0% resets to natural)",
                  buf, st.rainIntensity,
                  [&](int d) {
                      const float nxt = std::clamp(st.rainIntensity + d * 0.10f, 0.0f, 1.0f);
                      sandbox::SetRainIntensity(st, nxt > 0.01f, nxt);
                  });
        std::snprintf(buf, sizeof(buf), st.windOverrideActive ? "%.1f" : "Auto", st.windSpeed);
        addSlider("Wind Speed", "Override wind speed (0 resets to natural)",
                  buf, st.windSpeed / 12.0f,
                  [&](int d) {
                      const float nxt = std::clamp(st.windSpeed + d * 1.0f, 0.0f, 12.0f);
                      sandbox::SetWindSpeed(st, nxt > 0.05f, nxt);
                  });
        std::snprintf(buf, sizeof(buf), st.wetnessOverrideActive ? "%.0f%%" : "Auto", st.wetnessLevel * 100.0f);
        addSlider("Ground Wetness", "Override puddle & road wetness",
                  buf, st.wetnessLevel,
                  [&](int d) {
                      const float nxt = std::clamp(st.wetnessLevel + d * 0.10f, 0.0f, 1.0f);
                      sandbox::SetWetnessLevel(st, nxt > 0.01f, nxt);
                  });
        std::snprintf(buf, sizeof(buf), st.waveOverrideActive ? "%.1fx" : "1.0x", st.waveHeightScale);
        addSlider("Ocean Wave Scale", "Calm or amplify ocean wave height (0.0x - 5.0x)",
                  buf, st.waveHeightScale / 5.0f,
                  [&](int d) {
                      const float nxt = std::clamp(st.waveHeightScale + d * 0.25f, 0.0f, 5.0f);
                      sandbox::SetWaveHeightScale(st, std::fabs(nxt - 1.0f) > 0.05f, nxt);
                  });
        const auto& looks = catalog::Timecycles();
        st.timecycleIdx = std::clamp(st.timecycleIdx, 0, static_cast<int>(looks.size()) - 1);
        addChoice("Screen Filter", "Timecycle look (resets on F8/unload)",
                  looks[static_cast<size_t>(st.timecycleIdx)].name,
                  [&] { features::ApplyTimecycleLook(st, st.timecycleIdx); },
                  [&](int d) {
                      const int n = static_cast<int>(catalog::Timecycles().size());
                      st.timecycleIdx = (st.timecycleIdx + d + n) % n;
                      features::ApplyTimecycleLook(st, st.timecycleIdx);
                  });
        addToggle("Custom Exposure", "Override scene EV exposure",
                  st.exposureActive, [&] { features::SetExposureOverride(st, !st.exposureActive, st.exposureValue); });
        std::snprintf(buf, sizeof(buf), "%+.2f EV", st.exposureValue);
        addSlider("Exposure", "Brightness offset (-4.0 to +4.0 EV)",
                  buf, (st.exposureValue + 4.0f) / 8.0f,
                  [&](int d) { features::SetExposureOverride(st, true, st.exposureValue + d * 0.25f); });
        addToggle("Custom Sunlight", "Override directional sunlight intensity",
                  st.sunlightActive, [&] { features::SetSunlightMult(st, !st.sunlightActive, st.sunlightMult); });
        std::snprintf(buf, sizeof(buf), "%.2fx", st.sunlightMult);
        addSlider("Sunlight Intensity", "Sun brightness multiplier (0.0x to 4.0x)",
                  buf, st.sunlightMult / 4.0f,
                  [&](int d) { features::SetSunlightMult(st, true, st.sunlightMult + d * 0.25f); });
        std::snprintf(buf, sizeof(buf), "%.0f%%", st.snowLevel * 100.0f);
        addSlider("Snow Coverage", "Ground snow depth via weather.snow_level",
                  buf, st.snowLevel,
                  [&](int d) {
                      const float nxt = std::clamp(st.snowLevel + d * 0.10f, 0.0f, 1.0f);
                      features::SetSnowLevel(st, nxt > 0.01f, nxt);
                  });
        return rows;
    }

    if (st.subPage == SubPage::DirectorHudBroadcaster) {
        addSection("NATIVE HUD BROADCASTER");
        addAction("Show Objective Banner", "Display native GTA VI mission objective banner",
                  [&] { hudObjective("VItch Director: Action!", 6000); });
        addAction("Show Subtitle Line", "Display native GTA VI bottom subtitle",
                  [&] { hudSubtitle("Scene capture rolling...", 5000); });
        addAction("Show Help Hint Box", "Display native GTA VI top-left hint box",
                  [&] { hudHint("VItch", "Use F9 for Clean Recording Mode.", 6.0f); });
        addAction("Clear HUD Objective", "Immediately clear active mission objective banner",
                  [&] { hudObjectiveClear(); });
        return rows;
    }

    if (st.subPage == SubPage::Diagnostics) {
        addSection("VICEHOOK RUNTIME DIAGNOSTICS");
        char layerBuf[128] = {};
        getLayerName(layerBuf, sizeof(layerBuf));
        addInfo("Runtime Layer", layerBuf[0] ? layerBuf : "Unknown");
        char buildBuf[64] = {};
        getGameBuildName(buildBuf, sizeof(buildBuf));
        addInfo("Game Build", buildBuf[0] ? buildBuf : "Unknown");
        std::snprintf(buf, sizeof(buf), "%d bound", getNativeCount());
        addInfo("Natives Bound", buf);
        std::snprintf(buf, sizeof(buf), "0x%06X", getHookVersion());
        addInfo("ViceHook Version", buf);
        addAction("Export Support Bundle (.zip)", "Writes ViceHook-support-*.zip beside ViceHook.dll",
                  [&] { features::ExportSupportBundle(st); });

        addSection("EXPORT CAPABILITY MATRIX");
        static constexpr const char* kProbeFeatures[] = {
            "spawnVehicle", "spawnPed", "spawnObject", "giveWeapon", "giveItem",
            "vehicleHandlingSet", "vehiclePlateSet", "addVehiclePart", "vehicleModFits",
            "pedWornKeys", "pedWornEquip", "pedBodySet", "pedBonesSet", "outfitApply",
            "weaponStatSet", "holdGameSaves", "holdPauseSave", "savesBackup",
            "raycast", "worldToScreen", "worldGetNear", "radioStationAdd",
            "audioPlayAt", "captureScreen", "gameFieldSet", "phoneScreenShow"
        };
        for (const char* fn : kProbeFeatures) {
            const int r = getHookFeature(fn);
            addInfo(fn, r == 1 ? "READY" : (r == 0 ? "UNAVAILABLE" : "N/A"));
        }
        return rows;
    }

    if (st.subPage == SubPage::HostedModPage) {
        mod_host::RefreshHostedModPagesIfDirty(st);
        const HostedModPageData* page = nullptr;
        for (const auto& p : st.hostedModPages) {
            if (p.pageId == st.activeHostedPageId) { page = &p; break; }
        }
        if (!page) {
            addInfo("Mod Page Closed", "Press Backspace to return to Mods & Lua");
            return rows;
        }
        addSection(page->title);
        const int pid = page->pageId;
        for (const auto& it : page->items) {
            const int idx = it.itemIdx;
            switch (it.kind) {
                case VH_ITEM_ACTION:
                    addAction(it.label, "Hosted ViceHook mod action",
                              [&st, pid, idx] { mod_host::UseHostedItem(st, pid, idx, 0); });
                    break;
                case VH_ITEM_TOGGLE: {
                    const int nextVal = it.value ? 0 : 1;
                    addToggle(it.label, "Hosted ViceHook mod toggle", it.value != 0,
                              [&st, pid, idx, nextVal] { mod_host::UseHostedItem(st, pid, idx, nextVal); });
                    break;
                }
                case VH_ITEM_CHOICE: {
                    const int optCount = static_cast<int>(it.options.size());
                    const std::string curTxt = (optCount > 0 && it.value >= 0 && it.value < optCount)
                                                   ? it.options[static_cast<size_t>(it.value)]
                                                   : std::to_string(it.value);
                    const int curVal = it.value;
                    addChoice(it.label, "Hosted ViceHook mod choice", curTxt,
                              [&st, pid, idx, curVal, optCount] {
                                  const int nv = optCount > 0 ? ((curVal + 1) % optCount) : (curVal + 1);
                                  mod_host::UseHostedItem(st, pid, idx, nv);
                              },
                              [&st, pid, idx, curVal, optCount](int d) {
                                  const int nv = optCount > 0 ? ((curVal + d + optCount) % optCount) : (curVal + d);
                                  mod_host::UseHostedItem(st, pid, idx, nv);
                              });
                    break;
                }
                case VH_ITEM_SLIDER: {
                    const int curVal = it.value;
                    const int mn = it.minVal;
                    const int mx = std::max(it.maxVal, mn + 1);
                    const int step = std::max(it.stepVal, 1);
                    const float norm = static_cast<float>(curVal - mn) / static_cast<float>(mx - mn);
                    addSlider(it.label, "Hosted ViceHook mod slider", std::to_string(curVal), norm,
                              [&st, pid, idx, curVal, mn, mx, step](int d) {
                                  const int nv = std::clamp(curVal + d * step, mn, mx);
                                  mod_host::UseHostedItem(st, pid, idx, nv);
                              });
                    break;
                }
                case VH_ITEM_LINK: {
                    const int targetPage = it.linkPage;
                    addSubmenu(it.label, "Open linked mod page", "Page",
                               [&st, targetPage] {
                                   st.activeHostedPageId = targetPage;
                                   st.selectedIndex = 0;
                                   st.scrollOffset = 0;
                               });
                    break;
                }
                default:
                    addInfo(it.label, "");
                    break;
            }
        }
        return rows;
    }

    if (st.subPage == SubPage::PluginProfiler) {
        addAction("Refresh Plugin Profiler", "Rescan loaded .asi plugins, frame times & set-aside status",
                  [&] { mod_host::RefreshPluginProfiler(st); });
        addSection("LOADED PLUGINS (" + std::to_string(st.pluginRows.size()) + ")");
        for (size_t i = 0; i < st.pluginRows.size(); ++i) {
            const auto& r = st.pluginRows[i];
            std::snprintf(buf, sizeof(buf), "%.2fms / %.2fms%s",
                          r.avgMs, r.peakMs, r.setAside ? " [ASIDE]" : "");
            if (r.setAside) {
                addAction(r.name + " (Re-Enable)",
                          "Set aside: " + r.asideWhy + " | Enter calls turnPluginOn",
                          [&st, i] { mod_host::ReenableSetAsidePlugin(st, i); }, true);
            } else {
                addInfo(r.name, buf);
            }
        }
        return rows;
    }

    if (st.subPage == SubPage::SaveBackupBrowser) {
        addAction("Create Backup Now", "Snapshot story saves via ViceHook savesBackup",
                  [&] { safety::TriggerSaveBackup(st); mod_host::RefreshSaveBackups(st); });
        addAction("Cancel Queued Restore", "Clears any pending save restore (savesCancel)",
                  [&] { mod_host::CancelQueuedSaveRestore(st); });
        addInfo("Backup Status", st.saveBackupSummary);
        addSection("VICEHOOK SAVE BACKUPS (" + std::to_string(st.saveBackupEntries.size()) + ")");
        if (st.saveBackupEntries.empty()) {
            addInfo("No Backups Listed", "Click Create Backup Now or check Safety");
        } else {
            for (size_t i = 0; i < st.saveBackupEntries.size(); ++i) {
                const auto& b = st.saveBackupEntries[i];
                const bool armed = (st.pendingRestoreId == b.id);
                addAction(armed ? ("CONFIRM RESTORE: " + b.id) : b.id,
                          armed ? "Press Enter AGAIN to queue restore for next launch" : b.summary,
                          [&st, i] { mod_host::QueueSaveBackupRestore(st, i); }, armed);
            }
        }
        return rows;
    }

    if (st.subPage == SubPage::KeybindConflicts) {
        addAction("Refresh Keybind Claims", "Read live inputClaimsText() across all mods",
                  [&] { mod_host::RefreshKeybindConflicts(st); });
        addAction("Check GitHub Updates (Opt-In)", "Runs ViceHook updatesCheck() and lists results",
                  [&] { mod_host::RefreshUpdates(st, true); });
        if (!st.updateStatusLines.empty()) {
            addSection("UPDATE CHECKER");
            for (const auto& u : st.updateStatusLines) addInfo(u, "");
        }
        addSection("ACTIVE KEYBIND CLAIMS (" + std::to_string(st.keybindConflictLines.size()) + ")");
        for (const auto& l : st.keybindConflictLines) addInfo(l, "");
        return rows;
    }

    if (st.subPage == SubPage::CustomHotkeys) {
        addSection("16 CUSTOM HOTKEY SLOTS (VItch.ini [hotkeys])");
        for (size_t i = 0; i < st.customHotkeys.size(); ++i) {
            const auto& slot = st.customHotkeys[i];
            std::snprintf(buf, sizeof(buf), "Slot %02zu: %s", i + 1, mod_host::HotkeyActionName(slot.actionIdx));
            addChoice(buf,
                      "Left/Right binds key (F1-F12/Num/Ins/Home/End) | Enter cycles action",
                      mod_host::VkShortName(slot.vk),
                      [&st, i] { mod_host::CycleSlotAction(st, i, 1); },
                      [&st, i](int d) { mod_host::CycleSlotVk(st, i, d); });
        }
        return rows;
    }

    if (st.subPage == SubPage::ConfigProfiles) {
        addSection("8 NAMED CONFIG PROFILES (VItch.ini)");
        for (int i = 0; i < 8; ++i) {
            char lbl[32];
            std::snprintf(lbl, sizeof(lbl), "Profile %d%s", i + 1, (st.activeProfileIdx == i) ? " [Active]" : "");
            addChoice(lbl, "Enter loads profile | Right saves current setup to this slot",
                      "Load / Save",
                      [&st, i] { mod_host::LoadConfigProfile(st, i); },
                      [&st, i](int d) {
                          if (d > 0) mod_host::SaveConfigProfile(st, i);
                          else mod_host::LoadConfigProfile(st, i);
                      });
        }
        return rows;
    }

    switch (st.activeTab) {
        case 0: {  // PLAYER
            addAction("Heal Player", "Restore health and stamina, clear blood and dirt",
                      [&] { features::HealAndRestorePlayer(st); });
            if (st.modelSwapped) {
                addAction("Restore Original Character", "Return to Jason/Lucia immediately",
                          [&] {
                              QueueAction("restore-lead", [] { garage_wardrobe::RestoreOriginalLead(State(), false); }, true);
                          }, true);
            }
            addToggle("God Mode", "Player takes no damage", st.godMode,
                      [&] { st.godMode = !st.godMode; });
            addToggle("Fast Health Regen", "Gradually regenerate missing health without full invincibility",
                      st.fastHealthRegen, [&] { st.fastHealthRegen = !st.fastHealthRegen; });
            addToggle("Infinite Stamina", "Stamina stays full", st.infiniteStamina,
                      [&] { st.infiniteStamina = !st.infiniteStamina; });
            addToggle("No Ragdoll", "Prevent falling over or ragdolling", st.noRagdoll,
                      [&] {
                          st.noRagdoll = !st.noRagdoll;
                          if (!st.noRagdoll) {
                              const Ped me = PLAYER::PLAYER_PED_ID();
                              if (me.valid()) PED::SET_PED_CAN_RAGDOLL(me, TRUE);
                          }
                      });
            addToggle("Always Clean", "Continuously clear blood and environmental dirt", st.alwaysCleanPlayer,
                      [&] { st.alwaysCleanPlayer = !st.alwaysCleanPlayer; });

            addSection("WANTED & POLICE");
            addAction("Clear Wanted Level", "Remove current wanted stars",
                      [&] { features::ClearWanted(st); });
            addAction("Add Wanted Star (+1)", "Increase wanted level by 1",
                      [&] { features::RaiseWanted(st); });
            addToggle("Never Wanted", "Prevent wanted level from increasing", st.neverWanted,
                      [&] {
                          st.neverWanted = !st.neverWanted;
                          if (!st.neverWanted) {
                              const Ped me = PLAYER::PLAYER_PED_ID();
                              if (me.valid()) MISC::VI_SET_WANTED_LEVEL_BLOCKED_BY_SCRIPT(me, FALSE);
                          }
                      });
            addToggle("Police Ignore Player", "Law enforcement ignores you", st.policeIgnore,
                      [&] {
                          st.policeIgnore = !st.policeIgnore;
                          if (!st.policeIgnore) {
                              const Ped me = PLAYER::PLAYER_PED_ID();
                              if (me.valid()) PLAYER::SET_POLICE_IGNORE_PLAYER(me, FALSE);
                          }
                      });
            addToggle("Everyone Ignore Player", "All NPCs and cops ignore you", st.everyoneIgnore,
                      [&] {
                          st.everyoneIgnore = !st.everyoneIgnore;
                          if (!st.everyoneIgnore) {
                              const Ped me = PLAYER::PLAYER_PED_ID();
                              if (me.valid()) PLAYER::SET_EVERYONE_IGNORE_PLAYER(me, FALSE);
                          }
                      });

            addSection("MOVEMENT & PHYSICS");
            addToggle("NoClip", "Fly freely (WASD / Space / Ctrl / Shift). Engages Save Guard",
                      st.noClip, [&] { features::ToggleNoClip(st, !st.noClip); }, true);
            std::snprintf(buf, sizeof(buf), "%.0f m/s", st.noClipSpeed);
            addSlider("NoClip Speed", "Flight speed", buf, (st.noClipSpeed - 5.0f) / 95.0f,
                      [&](int d) { st.noClipSpeed = std::clamp(st.noClipSpeed + d * 5.0f, 5.0f, 100.0f); });

            addToggle("Super Jump", "Boosted jump impulse on every jump", st.superJump,
                      [&] { st.superJump = !st.superJump; });
            std::snprintf(buf, sizeof(buf), "%.1fx", st.superJumpPower);
            addSlider("Jump Power", "Super Jump impulse multiplier", buf, (st.superJumpPower - 1.0f) / 4.0f,
                      [&](int d) { st.superJumpPower = std::clamp(st.superJumpPower + d * 0.5f, 1.0f, 5.0f); });

            std::snprintf(buf, sizeof(buf), "%.2fx", st.moveSpeedMult);
            addSlider("Move Speed", "On-foot speed multiplier (1.0x = normal)", buf,
                      (st.moveSpeedMult - 0.5f) / 2.5f,
                      [&](int d) {
                          st.moveSpeedMult = std::clamp(st.moveSpeedMult + d * 0.25f, 0.5f, 3.0f);
                          const Ped me = PLAYER::PLAYER_PED_ID();
                          if (me.valid()) PED::SET_PED_MOVE_RATE_OVERRIDE(me, st.moveSpeedMult);
                      });

            addToggle("Walk on Water", "Walk across calm water surfaces on foot (0 cost when off)",
                      st.walkOnWater, [&] { st.walkOnWater = !st.walkOnWater; });
            addAction("Launch Up", "Launch player skyward (enable God Mode first)",
                      [&] { features::LaunchPlayerUp(st); });
            addAction("Dash Forward", "Instant forward burst on foot",
                      [&] { features::TriggerDashBoost(st); });
            addToggle("Explosive Jump Landing", "Triggers shockwave blast when landing a Super Jump",
                      st.superJumpExplosiveLanding, [&] { st.superJumpExplosiveLanding = !st.superJumpExplosiveLanding; });
            addAction("Armour Vest (Refill)", "Refills player armour vital to max",
                      [&] { features::GiveArmourVest(st); });
            addAction("Fill Consumables", "Tops up Zombix, Adrenaline & consumables via giveItem",
                      [&] { features::FillConsumables(st); });
            addToggle("Infinite Consumables", "Auto-refills used consumables every 1.5s",
                      st.infiniteConsumables, [&] { st.infiniteConsumables = !st.infiniteConsumables; });
            addToggle("Phone Guard (Model Swap)", "Auto-restores Jason/Lucia before phone opens to prevent crash",
                      st.phoneGuardEnabled, [&] { st.phoneGuardEnabled = !st.phoneGuardEnabled; bridge::SaveConfig(st); });

            addSection("MODEL CHANGER, WARDROBE & BODY");
            std::snprintf(buf, sizeof(buf), "%zu", catalog::Peds().size());
            addSubmenu("Model Changer & Ped Spawner",
                       "Become any ped/animal or spawn NPCs (Save-Guarded)",
                       buf, [&] {
                           st.subPage = SubPage::PedClasses;
                           st.selectedIndex = 0;
                           st.scrollOffset = 0;
                       });
            if (st.modelSwapped) {
                addAction("Restore Original Character", "Return to Jason/Lucia",
                          [&] {
                              QueueAction("restore-lead", [] { garage_wardrobe::RestoreOriginalLead(State(), false); }, true);
                          }, true);
            }
            addSubmenu("Wardrobe & Persistent Outfits",
                       "Piece-by-piece clothing removal & persistent outfits in VItch.ini",
                       std::to_string(st.savedOutfitRecords.size()),
                       [&] {
                           garage_wardrobe::RefreshWornPieces(st);
                           st.subPage = SubPage::Wardrobe;
                           st.selectedIndex = 0;
                           st.scrollOffset = 0;
                       });
            addSubmenu("Live Body Sculptor",
                       "Tune every native pedBody proportion slider on your character",
                       st.bodyControls.empty() ? "Scan" : std::to_string(st.bodyControls.size()),
                       [&] {
                           if (garage_wardrobe::RefreshBodyControls(st)) {
                               st.subPage = SubPage::BodySculptor;
                               st.selectedIndex = 0;
                               st.scrollOffset = 0;
                           }
                       });

            addSection("LOOK, OUTFITS & CAMERA");
            addToggle("Invisible", "Hide player model. Engages Save Guard", st.invisible,
                      [&] { st.invisible = !st.invisible; }, true);
            addToggle("Big Head", "2x head bone scale (auto-reverts on F8/reload)",
                      st.bigHeadMode, [&] { features::ToggleBigHead(st, !st.bigHeadMode); });
            addChoice("Body Preset", "Shape build relative to baseline (Default restores original)",
                      BodyPresetName(st.bodyPresetIdx),
                      [&] { features::ApplyBodyPreset(st, st.bodyPresetIdx); },
                      [&](int d) {
                          st.bodyPresetIdx = (st.bodyPresetIdx + d + 4) % 4;
                          features::ApplyBodyPreset(st, st.bodyPresetIdx);
                      });

            for (int slot = 0; slot < 3; ++slot) {
                char lbl[32];
                std::snprintf(lbl, sizeof(lbl), "Outfit Slot %d", slot + 1);
                addChoice(lbl, "Enter applies saved outfit, Right saves current outfit",
                          st.savedOutfits[slot] ? "Saved" : "Empty",
                          [&st, slot] { features::ApplyOutfitSlot(st, slot); },
                          [&st, slot](int d) {
                              if (d > 0) features::SaveOutfitSlot(st, slot);
                              else features::ApplyOutfitSlot(st, slot);
                          });
            }

            const char* camModeTxt = (st.cameraViewLock == 0) ? "Third Person"
                                   : (st.cameraViewLock == 2) ? "First Person" : "Default";
            addChoice("Camera View", "Lock on-foot camera mode", camModeTxt,
                      [&] {
                          int next = (st.cameraViewLock == -1) ? 0 : (st.cameraViewLock == 0) ? 2 : -1;
                          features::SetCameraViewLock(st, next);
                      },
                      [&](int d) {
                          static constexpr int kModes[3] = {-1, 0, 2};
                          int idx = (st.cameraViewLock == 0) ? 1 : (st.cameraViewLock == 2) ? 2 : 0;
                          idx = (idx + d + 3) % 3;
                          features::SetCameraViewLock(st, kModes[idx]);
                      });

            addSection("FINANCES");
            addAction("Add Wallet Cash (+$5,000)", "Add $5,000 cash to current character wallet",
                      [&] { features::AddWalletCash(st, 5000); });
            addAction("Add Wallet Cash (+$50,000)", "Add $50,000 cash to current character wallet",
                      [&] { features::AddWalletCash(st, 50000); });
            addAction("Story Cash (+$250,000)", "Run story playercash transaction (+$250,000)",
                      [&] { features::AddStoryCash250k(st); });
            addAction("Deposit BuckMe (+$50,000)", "Deposit $50,000 directly into BuckMe Checking",
                      [&] { features::DepositCheckingCash(st, 50000); });
            addAction("Remove Wallet Cash (-$5,000)", "Subtract $5,000 from wallet (use F5: cash -amt for custom)",
                      [&] { features::RemoveWalletCash(st, 5000); });
            addAction("Remove Wallet Cash (-$50,000)", "Subtract $50,000 from wallet (never underflows below $0)",
                      [&] { features::RemoveWalletCash(st, 50000); });
            std::snprintf(buf, sizeof(buf), "Remove Mod-Added Cash ($%lld)",
                          static_cast<long long>(st.modAddedWallet));
            addAction(buf, "Removes ONLY cash added by VItch; keeps legitimately earned money intact",
                      [&] { features::RemoveModAddedMoney(st); }, true);
            break;
        }
        case 1: {  // VEHICLE
            const auto& vehs = catalog::Vehicles();
            std::snprintf(buf, sizeof(buf), "%zu", vehs.size());
            addSubmenu("Spawn Vehicle", "Browse all GTA VI vehicles & add-ons by class",
                       buf, [&] { st.menuLevel = MenuLevel::VehClasses; });
            if (!st.favoriteVehicleName.empty()) {
                addAction("Spawn Favorite (" + st.favoriteVehicleName + ")",
                          "Spawn your saved favorite vehicle",
                          [&] { features::SummonFavoriteVehicle(st); });
            }
            addSubmenu("Persistent Garage",
                       "Save & respawn customized vehicles with all parts, plate & handling",
                       std::to_string(st.garage.size()),
                       [&] {
                           st.subPage = SubPage::VehGarage;
                           st.selectedIndex = 0;
                           st.scrollOffset = 0;
                       });
            addToggle("Enter on Spawn", "Warp into driver seat when spawning a vehicle",
                      st.vehSpawnInside, [&] {
                          st.vehSpawnInside = !st.vehSpawnInside;
                          bridge::SaveConfig(st);
                      });
            addToggle("Despawn Previous", "Automatically remove last spawned vehicle on new spawn",
                      st.vehDespawnPrev, [&] {
                          st.vehDespawnPrev = !st.vehDespawnPrev;
                          bridge::SaveConfig(st);
                      });
            addToggle("Spawn Bulletproof & Fueled", "Newly spawned vehicles get bulletproof tyres & 100% fuel",
                      st.vehUpgradeOnSpawn, [&] {
                          st.vehUpgradeOnSpawn = !st.vehUpgradeOnSpawn;
                          bridge::SaveConfig(st);
                      });

            addSection("MOD SHOP, PAINT & TUNING");
            addSubmenu("Mod Shop (Live Parts)", "Inspect and fit compatible parts for your current vehicle",
                       st.modShopParts.empty() ? "Scan" : std::to_string(st.modShopParts.size()),
                       [&] {
                           if (features::RefreshModShopForCurrentVehicle(st)) {
                               st.vehPartIndex = 0;
                               st.vehPartScroll = 0;
                               st.menuLevel = MenuLevel::VehParts;
                           }
                       });
            addAction("Full Performance Upgrade", "Equips highest-tier compatible performance parts + repairs",
                      [&] { features::FullUpgradeCurrentVehicle(st); });
            addSubmenu("Paint, Plate & Cabin",
                       "5-slot paint, plates, armour/siren kits, headlights, doors & windows",
                       "Slot " + std::to_string(st.vehPaintSlot),
                       [&] {
                           st.subPage = SubPage::VehPaintCabin;
                           st.selectedIndex = 0;
                           st.scrollOffset = 0;
                       });
            addSubmenu("Performance & Handling Tuner",
                       "Engine power, presets, grip, brakes, steering, drift & per-model memory",
                       catalog::HandlingPresets()[std::clamp(st.vehHandlingPresetIdx, 0, static_cast<int>(catalog::HandlingPresets().size()) - 1)].name,
                       [&] {
                           st.subPage = SubPage::VehHandling;
                           st.selectedIndex = 0;
                           st.scrollOffset = 0;
                       });
            addSubmenu("Multi-Station Radio & 3D Boombox",
                       "Custom radio wheel stations, 3D spatial car/world boombox & Phone Comms",
                       st.boomboxHandle > 0 ? "Playing" : std::to_string(st.radioStations.size()),
                       [&] {
                           media_phone::RefreshPhoneComms(st);
                           st.subPage = SubPage::MediaRadio;
                           st.selectedIndex = 0;
                           st.scrollOffset = 0;
                       });

            addSection("QUICK ACTIONS & AUTO-DRIVE");
            addAction("Repair & Clean", "Fix all damage and wash off dirt",
                      [&] { features::RepairAndCleanCurrentVehicle(st); });
            addAction("Flip Upright", "Set vehicle back onto all wheels",
                      [&] { features::FlipCurrentVehicle(st); });
            addAction("Speed Boost (+25 m/s)", "Instant forward velocity push",
                      [&] { features::BoostCurrentVehicle(st, 25.0f); });
            addAction("Instant Stop", "Full dead-stop brake immediately",
                      [&] { features::InstantStopVehicle(st); });
            addAction("Refuel Vehicle (100%)", "Top up current vehicle fuel tank immediately",
                      [&] { features::RefuelCurrentVehicle(st); });
            addAction("Unlock & Hotwire (No Key)", "Unlock & start current or nearest vehicle within 10m",
                      [&] { features::UnlockCurrentVehicle(st); });
            addAction("Ejector Seat", "Launch driver skyward out of the vehicle",
                      [&] { features::TriggerEjectorSeat(st); });
            std::snprintf(buf, sizeof(buf), "%.0f km/h", st.vehAutoDriveSpeedKmh);
            addSlider("Auto-Drive Speed", "Target cruise speed (30-200 km/h; WASD/stick takes over)",
                      buf, (st.vehAutoDriveSpeedKmh - 30.0f) / 170.0f,
                      [&](int d) {
                          st.vehAutoDriveSpeedKmh = std::clamp(st.vehAutoDriveSpeedKmh + d * 10.0f, 30.0f, 200.0f);
                          bridge::SaveConfig(st);
                      });
            addChoice("Auto-Drive Style", "Driving style for Auto-Drive to Waypoint",
                      AutoDriveStyleName(st.vehAutoDriveStyleIdx),
                      [&] { st.vehAutoDriveStyleIdx = (st.vehAutoDriveStyleIdx + 1) % 3; },
                      [&](int d) { st.vehAutoDriveStyleIdx = (st.vehAutoDriveStyleIdx + d + 3) % 3; });
            addAction(st.vehAutoDriveActive ? "Stop Auto-Drive" : "Auto-Drive to Waypoint",
                      "AI drives your vehicle to the active map waypoint",
                      [&] {
                          if (st.vehAutoDriveActive) features::StopAutoDrive(st);
                          else features::StartAutoDriveToWaypoint(st);
                      });
            addAction(st.vehAutoCruise ? "Stop Auto-Cruise" : "Auto-Cruise (Free Roam)",
                      "AI cruises around Leonida obeying traffic",
                      [&] {
                          if (st.vehAutoCruise) features::StopAutoDrive(st);
                          else features::StartAutoCruise(st);
                      });

            addSection("PROTECTION & STUNTS");
            addToggle("Vehicle God Mode", "Current vehicle takes no damage", st.vehGodMode,
                      [&] { st.vehGodMode = !st.vehGodMode; });
            addToggle("Smart Auto-Repair", "Repairs only when damaged (GTA VI 0-1 scale + impact check)",
                      st.vehAutoRepair, [&] { st.vehAutoRepair = !st.vehAutoRepair; });
            addToggle("Always Clean Vehicle", "Keeps dirt, mud & decals washed off continuously",
                      st.vehAlwaysClean, [&] { st.vehAlwaysClean = !st.vehAlwaysClean; });
            addToggle("Infinite Fuel", "Keeps vehicle fuel tank pinned at 100%",
                      st.vehInfiniteFuel, [&] { st.vehInfiniteFuel = !st.vehInfiniteFuel; });
            addToggle("Seatbelt", "Prevent being ejected from vehicles or bikes", st.vehSeatbelt,
                      [&] { st.vehSeatbelt = !st.vehSeatbelt; });
            addToggle("Bulletproof Tires", "Tires cannot burst", st.vehNoBurstTyres,
                      [&] { st.vehNoBurstTyres = !st.vehNoBurstTyres; });
            addToggle("Nitrous Boost (Shift / RB)", "Hold Shift or RB for smooth nitrous burst with recharge gauge",
                      st.vehNitrousEnabled, [&] { st.vehNitrousEnabled = !st.vehNitrousEnabled; });
            addToggle("Horn Boost (E / L3)", "Hold horn while driving to accelerate",
                      st.vehHornBoost, [&] { st.vehHornBoost = !st.vehHornBoost; });
            addToggle("Vehicle Jump (Space / X)", "Press jump while on all wheels to hop",
                      st.vehJump, [&] { st.vehJump = !st.vehJump; });
            addToggle("Auto-Flip", "Automatically upright vehicle if flipped",
                      st.vehAutoFlip, [&] { st.vehAutoFlip = !st.vehAutoFlip; });
            addToggle("Low Gravity", "Disable gravity on current vehicle",
                      st.vehLowGravity, [&] { st.vehLowGravity = !st.vehLowGravity; });
            addToggle("Vehicle Fly Mode", "Fly any vehicle toward camera (WASD/Space/Ctrl). Engages Save Guard",
                      st.vehFlyMode, [&] { st.vehFlyMode = !st.vehFlyMode; }, true);
            std::snprintf(buf, sizeof(buf), "%.0f m/s", st.vehFlySpeed);
            addSlider("Vehicle Fly Speed", "Flight cruise speed", buf,
                      (st.vehFlySpeed - 10.0f) / 110.0f,
                      [&](int d) { st.vehFlySpeed = std::clamp(st.vehFlySpeed + d * 5.0f, 10.0f, 120.0f); });

            addSection("CLEANUP");
            addAction("Delete Current / Nearby Vehicle", "Delete the vehicle you're in or within 8m",
                      [&] { features::DeleteCurrentVehicle(st); });
            addAction("Delete All Spawned Vehicles", "Delete every vehicle spawned by VItch",
                      [&] { features::ReleaseVItchEntities(st, true); });
            break;
        }
        case 2: {  // ARSENAL
            const auto& weps = catalog::Weapons();
            std::snprintf(buf, sizeof(buf), "%zu", weps.size());
            addSubmenu("Give Weapon", "Browse all 117 GTA VI weapons by category",
                       buf, [&] { st.menuLevel = MenuLevel::WepClasses; });
            addSubmenu("Loadout Vault & Presets",
                       "Save/load up to 20 custom weapon kits + 4 tactical presets",
                       std::to_string(st.savedLoadouts.size()),
                       [&] {
                           st.subPage = SubPage::LoadoutVault;
                           st.selectedIndex = 0;
                           st.scrollOffset = 0;
                       });
            addSubmenu("Weapon Stat & Ammo Lab",
                       "Tune spread, recoil bloom, recovery & exact mag/reserve ammo",
                       st.statLabLoaded ? "Live" : "Scan",
                       [&] {
                           features::RefreshWeaponStatLab(st);
                           st.subPage = SubPage::WeaponStatLab;
                           st.selectedIndex = 0;
                           st.scrollOffset = 0;
                       });
            addAction("Give All Combat Weapons", "Equip every verified firearm, launcher, and melee weapon",
                      [&] { features::GiveAllCombatWeapons(st); });
            addAction("Refill Ammo", "Refill clip and reserve ammo for equipped weapons",
                      [&] { features::RefillAllAmmo(st); });
            addAction("Remove All Ammo", "Empty magazine & reserve ammo on carried firearms",
                      [&] { features::RemoveAllAmmo(st); });

            addSection("10-MODE TACTICAL GUN LAB & AIM ASSIST");
            addChoice("Tactical Gun Mode",
                      "Normal, Explosive, Teleport, Delete, Push, Freeze, Ignite, Gravity, Vehicle, Ragdoll",
                      features::GunModeName(st.gunMode),
                      [&] {
                          int m = (static_cast<int>(st.gunMode) + 1) % static_cast<int>(GunMode::Count);
                          st.gunMode = static_cast<GunMode>(m);
                      },
                      [&](int d) {
                          const int n = static_cast<int>(GunMode::Count);
                          int m = (static_cast<int>(st.gunMode) + d + n) % n;
                          st.gunMode = static_cast<GunMode>(m);
                      });
            addToggle("Aim Assist (Soft Lock)", "Redirects aimed shots to nearest target inside FOV circle",
                      st.aimAssistEnabled, [&] { st.aimAssistEnabled = !st.aimAssistEnabled; });
            static constexpr const char* kAaFilters[3] = {"Hostiles Only", "Hostiles & Police", "All Peds"};
            st.aimAssistFilter = std::clamp(st.aimAssistFilter, 0, 2);
            addChoice("Aim Assist Target", "Which peds Aim Assist can target (never squad/passengers)",
                      kAaFilters[st.aimAssistFilter],
                      [&] { st.aimAssistFilter = (st.aimAssistFilter + 1) % 3; },
                      [&](int d) { st.aimAssistFilter = (st.aimAssistFilter + d + 3) % 3; });
            addToggle("Aim Assist Headshot", "Target head bone (OFF = chest)",
                      st.aimAssistHeadshot, [&] { st.aimAssistHeadshot = !st.aimAssistHeadshot; });
            addToggle("Draw Aim Assist FOV", "Show subtle FOV ring on overlay while Aim Assist is on",
                      st.aimAssistDrawFov, [&] { st.aimAssistDrawFov = !st.aimAssistDrawFov; });
            addToggle("One-Shot Kill (Aimed)", "Any ped hit by your shot drops immediately",
                      st.oneShotKill, [&] { st.oneShotKill = !st.oneShotKill; });
            addToggle("Infinite Ammo", "Never run out of reserve ammo", st.infiniteAmmo,
                      [&] { st.infiniteAmmo = !st.infiniteAmmo; });
            addToggle("No Reload", "Infinite magazine clip", st.infiniteClip,
                      [&] { st.infiniteClip = !st.infiniteClip; });
            addToggle("No Recoil & Laser Spread", "Zero spread and recoil (reverts on F8/unload)",
                      st.zeroRecoil, [&] { features::ApplyWeaponRecoilToggle(st, !st.zeroRecoil); });
            break;
        }
        case 3: {  // WORLD
            const int curH = CLOCK::GET_CLOCK_HOURS();
            const int curM = CLOCK::GET_CLOCK_MINUTES();
            st.telemetry.clockHour = curH;
            st.telemetry.clockMinute = curM;
            std::snprintf(buf, sizeof(buf), "%02d:%02d", curH, curM);
            addChoice("Time (-/+ 1h)", "Step in-game time by 1 hour", buf,
                      [&] { features::AdvanceTimeHours(st, 1); },
                      [&](int d) { features::AdvanceTimeHours(st, d); });
            addAction("Golden Sunset (18:30)", "Set clock to Leonida sunset",
                      [&] { features::SetTimeOfDay(st, 18, 30); });
            addAction("High Noon (12:00)", "Set clock to midday",
                      [&] { features::SetTimeOfDay(st, 12, 0); });
            addAction("Midnight (00:00)", "Set clock to midnight",
                      [&] { features::SetTimeOfDay(st, 0, 0); });
            addToggle("Freeze Clock", "Pause in-game time progression", st.freezeClock,
                      [&] {
                          st.freezeClock = !st.freezeClock;
                          if (st.freezeClock) {
                              st.followPcClock = false;
                              st.frozenHour = st.telemetry.clockHour;
                              st.frozenMinute = st.telemetry.clockMinute;
                          } else {
                              CLOCK::PAUSE_CLOCK(FALSE, FALSE);
                          }
                      });
            addToggle("Follow Real PC Clock", "Sync Leonida time to your local PC clock (1 Hz)",
                      st.followPcClock, [&] {
                          st.followPcClock = !st.followPcClock;
                          if (st.followPcClock) {
                              st.freezeClock = false;
                              CLOCK::PAUSE_CLOCK(FALSE, FALSE);
                          }
                      });

            addSection("SANDBOX, ATMOSPHERE & LIVING WORLD");
            {
                const int activeToys =
                    (st.sandboxBlackHole ? 1 : 0) + (st.sandboxVortex ? 1 : 0) +
                    (st.sandboxRepulsor ? 1 : 0) + (st.sandboxSuperPunch ? 1 : 0) +
                    (st.sandboxFreezeTraffic ? 1 : 0) + (st.sandboxStreetRiot ? 1 : 0) +
                    (st.sandboxPedsFlee ? 1 : 0) + (st.sandboxGroundSlam ? 1 : 0) +
                    (st.sandboxGravityInvert ? 1 : 0) + (st.sandboxCarRain ? 1 : 0) +
                    (st.sandboxFireTrail ? 1 : 0) + (st.sandboxEarthquake ? 1 : 0);
                addSubmenu("Sandbox Chaos Toys",
                           "Black hole, vortex, repulsor, super punch, car rain & 13 bounded toys",
                           activeToys > 0 ? (std::to_string(activeToys) + " ON") : "13 Toys",
                           [&] {
                               st.subPage = SubPage::WorldSandbox;
                               st.selectedIndex = 0;
                               st.scrollOffset = 0;
                           });
            }
            addSubmenu("Atmosphere & Living World",
                       "Traffic/ped density, rain/wind/wetness/waves, snow, optics & timecycles",
                       st.timecycleIdx > 0 ? catalog::Timecycles()[static_cast<size_t>(std::clamp(st.timecycleIdx, 0, static_cast<int>(catalog::Timecycles().size()) - 1))].name : "Studio",
                       [&] {
                           st.subPage = SubPage::WorldAtmosphere;
                           st.selectedIndex = 0;
                           st.scrollOffset = 0;
                       });

            addSection("WEATHER & PHYSICS");
            const auto& weathers = catalog::Weathers();
            st.selectedWeatherIdx = std::clamp(st.selectedWeatherIdx, 0, static_cast<int>(weathers.size()) - 1);
            addChoice("Weather", "Left/Right selects weather, Enter locks it",
                      weathers[static_cast<size_t>(st.selectedWeatherIdx)].name,
                      [&] { features::ApplyWeather(st, st.selectedWeatherIdx, true); },
                      [&](int d) {
                          const int n = static_cast<int>(catalog::Weathers().size());
                          st.selectedWeatherIdx = (st.selectedWeatherIdx + d + n) % n;
                          features::ApplyWeather(st, st.selectedWeatherIdx, true);
                      });
            addAction("Reset Dynamic Weather", "Return to natural weather cycle",
                      [&] { features::ClearWeatherOverride(st); });
            addAction("Lightning Flash", "Trigger an instant lightning strike",
                      [&] { features::TriggerLightning(st); });

            std::snprintf(buf, sizeof(buf), "%.2fx", st.timeScale);
            addSlider("Game Speed", "Slow motion (0.1x) to normal (1.0x)",
                      buf, (st.timeScale - 0.1f) / 0.9f,
                      [&](int d) {
                          st.timeScale = std::clamp(st.timeScale + d * 0.1f, 0.1f, 1.0f);
                          MISC::SET_TIME_SCALE(st.timeScale);
                      });

            addAction("Clear Area (120m)", "Clear debris, projectiles, and fallen peds around you",
                      [&] { features::ClearAreaChaos(st); });
            addSubmenu("Clear Area (Filtered)", "Selectively clear vehicles, peds, or hostiles by radius",
                       std::to_string(static_cast<int>(st.clearAreaRadius)) + "m",
                       [&] {
                           st.subPage = SubPage::ClearArea;
                           st.selectedIndex = 0;
                           st.scrollOffset = 0;
                       });
            addToggle("Random Weather Cycle", "Smoothly shifts weather every N minutes",
                      st.randomWeatherEnabled, [&] { st.randomWeatherEnabled = !st.randomWeatherEnabled; });
            addToggle("Auto-Skip Cutscenes", "Automatically holds skip input during active cutscenes",
                      st.skipCutscenes, [&] { st.skipCutscenes = !st.skipCutscenes; });
            addAction("Clear Dead Peds", "Remove nearby fallen peds",
                      [&] { features::ClearNearbyDeadPeds(st); });
            break;
        }
        case 4: {  // TELEPORT
            const auto& lms = catalog::Landmarks();
            std::snprintf(buf, sizeof(buf), "%zu", lms.size());
            addSubmenu("Landmarks", "Browse verified Vice City & Leonida locations",
                       buf, [&] { st.menuLevel = MenuLevel::Landmarks; });
            addAction("Teleport to Waypoint", "Move to active map waypoint (auto-saves undo point)",
                      [&] { features::TeleportToWaypoint(st); });
            addAction("Teleport to Nearest Car", "Enter or warp to closest vehicle within 150m",
                      [&] { features::WarpToNearestVehicle(st); });
            addAction("Undo Last Teleport", "Return to your previous coordinates",
                      [&] { features::UndoLastWarp(st); });

            addSection("NUDGE & MAP PINS");
            addAction("Blink Forward (+12m)", "Teleport 12m ahead",
                      [&] { features::TeleportForward(st, 12.0f); });
            addAction("Blink Up (+6m)", "Teleport 6m upward",
                      [&] { features::TeleportUp(st, 6.0f); });
            addAction("Drop Map Pin", "Add custom marker at your current spot",
                      [&] { features::DropMapPin(st); });
            addAction("Clear Map Pins", "Remove all VItch map markers",
                      [&] { features::ClearMapPins(st); });
            addAction("Save Location Bookmark", "Save current coordinates to VItch.ini",
                      [&] { features::SaveCurrentBookmark(st); });

            if (!st.bookmarks.empty()) {
                addSection("SAVED BOOKMARKS");
                for (size_t i = 0; i < st.bookmarks.size(); ++i) {
                    const auto& bm = st.bookmarks[i];
                    std::snprintf(buf, sizeof(buf), "%.0f, %.0f, %.0f", bm.x, bm.y, bm.z);
                    addChoice(bm.name, "Enter teleports here, Left deletes bookmark", buf,
                              [&st, i] {
                                  if (i < st.bookmarks.size()) {
                                      const auto b = st.bookmarks[i];
                                      features::SafeTeleportTo(st, Vector3{b.x, b.y, b.z, 0.0f},
                                                               b.heading, false, b.name.c_str());
                                  }
                              },
                              [&st, i](int d) {
                                  if (d < 0) features::DeleteBookmark(st, static_cast<int>(i));
                              });
                }
            }
            break;
        }
        case 5: {  // SPOONER & PROPS
            addToggle("Interactive Spooner Cam",
                      "Free-cam with crosshair: LMB/A grab & drag ANY world entity, Wheel dist, G ground, F unfreeze, X del",
                      st.spoonerCamActive, [&] { spooner::ToggleSpoonerCam(st, !st.spoonerCamActive); }, true);
            addSubmenu("Spawn Curated Prop",
                       "50+ categorized props (barricades, ramps, lights, furniture, beach, industrial, audio)",
                       std::to_string(spooner::CuratedProps().size()),
                       [&] {
                           st.subPage = SubPage::SpoonerProps;
                           st.selectedIndex = 0;
                           st.scrollOffset = 0;
                       });
            addAction("Snap Selected Prop to Ground", "Drop selected prop flush onto terrain",
                      [&] { spooner::SnapSelectedToGround(st); });
            addSubmenu("Edit Selected Prop & Attach",
                       "Precision XYZ move/rotate, level, freeze, clone & vehicle/ped attach",
                       std::to_string(st.spoonerProps.size()),
                       [&] {
                           st.subPage = SubPage::SpoonerEditor;
                           st.selectedIndex = 0;
                           st.scrollOffset = 0;
                       });
            addSubmenu("Save / Load Scene Sets (.vscene)",
                       "Save and reload prop scenes from mods\\VItch\\scenes\\",
                       std::to_string(st.spoonerSceneFiles.size()),
                       [&] {
                           spooner::RefreshSceneList(st);
                           st.subPage = SubPage::SpoonerScenes;
                           st.selectedIndex = 0;
                           st.scrollOffset = 0;
                       });
            addToggle("3D XYZ Axis Gizmo", "Draw lightweight XYZ axis lines on selected prop while editing",
                      st.spoonerDrawGizmo, [&] { st.spoonerDrawGizmo = !st.spoonerDrawGizmo; });
            addSection("QUICK CLEANUP");
            addAction("Undo Last Prop", "Delete the most recently spawned prop",
                      [&] { spooner::UndoLastProp(st); });
            addAction("Clear All Spooner Props", "Detach and delete all VItch Spooner props",
                      [&] { spooner::ClearAllProps(st, true); }, true);
            break;
        }
        case 6: {  // DIRECTOR & POSE STUDIO
            addSubmenu("Keyframe Dolly & Orbit Cam",
                       "Record up to 16 keyframes for smooth spline camera flight + Orbit Cam",
                       std::to_string(st.dollyKeyframes.size()) + " KF",
                       [&] {
                           st.subPage = SubPage::DirectorDolly;
                           st.selectedIndex = 0;
                           st.scrollOffset = 0;
                       });
            addSubmenu("Multi-Bone Pose Studio",
                       "Atomic pedBonesSet Photo Mode poses & live 12-bone sliders",
                       st.poseActive ? "Active" : "12 Bones",
                       [&] {
                           st.subPage = SubPage::PoseStudio;
                           st.selectedIndex = 0;
                           st.scrollOffset = 0;
                       });
            addSubmenu("Scenarios & .zas AnimScenes",
                       "Play on-foot scenarios and native .zas AnimScenes",
                       std::to_string(director::CuratedScenarios().size() + director::CuratedAnimScenes().size()),
                       [&] {
                           st.subPage = SubPage::DirectorScenarios;
                           st.selectedIndex = 0;
                           st.scrollOffset = 0;
                       });
            addSubmenu("Native HUD Broadcaster",
                       "Display native GTA VI objectives, subtitles & help hint banners",
                       "4 Tools",
                       [&] {
                           st.subPage = SubPage::DirectorHudBroadcaster;
                           st.selectedIndex = 0;
                           st.scrollOffset = 0;
                       });
            addSection("FREECAM & CAPTURE");
            addToggle("Ghost Observer", "One-click Director Mode: Freecam + Invisible + Freeze + Ignored",
                      st.ghostObserver, [&] { features::ToggleGhostObserver(st, !st.ghostObserver); }, true);
            addToggle("Freecam", "Free-fly camera (WASD/Arrows or Pad). Engages Save Guard",
                      st.freecamActive, [&] { features::ToggleFreecam(st, !st.freecamActive); }, true);
            addAction("Teleport to Freecam", "Exit Freecam and move player to camera position",
                      [&] { features::TeleportPlayerToFreecam(st); });
            addAction("Take Clean Screenshot", "Save overlay-free game PNG beside ViceHook.dll",
                      [&] { features::CaptureCleanScreenshot(st); });
            addToggle("Clean Recording Mode (F9)", "Hide all VItch menus & HUDs for OBS capture",
                      st.cleanRecordingMode, [&] { st.cleanRecordingMode = !st.cleanRecordingMode; });

            std::snprintf(buf, sizeof(buf), "%.0f m/s", st.freecamSpeed);
            addSlider("Freecam Speed", "Camera flight speed", buf, (st.freecamSpeed - 2.0f) / 78.0f,
                      [&](int d) { st.freecamSpeed = std::clamp(st.freecamSpeed + d * 4.0f, 2.0f, 80.0f); });

            std::snprintf(buf, sizeof(buf), "%.0f deg", st.freecamFov);
            addSlider("Freecam FOV", "Field of view (25..110 deg)", buf, (st.freecamFov - 25.0f) / 85.0f,
                      [&](int d) { st.freecamFov = std::clamp(st.freecamFov + d * 5.0f, 25.0f, 110.0f); });

            addSection("ESP & AIM INSPECTOR");
            addToggle("Vehicle ESP", "Show distance & speed markers on nearby vehicles",
                      st.espVehicles, [&] { st.espVehicles = !st.espVehicles; });
            addToggle("Ped ESP", "Show distance & health markers on nearby peds",
                      st.espPeds, [&] { st.espPeds = !st.espPeds; });
            std::snprintf(buf, sizeof(buf), "%.0f m", st.espRange);
            addSlider("ESP Range", "Entity scan radius (40..250m)",
                      buf, (st.espRange - 40.0f) / 210.0f,
                      [&](int d) { st.espRange = std::clamp(st.espRange + d * 15.0f, 40.0f, 250.0f); });

            addToggle("Aim Inspector", "Live laser readout for aimed entities & surfaces",
                      st.showCrosshairInspector, [&] { st.showCrosshairInspector = !st.showCrosshairInspector; });
            addAction("Teleport to Aim Point", "Warp to the aimed surface",
                      [&] { features::InspectorTeleportToHit(st); });
            addAction("Clone Aimed NPC Outfit", "Copy aimed NPC's outfit onto your character",
                      [&] { features::InspectorCloneOutfit(st); });
            addAction("Enter Aimed Vehicle", "Warp directly into the aimed vehicle's driver seat",
                      [&] { features::InspectorEnterHitVehicle(st); });
            addAction("Repair Aimed Vehicle", "Fix the vehicle under the crosshair",
                      [&] { features::InspectorFixHitVehicle(st); });
            addAction("Launch Aimed Entity", "Apply upward impulse to aimed vehicle or ped",
                      [&] { features::InspectorLaunchHit(st); });
            addAction("Delete Aimed (VItch Only)", "Story-safe: only deletes entities tagged by VItch",
                      [&] { features::InspectorDeleteHitIfOwned(st); });
            break;
        }
        case 7: {  // SQUAD & NPC CONTROLLER
            addSubmenu("Dual Aim + Nearest NPC Controller",
                       "Inspect & control aimed or nearest NPC/vehicle within 25m (shows mod owner badge)",
                       st.npcTarget.valid() ? "Locked" : "Scan",
                       [&] {
                           features::ResolveNpcControllerTarget(st);
                           st.subPage = SubPage::NpcController;
                           st.selectedIndex = 0;
                           st.scrollOffset = 0;
                       });

            addSection("ARMED ESCORT CONVOY");
            std::snprintf(buf, sizeof(buf), "Deploy Armed Escort Vehicle (%zu / 3)", st.escortVehicles.size());
            addAction(buf, "Spawns an armed bodyguard driver in your favorite vehicle to escort you",
                      [&] { features::SpawnEscortConvoy(st); });
            addAction("Delete Escort Vehicles", "Delete all VItch escort convoy vehicles",
                      [&] { features::DismissEscortConvoy(st, true); });

            addSection("FOOT BODYGUARDS");
            const auto& peds = catalog::SquadPeds();
            if (!peds.empty()) {
                st.selectedSquadModelIdx = std::clamp(st.selectedSquadModelIdx, 0, static_cast<int>(peds.size()) - 1);
                addChoice("Guard Model", "Left/Right picks model, Enter deploys bodyguard",
                          peds[static_cast<size_t>(st.selectedSquadModelIdx)].name,
                          [&] { features::SpawnBodyguard(st); },
                          [&](int d) {
                              const int n = static_cast<int>(catalog::SquadPeds().size());
                              st.selectedSquadModelIdx = (st.selectedSquadModelIdx + d + n) % n;
                          });
            }
            const auto& sw = catalog::SquadWeapons();
            if (!sw.empty()) {
                st.selectedSquadWeaponIdx = std::clamp(st.selectedSquadWeaponIdx, 0, static_cast<int>(sw.size()) - 1);
                addChoice("Guard Weapon", "Weapon equipped on newly deployed bodyguards",
                          sw[static_cast<size_t>(st.selectedSquadWeaponIdx)].name,
                          [&] { st.selectedSquadWeaponIdx = (st.selectedSquadWeaponIdx + 1) % static_cast<int>(sw.size()); },
                          [&](int d) {
                              const int n = static_cast<int>(catalog::SquadWeapons().size());
                              st.selectedSquadWeaponIdx = (st.selectedSquadWeaponIdx + d + n) % n;
                          });
            }
            std::snprintf(buf, sizeof(buf), "Deploy Bodyguard (%zu / 6)", st.squadPeds.size());
            addAction(buf, "Spawn an armed bodyguard that follows you",
                      [&] { features::SpawnBodyguard(st); });
            addAction("Rally Guards to Me", "Teleport squad to your position",
                      [&] { features::WarpSquadToPlayer(st); });
            addAction("Heal Bodyguards", "Restore full health to all squad members",
                      [&] { features::HealSquad(st); });

            addSection("OPTIONS & CLEANUP");
            addToggle("Copy My Outfit", "Dress new bodyguards in your current outfit",
                      st.squadCloneOutfit, [&] { st.squadCloneOutfit = !st.squadCloneOutfit; });
            addToggle("Invincible Guards", "Bodyguards take no damage",
                      st.squadGodMode, [&] { st.squadGodMode = !st.squadGodMode; });
            addAction("Delete Bodyguards", "Remove all VItch bodyguards from world",
                      [&] { features::DismissSquad(st, true); });
            addAction("Dismiss Bodyguards", "Release guards without deleting them",
                      [&] { features::DismissSquad(st, false); });
            break;
        }
        case 8: {  // MODS & LUA (Native ViceHook Mod Page Host + Event Extensions)
            mod_host::RefreshHostedModPagesIfDirty(st);
            addSection("NATIVE VICEHOOK MOD & LUA PAGES (" + std::to_string(st.hostedModPages.size()) + ")");
            if (st.hostedModPages.empty()) {
                addInfo("No Hosted Mod Pages", "Drop ViceLua/ViceJS/ASI mods to view them here");
            } else {
                for (const auto& p : st.hostedModPages) {
                    const int pid = p.pageId;
                    addSubmenu(p.title, "Native ViceHook hosted page (all 6 item types supported)",
                               std::to_string(p.items.size()),
                               [&st, pid] {
                                   st.activeHostedPageId = pid;
                                   st.subPage = SubPage::HostedModPage;
                                   st.selectedIndex = 0;
                                   st.scrollOffset = 0;
                               });
                }
            }
            if (!st.externalCommands.empty()) {
                addSection("REGISTERED VITCH EVENT EXTENSIONS");
                for (const auto& ext : st.externalCommands) {
                    const std::string ev = ext.eventName;
                    const std::string pl = ext.payload;
                    addAction(ext.label, "Trigger extension event: " + ev,
                              [ev, pl] { eventEmit(ev.c_str(), pl.c_str()); });
                }
            }
            break;
        }
        case 9: {  // SETTINGS & SAFETY
            addSubmenu("Favorites",
                       "Your pinned vehicles, weapons & landmarks (press = anywhere to star)",
                       std::to_string(st.favorites.size()),
                       [&] {
                           st.subPage = SubPage::Favorites;
                           st.selectedIndex = 0;
                           st.scrollOffset = 0;
                       });
            addToggle("Remember Options", "Auto-restore safe cheats 3s after game start (F8 cancels)",
                      st.rememberOptions, [&] {
                          st.rememberOptions = !st.rememberOptions;
                          bridge::SaveConfig(st);
                      });
            addToggle("Slow/Freeze Time in Menu", "Slows world timescale while VItch menu is open",
                      st.freezeTimeInMenu, [&] {
                          st.freezeTimeInMenu = !st.freezeTimeInMenu;
                          bridge::SaveConfig(st);
                      });
            addChoice("Color Theme", "Switch editorial color palette", GetTheme(st.theme).name,
                      [&] {
                          int next = (static_cast<int>(st.theme) + 1) % static_cast<int>(ThemeId::Count);
                          st.theme = static_cast<ThemeId>(next);
                          bridge::SaveConfig(st);
                      },
                      [&](int d) {
                          const int n = static_cast<int>(ThemeId::Count);
                          int next = (static_cast<int>(st.theme) + d + n) % n;
                          st.theme = static_cast<ThemeId>(next);
                          bridge::SaveConfig(st);
                      });
            addToggle("3D Model Previews", "Show cached ViceHook thumbnails when browsing vehicles/weapons",
                      st.showPreviews, [&] {
                          st.showPreviews = !st.showPreviews;
                          bridge::SaveConfig(st);
                      });
            addChoice("Menu Position", "Corner anchor for the VItch menu",
                      AnchorName(st.menuAnchor),
                      [&] {
                          int a = (static_cast<int>(st.menuAnchor) + 1) % static_cast<int>(MenuAnchor::Count);
                          st.menuAnchor = static_cast<MenuAnchor>(a);
                          bridge::SaveConfig(st);
                      },
                      [&](int d) {
                          const int n = static_cast<int>(MenuAnchor::Count);
                          int a = (static_cast<int>(st.menuAnchor) + d + n) % n;
                          st.menuAnchor = static_cast<MenuAnchor>(a);
                          bridge::SaveConfig(st);
                      });
            std::snprintf(buf, sizeof(buf), "%d%%", static_cast<int>(st.uiOpacity * 100.0f + 0.5f));
            addSlider("Menu Opacity", "Background opacity of menu and HUD",
                      buf, (st.uiOpacity - 0.30f) / 0.70f,
                      [&](int d) {
                          st.uiOpacity = std::clamp(st.uiOpacity + d * 0.05f, 0.30f, 1.00f);
                          bridge::SaveConfig(st);
                      });
            std::snprintf(buf, sizeof(buf), "%d%%", static_cast<int>(st.menuWidth * 100.0f + 0.5f));
            addSlider("Menu Width", "Horizontal width of the menu",
                      buf, (st.menuWidth - 0.175f) / 0.105f,
                      [&](int d) {
                          st.menuWidth = std::clamp(st.menuWidth + d * 0.010f, 0.175f, 0.280f);
                          bridge::SaveConfig(st);
                      });
            std::snprintf(buf, sizeof(buf), "%+d%%", static_cast<int>(st.menuOffsetX >= 0.0f ? (st.menuOffsetX * 100.0f + 0.5f) : (st.menuOffsetX * 100.0f - 0.5f)));
            addSlider("Menu Offset X", "Horizontal position nudge",
                      buf, (st.menuOffsetX + 0.25f) / 0.50f,
                      [&](int d) {
                          st.menuOffsetX = std::clamp(st.menuOffsetX + d * 0.01f, -0.25f, 0.25f);
                          bridge::SaveConfig(st);
                      });
            std::snprintf(buf, sizeof(buf), "%+d%%", static_cast<int>(st.menuOffsetY >= 0.0f ? (st.menuOffsetY * 100.0f + 0.5f) : (st.menuOffsetY * 100.0f - 0.5f)));
            addSlider("Menu Offset Y", "Vertical position nudge",
                      buf, (st.menuOffsetY + 0.25f) / 0.50f,
                      [&](int d) {
                          st.menuOffsetY = std::clamp(st.menuOffsetY + d * 0.01f, -0.25f, 0.25f);
                          bridge::SaveConfig(st);
                      });

            addSection("HUD & CONTROLS");
            addToggle("Digital Speedometer", "Minimal motorsport speedometer while driving",
                      st.showSpeedometer, [&] {
                          st.showSpeedometer = !st.showSpeedometer;
                          bridge::SaveConfig(st);
                      });
            addToggle("Auto-Backup Before Mods", "Auto-backup saves once per session before mods activate",
                      st.autoBackupBeforeMods, [&] {
                          st.autoBackupBeforeMods = !st.autoBackupBeforeMods;
                          bridge::SaveConfig(st);
                      });
            addChoice("Speed Unit", "Speedometer units", st.speedoUseMph ? "MPH" : "KM/H",
                      [&] { st.speedoUseMph = !st.speedoUseMph; bridge::SaveConfig(st); },
                      [&](int) { st.speedoUseMph = !st.speedoUseMph; bridge::SaveConfig(st); });
            addToggle("Status Bar HUD", "Show speed, clock, and coords at bottom-left",
                      st.showMicroHud, [&] {
                          st.showMicroHud = !st.showMicroHud;
                          bridge::SaveConfig(st);
                      });
            addChoice("Pad Toggle Combo", "Controller shortcut to open/close VItch",
                      PadComboName(st.padCombo),
                      [&] {
                          int c = (static_cast<int>(st.padCombo) + 1) % static_cast<int>(PadToggleCombo::Count);
                          st.padCombo = static_cast<PadToggleCombo>(c);
                          bridge::SaveConfig(st);
                      },
                      [&](int d) {
                          const int n = static_cast<int>(PadToggleCombo::Count);
                          int c = (static_cast<int>(st.padCombo) + d + n) % n;
                          st.padCombo = static_cast<PadToggleCombo>(c);
                          bridge::SaveConfig(st);
                      });
            addToggle("Phone App Tile", "Interactive VItch Phone App + Live Comms Feed",
                      st.phoneAppEnabled, [&] {
                          st.phoneAppEnabled = !st.phoneAppEnabled;
                          bridge::SaveConfig(st);
                      });
            addSubmenu("Android Phone Companion",
                       "Connect your real Android phone with a 6-digit one-time pairing code",
                       st.companionConnected ? "LINKED" : (st.companionPairingActive ? "PAIR" : (st.companionEnabled ? "ON" : "OFF")),
                       [&] {
                           st.subPage = SubPage::CompanionPhone;
                           st.selectedIndex = 0;
                           st.scrollOffset = 0;
                       });
            addSubmenu("Custom Action Hotkeys (16 Slots)",
                       "Bind F1-F12 / Numpad keys to instant VItch actions (persisted in VItch.ini)",
                       "16",
                       [&] {
                           st.subPage = SubPage::CustomHotkeys;
                           st.selectedIndex = 0;
                           st.scrollOffset = 0;
                       });
            addSubmenu("Named Config Profiles (8 Slots)",
                       "Save & load trainer presets in VItch.ini",
                       "P" + std::to_string(st.activeProfileIdx + 1),
                       [&] {
                           st.subPage = SubPage::ConfigProfiles;
                           st.selectedIndex = 0;
                           st.scrollOffset = 0;
                       });

            addSection("VICEHOOK SYSTEM MANAGER");
            addSubmenu("Plugin Profiler & Recovery",
                       "Live .asi avg/peak frame times & one-click re-enable for set-aside mods",
                       std::to_string(st.pluginRows.size()),
                       [&] {
                           mod_host::RefreshPluginProfiler(st);
                           st.subPage = SubPage::PluginProfiler;
                           st.selectedIndex = 0;
                           st.scrollOffset = 0;
                       });
            addSubmenu("Save Backup Browser & Restore",
                       "Browse ViceHook save backups & two-step safe restore queue",
                       std::to_string(st.saveBackupEntries.size()),
                       [&] {
                           mod_host::RefreshSaveBackups(st);
                           st.subPage = SubPage::SaveBackupBrowser;
                           st.selectedIndex = 0;
                           st.scrollOffset = 0;
                       });
            addSubmenu("Keybind Conflicts & Updates",
                       "Inspect inputClaimsText() overlaps & opt-in GitHub update check",
                       "Scan",
                       [&] {
                           mod_host::RefreshKeybindConflicts(st);
                           mod_host::RefreshUpdates(st, false);
                           st.subPage = SubPage::KeybindConflicts;
                           st.selectedIndex = 0;
                           st.scrollOffset = 0;
                       });

            addSection("SAFETY & DIAGNOSTICS");
            addSubmenu("ViceHook Feature Diagnostics",
                       "Live getHookFeature() capability matrix, emulator layer & support bundle",
                       "Inspect",
                       [&] {
                           st.subPage = SubPage::Diagnostics;
                           st.selectedIndex = 0;
                           st.scrollOffset = 0;
                       });
            std::snprintf(buf, sizeof(buf), "%.0f us avg / %.0f us peak",
                          st.selfTickAvgUs, st.selfTickPeakUs);
            addInfo("VItch Tick Cost", buf);
            if (st.telemetry.worldVehiclesMax > 0) {
                std::snprintf(buf, sizeof(buf), "Veh %d/%d | Own %d/%d",
                              st.telemetry.worldVehicles, st.telemetry.worldVehiclesMax,
                              st.telemetry.scriptOwnedVeh, st.telemetry.scriptLimitVeh);
                addInfo("Entity Pools", buf);
            }

            addSection("UPDATES, LOGS & WHAT'S NEW");
            addAction("Check for Updates",
                      st.updateStatusText.empty() ? "Check GitHub Releases for newer VItch builds" : st.updateStatusText,
                      [&] { updater::CheckForUpdatesAsync(st, false); });
            if (st.updateAvailable && !st.updateInstalling) {
                addAction("Install Update In-App (" + st.updateLatestVersion + ")",
                          "Downloads VItch.zip and replaces VItch.asi atomically (restart game to apply)",
                          [&] { updater::InstallUpdateAsync(st); });
            }
            addToggle("Auto-Check Updates on Launch",
                      "Silently check GitHub Releases once on game startup",
                      st.autoCheckUpdates, [&] {
                          st.autoCheckUpdates = !st.autoCheckUpdates;
                          bridge::SaveConfig(st);
                      });
            addChoice("Mod Log Verbosity",
                      "Writes rolling logs & crash reports to VItch\\logs\\",
                      st.logVerbose ? "Verbose" : "Normal",
                      [&] {
                          st.logVerbose = !st.logVerbose;
                          logger::SetVerbose(st.logVerbose);
                          bridge::SaveConfig(st);
                      },
                      [&](int) {
                          st.logVerbose = !st.logVerbose;
                          logger::SetVerbose(st.logVerbose);
                          bridge::SaveConfig(st);
                      });
            addAction("What's New in v" VITCH_VERSION_STR,
                      "Show changelog highlights for this version",
                      [&] {
                          st.showWhatsNewCard = !st.showWhatsNewCard;
                          InvalidateDeck();
                      });
            addAction("Join Fluxer Community",
                      "Opens https://fluxer.gg/ATqgp30o in your browser",
                      [&] {
                          ShellExecuteW(nullptr, L"open", L"https://fluxer.gg/ATqgp30o",
                                        nullptr, nullptr, SW_SHOWNORMAL);
                      });
            addChoice("Save Guard", "Blocks saving while save-unsafe toggles are active",
                      SaveGuardModeName(st.saveGuardMode),
                      [&] {
                          int m = (static_cast<int>(st.saveGuardMode) + 1) % 3;
                          st.saveGuardMode = static_cast<SaveGuardMode>(m);
                          bridge::SaveConfig(st);
                      },
                      [&](int d) {
                          int m = (static_cast<int>(st.saveGuardMode) + d + 3) % 3;
                          st.saveGuardMode = static_cast<SaveGuardMode>(m);
                          bridge::SaveConfig(st);
                      });
            addAction("Reset All Cheats (F8)",
                      "Revert all cheats, release entities, and unlock saving",
                      [&] { safety::SanitizeAndRevertAll(st, false); }, true);
            addAction("Backup Saves Now", "Create a ViceHook backup of your story saves",
                      [&] { safety::TriggerSaveBackup(st); });
            addAction("Export Support Zip", "Save diagnostic log bundle beside ViceHook.dll",
                      [&] { features::ExportSupportBundle(st); });
            addAction("Reload Plugins", "Safely unload and reload all .asi plugins",
                      [&] { features::HotReloadPlugins(st); });
            addAction("Reset Module Errors", "Re-enable any module isolated after faults",
                      [&] { safety::ResetModuleFaults(st); });
            addAction("Command Palette (F5)", "Instant fuzzy search & direct commands",
                      [&] { TogglePalette(st); });
            break;
        }
        default: break;
    }

    return rows;
}

// Build fuzzy-ranked Command Palette matches (cached on query change — zero per-frame allocs!)
const std::vector<PaletteEntry>& GetPaletteResults(VItchState& st) {
    if (g_paletteCacheValid && g_cachedPaletteQuery == st.paletteQuery) {
        return g_cachedPalette;
    }

    g_cachedPaletteQuery = st.paletteQuery;
    g_paletteCacheValid = true;
    g_cachedPalette.clear();

    std::vector<PaletteEntry> all;
    all.reserve(64);
    const std::string& q = st.paletteQuery;

    auto addItem = [&](std::string title, std::string tag, std::function<void()> run) {
        int s = FuzzyScore(title + " " + tag, q);
        if (s > 0) {
            all.push_back(PaletteEntry{std::move(title), std::move(tag), s, std::move(run)});
        }
    };

    // Direct power commands!
    if (q.size() > 6 && _strnicmp(q.c_str(), "spawn ", 6) == 0) {
        std::string rawModel = q.substr(6);
        while (!rawModel.empty() && rawModel.front() == ' ') rawModel.erase(rawModel.begin());
        if (!rawModel.empty()) {
            all.push_back(PaletteEntry{
                "Spawn \"" + rawModel + "\" (MurmurHash3 64-bit)",
                "DIRECT",
                250,
                [&st, rawModel] { features::SpawnVehicleByName(st, rawModel.c_str()); }
            });
        }
    } else if (q.size() > 3 && _strnicmp(q.c_str(), "tp ", 3) == 0) {
        float x = 0.0f, y = 0.0f, z = 0.0f;
        const int parsed = sscanf_s(q.c_str() + 3, "%f %f %f", &x, &y, &z);
        if (parsed >= 2) {
            char label[96];
            std::snprintf(label, sizeof(label), "Teleport to %.1f, %.1f, %.1f", x, y, parsed == 3 ? z : 40.0f);
            all.push_back(PaletteEntry{
                label, "DIRECT", 250,
                [&st, x, y, z, probe = (parsed < 3)] {
                    features::SafeTeleportTo(st, Vector3{x, y, probe ? 40.0f : z, 0.0f}, NAN, probe, "Coords");
                }
            });
        }
    } else if (q.size() > 5 && _strnicmp(q.c_str(), "time ", 5) == 0) {
        int hh = 12, mm = 0;
        if (sscanf_s(q.c_str() + 5, "%d:%d", &hh, &mm) >= 1) {
            char label[64];
            std::snprintf(label, sizeof(label), "Set clock to %02d:%02d", ((hh % 24) + 24) % 24, ((mm % 60) + 60) % 60);
            all.push_back(PaletteEntry{
                label, "DIRECT", 250,
                [&st, hh, mm] { features::SetTimeOfDay(st, hh, mm); }
            });
        }
    } else if (q.size() > 5 && _strnicmp(q.c_str(), "cash ", 5) == 0) {
        int amt = std::atoi(q.c_str() + 5);
        if (amt != 0) {
            char label[64];
            std::snprintf(label, sizeof(label), "Wallet cash %+d", amt);
            all.push_back(PaletteEntry{
                label, "DIRECT", 250,
                [&st, amt] { features::AddWalletCash(st, amt); }
            });
        }
    } else if (q.size() > 6 && _strnicmp(q.c_str(), "speed ", 6) == 0) {
        float sp = static_cast<float>(std::atof(q.c_str() + 6));
        if (sp >= 0.1f && sp <= 1.0f) {
            char label[64];
            std::snprintf(label, sizeof(label), "Set game speed %.2fx", sp);
            all.push_back(PaletteEntry{
                label, "DIRECT", 250,
                [&st, sp] { st.timeScale = sp; MISC::SET_TIME_SCALE(sp); }
            });
        }
    } else if (q.size() > 6 && _strnicmp(q.c_str(), "plate ", 6) == 0) {
        std::string txt = q.substr(6, 8);
        if (!txt.empty()) {
            all.push_back(PaletteEntry{
                "Set License Plate -> \"" + txt + "\"", "DIRECT", 250,
                [&st, txt] {
                    st.customPlate = txt;
                    bridge::SaveConfig(st);
                    const Ped me = PLAYER::PLAYER_PED_ID();
                    const Vehicle car = me.valid() ? PED::GET_VEHICLE_PED_IS_USING(me, FALSE) : Vehicle{};
                    if (car.valid()) vehiclePlateSet(car, st.customPlate.c_str());
                    showNotification(("VItch: plate -> " + txt).c_str());
                }
            });
        }
    } else if (q.size() > 7 && _strnicmp(q.c_str(), "wanted ", 7) == 0) {
        const int lvl = std::clamp(std::atoi(q.c_str() + 7), 0, 5);
        char label[64];
        std::snprintf(label, sizeof(label), "Set Wanted Level -> %d stars", lvl);
        all.push_back(PaletteEntry{
            label, "DIRECT", 250,
            [&st, lvl] {
                if (lvl == 0) features::ClearWanted(st);
                else {
                    st.neverWanted = false;
                    const Ped me = PLAYER::PLAYER_PED_ID();
                    if (me.valid()) {
                        PLAYER::SET_MAX_WANTED_LEVEL(5);
                        PLAYER::VI_RAISE_PLAYER_WANTED_LEVEL(me, lvl);
                    }
                }
            }
        });
    } else if (q.size() > 6 && _strnicmp(q.c_str(), "power ", 6) == 0) {
        const float pw = std::clamp(static_cast<float>(std::atof(q.c_str() + 6)), 1.0f, 25.0f);
        char label[64];
        std::snprintf(label, sizeof(label), "Set Engine Power -> %.1fx", pw);
        all.push_back(PaletteEntry{
            label, "DIRECT", 250,
            [&st, pw] { st.vehEnginePower = pw; }
        });
    }

    // Core quick actions
    addItem("Reset All Cheats (F8)", "SAFETY", [&] { safety::SanitizeAndRevertAll(st, false); });
    addItem("Backup Saves Now", "SAFETY", [&] { safety::TriggerSaveBackup(st); });
    addItem("Heal Player", "PLAYER", [&] { features::HealAndRestorePlayer(st); });
    addItem("Clean Player", "PLAYER", [&] { features::CleanPlayerNow(st); });
    addItem("Toggle God Mode", "PLAYER", [&] { st.godMode = !st.godMode; });
    addItem("Toggle Super Jump", "PLAYER", [&] { st.superJump = !st.superJump; });
    addItem("Toggle Fast Health Regen", "PLAYER", [&] { st.fastHealthRegen = !st.fastHealthRegen; });
    addItem("Toggle NoClip", "PLAYER", [&] { features::ToggleNoClip(st, !st.noClip); });
    addItem("Clear Wanted Level", "PLAYER", [&] { features::ClearWanted(st); });
    addItem("Toggle Never Wanted", "PLAYER", [&] { st.neverWanted = !st.neverWanted; });
    addItem("Add Story Cash +$250,000", "PLAYER", [&] { features::AddStoryCash250k(st); });
    addItem("Remove Mod-Added Cash Only", "PLAYER", [&] { features::RemoveModAddedMoney(st); });
    addItem("Repair & Clean Vehicle", "VEHICLE", [&] { features::RepairAndCleanCurrentVehicle(st); });
    addItem("Flip Vehicle Upright", "VEHICLE", [&] { features::FlipCurrentVehicle(st); });
    addItem("Vehicle Speed Boost", "VEHICLE", [&] { features::BoostCurrentVehicle(st, 28.0f); });
    addItem("Instant Stop Vehicle", "VEHICLE", [&] { features::InstantStopVehicle(st); });
    addItem("Auto-Drive to Waypoint", "VEHICLE", [&] { features::StartAutoDriveToWaypoint(st); });
    addItem("Stop Auto-Drive", "VEHICLE", [&] { features::StopAutoDrive(st); });
    addItem("Toggle Vehicle God Mode", "VEHICLE", [&] { st.vehGodMode = !st.vehGodMode; });
    addItem("Toggle Vehicle Jump", "VEHICLE", [&] { st.vehJump = !st.vehJump; });
    addItem("Toggle Horn Boost", "VEHICLE", [&] { st.vehHornBoost = !st.vehHornBoost; });
    addItem("Toggle VItch Radio", "VEHICLE", [&] {
        if (st.radioStations.empty()) media_phone::ScanAndRegisterRadioStations(st, true);
        else media_phone::RemoveAllRadioStations(st);
    });
    addItem("Random Custom Vehicle Look", "VEHICLE", [&] { features::ApplyRandomVehicleLook(st); });
    addItem("Reset Vehicle Handling", "VEHICLE", [&] { features::ResetCurrentVehicleHandling(st); });
    if (!st.favoriteVehicleName.empty()) {
        addItem("Spawn Favorite (" + st.favoriteVehicleName + ")", "VEHICLE", [&] { features::SummonFavoriteVehicle(st); });
    }
    addItem("Delete Current Vehicle", "VEHICLE", [&] { features::DeleteCurrentVehicle(st); });
    addItem("Tactical Weapon Loadout", "WEAPONS", [&] { features::GiveTacticalLoadout(st); });
    addItem("Give All Combat Weapons", "WEAPONS", [&] { features::GiveAllCombatWeapons(st); });
    addItem("Refill Ammo", "WEAPONS", [&] { features::RefillAllAmmo(st); });
    addItem("Toggle Infinite Ammo", "WEAPONS", [&] { st.infiniteAmmo = !st.infiniteAmmo; });
    addItem("Toggle No Recoil", "WEAPONS", [&] { features::ApplyWeaponRecoilToggle(st, !st.zeroRecoil); });
    addItem("Cycle Tactical Gun Mode", "WEAPONS", [&] {
        int m = (static_cast<int>(st.gunMode) + 1) % static_cast<int>(GunMode::Count);
        st.gunMode = static_cast<GunMode>(m);
    });
    addItem("Gun Mode: Explosive", "WEAPONS", [&] {
        st.gunMode = (st.gunMode == GunMode::Explosive) ? GunMode::Normal : GunMode::Explosive;
    });
    addItem("Gun Mode: Teleport", "WEAPONS", [&] {
        st.gunMode = (st.gunMode == GunMode::Teleport) ? GunMode::Normal : GunMode::Teleport;
    });
    addItem("Gun Mode: Gravity Hold", "WEAPONS", [&] {
        st.gunMode = (st.gunMode == GunMode::GravityHold) ? GunMode::Normal : GunMode::GravityHold;
    });
    addItem("Toggle One-Shot Kill", "WEAPONS", [&] { st.oneShotKill = !st.oneShotKill; });
    addItem("Save Current Loadout", "WEAPONS", [&] { features::SaveCurrentLoadout(st); });
    addItem("Deploy Armed Escort Vehicle", "SQUAD", [&] { features::SpawnEscortConvoy(st); });
    addItem("Clear Police Heat", "WORLD", [&] { sandbox::ClearPoliceHeat(st); });
    addItem("Wipe Police Description", "WORLD", [&] { sandbox::WipePoliceKnownLook(st); });
    addItem("Toggle Black Hole", "SANDBOX", [&] { st.sandboxBlackHole = !st.sandboxBlackHole; });
    addItem("Toggle Vortex Tornado", "SANDBOX", [&] { st.sandboxVortex = !st.sandboxVortex; });
    addItem("Toggle Repulsor Shield", "SANDBOX", [&] { st.sandboxRepulsor = !st.sandboxRepulsor; });
    addItem("Toggle Freeze Nearby Traffic", "SANDBOX", [&] { st.sandboxFreezeTraffic = !st.sandboxFreezeTraffic; });
    addItem("Shockwave Pulse", "SANDBOX", [&] { sandbox::TriggerShockwavePulse(st); });
    addItem("Toggle Ground Slam", "SANDBOX", [&] { st.sandboxGroundSlam = !st.sandboxGroundSlam; });
    addItem("Toggle Gravity Inverter", "SANDBOX", [&] { st.sandboxGravityInvert = !st.sandboxGravityInvert; });
    addItem("Toggle Car Rain", "SANDBOX", [&] { st.sandboxCarRain = !st.sandboxCarRain; });
    addItem("Toggle Fire Trail", "SANDBOX", [&] { st.sandboxFireTrail = !st.sandboxFireTrail; });
    addItem("Toggle Earthquake", "SANDBOX", [&] { st.sandboxEarthquake = !st.sandboxEarthquake; });
    addItem("Toggle Interactive Spooner Cam", "SPOONER", [&] { spooner::ToggleSpoonerCam(st, !st.spoonerCamActive); });
    addItem("Give Armour Vest", "PLAYER", [&] { features::GiveArmourVest(st); });
    addItem("Fill Consumables", "PLAYER", [&] { features::FillConsumables(st); });
    addItem("Dash Forward", "PLAYER", [&] { features::TriggerDashBoost(st); });
    addItem("Full Performance Vehicle Upgrade", "VEHICLE", [&] { features::FullUpgradeCurrentVehicle(st); });
    addItem("Install Vehicle Armour Kit", "VEHICLE", [&] { features::InstallVehicleArmour(st); });
    addItem("Toggle Police Siren Kit", "VEHICLE", [&] { features::TogglePoliceSirenKit(st); });
    addItem("Refuel Vehicle (100%)", "VEHICLE", [&] { features::RefuelCurrentVehicle(st); });
    addItem("Unlock & Hotwire Vehicle", "VEHICLE", [&] { features::UnlockCurrentVehicle(st); });
    addItem("Trigger Ejector Seat", "VEHICLE", [&] { features::TriggerEjectorSeat(st); });
    addItem("Toggle Aim Assist", "WEAPONS", [&] { st.aimAssistEnabled = !st.aimAssistEnabled; });
    addItem("Remove All Ammo", "WEAPONS", [&] { features::RemoveAllAmmo(st); });
    addItem("Clear Area (All Nearby)", "WORLD", [&] { features::ClearAreaFiltered(st, 3); });
    addItem("Toggle Thermal Vision", "WORLD", [&] { sandbox::SetThermalVision(st, !st.thermalVision); });
    addItem("Teleport to Waypoint", "TELEPORT", [&] { features::TeleportToWaypoint(st); });
    addItem("Teleport to Nearest Car", "TELEPORT", [&] { features::WarpToNearestVehicle(st); });
    addItem("Undo Last Teleport", "TELEPORT", [&] { features::UndoLastWarp(st); });
    addItem("Save Location Bookmark", "TELEPORT", [&] { features::SaveCurrentBookmark(st); });
    addItem("Drop Map Pin", "TELEPORT", [&] { features::DropMapPin(st); });
    addItem("Toggle Ghost Observer", "CAMERA", [&] { features::ToggleGhostObserver(st, !st.ghostObserver); });
    addItem("Toggle Freecam", "CAMERA", [&] { features::ToggleFreecam(st, !st.freecamActive); });
    addItem("Teleport to Freecam", "CAMERA", [&] { features::TeleportPlayerToFreecam(st); });
    addItem("Toggle Aim Inspector", "CAMERA", [&] { st.showCrosshairInspector = !st.showCrosshairInspector; });
    addItem("Clone Aimed NPC Outfit", "CAMERA", [&] { features::InspectorCloneOutfit(st); });
    addItem("Take Clean Screenshot", "CAMERA", [&] { features::CaptureCleanScreenshot(st); });
    addItem("Toggle Clean Recording Mode (F9)", "CAMERA", [&] { st.cleanRecordingMode = !st.cleanRecordingMode; });
    addItem("Record Dolly Keyframe", "DIRECTOR", [&] { director::RecordDollyKeyframe(st); });
    addItem("Toggle Camera Dolly Playback", "DIRECTOR", [&] { director::ToggleDollyPlayback(st, !st.dollyPlaying); });
    addItem("Toggle Orbit Cam", "DIRECTOR", [&] { director::ToggleOrbitCam(st, !st.orbitCamActive); });
    addItem("Pose Preset: Salute", "POSE", [&] { director::ApplyPosePreset(st, 0); });
    addItem("Pose Preset: Hands Up", "POSE", [&] { director::ApplyPosePreset(st, 1); });
    addItem("Reset All Bone Poses", "POSE", [&] { director::ResetPoseStudio(st); });
    addItem("Stop Animation / Scene", "DIRECTOR", [&] { director::StopAnimationsAndScenes(st); });
    addItem("Spooner: Spawn Traffic Cone", "SPOONER", [&] { spooner::SpawnPropByName(st, "prop_am_light_cone_01a", "Traffic Cone"); });
    addItem("Spooner: Clear All Props", "SPOONER", [&] { spooner::ClearAllProps(st, true); });
    addItem("Scan & Register Custom Radio Stations", "MEDIA", [&] { media_phone::ScanAndRegisterRadioStations(st); });
    addItem("Play 3D Car Boombox", "MEDIA", [&] { media_phone::StartBoombox(st, true); });
    addItem("Stop 3D Boombox", "MEDIA", [&] { media_phone::StopBoombox(st); });
    addItem("Pair Android Phone (6-Digit Code)", "PHONE", [&] {
        companion::BeginPairing(st);
        bridge::SaveConfig(st);
    });

    // Auto-indexed Native ViceHook Hosted Mod Pages & Actions (0 idle cost: refreshed only when palette opens)
    mod_host::RefreshHostedModPagesIfDirty(st);
    for (const auto& p : st.hostedModPages) {
        const int pid = p.pageId;
        for (const auto& it : p.items) {
            if (it.kind == VH_ITEM_ACTION || it.kind == VH_ITEM_TOGGLE) {
                const int idx = it.itemIdx;
                const int val = (it.kind == VH_ITEM_TOGGLE) ? (it.value ? 0 : 1) : 0;
                addItem(p.title + ": " + it.label, "MOD",
                        [&st, pid, idx, val] { mod_host::UseHostedItem(st, pid, idx, val); });
            }
        }
    }
    addItem("Toggle Vehicle ESP", "ESP", [&] { st.espVehicles = !st.espVehicles; });
    addItem("Toggle Ped ESP", "ESP", [&] { st.espPeds = !st.espPeds; });
    addItem("Set Sunset (18:30)", "WORLD", [&] { features::SetTimeOfDay(st, 18, 30); });
    addItem("Set Noon (12:00)", "WORLD", [&] { features::SetTimeOfDay(st, 12, 0); });
    addItem("Set Midnight (00:00)", "WORLD", [&] { features::SetTimeOfDay(st, 0, 0); });
    addItem("Reset Weather", "WORLD", [&] { features::ClearWeatherOverride(st); });
    addItem("Clear Area Chaos", "WORLD", [&] { features::ClearAreaChaos(st); });
    addItem("Toggle Night Vision", "WORLD", [&] {
        st.nightVision = !st.nightVision;
        _UNNAMED::SET_NIGHTVISION(st.nightVision ? TRUE : FALSE);
    });
    addItem("Deploy Bodyguard", "SQUAD", [&] { features::SpawnBodyguard(st); });
    addItem("Rally Bodyguards", "SQUAD", [&] { features::WarpSquadToPlayer(st); });
    addItem("Delete Bodyguards", "SQUAD", [&] { features::DismissSquad(st, true); });
    addItem("Toggle Digital Speedometer", "HUD", [&] {
        st.showSpeedometer = !st.showSpeedometer;
        bridge::SaveConfig(st);
    });
    addItem("Toggle Status Bar HUD", "HUD", [&] {
        st.showMicroHud = !st.showMicroHud;
        bridge::SaveConfig(st);
    });
    addItem("Export Support Zip", "SAFETY", [&] { features::ExportSupportBundle(st); });
    addItem("Reload Plugins", "SAFETY", [&] { features::HotReloadPlugins(st); });

    // Saved Garage builds & Model Restore
    for (size_t i = 0; i < st.garage.size(); ++i) {
        addItem("Garage: " + st.garage[i].name, "GARAGE",
                [&st, i] { garage_wardrobe::SpawnGarageVehicle(st, i); });
    }
    if (st.modelSwapped) {
        addItem("Restore Original Character", "PLAYER",
                [] { QueueAction("restore-lead", [] { garage_wardrobe::RestoreOriginalLead(State(), false); }, true); });
    }

    // Vehicles
    for (const auto& v : catalog::Vehicles()) {
        std::string label = "Spawn " + v.name;
        if (v.id != v.name) label += " (" + v.id + ")";
        addItem(label, v.isAddon ? "ADDON" : "VEHICLE",
                [&st, key = v.key64, name = v.name] { features::SpawnVehicleByKey(st, key, name.c_str()); });
    }

    // Weapons
    for (const auto& w : catalog::Weapons()) {
        addItem("Give " + w.name, "WEAPON",
                [&st, h = w.hash32, name = w.name] { features::GiveWeaponByHash(st, h, name.c_str()); });
    }

    // Weathers
    const auto& weathers = catalog::Weathers();
    for (size_t i = 0; i < weathers.size(); ++i) {
        addItem("Weather: " + std::string(weathers[i].name), "WORLD",
                [&st, idx = static_cast<int>(i)] { features::ApplyWeather(st, idx, true); });
    }

    // Landmarks
    for (const auto& lm : catalog::Landmarks()) {
        addItem("Warp: " + std::string(lm.name), "LANDMARK", [&st, lm] {
            features::SafeTeleportTo(st, Vector3{lm.x, lm.y, lm.z, 0.0f}, NAN, true, lm.name);
        });
    }

    // Bookmarks
    for (size_t i = 0; i < st.bookmarks.size(); ++i) {
        const auto bm = st.bookmarks[i];
        addItem("Warp: " + bm.name, "BOOKMARK", [&st, bm] {
            features::SafeTeleportTo(st, Vector3{bm.x, bm.y, bm.z, 0.0f}, bm.heading, false, bm.name.c_str());
        });
    }

    // External Lua / Luau / JS registered commands
    for (const auto& ext : st.externalCommands) {
        addItem(ext.label, "EXT:" + ext.category, [ev = ext.eventName, pl = ext.payload] {
            eventEmit(ev.c_str(), pl.c_str());
        });
    }

    g_cachedPaletteTotalMatches = static_cast<int>(all.size());
    std::stable_sort(all.begin(), all.end(), [](const PaletteEntry& a, const PaletteEntry& b) {
        return a.score > b.score;
    });
    if (all.size() > 10) all.resize(10);
    g_cachedPalette = std::move(all);
    return g_cachedPalette;
}

void ComputeAnchorOrigin(MenuAnchor anchor, float w, float h, float marginX, float marginY, float& outX, float& outY) {
    switch (anchor) {
        case MenuAnchor::TopRight:
            outX = 1.0f - marginX - w;
            outY = marginY;
            break;
        case MenuAnchor::BottomLeft:
            outX = marginX;
            outY = 1.0f - marginY - h;
            break;
        case MenuAnchor::BottomRight:
            outX = 1.0f - marginX - w;
            outY = 1.0f - marginY - h;
            break;
        case MenuAnchor::TopLeft:
        default:
            outX = marginX;
            outY = marginY;
            break;
    }
}

void DrawMicroHud(const VItchState& st, const ThemeColors& th) {
    if (!st.showMicroHud || st.deckOpen || st.paletteOpen) return;
    if (st.lastGameState & (VH_STATE_LOADING | VH_STATE_FADED_OUT | VH_STATE_MAP | VH_STATE_PAUSE_MENU | VH_STATE_CUTSCENE)) {
        return;
    }

    char line[160];
    const float spd = st.speedoUseMph ? (st.telemetry.speedKmh * 0.621371f) : st.telemetry.speedKmh;
    const char* unit = st.speedoUseMph ? "mph" : "km/h";
    std::snprintf(line, sizeof(line), "%.0f %s   |   %02d:%02d   |   %.0f, %.0f, %.0f",
                  spd, unit, st.telemetry.clockHour, st.telemetry.clockMinute,
                  st.telemetry.pos.x, st.telemetry.pos.y, st.telemetry.pos.z);

    const int themeInt = static_cast<int>(st.theme);
    const int opPct = static_cast<int>(st.uiOpacity * 100.0f + 0.5f);
    const bool changed = (g_microHudLayer <= 0) ||
                         (g_microHudLastText != line) ||
                         (g_microHudLastGuard != st.saveGuardEngaged) ||
                         (g_microHudLastTheme != themeInt) ||
                         (g_microHudLastOpPct != opPct);

    if (changed) {
        g_microHudLastText = line;
        g_microHudLastGuard = st.saveGuardEngaged;
        g_microHudLastTheme = themeInt;
        g_microHudLastOpPct = opPct;

        const float x = ScaleX(0.012f);
        const float y = 0.955f;
        const float h = 0.026f;
        const float logoSpace = ScaleX(0.036f);
        float w = std::max(ScaleX(0.20f), logoSpace + getTextWidthFont(line, 0.0130f, 2) + ScaleX(0.018f));
        if (st.saveGuardEngaged) w += ScaleX(0.068f);
        const float op = st.uiOpacity;

        const int lid = layerBegin(g_microHudLayer);
        if (lid > 0) g_microHudLayer = lid;

        DrawSharpSlab(x, y, w, h, ScaleAlpha(th.bgTop, op), ScaleAlpha(th.bgBottom, op), ScaleAlpha(th.border, op));
        drawRect(x, y, ScaleX(0.0022f), h, st.saveGuardEngaged ? th.warn : th.accent);
        DrawVItchWordmark(x + ScaleX(0.007f), y + 0.0055f, 0.0138f, th);
        drawTextFont(line, x + ScaleX(0.007f) + logoSpace, y + 0.0060f, 0.0130f, th.textPrimary, 0, 2);
        if (st.saveGuardEngaged) {
            drawTextFont("SAVE GUARD", x + w - ScaleX(0.007f), y + 0.0062f, 0.0122f, th.warn, 2, 2);
        }

        if (lid > 0) layerEnd();
    }

    if (g_microHudLayer > 0) {
        layerDraw(g_microHudLayer, 0.0f, 0.0f);
    }
}

void DrawSpeedometer(const VItchState& st, const ThemeColors& th) {
    if (!st.showSpeedometer || !st.telemetry.inVehicle || st.deckOpen || st.paletteOpen) return;
    if (st.lastGameState & (VH_STATE_LOADING | VH_STATE_FADED_OUT | VH_STATE_MAP | VH_STATE_PAUSE_MENU | VH_STATE_CUTSCENE)) {
        return;
    }

    const float spd = st.speedoUseMph ? (st.telemetry.speedKmh * 0.621371f) : st.telemetry.speedKmh;
    const int spdInt = static_cast<int>(spd + 0.5f);
    const int rpmNorm = (st.telemetry.redlineRpm > 0)
        ? std::clamp((st.telemetry.engineRpm * 20) / st.telemetry.redlineRpm, 0, 20)
        : 0;
    const int nosBucket = st.vehNitrousEnabled ? static_cast<int>(st.vehNitrousCharge / 5.0f) : -1;
    const int gearDisp = (st.telemetry.currentGear < st.telemetry.firstForwardGear)
        ? 0
        : (st.telemetry.currentGear - st.telemetry.firstForwardGear + 1);
    const int themeInt = static_cast<int>(st.theme);
    const int opPct = static_cast<int>(st.uiOpacity * 100.0f + 0.5f);

    const bool changed = (g_speedoLayer <= 0) ||
                         (spdInt != g_speedoLastInt) ||
                         (st.speedoUseMph != g_speedoLastMph) ||
                         (st.telemetry.wheelspin != g_speedoLastSpin) ||
                         (gearDisp != g_speedoLastGear) ||
                         (rpmNorm != g_speedoLastRpmBucket) ||
                         (nosBucket != g_speedoLastNosBucket) ||
                         (themeInt != g_speedoLastTheme) ||
                         (opPct != g_speedoLastOpPct);

    if (changed) {
        g_speedoLastInt = spdInt;
        g_speedoLastMph = st.speedoUseMph;
        g_speedoLastSpin = st.telemetry.wheelspin;
        g_speedoLastGear = gearDisp;
        g_speedoLastRpmBucket = rpmNorm;
        g_speedoLastNosBucket = nosBucket;
        g_speedoLastTheme = themeInt;
        g_speedoLastOpPct = opPct;

        const float w = ScaleX(0.102f);
        const float h = st.vehNitrousEnabled ? 0.072f : 0.064f;
        const float x = 1.0f - ScaleX(0.018f) - w;
        const float y = 0.963f - h;
        const float op = st.uiOpacity;

        const int lid = layerBegin(g_speedoLayer);
        if (lid > 0) g_speedoLayer = lid;

        DrawSharpSlab(x, y, w, h, ScaleAlpha(th.bgTop, op), ScaleAlpha(th.bgBottom, op), ScaleAlpha(th.border, op));
        drawGradient(x, y, w, 0.0022f, th.accent, th.accentAlt, 1, 0.0f, 0.0f);

        const bool redline = (rpmNorm >= 18);
        char numBuf[16];
        std::snprintf(numBuf, sizeof(numBuf), "%03d", std::clamp(spdInt, 0, 999));
        drawTextFont(numBuf, x + ScaleX(0.008f), y + 0.006f, 0.033f,
                     (st.telemetry.wheelspin || redline) ? th.warn : th.textPrimary, 0, 2);

        char gearBuf[8];
        if (gearDisp <= 0) std::snprintf(gearBuf, sizeof(gearBuf), "R");
        else std::snprintf(gearBuf, sizeof(gearBuf), "G%d", std::clamp(gearDisp, 1, 9));
        drawTextFont(gearBuf, x + w - ScaleX(0.008f), y + 0.008f, 0.0155f,
                     redline ? th.warn : th.accentAlt, 2, 2);

        drawTextFont(st.speedoUseMph ? "MPH" : "KM/H", x + w - ScaleX(0.008f), y + 0.025f,
                     0.0110f, th.textMuted, 2, 2);
        if (st.telemetry.wheelspin) {
            drawTextFont("SLIP", x + w - ScaleX(0.008f), y + 0.037f, 0.0102f, th.warn, 2, 2);
        }

        const float barFrac = (rpmNorm > 0)
            ? (static_cast<float>(rpmNorm) / 20.0f)
            : std::clamp(st.telemetry.speedKmh / 260.0f, 0.0f, 1.0f);
        const float bx = x + ScaleX(0.007f);
        const float bw = w - ScaleX(0.014f);
        const float by = y + (st.vehNitrousEnabled ? (h - 0.0145f) : (h - 0.0085f));
        drawRect(bx, by, bw, 0.0032f, 0xFFFFFF18);
        if (barFrac > 0.005f) {
            drawGradient(bx, by, bw * barFrac, 0.0032f,
                         (redline || st.telemetry.wheelspin) ? th.warn : th.accent,
                         th.accentAlt, 1, 0.0f, 0.0f);
        }

        if (st.vehNitrousEnabled) {
            const float ny = y + h - 0.0075f;
            const float nf = std::clamp(st.vehNitrousCharge / 100.0f, 0.0f, 1.0f);
            drawRect(bx, ny, bw, 0.0024f, 0xFFFFFF14);
            if (nf > 0.01f) {
                drawRect(bx, ny, bw * nf, 0.0024f, th.accentAlt);
            }
        }

        if (lid > 0) layerEnd();
    }

    if (g_speedoLayer > 0) {
        layerDraw(g_speedoLayer, 0.0f, 0.0f);
    }
}

void DrawWorldEsp(const VItchState& st, const ThemeColors& th) {
    if ((!st.espVehicles && !st.espPeds) || st.deckOpen || st.paletteOpen) return;
    if (st.lastGameState & (VH_STATE_LOADING | VH_STATE_FADED_OUT | VH_STATE_MAP | VH_STATE_PAUSE_MENU | VH_STATE_CUTSCENE)) {
        return;
    }

    const Ped me = PLAYER::PLAYER_PED_ID();
    if (!me.valid()) return;
    const Vector3 origin = ENTITY::GET_ENTITY_COORDS(me, FALSE);
    const Vehicle myCar = PED::GET_VEHICLE_PED_IS_USING(me, FALSE);

    auto drawEntitySet = [&](int kind, uint32_t col, bool isVeh) {
        Entity list[24] = {};
        const int n = worldGetNear(kind, &origin, st.espRange, list, 24);
        for (int i = 0; i < n && i < 24; ++i) {
            const Entity e = list[i];
            if (!e.valid() || e == me || e == myCar || !ENTITY::DOES_ENTITY_EXIST(e)) continue;
            const Vector3 pos = ENTITY::GET_ENTITY_COORDS(e, FALSE);
            float sx = -1.0f, sy = -1.0f;
            if (!worldToScreen(&pos, &sx, &sy)) continue;
            if (sx < 0.02f || sx > 0.98f || sy < 0.02f || sy > 0.98f) continue;

            const float dx = pos.x - origin.x;
            const float dy = pos.y - origin.y;
            const float dz = pos.z - origin.z;
            const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
            if (dist < 2.0f) continue;

            const float bw = ScaleX(std::clamp(0.42f / std::max(dist, 6.0f), 0.010f, 0.036f));
            const float bh = bw * 1.45f * (g_aspectRatio / (16.0f / 9.0f));
            const float x1 = sx - bw, x2 = sx + bw;
            const float y1 = sy - bh, y2 = sy + bh;
            const float armX = bw * 0.45f;
            const float armY = bh * 0.35f;

            drawLine(x1, y1, x1 + armX, y1, 0.0014f, col);
            drawLine(x1, y1, x1, y1 + armY, 0.0014f, col);
            drawLine(x2 - armX, y1, x2, y1, 0.0014f, col);
            drawLine(x2, y1, x2, y1 + armY, 0.0014f, col);
            drawLine(x1, y2, x1 + armX, y2, 0.0014f, col);
            drawLine(x1, y2 - armY, x1, y2, 0.0014f, col);
            drawLine(x2 - armX, y2, x2, y2, 0.0014f, col);
            drawLine(x2, y2 - armY, x2, y2, 0.0014f, col);

            char tag[48];
            if (isVeh) {
                const float kmh = ENTITY::GET_ENTITY_SPEED(e) * 3.6f;
                std::snprintf(tag, sizeof(tag), "%.0fm  %.0fkm/h", dist, kmh);
            } else {
                const int hp = ENTITY::GET_ENTITY_HEALTH(e);
                std::snprintf(tag, sizeof(tag), "%.0fm  %dHP", dist, hp);
            }
            drawTextFont(tag, sx, y1 - 0.018f, 0.0135f, col, 1, 2);
        }
    };

    if (st.espVehicles) drawEntitySet(VH_WORLD_VEHICLES, th.accentAlt, true);
    if (st.espPeds)     drawEntitySet(VH_WORLD_PEDS, th.accent, false);
}

void DrawLaserInspector(const VItchState& st, const ThemeColors& th) {
    if (!st.showCrosshairInspector && !st.freecamActive) return;
    if (st.deckOpen || st.paletteOpen) return;

    const uint32_t retCol = st.telemetry.hitEntity.valid() ? th.accent : th.accentAlt;
    const float rx = ScaleX(0.006f);
    const float rxIn = ScaleX(0.0025f);
    drawLine(0.500f - rx, 0.500f, 0.500f - rxIn, 0.500f, 0.0016f, retCol);
    drawLine(0.500f + rxIn, 0.500f, 0.500f + rx, 0.500f, 0.0016f, retCol);
    drawLine(0.500f, 0.490f, 0.500f, 0.4955f, 0.0016f, retCol);
    drawLine(0.500f, 0.5045f, 0.500f, 0.510f, 0.0016f, retCol);

    if (!st.telemetry.hasHit) return;

    const float bx = 0.500f + ScaleX(0.018f);
    const float by = 0.476f;
    const float bw = ScaleX(0.195f);
    const float bh = st.telemetry.hitEntity.valid() ? 0.092f : 0.052f;
    const float op = st.uiOpacity;

    DrawSharpSlab(bx, by, bw, bh, ScaleAlpha(th.bgTop, op), ScaleAlpha(th.bgBottom, op), retCol);
    drawRect(bx, by, ScaleX(0.0022f), bh, retCol);

    char l1[96];
    std::snprintf(l1, sizeof(l1), "TARGET  %.1fm   (%.0f, %.0f, %.0f)",
                  st.telemetry.hitDist, st.telemetry.hitPos.x, st.telemetry.hitPos.y, st.telemetry.hitPos.z);
    drawTextFont(l1, bx + ScaleX(0.009f), by + 0.008f, 0.0142f, retCol, 0, 2);

    if (st.telemetry.hitEntity.valid()) {
        char l2[96];
        std::snprintf(l2, sizeof(l2), "Model 0x%08X  |  HP %d  |  %.0f km/h",
                      st.telemetry.hitModel, st.telemetry.hitHealth, st.telemetry.hitSpeedKmh);
        drawTextFont(l2, bx + ScaleX(0.009f), by + 0.034f, 0.0138f, th.textPrimary, 0, 0);

        char l3[96];
        std::snprintf(l3, sizeof(l3), "Owner: %s",
                      st.telemetry.hitOwner.empty() ? "world / story (protected)" : st.telemetry.hitOwner.c_str());
        drawTextFont(l3, bx + ScaleX(0.009f), by + 0.060f, 0.0132f, th.textMuted, 0, 0);
    } else {
        drawTextFont("World geometry", bx + ScaleX(0.009f), by + 0.028f, 0.0134f, th.textMuted, 0, 0);
    }
}

static constexpr int kHomeTabCount = 10;
static constexpr const char* kCategoryNames[kHomeTabCount] = {
    "Player", "Vehicle", "Arsenal", "World & Sandbox", "Teleport",
    "Spooner & Props", "Director & Pose", "Squad & NPC", "Mods & Lua", "Settings & Safety"
};
static constexpr const char* kCategoryDescs[kHomeTabCount] = {
    "God mode, wanted, Model Changer, Wardrobe, Body Sculptor, Walk on Water, cash",
    "Spawner, Persistent Garage, Mod Shop, Fly, Nitrous, Sirens, Handling, Radio & Boombox",
    "117 weapons, 8-Mode Gun Lab, 20-Slot Loadout Vault, Stat/Ammo Lab, One-Shot Kill",
    "Clock, weather, bounded Sandbox toys, density, atmosphere, police heat & bond",
    "149 landmarks, waypoint warp, undo history, bookmarks, map pins",
    "Spooner Prop & Scene Builder: raycast props, 3D gizmo, vehicle attach, .vscene sets",
    "Keyframe Camera Dolly, Orbit Cam, Multi-Bone Pose Studio, Scenarios, Freecam, ESP",
    "Armed Escort Convoy, Dual Aim+Nearest NPC Controller & custom bodyguard squad",
    "Native ViceHook Mod & Lua Page Host + vitch:register_cmd extensions",
    "Pro Tachometer, themes, 16 Hotkeys, 8 Profiles, Plugin/Save/Conflict Mgr, Save Guard"
};

void EnterCategory(VItchState& st, int tab) {
    st.activeTab = std::clamp(tab, 0, kHomeTabCount - 1);
    st.menuLevel = MenuLevel::Category;
    st.subPage = SubPage::None;
    st.selectedIndex = st.categorySelected[st.activeTab];
    st.scrollOffset = st.categoryScroll[st.activeTab];
    InvalidateDeck();
}

void LeaveCategoryToHome(VItchState& st) {
    if (st.menuLevel == MenuLevel::VehList) {
        st.menuLevel = MenuLevel::VehClasses;
        InvalidateDeck();
        return;
    }
    if (st.menuLevel == MenuLevel::WepList) {
        st.menuLevel = MenuLevel::WepClasses;
        InvalidateDeck();
        return;
    }
    if (st.menuLevel == MenuLevel::VehClasses ||
        st.menuLevel == MenuLevel::WepClasses ||
        st.menuLevel == MenuLevel::Landmarks ||
        st.menuLevel == MenuLevel::VehParts) {
        st.menuLevel = MenuLevel::Category;
        InvalidateDeck();
        return;
    }
    if (st.menuLevel == MenuLevel::Category && st.subPage != SubPage::None) {
        if (st.subPage == SubPage::PedList) {
            st.subPage = SubPage::PedClasses;
            st.selectedIndex = 0;
            st.scrollOffset = 0;
        } else {
            st.subPage = SubPage::None;
            const int tab = std::clamp(st.activeTab, 0, kHomeTabCount - 1);
            st.selectedIndex = st.categorySelected[tab];
            st.scrollOffset = st.categoryScroll[tab];
        }
        InvalidateDeck();
        return;
    }
    if (st.menuLevel == MenuLevel::Category) {
        const int tab = std::clamp(st.activeTab, 0, kHomeTabCount - 1);
        st.categorySelected[tab] = st.selectedIndex;
        st.categoryScroll[tab] = st.scrollOffset;
        st.menuLevel = MenuLevel::Home;
        InvalidateDeck();
    }
}

void SaveMenuCursor(VItchState& st) {
    if (st.menuLevel == MenuLevel::Category && st.subPage == SubPage::None) {
        const int tab = std::clamp(st.activeTab, 0, kHomeTabCount - 1);
        st.categorySelected[tab] = st.selectedIndex;
        st.categoryScroll[tab] = st.scrollOffset;
    }
}

// Crisp high-contrast inverted selection bar (Rockstar / Rampage / Porsche HMI precision).
void DrawRowBackground(float px, float ry, float pw, float rowH, bool selected,
                       uint32_t barCol, const ThemeColors& th) {
    if (selected) {
        drawRect(px + ScaleX(0.0008f), ry, pw - ScaleX(0.0016f), rowH, th.selBg);
        drawRect(px + ScaleX(0.0008f), ry, ScaleX(0.0028f), rowH, barCol);
    }
}

// Truncate UTF-8 text with "..." so it never exceeds maxW (uses ViceHook getTextWidthFont; 0-cost when idle).
std::string FitTextToWidth(const char* text, float maxW, float size, int font) {
    if (!text || !text[0] || maxW <= 0.0f) return {};
    const float fullW = getTextWidthFont(text, size, font);
    if (fullW <= 0.0f || fullW <= maxW) return text;

    const std::string src(text);
    size_t lo = 0;
    size_t hi = src.size();
    while (lo < hi) {
        size_t mid = (lo + hi + 1) / 2;
        while (mid > lo && (static_cast<unsigned char>(src[mid]) & 0xC0u) == 0x80u) --mid;
        std::string cand = src.substr(0, mid);
        while (!cand.empty() && cand.back() == ' ') cand.pop_back();
        cand += "...";
        if (getTextWidthFont(cand.c_str(), size, font) <= maxW) {
            lo = mid;
        } else {
            hi = (mid > 0) ? (mid - 1) : 0;
        }
    }
    std::string out = src.substr(0, lo);
    while (!out.empty() && out.back() == ' ') out.pop_back();
    out += "...";
    return out;
}

// Wrap text cleanly into 1 or 2 lines within maxW, ellipsizing line 2 if still too long.
void WrapTextTwoLines(const char* text, float maxW, float size, int font,
                      std::string& line1, std::string& line2) {
    line1.clear();
    line2.clear();
    if (!text || !text[0]) return;
    const float fullW = getTextWidthFont(text, size, font);
    if (fullW <= 0.0f || fullW <= maxW) {
        line1 = text;
        return;
    }

    const std::string src(text);
    size_t bestSplit = 0;
    size_t pos = 0;
    while (pos < src.size()) {
        size_t sp = src.find(' ', pos);
        if (sp == std::string::npos) sp = src.size();
        const std::string cand = src.substr(0, sp);
        if (getTextWidthFont(cand.c_str(), size, font) <= maxW) {
            bestSplit = sp;
            pos = (sp < src.size()) ? (sp + 1) : src.size();
        } else {
            break;
        }
    }

    if (bestSplit == 0) {
        line1 = FitTextToWidth(text, maxW, size, font);
        return;
    }

    line1 = src.substr(0, bestSplit);
    size_t restStart = bestSplit;
    while (restStart < src.size() && src[restStart] == ' ') ++restStart;
    if (restStart < src.size()) {
        line2 = FitTextToWidth(src.c_str() + restStart, maxW, size, font);
    }
}

// Clean architectural toggle indicator (sharp status square + ON/OFF label — ZERO blobby iOS switches!)
void DrawToggleIndicator(float rightX, float ry, float rowH, bool on, bool selected, const ThemeColors& th) {
    const float sqH = 0.0085f;
    const float sqW = ScaleX(sqH * (16.0f / 9.0f) * 0.5625f);  // exact square in pixels
    const float sqX = rightX - sqW;
    const float sqY = ry + (rowH - sqH) * 0.5f;

    const uint32_t txtCol = on
        ? (selected ? th.selText : th.ok)
        : (selected ? ScaleAlpha(th.selText, 0.55f) : th.textMuted);
    drawTextFont(on ? "ON" : "OFF", sqX - ScaleX(0.0055f), ry + 0.0068f, 0.0128f, txtCol, 2, 2);

    if (on) {
        drawRect(sqX, sqY, sqW, sqH, selected ? th.accent : th.ok);
    } else {
        const uint32_t frame = selected ? ScaleAlpha(th.selText, 0.45f) : th.border;
        DrawSharpSlab(sqX, sqY, sqW, sqH, 0x00000000, 0x00000000, frame);
    }
}

void RecordDeck(VItchState& st, const ThemeColors& th) {
    constexpr int kTabCount = kHomeTabCount;
    st.activeTab = std::clamp(st.activeTab, 0, kTabCount - 1);

    const auto& vehClasses = catalog::VehicleClasses();
    const auto& allVehs = catalog::Vehicles();
    const auto& wepClasses = catalog::WeaponClasses();
    const auto& allWeps = catalog::Weapons();
    const auto& landmarks = catalog::Landmarks();

    g_previewKind.clear();
    g_previewKeyHex.clear();
    g_previewName.clear();

    std::vector<DeckRow> rows;
    int totalRows = 0;
    int curSel = 0;
    int curScroll = 0;

    if (st.menuLevel == MenuLevel::Home) {
        totalRows = kTabCount;
        curSel = st.activeTab;
        curScroll = 0;
    } else if (st.menuLevel == MenuLevel::Category) {
        rows = BuildTabRows(st);
        totalRows = static_cast<int>(rows.size());
        st.selectedIndex = totalRows > 0 ? EnsureSelectable(rows, st.selectedIndex, 1) : 0;
        curSel = st.selectedIndex;
        curScroll = st.scrollOffset;
    } else if (st.menuLevel == MenuLevel::VehClasses) {
        totalRows = static_cast<int>(vehClasses.size());
        st.vehClassIndex = totalRows > 0 ? std::clamp(st.vehClassIndex, 0, totalRows - 1) : 0;
        curSel = st.vehClassIndex;
        curScroll = st.vehClassScroll;
    } else if (st.menuLevel == MenuLevel::VehList) {
        if (vehClasses.empty()) { st.menuLevel = MenuLevel::Category; return; }
        st.vehClassIndex = std::clamp(st.vehClassIndex, 0, static_cast<int>(vehClasses.size()) - 1);
        totalRows = static_cast<int>(vehClasses[static_cast<size_t>(st.vehClassIndex)].indices.size());
        st.vehItemIndex = totalRows > 0 ? std::clamp(st.vehItemIndex, 0, totalRows - 1) : 0;
        curSel = st.vehItemIndex;
        curScroll = st.vehItemScroll;
    } else if (st.menuLevel == MenuLevel::WepClasses) {
        totalRows = static_cast<int>(wepClasses.size());
        st.wepClassIndex = totalRows > 0 ? std::clamp(st.wepClassIndex, 0, totalRows - 1) : 0;
        curSel = st.wepClassIndex;
        curScroll = st.wepClassScroll;
    } else if (st.menuLevel == MenuLevel::WepList) {
        if (wepClasses.empty()) { st.menuLevel = MenuLevel::Category; return; }
        st.wepClassIndex = std::clamp(st.wepClassIndex, 0, static_cast<int>(wepClasses.size()) - 1);
        totalRows = static_cast<int>(wepClasses[static_cast<size_t>(st.wepClassIndex)].indices.size());
        st.wepItemIndex = totalRows > 0 ? std::clamp(st.wepItemIndex, 0, totalRows - 1) : 0;
        curSel = st.wepItemIndex;
        curScroll = st.wepItemScroll;
    } else if (st.menuLevel == MenuLevel::VehParts) {
        totalRows = static_cast<int>(st.modShopParts.size());
        st.vehPartIndex = totalRows > 0 ? std::clamp(st.vehPartIndex, 0, totalRows - 1) : 0;
        curSel = st.vehPartIndex;
        curScroll = st.vehPartScroll;
    } else {
        totalRows = static_cast<int>(landmarks.size());
        st.landmarkIndex = totalRows > 0 ? std::clamp(st.landmarkIndex, 0, totalRows - 1) : 0;
        curSel = st.landmarkIndex;
        curScroll = st.landmarkScroll;
    }

    constexpr int kMaxVisible = 11;
    const int visibleRows = std::min(kMaxVisible, std::max(1, totalRows));

    const float pw = ScaleX(std::clamp(st.menuWidth, 0.175f, 0.280f));
    const float hdrH = 0.044f;
    const float subH = 0.025f;
    const float rowH = 0.0305f;
    const float listH = static_cast<float>(visibleRows) * rowH;
    const float mainH = hdrH + subH + listH;
    const float descGap = 0.005f;
    const float descH = 0.060f;
    const float totalH = mainH + descGap + descH;

    float px = 0.0f, py = 0.0f;
    ComputeAnchorOrigin(st.menuAnchor, pw, totalH, ScaleX(0.016f), 0.022f, px, py);
    px = std::clamp(px + st.menuOffsetX, 0.004f, 1.0f - pw - 0.004f);
    py = std::clamp(py + st.menuOffsetY, 0.004f, 1.0f - totalH - 0.004f);

    g_lastPanelX = px;
    g_lastPanelY = py;
    g_lastPanelW = pw;

    const float op = st.uiOpacity;
    const uint32_t bgTop     = ScaleAlpha(th.bgTop, op);
    const uint32_t bgBot     = ScaleAlpha(th.bgBottom, op);
    const uint32_t subFill   = ScaleAlpha(th.railBg, op);
    const uint32_t borderCol = ScaleAlpha(th.border, op);
    const float padX = ScaleX(0.011f);

    // ---- Main Architectural Menu Slab ----
    DrawSharpSlab(px, py, pw, mainH, bgTop, bgBot, borderCol);

    // Subtle GTA VI top signature 2px accent bar (coral-magenta -> ocean cyan on Vice theme)
    drawGradient(px, py, pw, 0.0024f, th.accent, th.accentAlt, 1, 0.0f, 0.0f);

    // Header band
    drawRect(px + ScaleX(0.0008f), py + 0.0024f, pw - ScaleX(0.0016f), hdrH - 0.0024f,
             ScaleAlpha(th.railBg, std::min(1.0f, op + 0.04f)));
    drawRect(px, py + hdrH, pw, 0.0011f, borderCol);

    DrawVItchWordmark(px + padX, py + 0.0095f, 0.0225f, th);

    // Clean quiet status line right of header (no bloated pill badges)
    int dispIdx = totalRows > 0 ? (curSel + 1) : 0;
    int dispTotal = totalRows;
    if (st.menuLevel == MenuLevel::Category && totalRows > 0) {
        dispIdx = 0;
        dispTotal = 0;
        for (int i = 0; i < totalRows; ++i) {
            if (IsSelectable(rows, i)) {
                ++dispTotal;
                if (i <= curSel) ++dispIdx;
            }
        }
    }

    char rightHdr[48];
    const int activeCheats = CountTotalActiveCheats(st);
    if (st.saveGuardEngaged) {
        std::snprintf(rightHdr, sizeof(rightHdr), "GUARD  |  %d / %d", dispIdx, dispTotal);
    } else if (activeCheats > 0) {
        std::snprintf(rightHdr, sizeof(rightHdr), "%d ON  |  %d / %d", activeCheats, dispIdx, dispTotal);
    } else {
        std::snprintf(rightHdr, sizeof(rightHdr), "%d / %d", dispIdx, dispTotal);
    }
    drawTextFont(rightHdr, px + pw - padX, py + 0.0155f, 0.0124f,
                 st.saveGuardEngaged ? th.warn : th.textMuted, 2, 2);

    // ---- Subheader / Breadcrumb Bar ----
    const float subY = py + hdrH;
    drawRect(px + ScaleX(0.0008f), subY, pw - ScaleX(0.0016f), subH, subFill);
    drawRect(px, subY + subH, pw, 0.0011f, borderCol);

    if (st.menuLevel == MenuLevel::Home) {
        drawTextFont("MAIN MENU", px + padX, subY + 0.0055f, 0.0118f, th.textMuted, 0, 2);
        drawTextFont("F5 SEARCH", px + pw - padX, subY + 0.0055f, 0.0112f, th.textMuted, 2, 2);
    } else if (st.menuLevel == MenuLevel::Category) {
        auto subPageLabel = [&](SubPage sp) -> const char* {
            switch (sp) {
                case SubPage::VehGarage:         return "GARAGE";
                case SubPage::PedClasses:        return "MODELS";
                case SubPage::PedList:           return "PED LIST";
                case SubPage::Wardrobe:          return "WARDROBE";
                case SubPage::BodySculptor:      return "BODY SCULPT";
                case SubPage::LoadoutVault:      return "LOADOUTS";
                case SubPage::WeaponStatLab:     return "STAT LAB";
                case SubPage::NpcController:     return "NPC CTRL";
                case SubPage::SpoonerProps:      return "PROPS";
                case SubPage::SpoonerEditor:     return "EDITOR";
                case SubPage::SpoonerScenes:     return "SCENES";
                case SubPage::DirectorDolly:     return "DOLLY & ORBIT";
                case SubPage::DirectorScenarios: return "SCENARIOS";
                case SubPage::PoseStudio:        return "POSE STUDIO";
                case SubPage::MediaRadio:        return "RADIO & BOOMBOX";
                case SubPage::HostedModPage:     return "MOD PAGE";
                case SubPage::PluginProfiler:    return "PLUGINS";
                case SubPage::SaveBackupBrowser: return "SAVE BACKUPS";
                case SubPage::KeybindConflicts:  return "KEYBINDS";
                case SubPage::CustomHotkeys:     return "HOTKEYS";
                case SubPage::ConfigProfiles:    return "PROFILES";
                case SubPage::CompanionPhone:    return "ANDROID PHONE";
                case SubPage::Favorites:         return "FAVORITES";
                case SubPage::ClearArea:         return "CLEAR AREA";
                case SubPage::Diagnostics:       return "DIAGNOSTICS";
                case SubPage::VehPaintCabin:     return "PAINT & CABIN";
                case SubPage::VehHandling:       return "HANDLING TUNER";
                case SubPage::WorldSandbox:      return "SANDBOX TOYS";
                case SubPage::WorldAtmosphere:   return "ATMOSPHERE";
                case SubPage::DirectorHudBroadcaster: return "HUD BROADCAST";
                default:                         return nullptr;
            }
        };
        char crumb[96];
        const char* spLbl = subPageLabel(st.subPage);
        if (spLbl) {
            std::snprintf(crumb, sizeof(crumb), "%s / %s", kCategoryNames[st.activeTab], spLbl);
        } else {
            std::snprintf(crumb, sizeof(crumb), "%s", kCategoryNames[st.activeTab]);
        }
        for (char* p = crumb; *p; ++p) *p = static_cast<char>(std::toupper(static_cast<unsigned char>(*p)));
        const char* rightHint = spLbl ? "BACK  RETURN" : "Q / E  TAB";
        const float hintW = std::max(ScaleX(0.044f), getTextWidthFont(rightHint, 0.0108f, 2) + ScaleX(0.008f));
        const std::string crumbFit = FitTextToWidth(crumb, std::max(ScaleX(0.060f), pw - padX * 2.0f - hintW), 0.0120f, 2);
        drawTextFont(crumbFit.c_str(), px + padX, subY + 0.0052f, 0.0120f,
                     TabHasFault(st, st.activeTab) ? th.danger : th.textPrimary, 0, 2);
        drawTextFont(rightHint, px + pw - padX, subY + 0.0056f, 0.0108f, th.textMuted, 2, 2);
    } else if (st.menuLevel == MenuLevel::VehClasses) {
        drawTextFont("VEHICLE / CLASSES", px + padX, subY + 0.0052f, 0.0118f, th.textPrimary, 0, 2);
        drawTextFont("F5 SEARCH", px + pw - padX, subY + 0.0056f, 0.0108f, th.textMuted, 2, 2);
    } else if (st.menuLevel == MenuLevel::VehList) {
        char crumb[80];
        std::snprintf(crumb, sizeof(crumb), "VEHICLES / %s", vehClasses[static_cast<size_t>(st.vehClassIndex)].name.c_str());
        const std::string crumbFit = FitTextToWidth(crumb, pw - padX * 2.0f - ScaleX(0.045f), 0.0118f, 2);
        drawTextFont(crumbFit.c_str(), px + padX, subY + 0.0052f, 0.0118f, th.textPrimary, 0, 2);
        drawTextFont("R/Y FAV", px + pw - padX, subY + 0.0056f, 0.0108f, th.textMuted, 2, 2);
    } else if (st.menuLevel == MenuLevel::WepClasses) {
        drawTextFont("WEAPONS / CLASSES", px + padX, subY + 0.0052f, 0.0118f, th.textPrimary, 0, 2);
        drawTextFont("F5 SEARCH", px + pw - padX, subY + 0.0056f, 0.0108f, th.textMuted, 2, 2);
    } else if (st.menuLevel == MenuLevel::WepList) {
        char crumb[80];
        std::snprintf(crumb, sizeof(crumb), "WEAPONS / %s", wepClasses[static_cast<size_t>(st.wepClassIndex)].name.c_str());
        const std::string crumbFit = FitTextToWidth(crumb, pw - padX * 2.0f - ScaleX(0.055f), 0.0118f, 2);
        drawTextFont(crumbFit.c_str(), px + padX, subY + 0.0052f, 0.0118f, th.textPrimary, 0, 2);
        drawTextFont("ENTER EQUIP", px + pw - padX, subY + 0.0056f, 0.0108f, th.textMuted, 2, 2);
    } else if (st.menuLevel == MenuLevel::VehParts) {
        drawTextFont("VEHICLE / MOD SHOP", px + padX, subY + 0.0052f, 0.0118f, th.textPrimary, 0, 2);
        drawTextFont("ENTER FIT", px + pw - padX, subY + 0.0056f, 0.0108f, th.textMuted, 2, 2);
    } else {
        drawTextFont("TELEPORT / LANDMARKS", px + padX, subY + 0.0052f, 0.0118f, th.textPrimary, 0, 2);
        drawTextFont("ENTER WARP", px + pw - padX, subY + 0.0056f, 0.0108f, th.textMuted, 2, 2);
    }

    // ---- Scroll Window ----
    if (curSel < curScroll) curScroll = curSel;
    if (curSel >= curScroll + visibleRows) curScroll = curSel - visibleRows + 1;
    if (st.menuLevel == MenuLevel::Category && curScroll > 0 &&
        curSel == curScroll && rows[static_cast<size_t>(curScroll - 1)].kind == RowKind::SectionHeader) {
        --curScroll;
    }
    const int maxScroll = std::max(0, totalRows - visibleRows);
    curScroll = std::clamp(curScroll, 0, maxScroll);

    if (st.menuLevel == MenuLevel::Category) {
        st.scrollOffset = curScroll;
        SaveMenuCursor(st);
    } else if (st.menuLevel == MenuLevel::VehClasses) {
        st.vehClassScroll = curScroll;
    } else if (st.menuLevel == MenuLevel::VehList) {
        st.vehItemScroll = curScroll;
    } else if (st.menuLevel == MenuLevel::WepClasses) {
        st.wepClassScroll = curScroll;
    } else if (st.menuLevel == MenuLevel::WepList) {
        st.wepItemScroll = curScroll;
    } else if (st.menuLevel == MenuLevel::VehParts) {
        st.vehPartScroll = curScroll;
    } else if (st.menuLevel == MenuLevel::Landmarks) {
        st.landmarkScroll = curScroll;
    }

    const float listY = subY + subH;
    clipBegin(px, listY, pw, listH);

    const float rowTextSize = 0.0154f;
    const float rowTextYOff = 0.0056f;
    const float valTextSize = 0.0132f;
    const float valTextYOff = 0.0068f;
    const float rightEdge = px + pw - padX - (totalRows > visibleRows ? ScaleX(0.005f) : 0.0f);

    if (st.menuLevel == MenuLevel::Home) {
        for (int i = 0; i < kTabCount; ++i) {
            const float ry = listY + static_cast<float>(i) * rowH;
            const bool selected = (i == st.activeTab);
            const bool isolated = TabHasFault(st, i);

            DrawRowBackground(px, ry, pw, rowH, selected, isolated ? th.danger : th.accent, th);

            const uint32_t col = isolated
                ? th.danger
                : (selected ? th.selText : th.textPrimary);
            drawTextFont(kCategoryNames[i], px + padX, ry + rowTextYOff, rowTextSize, col, 0, 0);

            const int catActive = CountCategoryActive(st, i);
            char rightTxt[24];
            if (catActive > 0) std::snprintf(rightTxt, sizeof(rightTxt), "%d  >", catActive);
            else               std::snprintf(rightTxt, sizeof(rightTxt), ">");

            const uint32_t rCol = selected
                ? th.selText
                : (catActive > 0 ? th.ok : th.textMuted);
            drawTextFont(rightTxt, rightEdge, ry + valTextYOff, valTextSize, rCol, 2, 2);
        }
    } else if (st.menuLevel == MenuLevel::VehClasses) {
        for (int i = curScroll; i < totalRows && i < curScroll + visibleRows; ++i) {
            const auto& grp = vehClasses[static_cast<size_t>(i)];
            const float ry = listY + static_cast<float>(i - curScroll) * rowH;
            const bool selected = (i == st.vehClassIndex);
            DrawRowBackground(px, ry, pw, rowH, selected, th.accent, th);
            const std::string nmFit = FitTextToWidth(grp.name.c_str(), pw - padX * 2.0f - ScaleX(0.032f), rowTextSize, 0);
            drawTextFont(nmFit.c_str(), px + padX, ry + rowTextYOff, rowTextSize,
                         selected ? th.selText : th.textPrimary, 0, 0);
            char cnt[24];
            std::snprintf(cnt, sizeof(cnt), "%zu  >", grp.indices.size());
            drawTextFont(cnt, rightEdge, ry + valTextYOff, valTextSize,
                         selected ? th.selText : th.textMuted, 2, 2);
        }
    } else if (st.menuLevel == MenuLevel::VehList) {
        const auto& indices = vehClasses[static_cast<size_t>(st.vehClassIndex)].indices;
        for (int i = curScroll; i < totalRows && i < curScroll + visibleRows; ++i) {
            const auto& v = allVehs[indices[static_cast<size_t>(i)]];
            const float ry = listY + static_cast<float>(i - curScroll) * rowH;
            const bool selected = (i == st.vehItemIndex);
            const bool isFav = (v.key64 == st.favoriteVehicleKey);
            DrawRowBackground(px, ry, pw, rowH, selected, th.accent, th);
            const char* tag = isFav ? "FAV" : (v.isAddon ? "ADDON" : "");
            const float tagReserve = tag[0] ? ScaleX(0.036f) : ScaleX(0.006f);
            const std::string nmFit = FitTextToWidth(v.name.c_str(), pw - padX * 2.0f - tagReserve, rowTextSize, 0);
            drawTextFont(nmFit.c_str(), px + padX, ry + rowTextYOff, rowTextSize,
                         selected ? th.selText : th.textPrimary, 0, 0);
            if (tag[0]) {
                drawTextFont(tag, rightEdge, ry + valTextYOff, valTextSize,
                             selected ? th.selText : (isFav ? th.ok : th.accentAlt), 2, 2);
            }
            if (selected && st.showPreviews && v.key64 != 0) {
                char hexKey[20];
                std::snprintf(hexKey, sizeof(hexKey), "%016llx", static_cast<unsigned long long>(v.key64));
                g_previewKind = "vehicle";
                g_previewKeyHex = hexKey;
                g_previewName = v.name;
            }
        }
    } else if (st.menuLevel == MenuLevel::WepClasses) {
        for (int i = curScroll; i < totalRows && i < curScroll + visibleRows; ++i) {
            const auto& grp = wepClasses[static_cast<size_t>(i)];
            const float ry = listY + static_cast<float>(i - curScroll) * rowH;
            const bool selected = (i == st.wepClassIndex);
            DrawRowBackground(px, ry, pw, rowH, selected, th.accent, th);
            const std::string nmFit = FitTextToWidth(grp.name.c_str(), pw - padX * 2.0f - ScaleX(0.032f), rowTextSize, 0);
            drawTextFont(nmFit.c_str(), px + padX, ry + rowTextYOff, rowTextSize,
                         selected ? th.selText : th.textPrimary, 0, 0);
            char cnt[24];
            std::snprintf(cnt, sizeof(cnt), "%zu  >", grp.indices.size());
            drawTextFont(cnt, rightEdge, ry + valTextYOff, valTextSize,
                         selected ? th.selText : th.textMuted, 2, 2);
        }
    } else if (st.menuLevel == MenuLevel::WepList) {
        const auto& indices = wepClasses[static_cast<size_t>(st.wepClassIndex)].indices;
        for (int i = curScroll; i < totalRows && i < curScroll + visibleRows; ++i) {
            const auto& w = allWeps[indices[static_cast<size_t>(i)]];
            const float ry = listY + static_cast<float>(i - curScroll) * rowH;
            const bool selected = (i == st.wepItemIndex);
            DrawRowBackground(px, ry, pw, rowH, selected, th.accent, th);
            char hexId[16];
            std::snprintf(hexId, sizeof(hexId), "%x", w.hash32);
            const bool isFav = bridge::IsFavorite(st, "wep", hexId);
            const std::string nmFit = FitTextToWidth(w.name.c_str(), pw - padX * 2.0f - (isFav ? ScaleX(0.026f) : ScaleX(0.008f)), rowTextSize, 0);
            drawTextFont(nmFit.c_str(), px + padX, ry + rowTextYOff, rowTextSize,
                         selected ? th.selText : th.textPrimary, 0, 0);
            if (isFav) {
                drawTextFont("FAV", rightEdge, ry + valTextYOff, valTextSize,
                             selected ? th.selText : th.accent, 2, 2);
            }
            if (selected && st.showPreviews && w.hash32 != 0) {
                char hexKey[12];
                std::snprintf(hexKey, sizeof(hexKey), "%08x", w.hash32);
                g_previewKind = "weapon";
                g_previewKeyHex = hexKey;
                g_previewName = w.name;
            }
        }
    } else if (st.menuLevel == MenuLevel::VehParts) {
        for (int i = curScroll; i < totalRows && i < curScroll + visibleRows; ++i) {
            const auto& part = st.modShopParts[static_cast<size_t>(i)];
            const float ry = listY + static_cast<float>(i - curScroll) * rowH;
            const bool selected = (i == st.vehPartIndex);
            DrawRowBackground(px, ry, pw, rowH, selected, th.accent, th);
            const std::string slotFit = FitTextToWidth(part.slot.c_str(), (pw - padX * 2.0f) * 0.36f, valTextSize, 2);
            const float slotW = std::max(ScaleX(0.030f), getTextWidthFont(slotFit.c_str(), valTextSize, 2) + ScaleX(0.008f));
            const std::string nmFit = FitTextToWidth(part.name.c_str(), std::max(ScaleX(0.060f), pw - padX * 2.0f - slotW), rowTextSize, 0);
            drawTextFont(nmFit.c_str(), px + padX, ry + rowTextYOff, rowTextSize,
                         selected ? th.selText : th.textPrimary, 0, 0);
            drawTextFont(slotFit.c_str(), rightEdge, ry + valTextYOff, valTextSize,
                         selected ? ScaleAlpha(th.selText, 0.72f) : th.textMuted, 2, 2);
        }
    } else if (st.menuLevel == MenuLevel::Landmarks) {
        for (int i = curScroll; i < totalRows && i < curScroll + visibleRows; ++i) {
            const auto& lm = landmarks[static_cast<size_t>(i)];
            const float ry = listY + static_cast<float>(i - curScroll) * rowH;
            const bool selected = (i == st.landmarkIndex);
            DrawRowBackground(px, ry, pw, rowH, selected, th.accent, th);
            char idBuf[16];
            std::snprintf(idBuf, sizeof(idBuf), "%d", i);
            const bool isFav = bridge::IsFavorite(st, "landmark", idBuf);
            const std::string nmFit = FitTextToWidth(lm.name, pw - padX * 2.0f - (isFav ? ScaleX(0.026f) : ScaleX(0.008f)), rowTextSize, 0);
            drawTextFont(nmFit.c_str(), px + padX, ry + rowTextYOff, rowTextSize,
                         selected ? th.selText : th.textPrimary, 0, 0);
            if (isFav) {
                drawTextFont("FAV", rightEdge, ry + valTextYOff, valTextSize,
                             selected ? th.selText : th.accent, 2, 2);
            }
        }
    } else {
        for (int i = curScroll; i < totalRows && i < curScroll + visibleRows; ++i) {
            const auto& r = rows[static_cast<size_t>(i)];
            const float ry = listY + static_cast<float>(i - curScroll) * rowH;

            if (r.kind == RowKind::SectionHeader) {
                drawRect(px + padX, ry + rowH - 0.0020f, pw - padX * 2.0f, 0.0010f, ScaleAlpha(th.border, op * 0.9f));
                const std::string hdrFit = FitTextToWidth(r.label.c_str(), pw - padX * 2.0f, 0.0108f, 2);
                drawTextFont(hdrFit.c_str(), px + padX, ry + 0.0105f, 0.0108f, th.textMuted, 0, 2);
                continue;
            }
            if (r.kind == RowKind::Info) {
                const float maxValW = (pw - padX * 2.0f) * 0.46f;
                const std::string valFit = FitTextToWidth(r.valueText.c_str(), maxValW, valTextSize, 2);
                const float valW = valFit.empty() ? 0.0f : getTextWidthFont(valFit.c_str(), valTextSize, 2);
                const float lblMaxW = (pw - padX * 2.0f) - (valW > 0.0f ? (valW + ScaleX(0.008f)) : 0.0f);
                const std::string lblFit = FitTextToWidth(r.label.c_str(), std::max(ScaleX(0.040f), lblMaxW), 0.0138f, 0);
                drawTextFont(lblFit.c_str(), px + padX, ry + rowTextYOff, 0.0138f, th.textMuted, 0, 0);
                if (!valFit.empty()) {
                    drawTextFont(valFit.c_str(), rightEdge, ry + valTextYOff, valTextSize, th.ok, 2, 2);
                }
                continue;
            }

            const bool selected = (i == st.selectedIndex);
            DrawRowBackground(px, ry, pw, rowH, selected, r.warnBadge ? th.warn : th.accent, th);
            if (selected && st.showPreviews && !r.previewKind.empty() && !r.previewKeyHex.empty()) {
                g_previewKind = r.previewKind;
                g_previewKeyHex = r.previewKeyHex;
                g_previewName = r.previewName.empty() ? r.label : r.previewName;
            }

            const uint32_t labelCol = selected
                ? th.selText
                : (r.warnBadge ? th.warn : th.textPrimary);

            float rightReserved = 0.0f;
            std::string rightText;
            const float innerW = pw - padX * 2.0f;
            if (r.kind == RowKind::Toggle) {
                rightReserved = ScaleX(0.032f);
            } else if (r.kind == RowKind::Slider) {
                rightText = FitTextToWidth(r.valueText.c_str(), innerW * 0.36f, 0.0124f, 2);
                const float tw = getTextWidthFont(rightText.c_str(), 0.0124f, 2);
                rightReserved = std::max(ScaleX(0.056f), tw + ScaleX(0.006f));
            } else if (r.kind == RowKind::Choice) {
                char pill[128];
                std::snprintf(pill, sizeof(pill), "< %s >", r.valueText.c_str());
                rightText = FitTextToWidth(pill, innerW * 0.44f, valTextSize, 2);
                rightReserved = std::max(ScaleX(0.026f), getTextWidthFont(rightText.c_str(), valTextSize, 2) + ScaleX(0.008f));
            } else if (r.kind == RowKind::Submenu) {
                char badge[48];
                std::snprintf(badge, sizeof(badge), "%s  >", r.valueText.c_str());
                rightText = FitTextToWidth(badge, innerW * 0.34f, valTextSize, 2);
                rightReserved = std::max(ScaleX(0.024f), getTextWidthFont(rightText.c_str(), valTextSize, 2) + ScaleX(0.008f));
            }

            const std::string lblFit = FitTextToWidth(
                r.label.c_str(), std::max(ScaleX(0.050f), innerW - rightReserved), rowTextSize, 0);
            drawTextFont(lblFit.c_str(), px + padX, ry + rowTextYOff, rowTextSize, labelCol, 0, 0);

            if (r.kind == RowKind::Toggle) {
                DrawToggleIndicator(rightEdge, ry, rowH, r.toggleVal, selected, th);
            } else if (r.kind == RowKind::Slider) {
                drawTextFont(rightText.c_str(), rightEdge, ry + 0.0038f, 0.0124f,
                             selected ? th.selText : th.textPrimary, 2, 2);
                const float barW = ScaleX(0.050f);
                const float barX = rightEdge - barW;
                const float barY = ry + rowH - 0.0062f;
                drawRect(barX, barY, barW, 0.0024f, selected ? ScaleAlpha(th.selText, 0.25f) : 0xFFFFFF22);
                const float fillW = std::max(ScaleX(0.002f), barW * std::clamp(r.sliderNorm, 0.0f, 1.0f));
                drawRect(barX, barY, fillW, 0.0024f, selected ? th.accent : th.accentAlt);
            } else if (r.kind == RowKind::Choice) {
                drawTextFont(rightText.c_str(), rightEdge, ry + valTextYOff, valTextSize,
                             selected ? th.selText : th.textMuted, 2, 2);
            } else if (r.kind == RowKind::Submenu) {
                drawTextFont(rightText.c_str(), rightEdge, ry + valTextYOff, valTextSize,
                             selected ? th.selText : th.textMuted, 2, 2);
            }
        }
    }
    clipEnd();

    // Minimal 2px scrollbar thumb
    if (totalRows > visibleRows && maxScroll > 0) {
        const float sbW = ScaleX(0.0020f);
        const float sbX = px + pw - sbW - ScaleX(0.0018f);
        drawRect(sbX, listY + 0.002f, sbW, listH - 0.004f, 0xFFFFFF12);
        const float thumbH = std::max(0.018f, (listH - 0.004f) * (static_cast<float>(visibleRows) / static_cast<float>(totalRows)));
        const float thumbY = listY + 0.002f + (listH - 0.004f - thumbH) * (static_cast<float>(curScroll) / static_cast<float>(maxScroll));
        drawRect(sbX, thumbY, sbW, thumbH, th.accent);
    }

    // ---- Separated Description & Control Strip (classic Rockstar/Rampage cleanliness) ----
    const float descY = py + mainH + descGap;
    DrawSharpSlab(px, descY, pw, descH, subFill, bgBot, borderCol);
    drawRect(px, descY, ScaleX(0.0022f), descH, th.accent);

    const char* descText = "";
    const char* hintText = "Enter Select  |  Q/E Tab  |  Back  |  F5 Search";
    char dynDesc[128] = {};

    if (st.menuLevel == MenuLevel::Home) {
        descText = kCategoryDescs[st.activeTab];
        hintText = "Enter Open  |  F5 Search  |  F6 Close  |  F8 Reset";
    } else if (st.menuLevel == MenuLevel::VehClasses) {
        descText = "Select a vehicle class to browse all models";
        hintText = "Enter Open  |  PgUp/LT Fast  |  Back";
    } else if (st.menuLevel == MenuLevel::VehList && totalRows > 0) {
        const auto& v = allVehs[vehClasses[static_cast<size_t>(st.vehClassIndex)].indices[static_cast<size_t>(st.vehItemIndex)]];
        std::snprintf(dynDesc, sizeof(dynDesc), "%s  (%s)", v.id.c_str(), v.category.c_str());
        descText = dynDesc;
        hintText = "Enter Spawn  |  Right/Y Favorite  |  Back";
    } else if (st.menuLevel == MenuLevel::WepClasses) {
        descText = "Select a weapon class";
        hintText = "Enter Open  |  PgUp/LT Fast  |  Back";
    } else if (st.menuLevel == MenuLevel::WepList && totalRows > 0) {
        const auto& w = allWeps[wepClasses[static_cast<size_t>(st.wepClassIndex)].indices[static_cast<size_t>(st.wepItemIndex)]];
        std::snprintf(dynDesc, sizeof(dynDesc), "Equip %s (0x%08X)", w.name.c_str(), w.hash32);
        descText = dynDesc;
        hintText = "Enter Equip  |  PgUp/LT Fast  |  Back";
    } else if (st.menuLevel == MenuLevel::VehParts && totalRows > 0) {
        const auto& p = st.modShopParts[static_cast<size_t>(st.vehPartIndex)];
        std::snprintf(dynDesc, sizeof(dynDesc), "Slot: %s  (0x%08X) — Enter toggles part", p.slot.c_str(), p.id);
        descText = dynDesc;
        hintText = "Enter Fit/Remove  |  PgUp/LT Fast  |  Back";
    } else if (st.menuLevel == MenuLevel::Landmarks && totalRows > 0) {
        const auto& lm = landmarks[static_cast<size_t>(st.landmarkIndex)];
        std::snprintf(dynDesc, sizeof(dynDesc), "Coordinates: %.0f, %.0f, %.0f", lm.x, lm.y, lm.z);
        descText = dynDesc;
        hintText = "Enter Warp  |  PgUp/LT Fast  |  Back";
    } else if (st.menuLevel == MenuLevel::Category && totalRows > 0) {
        descText = rows[static_cast<size_t>(st.selectedIndex)].desc.c_str();
    }

    const float descInnerW = pw - padX * 2.0f;
    std::string dLine1, dLine2;
    WrapTextTwoLines(descText, descInnerW, 0.0124f, 0, dLine1, dLine2);
    const std::string hintFit = FitTextToWidth(hintText, descInnerW, 0.0106f, 2);

    clipBegin(px + ScaleX(0.003f), descY, pw - ScaleX(0.006f), descH);
    drawTextFont(dLine1.c_str(), px + padX, descY + 0.0055f, 0.0124f, th.textPrimary, 0, 0);
    if (!dLine2.empty()) {
        drawTextFont(dLine2.c_str(), px + padX, descY + 0.0215f, 0.0124f, th.textPrimary, 0, 0);
    }
    drawTextFont(hintFit.c_str(), px + padX, descY + 0.0410f, 0.0106f, th.textMuted, 0, 2);
    clipEnd();
}

void DrawThumbnailPreview(const VItchState& st, const ThemeColors& th) {
    if (!st.showPreviews || g_previewKind.empty() || g_previewKeyHex.empty()) return;
    const int tex = thumbGet(g_previewKind.c_str(), g_previewKeyHex.c_str(), 256);
    if (tex < 0) return;  // -2 still generating on ViceHook worker, -1 unavailable: zero stall!

    const float cardW = ScaleX(0.145f);
    const float cardH = 0.175f;
    const float gap = ScaleX(0.008f);
    const bool anchorRight = (st.menuAnchor == MenuAnchor::TopRight || st.menuAnchor == MenuAnchor::BottomRight);
    const float cx = anchorRight ? (g_lastPanelX - gap - cardW) : (g_lastPanelX + g_lastPanelW + gap);
    const float cy = g_lastPanelY;
    if (cx < 0.004f || (cx + cardW) > 0.996f) return;

    const float op = st.uiOpacity;
    DrawSharpSlab(cx, cy, cardW, cardH, ScaleAlpha(th.bgTop, op), ScaleAlpha(th.bgBottom, op), ScaleAlpha(th.border, op));
    drawGradient(cx, cy, cardW, 0.0020f, th.accent, th.accentAlt, 1, 0.0f, 0.0f);

    const float imgPad = ScaleX(0.008f);
    drawImage(tex, cx + imgPad, cy + 0.012f, cardW - imgPad * 2.0f, 0.132f, 1.0f);
    drawRect(cx, cy + cardH - 0.026f, cardW, 0.0010f, ScaleAlpha(th.border, op));
    const std::string capFit = FitTextToWidth(g_previewName.c_str(), cardW - ScaleX(0.012f), 0.0124f, 2);
    clipBegin(cx + ScaleX(0.003f), cy + cardH - 0.025f, cardW - ScaleX(0.006f), 0.024f);
    drawTextFont(capFit.c_str(), cx + cardW * 0.5f, cy + cardH - 0.021f, 0.0124f, th.textPrimary, 1, 2);
    clipEnd();
}

void DrawCompanionQrCard(const VItchState& st, const ThemeColors& th) {
    if (st.subPage != SubPage::CompanionPhone || !st.companionPairingActive ||
        st.companionPairingCode.size() != 6 || st.companionLocalIp.empty()) {
        return;
    }
    const std::string payload = "vitch://" + st.companionLocalIp + ":" +
                                std::to_string(st.companionPort) + "/" + st.companionPairingCode;
    static std::string s_cachedPayload;
    static std::array<uint8_t, qr::kSize * qr::kSize> s_cachedQr{};
    static bool s_cachedOk = false;
    if (payload != s_cachedPayload) {
        s_cachedPayload = payload;
        s_cachedOk = qr::EncodeV3L(payload, s_cachedQr);
    }
    if (!s_cachedOk) return;

    const float cardW = ScaleX(0.155f);
    const float cardH = 0.255f;
    const float gap = ScaleX(0.008f);
    const bool anchorRight = (st.menuAnchor == MenuAnchor::TopRight || st.menuAnchor == MenuAnchor::BottomRight);
    const float cx = anchorRight ? (g_lastPanelX - gap - cardW) : (g_lastPanelX + g_lastPanelW + gap);
    const float cy = g_lastPanelY;
    if (cx < 0.004f || (cx + cardW) > 0.996f) return;

    const float op = st.uiOpacity;
    DrawSharpSlab(cx, cy, cardW, cardH, ScaleAlpha(th.bgTop, op), ScaleAlpha(th.bgBottom, op), ScaleAlpha(th.border, op));
    drawGradient(cx, cy, cardW, 0.0022f, th.accent, th.accentAlt, 1, 0.0f, 0.0f);

    const float quiet = 2.0f;
    const float totalCells = static_cast<float>(qr::kSize) + quiet * 2.0f;
    const float qrH = 0.205f;
    const float cellH = qrH / totalCells;
    const float cellW = ScaleX(cellH);
    const float qrW = cellW * totalCells;
    const float qx = cx + (cardW - qrW) * 0.5f;
    const float qy = cy + 0.014f;

    drawRect(qx, qy, qrW, qrH, 0xFFFFFFFF);
    for (int r = 0; r < qr::kSize; ++r) {
        for (int c = 0; c < qr::kSize; ++c) {
            if (s_cachedQr[r * qr::kSize + c]) {
                drawRect(qx + (quiet + c) * cellW, qy + (quiet + r) * cellH, cellW + 0.0002f, cellH + 0.0002f, 0x0A0A0FFF);
            }
        }
    }
    drawTextFont("SCAN WITH PHONE", cx + cardW * 0.5f, cy + cardH - 0.026f, 0.0118f, th.textPrimary, 1, 2);
}

void DrawWhatsNewCard(const VItchState& st, const ThemeColors& th) {
    if (!st.showWhatsNewCard || st.subPage == SubPage::CompanionPhone) return;

    const float cardW = ScaleX(0.225f);
    const float cardH = 0.240f;
    const float gap = ScaleX(0.008f);
    const bool anchorRight = (st.menuAnchor == MenuAnchor::TopRight || st.menuAnchor == MenuAnchor::BottomRight);
    const float cx = anchorRight ? (g_lastPanelX - gap - cardW) : (g_lastPanelX + g_lastPanelW + gap);
    const float cy = g_lastPanelY;
    if (cx < 0.004f || (cx + cardW) > 0.996f) return;

    const float op = st.uiOpacity;
    DrawSharpSlab(cx, cy, cardW, cardH, ScaleAlpha(th.bgTop, op), ScaleAlpha(th.bgBottom, op), ScaleAlpha(th.border, op));
    drawGradient(cx, cy, cardW, 0.0024f, th.accent, th.accentAlt, 1, 0.0f, 0.0f);

    const float padX = ScaleX(0.011f);
    float y = cy + 0.015f;
    drawTextFont("WHAT'S NEW  |  v" VITCH_VERSION_STR, cx + padX, y, 0.0132f, th.accent, 0, 2);
    y += 0.025f;
    drawRect(cx + padX, y, cardW - padX * 2.0f, 0.0012f, ScaleAlpha(th.border, op));
    y += 0.013f;

    static constexpr const char* kNotes[] = {
        "+ Fixed Android map search crash",
        "+ Added Fluxer community link (fluxer.gg/ATqgp30o)",
        "+ PC Trainer & Android Companion v0.5.1 sync",
    };
    for (const char* line : kNotes) {
        drawTextFont(line, cx + padX, y, 0.0115f, th.textPrimary, 0, 0);
        y += 0.026f;
    }

    drawTextFont("Press F6 or ESC to dismiss", cx + padX, cy + cardH - 0.024f, 0.0105f, th.textMuted, 0, 0);
}

void DrawDeck(VItchState& st, const ThemeColors& th) {
    const uint64_t sig = ComputeDeckSignature(st);
    if (g_deckDirty || g_deckLayer <= 0 || sig != g_deckStateSig) {
        g_deckDirty = false;
        const int lid = layerBegin(g_deckLayer);
        if (lid > 0) g_deckLayer = lid;
        RecordDeck(st, th);
        if (lid > 0) layerEnd();
        g_deckStateSig = ComputeDeckSignature(st);
    }
    if (g_deckLayer > 0) {
        layerDraw(g_deckLayer, 0.0f, 0.0f);
    }
    DrawCompanionQrCard(st, th);
    DrawWhatsNewCard(st, th);
    DrawThumbnailPreview(st, th);
}

void RecordPalette(VItchState& st, const ThemeColors& th) {
    const auto& items = GetPaletteResults(st);
    const int count = static_cast<int>(items.size());
    if (count > 0) st.paletteSelection = std::clamp(st.paletteSelection, 0, count - 1);
    else st.paletteSelection = 0;

    const float pw = ScaleX(0.340f);
    const float px = (1.0f - pw) * 0.5f;
    const float py = 0.130f;
    const float rowH = 0.031f;
    const float headerH = 0.052f;
    const float footerH = 0.026f;
    const float ph = headerH + static_cast<float>(std::max(1, count)) * rowH + footerH;
    const float op = st.uiOpacity;
    const float padX = ScaleX(0.012f);

    DrawSharpSlab(px, py, pw, ph, ScaleAlpha(th.bgTop, op), ScaleAlpha(th.bgBottom, op), ScaleAlpha(th.border, op));
    drawGradient(px, py, pw, 0.0024f, th.accent, th.accentAlt, 1, 0.0f, 0.0f);

    // Search input row
    drawRect(px + ScaleX(0.0008f), py + 0.0024f, pw - ScaleX(0.0016f), headerH - 0.0024f, ScaleAlpha(th.railBg, op));
    drawRect(px, py + headerH, pw, 0.0011f, ScaleAlpha(th.border, op));

    DrawVItchWordmark(px + padX, py + 0.014f, 0.0180f, th);
    const float qx = px + padX + ScaleX(0.046f);
    std::string displayQuery = st.paletteQuery.empty()
        ? "Search commands, cars, weapons — or 'spawn <id>', 'tp x y', 'time 18'"
        : (st.paletteQuery + "|");

    char countTxt[28];
    if (g_cachedPaletteTotalMatches > count) {
        std::snprintf(countTxt, sizeof(countTxt), "%d / %d", count, g_cachedPaletteTotalMatches);
    } else {
        std::snprintf(countTxt, sizeof(countTxt), "%d", count);
    }
    const float countW = std::max(ScaleX(0.032f), getTextWidthFont(countTxt, 0.0120f, 2) + ScaleX(0.010f));
    const float qMaxW = std::max(ScaleX(0.080f), (px + pw - padX - countW) - qx);
    const std::string qFit = FitTextToWidth(displayQuery.c_str(), qMaxW, 0.0150f, 0);

    clipBegin(px + ScaleX(0.002f), py, pw - ScaleX(0.004f), ph);
    drawTextFont(qFit.c_str(), qx, py + 0.0155f, 0.0150f,
                 st.paletteQuery.empty() ? th.textMuted : th.textPrimary, 0, 0);
    drawTextFont(countTxt, px + pw - padX, py + 0.0165f, 0.0120f, th.textMuted, 2, 2);

    const float listY = py + headerH;
    if (count == 0) {
        const std::string emptyFit = FitTextToWidth(
            "No matches — try 'heal', 'spawn banshee', 'tp 0 0', or 'time 18'",
            pw - padX * 2.0f, 0.0140f, 0);
        drawTextFont(emptyFit.c_str(), px + padX, listY + 0.007f, 0.0140f, th.textMuted, 0, 0);
    } else {
        for (int i = 0; i < count; ++i) {
            const float ry = listY + static_cast<float>(i) * rowH;
            const bool sel = (i == st.paletteSelection);
            DrawRowBackground(px, ry, pw, rowH, sel, th.accent, th);
            const float tagW = std::max(ScaleX(0.038f), getTextWidthFont(items[static_cast<size_t>(i)].tag.c_str(), 0.0118f, 2) + ScaleX(0.010f));
            const std::string titleFit = FitTextToWidth(
                items[static_cast<size_t>(i)].title.c_str(),
                std::max(ScaleX(0.080f), pw - padX * 2.0f - tagW), 0.0150f, 0);
            drawTextFont(titleFit.c_str(), px + padX, ry + 0.0062f,
                         0.0150f, sel ? th.selText : th.textPrimary, 0, 0);
            drawTextFont(items[static_cast<size_t>(i)].tag.c_str(), px + pw - padX, ry + 0.0074f,
                         0.0118f, sel ? ScaleAlpha(th.selText, 0.72f) : th.textMuted, 2, 2);
        }
    }

    const float footY = py + ph - footerH;
    drawRect(px, footY, pw, 0.0011f, ScaleAlpha(th.border, op));
    drawRect(px + ScaleX(0.0008f), footY + 0.0011f, pw - ScaleX(0.0016f), footerH - 0.002f, ScaleAlpha(th.railBg, op));
    const std::string footFit = FitTextToWidth(
        "Enter Run   |   Up / Down Select   |   Esc Close", pw - padX * 2.0f, 0.0110f, 2);
    drawTextFont(footFit.c_str(), px + padX, footY + 0.0062f, 0.0110f, th.textMuted, 0, 2);
    clipEnd();
}

void DrawPalette(VItchState& st, const ThemeColors& th) {
    if (g_paletteDirty || g_paletteLayer <= 0 || !g_paletteCacheValid || g_cachedPaletteQuery != st.paletteQuery) {
        g_paletteDirty = false;
        const int lid = layerBegin(g_paletteLayer);
        if (lid > 0) g_paletteLayer = lid;
        RecordPalette(st, th);
        if (lid > 0) layerEnd();
    }
    if (g_paletteLayer > 0) {
        layerDraw(g_paletteLayer, 0.0f, 0.0f);
    }
}

void ProcessKeys(VItchState& st) {
    // Fast lock-free early out on 99.9% of frames!
    if (!g_hasQueuedKeys.load(std::memory_order_acquire)) return;

    std::vector<QueuedKey> keys;
    {
        std::lock_guard<std::mutex> lock(g_keyMutex);
        keys.swap(g_keyQueue);
        g_hasQueuedKeys.store(false, std::memory_order_release);
    }
    if (keys.empty()) return;

    for (const auto& ev : keys) {
        if (!ev.isPress) continue;
        const DWORD vk = ev.vk;

        if (static_cast<int>(vk) == st.panicKeyVk) {
            safety::SanitizeAndRevertAll(st, false);
            InvalidateDeck();
            continue;
        }

        if (static_cast<int>(vk) == st.recordKeyVk) {
            st.cleanRecordingMode = !st.cleanRecordingMode;
            if (st.cleanRecordingMode) CloseAllOverlays(st);
            InvalidateDeck();
            continue;
        }

        if (static_cast<int>(vk) == st.openKeyVk) {
            st.cleanRecordingMode = false;
            ToggleDeck(st);
            continue;
        }

        if (static_cast<int>(vk) == st.paletteKeyVk || (vk == 'K' && keyIsDown(VK_CONTROL))) {
            st.cleanRecordingMode = false;
            TogglePalette(st);
            continue;
        }

        if (!st.paletteOpen && !st.deckOpen) {
            if (mod_host::TryDispatchCustomHotkey(st, vk)) continue;
        }

        // Command Palette keyboard handling
        if (st.paletteOpen) {
            const auto& items = GetPaletteResults(st);
            const int count = static_cast<int>(items.size());
            if (vk == VK_ESCAPE) {
                CloseAllOverlays(st);
            } else if (vk == VK_UP) {
                if (count > 0) st.paletteSelection = (st.paletteSelection - 1 + count) % count;
                InvalidatePalette();
            } else if (vk == VK_DOWN) {
                if (count > 0) st.paletteSelection = (st.paletteSelection + 1) % count;
                InvalidatePalette();
            } else if (vk == VK_BACK) {
                if (!st.paletteQuery.empty()) {
                    st.paletteQuery.pop_back();
                    st.paletteSelection = 0;
                    InvalidatePalette(true);
                }
            } else if (vk == VK_RETURN) {
                if (count > 0) {
                    const int idx = std::clamp(st.paletteSelection, 0, count - 1);
                    auto fn = items[static_cast<size_t>(idx)].run;
                    CloseAllOverlays(st);
                    if (fn) fn();
                } else {
                    CloseAllOverlays(st);
                }
            } else {
                char txt[16] = {};
                const int len = keyToText(vk, txt, sizeof(txt));
                if (len > 0 && st.paletteQuery.size() < 48) {
                    for (int i = 0; i < len && txt[i]; ++i) {
                        if (static_cast<unsigned char>(txt[i]) >= 32) {
                            st.paletteQuery.push_back(txt[i]);
                        }
                    }
                    st.paletteSelection = 0;
                    InvalidatePalette(true);
                }
            }
            continue;
        }

        // Deck keyboard handling (WASD passes straight through to game!)
        if (st.deckOpen) {
            st.activeTab = std::clamp(st.activeTab, 0, kHomeTabCount - 1);

            const bool isUp    = (vk == VK_UP || vk == VK_NUMPAD8);
            const bool isDown  = (vk == VK_DOWN || vk == VK_NUMPAD2);
            const bool isLeft  = (vk == VK_LEFT || vk == VK_NUMPAD4);
            const bool isRight = (vk == VK_RIGHT || vk == VK_NUMPAD6);
            const bool isEnter = (vk == VK_RETURN || vk == VK_NUMPAD5);
            const bool isBack  = (vk == VK_BACK || vk == VK_NUMPAD0 || vk == VK_OEM_MINUS);
            const bool isPgUp  = (vk == VK_PRIOR);
            const bool isPgDn  = (vk == VK_NEXT);
            const bool isHome  = (vk == VK_HOME);
            const bool isEnd   = (vk == VK_END);

            if (vk == VK_OEM_2) {
                SaveMenuCursor(st);
                TogglePalette(st);
                continue;
            }

            if (st.menuLevel != MenuLevel::Home && (vk == 'Q' || vk == 'E' || vk == VK_TAB)) {
                SaveMenuCursor(st);
                const int dir = (vk == 'Q' || (vk == VK_TAB && keyIsDown(VK_SHIFT))) ? -1 : 1;
                EnterCategory(st, (st.activeTab + dir + kHomeTabCount) % kHomeTabCount);
                continue;
            }

            if (st.menuLevel == MenuLevel::Home) {
                if (vk == VK_ESCAPE || isBack) {
                    CloseAllOverlays(st);
                } else if (isUp) {
                    st.activeTab = (st.activeTab + kHomeTabCount - 1) % kHomeTabCount;
                    InvalidateDeck();
                } else if (isDown) {
                    st.activeTab = (st.activeTab + 1) % kHomeTabCount;
                    InvalidateDeck();
                } else if (isHome) {
                    st.activeTab = 0;
                    InvalidateDeck();
                } else if (isEnd) {
                    st.activeTab = kHomeTabCount - 1;
                    InvalidateDeck();
                } else if (isEnter || isRight) {
                    EnterCategory(st, st.activeTab);
                }
            } else if (st.menuLevel == MenuLevel::VehClasses) {
                const auto& classes = catalog::VehicleClasses();
                const int n = static_cast<int>(classes.size());
                if (vk == VK_ESCAPE) {
                    CloseAllOverlays(st);
                } else if (isBack || isLeft) {
                    LeaveCategoryToHome(st);
                } else if (isUp && n > 0) {
                    st.vehClassIndex = (st.vehClassIndex - 1 + n) % n;
                    InvalidateDeck();
                } else if (isDown && n > 0) {
                    st.vehClassIndex = (st.vehClassIndex + 1) % n;
                    InvalidateDeck();
                } else if (isPgUp && n > 0) {
                    st.vehClassIndex = std::max(0, st.vehClassIndex - 8);
                    InvalidateDeck();
                } else if (isPgDn && n > 0) {
                    st.vehClassIndex = std::min(n - 1, st.vehClassIndex + 8);
                    InvalidateDeck();
                } else if (isHome && n > 0) {
                    st.vehClassIndex = 0;
                    InvalidateDeck();
                } else if (isEnd && n > 0) {
                    st.vehClassIndex = n - 1;
                    InvalidateDeck();
                } else if ((isEnter || isRight) && n > 0) {
                    st.vehItemIndex = 0;
                    st.vehItemScroll = 0;
                    st.menuLevel = MenuLevel::VehList;
                    InvalidateDeck();
                }
            } else if (st.menuLevel == MenuLevel::VehList) {
                const auto& classes = catalog::VehicleClasses();
                const auto& allVehs = catalog::Vehicles();
                if (classes.empty()) {
                    st.menuLevel = MenuLevel::Category;
                    InvalidateDeck();
                } else {
                    st.vehClassIndex = std::clamp(st.vehClassIndex, 0, static_cast<int>(classes.size()) - 1);
                    const auto& indices = classes[static_cast<size_t>(st.vehClassIndex)].indices;
                    const int n = static_cast<int>(indices.size());
                    if (n > 0) st.vehItemIndex = std::clamp(st.vehItemIndex, 0, n - 1);
                    if (vk == VK_ESCAPE) {
                        CloseAllOverlays(st);
                    } else if (isBack || isLeft) {
                        LeaveCategoryToHome(st);
                    } else if (isUp && n > 0) {
                        st.vehItemIndex = (st.vehItemIndex - 1 + n) % n;
                        InvalidateDeck();
                    } else if (isDown && n > 0) {
                        st.vehItemIndex = (st.vehItemIndex + 1) % n;
                        InvalidateDeck();
                    } else if (isPgUp && n > 0) {
                        st.vehItemIndex = std::max(0, st.vehItemIndex - 8);
                        InvalidateDeck();
                    } else if (isPgDn && n > 0) {
                        st.vehItemIndex = std::min(n - 1, st.vehItemIndex + 8);
                        InvalidateDeck();
                    } else if (isHome && n > 0) {
                        st.vehItemIndex = 0;
                        InvalidateDeck();
                    } else if (isEnd && n > 0) {
                        st.vehItemIndex = n - 1;
                        InvalidateDeck();
                    } else if (isEnter && n > 0) {
                        const auto& v = allVehs[indices[static_cast<size_t>(st.vehItemIndex)]];
                        features::SpawnVehicleByKey(st, v.key64, v.name.c_str());
                    } else if (vk == VK_OEM_PLUS && n > 0) {
                        const auto& v = allVehs[indices[static_cast<size_t>(st.vehItemIndex)]];
                        char idBuf[24];
                        std::snprintf(idBuf, sizeof(idBuf), "%llx", static_cast<unsigned long long>(v.key64));
                        const bool pinned = bridge::ToggleFavorite(st, "veh", idBuf, v.name.c_str());
                        showNotification(pinned ? "VItch: pinned vehicle to Favorites" : "VItch: unpinned from Favorites");
                        InvalidateDeck();
                    } else if (isRight && n > 0) {
                        const auto& v = allVehs[indices[static_cast<size_t>(st.vehItemIndex)]];
                        st.favoriteVehicleKey = v.key64;
                        st.favoriteVehicleName = v.name;
                        bridge::SaveConfig(st);
                        InvalidateDeck();
                        char msg[96];
                        std::snprintf(msg, sizeof(msg), "VItch: favorite vehicle -> %s", v.name.c_str());
                        showNotification(msg);
                    }
                }
            } else if (st.menuLevel == MenuLevel::WepClasses) {
                const auto& classes = catalog::WeaponClasses();
                const int n = static_cast<int>(classes.size());
                if (vk == VK_ESCAPE) {
                    CloseAllOverlays(st);
                } else if (isBack || isLeft) {
                    LeaveCategoryToHome(st);
                } else if (isUp && n > 0) {
                    st.wepClassIndex = (st.wepClassIndex - 1 + n) % n;
                    InvalidateDeck();
                } else if (isDown && n > 0) {
                    st.wepClassIndex = (st.wepClassIndex + 1) % n;
                    InvalidateDeck();
                } else if (isPgUp && n > 0) {
                    st.wepClassIndex = std::max(0, st.wepClassIndex - 8);
                    InvalidateDeck();
                } else if (isPgDn && n > 0) {
                    st.wepClassIndex = std::min(n - 1, st.wepClassIndex + 8);
                    InvalidateDeck();
                } else if (isHome && n > 0) {
                    st.wepClassIndex = 0;
                    InvalidateDeck();
                } else if (isEnd && n > 0) {
                    st.wepClassIndex = n - 1;
                    InvalidateDeck();
                } else if ((isEnter || isRight) && n > 0) {
                    st.wepItemIndex = 0;
                    st.wepItemScroll = 0;
                    st.menuLevel = MenuLevel::WepList;
                    InvalidateDeck();
                }
            } else if (st.menuLevel == MenuLevel::WepList) {
                const auto& classes = catalog::WeaponClasses();
                const auto& allWeps = catalog::Weapons();
                if (classes.empty()) {
                    st.menuLevel = MenuLevel::Category;
                    InvalidateDeck();
                } else {
                    st.wepClassIndex = std::clamp(st.wepClassIndex, 0, static_cast<int>(classes.size()) - 1);
                    const auto& indices = classes[static_cast<size_t>(st.wepClassIndex)].indices;
                    const int n = static_cast<int>(indices.size());
                    if (n > 0) st.wepItemIndex = std::clamp(st.wepItemIndex, 0, n - 1);
                    if (vk == VK_ESCAPE) {
                        CloseAllOverlays(st);
                    } else if (isBack || isLeft) {
                        LeaveCategoryToHome(st);
                    } else if (isUp && n > 0) {
                        st.wepItemIndex = (st.wepItemIndex - 1 + n) % n;
                        InvalidateDeck();
                    } else if (isDown && n > 0) {
                        st.wepItemIndex = (st.wepItemIndex + 1) % n;
                        InvalidateDeck();
                    } else if (isPgUp && n > 0) {
                        st.wepItemIndex = std::max(0, st.wepItemIndex - 8);
                        InvalidateDeck();
                    } else if (isPgDn && n > 0) {
                        st.wepItemIndex = std::min(n - 1, st.wepItemIndex + 8);
                        InvalidateDeck();
                    } else if (isHome && n > 0) {
                        st.wepItemIndex = 0;
                        InvalidateDeck();
                    } else if (isEnd && n > 0) {
                        st.wepItemIndex = n - 1;
                        InvalidateDeck();
                    } else if (vk == VK_OEM_PLUS && n > 0) {
                        const auto& w = allWeps[indices[static_cast<size_t>(st.wepItemIndex)]];
                        char idBuf[16];
                        std::snprintf(idBuf, sizeof(idBuf), "%x", w.hash32);
                        const bool pinned = bridge::ToggleFavorite(st, "wep", idBuf, w.name.c_str());
                        showNotification(pinned ? "VItch: pinned weapon to Favorites" : "VItch: unpinned from Favorites");
                        InvalidateDeck();
                    } else if (isEnter && n > 0) {
                        const auto& w = allWeps[indices[static_cast<size_t>(st.wepItemIndex)]];
                        features::GiveWeaponByHash(st, w.hash32, w.name.c_str());
                    }
                }
            } else if (st.menuLevel == MenuLevel::VehParts) {
                const int n = static_cast<int>(st.modShopParts.size());
                if (n > 0) st.vehPartIndex = std::clamp(st.vehPartIndex, 0, n - 1);
                if (vk == VK_ESCAPE) {
                    CloseAllOverlays(st);
                } else if (isBack || isLeft) {
                    LeaveCategoryToHome(st);
                } else if (isUp && n > 0) {
                    st.vehPartIndex = (st.vehPartIndex - 1 + n) % n;
                    InvalidateDeck();
                } else if (isDown && n > 0) {
                    st.vehPartIndex = (st.vehPartIndex + 1) % n;
                    InvalidateDeck();
                } else if (isPgUp && n > 0) {
                    st.vehPartIndex = std::max(0, st.vehPartIndex - 8);
                    InvalidateDeck();
                } else if (isPgDn && n > 0) {
                    st.vehPartIndex = std::min(n - 1, st.vehPartIndex + 8);
                    InvalidateDeck();
                } else if (isEnter && n > 0) {
                    const auto& p = st.modShopParts[static_cast<size_t>(st.vehPartIndex)];
                    features::ToggleVehiclePart(st, p.id, p.name.c_str());
                }
            } else if (st.menuLevel == MenuLevel::Landmarks) {
                const auto& lms = catalog::Landmarks();
                const int n = static_cast<int>(lms.size());
                if (n > 0) st.landmarkIndex = std::clamp(st.landmarkIndex, 0, n - 1);
                if (vk == VK_ESCAPE) {
                    CloseAllOverlays(st);
                } else if (isBack || isLeft) {
                    LeaveCategoryToHome(st);
                } else if (isUp && n > 0) {
                    st.landmarkIndex = (st.landmarkIndex - 1 + n) % n;
                    InvalidateDeck();
                } else if (isDown && n > 0) {
                    st.landmarkIndex = (st.landmarkIndex + 1) % n;
                    InvalidateDeck();
                } else if (isPgUp && n > 0) {
                    st.landmarkIndex = std::max(0, st.landmarkIndex - 8);
                    InvalidateDeck();
                } else if (isPgDn && n > 0) {
                    st.landmarkIndex = std::min(n - 1, st.landmarkIndex + 8);
                    InvalidateDeck();
                } else if (isHome && n > 0) {
                    st.landmarkIndex = 0;
                    InvalidateDeck();
                } else if (isEnd && n > 0) {
                    st.landmarkIndex = n - 1;
                    InvalidateDeck();
                } else if (vk == VK_OEM_PLUS && n > 0) {
                    const auto& lm = lms[static_cast<size_t>(st.landmarkIndex)];
                    char idBuf[16];
                    std::snprintf(idBuf, sizeof(idBuf), "%d", st.landmarkIndex);
                    const bool pinned = bridge::ToggleFavorite(st, "landmark", idBuf, lm.name);
                    showNotification(pinned ? "VItch: pinned landmark to Favorites" : "VItch: unpinned from Favorites");
                    InvalidateDeck();
                } else if (isEnter && n > 0) {
                    const auto& lm = lms[static_cast<size_t>(st.landmarkIndex)];
                    features::SafeTeleportTo(st, Vector3{lm.x, lm.y, lm.z, 0.0f}, NAN, true, lm.name);
                }
            } else {
                // MenuLevel::Category
                auto rows = BuildTabRows(st);
                const int totalRows = static_cast<int>(rows.size());
                if (totalRows > 0) st.selectedIndex = EnsureSelectable(rows, st.selectedIndex, 1);
                else st.selectedIndex = 0;

                if (vk == VK_ESCAPE) {
                    SaveMenuCursor(st);
                    CloseAllOverlays(st);
                } else if (isBack) {
                    LeaveCategoryToHome(st);
                } else if (isUp && totalRows > 0) {
                    st.selectedIndex = StepSelectable(rows, st.selectedIndex, -1);
                    SaveMenuCursor(st);
                    InvalidateDeck();
                } else if (isDown && totalRows > 0) {
                    st.selectedIndex = StepSelectable(rows, st.selectedIndex, 1);
                    SaveMenuCursor(st);
                    InvalidateDeck();
                } else if (isPgUp && totalRows > 0) {
                    st.selectedIndex = PageSelectable(rows, st.selectedIndex, -8);
                    SaveMenuCursor(st);
                    InvalidateDeck();
                } else if (isPgDn && totalRows > 0) {
                    st.selectedIndex = PageSelectable(rows, st.selectedIndex, 8);
                    SaveMenuCursor(st);
                    InvalidateDeck();
                } else if (isHome && totalRows > 0) {
                    st.selectedIndex = EnsureSelectable(rows, 0, 1);
                    SaveMenuCursor(st);
                    InvalidateDeck();
                } else if (isEnd && totalRows > 0) {
                    st.selectedIndex = EnsureSelectable(rows, totalRows - 1, -1);
                    SaveMenuCursor(st);
                    InvalidateDeck();
                } else if (isLeft && totalRows > 0) {
                    const auto& row = rows[static_cast<size_t>(st.selectedIndex)];
                    if (row.onStep) {
                        row.onStep(-1);
                        InvalidateDeck();
                    } else {
                        LeaveCategoryToHome(st);
                    }
                } else if (isRight && totalRows > 0) {
                    const auto& row = rows[static_cast<size_t>(st.selectedIndex)];
                    if (row.onStep) {
                        row.onStep(1);
                        InvalidateDeck();
                    } else if (row.kind == RowKind::Submenu && row.onActivate) {
                        row.onActivate();
                        InvalidateDeck();
                    }
                } else if (isEnter && totalRows > 0) {
                    const auto& row = rows[static_cast<size_t>(st.selectedIndex)];
                    if (row.onActivate) {
                        row.onActivate();
                        InvalidateDeck();
                    }
                }
            }
        }
    }
}

void ProcessPad(VItchState& st) {
    // Back off disconnected controller probing to 2 Hz (avoids Windows XInput disconnected-slot frame stalls).
    static bool s_padDisconnected = false;
    static ULONGLONG s_lastPadProbeMs = 0;
    if (s_padDisconnected) {
        const ULONGLONG nowProbe = GetTickCount64();
        if (nowProbe - s_lastPadProbeMs < 500ULL) return;
        s_lastPadProbeMs = nowProbe;
    }

    VhPad pad{};
    if (!getPadState(&pad)) {
        s_padDisconnected = true;
        s_lastPadProbeMs = GetTickCount64();
        g_prevPadButtons = 0;
        g_padRepeatDirY = 0;
        g_padRepeatDirX = 0;
        g_prevLT = false;
        g_prevRT = false;
        return;
    }
    s_padDisconnected = false;

    const WORD pressed = static_cast<WORD>(pad.buttons & ~g_prevPadButtons);
    g_prevPadButtons = pad.buttons;

    const bool ltDown = pad.leftTrigger > 120;
    const bool rtDown = pad.rightTrigger > 120;
    const bool ltPressed = ltDown && !g_prevLT;
    const bool rtPressed = rtDown && !g_prevRT;
    g_prevLT = ltDown;
    g_prevRT = rtDown;

    WORD holdBtn = XINPUT_GAMEPAD_RIGHT_SHOULDER;
    WORD tapBtn = XINPUT_GAMEPAD_A;
    switch (st.padCombo) {
        case PadToggleCombo::R3DpadRight: holdBtn = XINPUT_GAMEPAD_RIGHT_THUMB;    tapBtn = XINPUT_GAMEPAD_DPAD_RIGHT; break;
        case PadToggleCombo::RbDpadRight: holdBtn = XINPUT_GAMEPAD_RIGHT_SHOULDER; tapBtn = XINPUT_GAMEPAD_DPAD_RIGHT; break;
        case PadToggleCombo::L3R3:        holdBtn = XINPUT_GAMEPAD_LEFT_THUMB;     tapBtn = XINPUT_GAMEPAD_RIGHT_THUMB; break;
        case PadToggleCombo::RbA:
        default:                          holdBtn = XINPUT_GAMEPAD_RIGHT_SHOULDER; tapBtn = XINPUT_GAMEPAD_A; break;
    }

    if (!st.deckOpen && !st.paletteOpen) {
        uint32_t holdMask = 0;
        if (pad.buttons & holdBtn) holdMask |= tapBtn;
        if (pad.buttons & tapBtn)  holdMask |= holdBtn;
        if (holdMask != 0) {
            holdGamePad(st.module, "VItch", holdMask);
        }
    }
    const bool comboFired = ((pad.buttons & holdBtn) && (pressed & tapBtn)) ||
                            ((pad.buttons & tapBtn) && (pressed & holdBtn));
    if (comboFired) {
        holdGamePad(st.module, "VItch", holdBtn | tapBtn);
        if (holdBtn == XINPUT_GAMEPAD_RIGHT_SHOULDER) {
            CancelAccidentalCover();
        }
        st.cleanRecordingMode = false;
        ToggleDeck(st);
        return;
    }

    if (!st.deckOpen && !st.paletteOpen) {
        g_padRepeatDirY = 0;
        g_padRepeatDirX = 0;
        return;
    }

    holdGamePad(st.module, "VItch",
                XINPUT_GAMEPAD_LEFT_SHOULDER | XINPUT_GAMEPAD_RIGHT_SHOULDER |
                XINPUT_GAMEPAD_X | XINPUT_GAMEPAD_Y |
                VH_PADMASK_LEFT_STICK | VH_PADMASK_LT | VH_PADMASK_RT);

    const ULONGLONG now = GetTickCount64();
    int rawY = 0;
    if ((pad.buttons & XINPUT_GAMEPAD_DPAD_UP) || pad.thumbLY > 16000) rawY = -1;
    else if ((pad.buttons & XINPUT_GAMEPAD_DPAD_DOWN) || pad.thumbLY < -16000) rawY = 1;

    int rawX = 0;
    if (pad.buttons & XINPUT_GAMEPAD_DPAD_LEFT) rawX = -1;
    else if (pad.buttons & XINPUT_GAMEPAD_DPAD_RIGHT) rawX = 1;

    int stepY = 0;
    if (rawY == 0) {
        g_padRepeatDirY = 0;
    } else if (rawY != g_padRepeatDirY) {
        g_padRepeatDirY = rawY;
        g_padRepeatNextY = now + 260;
        stepY = rawY;
    } else if (now >= g_padRepeatNextY) {
        g_padRepeatNextY = now + 62;
        stepY = rawY;
    }

    int stepX = 0;
    if (rawX == 0) {
        g_padRepeatDirX = 0;
    } else if (rawX != g_padRepeatDirX) {
        g_padRepeatDirX = rawX;
        g_padRepeatNextX = now + 260;
        stepX = rawX;
    } else if (now >= g_padRepeatNextX) {
        g_padRepeatNextX = now + 62;
        stepX = rawX;
    }

    if (st.paletteOpen) {
        const auto& items = GetPaletteResults(st);
        const int count = static_cast<int>(items.size());
        if (pressed & XINPUT_GAMEPAD_B) {
            CloseAllOverlays(st);
        } else if (stepY < 0 && count > 0) {
            st.paletteSelection = (st.paletteSelection - 1 + count) % count;
            InvalidatePalette();
        } else if (stepY > 0 && count > 0) {
            st.paletteSelection = (st.paletteSelection + 1) % count;
            InvalidatePalette();
        } else if (pressed & XINPUT_GAMEPAD_A) {
            if (count > 0) {
                const int idx = std::clamp(st.paletteSelection, 0, count - 1);
                auto fn = items[static_cast<size_t>(idx)].run;
                CloseAllOverlays(st);
                if (fn) fn();
            } else {
                CloseAllOverlays(st);
            }
        }
        return;
    }

    st.activeTab = std::clamp(st.activeTab, 0, kHomeTabCount - 1);

    if (pressed & XINPUT_GAMEPAD_X) {
        SaveMenuCursor(st);
        TogglePalette(st);
        return;
    }

    if (st.menuLevel != MenuLevel::Home && (pressed & (XINPUT_GAMEPAD_LEFT_SHOULDER | XINPUT_GAMEPAD_RIGHT_SHOULDER))) {
        SaveMenuCursor(st);
        const int dir = (pressed & XINPUT_GAMEPAD_LEFT_SHOULDER) ? -1 : 1;
        EnterCategory(st, (st.activeTab + dir + kHomeTabCount) % kHomeTabCount);
        return;
    }

    if (st.menuLevel == MenuLevel::Home) {
        if (pressed & XINPUT_GAMEPAD_B) {
            CloseAllOverlays(st);
        } else if (stepY < 0) {
            st.activeTab = (st.activeTab + kHomeTabCount - 1) % kHomeTabCount;
            InvalidateDeck();
        } else if (stepY > 0) {
            st.activeTab = (st.activeTab + 1) % kHomeTabCount;
            InvalidateDeck();
        } else if ((pressed & XINPUT_GAMEPAD_A) || stepX > 0) {
            EnterCategory(st, st.activeTab);
        }
        return;
    }

    if (st.menuLevel == MenuLevel::VehClasses) {
        const auto& classes = catalog::VehicleClasses();
        const int n = static_cast<int>(classes.size());
        if ((pressed & XINPUT_GAMEPAD_B) || stepX < 0) {
            LeaveCategoryToHome(st);
        } else if (ltPressed && n > 0) {
            st.vehClassIndex = std::max(0, st.vehClassIndex - 8);
            InvalidateDeck();
        } else if (rtPressed && n > 0) {
            st.vehClassIndex = std::min(n - 1, st.vehClassIndex + 8);
            InvalidateDeck();
        } else if (stepY < 0 && n > 0) {
            st.vehClassIndex = (st.vehClassIndex - 1 + n) % n;
            InvalidateDeck();
        } else if (stepY > 0 && n > 0) {
            st.vehClassIndex = (st.vehClassIndex + 1) % n;
            InvalidateDeck();
        } else if (((pressed & XINPUT_GAMEPAD_A) || stepX > 0) && n > 0) {
            st.vehItemIndex = 0;
            st.vehItemScroll = 0;
            st.menuLevel = MenuLevel::VehList;
            InvalidateDeck();
        }
        return;
    }

    if (st.menuLevel == MenuLevel::VehList) {
        const auto& classes = catalog::VehicleClasses();
        const auto& allVehs = catalog::Vehicles();
        if (classes.empty()) {
            st.menuLevel = MenuLevel::Category;
            InvalidateDeck();
            return;
        }
        st.vehClassIndex = std::clamp(st.vehClassIndex, 0, static_cast<int>(classes.size()) - 1);
        const auto& indices = classes[static_cast<size_t>(st.vehClassIndex)].indices;
        const int n = static_cast<int>(indices.size());
        if (n > 0) st.vehItemIndex = std::clamp(st.vehItemIndex, 0, n - 1);

        if ((pressed & XINPUT_GAMEPAD_B) || stepX < 0) {
            LeaveCategoryToHome(st);
        } else if (ltPressed && n > 0) {
            st.vehItemIndex = std::max(0, st.vehItemIndex - 8);
            InvalidateDeck();
        } else if (rtPressed && n > 0) {
            st.vehItemIndex = std::min(n - 1, st.vehItemIndex + 8);
            InvalidateDeck();
        } else if (stepY < 0 && n > 0) {
            st.vehItemIndex = (st.vehItemIndex - 1 + n) % n;
            InvalidateDeck();
        } else if (stepY > 0 && n > 0) {
            st.vehItemIndex = (st.vehItemIndex + 1) % n;
            InvalidateDeck();
        } else if ((pressed & XINPUT_GAMEPAD_A) && n > 0) {
            const auto& v = allVehs[indices[static_cast<size_t>(st.vehItemIndex)]];
            features::SpawnVehicleByKey(st, v.key64, v.name.c_str());
        } else if ((stepX > 0 || (pressed & XINPUT_GAMEPAD_Y)) && n > 0) {
            const auto& v = allVehs[indices[static_cast<size_t>(st.vehItemIndex)]];
            st.favoriteVehicleKey = v.key64;
            st.favoriteVehicleName = v.name;
            bridge::SaveConfig(st);
            InvalidateDeck();
            char msg[96];
            std::snprintf(msg, sizeof(msg), "VItch: favorite vehicle -> %s", v.name.c_str());
            showNotification(msg);
        }
        return;
    }

    if (st.menuLevel == MenuLevel::WepClasses) {
        const auto& classes = catalog::WeaponClasses();
        const int n = static_cast<int>(classes.size());
        if ((pressed & XINPUT_GAMEPAD_B) || stepX < 0) {
            LeaveCategoryToHome(st);
        } else if (ltPressed && n > 0) {
            st.wepClassIndex = std::max(0, st.wepClassIndex - 8);
            InvalidateDeck();
        } else if (rtPressed && n > 0) {
            st.wepClassIndex = std::min(n - 1, st.wepClassIndex + 8);
            InvalidateDeck();
        } else if (stepY < 0 && n > 0) {
            st.wepClassIndex = (st.wepClassIndex - 1 + n) % n;
            InvalidateDeck();
        } else if (stepY > 0 && n > 0) {
            st.wepClassIndex = (st.wepClassIndex + 1) % n;
            InvalidateDeck();
        } else if (((pressed & XINPUT_GAMEPAD_A) || stepX > 0) && n > 0) {
            st.wepItemIndex = 0;
            st.wepItemScroll = 0;
            st.menuLevel = MenuLevel::WepList;
            InvalidateDeck();
        }
        return;
    }

    if (st.menuLevel == MenuLevel::WepList) {
        const auto& classes = catalog::WeaponClasses();
        const auto& allWeps = catalog::Weapons();
        if (classes.empty()) {
            st.menuLevel = MenuLevel::Category;
            InvalidateDeck();
            return;
        }
        st.wepClassIndex = std::clamp(st.wepClassIndex, 0, static_cast<int>(classes.size()) - 1);
        const auto& indices = classes[static_cast<size_t>(st.wepClassIndex)].indices;
        const int n = static_cast<int>(indices.size());
        if (n > 0) st.wepItemIndex = std::clamp(st.wepItemIndex, 0, n - 1);

        if ((pressed & XINPUT_GAMEPAD_B) || stepX < 0) {
            LeaveCategoryToHome(st);
        } else if (ltPressed && n > 0) {
            st.wepItemIndex = std::max(0, st.wepItemIndex - 8);
            InvalidateDeck();
        } else if (rtPressed && n > 0) {
            st.wepItemIndex = std::min(n - 1, st.wepItemIndex + 8);
            InvalidateDeck();
        } else if (stepY < 0 && n > 0) {
            st.wepItemIndex = (st.wepItemIndex - 1 + n) % n;
            InvalidateDeck();
        } else if (stepY > 0 && n > 0) {
            st.wepItemIndex = (st.wepItemIndex + 1) % n;
            InvalidateDeck();
        } else if ((pressed & XINPUT_GAMEPAD_A) && n > 0) {
            const auto& w = allWeps[indices[static_cast<size_t>(st.wepItemIndex)]];
            features::GiveWeaponByHash(st, w.hash32, w.name.c_str());
        }
        return;
    }

    if (st.menuLevel == MenuLevel::VehParts) {
        const int n = static_cast<int>(st.modShopParts.size());
        if (n > 0) st.vehPartIndex = std::clamp(st.vehPartIndex, 0, n - 1);
        if ((pressed & XINPUT_GAMEPAD_B) || stepX < 0) {
            LeaveCategoryToHome(st);
        } else if (ltPressed && n > 0) {
            st.vehPartIndex = std::max(0, st.vehPartIndex - 8);
            InvalidateDeck();
        } else if (rtPressed && n > 0) {
            st.vehPartIndex = std::min(n - 1, st.vehPartIndex + 8);
            InvalidateDeck();
        } else if (stepY < 0 && n > 0) {
            st.vehPartIndex = (st.vehPartIndex - 1 + n) % n;
            InvalidateDeck();
        } else if (stepY > 0 && n > 0) {
            st.vehPartIndex = (st.vehPartIndex + 1) % n;
            InvalidateDeck();
        } else if ((pressed & XINPUT_GAMEPAD_A) && n > 0) {
            const auto& p = st.modShopParts[static_cast<size_t>(st.vehPartIndex)];
            features::ToggleVehiclePart(st, p.id, p.name.c_str());
        }
        return;
    }

    if (st.menuLevel == MenuLevel::Landmarks) {
        const auto& lms = catalog::Landmarks();
        const int n = static_cast<int>(lms.size());
        if (n > 0) st.landmarkIndex = std::clamp(st.landmarkIndex, 0, n - 1);

        if ((pressed & XINPUT_GAMEPAD_B) || stepX < 0) {
            LeaveCategoryToHome(st);
        } else if (ltPressed && n > 0) {
            st.landmarkIndex = std::max(0, st.landmarkIndex - 8);
            InvalidateDeck();
        } else if (rtPressed && n > 0) {
            st.landmarkIndex = std::min(n - 1, st.landmarkIndex + 8);
            InvalidateDeck();
        } else if (stepY < 0 && n > 0) {
            st.landmarkIndex = (st.landmarkIndex - 1 + n) % n;
            InvalidateDeck();
        } else if (stepY > 0 && n > 0) {
            st.landmarkIndex = (st.landmarkIndex + 1) % n;
            InvalidateDeck();
        } else if ((pressed & XINPUT_GAMEPAD_A) && n > 0) {
            const auto& lm = lms[static_cast<size_t>(st.landmarkIndex)];
            features::SafeTeleportTo(st, Vector3{lm.x, lm.y, lm.z, 0.0f}, NAN, true, lm.name);
        }
        return;
    }

    // MenuLevel::Category — only build rows when an input actually fired!
    const bool anyInput = (pressed & (XINPUT_GAMEPAD_B | XINPUT_GAMEPAD_A)) ||
                          ltPressed || rtPressed || (stepY != 0) || (stepX != 0);
    if (!anyInput) return;

    auto rows = BuildTabRows(st);
    const int totalRows = static_cast<int>(rows.size());
    if (totalRows > 0) st.selectedIndex = EnsureSelectable(rows, st.selectedIndex, 1);
    else st.selectedIndex = 0;

    if (pressed & XINPUT_GAMEPAD_B) {
        LeaveCategoryToHome(st);
    } else if (ltPressed && totalRows > 0) {
        st.selectedIndex = PageSelectable(rows, st.selectedIndex, -8);
        SaveMenuCursor(st);
        InvalidateDeck();
    } else if (rtPressed && totalRows > 0) {
        st.selectedIndex = PageSelectable(rows, st.selectedIndex, 8);
        SaveMenuCursor(st);
        InvalidateDeck();
    } else if (stepY < 0 && totalRows > 0) {
        st.selectedIndex = StepSelectable(rows, st.selectedIndex, -1);
        SaveMenuCursor(st);
        InvalidateDeck();
    } else if (stepY > 0 && totalRows > 0) {
        st.selectedIndex = StepSelectable(rows, st.selectedIndex, 1);
        SaveMenuCursor(st);
        InvalidateDeck();
    } else if (stepX < 0 && totalRows > 0) {
        const auto& row = rows[static_cast<size_t>(st.selectedIndex)];
        if (row.onStep) {
            row.onStep(-1);
            InvalidateDeck();
        } else {
            LeaveCategoryToHome(st);
        }
    } else if (stepX > 0 && totalRows > 0) {
        const auto& row = rows[static_cast<size_t>(st.selectedIndex)];
        if (row.onStep) {
            row.onStep(1);
            InvalidateDeck();
        } else if (row.kind == RowKind::Submenu && row.onActivate) {
            row.onActivate();
            InvalidateDeck();
        }
    } else if ((pressed & XINPUT_GAMEPAD_A) && totalRows > 0) {
        const auto& row = rows[static_cast<size_t>(st.selectedIndex)];
        if (row.onActivate) {
            row.onActivate();
            InvalidateDeck();
        }
    }
}

}  // namespace

void InitStyles(HMODULE mod) {
    RefreshAspectRatio();
    g_headerLogoTex = assets::LoadBrandTexture(mod, "VItch_header.png", assets::kResHeaderPng);
}

void InvalidateAllLayers() {
    g_deckDirty = true;
    g_paletteDirty = true;
    g_microHudLastTheme = -1;
    g_speedoLastTheme = -1;
}

void Shutdown() {
    if (g_mouseReleasedForMenu) {
        while (g_showCursorDelta > 0) {
            ShowCursor(FALSE);
            --g_showCursorDelta;
        }
        ClipCursor(nullptr);
        g_mouseReleasedForMenu = false;
        g_hadSavedClipRect = false;
    }
    if (g_headerLogoTex >= 0) { releaseTexture(g_headerLogoTex); g_headerLogoTex = -1; }
    if (g_deckLayer > 0)     { layerFree(g_deckLayer);     g_deckLayer = 0; }
    if (g_paletteLayer > 0)  { layerFree(g_paletteLayer);  g_paletteLayer = 0; }
    if (g_microHudLayer > 0) { layerFree(g_microHudLayer); g_microHudLayer = 0; }
    if (g_speedoLayer > 0)   { layerFree(g_speedoLayer);   g_speedoLayer = 0; }
}

void OnKeyEvent(DWORD vk, BOOL wasDown, BOOL isUp) {
    if (isUp) return;
    if (vk >= 0xC3 && vk <= 0xDA) return;
    if (wasDown) {
        const bool repeatable =
            vk == VK_UP || vk == VK_DOWN || vk == VK_LEFT || vk == VK_RIGHT ||
            vk == VK_PRIOR || vk == VK_NEXT || vk == VK_BACK ||
            vk == VK_NUMPAD8 || vk == VK_NUMPAD2 || vk == VK_NUMPAD4 || vk == VK_NUMPAD6;
        if (!repeatable) return;
    }
    std::lock_guard<std::mutex> lock(g_keyMutex);
    if (g_keyQueue.size() < 64) {
        g_keyQueue.push_back(QueuedKey{vk, true});
        g_hasQueuedKeys.store(true, std::memory_order_release);
    }
}

void ToggleDeck(VItchState& st) {
    st.deckOpen = !st.deckOpen;
    if (st.deckOpen) {
        st.paletteOpen = false;
        if (st.whatsNewPending) {
            st.whatsNewPending = false;
            st.showWhatsNewCard = true;
            st.lastSeenVersion = VITCH_VERSION_STR;
            bridge::SaveConfig(st);
        }
    } else {
        st.showWhatsNewCard = false;
        bridge::SaveRememberedOptions(st);
    }
    InvalidateDeck();
    SyncInputOwner(st);
    bridge::EmitStateSnapshot(st);
}

void TogglePalette(VItchState& st) {
    st.paletteOpen = !st.paletteOpen;
    if (st.paletteOpen) {
        st.deckOpen = false;
        st.paletteQuery.clear();
        st.paletteSelection = 0;
        InvalidatePalette(true);
    }
    SyncInputOwner(st);
    bridge::EmitStateSnapshot(st);
}

void CloseAllOverlays(VItchState& st) {
    if (st.deckOpen) bridge::SaveRememberedOptions(st);
    st.deckOpen = false;
    st.paletteOpen = false;
    SyncInputOwner(st);
    bridge::EmitStateSnapshot(st);
}

void HandleInputAndRender(VItchState& st) {
    // Keep the menu toggle key (default F6) from leaking to launcher/game mouse-capture toggles.
    blockGameKey(st.openKeyVk);

    ProcessKeys(st);
    ProcessPad(st);

    // Keep OS cursor unclipped while VItch menu/palette is open.
    if (g_mouseReleasedForMenu && IsOwnGameWindowForeground()) {
        ClipCursor(nullptr);
    }

    // Clean Recording Mode (F9): zero draw calls submitted — completely invisible to OBS/captures.
    if (st.cleanRecordingMode) return;

    if (st.deckOpen || st.paletteOpen || st.showSpeedometer || st.showMicroHud) {
        RefreshAspectRatio();
    }

    if (st.deckOpen && !st.paletteOpen) {
        BlockDeckNavigationKeys();
    }

    const ThemeColors& th = GetTheme(st.theme);

    if (st.paletteOpen) {
        DrawPalette(st, th);
    } else if (st.deckOpen) {
        spooner::DrawSpoonerGizmo(st);
        DrawDeck(st, th);
    } else {
        DrawWorldEsp(st, th);
        DrawSpeedometer(st, th);
        DrawMicroHud(st, th);
        DrawLaserInspector(st, th);
        if (st.aimAssistEnabled && st.aimAssistDrawFov) {
            constexpr int kSegs = 24;
            constexpr float kTwoPi = 6.2831853f;
            const float rx = st.aimAssistFov;
            const float ry = st.aimAssistFov * g_aspectRatio;
            for (int i = 0; i < kSegs; ++i) {
                const float a0 = (static_cast<float>(i) / kSegs) * kTwoPi;
                const float a1 = (static_cast<float>(i + 1) / kSegs) * kTwoPi;
                drawLine(0.5f + std::cos(a0) * rx, 0.5f + std::sin(a0) * ry,
                         0.5f + std::cos(a1) * rx, 0.5f + std::sin(a1) * ry,
                         0.0012f, ScaleAlpha(th.accentAlt, 0.55f));
            }
        }
    }
}

}  // namespace vitch::ui
