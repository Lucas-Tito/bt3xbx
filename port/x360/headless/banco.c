/*
 * Banco de carga pela imagem B14. Usa os jobs do próprio jogo, sem menu ou desenho.
 * Derivado do banco externo F7 já usado nesta tarefa. Só código de teste.
 *
 * BT3_BANCO: lista "personagem ID TRAJE VARIANTE [LADO [VOZ]]", "estagio ID"
 * ou "estagio_dividido ID". BT3_BANCO_SAIDA: pasta dos retratos por caso.
 * Cada retrato registra modelo, movimentos, efeitos, rosto, banco de voz,
 * quatro metadados diretos e todas as animações descomprimidas. O objeto do
 * lutador é comparado pelo DWARF; arquivos e animações pelas marcas da receita.
 * O estágio passa pelo job real de recarga. No perfil BT4 atual, esse job usa
 * o mesmo modelo normal para as duas vistas; a prova não troca essa escolha.
 * BT3_BANCO_TETO limita cada carga. BT3_BANCO_MUTANTE=pula omite uma relocação
 * de paleta para provas adversariais. O executável normal não liga este arquivo.
 */
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "plat_game.h"
#include "battle/battle.h"
#include "battle/battle_work.h"
#include "battle/battle_setup.h"
#include "battle/btl_obj.h"
#include "battle/bobj_a.h"
#include "sys/file.h"
#include "sys/bpe.h"
#include "sys/gfxm_b_b.h"
#include "sys/save.h"

extern void *gCommonRes;
#define BANCO_RES ((BattleRes *)((u8 *)gCommonRes + 0x20)) /* o BATTLE_RES do battle_load.c */

extern s32 BtlLoad_StepChara(BtlJob *job);
extern s32 BtlLoad_StepStageReload(BtlJob *job);
extern void BtlScene_FreeChar(s32 side);
extern BobjAnim *BtlObjAnim_Load(BobjObj *obj, void *buf, s32 anim, s32 *size);
extern BtlResSlot *BtlRes_GetSlot(s32 number);
extern BtlObj *BtlObj_Get(s32 id);
extern long Port_FileSize(const char *rel); /* port/src/plat_fcache.c */
extern s32 BtlSide_GetActiveMember(s32 side);
extern void ADXF_Close(ADXF h);
#define BANCO_STAGE_BANK(s) (PortGame_IsBT4() ? 1424+(s) : (s) + BTL_FILE_SND_STAGE) /* o BTL_STAGE_BANK do battle_load.c, só os estágios do disco */
#define BANCO_PRONTO(o) (*(s32 *)((u8 *)(o) + 4)) /* ObjMdlObj.ready (include/sys/gfxm_e.h) */

#define ANIM_MAX_BYTES 0x400000
static u8 sAnim[ANIM_MAX_BYTES] __attribute__((aligned(64)));
static FILE *sDump;
static int sCaso;

static double agora_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
}

/* o caso em curso e os arquivos que ele pede, para a falha dizer o id do arquivo (uma queda ou um laço na carga) */
static char sQual[256];

static void falha(const char *msg) {
    printf("banco: FALHA caso %d (%s): %s\n", sCaso, sQual, msg);
    fflush(stdout);
    _exit(1);
}

static void sinal(int s) {
    char m[64];
    if (s == SIGALRM) {
        snprintf(m, sizeof(m), "teto de tempo do caso (BT3_BANCO_TETO): laço na carga?");
    } else {
        snprintf(m, sizeof(m), "sinal %d na carga", s);
    }
    falha(m);
}

/* O teto de cada caso em segundos (BT3_BANCO_TETO, 0 desliga; na PPC o qemu é umas 16 vezes mais lento). */
static void arma_teto(void) {
    const char *t = getenv("BT3_BANCO_TETO");
    alarm(t != NULL ? (unsigned)atoi(t) : 0);
}

/* O nome do arquivo como o jogo o lê (pzs3us1/01473.bin): o PortFile do port (plat_file.c) começa pelo caminho. */
static void nome_do_id(s32 id, char *out, size_t n) {
    ADXF h = File_OpenById(id);
    if (h == NULL) {
        falha("arquivo sem nome");
    }
    snprintf(out, n, "%s", (const char *)h);
    ADXF_Close(h);
}

