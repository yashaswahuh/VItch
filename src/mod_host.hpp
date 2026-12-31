#pragma once

#include <cstddef>
#include <windows.h>

#include "vitch_types.hpp"

namespace vitch::mod_host {

// ---- Native ViceHook Mod & Lua Page Host (0 us when menu/palette closed) ----
void RefreshHostedModPagesIfDirty(VItchState& st);
void UseHostedItem(VItchState& st, int pageId, int itemIdx, int newValue);

// ---- Built-In ViceHook System & Mod Manager ----
void RefreshPluginProfiler(VItchState& st);
void ReenableSetAsidePlugin(VItchState& st, size_t rowIdx);
void RefreshSaveBackups(VItchState& st);
void QueueSaveBackupRestore(VItchState& st, size_t idx);
void CancelQueuedSaveRestore(VItchState& st);
void RefreshKeybindConflicts(VItchState& st);
void RefreshUpdates(VItchState& st, bool triggerCheck);

// ---- Custom Action Hotkeys (16 slots) & Named Config Profiles (8 slots) ----
const char* HotkeyActionName(int actionIdx) noexcept;
const char* VkShortName(int vk) noexcept;
int HotkeyActionCount() noexcept;
void LoadHotkeys(VItchState& st);
void SaveHotkeys(VItchState& st);
void RegisterHotkeyClaims(VItchState& st);
bool TryDispatchCustomHotkey(VItchState& st, DWORD vk);
void CycleSlotVk(VItchState& st, size_t slot, int delta);
void CycleSlotAction(VItchState& st, size_t slot, int delta);

void SaveConfigProfile(VItchState& st, int slot);
void LoadConfigProfile(VItchState& st, int slot);

// ---- Native GTA VI Pause Menu Row ----
void RegisterPauseRow(VItchState& st);
void UnregisterPauseRow(VItchState& st);

}  // namespace vitch::mod_host
