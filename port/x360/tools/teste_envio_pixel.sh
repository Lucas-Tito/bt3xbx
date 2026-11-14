#!/usr/bin/env bash
# (BT3_ENVIO_PIXEL) O teste no host do envio em 24 bits, 8H, 4HL e 4HH pela tabela do PSMCT32 (o envio_pixel e o transfer_data
# do port/src/gs/gs_core.c), pelo teste_envio_pixel.c, num diretório temporário (sem build do jogo, sem emulador, sem dados do
# jogo):
#   port/x360/tools/teste_envio_pixel.sh
# 1. o teste na x86 (gcc, com o BT3_ENVIO_ORIGEM e o BT3_ENVIO_IGUAL): sem a chave, com ela, com a conferência e com a
#    conferência diante do caminho novo estragado; tem de sair com 0 e dizer "tudo certo";
# 2. os mutantes, em cópias do gs_core.c, cada um tem de ser acusado (saída 1): o 4HH nos bits do 4HL, o 24 bits que apaga o
#    byte de cima, o terceiro byte do 24 bits trocado, a linha da tabela com a máscara errada, os ganchos só no primeiro
#    bloco de cada linha, sem os ganchos, a contagem arredondada para baixo, a posição do retângulo que fica um pixel atrás,
#    e a conferência que nunca vê diferença.
# Sai com 0 só se o teste passou e todos os mutantes foram acusados.
set -uo pipefail
RAIZ=${RAIZ:-$(cd "$(dirname "$0")/../../.." && pwd)}
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
falhas=0
falha() { echo ">> FALHA: $*"; falhas=$((falhas + 1)); }

MUTANTES="nibble mascara24 byte24 linha grupo ganchos contagem posicao confere"
for m in ok $MUTANTES; do
    mkdir -p "$T/$m/port/x360/src"
    cp -r "$RAIZ/port/src" "$T/$m/port/"
    cp -r "$RAIZ/port/x360/include" "$T/$m/port/x360/"
    cp -r "$RAIZ/port/x360/src/gs" "$T/$m/port/x360/src/"
done
python3 - "$T" <<'PY' || falha "um mutante não casou"
import sys
t = sys.argv[1]
C = "port/src/gs/gs_core.c"
mut = {
    "nibble": ("default: v = (v & 0x0FFFFFFFu) | ((uint32_t)(p[k >> 1] >> ((k & 1) * 4)) & 15) << 28; break;",
               "default: v = (v & 0x0FFFFFFFu) | ((uint32_t)(p[k >> 1] >> ((k & 1) * 4)) & 15) << 24; break;"),
    "mascara24": ("case 0x01: v = (v & 0xFF000000u)", "case 0x01: v = (v & 0x00000000u)"),
    "byte24": ("p[k * 3 + 1] << 8 | (uint32_t)p[k * 3 + 2] << 16); break;", "p[k * 3 + 1] << 8 | (uint32_t)p[k * 3 + 1] << 16); break;"),
    "linha": ("        const uint16_t *in = sIn32[y & 31];\n        uint32_t base = (dbp + (y >> 5) * 32 * bw) << 6;\n        if (run > n - k) {",
              "        const uint16_t *in = sIn32[y & 15];\n        uint32_t base = (dbp + (y >> 5) * 32 * bw) << 6;\n        if (run > n - k) {"),
    "grupo": ("if (ganchos && (j == 0 || (x & 7) == 0)) {", "if (ganchos && (j == 0)) {"),
    "ganchos": ("if (ganchos && (j == 0 || (x & 7) == 0)) {", "if (0 && ganchos && (j == 0 || (x & 7) == 0)) {"),
    "contagem": ("uint32_t n = (bytes * 8 + bits - 1) / bits - i;", "uint32_t n = bytes * 8 / bits - i;"),
    "posicao": ("                gs.tpos += n;\n                i = n;", "                gs.tpos += n - 1;\n                i = n;"),
    "confere": ("if (memcmp(sEpCopia, sVram, sizeof(sVram)) != 0) {", "if (0) {"),
}
for nome, (a, b) in mut.items():
    p = f"{t}/{nome}/{C}"
    s = open(p, encoding="utf-8").read()
    assert s.count(a) == 1, f"o mutante {nome} não casou"
    open(p, "w", encoding="utf-8").write(s.replace(a, b))
PY

compila() { # $1 diretório da cópia, $2 saída
    gcc -O2 -w -std=gnu89 -DBT3_TESTE_VU1 -DBT3_TESTE_ENVIO -DBT3_TESTE_ENVIO_ORIGEM -DBT3_TESTE_ENVIO_IGUAL \
        -DBT3_TESTE_ENVIO_PIXEL -I"$1/port/src/gs" -I"$RAIZ/include" -I"$RAIZ/port/include" -I"$1/port/src" -I"$1/port" \
        "$RAIZ/port/x360/tools/teste_envio_pixel.c" -o "$2" -Wl,--unresolved-symbols=ignore-all -lm -lpthread
}

for m in ok $MUTANTES; do # (compilados e rodados juntos; o resultado de cada um lido depois)
    ( compila "$T/$m" "$T/t_$m" > "$T/c_$m.log" 2>&1 && { "$T/t_$m" > "$T/s_$m.txt" 2>&1; echo $? > "$T/rc_$m"; } ) &
done
wait
for m in ok $MUTANTES; do
    [ -f "$T/t_$m" ] || { falha "$m não compilou"; cat "$T/c_$m.log"; continue; }
    rc=$(cat "$T/rc_$m")
    if [ $m = ok ]; then
        cat "$T/s_$m.txt"
        [ $rc = 0 ] && grep -q '^tudo certo$' "$T/s_$m.txt" || falha "o teste não passou"
    else
        echo "== mutante $m (saída $rc): $(grep -c '^FALHA' "$T/s_$m.txt") falhas; a primeira: $(grep -m1 '^FALHA' "$T/s_$m.txt")"
        [ $rc = 1 ] || falha "o mutante $m não foi acusado"
    fi
done
if [ $falhas = 0 ]; then echo "== tudo certo (o teste e os ${MUTANTES// /, } acusados)"; else echo "== $falhas falhas"; fi
[ $falhas = 0 ]
