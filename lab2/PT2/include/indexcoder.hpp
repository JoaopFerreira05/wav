#pragma once
#include <cstdint>
#include <vector>

#include "rangecoder.hpp"

namespace img {

struct IndexImage {
    int w = 0, h = 0, K = 0;
    std::vector<uint16_t> idx;
    std::vector<uint8_t> rgb;
};

void indexEncode(RangeEncoder& re, const IndexImage& im);

}
