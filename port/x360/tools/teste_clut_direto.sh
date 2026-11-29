#!/usr/bin/env bash
# (BT3_CLUT_DIRETO) O teste no host da leitura das cores da paleta direto da VRAM (o Gs_ClutLe do port/src/gs/gs_core.c), pelo
# teste_clut_direto.c, num diretório temporário (sem build do jogo, sem emulador, sem dados do jogo), um de cada vez (pouca memória):
#   port/x360/tools/teste_clut_direto.sh
# 1. o teste na x86 (gcc, com o BT3_TESTE_VU1: a ordem das 16 cores do 360, o único destino do caminho direto; o gs_core.c não
#    compila sem ele nos testes); tem de sair com 0 e dizer "tudo certo" (o PSMCT16S não tem mutante: nos 16 x 16 pixels de uma
#    paleta a tabela dele é a do PSMCT16);
# 2. os mutantes, em cópias do gs_core.c, cada um tem de ser acusado (saída 1):
#    o bloco errado nas contas do pixel (colunas do bloco de 32 bits trocadas) o
#    bloco errado só nos ganchos, a ordem das 16 cores de 256 (o CSM ignorado), sem o gancho da cópia adiada (e com a linha do
#    pixel de 16 bits trocada pela vizinha), sem a marca de lido, o PSMCT24 sem a máscara, o PSMCT16 sem o deslocamento da metade, a
#    conferência que nunca acusa, o ESTRAGA que não estraga.
# Sai com 0 só se o teste passou e todos os mutantes foram acusados.
set -uo pipefail
RAIZ=${RAIZ:-$(cd "$(dirname "$0")/../../.." && pwd)}
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
falhas=0
falha() { echo ">> FALHA: $*"; falhas=$((falhas + 1)); }

MUTANTES="bloco_pixel bloco_gancho csm adiada adiada16 lido mascara24 metade confere estraga"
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
mut = {
    "bloco_pixel": ("    return cbp + (y & ~0x1Fu) + ((x >> 1) & ~0x1Fu) + kBlock32[(y >> 3) & 3][(x >> 3) & 7];",
                    "    return cbp + (y & ~0x1Fu) + ((x >> 1) & ~0x1Fu) + kBlock32[(y >> 3) & 3][(x >> 2) & 7];"),
    "bloco_gancho": ("eo_lido(&sEo, cd_bloco(cbp, cpsm, x, y) & (EI_BLOCOS - 1));", "eo_lido(&sEo, cd_bloco(cbp, cpsm, 0, 0) & (EI_BLOCOS - 1));"),
    "csm": ("    w = count == 16 ? 8 : 16; /* CLUT16 em CSM1", "    w = 16; /* CLUT16 em CSM1"),
    "adiada": ("            AD_LINHA(k >> 5, AD_VRAMRW);\n            cor[i] = GS_LE32(sVram[k]);", "            cor[i] = GS_LE32(sVram[k]);"),
    "adiada16": ("            AD_LINHA(k >> 5, AD_VRAMRW); /* (BT3_TEX_ADIADA) a linha do pixel", "            AD_LINHA((k >> 5) ^ 1, AD_VRAMRW); /* (BT3_TEX_ADIADA) a linha do pixel"),
    "lido": ("                eo_lido(&sEo, cd_bloco(cbp, cpsm, x, y) & (EI_BLOCOS - 1));", "                (void)sEo;"),
    "mascara24": ("            if (cpsm == 0x01) {\n                cor[i] &= 0xFFFFFF;", "            if (0) {\n                cor[i] &= 0xFFFFFF;"),
    "metade": ("(GS_LE32(sVram[k]) >> ((a & 1) * 16)) & 0xFFFF;", "(GS_LE32(sVram[k])) & 0xFFFF;"),
    "confere": ("    if (hDireto == hVram) {\n        sCdConferidas++;", "    if (1) {\n        sCdConferidas++;"),
    "estraga": ("    if (sCdEstraga) {\n        cor[count >> 1] ^= 0x100;", "    if (0) {\n        cor[count >> 1] ^= 0x100;"),
}
for nome, (a, b) in mut.items():
    p = f"{t}/{nome}/{C}"
    s = open(p, encoding="utf-8").read()
    assert s.count(a) == 1, f"o mutante {nome} não casou"
    open(p, "w", encoding="utf-8").write(s.replace(a, b))
PY

compila() { # $1 diretório da cópia, $2 saída, $3 define extra
    gcc -O2 -w -std=gnu89 $3 -DBT3_TESTE_ENVIO -DBT3_TESTE_ENVIO_ORIGEM -DBT3_TESTE_ENVIO_IGUAL -DBT3_TESTE_ENVIO_PIXEL \
        -DBT3_TESTE_TEX_ADIADA -DBT3_TESTE_CLUT_DIRETO -I"$1/port/src/gs" -I"$RAIZ/include" -I"$RAIZ/port/include" -I"$1/port/src" -I"$1/port" \
        "$RAIZ/port/x360/tools/teste_clut_direto.c" -o "$2" -Wl,--unresolved-symbols=ignore-all -lm -lpthread
}

ordem=360
for m in ok $MUTANTES; do
    compila "$T/$m" "$T/t" -DBT3_TESTE_VU1 > "$T/c.log" 2>&1 || { falha "$m não compilou"; cat "$T/c.log"; continue; }
    "$T/t" > "$T/s.txt" 2>&1
    rc=$?
    if [ $m = ok ]; then
        echo "== $(head -1 "$T/s.txt")"
        [ $rc = 0 ] && grep -q '^tudo certo$' "$T/s.txt" || { falha "o teste não passou"; cat "$T/s.txt"; }
    else
        echo "== mutante $m (saída $rc): $(grep -c '^FALHA' "$T/s.txt") falhas; a primeira: $(grep -m1 '^FALHA' "$T/s.txt")"
        [ $rc = 1 ] || falha "o mutante $m não foi acusado"
    fi
done
if [ $falhas = 0 ]; then echo "== tudo certo (o teste e os ${MUTANTES// /, } acusados)"; else echo "== $falhas falhas"; fi
[ $falhas = 0 ]
