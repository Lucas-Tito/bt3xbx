#!/bin/bash
# luta_caso.sh CASO DADOS IDX [x86|ppc|ambos]: o roteiro curto de um caso na x86 crua (BT3_DATA=DADOS) e na PPC pela
# imagem híbrida (BT3_ISO=IDX). Escreve em $LUTA_SAIDA/CASO. Variáveis:
#   LUTA_ROTEIROS  pasta com CASO.txt, o roteiro do caso (obrigatória; o roteiro marca as imagens com "marca NOME")
#   LUTA_SAIDA     pasta de saída (padrão $HOME/luta/out)
#   LUTA_ARVORE    árvore com port/build/x86/bt3_x86 e port/build/ppc/bt3_ppc (padrão: a deste script)
#   LUTA_TP_PPC    segundos de limite da PPC (padrão 14000; a técnica 0x11F do 122 passa de 6 h no qemu)
# Quem compara depois é o compara_luta_caso.py (mesma LUTA_SAIDA). Difere do compara.py (F1): aquele compara dois
# hash.txt de duas builds; este compara a x86 crua com a PPC tolerante de um caso, pela coluna 3 e pelas imagens.
set -u
[ $# -ge 3 ] || { echo "uso: $0 CASO DADOS IDX [x86|ppc|ambos]" >&2; exit 2; }
C=$1; DADOS=$2; IDX=$3; ALVO=${4:-ambos}
ROT=${LUTA_ROTEIROS:?defina LUTA_ROTEIROS (a pasta com $C.txt)}
[ -f "$ROT/$C.txt" ] || { echo "falta o roteiro $ROT/$C.txt" >&2; exit 2; }
W=${LUTA_ARVORE:-$(cd "$(dirname "$0")/../../.." && pwd)}
O=${LUTA_SAIDA:-$HOME/luta/out}/$C
mkdir -p "$O"; cd "$W" || exit 2
awk '/^marca /{print $2" 20 marca "$2}' "$ROT/$C.txt" | sed 's/^\(carga\) 20/\1 30/' > "$O/lista.txt"
export BT3_GS=1 BT3_GS_FROM=1000000000 BT3_IMAGENS_JANELA=8 BT3_IMAGENS="$O/lista.txt" BT3_SETTINGS= BT3_SOUND_TICKS=1 \
  BT3_NOMOVIE=1 BT3_MENU_ITEM4=0 BT3_DESBLOQUEIO=1 BT3_ROTEIRO="$ROT/$C.txt"
if [ "$ALVO" != ppc ]; then
  rm -rf "$O/x86" "$O/sx"; mkdir -p "$O/x86"
  BT3_DATA=$DADOS BT3_SAVES="$O/sx" BT3_HASH="$O/hx.txt" timeout 3000 port/build/x86/bt3_x86 > "$O/x86.txt" 2>&1 < /dev/null
  echo "x86 rc $?" >> "$O/rc.txt"
fi
if [ "$ALVO" != x86 ]; then
  rm -rf "$O/sp"; mkdir -p "$O/ppc"
  BT3_ISO=$IDX BT3_DATA="$O/raiz-inexistente" BT3_SAVES="$O/sp" BT3_HASH="$O/hp.txt" timeout ${LUTA_TP_PPC:-14000} qemu-ppc port/build/ppc/bt3_ppc > "$O/ppc.txt" 2>&1 < /dev/null
  echo "ppc rc $?" >> "$O/rc.txt"
fi
