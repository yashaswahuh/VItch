#include "updater.hpp"

#include <windows.h>
#include <winhttp.h>

#include <atomic>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <mutex>
#include <thread>
#include <vector>

#include "logger.hpp"
#include "vitch_types.hpp"

namespace vitch::updater {

namespace {

constexpr wchar_t kRepoHost[] = L"api.github.com";
constexpr wchar_t kRepoPath[] = L"/repos/yashaswahuh/VItch/releases/latest";
constexpr wchar_t kUserAgent[] = L"VItch-Updater/" L"0.5.0";

std::atomic<bool> g_checkInFlight{false};
std::atomic<bool> g_installInFlight{false};

void ParseSemverTriple(const std::string& s, int& maj, int& min, int& pat) noexcept {
    maj = min = pat = 0;
    size_t i = 0;
    while (i < s.size() && (s[i] == 'v' || s[i] == 'V' || s[i] == ' ')) ++i;
    auto readNum = [&]() -> int {
        int v = 0;
        while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) {
            v = v * 10 + (s[i] - '0');
            ++i;
        }
        if (i < s.size() && s[i] == '.') ++i;
        return v;
    };
    maj = readNum();
    min = readNum();
    pat = readNum();
}

std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

// Extract a JSON string value for a given key (minimal zero-dep parser for GitHub API response).
std::string ExtractJsonString(const std::string& json, const std::string& key, size_t startPos = 0) {
    const std::string needle = "\"" + key + "\"";
    size_t p = json.find(needle, startPos);
    if (p == std::string::npos) return {};
    p = json.find(':', p + needle.size());
    if (p == std::string::npos) return {};
    p = json.find('"', p + 1);
    if (p == std::string::npos) return {};
    ++p;
    std::string out;
    while (p < json.size() && json[p] != '"') {
        if (json[p] == '\\' && (p + 1) < json.size()) {
            const char c = json[p + 1];
            if (c == 'n') out.push_back('\n');
            else if (c == 'r') {}
            else if (c == 't') out.push_back('\t');
            else out.push_back(c);
            p += 2;
        } else {
            out.push_back(json[p++]);
        }
    }
    return out;
}

// Find browser_download_url for VItch.zip inside GitHub Release JSON.
std::string FindVItchZipAssetUrl(const std::string& json) {
    size_t pos = 0;
    while (true) {
        const size_t hit = json.find("\"browser_download_url\"", pos);
        if (hit == std::string::npos) break;
        const std::string url = ExtractJsonString(json, "browser_download_url", hit);
        if (url.size() >= 9) {
            std::string lower = url;
            for (char& c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (lower.find("vitch.zip") != std::string::npos) return url;
        }
        pos = hit + 20;
    }
    return {};
}

bool HttpGetToString(const std::wstring& host, INTERNET_PORT port, const std::wstring& path,
                     bool useHttps, std::string& outBody, DWORD& outStatus) {
    outBody.clear();
    outStatus = 0;
    HINTERNET hSession = WinHttpOpen(kUserAgent, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                     WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) return false;
    WinHttpSetTimeouts(hSession, 5000, 5000, 8000, 8000);

    HINTERNET hConnect = WinHttpConnect(hSession, host.c_str(), port, 0);
    if (!hConnect) {
        WinHttpCloseHandle(hSession);
        return false;
    }

    const DWORD flags = useHttps ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET hReq = WinHttpOpenRequest(hConnect, L"GET", path.c_str(), nullptr,
                                        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!hReq) {
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return false;
    }

    DWORD redirectPolicy = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    WinHttpSetOption(hReq, WINHTTP_OPTION_REDIRECT_POLICY, &redirectPolicy, sizeof(redirectPolicy));

    const wchar_t* headers = L"Accept: application/vnd.github+json\r\n";
    bool ok = false;
    if (WinHttpSendRequest(hReq, headers, static_cast<DWORD>(-1), WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
        WinHttpReceiveResponse(hReq, nullptr)) {
        DWORD statusSize = sizeof(outStatus);
        WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &outStatus, &statusSize, WINHTTP_NO_HEADER_INDEX);
        DWORD avail = 0;
        while (outBody.size() < 262144 && WinHttpQueryDataAvailable(hReq, &avail) && avail > 0) {
            char buf[4096];
            const DWORD toRead = (avail > sizeof(buf)) ? static_cast<DWORD>(sizeof(buf)) : avail;
            DWORD read = 0;
            if (!WinHttpReadData(hReq, buf, toRead, &read) || read == 0) break;
            outBody.append(buf, read);
        }
        ok = (outStatus >= 200 && outStatus < 300);
    }

    WinHttpCloseHandle(hReq);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);
    return ok;
}

bool HttpDownloadToFile(const std::string& url, const std::wstring& destPath) {
    const std::wstring wurl = Utf8ToWide(url);
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t hostBuf[256] = {};
    wchar_t pathBuf[1024] = {};
    uc.lpszHostName = hostBuf;
    uc.dwHostNameLength = 256;
    uc.lpszUrlPath = pathBuf;
    uc.dwUrlPathLength = 1024;
    if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &uc)) return false;

    HINTERNET hSession = WinHttpOpen(kUserAgent, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                     WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) return false;
    WinHttpSetTimeouts(hSession, 8000, 8000, 20000, 20000);

    HINTERNET hConnect = WinHttpConnect(hSession, hostBuf, uc.nPort, 0);
    if (!hConnect) {
        WinHttpCloseHandle(hSession);
        return false;
    }

    const DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET hReq = WinHttpOpenRequest(hConnect, L"GET", pathBuf, nullptr,
                                        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!hReq) {
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return false;
    }

    DWORD redirectPolicy = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    WinHttpSetOption(hReq, WINHTTP_OPTION_REDIRECT_POLICY, &redirectPolicy, sizeof(redirectPolicy));

    bool ok = false;
    if (WinHttpSendRequest(hReq, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
        WinHttpReceiveResponse(hReq, nullptr)) {
        DWORD status = 0;
        DWORD statusSize = sizeof(status);
        WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize, WINHTTP_NO_HEADER_INDEX);
        if (status >= 200 && status < 300) {
            std::ofstream out(destPath, std::ios::binary | std::ios::trunc);
            if (out.is_open()) {
                DWORD avail = 0;
                size_t total = 0;
                while (total < (64u * 1024u * 1024u) && WinHttpQueryDataAvailable(hReq, &avail) && avail > 0) {
                    char buf[8192];
                    const DWORD toRead = (avail > sizeof(buf)) ? static_cast<DWORD>(sizeof(buf)) : avail;
                    DWORD read = 0;
                    if (!WinHttpReadData(hReq, buf, toRead, &read) || read == 0) break;
                    out.write(buf, static_cast<std::streamsize>(read));
                    total += read;
                }
                out.close();
                ok = total > 1024;
            }
        }
    }

    WinHttpCloseHandle(hReq);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);
    return ok;
}

