#!/usr/bin/env bash
# (pendência 28, BT3_TOON_UNICO) O teste do critério do desenho único (teste_toon.c) e os mutantes: o critério estragado numa
# cópia do toon_par.h tem de ser recusado (saída diferente de 0). Só no host, sem emulador.
set -euo pipefail
R=$(cd "$(dirname "$0")/../../.." && pwd)
P=$(mktemp -d "${TMPDIR:-/tmp}/teste-toon.XXXXXX")
trap 'rm -rf "$P"' EXIT
mkdir -p "$P/port/x360/tools" "$P/port/x360/include"
cp "$R/port/x360/tools/teste_toon.c" "$P/port/x360/tools/"
cc=(gcc -std=gnu99 -O2 -Wall -Wextra -Werror)
cp "$R/port/x360/include/toon_par.h" "$P/port/x360/include/"
"${cc[@]}" "$P/port/x360/tools/teste_toon.c" -o "$P/bom" -lm
"$P/bom" | tail -2
for mutante in mistura_b fator copia_c z_escrita z_teste_b alfa_b so_a_z so_a_escrita mascara_a; do
    cp "$R/port/x360/include/toon_par.h" "$P/port/x360/include/toon_par.h"
    python3 - "$P/port/x360/include/toon_par.h" "$mutante" <<'PYM'
from pathlib import Path
import sys
p = Path(sys.argv[1]); s = p.read_text()
pares = {
    'mistura_b': ('return (b & 1) && TOON_K0(b) == 3 && TOON_K1(b) == 1 && TOON_C(b) == 2 && l->fator == 255;',
                  'return (b & 1) && ((TOON_K0(b) == 3 && TOON_K1(b) == 1 && TOON_C(b) == 2 && l->fator == 255) || '
                  '(TOON_K0(b) == 2 && TOON_K1(b) == 1));'),  # aceita o 0x48 (Cs * As + Cd)
    'fator': ('TOON_C(b) == 2 && l->fator == 255;', 'TOON_C(b) == 2;'),  # B com FIX diferente de 0x80
    'copia_c': ('return TOON_C(b) == 2 && l->fator == 255 && k0 == 2', 'return k0 == 2'),  # A com 0x44 (pelo alfa)
    'z_escrita': ('a->ztst != 2 || !a->zwrite || b->ztst != 2', 'a->ztst != 2 || b->ztst != 2'),
    'z_teste_b': ('a->ztst != 2 || !a->zwrite || b->ztst != 2', 'a->ztst != 2 || !a->zwrite || b->ztst < 1'),
    'alfa_b': (' || (b->wmask & 8) != 0', ''),
    'so_a_z': ('if (b->wmask == 0 && (!b->zwrite || (b->ztst == 2 && a->ztst == 2 && a->zwrite))) {', 'if (b->wmask == 0) {'),
    'so_a_escrita': ('(b->ztst == 2 && a->ztst == 2 && a->zwrite)', '(b->ztst == 2 && a->ztst == 2)'),
    'mascara_a': ('(a->wmask & 7) != 7 || ', ''),
}
a, b = pares[sys.argv[2]]
assert s.count(a) == 1, sys.argv[2]
p.write_text(s.replace(a, b))
PYM
    "${cc[@]}" "$P/port/x360/tools/teste_toon.c" -o "$P/ruim" -lm
    if "$P/ruim" > "$P/ruim.txt"; then echo "FALHA: o critério estragado ($mutante) passou"; tail -3 "$P/ruim.txt"; exit 1; fi
    echo "$mutante recusado: $(grep -m1 FALHA "$P/ruim.txt" | cut -c1-150)"
done
echo 'tudo certo'
