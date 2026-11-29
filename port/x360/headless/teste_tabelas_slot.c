/* Leitores reais dos índices externos, sem criar personagem ou efeitos. */
#include "battle/bobj_b.h"
#include <stdio.h>
#include <stdlib.h>

extern s32 *BtlScene_GetPackEntry(s32 *base, s32 idx);
extern s32 BtlScene_GetPackEntrySize(s32 *base, s32 idx);

int main(int argc, char **argv) {
    FILE *f;
    unsigned char *b, *p;
    long tamanho;
    unsigned int i, n;
    BObjFile file;
    if (argc != 3 || !(f = fopen(argv[1], "rb"))) return 2;
    n = atoi(argv[2]);
    if (!n || n > 252) return 2;
    if (fseek(f, 0, SEEK_END) || (tamanho = ftell(f)) < (n + 2) * 4 || fseek(f, 0, SEEK_SET)) return 2;
    b = malloc(tamanho);
    if (!b || fread(b, 1, tamanho, f) != (size_t)tamanho || fclose(f)) return 2;
    file.buf = (u32 *)b;
    for (i = 1; i <= n; i++) {
        p = BObjFile_GetEntry(&file, i);
        printf("%u %ld", i, p ? (long)(p - b) : -1L);
        p = (unsigned char *)BtlScene_GetPackEntry((s32 *)b, i);
        printf(" %ld %d\n", (long)(p - b), BtlScene_GetPackEntrySize((s32 *)b, i));
    }
    free(b);
    return 0;
}
