#include "logger.hpp"

#include <array>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <mutex>
#include <sstream>
#include <vector>

namespace vitch::logger {

namespace {

std::mutex g_logMutex;
std::ofstream g_logFile;
std::wstring g_modDir;
std::wstring g_logsDir;
HMODULE g_selfModule = nullptr;
uintptr_t g_selfBase = 0;
size_t g_selfSize = 0;
PVOID g_vehHandle = nullptr;
std::atomic<bool> g_verbose{false};
std::atomic<bool> g_initialized{false};
std::atomic<bool> g_handlingCrash{false};

constexpr size_t kBreadcrumbCap = 32;
struct BreadcrumbEntry {
    DWORD tickMs = 0;
    char text[128]{};
};
std::array<BreadcrumbEntry, kBreadcrumbCap> g_breadcrumbs{};
size_t g_breadcrumbHead = 0;
size_t g_breadcrumbCount = 0;

std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), out.data(), n, nullptr, nullptr);
    return out;
}

void EnsureDir(const std::wstring& path) {
    CreateDirectoryW(path.c_str(), nullptr);
}

const char* LevelStr(Level lvl) noexcept {
    switch (lvl) {
        case Level::Info:  return "INFO";
        case Level::Warn:  return "WARN";
        case Level::Error: return "ERROR";
        case Level::Fault: return "FAULT";
        case Level::Debug: return "DEBUG";
        default:           return "INFO";
    }
}

std::string FormatTimestamp() {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%02u:%02u:%02u.%03u",
                  st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
    return buf;
}

std::string FormatAddressRva(void* addr) {
    if (!addr) return "0x0";
    HMODULE mod = nullptr;
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(addr), &mod) && mod) {
        wchar_t path[MAX_PATH] = {};
        if (GetModuleFileNameW(mod, path, MAX_PATH) > 0) {
            const wchar_t* name = path;
            for (const wchar_t* p = path; *p; ++p) {
                if (*p == L'\\' || *p == L'/') name = p + 1;
            }
            const uintptr_t rva = reinterpret_cast<uintptr_t>(addr) - reinterpret_cast<uintptr_t>(mod);
            char buf[320];
            std::snprintf(buf, sizeof(buf), "%s+0x%llX",
                          WideToUtf8(name).c_str(), static_cast<unsigned long long>(rva));
            return buf;
        }
    }
    char buf[48];
    std::snprintf(buf, sizeof(buf), "0x%llX", static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(addr)));
    return buf;
}

bool IsFatalCrashCode(DWORD code) noexcept {
    switch (code) {
        case EXCEPTION_ACCESS_VIOLATION:
        case EXCEPTION_ARRAY_BOUNDS_EXCEEDED:
        case EXCEPTION_DATATYPE_MISALIGNMENT:
        case EXCEPTION_FLT_DIVIDE_BY_ZERO:
        case EXCEPTION_ILLEGAL_INSTRUCTION:
        case EXCEPTION_IN_PAGE_ERROR:
        case EXCEPTION_INT_DIVIDE_BY_ZERO:
        case EXCEPTION_PRIV_INSTRUCTION:
        case EXCEPTION_STACK_OVERFLOW:
            return true;
        default:
            return false;
    }
}

LONG CALLBACK VectoredCrashObserver(PEXCEPTION_POINTERS ep) {
    if (!ep || !ep->ExceptionRecord || g_selfBase == 0 || g_selfSize == 0) {
        return EXCEPTION_CONTINUE_SEARCH;
    }
    const DWORD code = ep->ExceptionRecord->ExceptionCode;
    if (!IsFatalCrashCode(code)) {
        return EXCEPTION_CONTINUE_SEARCH;
    }
    const uintptr_t addr = reinterpret_cast<uintptr_t>(ep->ExceptionRecord->ExceptionAddress);
    if (addr < g_selfBase || addr >= (g_selfBase + g_selfSize)) {
        return EXCEPTION_CONTINUE_SEARCH;
    }
    if (g_handlingCrash.exchange(true)) {
        return EXCEPTION_CONTINUE_SEARCH;
    }
    WriteFaultReport("Unhandled", "vectored-observer", code,
                     ep->ExceptionRecord->ExceptionAddress, "fatal exception inside VItch.asi");
    g_handlingCrash.store(false);
    return EXCEPTION_CONTINUE_SEARCH;
}

}  // namespace

