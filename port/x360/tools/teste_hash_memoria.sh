#!/usr/bin/env bash
# Teste de BT3_HASH_MEMORIA=0 (port/src/gs/state.c, só na PPC): a coluna do hash da memória inteira sai 0 e deixa de ser
# calculada, e o resto do BT3_HASH fica como era (as colunas da luta, o .dump e o .pages de BT3_HASH_AT).
# No WSL, na raiz, com a ppc pronta e os dados convertidos de uma rodada do roteiros.sh (DADOS=$O/duelo/dados), pela vez
# (usa o qemu):  DADOS=pasta ~/vez.sh bash port/x360/tools/teste_hash_memoria.sh [--mutante]
#   --mutante: roda a "sem" sem a variável (o jeito de antes); o teste tem de sair com 1 (a coluna não fica zerada).
set -uo pipefail
B=port/build; T=$(mktemp -d /tmp/hashmem.XXXXXX); trap 'rm -rf $T' EXIT
AT=${AT:-40}; SEG=${SEG:-90}
DADOS=${DADOS:?DADOS=a pasta dados de uma rodada do roteiros.sh (os arquivos com conversor convertidos)}
roda() { # NOME [VAR=valor]
    local n=$1; shift
    mkdir -p $T/$n
    env BT3_GS=none BT3_SETTINGS= BT3_SOUND_TICKS=1 BT3_NOMOVIE=1 BT3_DESBLOQUEIO=1 BT3_MENU_ITEM4=0 \
        BT3_ROTEIRO=port/x360/roteiros/duelo.txt BT3_DATA=$DADOS BT3_CONVERTIDOS=$DADOS/mods/convertidos.txt BT3_SAVES=$T/$n/s BT3_HASH=$T/$n/h.txt BT3_HASH_AT=$AT "$@" \
        /usr/bin/time -o $T/$n/tempo -f %e timeout $SEG qemu-ppc $B/ppc/bt3_ppc > $T/$n/out.txt 2>&1 < /dev/null
}
roda com
if [ "${1:-}" = --mutante ]; then roda sem; else roda sem BT3_HASH_MEMORIA=0; fi
fim=0; falha() { echo "FALHA: $*"; fim=1; }
for n in com sem; do [ -s $T/$n/h.txt ] || falha "$n: sem hash.txt ($(tail -2 $T/$n/out.txt | tr '\n' ' '))"; done
[ $fim = 0 ] || exit 1
# (a última linha de cada uma pode estar cortada pelo timeout: só as linhas inteiras e comuns)
nc=$(grep -c . $T/com/h.txt); ns=$(grep -c . $T/sem/h.txt); n=$(( (nc < ns ? nc : ns) - 1 ))
[ $n -ge $((AT + 10)) ] || falha "poucos vblanks para provar ($n, precisa de mais de $AT)"
head -$n $T/com/h.txt > $T/c.txt; head -$n $T/sem/h.txt > $T/s.txt
[ "$(awk '{print $2}' $T/c.txt | sort -u | grep -vc '^0000000000000000$')" -gt 0 ] || falha "a rodada com o hash não tem coluna 2 calculada"
[ "$(awk '{print $2}' $T/s.txt | sort -u | tr '\n' ' ')" = "0000000000000000 " ] || falha "a rodada sem o hash da memória ainda tem a coluna 2 calculada"
diff <(awk '{$2=""; print}' $T/c.txt) <(awk '{$2=""; print}' $T/s.txt) > /dev/null || falha "o resto das linhas do hash difere (vblank, colunas da luta, pad)"
for e in dump pages; do
    cmp -s $T/com/h.txt.$e $T/sem/h.txt.$e || falha "o .$e de BT3_HASH_AT=$AT difere"
done
[ -s $T/sem/h.txt.dump ] || falha "sem .dump de BT3_HASH_AT"
echo "vblanks comparados: $n; coluna 2 zerada sem a variável; .dump e .pages iguais; tempo com $(cat $T/com/tempo) s, sem $(cat $T/sem/tempo) s"
[ $fim = 0 ] && echo "teste_hash_memoria: ok"
exit $fim
