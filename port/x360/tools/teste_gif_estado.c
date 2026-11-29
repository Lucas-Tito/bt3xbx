/*
 * (BT3_GIF_ESTADO) O teste no host da memória do estado das primitivas diretas da GIF: o draw_state_gif, o draw_state, o
 * est_acerta e o est_guarda REAIS, extraídos do port/src/gs/gs_draw.c pelo teste_gif_estado.sh para o gif_extraido.h, com
 * modelos determinísticos do que eles chamam (a tabela de alvos, o cache de texturas com despejo e com a branca da falta de
 * espaço, as substituições de pacote, o pipeline).
 *
 *   teste_gif_estado            o sorteio; sai com 0 só se tudo passou
 *
 * O sorteio mistura, com valores de poucos sorteados (para a mesma entrada voltar): escritas nos registradores dos dois
 * contextos (PRIM de todos os tipos com e sem textura, TEX0 em 32, 8, 4 e 24 bits, em 8H, no formato do TBO, com a textura
 * num alvo e na página da profundidade, FRAME de 16 bits e na profundidade, TEST com DATE, os outros), quadros novos, envios
 * (gerações das páginas e a época), mudanças na tabela de alvos (alvo limpo, a geração, stale, vaga tomada), o draw_state
 * de um lote da VU1 no meio (outro sLast e outro sWholeFrame), a textura branca e o pacote de texturas trocados, e as
 * primitivas diretas (o GsGpu_Draw: o tipo pelo PRIM, como o vertex do gs_core.c, e depois do draw_state o draws e o gen do
 * alvo). Rodadas com a mesma sequência:
 *   A. sem a chave (a referência: o draw_state a cada primitiva);
 *   B. com a chave: em cada primitiva o retorno, o desenho inteiro (bytes), a escala da textura, o sLast, o sWholeFrame, a
 *      tabela de alvos, o cache de texturas, os desenhos acrescentados e os contadores iguais aos da A; e a memória usada
 *      (acertos, recusas, os que deram certo e não entraram);
 *   C. com a chave e a conferência: tudo igual à A e 0 divergências;
 *   D. com a conferência e a memória envenenada de propósito (um bit do pipeline guardado trocado antes de algumas
 *      primitivas): tudo igual à A (vale o draw_state completo) e as divergências contadas.
 * Montado pelo port/x360/tools/teste_gif_estado.sh, com os mutantes que têm de falhar.
 *
 * Com -DTESTE_CENARIO_ESTADO (port/x360/tools/teste_cenario_estado.sh, BT3_CENARIO_ENXUTO): o mesmo mundo e o mesmo sorteio,
 * mas cada passo é o estado de uma corrida do cenário (o lote da VU1 do programa 4, vu 2) pelo cc_estado real (extraído para
 * o cc_extraido.h: a memória com vagas escolhidas pela chave), contra a referência que chama o draw_state a cada corrida:
 *   A. a referência; B. pelas vagas: em cada passo o retorno, o desenho, o sLast, os alvos, o cache e os contadores iguais aos
 *   da A, e o sEstBase de volta à memória da VU1; C. com a conferência: igual e 0 divergências; D. com a conferência e o
 *   estrago do BT3_CENARIO_ENXUTO_ESTRAGA=2 (o código real: um acerto em cada sete com o blendc mudado): as divergências
 *   contadas e o desenho diferente do da A nesses passos.
 */
#define BT3_GS_ESPERAS 1
#define BT3_TESTE_GIF_ESTADO 1
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gs_internal.h"
#include "gs_draw.h"

#ifndef PASSOS
#define PASSOS 200000
#endif
#define TBO_PSM 0x05
#define CAP_DRAWS 4096
#define GS_RELOGIO() ((void)0)

/* ---- o mundo que o draw_state lê ---- */
GsState gGs;
uint32_t gGsPageGen[512];
uint32_t gGsPageEpoch;
unsigned gGsFrame;
int gGsMainFbp;
int gGsFbpEntregue;
int gsScale = 2;
static GsDraw sDrawsArr[CAP_DRAWS];
GsDraw *gsDraws = sDrawsArr;
uint32_t gsDrawCount;
GsTarget gsTargets[MAX_TARGETS];
int gsTargetCount;
int gsTexCount;
GsTex gsWhite = 1;
unsigned gsFxOff;
int gsDepthByteIsFog;
unsigned gsSkipped;
static int sTexPackOn = 1;
static uint32_t sAlvosMuda;
static int sWholeFrame;
static unsigned sDepthClut, sTexNovas;

