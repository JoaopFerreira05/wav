#!/bin/bash
# Teste do codec com perdas
set -u
cd "$(dirname "$0")" || exit 1
ENC=bin/img_lossy_enc
DEC=bin/img_lossy_dec
CMP=../PT1/img_cmp.py
IMGS=..
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
mkdir "$TMP/rec"
ok=0; fail=0
bom() { printf '  ok      %s\n' "$1"; ok=$((ok + 1)); }
mau() { printf '  FALHOU  %s\n' "$1"; fail=$((fail + 1)); }

# testa FICHEIRO [opções do codificador]
testa() {
    local f=$1 nome rec antes=0 linha="" q res erro psnr
    shift
    nome=$(basename "$f"); rec="$TMP/rec/$nome"     # mesmo nome: o img_cmp lê nele o formato dos RAW
    for q in 1 25 50 75 100; do
        rm -f "$rec"
        "$ENC" -q $q "$@" "$f" "$TMP/comp" 2>/dev/null && "$DEC" "$TMP/comp" "$rec" || { mau "$nome q=$q: erro a correr"; return; }
        res=$(python3 "$CMP" "$f" "$rec") || { mau "$nome q=$q: $res"; return; }
        erro=$(sed -n 's/^Max error: //p' <<< "$res")
        psnr=$(sed -n 's/^PSNR: //p' <<< "$res"); [[ $psnr == *identicas* ]] && psnr=999
        awk -v a="$psnr" -v b="$antes" 'BEGIN { exit !(a >= b) }' || { mau "$nome q=$q: PSNR desceu de $antes para $psnr"; return; }
        antes=$psnr
        [ $psnr = 999 ] && psnr=igual || psnr=$(LC_ALL=C printf '%.1f' "$psnr")
        linha+=" $psnr"
    done
    [ "$erro" -le 2 ] || { mau "$nome: erro $erro com -q 100"; return; }
    bom "$(printf '%-34s PSNR com q=1,25,50,75,100:%s' "${nome:0:34}" "$linha")"
}

# rejeita a DESCRIÇÃO FICHEIRO: o descodificador tem de dar erro (código 1), sem rebentar
rejeita() {
    "$DEC" "$2" "$TMP/x" 2>/dev/null
    if [ $? -eq 1 ]; then bom "$1"; else mau "$1"; fi
}

shopt -s nullglob

echo "== Imagens PGM e PPM"
for f in "$IMGS"/imgs-pgm8/*.pgm "$IMGS"/imgs-ppm/*.ppm; do testa "$f"; done
gzip -dc "$IMGS/imgs-ppm/kodak/01.256.ppm.gz" > "$TMP/kodak01.ppm"
testa "$TMP/kodak01.ppm"

echo "== Imagens RAW de 16 bits"
for f in "$IMGS"/imgs-raw16/*.raw; do       # o nome acaba em ...-1xLINHASxCOLUNAS.raw
    d=${f##*-1x}; d=${d%.raw}
    testa "$f" -rows "${d%x*}" -cols "${d#*x}" -bpp 16 -be
done

echo "== Casos especiais"
lena=$IMGS/imgs-pgm8/lena.pgm
testa "$IMGS/imgs-ppm/lena.ppm" -nohybrid       # só wavelets, mesmo com -q 100
tail -c 262144 "$lena" > "$TMP/r-u8-1x512x512.raw"
testa "$TMP/r-u8-1x512x512.raw" -rows 512 -cols 512
jkt=$(echo "$IMGS"/imgs-raw16/jkt*.raw)
dd if="$jkt" of="$TMP/r-u16le-1x1124x1124.raw" conv=swab status=none
testa "$TMP/r-u16le-1x1124x1124.raw" -rows 1124 -cols 1124 -bpp 16 -le
for d in "1 4000" "4000 1" "3 500" "17 33"; do
    set -- $d
    { printf 'P5\n%d %d\n255\n' "$1" "$2"; tail -c 262144 "$lena" | head -c $(($1 * $2)); } > "$TMP/pequena_$1x$2.pgm"
    testa "$TMP/pequena_$1x$2.pgm"
done

echo "== Ficheiros inválidos"
rejeita "recusa um ficheiro que não é ICY1" "$lena"
"$ENC" -q 50 "$lena" "$TMP/comp"
head -c 12 "$TMP/comp" > "$TMP/cortado"
rejeita "recusa um cabeçalho cortado" "$TMP/cortado"
rejeita "recusa um ficheiro que não existe" "$TMP/nao_existe"

echo
if [ $fail -eq 0 ]; then echo "PASSARAM TODOS OS $ok TESTES"; else echo "$fail de $((ok + fail)) TESTES FALHARAM"; exit 1; fi
