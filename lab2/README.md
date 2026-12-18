# Lab 2: codificação de imagem

*Information and Coding*, Universidade de Aveiro, 2026/27.
André Reis (119814), Guilherme Sousa (119080), João Ferreira (120187).

Ferramentas de análise e dois codecs (sem perdas e com perdas) para imagens **PGM**, **PPM** e
**RAW**, com 8 ou 16 bits por amostra. A explicação completa das decisões e dos resultados está no
relatório (`PT4/Report1.tex`).

## O que está no repositório

| Pasta | Exercícios | Conteúdo |
|---|---|---|
| `PT1/` | 1 a 3 | `img_hist` (C++), `img_quant.py` e `img_cmp.py` (Python) |
| `PT2/` | 4 e 5 | codec sem perdas (`img_lossless_enc` / `_dec`), testes e comparação com outros codecs |
| `PT3/` | 6 e 7 | codec com perdas (`img_lossy_enc` / `_dec`), testes, experiências e comparação |
| `PT4/` | relatórios | `Report1.tex` e figuras |
| `imgs-*/` | — | imagens de teste |

Os codecs estão em C++, porque o tempo e a memória contam para a avaliação. As ferramentas simples e
os scripts de medição estão em Python.

## Instalar e compilar

É preciso Linux, `make`, `g++` (C++17) e `python3` com `numpy` e `pillow`.

```sh
pip install numpy pillow
cd lab2
make -C PT1        # cria PT1/img_hist
make -C PT2        # cria PT2/bin/img_lossless_enc e img_lossless_dec
make -C PT3        # cria PT3/bin/img_lossy_enc e img_lossy_dec
```

Os codecs são compilados com `-march=native`: compile no computador onde os vai usar.

Todos os exemplos seguintes são corridos a partir da pasta `lab2`.

## Imagens RAW

Um RAW não tem cabeçalho, por isso a forma da imagem é dada na linha de comandos:

| Opção | Significado |
|---|---|
| `-rows L -cols C` | número de linhas e de colunas |
| `-bpp 16` | 16 bits por amostra (por omissão, 8) |
| `-be` / `-le` | ordem dos bytes nos RAW de 16 bits (big-endian ou little-endian) |

Nos RAW fornecidos, o nome indica a forma: `…-u16be-1x1124x1124.raw` são 16 bits big-endian,
1 canal, 1124 linhas e 1124 colunas.

## Parte I: análise

### `img_hist`: histogramas e entropia

Mostra a entropia dos valores e das diferenças entre vizinhos e grava o histograma num SVG.

```sh
PT1/img_hist imgs-pgm8/lena.pgm                       # grava imgs-pgm8/lena.pgm.hist.svg
PT1/img_hist -diff -o lena.svg imgs-ppm/lena.ppm      # também os histogramas das diferenças
PT1/img_hist -bits 0-3 -noplot imgs-pgm8/lena.pgm     # só os 4 bits menos significativos
PT1/img_hist -rows 1124 -cols 1124 -bpp 16 -be -noplot \
    imgs-raw16/jkt19980403_00032950_img0-u16be-1x1124x1124.raw
```

Outras opções: `-log` (eixo logarítmico), `-csv F.csv` (exporta o histograma), `-ascii` (desenho no
terminal).

### `img_quant`: quantização

Reduz cada amostra para `B` bits. O ficheiro de saída mantém o formato original.

```sh
python3 PT1/img_quant.py imgs-pgm8/lena.pgm lena4.pgm pgm 4
python3 PT1/img_quant.py imgs-ppm/lena.ppm lena3.ppm ppm 3
python3 PT1/img_quant.py imgs-raw16/jkt19980403_00032950_img0-u16be-1x1124x1124.raw \
    jkt8-u16be-1x1124x1124.raw raw 8 --width 1124 --height 1124 --bpp 16 --endian big
```

### `img_cmp`: erro máximo e PSNR

```sh
python3 PT1/img_cmp.py imgs-pgm8/lena.pgm lena4.pgm   # Max error: 8, PSNR: 34.68…
```

Nos RAW, o formato é lido do nome do ficheiro, por isso os dois ficheiros têm de seguir a convenção
`…-u16be-1xLINHASxCOLUNAS.raw` (como no exemplo do `img_quant` acima).

## Parte II: codec sem perdas

O ficheiro descodificado é **igual byte a byte** ao original, incluindo o cabeçalho.

```sh
PT2/bin/img_lossless_enc imgs-ppm/lena.ppm lena.icl
PT2/bin/img_lossless_dec lena.icl lena_rec.ppm
cmp imgs-ppm/lena.ppm lena_rec.ppm                    # sem saída: são iguais

PT2/bin/img_lossless_enc -rows 1124 -cols 1124 -bpp 16 -be \
    imgs-raw16/jkt19980403_00032950_img0-u16be-1x1124x1124.raw jkt.icl
PT2/bin/img_lossless_dec jkt.icl jkt_rec.raw          # o descodificador não precisa de opções
```

Opções do codificador: `-v` (mostra a taxa), `-fast` (preditor mais simples), `-ct N` (força a
transformada de cor 0 a 4), `-nopal` (sem modo de paleta), `-nopack` (sem compactação do histograma).

