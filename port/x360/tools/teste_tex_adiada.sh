#!/usr/bin/env bash
# (BT3_TEX_ADIADA) O teste no host da cópia adiada dos envios de textura (port/x360/include/tex_adiada.h e os ganchos do
# port/src/gs/gs_core.c), pelo teste_tex_adiada.c, num diretório temporário (sem build do jogo, sem emulador, sem dados do
# jogo):
#   port/x360/tools/teste_tex_adiada.sh
# 1. o teste na x86 (gcc, com o BT3_ENVIO_ORIGEM ligado e desligado e o BT3_ENVIO_PIXEL ligado): sem a chave, com ela, com
#    a conferência e com a conferência diante da origem reescrita dentro do trabalho; tem de sair com 0 e dizer
#    "tudo certo";
# 2. os mutantes, em cópias dos fontes, cada um tem de ser acusado (saída 1):
#    fim         o fim do trabalho sem materializar (o jogo, solto, reescreve a origem);
#    vramrw      o vram_rw de 32 bits sem o gancho (a escrita externa e a leitura de um pixel);
#    hash        o Gs_PageHash lendo a página sem materializar;
#    tarde       a decodificação que materializa depois de ler (o leitor que materializa tarde);
#    parcial     a escrita fora das faixas sem materializar (a escrita parcial numa linha pendente);
#    solta       a faixa copiada na hora sem soltar a pendência (a sobreposição: a linha velha volta por cima);
#    bloco       o Gs_BlockPtr só com a primeira linha do bloco (a leitura parcial);
#    vizinha     as páginas de um retângulo sem a seguinte (a textura que começa no meio de uma página);
#    estado      o StateBack sem esquecer as pendências;
#    keep        o StateKeep sem materializar;
#    superada    a linha pendente que outra faixa cobre e guarda a origem velha (a sobreposição de destinos);
#    origem      a faixa de origem que não vale (a pilha do XGKICK) adiada também;
#    pixel       o envio por pixel sem materializar a linha;
#    origembloco o bloco do Gs_TexOrigem sem materializar;
#    escreve     a materialização com uma palavra errada;
#    confere     a conferência que não conta a divergência.
# Sai com 0 só se o teste passou e todos os mutantes foram acusados.
set -uo pipefail
RAIZ=${RAIZ:-$(cd "$(dirname "$0")/../../.." && pwd)}
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
falhas=0
falha() { echo ">> FALHA: $*"; falhas=$((falhas + 1)); }

MUTANTES="fim vramrw hash tarde parcial solta bloco vizinha estado keep superada origem pixel origembloco escreve confere"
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
H = "port/x360/include/tex_adiada.h"
mut = {
    "fim": (C, "static void gs_trabalho_fim(void) {\n    AD_TUDO(AD_FIM);\n}", "static void gs_trabalho_fim(void) {\n    (void)0;\n}"),
    "vramrw": (C, "        w = &sVram[a & 0xFFFFF];\n        AD_LINHA((uint32_t)(w - sVram) >> 5, AD_VRAMRW);\n",
               "        w = &sVram[a & 0xFFFFF];\n"),
    "hash": (C, "    AD_PAGINA(page, AD_HASH); /* (BT3_TEX_ADIADA) a página é lida */\n", ""),
    "tarde": (C, "    AD_RET(tbp, tbw, psm, 0, 0, tw, th, AD_DECODE); /* (BT3_TEX_ADIADA) as páginas da textura (a paleta: o vram_rw) */\n", ""),
    "parcial": (C, "            AD_RET(dbp, bw, dpsm, x, y, run, 1, AD_ESCRITA);", "            (void)0;"),
    "solta": (C, "            ad_solta((uint32_t)(d - sVram) >> 5);", "            (void)0;"),
    "bloco": (C, "    AD_LINHA((bn & 0x3FFF) * 2 + 1, AD_BLOCO);\n", ""),
    "vizinha": (H, "            ad_pagina(pg + 1, m);\n", ""),
    "estado": (C, "    ad_esquece(); /* (BT3_TEX_ADIADA) a VRAM inteira volta: nada pendente vale */\n", ""),
    "keep": (C, "    AD_TUDO(AD_ESTADO); /* (BT3_TEX_ADIADA) */\n", ""),
    "superada": (H, "    sAd.src[l] = s;\n    sAd.tw[l] = tw;\n    if (sAd.confere) {",
                 "    if (sAd.src[l] == NULL) {\n        sAd.src[l] = s;\n        sAd.tw[l] = tw;\n    }\n    if (sAd.confere) {"),
    "origem": (C, "    if (sAd.origem) { /* (BT3_TEX_ADIADA)", "    if (sAd.src != NULL) { /* (BT3_TEX_ADIADA)"),
    "pixel": (C, "                AD_LINHA((uint32_t)(w - sVram) >> 5, AD_PIXEL);", "                (void)0;"),
    "origembloco": (C, "    AD_LINHA((b & 0x3FFF) * 2 + 1, AD_ORIGEM);\n", ""),
    "escreve": (H, "        dr[13] = sr[7];", "        dr[13] = sr[6];"),
    "confere": (H, "            sAd.divergencias++;\n", ""),
}
for nome, (arq, a, b) in mut.items():
    p = f"{t}/{nome}/{arq}"
    s = open(p, encoding="utf-8").read()
    assert s.count(a) == 1, f"o mutante {nome} não casou"
    s = s.replace(a, b)
    if nome == "tarde": # (o gancho volta depois da leitura das texturas de 32 bits)
        a2 = "        return 1;\n    case 0x02:"
        assert s.count(a2) == 1, "o mutante tarde não casou (2)"
        s = s.replace(a2, "        AD_RET(tbp, tbw, psm, 0, 0, tw, th, AD_DECODE);\n" + a2)
    open(p, "w", encoding="utf-8").write(s)
PY

compila() { # $1 diretório da cópia, $2 saída
    gcc -O2 -w -std=gnu89 -DBT3_TESTE_VU1 -DBT3_TESTE_ENVIO -DBT3_TESTE_ENVIO_ORIGEM -DBT3_TESTE_ENVIO_IGUAL \
        -DBT3_TESTE_ENVIO_PIXEL -DBT3_TESTE_TEX_ADIADA -I"$1/port/src/gs" -I"$RAIZ/include" -I"$RAIZ/port/include" \
        -I"$1/port/src" -I"$1/port" "$RAIZ/port/x360/tools/teste_tex_adiada.c" -o "$2" -Wl,--unresolved-symbols=ignore-all \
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
