#!/usr/bin/env bash
# (BT3_LUTADOR_CADEIA) O teste da compilação, da verificação e da reposição do estado das cadeias dos lutadores
# (teste_lutador.c, contra um modelo de referência do caminho normal, nos double buffers dos programas 0 e 2) e os
# mutantes: o header estragado numa cópia tem de ser recusado (saída diferente de 0). Só no host, sem emulador.
set -euo pipefail
R=$(cd "$(dirname "$0")/../../.." && pwd)
P=$(mktemp -d "${TMPDIR:-/tmp}/teste-lutador.XXXXXX")
trap 'rm -rf "$P"' EXIT
mkdir -p "$P/port/x360/tools" "$P/port/x360/include"
cp "$R/port/x360/tools/teste_lutador.c" "$P/port/x360/tools/"
cc=(gcc -std=gnu99 -O2 -Wall -Wextra -Werror)
cp "$R/port/x360/include/lutador_cadeia.h" "$P/port/x360/include/"
"${cc[@]}" "$P/port/x360/tools/teste_lutador.c" -o "$P/bom"
"$P/bom" | tail -2
"${cc[@]}" -DTESTE_BE "$P/port/x360/tools/teste_lutador.c" -o "$P/bom_be"
echo "ordem do 360: $("$P/bom_be" | tail -1)"
# o header passa também como C89 (o cl do 360, pelo c89.py)
printf '#include <stdint.h>\n#include <string.h>\n#include "lutador_cadeia.h"\n' > "$P/c89.c"
gcc -std=gnu89 -Wdeclaration-after-statement -Wall -Wextra -Werror -Wno-unused-function -I"$P/port/x360/include" -c "$P/c89.c" -o "$P/c89.o"
for mutante in toggle flg relativo contagem contagem2 corrida_junta ultima_escrita constantes verifica_codigos verifica_cab \
               verifica_contagem verifica_contagem2 truncada ignorado origem_vertices cab_contiguo voff_cabecalho top_final \
               acha nao_ret imagem_trecho ad_pre reg_ctx ctx_iguais variante_lote variante_conta vazia \
               verifica_quadro0 verifica_quadro; do
    cp "$R/port/x360/include/lutador_cadeia.h" "$P/port/x360/include/"
    python3 - "$P/port/x360/include/lutador_cadeia.h" "$mutante" <<'PYM'
from pathlib import Path
import sys
p = Path(sys.argv[1])
pares = {
    'toggle': ('tops = base;\n                dbf = 0;', 'tops = base + ofst;\n                dbf = 0;'),
    'flg': ('addr = (imm & 0x3FF) + tops;', 'addr = (imm & 0x3FF);'),
    'relativo': ('if (((imm >> 15) & 1) == 0) {\n                recusa = LC_RELATIVO;', 'if (0) {\n                recusa = LC_RELATIVO;'),
    'contagem': ('cont = (uint32_t)(LC_PKT64(cab[6]) & 0x7FFF);', 'cont = (uint32_t)(LC_PKT64(cab[6]) & 0xF);'),
    'contagem2': ('cont < 3 || cont != cont2 ||', 'cont < 3 || (cont2 & 0) ||'),
    'corrida_junta': ('memcmp(c->cab, cab, sizeof(cab)) != 0', 'memcmp(c->cab, cab, 48) != 0'),
    'ultima_escrita': ('a->origem[q] = (pos + 4 * k) * 4;', 'if (a->origem[q] == LC_SEM) a->origem[q] = (pos + 4 * k) * 4;'),
    'constantes': ('if (q < base) {', 'if (q < 1) {'),
    'verifica_codigos': ('if (w[d[k].pos] != d[k].codigo) {', 'if (w[d[k].pos] != d[k].codigo && 0) {'),
    'verifica_cab': ('for (i = 0; i < 6; i++) {', 'for (i = 0; i < 5; i++) {'),
    'verifica_contagem': ('(uint32_t)(LC_PKT64(t3) & 0x7FFF) != x->count ||', ''),
    'verifica_contagem2': ('||\n                (uint32_t)(LC_PKT64(t4) & 0x7FFF) != x->count', ''),
    'truncada': ('if (pos + n * 4 > fim) {', 'if (0) {'),
    'ignorado': ('case 0x05: case 0x14:', 'case 0x05:'),
    'origem_vertices': ('if (vo == LC_SEM || k < n) {', 'if (vo == LC_SEM) {'),
    'cab_contiguo': ('if (k < LC_CAB) {\n                recusa = LC_ORIGEM;', 'if (k < 2) {\n                recusa = LC_ORIGEM;'),
    'voff_cabecalho': ('a->lote[a->nLote].voff = vo;', 'a->lote[a->nLote].voff = o + 64;'),
    'top_final': ('v->top = top;', 'v->top = tops;'),
    'acha': ('        k = (k + 1) & a->mascara;\n    }\n}', '        return NULL;\n    }\n}'),
    'nao_ret': ('if (((w[0] >> 28) & 7) != 6) {', 'if (((w[0] >> 28) & 7) != 6 && 0) {'),
    'imagem_trecho': ('a->origem[q] == a->origem[q - 1] + 16u', 'a->origem[q] != LC_SEM'),
    'ad_pre': ('((t0 >> 46) & 1) != 0 || ', ''),
    'reg_ctx': ('r1 - 6 == c0 && ', ''),
    'ctx_iguais': (' && c0 != c1;', ';'),
    'variante_lote': ('x->off != o || x->voff != vo || x->count != cont', 'x->count != cont'),
    'variante_conta': ('if (recusa == LC_OK && !primeira && nl != e->nlotes) {', 'if (0) {'),
    'vazia': ('if (recusa == LC_OK && nl == 0) {', 'if (0) {'),
    'verifica_quadro0': ('return quadro == 0 || e->verificada != quadro;', 'return e->verificada != quadro;'),
    'verifica_quadro': ('return quadro == 0 || e->verificada != quadro;', 'return quadro == 0 || e->verificada < quadro;'),
}
a, b = pares[sys.argv[2]]
s = p.read_text()
assert s.count(a) == 1, sys.argv[2]
p.write_text(s.replace(a, b))
PYM
    "${cc[@]}" "$P/port/x360/tools/teste_lutador.c" -o "$P/ruim"
    if "$P/ruim" > "$P/ruim.txt" 2>&1; then echo "FALHA: o header estragado ($mutante) passou"; tail -3 "$P/ruim.txt"; exit 1; fi
    echo "$mutante recusado: $(grep -m1 FALHA "$P/ruim.txt" | cut -c1-150)"
done
echo 'tudo certo'
