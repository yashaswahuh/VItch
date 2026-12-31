#include "media_phone.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <condition_variable>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <thread>

#include <mfplay.h>
#include <winhttp.h>
#include <xinput.h>

#include "companion_protocol.hpp"
#include "companion_server.hpp"
#include "features.hpp"
#include "safety.hpp"
#include "sandbox.hpp"
#include "texture_loader.hpp"

namespace vitch::media_phone {

namespace proto = vitch::companion::proto;

namespace {

ULONGLONG g_lastBoomboxMoveMs = 0;
ULONGLONG g_lastPhoneNavMs = 0;
ULONGLONG g_lastPhoneRegTryMs = 0;
bool g_wasPhoneAppOpen = false;
int g_lastRenderedPhoneSel = -1;

void SuppressPhoneGridControls() {
    static constexpr uint32_t kBlockedControls[] = {
        Joaat("INPUT_GAME_MENU_UP"),
        Joaat("INPUT_GAME_MENU_DOWN"),
        Joaat("INPUT_GAME_MENU_LEFT"),
        Joaat("INPUT_GAME_MENU_RIGHT"),
        Joaat("INPUT_GAME_MENU_ACCEPT"),
        Joaat("INPUT_GAME_MENU_CANCEL"),
        Joaat("INPUT_CELLPHONE_UP"),
        Joaat("INPUT_CELLPHONE_DOWN"),
        Joaat("INPUT_CELLPHONE_LEFT"),
        Joaat("INPUT_CELLPHONE_RIGHT"),
        Joaat("INPUT_CELLPHONE_SELECT"),
        Joaat("INPUT_CELLPHONE_CANCEL"),
        Joaat("INPUT_PHONE_UP"),
        Joaat("INPUT_PHONE_DOWN"),
        Joaat("INPUT_PHONE_LEFT"),
        Joaat("INPUT_PHONE_RIGHT"),
        Joaat("INPUT_PHONE_SELECT"),
        Joaat("INPUT_PHONE_CANCEL"),
    };
    for (int pad = 0; pad <= 2; ++pad) {
        for (uint32_t h : kBlockedControls) {
            PAD::DISABLE_CONTROL_ACTION(pad, h, TRUE);
        }
    }
}
std::string g_lastRenderedComms;
std::string g_lastRenderedPairSig;
int g_phoneIconTex = -1;
bool g_phoneIconTexTried = false;

constexpr uint64_t kPlaceholderIcon = 0x7F76BAFA77B67264ULL;

void EnsurePhoneLogoTexture() {
    if (g_phoneIconTexTried) return;
    g_phoneIconTexTried = true;
    g_phoneIconTex = assets::LoadBrandTexture(State().module, "VItch_icon.png", assets::kResIconPng);
}

bool IsAudioFile(const std::filesystem::path& p) {
    std::string ext = p.extension().string();
    for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return ext == ".mp3" || ext == ".wav" || ext == ".flac" || ext == ".ogg" ||
           ext == ".wma" || ext == ".m4a" || ext == ".aac";
}

bool DirHasAudioOrSubdirs(const std::filesystem::path& dir) {
    std::error_code ec;
    if (!std::filesystem::exists(dir, ec) || !std::filesystem::is_directory(dir, ec)) return false;
    for (const auto& ent : std::filesystem::directory_iterator(dir, ec)) {
        if (ent.is_directory() || (ent.is_regular_file() && IsAudioFile(ent.path()))) return true;
    }
    return false;
}

std::filesystem::path RadioRootDir() {
    wchar_t modPath[MAX_PATH] = {};
    std::filesystem::path asiDir;
    if (GetModuleFileNameW(State().module, modPath, MAX_PATH) > 0) {
        wchar_t* slash = std::wcsrchr(modPath, L'\\');
        if (slash) *(slash + 1) = L'\0';
        asiDir = std::filesystem::path(modPath) / "VItch" / "radio";
    }
    const std::filesystem::path relDir = std::filesystem::path("mods") / "VItch" / "radio";
    if (!asiDir.empty() && DirHasAudioOrSubdirs(asiDir)) return asiDir;
    if (DirHasAudioOrSubdirs(relDir)) return relDir;
    return !asiDir.empty() ? asiDir : relDir;
}

std::string Utf8FromWide(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), out.data(), n, nullptr, nullptr);
    return out;
}