static const char *sAmbiente[4][2];
const char *Port_GetEnv(const char *name) {
    int i;
    for (i = 0; i < 4 && sAmbiente[i][0] != NULL; i++) {
        if (strcmp(sAmbiente[i][0], name) == 0) {
            return sAmbiente[i][1];
        }
    }
    return NULL;
}
#undef getenv
#define getenv(name) Port_GetEnv(name) /* (sem a memória por chamada do gs_internal.h: o teste muda o ambiente entre as rodadas) */

#include "gif_tex.h" /* o typedef do Tex, extraído */
#define TEX_MODELO 64
static Tex sTex[MAX_TEX];
static Tex *sLast;

static GsTex alvo_cor(int i) { return (GsTex)(1000 + i); }
static GsBackend sFalso;
static GsBackend *sBackend = &sFalso;

static GsTex tbo_texture(uint32_t id) { return (GsTex)(7000 + id); }
static void depth_clut(int ctx) { (void)ctx; sDepthClut++; }

static int pipeline_get(int ctx, int topo, int vu, int shadow) {
    uint64_t h = gGs.alpha[ctx] * 0x9E3779B97F4A7C15ull ^ gGs.test[ctx] * 0xC2B2AE3D27D4EB4Full ^ (gGs.frame[ctx] >> 32) * 31u ^
                 gGs.zbuf[ctx] * 0x165667B19E3779F9ull ^ ((gGs.prim >> 6) & 1) * 977u ^ (uint64_t)topo * 13u ^ (uint64_t)vu * 101u ^
                 (uint64_t)shadow;
    return (int)((h ^ (h >> 29)) & 0x3FF);
}

/* a tabela de alvos: uma vaga por fbp; criar (ou tomar uma vaga com a tabela cheia) sobe o sAlvosMuda */
int GsDraw_TargetGet(uint32_t fbp, int create) {
    int i, slot;
    for (i = 0; i < gsTargetCount; i++) {
        if (gsTargets[i].fbp == fbp) {
            gsTargets[i].last = gGsFrame;
            return i;
        }
    }
    if (!create) {
        return -1;
    }
    slot = gsTargetCount < 6 ? gsTargetCount++ : (int)(fbp % 6);
    memset(&gsTargets[slot], 0, sizeof(gsTargets[slot]));
    gsTargets[slot].fbp = fbp;
    gsTargets[slot].last = gGsFrame;
    sAlvosMuda++;
    return slot;
}

/* o cache de texturas: a geração pelas páginas da textura (e da paleta), entradas despejadas com o cache cheio, a branca
   quando não há vaga (determinística pela chave), e as substituições de pacote */
static GsTex texture_get(int ctx) {
    uint64_t t0 = gGs.tex0[ctx] & 0x1FFFFFFFFFFFFFFFull, texa = gGs.texa;
    uint32_t tbp = t0 & 0x3FFF, psm = (t0 >> 20) & 0x3F, cbp = (t0 >> 37) & 0x3FFF, gen, i, slot;
    gen = (gGsPageGen[(tbp / 32) & 511] * 16777619u) ^ gGsPageGen[(tbp / 32 + 1) & 511];
    if (Gs_PsmBits(psm) <= 8) {
        gen = (gen ^ gGsPageGen[(cbp / 32) & 511]) * 16777619u;
    }
    if (sTexPackOn) {
        gen ^= 0x5BD1E995u;
    }
    if (sLast != NULL && sLast->tex0 == t0 && sLast->texa == texa && sLast->gen == gen) {
        sLast->last = gGsFrame;
        return sLast->tex;
    }
    for (i = 0; i < (uint32_t)gsTexCount; i++) {
        if (sTex[i].tex0 == t0 && sTex[i].texa == texa && sTex[i].gen == gen) {
            sTex[i].last = gGsFrame;
            sLast = &sTex[i];
            return sTex[i].tex;
        }
    }
    if (((uint32_t)(t0 ^ (t0 >> 17)) ^ gen) % 29u == 0) {
        return gsWhite; /* sem vaga */
    }
    slot = gsTexCount < TEX_MODELO ? (uint32_t)gsTexCount++ : (gen ^ (uint32_t)t0) % TEX_MODELO;
    memset(&sTex[slot], 0, sizeof(sTex[slot]));
    sTex[slot].tex0 = t0;
    sTex[slot].texa = texa;
    sTex[slot].gen = gen;
    sTex[slot].tex = (GsTex)(100 + ++sTexNovas);
    sTex[slot].last = gGsFrame;
    sTex[slot].replaced = sTexPackOn && ((uint32_t)(t0 >> 3) % 13u == 0) ? 1 : 0;
    sTex[slot].amax = 0x40 + (uint32_t)(t0 % 64);
    sLast = &sTex[slot];
    return sTex[slot].tex;
}

