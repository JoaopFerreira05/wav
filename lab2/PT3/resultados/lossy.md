# Exercício 7: médias por conjunto

Gerado por `bench_lossy.py`. PSNR (dB) interpolado à mesma taxa em cada imagem e depois médio. Tempo e memória: médias de todas as qualidades. Codecs do Pillow: tempo só da operação e memória acima de um processo Python vazio.

| PGM | 0,25 bpp | 0,5 bpp | 1,0 bpp | Cod. (ms) | Desc. (ms) | Mem. cod. (MB) | Mem. desc. (MB) |
|---|---|---|---|---|---|---|---|
| nosso | 32.24 (7) | 35.93 (7) | 41.07 (7) | 48 | 35 | 7.8 | 7.7 |
| jpeg2000 | 31.52 (7) | 35.13 (7) | 40.14 (7) | 63 | 24 | 12.7 | 7.7 |
| webp | 31.12 (7) | 34.64 (7) | 39.75 (7) | 57 | 24 | 12.4 | 15.1 |
| jpeg | 28.56 (7) | 32.22 (7) | 36.78 (7) | 1 | 5 | 2.1 | 2.0 |

| PPM | 0,5 bpp | 1,0 bpp | 2,0 bpp | Cod. (ms) | Desc. (ms) | Mem. cod. (MB) | Mem. desc. (MB) |
|---|---|---|---|---|---|---|---|
| nosso | 30.43 (12) | 33.27 (12) | 36.56 (12) | 61 | 42 | 6.5 | 8.6 |
| jpeg2000 | 29.61 (12) | 32.47 (12) | 35.71 (12) | 75 | 28 | 15.5 | 9.2 |
| webp | 28.53 (12) | 30.71 (12) | 32.80 (12) | 34 | 20 | 7.1 | 8.4 |
| jpeg | 26.21 (12) | 29.83 (12) | 32.80 (12) | 1 | 5 | 2.5 | 2.5 |

Entre parênteses: número de imagens em que a taxa foi atingida.
