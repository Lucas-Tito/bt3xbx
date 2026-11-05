/* Sonda Snd_SetupBank real, sem alocar SPU/IOP nem tocar sequências. */
#include "sys/snd.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int alocacoes;
s32 SpuHeap_Alloc(s32 size) { (void)size; alocacoes++; return 0; }
void *IopHeap_Alloc(s32 size) { (void)size; alocacoes++; return NULL; }

int main(int argc, char **argv) {
    FILE *f;
    long tamanho;
    unsigned char *b;
    unsigned i;
    SndBank bank;
    SndBankFile *file;
    if (argc != 2 || !(f = fopen(argv[1], "rb"))) return 2;
    if (fseek(f, 0, SEEK_END) || (tamanho = ftell(f)) < 64 || fseek(f, 0, SEEK_SET)) return 2;
    b = malloc(tamanho);
    if (!b || fread(b, 1, tamanho, f) != (size_t)tamanho || fclose(f)) return 2;
    file = (SndBankFile *)b;
    if (file->bodyOfs != 64 || file->bodyOfs > file->hdOfs || file->hdOfs > file->seqOfs ||
        file->seqOfs > file->endOfs || file->endOfs > (unsigned long)tamanho) return 3;
    memset(&bank, 0, sizeof(bank));
    Snd_SetupBank(&bank, 1, file, 0);
    if (alocacoes) return 4;
    printf("%lu %d %lu %d %lu %d %d", (unsigned long)((unsigned char *)bank.body - b), bank.bodySize,
           (unsigned long)((unsigned char *)bank.hd - b), bank.hdSize,
           (unsigned long)((unsigned char *)bank.seq - b), bank.seqSize, bank.vagMax);
    for (i = 0; i < sizeof(bank.loopBits); i++) printf(" %u", bank.loopBits[i]);
    printf("\n");
    free(b);
    return 0;
}
