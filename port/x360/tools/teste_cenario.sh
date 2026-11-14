#!/usr/bin/env bash
# (BT3_CENARIO_CADEIA, BT3_CENARIO_ENXUTO) O teste da compilação, da verificação e da reposição do estado das cadeias do cenário
# (teste_cenario.c, contra um modelo de referência do caminho normal) e os mutantes: o header estragado numa cópia tem de
# ser recusado (saída diferente de 0). Só no host, sem emulador.
set -euo pipefail
R=$(cd "$(dirname "$0")/../../.." && pwd)
P=$(mktemp -d "${TMPDIR:-/tmp}/teste-cenario.XXXXXX")
trap 'rm -rf "$P"' EXIT
mkdir -p "$P/port/x360/tools" "$P/port/x360/include"
cp "$R/port/x360/tools/teste_cenario.c" "$P/port/x360/tools/"
cc=(gcc -std=gnu99 -O2 -Wall -Wextra -Werror)
cp "$R/port/x360/include/cenario_cadeia.h" "$P/port/x360/include/"
"${cc[@]}" "$P/port/x360/tools/teste_cenario.c" -o "$P/bom"
"$P/bom" | tail -2
"${cc[@]}" -DTESTE_BE "$P/port/x360/tools/teste_cenario.c" -o "$P/bom_be"
echo "ordem do 360: $("$P/bom_be" | tail -1)"
# o header passa também como C89 (o cl do 360, pelo c89.py)
printf '#include <stdint.h>\n#include <string.h>\n#include "cenario_cadeia.h"\n' > "$P/c89.c"
gcc -std=gnu89 -Wdeclaration-after-statement -Wall -Wextra -Werror -Wno-unused-function -I"$P/port/x360/include" -c "$P/c89.c" -o "$P/c89.o"
for mutante in toggle flg cabecalho_obj contagem corrida_junta ultima_escrita constantes verifica_codigos verifica_cab \
               verifica_contagem truncada ignorado origem_vertices voff_cabecalho top_final acha nao_ret imagem_trecho \
               enx_entre_quadros enx_quadro_zero enx_nao_marca enx_marca_falha enx_conferencia pacote_ad \
               estraga_nada estraga_tag estraga_registrador; do
    cp "$R/port/x360/include/cenario_cadeia.h" "$P/port/x360/include/"
    python3 - "$P/port/x360/include/cenario_cadeia.h" "$mutante" <<'PYM'
from pathlib import Path
import sys
p = Path(sys.argv[1])
pares = {
    'toggle': ('tops = e->base;\n                dbf = 0;', 'tops = e->base + e->ofst;\n                dbf = 0;'),
    'flg': ('addr = (imm & 0x3FF) + ((imm >> 15) & 1 ? tops : 0);', 'addr = (imm & 0x3FF);'),
    'cabecalho_obj': ('if (mscnt++ != 0) {', 'if (++mscnt != 0) {'),
    'contagem': ('cont = (uint32_t)(CC_PKT64(cab[4]) & 0x7FFF);', 'cont = (uint32_t)(CC_PKT64(cab[4]) & 0xF);'),
    'corrida_junta': ('memcmp(c->cab, cab, sizeof(cab)) != 0', 'memcmp(c->cab, cab, 16) != 0'),
    'ultima_escrita': ('a->origem[q] = (pos + 4 * k) * 4;', 'if (a->origem[q] == CC_SEM) a->origem[q] = (pos + 4 * k) * 4;'),
    'constantes': ('if (q < 12) {', 'if (q < 1) {'),
    'verifica_codigos': ('if (w[d[k].pos] != d[k].codigo) {', 'if (w[d[k].pos] != d[k].codigo && 0) {'),
    'verifica_cab': ('cc_u64(p + 16) != c[k].cab[2] ||\n                cc_u64(p + 24) != c[k].cab[3] || ', ''),
    'verifica_contagem': ('(uint32_t)(CC_PKT64(t2) & 0x7FFF) != x->count', '0'),
    'truncada': ('if (pos + n * 4 > fim) {', 'if (0) {'),
    'ignorado': ('case 0x05: case 0x14:', 'case 0x05:'),
    'origem_vertices': ('if (v == CC_SEM || k < n) {', 'if (v == CC_SEM) {'),
    'voff_cabecalho': ('a->lote[a->nLote].voff = v;', 'a->lote[a->nLote].voff = o + 48;'),
    'top_final': ('e->top = top;', 'e->top = tops;'),
    'acha': ('        k = (k + 1) & a->mascara;\n    }\n}', '        return NULL;\n    }\n}'),
    'nao_ret': ('if (((w[0] >> 28) & 7) != 6) {', 'if (((w[0] >> 28) & 7) != 6 && 0) {'),
    'imagem_trecho': ('a->origem[q] == a->origem[q - 1] + 16u', 'a->origem[q] != CC_SEM'),
    'enx_entre_quadros': ('const int poupa = quadro != 0 && e->verificada == quadro;', 'const int poupa = quadro != 0 && e->verificada != 0;'),
    'enx_quadro_zero': ('const int poupa = quadro != 0 && e->verificada == quadro;', 'const int poupa = e->verificada == quadro;'),
    'enx_nao_marca': ('e->verificada = ok ? quadro : 0;', 'e->verificada = 0;'),
    'enx_marca_falha': ('e->verificada = ok ? quadro : 0;', 'e->verificada = quadro;'),
    'enx_conferencia': ('if (poupa && !sempre) {', 'if (poupa && (!sempre || 1)) {'),
    'pacote_ad': ('    return c->cab;\n}', '    return &c->cab[2];\n}'),
    'estraga_nada': ('copia[2] = CC_PKT64(CC_PKT64(copia[2]) ^ 1u);', 'copia[2] = CC_PKT64(CC_PKT64(copia[2]) ^ 0u);'),
    'estraga_tag': ('copia[2] = CC_PKT64(CC_PKT64(copia[2]) ^ 1u);', 'copia[0] = CC_PKT64(CC_PKT64(copia[0]) ^ 1u);'),
    'estraga_registrador': ('copia[2] = CC_PKT64(CC_PKT64(copia[2]) ^ 1u);', 'copia[3] = CC_PKT64(CC_PKT64(copia[3]) ^ 1u);'),
}
a, b = pares[sys.argv[2]]
s = p.read_text()
assert s.count(a) == 1, sys.argv[2]
p.write_text(s.replace(a, b))
PYM
    "${cc[@]}" "$P/port/x360/tools/teste_cenario.c" -o "$P/ruim"
    if "$P/ruim" > "$P/ruim.txt" 2>&1; then echo "FALHA: o header estragado ($mutante) passou"; tail -3 "$P/ruim.txt"; exit 1; fi
    echo "$mutante recusado: $(grep -m1 FALHA "$P/ruim.txt" | cut -c1-150)"
done
echo 'tudo certo'
