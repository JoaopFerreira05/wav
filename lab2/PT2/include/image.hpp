#pragma once
#include <cstdint>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <vector>

namespace img {

enum class Format : uint8_t { RAW = 0, PGM = 1, PPM = 2 };

struct RawSpec {
    long rows = 0, cols = 0;
    int bpp = 8;
    int endian = -1;        
    bool given() const { return rows > 0 && cols > 0; }
};

struct Image {
    Format fmt = Format::RAW;
    int w = 0, h = 0, nch = 1;
    int maxval = 255;
    int bytesPerSample = 1;
    bool bigEndian = true;
    std::string header;
    std::vector<uint8_t> trailer; 
    std::vector<uint8_t> pix;

    size_t samples() const { return (size_t)w * h * nch; }
    int depthBits() const { return bytesPerSample * 8; }

    inline int get(size_t i) const {
        if (bytesPerSample == 1) return pix[i];
        const uint8_t* p = &pix[2 * i];
        return bigEndian ? (p[0] << 8 | p[1]) : (p[1] << 8 | p[0]);
    }
    inline void set(size_t i, int v) {
        if (bytesPerSample == 1) { pix[i] = (uint8_t)v; return; }
        uint8_t* p = &pix[2 * i];
        if (bigEndian) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
        else           { p[1] = (uint8_t)(v >> 8); p[0] = (uint8_t)v; }
    }
    void alloc() { pix.assign(samples() * bytesPerSample, 0); }
    std::string makeHeader() const;   
};

std::vector<uint8_t> readFile(const std::string& path);
void writeFile(const std::string& path, const uint8_t* data, size_t n);


bool parsePNM(std::vector<uint8_t>&& file, Image& out, std::string* err = nullptr);

void parseRAW(std::vector<uint8_t>&& file, const RawSpec& spec, Image& out);

Image loadImage(const std::string& path, const RawSpec& spec);

void saveImage(const std::string& path, const Image& im);


int guessEndian(const uint8_t* data, size_t nSamples, int w);

bool endsWith(const std::string& s, const std::string& suf);

}
