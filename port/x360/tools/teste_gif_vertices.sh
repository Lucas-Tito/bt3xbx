#!/usr/bin/env bash
# (BT3_GIF_VERTICES) O teste no host do decodificador de GIFtag inteiro (gs_core.c: gv_entra, gv_corre, gv_vertex) e do
# desenho seguido (gs_draw.c: segue_*), pelo teste_gif_vertices.c, num diretório temporário (sem build do jogo, sem
# emulador, sem dados do jogo):
#   port/x360/tools/teste_gif_vertices.sh
# 1. o teste na x86 (gcc, o gs_core.c incluído e o gs_draw.c de verdade num backend mínimo), sem e com o BT3_ALFA_ORIGEM
#    (o da build do 360, com o alfa de cada desenho na comparação): sem a chave, com ela, com a conferência, com a
#    conferência diante do decodificador e do desenho seguido estragados, e com os dois estragados sem a conferência; tem
#    de sair com 0 e dizer "tudo certo";
# 2. os mutantes, em cópias do gs_core.c e do gs_draw.c, cada um tem de ser acusado (saída 1). No decodificador: o ST do
#    PACKED que não grava o Q, o XYZ3 do REGLIST que desenha, o UV do REGLIST fora da contagem dos registradores, o PRIM do
#    REGLIST que não esvazia a fila, o ADC do PACKED ignorado, o GIFtag aceito com um quadword a menos no pedaço, o A+D aceito
#    pelo decodificador e a conferência que nunca conta. No desenho seguido: a testemunha sem o TEX0, sem a época das
#    páginas, sem a contagem de desenhos, sem o espaço na lista e sem o PRIM, a cor sempre lisa, o
#    armado com FST e a conferência que nunca conta. No laço do A+D: a última escrita esquecida e o GIFtag aceito com um
#    quadword a menos. No diagnóstico (BT3_GIF_VERTICES_DIAG): um motivo de não armar esquecido e o contexto diferente fora
#    dos motivos de não seguir (as somas não fecham).
# Sai com 0 só se o teste passou e todos os mutantes foram acusados.
set -uo pipefail
RAIZ=${RAIZ:-$(cd "$(dirname "$0")/../../.." && pwd)}
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
falhas=0
falha() { echo ">> FALHA: $*"; falhas=$((falhas + 1)); }

MUTANTES="st_q xyz3 conta_uv prim_fila adc pedaco ad confere_gv tex0 epoca desenhos espaco prim lisa fst confere_seg ad_falta ad_pedaco diag_motivo diag_seguir"
for m in ok $MUTANTES; do
    mkdir -p "$T/$m/port/src" "$T/$m/port/x360/src"
    cp -r "$RAIZ/port/src" "$T/$m/port/"
    cp -r "$RAIZ/port/x360/include" "$T/$m/port/x360/"
    cp -r "$RAIZ/port/x360/src/gs" "$T/$m/port/x360/src/"
