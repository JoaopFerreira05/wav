#include "include/indexcoder.hpp"

#include <cstdlib>
#include <cstring>

#include "include/cm.hpp"

namespace img {
namespace {

const int NC = 8;           
const int NSEL = 3;         

inline uint32_t hmix(uint32_t h, uint32_t v) { return (h ^ (v + 0x9E3779B9u + (h << 6) + (h >> 2))) * 0x2C1B3C6Du; }

// ENC = true: codifica; ENC = false: descodifica
template <bool ENC>
struct IndexCoder {
    RangeEncoder* re = nullptr;     // só usado se ENC
    RangeDecoder* rd = nullptr;     // só usado se !ENC
    int nbits, nnib;
    uint32_t mask;
    std::vector<uint16_t> tab;
    std::vector<int32_t> wts;

    void init(int K, size_t pixels) {
        nbits = 1;
        while ((1 << nbits) < K) nbits++;
        nnib = (nbits + 3) / 4;
        size_t want = pixels * nnib;
        size_t sz = 1 << 10;
        while (sz < want && sz < (1u << 15)) sz <<= 1;
        mask = (uint32_t)sz - 1;
        tab.assign((size_t)NC * sz * 16, 0x8000);
        wts.assign((size_t)nbits * NSEL * NC, (int32_t)(0.3 * 65536));
    }

    // Codifica 'sym' ou, ao descodificar, ignora-o e devolve o símbolo lido.
    inline int code(const uint32_t* ch, int sel, int sym) {
        uint16_t* slot[NC];
        int st[NC];
        int val = 0;
        for (int b = nbits - 1; b >= 0; b--) {
            int posInNib = (nbits - 1 - b) & 3;
            if (posInNib == 0) {
                uint32_t pre = (uint32_t)val + ((uint32_t)(nbits - 1 - b) << 16) + 1;
                for (int i = 0; i < NC; i++) {
                    uint32_t h = hmix(ch[i], pre);
                    slot[i] = &tab[((size_t)i * (mask + 1) + ((h >> 8) & mask)) * 16];
                }
            }

            int node = (1 << posInNib) | (val & ((1 << posInNib) - 1));
            int32_t* w = &wts[((size_t)(nbits - 1 - b) * NSEL + sel) * NC];
            int64_t dot = 0;
            for (int i = 0; i < NC; i++) {
                st[i] = cm::tables().stretch[slot[i][node] >> 4];
                dot += (int64_t)w[i] * st[i];
            }
            int p1 = cm::squash((int)(dot >> 16));
            int bit;
            if constexpr (ENC) { bit = (sym >> b) & 1; re->encodeP(4096 - p1, bit); }
            else               { bit = rd->decodeP(4096 - p1); }
            // daqui para baixo: aprender com o bit (igual nos dois lados)
            int err = ((bit << 12) - p1) * 6;
            for (int i = 0; i < NC; i++) {
                w[i] += (st[i] * err + 0x2000) >> 14;
                uint16_t& t = slot[i][node];
                int cnt = t & 15, p = t >> 4;
                p += (((bit << 12) - p) * cm::tables().rate[cnt]) >> 16;
                if (p < 1) p = 1;
                if (p > 4095) p = 4095;
                if (cnt < 12) cnt++;
                t = (uint16_t)(p << 4 | cnt);
            }
            val = (val << 1) | bit;
        }
        return val;
    }

    void run(IndexImage& im) {
        const int w = im.w, h = im.h;
        init(im.K, (size_t)w * h);
        const uint8_t* pal = im.rgb.data();
        std::vector<uint16_t> pad((size_t)(w + 4) * 3, 0);
        uint16_t* r0 = &pad[2];
        uint16_t* r1 = r0 + (w + 4);
        uint16_t* r2 = r1 + (w + 4);
        for (int y = 0; y < h; y++) {
            uint16_t* row = &im.idx[(size_t)y * w];
            if (y == 0) { for (int x = -2; x < w + 2; x++) r1[x] = r2[x] = 0; }
            else {
                r1[-1] = r1[-2] = r1[0]; r1[w] = r1[w + 1] = r1[w - 1];
                r2[-1] = r2[-2] = r2[0]; r2[w] = r2[w + 1] = r2[w - 1];
            }
            r0[-1] = r0[-2] = y ? r1[0] : 0;
            for (int x = 0; x < w; x++) {
                const uint32_t W = r0[x - 1], WW = r0[x - 2], N = r1[x], NW = r1[x - 1], NE = r1[x + 1],
                               NN = r2[x];
                const uint8_t *cW = pal + 3 * W, *cN = pal + 3 * N, *cNW = pal + 3 * NW, *cNE = pal + 3 * NE;
                uint32_t ch[NC];
                ch[0] = hmix(1, W);
                ch[1] = hmix(2, N);
                ch[2] = hmix(hmix(3, W), N);
                ch[3] = hmix(hmix(hmix(5, W), N), NE);
                ch[4] = hmix(hmix(7, W), WW);
                ch[5] = hmix(hmix(8, N), NN);
                {
                    uint32_t a = ((cW[0] + cN[0]) >> 5) | ((cW[1] + cN[1]) >> 5) << 4 | ((cW[2] + cN[2]) >> 5) << 8;
                    ch[6] = hmix(10, a);

                    uint32_t g = 0;
                    for (int k = 0; k < 3; k++) {
                        int v = cW[k] + cN[k] - cNW[k];
                        int mx = cW[k] > cN[k] ? cW[k] : cN[k], mn = cW[k] < cN[k] ? cW[k] : cN[k];
                        v = v < mn ? mn : v > mx ? mx : v;
                        v = (2 * v + cNE[k] + cW[k]) >> 2;
                        g |= (uint32_t)(v >> 3) << (5 * k);
                    }
                    ch[7] = hmix(11, g);
                }
                int sel = (W == N) + (W == N && N == NW);
                // Até aqui só se usaram píxeis já conhecidos (esquerda e linhas de cima).
                int s = code(ch, sel, ENC ? row[x] : 0);
                if constexpr (!ENC) row[x] = (uint16_t)(s < im.K ? s : im.K - 1);   // s >= K só com dados corrompidos
                r0[x] = row[x];
            }
            uint16_t* t = r2; r2 = r1; r1 = r0; r0 = t;
        }
    }
};

}

void indexEncode(RangeEncoder& re, const IndexImage& im) {
    IndexCoder<true> c;
    c.re = &re;
    c.run(const_cast<IndexImage&>(im));     // ao codificar, run() não altera a imagem
}

void indexDecode(RangeDecoder& rd, IndexImage& im) {
    im.idx.assign((size_t)im.w * im.h, 0);
    IndexCoder<false> c;
    c.rd = &rd;
    c.run(im);
}

}
