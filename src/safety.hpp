#pragma once

#include "vitch_types.hpp"
#include "logger.hpp"

namespace vitch::safety {

// Low-level Win32 SEH wrapper (no C++ unwinding inside __try).
bool SafeCallRaw(void (*fn)(void*), void* ctx, unsigned long* outExceptionCode,
                 const char* moduleName = nullptr, const char* label = nullptr,
                 int nextFaultCount = 0) noexcept;

// Execute any callable isolated under a specific module's fault budget.
// After 3 SEH faults in one module, ONLY that module is disabled so VItch and
// the game keep running cleanly.
template <typename Fn>
bool RunGuarded(ModuleId mod, const char* label, Fn&& fn) noexcept {
    auto& st = State();
    auto& mf = st.moduleFaults[static_cast<int>(mod)];
    if (mf.disabled) return false;

    using RawFn = std::remove_reference_t<Fn>;
    auto thunk = [](void* p) {
        (*static_cast<RawFn*>(p))();
    };
    unsigned long code = 0;
    if (SafeCallRaw(thunk, &fn, &code, ModuleName(mod), label, mf.faults + 1)) return true;

    mf.faults++;
    mf.lastCode = code;
    char msg[256];
    std::snprintf(msg, sizeof(msg), "VItch [%s] fault 0x%08lX in %s (%d/3)",
                  ModuleName(mod), code, label ? label : "op", mf.faults);
    modLog(msg);
    if (mf.faults >= 3) {
        mf.disabled = true;
        char note[200];
        std::snprintf(note, sizeof(note), "VItch: %s module isolated after 3 faults", ModuleName(mod));
        showNotification(note);
        modLog(note);
    }
    return false;
}

// Probe runtime capabilities (layer, build, ViceHook features) once game is ready.
void ProbeCapabilities(VItchState& st);

// Keep ViceHook's save holds active whenever VItch is in a save-sensitive state.
void TickSaveGuard(VItchState& st);

// Restore every native/world/player/camera modification VItch made and clean up
// VItch-owned entities. Safe for both in-game panic button (F8) and ViceHook's
// unloadHandlerRegister (zero WAIT calls).
void SanitizeAndRevertAll(VItchState& st, bool fromUnload);

// Reset fault counters so the user can re-enable an isolated module manually.
void ResetModuleFaults(VItchState& st);

// Save backup integration via ViceHook's official savesBackup/savesState APIs.
void TriggerSaveBackup(VItchState& st);
void RefreshSaveBackupStatus(VItchState& st);

// Returns true if any active VItch toggle requires Save Guard under current mode.
bool ComputeSaveRisk(const VItchState& st, std::string& outReason);

}  // namespace vitch::safety
