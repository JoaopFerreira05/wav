#include "include/image.hpp"

#include <cctype>
#include <cstdlib>
#include <cstring>

namespace img {

std::vector<uint8_t> readFile(const std::string& path) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) throw std::runtime_error("não foi possível abrir '" + path + "'");
    std::vector<uint8_t> buf;
    if (std::fseek(f, 0, SEEK_END) == 0) {
        long n = std::ftell(f);
        std::fseek(f, 0, SEEK_SET);
        if (n > 0) {
            buf.resize((size_t)n);
            size_t got = std::fread(buf.data(), 1, buf.size(), f);
            buf.resize(got);
        }
    } else {
        uint8_t tmp[65536];
        size_t got;
        while ((got = std::fread(tmp, 1, sizeof tmp, f)) > 0) buf.insert(buf.end(), tmp, tmp + got);
    }
    std::fclose(f);
    return buf;
}

void writeFile(const std::string& path, const uint8_t* data, size_t n) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) throw std::runtime_error("não foi possível criar '" + path + "'");
    if (n && std::fwrite(data, 1, n, f) != n) {
        std::fclose(f);
        throw std::runtime_error("erro de escrita em '" + path + "'");
    }
    std::fclose(f);
}

bool endsWith(const std::string& s, const std::string& suf) {
    if (s.size() < suf.size()) return false;
    for (size_t i = 0; i < suf.size(); i++)
        if (std::tolower((unsigned char)s[s.size() - suf.size() + i]) != suf[i]) return false;
    return true;
}

std::string Image::makeHeader() const {
    if (fmt == Format::RAW) return "";
    char b[64];
    std::snprintf(b, sizeof b, "P%c\n%d %d\n%d\n", nch == 3 ? '6' : '5', w, h, maxval);
    return b;
}

static bool pnmInt(const std::vector<uint8_t>& f, size_t& pos, long& val) {
    for (;;) {
        if (pos >= f.size()) return false;
        if (f[pos] == '#') { while (pos < f.size() && f[pos] != '\n' && f[pos] != '\r') pos++; }
        else if (std::isspace(f[pos])) pos++;
        else break;
    }
    if (!std::isdigit(f[pos])) return false;
    val = 0;
    while (pos < f.size() && std::isdigit(f[pos])) {
        val = val * 10 + (f[pos++] - '0');
        if (val > 100000000L) return false;
    }
    return true;
}

bool parsePNM(std::vector<uint8_t>&& file, Image& im, std::string* err) {
    auto fail = [&](const char* m) { if (err) *err = m; return false; };
    if (file.size() < 7 || file[0] != 'P' || (file[1] != '5' && file[1] != '6'))
        return fail("não é um ficheiro PGM/PPM binário (P5/P6)");
    size_t pos = 2;
    long w, h, mv;
    if (!pnmInt(file, pos, w) || !pnmInt(file, pos, h) || !pnmInt(file, pos, mv))
        return fail("cabeçalho PNM inválido");
    if (pos >= file.size() || !std::isspace(file[pos])) return fail("cabeçalho PNM inválido");
    pos++;
    if (w <= 0 || h <= 0 || mv <= 0 || mv > 65535) return fail("dimensões/maxval PNM inválidos");
    im.fmt = file[1] == '6' ? Format::PPM : Format::PGM;
    im.nch = file[1] == '6' ? 3 : 1;
    im.w = (int)w; im.h = (int)h; im.maxval = (int)mv;
    im.bytesPerSample = mv > 255 ? 2 : 1;
    im.bigEndian = true;
    size_t need = im.samples() * im.bytesPerSample;
    if (file.size() - pos < need) return fail("ficheiro PNM truncado");
    im.header.assign((const char*)file.data(), pos);
    im.trailer.assign(file.begin() + pos + need, file.end());
    file.erase(file.begin(), file.begin() + pos);
    file.resize(need);
    im.pix = std::move(file);
    return true;
}

void parseRAW(std::vector<uint8_t>&& file, const RawSpec& s, Image& im) {
    if (s.bpp != 8 && s.bpp != 16) throw std::runtime_error("RAW: -bpp tem de ser 8 ou 16");
    size_t bps = s.bpp / 8, plane = (size_t)s.rows * s.cols * bps;
    im.fmt = Format::RAW;
    im.w = (int)s.cols; im.h = (int)s.rows;
    im.bytesPerSample = (int)bps;
    im.maxval = s.bpp == 16 ? 65535 : 255;
    if (file.size() == plane) im.nch = 1;
    else if (file.size() == 3 * plane) im.nch = 3;
    else throw std::runtime_error("RAW: o tamanho do ficheiro (" + std::to_string(file.size()) +
                                  " bytes) não corresponde a rows x cols x bpp/8 = " + std::to_string(plane));
    im.header.clear(); im.trailer.clear();
    im.pix = std::move(file);
    if (bps == 2) im.bigEndian = s.endian < 0 ? guessEndian(im.pix.data(), im.samples(), im.w * im.nch) == 1
                                              : s.endian == 1;
}

Image loadImage(const std::string& path, const RawSpec& spec) {
    Image im;
    std::vector<uint8_t> f = readFile(path);
    if (spec.given()) { parseRAW(std::move(f), spec, im); return im; }
    std::string err;
    if (!parsePNM(std::move(f), im, &err))
        throw std::runtime_error("'" + path + "': " + err + " (para RAW indique -rows e -cols)");
    return im;
}

void saveImage(const std::string& path, const Image& im) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) throw std::runtime_error("não foi possível criar '" + path + "'");
    bool ok = true;
    if (!im.header.empty()) ok &= std::fwrite(im.header.data(), 1, im.header.size(), f) == im.header.size();
    if (!im.pix.empty()) ok &= std::fwrite(im.pix.data(), 1, im.pix.size(), f) == im.pix.size();
    if (!im.trailer.empty()) ok &= std::fwrite(im.trailer.data(), 1, im.trailer.size(), f) == im.trailer.size();
    std::fclose(f);
    if (!ok) throw std::runtime_error("erro de escrita em '" + path + "'");
}

int guessEndian(const uint8_t* d, size_t n, int w) {
    (void)w;
    size_t step = n > 400000 ? n / 200000 : 1;
    uint64_t a = 0, b = 0;
    for (size_t i = 1; i < n; i += step) {
        a += std::abs((int)d[2 * i] - (int)d[2 * i - 2]);
        b += std::abs((int)d[2 * i + 1] - (int)d[2 * i - 1]);
    }
    return a <= b ? 1 : 0;
}

}  