int Gs_PsmBits(uint32_t psm) {
    if ((psm & 0x30) == 0x30) {
        psm &= 0x0F;
    }
    switch (psm) {
    case 0x00: return 32;
    case 0x01: return 24;
    case 0x02: case 0x0A: return 16;
    case 0x13: case 0x1B: return 8;
    case 0x14: case 0x24: case 0x2C: return 4;
    default: return 32;
    }
}

#include "gif_extraido.h" /* o draw_state, a memória (EstMem, est_acerta, est_guarda) e o draw_state_gif reais */
#ifdef TESTE_CENARIO_ESTADO
#include "cc_extraido.h" /* (BT3_CENARIO_ENXUTO) o cc_estado real e as vagas dele */
#endif

/* ---- o sorteio ---- */
static uint32_t sSemente;
static uint32_t sorteia(void) {
    sSemente = sSemente * 1103515245u + 12345u;
    return sSemente >> 8;
}
static int sFalhas;
static void falha(const char *o_que, uint32_t passo) {
    if (sFalhas < 10) {
        printf("FALHA: %s (passo %u)\n", o_que, (unsigned)passo);
    }
    sFalhas++;
}

static uint64_t mistura(uint64_t h, const void *p, size_t n) {
    const uint8_t *b = (const uint8_t *)p;
    size_t i;
    for (i = 0; i < n; i++) {
        h = (h ^ b[i]) * 1099511628211ull;
    }
    return h;
}

static uint64_t tex0_de(uint32_t psm, uint32_t tbp, uint32_t cbp, uint32_t tw, uint32_t tfx) {
    return (uint64_t)tbp | (uint64_t)2 << 14 | (uint64_t)psm << 20 | (uint64_t)tw << 26 | (uint64_t)tw << 30 | (uint64_t)tfx << 35 |
           (uint64_t)cbp << 37;
}

static void escreve_registrador(void) {
    int ctx = (int)(sorteia() & 1);
    switch (sorteia() % 12) {
    case 0: { /* PRIM: o tipo (0 a 6), sombreamento, textura, mistura, FST, o contexto */
        static const uint64_t tipos[7] = {0, 1, 2, 3, 4, 5, 6};
        gGs.prim = tipos[sorteia() % 7] | (uint64_t)(sorteia() % 2) << 3 | (uint64_t)(sorteia() % 4 != 0) << 4 |
                   (uint64_t)(sorteia() % 2) << 6 | (uint64_t)(sorteia() % 2) << 8 | (uint64_t)(sorteia() % 2) << 9;
        break;
    }
    case 1: case 2: { /* TEX0: formatos, a textura num alvo, na página da profundidade */
        static const uint32_t psms[8] = {0x00, 0x00, 0x13, 0x14, 0x01, 0x1B, TBO_PSM, 0x24};
        static const uint32_t tbps[6] = {0x1000, 0x1200, 0x2000, 0x40 * 32, 0x70 * 32, 0x0C * 32};
        gGs.tex0[ctx] = tex0_de(psms[sorteia() % 8], tbps[sorteia() % 6], 0x3000 + (sorteia() % 2) * 0x40, 6 + sorteia() % 3,
                                sorteia() % 2);
        break;
    }
    case 3: { /* FRAME: o fbp (alvos sorteados, a profundidade), 32 ou 16 bits, a máscara */
        static const uint32_t fbps[5] = {0x00, 0x40, 0x70, 0x70, 0x0C};
        gGs.frame[ctx] = fbps[sorteia() % 5] | (uint64_t)8 << 16 | (uint64_t)(sorteia() % 5 == 0 ? 0x02 : 0x00) << 24 |
                         (uint64_t)(sorteia() % 3 == 0 ? 0xFF000000u : 0) << 32;
        break;
    }
    case 4: gGs.zbuf[ctx] = (sorteia() % 4 == 0 ? 0x40u : 0x0Cu) | (uint64_t)(sorteia() % 2) << 24 | (uint64_t)(sorteia() % 2) << 32; break;
    case 5: gGs.test[ctx] = (sorteia() % 2) | (uint64_t)(sorteia() % 2) << 14 | (uint64_t)(sorteia() % 2) << 16 |
                            (uint64_t)(sorteia() % 4) << 17 | (uint64_t)(sorteia() % 3) << 4; break;
    case 6: gGs.alpha[ctx] = (sorteia() % 3 == 0 ? 0x68u : sorteia() % 2 ? 0x44u : 0x54u) | (uint64_t)(sorteia() % 2 ? 0x80 : 0x40) << 32; break;
    case 7: gGs.clamp[ctx] = sorteia() % 4; break;
    case 8: gGs.scissor[ctx] = (uint64_t)(sorteia() % 2 ? 511 : 255) << 16 | (uint64_t)447 << 48; break;
    case 9: gGs.tex1[ctx] = (uint64_t)(sorteia() % 2) << 5; break;
    case 10: gGs.texa = (sorteia() % 2) ? 0x80 : 0; break;
    default: gGs.fba[ctx] = sorteia() % 2; break;
    }
}

