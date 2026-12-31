#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <objidl.h>
#include <wincodec.h>

#include "companion_server.hpp"
#include "companion_protocol.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "bridge.hpp"
#include "catalog.hpp"
#include "director.hpp"
#include "features.hpp"
#include "garage_wardrobe.hpp"
#include "media_phone.hpp"
#include "safety.hpp"
#include "sandbox.hpp"
#include "spooner.hpp"

namespace vitch::companion {

namespace {

constexpr int kDiscoveryPort = 47621;
constexpr size_t kMaxHttpBodyBytes = 16384;
constexpr size_t kMaxRadioIconBodyBytes = 512 * 1024;
constexpr size_t kMaxSseClients = 4;

struct CompanionActionReq {
    std::string kind;
    std::string sub;
    std::string str;
    int64_t iVal = 0;
    double fVal = 0.0;
    bool bVal = false;
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
};

struct SseClient {
    SOCKET sock = INVALID_SOCKET;
    ULONGLONG lastPingMs = 0;
};

struct ThreadMessagesCache {
    uint32_t threadId = 0;
    std::string json;
};

std::atomic<bool> g_running{false};
std::atomic<bool> g_stopRequested{false};
std::thread g_worker;

std::atomic<SOCKET> g_listenSock{INVALID_SOCKET};
std::atomic<SOCKET> g_udpSock{INVALID_SOCKET};
int g_boundPort = 47620;

proto::PairingManager g_auth;

std::mutex g_dataMutex;
std::string g_hostName = "PC";
std::string g_buildName = "GTA VI";
std::string g_localIp = "127.0.0.1";
std::string g_snapshotJson = "{}";
std::string g_catalogJson;
std::string g_vehiclePartsJson = "{\"parts\":[]}";
std::string g_wardrobePiecesJson = "{\"pieces\":[]}";
std::string g_nearbyEntitiesJson = "{\"entities\":[]}";
std::string g_savesListJson = "{\"backups\":[]}";
std::vector<Entity> g_nearbyEntities;
uint32_t g_catalogBuiltVersion = 0;
std::unordered_map<uint32_t, std::string> g_threadJsonCache;
std::vector<CompanionActionReq> g_pendingActions;
std::vector<std::string> g_pendingSseFrames;
std::vector<std::string> g_pendingGameToasts;
std::atomic<bool> g_needImmediateSnapshot{true};
std::atomic<bool> g_hasPendingActions{false};
std::atomic<bool> g_hasPendingToasts{false};
std::atomic<int> g_sseClientCount{0};
std::atomic<ULONGLONG> g_lastClientActivityMs{0};
std::atomic<bool> g_previewRequested{false};
int g_previewCaptureId = 0;
ULONGLONG g_lastPreviewCaptureMs = 0;

ULONGLONG g_lastAuthSyncMs = 0;
ULONGLONG g_lastSnapshotBuildMs = 0;
ULONGLONG g_lastCommsRefreshMs = 0;
bool g_lastAuthConnected = false;
std::string g_lastPushedSnapshot;
std::string g_lastPushedCallJson;

std::string DetectHostName() {
    char buf[128] = {};
    DWORD sz = static_cast<DWORD>(sizeof(buf));
    if (GetComputerNameA(buf, &sz) && sz > 0) {
        return std::string(buf, sz);
    }
    return "GTA-VI-PC";
}

std::string DetectLocalLanIp() {
    // UDP connect trick (sends zero packets) picks the OS default outbound LAN IPv4 interface.
    WSADATA wsa{};
    const bool didWsa = (WSAStartup(MAKEWORD(2, 2), &wsa) == 0);
    std::string out = "127.0.0.1";
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s != INVALID_SOCKET) {
        sockaddr_in dst{};
        dst.sin_family = AF_INET;
        dst.sin_port = htons(53);
        inet_pton(AF_INET, "8.8.8.8", &dst.sin_addr);
        if (connect(s, reinterpret_cast<sockaddr*>(&dst), sizeof(dst)) == 0) {
            sockaddr_in local{};
            int len = sizeof(local);
            if (getsockname(s, reinterpret_cast<sockaddr*>(&local), &len) == 0) {
                char ip[64] = {};
                if (inet_ntop(AF_INET, &local.sin_addr, ip, sizeof(ip))) {
                    out = ip;
                }
            }
        }
        closesocket(s);
    }
    if (didWsa) WSACleanup();
    return out;
}

std::filesystem::path ResolveScreenshotsDir() {
    char logPath[512] = {};
    std::filesystem::path base;
    if (getLogPath(logPath, static_cast<int>(sizeof(logPath))) > 0 && logPath[0] != '\0') {
        base = std::filesystem::path(logPath).parent_path();
    } else {
        base = std::filesystem::current_path();
    }
    auto dir = base / "mods" / "VItch" / "screenshots";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return dir;
}

void QueueSseFrame(const char* eventName, const std::string& jsonData) {
    if (g_sseClientCount.load(std::memory_order_relaxed) <= 0) return;
    std::string frame;
    frame.reserve(jsonData.size() + 32);
    frame += "event: ";
    frame += eventName;
    frame += "\ndata: ";
    frame += jsonData;
    frame += "\n\n";
    std::lock_guard<std::mutex> lock(g_dataMutex);
    if (g_pendingSseFrames.size() < 64) {
        g_pendingSseFrames.push_back(std::move(frame));
    }
}

void QueueGameToast(const std::string& msg) {
    std::lock_guard<std::mutex> lock(g_dataMutex);
    if (g_pendingGameToasts.size() < 16) {
        g_pendingGameToasts.push_back(msg);
        g_hasPendingToasts.store(true, std::memory_order_release);
    }
}

struct KnownAppMeta {
    uint32_t id;
    const char* slug;
    const char* name;
};

// Known GTA VI build 1.0.2.1 stock app IDs documented in ViceHook docs/wiki/lua-hud-and-phone.md
constexpr KnownAppMeta kStockPhoneApps[] = {
    {0xDE4C1007u, "messages", "Messages"},
    {0xDAAF4950u, "contacts", "Contacts"},
    {0x25584DB6u, "camera",   "Camera"},
    {0x00945AD8u, "fitness",  "Fitness"},
    {0x1A7E17BCu, "gallery",  "Gallery"},
    {0x590C3B27u, "social",   "Social"},
    {0x6EAF6B7Du, "news",     "News"},
    {0x5E18DE2Bu, "weather",  "Weather"},
    {0xC55F9698u, "extra",    "Apps"},
    {0xA4FEB6F7u, "settings", "Settings"},
};

std::string ResolveContactName(uint32_t hash) {
    if (hash == 0) return {};
    static std::unordered_map<uint32_t, std::string> s_contactCache;
    auto it = s_contactCache.find(hash);
    if (it != s_contactCache.end()) return it->second;

    static constexpr const char* kKnownNames[] = {
        "brian", "jason", "lucia", "cal", "boobie", "dre", "drequan", "raul", "bautista",
        "vinny", "andy", "felipe", "beefslap", "roxy", "bae_luxe", "real_dimez",
        "player_jason", "player_lucia", "jason_lucia", "lucia_jason",
        "tommy", "manny", "carlos", "elena", "maria", "danny", "frank", "joe",
        "sam", "alex", "chris", "mike", "tony", "vic", "marco", "luis", "ricky",
        "sara", "kate", "emma", "chloe", "zoe", "maya", "nina", "rosa", "tina", "lisa",
        "mechanic", "taxi", "downtown_cab", "emergency", "911", "vcpd", "hospital",
        "buckme", "ammunation", "lifeinvader", "snapmatic", "impound", "insurance",
        "lester", "ron", "lamar", "simeon", "trevor", "michael", "franklin",
    };
    std::string resolved;
    for (const char* name : kKnownNames) {
        if (Joaat(name) == hash) {
            if (std::strcmp(name, "player_jason") == 0) { resolved = "Jason"; break; }
            if (std::strcmp(name, "player_lucia") == 0) { resolved = "Lucia"; break; }
            if (std::strcmp(name, "jason_lucia") == 0 || std::strcmp(name, "lucia_jason") == 0) { resolved = "Jason & Lucia"; break; }
            std::string pretty(name);
            bool cap = true;
            for (char& c : pretty) {
                if (c == '_') { c = ' '; cap = true; }
                else if (cap && c >= 'a' && c <= 'z') { c = static_cast<char>(c - 32); cap = false; }
                else { cap = false; }
            }
            resolved = std::move(pretty);
            break;
        }
    }
    if (resolved.empty()) {
        char labelBuf[128] = {};
        if (textLabelGet(hash, labelBuf, static_cast<int>(sizeof(labelBuf))) > 0 && labelBuf[0] != '\0') {
            resolved = labelBuf;
        }
    }
    if (s_contactCache.size() < 512) {
        s_contactCache.emplace(hash, resolved);
    }
    return resolved;
}

std::string SafeLabel(uint32_t hash) {
    if (hash == 0) return {};
    char buf[512] = {};
    const int n = textLabelGet(hash, buf, static_cast<int>(sizeof(buf)));
    if (n > 0 && buf[0] != '\0') return std::string(buf);
    return {};
}

std::string Hex8(uint32_t v) {
    char buf[12];
    std::snprintf(buf, sizeof(buf), "%08x", v);
    return std::string(buf);
}

void BuildCatalogJsonIfNeeded() {
    const uint32_t curVer = catalog::CatalogVersion();
    {
        std::lock_guard<std::mutex> lock(g_dataMutex);
        if (!g_catalogJson.empty() && g_catalogBuiltVersion == curVer) return;
    }

    std::ostringstream os;
    os << "{\"weathers\":[";
    const auto& weathers = catalog::Weathers();
    for (size_t i = 0; i < weathers.size(); ++i) {
        if (i > 0) os << ',';
        os << "{\"idx\":" << i << ",\"name\":\"" << proto::JsonEscape(weathers[i].name) << "\"}";
    }
    os << "],\"landmarks\":[";
    const auto& lms = catalog::Landmarks();
    for (size_t i = 0; i < lms.size(); ++i) {
        if (i > 0) os << ',';
        char coordBuf[96];
        std::snprintf(coordBuf, sizeof(coordBuf), "%.2f,\"y\":%.2f,\"z\":%.2f", lms[i].x, lms[i].y, lms[i].z);
        os << "{\"idx\":" << i << ",\"name\":\"" << proto::JsonEscape(lms[i].name) << "\",\"x\":" << coordBuf << "}";
    }
    os << "],\"vehicles\":[";
    const auto& vehs = catalog::Vehicles();
    for (size_t i = 0; i < vehs.size(); ++i) {
        if (i > 0) os << ',';
        os << "{\"idx\":" << i
           << ",\"name\":\"" << proto::JsonEscape(vehs[i].name) << "\""
           << ",\"category\":\"" << proto::JsonEscape(vehs[i].category) << "\""
           << ",\"id\":\"" << proto::JsonEscape(vehs[i].id) << "\""
           << ",\"addon\":" << (vehs[i].isAddon ? "true" : "false") << "}";
    }
    os << "],\"timecycles\":[";
    const auto& tcs = catalog::Timecycles();
    for (size_t i = 0; i < tcs.size(); ++i) {
        if (i > 0) os << ',';
        os << "{\"idx\":" << i << ",\"name\":\"" << proto::JsonEscape(tcs[i].name) << "\"}";
    }
    os << "],\"handlingPresets\":[";
    const auto& hps = catalog::HandlingPresets();
    for (size_t i = 0; i < hps.size(); ++i) {
        if (i > 0) os << ',';
        os << "{\"idx\":" << i << ",\"name\":\"" << proto::JsonEscape(hps[i].name) << "\"}";
    }
    os << "],\"paints\":[";
    const auto& paints = catalog::Paints();
    for (size_t i = 0; i < paints.size(); ++i) {
        if (i > 0) os << ',';
        os << "{\"idx\":" << i << ",\"name\":\"" << proto::JsonEscape(paints[i].name) << "\",\"rgb\":" << paints[i].rgb << "}";
    }
    os << "],\"peds\":[";
    const auto& peds = catalog::Peds();
    for (size_t i = 0; i < peds.size(); ++i) {
        if (i > 0) os << ',';
        os << "{\"idx\":" << i << ",\"name\":\"" << proto::JsonEscape(peds[i].name) << "\"}";
    }
    os << "],\"scenarios\":[";
    const auto& scens = director::CuratedScenarios();
    for (size_t i = 0; i < scens.size(); ++i) {
        if (i > 0) os << ',';
        os << "{\"idx\":" << i << ",\"name\":\"" << proto::JsonEscape(scens[i].name) << "\"}";
    }
    os << "],\"animScenes\":[";
    const auto& anims = director::CuratedAnimScenes();
    for (size_t i = 0; i < anims.size(); ++i) {
        if (i > 0) os << ',';
        os << "{\"idx\":" << i << ",\"name\":\"" << proto::JsonEscape(anims[i].name) << "\"}";
    }
    os << "],\"props\":[";
    const auto& props = spooner::CuratedProps();
    for (size_t i = 0; i < props.size(); ++i) {
        if (i > 0) os << ',';
        os << "{\"idx\":" << i << ",\"name\":\"" << proto::JsonEscape(props[i].name)
           << "\",\"category\":\"" << proto::JsonEscape(props[i].category) << "\"}";
    }
    os << "]}";
    std::string built = os.str();

    std::lock_guard<std::mutex> lock(g_dataMutex);
    g_catalogJson = std::move(built);
    g_catalogBuiltVersion = curVer;
}

void BuildSnapshotOnScriptThread(VItchState& st, bool refreshDeepComms) {
    // Refresh telemetry so coordinates, health, wanted, clock, and speed are always live for the phone.
    features::UpdateTelemetry(st);

    // Bank balances
    int64_t balWallet   = moneyGet(VH_MONEY_WALLET);
    int64_t balStash    = moneyGet(VH_MONEY_STASH);
    int64_t balChecking = moneyGet(VH_MONEY_CHECKING);
    int64_t balSavings  = moneyGet(VH_MONEY_SAVINGS);

    // Home apps & badges
    uint32_t homeIds[24] = {};
    uint32_t homeFlags[24] = {};
    const int homeCount = phoneHomeStatus(homeIds, homeFlags, 24);
    const bool pOpen = phoneScreenOpen() != FALSE;
    const uint32_t pFocus = phoneFocusedApp();
    const int pGen = phoneHomeGeneration();

    // Active call
    VhPhoneCall call{};
    const int callRes = phoneCall(&call);
    const char* callStateName = "idle";
    if (callRes == 1) {
        switch (call.state) {
            case VH_CALL_RINGING: callStateName = "ringing"; break;
            case VH_CALL_DIALING: callStateName = "dialing"; break;
            case VH_CALL_TALKING: callStateName = "talking"; break;
            case VH_CALL_ENDED:   callStateName = "ended";   break;
            default:              callStateName = "active";  break;
        }
    } else if (callRes == 0 && call.state == VH_CALL_ENDED) {
        callStateName = "ended";
    }
    const std::string callContactName = (call.contact != 0) ? ResolveContactName(call.contact) : std::string{};

    // Build call sub-JSON for instant SSE push on changes
    std::ostringstream callOs;
    callOs << "{\"state\":" << (callRes >= 0 ? call.state : 0)
           << ",\"stateName\":\"" << callStateName << "\""
           << ",\"contact\":\"" << Hex8(call.contact) << "\""
           << ",\"contactName\":\"" << proto::JsonEscape(callContactName) << "\""
           << ",\"direction\":" << call.direction
           << ",\"end\":" << call.end
           << ",\"phase\":" << call.phase << "}";
    const std::string callJson = callOs.str();

    // Deep phone reads (SIMs, threads, contacts, reminders, message caches) refreshed at <= 1.5s cadence
    static std::string s_simsJson = "[]";
    static std::string s_threadsJson = "[]";
    static std::string s_contactsJson = "[]";
    static std::string s_remindersJson = "[]";
    static std::string s_bodyJson = "[]";

    if (refreshDeepComms) {
        // SIMs
        VhPhoneSim sims[8] = {};
        const int simCount = phoneSims(sims, 8);
        std::unordered_map<uint32_t, uint32_t> threadToSim;
        std::ostringstream simOs;
        simOs << '[';
        if (simCount > 0) {
            const uint32_t jasonHash = Joaat("player_jason");
            const uint32_t luciaHash = Joaat("player_lucia");
            for (int i = 0; i < simCount && i < 8; ++i) {
                if (i > 0) simOs << ',';
                const char* slug = (sims[i].lead == jasonHash) ? "jason"
                                 : (sims[i].lead == luciaHash) ? "lucia" : "other";
                const char* leadName = (sims[i].lead == jasonHash) ? "Jason"
                                     : (sims[i].lead == luciaHash) ? "Lucia" : "SIM";
                simOs << "{\"id\":\"" << Hex8(sims[i].sim) << "\""
                      << ",\"lead\":\"" << slug << "\""
                      << ",\"leadName\":\"" << leadName << "\""
                      << ",\"newestThread\":\"" << Hex8(sims[i].newest) << "\"}";

                uint32_t sThreads[64] = {};
                const int stn = phoneSimThreads(sims[i].sim, sThreads, 64);
                for (int t = 0; t < stn && t < 64; ++t) {
                    if (threadToSim.find(sThreads[t]) == threadToSim.end()) {
                        threadToSim[sThreads[t]] = sims[i].sim;
                    }
                }
            }
        }
        simOs << ']';
        s_simsJson = simOs.str();

        // Reminders (also gives us human titles for text threads; cache persistently so titles survive dismissal!)
        static std::unordered_map<uint32_t, std::string> s_knownSourceTitles;
        VhPhoneReminder rems[32] = {};
        const int remCount = phoneReminders(rems, 32);
        std::ostringstream remOs;
        remOs << '[';
        if (remCount > 0) {
            for (int i = 0; i < remCount && i < 32; ++i) {
                if (i > 0) remOs << ',';
                const char* kind = (rems[i].kind == VH_REMINDER_TEXT)   ? "text"
                                 : (rems[i].kind == VH_REMINDER_SOCIAL) ? "social"
                                 : (rems[i].kind == VH_REMINDER_NEWS)   ? "news" : "other";
                std::string title = SafeLabel(rems[i].title);
                if (title.empty()) title = ResolveContactName(rems[i].source);
                std::string action = SafeLabel(rems[i].action);
                if (rems[i].source != 0 && !title.empty()) {
                    s_knownSourceTitles[rems[i].source] = title;
                }
                remOs << "{\"source\":\"" << Hex8(rems[i].source) << "\""
                      << ",\"kind\":\"" << kind << "\""
                      << ",\"title\":\"" << proto::JsonEscape(title) << "\""
                      << ",\"action\":\"" << proto::JsonEscape(action) << "\"}";
            }
        }
        remOs << ']';
        s_remindersJson = remOs.str();

        // Threads + incremental per-thread message cache (only rebuild dirty threads, max 4/tick to prevent frame spikes)
        struct CachedThreadSig { int messages = -1; uint32_t newest = 0; };
        static std::unordered_map<uint32_t, CachedThreadSig> s_threadSigs;
        static std::unordered_map<uint32_t, std::string> s_localThreadCache;

        VhPhoneThread threads[48] = {};
        const int tn = phoneThreads(threads, 48);
        bool threadCacheChanged = false;
        int rebuiltThreadsThisTick = 0;
        std::ostringstream thrOs;
        thrOs << '[';
        if (tn > 0) {
            int unknownIdx = 1;
            for (int i = 0; i < tn && i < 48; ++i) {
                if (i > 0) thrOs << ',';
                std::string preview = SafeLabel(threads[i].newest);
                std::string title;
                auto itTitle = s_knownSourceTitles.find(threads[i].thread);
                if (itTitle != s_knownSourceTitles.end()) {
                    title = itTitle->second;
                } else {
                    title = ResolveContactName(threads[i].thread);
                }
                if (title.empty()) {
                    title = "Contact #" + std::to_string(unknownIdx++);
                }
                const uint32_t simId = (threadToSim.count(threads[i].thread) > 0) ? threadToSim[threads[i].thread] : 0;
                thrOs << "{\"id\":\"" << Hex8(threads[i].thread) << "\""
                      << ",\"simId\":\"" << Hex8(simId) << "\""
                      << ",\"messages\":" << threads[i].messages
                      << ",\"unread\":" << (threads[i].unread > 0 ? threads[i].unread : 0)
                      << ",\"title\":\"" << proto::JsonEscape(title) << "\""
                      << ",\"preview\":\"" << proto::JsonEscape(preview) << "\"}";

                // Only re-read full thread messages when count/newest actually changed (capped at 4/tick)
                const auto sigIt = s_threadSigs.find(threads[i].thread);
                const bool dirty = (sigIt == s_threadSigs.end()) ||
                                   (sigIt->second.messages != threads[i].messages) ||
                                   (sigIt->second.newest != threads[i].newest);
                if (dirty && rebuiltThreadsThisTick < 4) {
                    ++rebuiltThreadsThisTick;
                    uint32_t msgKeys[64] = {};
                    const int mn = phoneMessages(threads[i].thread, msgKeys, 64);
                    std::ostringstream mOs;
                    mOs << "{\"threadId\":\"" << Hex8(threads[i].thread) << "\""
                        << ",\"title\":\"" << proto::JsonEscape(title) << "\",\"messages\":[";
                    if (mn > 0) {
                        for (int m = 0; m < mn && m < 64; ++m) {
                            if (m > 0) mOs << ',';
                            std::string mText = SafeLabel(msgKeys[m]);
                            if (mText.empty()) mText = "[Message 0x" + Hex8(msgKeys[m]) + "]";
                            const int flags = phoneMessageState(msgKeys[m]);
                            const bool unread = (flags >= 0) && ((flags & 0xFF000) == 0x1000);
                            const int rBits = (flags >= 0) ? (flags & 0xFF0) : 0;
                            const char* replyStr = (rBits == 0x20) ? "waiting" : (rBits == 0x40) ? "replied" : "none";
                            const int choice = (flags >= 0) ? (flags & 0xF) : 0;
                            const bool asksReply = (flags >= 0) && ((flags & 0xF00000) == 0x400000);
                            mOs << "{\"key\":\"" << Hex8(msgKeys[m]) << "\""
                                << ",\"text\":\"" << proto::JsonEscape(mText) << "\""
                                << ",\"unread\":" << (unread ? "true" : "false")
                                << ",\"replyState\":\"" << replyStr << "\""
                                << ",\"choice\":" << choice
                                << ",\"asksReply\":" << (asksReply ? "true" : "false") << "}";
                        }
                    }
                    mOs << "]}";
                    s_localThreadCache[threads[i].thread] = mOs.str();
                    s_threadSigs[threads[i].thread] = CachedThreadSig{threads[i].messages, threads[i].newest};
                    threadCacheChanged = true;
                }
            }
        }
        thrOs << ']';
        s_threadsJson = thrOs.str();

        // Contacts
        VhPhoneContact contacts[64] = {};
        const int cn = phoneContacts(contacts, 64);
        std::ostringstream conOs;
        conOs << '[';
        if (cn > 0) {
            int unknownConIdx = 1;
            for (int i = 0; i < cn && i < 64; ++i) {
                if (i > 0) conOs << ',';
                std::string cName = ResolveContactName(contacts[i].contact);
                if (cName.empty()) {
                    auto itKnown = s_knownSourceTitles.find(contacts[i].contact);
                    if (itKnown != s_knownSourceTitles.end()) cName = itKnown->second;
                }
                if (cName.empty()) {
                    cName = "Contact #" + std::to_string(unknownConIdx++);
                }
                conOs << "{\"id\":\"" << Hex8(contacts[i].contact) << "\""
                      << ",\"name\":\"" << proto::JsonEscape(cName) << "\""
                      << ",\"sims\":[";
                const int sc = std::clamp(contacts[i].simCount, 0, 4);
                for (int s = 0; s < sc; ++s) {
                    if (s > 0) conOs << ',';
                    conOs << '"' << Hex8(contacts[i].sims[s]) << '"';
                }
                conOs << "]}";
            }
        }
        conOs << ']';
        s_contactsJson = conOs.str();

        if (threadCacheChanged) {
            std::lock_guard<std::mutex> lock(g_dataMutex);
            g_threadJsonCache = s_localThreadCache;
        }
    }

    // Body controls (Fitness) — rebuild on every snapshot so morph slider commits NEVER snap back!
    {
        static Ped s_lastProbedBodyPed{};
        const Ped curBodyPed = PLAYER::PLAYER_PED_ID();
        if (curBodyPed.valid() && s_lastProbedBodyPed != curBodyPed) {
            s_lastProbedBodyPed = curBodyPed;
            garage_wardrobe::RefreshBodyControls(st);
        }
        std::ostringstream bodyOs;
        bodyOs << '[';
        for (size_t i = 0; i < st.bodyControls.size() && i < 64; ++i) {
            if (i > 0) bodyOs << ',';
            char vBuf[24];
            std::snprintf(vBuf, sizeof(vBuf), "%.2f", st.bodyControls[i].value);
            bodyOs << "{\"idx\":" << i
                   << ",\"id\":\"" << Hex8(st.bodyControls[i].id) << "\""
                   << ",\"label\":\"" << proto::JsonEscape(st.bodyControls[i].label) << "\""
                   << ",\"value\":" << vBuf << "}";
        }
        bodyOs << ']';
        s_bodyJson = bodyOs.str();
    }

    // Assemble full snapshot JSON
    std::ostringstream os;
    char num[512];

    os << "{\"version\":\"" << VITCH_VERSION_STR << "\""
       << ",\"build\":\"" << proto::JsonEscape(g_buildName) << "\""
       << ",\"host\":\"" << proto::JsonEscape(g_hostName) << "\""
       << ",\"themeId\":" << static_cast<int>(st.theme)
       << ",\"saveGuard\":{\"mode\":" << static_cast<int>(st.saveGuardMode)
       << ",\"engaged\":" << (st.saveGuardEngaged ? "true" : "false")
       << ",\"reason\":\"" << proto::JsonEscape(st.saveGuardReason) << "\"}"
       << ",\"toggles\":{"
       << "\"godMode\":" << (st.godMode ? "true" : "false")
       << ",\"noClip\":" << (st.noClip ? "true" : "false")
       << ",\"cleanRecording\":" << (st.cleanRecordingMode ? "true" : "false")
       << ",\"neverWanted\":" << (st.neverWanted ? "true" : "false")
       << ",\"superJump\":" << (st.superJump ? "true" : "false")
       << ",\"infiniteStamina\":" << (st.infiniteStamina ? "true" : "false")
       << ",\"fastRegen\":" << (st.fastHealthRegen ? "true" : "false")
       << ",\"noRagdoll\":" << (st.noRagdoll ? "true" : "false")
       << ",\"invisible\":" << (st.invisible ? "true" : "false")
       << ",\"walkOnWater\":" << (st.walkOnWater ? "true" : "false")
       << ",\"policeIgnore\":" << (st.policeIgnore ? "true" : "false")
       << ",\"everyoneIgnore\":" << (st.everyoneIgnore ? "true" : "false")
       << ",\"bigHead\":" << (st.bigHeadMode ? "true" : "false")
       << ",\"alwaysCleanPlayer\":" << (st.alwaysCleanPlayer ? "true" : "false")
       << ",\"infiniteConsumables\":" << (st.infiniteConsumables ? "true" : "false")
       << ",\"cameraViewLock\":" << st.cameraViewLock
       << ",\"freecam\":" << (st.freecamActive ? "true" : "false")
       << ",\"ghostObserver\":" << (st.ghostObserver ? "true" : "false")
       << ",\"nightVision\":" << (st.nightVision ? "true" : "false")
       << ",\"freezeClock\":" << (st.freezeClock ? "true" : "false")
       << ",\"followPcClock\":" << (st.followPcClock ? "true" : "false")
       << ",\"weatherLocked\":" << (st.weatherLocked ? "true" : "false")
       << ",\"selectedWeatherIdx\":" << st.selectedWeatherIdx
       << ",\"randomWeather\":" << (st.randomWeatherEnabled ? "true" : "false")
       << ",\"timecycleIdx\":" << st.timecycleIdx;

    std::snprintf(num, sizeof(num),
                  ",\"moveSpeedMult\":%.2f,\"noClipSpeed\":%.1f,\"superJumpPower\":%.1f,\"timeScale\":%.2f,\"snowActive\":%s,\"snowLevel\":%.2f,\"rainActive\":%s,\"rainIntensity\":%.2f,\"windActive\":%s,\"windSpeed\":%.2f,\"wetnessActive\":%s,\"wetnessLevel\":%.2f,\"waveActive\":%s,\"waveHeightScale\":%.2f,\"trafficDensity\":%.2f,\"pedDensity\":%.2f}",
                  st.moveSpeedMult, st.noClipSpeed, st.superJumpPower,
                  st.timeScale,
                  st.snowOverrideActive ? "true" : "false", st.snowLevel,
                  st.rainOverrideActive ? "true" : "false", st.rainIntensity,
                  st.windOverrideActive ? "true" : "false", st.windSpeed,
                  st.wetnessOverrideActive ? "true" : "false", st.wetnessLevel,
                  st.waveOverrideActive ? "true" : "false", st.waveHeightScale,
                  st.trafficDensity, st.pedDensity);
    os << num;

    std::snprintf(num, sizeof(num),
                  ",\"telemetry\":{\"valid\":%s,\"inVehicle\":%s,\"speedoUseMph\":%s,\"x\":%.2f,\"y\":%.2f,\"z\":%.2f,\"heading\":%.1f,\"health\":%d,\"maxHealth\":%d,\"armor\":%d,\"wanted\":%d,\"speedKmh\":%.1f,\"engineRpm\":%d,\"redlineRpm\":%d,\"currentGear\":%d,\"wheelspin\":%s,\"hour\":%d,\"minute\":%d}",
                  st.telemetry.validPlayer ? "true" : "false",
                  st.telemetry.inVehicle ? "true" : "false",
                  st.speedoUseMph ? "true" : "false",
                  st.telemetry.pos.x, st.telemetry.pos.y, st.telemetry.pos.z,
                  st.telemetry.headingDeg,
                  st.telemetry.health, st.telemetry.maxHealth, st.telemetry.armor,
                  st.telemetry.wantedLevel, st.telemetry.speedKmh,
                  st.telemetry.engineRpm, st.telemetry.redlineRpm, st.telemetry.currentGear,
                  st.telemetry.wheelspin ? "true" : "false",
                  st.telemetry.clockHour, st.telemetry.clockMinute);
    os << num;

    // Phone block
    os << ",\"phone\":{\"open\":" << (pOpen ? "true" : "false")
       << ",\"focusedApp\":\"" << Hex8(pFocus) << "\""
       << ",\"generation\":" << pGen
       << ",\"homeApps\":[";

    bool emittedAnyHome = false;
    if (homeCount > 0) {
        for (int i = 0; i < homeCount && i < 24; ++i) {
            if (emittedAnyHome) os << ',';
            emittedAnyHome = true;
            const char* slug = "extra";
            const char* name = "App";
            for (const auto& m : kStockPhoneApps) {
                if (m.id == homeIds[i]) {
                    slug = m.slug;
                    name = m.name;
                    break;
                }
            }
            const bool badge = (homeFlags[i] & VH_PHONE_TILE_BADGE) != 0;
            os << "{\"id\":\"" << Hex8(homeIds[i]) << "\""
               << ",\"slug\":\"" << slug << "\""
               << ",\"name\":\"" << name << "\""
               << ",\"badge\":" << (badge ? "true" : "false") << "}";
        }
    } else {
        // Fallback default 10 stock apps before the player opens the in-game phone once
        for (size_t i = 0; i < std::size(kStockPhoneApps); ++i) {
            if (i > 0) os << ',';
            os << "{\"id\":\"" << Hex8(kStockPhoneApps[i].id) << "\""
               << ",\"slug\":\"" << kStockPhoneApps[i].slug << "\""
               << ",\"name\":\"" << kStockPhoneApps[i].name << "\""
               << ",\"badge\":false}";
        }
    }
    os << "],\"call\":" << callJson
       << ",\"sims\":" << s_simsJson
       << ",\"threads\":" << s_threadsJson
       << ",\"contacts\":" << s_contactsJson
       << ",\"reminders\":" << s_remindersJson << "}";

    // Bank
    os << ",\"bank\":{\"wallet\":" << balWallet
       << ",\"stash\":" << balStash
       << ",\"checking\":" << balChecking
       << ",\"savings\":" << balSavings
       << ",\"modAddedWallet\":" << st.modAddedWallet
       << ",\"modAddedChecking\":" << st.modAddedChecking
       << ",\"modAddedStash\":" << st.modAddedStash << "}";

    // Radio & Boombox (cached station list + hash-gated track label lookups for zero perf cost)
    uint32_t nowRadioHash = 0;
    int nowRadioIdx = -1;
    std::string nowRadioName;
    static uint32_t s_lastTrackTitleHash = 0;
    static uint32_t s_lastTrackArtistHash = 0;
    static std::string s_cachedTrackTitle;
    static std::string s_cachedTrackArtist;
    static std::string s_cachedGameStationsJson = "[]";
    static ULONGLONG s_lastGameStationsScanMs = 0;
    static int s_lastUnlockedStationCount = -1;

    safety::RunGuarded(ModuleId::Media, "companion-radio-read", [&] {
        nowRadioHash = radioStationNow();
        nowRadioIdx = AUDIO::GET_PLAYER_RADIO_STATION_INDEX();
        for (const auto& cs : st.radioStations) {
            if (cs.hash == nowRadioHash && nowRadioHash != 0) {
                nowRadioName = cs.name;
                break;
            }
        }
        if (nowRadioName.empty() && st.radioStreamPlaying && !st.radioStreamActiveId.empty()) {
            for (const auto& cs : st.radioStations) {
                if (cs.id == st.radioStreamActiveId) {
                    nowRadioName = cs.name;
                    break;
                }
            }
        }
        if (nowRadioName.empty() && nowRadioHash != 0) {
            nowRadioName = SafeLabel(nowRadioHash);
            if (nowRadioName.empty()) {
                nowRadioName = "Station 0x" + Hex8(nowRadioHash);
            }
        }

        // Resolve live song title & artist only when track/artist hash actually changes
        const Ped me = PLAYER::PLAYER_PED_ID();
        Entity radioEnt{};
        if (me.valid()) {
            const Vehicle car = PED::GET_VEHICLE_PED_IS_USING(me, FALSE);
            radioEnt = car.valid() ? static_cast<Entity>(car) : static_cast<Entity>(me);
        }
        uint32_t titleHash = 0;
        uint32_t artistHash = 0;
        if (radioEnt.valid()) {
            titleHash = static_cast<uint32_t>(_UNNAMED::VI_GET_ENTITY_RADIO_TRACK_TITLE(radioEnt));
            artistHash = static_cast<uint32_t>(_UNNAMED::VI_GET_ENTITY_RADIO_TRACK_ARTIST(radioEnt));
        }
        if (titleHash != s_lastTrackTitleHash) {
            s_lastTrackTitleHash = titleHash;
            s_cachedTrackTitle = (titleHash != 0) ? SafeLabel(titleHash) : std::string();
        }
        if (artistHash != s_lastTrackArtistHash) {
            s_lastTrackArtistHash = artistHash;
            s_cachedTrackArtist = (artistHash != 0) ? SafeLabel(artistHash) : std::string();
        }

        // Enumerate unlocked in-game radio stations & podcasts at most every 15s (or when count changes)
        const ULONGLONG nowMs = GetTickCount64();
        const int numStations = std::clamp(AUDIO::GET_NUM_UNLOCKED_RADIO_STATIONS(), 0, 64);
        if (numStations != s_lastUnlockedStationCount || (nowMs - s_lastGameStationsScanMs >= 15000ULL)) {
            s_lastUnlockedStationCount = numStations;
            s_lastGameStationsScanMs = nowMs;
            std::ostringstream gs;
            gs << '[';
            int emitted = 0;
            for (int i = 0; i < numStations; ++i) {
                const uint32_t sh = static_cast<uint32_t>(AUDIO::GET_RADIO_STATION_NAME(i));
                if (sh == 0) continue;
                std::string sname = SafeLabel(sh);
                if (sname.empty()) {
                    for (const auto& cs : st.radioStations) {
                        if (cs.hash == sh) { sname = cs.name; break; }
                    }
                }
                if (sname.empty()) sname = "Station " + std::to_string(i + 1);
                if (emitted++ > 0) gs << ',';
                gs << "{\"idx\":" << i
                   << ",\"hash\":\"" << Hex8(sh) << "\""
                   << ",\"name\":\"" << proto::JsonEscape(sname) << "\"}";
            }
            gs << ']';
            s_cachedGameStationsJson = gs.str();
        }
    });

    static std::string s_cachedRadioRootUtf8;
    if (s_cachedRadioRootUtf8.empty()) {
        const std::wstring wroot = media_phone::GetRadioRootDir().wstring();
        if (!wroot.empty()) {
            const int n = WideCharToMultiByte(CP_UTF8, 0, wroot.c_str(), static_cast<int>(wroot.size()), nullptr, 0, nullptr, nullptr);
            if (n > 0) {
                s_cachedRadioRootUtf8.resize(static_cast<size_t>(n));
                WideCharToMultiByte(CP_UTF8, 0, wroot.c_str(), static_cast<int>(wroot.size()), s_cachedRadioRootUtf8.data(), n, nullptr, nullptr);
            }
        }
    }

    os << ",\"radio\":{\"activeIdx\":" << st.activeRadioStationIdx
       << ",\"nowPlaying\":\"" << proto::JsonEscape(nowRadioName) << "\""
       << ",\"nowPlayingHash\":\"" << Hex8(nowRadioHash) << "\""
       << ",\"nowPlayingIdx\":" << nowRadioIdx
       << ",\"nowTrackTitle\":\"" << proto::JsonEscape(s_cachedTrackTitle) << "\""
       << ",\"nowTrackArtist\":\"" << proto::JsonEscape(s_cachedTrackArtist) << "\""
       << ",\"gameStations\":" << s_cachedGameStationsJson
       << ",\"radioRootDir\":\"" << proto::JsonEscape(s_cachedRadioRootUtf8) << "\""
       << ",\"streamPlaying\":" << (st.radioStreamPlaying ? "true" : "false");
    std::snprintf(num, sizeof(num), ",\"streamVolume\":%.2f", st.radioStreamVolume);
    os << num << ",\"stations\":[";
    for (size_t i = 0; i < st.radioStations.size(); ++i) {
        if (i > 0) os << ',';
        const auto& rs = st.radioStations[i];
        os << "{\"idx\":" << i
           << ",\"id\":\"" << proto::JsonEscape(rs.id) << "\""
           << ",\"name\":\"" << proto::JsonEscape(rs.name) << "\""
           << ",\"sourceType\":\"" << proto::JsonEscape(rs.sourceType) << "\""
           << ",\"source\":\"" << proto::JsonEscape(rs.source) << "\""
           << ",\"resolvedPath\":\"" << proto::JsonEscape(rs.resolvedPath) << "\""
           << ",\"trackCount\":" << rs.trackCount
           << ",\"builtin\":" << (rs.builtin ? "true" : "false")
           << ",\"hasCustomIcon\":" << ((!rs.builtin && !rs.iconPath.empty()) ? "true" : "false")
           << ",\"iconRev\":" << rs.iconRev << "}";
    }
    std::snprintf(num, sizeof(num), "],\"boomboxActive\":%s,\"boomboxAttach\":%s,\"boomboxTrack\":\"",
                  st.boomboxHandle > 0 ? "true" : "false",
                  st.boomboxAttachToVehicle ? "true" : "false");
    os << num << proto::JsonEscape(st.boomboxTrackName) << "\"";
    std::snprintf(num, sizeof(num), ",\"boomboxVolume\":%.2f,\"boomboxRange\":%.1f}",
                  st.boomboxVolume, st.boomboxRange);
    os << num;

    // Fitness & Wardrobe
    const bool clothesStripped = (st.preStripOutfitId != 0 || !st.preStripOutfitKeys.empty());
    os << ",\"fitness\":{\"controls\":" << s_bodyJson
       << ",\"bodyPresetIdx\":" << st.bodyPresetIdx
       << ",\"stripped\":" << (clothesStripped ? "true" : "false")
       << ",\"modelSwapped\":" << (st.modelSwapped ? "true" : "false")
       << ",\"isAnimal\":" << (st.activeModelIsAnimal ? "true" : "false")
       << ",\"isBird\":" << (st.activeModelIsBird ? "true" : "false")
       << ",\"activeModelName\":\"" << proto::JsonEscape(st.activeModelName) << "\""
       << ",\"outfits\":[";
    for (size_t i = 0; i < st.savedOutfitRecords.size() && i < 16; ++i) {
        if (i > 0) os << ',';
        os << "{\"idx\":" << i << ",\"name\":\"" << proto::JsonEscape(st.savedOutfitRecords[i].name) << "\"}";
    }
    os << "]}";

    // GPS
    bool wpActive = false;
    Vector3 wpCoords{};
    safety::RunGuarded(ModuleId::Warp, "companion-wp-read", [&] {
        wpActive = HUD::IS_WAYPOINT_ACTIVE() != FALSE;
        if (wpActive) wpCoords = MAP::_GET_WAYPOINT_COORDS();
    });
    os << ",\"gps\":{\"favoriteVehicle\":\"" << proto::JsonEscape(st.favoriteVehicleName) << "\",\"bookmarks\":[";
    for (size_t i = 0; i < st.bookmarks.size(); ++i) {
        if (i > 0) os << ',';
        std::snprintf(num, sizeof(num), "%.2f,\"y\":%.2f,\"z\":%.2f",
                      st.bookmarks[i].x, st.bookmarks[i].y, st.bookmarks[i].z);
        os << "{\"idx\":" << i << ",\"name\":\"" << proto::JsonEscape(st.bookmarks[i].name) << "\",\"x\":" << num << "}";
    }
    std::snprintf(num, sizeof(num), "],\"mapPinCount\":%zu,\"waypointActive\":%s,\"waypointX\":%.2f,\"waypointY\":%.2f}",
                  st.mapMarkers.size(), wpActive ? "true" : "false", wpCoords.x, wpCoords.y);
    os << num;

    // Garage, Loadouts, Squad & Extra Cheats
    os << ",\"garage\":[";
    for (size_t i = 0; i < st.garage.size() && i < 32; ++i) {
        if (i > 0) os << ',';
        os << "{\"idx\":" << i << ",\"name\":\"" << proto::JsonEscape(st.garage[i].name) << "\"}";
    }
    os << "],\"loadouts\":[";
    for (size_t i = 0; i < st.savedLoadouts.size() && i < 24; ++i) {
        if (i > 0) os << ',';
        os << "{\"idx\":" << i << ",\"name\":\"" << proto::JsonEscape(st.savedLoadouts[i].name) << "\"}";
    }
    os << "],\"arsenal\":{\"zeroRecoil\":" << (st.zeroRecoil ? "true" : "false")
       << ",\"infiniteAmmo\":" << (st.infiniteAmmo ? "true" : "false")
       << ",\"infiniteClip\":" << (st.infiniteClip ? "true" : "false")
       << ",\"oneShotKill\":" << (st.oneShotKill ? "true" : "false")
       << ",\"aimAssist\":" << (st.aimAssistEnabled ? "true" : "false")
       << ",\"aimAssistHeadshot\":" << (st.aimAssistHeadshot ? "true" : "false");
    std::snprintf(num, sizeof(num), ",\"aimAssistFov\":%.2f,\"gunMode\":%d}", st.aimAssistFov, static_cast<int>(st.gunMode));
    os << num
       << ",\"vehicle\":{\"autoDrive\":" << ((st.vehAutoDriveActive || st.vehAutoCruise) ? "true" : "false")
       << ",\"godMode\":" << (st.vehGodMode ? "true" : "false")
       << ",\"autoRepair\":" << (st.vehAutoRepair ? "true" : "false")
       << ",\"alwaysClean\":" << (st.vehAlwaysClean ? "true" : "false")
       << ",\"infiniteFuel\":" << (st.vehInfiniteFuel ? "true" : "false")
       << ",\"armourInstalled\":" << (st.vehArmourInstalled ? "true" : "false")
       << ",\"sirenKitInstalled\":" << (st.vehSirenKitInstalled ? "true" : "false")
       << ",\"seatbelt\":" << (st.vehSeatbelt ? "true" : "false")
       << ",\"nitrous\":" << (st.vehNitrousEnabled ? "true" : "false")
       << ",\"hornBoost\":" << (st.vehHornBoost ? "true" : "false")
       << ",\"lowGravity\":" << (st.vehLowGravity ? "true" : "false")
       << ",\"flyMode\":" << (st.vehFlyMode ? "true" : "false")
       << ",\"noBurstTyres\":" << (st.vehNoBurstTyres ? "true" : "false")
       << ",\"autoFlip\":" << (st.vehAutoFlip ? "true" : "false")
       << ",\"vehJump\":" << (st.vehJump ? "true" : "false")
       << ",\"doorsLocked\":" << (st.vehDoorsLocked ? "true" : "false")
       << ",\"sirenTraffic\":" << (st.vehSirenTraffic ? "true" : "false")
       << ",\"lightsMode\":" << st.vehLightsMode
       << ",\"sirenMode\":" << st.vehSirenMode
       << ",\"handlingPresetIdx\":" << st.vehHandlingPresetIdx
       << ",\"paintIdx\":" << st.vehPaintIdx;
    std::snprintf(num, sizeof(num), ",\"enginePower\":%.1f,\"grip\":%.2f,\"brake\":%.2f,\"customPlate\":\"",
                  st.vehEnginePower, st.vehGrip, st.vehBrake);
    os << num << proto::JsonEscape(st.customPlate) << "\"}"
       << ",\"director\":{\"orbitCam\":" << (st.orbitCamActive ? "true" : "false")
       << ",\"dollyPlaying\":" << (st.dollyPlaying ? "true" : "false")
       << ",\"dollyLoop\":" << (st.dollyLoop ? "true" : "false")
       << ",\"dollyKeyframes\":" << st.dollyKeyframes.size();
    std::snprintf(num, sizeof(num), ",\"freecamSpeed\":%.1f,\"freecamFov\":%.1f,\"orbitRadius\":%.1f,\"orbitHeight\":%.1f,\"orbitSpeed\":%.1f,\"dollyDuration\":%.1f}",
                  st.freecamSpeed, st.freecamFov, st.orbitRadius, st.orbitHeight, st.orbitSpeedDeg, st.dollyDurationSec);
    static bool s_scenesInitialized = false;
    if (refreshDeepComms && !s_scenesInitialized && st.spoonerSceneFiles.empty()) {
        s_scenesInitialized = true;
        spooner::RefreshSceneList(st);
    }

    os << num
       << ",\"spooner\":{\"camActive\":" << (st.spoonerCamActive ? "true" : "false")
       << ",\"propCount\":" << st.spoonerProps.size()
       << ",\"selectedIdx\":" << st.spoonerSelectedIdx
       << ",\"scenes\":[";
    for (size_t i = 0; i < st.spoonerSceneFiles.size() && i < 24; ++i) {
        if (i > 0) os << ',';
        os << "\"" << proto::JsonEscape(st.spoonerSceneFiles[i]) << "\"";
    }
    os << "]}";

    static std::string s_flowJson = "{\"known\":false,\"running\":false,\"ticking\":false,\"busy\":false,\"activeNodes\":0}";
    if (refreshDeepComms) {
        VhFlow fl{};
        if (getFlowState(&fl) != FALSE) {
            std::ostringstream fos;
            fos << "{\"known\":true,\"running\":" << (fl.running ? "true" : "false")
                << ",\"ticking\":" << (fl.ticking ? "true" : "false")
                << ",\"busy\":" << (fl.busy ? "true" : "false")
                << ",\"activeNodes\":" << fl.activeNodes << "}";
            s_flowJson = fos.str();
        }
    }
    os << ",\"storyFlow\":" << s_flowJson
       << ",\"safety\":{\"autoBackupBeforeMods\":" << (st.autoBackupBeforeMods ? "true" : "false")
       << ",\"sessionAutoBackedUp\":" << (st.sessionAutoBackedUp ? "true" : "false")
       << ",\"rememberOptions\":" << (st.rememberOptions ? "true" : "false")
       << ",\"showSpeedometer\":" << (st.showSpeedometer ? "true" : "false")
       << ",\"showMicroHud\":" << (st.showMicroHud ? "true" : "false")
       << ",\"espVehicles\":" << (st.espVehicles ? "true" : "false")
       << ",\"espPeds\":" << (st.espPeds ? "true" : "false")
       << ",\"aimInspector\":" << (st.showCrosshairInspector ? "true" : "false") << "}"
       << ",\"favorites\":[";
    for (size_t i = 0; i < st.favorites.size() && i < 24; ++i) {
        if (i > 0) os << ',';
        os << "{\"idx\":" << i
           << ",\"kind\":\"" << proto::JsonEscape(st.favorites[i].kind) << "\""
           << ",\"label\":\"" << proto::JsonEscape(st.favorites[i].label) << "\"}";
    }
    os << "]"
       << ",\"sandbox\":{\"blackHole\":" << (st.sandboxBlackHole ? "true" : "false")
       << ",\"vortex\":" << (st.sandboxVortex ? "true" : "false")
       << ",\"repulsor\":" << (st.sandboxRepulsor ? "true" : "false")
       << ",\"superPunch\":" << (st.sandboxSuperPunch ? "true" : "false")
       << ",\"freezeTraffic\":" << (st.sandboxFreezeTraffic ? "true" : "false")
       << ",\"streetRiot\":" << (st.sandboxStreetRiot ? "true" : "false")
       << ",\"pedsFlee\":" << (st.sandboxPedsFlee ? "true" : "false")
       << ",\"groundSlam\":" << (st.sandboxGroundSlam ? "true" : "false")
       << ",\"gravityInvert\":" << (st.sandboxGravityInvert ? "true" : "false")
       << ",\"carRain\":" << (st.sandboxCarRain ? "true" : "false")
       << ",\"fireTrail\":" << (st.sandboxFireTrail ? "true" : "false")
       << ",\"earthquake\":" << (st.sandboxEarthquake ? "true" : "false") << "}"
       << ",\"squad\":{\"count\":" << st.squadPeds.size() << "}}";

    const std::string snap = os.str();
    {
        std::lock_guard<std::mutex> lock(g_dataMutex);
        g_snapshotJson = snap;
    }

    if (callJson != g_lastPushedCallJson) {
        g_lastPushedCallJson = callJson;
        QueueSseFrame("call", callJson);
    }
    if (snap != g_lastPushedSnapshot) {
        g_lastPushedSnapshot = snap;
        QueueSseFrame("snapshot", snap);
    }
}

void RebuildVehiclePartsJson(VItchState& s, bool rescan) {
    if (rescan) features::RefreshModShopForCurrentVehicle(s);
    std::ostringstream pos;
    pos << "{\"parts\":[";
    const Ped me = PLAYER::PLAYER_PED_ID();
    const Vehicle car = me.valid() ? PED::GET_VEHICLE_PED_IS_USING(me, FALSE) : Vehicle{};
    uint32_t installed[128] = {};
    const int instCount = car.valid() ? std::max(0, getVehicleParts(car, installed, 128)) : 0;
    for (size_t i = 0; i < s.modShopParts.size() && i < 160; ++i) {
        const auto& pt = s.modShopParts[i];
        bool has = false;
        for (int k = 0; k < instCount; ++k) {
            if (installed[k] == pt.id) { has = true; break; }
        }
        if (i > 0) pos << ',';
        pos << "{\"id\":" << pt.id << ",\"name\":\"" << proto::JsonEscape(pt.name)
            << "\",\"installed\":" << (has ? "true" : "false") << "}";
    }
    pos << "]}";
    const std::string built = pos.str();
    {
        std::lock_guard<std::mutex> lock(g_dataMutex);
        g_vehiclePartsJson = built;
    }
    QueueSseFrame("vehicle_parts", built);
}

void RebuildWardrobePiecesJson(VItchState& s) {
    garage_wardrobe::RefreshWornPieces(s);
    std::ostringstream wos;
    wos << "{\"pieces\":[";
    bool first = true;
    for (size_t i = 0; i < s.removedWornPieces.size() && i < 32; ++i) {
        if (!first) wos << ',';
        first = false;
        wos << "{\"id\":" << s.removedWornPieces[i].item
            << ",\"name\":\"" << proto::JsonEscape(s.removedWornPieces[i].label) << "\",\"removed\":true}";
    }
    for (size_t i = 0; i < s.wornPieces.size() && i < 64; ++i) {
        if (!first) wos << ',';
        first = false;
        wos << "{\"id\":" << s.wornPieces[i].item
            << ",\"name\":\"" << proto::JsonEscape(s.wornPieces[i].label) << "\",\"removed\":false}";
    }
    wos << "]}";
    const std::string built = wos.str();
    {
        std::lock_guard<std::mutex> lock(g_dataMutex);
        g_wardrobePiecesJson = built;
    }
    QueueSseFrame("wardrobe_pieces", built);
}

void RebuildNearbyEntitiesJson() {
    std::ostringstream nos;
    nos << "{\"entities\":[";
    g_nearbyEntities.clear();
    const Ped me = PLAYER::PLAYER_PED_ID();
    if (me.valid()) {
        const Vector3 p = ENTITY::GET_ENTITY_COORDS(me, TRUE);
        Entity peds[20] = {};
        Entity vehs[12] = {};
        const int np = std::max(0, worldGetNear(VH_WORLD_PEDS, &p, 60.0f, peds, 20));
        const int nv = std::max(0, worldGetNear(VH_WORLD_VEHICLES, &p, 60.0f, vehs, 12));
        auto emitEnt = [&](Entity e, const char* kind) {
            if (!e.valid() || e == me) return;
            if (!ENTITY::DOES_ENTITY_EXIST(e)) return;
            const Vector3 ep = ENTITY::GET_ENTITY_COORDS(e, TRUE);
            const float dx = ep.x - p.x, dy = ep.y - p.y, dz = ep.z - p.z;
            const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
            const bool dead = ENTITY::IS_ENTITY_DEAD(e) != FALSE;
            const size_t slotIdx = g_nearbyEntities.size();
            g_nearbyEntities.push_back(e);
            if (slotIdx > 0) nos << ',';
            char dbuf[96];
            std::snprintf(dbuf, sizeof(dbuf), "%.1f,\"x\":%.2f,\"y\":%.2f", dist, ep.x, ep.y);
            nos << "{\"handle\":" << (slotIdx + 1)
                << ",\"kind\":\"" << kind << "\",\"dist\":" << dbuf
                << ",\"dead\":" << (dead ? "true" : "false") << "}";
        };
        for (int i = 0; i < np && g_nearbyEntities.size() < 24; ++i) emitEnt(peds[i], "ped");
        for (int i = 0; i < nv && g_nearbyEntities.size() < 24; ++i) emitEnt(vehs[i], "veh");
    }
    nos << "]}";
    const std::string built = nos.str();
    {
        std::lock_guard<std::mutex> lock(g_dataMutex);
        g_nearbyEntitiesJson = built;
    }
    QueueSseFrame("nearby_entities", built);
}

void PressGameControl(const char* controlName, int holdFrames = 3) {
    const uint32_t hash = Joaat(controlName);
    for (int f = 0; f < holdFrames; ++f) {
        for (int pad = 0; pad <= 2; ++pad) {
            PAD::SET_CONTROL_VALUE_NEXT_FRAME(pad, hash, 1.0f);
        }
        WAIT(0);
    }
}

void ExecutePhoneRemote(const CompanionActionReq& req) {
    if (req.sub == "open") {
        PressGameControl("INPUT_PHONE", 3);
        return;
    }
    if (req.sub == "up")     { PressGameControl("INPUT_GAME_MENU_UP", 3); return; }
    if (req.sub == "down")   { PressGameControl("INPUT_GAME_MENU_DOWN", 3); return; }
    if (req.sub == "left")   { PressGameControl("INPUT_GAME_MENU_LEFT", 3); return; }
    if (req.sub == "right")  { PressGameControl("INPUT_GAME_MENU_RIGHT", 3); return; }
    if (req.sub == "accept") { PressGameControl("INPUT_GAME_MENU_ACCEPT", 3); return; }
    if (req.sub == "back")   { PressGameControl("INPUT_GAME_MENU_CANCEL", 3); return; }

    if (req.sub == "open_app") {
        const uint32_t targetId = static_cast<uint32_t>(std::strtoul(req.str.c_str(), nullptr, 16));
        if (targetId == 0) return;
        if (!phoneScreenOpen()) {
            PressGameControl("INPUT_PHONE", 3);
            WAIT(420);
        }

        // Read live home grid order so we navigate directly (up/down/left/right) instead of blindly stepping right.
        uint32_t gridIds[24] = {};
        uint32_t gridFlags[24] = {};
        const int gridCount = phoneHomeStatus(gridIds, gridFlags, 24);
        auto findIndex = [&](uint32_t id) -> int {
            for (int i = 0; i < gridCount && i < 24; ++i) {
                if (gridIds[i] == id) return i;
            }
            return -1;
        };

        const int targetIdx = findIndex(targetId);
        constexpr int kCols = 4;
        uint32_t lastCur = 0;
        int stuckCount = 0;

        for (int step = 0; step < 20; ++step) {
            if (!phoneScreenOpen()) return;
            const uint32_t cur = phoneFocusedApp();
            if (cur == targetId) {
                PressGameControl("INPUT_GAME_MENU_ACCEPT", 3);
                return;
            }

            if (cur == lastCur) {
                ++stuckCount;
                if (stuckCount >= 3) return;
            } else {
                stuckCount = 0;
                lastCur = cur;
            }

            const int curIdx = findIndex(cur);
            const char* dir = "INPUT_GAME_MENU_RIGHT";
            if (targetIdx >= 0 && curIdx >= 0) {
                const int curRow = curIdx / kCols;
                const int curCol = curIdx % kCols;
                const int tgtRow = targetIdx / kCols;
                const int tgtCol = targetIdx % kCols;
                if (tgtRow < curRow) dir = "INPUT_GAME_MENU_UP";
                else if (tgtRow > curRow) dir = "INPUT_GAME_MENU_DOWN";
                else if (tgtCol < curCol) dir = "INPUT_GAME_MENU_LEFT";
                else dir = "INPUT_GAME_MENU_RIGHT";
            } else if (targetIdx >= 0 && curIdx < 0) {
                // Focused on a custom plugin tile appended after stock apps -> step left/up back into stock grid.
                dir = (stuckCount > 0) ? "INPUT_GAME_MENU_UP" : "INPUT_GAME_MENU_LEFT";
            } else if (stuckCount > 0) {
                dir = "INPUT_GAME_MENU_LEFT";
            }

            PressGameControl(dir, 3);
            WAIT(150);
        }
    }
}

void DispatchActionToScript(VItchState& st, const CompanionActionReq& req) {
    if (req.kind == "phone_remote") {
        // Needs WAIT() between pad presses -> allowWait = true on script fiber.
        QueueAction("companion-phone-remote", [req] { ExecutePhoneRemote(req); }, true);
        return;
    }

    if (req.kind == "quick") {
        const bool needsWait = (req.sub == "summon_favorite" || req.sub == "favorite_car" || req.sub == "fav_run" || req.sub == "restore_lead");
        QueueAction("companion-quick", [req] {
            auto& s = State();
            if (req.sub == "summon_favorite" || req.sub == "favorite_car") features::SummonFavoriteVehicle(s);
            else if (req.sub == "heal") features::HealAndRestorePlayer(s);
            else if (req.sub == "repair") features::RepairAndCleanCurrentVehicle(s);
            else if (req.sub == "clear_wanted") {
                features::ClearWanted(s);
                sandbox::ClearPoliceHeat(s);
            }
            else if (req.sub == "warp_waypoint" || req.sub == "warp_wp") features::TeleportToWaypoint(s);
            else if (req.sub == "toggle_god" || req.sub == "god") {
                s.godMode = !s.godMode;
                showNotification(s.godMode ? "VItch: God Mode ON" : "VItch: God Mode OFF");
            }
            else if (req.sub == "toggle_noclip" || req.sub == "noclip") features::ToggleNoClip(s, !s.noClip);
            else if (req.sub == "clean_rec") {
                s.cleanRecordingMode = !s.cleanRecordingMode;
                showNotification(s.cleanRecordingMode ? "VItch: Clean Recording ON" : "VItch: Clean Recording OFF");
            }
            else if (req.sub == "never_wanted") {
                s.neverWanted = !s.neverWanted;
                showNotification(s.neverWanted ? "VItch: Never Wanted ON" : "VItch: Never Wanted OFF");
            }
            else if (req.sub == "super_jump") {
                s.superJump = !s.superJump;
                showNotification(s.superJump ? "VItch: Super Jump ON" : "VItch: Super Jump OFF");
            }
            else if (req.sub == "infinite_stamina") {
                s.infiniteStamina = !s.infiniteStamina;
                showNotification(s.infiniteStamina ? "VItch: Infinite Stamina ON" : "VItch: Infinite Stamina OFF");
            }
            else if (req.sub == "fast_regen") {
                s.fastHealthRegen = !s.fastHealthRegen;
                showNotification(s.fastHealthRegen ? "VItch: Fast Regen ON" : "VItch: Fast Regen OFF");
            }
            else if (req.sub == "no_ragdoll") {
                s.noRagdoll = !s.noRagdoll;
                showNotification(s.noRagdoll ? "VItch: No Ragdoll ON" : "VItch: No Ragdoll OFF");
            }
            else if (req.sub == "invisible") {
                s.invisible = !s.invisible;
                showNotification(s.invisible ? "VItch: Invisible ON" : "VItch: Invisible OFF");
            }
            else if (req.sub == "walk_on_water") {
                s.walkOnWater = !s.walkOnWater;
                showNotification(s.walkOnWater ? "VItch: Walk on Water ON" : "VItch: Walk on Water OFF");
            }
            else if (req.sub == "police_ignore") {
                s.policeIgnore = !s.policeIgnore;
                showNotification(s.policeIgnore ? "VItch: Police Ignore ON" : "VItch: Police Ignore OFF");
            }
            else if (req.sub == "everyone_ignore") {
                s.everyoneIgnore = !s.everyoneIgnore;
                showNotification(s.everyoneIgnore ? "VItch: Everyone Ignore ON" : "VItch: Everyone Ignore OFF");
            }
            else if (req.sub == "big_head") {
                features::ToggleBigHead(s, !s.bigHeadMode);
            } else if (req.sub == "restore_lead") {
                garage_wardrobe::RestoreOriginalLead(s, false);
            }
            else if (req.sub == "always_clean") {
                s.alwaysCleanPlayer = !s.alwaysCleanPlayer;
                showNotification(s.alwaysCleanPlayer ? "VItch: Always Clean ON" : "VItch: Always Clean OFF");
            }
            else if (req.sub == "infinite_consumables") {
                s.infiniteConsumables = !s.infiniteConsumables;
                showNotification(s.infiniteConsumables ? "VItch: Infinite Consumables ON" : "VItch: Infinite Consumables OFF");
            }
            else if (req.sub == "move_speed") {
                s.moveSpeedMult = static_cast<float>(std::clamp(req.fVal, 1.0, 3.0));
            }
            else if (req.sub == "noclip_speed") {
                s.noClipSpeed = static_cast<float>(std::clamp(req.fVal, 5.0, 80.0));
            }
            else if (req.sub == "super_jump_power") {
                s.superJumpPower = static_cast<float>(std::clamp(req.fVal, 1.5, 6.0));
            }
            else if (req.sub == "launch_up") {
                features::LaunchPlayerUp(s);
            }
            else if (req.sub == "camera_view") {
                const int m = static_cast<int>(req.iVal);
                features::SetCameraViewLock(s, (m == 0 || m == 2) ? m : -1);
            }
            else if (req.sub == "save_guard_mode") {
                const int m = std::clamp(static_cast<int>(req.iVal), 0, 2);
                s.saveGuardMode = static_cast<SaveGuardMode>(m);
                bridge::SaveConfig(s);
            }
            else if (req.sub == "speedo_unit") {
                s.speedoUseMph = req.bVal;
                bridge::SaveConfig(s);
                showNotification(s.speedoUseMph ? "VItch: Speed unit -> MPH" : "VItch: Speed unit -> KM/H");
            }
            else if (req.sub == "pc_speedo") {
                s.showSpeedometer = req.bVal;
                bridge::SaveConfig(s);
            }
            else if (req.sub == "pc_micro_hud") {
                s.showMicroHud = req.bVal;
                bridge::SaveConfig(s);
            }
            else if (req.sub == "remember_options") {
                s.rememberOptions = req.bVal;
                bridge::SaveConfig(s);
            }
            else if (req.sub == "esp_vehicles") {
                s.espVehicles = req.bVal;
            }
            else if (req.sub == "esp_peds") {
                s.espPeds = req.bVal;
            }
            else if (req.sub == "aim_inspector") {
                s.showCrosshairInspector = req.bVal;
            }
            else if (req.sub == "inspector_tp") {
                features::InspectorTeleportToHit(s);
            }
            else if (req.sub == "inspector_enter_veh") {
                features::InspectorEnterHitVehicle(s);
            }
            else if (req.sub == "fav_run") {
                const size_t idx = static_cast<size_t>(std::max<int64_t>(0, req.iVal));
                if (idx < s.favorites.size()) {
                    const auto f = s.favorites[idx];
                    if (f.kind == "veh") {
                        const uint64_t k = std::strtoull(f.id.c_str(), nullptr, 16);
                        if (k != 0) features::SpawnVehicleByKey(s, k, f.label.c_str());
                    } else if (f.kind == "wep") {
                        const uint32_t h = static_cast<uint32_t>(std::strtoul(f.id.c_str(), nullptr, 16));
                        if (h != 0) features::GiveWeaponByHash(s, h, f.label.c_str());
                    } else if (f.kind == "landmark") {
                        const size_t lidx = static_cast<size_t>(std::strtoull(f.id.c_str(), nullptr, 10));
                        const auto& lms = catalog::Landmarks();
                        if (lidx < lms.size()) {
                            features::SafeTeleportTo(s, Vector3{lms[lidx].x, lms[lidx].y, lms[lidx].z, 0.0f},
                                                     0.0f, true, lms[lidx].name);
                        }
                    }
                }
            }
            else if (req.sub == "fav_remove") {
                const size_t idx = static_cast<size_t>(std::max<int64_t>(0, req.iVal));
                if (idx < s.favorites.size()) {
                    s.favorites.erase(s.favorites.begin() + static_cast<ptrdiff_t>(idx));
                    bridge::SaveFavorites(s);
                }
            }
            else if (req.sub == "apply_preset") {
                if (req.str == "story") {
                    features::ReleaseVItchEntities(s, true);
                    safety::SanitizeAndRevertAll(s, false);
                    features::HealAndRestorePlayer(s);
                    showNotification("VItch Preset: Clean Story Mode");
                } else if (req.str == "cruise") {
                    s.neverWanted = true;
                    s.vehGodMode = true;
                    s.vehAutoRepair = true;
                    s.vehAlwaysClean = true;
                    s.vehInfiniteFuel = true;
                    s.vehNitrousEnabled = true;
                    features::ClearWanted(s);
                    features::RepairAndCleanCurrentVehicle(s);
                    showNotification("VItch Preset: Cruising Mode ON");
                } else if (req.str == "cinema") {
                    s.cleanRecordingMode = true;
                    s.freezeClock = true;
                    s.frozenHour = s.telemetry.clockHour;
                    s.frozenMinute = s.telemetry.clockMinute;
                    if (!s.ghostObserver) features::ToggleGhostObserver(s, true);
                    showNotification("VItch Preset: Cinema Shoot ON");
                } else if (req.str == "chaos") {
                    s.godMode = true;
                    s.superJump = true;
                    s.infiniteStamina = true;
                    s.vehGodMode = true;
                    s.infiniteAmmo = true;
                    s.infiniteClip = true;
                    s.gunMode = GunMode::Explosive;
                    showNotification("VItch Preset: Chaos Mode ON");
                }
            }
            else if (req.sub == "reset") {
                s.godMode = false;
                s.neverWanted = false;
                s.superJump = false;
                s.infiniteStamina = false;
                s.fastHealthRegen = false;
                s.noRagdoll = false;
                s.invisible = false;
                s.walkOnWater = false;
                s.policeIgnore = false;
                s.everyoneIgnore = false;
                if (s.bigHeadMode) features::ToggleBigHead(s, false);
                s.alwaysCleanPlayer = false;
                s.infiniteConsumables = false;
                s.moveSpeedMult = 1.0f;
                features::SetCameraViewLock(s, -1);
                if (s.noClip) features::ToggleNoClip(s, false);
                const Ped me = PLAYER::PLAYER_PED_ID();
                if (me.valid() && ENTITY::DOES_ENTITY_EXIST(me)) {
                    ENTITY::SET_ENTITY_INVINCIBLE(me, FALSE);
                    ENTITY::SET_ENTITY_VISIBLE(me, TRUE);
                    PED::SET_PED_CAN_RAGDOLL(me, TRUE);
                    PED::SET_PED_MOVE_RATE_OVERRIDE(me, 1.0f);
                    PLAYER::SET_POLICE_IGNORE_PLAYER(me, FALSE);
                    PLAYER::SET_EVERYONE_IGNORE_PLAYER(me, FALSE);
                }
                showNotification("VItch: Quick toggles reset");
            }
            else if (req.sub == "panic_reset") {
                features::ReleaseVItchEntities(s, true);
                garage_wardrobe::ResetAllBodyControls(s);
                safety::SanitizeAndRevertAll(s, false);
                showNotification("VItch: All changes removed & reset cleanly");
                QueueSseFrame("toast", "{\"message\":\"All VItch changes removed & reset\"}");
            }
            g_needImmediateSnapshot.store(true);
        }, needsWait);
        return;
    }

    if (req.kind == "bank") {
        QueueAction("companion-bank", [req] {
            auto& s = State();
            const int amt = static_cast<int>(std::clamp<int64_t>(req.iVal, -10000000, 16000000));
            if (req.sub == "wallet" && amt != 0) {
                features::AddWalletCash(s, amt);
            } else if (req.sub == "remove_wallet" && req.iVal > 0) {
                features::RemoveWalletCash(s, req.iVal);
            } else if (req.sub == "remove_mod_money") {
                features::RemoveModAddedMoney(s);
            } else if (req.sub == "checking" && amt > 0) {
                features::DepositCheckingCash(s, amt);
            } else if (req.sub == "wallet_to_checking") {
                const int64_t curWallet = moneyGet(VH_MONEY_WALLET);
                const int64_t want = (req.iVal <= 0) ? curWallet : std::min<int64_t>(req.iVal, curWallet);
                const int transfer = static_cast<int>(std::clamp<int64_t>(want, 0, 16000000));
                if (transfer <= 0) {
                    showNotification("BuckMe: no cash in wallet to deposit");
                    QueueSseFrame("toast", "{\"message\":\"No cash in wallet to deposit\"}");
                } else if (moneyAdd(VH_MONEY_WALLET, -transfer)) {
                    if (moneyAdd(VH_MONEY_CHECKING, transfer)) {
                        char msg[96];
                        std::snprintf(msg, sizeof(msg), "BuckMe: deposited $%d cash to Checking", transfer);
                        showNotification(msg);
                        QueueSseFrame("toast", std::string("{\"message\":\"Deposited $") + std::to_string(transfer) + " to BuckMe\"}");
                    } else {
                        moneyAdd(VH_MONEY_WALLET, transfer);
                        showNotification("BuckMe: deposit unavailable (unlock BuckMe in Ch.1)");
                        QueueSseFrame("toast", "{\"message\":\"BuckMe checking unavailable\"}");
                    }
                }
            } else if (req.sub == "checking_to_wallet") {
                const int64_t curCheck = moneyGet(VH_MONEY_CHECKING);
                const int64_t want = (req.iVal <= 0) ? curCheck : std::min<int64_t>(req.iVal, curCheck);
                const int transfer = static_cast<int>(std::clamp<int64_t>(want, 0, 16000000));
                if (transfer <= 0) {
                    showNotification("BuckMe: insufficient checking balance");
                    QueueSseFrame("toast", "{\"message\":\"Insufficient BuckMe balance\"}");
                } else if (moneyAdd(VH_MONEY_CHECKING, -transfer)) {
                    if (moneyAdd(VH_MONEY_WALLET, transfer)) {
                        char msg[96];
                        std::snprintf(msg, sizeof(msg), "BuckMe: withdrew $%d to Wallet", transfer);
                        showNotification(msg);
                        QueueSseFrame("toast", std::string("{\"message\":\"Withdrew $") + std::to_string(transfer) + " to Wallet\"}");
                    } else {
                        moneyAdd(VH_MONEY_CHECKING, transfer);
                        QueueSseFrame("toast", "{\"message\":\"Wallet transfer failed\"}");
                    }
                } else {
                    showNotification("BuckMe: checking withdrawal is not supported by ViceHook yet");
                    QueueSseFrame("toast", "{\"message\":\"Checking withdrawal is not supported by ViceHook yet\"}");
                }
            } else if (req.sub == "stash" && amt > 0) {
                if (moneyAdd(VH_MONEY_STASH, amt)) {
                    s.modAddedStash += amt;
                    bridge::SaveMoneyLedger(s);
                    showNotification("VItch Bank: deposited into Jason's Stash");
                }
            } else if (req.sub == "story_250k") {
                features::AddStoryCash250k(s);
            }
            g_needImmediateSnapshot.store(true);
        }, true);
        return;
    }

    if (req.kind == "weather") {
        QueueAction("companion-weather", [req] {
            auto& s = State();
            if (req.sub == "set_weather") {
                features::ApplyWeather(s, static_cast<int>(req.iVal), req.bVal);
            } else if (req.sub == "clear_weather") {
                features::ClearWeatherOverride(s);
            } else if (req.sub == "lightning") {
                features::TriggerLightning(s);
            } else if (req.sub == "set_time") {
                const int h = std::clamp(static_cast<int>(req.iVal), 0, 23);
                const int m = std::clamp(static_cast<int>(req.fVal), 0, 59);
                features::SetTimeOfDay(s, h, m);
            } else if (req.sub == "freeze_clock") {
                s.freezeClock = req.bVal;
                if (s.freezeClock) {
                    s.followPcClock = false;
                    s.frozenHour = s.telemetry.clockHour;
                    s.frozenMinute = s.telemetry.clockMinute;
                }
            } else if (req.sub == "pc_clock") {
                s.followPcClock = req.bVal;
                if (s.followPcClock) s.freezeClock = false;
            } else if (req.sub == "snow") {
                features::SetSnowLevel(s, req.bVal, static_cast<float>(std::clamp(req.fVal, 0.0, 1.0)));
            } else if (req.sub == "rain") {
                sandbox::SetRainIntensity(s, req.bVal, static_cast<float>(std::clamp(req.fVal, 0.0, 1.0)));
            } else if (req.sub == "wind") {
                sandbox::SetWindSpeed(s, req.bVal, static_cast<float>(std::clamp(req.fVal, 0.0, 12.0)));
            } else if (req.sub == "time_scale") {
                s.timeScale = static_cast<float>(std::clamp(req.fVal, 0.1, 1.0));
                MISC::SET_TIME_SCALE(s.timeScale);
            } else if (req.sub == "night_vision") {
                s.nightVision = req.bVal;
                s.thermalVision = req.bVal;
                _UNNAMED::SET_NIGHTVISION(s.nightVision ? TRUE : FALSE);
                GRAPHICS::SET_SEETHROUGH(s.thermalVision ? TRUE : FALSE);
                showNotification(s.nightVision ? "VItch: Night/Thermal Vision ON" : "VItch: Night/Thermal Vision OFF");
            } else if (req.sub == "random_weather") {
                s.randomWeatherEnabled = req.bVal;
            } else if (req.sub == "wetness") {
                sandbox::SetWetnessLevel(s, req.bVal, static_cast<float>(std::clamp(req.fVal, 0.0, 1.0)));
            } else if (req.sub == "waves") {
                sandbox::SetWaveHeightScale(s, req.bVal, static_cast<float>(std::clamp(req.fVal, 0.2, 5.0)));
            } else if (req.sub == "traffic_density") {
                s.trafficDensity = static_cast<float>(std::clamp(req.fVal, 0.0, 2.0));
            } else if (req.sub == "ped_density") {
                s.pedDensity = static_cast<float>(std::clamp(req.fVal, 0.0, 2.0));
            } else if (req.sub == "timecycle") {
                features::ApplyTimecycleLook(s, static_cast<int>(req.iVal));
            } else if (req.sub == "wipe_police_look") {
                sandbox::WipePoliceKnownLook(s);
            } else if (req.sub == "reset") {
                features::ClearWeatherOverride(s);
                s.freezeClock = false;
                s.followPcClock = false;
                s.randomWeatherEnabled = false;
                s.timeScale = 1.0f;
                s.trafficDensity = 1.0f;
                s.pedDensity = 1.0f;
                MISC::SET_TIME_SCALE(1.0f);
                if (s.nightVision || s.thermalVision) {
                    s.nightVision = false;
                    s.thermalVision = false;
                    _UNNAMED::SET_NIGHTVISION(FALSE);
                    GRAPHICS::SET_SEETHROUGH(FALSE);
                }
                if (s.timecycleIdx != 0) {
                    s.timecycleIdx = 0;
                    timecycleClear();
                }
                CLOCK::PAUSE_CLOCK(FALSE, FALSE);
                features::SetSnowLevel(s, false, 0.0f);
                sandbox::SetRainIntensity(s, false, 0.0f);
                sandbox::SetWindSpeed(s, false, 0.0f);
                sandbox::SetWetnessLevel(s, false, 0.0f);
                sandbox::SetWaveHeightScale(s, false, 1.0f);
                showNotification("VItch: Weather & world reset");
            }
            g_needImmediateSnapshot.store(true);
        });
        return;
    }

    if (req.kind == "fitness") {
        QueueAction("companion-fitness", [req] {
            auto& s = State();
            if (req.sub == "heal") {
                features::HealAndRestorePlayer(s);
            } else if (req.sub == "clean") {
                features::CleanPlayerNow(s);
            } else if (req.sub == "preset") {
                features::ApplyBodyPreset(s, static_cast<int>(req.iVal));
            } else if (req.sub == "big_head") {
                features::ToggleBigHead(s, !s.bigHeadMode);
            } else if (req.sub == "set_control") {
                const size_t idx = static_cast<size_t>(std::max<int64_t>(0, req.iVal));
                if (idx < s.bodyControls.size()) {
                    const float target = static_cast<float>(std::clamp(req.fVal, -2.0, 2.0));
                    const float delta = target - s.bodyControls[idx].value;
                    garage_wardrobe::AdjustBodyControl(s, idx, delta);
                }
            } else if (req.sub == "reset_body") {
                garage_wardrobe::ResetAllBodyControls(s);
            } else if (req.sub == "refresh") {
                garage_wardrobe::RefreshBodyControls(s);
            } else if (req.sub == "armour") {
                features::GiveArmourVest(s);
            } else if (req.sub == "fill_consumables") {
                features::FillConsumables(s);
            } else if (req.sub == "dash") {
                features::TriggerDashBoost(s);
            } else if (req.sub == "save_outfit") {
                garage_wardrobe::SavePersistentOutfit(s);
            } else if (req.sub == "apply_outfit") {
                const size_t idx = static_cast<size_t>(std::max<int64_t>(0, req.iVal));
                if (idx < s.savedOutfitRecords.size()) garage_wardrobe::ApplyPersistentOutfit(s, idx);
            } else if (req.sub == "strip") {
                garage_wardrobe::TakeOffEverything(s);
                QueueAction("companion-wardrobe-refresh", [] { RebuildWardrobePiecesJson(State()); });
            } else if (req.sub == "restore_clothes") {
                garage_wardrobe::PutClothesBack(s);
                QueueAction("companion-wardrobe-refresh", [] { RebuildWardrobePiecesJson(State()); });
            } else if (req.sub == "copy_npc_outfit") {
                garage_wardrobe::CopyNearestNpcOutfit(s);
                QueueAction("companion-wardrobe-refresh", [] { RebuildWardrobePiecesJson(State()); });
            } else if (req.sub == "restore_lead") {
                QueueAction("companion-restore-lead", [] { garage_wardrobe::RestoreOriginalLead(State(), false); }, true);
            } else if (req.sub == "remove_piece") {
                garage_wardrobe::RemoveWornPiece(s, static_cast<uint32_t>(req.iVal));
                QueueAction("companion-wardrobe-refresh", [] { RebuildWardrobePiecesJson(State()); });
            } else if (req.sub == "equip_piece") {
                garage_wardrobe::EquipRemovedPiece(s, static_cast<uint32_t>(req.iVal));
                QueueAction("companion-wardrobe-refresh", [] { RebuildWardrobePiecesJson(State()); });
            } else if (req.sub == "delete_outfit") {
                const size_t idx = static_cast<size_t>(std::max<int64_t>(0, req.iVal));
                if (idx < s.savedOutfitRecords.size()) garage_wardrobe::DeletePersistentOutfit(s, idx);
            } else if (req.sub == "scan_pieces") {
                RebuildWardrobePiecesJson(s);
            }
            g_needImmediateSnapshot.store(true);
        });
        return;
    }

    if (req.kind == "ped") {
        const bool needsWait = (req.sub == "become" || req.sub == "spawn" || req.sub == "restore_lead");
        QueueAction("companion-ped", [req] {
            auto& s = State();
            if (req.sub == "become") {
                const auto& peds = catalog::Peds();
                const size_t idx = static_cast<size_t>(std::max<int64_t>(0, req.iVal));
                if (idx < peds.size()) {
                    const bool isAnim = garage_wardrobe::IsAnimalName(peds[idx].id, peds[idx].category);
                    const bool isBird = garage_wardrobe::IsBirdName(peds[idx].id);
                    garage_wardrobe::ChangePlayerModel(s, peds[idx].key64, peds[idx].name.c_str(), isAnim || isBird, isBird);
                }
            } else if (req.sub == "become_nearest") {
                garage_wardrobe::BecomeNearestNpc(s);
            } else if (req.sub == "restore_lead") {
                garage_wardrobe::RestoreOriginalLead(s, false);
            } else if (req.sub == "spawn") {
                const auto& peds = catalog::Peds();
                const size_t idx = static_cast<size_t>(std::max<int64_t>(0, req.iVal));
                if (idx < peds.size()) {
                    const int beh = std::clamp(static_cast<int>(req.x), 0, 2);
                    garage_wardrobe::SpawnWorldPed(s, peds[idx].key64, peds[idx].name.c_str(), beh);
                }
            } else if (req.sub == "animal_jump") {
                garage_wardrobe::AnimalJump(s);
            } else if (req.sub == "animal_attack") {
                garage_wardrobe::AnimalAttackNearest(s);
            } else if (req.sub == "animal_fly") {
                garage_wardrobe::AnimalBirdFly(s);
            }
            g_needImmediateSnapshot.store(true);
        }, needsWait);
        return;
    }

    if (req.kind == "hud") {
        QueueAction("companion-hud", [req] {
            if (req.sub == "objective" && !req.str.empty()) {
                const int ms = std::clamp(static_cast<int>(req.iVal > 0 ? req.iVal : 8000), 1000, 60000);
                hudObjective(req.str.c_str(), ms);
            } else if (req.sub == "objective_clear") {
                hudObjectiveClear();
            } else if (req.sub == "subtitle" && !req.str.empty()) {
                const int ms = std::clamp(static_cast<int>(req.iVal > 0 ? req.iVal : 6000), 1000, 30000);
                hudSubtitle(req.str.c_str(), ms);
            } else if (req.sub == "hint" && !req.str.empty()) {
                const float sec = static_cast<float>(std::clamp(req.fVal > 0.0 ? req.fVal : 7.0, 1.0, 60.0));
                hudHint(req.x > 0.5 ? "VItch" : nullptr, req.str.c_str(), sec);
            } else if (req.sub == "toast" && !req.str.empty()) {
                const float sec = static_cast<float>(std::clamp(req.fVal > 0.0 ? req.fVal : 6.0, 1.0, 60.0));
                hudNotice(req.bVal ? VH_NOTICE_TIP : VH_NOTICE_TOAST, req.str.c_str(), sec);
            } else if (req.sub == "textcard" && !req.str.empty()) {
                using FnHudTextCard = int (*)(const char*, const char*, uint64_t, float, int);
                static FnHudTextCard s_fn = []() -> FnHudTextCard {
                    HMODULE vh = GetModuleHandleA("ViceHook.dll");
                    if (!vh) return nullptr;
                    return reinterpret_cast<FnHudTextCard>(GetProcAddress(vh, "hudTextCard"));
                }();
                const int rc = s_fn ? s_fn("VItch Phone", req.str.c_str(), 0, 8.0f, 0) : 0;
                if (rc <= 0) showNotification(("VItch Phone: " + req.str).c_str());
            }
        });
        return;
    }

    if (req.kind == "camera") {
        const bool needsWait = (req.sub == "capture" && !req.bVal) || (req.sub == "snapmatic_shutter");
        QueueAction("companion-camera", [req] {
            auto& s = State();
            if (req.sub == "capture") {
                const bool includeOverlay = req.bVal;
                const bool prevClean = s.cleanRecordingMode;
                if (!includeOverlay) {
                    // Hide VItch overlays and drop the in-game phone out of frame for a clean shot.
                    s.cleanRecordingMode = true;
                    if (phoneScreenOpen()) {
                        PressGameControl("INPUT_GAME_MENU_CANCEL", 3);
                        WAIT(200);
                        if (phoneScreenOpen()) {
                            PressGameControl("INPUT_PHONE", 3);
                            WAIT(250);
                        }
                    } else {
                        WAIT(60);
                    }
                }
                static int s_shotIdx = 1;
                const auto dir = ResolveScreenshotsDir();
                char fname[96];
                std::snprintf(fname, sizeof(fname), "VItch_phone_%05llu_%02d.png",
                              static_cast<unsigned long long>(GetTickCount64() % 100000ULL), s_shotIdx++);
                const auto fullPath = (dir / fname).string();
                const int cid = captureScreen(fullPath.c_str(), includeOverlay ? TRUE : FALSE);
                if (!includeOverlay) {
                    WAIT(120);
                    s.cleanRecordingMode = prevClean;
                }
                if (cid > 0) {
                    s.companionScreenshotId = cid;
                    s.companionScreenshotFile = fname;
                } else {
                    QueueSseFrame("toast", "{\"message\":\"Capture unavailable on this renderer\"}");
                }
            } else if (req.sub == "snapmatic_shutter") {
                PressGameControl("INPUT_GAME_MENU_ACCEPT", 3);
                QueueSseFrame("toast", "{\"message\":\"Snapmatic shutter triggered\"}");
            } else if (req.sub == "clean_recording") {
                s.cleanRecordingMode = !s.cleanRecordingMode;
                g_needImmediateSnapshot.store(true);
            } else if (req.sub == "reset") {
                s.cleanRecordingMode = false;
                g_needImmediateSnapshot.store(true);
            }
        }, needsWait);
        return;
    }

    if (req.kind == "vehicle") {
        const bool needsWait = (req.sub == "spawn" || req.sub == "spawn_garage" || req.sub == "deliver_favorite");
        QueueAction("companion-vehicle", [req] {
            auto& s = State();
            if (req.sub == "deliver_favorite") {
                features::SummonFavoriteVehicle(s);
            } else if (req.sub == "spawn") {
                const auto& vehs = catalog::Vehicles();
                const size_t idx = static_cast<size_t>(std::max<int64_t>(0, req.iVal));
                if (idx < vehs.size()) {
                    features::SpawnVehicleByKey(s, vehs[idx].key64, vehs[idx].name.c_str());
                } else if (!req.str.empty()) {
                    features::SpawnVehicleByName(s, req.str.c_str());
                }
            } else if (req.sub == "spawn_garage") {
                const size_t idx = static_cast<size_t>(std::max<int64_t>(0, req.iVal));
                if (idx < s.garage.size()) garage_wardrobe::SpawnGarageVehicle(s, idx);
            } else if (req.sub == "save_garage") {
                garage_wardrobe::SaveCurrentVehicleToGarage(s);
            } else if (req.sub == "repair") {
                features::RepairAndCleanCurrentVehicle(s);
            } else if (req.sub == "flip") {
                features::FlipCurrentVehicle(s);
            } else if (req.sub == "boost") {
                features::BoostCurrentVehicle(s, 18.0f);
            } else if (req.sub == "stop") {
                features::InstantStopVehicle(s);
            } else if (req.sub == "autodrive_wp") {
                features::StartAutoDriveToWaypoint(s);
            } else if (req.sub == "autodrive_cruise") {
                features::StartAutoCruise(s);
            } else if (req.sub == "autodrive_stop") {
                features::StopAutoDrive(s);
            } else if (req.sub == "doors_open") {
                features::OpenAllDoors(s);
            } else if (req.sub == "doors_shut") {
                features::ShutAllDoors(s);
            } else if (req.sub == "windows_down") {
                features::ToggleVehicleWindows(s, true);
            } else if (req.sub == "windows_up") {
                features::ToggleVehicleWindows(s, false);
            } else if (req.sub == "lights") {
                features::SetVehicleLightsMode(s, static_cast<int>(req.iVal));
            } else if (req.sub == "siren") {
                features::SetVehicleSirenMode(s, static_cast<int>(req.iVal));
            } else if (req.sub == "engine") {
                features::StartVehicleEngine(s);
            } else if (req.sub == "god_mode") {
                s.vehGodMode = req.bVal;
            } else if (req.sub == "auto_repair") {
                s.vehAutoRepair = req.bVal;
            } else if (req.sub == "seatbelt") {
                s.vehSeatbelt = req.bVal;
            } else if (req.sub == "nitrous") {
                s.vehNitrousEnabled = req.bVal;
            } else if (req.sub == "horn_boost") {
                s.vehHornBoost = req.bVal;
            } else if (req.sub == "low_gravity") {
                s.vehLowGravity = req.bVal;
            } else if (req.sub == "fly_mode") {
                s.vehFlyMode = req.bVal;
            } else if (req.sub == "no_burst") {
                s.vehNoBurstTyres = req.bVal;
            } else if (req.sub == "always_clean") {
                s.vehAlwaysClean = req.bVal;
            } else if (req.sub == "infinite_fuel") {
                s.vehInfiniteFuel = req.bVal;
            } else if (req.sub == "auto_flip") {
                s.vehAutoFlip = req.bVal;
            } else if (req.sub == "veh_jump") {
                s.vehJump = req.bVal;
            } else if (req.sub == "doors_locked") {
                s.vehDoorsLocked = req.bVal;
            } else if (req.sub == "siren_traffic") {
                s.vehSirenTraffic = req.bVal;
            } else if (req.sub == "handling_preset") {
                features::ApplyHandlingPreset(s, static_cast<int>(req.iVal));
            } else if (req.sub == "random_look") {
                features::ApplyRandomVehicleLook(s);
            } else if (req.sub == "set_favorite") {
                features::SaveSelectedAsFavoriteVehicle(s);
            } else if (req.sub == "delete_current") {
                features::DeleteCurrentVehicle(s);
            } else if (req.sub == "scan_parts") {
                RebuildVehiclePartsJson(s, true);
            } else if (req.sub == "toggle_part") {
                features::ToggleVehiclePart(s, static_cast<uint32_t>(req.iVal), req.str.empty() ? "Part" : req.str.c_str());
                RebuildVehiclePartsJson(s, false);
            } else if (req.sub == "restore_parts") {
                features::RestoreOriginalVehicleParts(s);
                RebuildVehiclePartsJson(s, false);
            } else if (req.sub == "paint_rgb") {
                const int slot = std::clamp(static_cast<int>(req.iVal), 1, 5);
                const uint32_t rgb = static_cast<uint32_t>(std::max<double>(0.0, req.x)) & 0xFFFFFFu;
                const Ped me = PLAYER::PLAYER_PED_ID();
                const Vehicle car = me.valid() ? PED::GET_VEHICLE_PED_IS_USING(me, FALSE) : Vehicle{};
                if (car.valid()) {
                    vehiclePaintNearest(car, slot, rgb, nullptr, nullptr, nullptr);
                    showNotification("VItch: Applied custom paint");
                }
            } else if (req.sub == "armour_install") {
                features::InstallVehicleArmour(s);
            } else if (req.sub == "armour_remove") {
                features::RemoveVehicleArmour(s);
            } else if (req.sub == "siren_kit") {
                features::TogglePoliceSirenKit(s);
            } else if (req.sub == "refuel") {
                features::RefuelCurrentVehicle(s);
            } else if (req.sub == "unlock") {
                features::UnlockCurrentVehicle(s);
            } else if (req.sub == "full_upgrade") {
                features::FullUpgradeCurrentVehicle(s);
            } else if (req.sub == "ejector_seat") {
                features::TriggerEjectorSeat(s);
            } else if (req.sub == "set_paint") {
                const auto& paints = catalog::Paints();
                const size_t idx = static_cast<size_t>(std::max<int64_t>(0, req.iVal));
                if (idx < paints.size()) {
                    s.vehPaintIdx = static_cast<int>(idx);
                    features::ApplyPaintToCurrentVehicle(s, paints[idx].rgb, paints[idx].name);
                }
            } else if (req.sub == "set_plate" && !req.str.empty()) {
                s.customPlate = req.str.substr(0, 8);
                bridge::SaveConfig(s);
                const Ped me = PLAYER::PLAYER_PED_ID();
                const Vehicle car = me.valid() ? PED::GET_VEHICLE_PED_IS_USING(me, FALSE) : Vehicle{};
                if (car.valid()) vehiclePlateSet(car, s.customPlate.c_str());
            } else if (req.sub == "set_power") {
                s.vehEnginePower = static_cast<float>(std::clamp(req.fVal, 1.0, 25.0));
            } else if (req.sub == "set_grip") {
                s.vehGrip = static_cast<float>(std::clamp(req.fVal, 0.2, 4.0));
                features::ApplyCustomHandling(s);
            } else if (req.sub == "set_brake") {
                s.vehBrake = static_cast<float>(std::clamp(req.fVal, 0.1, 2.5));
                features::ApplyCustomHandling(s);
            } else if (req.sub == "reset_handling") {
                features::ResetCurrentVehicleHandling(s);
            } else if (req.sub == "save_model_handling") {
                const Ped me = PLAYER::PLAYER_PED_ID();
                const Vehicle car = me.valid() ? PED::GET_VEHICLE_PED_IS_USING(me, FALSE) : Vehicle{};
                if (car.valid() && ENTITY::DOES_ENTITY_EXIST(car)) {
                    bridge::UpsertModelHandling(s, static_cast<uint64_t>(ENTITY::GET_ENTITY_MODEL(car)));
                    showNotification("VItch: Saved handling for this vehicle model");
                } else {
                    showNotification("VItch: Enter a vehicle to save model handling");
                }
            } else if (req.sub == "reset") {
                features::StopAutoDrive(s);
                features::ShutAllDoors(s);
                features::ToggleVehicleWindows(s, false);
                features::ResetCurrentVehicleHandling(s);
                s.vehGodMode = false;
                s.vehAutoRepair = false;
                s.vehAlwaysClean = false;
                s.vehInfiniteFuel = false;
                s.vehSeatbelt = false;
                s.vehNitrousEnabled = false;
                s.vehHornBoost = false;
                s.vehLowGravity = false;
                s.vehFlyMode = false;
                s.vehNoBurstTyres = false;
                s.vehAutoFlip = false;
                s.vehJump = false;
                s.vehDoorsLocked = false;
                s.vehSirenTraffic = false;
                s.vehLightsMode = 0;
                s.vehSirenMode = 0;
                features::ReleaseVItchEntities(s, true);
                showNotification("VItch: Vehicle changes reset");
            }
            g_needImmediateSnapshot.store(true);
        }, needsWait);
        return;
    }

    if (req.kind == "arsenal") {
        const bool needsWait = (req.sub == "tactical" || req.sub == "combat" || req.sub == "saved_loadout");
        QueueAction("companion-arsenal", [req] {
            auto& s = State();
            if (req.sub == "tactical") features::GiveTacticalLoadout(s);
            else if (req.sub == "combat") features::GiveAllCombatWeapons(s);
            else if (req.sub == "saved_loadout") {
                const size_t idx = static_cast<size_t>(std::max<int64_t>(0, req.iVal));
                if (idx < s.savedLoadouts.size()) features::ApplySavedLoadout(s, idx);
            } else if (req.sub == "refill_ammo") {
                features::RefillAllAmmo(s);
            } else if (req.sub == "remove_ammo") {
                features::RemoveAllAmmo(s);
            } else if (req.sub == "aim_assist") {
                s.aimAssistEnabled = req.bVal;
            } else if (req.sub == "aim_assist_headshot") {
                s.aimAssistHeadshot = req.bVal;
            } else if (req.sub == "aim_assist_fov") {
                s.aimAssistFov = static_cast<float>(std::clamp(req.fVal, 0.05, 0.40));
            } else if (req.sub == "preset_loadout") {
                features::GivePresetLoadout(s, static_cast<int>(req.iVal));
            } else if (req.sub == "save_loadout") {
                features::SaveCurrentLoadout(s);
            } else if (req.sub == "delete_loadout") {
                const size_t idx = static_cast<size_t>(std::max<int64_t>(0, req.iVal));
                if (idx < s.savedLoadouts.size()) features::DeleteSavedLoadout(s, idx);
            } else if (req.sub == "cleanup_frozen") {
                features::CleanupGunFrozenEntities(s);
            } else if (req.sub == "zero_recoil") {
                features::ApplyWeaponRecoilToggle(s, req.bVal);
            } else if (req.sub == "infinite_ammo") {
                s.infiniteAmmo = req.bVal;
                showNotification(s.infiniteAmmo ? "VItch: Infinite Ammo ON" : "VItch: Infinite Ammo OFF");
            } else if (req.sub == "infinite_clip") {
                s.infiniteClip = req.bVal;
            } else if (req.sub == "one_shot") {
                s.oneShotKill = req.bVal;
            } else if (req.sub == "gun_mode") {
                const int m = std::clamp(static_cast<int>(req.iVal), 0, static_cast<int>(GunMode::Count) - 1);
                s.gunMode = static_cast<GunMode>(m);
            } else if (req.sub == "wanted_up") {
                features::RaiseWanted(s);
            } else if (req.sub == "wanted_clear") {
                features::ClearWanted(s);
                sandbox::ClearPoliceHeat(s);
            } else if (req.sub == "set_wanted") {
                const int lvl = std::clamp(static_cast<int>(req.iVal), 0, 5);
                if (lvl <= 0) {
                    features::ClearWanted(s);
                    sandbox::ClearPoliceHeat(s);
                } else {
                    s.neverWanted = false;
                    s.clearWantedFrames = 0;
                    const Ped me = PLAYER::PLAYER_PED_ID();
                    if (me.valid()) {
                        PLAYER::SET_MAX_WANTED_LEVEL(5);
                        MISC::VI_SET_WANTED_LEVEL_BLOCKED_BY_SCRIPT(me, FALSE);
                        s.wantedRaiseTrack = lvl;
                        PLAYER::VI_RAISE_PLAYER_WANTED_LEVEL(me, lvl);
                    }
                }
            } else if (req.sub == "reset") {
                s.infiniteAmmo = false;
                s.infiniteClip = false;
                s.oneShotKill = false;
                s.aimAssistEnabled = false;
                s.aimAssistHeadshot = true;
                s.gunMode = GunMode::Normal;
                features::ApplyWeaponRecoilToggle(s, false);
                weaponStatClear(0, nullptr);
                features::ClearWanted(s);
                sandbox::ClearPoliceHeat(s);
                features::DismissSquad(s, true);
                features::DismissEscortConvoy(s, true);
                showNotification("VItch: Arsenal & squad reset");
            }
            g_needImmediateSnapshot.store(true);
        }, needsWait);
        return;
    }

    if (req.kind == "sandbox") {
        QueueAction("companion-sandbox", [req] {
            auto& s = State();
            if (req.sub == "black_hole") {
                s.sandboxBlackHole = req.bVal;
                if (s.sandboxBlackHole) { s.sandboxVortex = false; s.sandboxRepulsor = false; }
                showNotification(s.sandboxBlackHole ? "VItch: Black Hole ON" : "VItch: Black Hole OFF");
            } else if (req.sub == "vortex") {
                s.sandboxVortex = req.bVal;
                if (s.sandboxVortex) { s.sandboxBlackHole = false; s.sandboxRepulsor = false; }
                showNotification(s.sandboxVortex ? "VItch: Vortex ON" : "VItch: Vortex OFF");
            } else if (req.sub == "repulsor") {
                s.sandboxRepulsor = req.bVal;
                if (s.sandboxRepulsor) { s.sandboxBlackHole = false; s.sandboxVortex = false; }
                showNotification(s.sandboxRepulsor ? "VItch: Repulsor ON" : "VItch: Repulsor OFF");
            } else if (req.sub == "super_punch") {
                s.sandboxSuperPunch = req.bVal;
                showNotification(s.sandboxSuperPunch ? "VItch: Super Punch ON" : "VItch: Super Punch OFF");
            } else if (req.sub == "freeze_traffic") {
                s.sandboxFreezeTraffic = req.bVal;
                showNotification(s.sandboxFreezeTraffic ? "VItch: Freeze Traffic ON" : "VItch: Freeze Traffic OFF");
            } else if (req.sub == "street_riot") {
                s.sandboxStreetRiot = req.bVal;
                if (s.sandboxStreetRiot) s.sandboxPedsFlee = false;
                showNotification(s.sandboxStreetRiot ? "VItch: Street Riot ON" : "VItch: Street Riot OFF");
            } else if (req.sub == "peds_flee") {
                s.sandboxPedsFlee = req.bVal;
                if (s.sandboxPedsFlee) s.sandboxStreetRiot = false;
                showNotification(s.sandboxPedsFlee ? "VItch: Peds Flee ON" : "VItch: Peds Flee OFF");
            } else if (req.sub == "shockwave") {
                sandbox::TriggerShockwavePulse(s);
            } else if (req.sub == "ground_slam") {
                s.sandboxGroundSlam = req.bVal;
                showNotification(s.sandboxGroundSlam ? "VItch: Ground Slam ON" : "VItch: Ground Slam OFF");
            } else if (req.sub == "gravity_invert") {
                s.sandboxGravityInvert = req.bVal;
                showNotification(s.sandboxGravityInvert ? "VItch: Gravity Invert ON" : "VItch: Gravity Invert OFF");
            } else if (req.sub == "car_rain") {
                s.sandboxCarRain = req.bVal;
                showNotification(s.sandboxCarRain ? "VItch: Car Rain ON" : "VItch: Car Rain OFF");
            } else if (req.sub == "fire_trail") {
                s.sandboxFireTrail = req.bVal;
                showNotification(s.sandboxFireTrail ? "VItch: Fire Trail ON" : "VItch: Fire Trail OFF");
            } else if (req.sub == "earthquake") {
                s.sandboxEarthquake = req.bVal;
                showNotification(s.sandboxEarthquake ? "VItch: Earthquake ON" : "VItch: Earthquake OFF");
            } else if (req.sub == "clear_area") {
                features::ClearAreaFiltered(s, static_cast<int>(std::clamp<int64_t>(req.iVal, 0, 3)));
            } else if (req.sub == "reset") {
                sandbox::CleanupSandbox(s);
                showNotification("VItch: Sandbox toys reset");
            }
            g_needImmediateSnapshot.store(true);
        });
        return;
    }

    if (req.kind == "squad") {
        const bool needsWait = (req.sub == "spawn_guard" || req.sub == "spawn_convoy");
        QueueAction("companion-squad", [req] {
            auto& s = State();
            if (req.sub == "spawn_guard") features::SpawnBodyguard(s);
            else if (req.sub == "spawn_convoy") features::SpawnEscortConvoy(s);
            else if (req.sub == "warp") features::WarpSquadToPlayer(s);
            else if (req.sub == "heal") features::HealSquad(s);
            else if (req.sub == "dismiss") {
                features::DismissSquad(s, true);
                features::DismissEscortConvoy(s, true);
            } else if (req.sub == "clear_chaos") {
                features::ClearAreaChaos(s);
            }
            g_needImmediateSnapshot.store(true);
        }, needsWait);
        return;
    }

    if (req.kind == "radio") {
        const bool needsWait = (req.sub == "next_station" || req.sub == "prev_station");
        QueueAction("companion-radio", [req] {
            auto& s = State();
            if (req.sub == "scan") media_phone::ScanAndRegisterRadioStations(s);
            else if (req.sub == "tune") media_phone::TuneRadioStation(s, static_cast<size_t>(std::max<int64_t>(0, req.iVal)));
            else if (req.sub == "tune_game") {
                media_phone::StopRadioStream(s);
                s.activeRadioStationIdx = -1;
                const int idx = static_cast<int>(req.iVal);
                const uint32_t h = (idx >= 0) ? static_cast<uint32_t>(AUDIO::GET_RADIO_STATION_NAME(idx)) : 0u;
                if (h != 0) {
                    if (!radioStationTune(h)) {
                        const Ped me = PLAYER::PLAYER_PED_ID();
                        const Vehicle car = me.valid() ? PED::GET_VEHICLE_PED_IS_USING(me, FALSE) : Vehicle{};
                        if (car.valid()) AUDIO::VI_CHANGE_ENTITY_RADIO_STATION(car, static_cast<int>(h), FALSE, FALSE);
                    }
                }
            }
            else if (req.sub == "next_station") PressGameControl("INPUT_VEH_NEXT_RADIO", 3);
            else if (req.sub == "prev_station") PressGameControl("INPUT_VEH_PREV_RADIO", 3);
            else if (req.sub == "skip_track") {
                const int idx = AUDIO::GET_PLAYER_RADIO_STATION_INDEX();
                if (idx >= 0) AUDIO::VI_SKIP_RADIO_STATION_FORWARD(idx, 30.0f);
            } else if (req.sub == "radio_auto") {
                radioStationTune(0);
                media_phone::StopRadioStream(s);
                s.activeRadioStationIdx = -1;
            }
            else if (req.sub == "stream_volume") media_phone::SetRadioStreamVolume(s, static_cast<float>(req.fVal));
            else if (req.sub == "stream_stop") media_phone::StopRadioStream(s);
            else if (req.sub == "boombox_car") media_phone::StartBoombox(s, true);
            else if (req.sub == "boombox_world") media_phone::StartBoombox(s, false);
            else if (req.sub == "boombox_next") media_phone::NextBoomboxTrack(s);
            else if (req.sub == "boombox_stop") media_phone::StopBoombox(s);
            else if (req.sub == "boombox_volume") media_phone::SetBoomboxVolume(s, static_cast<float>(req.fVal));
            else if (req.sub == "boombox_range") media_phone::SetBoomboxRange(s, static_cast<float>(req.fVal));
            else if (req.sub == "reset") {
                radioStationTune(0);
                media_phone::StopRadioStream(s);
                media_phone::SetRadioStreamVolume(s, 0.75f);
                s.activeRadioStationIdx = -1;
                media_phone::StopBoombox(s);
                media_phone::SetBoomboxVolume(s, 0.80f);
                media_phone::SetBoomboxRange(s, 45.0f);
                showNotification("VItch: Radio & boombox reset");
            }
            g_needImmediateSnapshot.store(true);
        }, needsWait);
        return;
    }

    if (req.kind == "gps") {
        QueueAction("companion-gps", [req] {
            auto& s = State();
            if (req.sub == "waypoint") features::TeleportToWaypoint(s);
            else if (req.sub == "nearest_car") features::WarpToNearestVehicle(s);
            else if (req.sub == "undo") features::UndoLastWarp(s);
            else if (req.sub == "landmark") {
                const auto& lms = catalog::Landmarks();
                const size_t idx = static_cast<size_t>(std::max<int64_t>(0, req.iVal));
                if (idx < lms.size()) {
                    features::SafeTeleportTo(s, Vector3{lms[idx].x, lms[idx].y, lms[idx].z, 0.0f}, 0.0f, true, lms[idx].name);
                }
            } else if (req.sub == "coords") {
                features::SafeTeleportTo(s, Vector3{static_cast<float>(req.x), static_cast<float>(req.y), static_cast<float>(req.z), 0.0f},
                                         0.0f, true, "Phone GPS");
            } else if (req.sub == "set_waypoint") {
                PLAYER::VI_SET_PLAYER_WAYPOINT_TO_COORD(
                    0,
                    Vector3{static_cast<float>(req.x), static_cast<float>(req.y), static_cast<float>(req.z), 0.0f});
                showNotification("VItch Maps: Waypoint set from phone");
            } else if (req.sub == "clear_waypoint") {
                HUD::SET_WAYPOINT_OFF();
                showNotification("VItch Maps: Waypoint cleared");
            } else if (req.sub == "pin_at") {
                const int mid = mapMarkerAdd(
                    Vector3{static_cast<float>(req.x), static_cast<float>(req.y), static_cast<float>(req.z), 0.0f},
                    VH_MARKER_WAYPOINT);
                if (mid != 0) s.mapMarkers.push_back(mid);
                showNotification("VItch Maps: Pin dropped from phone");
            } else if (req.sub == "bookmark_add") {
                features::SaveCurrentBookmark(s);
            } else if (req.sub == "bookmark_add_at") {
                if (s.bookmarks.size() < 48) {
                    WarpBookmark bm;
                    bm.name = req.str.empty() ? ("Spot #" + std::to_string(s.bookmarks.size() + 1)) : req.str.substr(0, 48);
                    bm.x = static_cast<float>(req.x);
                    bm.y = static_cast<float>(req.y);
                    bm.z = static_cast<float>(req.z);
                    bm.heading = 0.0f;
                    s.bookmarks.push_back(std::move(bm));
                    bridge::SaveConfig(s);
                    showNotification(("VItch Maps: Bookmarked " + s.bookmarks.back().name).c_str());
                }
            } else if (req.sub == "bookmark_go") {
                const size_t idx = static_cast<size_t>(std::max<int64_t>(0, req.iVal));
                if (idx < s.bookmarks.size()) {
                    const auto& bm = s.bookmarks[idx];
                    features::SafeTeleportTo(s, Vector3{bm.x, bm.y, bm.z, 0.0f}, bm.heading, false, bm.name.c_str());
                }
            } else if (req.sub == "bookmark_del") {
                features::DeleteBookmark(s, static_cast<int>(req.iVal));
            } else if (req.sub == "pin_drop") {
                features::DropMapPin(s);
            } else if (req.sub == "pin_clear" || req.sub == "reset") {
                features::ClearMapPins(s);
            }
            g_needImmediateSnapshot.store(true);
        });
        return;
    }

    if (req.kind == "textcard") {
        QueueAction("companion-textcard", [req] {
            // hudTextCard exists on ViceHook 0.33.0+ (check dynamically so 0.32.0 never fails load)
            using FnHudTextCard = int (*)(const char*, const char*, uint64_t, float, int);
            static FnHudTextCard s_fn = []() -> FnHudTextCard {
                HMODULE vh = GetModuleHandleA("ViceHook.dll");
                if (!vh) return nullptr;
                return reinterpret_cast<FnHudTextCard>(GetProcAddress(vh, "hudTextCard"));
            }();
            const std::string sender = req.sub.empty() ? "VItch Phone" : req.sub;
            const std::string body = req.str.empty() ? "Ping from Android Companion" : req.str;
            const int rc = s_fn ? s_fn(sender.c_str(), body.c_str(), 0, 8.0f, 0) : 0;
            if (rc <= 0) {
                showNotification((sender + ": " + body).c_str());
            }
        });
        return;
    }

    if (req.kind == "director") {
        QueueAction("companion-director", [req] {
            auto& s = State();
            if (req.sub == "freecam") {
                features::ToggleFreecam(s, req.bVal);
            } else if (req.sub == "tp_to_freecam") {
                features::TeleportPlayerToFreecam(s);
            } else if (req.sub == "ghost_observer") {
                features::ToggleGhostObserver(s, req.bVal);
            } else if (req.sub == "orbit_cam") {
                director::ToggleOrbitCam(s, req.bVal);
            } else if (req.sub == "dolly_record") {
                director::RecordDollyKeyframe(s);
            } else if (req.sub == "dolly_play") {
                director::ToggleDollyPlayback(s, req.bVal);
            } else if (req.sub == "dolly_clear") {
                director::ClearDollyKeyframes(s);
            } else if (req.sub == "stop_anims") {
                director::StopAnimationsAndScenes(s);
            } else if (req.sub == "pose_preset") {
                director::ApplyPosePreset(s, static_cast<int>(req.iVal));
            } else if (req.sub == "reset_pose") {
                director::ResetPoseStudio(s);
            } else if (req.sub == "freecam_speed") {
                s.freecamSpeed = static_cast<float>(std::clamp(req.fVal, 2.0, 80.0));
            } else if (req.sub == "freecam_fov") {
                s.freecamFov = static_cast<float>(std::clamp(req.fVal, 25.0, 110.0));
            } else if (req.sub == "orbit_radius") {
                s.orbitRadius = static_cast<float>(std::clamp(req.fVal, 2.0, 30.0));
            } else if (req.sub == "orbit_height") {
                s.orbitHeight = static_cast<float>(std::clamp(req.fVal, -5.0, 15.0));
            } else if (req.sub == "orbit_speed") {
                s.orbitSpeedDeg = static_cast<float>(std::clamp(req.fVal, -90.0, 90.0));
            } else if (req.sub == "dolly_loop") {
                s.dollyLoop = req.bVal;
            } else if (req.sub == "dolly_duration") {
                s.dollyDurationSec = static_cast<float>(std::clamp(req.fVal, 2.0, 60.0));
            } else if (req.sub == "play_scenario") {
                director::PlayScenario(s, static_cast<size_t>(std::max<int64_t>(0, req.iVal)));
            } else if (req.sub == "play_anim_scene") {
                director::PlayAnimScene(s, static_cast<size_t>(std::max<int64_t>(0, req.iVal)));
            }
            g_needImmediateSnapshot.store(true);
        });
        return;
    }

    if (req.kind == "npc") {
        QueueAction("companion-npc", [req] {
            auto& s = State();
            if (req.sub == "scan_nearby") {
                RebuildNearbyEntitiesJson();
                return;
            }
            if (req.iVal > 0 && static_cast<size_t>(req.iVal - 1) < g_nearbyEntities.size()) {
                Entity target = g_nearbyEntities[static_cast<size_t>(req.iVal - 1)];
                if (target.valid() && ENTITY::DOES_ENTITY_EXIST(target)) {
                    s.npcTarget = target;
                    s.npcTargetIsPed = ENTITY::IS_ENTITY_A_PED(target) != FALSE;
                    s.npcTargetIsVeh = ENTITY::IS_ENTITY_A_VEHICLE(target) != FALSE;
                }
            } else {
                features::ResolveNpcControllerTarget(s);
            }
            if (req.sub == "freeze") features::NpcCtrlFreezeToggle(s);
            else if (req.sub == "recruit") features::NpcCtrlRecruit(s);
            else if (req.sub == "flee") features::NpcCtrlFlee(s);
            else if (req.sub == "attack") features::NpcCtrlAttackNearby(s);
            else if (req.sub == "clone_outfit") features::NpcCtrlCloneToPlayer(s);
            else if (req.sub == "become") features::NpcCtrlBecomeModel(s);
            else if (req.sub == "ignite") features::NpcCtrlIgnite(s);
            else if (req.sub == "launch") features::NpcCtrlLaunch(s);
            else if (req.sub == "repair_veh") features::NpcCtrlRepairVehicle(s);
            else if (req.sub == "delete") {
                features::NpcCtrlDelete(s);
                RebuildNearbyEntitiesJson();
            }
            g_needImmediateSnapshot.store(true);
        });
        return;
    }

    if (req.kind == "spooner") {
        const bool needsWait = (req.sub == "spawn_prop" || req.sub == "load_scene");
        QueueAction("companion-spooner", [req] {
            auto& s = State();
            if (req.sub == "toggle_cam") {
                spooner::ToggleSpoonerCam(s, req.bVal);
            } else if (req.sub == "spawn_prop") {
                const auto& props = spooner::CuratedProps();
                const size_t idx = static_cast<size_t>(std::max<int64_t>(0, req.iVal));
                if (idx < props.size()) spooner::SpawnPropByName(s, props[idx].model, props[idx].name);
            } else if (req.sub == "nudge_pos") {
                spooner::NudgeSelectedPos(s, static_cast<float>(req.x), static_cast<float>(req.y), static_cast<float>(req.z));
            } else if (req.sub == "nudge_rot") {
                spooner::NudgeSelectedRot(s, static_cast<float>(req.x), static_cast<float>(req.y), static_cast<float>(req.z));
            } else if (req.sub == "snap_ground") {
                spooner::SnapSelectedToGround(s);
            } else if (req.sub == "level_upright") {
                spooner::LevelSelectedUpright(s);
            } else if (req.sub == "toggle_freeze") {
                spooner::ToggleSelectedFreeze(s);
            } else if (req.sub == "clone") {
                spooner::CloneSelectedProp(s);
            } else if (req.sub == "attach") {
                spooner::AttachSelectedToPlayerOrVehicle(s);
            } else if (req.sub == "detach") {
                spooner::DetachSelectedProp(s);
            } else if (req.sub == "delete_selected") {
                spooner::DeleteSelectedProp(s);
            } else if (req.sub == "undo") {
                spooner::UndoLastProp(s);
            } else if (req.sub == "clear_all") {
                spooner::ClearAllProps(s, true);
            } else if (req.sub == "save_scene") {
                spooner::SaveSceneSet(s);
                spooner::RefreshSceneList(s);
            } else if (req.sub == "load_scene") {
                spooner::LoadSceneSet(s, static_cast<size_t>(std::max<int64_t>(0, req.iVal)));
            } else if (req.sub == "refresh_scenes") {
                spooner::RefreshSceneList(s);
            }
            g_needImmediateSnapshot.store(true);
        }, needsWait);
        return;
    }

    if (req.kind == "saves") {
        QueueAction("companion-saves", [req] {
            auto& s = State();
            if (req.sub == "backup") {
                const int rc = savesBackup();
                if (rc >= 0) {
                    s.sessionAutoBackedUp = true;
                    showNotification("VItch: Save backup created");
                    QueueSseFrame("toast", "{\"message\":\"Save backup created\"}");
                } else {
                    QueueSseFrame("toast", "{\"message\":\"Save backup unavailable\"}");
                }
            } else if (req.sub == "restore" && !req.str.empty()) {
                const int rc = savesRestore(req.str.c_str());
                if (rc >= 0) {
                    showNotification("VItch: Save restore queued for next launch");
                    QueueSseFrame("toast", "{\"message\":\"Save restore queued for next start\"}");
                } else {
                    QueueSseFrame("toast", "{\"message\":\"Save restore failed\"}");
                }
            } else if (req.sub == "auto_backup") {
                s.autoBackupBeforeMods = req.bVal;
                bridge::SaveConfig(s);
            } else if (req.sub == "export_support") {
                features::ExportSupportBundle(s);
                QueueSseFrame("toast", "{\"message\":\"Exported VItch support bundle on PC\"}");
            }
            if (req.sub == "refresh" || req.sub == "backup" || req.sub == "restore") {
                std::string raw(16384, '\0');
                const int n = savesList(raw.data(), static_cast<int>(raw.size()));
                std::ostringstream sos;
                sos << "{\"backups\":[";
                if (n > 0) {
                    raw.resize(static_cast<size_t>(std::min<int>(n, static_cast<int>(raw.size()) - 1)));
                    size_t pos = 0;
                    int count = 0;
                    while (pos < raw.size() && count < 20) {
                        size_t eol = raw.find('\n', pos);
                        if (eol == std::string::npos) eol = raw.size();
                        std::string line = raw.substr(pos, eol - pos);
                        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
                        if (!line.empty() && line.front() == '{') {
                            if (count++ > 0) sos << ',';
                            sos << line;
                        }
                        pos = eol + 1;
                    }
                }
                sos << "]}";
                const std::string built = sos.str();
                {
                    std::lock_guard<std::mutex> lock(g_dataMutex);
                    g_savesListJson = built;
                }
                QueueSseFrame("saves", built);
            }
            g_needImmediateSnapshot.store(true);
        });
        return;
    }

    if (req.kind == "theme") {
        QueueAction("companion-theme", [req] {
            auto& s = State();
            const int idx = static_cast<int>(req.iVal);
            if (idx >= 0 && idx < static_cast<int>(ThemeId::Count)) {
                s.theme = static_cast<ThemeId>(idx);
                bridge::SaveConfig(s);
                g_needImmediateSnapshot.store(true);
            }
        });
        return;
    }
    (void)st;
}

std::string BuildGalleryListJson() {
    const auto dir = ResolveScreenshotsDir();
    std::error_code ec;
    struct PhotoRow {
        std::string name;
        uint64_t size = 0;
        int64_t modMs = 0;
    };
    std::vector<PhotoRow> photos;
    if (std::filesystem::exists(dir, ec)) {
        for (const auto& ent : std::filesystem::directory_iterator(dir, ec)) {
            if (!ent.is_regular_file()) continue;
            const std::string fn = ent.path().filename().string();
            if (fn.rfind("_vitch_live_", 0) == 0) continue;
            if (!proto::IsSafePngFilename(fn)) continue;
            PhotoRow r;
            r.name = fn;
            r.size = ent.file_size(ec);
            const auto ft = ent.last_write_time(ec);
            const auto sctp = std::chrono::time_point_cast<std::chrono::milliseconds>(
                ft - std::filesystem::file_time_type::clock::now() + std::chrono::system_clock::now());
            r.modMs = sctp.time_since_epoch().count();
            photos.push_back(std::move(r));
        }
    }
    std::sort(photos.begin(), photos.end(), [](const PhotoRow& a, const PhotoRow& b) {
        return a.modMs > b.modMs;
    });
    if (photos.size() > 64) photos.resize(64);

    std::ostringstream os;
    os << "{\"photos\":[";
    for (size_t i = 0; i < photos.size(); ++i) {
        if (i > 0) os << ',';
        os << "{\"name\":\"" << proto::JsonEscape(photos[i].name) << "\""
           << ",\"size\":" << photos[i].size
           << ",\"modifiedMs\":" << photos[i].modMs << "}";
    }
    os << "]}";
    return os.str();
}

bool SendAll(SOCKET s, const char* data, size_t len) {
    size_t sent = 0;
    int retries = 0;
    while (sent < len) {
        const int n = send(s, data + sent, static_cast<int>(std::min<size_t>(len - sent, 32768)), 0);
        if (n > 0) {
            sent += static_cast<size_t>(n);
            retries = 0;
            continue;
        }
        const int err = WSAGetLastError();
        if (err == WSAEWOULDBLOCK && retries < 8) {
            ++retries;
            fd_set wfds;
            FD_ZERO(&wfds);
            FD_SET(s, &wfds);
            timeval tv{};
            tv.tv_sec = 0;
            tv.tv_usec = 50000;  // 50ms write-ready wait (up to 400ms total)
            if (select(0, nullptr, &wfds, nullptr, &tv) > 0) continue;
        }
        return false;
    }
    return true;
}

void SendHttpResponse(SOCKET s, int code, const char* statusText, const char* contentType,
                      const char* body, size_t bodyLen) {
    char hdr[512];
    const int hdrLen = std::snprintf(
        hdr, sizeof(hdr),
        "HTTP/1.1 %d %s\r\n"
        "Content-Type: %s\r\n"
        "Content-Length: %zu\r\n"
        "Cache-Control: no-store\r\n"
        "Connection: close\r\n\r\n",
        code, statusText, contentType, bodyLen);
    if (hdrLen > 0) {
        SendAll(s, hdr, static_cast<size_t>(hdrLen));
        if (body && bodyLen > 0) SendAll(s, body, bodyLen);
    }
}

void SendJson(SOCKET s, int code, const char* statusText, const std::string& json) {
    SendHttpResponse(s, code, statusText, "application/json; charset=utf-8", json.data(), json.size());
}

// Returns true if socket was promoted to SSE and must stay open.
bool HandleHttpClient(SOCKET client, std::vector<SseClient>& sseClients) {
    // Wait briefly for full HTTP request headers + body (bounded 800ms timeout to keep SSE responsive)
    DWORD timeoutMs = 800;
    setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeoutMs), sizeof(timeoutMs));
    setsockopt(client, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&timeoutMs), sizeof(timeoutMs));

    std::string req;
    req.reserve(2048);
    char buf[4096];
    size_t headerEnd = std::string::npos;
    size_t contentLength = 0;
    size_t maxBodyAllowed = kMaxHttpBodyBytes;

    while (req.size() < maxBodyAllowed + 4096) {
        const int n = recv(client, buf, sizeof(buf), 0);
        if (n <= 0) break;
        req.append(buf, static_cast<size_t>(n));
        if (headerEnd == std::string::npos) {
            headerEnd = req.find("\r\n\r\n");
            if (headerEnd != std::string::npos) {
                if (req.rfind("POST /api/radio/icon", 0) == 0) {
                    maxBodyAllowed = kMaxRadioIconBodyBytes;
                }
                size_t lineStart = 0;
                while (lineStart < headerEnd) {
                    const size_t eol = req.find("\r\n", lineStart);
                    const size_t lineEnd = (eol == std::string::npos || eol > headerEnd) ? headerEnd : eol;
                    const std::string_view line(req.data() + lineStart, lineEnd - lineStart);
                    if (line.size() > 15 && _strnicmp(line.data(), "Content-Length:", 15) == 0) {
                        contentLength = static_cast<size_t>(std::strtoull(req.c_str() + lineStart + 15, nullptr, 10));
                        if (contentLength > maxBodyAllowed) {
                            SendJson(client, 413, "Payload Too Large", "{\"ok\":false,\"error\":\"Payload too large\"}");
                            return false;
                        }
                        break;
                    }
                    if (eol == std::string::npos || eol >= headerEnd) break;
                    lineStart = eol + 2;
                }
            }
        }
        if (headerEnd != std::string::npos && req.size() >= headerEnd + 4 + contentLength) {
            break;
        }
    }

    if (headerEnd == std::string::npos) return false;

    const size_t firstLineEnd = req.find("\r\n");
    if (firstLineEnd == std::string::npos) return false;
    const std::string_view reqLine(req.data(), firstLineEnd);
    const size_t sp1 = reqLine.find(' ');
    if (sp1 == std::string_view::npos) return false;
    const size_t sp2 = reqLine.find(' ', sp1 + 1);
    if (sp2 == std::string_view::npos) return false;

    const std::string_view method = reqLine.substr(0, sp1);
    const std::string_view target = reqLine.substr(sp1 + 1, sp2 - sp1 - 1);
    const size_t qPos = target.find('?');
    const std::string_view path = (qPos == std::string_view::npos) ? target : target.substr(0, qPos);
    const std::string_view body(req.data() + headerEnd + 4,
                                std::min(contentLength, req.size() - (headerEnd + 4)));

    // Extract Authorization header (case-insensitive)
    std::string authHeader;
    {
        size_t pos = firstLineEnd + 2;
        while (pos < headerEnd) {
            const size_t eol = req.find("\r\n", pos);
            if (eol == std::string::npos || eol > headerEnd) break;
            const std::string_view line(req.data() + pos, eol - pos);
            if (line.size() > 14 && _strnicmp(line.data(), "Authorization:", 14) == 0) {
                size_t valStart = 14;
                while (valStart < line.size() && line[valStart] == ' ') ++valStart;
                authHeader = std::string(line.substr(valStart));
                break;
            }
            pos = eol + 2;
        }
    }

    const uint64_t nowMs = GetTickCount64();

    // ---- Unauthenticated routes ----
    if (method == "GET" && path == "/api/info") {
        const auto v = g_auth.GetView(nowMs);
        std::string hostCopy;
        {
            std::lock_guard<std::mutex> lock(g_dataMutex);
            hostCopy = g_hostName;
        }
        std::ostringstream os;
        os << "{\"name\":\"VItch\",\"version\":\"" << VITCH_VERSION_STR << "\""
           << ",\"host\":\"" << proto::JsonEscape(hostCopy) << "\""
           << ",\"port\":" << g_boundPort
           << ",\"pairingActive\":" << (v.pairingActive ? "true" : "false")
           << ",\"connected\":" << (v.connected ? "true" : "false") << "}";
        SendJson(client, 200, "OK", os.str());
        return false;
    }

    if (method == "POST" && path == "/api/pair") {
        const std::string code = proto::ExtractJsonString(body, "code");
        const std::string dev = proto::ExtractJsonString(body, "deviceName");
        const auto res = g_auth.TryPair(code, dev, nowMs);
        if (!res.ok) {
            std::ostringstream os;
            os << "{\"ok\":false,\"error\":\"" << proto::JsonEscape(res.error)
               << "\",\"attemptsLeft\":" << res.attemptsLeft << "}";
            const char* stText = (res.httpStatus == 429) ? "Too Many Requests"
                               : (res.httpStatus == 403) ? "Forbidden" : "Unauthorized";
            SendJson(client, res.httpStatus, stText, os.str());
            return false;
        }
        g_lastClientActivityMs.store(nowMs);
        g_needImmediateSnapshot.store(true);
        QueueGameToast("VItch Phone: Connected (" + res.deviceName + ")");

        std::string hostCopy, buildCopy;
        {
            std::lock_guard<std::mutex> lock(g_dataMutex);
            hostCopy = g_hostName;
            buildCopy = g_buildName;
        }
        std::ostringstream os;
        os << "{\"ok\":true,\"token\":\"" << res.token << "\""
           << ",\"version\":\"" << VITCH_VERSION_STR << "\""
           << ",\"host\":\"" << proto::JsonEscape(hostCopy) << "\""
           << ",\"build\":\"" << proto::JsonEscape(buildCopy) << "\"}";
        SendJson(client, 200, "OK", os.str());
        return false;
    }

    // ---- Bearer Authentication Gate ----
    if (!g_auth.VerifyBearer(authHeader)) {
        SendJson(client, 401, "Unauthorized", "{\"ok\":false,\"error\":\"Unauthorized\"}");
        return false;
    }
    g_lastClientActivityMs.store(nowMs);

    if (method == "POST" && path == "/api/disconnect") {
        g_auth.Disconnect();
        QueueSseFrame("disconnected", "{\"reason\":\"client\"}");
        QueueGameToast("VItch Phone: Disconnected");
        SendJson(client, 200, "OK", "{\"ok\":true}");
        return false;
    }

    if (method == "GET" && path == "/api/snapshot") {
        std::string snap;
        {
            std::lock_guard<std::mutex> lock(g_dataMutex);
            snap = g_snapshotJson;
        }
        SendJson(client, 200, "OK", snap);
        return false;
    }

    if (method == "GET" && path == "/api/catalog") {
        std::string cat;
        {
            std::lock_guard<std::mutex> lock(g_dataMutex);
            cat = g_catalogJson;
        }
        if (cat.empty()) cat = "{\"weathers\":[],\"landmarks\":[],\"vehicles\":[]}";
        SendJson(client, 200, "OK", cat);
        return false;
    }

    if (method == "GET" && path == "/api/messages/thread") {
        const std::string idHex = proto::ExtractQueryParam(target, "id");
        const uint32_t tid = static_cast<uint32_t>(std::strtoul(idHex.c_str(), nullptr, 16));
        std::string resp;
        {
            std::lock_guard<std::mutex> lock(g_dataMutex);
            auto it = g_threadJsonCache.find(tid);
            if (it != g_threadJsonCache.end()) resp = it->second;
        }
        if (resp.empty()) {
            resp = "{\"threadId\":\"" + Hex8(tid) + "\",\"title\":\"\",\"messages\":[]}";
        }
        SendJson(client, 200, "OK", resp);
        return false;
    }

    if (method == "GET" && path == "/api/gallery") {
        SendJson(client, 200, "OK", BuildGalleryListJson());
        return false;
    }

    if (method == "GET" && path == "/api/vehicle/parts") {
        std::string out;
        { std::lock_guard<std::mutex> lock(g_dataMutex); out = g_vehiclePartsJson; }
        SendJson(client, 200, "OK", out);
        return false;
    }

    if (method == "GET" && path == "/api/wardrobe/pieces") {
        std::string out;
        { std::lock_guard<std::mutex> lock(g_dataMutex); out = g_wardrobePiecesJson; }
        SendJson(client, 200, "OK", out);
        return false;
    }

    if (method == "GET" && path == "/api/world/nearby") {
        std::string out;
        { std::lock_guard<std::mutex> lock(g_dataMutex); out = g_nearbyEntitiesJson; }
        SendJson(client, 200, "OK", out);
        return false;
    }

    if (method == "GET" && path == "/api/saves") {
        std::string out;
        { std::lock_guard<std::mutex> lock(g_dataMutex); out = g_savesListJson; }
        SendJson(client, 200, "OK", out);
        return false;
    }

    if (method == "GET" && path == "/api/camera/preview") {
        g_previewRequested.store(true);
        const auto previewPath = ResolveScreenshotsDir() / "_vitch_live_preview.png";
        std::error_code ec;
        if (!std::filesystem::exists(previewPath, ec) || !std::filesystem::is_regular_file(previewPath, ec)) {
            SendHttpResponse(client, 204, "No Content", "text/plain", "", 0);
            return false;
        }

        // Fast cached WIC downscale (640x360) + JPEG encoding (~25 KB vs ~4 MB PNG -> 150x faster over Wi-Fi)
        static std::mutex s_previewMu;
        static std::filesystem::file_time_type s_cachedTime{};
        static std::string s_cachedJpeg;

        const auto ftime = std::filesystem::last_write_time(previewPath, ec);
        std::string jpegOut;
        {
            std::lock_guard<std::mutex> lk(s_previewMu);
            if (!ec && ftime == s_cachedTime && !s_cachedJpeg.empty()) {
                jpegOut = s_cachedJpeg;
            }
        }

        if (jpegOut.empty()) {
            const HRESULT hrInit = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            IWICImagingFactory* factory = nullptr;
            if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) && factory) {
                IWICBitmapDecoder* decoder = nullptr;
                IWICBitmapFrameDecode* frame = nullptr;
                IWICBitmapScaler* scaler = nullptr;
                IStream* memStream = nullptr;
                IWICBitmapEncoder* encoder = nullptr;
                IWICBitmapFrameEncode* encFrame = nullptr;
                IPropertyBag2* props = nullptr;

                if (SUCCEEDED(factory->CreateDecoderFromFilename(previewPath.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &decoder)) &&
                    SUCCEEDED(decoder->GetFrame(0, &frame)) &&
                    SUCCEEDED(factory->CreateBitmapScaler(&scaler))) {
                    UINT sw = 0, sh = 0;
                    frame->GetSize(&sw, &sh);
                    const UINT targetW = 640;
                    const UINT targetH = (sw > 0 && sh > 0) ? std::max<UINT>(180, (sh * targetW) / sw) : 360;
                    if (SUCCEEDED(scaler->Initialize(frame, targetW, targetH, WICBitmapInterpolationModeLinear)) &&
                        SUCCEEDED(CreateStreamOnHGlobal(nullptr, TRUE, &memStream)) &&
                        SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatJpeg, nullptr, &encoder)) &&
                        SUCCEEDED(encoder->Initialize(memStream, WICBitmapEncoderNoCache)) &&
                        SUCCEEDED(encoder->CreateNewFrame(&encFrame, &props))) {
                        if (props) {
                            PROPBAG2 opt{};
                            opt.pstrName = const_cast<LPOLESTR>(L"ImageQuality");
                            VARIANT var{};
                            VariantInit(&var);
                            var.vt = VT_R4;
                            var.fltVal = 0.68f;
                            props->Write(1, &opt, &var);
                        }
                        if (SUCCEEDED(encFrame->Initialize(props)) &&
                            SUCCEEDED(encFrame->SetSize(targetW, targetH))) {
                            WICPixelFormatGUID fmt = GUID_WICPixelFormat24bppBGR;
                            encFrame->SetPixelFormat(&fmt);
                            if (SUCCEEDED(encFrame->WriteSource(scaler, nullptr)) &&
                                SUCCEEDED(encFrame->Commit()) &&
                                SUCCEEDED(encoder->Commit())) {
                                HGLOBAL hMem = nullptr;
                                if (SUCCEEDED(GetHGlobalFromStream(memStream, &hMem)) && hMem) {
                                    STATSTG stg{};
                                    if (SUCCEEDED(memStream->Stat(&stg, STATFLAG_NONAME)) && stg.cbSize.QuadPart > 0) {
                                        const void* ptr = GlobalLock(hMem);
                                        if (ptr) {
                                            jpegOut.assign(static_cast<const char*>(ptr), static_cast<size_t>(stg.cbSize.QuadPart));
                                            GlobalUnlock(hMem);
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
                if (props) props->Release();
                if (encFrame) encFrame->Release();
                if (encoder) encoder->Release();
                if (memStream) memStream->Release();
                if (scaler) scaler->Release();
                if (frame) frame->Release();
                if (decoder) decoder->Release();
                factory->Release();
            }
            if (SUCCEEDED(hrInit)) CoUninitialize();

            if (!jpegOut.empty()) {
                std::lock_guard<std::mutex> lk(s_previewMu);
                s_cachedTime = ftime;
                s_cachedJpeg = jpegOut;
            }
        }

        if (!jpegOut.empty()) {
            SendHttpResponse(client, 200, "OK", "image/jpeg", jpegOut.data(), jpegOut.size());
            return false;
        }
        // Fallback to raw PNG if WIC unavailable
        std::ifstream f(previewPath, std::ios::binary);
        if (!f) {
            SendHttpResponse(client, 204, "No Content", "text/plain", "", 0);
            return false;
        }
        std::string bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        if (bytes.empty()) {
            SendHttpResponse(client, 204, "No Content", "text/plain", "", 0);
            return false;
        }
        SendHttpResponse(client, 200, "OK", "image/png", bytes.data(), bytes.size());
        return false;
    }

    if ((method == "GET" || method == "DELETE") && path == "/api/gallery/file") {
        const std::string fname = proto::ExtractQueryParam(target, "name");
        if (!proto::IsSafePngFilename(fname)) {
            SendJson(client, 400, "Bad Request", "{\"ok\":false,\"error\":\"Invalid filename\"}");
            return false;
        }
        const auto full = ResolveScreenshotsDir() / fname;
        std::error_code ec;
        if (!std::filesystem::exists(full, ec) || !std::filesystem::is_regular_file(full, ec)) {
            SendJson(client, 404, "Not Found", "{\"ok\":false,\"error\":\"File not found\"}");
            return false;
        }
        if (method == "DELETE") {
            const bool removed = std::filesystem::remove(full, ec);
            SendJson(client, removed ? 200 : 500, removed ? "OK" : "Internal Server Error",
                     removed ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"Delete failed\"}");
            return false;
        }
        std::ifstream f(full, std::ios::binary);
        if (!f) {
            SendJson(client, 500, "Internal Server Error", "{\"ok\":false,\"error\":\"Read failed\"}");
            return false;
        }
        std::string bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        SendHttpResponse(client, 200, "OK", "image/png", bytes.data(), bytes.size());
        return false;
    }

    if (method == "POST" && path == "/api/radio/station") {
        std::string id = proto::ExtractJsonString(body, "id");
        const std::string name = proto::ExtractJsonString(body, "name");
        const std::string sourceType = proto::ExtractJsonString(body, "sourceType");
        const std::string source = proto::ExtractJsonString(body, "source");

        if (name.empty() || name.size() > 64) {
            SendJson(client, 400, "Bad Request", "{\"ok\":false,\"error\":\"Station name must be 1-64 chars\"}");
            return false;
        }
        if (sourceType == "stream" &&
            source.rfind("http://", 0) != 0 && source.rfind("https://", 0) != 0 &&
            source.rfind("HTTP://", 0) != 0 && source.rfind("HTTPS://", 0) != 0) {
            SendJson(client, 400, "Bad Request", "{\"ok\":false,\"error\":\"Stream URL must start with http:// or https://\"}");
            return false;
        }
        if (id.empty()) {
            std::string slug;
            for (char ch : name) {
                const unsigned char u = static_cast<unsigned char>(ch);
                if (std::isalnum(u)) slug.push_back(static_cast<char>(std::tolower(u)));
                else if ((ch == ' ' || ch == '-' || ch == '_') && !slug.empty() && slug.back() != '_') slug.push_back('_');
                if (slug.size() >= 28) break;
            }
            while (!slug.empty() && slug.back() == '_') slug.pop_back();
            if (slug.empty() || slug == "vitch_fm") slug = "radio";
            uint8_t rnd[2] = {};
            proto::FillRandomBytes(rnd, sizeof(rnd));
            char suffix[8];
            std::snprintf(suffix, sizeof(suffix), "_%02x%02x", rnd[0], rnd[1]);
            id = slug + suffix;
        } else if (!media_phone::IsSafeStationId(id)) {
            SendJson(client, 400, "Bad Request", "{\"ok\":false,\"error\":\"Invalid station id\"}");
            return false;
        }

        QueueAction("companion-radio-upsert", [id, name, sourceType, source] {
            media_phone::UpsertCustomRadioStation(State(), id, name, sourceType, source);
            g_needImmediateSnapshot.store(true);
        });
        std::ostringstream os;
        os << "{\"ok\":true,\"id\":\"" << proto::JsonEscape(id) << "\"}";
        SendJson(client, 200, "OK", os.str());
        return false;
    }

    if (method == "DELETE" && path == "/api/radio/station") {
        const std::string id = proto::ExtractQueryParam(target, "id");
        if (!media_phone::IsSafeStationId(id) || id == "vitch_fm") {
            SendJson(client, 400, "Bad Request", "{\"ok\":false,\"error\":\"Cannot delete this station\"}");
            return false;
        }
        QueueAction("companion-radio-delete", [id] {
            media_phone::DeleteCustomRadioStation(State(), id);
            g_needImmediateSnapshot.store(true);
        });
        SendJson(client, 200, "OK", "{\"ok\":true}");
        return false;
    }

    if (path == "/api/radio/icon") {
        const std::string id = proto::ExtractQueryParam(target, "id");
        if (!media_phone::IsSafeStationId(id) || id == "vitch_fm") {
            SendJson(client, 400, "Bad Request", "{\"ok\":false,\"error\":\"Invalid station id\"}");
            return false;
        }
        if (method == "GET") {
            std::filesystem::path iconPath;
            const auto icons = media_phone::GetRadioRootDir() / "_icons";
            std::error_code ec;
            for (const char* ext : {".png", ".jpg", ".jpeg"}) {
                const auto cand = icons / (id + ext);
                if (std::filesystem::exists(cand, ec) && std::filesystem::is_regular_file(cand, ec)) {
                    iconPath = cand;
                    break;
                }
            }
            if (iconPath.empty()) {
                // Also check manual icon.png/cover.png inside matching folder
                const auto folder = media_phone::GetRadioRootDir() / id;
                for (const char* fn : {"icon.png", "icon.jpg", "cover.png", "cover.jpg"}) {
                    const auto cand = folder / fn;
                    if (std::filesystem::exists(cand, ec) && std::filesystem::is_regular_file(cand, ec)) {
                        iconPath = cand;
                        break;
                    }
                }
            }
            if (iconPath.empty()) {
                SendJson(client, 404, "Not Found", "{\"ok\":false,\"error\":\"No custom icon\"}");
                return false;
            }
            std::ifstream f(iconPath, std::ios::binary);
            if (!f) {
                SendJson(client, 500, "Internal Server Error", "{\"ok\":false,\"error\":\"Read failed\"}");
                return false;
            }
            std::string bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
            std::string ext = iconPath.extension().string();
            for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            const char* mime = (ext == ".jpg" || ext == ".jpeg") ? "image/jpeg" : "image/png";
            SendHttpResponse(client, 200, "OK", mime, bytes.data(), bytes.size());
            return false;
        }
        if (method == "POST") {
            if (body.size() < 16 || body.size() > kMaxRadioIconBodyBytes) {
                SendJson(client, 400, "Bad Request", "{\"ok\":false,\"error\":\"Icon must be 16B - 512KB PNG/JPEG\"}");
                return false;
            }
            const auto* b = reinterpret_cast<const uint8_t*>(body.data());
            const bool isPng = (b[0] == 0x89 && b[1] == 0x50 && b[2] == 0x4E && b[3] == 0x47);
            const bool isJpg = (b[0] == 0xFF && b[1] == 0xD8 && b[2] == 0xFF);
            if (!isPng && !isJpg) {
                SendJson(client, 400, "Bad Request", "{\"ok\":false,\"error\":\"Only PNG or JPEG icons supported\"}");
                return false;
            }
            std::error_code ec;
            const auto icons = media_phone::GetRadioRootDir() / "_icons";
            std::filesystem::create_directories(icons, ec);
            for (const char* ext : {".png", ".jpg", ".jpeg"}) {
                std::filesystem::remove(icons / (id + ext), ec);
            }
            const auto targetFile = icons / (id + (isJpg ? ".jpg" : ".png"));
            std::ofstream out(targetFile, std::ios::binary | std::ios::trunc);
            if (!out) {
                SendJson(client, 500, "Internal Server Error", "{\"ok\":false,\"error\":\"Failed to save icon\"}");
                return false;
            }
            out.write(body.data(), static_cast<std::streamsize>(body.size()));
            out.close();
            QueueAction("companion-radio-icon-sync", [id, targetFile] {
                auto& s = State();
                const std::wstring wp = targetFile.wstring();
                std::string utf8;
                const int n = WideCharToMultiByte(CP_UTF8, 0, wp.c_str(), static_cast<int>(wp.size()), nullptr, 0, nullptr, nullptr);
                if (n > 0) {
                    utf8.resize(static_cast<size_t>(n));
                    WideCharToMultiByte(CP_UTF8, 0, wp.c_str(), static_cast<int>(wp.size()), utf8.data(), n, nullptr, nullptr);
                }
                for (auto& rs : s.radioStations) {
                    if (rs.id == id) {
                        rs.iconPath = utf8;
                        ++rs.iconRev;
                        break;
                    }
                }
                g_needImmediateSnapshot.store(true);
            });
            SendJson(client, 200, "OK", "{\"ok\":true}");
            return false;
        }
        if (method == "DELETE") {
            QueueAction("companion-radio-icon-del", [id] {
                media_phone::DeleteStationCustomIcon(State(), id);
                g_needImmediateSnapshot.store(true);
            });
            SendJson(client, 200, "OK", "{\"ok\":true}");
            return false;
        }
    }

    if (method == "POST" && path == "/api/action") {
        CompanionActionReq act;
        act.kind = proto::ExtractJsonString(body, "kind");
        act.sub  = proto::ExtractJsonString(body, "sub");
        act.str  = proto::ExtractJsonString(body, "str");
        proto::ExtractJsonInt64(body, "i", act.iVal);
        proto::ExtractJsonDouble(body, "f", act.fVal);
        proto::ExtractJsonBool(body, "b", act.bVal);
        proto::ExtractJsonDouble(body, "x", act.x);
        proto::ExtractJsonDouble(body, "y", act.y);
        proto::ExtractJsonDouble(body, "z", act.z);

        if (act.kind.empty()) {
            SendJson(client, 400, "Bad Request", "{\"ok\":false,\"error\":\"Missing action kind\"}");
            return false;
        }
        bool queued = false;
        {
            std::lock_guard<std::mutex> lock(g_dataMutex);
            if (g_pendingActions.size() < 64) {
                g_pendingActions.push_back(std::move(act));
                g_hasPendingActions.store(true, std::memory_order_release);
                queued = true;
            }
        }
        if (!queued) {
            SendJson(client, 429, "Too Many Requests", "{\"ok\":false,\"error\":\"Action queue full\"}");
            return false;
        }
        SendJson(client, 200, "OK", "{\"ok\":true}");
        return false;
    }

    if (method == "GET" && path == "/api/events") {
        if (sseClients.size() >= kMaxSseClients) {
            closesocket(sseClients.front().sock);
            sseClients.erase(sseClients.begin());
        }
        const char* sseHdr =
            "HTTP/1.1 200 OK\r\n"
            "Content-Type: text/event-stream\r\n"
            "Cache-Control: no-cache\r\n"
            "Connection: keep-alive\r\n\r\n";
        if (!SendAll(client, sseHdr, std::strlen(sseHdr))) return false;

        // Immediately send current snapshot so Android renders without waiting
        std::string snap;
        {
            std::lock_guard<std::mutex> lock(g_dataMutex);
            snap = g_snapshotJson;
        }
        std::string initFrame = "event: snapshot\ndata: " + snap + "\n\n";
        if (!SendAll(client, initFrame.data(), initFrame.size())) return false;

        u_long nonBlock = 1;
        ioctlsocket(client, FIONBIO, &nonBlock);
        sseClients.push_back(SseClient{client, nowMs});
        g_sseClientCount.store(static_cast<int>(sseClients.size()));
        g_needImmediateSnapshot.store(true);
        return true;
    }

    SendJson(client, 404, "Not Found", "{\"ok\":false,\"error\":\"Not found\"}");
    return false;
}

void HandleUdpDiscovery(SOCKET udp) {
    char buf[128] = {};
    sockaddr_in from{};
    int fromLen = sizeof(from);
    const int n = recvfrom(udp, buf, sizeof(buf) - 1, 0, reinterpret_cast<sockaddr*>(&from), &fromLen);
    if (n <= 0) return;
    buf[n] = '\0';
    if (std::strstr(buf, "VITCH_DISCOVER_V1") == nullptr) return;

    const auto v = g_auth.GetView(GetTickCount64());
    std::string hostCopy;
    {
        std::lock_guard<std::mutex> lock(g_dataMutex);
        hostCopy = g_hostName;
    }
    std::ostringstream os;
    os << "{\"name\":\"VItch\",\"version\":\"" << VITCH_VERSION_STR << "\""
       << ",\"host\":\"" << proto::JsonEscape(hostCopy) << "\""
       << ",\"port\":" << g_boundPort
       << ",\"pairingActive\":" << (v.pairingActive ? "true" : "false")
       << ",\"connected\":" << (v.connected ? "true" : "false") << "}";
    const std::string reply = os.str();
    sendto(udp, reply.data(), static_cast<int>(reply.size()), 0,
           reinterpret_cast<const sockaddr*>(&from), fromLen);
}

void ServerThreadMain(int port) {
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        g_running.store(false);
        return;
    }

    {
        std::lock_guard<std::mutex> lock(g_dataMutex);
        g_hostName = DetectHostName();
        g_localIp = DetectLocalLanIp();
    }

    SOCKET tcp = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (tcp == INVALID_SOCKET) {
        WSACleanup();
        g_running.store(false);
        return;
    }
    BOOL reuse = TRUE;
    setsockopt(tcp, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(static_cast<u_short>(port));

    if (bind(tcp, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 || listen(tcp, 8) != 0) {
        closesocket(tcp);
        WSACleanup();
        g_running.store(false);
        QueueGameToast("VItch Phone: Failed to bind TCP port");
        return;
    }

    SOCKET udp = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (udp != INVALID_SOCKET) {
        setsockopt(udp, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));
        BOOL bcast = TRUE;
        setsockopt(udp, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char*>(&bcast), sizeof(bcast));
        sockaddr_in uaddr{};
        uaddr.sin_family = AF_INET;
        uaddr.sin_addr.s_addr = htonl(INADDR_ANY);
        uaddr.sin_port = htons(static_cast<u_short>(kDiscoveryPort));
        if (bind(udp, reinterpret_cast<sockaddr*>(&uaddr), sizeof(uaddr)) != 0) {
            closesocket(udp);
            udp = INVALID_SOCKET;
        }
    }

    g_listenSock.store(tcp);
    g_udpSock.store(udp);
    g_boundPort = port;

    std::vector<SseClient> sseClients;

    while (!g_stopRequested.load(std::memory_order_relaxed)) {
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(tcp, &rfds);
        if (udp != INVALID_SOCKET) FD_SET(udp, &rfds);
        for (const auto& c : sseClients) FD_SET(c.sock, &rfds);

        timeval tv{};
        tv.tv_sec = 0;
        tv.tv_usec = 100000;  // 100ms responsiveness

        const int ready = select(0, &rfds, nullptr, nullptr, &tv);
        if (g_stopRequested.load(std::memory_order_relaxed)) break;

        if (ready > 0) {
            if (FD_ISSET(tcp, &rfds)) {
                SOCKET c = accept(tcp, nullptr, nullptr);
                if (c != INVALID_SOCKET) {
                    if (!HandleHttpClient(c, sseClients)) {
                        closesocket(c);
                    }
                }
            }
            if (udp != INVALID_SOCKET && FD_ISSET(udp, &rfds)) {
                HandleUdpDiscovery(udp);
            }
            // Detect closed SSE sockets
            for (auto it = sseClients.begin(); it != sseClients.end();) {
                if (FD_ISSET(it->sock, &rfds)) {
                    char tmp[16];
                    const int r = recv(it->sock, tmp, sizeof(tmp), 0);
                    if (r <= 0) {
                        closesocket(it->sock);
                        it = sseClients.erase(it);
                        continue;
                    }
                }
                ++it;
            }
        }

        // Flush queued SSE frames + 15s keepalive ping
        std::vector<std::string> frames;
        {
            std::lock_guard<std::mutex> lock(g_dataMutex);
            if (!g_pendingSseFrames.empty()) {
                frames.swap(g_pendingSseFrames);
            }
        }
        const ULONGLONG nowMs = GetTickCount64();
        for (auto it = sseClients.begin(); it != sseClients.end();) {
            bool alive = true;
            for (const auto& f : frames) {
                if (!SendAll(it->sock, f.data(), f.size())) {
                    alive = false;
                    break;
                }
                it->lastPingMs = nowMs;
            }
            if (alive && (nowMs - it->lastPingMs >= 15000ULL)) {
                static constexpr const char kPing[] = "event: ping\ndata: {}\n\n";
                if (!SendAll(it->sock, kPing, sizeof(kPing) - 1)) {
                    alive = false;
                } else {
                    it->lastPingMs = nowMs;
                }
            }
            if (!alive) {
                closesocket(it->sock);
                it = sseClients.erase(it);
            } else {
                ++it;
            }
        }
        g_sseClientCount.store(static_cast<int>(sseClients.size()));
    }

    for (auto& c : sseClients) closesocket(c.sock);
    sseClients.clear();
    g_sseClientCount.store(0);

    // ServerThreadMain exclusively owns closesocket() for tcp & udp (no double-close race).
    g_listenSock.store(INVALID_SOCKET);
    g_udpSock.store(INVALID_SOCKET);
    if (udp != INVALID_SOCKET) closesocket(udp);
    closesocket(tcp);
    WSACleanup();
    g_running.store(false);
}

}  // namespace

void Start(VItchState& st) {
    if (g_running.load()) return;
    // Join any previously finished worker thread before reassigning to avoid std::terminate().
    if (g_worker.joinable()) {
        g_worker.join();
    }

    char bName[64] = {};
    if (getGameBuildName(bName, static_cast<int>(sizeof(bName))) > 0 && bName[0] != '\0') {
        std::lock_guard<std::mutex> lock(g_dataMutex);
        g_buildName = bName;
    }
    BuildCatalogJsonIfNeeded();

    const int port = std::clamp(st.companionPort, 1024, 65535);
    st.companionPort = port;
    g_stopRequested.store(false);
    g_running.store(true);
    g_worker = std::thread(ServerThreadMain, port);
}

void Stop(VItchState& st) {
    g_auth.CancelPairing();
    g_auth.Disconnect();
    if (!g_running.load() && !g_worker.joinable()) {
        st.companionConnected = false;
        st.companionPairingActive = false;
        st.companionPairingCode.clear();
        st.companionPairingRemainingSec = 0;
        st.companionDeviceName.clear();
        return;
    }

    g_stopRequested.store(true);
    const SOCKET ls = g_listenSock.load();
    if (ls != INVALID_SOCKET) shutdown(ls, SD_BOTH);
    if (g_worker.joinable()) {
        g_worker.join();
    }
    g_running.store(false);
    st.companionConnected = false;
    st.companionPairingActive = false;
    st.companionPairingCode.clear();
    st.companionPairingRemainingSec = 0;
    st.companionDeviceName.clear();
}

void StopForUnload(VItchState& st) {
    // ViceHook unloadHandlerRegister must return in a few ms without waiting on locks or threads.
    g_stopRequested.store(true);
    const SOCKET ls = g_listenSock.load();
    if (ls != INVALID_SOCKET) shutdown(ls, SD_BOTH);
    if (g_worker.joinable()) {
        g_worker.detach();
    }
    g_running.store(false);
    st.companionConnected = false;
    st.companionPairingActive = false;
    st.companionPairingCode.clear();
    st.companionPairingRemainingSec = 0;
    st.companionDeviceName.clear();
}

bool IsRunning() noexcept {
    return g_running.load(std::memory_order_relaxed);
}

std::string BeginPairing(VItchState& st) {
    st.companionEnabled = true;
    if (!IsRunning()) {
        Start(st);
    }
    const std::string code = g_auth.BeginPairing(GetTickCount64());
    st.companionPairingActive = true;
    st.companionPairingCode = code;
    st.companionPairingRemainingSec = proto::kPairingTtlSeconds;

    std::string ip;
    {
        std::lock_guard<std::mutex> lock(g_dataMutex);
        if (g_localIp.empty() || g_localIp == "127.0.0.1") {
            g_localIp = DetectLocalLanIp();
        }
        ip = g_localIp;
    }
    st.companionLocalIp = ip;

    char msg[128];
    std::snprintf(msg, sizeof(msg), "VItch Phone Pair Code: %.3s %.3s (%s:%d)",
                  code.c_str(), code.c_str() + 3, ip.c_str(), st.companionPort);
    showNotification(msg);
    return code;
}

void DisconnectClient(VItchState& st) {
    g_auth.Disconnect();
    QueueSseFrame("disconnected", "{\"reason\":\"host\"}");
    st.companionConnected = false;
    st.companionDeviceName.clear();
    showNotification("VItch Phone: disconnected mobile device");
}

void TickCompanion(VItchState& st) {
    if (!g_running.load(std::memory_order_relaxed)) return;

    const ULONGLONG now = GetTickCount64();

    // Sync auth & LAN IP status at 4 Hz instead of every frame (zero per-frame mutex locks or string copies).
    if (now - g_lastAuthSyncMs >= 250ULL) {
        g_lastAuthSyncMs = now;
        const auto view = g_auth.GetView(now);
        g_lastAuthConnected = view.connected;
        st.companionPairingActive = view.pairingActive;
        st.companionPairingCode = view.pairingCode;
        st.companionPairingRemainingSec = view.pairingRemainingSec;
        st.companionConnected = view.connected;
        st.companionDeviceName = view.deviceName;
        if (st.companionLocalIp.empty() || st.companionLocalIp == "127.0.0.1") {
            std::lock_guard<std::mutex> lock(g_dataMutex);
            st.companionLocalIp = g_localIp;
        }
    }

    // Lock-free fast path: only acquire g_dataMutex when toasts or actions were actually queued.
    if (g_hasPendingToasts.exchange(false, std::memory_order_acq_rel)) {
        std::vector<std::string> toasts;
        {
            std::lock_guard<std::mutex> lock(g_dataMutex);
            if (!g_pendingGameToasts.empty()) toasts.swap(g_pendingGameToasts);
        }
        for (const auto& t : toasts) showNotification(t.c_str());
    }

    if (g_hasPendingActions.exchange(false, std::memory_order_acq_rel)) {
        std::vector<CompanionActionReq> acts;
        {
            std::lock_guard<std::mutex> lock(g_dataMutex);
            if (!g_pendingActions.empty()) acts.swap(g_pendingActions);
        }
        for (const auto& a : acts) DispatchActionToScript(st, a);
    }

    // Check pending companion screenshot completion
    if (st.companionScreenshotId > 0) {
        const int cs = captureScreenState(st.companionScreenshotId);
        if (cs == 1) {
            const std::string fn = st.companionScreenshotFile;
            st.companionScreenshotId = 0;
            QueueSseFrame("screenshot_ready", "{\"name\":\"" + proto::JsonEscape(fn) + "\"}");
            QueueSseFrame("toast", "{\"message\":\"Photo saved to Gallery\"}");
        } else if (cs < 0) {
            st.companionScreenshotId = 0;
            QueueSseFrame("toast", "{\"message\":\"Screenshot capture failed\"}");
        }
    }

    // Refresh cached /api/catalog JSON automatically if dynamic catalogues finished loading.
    if (catalog::CatalogVersion() != g_catalogBuiltVersion) {
        BuildCatalogJsonIfNeeded();
    }

    // Live camera viewfinder preview — throttled to <= 1 FPS to avoid DX12 GPU swapchain readback stutters
    if (g_previewCaptureId > 0) {
        const int ps = captureScreenState(g_previewCaptureId);
        if (ps != 0) {
            g_previewCaptureId = 0;
            if (ps == 1) {
                const auto dir = ResolveScreenshotsDir();
                const auto tmpPath = dir / "_vitch_live_preview.tmp.png";
                const auto finalPath = dir / "_vitch_live_preview.png";
                MoveFileExW(tmpPath.c_str(), finalPath.c_str(), MOVEFILE_REPLACE_EXISTING);
            }
        }
    }
    if (g_previewCaptureId == 0 && st.companionScreenshotId == 0 &&
        g_previewRequested.load(std::memory_order_relaxed) &&
        (now - g_lastPreviewCaptureMs >= 1000ULL)) {
        g_previewRequested.store(false);
        g_lastPreviewCaptureMs = now;
        const auto tmpPath = (ResolveScreenshotsDir() / "_vitch_live_preview.tmp.png").string();
        const int pid = captureScreen(tmpPath.c_str(), FALSE);
        if (pid > 0) g_previewCaptureId = pid;
    }

    // Only build game/phone snapshots while a mobile device is connected or recently active (zero idle work!)
    const bool hasActiveClient = g_lastAuthConnected &&
        (g_sseClientCount.load(std::memory_order_relaxed) > 0 || (now - g_lastClientActivityMs.load() < 10000ULL));
    if (!hasActiveClient) return;

    const bool wantNow = g_needImmediateSnapshot.exchange(false);
    if (wantNow || (now - g_lastSnapshotBuildMs >= 750ULL)) {
        const bool deepComms = (now - g_lastCommsRefreshMs >= 8000ULL);
        g_lastSnapshotBuildMs = now;
        if (deepComms) g_lastCommsRefreshMs = now;
        safety::RunGuarded(ModuleId::Media, "companion-snapshot", [&] {
            BuildSnapshotOnScriptThread(st, deepComms);
        });
    }
}

}  // namespace vitch::companion
