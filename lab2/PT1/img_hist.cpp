#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <climits> 

#include "imgs.hpp"

static const char* help =
    "img_hist [opções] imagem\n"
    "  Calcula e desenha o histograma dos valores dos píxeis (por canal, em PPM) e imprime\n"
    "  a entropia de 1.ª ordem e as entropias das diferenças horizontais e verticais.\n\n"
    "  [opções]:\n"
    "  -bits A-B        analisa apenas os bits A..B de cada amostra (0 = bit menos significativo);\n"
    "                   ex.: -bits 0-5 usa os seis bits inferiores\n"
    "  -o <name>.svg    ficheiro do gráfico (por omissão: <imagem>.hist.svg)\n"
    "  -diff            desenha também os histogramas das diferenças horizontais e verticais\n"
    "  -log             eixo vertical logarítmico\n"
    "  -csv <name>.csv  grava os histogramas em CSV (valor, contagem por canal)\n"
    "  -ascii           desenha também um histograma resumido no terminal\n"
    "  -noplot          não grava o gráfico\n"
    "  RAW: -rows L -cols C [-bpp 16 [-be|-le]]   (16 bits sem -be/-le: big-endian)\n";


//readFile
std::vector<uint8_t> readFile(const std::string & name){
    //Abrir o file
    FILE* f = std::fopen(name.c_str(), "rb");
    if (!f) throw std::runtime_error("Não foi possível abrir '" + name + "', tenta ver o que se passa.\nBoa sorte :)");
    
    //Ler o file
    std::vector<uint8_t> buffer;
    if (std::fseek(f, 0, SEEK_END) == 0) { // Caso seja possível posicionar a entrada (opção mais rápida)
        long n = std::ftell(f);
        std::fseek(f, 0, SEEK_SET);
        if (n > 0) {
            buffer.resize((size_t)n);
            size_t got = std::fread(buffer.data(), 1, buffer.size(), f);
            buffer.resize(got);
        }
    } else {                      // Caso não seja possível posicionar a entrada (last resort: pipe)
        uint8_t tmp[65536];
        size_t got;
        while ((got = std::fread(tmp, 1, sizeof tmp, f)) > 0) buffer.insert(buffer.end(), tmp, tmp + got);
    }
    //Fechar o file
    std::fclose(f);
    return buffer;
}

//writeFile
void writeFile(const std::string & name, const uint8_t* data, size_t i){
    //Abrir o file (para escrever em binário)
    FILE* f = std::fopen(name.c_str(), "wb");
    if (!f) throw std::runtime_error("Não foi possível criar '" + name + "', ... acho que não deves permissões");
    //Escrever no file
    if (i && std::fwrite(data, 1, i, f) != i) {
        std::fclose(f);
        throw std::runtime_error("Erro de escrita em '" + name + "'");
    }
    //Fechar o file
    std::fclose(f);
}


//entropia (formula: H = -sum(p*log2(p)) para cada valor de p)
static double entropia(const std::vector<uint64_t> & h) {
    //Calcular a entropia
    double tot = 0;
    for (uint64_t c : h) tot += (double)c; // total de amostras
    if (tot <= 0) return 0; // se não houver amostras, então a entropia é 0
    double H = 0;
    for (uint64_t c : h)
        if (c) { 
            double p = c / tot; 
            H -= p * std::log2(p); // -p log2(p)
        }
    return H;
}

//Estrutura para guardar um SVG
struct Svg {
    std::string s;
    void add(const char* fmt, ...) __attribute__((format(printf, 2, 3))) {
        char buf[1024];
        char buffer[1024];   // [acrescentado] as linhas abaixo usam 'buffer', que não existia
        (void)buf;           // [acrescentado] 'buf' deixou de ser usado; isto cala o aviso do compilador
        va_list ap;
        va_start(ap, fmt); 
        std::vsnprintf(buffer, sizeof buffer, fmt, ap); // escreve para buffer, com o formato fmt e os argumentos ap
        va_end(ap);
        s += buffer;
    }
};

//fmtCount formata um número para ser mais legível
static std::string fmtCount(double v) {
    char b[32];
    if (v >= 1e6) std::snprintf(b, sizeof b, "%.3gM", v / 1e6);
    else if (v >= 1e4) std::snprintf(b, sizeof b, "%.3gk", v / 1e3);
    else std::snprintf(b, sizeof b, "%.0f", v);
    return b;
}