static void mexe_mundo(void) {
    uint32_t k = sorteia() % 100;
    if (k < 25) { /* um envio: nas páginas das texturas e das paletas sorteadas, e numa vizinha */
        static const uint32_t pgs[9] = {0x80, 0x81, 0x90, 0x100, 0x180, 0x182, 0x40, 0x70, 0x85};
        uint32_t pg = pgs[sorteia() % 9];
        gGsPageGen[pg & 511]++;
        gGsPageEpoch++;
    } else if (k < 35) { /* um quadro novo */
        gGsFrame++;
        gsDrawCount = 0;
    } else if (k < 55 && gsTargetCount > 0) { /* a tabela de alvos */
        int t = (int)(sorteia() % (uint32_t)gsTargetCount);
        switch (sorteia() % 4) {
        case 0: gsTargets[t].cleared = !gsTargets[t].cleared; break;
        case 1: gsTargets[t].gen = gGsPageGen[gsTargets[t].fbp & 511]; break;
        case 2: gsTargets[t].stale = 1; break;
        default: (void)GsDraw_TargetGet(0x100 + sorteia() % 8, 1); break; /* vaga tomada (a tabela cheia) */
        }
    } else if (k < 80) { /* um lote da VU1 no meio: outro sLast e o sWholeFrame dele */
        GsDraw d;
        float us, vs;
        (void)draw_state((int)(sorteia() & 1), 0, 0, 1 + (int)(sorteia() % 3), &d, &us, &vs);
    } else if (k < 83) {
        gsWhite = gsWhite == 1 ? 2 : 1;
    } else if (k < 85) {
        sTexPackOn = !sTexPackOn;
    } else {
        gsFxOff = sorteia() % 32;
    }
}

static int sReferencia;
/* a primitiva direta: o que o GsGpu_Draw faz em volta do draw_state (o tipo pelo PRIM, como o vertex do gs_core.c) */
static int primitiva(int ctx, GsDraw *d, float *us, float *vs) {
    int t = (int)(gGs.prim & 7), type = t == 0 ? 0 : t == 1 || t == 2 ? 1 : t == 6 ? 6 : 3, r;
    if (sReferencia) { /* (a rodada A: a chamada de antes do GsGpu_Draw, sem passar pelo draw_state_gif) */
        r = draw_state(ctx, type == 1 ? 1 : type == 0 ? 2 : 0, type == 6, 0, d, us, vs);
    } else {
        r = DRAW_STATE_GIF(ctx, type, d, us, vs);
    }
    if (r) {
        gsTargets[d->target].draws++;
        gsTargets[d->target].gen = gGsPageGen[gsTargets[d->target].fbp & 511];
    }
    return r;
}

static uint64_t sDigA[PASSOS];
static uint32_t sDifEstrago;
static uint32_t sPrimsA;