bool RunHiddenProcess(const std::wstring& cmdLine, const std::wstring& workDir) {
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    std::wstring mutableCmd = cmdLine;
    if (!CreateProcessW(nullptr, mutableCmd.data(), nullptr, nullptr, FALSE,
                        CREATE_NO_WINDOW, nullptr, workDir.c_str(), &si, &pi)) {
        return false;
    }
    const DWORD waitRes = WaitForSingleObject(pi.hProcess, 20000);
    DWORD exitCode = 1;
    if (waitRes == WAIT_OBJECT_0) {
        GetExitCodeProcess(pi.hProcess, &exitCode);
    } else {
        TerminateProcess(pi.hProcess, 1);
    }
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return (waitRes == WAIT_OBJECT_0 && exitCode == 0);
}

void CopyFileIfPresent(const std::wstring& src, const std::wstring& dst) {
    if (GetFileAttributesW(src.c_str()) != INVALID_FILE_ATTRIBUTES) {
        CopyFileW(src.c_str(), dst.c_str(), FALSE);
    }
}

}  // namespace

int CompareSemver(const std::string& a, const std::string& b) noexcept {
    int a1 = 0, a2 = 0, a3 = 0;
    int b1 = 0, b2 = 0, b3 = 0;
    ParseSemverTriple(a, a1, a2, a3);
    ParseSemverTriple(b, b1, b2, b3);
    if (a1 != b1) return (a1 > b1) ? 1 : -1;
    if (a2 != b2) return (a2 > b2) ? 1 : -1;
    if (a3 != b3) return (a3 > b3) ? 1 : -1;
    return 0;
}

void CleanupPreviousBinary() {
    const std::wstring oldAsi = logger::GetModDirWide() + L"\\VItch.asi.old";
    if (GetFileAttributesW(oldAsi.c_str()) != INVALID_FILE_ATTRIBUTES) {
        DeleteFileW(oldAsi.c_str());
    }
}

void CheckForUpdatesAsync(VItchState& st, bool silent) {
    if (g_checkInFlight.exchange(true)) return;
    st.updateChecking = true;
    st.updateStatusText = "Checking...";

    std::thread([silent] {
        std::string body;
        DWORD status = 0;
        const bool ok = HttpGetToString(kRepoHost, INTERNET_DEFAULT_HTTPS_PORT, kRepoPath, true, body, status);

        std::string latestTag;
        std::string assetUrl;
        if (ok) {
            latestTag = ExtractJsonString(body, "tag_name");
            assetUrl = FindVItchZipAssetUrl(body);
        }

        g_checkInFlight.store(false);

        QueueAction("updater-check-done", [ok, status, latestTag, assetUrl, silent] {
            auto& s = State();
            s.updateChecking = false;
            if (!ok) {
                if (status == 404) {
                    s.updateStatusText = "Up to date (v" VITCH_VERSION_STR ")";
                } else {
                    s.updateStatusText = "Check failed (offline?)";
                    if (!silent) showNotification("VItch: could not reach GitHub for updates");
                }
                logger::Logf(logger::Level::Info, "Updater", "Release check status=%lu", status);
                return;
            }

            if (!latestTag.empty() && CompareSemver(latestTag, VITCH_VERSION_STR) > 0) {
                s.updateAvailable = true;
                s.updateLatestVersion = latestTag;
                s.updateDownloadUrl = assetUrl;
                s.updateStatusText = "Update available: " + latestTag;
                logger::Logf(logger::Level::Info, "Updater", "Update available: %s (current %s)",
                             latestTag.c_str(), VITCH_VERSION_STR);
                char note[160];
                std::snprintf(note, sizeof(note), "VItch %s available! Open Settings -> Updates to install.",
                              latestTag.c_str());
                showNotification(note);
            } else {
                s.updateAvailable = false;
                s.updateLatestVersion = latestTag.empty() ? VITCH_VERSION_STR : latestTag;
                s.updateStatusText = "Up to date (v" VITCH_VERSION_STR ")";
                if (!silent) {
                    showNotification("VItch is up to date (v" VITCH_VERSION_STR ")");
                }
            }
        });
    }).detach();
}

