/*
 * Pico de uso de cada reserva grande do 360 (pendência 37 da F8): o diário diz, a cada 60 s de luta, no fim de cada luta e
 * na saída, o maior uso desde o início e desde o começo da luta de cada reserva, ao lado do tamanho reservado, tudo em KB
 * numa linha "memoria: pico ...". Só com BT3_LOG=1 (sem ele nenhuma função escreve nem conta).
 *
 * Custo na thread do jogo: os ganchos são uma soma e uma comparação por alocação (heap e RAM de som) ou por quadro (DMA,
 * buffers do desenho); nada é escrito por alocação. A única varredura é a do maior bloco livre do heap, uma vez por linha.
 */
#ifndef X360_MEMORIA360_H
#define X360_MEMORIA360_H

#ifdef __cplusplus
extern "C" {
#endif

/* o que se reserva (em bytes), dito uma vez por quem reserva */
enum { MEM360_HEAP = 0, MEM360_SPU_HEAP, MEM360_SPU_RAM, MEM360_DMA, MEM360_N };
void Mem360_Reserva(int quem, unsigned bytes);

void Mem360_HeapAlloc(int bytes); /* Heap_AllocBlock: o bloco inteiro (cabeçalho, dados e cauda) */
void Mem360_HeapFree(int bytes);  /* Heap_FreeBlock, antes de fundir */
void Mem360_SpuAlloc(int endereco, int bytes); /* SpuHeap_Alloc: endereço absoluto e bytes */
void Mem360_SpuFree(int bytes);                /* SpuHeap_Free */
void Mem360_SpuEscrita(unsigned fim);          /* snd_se.c: o maior endereço da RAM de som já escrito */
void Mem360_Dma(int buffer, unsigned usado);   /* Dma_Flush: bytes da lista do buffer 0 ou 1 */
/* o maior quadro nos buffers do gs_draw.c: contagens, o tamanho de cada item e a capacidade (itens) */
void Mem360_Quadro(unsigned verts, unsigned vu, unsigned idx, unsigned uni, unsigned draws);
/* a capacidade (itens) e o tamanho do item (bytes) de cada um, na ordem do Mem360_Quadro; dita uma vez */
void Mem360_QuadroConfig(const unsigned *capacidade, const unsigned *tamanho);

/* uma vez por vblank (estado360.c): luta 0 ou 1, o relógio em ms e a memória física livre em KB (0: não medida agora) */
void Mem360_Vblank(unsigned vblank, int luta, unsigned agoraMs, unsigned livresKB);
void Mem360_Saida(void); /* a linha da saída */

#ifdef __cplusplus
}
#endif

#endif
