#pragma once
#include <cstring>
#include <vector>

namespace img {
namespace dwt {

const float ALPHA = -1.586134342059924f, BETA = -0.052980118572961f, GAMMA = 0.882911075530934f,
            DELTA = 0.443506852043971f, KAPPA = 1.230174104914001f;
const float SL = 1.41421356237f / KAPPA, SH = KAPPA / 1.41421356237f;   

inline void fwd1d(float* x, int n, float* tmp) {
    if (n < 2) return;
    auto step = [&](int start, float a) {
        for (int i = start; i < n; i += 2) {
            float l = x[i - 1 < 0 ? 1 : i - 1], r = x[i + 1 >= n ? n - 2 : i + 1];
            x[i] += a * (l + r);
        }
    };
    step(1, ALPHA); step(0, BETA); step(1, GAMMA); step(0, DELTA);
    int nl = (n + 1) / 2;
    for (int i = 0; i < nl; i++) tmp[i] = x[2 * i] * SL;
    for (int i = 0; i < n / 2; i++) tmp[nl + i] = x[2 * i + 1] * SH;
    std::memcpy(x, tmp, sizeof(float) * n);
}

inline void inv1d(float* x, int n, float* tmp) {
    if (n < 2) return;
    int nl = (n + 1) / 2;
    for (int i = 0; i < nl; i++) tmp[2 * i] = x[i] * (1.0f / SL);
    for (int i = 0; i < n / 2; i++) tmp[2 * i + 1] = x[nl + i] * (1.0f / SH);
    std::memcpy(x, tmp, sizeof(float) * n);
    auto step = [&](int start, float a) {
        for (int i = start; i < n; i += 2) {
            float l = x[i - 1 < 0 ? 1 : i - 1], r = x[i + 1 >= n ? n - 2 : i + 1];
            x[i] -= a * (l + r);
        }
    };
    step(0, DELTA); step(1, GAMMA); step(0, BETA); step(1, ALPHA);
}

inline void vertBlock(float* plane, int stride, int x0, int bw, int h, float* buf) {
    const int nl = (h + 1) / 2;
    auto row = [&](int y) { return buf + (size_t)y * bw; };
    auto lift = [&](int start, float a) {
        for (int y = start; y < h; y += 2) {
            float* c = row(y);
            const float* u = row(y - 1 < 0 ? 1 : y - 1);
            const float* d = row(y + 1 >= h ? h - 2 : y + 1);
            for (int x = 0; x < bw; x++) c[x] += a * (u[x] + d[x]);
        }
    };
    for (int y = 0; y < h; y++) std::memcpy(row(y), plane + (size_t)y * stride + x0, sizeof(float) * bw);
    lift(1, ALPHA); lift(0, BETA); lift(1, GAMMA); lift(0, DELTA);
    for (int y = 0; y < h; y++) {
        const float* s = row(y);
        float* d = plane + (size_t)((y & 1) ? nl + y / 2 : y / 2) * stride + x0;
        const float k = (y & 1) ? SH : SL;
        for (int x = 0; x < bw; x++) d[x] = s[x] * k;
    }
}

struct Scratch {
    std::vector<float> rowTmp, colBuf;
    void prepare(int w, int h) { rowTmp.resize(w); colBuf.resize((size_t)h * 32); }
};

inline void forward(float* plane, int w, int h, int levels, Scratch& s) {
    s.prepare(w, h);
    int cw = w, ch = h;
    for (int l = 0; l < levels; l++) {
        if (cw >= 2) for (int y = 0; y < ch; y++) fwd1d(plane + (size_t)y * w, cw, s.rowTmp.data());
        if (ch >= 2) for (int x = 0; x < cw; x += 32) vertBlock(plane, w, x, cw - x < 32 ? cw - x : 32, ch, s.colBuf.data());
        cw = (cw + 1) / 2; ch = (ch + 1) / 2;
    }
}

// Inverso de vertBlock: desfaz a escala e depois os 4 passos, pela ordem contrária e com o sinal trocado
inline void invVertBlock(float* plane, int stride, int x0, int bw, int h, float* buf) {
    const int nl = (h + 1) / 2;
    auto row = [&](int y) { return buf + (size_t)y * bw; };
    auto unlift = [&](int start, float a) {
        for (int y = start; y < h; y += 2) {
            float* c = row(y);
            const float* u = row(y - 1 < 0 ? 1 : y - 1);
            const float* d = row(y + 1 >= h ? h - 2 : y + 1);
            for (int x = 0; x < bw; x++) c[x] -= a * (u[x] + d[x]);
        }
    };
    for (int y = 0; y < h; y++) {
        const float* s = plane + (size_t)((y & 1) ? nl + y / 2 : y / 2) * stride + x0;
        float* d = row(y);
        const float k = 1.0f / ((y & 1) ? SH : SL);
        for (int x = 0; x < bw; x++) d[x] = s[x] * k;
    }
    unlift(0, DELTA); unlift(1, GAMMA); unlift(0, BETA); unlift(1, ALPHA);
    for (int y = 0; y < h; y++) std::memcpy(plane + (size_t)y * stride + x0, row(y), sizeof(float) * bw);
}

// Inverso de forward: do nível mais pequeno para o maior, primeiro as colunas e depois as linhas
inline void inverse(float* plane, int w, int h, int levels, Scratch& s) {
    s.prepare(w, h);
    for (int l = levels - 1; l >= 0; l--) {
        int cw = w, ch = h;
        for (int i = 0; i < l; i++) { cw = (cw + 1) / 2; ch = (ch + 1) / 2; }
        if (ch >= 2) for (int x = 0; x < cw; x += 32) invVertBlock(plane, w, x, cw - x < 32 ? cw - x : 32, ch, s.colBuf.data());
        if (cw >= 2) for (int y = 0; y < ch; y++) inv1d(plane + (size_t)y * w, cw, s.rowTmp.data());
    }
}

inline void synthesisGains(int levels, std::vector<double>& lowG, std::vector<double>& highG) {
    lowG.assign(levels + 1, 1.0); highG.assign(levels + 1, 1.0);
    const int n = 1 << (levels + 5);
    std::vector<float> x(n), tmp(n);
    for (int l = 1; l <= levels; l++) {
        for (int kind = 0; kind < 2; kind++) {
            std::fill(x.begin(), x.end(), 0.f);
            int len = n >> l;                         
            int pos = len / 2 + (kind ? len : 0);     
            x[pos] = 1.f;
            for (int k = l; k >= 1; k--) inv1d(x.data(), n >> (k - 1), tmp.data());
            double e = 0;
            for (float v : x) e += (double)v * v;
            (kind ? highG : lowG)[l] = e;
        }
    }
}

}  
}  
