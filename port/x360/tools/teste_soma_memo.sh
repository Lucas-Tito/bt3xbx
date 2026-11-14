#!/usr/bin/env bash
# (BT3_SOMA_MEMO) O teste no host da soma lembrada dentro do trabalho da gravação (port/x360/include/envio_origem.h e os
# ganchos do port/src/gs/gs_core.c), pelo teste_soma_memo.c, num diretório temporário (sem build do jogo, sem emulador, sem
# dados do jogo):
#   port/x360/tools/teste_soma_memo.sh
# 1. o teste na x86 (gcc, com o BT3_ENVIO_ORIGEM ligado, a cópia adiada desligada e ligada): sem a chave, com ela, com a
#    conferência e com a conferência diante da textura mexida dentro do trabalho; tem de sair com 0 e dizer "tudo certo";
# 2. os mutantes, em cópias dos fontes, cada um tem de ser acusado (saída 1):
#    trabalho   o fim do trabalho que não muda o número do trabalho (a soma de antes vale depois que o jogo reescreveu);
#    chamada    o gs_trabalho_fim sem o fim do trabalho da soma;
#    vale       a memória usada também fora da memória do jogo (o buffer do XGKICK, com outros bytes);
#    valefim    o fim do Gs_Gif da memória do jogo que não desliga a regra (o XGKICK seguinte usa a memória);
#    bytes      a vaga achada sem comparar o tamanho (o mesmo ponteiro em pedaços de outro tamanho);
#    ponteiro   a vaga achada sem comparar o ponteiro;
#    guarda     a vaga guardada sem o número do trabalho (a memória nunca acerta);
#    confere    a conferência que não conta a divergência.
# Sai com 0 só se o teste passou e todos os mutantes foram acusados.
set -uo pipefail
RAIZ=${RAIZ:-$(cd "$(dirname "$0")/../../.." && pwd)}
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
falhas=0
falha() { echo ">> FALHA: $*"; falhas=$((falhas + 1)); }

MUTANTES="trabalho chamada vale valefim bytes ponteiro guarda confere"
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
H = "port/x360/include/envio_origem.h"
mut = {
    "trabalho": (H, "    if (++m->trabalho == 0) {", "    if (m->trabalho == 0) {"),
    "chamada": (C, "#ifdef GS_ENVIO_ORIGEM\n    eo_soma_trabalho_fim();\n#endif\n", ""),
    "vale": (H, "    if (m->vagas == NULL || !m->vale) {", "    if (m->vagas == NULL) {"),
    "valefim": (C, "#define AD_ORIGEM_FIM() (sAd.origem = 0, EO_SM_VALE(0))", "#define AD_ORIGEM_FIM() (sAd.origem = 0)"),
    "bytes": (H, "        if (v->trabalho == m->trabalho && v->p == p && v->bytes == bytes) {",
              "        if (v->trabalho == m->trabalho && v->p == p) {"),
    "ponteiro": (H, "        if (v->trabalho == m->trabalho && v->p == p && v->bytes == bytes) {",
                 "        if (v->trabalho == m->trabalho && v->bytes == bytes) {"),
    "guarda": (H, "    m->vagas[livre].trabalho = m->trabalho;", "    m->vagas[livre].trabalho = 0;"),
    "confere": (H, "                    m->divergencias++;\n", ""),
}
for nome, (arq, a, b) in mut.items():
    p = f"{t}/{nome}/{arq}"
    s = open(p, encoding="utf-8").read()
    assert s.count(a) == 1, f"o mutante {nome} não casou"
    open(p, "w", encoding="utf-8").write(s.replace(a, b))
PY

compila() { # $1 diretório da cópia, $2 saída
    gcc -O2 -w -std=gnu89 -DBT3_TESTE_VU1 -DBT3_TESTE_ENVIO -DBT3_TESTE_ENVIO_ORIGEM -DBT3_TESTE_ENVIO_IGUAL \
        -DBT3_TESTE_ENVIO_PIXEL -DBT3_TESTE_TEX_ADIADA -I"$1/port/src/gs" -I"$RAIZ/include" -I"$RAIZ/port/include" \
        -I"$1/port/src" -I"$1/port" "$RAIZ/port/x360/tools/teste_soma_memo.c" -o "$2" -Wl,--unresolved-symbols=ignore-all \
        -lm -lpthread
}

for m in ok $MUTANTES; do # (compilados e rodados juntos; o resultado de cada um lido depois)
    ( compila "$T/$m" "$T/t_$m" > "$T/c_$m.log" 2>&1 && { "$T/t_$m" > "$T/s_$m.txt" 2>&1; echo $? > "$T/rc_$m"; } ) &
done
wait
for m in ok $MUTANTES; do
    [ -f "$T/rc_$m" ] || { falha "$m não compilou"; cat "$T/c_$m.log"; continue; }
    rc=$(cat "$T/rc_$m")
    if [ $m = ok ]; then
        cat "$T/s_$m.txt"
        [ $rc = 0 ] && grep -q '^tudo certo$' "$T/s_$m.txt" || falha "o teste não passou"
    else
        echo "== mutante $m (saída $rc): $(grep -c '^FALHA' "$T/s_$m.txt") falhas; a primeira: $(grep -m1 '^FALHA' "$T/s_$m.txt" | cut -c1-140)"
        [ $rc = 1 ] || falha "o mutante $m não foi acusado"
    fi
done
if [ $falhas = 0 ]; then echo "== tudo certo (o teste e os ${MUTANTES// /, } acusados)"; else echo "== $falhas falhas"; fi
[ $falhas = 0 ]
