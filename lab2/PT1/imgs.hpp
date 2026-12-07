// imgs.hpp - tudo o que o img_hist.cpp usa e não define:
//   - RawSpec, Format, Image: a imagem em memória;
//   - loadImage: lê PGM (P5), PPM (P6) ou RAW para uma imagem;
//   - Args, parseArgs: perceber a linha de comandos;
//   - trata de erros e imprime a mensagem em vez de abortar
//
// O readFile e o writeFile estão definidos no img_hist.cpp; 
// aqui só se declara o readFile, porque o loadImage precisa dele
#pragma once

#include <algorithm>   // std::max, std::min
#include <cctype>      // std::isspace, std::isdigit
#include <cstdint>     // uint8_t, uint32_t, uint64_t, int32_t
#include <cstdio>      // std::fprintf
#include <cstdlib>     // std::strtol, std::_Exit
#include <exception>   // std::set_terminate, std::current_exception
#include <map>         // std::map
#include <set>         // std::set
#include <stdexcept>   // std::runtime_error
#include <string>      // std::string, std::to_string
#include <utility>     // std::swap
#include <vector>      // std::vector

// definido no img_hist.cpp
std::vector<uint8_t> readFile(const std::string& name);

// ---------------------------------------------------------------------------
// Imagem
// ---------------------------------------------------------------------------

// Parâmetros de um ficheiro RAW
struct RawSpec {
    long rows = 0, cols = 0;   // -rows, -cols
    int bpp = 8;               // -bpp: 8 ou 16 bits por amostra
    int endian = -1;           // -be -> 1, -le -> 0, não indicado -> -1
    bool given() const { return rows > 0 && cols > 0; }   // foram dadas as dimensões?
};

enum class Format { RAW, PGM, PPM };

// Imagem em memória
struct Image {
    Format fmt = Format::RAW;
    int w = 0, h = 0;          // largura e altura em píxeis
    int nch = 1;               // canais: 1 (cinzento) ou 3 (cor)
    int maxval = 255;          // maior valor possível
    int bytesPerSample = 1;    // 1 (8 bits) ou 2 (16 bits)
    bool bigEndian = true;     // ordem dos bytes (só conta com 2 bytes por amostra)
    std::vector<uint8_t> pix;  // os bytes das amostras

    // bits que cada amostra ocupa no ficheiro: 8 ou 16
    int depthBits() const { return bytesPerSample * 8; }

    // valor da amostra i (i conta todas as amostras: píxel 0 R, píxel 0 G, ...)
    int get(size_t i) const {
        if (bytesPerSample == 1) return pix[i];
        const uint8_t* p = &pix[2 * i];
        return bigEndian ? (p[0] << 8 | p[1]) : (p[1] << 8 | p[0]);
    }
};

// Lê um número do cabeçalho PGM/PPM a partir da posição 'pos', saltando espaços e comentários (de '#' até ao fim da linha)
inline bool pnmNumber(const std::vector<uint8_t>& f, size_t& pos, long& val) {
    for (;;) {
        if (pos >= f.size()) return false;
        if (f[pos] == '#') { while (pos < f.size() && f[pos] != '\n') pos++; }
        else if (std::isspace(f[pos])) pos++;
        else break;
    }
    if (!std::isdigit(f[pos])) return false;
    val = 0;
    while (pos < f.size() && std::isdigit(f[pos])) {
        val = val * 10 + (f[pos++] - '0');
        if (val > 100000000L) return false;        // número absurdo por isso cabeçalho inválido
    }
    return true;
}

