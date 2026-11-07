/* Rebase real da lista de malhas, com guarda após o último registro.
   Registra campos e palavras; não executa VU, DMA nem desenho. */
#include "sys/gfxm_e.h"
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <unistd.h>

extern void MdlTex_RebaseChain(s32 single, void *chain, s32 tbp, s32 cbp,
                             s32 tbp2, s32 cbp2, u32 minTbp, u32 minCbp);

int main(int argc, char **argv) {
    FILE *f;
    long tam, pagina = sysconf(_SC_PAGESIZE);
    size_t reserva, r, k, fim;
    u8 *mapa, *b;
    ObjMdlMesh *m;
    if (argc != 2 || pagina <= 0 || !(f = fopen(argv[1], "rb"))) return 2;
    if (fseek(f, 0, SEEK_END) || (tam = ftell(f)) < 0x40 || tam % 16 || fseek(f, 0, SEEK_SET)) return 2;
    reserva = (tam + pagina - 1) / pagina * pagina;
    mapa = mmap(NULL, reserva + pagina, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (mapa == MAP_FAILED || mprotect(mapa + reserva, pagina, PROT_NONE)) return 2;
    b = mapa + reserva - tam;
    if (fread(b, 1, tam, f) != (size_t)tam || fclose(f)) return 2;
    MdlTex_RebaseChain(0, b, 0x3480, 0x3C00, 0x3D40, 0x3D00, 0x7FFFFFFF, 0x7FFFFFFF);
    for (r = 0;; r += m->next) {
        if (r + 0x40 > (size_t)tam) return 3;
        m = (ObjMdlMesh *)(b + r);
        printf("malha %lx %08lx", (unsigned long)r, (unsigned long)m->next);
        for (k = 4; k < 16; k += 2) printf(" %04x", *(u16 *)(b + r + k));
        putchar('\n');
        fim = m->enabled ? r + m->next : r + 0x40;
        if (fim > (size_t)tam || fim < r + 0x40) return 3;
        for (k = r + 16; k < fim; k += 4) printf("%08lx\n", (unsigned long)*(u32 *)(b + k));
        if (m->last) break;
        if (m->next < 0x40) return 3;
    }
    munmap(mapa, reserva + pagina);
    return 0;
}
