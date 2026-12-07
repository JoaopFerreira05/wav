#pragma once
#include <cstdlib>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include "image.hpp"

namespace img {

struct Args {
    RawSpec raw;
    std::map<std::string, std::string> opt;   
    std::set<std::string> flag;               
    std::vector<std::string> pos;             

    bool has(const std::string& k) const { return flag.count(k) || opt.count(k); }
    std::string str(const std::string& k, const std::string& def = "") const {
        auto it = opt.find(k);
        return it == opt.end() ? def : it->second;
    }
    long num(const std::string& k, long def) const {
        auto it = opt.find(k);
        if (it == opt.end()) return def;
        char* end = nullptr;
        long v = std::strtol(it->second.c_str(), &end, 10);
        if (!end || *end) throw std::runtime_error("valor inválido para -" + k + ": '" + it->second + "'");
        return v;
    }
};

inline Args parseArgs(int argc, char** argv, int first, const std::set<std::string>& valued,
                      const std::set<std::string>& flags) {
    Args a;
    for (int i = first; i < argc; i++) {
        std::string s = argv[i];
        if (s.size() > 1 && s[0] == '-' && !(s[1] >= '0' && s[1] <= '9')) {
            std::string k = s.substr(s[1] == '-' ? 2 : 1);
            bool isRawVal = k == "rows" || k == "cols" || k == "bpp";
            if (isRawVal || valued.count(k)) {
                if (i + 1 >= argc) throw std::runtime_error("falta o valor da opção " + s);
                a.opt[k] = argv[++i];
            } else if (k == "be" || k == "le" || flags.count(k)) a.flag.insert(k);
            else throw std::runtime_error("opção desconhecida: " + s);
        } else a.pos.push_back(s);
    }
    a.raw.rows = a.num("rows", 0);
    a.raw.cols = a.num("cols", 0);
    a.raw.bpp = (int)a.num("bpp", 8);
    if (a.has("be") && a.has("le")) throw std::runtime_error("-be e -le são mutuamente exclusivos");
    a.raw.endian = a.has("be") ? 1 : a.has("le") ? 0 : -1;
    if ((a.raw.rows > 0) != (a.raw.cols > 0)) throw std::runtime_error("para RAW são necessários -rows e -cols");
    if (a.raw.rows < 0 || a.raw.cols < 0 || a.raw.rows > 1000000 || a.raw.cols > 1000000)
        throw std::runtime_error("-rows/-cols inválidos");
    if (a.raw.bpp != 8 && a.raw.bpp != 16) throw std::runtime_error("-bpp tem de ser 8 ou 16");
    return a;
}


inline Image loadAuto(const std::string& path, const RawSpec& raw) {
    bool pnmName = endsWith(path, ".pgm") || endsWith(path, ".ppm") || endsWith(path, ".pnm");
    if (pnmName || !raw.given()) return loadImage(path, RawSpec());
    return loadImage(path, raw);
}

int histMain(int argc, char** argv);
int quantMain(int argc, char** argv);
int cmpMain(int argc, char** argv);
int losslessEncMain(int argc, char** argv);
int lossyEncMain(int argc, char** argv);

}
