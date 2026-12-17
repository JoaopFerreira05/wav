#include <cstdio>
#include <exception>

#include "include/cli.hpp"
#include "include/lossless.hpp"

using namespace img;

static const char* LL_ENC_USAGE =
    "uso: img_lossless_enc [opções] imagem ficheiro_comprimido\n"
    "  PGM/PPM:      img_lossless_enc entrada.pgm saida.icl\n"
    "  RAW 8 bpp:    img_lossless_enc -rows L -cols C entrada.raw saida.icl\n"
    "  RAW 16 bpp:   img_lossless_enc -rows L -cols C -bpp 16 [-be|-le] entrada.raw saida.icl\n"
    "                (sem -be/-le a ordem dos bytes é estimada; só afeta a taxa de compressão)\n"
    "opções:\n"
    "  -fast         preditor MED em vez da mistura ponderada (mais rápido, comprime menos)\n"
    "  -ct N         força a transformada de cor N (0..4) em vez da escolha automática\n"
    "  -nopal        desativa o modo de paleta/índices\n"
    "  -nopack       desativa a compactação do histograma\n"
    "  -v            imprime estatísticas\n";

static int run(int argc, char** argv) {
    Args a = parseArgs(argc, argv, 1, {"ct"}, {"fast", "nopal", "nopack", "v", "h", "help"});
    if (a.has("h") || a.has("help") || a.pos.size() != 2) { std::fputs(LL_ENC_USAGE, stderr); return 2; }
    LosslessParams p;
    if (a.has("fast")) p.predictor = 0;
    if (a.has("ct")) { p.ctrans = (int)a.num("ct", 0); if (p.ctrans < 0 || p.ctrans > 4) throw std::runtime_error("-ct tem de estar entre 0 e 4"); }
    if (a.has("nopal")) p.indexMode = 0;
    if (a.has("nopack")) p.pack = 0;

    std::vector<uint8_t> file = readFile(a.pos[0]);
    const size_t orig = file.size();
    Image im;
    std::vector<uint8_t> out;
    bool isImage = true;
    if (a.raw.given()) {
        parseRAW(std::move(file), a.raw, im);
    } else {
        std::string err;
        std::vector<uint8_t> copy = file;
        if (!parsePNM(std::move(copy), im, &err)) {
            std::fprintf(stderr, "img_lossless_enc: aviso: %s; o ficheiro é guardado sem compressão\n", err.c_str());
            out = losslessStore(file);
            isImage = false;
        }
        std::vector<uint8_t>().swap(file);
    }
    if (isImage) {
        out = losslessEncode(im, p);
        if (out.size() > orig + 5) {
            std::vector<uint8_t> all(im.header.begin(), im.header.end());
            all.insert(all.end(), im.pix.begin(), im.pix.end());
            all.insert(all.end(), im.trailer.begin(), im.trailer.end());
            out = losslessStore(all);
        }
    }
    writeFile(a.pos[1], out.data(), out.size());
    if (a.has("v") && isImage) {
        std::printf("%s: %d x %d, %d canal(is), %d bits/amostra: %zu -> %zu bytes (%.4f bits por píxel, razão %.3f)\n",
                    a.pos[0].c_str(), im.w, im.h, im.nch, im.depthBits(), orig, out.size(),
                    8.0 * out.size() / ((double)im.w * im.h), (double)orig / out.size());
    }
    return 0;
}

// Opções inválidas, ficheiros em falta, etc.: mensagem simples em vez de "terminate called…"
int main(int argc, char** argv) {
    try {
        return run(argc, argv);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "img_lossless_enc: erro: %s\n", e.what());
        return 1;
    }
}