static void regiao(const char *tipo, const char *nome, const void *p, unsigned long n) {
    if (sDump == NULL) {
        return;
    }
    if (fprintf(sDump, "%s=%s %lx %lx\n", tipo, nome, (unsigned long)(uintptr_t)p, n) < 0 || fwrite(p, 1, n, sDump) != n) {
        falha("escrita do retrato");
    }
}

/* Um arquivo carregado num buffer do jogo, no tamanho exato do arquivo (o resto do buffer é do arquivo anterior). */
static long arquivo(const char *tipo, s32 id, const void *buf, char *nome, size_t nn) {
    long tam;
    nome_do_id(id, nome, nn);
    tam = Port_FileSize(nome);
    if (tam <= 0 || buf == NULL) {
        falha("arquivo sem tamanho ou sem buffer");
    }
    regiao(tipo, nome, buf, (unsigned long)tam);
    return tam;
}

static void abre_dump(void) {
    const char *pasta = getenv("BT3_BANCO_SAIDA");
    char caminho[1024];
    sDump = NULL;
    if (pasta == NULL) {
        return;
    }
    snprintf(caminho, sizeof(caminho), "%s/caso_%03d.dump", pasta, sCaso);
    sDump = fopen(caminho, "wb");
    if (sDump == NULL) {
        falha("sem a pasta de saída");
    }
}

static void fecha_dump(void) {
    if (sDump != NULL && fclose(sDump) != 0) {
        falha("fechamento do retrato");
    }
    sDump = NULL;
}

/* Os objetos extras que o personagem carregado pode pedir (BtlChange_RequestObject -> BtlLoad_StepObject), lidos das
   tabelas dele como o jogo lê: os golpes (BtlSuperData, obj + 0x92C, btl_tech_b.h: BtlColl_StartThrow pede
   throwChara/throwCharaAlt em +0x208/+0x20E com as bandeiras em +0x0C e o id em +0x18), as transformações e as fusões
   (BtlParam, obj + 0x91C, btl_tech_a.h: alvo +0x98, sequência +0xA0, objeto +0xA8; resultado +0xB4, sequência +0xB1,
   objeto +0xB7). Uma linha "banco: pede ..." por entrada; o banco.py objetos faz a lista dos casos "objeto". */
static void pedidos(s32 chara, BtlObj *obj) {
    u8 *o = (u8 *)obj;
    u8 *sup = *(u8 **)(o + 0x92C);
    u8 *par = *(u8 **)(o + 0x91C);
    s32 i;
    if (sup != NULL) {
        for (i = 0; i < 3; i++) {
            printf("banco: pede %d golpe %d id 0x%X bandeiras 0x%08X lança %d alt %d\n", chara, i + 2,
                   *(u16 *)(sup + 0x18 + i * 2), *(u32 *)(sup + 0x0C + i * 4), *(s16 *)(sup + 0x208 + i * 2),
                   *(s16 *)(sup + 0x20E + i * 2));
        }
    }
    if (par != NULL) {
        for (i = 0; i < 4; i++) {
            if (par[0x98 + i] != 0xFF) {
                printf("banco: pede %d transformacao %d alvo %d sequencia %d objeto %d\n", chara, i, par[0x98 + i],
                       par[0xA0 + i], par[0xA8 + i]);
            }
        }
        for (i = 0; i < 3; i++) {
            if (par[0xB4 + i] != 0xFF) {
                printf("banco: pede %d fusao %d resultado %d sequencia %d objeto %d\n", chara, i, par[0xB4 + i],
                       par[0xB1 + i], par[0xB7 + i]);
            }
        }
    }
}

