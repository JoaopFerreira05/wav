import os, time, subprocess, tempfile, argparse, csv
import numpy as np
from PIL import Image
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt


def run(cmd):
    mem = tempfile.mktemp()
    t = time.time()
    subprocess.run(f"/usr/bin/time -f %M -o {mem} sh -c '{cmd}'", shell=True, check=True,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    t = time.time() - t
    kb = int(open(mem).read().split()[-1])
    os.remove(mem)
    return t, kb / 1024


def maxval(path):
    linhas = [l for l in open(path, "rb").read(200).split(b"\n") if not l.startswith(b"#")]
    return int(b" ".join(linhas).split()[3])


def psnr(a, b, maxv):
    mse = np.mean((a.astype(float) - b.astype(float)) ** 2)
    return float("inf") if mse == 0 else 10 * np.log10(maxv ** 2 / mse)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--enc", required=True)
    ap.add_argument("--dec", required=True)
    ap.add_argument("--q", default="10,25,50,75,90", help="qualidades separadas por vírgula")
    ap.add_argument("imagens", nargs="+")
    a = ap.parse_args()
    a.q = [int(q) for q in a.q.split(",")]

    # (encode, decode, extensão); jpeg-2000 não tem -q, por isso a qualidade vira taxa de compressão
    codecs = {
        "nosso":     (f"{a.enc} -q {{q}} {{i}} {{o}}", f"{a.dec} {{i}} {{o}}", ".bin"),
        "jpeg":      ("cjpeg -quality {q} {i} > {o}", "djpeg -pnm {i} > {o}", ".jpg"),
        "jpeg-2000": ("opj_compress -i {i} -o {o} -r {r}", "opj_decompress -i {i} -o {o}", ".jp2"),
        "jpeg-xl":   ("cjxl {i} {o} -q {q} --quiet", "djxl {i} {o} --quiet", ".jxl"),
    }

    res = []
    for img in a.imagens:
        orig = np.array(Image.open(img))
        maxv = maxval(img)
        pixels = orig.shape[0] * orig.shape[1]
        ext = os.path.splitext(img)[1]
        for nome, (enc, dec, cext) in codecs.items():
            for q in a.q:
                comp, out = "/tmp/comp" + cext, "/tmp/out" + ext
                try:
                    te, me = run(enc.format(i=img, o=comp, q=q, r=1000 / q))
                    td, md = run(dec.format(i=comp, o=out))
                except subprocess.CalledProcessError:
                    print(f"{img} {nome} q={q}: erro (está instalado?)")
                    break
                bpp = os.path.getsize(comp) * 8 / pixels
                p = psnr(orig, np.array(Image.open(out)), maxv)
                res.append([img, nome, q, bpp, p, te, td, me, md])
                print(f"{img:20} {nome:9} q={q:3}  {bpp:6.3f} bpp  {p:6.2f} dB  "
                      f"enc {te:.3f}s  dec {td:.3f}s  mem {me:.1f}/{md:.1f} MB")

    with open("resultados_lossy.csv", "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["imagem", "codec", "q", "bpp", "psnr", "t_enc", "t_dec", "mem_enc", "mem_dec"])
        w.writerows(res)

    print("\nMédias por codec:")
    for nome in codecs:
        r = [x for x in res if x[1] == nome]
        if not r:
            continue
        m = np.mean([x[5:9] for x in r], axis=0)
        print(f"{nome:9} enc {m[0]:.3f}s  dec {m[1]:.3f}s  mem {m[2]:.1f}/{m[3]:.1f} MB")
        r = [x for x in r if np.isfinite(x[4])]  # PSNR infinito = sem perdas, fica fora da curva
        pts = [(np.mean([x[3] for x in r if x[2] == q]), np.mean([x[4] for x in r if x[2] == q]))
               for q in a.q if any(x[2] == q for x in r)]
        plt.plot(*zip(*sorted(pts)), "o-", label=nome)

    plt.xlabel("bits por pixel (bpp)")
    plt.ylabel("PSNR (dB)")
    plt.title("Curva rate-distortion")
    plt.grid(True)
    plt.legend()
    plt.savefig("rd_curve.png", dpi=150)
    print("\nResultados em resultados_lossy.csv e rd_curve.png")


if __name__ == "__main__":
    main()