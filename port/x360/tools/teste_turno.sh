#!/usr/bin/env bash
# (BT3_VISTAS_TURNO) O teste da decisão das vistas por turno (teste_turno.c) e os mutantes: a decisão estragada numa cópia
# do vistas_turno.h tem de ser recusada (saída diferente de 0). Antes, o vistas_turno.h e a cola do jogo (vistas_turno360.c)
# passam pelo gcc em C89 estrito (o cl do 360 compila os dois em -TC). Só no host, sem emulador.
set -euo pipefail
R=$(cd "$(dirname "$0")/../../.." && pwd)
P=$(mktemp -d "${TMPDIR:-/tmp}/teste-turno.XXXXXX")
trap 'rm -rf "$P"' EXIT
mkdir -p "$P/port/x360/tools" "$P/port/x360/include" "$P/include/battle"
cp "$R/port/x360/tools/teste_turno.c" "$P/port/x360/tools/"
cp "$R/include/battle/tag_view_layout.h" "$P/include/battle/"
cc=(gcc -std=gnu99 -O2 -Wall -Wextra -Werror)
printf '#include "vistas_turno.h"\nint main(void) { return 0; }\n' > "$P/c89.c"
gcc -std=c89 -pedantic-errors -Wall -Wextra -Werror -Wno-unused-function -fsyntax-only -I"$R/port/x360/include" "$P/c89.c"
echo "C89: vistas_turno.h"
gcc -std=c89 -pedantic-errors -Wall -Wextra -Werror -Wno-unused-function -fsyntax-only -I"$R/port/x360/src" \
    "$R/port/x360/src/f2/vistas_turno360.c"
echo "C89: vistas_turno360.c"
cp "$R/port/x360/include/vistas_turno.h" "$P/port/x360/include/"
"${cc[@]}" "$P/port/x360/tools/teste_turno.c" -o "$P/bom"
"$P/bom" | tail -3
for mutante in grupo vez salto primeiro disposicao assinatura sem_imagem instavel_guarda guarda_reveza estavel poucas \
               codigo; do
    cp "$R/port/x360/include/vistas_turno.h" "$P/port/x360/include/"
    python3 - "$P/port/x360/include/vistas_turno.h" "$mutante" <<'PYM'
from pathlib import Path
import sys
pares = {
    'grupo': ('for (i = 0; i < VT_VISTAS && n < 2; i++) {', 'for (i = 0; i < VT_VISTAS && n < 1; i++) {'),  # 1 + 3
    'vez': ('        e->vez ^= 1;\n', ''),  # sempre o primeiro grupo
    'salto': ('quadro != e->quadro + 1u || ', ''),  # o salto de quadro não reinicia
    'disposicao': (' || assinatura != e->assinatura', ''),  # a troca de disposição não reinicia
    'assinatura': ('            a |= (codigos[i] & 31u) << (4 + 5 * i);', '            (void)codigos;'),  # só as visíveis
    'sem_imagem': ('    } else if ((visiveis & ~d & ~e->guardadas) != 0) {\n        motivo = VT_SEM_IMAGEM;\n', ''),
    'instavel_guarda': ('o->guarda = motivo == VT_INSTAVEL || motivo == VT_POUCAS ? 0 : visiveis;', 'o->guarda = visiveis;'),
    'guarda_reveza': ('        o->guarda = d;\n', '        o->guarda = 0;\n'),  # o revezado não guarda
    'estavel': ('    if (!estavel) {', '    if (!estavel && 0) {'),  # a pausa reveza
    'poucas': ('vt_conta(visiveis) < 3', 'vt_conta(visiveis) < 2'),  # duas vistas revezam
    'primeiro': ('quadro != e->quadro + 1u || assinatura', 'assinatura'),  # o primeiro quadro (e o salto) revezam
    'codigo': ('(unsigned)(r[1] / 224) << 2', '(unsigned)(r[1] / 224) << 1'),
}
p = Path(sys.argv[1])
a, b = pares[sys.argv[2]]
s = p.read_text()
assert s.count(a) == 1, sys.argv[2]
p.write_text(s.replace(a, b))
PYM
    "${cc[@]}" "$P/port/x360/tools/teste_turno.c" -o "$P/ruim"
    if "$P/ruim" > "$P/ruim.txt" 2>&1; then echo "FALHA: a decisão estragada ($mutante) passou"; tail -3 "$P/ruim.txt"; exit 1; fi
    echo "$mutante recusado: $(grep -m1 FALHA "$P/ruim.txt" | cut -c1-150)"
done
echo 'tudo certo'
