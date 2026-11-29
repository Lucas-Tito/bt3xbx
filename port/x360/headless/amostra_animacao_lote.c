/* Corpus isolado: chama os leitores reais, emite registros numéricos LE
   e não inicia o jogo. Só recebe animações previamente validadas. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "battle/bobj_a.h"

Vec4 D_002EC2C0 = {0, 0, 0, 1};
void Vec4_Copy(void *destino, void *origem) { memcpy(destino, origem, 16); }

static u32 le32(const u8 *p) {
    return (u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24;
}
static int emitir(u32 *linha) {
#ifdef PORT_BIG_ENDIAN
    unsigned i;
    for (i = 0; i < 12; i++) {
        u32 v = linha[i];
        linha[i] = v << 24 | (v & 0xFF00) << 8 | (v >> 8 & 0xFF00) | v >> 24;
    }
#endif
    return fwrite(linha, 4, 12, stdout) == 12;
}
static int amostrar(BobjAnim *a, BobjObj *obj, u32 banco, u32 entrada) {
    u32 linha[12] = {10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    unsigned i;
    int k, limite = (int)a->length * 2 + 4;
    linha[1] = banco; linha[2] = entrada;
    linha[4] = a->unk00; linha[5] = a->eventCount;
    linha[6] = a->length; linha[7] = a->unk04;
    if (!emitir(linha)) return 0;
    for (i = 0; i < a->eventCount; i++) {
        BobjAnimEvent *e = &a->event[i];
        memset(linha, 0, sizeof(linha));
        linha[0] = 11; linha[1] = i;
        linha[4] = e->attrLo; linha[5] = e->attrHi;
        linha[6] = e->frame; linha[7] = e->arg;
        /* shape é uma referência: sua semântica é conferida em UpdateEvents. */
        if (!emitir(linha)) return 0;
    }
    for (i = 0; i < BOBJ_NODE_MAX; i++) if (a->track[i]) {
        BobjTrack *t = (BobjTrack *)((u8 *)a + a->track[i] * 4);
        unsigned sentido;
        for (sentido = 0; sentido < 2; sentido++) {
            u16 cursor = t->count;
            for (k = 0; k <= limite; k++) {
                float frame = (float)(sentido ? limite - k : k) * 0.5f - 1.0f;
                Vec4 pos = {0, 0, 0, 1};
                Quat rot;
                if (BOBJ_TRACK_ROT_ONLY(t)) BtlObjAnim_SampleRot(t, &rot, &cursor, frame);
                else BtlObjAnim_SamplePosRot(t, &pos, &rot, &cursor, frame);
                linha[0] = 1; linha[1] = i;
                linha[2] = (u32)k | sentido << 31; linha[3] = cursor;
                memcpy(linha + 4, &pos, 16); memcpy(linha + 8, &rot, 16);
                if (!emitir(linha)) return 0;
            }
        }
    }
    memset(obj, 0, sizeof(*obj));
    obj->anim.layer[0].data = a; obj->hit.scale = 1; obj->hit.node = 3;
    for (k = -2; k <= limite - 2; k++) {
        BobjHit *h = &obj->hit;
        float geometria[8];
        obj->anim.frame = (float)k * 0.5f;
        obj->anim.prevFrame = obj->anim.frame - 0.5f;
        BtlObjAnim_UpdateEvents(obj);
        memset(linha, 0, sizeof(linha));
        linha[0] = 12; linha[1] = (u32)k;
        linha[4] = (u32)h->hitIndex; linha[5] = (u32)h->hitCount;
        linha[6] = h->nodeMask; linha[7] = (u32)h->sphere;
        linha[8] = (u32)h->node; linha[9] = (u32)h->eventCount;
        if (!emitir(linha)) return 0;
        linha[0] = 3; linha[1] = (u32)k; linha[2] = linha[3] = 0;
        geometria[0] = h->x; geometria[1] = h->y; geometria[2] = h->z;
        geometria[3] = h->r0; geometria[4] = h->r1; geometria[5] = h->r2;
        geometria[6] = h->scale; geometria[7] = 0;
        memcpy(linha + 4, geometria, 32);
        if (!emitir(linha)) return 0;
        for (i = 0; i < (unsigned)h->eventCount; i++) {
            memset(linha, 0, sizeof(linha));
            linha[0] = 13; linha[1] = (u32)k; linha[2] = i;
            linha[4] = (u32)(h->event[i] >> 32); linha[5] = (u32)h->event[i];
            linha[6] = h->eventArg[i];
            if (!emitir(linha)) return 0;
        }
    }
    return 1;
}
int main(int argc, char **argv) {
    FILE *f;
    u8 cab[16], *dados;
    BobjObj *obj;
    size_t n;
    if (argc != 2) return 2;
    f = fopen(argv[1], "rb");
    dados = (u8 *)malloc(65536);
    obj = (BobjObj *)malloc(sizeof(BobjObj));
    if (!f || !dados || !obj) return 2;
    while ((n = fread(cab, 1, 16, f)) != 0) {
        u32 tam = le32(cab);
        if (n != 16 || tam < 148 || tam > 65536 || le32(cab + 12) ||
            fread(dados, 1, tam, f) != tam ||
            !amostrar((BobjAnim *)dados, obj, le32(cab + 4), le32(cab + 8))) return 2;
    }
    if (ferror(f) || fclose(f) || fflush(stdout)) return 2;
    free(dados); free(obj);
    return 0;
}
