#!/usr/bin/env bash
# Compila no host o programa C. Python é ferramenta de build, não dependência do programa entregue.
set -euo pipefail
cd "$(dirname "$0")/../../.."
OUT=${OUT:-build/x360/pc}
mkdir -p "$OUT"
python3 port/x360/tools/preparar_iso_console.py --saida "$OUT/selo"
fontes=()
for f in port/x360/conv/*.c; do
    case "$f" in */conv_tool.c|*/conv_jogo.c) ;; *) fontes+=("$f");; esac
done
cc=${CC:-gcc}
nome=conversor-bt3
if [ "${1:-}" = --windows ]; then cc=x86_64-w64-mingw32-gcc; nome=conversor-bt3.exe; fi
"$cc" -std=gnu89 -O2 -Wall -Wextra -Werror -Wdeclaration-after-statement \
    -Iport/x360/conv -I"$OUT/selo" port/x360/pc/conversor.c "${fontes[@]}" -o "$OUT/$nome"
echo "conversor C: $OUT/$nome"
