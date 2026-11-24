#!/usr/bin/env bash
# Teste de BT3_GS_ATE=imagens (port/x360/headless/imagens.c): com as imagens pedidas (rasterizador de software), o GS
# deixa de rodar depois da última; a linha "gs corte:" diz onde, as imagens e o rastro de telas ficam iguais aos da rodada
# sem o corte, e o programa chega ao fim do roteiro. Na x86, no WSL, na raiz, com a x86 pronta:
#   port/x360/tools/teste_gs_ate.sh [ROTEIRO] [--mutante]     (padrão: duelo)
#   --mutante: a rodada "com" sai sem BT3_GS_ATE (o jeito de antes); o teste tem de sair com 1 (sem a linha do corte)
set -uo pipefail
B=port/build; T=$(mktemp -d /tmp/gsate.XXXXXX); trap 'rm -rf $T' EXIT
N=duelo; MUT=
for a in "$@"; do case $a in --mutante) MUT=1 ;; *) N=$a ;; esac; done
R=port/x360/roteiros/$N.txt
BASE=(BT3_SETTINGS= BT3_SOUND_TICKS=1 BT3_NOMOVIE=1 BT3_MENU_ITEM4=0 BT3_DESBLOQUEIO=1 BT3_ROTEIRO=$R)
env "${BASE[@]}" BT3_GS=none BT3_SAVES=$T/s0 timeout 900 $B/x86/bt3_x86 > $T/base.txt 2>&1
python3 port/x360/tools/roteiros.py telas $T/base.txt > $T/telas.txt
python3 port/x360/tools/roteiros.py imagens $T/telas.txt > $T/lista.txt
[ -s $T/lista.txt ] || { echo "FALHA: lista de imagens vazia"; exit 1; }
roda() { # NOME [VAR=valor]
    local n=$1; shift
    mkdir -p $T/$n; cp $T/lista.txt $T/$n/lista.txt
    env "${BASE[@]}" BT3_GS=1 BT3_GS_FROM=1000000000 BT3_IMAGENS_JANELA=8 BT3_IMAGENS=$T/$n/lista.txt BT3_SAVES=$T/$n/s "$@" \
        /usr/bin/time -o $T/$n/tempo -f %e timeout 1800 $B/x86/bt3_x86 > $T/$n/out.txt 2>&1 < /dev/null
}
roda sem
if [ -n "$MUT" ]; then roda com; else roda com BT3_GS_ATE=imagens; fi
fim=0; falha() { echo "FALHA: $*"; fim=1; }
[ "$(grep -ac '^gs corte: ' $T/com/out.txt)" = 1 ] || falha "a rodada com BT3_GS_ATE não disse onde cortou (uma linha 'gs corte:')"
[ "$(grep -ac '^gs corte: ' $T/sem/out.txt)" = 0 ] || falha "a rodada sem BT3_GS_ATE cortou"
grep -aq '^roteiro: .* fim ' $T/com/out.txt || falha "a rodada com o corte não chegou ao fim do roteiro"
for p in $T/sem/*.ppm; do cmp -s $p $T/com/$(basename $p) || falha "imagem $(basename $p) difere com o corte"; done
[ "$(ls $T/com/*.ppm 2>/dev/null | wc -l)" = "$(grep -c . $T/lista.txt)" ] || falha "nem todas as imagens foram gravadas com o corte"
python3 port/x360/tools/roteiros.py telas $T/com/out.txt > $T/telas_com.txt
python3 port/x360/tools/roteiros.py compara $T/telas.txt $T/telas_com.txt > /dev/null || falha "o rastro de telas com o corte difere do da rodada sem GS"
echo "$(grep -a '^gs corte: ' $T/com/out.txt); tempo sem o corte $(cat $T/sem/tempo) s, com $(cat $T/com/tempo) s"
[ $fim = 0 ] && echo "teste_gs_ate: ok"
exit $fim
