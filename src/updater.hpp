#pragma once

#include <string>

namespace vitch {
struct VItchState;
}

namespace vitch::updater {

// Compare two semver strings (e.g. "v0.5.1" vs "0.5.0").
// Returns >0 if a > b, <0 if a < b, 0 if equal.
int CompareSemver(const std::string& a, const std::string& b) noexcept;

// Clean up any VItch.asi.old left over from a previous in-app update.
void CleanupPreviousBinary();

// Trigger an asynchronous GitHub Releases check (detached thread, zero script-fiber blocking).
// silent=true suppresses "up to date" / network error toasts (used on auto-launch check).
void CheckForUpdatesAsync(VItchState& st, bool silent);

// Trigger an asynchronous in-app download + atomic DLL replacement of VItch.asi & assets.
void InstallUpdateAsync(VItchState& st);

}  // namespace vitch::updater
