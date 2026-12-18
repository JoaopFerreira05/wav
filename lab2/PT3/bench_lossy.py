"""Exercício 7: compara o nosso codec com perdas com JPEG, JPEG 2000 e WebP.

Para cada imagem, codec e nível de qualidade mede: taxa (bits por píxel), PSNR face ao original,
tempo de codificação e descodificação e memória máxima (/usr/bin/time). Depois interpola o PSNR
de cada imagem para taxas fixas (em escala logarítmica da taxa) e faz a média, para comparar os
codecs à mesma taxa.

Uso (na pasta PT3, depois de "make"):
    python3 bench_lossy.py                        # 7 PGM e 12 PPM de ../imgs-*
    python3 bench_lossy.py ../imgs-ppm/lena.ppm   # só algumas imagens

Codecs (todos com 12 níveis de qualidade):
    nosso      bin/img_lossy_enc -q Q / bin/img_lossy_dec
    jpeg       Pillow (libjpeg), qualidade Q, sem subamostragem de cor (4:4:4)
    jpeg2000   Pillow (OpenJPEG), wavelet 9/7 irreversível, razão de compressão fixa
    webp       Pillow (libwebp), qualidade Q, método 4 (cor em 4:2:0)

Os codecs do Pillow correm num processo próprio, para a memória poder ser medida; o tempo é medido
dentro do processo, só à volta da operação, e à memória subtrai-se a de um processo Python vazio.
O nosso codec é um programa independente: o tempo inclui o arranque do processo.

Resultados: resultados/lossy.csv (cada medição) e resultados/lossy.md (médias).
"""
import argparse, csv, glob, math, os, re, statistics, subprocess, sys, tempfile, time
import numpy as np
from PIL import Image

AQUI = os.path.dirname(os.path.abspath(__file__))
IMGS = os.path.join(AQUI, "..")
SCRIPT = os.path.abspath(__file__)

QUALIDADES = [1, 5, 10, 20, 30, 40, 50, 60, 70, 80, 90, 95]
RAZOES_J2K = [400, 200, 120, 80, 60, 40, 30, 20, 14, 10, 7, 5]     # tamanho original / comprimido
TAXAS = {"PGM": (0.25, 0.5, 1.0), "PPM": (0.5, 1.0, 2.0)}


# ----------------------------------------------------------------------------------------------
# Modo "ajudante": codifica ou descodifica com o Pillow e escreve "T <segundos>" no stdout.
# ----------------------------------------------------------------------------------------------
def ajudante(acao, codec, param, src, dst):
    if acao == "noop":
        return
    if acao == "enc":
        im = Image.open(src)
        im.load()
        p = int(param)
        t = time.perf_counter()
        if codec == "jpeg":
            im.save(dst, "JPEG", quality=p, subsampling=0)
        elif codec == "jpeg2000":
            im.save(dst, "JPEG2000", irreversible=True, quality_mode="rates", quality_layers=[p],
                    **({"mct": 1} if im.mode == "RGB" else {}))
        else:
            im.save(dst, "WEBP", quality=p, method=4)
    else:
        t = time.perf_counter()
        im = Image.open(src)
        im.load()
        im.save(dst)                       # PNM: o formato vem da extensão (.pgm/.ppm)
    print("T", time.perf_counter() - t)


# ----------------------------------------------------------------------------------------------
def medir(cmd):
    """Corre cmd (lista); devolve (segundos, MB). Usa o tempo interno se o processo o indicar."""
    with tempfile.NamedTemporaryFile(delete=False) as m:
        mem = m.name
    t = time.perf_counter()
    p = subprocess.run(["/usr/bin/time", "-f", "%M", "-o", mem] + cmd, capture_output=True)
    t = time.perf_counter() - t
    kb = int(open(mem).read().split()[-1])
    os.remove(mem)
    if p.returncode != 0:
        raise RuntimeError(f"{cmd[0]} terminou com código {p.returncode}")
    m = re.search(rb"^T ([\d.e-]+)", p.stdout, re.M)
    return (float(m.group(1)) if m else t), kb / 1024


def psnr(a, b):
    mse = np.mean((a.astype(np.float64) - b.astype(np.float64)) ** 2)
    return 99.0 if mse == 0 else 10 * math.log10(255.0 ** 2 / mse)


