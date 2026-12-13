// img_lossy_dec: reconstrói uma imagem (aproximada) a partir de um ficheiro do img_lossy_enc.
//
// Não precisa das opções tipo -colunas, -linhas, etc. porque já que estão no ficheiro.
#include <cstdio>
#include <exception>
#include <utility>

#include "include/cli.hpp"
#include "include/lossy.hpp"

using namespace img;

static const char* LY_DEC_USAGE = "uso: img_lossy_dec ficheiro_comprimido imagem_saida\n";

int main(int argc, char** argv) {
    try {
        Args a = parseArgs(argc, argv, 1, {}, {"h", "help"});
        if (a.has("h") || a.has("help") || a.pos.size() != 2) { std::fputs(LY_DEC_USAGE, stderr); return 2; }

        std::vector<uint8_t> in = readFile(a.pos[0]);
        Image im = lossyDecode(in);
        std::vector<uint8_t>().swap(in);    // liberta a memória antes de escrever
        saveImage(a.pos[1], im);            // cabeçalho (nos PGM/PPM) + píxeis
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "img_lossy_dec: erro: %s\n", e.what());
        return 1;
    }
}
