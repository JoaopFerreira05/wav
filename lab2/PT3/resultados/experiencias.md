# Exercício 6: resultados das experiências

Gerado por `make experiencias`. 7 imagens PGM, 34 PPM (incluindo as 23 Kodak) e 4 RAW.

### 1. Transformada: número de níveis da wavelet

PSNR médio à mesma taxa. 1.ª linha: valores da configuração final; restantes: diferença face a ela (negativo = pior). Modo preditivo desligado, para medir só as wavelets.

| Variante | PGM 0,25 bpp | PGM 0,5 bpp | PGM 1,0 bpp | PPM 0,5 bpp | PPM 1,0 bpp | PPM 2,0 bpp | Cod. (ms) | Desc. (ms) |
|---|---|---|---|---|---|---|---|---|
| 5 níveis (final, automático) | 32,21 dB | 35,89 dB | 41,06 dB | 31,87 dB | 34,86 dB | 38,29 dB | 41 | 35 |
| 4 níveis | +0,01 | +0,01 | +0,00 | -0,01 | -0,00 | +0,00 | 42 | 36 |
| 3 níveis | -0,02 | +0,01 | +0,01 | -0,13 | -0,05 | -0,01 | 40 | 35 |
| 1 nível | -4,00 | -1,75 | -0,93 | -4,46 | -3,16 | -1,48 | 33 | 29 |
| sem wavelet (píxeis quantizados) | -9,26 | -9,79 | -6,38 | -10,62 | -10,16 | -8,58 | 15 | 15 |

### 2. Transformada de cor (só PPM)

PSNR médio à mesma taxa. 1.ª linha: valores da configuração final; restantes: diferença face a ela (negativo = pior). Modo preditivo desligado, para medir só as wavelets.

| Variante | PPM 0,5 bpp | PPM 1,0 bpp | PPM 2,0 bpp | Cod. (ms) | Desc. (ms) |
|---|---|---|---|---|---|
| KLT calculada para cada imagem (final) | 31,87 dB | 34,86 dB | 38,29 dB | 54 | 46 |
| YCbCr fixo | -0,16 | -0,16 | -0,19 | 50 | 44 |
| RGB, sem transformada | -2,53 | -2,87 | -2,95 | 56 | 50 |

### 3. Quantização com otimização taxa-distorção

PSNR médio à mesma taxa. 1.ª linha: valores da configuração final; restantes: diferença face a ela (negativo = pior). Modo preditivo desligado, para medir só as wavelets.

| Variante | PGM 0,25 bpp | PGM 0,5 bpp | PGM 1,0 bpp | PPM 0,5 bpp | PPM 1,0 bpp | PPM 2,0 bpp | Cod. (ms) | Desc. (ms) |
|---|---|---|---|---|---|---|---|---|
| lambda = 0,10 (final) | 32,21 dB | 35,89 dB | 41,06 dB | 31,87 dB | 34,86 dB | 38,29 dB | 45 | 39 |
| lambda = 0,05 | -0,04 | -0,04 | -0,06 | -0,05 | -0,06 | -0,09 | 40 | 36 |
| lambda = 0,20 | -0,11 | -0,12 | -0,13 | -0,09 | -0,10 | -0,09 | 42 | 36 |
| lambda = 0 (arredondamento simples) | -0,38 | -0,39 | -0,38 | +0,10 | -0,41 | -0,46 | 42 | 38 |

### 4. Modelação de contexto dos coeficientes

PSNR médio à mesma taxa. 1.ª linha: valores da configuração final; restantes: diferença face a ela (negativo = pior). Modo preditivo desligado, para medir só as wavelets.

| Variante | PGM 0,25 bpp | PGM 0,5 bpp | PGM 1,0 bpp | PPM 0,5 bpp | PPM 1,0 bpp | PPM 2,0 bpp | Cod. (ms) | Desc. (ms) |
|---|---|---|---|---|---|---|---|---|
| mistura de 4 modelos (final) | 32,21 dB | 35,89 dB | 41,06 dB | 31,87 dB | 34,86 dB | 38,29 dB | 45 | 39 |
| um só modelo | -0,13 | -0,15 | -0,16 | -0,09 | -0,09 | -0,08 | 42 | 36 |

### 5. Modo preditivo em qualidades altas

Médias por imagem. PSNR de imagens iguais à original contado como 99 dB.

| Conjunto | -q | Só wavelets: bpp | PSNR | Final (híbrido): bpp | PSNR | Imagens iguais à original |
|---|---|---|---|---|---|---|
| PGM | 80 | 1,716 | 45,76 | 1,716 | 45,76 | 0 de 7 |
| PGM | 90 | 2,382 | 49,90 | 2,382 | 49,90 | 0 de 7 |
| PGM | 95 | 3,247 | 54,83 | 3,247 | 54,83 | 0 de 7 |
| PGM | 100 | 4,152 | 65,46 | 3,818 | 94,55 | 6 de 7 |
| PPM | 80 | 5,074 | 44,86 | 5,074 | 44,86 | 0 de 34 |
| PPM | 90 | 7,296 | 49,06 | 7,225 | 49,28 | 0 de 34 |
| PPM | 95 | 10,283 | 54,18 | 10,180 | 63,38 | 7 de 34 |
| PPM | 100 | 13,321 | 64,77 | 10,868 | 99,00 | 34 de 34 |

### 6. Efeito do -q (configuração final)

Médias por imagem. Nos RAW o PSNR usa o máximo de 65535, mas a maioria dos píxeis é muito mais baixa: não é comparável com o das imagens de 8 bits.

| Conjunto | -q | bpp | PSNR (dB) |
|---|---|---|---|
| PGM | 1 | 0,064 | 26,97 |
| PGM | 10 | 0,111 | 28,71 |
| PGM | 25 | 0,241 | 31,79 |
| PGM | 50 | 0,683 | 37,78 |
| PGM | 75 | 1,411 | 43,72 |
| PGM | 90 | 2,382 | 49,90 |
| PGM | 100 | 3,818 | 94,55 |
| PPM | 1 | 0,149 | 27,25 |
| PPM | 10 | 0,251 | 28,91 |
| PPM | 25 | 0,546 | 31,85 |
| PPM | 50 | 1,706 | 37,16 |
| PPM | 75 | 4,053 | 42,77 |
| PPM | 90 | 7,225 | 49,28 |
| PPM | 100 | 10,868 | 99,00 |
| RAW 16 bits | 1 | 0,010 | 57,54 |
| RAW 16 bits | 10 | 0,028 | 59,85 |
| RAW 16 bits | 25 | 0,237 | 64,08 |
| RAW 16 bits | 50 | 1,122 | 72,30 |
| RAW 16 bits | 75 | 2,592 | 81,46 |
| RAW 16 bits | 90 | 4,254 | 90,77 |
| RAW 16 bits | 100 | 7,128 | 102,62 |