def psnr_a(pontos, taxa):
    """PSNR à taxa pedida, interpolado entre os dois pontos vizinhos (None se ficar fora)."""
    p = sorted((b, s) for b, s in pontos if s < 99)
    for (b0, s0), (b1, s1) in zip(p, p[1:]):
        if b0 <= taxa <= b1 and b1 > b0:
            return s0 + (s1 - s0) * (math.log(taxa) - math.log(b0)) / (math.log(b1) - math.log(b0))
    return None


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--enc", default=os.path.join(AQUI, "bin", "img_lossy_enc"))
    ap.add_argument("--dec", default=os.path.join(AQUI, "bin", "img_lossy_dec"))
    ap.add_argument("--saida", default=os.path.join(AQUI, "resultados"))
    ap.add_argument("imagens", nargs="*")
    a = ap.parse_args()
    imagens = a.imagens or (sorted(glob.glob(os.path.join(IMGS, "imgs-pgm8/*.pgm"))) +
                            sorted(glob.glob(os.path.join(IMGS, "imgs-ppm/*.ppm"))))
    py = [sys.executable, SCRIPT]
    base = medir(py + ["noop", "-", "0", "-", "-"])[1]        # memória de um Python vazio
    codecs = ["nosso", "jpeg2000", "webp", "jpeg"]
    tmp = tempfile.mkdtemp(prefix="bench_ly_")

    linhas = []
    for img in imagens:
        nome = os.path.basename(img)
        conj = "PGM" if img.endswith(".pgm") else "PPM"
        orig = np.array(Image.open(img))
        pixels = orig.shape[0] * orig.shape[1]
        ext = os.path.splitext(img)[1]
        for c in codecs:
            params = RAZOES_J2K if c == "jpeg2000" else QUALIDADES
            for prm in params:
                comp = os.path.join(tmp, "comp")
                dec = os.path.join(tmp, "dec" + ext)
                if c == "nosso":
                    enc_cmd, dec_cmd = [a.enc, "-q", str(prm), img, comp], [a.dec, comp, dec]
                else:
                    enc_cmd, dec_cmd = py + ["enc", c, str(prm), img, comp], py + ["dec", c, "0", comp, dec]
                try:
                    te, me = medir(enc_cmd)
                    td, md = medir(dec_cmd)
                except RuntimeError as e:
                    print(f"{nome}: {c} {prm}: erro ({e})")
                    continue
                if c != "nosso":
                    me, md = max(0.0, me - base), max(0.0, md - base)
                d = np.array(Image.open(dec))
                if orig.ndim == 2 and d.ndim == 3:
                    d = d[..., 0]
                bpp = os.path.getsize(comp) * 8 / pixels
                linhas.append([nome, conj, c, prm, bpp, psnr(orig, d), te, td, me, md])
            r = [x for x in linhas if x[0] == nome and x[2] == c]
            print(f"{nome:24} {c:9} {min(x[4] for x in r):6.3f}-{max(x[4] for x in r):6.3f} bpp  "
                  f"{min(x[5] for x in r):5.2f}-{max(x[5] for x in r):5.2f} dB  "
                  f"cod {1000 * statistics.mean(x[6] for x in r):6.1f} ms  desc {1000 * statistics.mean(x[7] for x in r):6.1f} ms")

    os.makedirs(a.saida, exist_ok=True)
    with open(os.path.join(a.saida, "lossy.csv"), "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["imagem", "conjunto", "codec", "parametro", "bpp", "psnr", "t_enc", "t_dec", "mem_enc_MB", "mem_dec_MB"])
        w.writerows(linhas)

    md = ["# Exercício 7: médias por conjunto\n",
          "Gerado por `bench_lossy.py`. PSNR (dB) interpolado à mesma taxa em cada imagem e depois médio. "
          "Tempo e memória: médias de todas as qualidades. Codecs do Pillow: tempo só da operação e "
          "memória acima de um processo Python vazio.\n"]
    print()
    for conj, taxas in TAXAS.items():
        md.append("| %s | " % conj + " | ".join("%s bpp" % str(t).replace(".", ",") for t in taxas) +
                  " | Cod. (ms) | Desc. (ms) | Mem. cod. (MB) | Mem. desc. (MB) |")
        md.append("|---|" + "---|" * (len(taxas) + 4))
        for c in codecs:
            r = [x for x in linhas if x[1] == conj and x[2] == c]
            if not r:
                continue
            vals = []
            for t in taxas:
                v = [psnr_a([(x[4], x[5]) for x in r if x[0] == i], t) for i in sorted({x[0] for x in r})]
                v = [x for x in v if x is not None]
                vals.append("%.2f (%d)" % (statistics.mean(v), len(v)) if v else "—")
            tm = [1000 * statistics.mean(x[i] for x in r) for i in (6, 7)] + [statistics.mean(x[i] for x in r) for i in (8, 9)]
            md.append(f"| {c} | " + " | ".join(vals) + " | %.0f | %.0f | %.1f | %.1f |" % tuple(tm))
            print(f"{conj} {c:9} " + "  ".join(vals) + "   cod %.0f ms  desc %.0f ms  mem %.1f/%.1f MB" % tuple(tm))
        md.append("")
    md.append("Entre parênteses: número de imagens em que a taxa foi atingida.")
    with open(os.path.join(a.saida, "lossy.md"), "w") as f:
        f.write("\n".join(md) + "\n")
    print(f"\nResultados em {a.saida}/lossy.csv e lossy.md")


if __name__ == "__main__":
    if len(sys.argv) == 6 and sys.argv[1] in ("enc", "dec", "noop"):
        ajudante(*sys.argv[1:])
    else:
        main()
