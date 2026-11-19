/*
 * Roteiros de controle (F4, etapa 4; o formato está no guia, docs/x360/guia-de-port.md, seção 2, "Roteiros de
 * controle"; os roteiros, em port/x360/roteiros): os controles dos dois jogadores tirados de um
 * arquivo de texto, passo a passo, com cada espera ancorada no estado do jogo (a tela do gerenciador de menus, o
 * estado do fluxo do cartão, a luta) e não no número do quadro. Uma diferença de tempo entre a x86, a PPC no qemu e o
 * console (uma carga mais lenta, uma tela que demora a aceitar entrada) não desalinha o resto do roteiro.
 *
 *   BT3_ROTEIRO=<arquivo>   liga o roteiro (sem ela, nada muda: Roteiro_Pad devolve 0 e o controle fica parado)
 *   BT3_DESBLOQUEIO=1       permite os passos que mudam o estado do jogo: "desbloqueia" (Save_UnlockAll do próprio
 *                           jogo, o mesmo da aba de truques da janela do PC) e "termina luta" (o adversário derrubado
 *                           pelo dano do próprio jogo, BtlMember_Damage; o jogo decide a luta) e "funde discos" (o
 *                           Disc Fusion sem a troca de disco: gProgress->discFlags); sem ela o passo para o roteiro
 *                           com erro. O "libera desejo" zera o saldo antes do Shenlong, sob as mesmas proteções.
 *                           Nunca no jogo normal. E só com o cartão vazio no começo da rodada (sem o arquivo de dados
 *                           do save na pasta de saves, BT3_SAVES): o desbloqueio e a vitória dada iriam para o save de
 *                           verdade na próxima gravação
 *
 * Com o roteiro ligado, cada troca de tela vai ao log ("tela N vblank V quadro Q"), e cada espera cumprida também
 * ("roteiro: arquivo:linha ok ..."): é o rastro que os roteiros e as comparações usam. Na build sem janela (x86 e
 * PPC) o log é a saída padrão e o passo "fim" encerra o programa; no 360 o log é o bt3xbx.log e o "fim" só solta o
 * controle. Falha (espera esgotada, arquivo ruim): mensagem e saída com 2 sem janela, tela vermelha no 360.
 *
 * (F5, etapa 3) A luta também: as condições "acao", "seq", "pausa", "dano", "ki" e "janela", o passo "confere luta" e,
 * com "rastreia luta", a sequência, a matriz de ações, o resultado e as janelas da medida de tempo (passos.c) no rastro
 * (o guia, "Roteiros de luta"; os roteiros f5_duelo.txt e f5_treino.txt).
 *
 * (F5, etapa 9) O analógico esquerdo, para o visualizador 3D da Referência (o OrbitCam gira com ele): o passo "gira" e
 * a tela 600, a Referência (modo 60) com o modelo aberto (CHARREF_ST_VIEW_WAIT e _VIEW), para o rastro, a memória e as imagens.
 *
 * Entra pelo Port_PadRead: sem_janela.c (x86 e PPC) e pad360.c (360). O BT3_PAD_PLAY, se também estiver ligado,
 * tem a precedência (plat_stub.c nem chama o Port_PadRead).
 */
#include "battle/tag_team.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <stddef.h>

#include "sys/save.h"      /* gSaveData (SaveData), Save_UnlockAll */
#include "menu/menu_d.h"
#include "menu/menu_h.h"
#include "battle/btl_cam.h"
#include "battle/btl_demo_cam.h" /* gDemoCam: o rastro da câmera de técnica ("rastreia camera") */
#include "battle/battle.h" /* BattleWork (Battle_GetWork): a regra, os lados, o resultado e as bandeiras da luta */

/* O campo do "confere som" onde o jogo o tem (save.h: 0x16A4). Este arquivo compila com os tipos do jogo
   (port_compat.h, forçado como nos fontes do jogo: s64 de 64 bits); sem eles o SaveData sai menor e o campo cai em
   0x1694, lendo outra opção. A build para aqui se isso voltar a acontecer. */
typedef char RoteiroSaveConfere[offsetof(SaveData, soundMode) == 0x16A4 ? 1 : -1];
typedef char RoteiroSagaConfere[offsetof(SaveData, slot) == 0x10 && sizeof(SaveSlot) == 0x10 ? 1 : -1];
/* (F5, etapa 3) o bloco da luta como os passos "confere luta" e o rastro do resultado o leem */
typedef char RoteiroLutaConfere[offsetof(BattleWork, flags) == 0x19F0 && offsetof(BattleWork, result) == 0x1938 &&
                                offsetof(BattleSetup, sides) == 0xC0 && sizeof(BattleSide) == 0x270 ? 1 : -1];

/* O estado do jogo que identifica a tela. Os tipos completos são do jogo; aqui só os campos lidos, nos mesmos
   deslocamentos (as três builds têm ponteiros de 32 bits). */
extern struct { int unk0[9]; int state; } *gMcFlow;             /* include/sys/mcflow_a.h: state 0x24; NULL fora */
extern struct { int state; } *gBtlSeq;                         /* include/battle/btl_seq.h: >= 2 com a luta andando */
/* O tamanho da lista mudou com o BT4; o estado vem do tipo real do jogo. */
/* o golpe que derruba (passo "termina luta"): o lutador ativo de um lado (BtlChar_Get, src/battle/btl_char_get.c; cada
   arquivo do jogo o declara com a sua visão da struct), se ainda tem vida (BtlCtrl_IsActiveDead, btl_capi_b.c), e o
   dano do próprio jogo (BtlMember_Damage, src/battle/btl_char_member.c) */
void *BtlChar_Get(int side);
int BtlCtrl_IsActiveDead(int side);
int BtlMember_Damage(void *chr, int amount, int flags);
#define BTL_SEQ_LUTANDO 3 /* include/battle/btl_seq.h: o estado 3 (BtlSeqFight), o único em que o fim se confere */
/* include/battle/btl_char_member.h: sem defesa, exato, sem contar como golpe do combo nem mexer no total e no tempo
   dele, a qualquer estado, sem a metade da animação e sem a escala do combo (e sem BTL_DMG_NO_KILL nem
   BTL_DMG_DRAIN, que deixam 1 de vida) */
#define TERMINA_DANO_FLAGS (0x1 | 0x2 | 0x8 | 0x10 | 0x20 | 0x40 | 0x80 | 0x100)
#define TERMINA_DANO 100000000 /* mais que qualquer barra de vida (o jogo prende em 0) */
static int sDerruba = -1;        /* o lado a derrubar no quadro do jogo em andamento (-1: nenhum) */
static int sDerrubados1;         /* adversários (lado 1) derrubados pelo passo em andamento ("perde apos N") */
static char sDerrubaOnde[80];    /* o passo que pediu, para o rastro */
extern int gPortMenuMode;                                      /* port/src/headless.c: 1 enquanto os menus rodam */
extern unsigned gPortVBlanks;                                  /* port/src/plat_stub.c */

/* (F5, etapa 3) Os lutadores, só lidos: o roster (gBtlChars, include/battle/btl_char_get.h: a contagem e o vetor de
   0x1600 bytes por lutador) e, em cada lutador, o lado (+0x08), a ação atual (+0x948, BtlActState.current,
   include/battle/btl_char_action.h), o membro ativo (+0x994) e as barras dele (membros em +0x9A4, 0xA4 bytes cada;
   BtlMemberGauge em +0x40: vida +0, ki +0xC; include/battle/btl_char_member.h). Lidos aqui pelos deslocamentos, sem
   chamar código do jogo: o rastreio (x86r) não vê estas leituras, e nada do jogo muda. */
extern struct { int count; unsigned char *chars; } *gBtlChars;
#define LUT_TAM 0x1600
#define LUT_LADO 0x8
#define LUT_ACAO 0x948
#define LUT_ATIVO 0x994
#define LUT_MEMBROS 0x9A4
#define LUT_MEMBRO_TAM 0xA4
#define LUT_VIDA 0x40
#define LUT_KI 0x4C
#define LUT_BLAST 0x54 /* BtlMemberGauge.blast em membro +0x40 */
#define LUT_PODER 0x5C /* BtlMemberGauge.maxPower (+0x1C), o poder máximo (Sparking!), em membro +0x40 */

#ifdef PORT_X360
void Diario_Escrever(const char *formato, ...);
void Port_Abortar(void); /* main360.cpp: log e tela vermelha */
void Port_Sair(int codigo); /* main360.cpp: a saída normal do jogo (log, memória, capturas) */
#endif

#ifndef PORT_X360
/* as imagens das telas (imagens.c, F4 etapa 6, BT3_IMAGENS): cada linha do rastro pode ser a âncora de uma imagem, e
   cada leitura do controle diz se o quadro seguinte se desenha e se grava */
void Imagens_Evento(const char *linha, unsigned q);
void Imagens_Quadro(unsigned q);
#endif
static unsigned sQuadro;        /* leituras do jogador 1 desde o começo do roteiro */

static void diz(const char *linha) {
#ifdef PORT_X360
    Diario_Escrever("%s", linha);
#else
    printf("%s\n", linha);
    fflush(stdout);
    Imagens_Evento(linha, sQuadro);
#endif
}

/* (F5, etapa 3) a medida do tempo por passo (passos.c): a janela aberta fecha no "fim" do roteiro; e o que ela tem de
   determinístico (passos e vblanks de cada janela) vem para o rastro por aqui, só com o roteiro ligado e o passo
   "rastreia luta" (sRastroLuta: a sequência, a matriz, o resultado e as janelas no rastro; sem ele, o rastro dos
   roteiros que já existiam continua o mesmo, e as referências deles valem) */
void Passos_Fim(const char *motivo);
unsigned Passos_NaJanela(void);
int Roteiro_Ativo(void);
static int sRastroLuta;
void Roteiro_Rastro(const char *linha) {
    if (Roteiro_Ativo() && sRastroLuta) {
        diz(linha);
    }
}

static void falha(const char *linha) {
    char s[400];
    sprintf(s, "roteiro: FALHA: %s", linha);
    diz(s);
#ifdef PORT_X360
    Port_Abortar();
#else
    exit(2);
#endif
}

/* ------------------------------------------------------------------ a tela atual */

/* Códigos da tela, pela ordem: o boot (logos e cartão, antes do primeiro título), a luta, a carga entre os menus e
   a luta, e no resto o modo do gerenciador de menus (gProgress->mode, Progress_Main em src/menu/menu_a_b.c). */
#define TELA_INICIO (-1)
#define TELA_LUTA (-2)
#define TELA_CARGA (-3)
#define TELA_REF 60      /* o modo da Referência (CharRef_Run) */
#define TELA_MODELO 600  /* (F5, etapa 9) a Referência com o visualizador 3D aberto (ChrView: a carga do modelo e o
                            modelo na tela), não um modo do jogo */
#define MPROG_FIRST_RUN 0x40

static int tela_atual(void) {
    /* O visualizador agora usa a projeção da luta (c5019a96), mas continua
       sendo a tela 600 do menu para os passos e as âncoras do teste. */
    if (gProgress != NULL && (gPortMenuMode || gProgress->mode == TELA_REF)) {
        if (gProgress->flags & MPROG_FIRST_RUN) {
            return TELA_INICIO;
        }
        if (gProgress->mode == TELA_REF && gCharRef != NULL &&
            (gCharRef->state == CHARREF_ST_VIEW || gCharRef->state == CHARREF_ST_VIEW_WAIT)) {
            return TELA_MODELO;
        }
        return gProgress->mode;
    }
    if (gBtlSeq != NULL && gBtlSeq->state >= 2) {
        return TELA_LUTA;
    }
    return gProgress == NULL || (gProgress->flags & MPROG_FIRST_RUN) ? TELA_INICIO : TELA_CARGA;
}

static int mcflow_atual(void) {
    return gMcFlow != NULL ? gMcFlow->state : -1;
}

static void nome_tela(int t, char *s) {
    if (t == TELA_INICIO) {
        strcpy(s, "inicio");
    } else if (t == TELA_LUTA) {
        strcpy(s, "luta");
    } else if (t == TELA_CARGA) {
        strcpy(s, "carga");
    } else {
        sprintf(s, "%d", t);
    }
}

/* ------------------------------------------------------------------ a luta (F5, etapa 3) */

/* o lutador do lado (0 o jogador, 1 o adversário), só com a luta andando; NULL fora dela */
static const unsigned char *lutador(int lado) {
    int i;
    if (tela_atual() != TELA_LUTA || gBtlChars == NULL || gBtlChars->chars == NULL) {
        return NULL;
    }
    for (i = 0; i < gBtlChars->count && i < (TagTeam_Active()?10:2); i++) {
        const unsigned char *c = gBtlChars->chars + i * LUT_TAM;
        if (*(const int *)(c + LUT_LADO) == lado) {
            return c;
        }
    }
    return NULL;
}

/* Campos do membro ativo, apenas leitura, inclusive durante a troca de forma. */
/* o estágio sob o cursor da grade de estágios da seleção do Duelo (tela 39); -1 fora dela */
static int arena_atual(void) {
    return tela_atual() == 39 && gCharSel != NULL && gCharSel->stage != NULL ? gCharSel->stage->stage : -1;
}

static int membro_de(int lado, int campo) {
    const unsigned char *c = lutador(lado);
    int ativo;
    if (c == NULL) return -1;
    ativo = *(const int *)(c + LUT_ATIVO);
    if (ativo < 0 || ativo >= 5) return -1;
    return *(const int *)(c + LUT_MEMBROS + ativo * LUT_MEMBRO_TAM + campo);
}

static int acao_de(int lado) {
    const unsigned char *c = lutador(lado);
    return c != NULL ? *(const int *)(c + LUT_ACAO) : -1;
}