static void panel(Svg& g, double x0, double y0, double pw, double ph,
                  const std::vector<uint64_t>& h, long xmin,
                  const std::string& title, const char* color, bool logY) {
    // margens e área útil do gráfico
    const double ml = 58, mr = 12, mt = 26, mb = 30;
    const double ax = x0 + ml, ay = y0 + mt;
    const double aw = pw - ml - mr, ah = ph - mt - mb;
    const double base = ay + ah;                 // linha do eixo X
    const int ticks = 4;

    // moldura e título
    g.add("<rect x='%.1f' y='%.1f' width='%.1f' height='%.1f' fill='#ffffff' stroke='#888888' stroke-width='0.8'/>\n", ax, ay, aw, ah);
    g.add("<text x='%.1f' y='%.1f' font-size='12' font-weight='bold' fill='#222222'>%s</text>\n", ax, ay - 8, title.c_str());

    const size_t nb = h.size();
    if (nb == 0) return ;                         // não tem nada para desenhar

    // agrupa os valores em 1024 colunas no máximo, senão sobrecarregasse o SVG
    const size_t group = (nb + 1023) / 1024;     // >= 1 porque nb > 0
    const size_t cols  = (nb + group - 1) / group;
    std::vector<double> col(cols, 0.0);
    for (size_t i = 0; i < nb; i++) col[i / group] += (double)h[i];

    double ymax = 1;                             // o mínimo de 1 evita a divisão por zero
    for (double v : col) ymax = std::max(ymax, v);
    const double lmax = std::log10(ymax + 1);

    // fração da altura [0, 1] para um valor
    auto Y = [&](double v) {return logY ? std::log10(v + 1) / lmax : v / ymax;};

    // grelha e escala vertical
    for (int t = 0; t <= ticks; t++) {
        const double f = (double)t / ticks, yy = base - f * ah;
        const double val = logY ? std::pow(10.0, f * lmax) - 1 : f * ymax;
        if (t > 0 && t < ticks)
            g.add("<line x1='%.1f' y1='%.1f' x2='%.1f' y2='%.1f' stroke='#9b9090' stroke-width='0.6'/>\n", ax, yy, ax + aw, yy);
        g.add("<text x='%.1f' y='%.1f' font-size='10' text-anchor='end' fill='#191717'>%s</text>\n", ax - 5, yy + 3.5, fmtCount(val).c_str());
    }

    // barras
    const double bw = aw / cols;
    g.s += "<path d='";
    for (size_t i = 0; i < cols; i++) {
        if (col[i] == 0) continue;
        const double hh = std::max(0.4, Y(col[i]) * ah);   // altura mínima visível
        g.add("M%.2f %.2fv%.2fh%.2fv%.2fz", ax + i * bw, base, -hh, bw, hh);
    }
    g.add("' fill='%s'/>\n", color);

    // escala horizontal
    long prev = LONG_MIN;
    for (int t = 0; t <= ticks; t++) {
        const long val = xmin + (long)std::llround((double)t / ticks * (double)(nb - 1));
        if (val == prev) continue;               // evita marcas repetidas com poucos valores
        prev = val;
        const double xx = ax + (val - xmin + 0.5) / (double)nb * aw;
        g.add("<line x1='%.1f' y1='%.1f' x2='%.1f' y2='%.1f' stroke='#555555' stroke-width='0.8'/>\n", xx, base, xx, base + 4);
        g.add("<text x='%.1f' y='%.1f' font-size='10' text-anchor='middle' fill='#333333'>%ld</text>\n", xx, base + 15, val);
    }

    if (group > 1)
        g.add("<text x='%.1f' y='%.1f' font-size='9' text-anchor='end' fill='#777777'>%zu valores por coluna</text>\n", ax + aw, ay - 8, group);
}

//asciiHist (desenha um histograma no terminal)
static void asciiHist(const std::vector<uint64_t>& h, const char* name) {
    //preparar o histograma para ser desenhado no terminal
    const int cols = 64, rows = 8;
    std::vector<double> c(cols, 0);
    for (size_t i = 0; i < h.size(); i++) c[i * cols / h.size()] += (double)h[i];
    double mx = 1;
    for (double v : c) mx = std::max(mx, v);
    std::printf("  histograma (%s), %zu valores em %d colunas:\n", name, h.size(), cols);
    //desenha o histograma
    for (int r = rows; r >= 1; r--) {
        std::fputs("  |", stdout);
        for (int i = 0; i < cols; i++) std::fputc(c[i] / mx * rows >= r - 0.5 ? '#' : ' ', stdout);
        std::fputs("|\n", stdout);
    }
}