done
python3 - "$T" <<'PY' || falha "um mutante não casou"
import sys
t = sys.argv[1]
C, D = "port/src/gs/gs_core.c", "port/src/gs/gs_draw.c"
mut = {
    "st_q": (C, "            case 0x2: gs.st = lo; { uint32_t qq = (uint32_t)hi; memcpy(&gs.q, &qq, 4); } break;\n            case 0x3: gs.uv = (lo",
             "            case 0x2: gs.st = lo; break;\n            case 0x3: gs.uv = (lo"),
    "xyz3": (C, "            case 0xC: gv_vertex(d & 0xFFFF, (d >> 16) & 0xFFFF, (uint32_t)((d >> 32) & 0xFFFFFF), 0); regs++; break;",
             "            case 0xC: gv_vertex(d & 0xFFFF, (d >> 16) & 0xFFFF, (uint32_t)((d >> 32) & 0xFFFFFF), 1); regs++; break;"),
    "conta_uv": (C, "            case 0x3: gs.uv = d; regs++; break;", "            case 0x3: gs.uv = d; break;"),
    "prim_fila": (C, "            case 0x0: gs.primRaw = d; prim_update(); gs.vcount = 0; gs.strip = 0; regs++; break;",
                  "            case 0x0: gs.primRaw = d; prim_update(); gs.strip = 0; regs++; break;"),
    "adc": (C, "            case 0x5: gv_vertex(lo & 0xFFFF, (lo >> 32) & 0xFFFF, (uint32_t)hi, !((hi >> 47) & 1)); break;",
            "            case 0x5: gv_vertex(lo & 0xFFFF, (lo >> 32) & 0xFFFF, (uint32_t)hi, 1); break;"),
    "pedaco": (C, "    if (nq > qwc) {\n        sGv.foraPedaco++;", "    if (nq > qwc + 1) {\n        sGv.foraPedaco++;"),
    "ad": (C, "            if (((tag_hi >> (4 * k)) & 15) == 0xE) {", "            if (((tag_hi >> (4 * k)) & 15) == 0xE && 0) {"),
    "confere_gv": (C, "        if (dd || dv || de) {\n            sGv.divergencias++;", "        if (0) {\n            sGv.divergencias++;"),
    "tex0": (D, "    if (a->prim != gGs.prim || a->t0 != gGs.tex0[ctx] || a->test != gGs.test[ctx] ||",
             "    if (a->prim != gGs.prim || a->test != gGs.test[ctx] ||"),
    "epoca": (D, "        a->alvos != sAlvosMuda || a->epoch != gGsPageEpoch || a->white != gsWhite ||",
              "        a->alvos != sAlvosMuda || a->white != gsWhite ||"),
    "desenhos": (D, "        a->draws != gsDraws || a->nDraws != gsDrawCount || a->nVerts != gsVertCount ||",
                 "        a->draws != gsDraws || a->nVerts != gsVertCount ||"),
    "espaco": (D, "    if (!a->armado || a->ctx != ctx || GS_NO_PICTURE || gsVertCount + 6 > CAP_VERTS || gsDrawCount == CAP_DRAWS ||",
               "    if (!a->armado || a->ctx != ctx || GS_NO_PICTURE ||"),
    "prim": (D, "    if (a->prim != gGs.prim || a->t0 != gGs.tex0[ctx] ||", "    if (a->t0 != gGs.tex0[ctx] ||"),
    "lisa": (D, "        const GsVertex *c = a->gouraud ? &v[i] : &v[2];", "        const GsVertex *c = &v[2];"),
    "fst": (D, "    if (type != 3 || fst || tbo || battleText ||", "    if (type != 3 || tbo || battleText ||"),
    "ad_falta": (C, "        for (k = 0; k < loops; k++) {\n            uint64_t lo = PS2_PKT64(q[2 * k]), hi = PS2_PKT64(q[2 * k + 1]);",
                 "        for (k = 0; k + 1 < loops; k++) {\n            uint64_t lo = PS2_PKT64(q[2 * k]), hi = PS2_PKT64(q[2 * k + 1]);"),
    "ad_pedaco": (C, "(tag_hi & 15) == 0xE && loops <= qwc && !gGsGifVertConf", "(tag_hi & 15) == 0xE && loops <= qwc + 1 && !gGsGifVertConf"),
    "diag_motivo": (D, "fst ? SA_FST : tbo ? SA_TBO :", "tbo ? SA_TBO :"),
    "diag_seguir": (D, "        } else if (type == 3 && !segue_valida(ctx)) {\n            sSvN[segue_motivo(ctx)]++;",
                    "        } else if (type == 3 && !segue_valida(ctx) && sSeg.ctx == ctx) {\n            sSvN[segue_motivo(ctx)]++;"),
    "confere_seg": (D, "            if (dd || dv || de) {\n                sSegN.divergencias++;", "            if (0) {\n                sSegN.divergencias++;"),
}
for nome, (arq, (a, b)) in ((n, (v[0], v[1:])) for n, v in mut.items()):
    p = f"{t}/{nome}/{arq}"
    s = open(p, encoding="utf-8").read()
    assert s.count(a) == 1, f"o mutante {nome} não casou"
    open(p, "w", encoding="utf-8").write(s.replace(a, b))
PY

compila() { # $1 diretório da cópia, $2 saída
    local F="-std=gnu99 -O2 -fno-strict-aliasing -w -DBT3_TESTE_VU1 -DPORT_TEST_X360 -DBT3_TESTE_GIF_VERT $3"
    gcc $F -c -I"$RAIZ/port/x360/src/gs/sdl" -include "$RAIZ/port/x360/headless/gpu_pivos.h" -I"$RAIZ/port/x360/headless" \
        -I"$RAIZ/include" -I"$RAIZ/port/include" "$1/port/src/gs/gs_draw.c" -o "$2.draw.o" &&
    gcc $F -I"$1/port/src/gs" -I"$RAIZ/include" -I"$RAIZ/port/include" -I"$RAIZ/port/x360/headless" \
        "$RAIZ/port/x360/tools/teste_gif_vertices.c" "$2.draw.o" -o "$2" -lm -lpthread -Wl,--unresolved-symbols=ignore-all
}

mkdir -p "$T/alfa"
cp -r "$T/ok/port" "$T/alfa/"
for m in ok alfa $MUTANTES; do # (compilados e rodados juntos; o resultado de cada um lido depois; os mutantes com menos quadros)
    q=""; [ $m = alfa ] && q="-DBT3_ALFA_ORIGEM"; [ $m = ok ] || [ $m = alfa ] || q="-DQUADROS=60"
    ( compila "$T/$m" "$T/t_$m" "$q" > "$T/c_$m.log" 2>&1 && { timeout 900 "$T/t_$m" > "$T/s_$m.txt" 2>&1; echo $? > "$T/rc_$m"; } ) &
done
wait
for m in ok alfa $MUTANTES; do
    [ -f "$T/t_$m" ] || { falha "$m não compilou"; cat "$T/c_$m.log"; continue; }
    rc=$(cat "$T/rc_$m")
    if [ $m = ok ] || [ $m = alfa ]; then
        cat "$T/s_$m.txt"
        [ $rc = 0 ] && grep -q '^tudo certo$' "$T/s_$m.txt" || falha "o teste não passou"
    else
        echo "== mutante $m (saída $rc): $(grep -c '^FALHA' "$T/s_$m.txt") falhas; a primeira: $(grep -m1 '^FALHA' "$T/s_$m.txt" | cut -c1-120)"
        [ $rc = 1 ] || falha "o mutante $m não foi acusado"
    fi
done
if [ $falhas = 0 ]; then echo "== tudo certo (o teste e os ${MUTANTES// /, } acusados)"; else echo "== $falhas falhas"; fi
[ $falhas = 0 ]