/* uma barra do membro ativo (LUT_VIDA ou LUT_KI); -1 fora da luta */
static int barra_de(int lado, int qual) {
    const unsigned char *c = lutador(lado);
    int ativo;
    if (c == NULL) {
        return -1;
    }
    ativo = *(const int *)(c + LUT_ATIVO);
    if (ativo < 0 || ativo >= 5) {
        return -1;
    }
    return *(const int *)(c + LUT_MEMBROS + ativo * LUT_MEMBRO_TAM + qual);
}

/* o estado da sequência da luta (btl_seq.h: 3 o combate, 4 o anúncio do fim...); -1 fora da luta */
static int seq_atual(void) {
    return tela_atual() == TELA_LUTA ? gBtlSeq->state : -1;
}

/* o menu de pausa aberto (BATTLE_FLAG_PAUSE_MENU, sempre com BATTLE_FLAG_PAUSE); -1 fora da luta */
static int pausa_atual(void) {
    if (tela_atual() != TELA_LUTA) {
        return -1;
    }
    return (Battle_GetWork()->flags & BATTLE_FLAG_PAUSE_MENU) != 0;
}

/* A matriz de ações: as famílias de ações do lutador (o número da ação, gBtlActHandlers; os nomes dos handlers em
   port/data/cod_1C3400.data.s, a tabela em docs/systems/combat.md), contadas por entrada numa ação da família durante
   o combate (o estado 3 da sequência). O rastro a escreve ao sair do estado 3, por lado. */
static const struct { const char *nome; int de, ate; } kFamilias[] = {
    {"movimento", 0x0D, 0x35},     /* andar, dash, subir e descer, passos, sumiços, aproximações */
    {"carga", 0x37, 0x37},         /* BtlAct_ChargeHandler: a carga de ki */
    {"defesa", 0x38, 0x43},        /* BtlAct_GuardHandler e as do bloqueio */
    {"fisico", 0x44, 0x94},        /* rush, smash e os golpes da tabela (BtlAct_AttackHandler, 0x70..0xAD) */
    {"projetil", 0x95, 0x95},      /* BtlAct_KiVolley95, a rajada */
    {"fisico", 0x96, 0xAD},
    {"projetil", 0xAE, 0xB3},      /* as esferas de ki (BtlAct_KiBlastHandler...) */
    {"agarrao", 0xB4, 0xBC},
    {"reacao", 0xBD, 0xEB},        /* golpe recebido, queda, levantar */
    {"transformacao", 0xEC, 0xF0},
    {"fusao", 0xF1, 0xF2},
    {"troca", 0xF3, 0xF9},
    {"choque", 0xFA, 0xFC},
    {"habilidade", 0xFD, 0x103},   /* Blast 1 */
    {"choque", 0x104, 0x104},
    {"tecnica", 0x105, 0x12F},     /* Blast 2 e Ultimate do atacante (BtlAct_Super*), com câmera e efeitos */
    {"choque", 0x130, 0x132},
    {"tecnica_alvo", 0x133, 0x13B}, /* o lado que recebe a técnica */
};
static const char *const kNomesFamilia[] = {"movimento", "carga", "defesa", "fisico", "projetil", "tecnica",
                                            "habilidade", "agarrao", "choque", "reacao", "tecnica_alvo",
                                            "transformacao", "fusao", "troca", "outras"};
#define N_FAMILIAS ((int)(sizeof(kNomesFamilia) / sizeof(kNomesFamilia[0])))
static unsigned sMatriz[2][N_FAMILIAS];
/* (sRastroLuta: o passo "rastreia luta", acima) */
static int sAcaoVista[2] = {-1, -1};
static int sSeqVista = -1;

static int familia(int acao) {
    unsigned k;
    int f;
    for (k = 0; k < sizeof(kFamilias) / sizeof(kFamilias[0]); k++) {
        if (acao >= kFamilias[k].de && acao <= kFamilias[k].ate) {
            for (f = 0; f < N_FAMILIAS; f++) {
                if (strcmp(kNomesFamilia[f], kFamilias[k].nome) == 0) {
                    return f;
                }
            }
        }
    }
    return N_FAMILIAS - 1; /* outras: neutro, espera, busca, as de roteiro */
}

static void diz(const char *linha);

/* "rastreia camera": a pose que a animação de câmera de técnica (DemoCam) produz a cada quadro, em bits (o printf de
   float da PPC soft-float sai errado), para comparar a x86 com a PPC campo a campo. Só lê gDemoCam. Pendência 33: a
   02209 convertida com canais sobrepostos dava posição -3e19 na PPC e a x86 nunca. */
static int sRastroCamera;
static void camera_quadro(void) {
    static unsigned antes[8];
    unsigned v[8];
    char s[300];
    int i;
    if (!sRastroCamera || gDemoCam == NULL || (gDemoCam->flags & DEMO_CAM_PLAYING) == 0 || gDemoCam->anim == NULL) {
        return;
    }
    memcpy(&v[0], &gDemoCam->time, 4);
    for (i = 0; i < 7; i++) {
        memcpy(&v[1 + i], (const char *)&gDemoCam->pose + i * 4, 4);
    }
    if (memcmp(v, antes, sizeof(v)) == 0) {
        return;
    }
    memcpy(antes, v, sizeof(v));
    sprintf(s, "roteiro: camera tempo %08x pos %08x %08x %08x rot %08x %08x %08x quadro %u", v[0], v[1], v[2], v[3],
            v[4], v[5], v[6], sQuadro);
    diz(s);
}

/* a matriz do combate que terminou (ou que o "fim" do roteiro cortou) no rastro */
static void diz_matriz(void) {
    char s[400];
    int lado, f;
    for (lado = 0; lado < 2; lado++) {
        int n = sprintf(s, "roteiro: matriz lado %d", lado);
        for (f = 0; f < N_FAMILIAS; f++) {
            n += sprintf(s + n, " %s %u", kNomesFamilia[f], sMatriz[lado][f]);
        }
        sprintf(s + n, " vblank %u quadro %u", gPortVBlanks, sQuadro);
        diz(s);
    }
}

/* A cada leitura do controle: com o combate andando (estado 3), as entradas em ações (a matriz, zerada ao entrar no
   estado 3); ao sair do estado 3, a matriz e o resultado que o jogo gravou (BattleResult: o vencedor BTL_RESULT_*,
   a razão BTL_REASON_*, include/battle/battle.h) no rastro. A pausa não sai do estado 3. */
static void luta_quadro(void) {
    char s[300];
    int lado, seq = seq_atual();
    camera_quadro();
    if (seq == BTL_SEQ_LUTANDO && sSeqVista != BTL_SEQ_LUTANDO) {
        memset(sMatriz, 0, sizeof(sMatriz));
        sAcaoVista[0] = sAcaoVista[1] = -1;
    }
    if (seq == BTL_SEQ_LUTANDO) {
        for (lado = 0; lado < 2; lado++) {
            int a = acao_de(lado);
            if (a >= 0 && a != sAcaoVista[lado]) {
                sMatriz[lado][familia(a)]++;
            }
            sAcaoVista[lado] = a;
        }
    }
    if (!sRastroLuta) {
        sSeqVista = seq;
        return;
    }
    if (seq != sSeqVista && seq >= 0) {
        sprintf(s, "roteiro: seq %d vblank %u quadro %u", seq, gPortVBlanks, sQuadro);
        diz(s);
    }
    if (sSeqVista == BTL_SEQ_LUTANDO && seq != BTL_SEQ_LUTANDO) {
        diz_matriz();
        if (seq >= 0) {
            const BattleResult *r = &Battle_GetWork()->result;
            sprintf(s, "roteiro: resultado estado %d vencedor 0x%x razao 0x%x vida %d %d vblank %u quadro %u", seq,
                    (unsigned)r->winner, (unsigned)r->reason, barra_de(0, LUT_VIDA), barra_de(1, LUT_VIDA),
                    gPortVBlanks, sQuadro);
            diz(s);
        }
    }
    sSeqVista = seq;
}

/* F7: mudanças de forma, pedido e débito do recurso, sem escrever na luta.
   O custo é observado no quadro em que o estoque cai, sem confundir regeneração durante a animação. */
static void f7_quadro(void) {
    static int habilitado = -1, idAntes = -1, acaoAntes = -1, blastAntes = -1;
    int id, acao, blast;
    const unsigned char *c;
    char s[300];
    if (habilitado < 0) habilitado = getenv("BT3_F7") != NULL;
    if (!habilitado || (c = lutador(0)) == NULL) return;
    id = membro_de(0, 0); acao = acao_de(0); blast = membro_de(0, LUT_BLAST);
    if (id != idAntes || (acao != acaoAntes && acao >= 0xEC && acao <= 0xF0) ||
        (blastAntes >= 0 && blast < blastAntes)) {
        sprintf(s, "f7: membro id %d traje %d variante %d blast %d anterior %d acao 0x%x pedido %d custo %d classe %d vblank %u quadro %u",
                id, membro_de(0, 4), membro_de(0, 0x60), blast, blastAntes, (unsigned)acao,
                *(const int *)(c + 0x12D0), *(const int *)(c + 0x12D8), *(const int *)(c + 0x12DC), gPortVBlanks, sQuadro);
        diz(s);
    }
    idAntes = id; acaoAntes = acao; blastAntes = blast;
}

/* (F7, etapa 4) A seleção de times (TeamSel, include/menu/menu_e.h e menu_f.h), só lida, pelos deslocamentos, como os
   lutadores acima: o lado L em gTeamSel + 0x8E8 + 4L e a grade dele em + 0x9B0 + 4L; no lado, os cinco membros de 0x30
   bytes (col +0, row +4, color +0x18), o membro em escolha (cur, +0x12C), a contagem (+0x134), o personagem sob o
   cursor (chara, +0x138) e o passo (state, +0x13C); a célula (TsCell, 0x24 bytes): id +0, formCount +4, form[7] +8;
   o estágio sob o cursor da grade de estágios (TeamSelStage em +0x950, stage +0x3C). Fora da tela 40, -1. Campo 3
   (celula): `id` se a célula sob o cursor tem esse personagem, -1 se não; com `id` -2, o id da célula. */
extern unsigned char *gTeamSel;
#define TELA_TIME 40 /* o modo da TeamSel (TeamSel_Run) */
static int time_campo(int lado, int campo, int id) {
    const unsigned char *s, *m, *c;
    int cur, k, n;
    if (tela_atual() != TELA_TIME || gTeamSel == NULL) {
        return -1;
    }
    s = *(unsigned char *const *)(gTeamSel + 0x8E8 + lado * 4);
    if (s == NULL) {
        return -1;
    }
    cur = *(const int *)(s + 0x12C);
    switch (campo) {
    case 0:
        return *(const int *)(s + 0x138);
    case 1:
        return *(const int *)(s + 0x13C);
    case 4:
        return *(const int *)(s + 0x134);
    case 8:
        return *(const int *)(gTeamSel + 0x950 + 0x3C);
    case 9:
        return cur;
    }
    if (cur < 0 || cur >= 5) {
        return -1;
    }
    m = s + cur * 0x30;
    switch (campo) {
    case 2:
        return *(const int *)(m + 0x18);
    case 5:
        return *(const int *)(m + 4);
    case 6:
        return *(const int *)(m + 0);
    case 7:
        return *(const int *)(m + 0x14);
    }
    /* celula: a da linha e coluna do membro em escolha na grade do lado */
    c = *(unsigned char *const *)(gTeamSel + 0x9B0 + lado * 4);
    if (c == NULL) {
        return -1;
    }
    c += (*(const int *)(m + 4) * 7 + *(const int *)(m + 0)) * 0x24;
    if (id == -2) {
        return *(const int *)c; /* (para o rastro: o id da célula) */
    }
    if (*(const int *)c == id) {
        return id;
    }
    n = *(const int *)(c + 4);
    for (k = 0; k < n && k < 7; k++) {
        if (*(const int *)(c + 8 + k * 4) == id) {
            return id;
        }
    }
    return -1;
}

/* (F7, etapa 4) O elenco carregado na luta, com o passo "rastreia elenco": no começo de cada luta, os membros que ela
   montou (BattleSetup: personagem e traje de cada membro de cada lado), e uma linha por carga de personagem
   concluída em cada lado: os três arquivos do slot fixo do lado (BtlResWork em gBtlObjWork + 0x6B3EC,
   include/battle/btl_obj.h: fixed[2] em +0x2A0, 0x38 bytes cada, file[k].id em +k*0x10+8, number em +0x34; pending em
   +0x344) quando mudam, sem troca pendente, sem a carga em andamento (BATTLE_FLAG_LOAD_CHARA) e com o modelo igual ao
   da forma do lado (BattleSide.form: o que a carga pediu). Só lê. */
