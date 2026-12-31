#pragma once

#include <windows.h>
#include <cstdint>
#include <string>

namespace vitch::logger {

enum class Level : int {
    Info = 0,
    Warn = 1,
    Error = 2,
    Fault = 3,
    Debug = 4,
};

// Initialize rolling log file beside VItch.asi (<modDir>\VItch\logs\VItch.log)
// and install pass-through vectored crash observer scoped to VItch.asi's image.
void Init(HMODULE mod);
void Shutdown();

void SetVerbose(bool verbose) noexcept;
bool IsVerbose() noexcept;

// Thread-safe log writer (always writes Info/Warn/Error/Fault; Debug only when verbose).
void Log(Level lvl, const char* tag, const char* msg);
void Logf(Level lvl, const char* tag, const char* fmt, ...);

// Record a lightweight action breadcrumb in memory (32-slot ring buffer, zero disk I/O).
void Breadcrumb(const char* action);

// Dump a detailed crash/fault report (<modDir>\VItch\logs\crash-YYYYMMDD-HHMMSS.log)
// with exception code, module+RVA, 16-frame stack backtrace, and recent breadcrumbs.
std::string WriteFaultReport(const char* moduleName, const char* label,
                             unsigned long exceptionCode, void* faultAddress,
                             const char* stateSummary);

// SEH filter helper invoked directly inside __except(...) in safety.cpp.
void RecordSehFault(const char* moduleName, const char* label,
                    PEXCEPTION_POINTERS ep, int nextFaultCount) noexcept;

// Return absolute path to <modDir>\VItch\logs directory (UTF-8).
std::string GetLogsDirUtf8();

// Helper: directory containing VItch.asi (wide string, no trailing slash).
std::wstring GetModDirWide();

}  // namespace vitch::logger