int main(int argc, char** argv) {
    // Argumentos (-bits, -o, -csv. Opções sem valor: -diff, -log, -ascii, -noplot, -h/-help)
    Args a = parseArgs(argc, argv, 1, {"bits", "o", "csv"}, {"diff", "log", "ascii", "noplot", "h", "help"});
    //help
    if (a.has("h") || a.has("help") || a.pos.size() != 1) {
        std::fputs(help, stderr);
        return 2;
    }
    // RAW de 16 bits sem ordem de bytes indicada: assumimos que é big-endian
    if (a.raw.given() && a.raw.bpp == 16 && a.raw.endian < 0) a.raw.endian = 1;

    const std::string& path = a.pos[0];
    Image im = loadImage(path, a.raw);
    const int nc = im.nch, w = im.w, h = im.h;

    // Intervalo de bits a analisar
    int depth = 1;
    while ((1 << depth) - 1 < im.maxval) depth++;
    int lo = 0, hi = depth - 1;

    if (a.has("bits")) {
        // Aceita "A-B", "A:B" ou só "A", o %c final apanha o lixo a seguir ao número
        const std::string b = a.str("bits");
        char sep, extra;
        const int n = std::sscanf(b.c_str(), "%d%c%d%c", &lo, &sep, &hi, &extra);
        if (n == 1) hi = lo;
        else if (n != 3 || (sep != '-' && sep != ':'))
            throw std::runtime_error("-bits: formato esperado A-B (ex.: 0-5)");
        if (lo > hi) std::swap(lo, hi);
        if (lo < 0 || hi >= im.depthBits())
            throw std::runtime_error("-bits: o intervalo tem de estar entre 0 e " + std::to_string(im.depthBits() - 1));
    }
    const int nb = hi - lo + 1;            // número de bits analisados
    const uint32_t mask = (1u << nb) - 1;  // nb bits a 1
    const int nvals = 1 << nb;             // número de valores possíveis
    const int off = nvals - 1;             // desvio para indexar diferenças negativas

    // Histogramas
    // hv: valores; hh: diferenças horizontais (pixel - vizinho da esquerda);
    // hd: diferenças verticais (pixel - vizinho de cima);
    // As diferenças vão de -(nvals-1) a nvals-1: 2*nvals-1 posições, com o zero em 'off'
    std::vector<uint64_t> hv[3], hh[3], hd[3];
    for (int c = 0; c < nc; c++) {
        hv[c].assign(nvals, 0);
        hh[c].assign(2 * nvals - 1, 0);
        hd[c].assign(2 * nvals - 1, 0);
    }

    // Percorre a imagem linha a linha, para guardar só a linha atual e a anterior já com os bits [lo, hi] extraídos.
    const size_t rowLen = (size_t)w * nc;
    std::vector<int32_t> prev(rowLen), cur(rowLen);
    for (int y = 0; y < h; y++) {
        const size_t base = (size_t)y * rowLen;
        for (size_t i = 0; i < rowLen; i++)
            cur[i] = (int32_t)(((uint32_t)im.get(base + i) >> lo) & mask);

        for (int c = 0; c < nc; c++) {
            uint64_t* V = hv[c].data();
            uint64_t* H = hh[c].data() + off;
            uint64_t* D = hd[c].data() + off;
            // Amostras do canal c: posições c, c+nc, c+2nc, etc
            for (size_t i = c; i < rowLen; i += nc) {
                V[cur[i]]++;
                if (i >= (size_t)nc) H[cur[i] - cur[i - nc]]++;  // tem vizinho à esquerda
                if (y > 0)           D[cur[i] - prev[i]]++;      // tem vizinho em cima
            }
        }
        prev.swap(cur);
    }

    // Com as entropias calculadas uma só vez
    double Hv[3], Hh[3], Hd[3];
    for (int c = 0; c < nc; c++) {
        Hv[c] = entropia(hv[c]);
        Hh[c] = entropia(hh[c]);
        Hd[c] = entropia(hd[c]);
    }

    static const char* rgb[3]    = {"R", "G", "B"};
    static const char* colors[3] = {"#c0392b", "#1e8449", "#2456a6"};

    // Resumo
    const char* fmtName = im.fmt == Format::RAW ? "RAW" : im.fmt == Format::PGM ? "PGM" : "PPM";
    std::printf("Imagem: %s  (%s, %d x %d, %d canal(is), %d bits por amostra, maxval %d)\n",
                path.c_str(), fmtName, w, h, nc, im.depthBits(), im.maxval);
    if (im.fmt == Format::RAW && im.bytesPerSample == 2)
        std::printf("Ordem dos bytes: %s\n", im.bigEndian ? "big-endian" : "little-endian");
    std::printf("Bits analisados: %d-%d (%d bits, %d valores possíveis)\n", lo, hi, nb, nvals);
    std::printf("%-6s %12s %14s %14s   [bits por amostra]\n", "Canal", "H(valores)", "H(dif. horiz.)", "H(dif. vert.)");
    for (int c = 0; c < nc; c++)
        std::printf("%-6s %12.4f %14.4f %14.4f\n", nc == 1 ? "Y" : rgb[c], Hv[c], Hh[c], Hd[c]);

    if (a.has("ascii"))
        for (int c = 0; c < nc; c++) asciiHist(hv[c], nc == 1 ? "valores" : rgb[c]);

    //CSV (opcional)
    if (a.has("csv")) {
        const std::string csv = a.str("csv");
        FILE* f = std::fopen(csv.c_str(), "w");
        if (!f) throw std::runtime_error("não foi possível criar '" + csv + "'");
        std::fputs(nc == 1 ? "valor,contagem\n" : "valor,R,G,B\n", f);
        for (int v = 0; v < nvals; v++) {
            std::fprintf(f, "%d", v);
            for (int c = 0; c < nc; c++) std::fprintf(f, ",%llu", (unsigned long long)hv[c][v]);
            std::fputc('\n', f);
        }
        std::fclose(f);
        std::printf("Histograma (CSV) gravado em %s\n", csv.c_str());
    }

    // Gráfico SVG 
    // Com -diff, cada linha leva também os histogramas das diferenças horizontais e verticais
    if (!a.has("noplot")) {
        const std::string out = a.str("o", path + ".hist.svg");
        const bool diff = a.has("diff"), logY = a.has("log");
        const int ncol = diff ? 3 : 1;
        const double pw = diff ? 400 : 760, ph = 230, head = 34;  // tamanho do painel e do cabeçalho
        const double W = pw * ncol + 20, Ht = head + ph * nc + 10;

        // Desenha o SVG
        Svg g;
        g.add("<?xml version='1.0' encoding='UTF-8'?>\n<svg xmlns='http://www.w3.org/2000/svg' width='%.0f' height='%.0f' "
              "viewBox='0 0 %.0f %.0f' font-family='Helvetica,Arial,sans-serif'>\n<rect width='100%%' height='100%%' fill='#fafafa'/>\n",
              W, Ht, W, Ht); 

        // Nome do ficheiro sem diretório, com os caracteres especiais de XML trocados por '_'
        std::string name = path.substr(path.find_last_of("/\\") + 1);
        for (char& ch : name) if (ch == '<' || ch == '>' || ch == '&') ch = '_';
        g.add("<text x='14' y='22' font-size='14' fill='#111111'>%s — %d x %d, bits %d-%d%s</text>\n",
              name.c_str(), w, h, lo, hi, logY ? " (escala log)" : "");

        for (int c = 0; c < nc; c++) {
            const double y0 = head + c * ph;
            const char* cn  = nc == 1 ? "Valores" : rgb[c];
            const char* col = nc == 1 ? "#332e2e" : colors[c];
            char t[160];

            std::snprintf(t, sizeof t, "%s%s  H = %.3f bits", cn, nc == 1 ? "" : " (valores)", Hv[c]);
            panel(g, 10, y0, pw, ph, hv[c], 0, t, col, logY);

            if (diff) {  // o eixo X das diferenças começa em -(nvals-1)
                std::snprintf(t, sizeof t, "%s: dif. horizontal  H = %.3f", cn, Hh[c]);
                panel(g, 10 + pw, y0, pw, ph, hh[c], -(long)off, t, col, logY);
                std::snprintf(t, sizeof t, "%s: dif. vertical  H = %.3f", cn, Hd[c]);
                panel(g, 10 + 2 * pw, y0, pw, ph, hd[c], -(long)off, t, col, logY);
            }
        }
        g.s += "</svg>\n";
        writeFile(out, (const uint8_t*)g.s.data(), g.s.size());
        std::printf("Gráfico gravado em %s\n", out.c_str());
    }
    return 0;
}