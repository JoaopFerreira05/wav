#pragma once
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <vector>

namespace img {

// Probabilidade adaptativa de um bit
struct BitModel {
    uint16_t fast = 1 << 15, slow = 1 << 15;
    inline uint32_t p() const { return ((uint32_t)fast + slow) >> 5; }   // média em 12 bits (0..4095)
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

// O inverso do RangeEncoder: cada função daqui desfaz a função com o nome parecido de lá.
class RangeDecoder {
    uint32_t range = 0xFFFFFFFFu;   // tamanho do intervalo: igual ao do codificador em cada passo
    uint32_t code = 0;              // posição do número dentro do intervalo (0 <= code < range)
    const uint8_t* p;               // próximo byte a ler
    const uint8_t* end;             // fim dos dados

    // Depois do fim devolve zeros, para um ficheiro cortado nunca ler fora da memória.
    inline uint8_t next() { return p < end ? *p++ : 0; }

    // Quando o intervalo fica pequeno, multiplica-se por 256 e entra mais um byte do ficheiro.
    // O codificador faz o mesmo exatamente nos mesmos momentos (lá, o shiftLow escreve um byte).
    inline void normalize() {
        while (range < (1u << 24)) { range <<= 8; code = (code << 8) | next(); }
    }

    // Decide o bit: o número está no pedaço do 0 ou no do 1?
    inline int split(uint32_t bound) {
        if (code < bound) { range = bound; return 0; }
        code -= bound;
        range -= bound;
        return 1;
    }

public:
    RangeDecoder(const uint8_t* begin, const uint8_t* end_) : p(begin), end(end_) {
        next();     // o 1.º byte escrito pelo codificador é só a 'cache' inicial (não tem informação)
        for (int i = 0; i < 4; i++) code = (code << 8) | next();
    }

    // Inverso de encode(): bit com probabilidade adaptativa.
    inline int decode(BitModel& m) {
        uint32_t pr = m.p();
        pr += (pr == 0);                            // mesma proteção contra probabilidade 0
        int bit = split((range >> 12) * pr);
        m.update(bit);                              // o modelo aprende com o bit que saiu
        normalize();
        return bit;
    }

    // Inverso de encodeP(): a probabilidade vem de fora (usado no modo de paleta).
    inline int decodeP(uint32_t p0) {
        int bit = split((range >> 12) * p0);
        normalize();
        return bit;
    }

    // Inverso de encodeDirect(): nbits equiprováveis, lidos em grupos de até 16.
    // O intervalo é dividido em 2^k fatias iguais; a divisão diz em que fatia estamos.
    inline uint32_t decodeDirect(int nbits) {
        uint32_t v = 0;
        while (nbits > 0) {
            int k = nbits > 16 ? 16 : nbits;
            nbits -= k;
            range >>= k;
            uint32_t part = code / range;
            if (part >= (1u << k)) part = (1u << k) - 1;    // só acontece com dados corrompidos
            code -= part * range;
            v = (v << k) | part;
            normalize();
        }
        return v;
    }
};

}
