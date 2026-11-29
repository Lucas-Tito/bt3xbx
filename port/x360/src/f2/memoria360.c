/*
 * Pico de uso das reservas grandes (memoria360.h). C89. Duas fontes de verdade por medida: o maior desde o início do
 * programa ("total") e o maior desde o começo da luta ("luta"). Cada medida é atualizada na hora em que o valor muda,
 * então o pico não se perde entre duas linhas do diário.
 *
 * Quem escreve cada campo: a thread do jogo (heap, som, DMA, vblank) e a de desenho do GS (os buffers do quadro, que
 * têm campos só dela); ninguém lê de outra thread além da linha do diário, que tolera um valor atrasado.
 */
#include <stdio.h>
#include "diario.h"
#include "memoria360.h"

/* o que o jogo oferece e o teste troca por pontas de prova */
extern int Heap_GetTotalSize(void);
extern unsigned Heap_GetLargestFree(void);

typedef struct {
    unsigned total, luta;
} Pico;

static unsigned sReserva[MEM360_N];
static unsigned sQuadroCap[5], sQuadroTam[5];
static int sNaLuta;
static unsigned sUltimaLinhaMs;
static unsigned sLutas;

static int sHeapAtual, sSpuAtual;
static Pico sHeap, sSpuHeap, sSpuTopo, sSpuEscrito, sDma[2], sQuadro[5];
static Pico sLivresMin; /* o mínimo: total e luta começam em ~0 */
static unsigned sLivresAgora;

static void sobe(Pico *p, unsigned v) {
    if (v > p->total) p->total = v;
    if (v > p->luta) p->luta = v;
}

static void desce(Pico *p, unsigned v) {
    if (v == 0) return;
    if (v < p->total || p->total == 0) p->total = v;
    if (v < p->luta || p->luta == 0) p->luta = v;
}

static void luta_zera(void) {
    int i;
    sHeap.luta = (unsigned)sHeapAtual;
    sSpuHeap.luta = (unsigned)sSpuAtual;
    sSpuTopo.luta = 0;
    sSpuEscrito.luta = sSpuEscrito.total; /* a RAM de som só cresce: o que já estava lá segue em uso */
    sDma[0].luta = sDma[1].luta = 0;
    for (i = 0; i < 5; i++) sQuadro[i].luta = 0;
    sLivresMin.luta = 0;
}

void Mem360_Reserva(int quem, unsigned bytes) {
    if (!gX360Log || quem < 0 || quem >= MEM360_N) return;
    sReserva[quem] = bytes;
    if (quem == MEM360_HEAP) sHeapAtual = 0; /* a reserva recomeça a conta */
    if (quem == MEM360_SPU_HEAP) sSpuAtual = 0;
}

void Mem360_HeapAlloc(int bytes) {
    if (!gX360Log) return;
    sHeapAtual += bytes;
    sobe(&sHeap, (unsigned)sHeapAtual);
}

void Mem360_HeapFree(int bytes) {
    if (!gX360Log) return;
    sHeapAtual -= bytes;
}

void Mem360_SpuAlloc(int endereco, int bytes) {
    if (!gX360Log) return;
    sSpuAtual += bytes;
    sobe(&sSpuHeap, (unsigned)sSpuAtual);
    sobe(&sSpuTopo, (unsigned)(endereco + bytes));
}

void Mem360_SpuFree(int bytes) {
    if (!gX360Log) return;
    sSpuAtual -= bytes;
}

void Mem360_SpuEscrita(unsigned fim) {
    if (!gX360Log) return;
    sobe(&sSpuEscrito, fim);
}

void Mem360_Dma(int buffer, unsigned usado) {
    if (!gX360Log) return;
    sobe(&sDma[buffer & 1], usado);
}

void Mem360_QuadroConfig(const unsigned *capacidade, const unsigned *tamanho) {
    int i;
    for (i = 0; i < 5; i++) {
        sQuadroCap[i] = capacidade[i];
        sQuadroTam[i] = tamanho[i];
    }
}

