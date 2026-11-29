#!/usr/bin/env bash
# (BT3_COPIA_ANTES) O teste no host da cópia dos REF pequenos antes da primeira espera do Gfx_EndFrame
# (port/x360/include/copia_antes.h e os ganchos do port/src/gs/gs_core.c), pelo teste_copia_antes.c, num diretório
# temporário (sem build do jogo, sem emulador, sem dados do jogo):
#   port/x360/tools/teste_copia_antes.sh
# 1. o teste na x86 (gcc, -no-pie: os endereços da lista são de 32 bits, como no 360): sem a chave, com ela, com a
#    conferência e com o erro de propósito; tem de sair com 0 e dizer "tudo certo";
# 2. os mutantes, em cópias dos fontes, cada um tem de ser acusado (saída 1):
#    uma_area   a próxima lista na mesma área (a cópia antes escreve a área que a gravação ainda lê);
#    barreira   o portão aceita sempre (a lista vai com a cópia antes mesmo mudada depois dela);
#    cursor     o portão sem o fim da lista (um acréscimo depois do Gfx_EndFrame fica sem cópia);
#    esperas    o portão sem as esperas (a origem reescrita depois de uma espera a mais fica velha na cópia);
#    gif        o portão sem o canal da GIF (idem, depois de uma transferência a mais);
#    conta      o Port_GsEspera sem contar (o portão recusa toda lista: nenhum ganho);
#    soltura    a cópia na entrega depois do render_post (a lista muda com a gravação já solta);
#    restaura   a recusa sem desfazer a cópia antes (a entrega copia da cópia velha);
#    ordem      desfazer da primeira para a última (a etiqueta visitada duas vezes fica na cópia);
#    fim        o passeio sem parar no fim da lista (anda pelo lixo além dele: cai, e a queda é acusada como falha);
#    confere    a conferência que não conta a diferença.
# Sai com 0 só se o teste passou e todos os mutantes foram acusados.
set -uo pipefail
RAIZ=${RAIZ:-$(cd "$(dirname "$0")/../../.." && pwd)}
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
falhas=0
falha() { echo ">> FALHA: $*"; falhas=$((falhas + 1)); }

MUTANTES="uma_area barreira cursor esperas gif conta soltura restaura ordem fim confere"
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
H = "port/x360/include/copia_antes.h"
mut = {
    "uma_area": (C, "        sCa.prox ^= 1;\n", ""),
    "barreira": (C, "    if (motivo >= 0) {\n        sCa.desc[motivo]++;", "    if (0) {\n        sCa.desc[motivo]++;"),
    "cursor": (C, "    } else if ((uint32_t)(uintptr_t)gDmaCur != sCa.cur) {", "    } else if (0) {"),
    "esperas": (C, "    } else if (sCa.esperas != 2) {", "    } else if (0) {"),
    "gif": (C, "    } else if (sCa.gif != 1) {", "    } else if (0) {"),
    "conta": (C, "    sCa.esperas++; /* (BT3_COPIA_ANTES:", "    (void)0; /* (BT3_COPIA_ANTES:"),
    "soltura": (C, """#ifdef GS_COPIA_ANTES
            if (!ca_entrega(tadr)) /* (BT3_COPIA_ANTES: a cópia feita antes da espera, se o portão deixar) */
#endif
            ref_copia(tadr);
        }
""", "        }\n"),
    "restaura": (H, "            tag[1] = c->e[k].src;\n", ""),
    "ordem": (H, "    for (k = c->n; k-- > 0;) {", "    for (k = 0; k < c->n; k++) {"),
    "fim": (H, "        if (tadr == cur) { /* o fecho do Dma_Flush: um CNT e o END */\n            ok = 1;\n            break;\n        }\n", ""),
    "confere": (C, "        sCa.divergentes++;\n", ""),
}
for nome, (arq, a, b) in mut.items():
    p = f"{t}/{nome}/{arq}"
    s = open(p, encoding="utf-8").read()
    assert s.count(a) == 1, f"o mutante {nome} não casou"
    s = s.replace(a, b)
    if nome == "soltura": # (a cópia volta depois do render_post)
        a2 = "        render_post(2, tadr, tte);\n"
        assert s.count(a2) == 1, "o mutante soltura não casou (2)"
        s = s.replace(a2, a2 + """        if (getenv("BT3_GS_SEM_COPIA") == NULL) {
#ifdef GS_COPIA_ANTES
            if (!ca_entrega(tadr))
#endif
            ref_copia(tadr);
        }
""")
    open(p, "w", encoding="utf-8").write(s)
PY

compila() { # $1 diretório da cópia, $2 saída
    gcc -O2 -w -std=gnu89 -no-pie -DBT3_TESTE_VU1 -DBT3_TESTE_COPIA_ANTES -I"$1/port/src/gs" -I"$RAIZ/include" \
        -I"$RAIZ/port/include" -I"$1/port/src" -I"$1/port" "$RAIZ/port/x360/tools/teste_copia_antes.c" -o "$2" \
        -Wl,--unresolved-symbols=ignore-all -lm -lpthread
}

for m in ok $MUTANTES; do # (um de cada vez: a máquina tem pouca memória)
    if compila "$T/$m" "$T/t_$m" > "$T/c_$m.log" 2>&1; then
        timeout 300 "$T/t_$m" > "$T/s_$m.txt" 2>&1
        echo $? > "$T/rc_$m"
    fi
done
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
