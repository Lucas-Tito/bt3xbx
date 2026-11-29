#!/usr/bin/env bash
# (BT3_ENVIO_IGUAL) O teste no host da decisão de pular o pedaço de imagem que a VRAM já tem (port/x360/include/envio_igual.h,
# o transfer_data do port/src/gs/gs_core.c), pelo teste_envio_igual.c, num diretório temporário (sem build do jogo, sem
# emulador, sem dados do jogo):
#   port/x360/tools/teste_envio_igual.sh
# 1. o teste na x86 (gcc, -DBT3_TESTE_VU1 -DBT3_TESTE_ENVIO -DBT3_TESTE_ENVIO_IGUAL): os casos e o sorteio, sem a chave,
#    com ela e com a conferência; tem de sair com 0 e dizer "tudo certo";
# 2. os mutantes, em cópias dos fontes, cada um tem de ser acusado (saída 1): sem os selos dos blocos, sem o vram_rw
#    marcar o bloco, sem a conferência do quadro, sem a recusa do alvo válido, sem o StateBack apagar os selos, sem a marca
#    leve, sem o selo novo depois de uma escrita no meio do envio, com um selo por pedaço (perde pulos), sem a posição
#    avançar no pulo e com a conferência total sempre igual.
# Sai com 0 só se o teste passou e todos os mutantes foram acusados.
set -uo pipefail
RAIZ=${RAIZ:-$(cd "$(dirname "$0")/../../.." && pwd)}
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
falhas=0
falha() { echo ">> FALHA: $*"; falhas=$((falhas + 1)); }

MUTANTES="selos vramrw quadro alvo estado marca externa porpedaco tpos confere"
for m in ok $MUTANTES; do
    mkdir -p "$T/$m/port/x360/src"
    cp -r "$RAIZ/port/src" "$T/$m/port/"
    cp -r "$RAIZ/port/x360/include" "$T/$m/port/x360/"
    cp -r "$RAIZ/port/x360/src/gs" "$T/$m/port/x360/src/"
done
python3 - "$T" <<'PY' || falha "um mutante não casou"
import sys
t = sys.argv[1]
H = "port/x360/include/envio_igual.h"
C = "port/src/gs/gs_core.c"
mut = {
    "selos": (H, "    if (!ei_blocos(e->blocos,", "    if (0 && !ei_blocos(e->blocos,"),
    "vramrw": (C, "ei_externa(&sEi, ei_bloco(bp, bw, psm, x, y));", "(void)0;"),
    "quadro": (H, "return a->quadro == quadro ? EI_PULA : EI_ANTERIOR;", "return EI_PULA;"),
    "alvo": (C, "} else if (GsDraw_AlvoNasPaginas(eiFirst, eiLast)) {", "} else if (0) {"),
    "estado": (C, "ei_tudo_fora(&sEi); /* (BT3_ENVIO_IGUAL) a VRAM voltou de outro lugar */", "(void)0;"),
    "marca": (H, "if (m[0] != a->marca[0] || m[1] != a->marca[1] || m[2] != a->marca[2]) {", "if (0) {"),
    "externa": (H, "if (e->seloEnvio == 0 || e->externasEnvio != e->externas) {", "if (e->seloEnvio == 0) {"),
    "porpedaco": (H, "if (e->seloEnvio == 0 || e->externasEnvio != e->externas) {", "if (1) {"),
    "tpos": (C, "gs.tpos = fim; /* os mesmos bytes", "(void)fim; /* os mesmos bytes"),
    "confere": (C, "if (envio_igual_soma(eiFirst, eiLast) == eiAntes) {", "if (1) {"),
}
for nome, (arq, a, b) in mut.items():
    p = f"{t}/{nome}/{arq}"
    s = open(p, encoding="utf-8").read()
    assert s.count(a) == 1, f"o mutante {nome} não casou"
    open(p, "w", encoding="utf-8").write(s.replace(a, b))
PY

compila() { # $1 diretório da cópia, $2 saída, $3 passos do sorteio
    gcc -O2 -w -std=gnu89 -DBT3_TESTE_VU1 -DBT3_TESTE_ENVIO -DBT3_TESTE_ENVIO_IGUAL -DPASSOS="$3" \
        -I"$1/port/src/gs" -I"$RAIZ/include" -I"$RAIZ/port/include" -I"$1/port/src" -I"$1/port" \
        "$RAIZ/port/x360/tools/teste_envio_igual.c" -o "$2" -Wl,--unresolved-symbols=ignore-all -lm -lpthread
}

for m in ok $MUTANTES; do
    passos=1500; [ $m = ok ] && passos=4000
    compila "$T/$m" "$T/t_$m" $passos > "$T/c_$m.log" 2>&1 || { falha "$m não compilou"; cat "$T/c_$m.log"; continue; }
    "$T/t_$m" > "$T/s_$m.txt" 2>&1; rc=$?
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
