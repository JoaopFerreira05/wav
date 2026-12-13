#!/usr/bin/env python3
"""Exercício 6: experiências que justificam as decisões do codec com perdas.

Cada experiência muda UM bloco do codificador e compara com a configuração final.
Como mudar um bloco altera ao mesmo tempo o tamanho e a qualidade, a comparação é feita
à mesma taxa: o PSNR de cada imagem é interpolado (em log da taxa) entre os -q medidos.

Uso: make experiencias     (só precisa de python3; demora alguns minutos)
Saída: resultados/experiencias.csv (todas as medições) e resultados/experiencias.md (tabelas)
"""
import csv, glob, gzip, math, os, shutil, subprocess, sys, tempfile
from statistics import mean

AQUI = os.path.dirname(os.path.abspath(__file__))
IMGS = os.path.join(AQUI, "..")
TOOL = os.path.join(AQUI, "bin", "experiencias")
OUT = os.path.join(AQUI, "resultados")

tmp = tempfile.mkdtemp()
kodak = []
for f in sorted(glob.glob(os.path.join(IMGS, "imgs-ppm/kodak/*.ppm.gz"))):
    dst = os.path.join(tmp, "kodak" + os.path.basename(f)[:2] + ".ppm")
    with gzip.open(f) as g, open(dst, "wb") as o:
        shutil.copyfileobj(g, o)
    kodak.append(dst)
PGM = sorted(glob.glob(os.path.join(IMGS, "imgs-pgm8/*.pgm")))
# arial.ppm fica de fora: é um desenho com poucas cores, não uma fotografia
PPM = [f for f in sorted(glob.glob(os.path.join(IMGS, "imgs-ppm/*.ppm"))) if "arial" not in f] + kodak
RAW = sorted(glob.glob(os.path.join(IMGS, "imgs-raw16/*.raw")))
# taxas de comparação, em bits por píxel (os PPM têm 3 canais, por isso taxas 2x maiores)
TAXAS = {"PGM": (0.25, 0.5, 1.0), "PPM": (0.5, 1.0, 2.0)}

linhas = []


def corre(nome, opcoes, ficheiros, raw=None):
    """Corre a ferramenta; devolve {imagem: [(q, bpp, psnr, t_enc, t_dec)]}."""
    res = {}
    for f in ficheiros:
        extra = []
        if raw:     # ...-1xLINHASxCOLUNAS.raw
            d = f.rsplit("-1x", 1)[1][:-4].split("x")
            extra = ["-rows", d[0], "-cols", d[1], "-bpp", "16", "-be"]
        out = subprocess.run([TOOL] + opcoes + extra + [f], capture_output=True, text=True, check=True).stdout
        for l in out.split():
            img, q, bpp, ps, te, td = l.split(",")
            res.setdefault(img, []).append((int(q), float(bpp), float(ps), float(te), float(td)))
            linhas.append([nome, img, q, bpp, ps, te, td])
    return res


def psnr_a(pontos, taxa):
    """PSNR à taxa pedida, interpolado entre os dois -q vizinhos (None se a taxa ficar fora)."""
    p = sorted((b, s) for _, b, s, _, _ in pontos if s < 99)
    for (b0, s0), (b1, s1) in zip(p, p[1:]):
        if b0 <= taxa <= b1 and b1 > b0:
            return s0 + (s1 - s0) * (math.log(taxa) - math.log(b0)) / (math.log(b1) - math.log(b0))
    return None


def medias(res, conj):
    """PSNR médio às taxas de comparação (só imagens em que a taxa foi atingida)."""
    out = []
    for t in TAXAS[conj]:
        v = [psnr_a(p, t) for p in res.values()]
        v = [x for x in v if x is not None]
        out.append(mean(v) if v else float("nan"))
    return out


def tempo(res):
    """Tempo médio de codificação e descodificação (ms por megapíxel não se aplica: ms por imagem)."""
    t = [(te, td) for p in res.values() for _, _, _, te, td in p]
    return 1000 * mean(a for a, _ in t), 1000 * mean(b for _, b in t)


md = []


def tabela(titulo, cab, rows, nota):
    md.append("### " + titulo + "\n\n" + nota + "\n\n| " + " | ".join(cab) + " |\n|" + "---|" * len(cab) + "\n")
    md.extend("| " + " | ".join(r) + " |\n" for r in rows)
    md.append("\n")
    print("\n" + titulo, file=sys.stderr)
    for r in rows:
        print("   ", " | ".join(r), file=sys.stderr)