static uint64_t digere(int r, const GsDraw *d, float us, float vs) {
    uint64_t h = 1469598103934665603ull;
    long last = sLast != NULL ? (long)(sLast - sTex) : -1;
    h = mistura(h, &r, sizeof(r));
    if (r) {
        h = mistura(h, d, sizeof(*d));
        h = mistura(h, &us, sizeof(us));
        h = mistura(h, &vs, sizeof(vs));
    }
    h = mistura(h, &last, sizeof(last));
    h = mistura(h, &sWholeFrame, sizeof(sWholeFrame));
    h = mistura(h, gsTargets, sizeof(gsTargets));
    h = mistura(h, &gsTargetCount, sizeof(gsTargetCount));
    h = mistura(h, sTex, sizeof(sTex[0]) * TEX_MODELO);
    h = mistura(h, &gsTexCount, sizeof(gsTexCount));
    h = mistura(h, &gsDrawCount, sizeof(gsDrawCount));
    h = mistura(h, sDrawsArr, sizeof(sDrawsArr[0]) * gsDrawCount);
    h = mistura(h, &gsSkipped, sizeof(gsSkipped));
    h = mistura(h, &gsDepthByteIsFog, sizeof(gsDepthByteIsFog));
    h = mistura(h, &sDepthClut, sizeof(sDepthClut));
    h = mistura(h, &sAlvosMuda, sizeof(sAlvosMuda));
    return h;
}

static void comeca(int chave, int confere) {
#ifdef TESTE_CENARIO_ESTADO
    memset(sEstCc, 0, sizeof(sEstCc));
    memset(sCcEst, 0, sizeof(sCcEst));
    sCcEnxConf = confere;
    sCcEnxEstraga = 0;
    sCcEstragos = 0;
#endif
    memset(&gGs, 0, sizeof(gGs));
    memset(gGsPageGen, 0, sizeof(gGsPageGen));
    memset(gsTargets, 0, sizeof(gsTargets));
    memset(sTex, 0, sizeof(sTex));
    memset(sDrawsArr, 0, sizeof(sDrawsArr));
    memset(&sGif, 0, sizeof(sGif));
    memset(sEstGif, 0, sizeof(sEstGif));
    memset(sEst, 0, sizeof(sEst));
    gGsPageEpoch = 0;
    gGsFrame = 1;
    gGsFbpEntregue = 0x00;
    gsDrawCount = 0;
    gsTargetCount = 0;
    gsTexCount = 0;
    gsWhite = 1;
    gsFxOff = 0;
    gsDepthByteIsFog = 0;
    gsSkipped = 0;
    sTexPackOn = 1;
    sAlvosMuda = 0;
    sWholeFrame = 0;
    sDepthClut = 0;
    sTexNovas = 0;
    sLast = NULL;
    sFalso.targetColor = alvo_cor;
    sAmbiente[0][0] = "BT3_GIF_ESTADO";
    sAmbiente[0][1] = chave ? "1" : "0";
    sAmbiente[1][0] = "BT3_GIF_ESTADO_CONFERE";
    sAmbiente[1][1] = confere ? "1" : "0";
    sSemente = 11;
}

