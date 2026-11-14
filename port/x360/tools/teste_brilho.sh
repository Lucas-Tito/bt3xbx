#!/usr/bin/env bash
# (BT3_BRILHO_GPU) O teste no host da regra do caso 6 com volta (o caso6_memoria do port/src/gs/gs_core.c), pelo
# teste_brilho.c, num diretório temporário (sem build do jogo, sem emulador, sem dados do jogo):
#   port/x360/tools/teste_brilho.sh
# 1. o teste na x86 (gcc): o brilho sem envio, com envio dentro da 0x1F6 e com o envio que acaba na 0x1F5, a passada das
#    paletas e a textura na VRAM, pelo vertex e pelo gv_vertex, com a chave em 0, em 0 com o diagnóstico e em 1; tem de sair
#    com 0 e dizer "tudo certo";
# 2. os mutantes, em cópias do gs_core.c, cada um tem de ser acusado (saída 1):
#    a página que nunca volta: nunca_volta (sem os dois motivos), so_destino (sem o motivo da textura);
#    a página que volta cedo demais: destino_sem_geracao (a vaga do destino vale sem conferir a geração: a passada das
#    paletas vai à GPU), tme_ignorado (o TEX0 que sobrou conta num sprite sem textura: a passada das paletas vai à GPU),
#    textura_sem_geracao, textura_perdida e textura_sem_limpo (a textura que está na VRAM tida como da GPU);
#    e chave_ignorada (a regra nova com a chave em 0), vertex_antiga e gv_antiga (um dos dois caminhos com a regra de
#    sempre), conta_textura (o contador do motivo textura parado) e resumo_textura (o trecho que não passa à rodada).
# Sai com 0 só se o teste passou e todos os mutantes foram acusados.
set -uo pipefail
RAIZ=${RAIZ:-$(cd "$(dirname "$0")/../../.." && pwd)}
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
falhas=0
falha() { echo ">> FALHA: $*"; falhas=$((falhas + 1)); }

MUTANTES="nunca_volta so_destino destino_sem_geracao tme_ignorado textura_sem_geracao textura_perdida textura_sem_limpo"
MUTANTES="$MUTANTES chave_ignorada vertex_antiga gv_antiga conta_textura resumo_textura"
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
TEX = "return limpo && !perdido && gen == gGsPageGen[(tbp / 32) & 511];"
mut = {
    "nunca_volta": ("motivo = bg_destino_gpu(fb) ? 1 : bg_textura_gpu(ctx, fb) ? 2 : 0;", "motivo = 0;"),
    "so_destino": ("motivo = bg_destino_gpu(fb) ? 1 : bg_textura_gpu(ctx, fb) ? 2 : 0;", "motivo = bg_destino_gpu(fb) ? 1 : 0;"),
    "destino_sem_geracao": ("return gen == gGsPageGen[p & 511] && (limpo || desenhos != 0);", "return limpo || desenhos != 0;"),
    "tme_ignorado": ("if (!((gs.prim >> 4) & 1) || (tbp & 0x1F) != 0", "if ((tbp & 0x1F) != 0"),
    "textura_sem_geracao": (TEX, "return limpo && !perdido;"),
    "textura_perdida": (TEX, "return limpo && gen == gGsPageGen[(tbp / 32) & 511];"),
    "textura_sem_limpo": (TEX, "return !perdido && gen == gGsPageGen[(tbp / 32) & 511];"),
    "chave_ignorada": ("return sBgLiga ? motivo == 0 : 1;", "return motivo == 0;"),
    "vertex_antiga": ("== 1 && caso6_memoria(ctx, fb, 1)) {", "== 1 && gGsPageGen[fb] != 0) {"),
    "gv_antiga": ("== 1 && caso6_memoria(ctx, fbp, !sGvGravando)) {", "== 1 && gGsPageGen[fbp] != 0) {"),
    "conta_textura": ("            sBgTex[fb]++;", "            ;"),
    "resumo_textura": ("sBgTexT[p] += sBgTex[p];", ";"),
}
for nome, (a, b) in mut.items():
    p = f"{t}/{nome}/{C}"
    s = open(p, encoding="utf-8").read()
    assert s.count(a) == 1, f"o mutante {nome} não casou"
    open(p, "w", encoding="utf-8").write(s.replace(a, b))
PY

compila() { # $1 diretório da cópia, $2 saída
    gcc -O2 -w -std=gnu89 -DBT3_TESTE_VU1 -DBT3_TESTE_GIF_VERT -DBT3_TESTE_PALETA -I"$1/port/src/gs" -I"$RAIZ/include" \
        -I"$RAIZ/port/include" -I"$1/port/src" -I"$1/port" "$RAIZ/port/x360/tools/teste_brilho.c" -o "$2" \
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
        grep -v '^gs: ' "$T/s_$m.txt"
        [ $rc = 0 ] && grep -q '^tudo certo$' "$T/s_$m.txt" || falha "o teste não passou"
    else
        echo "== mutante $m (saída $rc): $(grep -c '^FALHA' "$T/s_$m.txt") falhas; a primeira: $(grep -m1 '^FALHA' "$T/s_$m.txt" | cut -c1-150)"
        [ $rc = 1 ] || falha "o mutante $m não foi acusado"
    fi
done
if [ $falhas = 0 ]; then echo "== tudo certo (o teste e os ${MUTANTES// /, } acusados)"; else echo "== $falhas falhas"; fi
[ $falhas = 0 ]