def ablacao(titulo, variantes, conjuntos, nota):
    """Uma experiência: cada variante contra a final (a 1.ª da lista), às mesmas taxas."""
    cab = ["Variante"] + ["%s %s bpp" % (c, str(t).replace(".", ",")) for c in conjuntos for t in TAXAS[c]] + ["Cod. (ms)", "Desc. (ms)"]
    rows, ref = [], None
    for nome, op in variantes:
        vals, tt = [], []
        for c in conjuntos:
            r = corre(nome, op + ["-hybrid", "0"], PGM if c == "PGM" else PPM)
            vals += medias(r, c)
            tt.append(tempo(r))
        te, td = mean(a for a, _ in tt), mean(b for _, b in tt)
        if ref is None:
            ref = vals
            cel = ["%.2f dB" % v for v in vals]
        else:
            cel = ["%+.2f" % (v - r0) for v, r0 in zip(vals, ref)]
        rows.append([nome] + [c.replace(".", ",") for c in cel] + ["%.0f" % te, "%.0f" % td])
    tabela(titulo, cab, rows, nota)


NOTA = ("PSNR médio à mesma taxa. 1.ª linha: valores da configuração final; restantes: diferença "
        "face a ela (negativo = pior). Modo preditivo desligado, para medir só as wavelets.")

ablacao("1. Transformada: número de níveis da wavelet",
        [("5 níveis (final, automático)", []), ("4 níveis", ["-levels", "4"]), ("3 níveis", ["-levels", "3"]),
         ("1 nível", ["-levels", "1"]), ("sem wavelet (píxeis quantizados)", ["-levels", "0"])],
        ["PGM", "PPM"], NOTA)
ablacao("2. Transformada de cor (só PPM)",
        [("KLT calculada para cada imagem (final)", []), ("YCbCr fixo", ["-color", "1"]), ("RGB, sem transformada", ["-color", "0"])],
        ["PPM"], NOTA)
ablacao("3. Quantização com otimização taxa-distorção",
        [("lambda = 0,10 (final)", []), ("lambda = 0,05", ["-lambda", "50"]), ("lambda = 0,20", ["-lambda", "200"]),
         ("lambda = 0 (arredondamento simples)", ["-lambda", "0"])],
        ["PGM", "PPM"], NOTA)
ablacao("4. Modelação de contexto dos coeficientes",
        [("mistura de 4 modelos (final)", []), ("um só modelo", ["-ctx", "0"])],
        ["PGM", "PPM"], NOTA)

# 5. modo preditivo em qualidades altas: comparam-se os ficheiros com e sem ele
rows = []
for c, fs in (("PGM", PGM), ("PPM", PPM)):
    com, sem = corre("híbrido", [], fs), corre("só wavelets", ["-hybrid", "0"], fs)
    for q in (80, 90, 95, 100):
        def m(r, i):
            return mean(p[i] for v in r.values() for p in v if p[0] == q)
        def iguais(r):
            return sum(1 for v in r.values() for p in v if p[0] == q and p[2] >= 99)
        rows.append([c, str(q), "%.3f" % m(sem, 1), "%.2f" % m(sem, 2), "%.3f" % m(com, 1), "%.2f" % m(com, 2),
                     "%d de %d" % (iguais(com), len(fs))])
rows = [[x.replace(".", ",") for x in r] for r in rows]
tabela("5. Modo preditivo em qualidades altas",
       ["Conjunto", "-q", "Só wavelets: bpp", "PSNR", "Final (híbrido): bpp", "PSNR", "Imagens iguais à original"], rows,
       "Médias por imagem. PSNR de imagens iguais à original contado como 99 dB.")

# 6. o que o -q faz, na configuração final (é a curva usada no exercício 7)
rows = []
for c, fs, raw in (("PGM", PGM, False), ("PPM", PPM, False), ("RAW 16 bits", RAW, True)):
    r = corre("final", [], fs, raw)
    for q in (1, 10, 25, 50, 75, 90, 100):
        pts = [p for v in r.values() for p in v if p[0] == q]
        rows.append([c, str(q), ("%.3f" % mean(p[1] for p in pts)).replace(".", ","),
                     ("%.2f" % mean(p[2] for p in pts)).replace(".", ",")])
tabela("6. Efeito do -q (configuração final)", ["Conjunto", "-q", "bpp", "PSNR (dB)"], rows,
       "Médias por imagem. Nos RAW o PSNR usa o máximo de 65535, mas a maioria dos píxeis é muito mais baixa: "
       "não é comparável com o das imagens de 8 bits.")

os.makedirs(OUT, exist_ok=True)
with open(os.path.join(OUT, "experiencias.csv"), "w", newline="") as f:
    w = csv.writer(f)
    w.writerow(["variante", "imagem", "q", "bpp", "psnr", "t_enc", "t_dec"])
    w.writerows(linhas)
with open(os.path.join(OUT, "experiencias.md"), "w") as f:
    f.write("# Exercício 6: resultados das experiências\n\nGerado por `make experiencias`. %d imagens PGM, %d PPM "
            "(incluindo as %d Kodak) e %d RAW.\n\n" % (len(PGM), len(PPM), len(kodak), len(RAW)) + "".join(md))
shutil.rmtree(tmp)
print("\nResultados em resultados/experiencias.md e resultados/experiencias.csv", file=sys.stderr)
