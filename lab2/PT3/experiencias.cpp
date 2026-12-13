// experiencias: mede o codec com perdas para justificar as decisões de projeto (exercício 6).
// Para cada imagem e cada -q codifica, descodifica (em memória) e imprime uma linha CSV:
//   imagem,q,bpp,psnr,t_enc,t_dec
// As opções mudam um bloco do codificador (os valores por omissão são os do img_lossy_enc).
// Normalmente não se chama à mão: é o experiencias.py que a corre com cada variante.
#include <chrono>
#include <cmath>
#include <cstdio>
#include <exception>
#include <string>

#include "include/cli.hpp"
#include "include/lossy.hpp"

using namespace img;

static const char* USO =
    "uso: experiencias [opções] imagem...\n"
    "  -levels N   níveis da wavelet (0 = sem wavelet; omissão: automático)\n"
    "  -color N    cor: 0 = RGB, 1 = YCbCr, 2 = KLT (omissão)\n"
    "  -lambda X   peso da taxa na quantização, x1000 (0 = arredondar; omissão: 100)\n"
    "  -ctx N      contextos: 0 = um só modelo, 1 = mistura de 4 (omissão)\n"
    "  -hybrid N   1 = experimentar o modo preditivo (omissão), 0 = só wavelets\n"
    "  RAW: -rows L -cols C -bpp 16 -be (iguais para todas as imagens)\n";

static double agora() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// PSNR com o maior valor possível do ficheiro (255, 65535 ou o maxval do PGM/PPM), como no img_cmp
static double psnr(const Image& a, const Image& b) {
    double sse = 0;
    for (size_t i = 0; i < a.samples(); i++) { double d = a.get(i) - b.get(i); sse += d * d; }
    if (sse == 0) return 99.0;      // imagens iguais: valor fixo para as médias não darem infinito
    return 10 * std::log10((double)a.maxval * a.maxval * a.samples() / sse);
}

int main(int argc, char** argv) {
    try {
        Args a = parseArgs(argc, argv, 1, {"levels", "color", "lambda", "ctx", "hybrid"}, {"h", "help"});
        if (a.has("h") || a.has("help") || a.pos.empty()) { std::fputs(USO, stderr); return 2; }
        LossyParams p;
        p.levels = (int)a.num("levels", -1);
        p.colorMode = (int)a.num("color", 2);
        p.lambda = a.num("lambda", 100) / 1000.0;
        p.ctxMode = (int)a.num("ctx", 1);
        p.hybrid = (int)a.num("hybrid", 1);
        const int qs[] = {1, 5, 10, 15, 20, 25, 30, 35, 40, 45, 50, 55, 60, 65, 70, 75, 80, 85, 90, 95, 100};
        for (const std::string& f : a.pos) {
            Image im = loadImage(f, a.raw);
            for (int q : qs) {
                p.quality = q;
                double t0 = agora();
                std::vector<uint8_t> c = lossyEncode(im, p);
                double t1 = agora();
                Image d = lossyDecode(c);
                double t2 = agora();
                std::printf("%s,%d,%.6f,%.4f,%.5f,%.5f\n", f.substr(f.find_last_of('/') + 1).c_str(), q,
                            8.0 * c.size() / ((double)im.w * im.h), psnr(im, d), t1 - t0, t2 - t1);
            }
        }
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "experiencias: erro: %s\n", e.what());
        return 1;
    }
}
