/* Sonda do leitor real dos índices das bocas, sem iniciar um episódio. */
#include "battle/btl_script.h"
#include "battle/bobj_b.h"
#include <stdio.h>
#include <stdlib.h>

BtlScriptWork gBtlScript;

int main(int argc, char **argv) {
    FILE *f;
    long tamanho;
    unsigned char *b, *p;
    unsigned int i, j;
    BObjLipData *lip;
    if (argc != 2 || !(f = fopen(argv[1], "rb"))) return 2;
    if (fseek(f, 0, SEEK_END) || (tamanho = ftell(f)) < 1208 || fseek(f, 0, SEEK_SET)) return 2;
    b = malloc(tamanho);
    if (!b || fread(b, 1, tamanho, f) != (size_t)tamanho || fclose(f)) return 2;
    gBtlScript.file8 = b;
    for (i = 0; i < 300; i++) {
        p = BtlScript_GetFile8Entry(i);
        if (p < b + 1208 || p > b + tamanho) return 3;
        printf("%u %lu", i, (unsigned long)(p - b));
        if (p == b + tamanho) {
            printf(" fim\n");
            continue;
        }
        if (b + tamanho - p < 16) return 3;
        lip = (BObjLipData *)p;
        if (!lip->count || lip->count > (b + tamanho - p - 16) / 4) return 3;
        printf(" %u", lip->count);
        for (j = 0; j < lip->count; j++) {
            printf(" %u:%u", lip->keys[j].frame, lip->keys[j].code);
        }
        printf("\n");
    }
    free(b);
    return 0;
}