void Mem360_Quadro(unsigned verts, unsigned vu, unsigned idx, unsigned uni, unsigned draws) {
    if (!gX360Log) return;
    sobe(&sQuadro[0], verts);
    sobe(&sQuadro[1], vu);
    sobe(&sQuadro[2], idx);
    sobe(&sQuadro[3], uni);
    sobe(&sQuadro[4], draws);
}

#define KB(x) ((unsigned)(x) >> 10)
/* itens para KB (o maior: 2^20 itens de 48 bytes, cabe em 32 bits) */
#define QKB(i, n) (((unsigned)(n) * sQuadroTam[i]) >> 10)

static void linha(const char *quando) {
    Diario_Escrever("memoria: pico %s (KB; total / luta) | heap do jogo %u / %u de %u, maior bloco livre %u | "
                    "heap de som %u / %u de %u, topo %u / %u | RAM de som escrita ate %u / %u de %u | "
                    "DMA 0 %u / %u, DMA 1 %u / %u, de %u cada | "
                    "gs vertices %u / %u de %u (%u itens de %u), VU %u / %u de %u (%u de %u), indices %u / %u de %u (%u de %u), "
                    "constantes %u / %u de %u (%u de %u), desenhos %u / %u de %u (%u de %u) | "
                    "livres do sistema: minimo %u / %u, agora %u",
                    quando, KB(sHeap.total), KB(sHeap.luta), KB(sReserva[MEM360_HEAP]), KB(Heap_GetLargestFree()),
                    KB(sSpuHeap.total), KB(sSpuHeap.luta), KB(sReserva[MEM360_SPU_HEAP]), KB(sSpuTopo.total),
                    KB(sSpuTopo.luta), KB(sSpuEscrito.total), KB(sSpuEscrito.luta), KB(sReserva[MEM360_SPU_RAM]),
                    KB(sDma[0].total), KB(sDma[0].luta), KB(sDma[1].total), KB(sDma[1].luta), KB(sReserva[MEM360_DMA]),
                    QKB(0, sQuadro[0].total), QKB(0, sQuadro[0].luta), QKB(0, sQuadroCap[0]), sQuadro[0].total, sQuadroCap[0],
                    QKB(1, sQuadro[1].total), QKB(1, sQuadro[1].luta), QKB(1, sQuadroCap[1]), sQuadro[1].total, sQuadroCap[1],
                    QKB(2, sQuadro[2].total), QKB(2, sQuadro[2].luta), QKB(2, sQuadroCap[2]), sQuadro[2].total, sQuadroCap[2],
                    QKB(3, sQuadro[3].total), QKB(3, sQuadro[3].luta), QKB(3, sQuadroCap[3]), sQuadro[3].total, sQuadroCap[3],
                    QKB(4, sQuadro[4].total), QKB(4, sQuadro[4].luta), QKB(4, sQuadroCap[4]), sQuadro[4].total, sQuadroCap[4],
                    KB(sLivresMin.total), KB(sLivresMin.luta), KB(sLivresAgora));
}

void Mem360_Vblank(unsigned vblank, int luta, unsigned agoraMs, unsigned livresKB) {
    (void)vblank;
    if (!gX360Log) return;
    if (livresKB != 0) {
        sLivresAgora = livresKB << 10;
        desce(&sLivresMin, sLivresAgora);
    }
    if (luta && !sNaLuta) {
        sNaLuta = 1;
        sLutas++;
        luta_zera();
        if (livresKB != 0) sLivresMin.luta = sLivresAgora;
        sUltimaLinhaMs = agoraMs;
    } else if (!luta && sNaLuta) {
        sNaLuta = 0;
        linha("no fim da luta");
    } else if (luta && agoraMs - sUltimaLinhaMs >= 60000u) {
        sUltimaLinhaMs = agoraMs;
        linha("durante a luta");
    }
}

void Mem360_Saida(void) {
    if (!gX360Log) return;
    linha("na saida");
}
