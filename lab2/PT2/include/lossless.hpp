#pragma once
#include <cstdint>
#include <vector>

#include "image.hpp"

namespace img {

struct LosslessParams {
    int ctrans = -1;        
    int pack = -1;          
    int indexMode = -1;     
    int grayIndexMax = 32;  
    int nearDelta = 0;      
    int predictor = 2;      
    bool bias = true;       
    bool xplane = true;     
    int c1 = 16, c2 = 10, c3a = 7, c3b = 7, c3c = 7, c3d = 0, c3e = 0;
    int wb[4] = {13, 12, 12, 12};
    int eW = 2, eN = 1, eX = 1, eD = 1;
    int clampMode = 1;
    int signCtx = 1;
};


std::vector<uint8_t> losslessEncode(const Image& im, const LosslessParams& prm);

std::vector<uint8_t> losslessStore(const std::vector<uint8_t>& file);

bool losslessIsIndexable(const Image& im);

}  