/* lado 0 ou 1 (o rosto e o bloco do membro 8 + id*2 + lado); voz 1: a outra voz (SAVE_FLAG_VOICE, 0xC7B + id) */
static void personagem(s32 chara, s32 traje, s32 variante, s32 lado, s32 voz) {
    BtlJob *job;
    BattleRes *res = BANCO_RES;
    BtlResSlot *slot;
    BtlObj *obj;
    BattleMember *m;
    double t0, t1, t2, t3;
    long passos = 0;
    s32 i, tam, anims = 0, vazias = 0;
    long bytes = 0;
    char nm[3][160], nd[160], nb[160];
    s32 slotN;
    s32 vozAntes = gSaveData->flags & SAVE_FLAG_VOICE;

    snprintf(sQual, sizeof(sQual), "personagem %d %d %d lado %d voz %d, modelo id 0x%X", chara, traje, variante, lado,
             voz, PortGame_Model(chara, traje, variante));
    arma_teto();
    if (PortGame_IsBT4() && (!PortGame_IsCharacter(chara) || traje < 0 || traje >= PortGame_Costumes(chara))) {
        falha("personagem ou traje fora do perfil");
    }
    if (voz) {
        gSaveData->flags |= SAVE_FLAG_VOICE;
    } else {
        gSaveData->flags &= ~SAVE_FLAG_VOICE;
    }
    t0 = agora_ms();
    /* o pedido de troca do jogo (BtlLoad_PollCharaRequest) e a recarga (BtlLoad_Reload): os efeitos do lado saem, a
       forma do lado muda, e o job carrega os três arquivos, a voz e o bloco do membro */
    BtlScene_FreeChar(lado);
    BattleSide_SetForm(lado, chara, traje, variante);
    job = BtlJob_Alloc();
    if (job == NULL) {
        falha("sem job livre");
    }
    memset(job, 0, sizeof(BtlJob));
    job->step = BtlLoad_StepChara;
    job->side = lado;
    job->kind = BTL_JOB_KIND_RESTART;
    job->chara = chara;
    job->animChara = chara;
    job->unk1C = chara;
    job->voiceChara = chara;
    job->costume = traje;
    job->variant = variante;
    job->modelOnly = 0;
    job->initial = 0;
    while (!BtlLoad_StepChara(job)) {
        if (++passos > 1000000) {
            falha("o job de carga não terminou");
        }
    }
    t1 = agora_ms();
    slotN = BattleSide_GetModelSlot(lado);
    slot = BtlRes_GetSlot(slotN);
    obj = BtlObj_Get(BattleSide_GetObjId(lado));
    m = BattleSide_GetMember(lado, BtlSide_GetActiveMember(lado));
    if (slot == NULL || obj == NULL || m == NULL) {
        falha("slot, objeto ou membro ausente depois da carga");
    }
    /* todas as animações do arquivo de movimentos, como o jogo as descomprime quando toca cada uma */
    abre_dump();
    for (i = 0; i < BOBJ_ANIM_MAX; i++) {
        BobjObj *bo = (BobjObj *)obj;
        u8 *c = bo->mdl.anims[i];
        char nome[256];
        BobjAnim *a;
        if (c == NULL) {
            vazias++;
            continue;
        }
        if (((BpeHeader *)c)->rawSize <= 0) {
            vazias++;
            continue;
        }
        if (((BpeHeader *)c)->rawSize > ANIM_MAX_BYTES) {
            falha("animação maior que o buffer do banco");
        }
        tam = 0;
        a = BtlObjAnim_Load(bo, sAnim, i, &tam);
        if (a == NULL || tam <= 0 || tam > ANIM_MAX_BYTES) {
            falha("animação não descomprimida");
        }
        if (c < (u8 *)slot->file[1].buf || c >= (u8 *)slot->file[1].buf + 0x160800) {
            falha("animação fora do arquivo de movimentos");
        }
        nome_do_id(slot->file[1].id, nm[1], sizeof(nm[1]));
        snprintf(nome, sizeof(nome), "%s@0x%X#bpe", nm[1], (unsigned)(c - (u8 *)slot->file[1].buf));
        /* O retorno, não o sAnim: no BT4 o BtlObjAnim_Load troca o buffer pela camada nativa (PortGame_AnimationBuffer)
           antes de descomprimir, e o sAnim ficava só com zeros nas duas builds. */
        regiao("anim", nome, a, (unsigned long)tam);
        anims++;
        bytes += tam;
    }
    t2 = agora_ms();
    arquivo("modelo", slot->file[0].id, slot->file[0].buf, nm[0], sizeof(nm[0]));
    arquivo("anim0", slot->file[1].id, slot->file[1].buf, nm[1], sizeof(nm[1]));
    arquivo("anim1", slot->file[2].id, slot->file[2].buf, nm[2], sizeof(nm[2]));
    arquivo("dados", PortGame_Member(chara, lado), m->buf[1], nd, sizeof(nd));
    arquivo("banco", PortGame_Voice(chara, voz), res->bank, nb, sizeof(nb));
    /* Os quatro arquivos diretos do perfil também precisam entrar na comparação. */
    if (PortGame_IsBT4()) {
        for (i = 0; i < 4; i++) {
            s32 id = 4150 + chara + i * 250;
            void *meta = PortGame_Metadata(chara, i);
            char nome[160];
            arquivo("metadados", id, meta, nome, sizeof(nome));
        }
    }
    /* As duas camadas de trabalho do jogador de animação. No BT4 são buffers do host (PortGame_AnimationBuffer) e o
       objeto aponta para elas: entram como regiões, com o tamanho do movimento descomprimido que a camada guarda. */
    if (PortGame_IsBT4()) {
        BobjObj *bo = (BobjObj *)obj;
        for (i = 0; i < 2; i++) {
            BobjAnimLayer *l = &bo->anim.layer[i];
            u8 *c;
            char nome[256];
            if (l->data == NULL || l->id >= BOBJ_ANIM_MAX) {
                continue;
            }
            c = bo->mdl.anims[l->id];
            if (c == NULL || ((BpeHeader *)c)->rawSize <= 0 || ((BpeHeader *)c)->rawSize > ANIM_MAX_BYTES) {
                falha("camada do jogador sem movimento descomprimido");
            }
            snprintf(nome, sizeof(nome), "%s@0x%X#bpe", nm[1], (unsigned)(c - (u8 *)slot->file[1].buf));
            regiao("camada", nome, l->data, (unsigned long)((BpeHeader *)c)->rawSize);
        }
    }
    regiao("obj", "BtlObj", obj, sizeof(BtlObj));
    fecha_dump();
    t3 = agora_ms();
    alarm(0);
    printf("banco: caso %d personagem %d %d %d lado %d voz %d: modelo %s anim0 %s anim1 %s dados %s banco %s; animações %d "
           "(%d vazias, %ld bytes); carga %.1f ms, animações %.1f ms, retrato %.1f ms\n",
           sCaso, chara, traje, variante, lado, voz, nm[0], nm[1], nm[2], nd, nb, anims, vazias, bytes, t1 - t0, t2 - t1,
           t3 - t2);
    if (getenv("BT3_BANCO_PEDIDOS") != NULL) {
        pedidos(chara, obj);
    }
    fflush(stdout);
    gSaveData->flags = (gSaveData->flags & ~SAVE_FLAG_VOICE) | vozAntes;
}

