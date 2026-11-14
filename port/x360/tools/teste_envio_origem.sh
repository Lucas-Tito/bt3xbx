#!/usr/bin/env bash
# (BT3_ENVIO_ORIGEM) O teste no host do hash de página e do da paleta pela origem dos envios (port/x360/include/envio_origem.h,
# o transfer_data e o Gs_PageHash do port/src/gs/gs_core.c), pelo teste_envio_origem.c, num diretório temporário (sem build do
# jogo, sem emulador, sem dados do jogo):
#   port/x360/tools/teste_envio_origem.sh
# 1. o teste na x86 (gcc, -DBT3_TESTE_VU1 -DBT3_TESTE_ENVIO -DBT3_TESTE_ENVIO_ORIGEM): a soma (de uma vez e em partes), os
#    casos e o sorteio, sem a chave, com ela e com a conferência; a soma junto da cópia conferida pedaço a pedaço contra a
#    passada à parte, e as assinaturas e as memórias de cada caso e do sorteio iguais às da passada à parte; tem de sair
#    com 0 e dizer "tudo certo";
# 2. os mutantes, em cópias dos fontes, cada um tem de ser acusado (saída 1): a soma que não lê o pedaço, a soma junto da
#    cópia que pula o último quadword de cada lote, a que não soma o que a cópia não leu, sem o vram_rw
#    apagar o bloco, sem o StateBack apagar, sem a recusa da escrita externa no envio, a borda que guarda a assinatura antiga,
#    o bloco parcial que guarda a antiga, o bloco dado como completo uma linha antes, o R sem a cadeia dos pedaços, a página
#    com bloco desconhecido, a memória que não compara a assinatura (pega sempre pelo caso
#    "vizinha na memória" e pelo teste direto da memória, sem depender do sorteio), a conferência sempre igual, a paleta sem os blocos e o
#    formato de 24 bits tratado como os das tabelas.
# Sai com 0 só se o teste passou e todos os mutantes foram acusados.
set -uo pipefail
RAIZ=${RAIZ:-$(cd "$(dirname "$0")/../../.." && pwd)}
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
falhas=0
falha() { echo ">> FALHA: $*"; falhas=$((falhas + 1)); }

MUTANTES="soma somajunto somafim vramrw estado externa borda parcial fim cadeia pagina memo confere paleta formato"
for m in ok $MUTANTES; do
    mkdir -p "$T/$m/port/x360/src"
    cp -r "$RAIZ/port/src" "$T/$m/port/"
    cp -r "$RAIZ/port/x360/include" "$T/$m/port/x360/"
    cp -r "$RAIZ/port/x360/src/gs" "$T/$m/port/x360/src/"
done
python3 - "$T" <<'PY' || falha "um mutante não casou"
import sys
t = sys.argv[1]
H = "port/x360/include/envio_origem.h"
C = "port/src/gs/gs_core.c"
mut = {
    "soma": (H, "    return eo_mistura(eo_mistura(eo_mistura(eo_mistura(bytes, a0), a1), b0), b1);", "    return bytes;"),
    "somajunto": (H, "        for (i = n; i != 0; i--, w += 2) {", "        for (i = n - 1; i != 0; i--, w += 2) {"),
    "somafim": (H, "    eo_soma_ate(s, s->bytes); /* o que a cópia não leu */", "    (void)0; /* o que a cópia não leu */"),
    "vramrw": (C, "            eo_externa(&sEo, ei_bloco(bp, bw, psm, x, y));", "            (void)0;"),
    "estado": (C, "        eo_tudo_fora(&sEo); /* (BT3_ENVIO_ORIGEM) a VRAM voltou", "        (void)0; /* (BT3_ENVIO_ORIGEM) a VRAM voltou"),
    "externa": (H, "    if (e->envio != 0 && e->externas != e->envioExt) {", "    if (0) {"),
    "borda": (H, "                    e->sig[b] = eo_nz(eo_mistura(eo_mistura(e->sig[b], r), b));", "                    (void)0;"),
    "parcial": (H, "                    e->sig[b] = 0; /* parte velha", "                    (void)0; /* parte velha"),
    "fim": (H, "fim = (y + ph - 1 - ty) * tw + (x + pw - 1 - tx) + 1;", "fim = (y + ph - 2 - ty) * tw + (x + pw - 1 - tx) + 1;"),
    "cadeia": (H, "    id = eo_mistura(eo_mistura(eo_mistura(e->envio, (uint64_t)(uintptr_t)p)",
               "    id = eo_mistura(eo_mistura(eo_mistura(0x6A09E667F3BCC908ull, (uint64_t)(uintptr_t)p)"),
    "pagina": (H, "        if (s[i] == 0) {\n            return 0;\n        }\n        h = eo_mistura(h, s[i]);",
               "        h = eo_mistura(h, s[i]);"),
    "memo": (H, "        if (m[i].sig == sig) {\n            *h = m[i].hash;", "        if (m[i].sig != 0) {\n            *h = m[i].hash;"),
    "confere": (C, "            if (eoHash == h) {\n                sEo.pgConferidos++;", "            if (1) {\n                sEo.pgConferidos++;"),
    "paleta": (H, "            s = eo_mistura(s, v);", "            (void)v;"),
    "formato": (H, "    return psm == 0x00 || psm == 0x02", "    return psm == 0x01 || psm == 0x00 || psm == 0x02"),
}
for nome, (arq, a, b) in mut.items():
    p = f"{t}/{nome}/{arq}"
    s = open(p, encoding="utf-8").read()
    assert s.count(a) == 1, f"o mutante {nome} não casou"
    open(p, "w", encoding="utf-8").write(s.replace(a, b))
PY

compila() { # $1 diretório da cópia, $2 saída, $3 passos do sorteio
    gcc -O2 -w -std=gnu89 -DBT3_TESTE_VU1 -DBT3_TESTE_ENVIO -DBT3_TESTE_ENVIO_ORIGEM -DPASSOS="$3" \
        -I"$1/port/src/gs" -I"$RAIZ/include" -I"$RAIZ/port/include" -I"$1/port/src" -I"$1/port" \
        "$RAIZ/port/x360/tools/teste_envio_origem.c" -o "$2" -Wl,--unresolved-symbols=ignore-all -lm -lpthread
}

for m in ok $MUTANTES; do
    passos=2000; [ $m = ok ] && passos=4000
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
