/* Seleção real das três câmeras pelos dois gerenciadores, sem partículas. */
#include "battle/eft_k.h"
#include "battle/eft_l.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static s32 *pacote;
s32 *BtlCharApi_GetPlayerObjUnk58(s32 side) { return side == 0 ? pacote : NULL; }
void EftShot_Nop(s32 size) { (void)size; }
void *BtlTask_CreateChildList(EftKTask *task, s32 count, s32 size) {
    (void)task; (void)size;
    if (count != 2) exit(3);
    return NULL;
}
void EftEmit_LoadSet(EftKSrc *src, void *set, s32 a, s32 *pack, s32 b, s32 idx) {
    (void)src; (void)set; (void)pack;
    if (a || b || idx != 4) exit(3);
}

int main(int argc, char **argv) {
    FILE *f;
    long tam;
    unsigned char *buf;
    EftKTask task;
    EftKSrc src;
    EftKDef def;
    EftShotTechMgr mgr;
    EftTask rush;
    EftTechArg arg;
    EftTechDef rdef;
    EftRushShotMgrWork rmgr;
    int i;
    if (argc != 2 || !(f = fopen(argv[1], "rb"))) return 2;
    if (fseek(f, 0, SEEK_END) || (tam = ftell(f)) < 0x40 || fseek(f, 0, SEEK_SET)) return 2;
    buf = malloc(tam);
    if (!buf || fread(buf, 1, tam, f) != (size_t)tam || fclose(f)) return 2;
    pacote = (s32 *)buf;
    memset(&src, 0, sizeof(src)); memset(&def, 0, sizeof(def));
    memset(&task, 0, sizeof(task));
    src.def = &def; task.work = &mgr;
    EftShotTechMgr_Init(&task, &src);
    memset(&arg, 0, sizeof(arg)); memset(&rdef, 0, sizeof(rdef));
    memset(&rush, 0, sizeof(rush));
    arg.def = &rdef; rush.work = &rmgr;
    EftRushShotMgr_Init(&rush, &arg);
    for (i = 0; i < 3; i++) {
        printf("camera %d %ld %ld\n", i + 1,
               mgr.packs[i] ? (long)((unsigned char *)mgr.packs[i] - buf) : -1L,
               rmgr.sub[i + 1] ? (long)((unsigned char *)rmgr.sub[i + 1] - buf) : -1L);
    }
    free(buf);
    return 0;
}