/* dividido 1: a tela dividida (setup.rule.screenMode = 1), o modelo 0x198 + N (BTL_FILE_STAGE_SPLIT) do mesmo job */
static void estagio(s32 s, s32 dividido) {
    BtlJob *job;
    BattleRes *res = BANCO_RES;
    double t0, t1, t2;
    long passos = 0;
    char ne[160], nb[160];
    s32 modo = Battle_GetSetup()->rule.screenMode;
    s32 id = PortGame_IsBT4() ? 1523+s : s + (dividido ? BTL_FILE_STAGE_SPLIT : BTL_FILE_STAGE);

    snprintf(sQual, sizeof(sQual), "estagio %d%s, modelo id 0x%X (pzs3us1/%05d.bin)", s, dividido ? " dividido" : "", id,
             id - 1);
    arma_teto();
    Battle_GetSetup()->rule.screenMode = dividido ? 1 : 0;
    t0 = agora_ms();
    job = BtlJob_Alloc();
    if (job == NULL) {
        falha("sem job livre");
    }
    memset(job, 0, sizeof(BtlJob));
    job->step = BtlLoad_StepStageReload;
    job->state = 0;
    job->kind = s;
    Battle_SetStage(s);
    while (!BtlLoad_StepStageReload(job)) {
        if (++passos > 1000000) {
            falha("o job do estágio não terminou");
        }
    }
    t1 = agora_ms();
    abre_dump();
    arquivo("estagio", id, res->stage, ne, sizeof(ne));
    arquivo("banco", BANCO_STAGE_BANK(s), res->bank, nb, sizeof(nb));
    fecha_dump();
    t2 = agora_ms();
    alarm(0);
    Battle_GetSetup()->rule.screenMode = modo;
    printf("banco: caso %d estagio %d%s: estagio %s banco %s; carga %.1f ms, retrato %.1f ms\n", sCaso, s,
           dividido ? " dividido" : "", ne, nb, t1 - t0, t2 - t1);
    fflush(stdout);
}

