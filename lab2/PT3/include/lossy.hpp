#pragma once
#include <cstdint>
#include <vector>

#include "image.hpp"

namespace img {

struct LossyParams {
    int quality = 75;
    double stepOverride = 0;
    int levels = -1;
    int colorMode = 2;
    int ctxMode = 1;
    double lambda = 0.10;
    int nearLossless = -1;
    int hybrid = 1;
};

std::vector<uint8_t> lossyEncode(const Image& im, const LossyParams& prm);

Image lossyDecode(const std::vector<uint8_t>& data);

}  
