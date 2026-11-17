/* Desenho real da costura. O destino registra o DMA, sem executar a GPU.
   A guarda fica logo após os bytes presentes do modelo. */
#include "sys/gfxm_d_c.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

static u64 pacote[4096] __attribute__((aligned(16)));

u64 *Dma_BeginDirect(void) {
    memset(pacote, 0, sizeof(pacote));
    return pacote;
}
void Dma_EndDirect(u64 *fim) {
    u32 *p = (u32 *)pacote;
    s32 i, n = (u8 *)fim - (u8 *)pacote;
    if (n < 0 || n > sizeof(pacote) || n % 16) exit(3);
    printf("dma %d\n", n);
    for (i = 0; i < n / 4; i++) printf("%04x %08lx\n", i * 4, (unsigned long)p[i]);
}

int main(int argc, char **argv) {
    FILE *f;
    long tam, pagina = sysconf(_SC_PAGESIZE), reserva;
    u8 *area, *b;
    ObjDrawObj obj;
    ObjDrawView vista;
    ObjSeamSec *sec;
    if (argc != 2 || pagina <= 0 || !(f = fopen(argv[1], "rb"))) return 2;
    if (sizeof(u64) != 8 || sizeof(ObjSeamSec) != 16 || sizeof(ObjSeamTri) != 32) return 2;
    if (fseek(f, 0, SEEK_END) || (tam = ftell(f)) < 0x74 || tam % 16 || fseek(f, 0, SEEK_SET)) return 2;
    reserva = (tam + pagina - 1) / pagina * pagina;
    area = mmap(NULL, reserva + pagina, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (area == MAP_FAILED || mprotect(area + reserva, pagina, PROT_NONE)) return 2;
    b = area + reserva - tam;
    if (fread(b, 1, tam, f) != (size_t)tam || fclose(f)) return 2;
    memset(&obj, 0, sizeof(obj)); memset(&vista, 0, sizeof(vista));
    vista.color.x = 67; vista.color.y = 89; vista.color.z = 101;
    obj.mdl.model = (ObjDrawModel *)b;
    if (!obj.mdl.model->seamOfs) return 2;
    sec = (ObjSeamSec *)(b + obj.mdl.model->seamOfs);
    printf("costura %ld %ld %ld %ld\n", (long)sec->vtxCount, (long)sec->triCount,
           (long)sec->vtxOfs, (long)sec->triOfs);
    fflush(stdout);
    ObjSeam_Draw(&obj, &obj.state, &vista);
    return munmap(area, reserva + pagina) ? 2 : 0;
}
