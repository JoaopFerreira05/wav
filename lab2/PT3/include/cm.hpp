#pragma once
#include <cmath>
#include <cstdint>

namespace img {
namespace cm {

struct Tables {
    int16_t stretch[4096];   
    int16_t squash[4096];    
    uint16_t rate[16];       
    float cost[4097];        
    Tables() {
        for (int i = 0; i < 4096; i++) {
            double x = (i - 2048) / 256.0;
            int q = (int)(4096.0 / (1.0 + std::exp(-x)) + 0.5);
            squash[i] = (int16_t)(q < 1 ? 1 : q > 4095 ? 4095 : q);
            double p = (i + 0.5) / 4096.0;
            long s = std::lround(std::log(p / (1.0 - p)) * 256.0);
            stretch[i] = (int16_t)(s < -2047 ? -2047 : s > 2047 ? 2047 : s);
        }
        for (int i = 0; i < 16; i++) rate[i] = (uint16_t)(65536.0 / (i + 1.6));
        cost[0] = 12.f;
        for (int i = 1; i <= 4096; i++) cost[i] = (float)-std::log2(i / 4096.0);
    }
};
inline const Tables& tables() { static const Tables t; return t; }

inline int squash(int x) {
    if (x > 2047) x = 2047;
    if (x < -2048) x = -2048;
    return tables().squash[x + 2048];
}

const uint16_t COUNTER_INIT = 0x8000;
inline void counterUpdate(uint16_t& t, int bit, int limit = 12) {
    int cnt = t & 15, p = t >> 4;
    p += (((bit << 12) - p) * tables().rate[cnt]) >> 16;
    if (p < 1) p = 1;
    if (p > 4095) p = 4095;
    if (cnt < limit) cnt++;
    t = (uint16_t)(p << 4 | cnt);
}

template <int N>
struct Mix {
    uint16_t* t[N];
    int32_t* w;
    int st[N];
    int p1;                 
    inline void predict() {
        const Tables& T = tables();
        int64_t dot = 0;
        for (int i = 0; i < N; i++) { st[i] = T.stretch[*t[i] >> 4]; dot += (int64_t)w[i] * st[i]; }
        p1 = squash((int)(dot >> 16));
    }
    inline void update(int bit, int lr = 6, int limit = 12) {
        int err = ((bit << 12) - p1) * lr;
        for (int i = 0; i < N; i++) {
            w[i] += (st[i] * err + 0x2000) >> 14;
            counterUpdate(*t[i], bit, limit);
        }
    }
    inline float cost(int bit) const { return tables().cost[bit ? p1 : 4096 - p1]; }
};

}  
}  
