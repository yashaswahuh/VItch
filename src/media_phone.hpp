#pragma once

#include <cstddef>
#include <filesystem>
#include <string>

#include "vitch_types.hpp"

namespace vitch::media_phone {

// Zero-idle-cost tick for 3D Boombox tracking, IRL Radio Streams & Interactive Phone App.
void TickMediaAndPhone(VItchState& st);

// Multi-Station Custom Radio (VItch FM + user folders + IRL radio streams)
std::filesystem::path GetRadioRootDir();
bool IsSafeStationId(const std::string& id);
void ScanAndRegisterRadioStations(VItchState& st, bool notify = true);
void TuneRadioStation(VItchState& st, size_t idx);
void RemoveAllRadioStations(VItchState& st);

// Custom Radio Station CRUD & Icon management (returns station id on success, empty on failure)
std::string UpsertCustomRadioStation(VItchState& st,
                                     const std::string& id,
                                     const std::string& name,
                                     const std::string& sourceType,
                                     const std::string& source,
                                     std::string* errOut = nullptr);
bool DeleteCustomRadioStation(VItchState& st, const std::string& id, std::string* errOut = nullptr);
std::filesystem::path ResolveStationIconPath(const VItchState& st, const std::string& id);
bool SaveStationCustomIcon(VItchState& st,
                           const std::string& id,
                           const void* bytes,
                           size_t len,
                           bool isJpeg,
                           std::string* errOut = nullptr);
bool DeleteStationCustomIcon(VItchState& st, const std::string& id);

// IRL Radio Stream playback controls
void SetRadioStreamVolume(VItchState& st, float vol);
void StopRadioStream(VItchState& st);

// 3D Spatial World Boombox / Car Speaker
void ScanBoomboxTracks(VItchState& st);
void StartBoombox(VItchState& st, bool attachToVehicle);
void NextBoomboxTrack(VItchState& st);
void StopBoombox(VItchState& st);
void SetBoomboxVolume(VItchState& st, float vol);
void SetBoomboxRange(VItchState& st, float range);

// Live Phone Comms Feed (Read-Only: phoneCall, phoneThreads, phoneReminders)
void RefreshPhoneComms(VItchState& st);

// Cleanup on F8 / unload
void CleanupMediaAndPhone(VItchState& st, bool fromUnload);

}  // namespace vitch::media_phone
