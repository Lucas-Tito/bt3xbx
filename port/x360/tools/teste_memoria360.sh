#!/usr/bin/env bash
# Pendência 37 (F8): o teste da contagem de pico das reservas (port/x360/src/f2/memoria360.c), sem o jogo, em C89 estrito
# (o que o cl.exe do XDK aceita), num diretório temporário:
#   port/x360/tools/teste_memoria360.sh
# 1. o memoria360.c e o teste (port/x360/src/f2/teste/teste_memoria360.c) com gcc; o teste tem de passar;
# 2. os ganchos existem nos fontes do jogo (heap, RAM de som, DMA, snd_se, gs_d3d, estado360);
# 3. os mutantes: cópias do memoria360.c estragadas de seis jeitos (o pico do heap que não sobe, a liberação que não
#    desconta, a luta que não zera o pico dela, a linha de 60 s que nunca sai, o mínimo de memória que não desce, o
#    contador que ignora o BT3_LOG); cada troca tem de casar uma vez só e o teste tem de falhar.
# Sai com 0 só se o teste passou, os ganchos estão lá e todos os mutantes foram acusados.
set -uo pipefail
RAIZ=${RAIZ:-$(cd "$(dirname "$0")/../../.." && pwd)}
F2=$RAIZ/port/x360/src/f2
CC=${CC:-gcc}
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
falhas=0

roda() { # $1 = diretório com o memoria360.c
  $CC -std=c89 -pedantic -Wall -Wextra -Werror -O1 -c "$1/memoria360.c" -I"$F2" -I"$RAIZ/port/x360/src" -o "$1/m.o" &&
  $CC -std=c99 -Wall -O1 -I"$F2" -I"$RAIZ/port/x360/src" "$F2/teste/teste_memoria360.c" "$1/m.o" -o "$1/prog" &&
  "$1/prog"
}

echo "== teste"
mkdir -p "$T/ok"; cp "$F2/memoria360.c" "$T/ok/"
roda "$T/ok" || { echo "o teste falhou no original"; exit 1; }

echo "== ganchos"
gancho() { grep -q "$2" "$RAIZ/$1" || { echo "falta em $1: $2"; falhas=$((falhas+1)); }; }
gancho src/sys/heap.c "Mem360_HeapAlloc(block->size)"
gancho src/sys/heap.c "Mem360_HeapFree(block->size)"
gancho src/sys/heap.c "Mem360_Reserva(0,"
gancho src/sys/spu_heap.c "Mem360_SpuAlloc(used->addr"
gancho src/sys/spu_heap.c "Mem360_SpuFree(block->size)"
gancho src/sys/dma.c "Mem360_Dma(gDmaBufIdx"
gancho src/sys/dma.c "Mem360_Reserva(3"
gancho port/src/gs/snd_se.c "Mem360_SpuEscrita(spuAddr + size)"
gancho port/x360/src/gs/gs_d3d.cpp "Mem360_Quadro(q->vertCount"
gancho port/x360/src/f2/estado360.c "Mem360_Vblank(vblank"
gancho port/x360/src/f2/estado360.c "Mem360_Saida()"

echo "== mutantes"
mutante() { # $1 nome, $2 trecho original, $3 trecho trocado
  local d="$T/$1"; mkdir -p "$d"
  python3 - "$F2/memoria360.c" "$d/memoria360.c" "$2" "$3" <<'PY' || { echo "mutante $1: a troca não casou uma vez só"; falhas=$((falhas+1)); return; }
import sys
s = open(sys.argv[1]).read()
if s.count(sys.argv[3]) != 1: sys.exit(1)
open(sys.argv[2], "w").write(s.replace(sys.argv[3], sys.argv[4]))
PY
  if roda "$d" >/dev/null 2>&1; then echo "mutante $1: NÃO acusado"; falhas=$((falhas+1)); else echo "mutante $1: acusado"; fi
}
mutante heap_nao_sobe "sobe(&sHeap, (unsigned)sHeapAtual);" "(void)sHeapAtual;"
mutante free_nao_desconta "sHeapAtual -= bytes;" "(void)bytes;"
mutante luta_nao_zera "sSpuTopo.luta = 0;" "sSpuTopo.luta = sSpuTopo.luta;"
mutante sem_60s "agoraMs - sUltimaLinhaMs >= 60000u" "agoraMs - sUltimaLinhaMs >= 6000000u"
mutante minimo_nao_desce "if (v < p->total || p->total == 0) p->total = v;" "if (p->total == 0) p->total = v;"
mutante ignora_log "void Mem360_HeapAlloc(int bytes) {
    if (!gX360Log) return;" "void Mem360_HeapAlloc(int bytes) {"

[ $falhas -eq 0 ] && echo "TUDO CERTO" || echo "FALHAS: $falhas"
exit $((falhas != 0))
