"""Exercício 5: compara o nosso codec sem perdas com outros codecs.

Mede, para cada imagem e cada codec: taxa (bits por píxel), tempo de codificação e descodificação
e memória máxima (/usr/bin/time). Confirma também que a imagem descodificada é igual à original.

Uso (na pasta PT2, depois de "make"):
    python3 bench_lossless.py                      # todas as imagens de ../imgs-*
    python3 bench_lossless.py ../imgs-pgm8/*.pgm   # só algumas
    python3 bench_lossless.py --rep 3              # mediana de 3 tempos por medição

Os RAW têm de ter o formato no nome (...-1xLINHASxCOLUNAS.raw, 16 bits big-endian); as Kodak
(.ppm.gz) são descomprimidas para uma pasta temporária.

Codecs (os que não estiverem instalados são saltados):
    nosso      bin/img_lossless_enc / bin/img_lossless_dec
    jpeg-xl    cjxl -d 0 / djxl
    webp       Pillow, lossless, method 4 (só 8 bits)
    jpeg2000   Pillow, wavelet 5/3 reversível, com transformada de cor nas imagens RGB
    png        Pillow, compress_level 9
    jpeg-ls    imagecodecs (CharLS)
    xz         xz -9
    zstd       zstd -19

Os codecs que correm em Python (webp, jpeg2000, png, jpeg-ls) são lançados num processo próprio,
para a memória poder ser medida. Para não os penalizar com o arranque do Python:
  - o tempo é medido dentro do processo, só à volta da codificação ou descodificação;
  - à memória subtrai-se a de um processo Python que só carrega as mesmas bibliotecas.
Os restantes são programas independentes: o tempo inclui o arranque do processo.

Resultados: resultados/lossless.csv (por imagem) e resultados/lossless.md (médias).
"""
import argparse, csv, gzip, os, re, shutil, statistics, subprocess, sys, tempfile, time
import numpy as np
from PIL import Image

AQUI = os.path.dirname(os.path.abspath(__file__))
IMGS = os.path.join(AQUI, "..")
SCRIPT = os.path.abspath(__file__)

# ----------------------------------------------------------------------------------------------
# Modo "ajudante": o script chama-se a si próprio para correr os codecs que existem em Python.
# Escreve no stdout "T <segundos>" com o tempo da operação, sem contar o arranque do Python.
# ----------------------------------------------------------------------------------------------
PIL_OPCOES = {
    "png": ("PNG", dict(compress_level=9)),
    "webp": ("WEBP", dict(lossless=True, method=4)),
    "jpeg2000": ("JPEG2000", dict(irreversible=False)),
}


def ajudante(acao, codec, src, dst):
    if acao == "noop":
        if codec == "jpeg-ls":
            import imagecodecs  # noqa: F401  (só para medir a memória base)
        return
    if acao == "enc":
        a = np.load(src)
        t = time.perf_counter()
        if codec == "jpeg-ls":
            import imagecodecs
            dados = imagecodecs.jpegls_encode(a)
            with open(dst, "wb") as f:
                f.write(dados)
        else:
            fmt, kw = PIL_OPCOES[codec]
            if codec == "jpeg2000" and a.ndim == 3:
                kw = dict(kw, mct=1)        # transformada de cor reversível (RCT)
            Image.fromarray(a).save(dst, fmt, **kw)
    else:
        t = time.perf_counter()
        if codec == "jpeg-ls":
            import imagecodecs
            with open(src, "rb") as f:
                a = imagecodecs.jpegls_decode(f.read())
        else:
            a = np.array(Image.open(src))
        np.save(dst, a)
    print("T", time.perf_counter() - t)


# ----------------------------------------------------------------------------------------------
# Leitura das imagens
# ----------------------------------------------------------------------------------------------
def dims_raw(path):
    m = re.search(r"-1x(\d+)x(\d+)\.raw$", path)
    if not m:
        raise ValueError(f"{path}: nome sem ...-1xLINHASxCOLUNAS.raw")
    return int(m.group(1)), int(m.group(2))     # linhas, colunas


def ler(path, raw=None):
    """Imagem como matriz numpy (uint8 ou uint16). raw = (linhas, colunas) para RAW de 16 bits."""
    if raw:
        return np.fromfile(path, ">u2").reshape(raw).astype(np.uint16)
    if path.endswith(".npy"):
        return np.load(path)
    a = np.array(Image.open(path))
    return a.astype(np.uint16) if a.dtype == np.int32 else a