extern unsigned char *gBtlObjWork;
static int sRastroElenco;
static int sCargas[2]; /* cargas concluídas em cada lado desde o começo (o "perde apos N troca" as conta) */
static void elenco_quadro(void) {
    static int visto[2][3] = {{-1, -1, -1}, {-1, -1, -1}};
    static int naLuta;
    const unsigned char *res, *f;
    BattleWork *w;
    BattleSide *sd;
    int lado, k, j, modelo, ids[3];
    char s[400], *q;
    if (!sRastroElenco) {
        return;
    }
    if (tela_atual() != TELA_LUTA) {
        if (naLuta) {
            naLuta = 0;
            for (lado = 0; lado < 2; lado++) {
                visto[lado][0] = visto[lado][1] = visto[lado][2] = -1;
            }
        }
        return;
    }
    w = Battle_GetWork();
    if (!naLuta) {
        naLuta = 1;
        for (lado = 0; lado < 2; lado++) {
            sd = &w->setup.sides[lado];
            q = s + sprintf(s, "roteiro: elenco time lado %d membros %d:", lado, sd->memberCount);
            for (k = 0; k < sd->memberCount && k < 5; k++) {
                q += sprintf(q, " %d/%d/%d", sd->members[k].chara, sd->members[k].costume, sd->members[k].variant);
            }
            sprintf(q, " estagio %d dividida %d vblank %u quadro %u", w->setup.rule.stage, w->setup.rule.screenMode,
                    gPortVBlanks, sQuadro);
            diz(s);
        }
    }
    if (gBtlObjWork == NULL || (w->flags & BATTLE_FLAG_LOAD_CHARA)) {
        return;
    }
    res = gBtlObjWork + 0x6B3EC;
    if (*(const int *)(res + 0x344) >= 0) {
        return; /* uma troca de modelo ainda não confirmada */
    }
    for (lado = 0; lado < 2; lado++) {
        sd = &w->setup.sides[lado];
        for (k = 0; k < 2; k++) {
            f = res + 0x2A0 + k * 0x38;
            if (*(const int *)(f + 0x34) == sd->modelSlot) {
                break;
            }
        }
        if (k == 2) {
            continue;
        }
        for (j = 0; j < 3; j++) {
            ids[j] = *(const int *)(f + j * 0x10 + 8);
        }
        modelo = 0x590 + sd->form.chara * 10 + sd->form.costume + (sd->form.variant != 0 ? 4 : 0);
        if (ids[0] != modelo || (ids[0] == visto[lado][0] && ids[1] == visto[lado][1] && ids[2] == visto[lado][2])) {
            continue;
        }
        sprintf(s, "roteiro: elenco carga lado %d id %d traje %d variante %d modelo %d anim %d %d vblank %u quadro %u",
                lado, sd->form.chara, sd->form.costume, sd->form.variant, ids[0], ids[1], ids[2], gPortVBlanks, sQuadro);
        diz(s);
        sCargas[lado]++;
        for (j = 0; j < 3; j++) {
            visto[lado][j] = ids[j];
        }
    }
}

#ifndef PORT_X360
/* Débito exato observado na chamada do jogo; só a ligação sem janela usa este desvio. */
void __real_BtlMember_SubBlast(void *chr, int amount);
void __wrap_BtlMember_SubBlast(void *chr, int amount) {
    int antes = membro_de(0, LUT_BLAST);
    char s[200];
    __real_BtlMember_SubBlast(chr, amount);
    if (getenv("BT3_F7") != NULL && chr == (void *)lutador(0)) {
        sprintf(s, "f7: debito custo %d antes %d depois %d vblank %u quadro %u",
                amount, antes, membro_de(0, LUT_BLAST), gPortVBlanks, sQuadro);
        diz(s);
    }
}
#endif

/* BT3_TIME_RASTRO=1: a seleção de times (TeamSel, tela 40) no rastro a cada mudança, para escrever um roteiro sem ver a
   tela: por lado, o passo da escolha (TEAMSEL_ST_*), o membro em escolha (cursor), quantos o time já tem e o
   personagem sob o cursor. Só lê o estado (time_campo); sem a variável, nada. */
static void time_rastro(void) {
    static int antes[8] = {-9, -9, -9, -9, -9, -9, -9, -9};
    static int ligado = -1;
    int v[8], l, c;
    char s[220];
    if (ligado < 0) {
        ligado = getenv("BT3_TIME_RASTRO") != NULL;
    }
    if (!ligado || tela_atual() != TELA_TIME || gTeamSel == NULL) {
        return;
    }
    for (l = 0; l < 2; l++) {
        for (c = 0; c < 4; c++) {
            static const int campo[4] = {1, 9, 4, 0};
            v[l * 4 + c] = time_campo(l, campo[c], -1);
        }
    }
    if (memcmp(v, antes, sizeof(v)) == 0) {
        return;
    }
    memcpy(antes, v, sizeof(v));
    sprintf(s, "roteiro: time lado 0 estado %d cursor %d membros %d chara %d | lado 1 estado %d cursor %d membros %d "
            "chara %d vblank %u quadro %u", v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], gPortVBlanks, sQuadro);
    diz(s);
}

/* Os seletores reais, inclusive cancelamento e confirmação simultânea. */
static void f7_selecao(void) {
    static int antes[5] = {-1, -1, -1, -1, -1};
    int v[5];
    char s[220];
    if (getenv("BT3_DOIS") == NULL || tela_atual() != 39 || gCharSel == NULL ||
        gCharSel->side[0] == NULL || gCharSel->side[1] == NULL) return;
    v[0] = gCharSel->players;
    v[1] = gCharSel->side[0]->state; v[2] = gCharSel->side[1]->state;
    v[3] = gCharSel->side[0]->chara; v[4] = gCharSel->side[1]->chara;
    if (memcmp(v, antes, sizeof(v)) == 0) return;
    memcpy(antes, v, sizeof(v));
    sprintf(s, "roteiro: selecao jogadores %d estados %d %d personagens %d %d vblank %u quadro %u",
            v[0], v[1], v[2], v[3], v[4], gPortVBlanks, sQuadro);
    diz(s);
}

/* F7: instantâneo só de leitura para o backend falso, com os mesmos tipos das câmeras.
   Hash por valor de palavra, independente da ordem dos bytes. Nenhuma câmera é alterada pelo teste. */
int Roteiro_Cameras(unsigned *v) {
    int l, i;
    if (tela_atual() != TELA_LUTA || gBtlCam == NULL) {
        v[10] = sQuadro;
        return 0;
    }
    v[0] = (unsigned)seq_atual();
    v[1] = (unsigned)Battle_GetWork()->setup.rule.screenMode;
    for (l = 0; l < 2; l++) {
        const BtlCamView *c = &gBtlCam->views[l];
        unsigned h = 2166136261u, w;
        for (i = 0; i < 16; i++) {
            memcpy(&w, (const char *)&c->view.world2view + i * 4, 4);
            h = (h ^ w) * 16777619u;
        }
        v[2 + l * 4] = (unsigned)c->split;
        v[3 + l * 4] = h;
        v[4 + l * 4] = (unsigned)c->view.scissorX0;
        v[5 + l * 4] = (unsigned)c->view.scissorX1;
    }
    v[10] = sQuadro;
    return 1;
}

/* ------------------------------------------------------------------ o roteiro */

enum { P_ESPERA, P_QUADROS, P_APERTA, P_SEGURA, P_DESBLOQUEIA, P_MARCA, P_FIM, P_REPETE, P_VOLTA, P_CONFERE, P_TERMINA,
       P_FUNDE, P_DESEJO, P_RASTREIA, P_GIRA, P_MISSOES, P_RECEITA, P_JUNTOS, P_TODOS };
enum { C_NADA, C_TELA, C_MCFLOW, C_LUTA, C_ACAO, C_SEQ, C_PAUSA, C_DANO, C_KI, C_JANELA, C_FORMA, C_BLAST, C_TIME, C_PODER, C_SELECAO, C_ARENA };

typedef struct Passo {
    int tipo;
    int jogador;       /* 0 ou 1, selecionado na leitura por "jogador 1|2|3|4" */
    unsigned segundo;  /* P_JUNTOS: botões do jogador 2 no mesmo quadro */
    unsigned todos[4]; /* P_TODOS: os botões de cada um dos quatro controles, no mesmo quadro */
    unsigned botoes;    /* P_APERTA, P_SEGURA: os bits de pad360.c (1 = apertado) */
    int n;              /* P_QUADROS, P_SEGURA: quadros; P_APERTA: vezes (sem "ate") */
    int segura, solta;  /* P_APERTA: o ritmo de cada vez */
    int cond, valor;    /* P_ESPERA e P_APERTA com "ate": a condição e o valor; P_CONFERE: cond 0 som, 1 saga, 2 um
                           u8 e 3 um s32 do save (n: o deslocamento), 4 a luta (luta[]), e o valor esperado ou a saga;
                           P_TERMINA: valor 1 vence, 0 perde */
    int lado, ate;      /* (F5, etapa 3) C_ACAO: o lado e a faixa valor..ate; C_DANO e C_KI: o lado */
    int ref;            /* C_DANO: a vida do lado no começo do passo (-1: ainda sem luta) */
    int lx, ly;         /* (F5, etapa 9) P_GIRA: o analógico esquerdo, de -128 a 127 (0 no centro) */
    int luta[8];        /* P_CONFERE da luta: personagem e traje dos lados 0 e 1, estágio, modo, tempo, nível do COM */
    int max;            /* quadros até a falha (P_REPETE com "por": até o fim do bloco, sem falha) */
    int por;            /* P_REPETE: 1 quando o limite é "por N" (tempo fixo), e não "max N" */
    int par;            /* P_REPETE: o índice do P_VOLTA; P_VOLTA: o do P_REPETE; P_TERMINA "perde apos N": N */
    char onde[80];      /* arquivo:linha, para o log */
    char texto[80];     /* P_MARCA */
} Passo;

static Passo *sPassos;

/* (F7, etapa 2) as receitas de cartão avançado (receitas.c, só nas builds sem janela): "receita aplica [NOME]" e
   "receita confere antes|depois [NOME]"; sem NOME, o da BT3_RECEITA. A receita mora em ../receitas/NOME.txt a partir da
   pasta do roteiro. Passo->valor: 0 aplica, 1 confere antes, 2 confere depois; Passo->n: o índice da receita. */
#ifndef PORT_X360
int Receita_Ler(const char *caminho, char *erro, size_t tam);
int Receita_Aplica(int id, unsigned char *save, char *erro, size_t tam, void (*diz)(const char *));
int Receita_Confere(int id, const unsigned char *save, int so_antes, char *erro, size_t tam, void (*diz)(const char *));
#endif
static int sN, sCap;
static int sPasso, sT;          /* o passo atual e os quadros dele */
static int sAtivo = -1;         /* -1: ainda não lido */
static int sTela = 99999, sMcflow = -99999;
static int sSegura = 4, sSolta = 8, sMax = 6000;
static int sProf;               /* profundidade dos "inclui" */
static int sAbertos[8], sNAbertos; /* os "repete" ainda sem "volta", na leitura */
static struct { int passo, t, inicio; } sLaco[8]; /* os "repete" em andamento: o passo, quadros nele, quadro da volta */
static int sNLaco;
static int sCartaoVazio = 1;    /* sem o arquivo de dados do save no começo da rodada (P_DESBLOQUEIA) */
static int sJogadorLido, sJogadorQuadro;
static unsigned sBotoes[4];
static unsigned char sLx[4] = {0x80, 0x80, 0x80, 0x80}, sLy[4] = {0x80, 0x80, 0x80, 0x80}; /* (F5, etapa 9) o analógico esquerdo deste quadro (0x80 no centro) */

static const struct { const char *nome; unsigned bit; } kBotoes[] = {
    {"SELECT", 0x0001}, {"L3", 0x0002}, {"R3", 0x0004}, {"START", 0x0008}, {"CIMA", 0x0010}, {"DIREITA", 0x0020},
    {"BAIXO", 0x0040}, {"ESQUERDA", 0x0080}, {"L2", 0x0100}, {"R2", 0x0200}, {"L1", 0x0400}, {"R1", 0x0800},
    {"TRIANGULO", 0x1000}, {"CIRCULO", 0x2000}, {"X", 0x4000}, {"QUADRADO", 0x8000},
};

static int igual(const char *a, const char *b) { /* sem distinguir maiúsculas */
    while (*a != '\0' && *b != '\0') {
        char x = *a >= 'a' && *a <= 'z' ? (char)(*a - 32) : *a, y = *b >= 'a' && *b <= 'z' ? (char)(*b - 32) : *b;
        if (x != y) {
            return 0;
        }
        a++;
        b++;
    }
    return *a == *b;
}

static void erro_linha(const char *onde, const char *msg, const char *palavra) {
    char s[300];
    sprintf(s, "%s: %s%s%s", onde, msg, palavra != NULL ? ": " : "", palavra != NULL ? palavra : "");
    falha(s);
}

static int numero(const char *onde, const char *p) {
    char *fim;
    long v;
    if (p == NULL) {
        erro_linha(onde, "falta um número", NULL);
    }
    v = strtol(p, &fim, 0);
    if (fim == p || *fim != '\0') {
        erro_linha(onde, "número inválido", p);
    }
    return (int)v;
}

/* "X", "START+X" */
static unsigned botoes(const char *onde, const char *p) {
    unsigned b = 0;
    char nome[32];
    while (p != NULL && *p != '\0') {
        const char *mais = strchr(p, '+');
        size_t n = mais != NULL ? (size_t)(mais - p) : strlen(p);
        unsigned k, achou = 0;
        if (n == 0 || n >= sizeof(nome)) {
            erro_linha(onde, "botão inválido", p);
        }
        memcpy(nome, p, n);
        nome[n] = '\0';
        for (k = 0; k < sizeof(kBotoes) / sizeof(kBotoes[0]); k++) {
            if (igual(nome, kBotoes[k].nome)) {
                achou = kBotoes[k].bit;
            }
        }
        if (!achou) {
            erro_linha(onde, "botão desconhecido", nome);
        }
        b |= achou;
        p = mais != NULL ? mais + 1 : NULL;
    }
    return b;
}