// Lê uma imagem
inline Image loadImage(const std::string& path, const RawSpec& raw) {
    std::vector<uint8_t> f = readFile(path);
    Image im;

    if (raw.given()) {                             // ---- RAW ----
        if (raw.bpp != 8 && raw.bpp != 16) throw std::runtime_error("-bpp tem de ser 8 ou 16");
        im.fmt = Format::RAW;
        im.w = (int)raw.cols;
        im.h = (int)raw.rows;
        im.bytesPerSample = raw.bpp / 8;
        im.maxval = raw.bpp == 16 ? 65535 : 255;
        im.bigEndian = raw.endian != 0;            // sem indicação então big-endian
        size_t plane = (size_t)im.w * im.h * im.bytesPerSample;
        if (f.size() == plane) im.nch = 1;
        else if (f.size() == 3 * plane) im.nch = 3;          // RAW RGB entrelaçado
        else throw std::runtime_error("RAW: o ficheiro tem " + std::to_string(f.size()) +
                                      " bytes, mas -rows x -cols x bytes por amostra = " + std::to_string(plane));
        im.pix = std::move(f);
        return im;
    }

    // PGM (P5) / PPM (P6) 
    if (f.size() < 3 || f[0] != 'P' || (f[1] != '5' && f[1] != '6'))
        throw std::runtime_error("'" + path + "' não é um PGM/PPM binário (P5/P6); para RAW indique -rows e -cols");
    size_t pos = 2;
    long w, h, mv;
    if (!pnmNumber(f, pos, w) || !pnmNumber(f, pos, h) || !pnmNumber(f, pos, mv))
        throw std::runtime_error("'" + path + "': cabeçalho PGM/PPM inválido");
    if (pos >= f.size() || !std::isspace(f[pos]))
        throw std::runtime_error("'" + path + "': cabeçalho PGM/PPM inválido");
    pos++;                                         // exatamente UM espaço depois do maxval
    if (w <= 0 || h <= 0 || mv <= 0 || mv > 65535)
        throw std::runtime_error("'" + path + "': dimensões ou maxval inválidos");

    im.fmt = f[1] == '6' ? Format::PPM : Format::PGM;
    im.nch = f[1] == '6' ? 3 : 1;
    im.w = (int)w;
    im.h = (int)h;
    im.maxval = (int)mv;
    im.bytesPerSample = mv > 255 ? 2 : 1;          // PGM/PPM de 16 bits: sempre big-endian
    im.bigEndian = true;
    size_t need = (size_t)im.w * im.h * im.nch * im.bytesPerSample;
    if (f.size() - pos < need) throw std::runtime_error("'" + path + "': ficheiro truncado");
    im.pix.assign(f.begin() + pos, f.begin() + pos + need);
    return im;
}

// ---------------------------------------------------------------------------
// Linha de comandos
// ---------------------------------------------------------------------------

struct Args {
    RawSpec raw;
    std::map<std::string, std::string> opt;   // opções com valor:  -o x.svg  ->  opt["o"] = "x.svg"
    std::set<std::string> flag;               // opções sem valor:  -diff    ->  "diff"
    std::vector<std::string> pos;             // o resto (aqui: o nome da imagem)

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

// 'valued' = opções que levam valor; 'flags' = opções sem valor
// -rows, -cols, -bpp (com valor), -be e -le (sem valor) são sempre aceites
inline Args parseArgs(int argc, char** argv, int first, const std::set<std::string>& valued,
                      const std::set<std::string>& flags) {
    Args a;
    for (int i = first; i < argc; i++) {
        std::string s = argv[i];
        if (s.size() > 1 && s[0] == '-' && !(s[1] >= '0' && s[1] <= '9')) {     // é uma opção
            std::string k = s.substr(s[1] == '-' ? 2 : 1);                      // tira o(s) '-'
            if (k == "rows" || k == "cols" || k == "bpp" || valued.count(k)) {
                if (i + 1 >= argc) throw std::runtime_error("falta o valor da opção " + s);
                a.opt[k] = argv[++i];
            } else if (k == "be" || k == "le" || flags.count(k)) a.flag.insert(k);
            else throw std::runtime_error("opção desconhecida: " + s);
        } else a.pos.push_back(s);                                              // não é opção
    }
    a.raw.rows = a.num("rows", 0);
    a.raw.cols = a.num("cols", 0);
    a.raw.bpp = (int)a.num("bpp", 8);
    if (a.has("be") && a.has("le")) throw std::runtime_error("-be e -le não podem ser usados juntos");
    a.raw.endian = a.has("be") ? 1 : a.has("le") ? 0 : -1;
    if ((a.raw.rows > 0) != (a.raw.cols > 0)) throw std::runtime_error("para RAW são precisos -rows e -cols");
    if (a.raw.rows < 0 || a.raw.cols < 0 || a.raw.rows > 1000000 || a.raw.cols > 1000000)
        throw std::runtime_error("-rows/-cols inválidos");
    if (a.raw.bpp != 8 && a.raw.bpp != 16) throw std::runtime_error("-bpp tem de ser 8 ou 16");
    return a;
}

// ---------------------------------------------------------------------------
// Erros
// ---------------------------------------------------------------------------
// O main do img_hist.cpp usa 'throw' para os erros, mas não os apanha. Sem isto,
// um erro terminava o programa com "terminate called after throwing..." e um abort. 
// Este bloco instala, antes de o main começar, uma função que imprime só a mensagem e sai com o código 1
// é melhor prevenir do que remediar
inline void printErrorAndExit() {
    if (std::exception_ptr e = std::current_exception()) {
        try { std::rethrow_exception(e); }
        catch (const std::exception& x) { std::fprintf(stderr, "img_hist: erro: %s\n", x.what()); }
        catch (...) { std::fprintf(stderr, "img_hist: erro desconhecido\n"); }
    }
    std::_Exit(1);
}
static const bool errorHandlerInstalled = (std::set_terminate(printErrorAndExit), true);
