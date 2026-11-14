#!/usr/bin/env bash
# (BT3_CENARIO_CONTINUA) O teste da decisão de continuar o lote do cenário (teste_continua.c) e os mutantes: a decisão
# estragada numa cópia do vu4_continua.h tem de ser recusada (saída diferente de 0). Antes, o vu4_continua.h passa pelo gcc
# em C89 estrito (o cl do 360 compila o gs_draw.c em -TC). Só no host, sem emulador.
set -euo pipefail
R=$(cd "$(dirname "$0")/../../.." && pwd)
P=$(mktemp -d "${TMPDIR:-/tmp}/teste-continua.XXXXXX")
trap 'rm -rf "$P"' EXIT
mkdir -p "$P/port/x360/tools" "$P/port/x360/include"
cp "$R/port/x360/tools/teste_continua.c" "$P/port/x360/tools/"
cc=(gcc -std=gnu99 -O2 -Wall -Wextra -Werror)
printf '#include <stdint.h>\n#include "vu4_continua.h"\nint main(void) { return 0; }\n' > "$P/c89.c"
gcc -std=c89 -pedantic-errors -Wall -Wextra -Werror -Wno-unused-function -Wno-long-long -fsyntax-only \
    -I"$R/port/x360/include" "$P/c89.c"
echo "C89: vu4_continua.h"
cp "$R/port/x360/include/vu4_continua.h" "$P/port/x360/include/"
"${cc[@]}" "$P/port/x360/tools/teste_continua.c" -o "$P/bom"
"$P/bom" | tail -4
for mutante in valido quadro desenho indices buffers chave chave_parcial consts consts_parcial estende grava_chave \
               grava_consts; do
    cp "$R/port/x360/include/vu4_continua.h" "$P/port/x360/include/"
    python3 - "$P/port/x360/include/vu4_continua.h" "$mutante" <<'PYM'
from pathlib import Path
import sys
pares = {
    'valido': ('    if (!c->valido) {\n        return V4_SEM_ANTERIOR;', '    if (0) {\n        return V4_SEM_ANTERIOR;'),
    'quadro': ('    if (quadro != c->quadro) {', '    (void)quadro;\n    if (0) {'),
    'desenho': ('    if (nDesenhos != c->desenho + 1u) {', '    (void)nDesenhos;\n    if (0) {'),
    'indices': ('if (ultimoFim != nIdx || nIdx != c->idxFim) {', 'if ((void)ultimoFim, (void)nIdx, 0) {'),  # índices depois
    'buffers': ('    if (bufV != c->bufV || bufI != c->bufI) {', '    (void)bufV;\n    (void)bufI;\n    if (0) {'),
    'chave': ('        if (chave[k] != c->chave[k]) {', '        if ((void)chave, 0) {'),
    'chave_parcial': ('    for (k = 0; k < V4_CHAVE_N; k++) {\n        if (chave[k]', '    for (k = 0; k < V4_CHAVE_N - 1; k++) {\n        if (chave[k]'),
    'consts': ('        if (consts[k] != c->consts[k]) {', '        if ((void)consts, 0) {'),
    'consts_parcial': ('    for (k = 0; k < 16; k++) {\n        if (consts[k]', '    for (k = 1; k < 15; k++) {\n        if (consts[k]'),
    'estende': ('    c->idxFim = idxFim;\n}\n\n#endif', '    (void)c; (void)idxFim;\n}\n\n#endif'),
    'grava_chave': ('        c->chave[k] = chave[k];', '        (void)chave;'),
    'grava_consts': ('        c->consts[k] = consts[k];', '        (void)consts;'),
}
p = Path(sys.argv[1])
a, b = pares[sys.argv[2]]
s = p.read_text()
assert s.count(a) == 1, sys.argv[2]
p.write_text(s.replace(a, b))
PYM
    "${cc[@]}" "$P/port/x360/tools/teste_continua.c" -o "$P/ruim"
    if "$P/ruim" > "$P/ruim.txt" 2>&1; then echo "FALHA: a decisão estragada ($mutante) passou"; tail -3 "$P/ruim.txt"; exit 1; fi
    echo "$mutante recusado: $(grep -m1 FALHA "$P/ruim.txt" | cut -c1-150)"
done
echo 'tudo certo'
