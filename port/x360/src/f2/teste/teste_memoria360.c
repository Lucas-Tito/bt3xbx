/*
 * Pendência 37: o teste da contagem de pico (port/x360/src/f2/memoria360.c), sem o jogo: alocações e liberações
 * simuladas do heap, da RAM de som, do DMA e dos buffers do desenho, e o que a linha "memoria: pico" diz em cada
 * momento. Roda com port/x360/tools/teste_memoria360.sh, que também estraga cópias do memoria360.c (mutantes).
 */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "diario.h"
#include "memoria360.h"

int gX360Log = 1;
static char sLinhas[16][2048];
static int sN;

void Diario_Escrever(const char *f, ...) {
    va_list ap;
    va_start(ap, f);
    if (sN < 16) vsnprintf(sLinhas[sN], sizeof(sLinhas[0]), f, ap);
    sN++;
    va_end(ap);
}
int Heap_GetTotalSize(void) { return 0; }
unsigned Heap_GetLargestFree(void) { return 5u << 10; }

static int falhas;
#define CONFERE(c, ...) do { if (!(c)) { printf("FALHOU (%d): ", __LINE__); printf(__VA_ARGS__); printf("\n"); falhas++; } } while (0)

static int tem(int i, const char *s) { return i < sN && strstr(sLinhas[i], s) != NULL; }

int main(void) {
    const unsigned cap[5] = {1000, 2000, 3000, 4000, 5000}, tam[5] = {1024, 1024, 1024, 1024, 1024};
    int i;
    Mem360_Reserva(MEM360_HEAP, 64u << 20);
    Mem360_Reserva(MEM360_SPU_HEAP, 16u << 20);
    Mem360_Reserva(MEM360_SPU_RAM, 16u << 20);
    Mem360_Reserva(MEM360_DMA, 16u << 20);
    Mem360_QuadroConfig(cap, tam);

    /* antes da luta: o heap sobe a 300 KB e desce a 100 KB; a linha só sai na luta e na saída */
    Mem360_HeapAlloc(100 << 10);
    Mem360_HeapAlloc(200 << 10);
    Mem360_HeapFree(200 << 10);
    Mem360_Vblank(1, 0, 1000, 8000);
    CONFERE(sN == 0, "linha fora da luta: %d", sN);

    /* a luta começa: o pico "luta" parte do que está em uso agora (100 KB) */
    Mem360_Vblank(2, 1, 2000, 6000);
    Mem360_HeapAlloc(50 << 10); /* 150 KB */
    Mem360_HeapFree(150 << 10); /* 0 */
    Mem360_HeapAlloc(40 << 10); /* 40 KB */
    Mem360_SpuAlloc(0x5010, 4 << 10);
    Mem360_SpuAlloc(34 << 10, 2 << 10); /* o topo: 36 KB */
    Mem360_SpuFree(4 << 10);
    Mem360_SpuEscrita(7 << 10);
    Mem360_SpuEscrita(3 << 10); /* não baixa */
    Mem360_Dma(0, 123 << 10);
    Mem360_Dma(1, 45 << 10);
    Mem360_Dma(0, 10 << 10); /* não baixa */
    Mem360_Quadro(10, 20, 30, 40, 50);
    Mem360_Quadro(5, 25, 20, 10, 60);
    Mem360_Vblank(3, 1, 2000 + 30000, 3000); /* 30 s: sem linha */
    CONFERE(sN == 0, "linha antes de 60 s: %d", sN);
    Mem360_Vblank(4, 1, 2000 + 60000, 4000); /* 60 s: a linha */
    CONFERE(sN == 1, "linha de 60 s: %d", sN);
    CONFERE(tem(0, "durante a luta"), "%s", sLinhas[0]);
    CONFERE(tem(0, "heap do jogo 300 / 150 de 65536, maior bloco livre 5"), "%s", sLinhas[0]);
    CONFERE(tem(0, "topo 36 / 36"), "%s", sLinhas[0]);
    CONFERE(tem(0, "escrita ate 7 / 7 de 16384"), "%s", sLinhas[0]);
    CONFERE(tem(0, "DMA 0 123 / 123, DMA 1 45 / 45, de 16384 cada"), "%s", sLinhas[0]);
    CONFERE(tem(0, "vertices 10 / 10 de 1000 (10 itens de 1000)"), "%s", sLinhas[0]);
    CONFERE(tem(0, "desenhos 60 / 60 de 5000 (60 de 5000)"), "%s", sLinhas[0]);
    CONFERE(tem(0, "minimo 3000 / 3000, agora 4000"), "%s", sLinhas[0]);
    Mem360_Vblank(5, 1, 2000 + 61000, 0); /* a linha não repete */
    CONFERE(sN == 1, "repetiu: %d", sN);

    /* fim da luta: a linha sai; a segunda luta zera o pico da luta e mantém o total */
    Mem360_Vblank(6, 0, 2000 + 90000, 0);
    CONFERE(sN == 2 && tem(1, "no fim da luta"), "fim: %d", sN);
    Mem360_Vblank(7, 1, 2000 + 95000, 5000);
    Mem360_HeapAlloc(10 << 10); /* 50 KB em uso */
    Mem360_Dma(0, 1 << 10);
    Mem360_Quadro(1, 1, 1, 1, 1);
    Mem360_Vblank(8, 1, 2000 + 95000 + 60000, 0);
    CONFERE(sN == 3 && tem(2, "heap do jogo 300 / 50 de"), "luta 2: %s", sLinhas[2]);
    CONFERE(tem(2, "DMA 0 123 / 1,"), "%s", sLinhas[2]);
    CONFERE(tem(2, "topo 36 / 0"), "%s", sLinhas[2]);
    CONFERE(tem(2, "vertices 10 / 1 de"), "%s", sLinhas[2]);
    CONFERE(tem(2, "minimo 3000 / 5000"), "%s", sLinhas[2]);
    Mem360_Saida();
    CONFERE(sN == 4 && tem(3, "na saida"), "saida: %d", sN);

    /* sem BT3_LOG nada conta nem escreve */
    gX360Log = 0;
    Mem360_HeapAlloc(1 << 30);
    Mem360_Saida();
    Mem360_Vblank(9, 0, 0, 0);
    CONFERE(sN == 4, "escreveu sem log: %d", sN);
    gX360Log = 1;
    Mem360_Saida();
    CONFERE(tem(4, "heap do jogo 300 / 50 de"), "o contador mexeu sem log: %s", sLinhas[4]);

    for (i = 0; i < sN && i < 5; i++) printf("%s\n", sLinhas[i]);
    printf(falhas ? "FALHAS: %d\n" : "ok\n", falhas);
    return falhas != 0;
}
