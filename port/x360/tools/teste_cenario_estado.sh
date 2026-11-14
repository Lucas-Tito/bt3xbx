#!/usr/bin/env bash
# (BT3_CENARIO_ENXUTO) O teste no host da memória do estado das corridas do cenário com vagas escolhidas pela chave (o
# cc_estado do port/src/gs/gs_draw.c, extraído como está, com o draw_state, o est_acerta e o est_guarda reais que o
# gif_estado_extrai.py extrai), pelo teste_gif_estado.c com -DTESTE_CENARIO_ESTADO, num diretório temporário (sem build do
# jogo, sem emulador, sem dados do jogo):
#   port/x360/tools/teste_cenario_estado.sh
# 1. o teste na x86 (gcc): a referência (o draw_state a cada corrida), pelas vagas, com a conferência e com as vagas
#    envenenadas; tem de sair com 0 e dizer "tudo certo";
# 2. os mutantes, em cópias do gs_draw.c, cada um tem de ser acusado (saída 1): o sEstBase que não volta, o acerto lido de
#    outro vu, o draw_state completo com outro vu, a guarda com outro vu (nenhum acerto), a conferência que nunca conta e o
#    estrago (BT3_CENARIO_ENXUTO_ESTRAGA=2) que não muda nada.
# Compila um de cada vez (a máquina tem pouca memória). Sai com 0 só se o teste passou e todos os mutantes foram acusados.
set -uo pipefail
RAIZ=${RAIZ:-$(cd "$(dirname "$0")/../../.." && pwd)}
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
falhas=0
falha() { echo ">> FALHA: $*"; falhas=$((falhas + 1)); }

MUTANTES="restaura vu_acerto vu_completo vu_guarda confere estraga"
for m in ok $MUTANTES; do
    mkdir -p "$T/$m"
    cp "$RAIZ/port/src/gs/gs_draw.c" "$T/$m/gs_draw.c"
done
python3 - "$T" <<'PY' || falha "um mutante não casou"
import sys
t = sys.argv[1]
mut = {
    "restaura": ("    sEstBase = antes;\n    return r;\n}", "    (void)antes;\n    return r;\n}"),
    "vu_acerto": ("    if (est_acerta(ctx, 2, d)) {\n        r = 1;\n        sCcEst[1]++;", "    if (est_acerta(ctx, 1, d)) {\n        r = 1;\n        sCcEst[1]++;"),
    "vu_completo": ("        r = draw_state(ctx, 0, 0, 2, d, &us, &vs);\n        if (r) {\n            est_guarda(ctx, 2, d, us, vs);",
                    "        r = draw_state(ctx, 0, 0, 1, d, &us, &vs);\n        if (r) {\n            est_guarda(ctx, 2, d, us, vs);"),
    "vu_guarda": ("            est_guarda(ctx, 2, d, us, vs);\n        } else {\n            par[ctx & 1].valido = 0;",
                  "            est_guarda(ctx, 3, d, us, vs);\n        } else {\n            par[ctx & 1].valido = 0;"),
    "confere": ("            if (draw_state(ctx, 0, 0, 2, &c, &us, &vs) != 1 || memcmp(&c, d, sizeof(c)) != 0) {\n                sCcEst[5]++;",
                "            if (draw_state(ctx, 0, 0, 2, &c, &us, &vs) != 1 && memcmp(&c, d, sizeof(c)) != 0) {\n                sCcEst[5]++;"),
    "estraga": ("            d->blendc += 1.0f;", "            d->blendc += 0.0f;"),
}
for nome, (a, b) in mut.items():
    p = f"{t}/{nome}/gs_draw.c"
    s = open(p, encoding="utf-8").read()
    assert s.count(a) == 1, f"o mutante {nome} não casou"
    open(p, "w", encoding="utf-8").write(s.replace(a, b))
PY

# o bloco do cc_estado (as vagas, os contadores e a função), como está
extrai_cc() { # $1 gs_draw.c, $2 pasta
    python3 - "$1" "$2" <<'PY'
import pathlib, sys
s = pathlib.Path(sys.argv[1]).read_text(encoding="utf-8")
a = "#define CC_EST_VAGAS 128u\n"
if s.count(a) != 1:
    sys.exit("o bloco do cc_estado não foi achado uma vez só")
ini = s.index(a)
fim = s.index("\n}\n", s.index("static int cc_estado(int ctx, GsDraw *d) {", ini)) + 3
pathlib.Path(sys.argv[2], "cc_extraido.h").write_text(s[ini:fim], encoding="utf-8")
PY
}

for m in ok $MUTANTES; do
    if python3 "$RAIZ/port/x360/tools/gif_estado_extrai.py" "$T/$m/gs_draw.c" "$T/$m" > "$T/c_$m.log" 2>&1 &&
       extrai_cc "$T/$m/gs_draw.c" "$T/$m" >> "$T/c_$m.log" 2>&1 &&
       gcc -O1 -std=gnu99 -Wall -Wno-unused-function -Wno-unused-variable -DTESTE_CENARIO_ESTADO -I"$T/$m" -I"$RAIZ/port/src/gs" \
           -I"$RAIZ/include" -I"$RAIZ/port/include" "$RAIZ/port/x360/tools/teste_gif_estado.c" -o "$T/t_$m" >> "$T/c_$m.log" 2>&1; then
        "$T/t_$m" > "$T/s_$m.txt" 2>&1
        rc=$?
    else
        falha "$m não compilou"
        cat "$T/c_$m.log"
        continue
    fi
    if [ $m = ok ]; then
        cat "$T/c_$m.log" "$T/s_$m.txt"
        [ $rc = 0 ] && grep -q '^tudo certo$' "$T/s_$m.txt" || falha "o teste não passou"
    else
        echo "== mutante $m (saída $rc): $(grep -c '^FALHA' "$T/s_$m.txt") falhas; a primeira: $(grep -m1 '^FALHA' "$T/s_$m.txt" | cut -c1-120)"
        [ $rc = 1 ] || falha "o mutante $m não foi acusado"
    fi
done
if [ $falhas = 0 ]; then echo "== tudo certo (o teste e os ${MUTANTES// /, } acusados)"; else echo "== $falhas falhas"; fi
[ $falhas = 0 ]
