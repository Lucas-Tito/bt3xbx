#!/usr/bin/env bash
# (BT3_VISTAS_UNICO) O teste da decisão de reaproveitar os vértices de um lote da VU1 (teste_vistas.c) e os mutantes: a
# decisão estragada numa cópia do vu_origem.h ou do vistas_unico.h tem de ser recusada (saída diferente de 0). Só no host,
# sem emulador.
set -euo pipefail
R=$(cd "$(dirname "$0")/../../.." && pwd)
P=$(mktemp -d "${TMPDIR:-/tmp}/teste-vistas.XXXXXX")
trap 'rm -rf "$P"' EXIT
mkdir -p "$P/port/x360/tools" "$P/port/x360/include"
cp "$R/port/x360/tools/teste_vistas.c" "$P/port/x360/tools/"
cc=(gcc -std=gnu99 -O2 -Wall -Wextra -Werror)
cp "$R/port/x360/include/vu_origem.h" "$R/port/x360/include/vistas_unico.h" "$P/port/x360/include/"
"${cc[@]}" "$P/port/x360/tools/teste_vistas.c" -o "$P/bom"
"$P/bom" | tail -6
for mutante in consulta_meio consulta_ultimo apaga invalida passagem anel lembra chave_nq chave_tipo quadro buffers marca \
               conferencia contiguo; do
    cp "$R/port/x360/include/vu_origem.h" "$R/port/x360/include/vistas_unico.h" "$P/port/x360/include/"
    python3 - "$P/port/x360/include" "$mutante" <<'PYM'
from pathlib import Path
import sys
d = Path(sys.argv[1])
pares = {
    # vu_origem.h
    'consulta_meio': ('vu_origem.h', 'for (k = 1; k < nq; k++) {', 'for (k = nq - 1; k < nq; k++) {'),  # só as pontas
    'consulta_ultimo': ('vu_origem.h', 'for (k = 1; k < nq; k++) {', 'for (k = 1; k + 1 < nq; k++) {'),  # sem a última
    'apaga': ('vu_origem.h', 'o->id[q & (VO_QW - 1)] = 0;', '(void)o; (void)q;'),  # o caminho geral não apaga
    'invalida': ('vu_origem.h', 'o->min = o->prox;', '(void)o;'),  # o interpretador não invalida
    'passagem': ('vu_origem.h', '    if (direta) {\n        if (o->prox', '    (void)direta;\n    if (1) {\n        if (o->prox'),
    'anel': ('vu_origem.h', 'if (u->id != id) {', 'if (0) {'),  # o número que saiu do anel ainda vale
    'lembra': ('vu_origem.h', 'nq == o->mnq && o->mudancas == o->mmud) {', 'nq == o->mnq) {'),  # a lembrança sem as escritas
    # vistas_unico.h
    'chave_nq': ('vistas_unico.h', 'return nq | (uint32_t)tipo << 16;', '(void)nq; return (uint32_t)tipo << 16;'),
    'chave_tipo': ('vistas_unico.h', 'return nq | (uint32_t)tipo << 16;', '(void)tipo; return nq;'),
    'quadro': ('vistas_unico.h', '    v->gen++;\n    if (v->gen == 0) {', '    if (v->gen == 0) {'),  # sem geração
    'buffers': ('vistas_unico.h', 'if (bufV != v->bufV || bufI != v->bufI || nv < v->nv || ni < v->ni) {',
                'if (bufV != v->bufV || bufI != v->bufI) {'),  # o descarte não invalida
    'marca': ('vistas_unico.h', 'if (!marcaIgual) {', 'if (0) {'),
    'conferencia': ('vistas_unico.h', 'if (*soma != v->soma[e - v->tab]) {', 'if (0) {'),
    'contiguo': ('vistas_unico.h', 'return antFirst + antCount == first;', '(void)antFirst; (void)antCount; (void)first; return 1;'),
}
arq, a, b = pares[sys.argv[2]]
p = d / arq
s = p.read_text()
assert s.count(a) == 1, sys.argv[2]
p.write_text(s.replace(a, b))
PYM
    "${cc[@]}" "$P/port/x360/tools/teste_vistas.c" -o "$P/ruim"
    if "$P/ruim" > "$P/ruim.txt" 2>&1; then echo "FALHA: a decisão estragada ($mutante) passou"; tail -3 "$P/ruim.txt"; exit 1; fi
    echo "$mutante recusado: $(grep -m1 FALHA "$P/ruim.txt" | cut -c1-150)"
done
echo 'tudo certo'
