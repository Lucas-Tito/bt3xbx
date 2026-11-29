/* Seleção pelos gerenciadores e uso dirigido da câmera, com origem intacta.
   A guarda cobre também os inícios ausentes depois do arquivo. */
#include "battle/eft_k.h"
#include "battle/eft_l.h"
#include "battle/btl_demo_cam.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <sys/mman.h>
#include <unistd.h>

static s32 *pacote;
static unsigned char *origem;
static DemoCam camera;
DemoCam *gDemoCam = &camera;
static void falha(int sinal, siginfo_t *info, void *contexto) {
    char msg[] = "falha relativo 00000000\n";
    const char digitos[] = "0123456789abcdef";
    u32 endereco = (u32)info->si_addr - (u32)origem;
    s32 i;
    (void)sinal; (void)contexto;
    if (!info->si_addr) {
        write(1, "falha nulo\n", 11);
    } else {
        for (i = 0; i < 8; i++)
            msg[sizeof("falha relativo ") - 1 + i] = digitos[(endereco >> (28 - i * 4)) & 15];
        write(1, msg, sizeof(msg) - 1);
    }
    _exit(139);
}
/* A matriz inicial não participa da pose avaliada nesta sonda. */
void Mtx_StoreIdentity(Mtx44 *m) {
    s32 i;
    memset(m, 0, sizeof(*m));
    for (i = 0; i < 4; i++) ((f32 *)m)[i * 5] = 1.0f;
}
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
    long tamanho, pagina = sysconf(_SC_PAGESIZE), reserva;
    unsigned char *area, *b;
    EftKTask task;
    EftKSrc src;
    EftKDef def;
    EftShotTechMgr mgr;
    EftTask rush;
    EftTechArg arg;
    EftTechDef rdef;
    EftRushShotMgrWork rmgr;
    DemoCamAnim *anim;
    DemoCamPose pose;
    struct sigaction acao;
    s32 indice, gerente;
    u32 i, bits;
    if (argc != 4 || pagina <= 0 || !(f = fopen(argv[1], "rb"))) return 2;
    indice = atoi(argv[2]); gerente = atoi(argv[3]);
    if (indice < 1 || indice > 3 || gerente < 0 || gerente > 1) return 2;
    if (fseek(f, 0, SEEK_END) || (tamanho = ftell(f)) < 0x40 || tamanho % 4 ||
        fseek(f, 0, SEEK_SET)) return 2;
    reserva = (tamanho + pagina - 1) / pagina * pagina;
    area = mmap(NULL, reserva + 0x20000, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (area == MAP_FAILED || mprotect(area, reserva, PROT_READ | PROT_WRITE)) return 2;
    b = area + reserva - tamanho;
    if (fread(b, 1, tamanho, f) != (size_t)tamanho || fclose(f)) return 2;
    origem = b;
    memset(&acao, 0, sizeof(acao));
    acao.sa_sigaction = falha; acao.sa_flags = SA_SIGINFO;
    if (sigemptyset(&acao.sa_mask) || sigaction(SIGSEGV, &acao, NULL)) return 2;
    pacote = (s32 *)b;
    memset(&src, 0, sizeof(src)); memset(&def, 0, sizeof(def));
    memset(&task, 0, sizeof(task));
    src.def = &def; task.work = &mgr;
    EftShotTechMgr_Init(&task, &src);
    memset(&arg, 0, sizeof(arg)); memset(&rdef, 0, sizeof(rdef));
    memset(&rush, 0, sizeof(rush));
    arg.def = &rdef; rush.work = &rmgr;
    EftRushShotMgr_Init(&rush, &arg);
    if (mgr.packs[indice - 1] != rmgr.sub[indice]) return 3;
    anim = (DemoCamAnim *)(gerente ? rmgr.sub[indice] : mgr.packs[indice - 1]);
    if (!anim) return 3;
    printf("selecionada %d %d %08lx tamanho %08lx\n", gerente, indice,
           (unsigned long)((u32)anim - (u32)b), (unsigned long)tamanho);
    fflush(stdout);
    DemoCam_SetAnim(anim);
    DemoCam_EvalAnim(&pose, 0.0f);
    printf("pose");
    for (i = 0; i < 8; i++) {
        memcpy(&bits, &pose.v[i], 4);
        printf(" %08lx", (unsigned long)bits);
    }
    printf("\n");
    return munmap(area, reserva + 0x20000) ? 2 : 0;
}
