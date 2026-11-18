#!/bin/sh
# Compila o conversor para Windows x86_64 a partir do Linux, sem sudo: o conv_tool.exe (o mesmo programa que o
# README manda compilar com gcc, para o convert_iso.py do BT3) e o conv_bt4.dll (a mesma biblioteca que o
# bt4_censo_formatos.construir compila com gcc, para o imagem_bt4.py --conversor). Os binários são gerados: não
# entram no git (o pacote_pc.py chama este script).
#
#   conv_windows.sh SAIDA [VENV]
#
# O compilador é o zig (clang com as bibliotecas do MinGW-w64), instalado pelo pip num venv (padrão: SAIDA/.zig-venv,
# reaproveitado entre rodadas). Mesmos fontes e mesmas opções do gcc (-std=c89 -O2), CPU de base do x86_64 (nada de
# instrução da máquina que compila), C runtime UCRT (presente em todo Windows 10 e 11). O -s tira a informação de
# depuração: sem ela o binário não leva o caminho da pasta de quem compila e sai igual byte a byte em qualquer pasta
# (com ela, o carimbo do PE muda com o caminho), o que importa porque o convert_iso.py grava o SHA-256 do conv_tool
# na marca da ISO.
set -eu

ZIG_VERSAO=0.17.1
SAIDA=${1:?uso: conv_windows.sh SAIDA [VENV]}
VENV=${2:-$SAIDA/.zig-venv}
RAIZ=$(cd "$(dirname "$0")/../../.." && pwd)
CONV=$RAIZ/port/x360/conv

mkdir -p "$SAIDA"
if [ ! -x "$VENV/bin/python" ]; then
    python3 -m venv "$VENV"
fi
if [ "$("$VENV/bin/python" -m ziglang version 2>/dev/null || true)" != "$ZIG_VERSAO" ]; then
    "$VENV/bin/pip" install -q "ziglang==$ZIG_VERSAO"
fi
zigcc() {
    "$VENV/bin/python" -m ziglang cc -target x86_64-windows-gnu -mcpu=baseline -std=c89 -O2 -Wall -s "$@"
}

# conv_tool: todos os fontes menos conv_jogo.c (README, seção da conversão).
FONTES_TOOL=$(ls "$CONV"/*.c | grep -v '/conv_jogo\.c$')
# biblioteca do BT4: todos menos conv_jogo.c e conv_tool.c (bt4_censo_formatos.construir).
FONTES_DLL=$(ls "$CONV"/*.c | grep -v '/conv_jogo\.c$' | grep -v '/conv_tool\.c$')

# shellcheck disable=SC2086
zigcc -o "$SAIDA/conv_tool.exe" $FONTES_TOOL
# Sem __declspec(dllexport) nos fontes: o lld exporta todas as funções globais, como o gcc faz no .so.
# shellcheck disable=SC2086
zigcc -shared -Wl,--export-all-symbols -o "$SAIDA/conv_bt4.dll" $FONTES_DLL
# conversor.exe: o programa C do caminho híbrido do BT3 (pc/conversor.c). O iso_selo.h sai do convert_iso.marca com o
# conv_tool.exe acima (o selo só vale para a USA, que o pacote converte pelo convert_iso.py).
SELO=$(mktemp -d)
trap 'rm -rf "$SELO"' EXIT
python3 -c "import sys; sys.path.insert(0, sys.argv[1]); import convert_iso; from pathlib import Path; \
s = convert_iso.marca(Path(sys.argv[2])); \
Path(sys.argv[3]).write_text('static const unsigned char sIsoSelo[512] = {' + ','.join(str(x) for x in s) + '};\\n')" \
    "$RAIZ/port/x360/tools" "$SAIDA/conv_tool.exe" "$SELO/iso_selo.h"
# shellcheck disable=SC2086
"$VENV/bin/python" -m ziglang cc -target x86_64-windows-gnu -mcpu=baseline -std=gnu89 -O2 -Wall -s -I"$CONV" \
    -I"$SELO" -o "$SAIDA/conversor.exe" "$RAIZ/port/x360/pc/conversor.c" $FONTES_DLL
rm -f "$SAIDA"/*.pdb "$SAIDA"/*.lib
ls -l "$SAIDA/conv_tool.exe" "$SAIDA/conv_bt4.dll" "$SAIDA/conversor.exe"