static void rodada(int chave, int confere, int veneno, const char *nome) {
    uint32_t k, prims = 0, venenos = 0;
    comeca(chave, confere);
    sReferencia = !chave;
    for (k = 0; k < PASSOS; k++) {
        uint32_t o = sorteia() % 100;
        if (o < 12) {
            escreve_registrador();
            continue;
        }
        if (o < 22) {
            mexe_mundo();
            continue;
        }
        {
            GsDraw d;
            float us = -1.0f, vs = -1.0f;
            int ctx = (int)(sorteia() & 1), r;
            uint64_t h;
            memset(&d, 0xA5, sizeof(d));
#ifdef TESTE_CENARIO_ESTADO
            sCcEnxEstraga = veneno ? 2 : 0; /* (o estrago do próprio cc_estado) */
            (void)venenos;
            if (!chave) {
                r = draw_state(ctx, 0, 0, 2, &d, &us, &vs);
            } else {
                r = cc_estado(ctx, &d);
                if (sEstBase != sEst) {
                    falha("o cc_estado não pôs o sEstBase de volta na memória da VU1", k);
                }
            }
            if (r) { /* (o fecho do GsGpu_DrawVu4Corrida) */
                gsTargets[d.target].draws++;
                gsTargets[d.target].gen = gGsPageGen[gsTargets[d.target].fbp & 511];
            }
            us = vs = -1.0f; /* (o cc_estado não dá a escala: o GsGpu_DrawVu4Corrida não a lê) */
#else
            if (veneno && sEstGif[ctx].valido && ++venenos % 4 == 0) { /* (sem o sorteio: a sequência fica a da A) */
                sEstGif[ctx].d.pipeline ^= 1;
            }
            r = primitiva(ctx, &d, &us, &vs);
#endif
            h = digere(r, &d, us, vs);
            prims++;
            if (!chave) {
                sDigA[k] = h;
#ifdef TESTE_CENARIO_ESTADO
            } else if (veneno && sDigA[k] != h) {
                sDifEstrago++; /* (a D: o estrago chegou ao desenho) */
            } else if (sDigA[k] != h && !veneno) {
#else
            } else if (sDigA[k] != h) {
#endif
                falha("a primitiva saiu diferente da referência (o desenho, a escala, o sLast, o sWholeFrame, os alvos, o "
                      "cache ou os contadores)", k);
            }
        }
    }
    if (!chave) {
        sPrimsA = prims;
    }
    printf("%s: %u primitivas, %u pela memória, %u recusadas pelo draw_state, %u deram certo sem entrar na memória; "
           "conferidas %u, divergências %u (desenho %u, escala %u, sLast %u, sWholeFrame %u)\n", nome, (unsigned)prims,
           (unsigned)sGif.acertos, (unsigned)sGif.recusas, (unsigned)sGif.naoGuarda, (unsigned)sGif.conferidos,
           (unsigned)sGif.divergencias, (unsigned)sGif.divDesenho, (unsigned)sGif.divEscala, (unsigned)sGif.divLast,
           (unsigned)sGif.divInteira);
}

#ifdef TESTE_CENARIO_ESTADO
int main(void) {
    rodada(0, 0, 0, "A, a referência (o draw_state a cada corrida)");
    rodada(1, 0, 0, "B, pelas vagas");
    printf("   cc_estado: %u pedidos, %u pela memória, %u completos, %u recusados\n", sCcEst[0], sCcEst[1], sCcEst[2], sCcEst[3]);
    if (sCcEst[1] < sPrimsA / 4 || sCcEst[3] == 0) {
        falha("o sorteio não exercitou as vagas (poucos acertos ou nenhuma recusa)", PASSOS);
    }
    rodada(1, 1, 0, "C, com a conferência");
    printf("   cc_estado: %u acertos refeitos pelo draw_state completo, %u diferentes\n", sCcEst[4], sCcEst[5]);
    if (sCcEst[4] == 0 || sCcEst[5] != 0) {
        falha("a conferência não conferiu ou contou divergência nas vagas certas", PASSOS);
    }
    rodada(1, 1, 1, "D, com a conferência e o estrago do estado (BT3_CENARIO_ENXUTO_ESTRAGA=2)");
    printf("   cc_estado: %u acertos refeitos pelo draw_state completo, %u diferentes; %u passos com o desenho diferente do da A\n",
           sCcEst[4], sCcEst[5], sDifEstrago);
    if (sCcEst[5] == 0 || sDifEstrago == 0 || sCcEst[5] != sCcEst[1] / 7) {
        falha("a conferência não viu o estrago do estado, ou ele não chegou ao desenho, ou não foi um acerto em cada sete", PASSOS);
    }
    if (sFalhas) {
        printf("%d falhas\n", sFalhas);
        return 1;
    }
    printf("tudo certo\n");
    return 0;
}
#else
int main(void) {
    rodada(0, 0, 0, "A, sem a chave");
    rodada(1, 0, 0, "B, com a chave");
    if (sGif.acertos < sPrimsA / 4 || sGif.recusas == 0 || sGif.naoGuarda == 0) {
        falha("o sorteio não exercitou a memória (poucos acertos, nenhuma recusa ou nenhum desenho fora da memória)", PASSOS);
    }
    rodada(1, 1, 0, "C, com a conferência");
    if (sGif.conferidos == 0 || sGif.divergencias != 0) {
        falha("a conferência não conferiu ou contou divergência na memória certa", PASSOS);
    }
    rodada(1, 1, 1, "D, com a conferência e a memória envenenada");
    if (sGif.divergencias == 0 || sGif.divDesenho == 0) {
        falha("a conferência não viu a memória envenenada", PASSOS);
    }
    if (sFalhas) {
        printf("%d falhas\n", sFalhas);
        return 1;
    }
    printf("tudo certo\n");
    return 0;
}
#endif
