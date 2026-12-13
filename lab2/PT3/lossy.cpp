#include "lossy.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <stdexcept>

#include "include/cm.hpp"
#include "include/dwt.hpp"
#include "include/lossless.hpp"
#include "include/rangecoder.hpp"

namespace img {
namespace {

const uint8_t MAGIC[4] = {'I', 'C', 'Y', '1'};
const int NCQ = 20;          
const int MAXNB = 24;
const int LLMAX = 1 << 26;   // limite de segurança para só ser atingido com ficheiros corrompidos

inline int bitlen(uint32_t v) { return v ? 32 - __builtin_clz(v) : 0; }

struct Band {
    int x0, y0, w, h, level, orient;     
    float step;
};

std::vector<Band> makeBands(int w, int h, int levels) {
    std::vector<int> ws(levels + 1), hs(levels + 1);
    ws[0] = w; hs[0] = h;
    for (int l = 1; l <= levels; l++) { ws[l] = (ws[l - 1] + 1) / 2; hs[l] = (hs[l - 1] + 1) / 2; }
    std::vector<Band> b;
    b.push_back({0, 0, ws[levels], hs[levels], levels, 0, 0});
    for (int l = levels; l >= 1; l--) {
        int lw = ws[l], lh = hs[l], fw = ws[l - 1], fh = hs[l - 1];
        b.push_back({lw, 0, fw - lw, lh, l, 1, 0});
        b.push_back({0, lh, lw, fh - lh, l, 2, 0});
        b.push_back({lw, lh, fw - lw, fh - lh, l, 3, 0});
    }
    return b;
}

int autoLevels(int w, int h) {
    int m = std::min(w, h), l = 0;
    while (l < 5 && (m >> (l + 1)) >= 8) l++;
    return l;
}

void setSteps(std::vector<Band>& bands, int levels, double step) {
    std::vector<double> lg, hg;
    dwt::synthesisGains(levels, lg, hg);
    for (Band& b : bands) {
        double gx = (b.orient == 1 || b.orient == 3) ? hg[b.level] : lg[b.level];
        double gy = (b.orient == 2 || b.orient == 3) ? hg[b.level] : lg[b.level];
        if (levels == 0) gx = gy = 1;
        b.step = (float)(step / std::sqrt(gx * gy));
    }
}

const int NMIX = 4;           
const int NBIN = 4;           
const int SZA = NCQ * 3, SZB = 144, SZC = 8 * 8 * 3, SZD = 16 * 3;
const int NWSET = 3 * NBIN * 3;

struct Models {
    
    uint16_t A[3][NBIN][SZA], B[3][NBIN][SZB], C[3][NBIN][SZC], D[3][NBIN][SZD];
    int32_t W[NWSET][NMIX];
    BitModel U[3][NCQ][MAXNB + 1];  
    BitModel M1[3][MAXNB + 1];
    BitModel S[3][9];
    BitModel LLU[NCQ][MAXNB + 1], LLS, LLM[MAXNB + 1];
    Models() {
        auto fill = [](uint16_t* p, size_t n) { for (size_t i = 0; i < n; i++) p[i] = cm::COUNTER_INIT; };
        fill(&A[0][0][0], sizeof A / 2); fill(&B[0][0][0], sizeof B / 2);
        fill(&C[0][0][0], sizeof C / 2); fill(&D[0][0][0], sizeof D / 2);
        for (auto& ws : W) for (int32_t& x : ws) x = (int32_t)(0.3 * 65536);
    }
};

inline int quantCtx(uint32_t a) {
    if (a < 4) return (int)a;
    int l = 31 - __builtin_clz(a);
    int q = 2 * l + ((a >> (l - 1)) & 1);      
    return q < NCQ ? q : NCQ - 1;
}

// Coeficientes da wavelet. O mesmo código codifica (ENC = true) e descodifica (ENC = false)
template <bool ENC>
struct CoefCoder {
    RangeEncoder* re = nullptr;
    RangeDecoder* rd = nullptr;
    const LossyParams& prm;
    float lambda = 0.10f;
    int ctxMode = 1;
    double s1 = 0, n1 = 0, s2 = 0, n2 = 0;      
    explicit CoefCoder(const LossyParams& p) : prm(p) {}