std::wstring WideFromUtf8(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

std::string TrimStr(std::string s) {
    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

std::string MakeSlug(const std::string& name) {
    std::string out;
    out.reserve(32);
    bool prevUnderscore = false;
    for (char ch : name) {
        const unsigned char u = static_cast<unsigned char>(ch);
        if (std::isalnum(u)) {
            out.push_back(static_cast<char>(std::tolower(u)));
            prevUnderscore = false;
        } else if ((ch == ' ' || ch == '-' || ch == '_') && !out.empty() && !prevUnderscore) {
            out.push_back('_');
            prevUnderscore = true;
        }
        if (out.size() >= 36) break;
    }
    while (!out.empty() && out.back() == '_') out.pop_back();
    if (out.empty()) out = "custom_radio";
    return out;
}

bool IsHttpUrl(const std::string& url) {
    if (url.size() < 10 || url.size() > 1024) return false;
    std::string lower = url.substr(0, 8);
    for (char& c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return lower.rfind("http://", 0) == 0 || lower.rfind("https://", 0) == 0;
}

int CountAudioFilesInDir(const std::filesystem::path& dir) {
    std::error_code ec;
    if (!std::filesystem::exists(dir, ec) || !std::filesystem::is_directory(dir, ec)) return 0;
    int count = 0;
    for (const auto& ent : std::filesystem::directory_iterator(dir, ec)) {
        if (ent.is_regular_file() && IsAudioFile(ent.path())) {
            ++count;
            if (count >= 999) break;
        }
    }
    return count;
}

std::filesystem::path IconsDir() { return RadioRootDir() / "_icons"; }
std::filesystem::path StreamsDir() { return RadioRootDir() / "_streams"; }
std::filesystem::path StationsJsonPath() { return RadioRootDir() / "stations.json"; }

std::filesystem::path FindCustomIconFile(const std::string& id, const std::filesystem::path& stationFolder) {
    if (id == "vitch_fm") return {};  // VItch FM always uses the official VItch logo
    std::error_code ec;
    const auto icons = IconsDir();
    for (const char* ext : {".png", ".jpg", ".jpeg"}) {
        const auto p = icons / (id + ext);
        if (std::filesystem::exists(p, ec) && std::filesystem::is_regular_file(p, ec)) return p;
    }
    if (!stationFolder.empty()) {
        for (const char* fname : {"icon.png", "icon.jpg", "cover.png", "cover.jpg"}) {
            const auto p = stationFolder / fname;
            if (std::filesystem::exists(p, ec) && std::filesystem::is_regular_file(p, ec)) return p;
        }
    }
    return {};
}

// ============================================================================
// IRL Radio Stream Engine (Windows Media Foundation MFPlay on worker thread)
// ============================================================================
using PfnMFPCreateMediaPlayer = HRESULT (STDAPICALLTYPE*)(
    LPCWSTR pwszURL,
    BOOL fStartPlayback,
    MFP_CREATION_OPTIONS creationOptions,
    IMFPMediaPlayerCallback* pCallback,
    HWND hWnd,
    IMFPMediaPlayer** ppMediaPlayer);

std::mutex g_streamMu;
std::condition_variable g_streamCv;
std::thread g_streamThread;
bool g_streamThreadRunning = false;
bool g_streamStopThread = false;
bool g_streamCmdDirty = false;
std::string g_streamWantUrl;
float g_streamWantVol = 0.75f;
std::atomic<bool> g_streamLive{false};
std::atomic<bool> g_streamLastFailed{false};
ULONGLONG g_lastStreamTickMs = 0;

bool EndsWithIgnoreCase(const std::string& s, const char* suffix) {
    const size_t slen = std::strlen(suffix);
    if (s.size() < slen) return false;
    for (size_t i = 0; i < slen; ++i) {
        if (std::tolower(static_cast<unsigned char>(s[s.size() - slen + i])) !=
            std::tolower(static_cast<unsigned char>(suffix[i]))) {
            return false;
        }
    }
    return true;
}

// Resolves .pls / .m3u playlist URLs to the first direct http(s) stream URL.
std::string ResolvePlaylistUrlIfNeeded(const std::string& url) {
    const size_t q = url.find('?');
    const std::string base = (q == std::string::npos) ? url : url.substr(0, q);
    if (!EndsWithIgnoreCase(base, ".pls") && !EndsWithIgnoreCase(base, ".m3u")) {
        return url;
    }

    const std::wstring wurl = WideFromUtf8(url);
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t hostBuf[256] = {};
    wchar_t pathBuf[1024] = {};
    uc.lpszHostName = hostBuf;
    uc.dwHostNameLength = static_cast<DWORD>(std::size(hostBuf));
    uc.lpszUrlPath = pathBuf;
    uc.dwUrlPathLength = static_cast<DWORD>(std::size(pathBuf));
    if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &uc)) return url;

    HINTERNET hSession = WinHttpOpen(L"VItchRadio/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                     WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) return url;
    WinHttpSetTimeouts(hSession, 4000, 4000, 4000, 4000);

    HINTERNET hConnect = WinHttpConnect(hSession, hostBuf, uc.nPort, 0);
    if (!hConnect) {
        WinHttpCloseHandle(hSession);
        return url;
    }
    const DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET hReq = WinHttpOpenRequest(hConnect, L"GET", pathBuf, nullptr,
                                        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    std::string body;
    if (hReq && WinHttpSendRequest(hReq, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
        WinHttpReceiveResponse(hReq, nullptr)) {
        char buf[1024];
        DWORD avail = 0;
        while (body.size() < 16384 && WinHttpQueryDataAvailable(hReq, &avail) && avail > 0) {
            DWORD toRead = (avail > sizeof(buf)) ? static_cast<DWORD>(sizeof(buf)) : avail;
            DWORD read = 0;
            if (!WinHttpReadData(hReq, buf, toRead, &read) || read == 0) break;
            body.append(buf, read);
        }
    }
    if (hReq) WinHttpCloseHandle(hReq);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);

    std::istringstream iss(body);
    std::string line;
    while (std::getline(iss, line)) {
        line = TrimStr(line);
        if (line.empty() || line[0] == '#') continue;
        // PLS format: File1=http://...
        const size_t eq = line.find('=');
        if (eq != std::string::npos && eq < 12) {
            std::string key = line.substr(0, eq);
            for (char& c : key) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (key.rfind("file", 0) == 0) {
                std::string candidate = TrimStr(line.substr(eq + 1));
                if (IsHttpUrl(candidate)) return candidate;
            }
        }
        if (IsHttpUrl(line)) return line;
    }
    return url;
}

void StreamWorkerMain() {
    const HRESULT hrCo = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    HMODULE hMfPlay = LoadLibraryW(L"mfplay.dll");
    auto pCreate = hMfPlay
        ? reinterpret_cast<PfnMFPCreateMediaPlayer>(GetProcAddress(hMfPlay, "MFPCreateMediaPlayer"))
        : nullptr;

    IMFPMediaPlayer* player = nullptr;
    std::string playingUrl;

    auto releasePlayer = [&] {
        if (player) {
            player->Stop();
            player->Shutdown();
            player->Release();
            player = nullptr;
        }
        playingUrl.clear();
        g_streamLive.store(false);
    };

    for (;;) {
        std::string targetUrl;
        float targetVol = 0.75f;
        bool stopNow = false;
        {
            std::unique_lock<std::mutex> lk(g_streamMu);
            g_streamCv.wait(lk, [] { return g_streamCmdDirty || g_streamStopThread; });
            stopNow = g_streamStopThread;
            targetUrl = g_streamWantUrl;
            targetVol = g_streamWantVol;
            g_streamCmdDirty = false;
        }
        if (stopNow) break;

        if (targetUrl.empty()) {
            releasePlayer();
            continue;
        }

        if (targetUrl != playingUrl) {
            releasePlayer();
            if (!pCreate) {
                g_streamLastFailed.store(true);
                continue;
            }
            const std::string resolved = ResolvePlaylistUrlIfNeeded(targetUrl);
            const std::wstring wurl = WideFromUtf8(resolved);
            IMFPMediaPlayer* nextPlayer = nullptr;
            const HRESULT hr = pCreate(wurl.c_str(), TRUE, 0, nullptr, nullptr, &nextPlayer);
            if (SUCCEEDED(hr) && nextPlayer) {
                player = nextPlayer;
                playingUrl = targetUrl;
                player->SetVolume(std::clamp(targetVol, 0.0f, 1.0f));
                player->Play();
                g_streamLive.store(true);
                g_streamLastFailed.store(false);
            } else {
                if (nextPlayer) {
                    nextPlayer->Shutdown();
                    nextPlayer->Release();
                }
                g_streamLastFailed.store(true);
                g_streamLive.store(false);
            }
        } else if (player) {
            player->SetVolume(std::clamp(targetVol, 0.0f, 1.0f));
        }
    }

    releasePlayer();
    if (hMfPlay) FreeLibrary(hMfPlay);
    if (SUCCEEDED(hrCo)) CoUninitialize();
}

void EnsureStreamThreadStarted() {
    std::lock_guard<std::mutex> lk(g_streamMu);
    if (g_streamThreadRunning) return;
    g_streamStopThread = false;
    g_streamThread = std::thread(StreamWorkerMain);
    g_streamThreadRunning = true;
}

void RequestStreamPlayback(const std::string& url, float vol) {
    if (!url.empty()) EnsureStreamThreadStarted();
    {
        std::lock_guard<std::mutex> lk(g_streamMu);
        if (!g_streamThreadRunning && url.empty()) return;
        g_streamWantUrl = url;
        g_streamWantVol = std::clamp(vol, 0.0f, 1.0f);
        g_streamCmdDirty = true;
    }
    g_streamCv.notify_one();
}

void ShutdownStreamThread() {
    std::thread toJoin;
    {
        std::lock_guard<std::mutex> lk(g_streamMu);
        if (!g_streamThreadRunning) return;
        g_streamStopThread = true;
        g_streamWantUrl.clear();
        g_streamCmdDirty = true;
        g_streamThreadRunning = false;
        toJoin = std::move(g_streamThread);
    }
    g_streamCv.notify_one();
    if (toJoin.joinable()) toJoin.join();
}

// ============================================================================
// stations.json Persistence (VItch FM + user custom folder/stream stations)
// ============================================================================
struct SavedStationEntry {
    std::string id;
    std::string name;
    std::string sourceType = "folder";
    std::string source;
};

std::vector<SavedStationEntry> LoadSavedStationsJson() {
    std::vector<SavedStationEntry> out;
    std::ifstream f(StationsJsonPath());
    if (!f) return out;
    const std::string content((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    size_t pos = content.find("\"stations\"");
    if (pos == std::string::npos) return out;
    pos = content.find('[', pos);
    if (pos == std::string::npos) return out;
    ++pos;

    while (pos < content.size()) {
        const size_t objStart = content.find('{', pos);
        if (objStart == std::string::npos) break;
        // Find matching '}' respecting quoted strings
        size_t i = objStart + 1;
        bool inStr = false;
        while (i < content.size()) {
            const char c = content[i];
            if (inStr) {
                if (c == '\\' && i + 1 < content.size()) { i += 2; continue; }
                if (c == '"') inStr = false;
            } else {
                if (c == '"') inStr = true;
                else if (c == '}') break;
            }
            ++i;
        }
        if (i >= content.size()) break;
        const std::string_view obj(content.data() + objStart, i - objStart + 1);
        SavedStationEntry e;
        e.id = proto::ExtractJsonString(obj, "id");
        e.name = proto::ExtractJsonString(obj, "name");
        e.sourceType = proto::ExtractJsonString(obj, "sourceType");
        e.source = proto::ExtractJsonString(obj, "source");
        if (e.sourceType != "stream") e.sourceType = "folder";
        if (!e.id.empty() && !e.name.empty() && IsSafeStationId(e.id)) {
            out.push_back(std::move(e));
        }
        pos = i + 1;
        if (out.size() >= 16) break;
    }
    return out;
}

bool SaveStationsJson(const std::vector<SavedStationEntry>& entries) {
    std::error_code ec;
    std::filesystem::create_directories(RadioRootDir(), ec);
    std::ofstream f(StationsJsonPath(), std::ios::trunc);
    if (!f) return false;
    f << "{\n  \"stations\": [\n";
    for (size_t i = 0; i < entries.size(); ++i) {
        const auto& e = entries[i];
        f << "    {\"id\":\"" << proto::JsonEscape(e.id)
          << "\",\"name\":\"" << proto::JsonEscape(e.name)
          << "\",\"sourceType\":\"" << proto::JsonEscape(e.sourceType)
          << "\",\"source\":\"" << proto::JsonEscape(e.source) << "\"}";
        if (i + 1 < entries.size()) f << ',';
        f << '\n';
    }
    f << "  ]\n}\n";
    return f.good();
}

void TickRadioStreamInner(VItchState& st) {
    const ULONGLONG now = GetTickCount64();
    if (now - g_lastStreamTickMs < 250ULL) return;
    g_lastStreamTickMs = now;

    // Check if any stream station exists or a stream is currently active
    bool hasStreamStation = false;
    for (const auto& s : st.radioStations) {
        if (s.sourceType == "stream") { hasStreamStation = true; break; }
    }
    if (!hasStreamStation && !st.radioStreamPlaying && !g_streamLive.load()) return;

    const uint32_t curHash = radioStationNow();
    const CustomRadioStation* matched = nullptr;
    if (curHash != 0) {
        for (const auto& s : st.radioStations) {
            if (s.hash == curHash && s.sourceType == "stream" && IsHttpUrl(s.source)) {
                matched = &s;
                break;
            }
        }
    }

    // Also allow force-play when player tuned a stream station on foot
    if (!matched && st.radioStreamForcePlay &&
        st.activeRadioStationIdx >= 0 &&
        static_cast<size_t>(st.activeRadioStationIdx) < st.radioStations.size()) {
        const auto& s = st.radioStations[static_cast<size_t>(st.activeRadioStationIdx)];
        if (s.sourceType == "stream" && IsHttpUrl(s.source)) {
            matched = &s;
        }
    }

    if (matched) {
        if (st.radioStreamActiveId != matched->id || !g_streamLive.load()) {
            st.radioStreamActiveId = matched->id;
            RequestStreamPlayback(matched->source, st.radioStreamVolume);
        }
        st.radioStreamPlaying = g_streamLive.load();
    } else if (!st.radioStreamActiveId.empty() || g_streamLive.load()) {
        st.radioStreamActiveId.clear();
        st.radioStreamForcePlay = false;
        st.radioStreamPlaying = false;
        RequestStreamPlayback({}, st.radioStreamVolume);
    }
}

constexpr int kPhoneActionCount = 7;
constexpr const char* kPhoneActions[kPhoneActionCount] = {
    "Pair Android Phone",
    "Summon Favorite Car",
    "Heal & Clean Player",
    "Clear Wanted & Heat",
    "Warp to Waypoint",
    "Toggle God Mode",
    "Toggle NoClip",
};

void ExecutePhoneAction(VItchState& st, int idx) {
    switch (idx) {
        case 0:
            if (st.companionConnected) {
                companion::DisconnectClient(st);
            } else {
                companion::BeginPairing(st);
            }
            break;
        case 1: features::SummonFavoriteVehicle(st); break;
        case 2: features::HealAndRestorePlayer(st); break;
        case 3:
            features::ClearWanted(st);
            sandbox::ClearPoliceHeat(st);
            break;
        case 4: features::TeleportToWaypoint(st); break;
        case 5:
            st.godMode = !st.godMode;
            showNotification(st.godMode ? "VItch Phone: God Mode ON" : "VItch Phone: God Mode OFF");
            break;
        case 6:
            features::ToggleNoClip(st, !st.noClip);
            break;
        default: break;
    }
}

std::string MakePairRenderSig(const VItchState& st) {
    char buf[128];
    std::snprintf(buf, sizeof(buf), "%d|%d|%s|%d|%s|%s",
                  st.companionConnected ? 1 : 0,
                  st.companionPairingActive ? 1 : 0,
                  st.companionPairingCode.c_str(),
                  st.companionPairingRemainingSec / 5,
                  st.companionDeviceName.c_str(),
                  st.companionLocalIp.c_str());
    return std::string(buf);
}

void RecordInteractivePhoneLayer(VItchState& st) {
    st.phoneScreenLayer = layerBegin(st.phoneScreenLayer);
    if (st.phoneScreenLayer <= 0) return;

    EnsurePhoneLogoTexture();
    drawRect(0.0f, 0.0f, 1.0f, 1.0f, 0x0E0D14FF);
    drawRect(0.0f, 0.0f, 1.0f, 0.008f, 0xF45D89FF);
    if (g_phoneIconTex >= 0) {
        // Draw the exact VItch_icon.png emblem centered in header (512x1024 screen -> 2:1 aspect)
        drawImage(g_phoneIconTex, 0.36f, 0.014f, 0.28f, 0.14f, 1.0f);
    } else {
        drawTextFont("VItch", 0.50f, 0.030f, 0.052f, 0xF45D89FF, 1, 1);
        drawTextFont("v" VITCH_VERSION_STR " Phone Companion", 0.50f, 0.092f, 0.022f, 0xEEF6FAFF, 1, 2);
    }

    // Mobile Bridge & One-Time Pairing Code Card
    drawGradient(0.06f, 0.130f, 0.88f, 0.175f, 0x18122BEE, 0x24153AEE, 0, 0.02f, 0.0f);
    drawRect(0.06f, 0.130f, 0.88f, 0.004f, st.companionConnected ? 0x3AD69BFF : (st.companionPairingActive ? 0x3AE0FFFF : 0xFF3E7288));
    if (st.companionPairingActive && st.companionPairingCode.size() == 6) {
        drawTextFont("ONE-TIME PAIR CODE", 0.50f, 0.142f, 0.019f, 0x3AE0FFFF, 1, 2);
        char spaced[16];
        std::snprintf(spaced, sizeof(spaced), "%.3s  %.3s",
                      st.companionPairingCode.c_str(), st.companionPairingCode.c_str() + 3);
        drawTextFont(spaced, 0.50f, 0.172f, 0.056f, 0xFFFFFFFF, 1, 1);
        char addrLine[96];
        std::snprintf(addrLine, sizeof(addrLine), "%s:%d  |  %ds left",
                      st.companionLocalIp.empty() ? "LAN" : st.companionLocalIp.c_str(),
                      st.companionPort, st.companionPairingRemainingSec);
        drawTextFont(addrLine, 0.50f, 0.244f, 0.023f, 0x3AD69BFF, 1, 2);
        drawTextFont("Enter code in VItch Android app", 0.50f, 0.275f, 0.018f, 0x8C859EFF, 1, 0);
    } else if (st.companionConnected) {
        drawTextFont("ANDROID PHONE LINKED", 0.10f, 0.145f, 0.020f, 0x3AD69BFF, 0, 2);
        drawTextFont(st.companionDeviceName.empty() ? "Android Phone" : st.companionDeviceName.c_str(),
                     0.10f, 0.180f, 0.028f, 0xF1EEF7FF, 0, 2);
        char sub[96];
        std::snprintf(sub, sizeof(sub), "Comms: %s | %d unread",
                      st.phoneCommsCall.c_str(), st.phoneUnreadThreads);
        drawTextFont(sub, 0.10f, 0.228f, 0.019f, 0x3AE0FFFF, 0, 0);
        char sub2[96];
        std::snprintf(sub2, sizeof(sub2), "Threads: %d | Alerts: %d",
                      st.phoneTotalThreads, st.phoneReminderCount);
        drawTextFont(sub2, 0.10f, 0.260f, 0.019f, 0x8C859EFF, 0, 0);
    } else {
        drawTextFont("COMMS & ANDROID BRIDGE", 0.10f, 0.142f, 0.019f, 0x8C859EFF, 0, 2);
        drawTextFont(st.phoneCommsCall.c_str(), 0.10f, 0.176f, 0.022f, 0xF1EEF7FF, 0, 0);
        char commsSub[96];
        std::snprintf(commsSub, sizeof(commsSub), "Threads: %d (%d unread) | Alerts: %d",
                      st.phoneTotalThreads, st.phoneUnreadThreads, st.phoneReminderCount);
        drawTextFont(commsSub, 0.10f, 0.214f, 0.019f, 0x3AD69BFF, 0, 0);
        drawTextFont("Select 'Pair Android Phone' for 6-digit code", 0.10f, 0.254f, 0.018f, 0x3AE0FFFF, 0, 0);
    }

    // Quick Action list (Up/Down + Enter)
    float y = 0.324f;
    for (int i = 0; i < kPhoneActionCount; ++i) {
        const char* label = (i == 0 && st.companionConnected) ? "Disconnect Android Phone" : kPhoneActions[i];
        const bool sel = (i == st.phoneAppSelected);
        if (sel) {
            drawRect(0.06f, y, 0.88f, 0.066f, 0xF6F2FAFF);
            drawRect(0.06f, y, 0.018f, 0.066f, 0xFF3E72FF);
            drawTextFont(label, 0.11f, y + 0.016f, 0.025f, 0x0B0814FF, 0, 2);
        } else {
            drawRect(0.06f, y, 0.88f, 0.066f, 0x151126DD);
            drawTextFont(label, 0.11f, y + 0.016f, 0.024f, 0xF1EEF7FF, 0, 0);
        }
        y += 0.076f;
    }

    drawTextFont("Up/Down: Select  |  Enter/A: Run", 0.50f, 0.905f, 0.020f, 0x8C859EFF, 1, 0);
    layerEnd();

    g_lastRenderedPhoneSel = st.phoneAppSelected;
    g_lastRenderedComms = st.phoneCommsCall;
    g_lastRenderedPairSig = MakePairRenderSig(st);
}

void TickBoomboxInner(VItchState& st) {
    if (st.boomboxHandle <= 0 || !st.boomboxAttachToVehicle) return;
    const ULONGLONG now = GetTickCount64();
    if (now - g_lastBoomboxMoveMs < 50) return;
    g_lastBoomboxMoveMs = now;

    const Ped me = PLAYER::PLAYER_PED_ID();
    if (!me.valid() || !ENTITY::DOES_ENTITY_EXIST(me)) return;
    const Vehicle car = PED::GET_VEHICLE_PED_IS_USING(me, FALSE);
    const Entity src = (car.valid() && ENTITY::DOES_ENTITY_EXIST(car)) ? car : me;
    st.boomboxWorldPos = ENTITY::GET_ENTITY_COORDS(src, FALSE);
    if (!audioMove(st.boomboxHandle, st.boomboxWorldPos)) {
        st.boomboxHandle = 0;
    }
}

void TickPhoneInner(VItchState& st) {
    constexpr uint32_t kPhoneAppId = Joaat("vitch_companion");

    if (!st.phoneAppEnabled) {
        if (st.phoneShownLayer != 0) {
            phoneScreenShow(0);
            st.phoneShownLayer = 0;
        }
        if (st.phoneAppRegistered) {
            phoneAppRemove(kPhoneAppId);
            st.phoneAppRegistered = false;
            st.phoneAppOpen = false;
        }
        return;
    }

    if (!st.phoneAppRegistered) {
        const ULONGLONG now = GetTickCount64();
        if (g_lastPhoneRegTryMs != 0 && (now - g_lastPhoneRegTryMs) < 1000ULL) {
            return;
        }
        g_lastPhoneRegTryMs = now;
        EnsurePhoneLogoTexture();
        if (phoneAppAdd(kPhoneAppId, kPlaceholderIcon)) {
            st.phoneAppRegistered = true;
            st.phoneNameLayer = layerBegin(0);
            if (st.phoneNameLayer > 0) {
                drawRect(0.24f, 0.84f, 0.52f, 0.068f, 0x15141FF2);
                drawRect(0.24f, 0.84f, 0.52f, 0.004f, 0xF45D89FF);
                if (g_phoneIconTex >= 0) {
                    drawImage(g_phoneIconTex, 0.27f, 0.848f, 0.10f, 0.050f, 1.0f);
                    drawTextFont("VItch", 0.54f, 0.858f, 0.030f, 0xEEF6FAFF, 1, 2);
                } else {
                    drawTextFont("VItch", 0.50f, 0.858f, 0.030f, 0xF45D89FF, 1, 2);
                }
                layerEnd();
            }
            RecordInteractivePhoneLayer(st);
        }
    }

    // Idle fast path: only check phone focus at ~8 Hz while closed (avoids per-frame hook polling)
    static ULONGLONG s_lastIdlePhonePollMs = 0;
    if (!st.phoneAppOpen && st.phoneShownLayer == 0) {
        const ULONGLONG nowPoll = GetTickCount64();
        if (nowPoll - s_lastIdlePhonePollMs < 120ULL) return;
        s_lastIdlePhonePollMs = nowPoll;
    }

    const bool focused = (phoneFocusedApp() == kPhoneAppId) && (phoneScreenOpen() != FALSE);
    if (!focused) {
        st.phoneAppOpen = false;
        g_wasPhoneAppOpen = false;
    } else if (st.phoneAppOpen) {
        // Keep the underlying game phone home grid from stealing D-Pad / arrow keys while VItch is open.
        SuppressPhoneGridControls();

        const ULONGLONG now = GetTickCount64();
        if (!g_wasPhoneAppOpen) {
            g_wasPhoneAppOpen = true;
            g_lastPhoneNavMs = now + 220;
        }

        // Handle quick navigation inside the VItch phone app when deck/palette are closed.
        if (!st.deckOpen && !st.paletteOpen) {
            if (now >= g_lastPhoneNavMs && (now - g_lastPhoneNavMs) >= 160) {
                bool up = keyIsDown(VK_UP) != FALSE;
                bool dn = keyIsDown(VK_DOWN) != FALSE;
                bool ok = keyIsDown(VK_RETURN) != FALSE;
                bool back = (keyIsDown(VK_BACK) != FALSE) || (keyIsDown(VK_ESCAPE) != FALSE);
                VhPad pad{};
                if (getPadState(&pad)) {
                    if (pad.buttons & XINPUT_GAMEPAD_DPAD_UP) up = true;
                    if (pad.buttons & XINPUT_GAMEPAD_DPAD_DOWN) dn = true;
                    if (pad.buttons & XINPUT_GAMEPAD_A) ok = true;
                    if (pad.buttons & XINPUT_GAMEPAD_B) back = true;
                }
                if (back) {
                    st.phoneAppOpen = false;
                    g_wasPhoneAppOpen = false;
                    g_lastPhoneNavMs = now + 180;
                } else if (up) {
                    st.phoneAppSelected = (st.phoneAppSelected + kPhoneActionCount - 1) % kPhoneActionCount;
                    g_lastPhoneNavMs = now;
                } else if (dn) {
                    st.phoneAppSelected = (st.phoneAppSelected + 1) % kPhoneActionCount;
                    g_lastPhoneNavMs = now;
                } else if (ok) {
                    g_lastPhoneNavMs = now + 120;
                    const int pick = st.phoneAppSelected;
                    QueueAction("phone-app-exec", [pick] { ExecutePhoneAction(State(), pick); });
                }
            }
        }
        if (st.phoneAppSelected != g_lastRenderedPhoneSel ||
            st.phoneCommsCall != g_lastRenderedComms ||
            MakePairRenderSig(st) != g_lastRenderedPairSig) {
            RecordInteractivePhoneLayer(st);
        }
    } else {
        g_wasPhoneAppOpen = false;
    }

    const int want = !focused ? 0 : (st.phoneAppOpen ? st.phoneScreenLayer : st.phoneNameLayer);
    if (want != st.phoneShownLayer) {
        if (want == st.phoneScreenLayer) RefreshPhoneComms(st);
        phoneScreenShow(want);
        st.phoneShownLayer = want;
    }
}

}  // namespace

void TickMediaAndPhone(VItchState& st) {
    if (st.boomboxHandle > 0 && st.boomboxAttachToVehicle) {
        safety::RunGuarded(ModuleId::Media, "tick-boombox", [&] { TickBoomboxInner(st); });
    }
    safety::RunGuarded(ModuleId::Media, "tick-radio-stream", [&] { TickRadioStreamInner(st); });
    if (st.phoneAppEnabled || st.phoneShownLayer != 0) {
        safety::RunGuarded(ModuleId::Media, "tick-phone", [&] { TickPhoneInner(st); });
    }
}

std::filesystem::path GetRadioRootDir() {
    return RadioRootDir();
}

bool IsSafeStationId(const std::string& id) {
    if (id.empty() || id.size() > 48) return false;
    for (char c : id) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (!std::isalnum(u) && c != '_' && c != '-') return false;
    }
    return true;
}

void ScanAndRegisterRadioStations(VItchState& st, bool notify) {
    safety::RunGuarded(ModuleId::Media, "scan-radio", [&] {
        // Preserve iconRevs across rescans so Android cache stays valid
        std::vector<std::pair<std::string, int>> prevIconRevs;
        for (const auto& s : st.radioStations) {
            prevIconRevs.emplace_back(s.id, s.iconRev);
        }
        auto lookupIconRev = [&](const std::string& id) -> int {
            for (const auto& kv : prevIconRevs) {
                if (kv.first == id) return kv.second;
            }
            return 0;
        };

        RemoveAllRadioStations(st);
        std::error_code ec;
        const auto root = RadioRootDir();
        std::filesystem::create_directories(root, ec);

        // Load user-defined stations from stations.json (VItch FM is the ONLY premade station)
        std::vector<SavedStationEntry> saved = LoadSavedStationsJson();
        bool hasVitchFm = false;
        for (auto& e : saved) {
            if (e.id == "vitch_fm") {
                e.name = "VItch FM";
                hasVitchFm = true;
                break;
            }
        }
        if (!hasVitchFm) {
            saved.insert(saved.begin(), SavedStationEntry{"vitch_fm", "VItch FM", "folder", ""});
        }

        // Also auto-discover any manual subfolders under VItch\radio\<Folder>\ not yet in stations.json
        for (const auto& ent : std::filesystem::directory_iterator(root, ec)) {
            if (!ent.is_directory()) continue;
            const std::string folderName = ent.path().filename().string();
            if (folderName.empty() || folderName[0] == '_') continue;  // skip _icons, _streams
            const std::string slug = MakeSlug(folderName);
            bool exists = false;
            for (const auto& e : saved) {
                if (e.id == slug || (e.sourceType == "folder" && e.source == folderName)) {
                    exists = true;
                    break;
                }
            }
            if (!exists && saved.size() < 16) {
                saved.push_back(SavedStationEntry{slug, folderName, "folder", folderName});
            }
        }

        for (const auto& e : saved) {
            if (st.radioStations.size() >= 16) break;
            CustomRadioStation crs;
            crs.id = e.id;
            crs.name = (e.id == "vitch_fm") ? "VItch FM" : e.name;
            crs.sourceType = (e.sourceType == "stream") ? "stream" : "folder";
            crs.source = e.source;
            crs.builtin = (e.id == "vitch_fm");
            crs.iconRev = lookupIconRev(e.id);

            std::filesystem::path regDir;
            if (crs.sourceType == "stream") {
                // Register an empty directory on the GTA VI radio wheel so ViceHook stays silent
                // while our Media Foundation worker streams the live IRL radio URL.
                regDir = StreamsDir() / crs.id;
                std::filesystem::create_directories(regDir, ec);
                crs.resolvedPath = crs.source;
                crs.trackCount = 0;
            } else {
                if (crs.source.empty()) {
                    regDir = crs.builtin ? root : (root / crs.id);
                } else {
                    const std::filesystem::path sp(WideFromUtf8(crs.source));
                    regDir = sp.is_absolute() ? sp : (root / sp);
                }
                std::filesystem::create_directories(regDir, ec);
                crs.resolvedPath = Utf8FromWide(regDir.wstring());
                crs.trackCount = CountAudioFilesInDir(regDir);
            }

            const auto iconFile = FindCustomIconFile(crs.id, crs.sourceType == "folder" ? regDir : std::filesystem::path{});
            if (!iconFile.empty()) {
                crs.iconPath = Utf8FromWide(iconFile.wstring());
            }

            const std::string vhId = crs.builtin ? "vitch_fm" : ("vitch_radio_" + crs.id);
            const uint32_t h = radioStationAdd(vhId.c_str(), crs.name.c_str(), regDir.wstring().c_str());
            if (h != 0) {
                radioStationIcon(h, kPlaceholderIcon);
                crs.hash = h;
                if (crs.builtin) st.radioStationHash = h;
                st.radioStations.push_back(std::move(crs));
            }
        }

        if (st.radioStationHash == 0 && !st.radioStations.empty()) {
            st.radioStationHash = st.radioStations[0].hash;
        }

        if (notify) {
            char msg[120];
            std::snprintf(msg, sizeof(msg), "VItch Radio: %zu station(s) ready on wheel",
                          st.radioStations.size());
            showNotification(msg);
        }
    });
}

std::string UpsertCustomRadioStation(VItchState& st,
                                     const std::string& idIn,
                                     const std::string& nameIn,
                                     const std::string& sourceTypeIn,
                                     const std::string& sourceIn,
                                     std::string* errOut) {
    const std::string name = TrimStr(nameIn);
    const std::string sourceType = (sourceTypeIn == "stream") ? "stream" : "folder";
    const std::string source = TrimStr(sourceIn);

    if (name.empty() || name.size() > 64) {
        if (errOut) *errOut = "Station name must be 1-64 characters";
        return {};
    }
    if (sourceType == "stream" && !IsHttpUrl(source)) {
        if (errOut) *errOut = "Stream URL must start with http:// or https://";
        return {};
    }

    std::vector<SavedStationEntry> saved = LoadSavedStationsJson();
    bool hasVitchFm = false;
    for (const auto& e : saved) {
        if (e.id == "vitch_fm") { hasVitchFm = true; break; }
    }
    if (!hasVitchFm) {
        saved.insert(saved.begin(), SavedStationEntry{"vitch_fm", "VItch FM", "folder", ""});
    }

    std::string targetId = TrimStr(idIn);
    if (!targetId.empty() && !IsSafeStationId(targetId)) {
        if (errOut) *errOut = "Invalid station id";
        return {};
    }

    bool updated = false;
    if (!targetId.empty()) {
        for (auto& e : saved) {
            if (e.id == targetId) {
                e.name = (e.id == "vitch_fm") ? "VItch FM" : name;
                e.sourceType = sourceType;
                e.source = source;
                updated = true;
                break;
            }
        }
    }

    if (!updated) {
        if (saved.size() >= 16) {
            if (errOut) *errOut = "Maximum of 16 custom stations reached";
            return {};
        }
        std::string baseSlug = targetId.empty() ? MakeSlug(name) : targetId;
        if (baseSlug == "vitch_fm") baseSlug = "custom_vitch_fm";
        std::string uniqueId = baseSlug;
        int suffix = 2;
        auto idTaken = [&](const std::string& cand) {
            for (const auto& e : saved) {
                if (e.id == cand) return true;
            }
            return false;
        };
        while (idTaken(uniqueId)) {
            uniqueId = baseSlug + "_" + std::to_string(suffix++);
        }
        targetId = uniqueId;
        SavedStationEntry ne;
        ne.id = targetId;
        ne.name = name;
        ne.sourceType = sourceType;
        ne.source = (sourceType == "folder" && source.empty()) ? targetId : source;
        saved.push_back(std::move(ne));
    }

    if (!SaveStationsJson(saved)) {
        if (errOut) *errOut = "Failed to write stations.json";
        return {};
    }

    ScanAndRegisterRadioStations(st, false);
    char msg[128];
    std::snprintf(msg, sizeof(msg), "VItch Radio: saved '%s'", name.c_str());
    showNotification(msg);
    return targetId;
}

bool DeleteCustomRadioStation(VItchState& st, const std::string& id, std::string* errOut) {
    if (!IsSafeStationId(id) || id == "vitch_fm") {
        if (errOut) *errOut = "Cannot delete VItch FM";
        return false;
    }
    std::vector<SavedStationEntry> saved = LoadSavedStationsJson();
    const size_t before = saved.size();
    saved.erase(std::remove_if(saved.begin(), saved.end(),
                               [&](const SavedStationEntry& e) { return e.id == id; }),
                saved.end());
    if (saved.size() == before) {
        if (errOut) *errOut = "Station not found in stations.json";
        return false;
    }
    SaveStationsJson(saved);

    std::error_code ec;
    for (const char* ext : {".png", ".jpg", ".jpeg"}) {
        std::filesystem::remove(IconsDir() / (id + ext), ec);
    }
    std::filesystem::remove_all(StreamsDir() / id, ec);

    if (st.radioStreamActiveId == id) {
        StopRadioStream(st);
    }
    ScanAndRegisterRadioStations(st, false);
    showNotification("VItch Radio: deleted custom station");
    return true;
}

std::filesystem::path ResolveStationIconPath(const VItchState& st, const std::string& id) {
    if (!IsSafeStationId(id) || id == "vitch_fm") return {};
    for (const auto& s : st.radioStations) {
        if (s.id == id && !s.iconPath.empty()) {
            return std::filesystem::path(WideFromUtf8(s.iconPath));
        }
    }
    return FindCustomIconFile(id, {});
}

bool SaveStationCustomIcon(VItchState& st,
                           const std::string& id,
                           const void* bytes,
                           size_t len,
                           bool isJpeg,
                           std::string* errOut) {
    if (!IsSafeStationId(id) || id == "vitch_fm") {
        if (errOut) *errOut = "VItch FM always uses the official VItch logo";
        return false;
    }
    if (!bytes || len < 16 || len > 512 * 1024) {
        if (errOut) *errOut = "Icon must be 16B - 512KB PNG/JPEG";
        return false;
    }
    std::error_code ec;
    const auto icons = IconsDir();
    std::filesystem::create_directories(icons, ec);
    for (const char* ext : {".png", ".jpg", ".jpeg"}) {
        std::filesystem::remove(icons / (id + ext), ec);
    }
    const auto target = icons / (id + (isJpeg ? ".jpg" : ".png"));
    std::ofstream out(target, std::ios::binary | std::ios::trunc);
    if (!out) {
        if (errOut) *errOut = "Failed to save icon file";
        return false;
    }
    out.write(static_cast<const char*>(bytes), static_cast<std::streamsize>(len));
    out.close();
    if (!out) {
        if (errOut) *errOut = "Failed to write icon bytes";
        return false;
    }

    const std::string utf8Path = Utf8FromWide(target.wstring());
    for (auto& s : st.radioStations) {
        if (s.id == id) {
            s.iconPath = utf8Path;
            ++s.iconRev;
            break;
        }
    }
    return true;
}

bool DeleteStationCustomIcon(VItchState& st, const std::string& id) {
    if (!IsSafeStationId(id) || id == "vitch_fm") return false;
    std::error_code ec;
    bool removed = false;
    for (const char* ext : {".png", ".jpg", ".jpeg"}) {
        if (std::filesystem::remove(IconsDir() / (id + ext), ec)) removed = true;
    }
    for (auto& s : st.radioStations) {
        if (s.id == id) {
            s.iconPath.clear();
            ++s.iconRev;
            break;
        }
    }
    return removed;
}

void SetRadioStreamVolume(VItchState& st, float vol) {
    st.radioStreamVolume = std::clamp(vol, 0.0f, 1.0f);
    if (!st.radioStreamActiveId.empty()) {
        for (const auto& s : st.radioStations) {
            if (s.id == st.radioStreamActiveId) {
                RequestStreamPlayback(s.source, st.radioStreamVolume);
                break;
            }
        }
    }
}

void StopRadioStream(VItchState& st) {
    st.radioStreamActiveId.clear();
    st.radioStreamForcePlay = false;
    st.radioStreamPlaying = false;
    RequestStreamPlayback({}, st.radioStreamVolume);
}

void TuneRadioStation(VItchState& st, size_t idx) {
    if (idx >= st.radioStations.size()) return;
    safety::RunGuarded(ModuleId::Media, "tune-radio", [&] {
        const auto& s = st.radioStations[idx];
        const bool tunedWheel = radioStationTune(s.hash) != FALSE;
        if (s.sourceType == "stream" && IsHttpUrl(s.source)) {
            st.activeRadioStationIdx = static_cast<int>(idx);
            st.radioStreamActiveId = s.id;
            st.radioStreamForcePlay = !tunedWheel;
            RequestStreamPlayback(s.source, st.radioStreamVolume);
            st.radioStreamPlaying = true;
            char msg[112];
            std::snprintf(msg, sizeof(msg), "VItch Radio: streaming -> %s", s.name.c_str());
            showNotification(msg);
        } else {
            StopRadioStream(st);
            if (tunedWheel) {
                st.activeRadioStationIdx = static_cast<int>(idx);
                char msg[96];
                std::snprintf(msg, sizeof(msg), "VItch Radio: tuned -> %s", s.name.c_str());
                showNotification(msg);
            } else {
                showNotification("VItch Radio: enter a vehicle to tune folder station");
            }
        }
    });
}

void RemoveAllRadioStations(VItchState& st) {
    safety::RunGuarded(ModuleId::Media, "remove-radio", [&] {
        StopRadioStream(st);
        for (const auto& s : st.radioStations) {
            if (s.hash != 0) radioStationRemove(s.hash);
        }
        st.radioStations.clear();
        st.activeRadioStationIdx = -1;
        st.radioStationHash = 0;
    });
}

void ScanBoomboxTracks(VItchState& st) {
    st.boomboxTracks.clear();
    std::error_code ec;
    const auto root = RadioRootDir();
    if (!std::filesystem::exists(root, ec)) return;
    for (const auto& ent : std::filesystem::recursive_directory_iterator(root, ec)) {
        if (ent.is_regular_file() && IsAudioFile(ent.path())) {
            st.boomboxTracks.push_back(ent.path().wstring());
            if (st.boomboxTracks.size() >= 128) break;
        }
    }
    std::sort(st.boomboxTracks.begin(), st.boomboxTracks.end());
}

void StartBoombox(VItchState& st, bool attachToVehicle) {
    if (st.boomboxTracks.empty()) ScanBoomboxTracks(st);
    if (st.boomboxTracks.empty()) {
        showNotification("VItch Boombox: drop MP3/WAV/FLAC tracks into mods\\VItch\\radio\\");
        return;
    }
    safety::RunGuarded(ModuleId::Media, "start-boombox", [&] {
        if (st.boomboxHandle > 0) {
            audioStop(st.boomboxHandle);
            st.boomboxHandle = 0;
        }
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!me.valid()) return;
        const Vehicle car = PED::GET_VEHICLE_PED_IS_USING(me, FALSE);
        const Entity src = (attachToVehicle && car.valid() && ENTITY::DOES_ENTITY_EXIST(car)) ? car : me;
        st.boomboxWorldPos = ENTITY::GET_ENTITY_COORDS(src, FALSE);
        st.boomboxAttachToVehicle = attachToVehicle;

        st.boomboxTrackIdx = std::clamp(st.boomboxTrackIdx, 0, static_cast<int>(st.boomboxTracks.size()) - 1);
        const auto& path = st.boomboxTracks[static_cast<size_t>(st.boomboxTrackIdx)];
        st.boomboxHandle = audioPlayAt(path.c_str(), st.boomboxWorldPos, st.boomboxRange, st.boomboxVolume, TRUE);
        if (st.boomboxHandle > 0) {
            st.boomboxTrackName = std::filesystem::path(path).stem().string();
            char msg[128];
            std::snprintf(msg, sizeof(msg), "VItch Boombox (%s): %s",
                          attachToVehicle ? "Car/Player" : "World Drop", st.boomboxTrackName.c_str());
            showNotification(msg);
        } else {
            showNotification("VItch Boombox: audioPlayAt failed (see ViceHook.log)");
        }
    });
}

void NextBoomboxTrack(VItchState& st) {
    if (st.boomboxTracks.empty()) ScanBoomboxTracks(st);
    if (st.boomboxTracks.empty()) return;
    st.boomboxTrackIdx = (st.boomboxTrackIdx + 1) % static_cast<int>(st.boomboxTracks.size());
    StartBoombox(st, st.boomboxAttachToVehicle);
}

void StopBoombox(VItchState& st) {
    safety::RunGuarded(ModuleId::Media, "stop-boombox", [&] {
        if (st.boomboxHandle > 0) {
            audioStop(st.boomboxHandle);
            st.boomboxHandle = 0;
            st.boomboxTrackName.clear();
            showNotification("VItch Boombox: stopped");
        }
    });
}

void SetBoomboxVolume(VItchState& st, float vol) {
    st.boomboxVolume = std::clamp(vol, 0.0f, 1.0f);
    if (st.boomboxHandle > 0) {
        safety::RunGuarded(ModuleId::Media, "boombox-vol", [&] {
            audioVolume(st.boomboxHandle, st.boomboxVolume);
        });
    }
}

void SetBoomboxRange(VItchState& st, float range) {
    st.boomboxRange = std::clamp(range, 15.0f, 80.0f);
}

void RefreshPhoneComms(VItchState& st) {
    safety::RunGuarded(ModuleId::Media, "phone-comms", [&] {
        VhPhoneCall call{};
        const int cr = phoneCall(&call);
        if (cr == 1) {
            const char* stStr = (call.state == VH_CALL_RINGING) ? "Ringing"
                              : (call.state == VH_CALL_DIALING) ? "Dialing"
                              : (call.state == VH_CALL_TALKING) ? "On Call" : "Active";
            char buf[64];
            std::snprintf(buf, sizeof(buf), "%s (0x%08x)", stStr, call.contact);
            st.phoneCommsCall = buf;
        } else if (cr == 0) {
            st.phoneCommsCall = "Idle (no active call)";
        } else {
            st.phoneCommsCall = "Comms API unavailable";
        }

        VhPhoneThread threads[32] = {};
        const int tn = phoneThreads(threads, 32);
        st.phoneTotalThreads = (tn > 0) ? tn : 0;
        int unread = 0;
        for (int i = 0; i < tn && i < 32; ++i) {
            if (threads[i].unread > 0) unread += threads[i].unread;
        }
        st.phoneUnreadThreads = unread;

        const int rn = phoneReminders(nullptr, 0);
        st.phoneReminderCount = (rn > 0) ? rn : 0;
    });
}

void CleanupMediaAndPhone(VItchState& st, bool fromUnload) {
    StopBoombox(st);
    StopRadioStream(st);
    if (fromUnload) {
        RemoveAllRadioStations(st);
        ShutdownStreamThread();
        if (g_phoneIconTex >= 0) {
            releaseTexture(g_phoneIconTex);
            g_phoneIconTex = -1;
        }
        g_phoneIconTexTried = false;
        if (st.phoneNameLayer > 0) {
            layerFree(st.phoneNameLayer);
            st.phoneNameLayer = 0;
        }
        if (st.phoneScreenLayer > 0) {
            layerFree(st.phoneScreenLayer);
            st.phoneScreenLayer = 0;
        }
    }
    if (st.phoneShownLayer != 0) {
        phoneScreenShow(0);
        st.phoneShownLayer = 0;
    }
    st.phoneAppOpen = false;
}

}  // namespace vitch::media_phone
