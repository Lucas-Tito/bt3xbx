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
    int eventos = argc == 3 && !strcmp(argv[1], "--eventos");
    if (argc != 2 && !eventos) return 2;
    f = fopen(argv[eventos ? 2 : 1], "rb");
    if (f == NULL || fseek(f, 0, SEEK_END)) return 2;
    n = ftell(f);
    if (n < 148 || n > 65536 || fseek(f, 0, SEEK_SET)) return 2;
    anim = (BobjAnim *)malloc((size_t)n);
    if (!anim || fread(anim, 1, (size_t)n, f) != (size_t)n || fclose(f)) return 2;
    printf("CAB %u %u %u %u\n", anim->unk00, anim->eventCount, anim->length, anim->unk04);
    for (i = 0; i < anim->eventCount; i++) {
        BobjAnimEvent *e = &anim->event[i];
        if (!eventos) printf("EV %u %08x %08x %u %u %08x\n", i, e->attrLo, e->attrHi, e->frame, e->shape, e->arg);
        else printf("EV %u %08x %08x %u %08x\n", i, e->attrLo, e->attrHi, e->frame, e->arg);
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
    if (eventos) {
        BobjObj *obj = (BobjObj *)calloc(1, sizeof(BobjObj));
        int k;
        if (!obj) return 2;
        obj->anim.layer[0].data = anim;
        obj->hit.scale = 1.0f;
        obj->hit.node = 3;
        for (k = -2; k <= (int)anim->length * 2 + 2; k++) {
            BobjHit *h = &obj->hit;
            obj->anim.frame = (float)k * 0.5f;
            obj->anim.prevFrame = obj->anim.frame - 0.5f;
            BtlObjAnim_UpdateEvents(obj);
            printf("HI %d %d %d %08x %d %d %d %.9g %.9g %.9g %.9g %.9g %.9g\n", k,
                   h->hitIndex, h->hitCount, h->nodeMask, h->sphere, h->node, h->eventCount,
                   h->x, h->y, h->z, h->r0, h->r1, h->r2);
            for (i = 0; i < (unsigned)h->eventCount; i++) printf("HE %d %u %08x %08x %08x\n", k, i,
                (unsigned)(h->event[i] >> 32), (unsigned)h->event[i], h->eventArg[i]);
        }
        free(obj);
    }
    free(anim);
    return ferror(stdout) ? 2 : 0;
}