    inline int bit(BitModel& m, int b) {
        if constexpr (ENC) { re->encode(m, b); return b; }
        else return rd->decode(m);
    }
    inline int mixBit(cm::Mix<NMIX>& m, int b) {
        if constexpr (ENC) re->encodeP(4096 - m.p1, b);
        else b = rd->decodeP(4096 - m.p1);
        m.update(b);
        return b;
    }
    inline uint32_t direct(uint32_t v, int n) {
        if (n <= 0) return 0;
        if constexpr (ENC) { re->encodeDirect(v, n); return v; }
        else return rd->decodeDirect(n);
    }
    
    inline uint32_t codeUInt(BitModel* u, BitModel* m1, uint32_t v) {
        int nb = ENC ? bitlen(v) : 0, i = 0;
        while (i < MAXNB && bit(u[i], nb > i)) i++;
        nb = i;
        if (nb <= 1) return (uint32_t)nb;
        int b1 = bit(m1[nb], (v >> (nb - 2)) & 1);
        uint32_t r = 2 | b1;
        if (nb > 2) r = (r << (nb - 2)) | direct(v & ((1u << (nb - 2)) - 1), nb - 2);
        return r;
    }

    
    // Banda LL (miniatura da imagem): previsão pelos vizinhos, como no codec sem perdas
    void codeLL(int32_t* q, int stride, const Band& b, Models& M) {
        const float inv = 1.0f / b.step;
        for (int y = 0; y < b.h; y++) {
            int32_t* r = q + (size_t)y * stride;
            const int32_t* p = y ? r - stride : nullptr;
            for (int x = 0; x < b.w; x++) {
                if constexpr (ENC) {
                    float f;
                    std::memcpy(&f, r + x, 4);
                    r[x] = (int32_t)std::lround(f * inv);
                }
                int W = x ? r[x - 1] : (p ? p[0] : 0), N = p ? p[x] : W, NW = (p && x) ? p[x - 1] : N;
                int mx = std::max(W, N), mn = std::min(W, N);
                int pred = NW >= mx ? mn : NW <= mn ? mx : W + N - NW;
                int c = quantCtx((uint32_t)(std::abs(W - NW) + std::abs(N - NW)));
                int e = ENC ? r[x] - pred : 0;
                uint32_t a = codeUInt(M.LLU[c], M.LLM, (uint32_t)std::abs(e));
                if (a) { int neg = bit(M.LLS, e < 0); e = neg ? -(int)a : (int)a; } else e = 0;
                if constexpr (!ENC) r[x] = std::max(-LLMAX, std::min(LLMAX, pred + e));
            }
        }
    }

    
    inline float magCost(uint32_t m, cm::Mix<NMIX>* mb, BitModel* u) {
        uint32_t v = m - 1;
        int nb = bitlen(v);
        float c = 1.0f;                                      
        for (int i = 0; i <= nb && i < MAXNB; i++) {
            int b = nb > i;
            if (i < NBIN - 1) c += mb[i + 1].cost(b);
            else { uint32_t p0 = u[i].p(); c += cm::tables().cost[b ? 4096 - p0 : p0 + (p0 == 0)]; }
        }
        if (nb >= 2) c += (float)(nb - 1);
        return c;
    }

    
    // Bandas de detalhe: quase tudo zeros.
    void codeBand(int32_t* q, int stride, const Band& b, const Band* parent, const Band* sib1, const Band* sib2,
                  Models& M, std::vector<int32_t>& pad) {
        if (b.w <= 0 || b.h <= 0) return;
        const int o = b.orient - 1;
        const int W4 = b.w + 4;
        pad.assign((size_t)3 * W4, 0);
        int32_t *a0 = &pad[2], *a1 = a0 + W4, *a2 = a1 + W4;        
        [[maybe_unused]] const float inv = 1.0f / b.step;
        const int lvl = b.level > 3 ? 2 : b.level > 1 ? 1 : 0;
        const bool single = ctxMode == 0;      
        for (int y = 0; y < b.h; y++) {
            int32_t* r = q + (size_t)(b.y0 + y) * stride + b.x0;
            const int32_t* pr = nullptr;
            int pw = 0;
            if (parent) {
                pr = q + (size_t)(parent->y0 + std::min(y >> 1, parent->h - 1)) * stride + parent->x0;
                pw = parent->w;
            }
            const int32_t* k1 = nullptr; const int32_t* k2 = nullptr;
            int k1w = 0, k2w = 0;
            if (sib1 && y < sib1->h) { k1 = q + (size_t)(sib1->y0 + y) * stride + sib1->x0; k1w = sib1->w; }
            if (sib2 && y < sib2->h) { k2 = q + (size_t)(sib2->y0 + y) * stride + sib2->x0; k2w = sib2->w; }
            const int32_t* prevSign = y ? r - stride : nullptr;
            for (int x = 0; x < b.w; x++) {
                const uint32_t W = a0[x - 1], WW = a0[x - 2], N = a1[x], NW = a1[x - 1], NE = a1[x + 1], NN = a2[x],
                               NNE = a2[x + 1], NEE = a1[x + 2];
                uint32_t P = 0, Cz = 0;
                if (pr) P = (uint32_t)std::abs(pr[std::min(x >> 1, pw - 1)]);
                if (k1 && x < k1w) Cz += (uint32_t)std::abs(k1[x]);
                if (k2 && x < k2w) Cz += (uint32_t)std::abs(k2[x]);
                
                uint32_t along, across, along2;
                if (b.orient == 1) { along = N; across = W; along2 = NN; }
                else if (b.orient == 2) { along = W; across = N; along2 = WW; }
                else { along = N; across = W; along2 = (NN + WW) >> 1; }
                const uint32_t s = 3 * along + 2 * across + NW + NE + along2 + 2 * P + Cz;
                const int c = quantCtx((s + 1) >> 1);
                const int zc = (W != 0) + (N != 0);
                
                const int iA = c * 3 + zc;
                int iB = (int)(std::min(W, 3u) * 36 + std::min(N, 3u) * 9 + std::min(NW, 2u) * 3 + std::min(NE, 2u));
                int iC = (std::min(quantCtx(P), 7) * 8 + std::min(quantCtx(Cz), 7)) * 3 + lvl;
                int iD = std::min(quantCtx(WW + NN + NNE + NEE + NW + NE), 15) * 3 + zc;
                if (single) iB = iC = iD = 0;
                cm::Mix<NMIX> mb[NBIN];
                auto prep = [&](int k) {
                    mb[k].t[0] = &M.A[o][k][iA]; mb[k].t[1] = &M.B[o][k][iB];
                    mb[k].t[2] = &M.C[o][k][iC]; mb[k].t[3] = &M.D[o][k][iD];
                    mb[k].w = M.W[(o * NBIN + k) * 3 + zc];
                    mb[k].predict();
                };
                prep(0);
                int v = 0;
                uint32_t a = 0;
                bool ready = false;
                
                if constexpr (ENC) {    //escolhe o nível com melhor compromisso erro (bits)
                    float f;
                    std::memcpy(&f, r + x, 4);
                    float t = std::fabs(f) * inv;
                    uint32_t k = (uint32_t)t;
                    float frac = t - (float)k;
                    if (frac > 0.5f || (k == 0 && frac > 0.35f)) {
                        for (int i = 1; i < NBIN; i++) prep(i);
                        ready = true;
                        float rLo = k == 0 ? mb[0].cost(0) : mb[0].cost(1) + magCost(k, mb, M.U[o][c]);
                        float rHi = mb[0].cost(1) + magCost(k + 1, mb, M.U[o][c]);
                        float jLo = frac * frac + lambda * rLo, jHi = (1 - frac) * (1 - frac) + lambda * rHi;
                        if (jHi < jLo) k++;
                    }
                    if (k) { if (k == 1) { s1 += t - 1; n1++; } else { s2 += t - k; n2++; } }
                    a = k;
                    v = f < 0 ? -(int)k : (int)k;
                    r[x] = v;
                }
                if (mixBit(mb[0], v != 0)) {
                    if (!ready) for (int i = 1; i < NBIN; i++) prep(i);
                    int sw = x ? (r[x - 1] > 0 ? 1 : r[x - 1] < 0 ? 2 : 0) : 0;
                    int sn = prevSign ? (prevSign[x] > 0 ? 1 : prevSign[x] < 0 ? 2 : 0) : 0;
                    int neg = bit(M.S[o][sw * 3 + sn], v < 0);
                    
                    uint32_t m = a - 1;
                    int nb = ENC ? bitlen(m) : 0, i = 0;
                    BitModel* u = M.U[o][c];
                    while (i < MAXNB) {
                        int bb = i < NBIN - 1 ? mixBit(mb[i + 1], nb > i) : bit(u[i], nb > i);
                        if (!bb) break;
                        i++;
                    }
                    nb = i;
                    uint32_t rr = (uint32_t)nb;
                    if (nb > 1) {
                        int b1 = bit(M.M1[o][nb], (m >> (nb - 2)) & 1);
                        rr = 2 | b1;
                        if (nb > 2) rr = (rr << (nb - 2)) | direct(m & ((1u << (nb - 2)) - 1), nb - 2);
                    }
                    a = rr + 1;
                    v = neg ? -(int)a : (int)a;
                }
                if constexpr (!ENC) r[x] = v;
                a0[x] = (int32_t)a;
            }
            int32_t* tr = a2; a2 = a1; a1 = a0; a0 = tr;
            a0[-1] = a0[-2] = 0;
            a1[b.w] = a1[b.w + 1] = 0; a2[b.w] = a2[b.w + 1] = 0;
        }
    }