def gravar_pnm(path, a):
    """PGM/PPM binário (16 bits em big-endian), usado como entrada do cjxl."""
    canais = 3 if a.ndim == 3 else 1
    maxval = 65535 if a.dtype == np.uint16 else 255
    with open(path, "wb") as f:
        f.write(b"P%d\n%d %d\n%d\n" % (6 if canais == 3 else 5, a.shape[1], a.shape[0], maxval))
        f.write(a.astype(">u2").tobytes() if maxval > 255 else a.tobytes())


# ----------------------------------------------------------------------------------------------
# Medição
# ----------------------------------------------------------------------------------------------
def medir(cmd, saida=None):
    """Corre cmd (lista); devolve (segundos, MB, tempo interno ou None)."""
    with tempfile.NamedTemporaryFile(delete=False) as m:
        mem = m.name
    out = open(saida, "wb") if saida else subprocess.PIPE
    t = time.perf_counter()
    p = subprocess.run(["/usr/bin/time", "-f", "%M", "-o", mem] + cmd, stdout=out, stderr=subprocess.DEVNULL)
    t = time.perf_counter() - t
    if saida:
        out.close()
    kb = int(open(mem).read().split()[-1])
    os.remove(mem)
    if p.returncode != 0:
        raise RuntimeError(" ".join(cmd[:2]) + f" terminou com código {p.returncode}")
    interno = None
    if not saida and p.stdout:
        m = re.search(rb"^T ([\d.e-]+)", p.stdout, re.M)
        interno = float(m.group(1)) if m else None
    return (interno if interno is not None else t), kb / 1024


