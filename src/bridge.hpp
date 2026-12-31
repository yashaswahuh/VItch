#pragma once

#include "vitch_types.hpp"

namespace vitch::bridge {

// Load & save user preferences and bookmarks from VItch.ini (never touches game files).
void LoadConfig(VItchState& st);
void SaveConfig(const VItchState& st);
void SaveBookmarks(const VItchState& st);
void SaveGarage(const VItchState& st);
void SaveOutfits(const VItchState& st);
void SaveLoadouts(const VItchState& st);
void SaveRememberedOptions(const VItchState& st);
void ApplyRememberedOptionsIfReady(VItchState& st);
void SaveFavorites(const VItchState& st);
bool IsFavorite(const VItchState& st, const char* kind, const char* id);
bool ToggleFavorite(VItchState& st, const char* kind, const char* id, const char* label);
void SaveModelHandlings(const VItchState& st);
void SaveMoneyLedger(const VItchState& st);
const ModelHandlingRecord* FindModelHandling(const VItchState& st, uint64_t modelKey);
void UpsertModelHandling(VItchState& st, uint64_t modelKey);

// Poll external VItch.ini edits (via ViceHook configVersion).
void PollConfigHotReload(VItchState& st);

// Subscribe to ViceHook's cross-mod event bus (vitch:* + save_started/save_done).
void RegisterEventBus(VItchState& st);

// Emit VItch status snapshot on the event bus for Lua/Luau/JS extensions.
void EmitStateSnapshot(const VItchState& st);

}  // namespace vitch::bridge