    void codePlane(int32_t* q, int w, const std::vector<Band>& bands) {
        Models* M = new Models();
        std::vector<int32_t> pad;
        s1 = n1 = s2 = n2 = 0;
        codeLL(q, w, bands[0], *M);
        for (size_t i = 1; i < bands.size(); i++) {
            const Band& b = bands[i];
            const Band* parent = i >= 4 ? &bands[i - 3] : nullptr;
            const Band* sib1 = b.orient >= 2 ? &bands[i - (b.orient - 1)] : nullptr;     
            const Band* sib2 = b.orient == 3 ? &bands[i - 1] : nullptr;                  
            codeBand(q, w, b, parent, sib1, sib2, *M, pad);
        }
        delete M;
    }
};

struct ColorXf {
    double m[3][3], inv[3][3];
    void setIdentity() { for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) m[i][j] = i == j; computeInv(); }
    void computeInv() {
        const double (*a)[3] = m;
        double det = a[0][0] * (a[1][1] * a[2][2] - a[1][2] * a[2][1]) - a[0][1] * (a[1][0] * a[2][2] - a[1][2] * a[2][0]) +
                     a[0][2] * (a[1][0] * a[2][1] - a[1][1] * a[2][0]);
        if (std::fabs(det) < 1e-9) { setIdentity(); return; }
        for (int i = 0; i < 3; i++)
            for (int j = 0; j < 3; j++) {
                int i1 = (j + 1) % 3, i2 = (j + 2) % 3, j1 = (i + 1) % 3, j2 = (i + 2) % 3;
                inv[i][j] = (a[i1][j1] * a[i2][j2] - a[i1][j2] * a[i2][j1]) / det;
            }
    }
    double gain(int k) const { return inv[0][k] * inv[0][k] + inv[1][k] * inv[1][k] + inv[2][k] * inv[2][k]; }
};

void eigen3(double a[3][3], double v[3][3], double d[3]) {
    for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) v[i][j] = i == j;
    for (int sweep = 0; sweep < 60; sweep++) {
        double off = std::fabs(a[0][1]) + std::fabs(a[0][2]) + std::fabs(a[1][2]);
        if (off < 1e-12) break;
        for (int p = 0; p < 2; p++)
            for (int q = p + 1; q < 3; q++) {
                if (std::fabs(a[p][q]) < 1e-15) continue;
                double theta = (a[q][q] - a[p][p]) / (2 * a[p][q]);
                double t = (theta >= 0 ? 1 : -1) / (std::fabs(theta) + std::sqrt(theta * theta + 1));
                double c = 1 / std::sqrt(t * t + 1), s = t * c;
                for (int k = 0; k < 3; k++) { double x = a[k][p], y = a[k][q]; a[k][p] = c * x - s * y; a[k][q] = s * x + c * y; }
                for (int k = 0; k < 3; k++) { double x = a[p][k], y = a[q][k]; a[p][k] = c * x - s * y; a[q][k] = s * x + c * y; }
                for (int k = 0; k < 3; k++) { double x = v[k][p], y = v[k][q]; v[k][p] = c * x - s * y; v[k][q] = s * x + c * y; }
            }
    }
    for (int i = 0; i < 3; i++) d[i] = a[i][i];
}

