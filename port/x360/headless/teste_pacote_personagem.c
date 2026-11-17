/* Índices e seleção reais dos gerenciadores. Não cria partículas ou uma luta. */
#include "battle/eft_q.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern s32 *BtlScene_GetPackEntry(s32 *base, s32 idx);
extern s32 *BtlScene_GetCharPackEntry(s32 side, s32 idx);
extern s32 BtlScene_TestCharPackBit(s32 side, s32 bit);

static EftCharEntry personagem;
static EftCharRoot raiz;
EftCharRoot *gEftChar = &raiz;
static unsigned char classes[11][24];
void *gEftCharKindClass[11];
unsigned char gEftKiBombMgrClass[24], D_002C3E00[24];
static s32 *pacote;
static int variante;

s32 *BtlCharApi_GetPlayerObjUnk58(s32 side) { return side == 0 ? pacote : NULL; }
s32 BtlCharApi_HasKiBlastType2(s32 side) { return side == 0 && (variante & 1); }
s32 BtlCharApi_HasKiBlastType3(s32 side) { return side == 0 && (variante & 2); }
void BtlPool_SetCurrent(s32 slot) { if (slot != 7) exit(3); }
void *BtlTask_CreateChildList(EftQTask *task, s32 count, s32 size) {
    if (!task || count != 10 || size != 4) exit(3);
    return &personagem;
}
EftQTask *BtlTaskList_AddTail(void *list, void *cls, void *arg) {
    s32 *v = arg;
    int tipo;
    if (list != &personagem || v[0] != 0) exit(3);
    tipo = cls == D_002C3E00 ? 2 : cls == gEftKiBombMgrClass ? 4 : 0;
    if (!tipo && (v[1] < 0 || v[1] >= 10 || cls != classes[v[1]])) exit(3);
    printf("gerente %d classe %d\n", v[1], tipo);
    return NULL;
}

int main(int argc, char **argv) {
    FILE *f;
    long tam;
    unsigned char *b, *p;
    unsigned int i;
    EftQTask task;
    if (argc != 2 || !(f = fopen(argv[1], "rb"))) return 2;
    if (fseek(f, 0, SEEK_END) || (tam = ftell(f)) < 0x30 || fseek(f, 0, SEEK_SET)) return 2;
    b = malloc(tam);
    if (!b || fread(b, 1, tam, f) != (size_t)tam || fclose(f)) return 2;
    pacote = (s32 *)b;
    raiz.chars = &personagem;
    for (i = 0; i < 11; i++) gEftCharKindClass[i] = classes[i];
    for (i = 1; i <= 11; i++) {
        p = (unsigned char *)BtlScene_GetPackEntry(pacote, i);
        if (p != (unsigned char *)BtlScene_GetCharPackEntry(0, i)) return 3;
        printf("indice %u %ld bit %d\n", i, (long)(p - b), BtlScene_TestCharPackBit(0, i));
    }
    for (variante = 0; variante < 4; variante++) {
        printf("variante %d\n", variante);
        memset(&task, 0, sizeof(task));
        EftChar_Init(&task, 0);
    }
    free(b);
    return 0;
}
