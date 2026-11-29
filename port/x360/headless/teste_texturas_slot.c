/* Relocação e envio reais de texturas, com guarda após o último pacote.
   O destino DMA abaixo registra os pacotes sem executar a GPU. */
#include "sys/gfxm_b_b.h"
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <unistd.h>

TexBltPacket gTexBltPacket;
static u8 *base;

void Port_UnpackCheck(const char *onde) { (void)onde; }

void Dma_AddData(void *src, s32 size) {
    u32 *p = (u32 *)&gTexBltPacket.bitbltbuf;
    if (src != &gTexBltPacket || size != sizeof(TexBltPacket)) exit(3);
    printf("blt %08lx %08lx\n", (unsigned long)p[0], (unsigned long)p[1]);
}

void Dma_AddRef(void *addr, s32 size) {
    u8 *p = (u8 *)addr;
    u32 hash = 2166136261u;
    s32 i;
    if (size < 0x80 || size % 16) exit(3);
    for (i = 0x60; i < size - 0x20; i++) hash = (hash ^ p[i]) * 16777619u;
    printf("ref %lx %lx %08lx", (unsigned long)(p - base), (unsigned long)size, (unsigned long)hash);
    for (i = 0; i < size; i += 4) {
        if (i < 0x60 || i >= size - 0x20) printf(" %08lx", (unsigned long)*(u32 *)(p + i));
    }
    putchar('\n');
}

int main(int argc, char **argv) {
    FILE *f;
    long tam, pagina = sysconf(_SC_PAGESIZE);
    size_t reserva;
    u8 *mapa;
    TexFile *tex;
    u32 i;
    if (argc != 2 || pagina <= 0 || !(f = fopen(argv[1], "rb"))) return 2;
    if (sizeof(TexEntry) != 0x40 || sizeof(TexFile) != 0x14 || sizeof(TexBltPacket) != 0x30) return 2;
    if (fseek(f, 0, SEEK_END) || (tam = ftell(f)) < 0x20 || tam % 16 || fseek(f, 0, SEEK_SET)) return 2;
    reserva = (tam + pagina - 1) / pagina * pagina;
    mapa = mmap(NULL, reserva + pagina, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (mapa == MAP_FAILED || mprotect(mapa + reserva, pagina, PROT_NONE)) return 2;
    base = mapa + reserva - tam;
    if (fread(base, 1, tam, f) != (size_t)tam || fclose(f)) return 2;
    Res_RelocateOffsets(&tex, base, (TexFile *)base);
    printf("tabela %lx %lx\n", (unsigned long)tex->count, (unsigned long)((u8 *)tex->ent - base));
    for (i = 0; i < tex->count; i++) {
        TexEntry *e = &tex->ent[i];
        u32 *campos = (u32 *)e;
        u32 k;
        printf("entrada %lu", (unsigned long)i);
        for (k = 0; k < 10; k++) printf(" %08lx", (unsigned long)campos[k]);
        for (k = 0; k < 8; k++) printf(" %02x", e->unk28[k]);
        printf(" %08lx %08lx %lx %lx\n", (unsigned long)(e->tex0 >> 32), (unsigned long)e->tex0,
               e->pixOfs ? (unsigned long)((u8 *)e->pix - base) : 0,
               e->clutOfs ? (unsigned long)((u8 *)e->clut - base) : 0);
    }
    TexFile_UploadAll(tex, 0x3480, 0x3C00);
    munmap(mapa, reserva + pagina);
    return 0;
}