/* a condição em pal[i..]: "tela N" | "mcflow N" | "luta"; depois, opcional, "max N". Devolve o índice seguinte. */
static int condicao(Passo *p, char **pal, int n, int i) {
    if (i < n && igual(pal[i], "tela")) {
        p->cond = C_TELA;
        p->valor = numero(p->onde, i + 1 < n ? pal[i + 1] : NULL);
        i += 2;
    } else if (i < n && igual(pal[i], "mcflow")) {
        p->cond = C_MCFLOW;
        p->valor = numero(p->onde, i + 1 < n ? pal[i + 1] : NULL);
        i += 2;
    } else if (i < n && igual(pal[i], "luta")) {
        p->cond = C_LUTA;
        i += 1;
    } else if (i < n && igual(pal[i], "acao")) {
        /* (F5, etapa 3) acao L A[-B]: a ação atual do lutador do lado L (0 o jogador) é A, ou está entre A e B */
        char *traco;
        p->cond = C_ACAO;
        p->lado = numero(p->onde, i + 1 < n ? pal[i + 1] : NULL);
        if (i + 2 >= n) {
            erro_linha(p->onde, "acao L A[-B]", NULL);
        }
        traco = strchr(pal[i + 2], '-');
        if (traco != NULL) {
            *traco = '\0';
            p->ate = numero(p->onde, traco + 1);
        }
        p->valor = numero(p->onde, pal[i + 2]);
        if (traco == NULL) {
            p->ate = p->valor;
        }
        if (p->lado < 0 || p->lado > 9 || p->valor < 0 || p->ate < p->valor || p->ate >= 0x13C) {
            erro_linha(p->onde, "acao L A[-B]: ator de 0 a 9, ações de 0 a 0x13B", NULL);
        }
        i += 3;
    } else if (i < n && igual(pal[i], "seq")) { /* seq N: o estado da sequência da luta (btl_seq.h) */
        p->cond = C_SEQ;
        p->valor = numero(p->onde, i + 1 < n ? pal[i + 1] : NULL);
        i += 2;
    } else if (i < n && igual(pal[i], "pausa")) { /* pausa 1|0: o menu de pausa da luta aberto ou fechado */
        p->cond = C_PAUSA;
        p->valor = numero(p->onde, i + 1 < n ? pal[i + 1] : NULL) != 0;
        i += 2;
    } else if (i < n && igual(pal[i], "dano")) { /* dano L: o lado L perdeu vida desde o começo do passo */
        p->cond = C_DANO;
        p->lado = numero(p->onde, i + 1 < n ? pal[i + 1] : NULL);
        p->ref = -1;
        i += 2;
    } else if (i < n && igual(pal[i], "janela")) {
        /* janela N: a janela contínua de combate da medida de tempo (passos.c: o estado 3 sem pausa) tem N passos */
        p->cond = C_JANELA;
        p->valor = numero(p->onde, i + 1 < n ? pal[i + 1] : NULL);
        i += 2;
    } else if (i < n && (igual(pal[i], "forma") || igual(pal[i], "blast"))) {
        p->cond = igual(pal[i], "forma") ? C_FORMA : C_BLAST;
        p->lado = numero(p->onde, i + 1 < n ? pal[i + 1] : NULL);
        p->valor = numero(p->onde, i + 2 < n ? pal[i + 2] : NULL);
        if (p->lado < 0 || p->lado > 1 || p->valor < 0) erro_linha(p->onde, "forma/blast L N: lado 0 ou 1, N >= 0", NULL);
        i += 3;
    } else if (i < n && igual(pal[i], "poder")) {
        /* poder L N: o poder máximo (a barra do Sparking!, até 30000) do lado L chegou a N */
        p->cond = C_PODER;
        p->lado = numero(p->onde, i + 1 < n ? pal[i + 1] : NULL);
        p->valor = numero(p->onde, i + 2 < n ? pal[i + 2] : NULL);
        if (p->lado < 0 || p->lado > 1 || p->valor < 0) erro_linha(p->onde, "poder L N: lado 0 ou 1, N >= 0", NULL);
        i += 3;
    } else if (i < n && igual(pal[i], "time")) {
        /* (F7, etapa 4) time L CAMPO N: a seleção de times (TeamSel) do lado L; CAMPO chara (o personagem sob o
           cursor), estado (o passo da escolha, TEAMSEL_ST_*), cor (o traje no membro em escolha), celula (a célula sob
           o cursor tem o personagem N, como célula ou como forma), membros (quantos o time já tem), linha e coluna (o
           cursor na grade), placa (o conjunto de itens), estagio (o estágio sob o cursor da grade de estágios, o
           mesmo nos dois lados) ou cursor (o membro em escolha; 5 a placa de time completo) */
        static const char *const campos[] = {"chara", "estado", "cor", "celula", "membros", "linha", "coluna",
                                            "placa", "estagio", "cursor"};
        int k;
        p->cond = C_TIME;
        p->lado = numero(p->onde, i + 1 < n ? pal[i + 1] : NULL);
        p->ate = -1;
        for (k = 0; k < 10 && i + 2 < n; k++) {
            if (igual(pal[i + 2], campos[k])) {
                p->ate = k;
            }
        }
        p->valor = numero(p->onde, i + 3 < n ? pal[i + 3] : NULL);
        if (p->lado < 0 || p->lado > 1 || p->ate < 0 || p->valor < -1) {
            erro_linha(p->onde, "time L chara|estado|cor|celula|membros|linha|coluna|placa|estagio|cursor N: lado 0 "
                       "ou 1", NULL);
        }
        i += 4;
    } else if (i < n && igual(pal[i], "selecao")) {
        /* selecao L N: na seleção de personagens do Duelo (tela 39), o personagem sob o cursor do lado L (0 ou 1) é N
           (o id do jogo, o mesmo do "personagens" do rastro com BT3_DOIS=1 e do "confere luta"): para achar um
           personagem pela grade sem contar as células */
        p->cond = C_SELECAO;
        p->lado = numero(p->onde, i + 1 < n ? pal[i + 1] : NULL);
        p->valor = numero(p->onde, i + 2 < n ? pal[i + 2] : NULL);
        if (p->lado < 0 || p->lado > 1 || p->valor < 0) erro_linha(p->onde, "selecao L N: lado 0 ou 1, N >= 0", NULL);
        i += 3;
    } else if (i < n && igual(pal[i], "arena")) {
        /* arena N: na seleção de personagens do Duelo (tela 39), o estágio sob o cursor da grade de estágios é N (o id
           do jogo, o mesmo do "estagio" do rastro da linha de resultado): para parar o cursor num estágio sem contar
           as células */
        p->cond = C_ARENA;
        p->valor = numero(p->onde, i + 1 < n ? pal[i + 1] : NULL);
        if (p->valor < 0) erro_linha(p->onde, "arena N: N >= 0 (o id do estágio)", NULL);
        i += 2;
    } else if (i < n && igual(pal[i], "ki")) { /* ki L N: o ki do lado L chegou a N (100000 a barra cheia) */
        p->cond = C_KI;
        p->lado = numero(p->onde, i + 1 < n ? pal[i + 1] : NULL);
        p->valor = numero(p->onde, i + 2 < n ? pal[i + 2] : NULL);
        i += 3;
    } else {
        erro_linha(p->onde, "condição esperada (tela N, mcflow N, arena N, luta, acao L A[-B], seq N, pausa N, dano L, ki L N ou "
                   "janela N)",
                   i < n ? pal[i] : NULL);
    }
    if ((p->cond == C_DANO || p->cond == C_KI) && (p->lado < 0 || p->lado > 9)) {
        erro_linha(p->onde, "lado de 0 a 9 (só 0 e 1 fora do Tag Team)", NULL);
    }
    p->max = sMax;
    if (i < n && igual(pal[i], "max")) {
        p->max = numero(p->onde, i + 1 < n ? pal[i + 1] : NULL);
        i += 2;
    } else if (i < n && igual(pal[i], "por")) {
        /* repete ate COND por N: o bloco roda até a condição ou até N quadros, o que vier primeiro, e os dois são o
           fim normal do bloco (com "max", N quadros sem a condição é falha). É o tempo fixo das lutas dos roteiros de
           console: a luta pode acabar antes (KO), e então o bloco para sem apertar mais nada. */
        if (p->tipo != P_REPETE) {
            erro_linha(p->onde, "\"por\" só no repete", NULL);
        }
        p->max = numero(p->onde, i + 1 < n ? pal[i + 1] : NULL);
        p->por = 1;
        i += 2;
    }
    return i;
}

static Passo *novo(const char *onde, int tipo) {
    Passo *p;
    if (sN == sCap) {
        sCap = sCap ? sCap * 2 : 64;
        sPassos = (Passo *)realloc(sPassos, (size_t)sCap * sizeof(Passo));
    }
    p = &sPassos[sN++];
    memset(p, 0, sizeof(*p));
    p->tipo = tipo;
    p->jogador = sJogadorLido;
    strncpy(p->onde, onde, sizeof(p->onde) - 1);
    return p;
}

static void ler(const char *caminho);

/* o nome do arquivo sem a pasta: depois da última "/" ou "\" (o 360 usa as duas) */
static const char *sem_pasta(const char *caminho) {
    const char *a = strrchr(caminho, '/'), *b = strrchr(caminho, '\\');
    if (b != NULL && (a == NULL || b > a)) {
        a = b;
    }
    return a != NULL ? a + 1 : caminho;
}

