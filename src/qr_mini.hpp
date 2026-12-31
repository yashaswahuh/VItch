#pragma once

#include <array>
#include <cstdint>
#include <string>

namespace vitch::qr {

// Minimal zero-dependency ISO/IEC 18004 QR Code Version 3-L (29x29, Byte mode, up to 53 bytes).
constexpr int kSize = 29;

inline uint8_t GfMul(uint8_t a, uint8_t b) noexcept {
    uint8_t p = 0;
    for (int i = 0; i < 8; ++i) {
        if (b & 1u) p ^= a;
        const bool hi = (a & 0x80u) != 0;
        a <<= 1;
        if (hi) a ^= 0x1Du;  // x^8 + x^4 + x^3 + x^2 + 1 (0x11D)
        b >>= 1;
    }
    return p;
}

inline bool EncodeV3L(const std::string& text, std::array<uint8_t, kSize * kSize>& out) noexcept {
    if (text.empty() || text.size() > 53) return false;
    out.fill(0);

    // 1. Build 55 data codewords: Mode(0100) + Len(8) + Bytes + Terminator(0000) + Pad bytes(0xEC, 0x11)
    constexpr int kDataCw = 55;
    constexpr int kEcCw = 15;
    uint8_t cw[kDataCw + kEcCw] = {};
    int bitPos = 0;
    auto pushBits = [&](uint32_t val, int count) {
        for (int i = count - 1; i >= 0; --i) {
            if ((val >> i) & 1u) {
                cw[bitPos >> 3] |= static_cast<uint8_t>(1u << (7 - (bitPos & 7)));
            }
            ++bitPos;
        }
    };
    pushBits(0x4u, 4);  // Byte mode
    pushBits(static_cast<uint32_t>(text.size()), 8);
    for (unsigned char c : text) pushBits(c, 8);
    const int remBits = kDataCw * 8 - bitPos;
    pushBits(0u, remBits < 4 ? remBits : 4);
    while ((bitPos & 7) != 0) pushBits(0u, 1);
    int byteIdx = bitPos >> 3;
    const uint8_t pad[2] = {0xECu, 0x11u};
    int padTurn = 0;
    while (byteIdx < kDataCw) {
        cw[byteIdx++] = pad[padTurn & 1];
        ++padTurn;
    }

    // 2. Compute 15 Reed-Solomon EC codewords in GF(256)
    uint8_t gen[kEcCw + 1] = {};
    gen[0] = 1;
    uint8_t root = 1;
    for (int i = 0; i < kEcCw; ++i) {
        for (int j = i + 1; j >= 1; --j) {
            gen[j] = static_cast<uint8_t>(gen[j] ^ GfMul(gen[j - 1], root));
        }
        root = GfMul(root, 2u);
    }
    uint8_t ec[kEcCw] = {};
    for (int i = 0; i < kDataCw; ++i) {
        const uint8_t factor = static_cast<uint8_t>(cw[i] ^ ec[0]);
        for (int j = 0; j < kEcCw - 1; ++j) {
            ec[j] = static_cast<uint8_t>(ec[j + 1] ^ GfMul(gen[j + 1], factor));
        }
        ec[kEcCw - 1] = GfMul(gen[kEcCw], factor);
    }
    for (int i = 0; i < kEcCw; ++i) cw[kDataCw + i] = ec[i];

    // 3. Place function patterns and track reserved modules
    std::array<uint8_t, kSize * kSize> isFunc{};
    auto setFunc = [&](int r, int c, bool dark) {
        if (r < 0 || r >= kSize || c < 0 || c >= kSize) return;
        out[r * kSize + c] = dark ? 1u : 0u;
        isFunc[r * kSize + c] = 1u;
    };
    auto drawFinder = [&](int top, int left) {
        for (int dr = -1; dr <= 7; ++dr) {
            for (int dc = -1; dc <= 7; ++dc) {
                const bool inBox = (dr >= 0 && dr <= 6 && dc >= 0 && dc <= 6);
                const bool dark = inBox && (dr == 0 || dr == 6 || dc == 0 || dc == 6 ||
                                            (dr >= 2 && dr <= 4 && dc >= 2 && dc <= 4));
                setFunc(top + dr, left + dc, dark);
            }
        }
    };
    drawFinder(0, 0);
    drawFinder(0, kSize - 7);
    drawFinder(kSize - 7, 0);

    // Alignment pattern at (22, 22) for Version 3
    for (int dr = -2; dr <= 2; ++dr) {
        for (int dc = -2; dc <= 2; ++dc) {
            const bool dark = (dr == -2 || dr == 2 || dc == -2 || dc == 2 || (dr == 0 && dc == 0));
            setFunc(22 + dr, 22 + dc, dark);
        }
    }

    // Timing patterns
    for (int i = 8; i < kSize - 8; ++i) {
        setFunc(6, i, (i & 1) == 0);
        setFunc(i, 6, (i & 1) == 0);
    }

    // Format info (ECC-L + Mask 0 = 0x77C4) + dark module at (21, 8)
    constexpr uint16_t kFmt = 0x77C4u;
    setFunc(kSize - 8, 8, true);
    for (int i = 0; i <= 5; ++i) setFunc(8, i, ((kFmt >> (14 - i)) & 1u) != 0);
    setFunc(8, 7, ((kFmt >> 8) & 1u) != 0);
    setFunc(8, 8, ((kFmt >> 7) & 1u) != 0);
    setFunc(7, 8, ((kFmt >> 6) & 1u) != 0);
    for (int i = 0; i <= 5; ++i) setFunc(5 - i, 8, ((kFmt >> (5 - i)) & 1u) != 0);

    for (int i = 0; i <= 6; ++i) setFunc(kSize - 1 - i, 8, ((kFmt >> (14 - i)) & 1u) != 0);
    for (int i = 0; i <= 7; ++i) setFunc(8, kSize - 8 + i, ((kFmt >> (7 - i)) & 1u) != 0);

    // 4. Zigzag data placement with Mask 0: (r + c) % 2 == 0
    int totalBit = 0;
    constexpr int kTotalBits = (kDataCw + kEcCw) * 8;
    bool upward = true;
    for (int right = kSize - 1; right >= 1; right -= 2) {
        if (right == 6) --right;  // Skip vertical timing column
        for (int step = 0; step < kSize; ++step) {
            const int r = upward ? (kSize - 1 - step) : step;
            for (int dx = 0; dx < 2; ++dx) {
                const int c = right - dx;
                if (isFunc[r * kSize + c]) continue;
                bool bit = false;
                if (totalBit < kTotalBits) {
                    bit = ((cw[totalBit >> 3] >> (7 - (totalBit & 7))) & 1u) != 0;
                    ++totalBit;
                }
                if (((r + c) & 1) == 0) bit = !bit;  // Mask 0
                out[r * kSize + c] = bit ? 1u : 0u;
            }
        }
        upward = !upward;
    }
    return true;
}

}  // namespace vitch::qr
