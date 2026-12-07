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
            bool rawValue = k == "rows" || k == "cols" || k == "bpp";
            if (rawValue || valued.count(k)) {
                if (i + 1 >= argc) throw std::runtime_error("falta o valor da opção " + s);
                a.opt[k] = argv[++i];
            } else if (k == "be" || k == "le" || flags.count(k)) {
                a.flag.insert(k);
            } else {
                throw std::runtime_error("opção desconhecida: " + s);
            }
        } else {
            a.pos.push_back(s);
        }
    }
    a.raw.rows = a.num("rows", 0);
    a.raw.cols = a.num("cols", 0);
    a.raw.bpp = (int)a.num("bpp", 8);
    if (a.has("be") && a.has("le")) throw std::runtime_error("-be e -le são mutuamente exclusivos");
    a.raw.endian = a.has("be") ? 1 : a.has("le") ? 0 : -1;
    if ((a.raw.rows > 0) != (a.raw.cols > 0) || a.raw.rows < 0 || a.raw.cols < 0)
        throw std::runtime_error("para RAW são necessários -rows e -cols válidos");
    if (a.raw.bpp != 8 && a.raw.bpp != 16) throw std::runtime_error("-bpp tem de ser 8 ou 16");
    return a;
}

}  