/* uma linha já sem o comentário, em palavras */
static void linha(const char *caminho, const char *onde, char **pal, int n) {
    Passo *p;
    int i;
    if (n == 0) {
        return;
    }
    if (igual(pal[0], "jogador")) {
        if (n != 2) erro_linha(onde, "jogador 1|2|3|4", NULL);
        sJogadorLido = numero(onde, pal[1]) - 1;
        if (sJogadorLido < 0 || sJogadorLido > 3) erro_linha(onde, "jogador 1|2|3|4", NULL);
        return;
    }
    if (igual(pal[0], "inclui")) {
        /* relativo à pasta do arquivo que inclui */
        char outro[300];
        size_t k = (size_t)(sem_pasta(caminho) - caminho);
        if (n != 2 || k + strlen(pal[1]) >= sizeof(outro)) {
            erro_linha(onde, "inclui ARQUIVO", NULL);
        }
        memcpy(outro, caminho, k);
        strcpy(outro + k, pal[1]);
        ler(outro);
        return;
    }
    if (igual(pal[0], "ritmo")) { /* ritmo SEGURA SOLTA: quadros apertado e solto de cada "aperta" seguinte */
        if (n != 3) {
            erro_linha(onde, "ritmo SEGURA SOLTA", NULL);
        }
        sSegura = numero(onde, pal[1]);
        sSolta = numero(onde, pal[2]);
        if (sSegura < 1 || sSolta < 1) {
            erro_linha(onde, "ritmo com zero", NULL);
        }
        return;
    }
    if (igual(pal[0], "espera")) { /* espera tela N | mcflow N | luta [max Q] */
        p = novo(onde, P_ESPERA);
        i = condicao(p, pal, n, 1);
    } else if (igual(pal[0], "quadros")) { /* quadros N: o controle parado */
        p = novo(onde, P_QUADROS);
        p->n = numero(onde, n > 1 ? pal[1] : NULL);
        i = 2;
    } else if (igual(pal[0], "aperta")) { /* aperta B[+B] [N] | aperta B ate COND [max Q] */
        p = novo(onde, P_APERTA);
        p->botoes = botoes(onde, n > 1 ? pal[1] : NULL);
        p->segura = sSegura;
        p->solta = sSolta;
        p->n = 1;
        i = 2;
        if (i < n && igual(pal[i], "ate")) {
            i = condicao(p, pal, n, i + 1);
        } else if (i < n) {
            p->n = numero(onde, pal[i++]);
        }
    } else if (igual(pal[0], "segura")) { /* segura B[+B] N: apertado N quadros, sem soltar no fim */
        p = novo(onde, P_SEGURA);
        p->botoes = botoes(onde, n > 1 ? pal[1] : NULL);
        p->n = numero(onde, n > 2 ? pal[2] : NULL);
        i = 3;
    } else if (igual(pal[0], "juntos")) {
        if (n != 4) erro_linha(onde, "juntos B1 B2 N (0 para neutro)", NULL);
        p = novo(onde, P_JUNTOS);
        p->botoes = igual(pal[1], "0") ? 0 : botoes(onde, pal[1]);
        p->segundo = igual(pal[2], "0") ? 0 : botoes(onde, pal[2]);
        p->n = numero(onde, pal[3]);
        if (p->n < 1) erro_linha(onde, "juntos: N pelo menos 1", NULL);
        i = 4;
    } else if (igual(pal[0], "todos")) {
        /* todos B1 B2 B3 B4 N: os quatro controles ao mesmo tempo, cada um com os seus botões (0 para neutro), por N
           quadros. É o que faz as lutas de quatro jogadores humanos andarem juntas; os outros passos movem um
           controle por vez (o "jogador") e deixam os demais no que estavam. */
        int k;
        if (n != 6) erro_linha(onde, "todos B1 B2 B3 B4 N (0 para neutro)", NULL);
        p = novo(onde, P_TODOS);
        for (k = 0; k < 4; k++) {
            p->todos[k] = igual(pal[1 + k], "0") ? 0 : botoes(onde, pal[1 + k]);
        }
        p->n = numero(onde, pal[5]);
        if (p->n < 1) erro_linha(onde, "todos: N pelo menos 1", NULL);
        i = 6;
    } else if (igual(pal[0], "gira")) { /* (F5, etapa 9) gira LX LY N: o analógico esquerdo em (LX, LY), N quadros */
        p = novo(onde, P_GIRA);
        if (n != 4) {
            erro_linha(onde, "gira LX LY N", NULL);
        }
        p->lx = numero(onde, pal[1]);
        p->ly = numero(onde, pal[2]);
        p->n = numero(onde, pal[3]);
        if (p->lx < -128 || p->lx > 127 || p->ly < -128 || p->ly > 127 || p->n < 1) {
            erro_linha(onde, "gira LX LY N: LX e LY de -128 a 127, N pelo menos 1", NULL);
        }
        i = 4;
    } else if (igual(pal[0], "libera")) {
        if (n != 2 || !igual(pal[1], "desejo")) {
            erro_linha(onde, "libera desejo", NULL);
        }
        p = novo(onde, P_DESEJO);
        i = 2;
    } else if (igual(pal[0], "rastreia")) { /* (F5, etapa 3) rastreia luta: a luta no rastro (sRastroLuta) */
        /* (F7, etapa 4) rastreia elenco: as cargas de personagem da luta no rastro (sRastroElenco) */
        if (n != 2 || !(igual(pal[1], "luta") || igual(pal[1], "elenco") || igual(pal[1], "camera"))) {
            erro_linha(onde, "rastreia luta|elenco|camera", NULL);
        }
        p = novo(onde, P_RASTREIA);
        p->valor = igual(pal[1], "elenco") ? 1 : igual(pal[1], "camera") ? 2 : 0;
        i = 2;
    } else if (igual(pal[0], "prepara") && n == 3 && igual(pal[1], "missoes")) {
        p = novo(onde, P_MISSOES);
        p->n = numero(onde, pal[2]);
        if (p->n != 29) erro_linha(onde, "prepara missoes 29: receita fechada da F7", NULL);
        i = 3;
    } else if (igual(pal[0], "confere") && n > 1 && igual(pal[1], "equipe")) {
        if(n!=5)erro_linha(onde,"confere equipe VISTAS LUTADORES HUMANOS",NULL);
        p=novo(onde,P_CONFERE);p->cond=7;
        p->luta[0]=numero(onde,pal[2]);p->luta[1]=numero(onde,pal[3]);p->luta[2]=numero(onde,pal[4]);
        if(p->luta[0]<1 || p->luta[0]>4 || p->luta[1]<2 || p->luta[1]>10 || p->luta[2]<1 || p->luta[2]>4)
            erro_linha(onde,"equipe: vistas/humanos de 1 a 4, lutadores de 2 a 10",NULL);
        i=5; /* (sem isto o i ficava como estava na pilha: na PPC passava de n e o roteiro parava em "palavra a mais") */
    } else if (igual(pal[0], "confere") && n > 1 && igual(pal[1], "dividido")) {
        if (n != 3) erro_linha(onde, "confere dividido 0|1", NULL);
        p = novo(onde, P_CONFERE);
        p->cond = 6;
        p->valor = numero(onde, pal[2]);
        if (p->valor != 0 && p->valor != 1) erro_linha(onde, "confere dividido 0|1", NULL);
        i = 3;
    } else if (igual(pal[0], "confere") && n > 1 && igual(pal[1], "membro")) {
        int k;
        if (n != 8) erro_linha(onde, "confere membro L ID TRAJE VARIANTE BLAST_MIN BLAST_MAX", NULL);
        p = novo(onde, P_CONFERE);
        p->cond = 5;
        for (k = 0; k < 6; k++) p->luta[k] = numero(onde, pal[k + 2]);
        if (p->luta[0] < 0 || p->luta[0] > 1 || p->luta[4] < 0 || p->luta[5] < p->luta[4])
            erro_linha(onde, "confere membro: lado/faixa de Blast inválidos", NULL);
        i = 8;
    } else if (igual(pal[0], "receita")) {
#ifdef PORT_X360
        erro_linha(onde, "receita: só nas builds sem janela (código de teste da F7)", NULL);
#else
        char arq[400], erro[300];
        const char *nome;
        size_t k = (size_t)(sem_pasta(caminho) - caminho);
        int mod = n >= 2 && igual(pal[1], "aplica") ? 0 : n >= 3 && igual(pal[1], "confere") && igual(pal[2], "antes") ? 1 :
                  n >= 3 && igual(pal[1], "confere") && igual(pal[2], "depois") ? 2 : -1;
        i = mod == 0 ? 2 : 3;
        if (mod < 0 || n > i + 1) erro_linha(onde, "receita aplica [NOME] | receita confere antes|depois [NOME]", NULL);
        nome = n > i ? pal[i] : getenv("BT3_RECEITA");
        if (nome == NULL || nome[0] == '\0' || strchr(nome, '/') != NULL || k + strlen(nome) + 20 >= sizeof(arq))
            erro_linha(onde, "receita sem NOME (nem BT3_RECEITA) ou nome inválido", nome);
        memcpy(arq, caminho, k);
        sprintf(arq + k, "../receitas/%s.txt", nome);
        p = novo(onde, P_RECEITA);
        p->valor = mod;
        p->n = Receita_Ler(arq, erro, sizeof(erro));
        if (p->n < 0) erro_linha(onde, "receita inválida", erro);
        i = n;
#endif
    } else if (igual(pal[0], "desbloqueia")) {
        p = novo(onde, P_DESBLOQUEIA);
        i = 1;
    } else if (igual(pal[0], "confere") && n > 2 && igual(pal[1], "save")) {
        /* confere save u8|s32 DESL N: um campo do save em memória (gSaveData, include/sys/save.h), pelo deslocamento:
           o que um modo grava no fim (a missão cumprida, os adversários vencidos), conferido no quadro do passo */
        p = novo(onde, P_CONFERE);
        if (n != 5 || !(igual(pal[2], "u8") || igual(pal[2], "s32"))) {
            erro_linha(onde, "confere save u8|s32 DESL N", NULL);
        }
        p->cond = igual(pal[2], "u8") ? 2 : 3;
        p->n = numero(onde, pal[3]);
        if (p->n < 0 || p->n + (p->cond == 2 ? 1 : 4) > (int)sizeof(SaveData) || (p->cond == 3 && p->n % 4 != 0)) {
            erro_linha(onde, "confere save: deslocamento fora do SaveData (ou s32 desalinhado)", pal[3]);
        }
        p->valor = numero(onde, pal[4]);
        i = 5;
    } else if (igual(pal[0], "confere") && n > 1 && igual(pal[1], "luta")) {
        /* (F5, etapa 3) confere luta C0 T0 C1 T1 ESTAGIO MODO TEMPO NIVEL: a luta que o jogo montou (BattleSetup,
           include/battle/battle.h), com ela andando: personagem e traje do membro 0 de cada lado (variante 0), o
           estágio de início e o atual, o modo (BattleRule.mode), o tempo (índice de gBattleTimeLimitTbl) e o nível do
           COM no lado 1 (BattleMember.cpuLevel). Com as opções e a dificuldade padrão o duelo dá tempo 4 e nível 13
           (Save_ResetRules: rule[0] = 3, rule[1] = 2; CharSel_Run) */
        int k;
        p = novo(onde, P_CONFERE);
        p->cond = 4;
        if (n != 10) {
            erro_linha(onde, "confere luta C0 T0 C1 T1 ESTAGIO MODO TEMPO NIVEL", NULL);
        }
        for (k = 0; k < 8; k++) {
            p->luta[k] = numero(onde, pal[2 + k]);
        }
        i = 10;
    } else if (igual(pal[0], "confere")) { /* confere som N | confere saga N: o save em memória (gSaveData) */
        /* (F7, etapa 4) confere voz N: o conjunto de vozes da luta (SAVE_FLAG_VOICE, gSaveData->flags +0x1608 bit 0;
           1 o do New Game, com os bancos 0xC7B + id, 0 a outra voz das Opções, 0xBDA + id) */
        if (n < 2 || !(igual(pal[1], "som") || igual(pal[1], "saga") || igual(pal[1], "voz"))) {
            erro_linha(onde, "confere som N | confere saga N | confere voz N", n > 1 ? pal[1] : NULL);
        }
        p = novo(onde, P_CONFERE);
        p->cond = igual(pal[1], "voz") ? 8 : igual(pal[1], "saga"); /* 0: som, 1: saga, 8: voz (6 é o dividido, 7 a equipe) */
        p->valor = numero(onde, n > 2 ? pal[2] : NULL);
        if (p->cond && (p->valor < 0 || p->valor >= 8)) {
            erro_linha(onde, "confere saga N: N de 0 a 7", pal[2]);
        }
        i = 3;
    } else if (igual(pal[0], "termina")) { /* termina luta [vence|perde [apos N]] [max Q]: o resultado pelo jogo */
        if (n < 2 || !igual(pal[1], "luta")) {
            erro_linha(onde, "termina luta [vence|perde [apos N]] [max Q]", n > 1 ? pal[1] : NULL);
        }
        p = novo(onde, P_TERMINA);
        p->valor = 1;
        p->max = sMax;
        i = 2;
        if (i < n && (igual(pal[i], "vence") || igual(pal[i], "perde"))) {
            p->valor = igual(pal[i], "vence");
            i++;
            /* perde apos N: derruba antes N adversários (os que entram um depois do outro, como na Sobrevivência) e só
               então o lutador do jogador */
            if (!p->valor && i < n && igual(pal[i], "apos")) {
                p->par = numero(onde, i + 1 < n ? pal[i + 1] : NULL);
                if (p->par < 1) {
                    erro_linha(onde, "perde apos N: N de 1 em diante", pal[i + 1]);
                }
                i += 2;
                /* (F7, etapa 4) perde apos N troca: o lado 0 só cai depois de o lado 1 carregar os N membros que entram
                   (o "rastreia elenco" conta as cargas concluídas). Sem isso, o golpe no lado 0 sai dois quadros depois
                   do N-ésimo KO, e a troca do lado 1 nunca acontece (a recarga do slot fixo é uma por vez) */
                if (i < n && igual(pal[i], "troca")) {
                    p->ate = 1;
                    i++;
                }
            }
        }
        if (i < n && igual(pal[i], "max")) {
            p->max = numero(onde, i + 1 < n ? pal[i + 1] : NULL);
            i += 2;
        }
    } else if (igual(pal[0], "funde")) { /* funde discos: o Disc Fusion sem trocar de disco (só para os roteiros) */
        if (n != 2 || !igual(pal[1], "discos")) {
            erro_linha(onde, "funde discos", NULL);
        }
        p = novo(onde, P_FUNDE);
        i = 2;
    } else if (igual(pal[0], "marca")) { /* marca TEXTO: uma linha no rastro */
        p = novo(onde, P_MARCA);
        for (i = 1; i < n; i++) {
            if (strlen(p->texto) + strlen(pal[i]) + 2 < sizeof(p->texto)) {
                if (i > 1) {
                    strcat(p->texto, " ");
                }
                strcat(p->texto, pal[i]);
            }
        }
    } else if (igual(pal[0], "repete")) { /* repete ate COND [max Q] ... volta: o bloco até a condição */
        if (n < 2 || !igual(pal[1], "ate") || sNAbertos == 8) {
            erro_linha(onde, "repete ate COND [max Q | por N]", NULL);
        }
        p = novo(onde, P_REPETE);
        i = condicao(p, pal, n, 2);
        sAbertos[sNAbertos++] = sN - 1;
    } else if (igual(pal[0], "volta")) {
        if (sNAbertos == 0) {
            erro_linha(onde, "volta sem repete", NULL);
        }
        p = novo(onde, P_VOLTA);
        p->par = sAbertos[--sNAbertos];
        sPassos[p->par].par = sN - 1;
        i = 1;
    } else if (igual(pal[0], "fim") || igual(pal[0], "sai")) {
        /* "sai" (roteiros de console de ponta a ponta): como o "fim", mas no 360 também encerra o jogo pela saída
           normal (Port_Sair), que grava a linha de memória do pico e fecha o diário e as capturas; o "fim" do 360
           só solta o controle. Sem janela os dois são o exit(0). */
        p = novo(onde, P_FIM);
        p->valor = igual(pal[0], "sai");
        i = 1;
    } else {
        erro_linha(onde, "passo desconhecido", pal[0]);
        return;
    }
    if (i < n) {
        erro_linha(onde, "palavra a mais", pal[i]);
    }
}

static void ler(const char *caminho) {
    FILE *fp;
    char buf[300], onde[80], *pal[16];
    const char *base;
    int num = 0;
    if (++sProf > 8) {
        falha("inclui demais (laço?)");
    }
    fp = fopen(caminho, "r");
    if (fp == NULL) {
        sprintf(buf, "não abre %.200s", caminho);
        falha(buf);
    }
    base = sem_pasta(caminho);
    while (fgets(buf, sizeof(buf), fp) != NULL) {
        char *c = strchr(buf, '#'), *s = buf;
        int n = 0;
        num++;
        if (c != NULL) {
            *c = '\0';
        }
        for (;;) {
            while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') {
                *s++ = '\0';
            }
            if (*s == '\0' || n == 16) {
                break;
            }
            pal[n++] = s;
            while (*s != '\0' && *s != ' ' && *s != '\t' && *s != '\r' && *s != '\n') {
                s++;
            }
        }
        sprintf(onde, "%.60s:%d", base, num);
        linha(caminho, onde, pal, n);
    }
    fclose(fp);
    sProf--;
}

static void iniciar(void) {
    const char *caminho = getenv("BT3_ROTEIRO");
    char s[300];
    sAtivo = caminho != NULL && caminho[0] != '\0';
    if (!sAtivo) {
        return;
    }
    {
        /* o cartão no começo da rodada: o arquivo de dados do save (ou o .new de uma gravação interrompida) na pasta
           de saves, onde port/src/plat_mc.c o põe (host_path: BT3_SAVES, ou "saves", + "/card1/" + o caminho do
           jogo); no 360 o BT3_SAVES é game:\saves (posix360.c) */
        const char *raiz = getenv("BT3_SAVES") != NULL ? getenv("BT3_SAVES") : "saves";
        char dados[400];
        FILE *fp;
        int k;
        for (k = 0; k < 2 && sCartaoVazio; k++) {
            sprintf(dados, "%.300s/card1/BASLUS-21678DBZT3/BASLUS-21678DBZT3%s", raiz, k ? ".new" : "");
            fp = fopen(dados, "rb");
            if (fp != NULL) {
                fclose(fp);
                sCartaoVazio = 0;
            }
        }
    }
    ler(caminho);
    if (sNAbertos != 0) {
        sprintf(s, "%s: repete sem volta", sPassos[sAbertos[0]].onde);
        falha(s);
    }
    sprintf(s, "roteiro: %.200s, %d passos", caminho, sN);
    diz(s);
}

