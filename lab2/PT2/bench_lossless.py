import sys, os, time, subprocess, tempfile, argparse, csv
import numpy as np
from PIL import Image

PY = f"{sys.executable} {os.path.abspath(__file__)}"


def jls(mode, src, dst):
    import imagecodecs
    if mode == "jls-enc":
        img = np.array(Image.open(src))
        if img.dtype == np.int32:
            img = img.astype(np.uint16)
        open(dst, "wb").write(imagecodecs.jpegls_encode(img))
    else:
        Image.fromarray(imagecodecs.jpegls_decode(open(src, "rb").read())).save(dst)


def run(cmd):
    mem = tempfile.mktemp()
    t = time.time()
    subprocess.run(f"/usr/bin/time -f %M -o {mem} sh -c '{cmd}'", shell=True, check=True, stderr=subprocess.DEVNULL)
    t = time.time() - t
    kb = int(open(mem).read().split()[-1])
    os.remove(mem)
    return t, kb / 1024


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--enc", required=True)
    ap.add_argument("--dec", required=True)
    ap.add_argument("imagens", nargs="+")
    a = ap.parse_args()

    codecs = {
        "nosso":   (f"{a.enc} {{i}} {{o}}", f"{a.dec} {{i}} {{o}}"),
        "jpeg-ls": (f"{PY} jls-enc {{i}} {{o}}", f"{PY} jls-dec {{i}} {{o}}"),
        "jpeg-xl": ("cjxl {i} {o} -d 0 --quiet", "djxl {i} {o} --quiet"),
        "zstd":    ("zstd -19 -q -f {i} -o {o}", "zstd -d -q -f {i} -o {o}"),
        "lzma":    ("xz -9 -c {i} > {o}", "xz -d -c {i} > {o}"),
    }

    res = []
    for img in a.imagens:
        orig = np.array(Image.open(img))
        pixels = orig.shape[0] * orig.shape[1]
        ext = os.path.splitext(img)[1]
        for nome, (enc, dec) in codecs.items():
            comp, out = "/tmp/comp.bin", "/tmp/out" + ext
            try:
                te, me = run(enc.format(i=img, o=comp))
                td, md = run(dec.format(i=comp, o=out))
            except subprocess.CalledProcessError:
                print(f"{img} {nome}: erro (está instalado?)")
                continue
            bpp = os.path.getsize(comp) * 8 / pixels
            ok = np.array_equal(orig, np.array(Image.open(out)))
            res.append([img, nome, bpp, te, td, me, md, ok])
            print(f"{img:20} {nome:8} {bpp:6.3f} bpp  enc {te:.3f}s  dec {td:.3f}s  "
                  f"mem {me:.1f}/{md:.1f} MB  {'OK' if ok else 'ERRO'}")

    with open("resultados.csv", "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["imagem", "codec", "bpp", "t_enc", "t_dec", "mem_enc", "mem_dec", "lossless"])
        w.writerows(res)

    print("\nMédias:")
    for nome in codecs:
        r = [x for x in res if x[1] == nome]
        if r:
            m = np.mean([x[2:7] for x in r], axis=0)
            print(f"{nome:8} {m[0]:6.3f} bpp  enc {m[1]:.3f}s  dec {m[2]:.3f}s  mem {m[3]:.1f}/{m[4]:.1f} MB")


if __name__ ==