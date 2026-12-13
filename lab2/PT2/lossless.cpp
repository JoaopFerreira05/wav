#include "include/lossless.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <stdexcept>

#include "include/indexcoder.hpp"
#include "include/rangecoder.hpp"

namespace img {
namespace {

const uint8_t MAGIC[4] = {'I', 'C', 'L', '1'};
const int NQ = 48;       // contextos de "energia"
const int MAXNB = 18;    // máximo de bits de |erro|
const int NTEX = 256;    // padrões de textura para a correção da predict
const int NBQ = 12;      // níveis de energia para a correção da predict

inline int bitlen(uint32_t v) { return v ? 32 - __builtin_clz(v) : 0; }

inline int quantEnergy(uint32_t d) {
    if (d < 2) return (int)d;
    int l = 31 - __builtin_clz(d);
    int q = 2 * l + ((d >> (l - 1)) & 1);
    return q < NQ ? q : NQ - 1;
}

struct Tables {
    uint32_t div[65];
    uint32_t rec[130];
    Tables() {
        div[0] = 0;
        for (int i = 1; i <= 64; i++) div[i] = (1u << 24) / i;
        rec[0] = 0;
        for (int i = 1; i < 130; i++) rec[i] = (1u << 16) / i;
    }
};
const Tables T;

inline uint32_t err2weight(uint32_t x, uint32_t maxw) {
    int shift = bitlen(x + 1) - 1 - 5;
    if (shift < 0) shift = 0;
    return 4 + ((maxw * T.div[(x >> shift) + 1]) >> shift);
}

// Transformadas de cor
const int NCT = 5;
inline void ctFwd(int t, int R, int G, int B, int& p0, int& p1, int& p2) {
    switch (t) {
        default: p0 = R; p1 = G; p2 = B; break;
        case 1: p0 = G; p1 = R - G; p2 = B - G; break;
        case 2: { int co = R - B; int tt = B + (co >> 1); int cg = G - tt; p0 = tt + (cg >> 1); p1 = co; p2 = cg; break; }
        case 3: p0 = (R + 2 * G + B) >> 2; p1 = R - G; p2 = B - G; break;
        case 4: p0 = G; p1 = R - G; p2 = B - ((R + G) >> 1); break;
    }
}

// Inverso de ctFwd: as mesmas contas mas pela ordem contrária
inline void ctInv(int t, int p0, int p1, int p2, int& R, int& G, int& B) {
    switch (t) {
        default: R = p0; G = p1; B = p2; break;
        case 1: G = p0; R = p1 + G; B = p2 + G; break;
        case 2: { int tt = p0 - (p2 >> 1); G = p2 + tt; B = tt - (p1 >> 1); R = B + p1; break; }
        case 3: G = p0 - ((p1 + p2) >> 2); R = p1 + G; B = p2 + G; break;
        case 4: G = p0; R = p1 + G; B = p2 + ((R + G) >> 1); break;
    }
}

// Menor e maior valor possível para cada plano depois da transformada
void ctBounds(int t, const int n[3], int lo[3], int hi[3]) {
    int r = n[0] - 1, g = n[1] - 1, b = n[2] - 1;
    switch (t) {
        default: lo[0] = lo[1] = lo[2] = 0; hi[0] = r; hi[1] = g; hi[2] = b; break;
        case 1: lo[0] = 0; hi[0] = g; lo[1] = -g; hi[1] = r; lo[2] = -g; hi[2] = b; break;
        case 2: lo[0] = 0; hi[0] = std::max(r, std::max(g, b)); lo[1] = -b; hi[1] = r;
                lo[2] = -std::max(r, b); hi[2] = g; break;
        case 3: lo[0] = 0; hi[0] = (r + 2 * g + b) >> 2; lo[1] = -g; hi[1] = r; lo[2] = -g; hi[2] = b; break;
        case 4: lo[0] = 0; hi[0] = g; lo[1] = -g; hi[1] = r; lo[2] = -((r + g) >> 1); hi[2] = b; break;
    }
}

// Estado de um plano 
struct Plane {
    int w = 0, lo = 0, hi = 0;
    std::vector<int32_t> vbuf, ebuf, tbuf;
    std::vector<uint32_t> sbuf;
    int32_t *r0, *r1, *r2;          // píxeis da linha atual, a de cima e da seguinte
    int32_t *e0, *e1;               // erro gravado no ficheiro
    int32_t *t0, *t1;               // erro da previsão antes da correção
    uint32_t *s0, *s1;              // erro de cada um dos 4 predicts
    BitModel U[NQ][MAXNB + 1];
    BitModel M1[NQ][MAXNB + 1];
    BitModel M2[MAXNB + 1][2];
    BitModel S[9];
    int32_t bsum[NTEX * NBQ];
    uint8_t bcnt[NTEX * NBQ];