void InstallUpdateAsync(VItchState& st) {
    if (!st.updateAvailable || st.updateDownloadUrl.empty()) {
        showNotification("VItch: no downloadable update found");
        return;
    }
    if (g_installInFlight.exchange(true)) return;

    st.updateInstalling = true;
    st.updateStatusText = "Downloading " + st.updateLatestVersion + "...";
    const std::string dlUrl = st.updateDownloadUrl;
    const std::string targetVer = st.updateLatestVersion;
    const std::wstring modDir = logger::GetModDirWide();

    std::thread([dlUrl, targetVer, modDir] {
        const std::wstring vitchDir = modDir + L"\\VItch";
        const std::wstring tmpDir = vitchDir + L"\\_update";
        const std::wstring zipPath = tmpDir + L"\\VItch.zip";
        const std::wstring extDir = tmpDir + L"\\extract";

        CreateDirectoryW(vitchDir.c_str(), nullptr);
        CreateDirectoryW(tmpDir.c_str(), nullptr);
        CreateDirectoryW(extDir.c_str(), nullptr);

        bool success = false;
        std::string errMsg;

        if (!HttpDownloadToFile(dlUrl, zipPath)) {
            errMsg = "Download failed";
        } else {
            // Use Windows built-in tar.exe with CREATE_NO_WINDOW (zero CMD popup).
            const std::wstring cmd = L"tar.exe -xf \"" + zipPath + L"\" -C \"" + extDir + L"\"";
            if (!RunHiddenProcess(cmd, tmpDir)) {
                errMsg = "Extract failed";
            } else {
                const std::wstring newAsi = extDir + L"\\VItch.asi";
                const std::wstring curAsi = modDir + L"\\VItch.asi";
                const std::wstring oldAsi = modDir + L"\\VItch.asi.old";
                if (GetFileAttributesW(newAsi.c_str()) == INVALID_FILE_ATTRIBUTES) {
                    errMsg = "VItch.asi missing in zip";
                } else {
                    DeleteFileW(oldAsi.c_str());
                    if (!MoveFileExW(curAsi.c_str(), oldAsi.c_str(), MOVEFILE_REPLACE_EXISTING)) {
                        errMsg = "Could not stage old VItch.asi";
                    } else if (!CopyFileW(newAsi.c_str(), curAsi.c_str(), FALSE)) {
                        // Rollback if copy fails
                        MoveFileExW(oldAsi.c_str(), curAsi.c_str(), MOVEFILE_REPLACE_EXISTING);
                        errMsg = "Could not write new VItch.asi";
                    } else {
                        CopyFileIfPresent(extDir + L"\\VItch.manifest.ini", modDir + L"\\VItch.manifest.ini");
                        CopyFileIfPresent(extDir + L"\\VItch\\VItch_header.png", vitchDir + L"\\VItch_header.png");
                        CopyFileIfPresent(extDir + L"\\VItch\\VItch_icon.png", vitchDir + L"\\VItch_icon.png");
                        DeleteFileW(zipPath.c_str());
                        success = true;
                    }
                }
            }
        }

        g_installInFlight.store(false);

        QueueAction("updater-install-done", [success, errMsg, targetVer] {
            auto& s = State();
            s.updateInstalling = false;
            if (success) {
                s.updateInstalledRestartPending = true;
                s.updateAvailable = false;
                s.updateStatusText = "Installed " + targetVer + " (restart game)";
                logger::Logf(logger::Level::Info, "Updater", "In-app update to %s succeeded; restart required",
                             targetVer.c_str());
                char note[180];
                std::snprintf(note, sizeof(note), "VItch %s installed! Restart GTA VI to apply.",
                              targetVer.c_str());
                showNotification(note);
            } else {
                s.updateStatusText = "Update failed: " + errMsg;
                logger::Logf(logger::Level::Error, "Updater", "In-app update failed: %s", errMsg.c_str());
                char note[180];
                std::snprintf(note, sizeof(note), "VItch update failed: %s", errMsg.c_str());
                showNotification(note);
            }
        });
    }).detach();
}

}  // namespace vitch::updater
