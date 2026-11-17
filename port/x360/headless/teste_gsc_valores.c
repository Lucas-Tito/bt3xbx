/* Sonda dos leitores reais do GSDT. Não inicia ações nem substitui os handlers. */
#include "sys/gsc.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

GscTask *gGscCurTask;

static unsigned char *dados;
static size_t tamanho;

static GscChunk *bloco(size_t a) {
    GscChunk *c;
    if (a > tamanho || tamanho - a < 0x20) {
        exit(2);
    }
    c = (GscChunk *)(dados + a);
    if (c->headSize != 16 || c->dataSize > tamanho - a - 0x20 || c->dataSize % 4) {
        exit(2);
    }
    return c;
}

int main(int argc, char **argv) {
    FILE *f;
    long n;
    GscChunk *h, *c, *d, *a;
    GscTask task;
    size_t o, z, p;
    u32 w, indice, *v;
    if (argc != 2 || !(f = fopen(argv[1], "rb"))) {
        return 2;
    }
    if (fseek(f, 0, SEEK_END) || (n = ftell(f)) < 0 || fseek(f, 0, SEEK_SET)) {
        return 2;
    }
    tamanho = (size_t)n;
    dados = malloc(tamanho);
    if (!dados || fread(dados, 1, tamanho, f) != tamanho || fclose(f)) {
        return 2;
    }
    bloco(0);
    h = bloco(16);
    o = 16 + 32 + h->dataSize;
    c = bloco(o);
    d = bloco(o + 32 + c->dataSize);
    memset(&task, 0, sizeof(task));
    task.data = d;
    gGscCurTask = &task;
    z = o + 16 + c->dataSize;
    for (o += 16; o < z; o += 32 + a->dataSize) {
        if (z - o < 32) {
            return 2;
        }
        a = bloco(o);
        if (a->dataSize > z - o - 32) {
            return 2;
        }
        for (p = o + 16; p < o + 16 + a->dataSize; p += 4) {
            w = *(u32 *)(dados + p);
            if ((w & 15) != GSC_WORD_OPERAND) {
                continue;
            }
            indice = w >> 8;
            if (indice >= d->dataSize / 4) {
                return 2;
            }
            task.operand = (u32 *)(dados + p);
            v = GscTask_PeekOperand(&task);
            if (v != (u32 *)(d + 1) + indice || GscTask_NextOperand(&task, 0) != v ||
                task.operand != (u32 *)(dados + p + 4)) {
                return 3;
            }
            task.operand = (u32 *)(dados + p);
            if (GscTask_NextOperand(&task, 1) != v) {
                return 3;
            }
            task.operand = (u32 *)(dados + p);
            printf("%lu %lu ", (unsigned long)p, (unsigned long)((unsigned char *)v - dados));
            if (((w >> 4) & 15) == 2) {
                unsigned char *s = (unsigned char *)Gsc_GetString();
                while (s < (unsigned char *)(d + 1) + d->dataSize && *s) {
                    printf("%02X", (unsigned int)*s++);
                }
                if (s == (unsigned char *)(d + 1) + d->dataSize) {
                    return 2;
                }
                printf("\n");
            } else {
                printf("%08X\n", (unsigned int)Gsc_GetInt());
            }
        }
    }
    free(dados);
    return o == z ? 0 : 2;
}