    void init(int width, int lo_, int hi_) {
        w = width; lo = lo_; hi = hi_;
        int stride = w + 4;
        vbuf.assign(3 * stride, 0); ebuf.assign(2 * stride, 0); tbuf.assign(2 * stride, 0);
        sbuf.assign(2 * stride * 4, 0);
        r0 = &vbuf[2]; r1 = r0 + stride; r2 = r1 + stride;
        e0 = &ebuf[2]; e1 = e0 + stride;
        t0 = &tbuf[2]; t1 = t0 + stride;
        s0 = &sbuf[8]; s1 = s0 + stride * 4;
        std::memset(bsum, 0, sizeof bsum);
        std::memset(bcnt, 0, sizeof bcnt);
    }
    void nextRow() {
        int32_t* t = r2; r2 = r1; r1 = r0; r0 = t;
        std::swap(e0, e1); std::swap(t0, t1); std::swap(s0, s1);
    }
};

// O coração do codec, partilhado pelos dois "lados":
// -Coder<true>  = codificador
// -Coder<false> = descodificador
template <bool ENC>
struct Coder {
    RangeEncoder* re = nullptr;
    RangeDecoder* rd = nullptr;
    const LosslessParams& prm;
    explicit Coder(const LosslessParams& p) : prm(p) {}

    inline int bit(BitModel& m, int b) {
        if constexpr (ENC) { re->encode(m, b); return b; }
        else return rd->decode(m);
    }
    inline uint32_t direct(uint32_t v, int n) {
        if (n <= 0) return 0;
        if constexpr (ENC) { re->encodeDirect(v, n); return v; }
        else return rd->decodeDirect(n);
    }

    inline int codeResidual(Plane& P, int c, int sctx, int e) {
        uint32_t a = ENC ? (uint32_t)std::abs(e) : 0;
        int nb = ENC ? bitlen(a) : 0;
        int i = 0;
        BitModel* u = P.U[c];
        while (i < MAXNB && bit(u[i], nb > i)) i++;     // ao descodificar conta quantos 1 aparecem
        nb = i;
        if (nb == 0) return 0;
        int neg = bit(P.S[sctx], e < 0);
        uint32_t v = 1;
        if (nb >= 2) {
            int b1 = bit(P.M1[c][nb], (a >> (nb - 2)) & 1);
            v = 2 | b1;
            if (nb >= 3) {
                int b2 = bit(P.M2[nb][b1], (a >> (nb - 3)) & 1);
                v = (v << 1) | b2;
                if (nb > 3) v = (v << (nb - 3)) | direct(a & ((1u << (nb - 3)) - 1), nb - 3);
            }
        }
        return neg ? -(int)v : (int)v;
    }

