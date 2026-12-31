#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <string_view>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <bcrypt.h>

namespace vitch::companion::proto {

inline constexpr int kPairingTtlSeconds = 120;
inline constexpr int kMaxPairingAttempts = 5;

inline std::string JsonEscape(std::string_view in) {
    std::string out;
    out.reserve(in.size() + 8);
    for (unsigned char c : in) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b";  break;
            case '\f': out += "\\f";  break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            case '\t': out += "\\t";  break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(c));
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(c));
                }
                break;
        }
    }
    return out;
}

inline bool ConstantTimeEquals(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size() || a.empty()) return false;
    unsigned char diff = 0;
    for (size_t i = 0; i < a.size(); ++i) {
        diff |= static_cast<unsigned char>(a[i] ^ b[i]);
    }
    return diff == 0;
}

inline bool IsSafePngFilename(std::string_view name) noexcept {
    if (name.size() < 5 || name.size() > 128) return false;
    if (name.find("..") != std::string_view::npos) return false;
    // Require .png suffix (case-insensitive)
    const size_t n = name.size();
    auto lc = [](char c) noexcept -> char {
        return (c >= 'A' && c <= 'Z') ? static_cast<char>(c + 32) : c;
    };
    if (name[n - 4] != '.' || lc(name[n - 3]) != 'p' || lc(name[n - 2]) != 'n' || lc(name[n - 1]) != 'g') {
        return false;
    }
    for (char c : name) {
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                        (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.';
        if (!ok) return false;
    }
    return true;
}

inline std::string SanitizeDeviceName(std::string_view raw) {
    std::string out;
    out.reserve(std::min<size_t>(raw.size(), 48));
    for (unsigned char c : raw) {
        if (out.size() >= 48) break;
        if (c >= 0x20 && c <= 0x7E && c != '"' && c != '\\') {
            out.push_back(static_cast<char>(c));
        }
    }
    if (out.empty()) out = "Android Phone";
    return out;
}

inline bool FindJsonKeyPos(std::string_view json, std::string_view key, size_t& colonPos) {
    // Walk JSON tokens respecting quoted strings & escapes so values like "str":"\"b\":true"
    // can never be mistaken for an object key.
    size_t i = 0;
    const size_t n = json.size();
    while (i < n) {
        if (json[i] == '"') {
            const size_t strStart = i + 1;
            ++i;
            while (i < n) {
                if (json[i] == '\\' && i + 1 < n) {
                    i += 2;
                    continue;
                }
                if (json[i] == '"') break;
                ++i;
            }
            if (i >= n) return false;
            const std::string_view tok = json.substr(strStart, i - strStart);
            ++i;  // skip closing quote

            size_t after = i;
            while (after < n && (json[after] == ' ' || json[after] == '\t' || json[after] == '\r' || json[after] == '\n')) {
                ++after;
            }
            if (after < n && json[after] == ':') {
                if (tok == key) {
                    colonPos = after;
                    return true;
                }
                i = after + 1;
                continue;
            }
            continue;
        }
        ++i;
    }
    return false;
}

inline std::string ExtractJsonString(std::string_view json, std::string_view key) {
    size_t colon = 0;
    if (!FindJsonKeyPos(json, key, colon)) return {};
    size_t pos = colon + 1;
    while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t' || json[pos] == '\r' || json[pos] == '\n')) {
        ++pos;
    }
    if (pos >= json.size() || json[pos] != '"') return {};
    ++pos;
    std::string out;
    while (pos < json.size()) {
        const char c = json[pos++];
        if (c == '\\' && pos < json.size()) {
            const char esc = json[pos++];
            switch (esc) {
                case '"':  out.push_back('"');  break;
                case '\\': out.push_back('\\'); break;
                case '/':  out.push_back('/');  break;
                case 'n':  out.push_back('\n'); break;
                case 'r':  out.push_back('\r'); break;
                case 't':  out.push_back('\t'); break;
                default:   out.push_back(esc);  break;
            }
        } else if (c == '"') {
            break;
        } else {
            out.push_back(c);
        }
    }
    return out;
}

inline bool ExtractJsonInt64(std::string_view json, std::string_view key, int64_t& out) {
    size_t colon = 0;
    if (!FindJsonKeyPos(json, key, colon)) return false;
    size_t pos = colon + 1;
    while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t' || json[pos] == '\r' || json[pos] == '\n')) {
        ++pos;
    }
    if (pos >= json.size()) return false;
    std::string tmp(json.substr(pos, std::min<size_t>(32, json.size() - pos)));
    char* end = nullptr;
    const long long val = std::strtoll(tmp.c_str(), &end, 10);
    if (end == tmp.c_str()) return false;
    out = static_cast<int64_t>(val);
    return true;
}