ColorXf chooseColor(const Image& im, int mode) {
    ColorXf X;
    X.setIdentity();
    if (im.nch != 3 || mode == 0) return X;
    if (mode == 1) {
        const double y[3][3] = {{0.299, 0.587, 0.114}, {-0.168736, -0.331264, 0.5}, {0.5, -0.418688, -0.081312}};
        std::memcpy(X.m, y, sizeof y);
    } else {
        size_t n = (size_t)im.w * im.h, stepPix = n > 400000 ? n / 200000 : 1;
        double mean[3] = {0, 0, 0}, cov[3][3] = {{0}};
        double cnt = 0;
        for (size_t i = 0; i < n; i += stepPix) {
            double v[3] = {(double)im.get(3 * i), (double)im.get(3 * i + 1), (double)im.get(3 * i + 2)};
            for (int a = 0; a < 3; a++) { mean[a] += v[a]; for (int b = a; b < 3; b++) cov[a][b] += v[a] * v[b]; }
            cnt++;
        }
        for (int a = 0; a < 3; a++) mean[a] /= cnt;
        for (int a = 0; a < 3; a++) for (int b = a; b < 3; b++) cov[b][a] = cov[a][b] = cov[a][b] / cnt - mean[a] * mean[b];
        double v[3][3], d[3];
        eigen3(cov, v, d);
        int ord[3] = {0, 1, 2};
        std::sort(ord, ord + 3, [&](int a, int b) { return d[a] > d[b]; });
        for (int k = 0; k < 3; k++) {
            double sgn = 0;
            for (int j = 0; j < 3; j++) sgn += v[j][ord[k]];
            for (int j = 0; j < 3; j++) X.m[k][j] = (sgn < 0 ? -1 : 1) * v[j][ord[k]];
        }
    }
    
    for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) X.m[i][j] = std::lround(X.m[i][j] * 16384.0) / 16384.0;
    X.computeInv();
    return X;
}

