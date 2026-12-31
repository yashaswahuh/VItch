#pragma once

#include "vitch_types.hpp"

namespace vitch::ui {

// Initialize Direct2D / ViceHook styled text & brand logo textures once on script startup.
void InitStyles(HMODULE mod);

// Invalidate cached overlay layers (e.g. after config hot-reload).
void InvalidateAllLayers();

// Release cached ViceHook overlay layers cleanly on unload.
void Shutdown();

// Called from ViceHook keyboardHandler (no natives, no WAIT). Queues key events cleanly.
void OnKeyEvent(DWORD vk, BOOL wasDown, BOOL isUp);

// Per-frame input handling + overlay rendering (Deck, Command Palette, Micro-HUD, Inspector).
void HandleInputAndRender(VItchState& st);

// Programmatic toggles (used by hotkeys, ViceMenu bridge, or event bus).
void ToggleDeck(VItchState& st);
void TogglePalette(VItchState& st);
void CloseAllOverlays(VItchState& st);

}  // namespace vitch::ui
