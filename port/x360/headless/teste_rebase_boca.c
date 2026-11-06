/* Rebase real de uma cadeia, com guarda imediatamente depois da etiqueta end. */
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
    size_t reserva, i;
    unsigned char *mapa, *b;
    u32 *p;
    if (argc != 2 || pagina <= 0 || !(f = fopen(argv[1], "rb"))) return 2;
    if (fseek(f, 0, SEEK_END) || (tam = ftell(f)) < 32 || tam % 16 || fseek(f, 0, SEEK_SET)) return 2;
    reserva = (tam + pagina - 1) / pagina * pagina;
    mapa = mmap(NULL, reserva + pagina, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (mapa == MAP_FAILED || mprotect(mapa + reserva, pagina, PROT_NONE)) return 2;
    b = mapa + reserva - tam;
    if (fread(b, 1, tam, f) != (size_t)tam || fclose(f)) return 2;
    MdlTex_RebaseChain(1, b, 0x3480, 0x3C00, 0x3D40, 0x3D00, 0x7FFFFFFF, 0x7FFFFFFF);
    p = (u32 *)b;
    for (i = 0; i < (size_t)tam / 4; i++) printf("%08lx\n", (unsigned long)p[i]);
    munmap(mapa, reserva + pagina);
    return 0;
}