struct ByteWriter {
    std::vector<uint8_t>& o;
    void u8(uint32_t v) { o.push_back((uint8_t)v); }
    void u16(uint32_t v) { u8(v >> 8); u8(v); }
    void u32(uint32_t v) { u16(v >> 16); u16(v); }
    void f32(float f) { uint32_t v; std::memcpy(&v, &f, 4); u32(v); }
};

struct ByteReader {
    const uint8_t* p;
    const uint8_t* end;
    void need(size_t n) const {
        if ((size_t)(end - p) < n) throw std::runtime_error("ficheiro comprimido truncado");
    }
    uint32_t u8() { need(1); return *p++; }
    uint32_t u16() { uint32_t hi = u8(); return hi << 8 | u8(); }
    uint32_t u32() { uint32_t hi = u16(); return hi << 16 | u16(); }
    float f32() { uint32_t v = u32(); float f; std::memcpy(&f, &v, 4); return f; }
};

double robustRange(const Image& im) {
    std::vector<uint32_t> h((size_t)1 << im.depthBits(), 0);
    size_t n = im.samples();
    for (size_t i = 0; i < n; i++) h[im.get(i)]++;
    size_t lowCut = n / 1000, acc = 0;
    int lo = 0, hi = (int)h.size() - 1;
    for (int v = 0; v < (int)h.size(); v++) { acc += h[v]; if (acc > lowCut) { lo = v; break; } }
    acc = 0;
    for (int v = (int)h.size() - 1; v >= 0; v--) { acc += h[v]; if (acc > lowCut) { hi = v; break; } }
    return std::max(1, hi - lo);
}

void writeHeader(ByteWriter& bw, const Image& im, int mode) {
    for (int i = 0; i < 4; i++) bw.u8(MAGIC[i]);
    bw.u8(mode);
    bw.u8((int)im.fmt | (im.nch == 3 ? 4 : 0) | (im.bytesPerSample == 2 ? 8 : 0) | (im.bigEndian ? 16 : 0));
    bw.u32(im.w); bw.u32(im.h); bw.u16(im.maxval);
}


