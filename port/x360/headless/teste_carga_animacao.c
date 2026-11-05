/* BObjFile_GetEntry, BtlObjAnim_Load e Bpe_Decode reais, com destino privado. */
#include "battle/bobj_a.h"
#include <stdio.h>
#include <stdlib.h>

extern void *BObjFile_GetEntry(void *file, s32 n);

void *Heap_Alloc(s32 n, u32 align, s32 tail, s32 heap) {
    (void)n; (void)align; (void)tail; (void)heap;
    abort(); /* o chamador fornece o destino, nunca se usa o heap do jogo */
}

static void inspecionar(BobjObj *obj, BobjAnim *data) {
    unsigned i, j, k;
    u64 masks[3];
    masks[0] = ~(u64)0; masks[1] = 1; masks[2] = (u64)1 << 32;
    obj->anim.layer[0].data = data;
    printf("%u %u", data->length, data->eventCount);
    for (i = 0; i < 3; i++) {
        obj->anim.frame = data->length * (f32)i / 2.0f;
        for (j = 0; j < 3; j++) {
            for (k = 0; k < 9; k++) printf(" %d", BtlObjAnim_QueryEvent(obj, masks[j], 0, k));
        }
    }
    printf("\n");
}

int main(int argc, char **argv) {
    FILE *f;
    unsigned char *b, *out;
    void *file[4], *src;
    BobjObj *obj;
    long tamanho;
    BobjAnim *data;
    int indice, size, interna = argc == 5;
    if ((argc != 4 && argc != 5) || !(f = fopen(argv[1], "rb"))) return 2;
    indice = atoi(argv[2]);
    if (interna ? indice < 29 || indice > 36 : indice < 1 || indice > BOBJ_ANIM_MAX) return 2;
    if (fseek(f, 0, SEEK_END) || (tamanho = ftell(f)) < 64 || fseek(f, 0, SEEK_SET)) return 2;
    b = malloc(tamanho);
    obj = calloc(1, sizeof(*obj));
    if (!b || !obj || fread(b, 1, tamanho, f) != (size_t)tamanho || fclose(f)) return 2;
    file[0] = b;
    src = BObjFile_GetEntry(file, indice);
    if (!src || (unsigned char *)src < b || (unsigned char *)src > b + tamanho - 8) return 3;
    if (interna) {
        obj->mdl.modelAnims[indice - 29] = src;
        data = BtlObjAnim_Load(obj, NULL, BOBJ_ANIM_MAX + indice - 29, &size);
        if (data != src || size != 1) return 4;
        inspecionar(obj, data);
        free(obj); free(b);
        return 0;
    }
    size = ((s32 *)src)[0];
    if (size < 0 || size > 0x900000) return 3;
    out = calloc(1, size ? size : 1);
    if (!out) return 2;
    obj->mdl.anims[indice - 1] = src;
    if (BtlObjAnim_Load(obj, out, indice - 1, &size) != (BobjAnim *)out) return 4;
    if (size) inspecionar(obj, (BobjAnim *)out);
    else printf("vazia\n");
    f = fopen(argv[3], "wb");
    if (!f || fwrite(out, 1, size, f) != (size_t)size || fclose(f)) return 2;
    free(out); free(obj); free(b);
    return 0;
}