    void codeRow(Plane& P, bool firstRow, const int32_t* xe) {
        const int w = P.w;
        int32_t *r0 = P.r0, *r1 = P.r1, *r2 = P.r2, *e0 = P.e0, *e1 = P.e1, *t0 = P.t0, *t1 = P.t1;
        uint32_t *s0 = P.s0, *s1 = P.s1;
        if (!firstRow) {
            r0[-1] = r0[-2] = r1[0];
            r1[-1] = r1[-2] = r1[0];
            r1[w] = r1[w + 1] = r1[w - 1];
            r2[-1] = r2[0]; r2[w] = r2[w + 1] = r2[w - 1];
        } else {
            r0[-1] = r0[-2] = 0;
            r1[-1] = r1[-2] = r1[0] = r1[1] = 0;
            r2[-1] = r2[0] = r2[1] = 0;
        }
        e0[-1] = e0[-2] = 0; e1[-1] = e1[-2] = 0; e1[w] = e1[w + 1] = 0;
        t0[-1] = 0; t1[-1] = 0; t1[w] = 0;
        for (int k = 0; k < 4; k++) { s0[-4 + k] = s0[-8 + k] = 0; s1[-4 + k] = 0; s1[4 * w + k] = 0; }

        const int pm = prm.predictor;
        const int nd = prm.nearDelta;
        for (int x = 0; x < w; x++) {
            // Vizinhos já conhecidos (pontos cardeais), X = píxel atual:
            //            NN  NNE
            //        NW  N   NE
            //    WW  W   X
            const int W = r0[x - 1], WW = r0[x - 2], N = r1[x], NW = r1[x - 1], NE = r1[x + 1],
                      NN = r2[x], NNE = r2[x + 1];
            int pred8;
            int p[4] = {0, 0, 0, 0};
            if (pm == 2) {
                const int tW = t0[x - 1], tN = t1[x], tNW = t1[x - 1], tNE = t1[x + 1];
                p[0] = (W + NE - N) * 8;
                p[1] = N * 8 - (((tW + tN + tNE) * prm.c1) >> 5);
                p[2] = W * 8 - (((tW + tN + tNW) * prm.c2) >> 5);
                p[3] = N * 8 - ((tNW * prm.c3a + tN * prm.c3b + tNE * prm.c3c + (NN - N) * 8 * prm.c3d +
                                 (NW - W) * 8 * prm.c3e) >> 5);
                uint32_t wt[4], sum = 0;
                const uint32_t *sn = s1 + 4 * x, *sw = s0 + 4 * x - 4;
                for (int k = 0; k < 4; k++) {
                    uint32_t s = sn[k] + sw[k] + sn[k - 4] + sn[k + 4] + sw[k - 4] + sn[k];
                    wt[k] = err2weight(s, (uint32_t)prm.wb[k]);
                    sum += wt[k];
                }
                int sh = bitlen(sum) - 5;
                if (sh < 0) sh = 0;
                int64_t acc = 0;
                sum = 0;
                for (int k = 0; k < 4; k++) { wt[k] >>= sh; sum += wt[k]; acc += (int64_t)wt[k] * p[k]; }
                acc += (sum >> 1) - 1;
                pred8 = (int)((acc * (int64_t)T.div[sum]) >> 24);
                if (prm.clampMode == 1) {
                    if (((tN ^ tW) | (tN ^ tNW)) <= 0) {
                        int mx = std::max(W, std::max(N, NE)) * 8, mn = std::min(W, std::min(N, NE)) * 8;
                        pred8 = std::max(mn, std::min(mx, pred8));
                    }
                } else if (prm.clampMode == 2) {
                    int mx = std::max(W, std::max(N, NE)) * 8, mn = std::min(W, std::min(N, NE)) * 8;
                    pred8 = std::max(mn, std::min(mx, pred8));
                }
            } else if (pm == 0) {
                int mx = std::max(W, N), mn = std::min(W, N);
                pred8 = (NW >= mx ? mn : NW <= mn ? mx : W + N - NW) * 8;
            } else {
                int dh0 = std::abs(W - WW) + std::abs(N - NW) + std::abs(N - NE);
                int dv0 = std::abs(W - NW) + std::abs(N - NN) + std::abs(NE - NNE);
                int d = dv0 - dh0, pr;
                if (d > 80) pr = W * 8;
                else if (d < -80) pr = N * 8;
                else {
                    pr = (W + N) * 4 + (NE - NW) * 2;
                    if (d > 32) pr = (pr + W * 8) / 2;
                    else if (d > 8) pr = (3 * pr + W * 8) / 4;
                    else if (d < -32) pr = (pr + N * 8) / 2;
                    else if (d < -8) pr = (3 * pr + N * 8) / 4;
                }
                pred8 = pr;
            }
            int pred = (pred8 + 3) >> 3;

            const int aW = std::abs(e0[x - 1]), aN = std::abs(e1[x]), aNW = std::abs(e1[x - 1]),
                      aNE = std::abs(e1[x + 1]);
            const int dh = std::abs(W - WW) + std::abs(N - NW) + std::abs(N - NE);
            const int dv = std::abs(W - NW) + std::abs(N - NN) + std::abs(NE - NNE);
            uint32_t en = prm.eD * (dh + dv) + prm.eW * aW + prm.eN * aN + ((aNW + aNE) >> 1);
            if (xe) en += prm.eX * xe[x] * 2;
            const int c = quantEnergy(en);

            int bctx = 0;
            if (prm.bias) {
                int tex = (N > pred) | (W > pred) << 1 | (NW > pred) << 2 | (NE > pred) << 3 | (NN > pred) << 4 |
                          (WW > pred) << 5 | (2 * N - NN > pred) << 6 | (2 * W - WW > pred) << 7;
                int qb = c >> 2;
                if (qb >= NBQ) qb = NBQ - 1;
                bctx = tex + (qb << 8);
                int n = P.bcnt[bctx];
                pred += (int)(((int64_t)P.bsum[bctx] * T.rec[n]) >> 16);
            }
            if (pred < P.lo) pred = P.lo;
            if (pred > P.hi) pred = P.hi;

            int sctx = 0;
            if (prm.signCtx) {
                int sw = e0[x - 1] > 0 ? 1 : e0[x - 1] < 0 ? 2 : 0;
                int sn = e1[x] > 0 ? 1 : e1[x] < 0 ? 2 : 0;
                sctx = sw * 3 + sn;
            }

            int e = ENC ? r0[x] - pred : 0;
            if (ENC && nd) e = e >= 0 ? (e + nd) / (2 * nd + 1) : -((nd - e) / (2 * nd + 1));
            e = codeResidual(P, c, sctx, e);
            int val;
            if (nd) {
                val = pred + e * (2 * nd + 1);
                if (val < P.lo) val = P.lo;
                if (val > P.hi) val = P.hi;
                e = val - pred;
                r0[x] = val;
            } else {
                val = pred + e;                 // píxel recuperado
                if constexpr (!ENC) r0[x] = val;
            }
            e0[x] = e;
            if (prm.bias) {
                P.bsum[bctx] += e;
                if (++P.bcnt[bctx] == 128) { P.bcnt[bctx] = 64; P.bsum[bctx] /= 2; }
            }
            if (pm == 2) {
                int v8 = val * 8;
                t0[x] = pred8 - v8;
                uint32_t* s = s0 + 4 * x;
                for (int k = 0; k < 4; k++) s[k] = (uint32_t)std::abs(p[k] - v8);
            }
            if (firstRow) {     // não há linha de cima por issdo finge-se que é igual ao píxel da esquerda
                r1[x + 1] = r1[x + 2] = val;
                r2[x + 1] = r2[x + 2] = val;
            }
        }
    }
};

struct Layout {
    int ctrans = 0;                             // transformada de cor (0..4)
    bool packed[3] = {false, false, false};     // canal compactado?
    int n[3] = {0, 0, 0};                       // quantos valores diferentes pode ter cada canal
    std::vector<uint16_t> fwd[3];               // valor original -> índice (codificador)
    std::vector<uint16_t> inv[3];               // índice -> valor original (descodificador)
};

void fetchRow(const Image& im, const Layout& L, int y, int32_t* dst[3]) {
    const int w = im.w;
    size_t base = (size_t)y * w * im.nch;
    if (im.nch == 1) {
        int32_t* d = dst[0];
        if (L.packed[0]) { const uint16_t* f = L.fwd[0].data(); for (int x = 0; x < w; x++) d[x] = f[im.get(base + x)]; }
        else if (im.bytesPerSample == 1) { const uint8_t* s = &im.pix[base]; for (int x = 0; x < w; x++) d[x] = s[x]; }
        else for (int x = 0; x < w; x++) d[x] = im.get(base + x);
        return;
    }
    for (int x = 0; x < w; x++) {
        int v[3];
        for (int k = 0; k < 3; k++) { v[k] = im.get(base + 3 * x + k); if (L.packed[k]) v[k] = L.fwd[k][v[k]]; }
        ctFwd(L.ctrans, v[0], v[1], v[2], dst[0][x], dst[1][x], dst[2][x]);
    }
}

// Inverso de fetchRow
void storeRow(Image& im, const Layout& L, int y, const int32_t* const src[3]) {
    const int w = im.w;
    const size_t base = (size_t)y * w * im.nch;
    auto put = [&](size_t i, int k, int v) {
        v = std::max(0, std::min(v, L.n[k] - 1));
        im.set(i, L.packed[k] ? L.inv[k][v] : v);
    };
    if (im.nch == 1) {
        for (int x = 0; x < w; x++) put(base + x, 0, src[0][x]);
        return;
    }
    for (int x = 0; x < w; x++) {
        int v[3];
        ctInv(L.ctrans, src[0][x], src[1][x], src[2][x], v[0], v[1], v[2]);
        for (int k = 0; k < 3; k++) put(base + 3 * x + k, k, v[k]);
    }
}

double estimateCost(const Image& im, const Layout& L) {
    const int w = im.w, np = im.nch;
    std::vector<int32_t> buf((size_t)2 * np * w);
    int32_t *a[3], *b[3];
    for (int k = 0; k < np; k++) { a[k] = &buf[(size_t)k * w]; b[k] = &buf[(size_t)(np + k) * w]; }
    int pairs = std::min(im.h / 2, 48);
    if (pairs < 1) return 0;
    std::vector<uint32_t> hist((size_t)np * 20, 0);
    for (int i = 0; i < pairs; i++) {
        int y = (int)((int64_t)i * (im.h - 1) / pairs);
        fetchRow(im, L, y, a);
        fetchRow(im, L, y + 1, b);
        for (int k = 0; k < np; k++) {
            const int32_t *p = a[k], *c = b[k];
            uint32_t* h = &hist[(size_t)k * 20];
            for (int x = 1; x < w; x++) {
                int W = c[x - 1], N = p[x], NW = p[x - 1];
                int mx = std::max(W, N), mn = std::min(W, N);
                int pr = NW >= mx ? mn : NW <= mn ? mx : W + N - NW;
                h[bitlen((uint32_t)std::abs(c[x] - pr))]++;
            }
        }
    }
    double bits = 0;
    for (int k = 0; k < np; k++) {
        const uint32_t* h = &hist[(size_t)k * 20];
        double tot = 0;
        for (int i = 0; i < 20; i++) tot += h[i];
        if (tot == 0) continue;
        for (int i = 0; i < 20; i++)
            if (h[i]) bits += h[i] * (__builtin_log2(tot / h[i]) + (i > 0 ? i : 0));
    }
    return bits;
}

struct ByteWriter {
    std::vector<uint8_t>& o;
    void u8(uint32_t v) { o.push_back((uint8_t)v); }
    void u16(uint32_t v) { u8(v >> 8); u8(v); }
    void u32(uint32_t v) { u16(v >> 16); u16(v); }
    void bytes(const uint8_t* p, size_t n) { o.insert(o.end(), p, p + n); }
};

// Inverso do ByteWriter
struct ByteReader {
    const uint8_t* p;
    const uint8_t* end;
    void need(size_t n) const {
        if ((size_t)(end - p) < n) throw std::runtime_error("ficheiro comprimido truncado");
    }
    uint32_t u8() { need(1); return *p++; }
    uint32_t u16() { uint32_t hi = u8(); return hi << 8 | u8(); }
    uint32_t u32() { uint32_t hi = u16(); return hi << 16 | u16(); }
};

const int PALMAX = 1024;

inline uint64_t pixelKey(const Image& im, size_t i) {
    if (im.nch == 1) return (uint64_t)im.get(i);
    return (uint64_t)im.get(3 * i) << 32 | (uint64_t)im.get(3 * i + 1) << 16 | (uint64_t)im.get(3 * i + 2);
}

struct ColorSet {
    static const int SZ = 4096;
    uint64_t key[SZ];
    int16_t id[SZ];
    int count = 0;
    ColorSet() { for (int i = 0; i < SZ; i++) id[i] = -1; }
    static inline uint32_t slot(uint64_t k) { return (uint32_t)((k * 0x9E3779B97F4A7C15ull) >> 52); }
    inline int insert(uint64_t k) {
        uint32_t s = slot(k);
        while (id[s] >= 0) { if (key[s] == k) return id[s]; s = (s + 1) & (SZ - 1); }
        if (count >= PALMAX) return -1;
        key[s] = k; id[s] = (int16_t)count;
        return count++;
    }
    inline int find(uint64_t k) const {
        uint32_t s = slot(k);
        while (id[s] >= 0) { if (key[s] == k) return id[s]; s = (s + 1) & (SZ - 1); }
        return -1;
    }
};

inline int lumaOf(const Image& im, uint64_t k) {
    if (im.nch == 1) return (int)k;
    return 2 * (int)(k >> 32) + 5 * (int)((k >> 16) & 0xFFFF) + (int)(k & 0xFFFF);
}

void fillContextColors(const Image& im, const std::vector<uint64_t>& pal, IndexImage& ii) {
    int mx = 1;
    for (uint64_t k : pal) {
        if (im.nch == 1) mx = std::max(mx, (int)k);
        else mx = std::max(mx, std::max((int)(k >> 32), std::max((int)((k >> 16) & 0xFFFF), (int)(k & 0xFFFF))));
    }
    ii.rgb.resize(3 * pal.size());
    for (size_t i = 0; i < pal.size(); i++) {
        int c[3];
        if (im.nch == 1) c[0] = c[1] = c[2] = (int)pal[i];
        else { c[0] = (int)(pal[i] >> 32); c[1] = (int)((pal[i] >> 16) & 0xFFFF); c[2] = (int)(pal[i] & 0xFFFF); }
        for (int k = 0; k < 3; k++) ii.rgb[3 * i + k] = (uint8_t)((int64_t)c[k] * 255 / mx);
    }
}

bool buildIndexImage(const Image& im, IndexImage& ii, std::vector<uint64_t>& pal) {
    ColorSet* cs = new ColorSet();
    size_t n = (size_t)im.w * im.h;
    bool ok = true;
    uint64_t last = ~0ull;
    for (size_t i = 0; i < n; i++) {
        uint64_t k = pixelKey(im, i);
        if (k == last) continue;
        last = k;
        if (cs->insert(k) < 0) { ok = false; break; }
    }
    if (ok) {
        pal.assign(cs->count, 0);
        for (int s = 0; s < ColorSet::SZ; s++) if (cs->id[s] >= 0) pal[cs->id[s]] = cs->key[s];
        std::sort(pal.begin(), pal.end(), [&](uint64_t a, uint64_t b) {
            int la = lumaOf(im, a), lb = lumaOf(im, b);
            return la != lb ? la < lb : a < b;
        });
        std::vector<uint16_t> remap(cs->count);
        for (size_t i = 0; i < pal.size(); i++) remap[cs->find(pal[i])] = (uint16_t)i;
        ii.w = im.w; ii.h = im.h; ii.K = (int)pal.size();
        ii.idx.resize(n);
        last = ~0ull;
        uint16_t li = 0;
        for (size_t i = 0; i < n; i++) {
            uint64_t k = pixelKey(im, i);
            if (k != last) { last = k; li = remap[cs->find(k)]; }
            ii.idx[i] = li;
        }
        fillContextColors(im, pal, ii);
    }
    delete cs;
    return ok;
}

}

std::vector<uint8_t> losslessStore(const std::vector<uint8_t>& file) {
    std::vector<uint8_t> out;
    out.reserve(file.size() + 5);
    out.insert(out.end(), MAGIC, MAGIC + 4);
    out.push_back(255);
    out.insert(out.end(), file.begin(), file.end());
    return out;
}

bool losslessIsIndexable(const Image& im) {
    ColorSet* cs = new ColorSet();
    size_t n = (size_t)im.w * im.h;
    bool ok = true;
    uint64_t last = ~0ull;
    for (size_t i = 0; i < n && ok; i++) {
        uint64_t k = pixelKey(im, i);
        if (k == last) continue;
        last = k;
        ok = cs->insert(k) >= 0;
    }
    int cnt = cs->count;
    delete cs;
    LosslessParams def;
    return ok && cnt <= (im.nch == 3 ? PALMAX : def.grayIndexMax);
}

std::vector<uint8_t> losslessEncode(const Image& im, const LosslessParams& prm) {
    std::vector<uint8_t> out;
    out.reserve(im.pix.size() / 2 + 1024);
    ByteWriter bw{out};
    bw.bytes(MAGIC, 4);
    bw.u8((int)im.fmt); bw.u8(im.nch); bw.u8(im.bytesPerSample); bw.u8(im.bigEndian);
    bw.u32(im.w); bw.u32(im.h); bw.u16(im.maxval);
    bw.u16((uint32_t)im.header.size()); bw.bytes((const uint8_t*)im.header.data(), im.header.size());
    bw.u32((uint32_t)im.trailer.size()); bw.bytes(im.trailer.data(), im.trailer.size());

    const int np = im.nch, w = im.w, h = im.h;
    const int nd = prm.nearDelta;
    if (prm.indexMode != 0 && nd == 0) {
        IndexImage ii;
        std::vector<uint64_t> pal;
        if (buildIndexImage(im, ii, pal) &&
            (prm.indexMode == 1 || ii.K <= (np == 3 ? PALMAX : prm.grayIndexMax))) {
            bw.u8(2);
            bw.u16(ii.K);
            for (uint64_t k : pal)
                for (int c = np - 1; c >= 0; c--) {
                    uint32_t v = (uint32_t)(k >> (16 * c)) & 0xFFFF;
                    if (im.bytesPerSample == 2) bw.u16(v); else bw.u8(v);
                }
            RangeEncoder re(out);
            indexEncode(re, ii);
            re.finish();
            return out;
        }
    }
    bw.u8(1);
    Layout L;
    std::vector<uint32_t> hist[3];
    const int depthVals = 1 << im.depthBits();
    for (int k = 0; k < np; k++) hist[k].assign(depthVals, 0);
    {
        size_t n = im.samples();
        if (np == 1) {
            if (im.bytesPerSample == 1) for (size_t i = 0; i < n; i++) hist[0][im.pix[i]]++;
            else for (size_t i = 0; i < n; i++) hist[0][im.get(i)]++;
        } else
            for (size_t i = 0; i < n; i += 3) { hist[0][im.get(i)]++; hist[1][im.get(i + 1)]++; hist[2][im.get(i + 2)]++; }
    }
    int maxUsed[3] = {0, 0, 0}, used[3] = {0, 0, 0};
    for (int k = 0; k < np; k++)
        for (int v = 0; v < depthVals; v++)
            if (hist[k][v]) { maxUsed[k] = v; used[k]++; }
    auto setPack = [&](bool on) {
        for (int k = 0; k < np; k++) {
            bool p = on && used[k] <= maxUsed[k];
            L.packed[k] = p;
            L.n[k] = p ? used[k] : maxUsed[k] + 1;
            if (p && L.fwd[k].empty()) {
                L.fwd[k].assign(depthVals, 0);
                int idx = 0;
                for (int v = 0; v < depthVals; v++) { L.fwd[k][v] = (uint16_t)idx; if (hist[k][v]) idx++; }
            }
        }
    };
    bool canPack = false;
    for (int k = 0; k < np; k++) canPack |= used[k] <= maxUsed[k];
    if (nd) canPack = false;
    int bestPack = 0, bestCt = 0;
    {
        double best = -1;
        for (int pk = 0; pk <= (canPack ? 1 : 0); pk++) {
            if (prm.pack >= 0 && pk != (prm.pack && canPack)) continue;
            setPack(pk);
            for (int ct = 0; ct < (np == 3 ? NCT : 1); ct++) {
                if (np == 3 && prm.ctrans >= 0 && ct != prm.ctrans) continue;
                if (nd && ct > 1) continue;
                L.ctrans = ct;
                double c = estimateCost(im, L);
                if (pk) for (int k = 0; k < np; k++) if (L.packed[k]) c += 0.05 * maxUsed[k] + 64;
                if (best < 0 || c < best) { best = c; bestPack = pk; bestCt = ct; }
            }
        }
    }
    setPack(bestPack);
    L.ctrans = bestCt;
    for (int k = 0; k < 3; k++) { std::vector<uint32_t>().swap(hist[k]); }

    bw.u8(L.ctrans);
    bw.u8(prm.predictor | (prm.bias ? 4 : 0) | (prm.xplane ? 8 : 0));
    bw.u16(nd);
    for (int k = 0; k < np; k++) { bw.u8(L.packed[k]); bw.u16(maxUsed[k]); }

    RangeEncoder re(out);
    for (int k = 0; k < np; k++)
        if (L.packed[k]) {
            BitModel m[2];
            int prev = 1;
            for (int v = 0; v < maxUsed[k]; v++) {
                int isUsed = L.fwd[k][v + 1] != L.fwd[k][v];
                re.encode(m[prev], isUsed);
                prev = isUsed;
            }
        }

    int n3[3] = {L.n[0], L.n[1], L.n[2]}, lo[3] = {0, 0, 0}, hi[3] = {L.n[0] - 1, 0, 0};
    if (np == 3) ctBounds(L.ctrans, n3, lo, hi);
    std::vector<Plane> planes(np);
    for (int k = 0; k < np; k++) planes[k].init(w, lo[k], hi[k]);
    std::vector<int32_t> xe(np == 3 ? w : 0);
    Coder<true> cod(prm);
    cod.re = &re;
    std::vector<int32_t> gOrig;
    for (int y = 0; y < h; y++) {
        int32_t* rows[3] = {planes[0].r0, np == 3 ? planes[1].r0 : nullptr, np == 3 ? planes[2].r0 : nullptr};
        fetchRow(im, L, y, rows);
        if (nd && L.ctrans == 1) gOrig.assign(planes[0].r0, planes[0].r0 + w);
        for (int k = 0; k < np; k++) {
            if (k == 1 && nd && L.ctrans == 1) {
                const int32_t* g = planes[0].r0;
                int32_t *a = planes[1].r0, *b = planes[2].r0;
                for (int i = 0; i < w; i++) { int d = gOrig[i] - g[i]; a[i] += d; b[i] += d; }
            }
            const int32_t* x = nullptr;
            if (k > 0 && prm.xplane) {
                const int32_t* a = planes[0].e0;
                if (k == 1) for (int i = 0; i < w; i++) xe[i] = std::abs(a[i]);
                else { const int32_t* b = planes[1].e0; for (int i = 0; i < w; i++) xe[i] = (std::abs(a[i]) + std::abs(b[i]) + 1) >> 1; }
                x = xe.data();
            }
            cod.codeRow(planes[k], y == 0, x);
        }
        for (int k = 0; k < np; k++) planes[k].nextRow();
    }
    re.finish();
    return out;
}

// Lê os campos pela mesma ordem em que o losslessEncode os escreveu:
//
//   "ICL1" | formato | canais | bytes/amostra | big-endian | largura | altura | maxval
//          | cabeçalho original | bytes a seguir aos píxeis | modo | dados do modo

Image losslessDecode(const std::vector<uint8_t>& data) {
    ByteReader br{data.data(), data.data() + data.size()};
    br.need(4);
    if (std::memcmp(br.p, MAGIC, 4) != 0) throw std::runtime_error("não é um ficheiro comprimido por este codec (ICL1)");
    br.p += 4;

    Image im;
    const uint32_t fmt = br.u8();
    if (fmt == 255) {       // losslessStore: o ficheiro original está guardado sem compressão
        im.fmt = Format::RAW;
        im.pix.assign(br.p, br.end);
        return im;
    }

    // --- cabeçalho
    const uint32_t nch = br.u8(), bps = br.u8(), be = br.u8();
    const uint32_t iw = br.u32(), ih = br.u32();
    if (fmt > 2 || (nch != 1 && nch != 3) || (bps != 1 && bps != 2) || iw == 0 || ih == 0 ||
        iw > 100000000u || ih > 100000000u || (uint64_t)iw * ih > (1ull << 33))
        throw std::runtime_error("cabeçalho do ficheiro comprimido inválido");
    im.fmt = (Format)fmt;
    im.nch = (int)nch; im.bytesPerSample = (int)bps; im.bigEndian = be != 0;
    im.w = (int)iw; im.h = (int)ih;
    im.maxval = (int)br.u16();
    const size_t headerLen = br.u16();
    br.need(headerLen);
    im.header.assign((const char*)br.p, headerLen);
    br.p += headerLen;
    const size_t trailerLen = br.u32();
    br.need(trailerLen);
    im.trailer.assign(br.p, br.p + trailerLen);
    br.p += trailerLen;

    const uint32_t mode = br.u8();

    // --- modo 2: paleta de cores.
    if (mode == 2) {
        IndexImage ii;
        ii.w = im.w; ii.h = im.h; ii.K = (int)br.u16();
        if (ii.K < 1 || ii.K > PALMAX) throw std::runtime_error("paleta inválida");
        std::vector<uint64_t> pal(ii.K);
        for (uint64_t& k : pal)     // cada cor fica num inteiro: R << 32 | G << 16 | B
            for (int c = 0; c < im.nch; c++) k = k << 16 | (im.bytesPerSample == 2 ? br.u16() : br.u8());
        fillContextColors(im, pal, ii);
        RangeDecoder rd(br.p, br.end);
        indexDecode(rd, ii);
        im.alloc();
        const size_t n = (size_t)im.w * im.h;
        for (size_t i = 0; i < n; i++) {
            const uint64_t k = pal[ii.idx[i]];
            if (im.nch == 1) { im.set(i, (int)k); continue; }
            im.set(3 * i, (int)(k >> 32));
            im.set(3 * i + 1, (int)((k >> 16) & 0xFFFF));
            im.set(3 * i + 2, (int)(k & 0xFFFF));
        }
        return im;
    }
    if (mode != 1) throw std::runtime_error("modo de codificação desconhecido");

    // --- modo 1: predictivo + codificação de entropia
    Layout L;
    L.ctrans = (int)br.u8();
    const uint32_t flags = br.u8();
    LosslessParams prm;     // os restantes parâmetros são fixos: valem o mesmo nos dois lados
    prm.predictor = flags & 3;
    prm.bias = flags & 4;
    prm.xplane = flags & 8;
    prm.nearDelta = (int)br.u16();      // sempre 0 sem perdas; outro valor = ficheiro corrompido
    if (L.ctrans >= NCT || prm.predictor > 2 || prm.nearDelta != 0) throw std::runtime_error("cabeçalho do ficheiro comprimido inválido");
    const int np = im.nch, w = im.w, h = im.h;
    int maxUsed[3] = {0, 0, 0};
    for (int k = 0; k < np; k++) { L.packed[k] = br.u8() != 0; maxUsed[k] = (int)br.u16(); }

    RangeDecoder rd(br.p, br.end);
    for (int k = 0; k < np; k++) {
        if (!L.packed[k]) { L.n[k] = maxUsed[k] + 1; continue; }
        BitModel m[2];
        int prev = 1;
        for (int v = 0; v < maxUsed[k]; v++) {
            const int isUsed = rd.decode(m[prev]);
            if (isUsed) L.inv[k].push_back((uint16_t)v);
            prev = isUsed;
        }
        L.inv[k].push_back((uint16_t)maxUsed[k]);
        L.n[k] = (int)L.inv[k].size();
    }

    int lo[3] = {0, 0, 0}, hi[3] = {L.n[0] - 1, 0, 0};
    if (np == 3) ctBounds(L.ctrans, L.n, lo, hi);
    im.alloc();
    std::vector<Plane> planes(np);
    for (int k = 0; k < np; k++) planes[k].init(w, lo[k], hi[k]);
    std::vector<int32_t> xe(np == 3 ? w : 0);
    Coder<false> cod(prm);
    cod.rd = &rd;
    for (int y = 0; y < h; y++) {
        for (int k = 0; k < np; k++) {
            const int32_t* x = nullptr;
            if (k > 0 && prm.xplane) {      // erros dos planos que já foram lidos nesta linha
                const int32_t* a = planes[0].e0;
                if (k == 1) for (int i = 0; i < w; i++) xe[i] = std::abs(a[i]);
                else { const int32_t* b = planes[1].e0; for (int i = 0; i < w; i++) xe[i] = (std::abs(a[i]) + std::abs(b[i]) + 1) >> 1; }
                x = xe.data();
            }
            cod.codeRow(planes[k], y == 0, x);
        }
        // só com os 3 planos prontos é que se consegue voltar ao R, G, B
        const int32_t* rows[3] = {planes[0].r0, np == 3 ? planes[1].r0 : nullptr, np == 3 ? planes[2].r0 : nullptr};
        storeRow(im, L, y, rows);
        for (int k = 0; k < np; k++) planes[k].nextRow();
    }
    return im;
}

}