int Roteiro_Ativo(void) {
    if (sAtivo < 0) {
        iniciar();
    }
    return sAtivo;
}

static int cumprida(Passo *p) {
    int a;
    switch (p->cond) {
    case C_TELA:
        return tela_atual() == p->valor;
    case C_MCFLOW:
        return mcflow_atual() == p->valor;
    case C_LUTA:
        return tela_atual() == TELA_LUTA;
    case C_ACAO:
        a = acao_de(p->lado);
        return a >= p->valor && a <= p->ate;
    case C_SEQ:
        return seq_atual() == p->valor;
    case C_PAUSA:
        return pausa_atual() == p->valor;
    case C_DANO:
        /* a vida no começo do passo (ou no primeiro quadro dele com a luta andando) */
        a = barra_de(p->lado, LUT_VIDA);
        if (p->ref < 0) {
            p->ref = a;
            return 0;
        }
        return a >= 0 && a < p->ref;
    case C_FORMA:
        return membro_de(p->lado, 0) == p->valor;
    case C_BLAST:
        return membro_de(p->lado, LUT_BLAST) >= p->valor;
    case C_PODER:
        return membro_de(p->lado, LUT_PODER) >= p->valor;
    case C_KI:
        a = barra_de(p->lado, LUT_KI);
        return a >= p->valor;
    case C_JANELA:
        return Passos_NaJanela() >= (unsigned)p->valor;
    case C_TIME:
        return time_campo(p->lado, p->ate, p->valor) == p->valor;
    case C_SELECAO:
        return tela_atual() == 39 && gCharSel != NULL && gCharSel->side[p->lado] != NULL &&
               gCharSel->side[p->lado]->chara == p->valor;
    case C_ARENA:
        return arena_atual() == p->valor;
    }
    return 0;
}

/* o começo de um passo com condição (uma espera, um "aperta ate", um "repete ate"): a referência do "dano" */
static void prepara(Passo *p) {
    if (p->cond == C_DANO) {
        p->ref = barra_de(p->lado, LUT_VIDA);
    }
}

static void cond_texto(const Passo *p, char *s) {
    if (p->cond == C_TELA) {
        sprintf(s, "tela %d", p->valor);
    } else if (p->cond == C_MCFLOW) {
        sprintf(s, "mcflow %d", p->valor);
    } else if (p->cond == C_ACAO) {
        /* (a ação alcançada vai no rastro: a faixa pedida e a que o jogo deu) */
        sprintf(s, "acao %d 0x%x-0x%x (0x%x)", p->lado, (unsigned)p->valor, (unsigned)p->ate, (unsigned)acao_de(p->lado));
    } else if (p->cond == C_SEQ) {
        sprintf(s, "seq %d", p->valor);
    } else if (p->cond == C_PAUSA) {
        sprintf(s, "pausa %d", p->valor);
    } else if (p->cond == C_DANO) {
        sprintf(s, "dano %d (vida %d de %d)", p->lado, barra_de(p->lado, LUT_VIDA), p->ref);
    } else if (p->cond == C_FORMA || p->cond == C_BLAST) {
        sprintf(s, "%s %d %d (%d)", p->cond == C_FORMA ? "forma" : "blast", p->lado, p->valor,
                membro_de(p->lado, p->cond == C_FORMA ? 0 : LUT_BLAST));
    } else if (p->cond == C_PODER) {
        sprintf(s, "poder %d %d (%d)", p->lado, p->valor, membro_de(p->lado, LUT_PODER));
    } else if (p->cond == C_KI) {
        sprintf(s, "ki %d %d (%d)", p->lado, p->valor, barra_de(p->lado, LUT_KI));
    } else if (p->cond == C_JANELA) {
        sprintf(s, "janela %d", p->valor);
    } else if (p->cond == C_SELECAO) {
        sprintf(s, "selecao %d %d (%d)", p->lado, p->valor,
                tela_atual() == 39 && gCharSel != NULL && gCharSel->side[p->lado] != NULL ?
                gCharSel->side[p->lado]->chara : -1);
    } else if (p->cond == C_ARENA) {
        sprintf(s, "arena %d (%d)", p->valor, arena_atual());
    } else if (p->cond == C_TIME) {
        static const char *const campos[] = {"chara", "estado", "cor", "celula", "membros", "linha", "coluna",
                                            "placa", "estagio", "cursor"};
        sprintf(s, "time %d %s %d (%d)", p->lado, campos[p->ate], p->valor, time_campo(p->lado, p->ate, -2));
    } else {
        strcpy(s, "luta");
    }
}

static void proximo(void) {
    sPasso++;
    sT = 0;
}

/* um quadro do roteiro passou: conta nos "repete" em andamento */
static unsigned consome(unsigned b) {
    int k;
    sBotoes[sJogadorQuadro] = b;
    for (k = 0; k < sNLaco; k++) {
        sLaco[k].t++;
    }
    return b;
}

static void ok(const Passo *p) {
    char s[200], c[80];
    cond_texto(p, c);
    sprintf(s, "roteiro: %s ok %s vblank %u quadro %u", p->onde, c, gPortVBlanks, sQuadro);
    diz(s);
}

static void esgotou(const Passo *p) {
    char s[300], c[80], t[16];
    cond_texto(p, c);
    nome_tela(tela_atual(), t);
    sprintf(s, "%s: %d quadros sem %s (tela %s, mcflow %d, vblank %u)", p->onde, p->max, c, t, mcflow_atual(),
            gPortVBlanks);
    falha(s);
}

/* os passos que mudam o estado do jogo (desbloqueia, termina luta): só com BT3_DESBLOQUEIO=1 e com o cartão vazio no
   começo da rodada, para nunca irem a um save de verdade */
static void so_teste(const Passo *p, const char *nome) {
    char s[300];
    if (getenv("BT3_DESBLOQUEIO") == NULL || atoi(getenv("BT3_DESBLOQUEIO")) == 0) {
        sprintf(s, "%s: %s sem BT3_DESBLOQUEIO=1", p->onde, nome);
        falha(s);
    }
    if (!sCartaoVazio) {
        sprintf(s, "%s: %s recusado: o cartão já tinha um save no começo da rodada, e o resultado iria para ele (use "
                "uma pasta de saves vazia em BT3_SAVES)", p->onde, nome);
        falha(s);
    }
}

