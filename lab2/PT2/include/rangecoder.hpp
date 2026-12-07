#pragma once
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <vector>

namespace img {

struct BitModel {
    uint16_t fast = 1 << 15, slow = 1 << 15;
    inline uint32_t p() const { return ((uint32_t)fast + slow) >> 5; }
    inline void update(int bit) {
        if (bit) { fast -= fast >> 4; slow -= slow >> 7; }
        else     { fast += (65535 - fast) >> 4; slow += (65535 - slow) >> 7; }
    }
};

class RangeEncoder {
    uint64_t low = 0;
    uint32_t range = 0xFFFFFFFFu;
    uint8_t cache = 0;
    uint64_t cacheSize = 1;
    std::vector<uint8_t>& out;

    inline void shiftLow() {
        if ((uint32_t)low < 0xFF000000u || (low >> 32) != 0) {
            uint8_t carry = (uint8_t)(low >> 32);
            uint8_t c = cache;
            do { out.push_back((uint8_t)(c + carry)); c = 0xFF; } while (--cacheSize);
            cache = (uint8_t)(low >> 24);
        }
        cacheSize++;
        low = (low & 0x00FFFFFFu) << 8;
    }

public:
    explicit RangeEncoder(std::vector<uint8_t>& o) : out(o) {}

    inline void encode(BitModel& m, int bit) {
        uint32_t p = m.p();
        p += (p == 0);
        uint32_t bound = (range >> 12) * p;
        if (!bit) range = bound;
        else { low += bound; range -= bound; }
        m.update(bit);
        while (range < (1u << 24)) { range <<= 8; shiftLow(); }
    }

    inline void encodeP(uint32_t p0, int bit) {
        uint32_t bound = (range >> 12) * p0;
        if (!bit) range = bound;
        else { low += bound; range -= bound; }
        while (range < (1u << 24)) { range <<= 8; shiftLow(); }
    }

    inline void encodeDirect(uint32_t v, int nbits) {
        while (nbits > 0) {
            int k = nbits > 16 ? 16 : nbits;
            nbits -= k;
            uint32_t part = (v >> nbits) & ((1u << k) - 1);
            range >>= k;
            low += (uint64_t)range * part;
            while (range < (1u << 24)) { range <<= 8; shiftLow(); }
        }
    }
    void finish() { for (int i = 0; i < 5; i++) shiftLow(); }
};

}