std::wstring GetModDirWide() {
    if (!g_modDir.empty()) return g_modDir;
    wchar_t path[MAX_PATH] = {};
    if (g_selfModule && GetModuleFileNameW(g_selfModule, path, MAX_PATH) > 0) {
        std::wstring s(path);
        const size_t slash = s.find_last_of(L"\\/");
        if (slash != std::wstring::npos) return s.substr(0, slash);
    }
    return L".";
}

std::string GetLogsDirUtf8() {
    return WideToUtf8(g_logsDir);
}

void Init(HMODULE mod) {
    std::lock_guard<std::mutex> lock(g_logMutex);
    if (g_initialized.load()) return;

    g_selfModule = mod;
    wchar_t path[MAX_PATH] = {};
    if (mod && GetModuleFileNameW(mod, path, MAX_PATH) > 0) {
        std::wstring s(path);
        const size_t slash = s.find_last_of(L"\\/");
        g_modDir = (slash != std::wstring::npos) ? s.substr(0, slash) : L".";

        // Determine VItch.asi image bounds from PE header (no Psapi dependency needed).
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(mod);
        if (dos->e_magic == IMAGE_DOS_SIGNATURE) {
            const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(
                reinterpret_cast<const uint8_t*>(mod) + dos->e_lfanew);
            if (nt->Signature == IMAGE_NT_SIGNATURE) {
                g_selfBase = reinterpret_cast<uintptr_t>(mod);
                g_selfSize = nt->OptionalHeader.SizeOfImage;
            }
        }
    } else {
        g_modDir = L".";
    }

    const std::wstring vitchDir = g_modDir + L"\\VItch";
    g_logsDir = vitchDir + L"\\logs";
    EnsureDir(vitchDir);
    EnsureDir(g_logsDir);

    // Rotate last 3 session logs: prev -> prev2, current -> prev.
    const std::wstring curLog   = g_logsDir + L"\\VItch.log";
    const std::wstring prevLog  = g_logsDir + L"\\VItch.prev.log";
    const std::wstring prev2Log = g_logsDir + L"\\VItch.prev2.log";
    DeleteFileW(prev2Log.c_str());
    MoveFileExW(prevLog.c_str(), prev2Log.c_str(), MOVEFILE_REPLACE_EXISTING);
    MoveFileExW(curLog.c_str(), prevLog.c_str(), MOVEFILE_REPLACE_EXISTING);

    g_logFile.open(curLog, std::ios::out | std::ios::trunc);
    if (g_logFile.is_open()) {
        SYSTEMTIME st{};
        GetLocalTime(&st);
        char header[256];
        std::snprintf(header, sizeof(header),
                      "=== VItch v%s Session Log (%04u-%02u-%02u %02u:%02u:%02u) ===\n",
                      VITCH_VERSION_STR, st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
        g_logFile << header;
        g_logFile.flush();
    }

    if (!g_vehHandle && g_selfBase != 0 && g_selfSize != 0) {
        g_vehHandle = AddVectoredExceptionHandler(0, VectoredCrashObserver);
    }

    g_initialized.store(true);
}

void Shutdown() {
    std::lock_guard<std::mutex> lock(g_logMutex);
    if (!g_initialized.load()) return;
    if (g_vehHandle) {
        RemoveVectoredExceptionHandler(g_vehHandle);
        g_vehHandle = nullptr;
    }
    if (g_logFile.is_open()) {
        g_logFile << "[" << FormatTimestamp() << "] [INFO] [Core] Session shutdown\n";
        g_logFile.flush();
        g_logFile.close();
    }
    g_initialized.store(false);
}

void SetVerbose(bool verbose) noexcept {
    g_verbose.store(verbose, std::memory_order_release);
}

bool IsVerbose() noexcept {
    return g_verbose.load(std::memory_order_acquire);
}

void Log(Level lvl, const char* tag, const char* msg) {
    if (lvl == Level::Debug && !g_verbose.load(std::memory_order_acquire)) return;
    std::lock_guard<std::mutex> lock(g_logMutex);
    if (!g_logFile.is_open()) return;
    g_logFile << "[" << FormatTimestamp() << "] [" << LevelStr(lvl) << "] ["
              << (tag ? tag : "Core") << "] " << (msg ? msg : "") << "\n";
    if (lvl != Level::Info && lvl != Level::Debug) {
        g_logFile.flush();
    }
}

void Logf(Level lvl, const char* tag, const char* fmt, ...) {
    if (lvl == Level::Debug && !g_verbose.load(std::memory_order_acquire)) return;
    if (!fmt) return;
    char buf[768];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    Log(lvl, tag, buf);
}

void Breadcrumb(const char* action) {
    if (!action || !action[0]) return;
    std::lock_guard<std::mutex> lock(g_logMutex);
    auto& slot = g_breadcrumbs[g_breadcrumbHead];
    slot.tickMs = GetTickCount();
    std::snprintf(slot.text, sizeof(slot.text), "%s", action);
    g_breadcrumbHead = (g_breadcrumbHead + 1) % kBreadcrumbCap;
    if (g_breadcrumbCount < kBreadcrumbCap) g_breadcrumbCount++;
}

std::string WriteFaultReport(const char* moduleName, const char* label,
                             unsigned long exceptionCode, void* faultAddress,
                             const char* stateSummary) {
    void* frames[16]{};
    const USHORT captured = CaptureStackBackTrace(1, 16, frames, nullptr);

    SYSTEMTIME st{};
    GetLocalTime(&st);
    wchar_t fname[96];
    std::swprintf(fname, 96, L"crash-%04u%02u%02u-%02u%02u%02u.log",
                  st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);

    std::lock_guard<std::mutex> lock(g_logMutex);
    if (g_logsDir.empty()) return {};
    const std::wstring fullPath = g_logsDir + L"\\" + fname;

    std::ostringstream os;
    os << "=== VItch Fault / Crash Report ===\n";
    os << "VItch Version : " << VITCH_VERSION_STR << "\n";
    os << "Timestamp     : " << st.wYear << "-" << st.wMonth << "-" << st.wDay << " "
       << st.wHour << ":" << st.wMinute << ":" << st.wSecond << "." << st.wMilliseconds << "\n";
    os << "Module        : " << (moduleName ? moduleName : "Unknown") << "\n";
    os << "Operation     : " << (label ? label : "op") << "\n";
    char hexCode[32];
    std::snprintf(hexCode, sizeof(hexCode), "0x%08lX", exceptionCode);
    os << "ExceptionCode : " << hexCode << "\n";
    os << "FaultAddress  : " << FormatAddressRva(faultAddress) << "\n";
    if (stateSummary && stateSummary[0]) {
        os << "State         : " << stateSummary << "\n";
    }
    os << "\n--- Stack Backtrace (" << captured << " frames) ---\n";
    for (USHORT i = 0; i < captured; ++i) {
        os << "  #" << i << "  " << FormatAddressRva(frames[i]) << "\n";
    }
    os << "\n--- Recent Action Breadcrumbs (" << g_breadcrumbCount << ") ---\n";
    const size_t start = (g_breadcrumbCount == kBreadcrumbCap) ? g_breadcrumbHead : 0;
    for (size_t i = 0; i < g_breadcrumbCount; ++i) {
        const auto& b = g_breadcrumbs[(start + i) % kBreadcrumbCap];
        os << "  [" << b.tickMs << "ms] " << b.text << "\n";
    }

    std::ofstream out(fullPath, std::ios::out | std::ios::trunc);
    if (out.is_open()) {
        out << os.str();
        out.flush();
    }

    if (g_logFile.is_open()) {
        g_logFile << "[" << FormatTimestamp() << "] [FAULT] [" << (moduleName ? moduleName : "Unknown")
                  << "] code=" << hexCode << " at=" << FormatAddressRva(faultAddress)
                  << " op=" << (label ? label : "op")
                  << " report=" << WideToUtf8(fullPath) << "\n";
        g_logFile.flush();
    }

    return WideToUtf8(fullPath);
}

void RecordSehFault(const char* moduleName, const char* label,
                    PEXCEPTION_POINTERS ep, int nextFaultCount) noexcept {
    try {
        const unsigned long code = (ep && ep->ExceptionRecord) ? ep->ExceptionRecord->ExceptionCode : 0;
        void* addr = (ep && ep->ExceptionRecord) ? ep->ExceptionRecord->ExceptionAddress : nullptr;
        char summary[96];
        std::snprintf(summary, sizeof(summary), "guarded fault %d/3", nextFaultCount);
        WriteFaultReport(moduleName, label, code, addr, summary);
    } catch (...) {
    }
}

}  // namespace vitch::logger
