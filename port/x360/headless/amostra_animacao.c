/* Lê dados previamente validados e chama os amostradores reais, isolados
   pelo teste. Os cabeçalhos e funções do jogo vêm do preparo da prova. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "battle/bobj_a.h"

Vec4 D_002EC2C0 = {0, 0, 0, 1};
void Vec4_Copy(void *destino, void *origem) { memcpy(destino, origem, 16); }

int main(int argc, char **argv) {
    FILE *f;
    long n;
    BobjAnim *anim;
    unsigned i;
    if (argc != 2) return 2;
    f = fopen(argv[1], "rb");
    if (f == NULL || fseek(f, 0, SEEK_END)) return 2;
    n = ftell(f);
    if (n < 148 || n > 65536 || fseek(f, 0, SEEK_SET)) return 2;
    anim = (BobjAnim *)malloc((size_t)n);
    if (!anim || fread(anim, 1, (size_t)n, f) != (size_t)n || fclose(f)) return 2;
    printf("CAB %u %u %u %u\n", anim->unk00, anim->eventCount, anim->length, anim->unk04);
    for (i = 0; i < anim->eventCount; i++) {
        BobjAnimEvent *e = &anim->event[i];
        printf("EV %u %08x %08x %u %u %08x\n", i, e->attrLo, e->attrHi, e->frame, e->shape, e->arg);
    }
    for (i = 0; i < BOBJ_NODE_MAX; i++) if (anim->track[i]) {
        BobjTrack *trk = (BobjTrack *)((unsigned char *)anim + anim->track[i] * 4);
        unsigned sentido;
        for (sentido = 0; sentido < 2; sentido++) {
            int k, limite = (int)anim->length * 2 + 4;
            u16 cursor = trk->count; /* força também o reinício da busca */
            for (k = 0; k <= limite; k++) {
                float frame = (float)(sentido ? limite - k : k) * 0.5f - 1.0f;
                Vec4 pos = {0, 0, 0, 1};
                Quat rot;
                if (BOBJ_TRACK_ROT_ONLY(trk)) BtlObjAnim_SampleRot(trk, &rot, &cursor, frame);
                else BtlObjAnim_SamplePosRot(trk, &pos, &rot, &cursor, frame);
                printf("AM %u %u %d %u %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g\n",
                       i, sentido, k, cursor, pos.x, pos.y, pos.z, pos.w, rot.x, rot.y, rot.z, rot.w);
            }
        }
    }
    free(anim);
    return ferror(stdout) ? 2 : 0;
}
