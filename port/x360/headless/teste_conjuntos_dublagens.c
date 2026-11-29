/* Leitura real dos emissores e das três chaves, com guarda após a origem.
   Texturas e alocações são auxiliares; não executa partículas numa luta. */
#include "battle/eft_h.h"
#include "battle/eft_s.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

extern void EftEmit_LoadSet(void *, EftSet *, EftSetHead *, s32 *, s32, s32);
extern void EftChain_SetKey(EftArcKey *, EftArc *, s32);
static unsigned char *origem;
void *gCommonRes;

s32 BtlPool_GetCurrent(void) { return 7; }
void *BtlPool_Alloc(s32 pool, s32 size) {
    if (pool != 7 || size <= 0) exit(3);
    return calloc(1, size);
}
static void textura(void *destino, s32 *entrada) {
    if (!destino) exit(3);
    printf("textura %ld %d\n", (long)((unsigned char *)entrada - origem), entrada[0]);
}
void EftTexSet_Load32(void *d, s32 *s) { textura(d, s); }
void EftTexSet_Load16(void *d, s32 *s) { textura(d, s); }
void EftTexSet_Load8(void *d, s32 *s) { textura(d, s); }
void EftTexSet_Load4(void *d, s32 *s) { textura(d, s); }
void Vec4_Copy(Vec4 *d, Vec4 *s) { memcpy(d, s, sizeof(*d)); }

int main(int argc, char **argv) {
    FILE *f;
    long tam, pagina = sysconf(_SC_PAGESIZE), reserva;
    unsigned char *area;
    EftSet set;
    EftArc arco;
    EftArcKey chave;
    s32 i, j, p = 0, r = 0;
    unsigned int bits;
    if (argc != 2 || !(f = fopen(argv[1], "rb"))) return 2;
    if (fseek(f, 0, SEEK_END) || (tam = ftell(f)) < 0x40 || tam % 4 || fseek(f, 0, SEEK_SET)) return 2;
    reserva = (tam + pagina - 1) / pagina * pagina;
    area = mmap(NULL, reserva + pagina, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (area == MAP_FAILED || mprotect(area + reserva, pagina, PROT_NONE)) return 2;
    origem = area + reserva - tam;
    if (fread(origem, 1, tam, f) != (size_t)tam || fclose(f)) return 2;
    memset(&set, 0, sizeof(set));
    EftEmit_LoadSet(NULL, &set, NULL, (s32 *)origem, 2, 1);
    printf("cabecalho %ld %x %d %d\n", (long)((unsigned char *)set.head - origem),
           set.head->mask, set.head->nGroups, set.head->nParts);
    for (i = 0; i < set.head->nGroups; i++) {
        EftSetGroupDef *g = &set.entries[i];
        printf("grupo %d %d %d\n", g->kind, g->nParts, g->nRes);
        if (!g->kind) continue;
        for (j = 0; j < g->nRes; j++, r++)
            printf("recurso %d %ld\n", r, (long)((unsigned char *)set.res[r] - origem));
        for (j = 0; j < g->nParts; j++, p++)
            printf("par %d %ld %ld\n", p, (long)((unsigned char *)set.pair[p].a - origem),
                   set.pair[p].b ? (long)((unsigned char *)set.pair[p].b - origem) : -1L);
    }
    if (set.head->mask & (1 << 18)) {
        EftSetGroup *g = &set.group[18];
        for (j = 0; j < g->entry->nParts; j++) {
            memset(&arco, 0, sizeof(arco));
            arco.arg.param = (EftArcParam *)set.pair[g->firstPair + j].a;
            arco.arg.keys = (EftArcKeys *)set.pair[g->firstPair + j].b;
            for (i = 0; i < 3; i++) {
                unsigned int k;
                memset(&chave, 0, sizeof(chave));
                EftChain_SetKey(&chave, &arco, i);
                printf("chave %d %d", j, i);
                for (k = 0; k < sizeof(chave); k += 4) {
                    memcpy(&bits, (unsigned char *)&chave + k, 4);
                    printf(" %08x", bits);
                }
                printf("\n");
            }
        }
    }
    for (i = 0; i < 4; i++) free(set.array[i]);
    return munmap(area, reserva + pagina) ? 2 : 0;
}