std::vector<uint8_t> encodePredictive(const Image& im, int delta) {
    LosslessParams lp;
    lp.nearDelta = delta;
    std::vector<uint8_t> body = losslessEncode(im, lp);
    std::vector<uint8_t> out;
    out.reserve(body.size() + 5);
    out.insert(out.end(), MAGIC, MAGIC + 4);
    out.push_back(2);
    out.insert(out.end(), body.begin(), body.end());
    return out;
}

// Índices quantizados para coeficientes (na mesma memória)
void dequantize(std::vector<float>& plane, int stride, const std::vector<Band>& bands, float off1, float off2) {
    for (const Band& b : bands)
        for (int y = 0; y < b.h; y++) {
            float* f = plane.data() + (size_t)(b.y0 + y) * stride + b.x0;
            for (int x = 0; x < b.w; x++) {
                int32_t q;
                std::memcpy(&q, f + x, 4);
                float a = (float)std::abs(q);
                if (q && b.orient != 0) a += std::abs(q) == 1 ? off1 : off2;    // orient 0 = LL, sem desvio
                f[x] = (q < 0 ? -a : a) * b.step;
            }
        }
}

}  

double lossyStep(int quality, double range) {
    if (quality < 1) quality = 1;
    if (quality > 100) quality = 100;
    if (range < 3) range = 3;
    const double lmax = std::log2(range / 0.75);
    const double kq[5] = {1, 50, 75, 90, 100}, kf[5] = {0.0, 0.40, 0.57, 0.73, 1.0};
    int i = 0;
    while (i < 3 && quality > kq[i + 1]) i++;
    double f = kf[i] + (kf[i + 1] - kf[i]) * (quality - kq[i]) / (kq[i + 1] - kq[i]);
    double L = 1.0 + f * (lmax - 1.0);
    return range / std::pow(2.0, L);
}

std::vector<uint8_t> lossyEncode(const Image& im, const LossyParams& prm) {
    const int w = im.w, h = im.h, np = im.nch;
    const size_t n = (size_t)w * h;
    double step = prm.stepOverride > 0 ? prm.stepOverride : lossyStep(prm.quality, robustRange(im));

    std::vector<uint8_t> out;
    if (prm.nearLossless >= 0) return encodePredictive(im, prm.nearLossless);
    out.reserve(n / 4 + 256);
    ByteWriter bw{out};
    writeHeader(bw, im, 1);
    int levels = prm.levels >= 0 ? prm.levels : autoLevels(w, h);
    ColorXf X = chooseColor(im, prm.colorMode);
    bw.u8(levels | (prm.ctxMode == 0 ? 0x80 : 0));
    bw.f32((float)step);
    if (np == 3) for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) bw.u16((uint16_t)(int16_t)std::lround(X.m[i][j] * 16384.0));
    size_t offPos = out.size();
    for (int k = 0; k < np; k++) { bw.u8(0); bw.u8(0); }      

    RangeEncoder re(out);
    CoefCoder<true> cc(prm);
    cc.re = &re;
    cc.lambda = (float)prm.lambda;
    cc.ctxMode = prm.ctxMode;
    std::vector<float> plane(n);
    dwt::Scratch scratch;
    for (int k = 0; k < np; k++) {
        if (np == 1) {
            if (im.bytesPerSample == 1) for (size_t i = 0; i < n; i++) plane[i] = im.pix[i];
            else for (size_t i = 0; i < n; i++) plane[i] = (float)im.get(i);
        } else {
            const float a = (float)X.m[k][0], b = (float)X.m[k][1], c = (float)X.m[k][2];
            for (size_t i = 0; i < n; i++) plane[i] = a * im.get(3 * i) + b * im.get(3 * i + 1) + c * im.get(3 * i + 2);
        }
        dwt::forward(plane.data(), w, h, levels, scratch);
        std::vector<Band> bands = makeBands(w, h, levels);
        setSteps(bands, levels, step / std::sqrt(X.gain(k)));
        
        int32_t* q = reinterpret_cast<int32_t*>(plane.data());
        cc.codePlane(q, w, bands);
        int o1 = cc.n1 > 0 ? (int)std::lround(cc.s1 / cc.n1 * 128) : 0, o2 = cc.n2 > 0 ? (int)std::lround(cc.s2 / cc.n2 * 128) : 0;
        out[offPos + 2 * k] = (uint8_t)(int8_t)std::max(-127, std::min(127, o1));
        out[offPos + 2 * k + 1] = (uint8_t)(int8_t)std::max(-127, std::min(127, o2));
    }
    re.finish();

    
    if (prm.hybrid) {
        const double raw = (double)im.pix.size();
        int cand = -1;
        if (out.size() >= 0.30 * raw) cand = step < 2.83 ? 0 : step < 4.9 ? 1 : 0;
        else if (out.size() >= 0.04 * raw && losslessIsIndexable(im)) cand = 0;
        if (cand >= 0) {
            std::vector<uint8_t> alt = encodePredictive(im, cand);
            if (alt.size() < out.size()) return alt;
        }
    }
    return out;
}

