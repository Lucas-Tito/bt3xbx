#!/usr/bin/env bash
# (BT3_PALETA_RAPIDA) O teste no host do retângulo na memória de textura pelo caminho novo (o sprite_rapido do
# port/src/gs/gs_core.c) contra o draw_sprite, pelo teste_paleta.c, num diretório temporário (sem build do jogo, sem
# emulador, sem dados do jogo):
#   port/x360/tools/teste_paleta.sh
# 1. o teste na x86 (gcc, com o BT3_ENVIO_ORIGEM, o BT3_ENVIO_IGUAL e a cópia adiada): sem a chave, com ela, com a conferência
#    e com a conferência diante do caminho novo estragado; tem de sair com 0 e dizer "tudo certo";
# 2. os mutantes, em cópias do gs_core.c, cada um tem de ser acusado (saída 1): o recorte com um pixel a menos, a máscara do
#    quadro esquecida, a profundidade nunca escrita, o modo de falha do teste de alfa trocado, os ganchos do vram_rw
#    esquecidos, a linha adiada não materializada, o CLAMP de repetição por região sem o maxu, o alfa sem o TCC, o STQ sem o
#    1/q, a profundidade de 24 bits lida inteira, a recusa da profundidade de 16 bits tirada, o texel de 24 bits sem o
#    TEXA, o y dos vértices trocado junto com o x, e a conferência que nunca vê diferença.
# Sai com 0 só se o teste passou e todos os mutantes foram acusados.
set -uo pipefail
RAIZ=${RAIZ:-$(cd "$(dirname "$0")/../../.." && pwd)}
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
falhas=0
falha() { echo ">> FALHA: $*"; falhas=$((falhas + 1)); }

MUTANTES="recorte mascara zescreve afail ganchos adiada dobra tcc stq z24 z16 texel24 troca_y confere"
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
    "recorte": ("if (x < sx0 || x > sx1 ||", "if (x < sx0 || x >= sx1 ||"),
    "mascara": ("c = (GS_LE32(*pw) & m) | (c & ~m);", "c = (GS_LE32(*pw) & 0) | (c & ~m);"),
    "zescreve": ("int zw0 = !((zb >> 32) & 1);", "int zw0 = 0;"),
    "afail": ("if (afail == 2) {", "if (afail == 3) {"),
    "ganchos": ("    if (ganchos) {\n#ifdef GS_ENVIO_IGUAL\n        if (escreve && sEi.tab != NULL) {",
                "    if (0) {\n#ifdef GS_ENVIO_IGUAL\n        if (escreve && sEi.tab != NULL) {"),
    "adiada": ("AD_LINHA((a & 0xFFFFF) >> 5, AD_VRAMRW);", "(void)0;"),
    "dobra": ("else { u = (u & minu) | maxu; }\n            sPrU", "else { u = (u & minu); }\n            sPrU"),
    "tcc": ("                    c[3] = !tcc ? av :", "                    c[3] = 0 ? av :"),
    "stq": ("u = (int)(s * w *", "u = (int)(s *"),
    "z24": ("zd = zpsm == 0x30 ? GS_LE32(*pw) : GS_LE32(*pw) & 0xFFFFFF;", "zd = GS_LE32(*pw);"),
    "z16": ("return 0; /* (a profundidade de 16 bits em uso) */", "; /* (a profundidade de 16 bits em uso) */"),
    "texel24": ("tc = Gs_Expand(tc & 0xFFFFFF, 0x01);", "tc = tc & 0xFFFFFF;"),
    "troca_y": ("x0 = a->x; x1 = b->x; }\n    xa = (int)(x0 + 0.9375f); xb = (int)(x1 + 0.9375f);\n    if (y0 <= y1) { ya = (int)(y0 + 0.9375f); yb = (int)(y1 + 0.9375f); } else { ya = (int)(y1 + 0.9375f); yb = (int)(y0 + 0.9375f); }\n    if (xb <= xa",
                "x0 = a->x; x1 = b->x; y0 = a->y; y1 = b->y; }\n    xa = (int)(x0 + 0.9375f); xb = (int)(x1 + 0.9375f);\n    if (y0 <= y1) { ya = (int)(y0 + 0.9375f); yb = (int)(y1 + 0.9375f); } else { ya = (int)(y1 + 0.9375f); yb = (int)(y0 + 0.9375f); }\n    if (xb <= xa"),
    "confere": ("if (memcmp(sPrCopia, sVram, sizeof(sVram)) != 0) {", "if (0) {"),
}
for nome, (a, b) in mut.items():
    p = f"{t}/{nome}/{C}"
    s = open(p, encoding="utf-8").read()
    assert s.count(a) == 1, f"o mutante {nome} não casou"
    open(p, "w", encoding="utf-8").write(s.replace(a, b))
PY

compila() { # $1 diretório da cópia, $2 saída
    gcc -O2 -w -std=gnu89 -DBT3_TESTE_VU1 -DBT3_TESTE_ENVIO -DBT3_TESTE_ENVIO_ORIGEM -DBT3_TESTE_ENVIO_IGUAL \
        -DBT3_TESTE_ENVIO_PIXEL -DBT3_TESTE_TEX_ADIADA -DBT3_TESTE_PALETA -I"$1/port/src/gs" -I"$RAIZ/include" \
        -I"$RAIZ/port/include" -I"$1/port/src" -I"$1/port" "$RAIZ/port/x360/tools/teste_paleta.c" -o "$2" \
        -Wl,--unresolved-symbols=ignore-all -lm -lpthread
}

for m in ok $MUTANTES; do # (um de cada vez: a máquina tem pouca memória)
    if compila "$T/$m" "$T/t_$m" > "$T/c_$m.log" 2>&1; then
        "$T/t_$m" > "$T/s_$m.txt" 2>&1
        echo $? > "$T/rc_$m"
    fi
done
for m in ok $MUTANTES; do
    [ -f "$T/rc_$m" ] || { falha "$m não compilou"; cat "$T/c_$m.log"; continue; }
    rc=$(cat "$T/rc_$m")
    if [ $m = ok ]; then
        grep -v '^paleta: ' "$T/s_$m.txt"
        [ $rc = 0 ] && grep -q '^tudo certo$' "$T/s_$m.txt" || falha "o teste não passou"
    else
        echo "== mutante $m (saída $rc): $(grep -c '^FALHA' "$T/s_$m.txt") falhas; a primeira: $(grep -m1 '^FALHA' "$T/s_$m.txt" | cut -c1-140)"
        [ $rc = 1 ] || falha "o mutante $m não foi acusado"
    fi
done
if [ $falhas = 0 ]; then echo "== tudo certo (o teste e os ${MUTANTES// /, } acusados)"; else echo "== $falhas falhas"; fi
[ $falhas = 0 ]
