#!/usr/bin/env bash
# (BT3_ENTREGA_UNICA) O teste no host da entrega numa passada só (port/x360/include/entrega_unica.h e a cola do
# port/x360/src/gs/gs_d3d.cpp) contra as quatro passadas de antes, extraídas do gs_d3d.cpp como estão pelo
# entrega_unica_extrai.py, pelo teste_entrega_unica.cpp, num diretório temporário (sem XDK, sem emulador, sem dados do jogo):
#   port/x360/tools/teste_entrega_unica.sh
# 1. o teste na x86 (g++): tem de sair com 0 e dizer "tudo certo";
# 2. os mutantes, em cópias dos fontes, cada um tem de ser acusado (saída 1):
#    sembuffers  a passada que planeja a VU1 sem o par de buffers;
#    limpa       o cleared que conta o desenho da VU1 que não coube;
#    capv        a conta do que cabe com um vértice a menos;
#    ni          os índices do par que não andam;
#    jogo        a VU1 direto com o índice do par no lugar da posição da lista;
#    pedv        o pedido de vértices com a faixa ao contrário;
#    queralvo    as profundidades de alvos fora da tabela do quadro;
#    quercount   as profundidades pedidas por desenhos sem vértices;
#    turno       a procura só da nativa 6;
#    procura     a procura sem o turno_procura (sem a conferência do tamanho e com a textura já criada);
#    pedido      o pedido da VU1 que não entra nos máximos;
#    modoz       as profundidades criadas com a profundidade desligada;
#    confere     a conferência que não conta a divergência.
# Sai com 0 só se o teste passou e todos os mutantes foram acusados.
set -uo pipefail
RAIZ=${RAIZ:-$(cd "$(dirname "$0")/../../.." && pwd)}
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
falhas=0
falha() { echo ">> FALHA: $*"; falhas=$((falhas + 1)); }

MUTANTES="sembuffers limpa capv ni jogo pedv queralvo quercount turno procura pedido modoz confere"
for m in ok $MUTANTES; do
    mkdir -p "$T/$m/inc"
    cp "$RAIZ/port/x360/include/entrega_unica.h" "$T/$m/inc/"
    cp "$RAIZ/port/x360/src/gs/gs_d3d.cpp" "$T/$m/"
done
python3 - "$T" <<'PY' || falha "um mutante não casou"
import sys
t = sys.argv[1]
H = "inc/entrega_unica.h"
D = "gs_d3d.cpp"
mut = {
    "sembuffers": (H, "if (!e->semBuffers && d->vu >= 1", "if (d->vu >= 1"),
    "limpa": (H, "!(d->vu && s->vuIni[n] == ~0u)", "!(d->vu && 0)"),
    "capv": (H, "hi - lo + 1 > e->capV - nv", "hi - lo > e->capV - nv"),
    "ni": (H, "                ni += d->count;\n", ""),
    "jogo": (H, "                s->vuIni[n] = d->first;", "                s->vuIni[n] = ni;"),
    "pedv": (H, "s->pedV[f] += hi >= lo ? hi - lo + 1 : 0;", "s->pedV[f] += hi - lo + 1;"),
    "queralvo": (H, "d->target < e->targetCount &&", "d->target < MAX_TARGETS &&"),
    "quercount": (H, "if (e->modoZ && d->native == 0 && d->count != 0 &&", "if (e->modoZ && d->native == 0 &&"),
    "turno": (H, "(d->native == 6 || d->native == 7)", "(d->native == 6)"),
    "procura": (D, "    e->procuraTurno = turno_procura();", "    e->procuraTurno = gVistasTurnoLigado;"),
    "pedido": (D, "    if (!e.semBuffers) {\n        vu_plano_pedido(sEu.s.pedV, sEu.s.pedI);\n    }", "    (void)0;"),
    "confere": (D, "    sEu.divergentes += d;", "    sEu.divergentes += 0;"),
    "modoz": (D, "    if (sModoZ != 0) {\n        prof_cria_quer(q, sEu.s.quer);\n    }", "    prof_cria_quer(q, sEu.s.quer);"),
}
for nome, (arq, a, b) in mut.items():
    p = f"{t}/{nome}/{arq}"
    s = open(p, encoding="utf-8").read()
    assert s.count(a) == 1, f"o mutante {nome} não casou"
    open(p, "w", encoding="utf-8").write(s.replace(a, b))
PY

for m in ok $MUTANTES; do
    ( python3 "$RAIZ/port/x360/tools/entrega_unica_extrai.py" "$T/$m/gs_d3d.cpp" "$T/$m" > "$T/c_$m.log" 2>&1 &&
      g++ -O2 -w -I"$T/$m" -I"$T/$m/inc" -I"$RAIZ/port/src/gs" -I"$RAIZ/include" -I"$RAIZ/port/include" \
          "$RAIZ/port/x360/tools/teste_entrega_unica.cpp" -o "$T/t_$m" >> "$T/c_$m.log" 2>&1 &&
      { "$T/t_$m" > "$T/s_$m.txt" 2>&1; echo $? > "$T/rc_$m"; } ) &
done
wait
for m in ok $MUTANTES; do
    [ -f "$T/rc_$m" ] || { falha "$m não compilou"; cat "$T/c_$m.log"; continue; }
    rc=$(cat "$T/rc_$m")
    if [ $m = ok ]; then
        cat "$T/s_$m.txt"
        [ $rc = 0 ] && grep -q '^tudo certo$' "$T/s_$m.txt" || falha "o teste não passou"
    else
        echo "== mutante $m (saída $rc): $(grep -c '^FALHA' "$T/s_$m.txt") falhas; a primeira: $(grep -m1 '^FALHA' "$T/s_$m.txt" | cut -c1-150)"
        [ $rc = 1 ] || falha "o mutante $m não foi acusado"
    fi
done
if [ $falhas = 0 ]; then echo "== tudo certo (o teste e os ${MUTANTES// /, } acusados)"; else echo "== $falhas falhas"; fi
[ $falhas = 0 ]