static void roda(void) {
    const char *lista = getenv("BT3_BANCO");
    FILE *fp = fopen(lista, "r");
    char linha[256];
    double t0 = agora_ms();
    int a, b, c, d, e, n;

    signal(SIGSEGV, sinal);
    signal(SIGALRM, sinal);
    signal(SIGBUS, sinal);
    signal(SIGILL, sinal);
    signal(SIGFPE, sinal);
    if (fp == NULL) {
        falha("sem a lista BT3_BANCO");
    }
    printf("banco: início, luta montada em %.1f ms de processo\n", t0);
    fflush(stdout);
    while (fgets(linha, sizeof(linha), fp) != NULL) {
        if (linha[0] == '#' || linha[0] == '\n') {
            continue;
        }
        d = e = 0;
        sQual[0] = 0;
        if ((n = sscanf(linha, "personagem %d %d %d %d %d", &a, &b, &c, &d, &e)) >= 3) {
            personagem(a, b, c, n >= 4 ? d : 0, n >= 5 ? e : 0);
        } else if (sscanf(linha, "estagio_dividido %d", &a) == 1) {
            estagio(a, 1);
        } else if (sscanf(linha, "estagio %d", &a) == 1) {
            estagio(a, 0);
        } else {
            falha("linha da lista não entendida");
        }
        sCaso++;
    }
    fclose(fp);
    printf("banco: fim %d casos, %.1f ms\n", sCaso, agora_ms() - t0);
    fflush(stdout);
    exit(0);
}

/* O quadro da luta: só depois de a carga inicial terminar (os dois objetos prontos, nenhum job de carga, nenhuma leitura
   pendente) o banco toma o quadro. */
void __real_BtlGame_PreUpdate(void);
void __wrap_BtlGame_PreUpdate(void) {
    static int ligado = -1, quadros;
    BtlObj *o0, *o1;

    __real_BtlGame_PreUpdate();
    if (ligado < 0) {
        ligado = getenv("BT3_BANCO") != NULL;
    }
    if (!ligado) {
        return;
    }
    if (Battle_GetWork()->flags & (BATTLE_FLAG_LOAD_CHARA | BATTLE_FLAG_LOAD_OBJECT | BATTLE_FLAG_LOADING)) {
        quadros = 0;
        return;
    }
    o0 = BtlObj_Get(BattleSide_GetObjId(0));
    o1 = BtlObj_Get(BattleSide_GetObjId(1));
    if (o0 == NULL || o1 == NULL || !BANCO_PRONTO(o0) || !BANCO_PRONTO(o1) || File_GetPendingCount() != 0 ||
        BtlJob_GetFreeCount() != BTL_JOB_COUNT) {
        quadros = 0;
        return;
    }
    if (++quadros < 3) {
        return;
    }
    ligado = 0;
    roda();
}

/* (BT3_BANCO_MUTANTE=pula) Uma rotina de carga que pula um campo: a paleta da última textura fica sem relocar. */
void __real_Res_RelocateOffsets(TexFile **out, u8 *base, TexFile *hdr);
void __wrap_Res_RelocateOffsets(TexFile **out, u8 *base, TexFile *hdr) {
    static int mutante = -1;
    TexEntry *e;
    void *antes;
    if (mutante < 0) {
        mutante = getenv("BT3_BANCO_MUTANTE") != NULL && strcmp(getenv("BT3_BANCO_MUTANTE"), "pula") == 0;
    }
    if (!mutante || hdr->count == 0 || hdr->count > 4096) {
        __real_Res_RelocateOffsets(out, base, hdr);
        return;
    }
    e = (TexEntry *)(base + hdr->entOfs * 4) + (hdr->count - 1);
    antes = e->clut;
    __real_Res_RelocateOffsets(out, base, hdr);
    e->clut = antes;
}

#ifndef BANCO_SEM_LEU
/* (x86; a PPC e a x86r já embrulham o Port_FileReadAt no inverter.c e no rastreio.c) BT3_LEU=1: uma linha "LEU arquivo" por leitura, como o inverter.c faz na PPC: a lista dos arquivos que a PPC
   vai pedir, para o conv_tool --saida converter antes. */
size_t __real_Port_FileReadAt(const char *rel, long offset, void *buf, size_t bytes);
size_t __wrap_Port_FileReadAt(const char *rel, long offset, void *buf, size_t bytes) {
    static int leu = -1;
    if (leu < 0) {
        leu = getenv("BT3_LEU") != NULL && strcmp(getenv("BT3_LEU"), "1") == 0;
    }
    if (leu) {
        printf("LEU %s\n", rel);
        fflush(stdout);
    }
    return __real_Port_FileReadAt(rel, offset, buf, bytes);
}
#endif