**Como funciona, em resumo:** cada amostra é prevista a partir dos vizinhos já codificados e só o
erro de previsão é gravado, com um codificador aritmético. O descodificador faz a mesma previsão e
soma o erro. Imagens com poucas cores usam um modo de paleta. Mais pormenores no relatório
(Exercício 4).

## Parte III: codec com perdas

`-q` vai de 1 (ficheiro mais pequeno) a 100 (melhor qualidade); por omissão é 75.

```sh
PT3/bin/img_lossy_enc -q 50 imgs-ppm/lena.ppm lena.icy
PT3/bin/img_lossy_dec lena.icy lena_q50.ppm
python3 PT1/img_cmp.py imgs-ppm/lena.ppm lena_q50.ppm  # PSNR ≈ 36,0 dB

PT3/bin/img_lossy_enc -q 75 -rows 1124 -cols 1124 -bpp 16 -be \
    imgs-raw16/jkt19980403_00032950_img0-u16be-1x1124x1124.raw jkt.icy
PT3/bin/img_lossy_dec jkt.icy jkt_q75.raw
```

Opções do codificador: `-v` (mostra a taxa), `-nohybrid` (usa sempre as wavelets).

**Como funciona, em resumo:** transformada de cor adaptada à imagem (KLT), wavelet CDF 9/7,
quantização (o `-q` escolhe o passo) e codificação aritmética dos coeficientes. Em qualidades altas,
experimenta também o codec da Parte II e fica com o ficheiro mais pequeno. Mais pormenores no
relatório (Exercício 6).

## Testes

```sh
make -C PT2 test       # 79 testes: codifica, descodifica e compara byte a byte
make -C PT3 test       # 34 testes: o PSNR sobe com -q e, com -q 100, o erro máximo é 2
```

## Medições do relatório

| Comando | Exercício | O que faz | Resultados |
|---|---|---|---|
| `make -C PT3 experiencias` | 6 | desliga um bloco do codec com perdas de cada vez (cerca de 20 min) | `PT3/resultados/experiencias.md` |
| `python3 PT2/bench_lossless.py --rep 3` | 5 | compara com JPEG XL, WebP, JPEG 2000, PNG, xz e zstd: taxa, tempo e memória | `PT2/resultados/lossless.md` |
| `python3 PT3/bench_lossy.py` | 7 | compara com JPEG, JPEG 2000 e WebP: PSNR à mesma taxa, tempo e memória | `PT3/resultados/lossy.md` |
| `python3 PT3/figura_rd.py` | 7 | desenha as curvas taxa-distorção | `PT4/figs/rd_lossy.pdf` |

Os codecs de comparação que correm em Python (Pillow) são medidos num processo à parte: conta-se só o
tempo da operação e a memória acima de um processo Python vazio.

### Exercício 5: taxa média sem perdas (bits por píxel, menor é melhor)

| Conjunto | Nosso | JPEG XL | WebP | JPEG 2000 | PNG | xz `-9` | zstd `-19` |
|---|---|---|---|---|---|---|---|
| PGM (7) | 3,74 | **3,71** | 3,93 | 3,96 | 4,28 | 4,68 | 5,27 |
| PPM (12) | **12,02** | 12,18 | 12,40 | 13,68 | 14,88 | 16,53 | 18,26 |
| Kodak (23) | **3,01** | 4,30 | 4,20 | 11,92 | 10,66 | 4,75 | 4,92 |
| RAW 16 bits (4) | **7,04** | 7,12 | — | 7,21 | 9,13 | 7,67 | 8,24 |

### Exercício 7: PSNR médio à mesma taxa (dB, maior é melhor)

| Codec | PGM 0,25 | PGM 0,5 | PGM 1,0 | PPM 0,5 | PPM 1,0 | PPM 2,0 |
|---|---|---|---|---|---|---|
| Nosso | **32,24** | **35,93** | **41,07** | **30,43** | **33,27** | **36,56** |
| JPEG 2000 | 31,52 | 35,13 | 40,14 | 29,61 | 32,47 | 35,71 |
| WebP | 31,12 | 34,64 | 39,75 | 28,53 | 30,71 | 32,80 |
| JPEG | 28,56 | 32,22 | 36,78 | 26,21 | 29,83 | 32,80 |

## Limitações conhecidas

- `img_cmp`: os RAW só são lidos se o nome seguir a convenção acima, e o PSNR usa sempre 255 ou 65535
  como máximo (um PGM com outro máximo, por exemplo 4095, dá um PSNR errado).
- `img_quant`: usa `--width`/`--height` em vez de `-rows`/`-cols`, não aceita PPM de 16 bits nem RAW
  a cores, e espera o cabeçalho PGM/PPM na disposição habitual.
- Codec sem perdas: um cabeçalho PGM/PPM com mais de 65 535 bytes (comentários muito longos) gera um
  ficheiro que o descodificador recusa.
- Os ficheiros comprimidos não têm verificação de erros: se forem alterados a meio, a imagem sai
  errada sem aviso.
- O descodificador com perdas usa vírgula flutuante: noutro processador ou com outras opções de
  compilação, alguns píxeis podem diferir em 1 valor.
- O JPEG-LS está previsto no `bench_lossless.py`, mas não foi medido, porque a biblioteca
  `imagecodecs` não estava instalada.