/* os botões do jogador 1 neste quadro, andando o roteiro */
static unsigned quadro(void) {
    char s[300];
    memset(sBotoes, 0, sizeof(sBotoes));
    memset(sLx, 0x80, sizeof(sLx)); memset(sLy, 0x80, sizeof(sLy)); /* (o analógico volta ao centro a cada quadro; só o "gira" o move) */
    for (;;) {
        Passo *p;
        int k, saiu = 0;
        /* cada "repete" em andamento termina assim que a condição dele se cumpre, em qualquer ponto do bloco; o de
           fora primeiro, e ele encerra também os de dentro */
        for (k = 0; k < sNLaco && !saiu; k++) {
            Passo *r = &sPassos[sLaco[k].passo];
            if (cumprida(r)) {
                ok(r);
                sPasso = r->par + 1;
                sT = 0;
                sNLaco = k;
                saiu = 1;
            } else if (sLaco[k].t >= r->max) {
                if (!r->por) {
                    esgotou(r);
                }
                sprintf(s, "roteiro: %s fim do bloco por tempo, %d quadros vblank %u quadro %u", r->onde, r->max,
                        gPortVBlanks, sQuadro);
                diz(s);
                sPasso = r->par + 1;
                sT = 0;
                sNLaco = k;
                saiu = 1;
            }
        }
        if (saiu) {
            continue;
        }
        if (sPasso >= sN) {
            return 0;
        }
        p = &sPassos[sPasso];
        sJogadorQuadro = p->jogador;
        switch (p->tipo) {
        case P_REPETE:
            prepara(p);
            if (cumprida(p)) { /* já cumprida: o bloco nem roda */
                ok(p);
                sPasso = p->par + 1;
                sT = 0;
                continue;
            }
            sLaco[sNLaco].passo = sPasso;
            sLaco[sNLaco].t = 0;
            sLaco[sNLaco].inicio = (int)sQuadro;
            sNLaco++;
            proximo();
            continue;
        case P_VOLTA:
            if (sLaco[sNLaco - 1].inicio == (int)sQuadro) {
                sprintf(s, "%s: bloco do repete sem nenhum quadro", p->onde);
                falha(s);
            }
            sLaco[sNLaco - 1].inicio = (int)sQuadro;
            sPasso = p->par + 1;
            sT = 0;
            continue;
        case P_ESPERA:
        case P_APERTA:
            if (p->cond != C_NADA) {
                if (sT == 0) {
                    prepara(p);
                }
                if (cumprida(p)) {
                    ok(p);
                    proximo();
                    continue;
                }
                if (sT >= p->max) {
                    esgotou(p);
                }
                sT++;
                if (p->tipo == P_ESPERA) {
                    return consome(0);
                }
                return consome((sT - 1) % (p->segura + p->solta) < p->segura ? p->botoes : 0);
            }
            /* aperta sem condição: n vezes */
            if (sT >= p->n * (p->segura + p->solta)) {
                proximo();
                continue;
            }
            sT++;
            return consome((sT - 1) % (p->segura + p->solta) < p->segura ? p->botoes : 0);
        case P_QUADROS:
        case P_SEGURA:
            if (sT >= p->n) {
                proximo();
                continue;
            }
            sT++;
            return consome(p->tipo == P_SEGURA ? p->botoes : 0);
        case P_JUNTOS:
            if (sT >= p->n) {
                proximo();
                continue;
            }
            sT++;
            sBotoes[0] = p->botoes;
            sJogadorQuadro = 1;
            return consome(p->segundo);
        case P_TODOS:
            if (sT >= p->n) {
                proximo();
                continue;
            }
            sT++;
            sBotoes[1] = p->todos[1];
            sBotoes[2] = p->todos[2];
            sBotoes[3] = p->todos[3];
            sJogadorQuadro = 0;
            return consome(p->todos[0]);
        case P_GIRA:
            if (sT >= p->n) {
                proximo();
                continue;
            }
            sT++;
            sLx[p->jogador] = (unsigned char)(0x80 + p->lx);
            sLy[p->jogador] = (unsigned char)(0x80 + p->ly);
            return consome(0);
        case P_MISSOES: {
            int k;
            unsigned char *b = (unsigned char *)gSaveData;
            so_teste(p, "prepara missoes");
            if (gSaveData == NULL || tela_atual() != 4 || gSaveData->unk208 != 0 || b[0x28C] != 0)
                falha("prepara missoes: exige New Game, menu principal e Sobrevivência fechada");
            for (k = 1; k <= 29; k++) {
                if (b[0x28C + 12 * k] != 0) falha("prepara missoes: exige registros ainda vazios");
                b[0x28C + 12 * k] = 1;
            }
            diz("roteiro: receita 29 missoes, ids 1..29; missao 0 inédita; somente bytes cleared");
            proximo();
            continue;
        }
#ifndef PORT_X360
        case P_RECEITA: {
            char erro[300];
            int r;
            if (gSaveData == NULL) falha("receita: sem save na memória");
            if (p->valor == 0) {
                /* só no New Game da rodada (cartão vazio, BT3_DESBLOQUEIO=1) e no menu principal */
                so_teste(p, "receita aplica");
                if (tela_atual() != 4) falha("receita aplica: só no menu principal, depois do New Game");
                r = Receita_Aplica(p->n, (unsigned char *)gSaveData, erro, sizeof(erro), diz);
            } else {
                r = Receita_Confere(p->n, (const unsigned char *)gSaveData, p->valor == 1, erro, sizeof(erro), diz);
            }
            if (r < 0) {
                snprintf(s, sizeof(s), "%s: %s", p->onde, erro);
                falha(s);
            }
            proximo();
            continue;
        }
#endif
        case P_DESBLOQUEIA:
            so_teste(p, "desbloqueia");
            if (gSaveData == NULL) {
                sprintf(s, "%s: desbloqueia sem save na memória", p->onde);
                falha(s);
            }
            Save_UnlockAll(gSaveData);
            sprintf(s, "roteiro: %s desbloqueado (Save_UnlockAll) vblank %u quadro %u", p->onde, gPortVBlanks, sQuadro);
            diz(s);
            proximo();
            continue;
        case P_CONFERE:
            if(p->cond==7) {
                int i,humanos=0,mask=0;
                if(tela_atual()!=TELA_LUTA || !TagTeam_Active() || TagTeam_ViewCount()!=p->luta[0] || TagTeam_Count()!=p->luta[1]) {
                    sprintf(s,"%s: confere equipe: vistas ou lutadores diferentes do esperado (vistas %d, lutadores %d)",p->onde,
                            TagTeam_Active()?TagTeam_ViewCount():-1,TagTeam_Active()?TagTeam_Count():-1);
                    falha(s);
                }
                for(i=0;i<TagTeam_Count();i++) {
                    int pad=TagTeam_InputPlayer(i);
                    if(pad>=0) {
                        if(pad>=4 || (mask&(1<<pad))) {
                            sprintf(s,"%s: confere equipe: controle repetido ou fora das quatro portas",p->onde);
                            falha(s);
                        }
                        mask|=1<<pad;humanos++;
                    }
                }
                if(humanos!=p->luta[2] || mask!=(1<<humanos)-1) {
                    sprintf(s,"%s: confere equipe: jogadores diferentes do esperado (humanos %d, portas %x)",p->onde,humanos,mask);
                    falha(s);
                }
                sprintf(s,"roteiro: equipe vistas %d lutadores %d humanos %d portas %x",p->luta[0],p->luta[1],humanos,mask);
                diz(s);proximo();continue;
            }
            if (p->cond == 6) {
                const BattleSetup *b = &Battle_GetWork()->setup;
                if (tela_atual() != TELA_LUTA || b->rule.screenMode != p->valor ||
                    b->sides[0].control != BTL_CONTROL_PAD || b->sides[0].pad != 0 ||
                    (p->valor && (b->sides[1].control != BTL_CONTROL_PAD || b->sides[1].pad != 1)))
                    falha("confere dividido: tela, regra ou controles trocados");
                sprintf(s, "roteiro: dividido %d controles %d/%d %d/%d vblank %u quadro %u", p->valor,
                        b->sides[0].control, b->sides[0].pad, b->sides[1].control, b->sides[1].pad,
                        gPortVBlanks, sQuadro);
                diz(s);
                proximo();
                continue;
            }
            if (p->cond == 5) {
                int l = p->luta[0], id = membro_de(l, 0), traje = membro_de(l, 4);
                int variante = membro_de(l, 0x60), blast = membro_de(l, LUT_BLAST);
                if (id != p->luta[1] || traje != p->luta[2] || variante != p->luta[3] ||
                    blast < p->luta[4] || blast > p->luta[5]) {
                    sprintf(s, "%s: membro lado %d id %d traje %d variante %d blast %d fora do esperado",
                            p->onde, l, id, traje, variante, blast);
                    falha(s);
                }
                sprintf(s, "roteiro: %s ok membro lado %d id %d traje %d variante %d blast %d vblank %u quadro %u",
                        p->onde, l, id, traje, variante, blast, gPortVBlanks, sQuadro);
                diz(s);
                proximo();
                continue;
            }
            if (p->cond == 4) {
                /* confere luta: o que o jogo montou, lido do BattleSetup com a luta andando */
                const BattleSetup *b;
                int v[8], k, certo = 1;
                if (tela_atual() != TELA_LUTA) {
                    sprintf(s, "%s: confere luta fora da luta", p->onde);
                    falha(s);
                }
                b = &Battle_GetWork()->setup;
                v[0] = b->sides[0].members[0].chara;
                v[1] = b->sides[0].members[0].costume;
                v[2] = b->sides[1].members[0].chara;
                v[3] = b->sides[1].members[0].costume;
                v[4] = b->rule.stage;
                v[5] = b->rule.mode;
                v[6] = b->rule.timeLimit;
                v[7] = b->sides[1].members[0].cpuLevel;
                for (k = 0; k < 8; k++) {
                    certo &= v[k] == p->luta[k];
                }
                certo &= b->rule.curStage == b->rule.stage && b->sides[0].memberCount == 1 &&
                         b->sides[1].memberCount == 1 && b->sides[0].members[0].variant == 0 &&
                         b->sides[1].members[0].variant == 0;
                sprintf(s, "%s luta: lado 0 %d traje %d, lado 1 %d traje %d, estágio %d (atual %d), modo %d, tempo %d, "
                        "nível %d, membros %d e %d, variantes %d e %d", p->onde, v[0], v[1], v[2], v[3], v[4],
                        b->rule.curStage, v[5], v[6], v[7], b->sides[0].memberCount, b->sides[1].memberCount,
                        b->sides[0].members[0].variant, b->sides[1].members[0].variant);
                if (!certo) {
                    char e[400];
                    sprintf(e, "%s; esperado %d %d %d %d %d %d %d %d, um membro por lado, variante 0", s, p->luta[0],
                            p->luta[1], p->luta[2], p->luta[3], p->luta[4], p->luta[5], p->luta[6], p->luta[7]);
                    falha(e);
                }
                {
                    char t[400];
                    sprintf(t, "roteiro: %s vblank %u quadro %u", s, gPortVBlanks, sQuadro);
                    diz(t);
                }
                proximo();
                continue;
            }
            if (gSaveData == NULL) {
                sprintf(s, "%s: confere sem save na memória", p->onde);
                falha(s);
            }
            if (p->cond == 8) {
                if ((gSaveData->flags & 1) != p->valor) {
                    sprintf(s, "%s: voz %d (gSaveData->flags 0x%x, bit 0), esperado %d", p->onde, (int)(gSaveData->flags & 1),
                            (unsigned)gSaveData->flags, p->valor);
                    falha(s);
                }
                sprintf(s, "roteiro: %s ok voz %d vblank %u quadro %u", p->onde, p->valor, gPortVBlanks, sQuadro);
                diz(s);
                proximo();
                continue;
            }
            if (p->cond >= 2) {
                /* confere save u8|s32 DESL N */
                const unsigned char *b = (const unsigned char *)gSaveData + p->n;
                int v = p->cond == 2 ? (int)b[0] : *(const int *)b;
                if (v != p->valor) {
                    sprintf(s, "%s: save +0x%X (%s) %d, esperado %d", p->onde, (unsigned)p->n, p->cond == 2 ? "u8" : "s32",
                            v, p->valor);
                    falha(s);
                }
                sprintf(s, "roteiro: %s ok save +0x%X %d vblank %u quadro %u", p->onde, (unsigned)p->n, v, gPortVBlanks,
                        sQuadro);
                diz(s);
                proximo();
                continue;
            }
            if (p->cond) {
                /* confere saga N: o fim da saga N da História visto (MSLOT_OUTRO_SEEN no SaveSlot N, include/menu/
                   menu_c.h, que o HistOutro_Init grava e o HistSave leva ao cartão) */
                if (!(gSaveData->slot[p->valor].flags & 4)) {
                    sprintf(s, "%s: saga %d sem o fim visto (gSaveData->slot[%d].flags 0x%x, sem o bit 2)", p->onde,
                            p->valor, p->valor, (unsigned)gSaveData->slot[p->valor].flags);
                    falha(s);
                }
                sprintf(s, "roteiro: %s ok saga %d vblank %u quadro %u", p->onde, p->valor, gPortVBlanks, sQuadro);
                diz(s);
                proximo();
                continue;
            }
            if (gSaveData->soundMode != p->valor) {
                sprintf(s, "%s: som %d (gSaveData->soundMode), esperado %d", p->onde, (int)gSaveData->soundMode,
                        p->valor);
                falha(s);
            }
            sprintf(s, "roteiro: %s ok som %d vblank %u quadro %u", p->onde, p->valor, gPortVBlanks, sQuadro);
            diz(s);
            proximo();
            continue;
        case P_TERMINA:
            /* Derruba o lutador do lado que perde pelo dano do próprio jogo (BtlMember_Damage, com a vida inteira):
               ele levanta os eventos de KO (0x4A do lado, 0x48 do outro), e o jogo decide a luta pelo caminho de
               sempre. No Duelo e nos outros modos, BtlSeq_CheckBattleEnd vê o time caído e grava o vencedor (KO); na
               História (modo 1, em que o fim não se confere sozinho) o roteiro de evento do episódio dispara com o KO
               e grava o resultado pelo comando 9 (SetResult, BtlFacade_SetResult). Dar o resultado direto
               (BtlFacade_SetResult fora de um evento) não serve: na História o BtlSeqWinTalk_Enter lê o evento em
               andamento, que não existe, e a x86 caiu. O golpe não pode sair daqui (a leitura do controle, no
               Pad_Update): os eventos levantados ali giram para "anteriores" no Battle_UpdateWork do mesmo quadro, e
               o roteiro de evento (BtlScript_Update, no começo do quadro seguinte) só vê os novos. Ele sai depois do
               giro, onde o jogo dá os golpes: no BtlChars_SampleInput (--wrap nas builds sem janela; no 360, a
               renomeação da chamada no battle.c pelo c89.py; abaixo), logo antes do Battle_Update.
               Espera a luta andar (o estado 3 da sequência); enquanto ela estiver no 3, derruba o ativo do lado que
               perde que estiver de pé (de novo o próximo membro de um time); termina quando a sequência sai do 3 (o
               anúncio do fim). "vence": cai o lado 1; "perde": o 0 */
            so_teste(p, "termina luta");
            if (gPortMenuMode || gBtlSeq == NULL || gBtlSeq->state < BTL_SEQ_LUTANDO) {
                if (p->n) { /* (já derrubou e a luta saiu: não acontece, a sequência passa pelo 4) */
                    p->n = 0;
                    sDerruba = -1;
                    proximo();
                    continue;
                }
                if (sT >= p->max) {
                    sprintf(s, "%s: %d quadros sem a luta andar (o estado 3 da sequência) para terminar", p->onde,
                            p->max);
                    falha(s);
                }
                sT++;
                return consome(0);
            }
            if (gBtlSeq->state != BTL_SEQ_LUTANDO) {
                if (!p->n) {
                    sprintf(s, "%s: a luta saiu do estado 3 (agora %d) sem o passo derrubar ninguém", p->onde,
                            gBtlSeq->state);
                    falha(s);
                }
                sprintf(s, "roteiro: %s luta terminada (%s) vblank %u quadro %u", p->onde,
                        p->valor ? "vence" : "perde", gPortVBlanks, sQuadro);
                diz(s);
                p->n = 0; /* (o passo pode estar num repete) */
                sDerruba = -1;
                proximo();
                continue;
            }
            /* o pedido para o quadro do jogo em andamento: o golpe sai no BtlChars_SampleInput dele */
            if (!p->n) {
                sDerrubados1 = 0; /* (a primeira vez do passo na luta) */
            }
            if (!p->n) {
                p->ref = sCargas[1];
            }
            sDerruba = p->valor || sDerrubados1 < p->par ? 1 : 0;
            if (sDerruba == 0 && p->ate && sCargas[1] - p->ref < p->par) {
                if (!sRastroElenco) {
                    sprintf(s, "%s: perde apos N troca pede o rastreia elenco antes", p->onde);
                    falha(s);
                }
                sDerruba = -1; /* o membro seguinte do lado 1 ainda não entrou */
            }
            strcpy(sDerrubaOnde, p->onde);
            p->n = 1;
            if (sT >= p->max) {
                sprintf(s, "%s: %d quadros e a luta não terminou (estado 3 da sequência)", p->onde, p->max);
                falha(s);
            }
            sT++;
            return consome(0);
        case P_DESEJO:
            /* Todos os dragões têm dinheiro como primeiro desejo. ShenCfm_IsOwned devolve zero para ele,
               mesmo com tudo desbloqueado. Zerar só o saldo deixa espaço para os três prêmios sem saturar;
               a lista, o sorteio, a confirmação e a concessão continuam sendo os do jogo. */
            so_teste(p, "libera desejo");
            if (gSaveData == NULL || gProgress == NULL || gProgress->mode != 4) {
                sprintf(s, "%s: libera desejo exige save na memória e menu principal", p->onde);
                falha(s);
            }
            gSaveData->money = 0;
            sprintf(s, "roteiro: %s desejo de dinheiro livre (saldo 0) vblank %u quadro %u", p->onde,
                    gPortVBlanks, sQuadro);
            diz(s);
            proximo();
            continue;
        case P_FUNDE:
            /* O Disc Fusion pede o disco do BT1 ou do BT2 na bandeja (DiscFusion_UpdateDisc, src/menu/menu_o_b.c): o
               jogo lê o executável do outro disco e só então grava UB_DISC_0 ou UB_DISC_1 em gProgress->discFlags
               (UoProgress +0x684, include/menu/menu_o.h), da sessão, não do save; DiscFusion_Init os lê. No port a
               unidade nunca abre a bandeja (sceCdStatus, port/src/plat_file.c) e o diálogo fica preso. O passo grava os
               dois bits, como se os dois discos tivessem sido lidos, antes da tela; o resto do jogo segue o caminho
               dele. Com as proteções do desbloqueia (só para os roteiros) */
            so_teste(p, "funde discos");
            if (gProgress == NULL) {
                sprintf(s, "%s: funde discos sem gProgress", p->onde);
                falha(s);
            }
            ((int *)gProgress)[0x684 / 4] |= 1 | 2; /* UB_DISC_0 | UB_DISC_1 */
            sprintf(s, "roteiro: %s discos fundidos (gProgress->discFlags 0x%x) vblank %u quadro %u", p->onde,
                    (unsigned)((int *)gProgress)[0x684 / 4], gPortVBlanks, sQuadro);
            diz(s);
            proximo();
            continue;
        case P_RASTREIA:
            if (p->valor == 2) {
                sRastroCamera = 1;
            } else if (p->valor) {
                sRastroElenco = 1;
            } else {
                sRastroLuta = 1;
            }
            sprintf(s, "roteiro: %s rastreia %s vblank %u quadro %u", p->onde,
                    p->valor == 2 ? "camera" : p->valor ? "elenco" : "luta",
                    gPortVBlanks, sQuadro);
            diz(s);
            proximo();
            continue;
        case P_MARCA:
            sprintf(s, "roteiro: %s marca %s vblank %u quadro %u", p->onde, p->texto, gPortVBlanks, sQuadro);
            diz(s);
            proximo();
            continue;
        case P_FIM:
            /* (F5, etapa 3) um combate cortado pelo fim (o Treino): a matriz dele e a janela da medida de tempo */
            if (sRastroLuta && sSeqVista == BTL_SEQ_LUTANDO) {
                diz_matriz();
            }
            Passos_Fim("roteiro");
            sprintf(s, "roteiro: %s fim vblank %u quadro %u", p->onde, gPortVBlanks, sQuadro);
            diz(s);
            sPasso = sN;
            sNLaco = 0;
#ifndef PORT_X360
            exit(0);
#else
            if (p->valor) {
                Port_Sair(0);
            }
#endif
            return 0;
        }
    }
}

/* ------------------------------------------------------------------ o estado do som (F6, etapa 1) */

