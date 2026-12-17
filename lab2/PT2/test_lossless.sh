#!/bin/bash
# Teste de ida e volta do codec sem perdas (ponto 4 do enunciado).
#
#   original --enc--> comprimido --dec--> recuperado      original == recuperado ?
#
# A comparação é feita com "cmp", que compara os ficheiros byte a byte (cabeçalho incluído).
# Não se usa o img_cmp porque esse só compara os píxeis.
#
# Uso: make test     (ou ./test_lossless.sh depois de "make")
set -u
cd "$(dirname "$0")" || exit 1
ENC=bin/img_lossless_enc
DEC=bin/img_lossless_dec
IMGS=..
TMP=$(mktemp -d)                    # tudo o que o teste cria fica aqui...
trap 'rm -rf "$TMP"' EXIT           # ...e é apagado no fim
ok=0; fail=0

# testa DESCRIÇÃO FICHEIRO [opções do codificador]
testa() {
    local nome=$1 f=$2; shift 2
    rm -f "$TMP/comp" "$TMP/rec"
    if "$ENC" "$@" "$f" "$TMP/comp" 2>/dev/null && "$DEC" "$TMP/comp" "$TMP/rec" && cmp -s "$f" "$TMP/rec"; then
        printf '  ok      %-46s %9d -> %9d bytes\n' "${nome:0:46}" "$(stat -c %s "$f")" "$(stat -c %s "$TMP/comp")"
        ok=$((ok + 1))
    else
        printf '  FALHOU  %s [%s]\n' "$nome" "$*"
        fail=$((fail + 1))
    fi
}

# rejeita DESCRIÇÃO FICHEIRO: o descodificador tem de dar erro (código 1), sem rebentar
rejeita() {
    "$DEC" "$2" "$TMP/rec" 2>/dev/null
    if [ $? -eq 1 ]; then printf '  ok      %s\n' "$1"; ok=$((ok + 1))
    else printf '  FALHOU  %s\n' "$1"; fail=$((fail + 1)); fi
}

shopt -s nullglob

echo "== Imagens PGM e PPM"
for f in "$IMGS"/imgs-pgm8/*.pgm "$IMGS"/imgs-ppm/*.ppm; do testa "$(basename "$f")" "$f"; done

echo "== Imagens Kodak"
for f in "$IMGS"/imgs-ppm/kodak/*.ppm.gz; do
    gzip -dc "$f" > "$TMP/k.ppm"
    testa "kodak $(basename "$f" .gz)" "$TMP/k.ppm"
done

echo "== Imagens RAW de 16 bits"
for f in "$IMGS"/imgs-raw16/*.raw; do       # o nome acaba em ...-1xLINHASxCOLUNAS.raw
    d=${f##*-1x}; d=${d%.raw}
    testa "$(basename "$f")" "$f" -rows "${d%x*}" -cols "${d#*x}" -bpp 16 -be
done

echo "== Opções do codificador (cada uma usa um caminho diferente no código)"
lena=$IMGS/imgs-ppm/lena.ppm
testa "previsor rápido" "$lena" -fast
for t in 0 1 2 3 4; do testa "transformada de cor $t" "$lena" -ct $t; done
testa "sem paleta" "$IMGS/imgs-ppm/arial.ppm" -nopal
testa "sem compactação do histograma" "$IMGS/imgs-pgm8/bird.pgm" -nopack

echo "== Casos especiais"
tail -c 262144 "$IMGS/imgs-pgm8/lena.pgm" > "$TMP/r8.raw"
testa "RAW de 8 bits" "$TMP/r8.raw" -rows 512 -cols 512
testa "RAW de 16 bits little-endian" "$TMP/r8.raw" -rows 512 -cols 256 -bpp 16 -le
testa "RAW de 16 bits sem indicar a ordem dos bytes" "$TMP/r8.raw" -rows 512 -cols 256 -bpp 16
{ printf 'P5\n256 512\n65535\n'; cat "$TMP/r8.raw"; } > "$TMP/g16.pgm"
testa "PGM de 16 bits" "$TMP/g16.pgm"
{ printf 'P5\n# um comentario\n512   512 255\n'; cat "$TMP/r8.raw"; printf 'bytes a mais'; } > "$TMP/com.pgm"
testa "PGM com comentário e bytes a mais no fim" "$TMP/com.pgm"
head -c 196608 /dev/urandom > "$TMP/ruido.raw"
testa "ruído (não dá para comprimir)" "$TMP/ruido.raw" -rows 256 -cols 768
{ printf 'P5\n512 512\n255\n'; tr '\000-\377' '\000-\077\000-\077\000-\077\000-\077' < "$TMP/r8.raw" | tr '\000-\077' '[\000*16][\100*16][\200*16][\300*16]'; } > "$TMP/pal.pgm"
testa "4 níveis de cinzento (paleta)" "$TMP/pal.pgm"
testa "4 níveis de cinzento sem paleta (histograma)" "$TMP/pal.pgm" -nopal
{ printf 'P5\n512 512\n255\n'; head -c 262144 /dev/zero; } > "$TMP/zero.pgm"
testa "imagem toda preta" "$TMP/zero.pgm"
testa "imagem toda preta sem paleta" "$TMP/zero.pgm" -nopal
# Bordas: com 1 ou 2 píxeis de largura quase todos os vizinhos caem fora da imagem. O outro
# lado é comprido porque um ficheiro muito pequeno seria guardado sem compressão.
for d in "1 4000" "2 4000" "3 4000" "4000 1" "4000 2"; do
    set -- $d
    { printf 'P5\n%d %d\n255\n' "$1" "$2"; head -c $(($1 * $2)) "$TMP/r8.raw"; } > "$TMP/fina.pgm"
    testa "PGM de $1 x $2" "$TMP/fina.pgm"
    { printf 'P6\n%d %d\n255\n' "$1" "$2"; tail -c +100000 "$lena" | head -c $((3 * $1 * $2)); } > "$TMP/fina.ppm"
    testa "PPM de $1 x $2" "$TMP/fina.ppm" -nopal
done
{ printf 'P6\n1 1\n255\n'; printf 'abc'; } > "$TMP/mini.ppm"
testa "PPM de 1 x 1" "$TMP/mini.ppm"
echo "isto nao e uma imagem" > "$TMP/texto.pgm"
testa "ficheiro que não é uma imagem" "$TMP/texto.pgm"

echo "== Ficheiros inválidos"
rejeita "recusa um ficheiro que não é ICL1" "$TMP/texto.pgm"
"$ENC" "$lena" "$TMP/comp"
head -c 20 "$TMP/comp" > "$TMP/cortado"
rejeita "recusa um cabeçalho cortado" "$TMP/cortado"
rejeita "recusa um ficheiro que não existe" "$TMP/nao_existe"

echo
if [ $fail -eq 0 ]; then echo "PASSARAM TODOS OS $ok TESTES"; else echo "$fail de $((ok + fail)) TESTES FALHARAM"; exit 1; fi
