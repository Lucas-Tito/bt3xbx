#!/bin/sh
# Compila o conversor para Linux x86_64 com o mesmo zig do conv_windows.sh, sem sudo: o conv_tool (estático, com o
# musl, roda em qualquer Linux x86_64, inclusive o Steam Deck, sem depender da glibc de quem usa) e o conv_bt4.so
# (a mesma biblioteca que o bt4_censo_formatos.construir compila com gcc, para o ctypes do python3 do sistema
# carregar; alvo glibc 2.17, que o ctypes do python3 de qualquer distro atual satisfaz). Os binários são gerados:
# não entram no git (o pacote_pc.py chama este script).
#
#   conv_linux.sh SAIDA [VENV]
#
# Zig 0.17.1 instalado pelo pip num venv (padrão: SAIDA/.zig-venv, reaproveitado entre rodadas), mesmos fontes e
# mesmas opções do gcc (-std=c89 -O2), CPU de base do x86_64. O -s tira a informação de depuração: sem ela o binário
# não leva o caminho da pasta de quem compila e sai igual byte a byte em qualquer pasta, o que importa porque o
# convert_iso.py grava o SHA-256 do conv_tool na marca da ISO.
set -eu

ZIG_VERSAO=0.17.1
SAIDA=${1:?uso: conv_linux.sh SAIDA [VENV]}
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
    alvo=$1
    shift
    "$VENV/bin/python" -m ziglang cc -target "$alvo" -mcpu=baseline -std=c89 -O2 -Wall -s "$@"
}

# conv_tool: todos os fontes menos conv_jogo.c (README, seção da conversão).
FONTES_TOOL=$(ls "$CONV"/*.c | grep -v '/conv_jogo\.c$')
# biblioteca do BT4: todos menos conv_jogo.c e conv_tool.c (bt4_censo_formatos.construir).
FONTES_SO=$(ls "$CONV"/*.c | grep -v '/conv_jogo\.c$' | grep -v '/conv_tool\.c$')

# shellcheck disable=SC2086
zigcc x86_64-linux-musl -o "$SAIDA/conv_tool" $FONTES_TOOL
# shellcheck disable=SC2086
zigcc x86_64-linux-gnu.2.17 -shared -fPIC -o "$SAIDA/conv_bt4.so" $FONTES_SO
ls -l "$SAIDA/conv_tool" "$SAIDA/conv_bt4.so"