/* BT3_SOM_ESTADO=N (docs/x360/plano/F6/01.md): o estado dos seis players de som como o jogo o vê, a boca de quem fala
   e a tela de resultado da História, numa linha "som: ..." a cada mudança e, com N > 0, também a cada N leituras do
   controle do jogador 1 (para uma tela parada dizer como parou). Com ou sem roteiro; sem a variável, nada. Fora do
   rastro: a linha não passa pelo diz() (nem pelas âncoras das imagens), e o roteiros.py só lê "tela", "mcflow" e
   "roteiro:". Também as bandeiras do gerenciador de menus (gProgress->flags; 0x100, MPROG_FREEZE, para as telas).
   Só lê memória, sem chamar código do jogo além do ADXT_GetStat do port, como a luta acima.
     players: gAdxPlayerTbl (include/sys/file.h: o handle em +0x10), criados na ordem BGM, MAP, SE0, SE1, VOICE0,
     VOICE1 (File_InitAdx, src/sys/file.c), então o player i do port é o canal i; o estado contado em vblanks é o
     gPortAdxView[i] de port/src/plat_sndstate.c (stat 0 parado, 3 tocando, 5 fim; "p" pausado; l, os vblanks até o
     fim, -1 em laço; a, o arquivo da partição); o ADXT_GetStat, o que o jogo de fato lê, só aparece ("lido") quando
     difere do contado;
     boca: gLipSyncWaiting, gLipSync.active e .time (include/battle/view_b.h, src/battle/view_b_c.c: a boca espera o
     Voice_GetStat(0) == 3 e depois conta um por quadro);
     resultado da História (tela 8): gHistResult (include/menu/menu_c.h) flags +0x80, state +0x90, seState +0x9C (2
     espera o StreamSe_GetStat(0) == 5, HistResult_UpdateSe), rewardIdx/rewardCount +0x13C/+0x138, e do flash[0]
     (+0x18; include/menu/menu_a.h) flags +0x20 (MFLASH_PAD 2: a animação aceita o controle) e trig +0x24. */
typedef struct { int stat, paused, left, vol, pan[2]; char path[256]; } SomVista; /* PortAdxView, plat_sndstate.c */
extern int gPortAdxCount;
extern SomVista gPortAdxView[16];
extern struct { char *label; int workSize, reloadSct; void *work; void *adxt; } gAdxPlayerTbl[6];
int ADXT_GetStat(void *adxt);
extern struct { int active; unsigned char *keys; unsigned short index, count; float time, length; } gLipSync;
extern int gLipSyncWaiting;
extern unsigned char *gHistResult;
#ifdef PORT_X360
#include <time.h> /* (o clock_gettime do posix360.c: o tempo real de cada linha, só no console) */
#endif
#define SOM_CANAIS 6
#define SOM_CAMPOS 40
#define TELA_HIST_RESULTADO 8

static int som_i32(const unsigned char *p, int desl) {
    int v;
    memcpy(&v, p + desl, 4); /* (ordem do host: o jogo grava estes campos como int) */
    return v;
}

/* o número do arquivo do caminho (".../pzs3us2/65151.bin" -> 65151), ou -1 */
static int som_arquivo(const char *caminho) {
    const char *b = strrchr(caminho, '/');
    int n;
    return b != NULL && sscanf(b + 1, "%d.bin", &n) == 1 ? n : -1;
}

void Roteiro_SomEstado(void) {
    static int ligado = -1, periodo;
    static unsigned leituras, ultima;
    static int antes[SOM_CAMPOS];
    static const char *const nomes[SOM_CANAIS] = {"BGM", "MAP", "SE0", "SE1", "V0", "V1"};
    int agora[SOM_CAMPOS], n = 0, i, mudou, t;
    char s[700], *p = s;
    if (ligado < 0) {
        const char *e = getenv("BT3_SOM_ESTADO");
        ligado = e != NULL && e[0] != '\0';
        periodo = ligado ? atoi(e) : 0;
    }
    if (!ligado) {
        return;
    }
    leituras++;
    t = tela_atual();
    agora[n++] = t;
    for (i = 0; i < SOM_CANAIS; i++) {
        const SomVista *v = &gPortAdxView[i];
        agora[n++] = i < gPortAdxCount ? v->stat : -1;
        agora[n++] = i < gPortAdxCount ? v->paused : -1;
        agora[n++] = i < gPortAdxCount ? som_arquivo(v->path) : -1;
        agora[n++] = gAdxPlayerTbl[i].adxt != NULL ? ADXT_GetStat(gAdxPlayerTbl[i].adxt) : -1;
    }
    agora[n++] = gLipSyncWaiting;
    agora[n++] = gLipSync.active;
    agora[n++] = gProgress != NULL ? gProgress->flags : -1;
    if (t == TELA_HIST_RESULTADO && gHistResult != NULL) {
        agora[n++] = som_i32(gHistResult, 0x80);
        agora[n++] = som_i32(gHistResult, 0x90);
        agora[n++] = som_i32(gHistResult, 0x9C);
        agora[n++] = som_i32(gHistResult, 0x13C);
        agora[n++] = som_i32(gHistResult, 0x20) & 2;
        agora[n++] = som_i32(gHistResult, 0x24) & 1;
    }
    while (n < SOM_CAMPOS) {
        agora[n++] = -9;
    }
    mudou = memcmp(agora, antes, sizeof(agora)) != 0;
    if (!mudou && !(periodo > 0 && leituras - ultima >= (unsigned)periodo)) {
        return;
    }
    memcpy(antes, agora, sizeof(agora));
    ultima = leituras;
    p += sprintf(p, "som: vblank %u leitura %u tela %d %s |", gPortVBlanks, leituras, t, mudou ? "muda" : "igual");
    for (i = 0; i < SOM_CANAIS && i < gPortAdxCount; i++) {
        const SomVista *v = &gPortAdxView[i];
        int g = gAdxPlayerTbl[i].adxt != NULL ? ADXT_GetStat(gAdxPlayerTbl[i].adxt) : -1;
        p += sprintf(p, " %s %d%s l%d a%d", nomes[i], v->stat, v->paused ? "p" : "", v->left, som_arquivo(v->path));
        if (g != v->stat) {
            p += sprintf(p, " lido%d", g);
        }
    }
    p += sprintf(p, " | boca espera %d ativa %d t %d | menus 0x%x", gLipSyncWaiting, gLipSync.active, (int)gLipSync.time,
                 gProgress != NULL ? gProgress->flags : -1);
    if (t == TELA_HIST_RESULTADO && gHistResult != NULL) {
        sprintf(p, " | resultado flags 0x%x state %d se %d premio %d/%d pad %d trig %d", som_i32(gHistResult, 0x80),
                som_i32(gHistResult, 0x90), som_i32(gHistResult, 0x9C), som_i32(gHistResult, 0x13C),
                som_i32(gHistResult, 0x138), (som_i32(gHistResult, 0x20) & 2) != 0, som_i32(gHistResult, 0x24) & 1);
    }
#ifdef PORT_X360
    {
        /* no console, o tempo real no fim da linha (" | ms N", desde a primeira linha): a duração de uma fala em ms
           contra a contada em vblanks, a deriva que a decisão 25.1 manda medir. Fora da comparação com o WSL (a
           nota tira o " | ms N" antes do diff) */
        static struct timespec t0;
        struct timespec agora_ts;
        clock_gettime(CLOCK_MONOTONIC, &agora_ts);
        if (t0.tv_sec == 0 && t0.tv_nsec == 0) {
            t0 = agora_ts;
        }
        Diario_Escrever("%s | ms %ld", s,
                        (agora_ts.tv_sec - t0.tv_sec) * 1000L + (agora_ts.tv_nsec - t0.tv_nsec) / 1000000L);
    }
#else
    printf("%s\n", s);
    fflush(stdout);
#endif
}

/* O Port_PadRead das builds com roteiro: 18 bytes como o scePad2Read (botões ativos em 0, analógicos no centro,
   pressões zeradas); 0 sem roteiro, os dois jogadores recebem o quadro preparado na leitura do soquete 0. */
int Roteiro_Pad(int socket, unsigned char *data) {
    unsigned b;
    int t, m;
    char s[220], n[16];
    if (!Roteiro_Ativo() || socket < 0 || socket > 3) {
        return 0;
    }
    if (socket == 0) {
        /* o rastro: cada troca de tela e de estado do fluxo do cartão, vista na leitura do controle */
        t = tela_atual();
        if (t != sTela) {
            sTela = t;
            nome_tela(t, n);
            sprintf(s, "tela %s vblank %u quadro %u", n, gPortVBlanks, sQuadro);
            diz(s);
        }
        m = mcflow_atual();
        if (m != sMcflow) {
            sMcflow = m;
            sprintf(s, "mcflow %d vblank %u quadro %u", m, gPortVBlanks, sQuadro);
            diz(s);
        }
        luta_quadro();
        f7_quadro();
        f7_selecao();
        time_rastro();
        elenco_quadro();
        quadro();
#ifndef PORT_X360
        Imagens_Quadro(sQuadro);
#endif
        sQuadro++;
    }
    b = sBotoes[socket];
    if (socket == 1 && getenv("BT3_DOIS") != NULL) {
        static unsigned antes[6] = {~0u, ~0u, ~0u, ~0u, ~0u, ~0u};
        unsigned atual[6];
        atual[0] = sBotoes[0]; atual[1] = sBotoes[1];
        atual[2] = sLx[0]; atual[3] = sLy[0]; atual[4] = sLx[1]; atual[5] = sLy[1];
        if (memcmp(antes, atual, sizeof(atual)) != 0) {
            sprintf(s, "roteiro: pads %04x %04x analogicos %u %u %u %u vblank %u quadro %u",
                    sBotoes[0], sBotoes[1], sLx[0], sLy[0], sLx[1], sLy[1], gPortVBlanks, sQuadro - 1);
            diz(s);
            memcpy(antes, atual, sizeof(atual));
        }
    }
    memset(data, 0, 18);
    data[0] = (unsigned char)(~b & 0xFF);
    data[1] = (unsigned char)(~(b >> 8) & 0xFF);
    data[2] = data[3] = 0x80;
    data[4] = sLx[socket]; /* PAD_DATA_LX e PAD_DATA_LY (include/sys/pad.h) */
    data[5] = sLy[socket];
    return 18;
}

/* O golpe do passo "termina luta" (acima): no quadro do jogo, depois do giro dos eventos (Battle_UpdateWork) e logo
   antes do Battle_Update, onde o jogo dá os seus. Entra por --wrap no BtlChars_SampleInput (chamado do Battle_Loop,
   src/battle/battle.c, outro objeto; headless.py); sem roteiro, ou sem pedido, só chama o original. No 360 o link do
   XDK não tem --wrap: o c89.py (renomes) compila o battle.c com BtlChars_SampleInput renomeada para
   __wrap_BtlChars_SampleInput, e o original é chamado pelo próprio nome. O pedido (sDerruba) só nasce no passo
   "termina luta", depois do so_teste (BT3_DESBLOQUEIO=1 e o cartão vazio no começo): sem ele, uma comparação por
   quadro e nada mais. */
#ifdef PORT_X360
void BtlChars_SampleInput(void);
#define __real_BtlChars_SampleInput BtlChars_SampleInput
#else
void __real_BtlChars_SampleInput(void);
#endif
void __wrap_BtlChars_SampleInput(void) {
    char s[200];
    __real_BtlChars_SampleInput();
    if (sDerruba < 0 || gBtlSeq == NULL || gBtlSeq->state != BTL_SEQ_LUTANDO || BtlChar_Get(sDerruba) == NULL ||
        BtlCtrl_IsActiveDead(sDerruba)) {
        return;
    }
    BtlMember_Damage(BtlChar_Get(sDerruba), TERMINA_DANO, TERMINA_DANO_FLAGS);
    if (sDerruba == 1) {
        sDerrubados1++;
    }
    sprintf(s, "roteiro: %s derrubado lado %d vblank %u quadro %u", sDerrubaOnde, sDerruba, gPortVBlanks, sQuadro);
    diz(s);
}

#ifndef PORT_X360
/* (F4, etapa 9b) As ações do roteiro de evento da luta (o GSCF, src/sys/gsc.c) que começam, no rastro: o critério
   diz quais eventos rodaram nas duas builds, não só que a luta terminou igual. Entram por --wrap (headless.py) nas
   três chamadas de fora do gsc.c: Gsc_StartAction, dos gatilhos do btl_script.c (BtlScript_StartPending e
   BtlScript_StartWaitEvents: as ações de evento, 10001...); Gsc_StartMain, a ação principal (-1) do battle_work.c; e
   Gsc_RunAction, a da carga (1000) do battle_load.c, rodada até o fim. As chamadas de dentro do gsc.c (uma ação que
   chama outra, Gsc_CallAction) não passam pelo --wrap e não aparecem. Só com o roteiro ligado; o 360 não tem --wrap e
   não as escreve (o rastro dele não tem estas linhas). */
int __real_Gsc_StartAction(int handle, int action);
int __real_Gsc_StartMain(int handle);
void __real_Gsc_RunAction(int handle, int action);

static void gsc_rastro(const char *como, int action) {
    char s[160];
    if (Roteiro_Ativo()) {
        sprintf(s, "roteiro: gsc %s %d vblank %u quadro %u", como, action, gPortVBlanks, sQuadro);
        diz(s);
    }
}

int __wrap_Gsc_StartAction(int handle, int action) {
    gsc_rastro("acao", action);
    return __real_Gsc_StartAction(handle, action);
}

int __wrap_Gsc_StartMain(int handle) {
    gsc_rastro("principal", -1);
    return __real_Gsc_StartMain(handle);
}

void __wrap_Gsc_RunAction(int handle, int action) {
    gsc_rastro("roda", action);
    __real_Gsc_RunAction(handle, action);
}
#endif
