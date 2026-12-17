#include <cstdio>
#include <exception>

#include "include/cli.hpp"
#include "include/lossy.hpp"

using namespace img;

static const char* LY_ENC_USAGE =
    "uso: img_lossy_enc [opções] -q QUALIDADE imagem ficheiro_comprimido\n"
    "  PGM/PPM:      img_lossy_enc -q 75 entrada.ppm saida.icy\n"
    "  RAW 8 bpp:    img_lossy_enc -q 75 -rows L -cols C entrada.raw saida.icy\n"
    "  RAW 16 bpp:   img_lossy_enc -q 75 -rows L -cols C -bpp 16 [-be|-le] entrada.raw saida.icy\n"
    "opções:\n"
    "  -q Q          qualidade, inteiro de 1 (ficheiro mais pequeno) a 100 (melhor qualidade); omissão: 75\n"
    "  -nohybrid     usa sempre a codificação por wavelets (não experimenta o modo preditivo)\n"
    "  -v            imprime estatísticas\n";

static int run(int argc, char** argv) {
    Args a = parseArgs(argc, argv, 1, {"q"}, {"nohybrid", "v", "h", "help"});
    if (a.has("h") || a.has("help") || a.pos.size() != 2) { std::fputs(LY_ENC_USAGE, stderr); return 2; }
    LossyParams p;
    p.quality = (int)a.num("q", 75);
    if (p.quality < 1 || p.quality > 100) throw std::runtime_error("-q tem de ser um inteiro entre 1 e 100");
    if (a.has("nohybrid")) p.hybrid = 0;
    if (a.raw.given() && a.raw.bpp == 16 && a.raw.endian < 0) {
        std::fputs("aviso: RAW de 16 bits sem -be/-le; a ordem dos bytes vai ser estimada\n", stderr);
    }
    Image im = loadImage(a.pos[0], a.raw);
    std::vector<uint8_t> out = lossyEncode(im, p);
    writeFile(a.pos[1], out.data(), out.size());
    if (a.has("v"))
        std::printf("%s: %d x %d, %d canal(is), q = %d: %zu -> %zu bytes (%.4f bits por píxel)\n", a.pos[0].c_str(), im.w, im.h,
                    im.nch, p.quality, im.header.size() + im.pix.size(), out.size(), 8.0 * out.size() / ((double)im.w * im.h));
    return 0;
}

// Opções inválidas, ficheiros em falta, etc.: mensagem simples em vez de "terminate called…"
int main(int argc, char** argv) {
    try {
        return run(argc, argv);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "img_lossy_enc: erro: %s\n", e.what());
        return 1;
    }
}