Image lossyDecode(const std::vector<uint8_t>& data) {
    ByteReader br{data.data(), data.data() + data.size()};
    br.need(4);
    if (std::memcmp(br.p, MAGIC, 4) != 0) throw std::runtime_error("não é um ficheiro comprimido por este codec (ICY1)");
    br.p += 4;

    const uint32_t mode = br.u8();
    if (mode == 2) return losslessDecode(std::vector<uint8_t>(br.p, br.end));
    if (mode != 1) throw std::runtime_error("modo de codificação desconhecido");

    Image im;
    const uint32_t fl = br.u8();        // formato, canais, bytes e ordem dos bytes num só byte
    const uint32_t iw = br.u32(), ih = br.u32();
    im.maxval = (int)br.u16();
    if ((fl & 3) > 2 || iw == 0 || ih == 0 || iw > 100000000u || ih > 100000000u ||
        (uint64_t)iw * ih > (1ull << 33) || im.maxval < 1)
        throw std::runtime_error("cabeçalho do ficheiro comprimido inválido");
    im.fmt = (Format)(fl & 3);
    im.nch = fl & 4 ? 3 : 1;
    im.bytesPerSample = fl & 8 ? 2 : 1;
    im.bigEndian = (fl & 16) != 0;
    im.w = (int)iw; im.h = (int)ih;
    const int w = im.w, h = im.h, np = im.nch;
    const size_t n = (size_t)w * h;

    const uint32_t lv = br.u8();
    const int levels = lv & 0x7F;
    const float step = br.f32();
    if (levels > autoLevels(w, h) || !(step > 1e-6f && step < 1e6f)) throw std::runtime_error("cabeçalho do ficheiro comprimido inválido");
    ColorXf X;
    X.setIdentity();
    if (np == 3) {
        for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) X.m[i][j] = (int16_t)br.u16() / 16384.0;
        X.computeInv();
    }
    float off[3][2];
    for (int k = 0; k < np; k++) for (int i = 0; i < 2; i++) off[k][i] = (int8_t)br.u8() / 128.0f;

    const LossyParams prm;
    RangeDecoder rd(br.p, br.end);
    CoefCoder<false> cc(prm);
    cc.rd = &rd;
    cc.ctxMode = lv & 0x80 ? 0 : 1;
    std::vector<std::vector<float>> planes(np);
    dwt::Scratch scratch;
    for (int k = 0; k < np; k++) {
        planes[k].assign(n, 0.f);
        std::vector<Band> bands = makeBands(w, h, levels);
        setSteps(bands, levels, step / std::sqrt(X.gain(k)));
        cc.codePlane(reinterpret_cast<int32_t*>(planes[k].data()), w, bands);
        dequantize(planes[k], w, bands, off[k][0], off[k][1]);
        dwt::inverse(planes[k].data(), w, h, levels, scratch);
    }

    im.header = im.makeHeader();
    im.alloc();
    const float mv = (float)im.maxval;
    auto put = [&](size_t i, float v) { v += 0.5f; im.set(i, v <= 0 ? 0 : v >= mv ? im.maxval : (int)v); };
    if (np == 1) {
        for (size_t i = 0; i < n; i++) put(i, planes[0][i]);
        return im;
    }
    float iv[3][3];
    for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) iv[i][j] = (float)X.inv[i][j];
    const float *p0 = planes[0].data(), *p1 = planes[1].data(), *p2 = planes[2].data();
    for (size_t i = 0; i < n; i++)
        for (int c = 0; c < 3; c++) put(3 * i + c, iv[c][0] * p0[i] + iv[c][1] * p1[i] + iv[c][2] * p2[i]);
    return im;
}

}
