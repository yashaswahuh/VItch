#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <string>

#include "companion_protocol.hpp"
#include "qr_mini.hpp"

using namespace vitch::companion::proto;

#define CHECK(expr)                                                                         \
    do {                                                                                    \
        if (!(expr)) {                                                                      \
            std::cerr << "CHECK FAILED at line " << __LINE__ << ": " << #expr << "\n";      \
            return 1;                                                                       \
        }                                                                                   \
    } while (0)

int main() {
    // 1. JSON escaping
    CHECK(JsonEscape("hello \"world\"\nline2\\end") == "hello \\\"world\\\"\\nline2\\\\end");
    CHECK(JsonEscape(std::string(1, '\x07')) == "\\u0007");

    // 2. JSON field extraction (including quoted keys inside string values!)
    const std::string sample = R"({"kind":"weather","sub":"set_time","str":"Hi \"b\":false \"i\":999 \"there\"","i":18,"f":30.5,"b":true,"x":-123.45})";
    CHECK(ExtractJsonString(sample, "kind") == "weather");
    CHECK(ExtractJsonString(sample, "sub") == "set_time");
    CHECK(ExtractJsonString(sample, "str") == "Hi \"b\":false \"i\":999 \"there\"");
    int64_t iv = 0;
    CHECK(ExtractJsonInt64(sample, "i", iv) && iv == 18);
    double fv = 0.0, xv = 0.0;
    CHECK(ExtractJsonDouble(sample, "f", fv) && fv > 30.4 && fv < 30.6);
    CHECK(ExtractJsonDouble(sample, "x", xv) && xv < -123.4 && xv > -123.5);
    bool bv = false;
    CHECK(ExtractJsonBool(sample, "b", bv) && bv);

    // 2b. Save backup JSON line parsing & v0.4.5 nudge/paint payloads
    const std::string backupLine = R"({"id":"2026-12-29_1800","time":"2026-12-29 18:00","label":"auto"})";
    CHECK(ExtractJsonString(backupLine, "id") == "2026-12-29_1800");
    const std::string nudgePayload = R"({"kind":"spooner","sub":"nudge_pos","x":-0.25,"y":0.5,"z":1.25})";
    double nx = 0.0, ny = 0.0, nz = 0.0;
    CHECK(ExtractJsonString(nudgePayload, "kind") == "spooner");
    CHECK(ExtractJsonDouble(nudgePayload, "x", nx) && nx < -0.24 && nx > -0.26);
    CHECK(ExtractJsonDouble(nudgePayload, "y", ny) && ny > 0.49 && ny < 0.51);
    CHECK(ExtractJsonDouble(nudgePayload, "z", nz) && nz > 1.24 && nz < 1.26);
    const std::string paintPayload = R"({"kind":"vehicle","sub":"paint_rgb","i":3,"x":16727666})";
    int64_t slot = 0; double rgb = 0.0;
    CHECK(ExtractJsonInt64(paintPayload, "i", slot) && slot == 3);
    CHECK(ExtractJsonDouble(paintPayload, "x", rgb) && static_cast<uint32_t>(rgb) == 0xFF3E72u);

    // 3. Query string extraction & URL decode
    CHECK(ExtractQueryParam("/api/gallery/file?name=VItch_shot_01.png&foo=1", "name") == "VItch_shot_01.png");
    CHECK(ExtractQueryParam("/api/messages/thread?id=de4c1007", "id") == "de4c1007");
    CHECK(UrlDecode("Hello%20World+42%21") == "Hello World 42!");

    // 4. Safe PNG filename validation (path traversal prevention)
    CHECK(IsSafePngFilename("VItch_phone_00123_01.png"));
    CHECK(IsSafePngFilename("shot-1.PNG"));
    CHECK(!IsSafePngFilename("../secret.png"));
    CHECK(!IsSafePngFilename("..\\secret.png"));
    CHECK(!IsSafePngFilename("sub/shot.png"));
    CHECK(!IsSafePngFilename("shot.exe"));
    CHECK(!IsSafePngFilename(".png"));
    CHECK(!IsSafePngFilename("a..b.png"));

    // 5. PairingManager: CSPRNG OTP, formatting tolerance, single-use, bearer check, TTL, lockout
    PairingManager pm;
    uint64_t t = 10000;

    // Pairing inactive rejects cleanly
    {
        auto r = pm.TryPair("123456", "Pixel", t);
        CHECK(!r.ok && r.httpStatus == 403);
    }

    // Generate 6-digit OTP
    const std::string code1 = pm.BeginPairing(t);
    CHECK(code1.size() == 6);
    for (char c : code1) CHECK(c >= '0' && c <= '9');

    // Wrong code decrements attempts
    {
        std::string wrong = code1;
        wrong[0] = (wrong[0] == '0') ? '1' : '0';
        auto r = pm.TryPair(wrong, "Pixel", t + 1000);
        CHECK(!r.ok && r.httpStatus == 401 && r.attemptsLeft == kMaxPairingAttempts - 1);
    }

    // Valid code with space/dash formatting succeeds and consumes OTP
    {
        const std::string formatted = code1.substr(0, 3) + "-" + code1.substr(3, 3);
        auto r = pm.TryPair(formatted, "Pixel 9 Pro", t + 2000);
        CHECK(r.ok && r.httpStatus == 200 && r.token.size() == 64 && r.deviceName == "Pixel 9 Pro");

        // Replaying the same OTP fails (single-use)
        auto replay = pm.TryPair(code1, "Attacker", t + 2500);
        CHECK(!replay.ok && replay.httpStatus == 403);

        // Bearer verification works & rejects tampered token
        CHECK(pm.VerifyBearer("Bearer " + r.token));
        CHECK(!pm.VerifyBearer("Bearer " + r.token.substr(0, 63) + "z"));
        CHECK(!pm.VerifyBearer("Basic " + r.token));
        CHECK(!pm.VerifyBearer(""));

        // Disconnect revokes immediately
        pm.Disconnect();
        CHECK(!pm.VerifyBearer("Bearer " + r.token));
    }

    // TTL expiration
    {
        const std::string code2 = pm.BeginPairing(t);
        auto expired = pm.TryPair(code2, "Pixel", t + static_cast<uint64_t>(kPairingTtlSeconds) * 1000ULL + 1ULL);
        CHECK(!expired.ok && expired.httpStatus == 401);
        CHECK(!pm.GetView(t + 200000ULL).pairingActive);
    }

    // 5-attempt brute-force lockout invalidates OTP
    {
        const std::string code3 = pm.BeginPairing(t);
        std::string bad = code3;
        bad[5] = (bad[5] == '9') ? '0' : '9';
        for (int i = 0; i < kMaxPairingAttempts - 1; ++i) {
            auto r = pm.TryPair(bad, "Bot", t + 100);
            CHECK(!r.ok && r.httpStatus == 401);
        }
        auto locked = pm.TryPair(bad, "Bot", t + 200);
        CHECK(!locked.ok && locked.httpStatus == 429 && locked.attemptsLeft == 0);
        // Even correct code now fails because OTP was invalidated
        auto afterLock = pm.TryPair(code3, "User", t + 300);
        CHECK(!afterLock.ok && afterLock.httpStatus == 403);
    }

    // 6. QR Code Version 3-L encoder (finder, timing, dark module, bounds)
    {
        std::array<uint8_t, vitch::qr::kSize * vitch::qr::kSize> mod{};
        CHECK(vitch::qr::EncodeV3L("vitch://192.168.1.42:47620/482910", mod));
        // Top-left finder corners + center
        CHECK(mod[0] == 1 && mod[6] == 1 && mod[3 * vitch::qr::kSize + 3] == 1);
        // Dark module at (21, 8)
        CHECK(mod[21 * vitch::qr::kSize + 8] == 1);
        // Timing pattern on row 6
        CHECK(mod[6 * vitch::qr::kSize + 8] == 1 && mod[6 * vitch::qr::kSize + 9] == 0);
        // Rejects empty or oversized (>53B)
        CHECK(!vitch::qr::EncodeV3L("", mod));
        CHECK(!vitch::qr::EncodeV3L(std::string(60, 'a'), mod));
    }

    std::cout << "ALL VITCH COMPANION PROTOCOL TESTS PASSED!\n";
    return 0;
}
