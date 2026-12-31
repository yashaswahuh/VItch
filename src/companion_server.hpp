#pragma once

#include <string>

#include "vitch_types.hpp"

namespace vitch::companion {

// Starts the opt-in LAN HTTP/SSE (:port) + UDP discovery (:47621) background server.
// Safe to call when already running (no-op). Zero overhead when never started.
void Start(VItchState& st);

// Stops the server cleanly and joins the worker thread. Safe to call when stopped.
void Stop(VItchState& st);

// Non-blocking stop safe for ViceHook's unloadHandlerRegister (never waits on locks/threads).
void StopForUnload(VItchState& st);

bool IsRunning() noexcept;

// Ensures server is started and generates a single-use 6-digit pairing code (120s TTL).
std::string BeginPairing(VItchState& st);

// Revokes the active mobile session token and notifies connected SSE listeners.
void DisconnectClient(VItchState& st);

// Called from ScriptMain each tick; instant no-op when server is stopped.
// Drains queued remote actions, refreshes cached game/phone snapshot, checks screenshots.
void TickCompanion(VItchState& st);

}  // namespace vitch::companion
