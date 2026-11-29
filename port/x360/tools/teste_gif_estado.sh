#!/usr/bin/env bash
# (BT3_GIF_ESTADO) O teste no host da memória do estado das primitivas diretas da GIF (o draw_state_gif, o draw_state, o
# est_acerta e o est_guarda do port/src/gs/gs_draw.c, extraídos como estão pelo gif_estado_extrai.py), pelo
# teste_gif_estado.c, num diretório temporário (sem build do jogo, sem emulador, sem dados do jogo):
#   port/x360/tools/teste_gif_estado.sh
# 1. o teste na x86 (gcc): sem a chave, com ela, com a conferência e com a conferência diante da memória envenenada; tem de
#    sair com 0 e dizer "tudo certo";
# 2. os mutantes, em cópias do gs_draw.c, cada um tem de ser acusado (saída 1): o acerto que não limpa o stale do alvo, o
#    que não zera o sWholeFrame, a memória que guarda com o sWholeFrame ligado, o topo que não vem do tipo, a chave sem o
#    TEST, o acerto que não põe o sLast, a chave da textura sem a época e a conferência que nunca conta divergência.
#    A referência (a rodada A) chama o draw_state como o GsGpu_Draw chamava, sem passar pelo draw_state_gif.
# Sai com 0 só se o teste passou e todos os mutantes foram acusados.
set -uo pipefail
RAIZ=${RAIZ:-$(cd "$(dirname "$0")/../../.." && pwd)}
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
falhas=0
falha() { echo ">> FALHA: $*"; falhas=$((falhas + 1)); }

MUTANTES="stale inteira guarda topo chave slast epoca confere"
for m in ok $MUTANTES; do
    mkdir -p "$T/$m"
    cp "$RAIZ/port/src/gs/gs_draw.c" "$T/$m/gs_draw.c"
done
python3 - "$T" <<'PY' || falha "um mutante não casou"
import sys
t = sys.argv[1]
mut = {
    "stale": ("            gsTargets[d->target].stale = 0;\n        }\n        if (!sGif.confere) {",
              "            (void)0;\n        }\n        if (!sGif.confere) {"),
    "inteira": ("        sWholeFrame = 0;\n        if (!((gGs.prim >> 4) & 1) && sprite) {", "        if (!((gGs.prim >> 4) & 1) && sprite) {"),
    "guarda": ("    if (r && !sWholeFrame) {\n        est_guarda(ctx, 0, d, *us, *vs);", "    if (r) {\n        est_guarda(ctx, 0, d, *us, *vs);"),
    "topo": ("int topo = type == 1 ? 1 : type == 0 ? 2 : 0, sprite = type == 6, r;", "int topo = 0, sprite = type == 6, r;"),
    "chave": ("(e)->t0 == gGs.tex0[ctx_] && (e)->test == gGs.test[ctx_] && \\", "(e)->t0 == gGs.tex0[ctx_] && \\"),
    "slast": ("        sLast = t;\n        memcpy(d, &e->d, sizeof(*d));\n        return 1;", "        memcpy(d, &e->d, sizeof(*d));\n        return 1;"),
    "epoca": ("    if (e->epoch == gGsPageEpoch && t < &sTex[gsTexCount] && t->tex == e->d.tex &&\n        t->tex0 == (e->t0 & 0x1FFFFFFFFFFFFFFFull) && t->texa == e->texa && t->gen == e->gen) {\n        sLast = t;\n        memcpy(d,",
              "    if (t < &sTex[gsTexCount] && t->tex == e->d.tex &&\n        t->tex0 == (e->t0 & 0x1FFFFFFFFFFFFFFFull) && t->texa == e->texa && t->gen == e->gen) {\n        sLast = t;\n        memcpy(d,"),
    "confere": ("                sGif.divergencias++;\n", "                (void)0;\n"),
}
for nome, (a, b) in mut.items():
    p = f"{t}/{nome}/gs_draw.c"
    s = open(p, encoding="utf-8").read()
    assert s.count(a) == 1, f"o mutante {nome} não casou"
    open(p, "w", encoding="utf-8").write(s.replace(a, b))
PY

for m in ok $MUTANTES; do
    ( python3 "$RAIZ/port/x360/tools/gif_estado_extrai.py" "$T/$m/gs_draw.c" "$T/$m" > "$T/c_$m.log" 2>&1 &&
      gcc -O1 -std=gnu99 -Wall -Wno-unused-function -Wno-unused-variable -I"$T/$m" -I"$RAIZ/port/src/gs" -I"$RAIZ/include" \
          -I"$RAIZ/port/include" "$RAIZ/port/x360/tools/teste_gif_estado.c" -o "$T/t_$m" >> "$T/c_$m.log" 2>&1 &&
      { "$T/t_$m" > "$T/s_$m.txt" 2>&1; echo $? > "$T/rc_$m"; } ) &
done
wait
for m in ok $MUTANTES; do
    [ -f "$T/rc_$m" ] || { falha "$m não compilou"; cat "$T/c_$m.log"; continue; }
    rc=$(cat "$T/rc_$m")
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