inline bool ExtractJsonDouble(std::string_view json, std::string_view key, double& out) {
    size_t colon = 0;
    if (!FindJsonKeyPos(json, key, colon)) return false;
    size_t pos = colon + 1;
    while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t' || json[pos] == '\r' || json[pos] == '\n')) {
        ++pos;
    }
    if (pos >= json.size()) return false;
    std::string tmp(json.substr(pos, std::min<size_t>(48, json.size() - pos)));
    char* end = nullptr;
    const double val = std::strtod(tmp.c_str(), &end);
    if (end == tmp.c_str()) return false;
    out = val;
    return true;
}

inline bool ExtractJsonBool(std::string_view json, std::string_view key, bool& out) {
    size_t colon = 0;
    if (!FindJsonKeyPos(json, key, colon)) return false;
    size_t pos = colon + 1;
    while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t' || json[pos] == '\r' || json[pos] == '\n')) {
        ++pos;
    }
    if (json.substr(pos, 4) == "true") {
        out = true;
        return true;
    }
    if (json.substr(pos, 5) == "false") {
        out = false;
        return true;
    }
    return false;
}

inline std::string UrlDecode(std::string_view in) {
    std::string out;
    out.reserve(in.size());
    auto hexVal = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
        if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
        return -1;
    };
    for (size_t i = 0; i < in.size(); ++i) {
        if (in[i] == '%' && i + 2 < in.size()) {
            const int hi = hexVal(in[i + 1]);
            const int lo = hexVal(in[i + 2]);
            if (hi >= 0 && lo >= 0) {
                out.push_back(static_cast<char>((hi << 4) | lo));
                i += 2;
                continue;
            }
        }
        out.push_back(in[i] == '+' ? ' ' : in[i]);
    }
    return out;
}

inline std::string ExtractQueryParam(std::string_view target, std::string_view key) {
    const size_t q = target.find('?');
    if (q == std::string_view::npos) return {};
    std::string_view qs = target.substr(q + 1);
    while (!qs.empty()) {
        const size_t amp = qs.find('&');
        const std::string_view pair = (amp == std::string_view::npos) ? qs : qs.substr(0, amp);
        const size_t eq = pair.find('=');
        if (eq != std::string_view::npos && pair.substr(0, eq) == key) {
            return UrlDecode(pair.substr(eq + 1));
        }
        if (amp == std::string_view::npos) break;
        qs.remove_prefix(amp + 1);
    }
    return {};
}