def conjunto(path):
    if path.endswith(".raw"):
        return "RAW 16 bits"
    if "kodak" in path:
        return "Kodak"
    return "PGM" if path.endswith(".pgm") else "PPM"


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--enc", default=os.path.join(AQUI, "bin", "img_lossless_enc"))
    ap.add_argument("--dec", default=os.path.join(AQUI, "bin", "img_lossless_dec"))
    ap.add_argument("--rep", type=int, default=1, help="repetições de cada medição (tempo = mediana)")
    ap.add_argument("--saida", default=os.path.join(AQUI, "resultados"))
    ap.add_argument("imagens", nargs="*")
    a = ap.parse_args()

    tmp = tempfile.mkdtemp(prefix="bench_ll_")
    imagens = a.imagens or (sorted(_glob("imgs-pgm8/*.pgm")) + sorted(_glob("imgs-ppm/*.ppm")) +
                            sorted(_glob("imgs-ppm/kodak/*.ppm.gz")) + sorted(_glob("imgs-raw16/*.raw")))
    py = [sys.executable, SCRIPT]

    # que codecs existem
    try:
        import imagecodecs  # noqa: F401
        tem_jls = True
    except ImportError:
        tem_jls = False
    codecs = ["nosso", "jpeg-xl", "webp", "jpeg2000", "png", "jpeg-ls", "xz", "zstd"]
    falta = {"jpeg-xl": not shutil.which("cjxl"), "jpeg-ls": not tem_jls,
             "xz": not shutil.which("xz"), "zstd": not shutil.which("zstd")}
    codecs = [c for c in codecs if not falta.get(c)]
    print("Codecs:", ", ".join(codecs), "| em falta:", ", ".join(c for c, f in falta.items() if f) or "nenhum")

    # memória de um processo Python que só carrega as bibliotecas (descontada aos codecs em Python)
    base = {c: medir(py + ["noop", c, "-", "-"])[1] for c in ("png", "jpeg-ls") if c in codecs}
    base_pil = base.get("png", 0)

    res = []
    for img in imagens:
        nome = os.path.basename(img)
        if img.endswith(".gz"):         # Kodak: descomprimir
            nome = "kodak" + nome[:2] + ".ppm"
            dst = os.path.join(tmp, nome)
            with gzip.open(img) as g, open(dst, "wb") as f:
                shutil.copyfileobj(g, f)
            img = dst
        raw = dims_raw(img) if img.endswith(".raw") else None
        orig = ler(img, raw)
        pixels = orig.shape[0] * orig.shape[1]
        npy = os.path.join(tmp, "orig.npy")
        np.save(npy, orig)
        pnm = os.path.join(tmp, "orig" + (".ppm" if orig.ndim == 3 else ".pgm"))
        gravar_pnm(pnm, orig)
        ext = os.path.splitext(img)[1]

        for c in codecs:
            if c == "webp" and orig.dtype == np.uint16:
                continue                # o WebP só aceita 8 bits
            comp = os.path.join(tmp, "comp")
            dec = os.path.join(tmp, "dec")
            if c == "nosso":
                opr = ["-rows", str(raw[0]), "-cols", str(raw[1]), "-bpp", "16", "-be"] if raw else []
                dec += ext
                enc_cmd, dec_cmd = [a.enc] + opr + [img, comp], [a.dec, comp, dec]
            elif c == "jpeg-xl":
                dec += ".ppm" if orig.ndim == 3 else ".pgm"
                enc_cmd, dec_cmd = ["cjxl", pnm, comp, "-d", "0", "--quiet"], ["djxl", comp, dec, "--quiet"]
            elif c in ("xz", "zstd"):
                dec += ext
                if c == "xz":
                    enc_cmd, dec_cmd = (["xz", "-9", "-c", img], comp), (["xz", "-d", "-c", comp], dec)
                else:
                    enc_cmd = ["zstd", "-19", "-q", "-f", img, "-o", comp]
                    dec_cmd = ["zstd", "-d", "-q", "-f", comp, "-o", dec]
            else:
                dec += ".npy"
                enc_cmd, dec_cmd = py + ["enc", c, npy, comp], py + ["dec", c, comp, dec]
            try:
                te, me, td, md = [], 0, [], 0
                for _ in range(a.rep):
                    t, m = medir(*enc_cmd) if isinstance(enc_cmd, tuple) else medir(enc_cmd)
                    te.append(t); me = max(me, m)
                    t, m = medir(*dec_cmd) if isinstance(dec_cmd, tuple) else medir(dec_cmd)
                    td.append(t); md = max(md, m)
            except RuntimeError as e:
                print(f"{nome}: {c}: erro ({e})")
                continue
            if c in ("png", "webp", "jpeg2000", "jpeg-ls"):
                b = base.get(c, base_pil)
                me, md = max(0.0, me - b), max(0.0, md - b)
            d = ler(dec, raw if (c in ("nosso", "xz", "zstd") and raw) else None)
            if orig.ndim == 2 and d.ndim == 3 and (d == d[..., :1]).all():
                d = d[..., 0]               # o WebP devolve cinzento como R = G = B
            ok = np.array_equal(orig.astype(np.int64), d.astype(np.int64))
            bpp = os.path.getsize(comp) * 8 / pixels
            r = [nome, conjunto(img), c, bpp, statistics.median(te), statistics.median(td), me, md, ok]
            res.append(r)
            print(f"{nome[:32]:32} {c:8} {bpp:7.3f} bpp  cod {1000 * r[4]:7.1f} ms  desc {1000 * r[5]:7.1f} ms  "
                  f"mem {me:5.1f}/{md:5.1f} MB  {'OK' if ok else 'ERRO: diferente do original'}")

    os.makedirs(a.saida, exist_ok=True)
    with open(os.path.join(a.saida, "lossless.csv"), "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["imagem", "conjunto", "codec", "bpp", "t_enc", "t_dec", "mem_enc_MB", "mem_dec_MB", "igual"])
        w.writerows(res)

    linhas = ["# Exercício 5: médias por conjunto\n",
              "Gerado por `bench_lossless.py`. Tempos em ms (mediana de %d medições), memória em MB.\n" % a.rep,
              "Codecs em Python: tempo só da operação e memória acima de um processo Python vazio.\n",
              "| Conjunto | Codec | Imagens | bpp | Cod. (ms) | Desc. (ms) | Mem. cod. (MB) | Mem. desc. (MB) | Iguais |",
              "|---|---|---|---|---|---|---|---|---|"]
    print("\nMédias:")
    for cj in dict.fromkeys(r[1] for r in res):
        for c in codecs:
            s = [r for r in res if r[1] == cj and r[2] == c]
            if not s:
                continue
            m = [statistics.mean(r[i] for r in s) for i in range(3, 8)]
            iguais = sum(r[8] for r in s)
            linhas.append(f"| {cj} | {c} | {len(s)} | {m[0]:.3f} | {1000 * m[1]:.0f} | {1000 * m[2]:.0f} | "
                          f"{m[3]:.1f} | {m[4]:.1f} | {iguais}/{len(s)} |")
            print(f"{cj:12} {c:8} {len(s):2} imgs  {m[0]:7.3f} bpp  cod {1000 * m[1]:6.0f} ms  desc {1000 * m[2]:6.0f} ms  "
                  f"mem {m[3]:5.1f}/{m[4]:5.1f} MB  iguais {iguais}/{len(s)}")
    with open(os.path.join(a.saida, "lossless.md"), "w") as f:
        f.write("\n".join(linhas) + "\n")
    shutil.rmtree(tmp, ignore_errors=True)
    print(f"\nResultados em {a.saida}/lossless.csv e lossless.md")


def _glob(padrao):
    import glob
    return glob.glob(os.path.join(IMGS, padrao))


if __name__ == "__main__":
    if len(sys.argv) == 5 and sys.argv[1] in ("enc", "dec", "noop"):
        ajudante(*sys.argv[1:])
    else:
        main()
