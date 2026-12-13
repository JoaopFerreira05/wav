// img_lossless_dec: recupera a imagem original a partir de um ficheiro do img_lossless_enc.
//
// Não precisa de opções (nem nos RAW): dimensões, bits e ordem dos bytes estão no ficheiro.
#include <cstdio>
#include <exception>
#include <utility>

#include "include/cli.hpp"
#include "include/lossless.hpp"

using namespace img;

static const char* LL_DEC_USAGE = "uso: img_lossless_dec ficheiro_comprimido imagem_saida\n";

int main(int argc, char** argv) {
    try {
        Args a = parseArgs(argc, argv, 1, {}, {"h", "help"});
        if (a.has("h") || a.has("help") || a.pos.size() != 2) { std::fputs(LL_DEC_USAGE, stderr); return 2; }

        std::vector<uint8_t> in = readFile(a.pos[0]);
        Image im = losslessDecode(in);
        std::vector<uint8_t>().swap(in);    // liberta a memória antes de escrever
        saveImage(a.pos[1], im);            // cabeçalho original + píxeis + bytes finais
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "img_lossless_dec: erro: %s\n", e.what());
        return 1;
    }
}