inline bool FillRandomBytes(uint8_t* dst, size_t len) noexcept {
    return BCryptGenRandom(nullptr, dst, static_cast<ULONG>(len), BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0;
}

inline std::string GenerateSixDigitOtp() {
    uint32_t raw = 0;
    // Rejection sample to avoid modulo bias on 1,000,000.
    constexpr uint32_t kLimit = 4294000000u;
    do {
        if (!FillRandomBytes(reinterpret_cast<uint8_t*>(&raw), sizeof(raw))) {
            raw = static_cast<uint32_t>(GetTickCount64() ^ (GetCurrentProcessId() * 2654435761u));
            break;
        }
    } while (raw >= kLimit);

    char buf[8];
    std::snprintf(buf, sizeof(buf), "%06u", raw % 1000000u);
    return std::string(buf);
}

inline std::string GenerateBearerToken() {
    std::array<uint8_t, 32> bytes{};
    if (!FillRandomBytes(bytes.data(), bytes.size())) {
        const uint64_t seed = GetTickCount64() ^ (static_cast<uint64_t>(GetCurrentProcessId()) << 32);
        for (size_t i = 0; i < bytes.size(); ++i) {
            bytes[i] = static_cast<uint8_t>((seed >> ((i & 7) * 8)) ^ (i * 0x5Au));
        }
    }
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.resize(64);
    for (size_t i = 0; i < bytes.size(); ++i) {
        out[i * 2]     = kHex[(bytes[i] >> 4) & 0xFu];
        out[i * 2 + 1] = kHex[bytes[i] & 0xFu];
    }
    return out;
}

struct PairOutcome {
    bool ok = false;
    int httpStatus = 401;
    int attemptsLeft = 0;
    std::string token;
    std::string deviceName;
    std::string error;
};

struct AuthStateView {
    bool pairingActive = false;
    std::string pairingCode;
    int pairingRemainingSec = 0;
    bool connected = false;
    std::string deviceName;
};

class PairingManager {
public:
    std::string BeginPairing(uint64_t nowMs) {
        std::lock_guard<std::mutex> lock(mu_);
        pairingCode_ = GenerateSixDigitOtp();
        pairingExpiryMs_ = nowMs + static_cast<uint64_t>(kPairingTtlSeconds) * 1000ULL;
        failedAttempts_ = 0;
        return pairingCode_;
    }

    void CancelPairing() {
        std::lock_guard<std::mutex> lock(mu_);
        pairingCode_.clear();
        pairingExpiryMs_ = 0;
        failedAttempts_ = 0;
    }

    PairOutcome TryPair(std::string_view codeRaw, std::string_view deviceNameRaw, uint64_t nowMs) {
        std::lock_guard<std::mutex> lock(mu_);
        PairOutcome res;

        // Strip spaces/hyphens so "482-917" and "482 917" both work cleanly.
        std::string code;
        code.reserve(codeRaw.size());
        for (char c : codeRaw) {
            if (c >= '0' && c <= '9') code.push_back(c);
        }

        if (pairingCode_.empty()) {
            res.httpStatus = 403;
            res.error = "Pairing mode is not active in-game";
            return res;
        }
        if (nowMs >= pairingExpiryMs_) {
            pairingCode_.clear();
            pairingExpiryMs_ = 0;
            failedAttempts_ = 0;
            res.httpStatus = 401;
            res.error = "Pairing code expired — generate a new code in-game";
            return res;
        }
        if (!ConstantTimeEquals(code, pairingCode_)) {
            ++failedAttempts_;
            if (failedAttempts_ >= kMaxPairingAttempts) {
                pairingCode_.clear();
                pairingExpiryMs_ = 0;
                failedAttempts_ = 0;
                res.httpStatus = 429;
                res.attemptsLeft = 0;
                res.error = "Too many invalid attempts — generate a new code in-game";
            } else {
                res.httpStatus = 401;
                res.attemptsLeft = kMaxPairingAttempts - failedAttempts_;
                res.error = "Incorrect pairing code";
            }
            return res;
        }

        // Valid single-use code: consume immediately and mint session token.
        pairingCode_.clear();
        pairingExpiryMs_ = 0;
        failedAttempts_ = 0;
        sessionToken_ = GenerateBearerToken();
        deviceName_ = SanitizeDeviceName(deviceNameRaw);

        res.ok = true;
        res.httpStatus = 200;
        res.token = sessionToken_;
        res.deviceName = deviceName_;
        return res;
    }

    bool VerifyBearer(std::string_view authHeader) const {
        std::lock_guard<std::mutex> lock(mu_);
        if (sessionToken_.empty()) return false;
        constexpr std::string_view kPrefix = "Bearer ";
        if (authHeader.size() <= kPrefix.size()) return false;
        if (_strnicmp(authHeader.data(), kPrefix.data(), kPrefix.size()) != 0) return false;
        std::string_view tok = authHeader.substr(kPrefix.size());
        while (!tok.empty() && (tok.back() == ' ' || tok.back() == '\r' || tok.back() == '\n')) {
            tok.remove_suffix(1);
        }
        return ConstantTimeEquals(tok, sessionToken_);
    }

    void Disconnect() {
        std::lock_guard<std::mutex> lock(mu_);
        sessionToken_.clear();
        deviceName_.clear();
    }

    AuthStateView GetView(uint64_t nowMs) {
        std::lock_guard<std::mutex> lock(mu_);
        AuthStateView v;
        if (!pairingCode_.empty()) {
            if (nowMs >= pairingExpiryMs_) {
                pairingCode_.clear();
                pairingExpiryMs_ = 0;
                failedAttempts_ = 0;
            } else {
                v.pairingActive = true;
                v.pairingCode = pairingCode_;
                v.pairingRemainingSec = static_cast<int>((pairingExpiryMs_ - nowMs + 999ULL) / 1000ULL);
            }
        }
        v.connected = !sessionToken_.empty();
        v.deviceName = deviceName_;
        return v;
    }

private:
    mutable std::mutex mu_;
    std::string pairingCode_;
    uint64_t pairingExpiryMs_ = 0;
    int failedAttempts_ = 0;
    std::string sessionToken_;
    std::string deviceName_;
};

}  // namespace vitch::companion::proto
