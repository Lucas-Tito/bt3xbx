/*
 * (BT3_ENTREGA_UNICA) O teste no host da entrega numa passada só (port/x360/include/entrega_unica.h e a cola do gs_d3d.cpp),
 * contra as quatro passadas de antes, as duas extraídas do gs_d3d.cpp como estão (entrega_unica_extrai.py), com o que elas
 * chamam fora delas trocado por registros (criar profundidade, criar a textura do turno, o diário).
 *
 *   teste_entrega_unica            o sorteio; sai com 0 só se tudo passou
 *
 * O sorteio monta listas de desenhos (da VU1 das três famílias e fora de 1 a 3, nativos 0 a 7, sem vértices, alvos dentro e
 * fora da tabela, pipelines com e sem escrita e teste de z, faixas de vértices que passam do quadro), com o par de buffers
 * pequeno (o que não cabe), com a VU1 direto, sem buffers, com a profundidade ligada e desligada e as vistas por turno em
 * todos os estados (desligadas, sem textura ainda, com textura do tamanho certo e do errado). Para cada lista: as quatro
 * passadas de antes e a única, cada uma do mesmo estado de partida; o plano da VU1 (o primeiro índice, e a origem e a
 * contagem dos que entraram no par), quantos couberam, o pedido e os máximos, o cleared, as profundidades pedidas, a
 * criação da textura do turno e o estado das vistas por turno têm de ser iguais. E a conferência (a única à parte, as
 * quatro valendo): 0 divergências, e o plano da VU1 da única envenenado num desenho contado. Montado pelo
 * port/x360/tools/teste_entrega_unica.sh, com os mutantes que têm de falhar.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define BT3_GS_ESPERAS 1
#include "gs_internal.h"
#include "gs_draw.h"

#ifndef LISTAS
#define LISTAS 20000
#endif
#define NDRAWS 400

/* ---- o que as passadas leem do gs_d3d.cpp ---- */
static int sVuCapV, sVuCapI;
static void *sVuVb[2];
static uint32_t sVuIni[MAX_DRAWS], sVuLo[MAX_DRAWS], sVuNv[MAX_DRAWS], sVuCabem;
static struct { unsigned vuMaxV[3], vuMaxI[3], vuMaxT[2]; } sConta;
static int sModoZ;
typedef struct Pipe { uint32_t key, bkey, wmask; int ztst, zwrite, topo, vu, fx; } Pipe;
static Pipe sPipes[1024];
static volatile int gVistasTurnoLigado, gVistasTurnoSem;
static void *sTurnoTex;
static int sTurnoW, sTurnoH, sAlvoW, sAlvoH;
unsigned gGsFrame;
static void Diario_Escrever(const char *f, ...) { (void)f; }

/* ---- o que elas chamam: registrado ---- */
static unsigned char sQuerVisto[MAX_TARGETS];
static int sProfChamadas, sTurnoCriado;
static void prof_cria_quer(const GsQuadro *q, const unsigned char *quer) {
    (void)q;
    memcpy(sQuerVisto, quer, MAX_TARGETS);
    sProfChamadas++;
}
static void turno_cria(void) {
    sTurnoCriado++;
}

#include "entrega_extraida.h"

static uint32_t sSemente;
static uint32_t sorteia(void) {
    sSemente = sSemente * 1103515245u + 12345u;
    return sSemente >> 8;
}
static int sFalhas;
static void falha(const char *o_que, uint32_t lista) {
    if (sFalhas < 10) {
        printf("FALHA: %s (lista %u)\n", o_que, (unsigned)lista);
    }
    sFalhas++;
}

static GsDraw sDraws[NDRAWS];
static uint32_t sFaixa[2 * NDRAWS];

/* o resultado de um caminho */
typedef struct Resultado {
    uint32_t ini[NDRAWS], lo[NDRAWS], nv[NDRAWS], cabem;
    unsigned maxV[3], maxI[3], maxT[2];
    unsigned char limpa[MAX_TARGETS], quer[MAX_TARGETS];
    int profChamadas, turnoCriado, turnoSem;
} Resultado;

typedef struct Partida {
    unsigned maxV[3], maxI[3], maxT[2];
    int turnoLigado, turnoSem, temTex, tw, th;
} Partida;

static void poe_partida(const Partida *p) {
    memcpy(sConta.vuMaxV, p->maxV, sizeof(p->maxV));
    memcpy(sConta.vuMaxI, p->maxI, sizeof(p->maxI));
    memcpy(sConta.vuMaxT, p->maxT, sizeof(p->maxT));
    gVistasTurnoLigado = p->turnoLigado;
    gVistasTurnoSem = p->turnoSem;
    sTurnoTex = p->temTex ? (void *)&sTurnoTex : NULL;
    sTurnoW = p->tw;
    sTurnoH = p->th;
    memset(sVuIni, 0xAB, sizeof(sVuIni));
    memset(sVuLo, 0xCD, sizeof(sVuLo));
    memset(sVuNv, 0xEF, sizeof(sVuNv));
    sVuCabem = 12345;
    memset(sQuerVisto, 0x77, sizeof(sQuerVisto));
    sProfChamadas = 0;
    sTurnoCriado = 0;
}

static void tira(const GsQuadro *q, const unsigned char *limpa, Resultado *r) {
    uint32_t n;
    memset(r, 0, sizeof(*r));
    for (n = 0; n < q->drawCount; n++) {
        r->ini[n] = sVuIni[n];
        if (sVuIni[n] != ~0u && q->vuJogo < 0) {
            r->lo[n] = sVuLo[n];
            r->nv[n] = sVuNv[n];
        }
    }
    r->cabem = sVuCabem;
    memcpy(r->maxV, sConta.vuMaxV, sizeof(r->maxV));
    memcpy(r->maxI, sConta.vuMaxI, sizeof(r->maxI));
    memcpy(r->maxT, sConta.vuMaxT, sizeof(r->maxT));
    memcpy(r->limpa, limpa, MAX_TARGETS);
    if (sProfChamadas) {
        memcpy(r->quer, sQuerVisto, MAX_TARGETS);
    }
    r->profChamadas = sProfChamadas;
    r->turnoCriado = sTurnoCriado;
    r->turnoSem = gVistasTurnoSem;
}

int main(void) {
    uint32_t k, n;
    static Resultado a, b;
    static unsigned char limpaA[MAX_TARGETS], limpaB[MAX_TARGETS];
    unsigned usados[6] = {0, 0, 0, 0, 0, 0};
    sEu.ini = (uint32_t *)malloc(MAX_DRAWS * 4);
    sEu.lo = (uint32_t *)malloc(MAX_DRAWS * 4);
    sEu.nv = (uint32_t *)malloc(MAX_DRAWS * 4);
    for (n = 0; n < 1024; n++) {
        sPipes[n].zwrite = (n % 3) != 0;
        sPipes[n].ztst = (n % 5) != 0 ? 1 + n % 3 : 0;
    }
    sSemente = 3;
    sAlvoW = 640;
    sAlvoH = 448;
    for (k = 0; k < LISTAS; k++) {
        GsQuadro q;
        Partida p;
        uint32_t nd = sorteia() % NDRAWS;
        memset(&q, 0, sizeof(q));
        for (n = 0; n < nd; n++) {
            GsDraw *d = &sDraws[n];
            uint32_t lo = sorteia() % 3000, larg = sorteia() % 200;
            memset(d, 0, sizeof(*d));
            d->vu = sorteia() % 3 == 0 ? 0 : (int)(sorteia() % 5);
            d->native = sorteia() % 4 != 0 ? 0 : (int)(sorteia() % 8);
            d->count = sorteia() % 8 == 0 ? 0 : sorteia() % 300;
            d->first = sorteia() % 10000;
            d->target = (int)(sorteia() % (MAX_TARGETS + 4)) - 2;
            d->pipeline = (int)(sorteia() % 1024);
            sFaixa[2 * n] = lo;
            sFaixa[2 * n + 1] = sorteia() % 10 == 0 ? lo - 1 - sorteia() % 5 : lo + larg; /* (às vezes o maior antes do menor) */
        }
        q.draws = sDraws;
        q.drawCount = nd;
        q.vuFaixa = sFaixa;
        q.vuVertCount = 2500 + sorteia() % 1000;
        q.vuJogo = sorteia() % 4 == 0 ? 0 : -1;
        q.targetCount = (int)(sorteia() % (MAX_TARGETS + 1));
        sVuCapV = sorteia() % 6 == 0 ? 0 : 500 + sorteia() % 5000;
        sVuCapI = 1000 + sorteia() % 20000;
        sVuVb[0] = sorteia() % 6 == 0 ? NULL : (void *)&sVuVb;
        sModoZ = (int)(sorteia() % 3);
        for (n = 0; n < 3; n++) {
            p.maxV[n] = sorteia() % 8000;
            p.maxI[n] = sorteia() % 30000;
        }
        p.maxT[0] = sorteia() % 20000;
        p.maxT[1] = sorteia() % 60000;
        p.turnoLigado = sorteia() % 4 != 0;
        p.turnoSem = sorteia() % 5 == 0;
        p.temTex = sorteia() % 3 == 0;
        p.tw = sorteia() % 4 == 0 ? 320 : 640;
        p.th = 448;
        /* as quatro de antes */
        poe_partida(&p);
        vu_plano(&q);
        laco_limpa(&q, limpaA);
        prof_garante(&q);
        turno_garante(&q);
        tira(&q, limpaA, &a);
        /* a única */
        poe_partida(&p);
        memset(limpaB, 0x55, sizeof(limpaB));
        entrega_unica(&q, limpaB);
        tira(&q, limpaB, &b);
        if (memcmp(&a, &b, sizeof(a)) != 0) {
            char m[200];
            snprintf(m, sizeof(m), "a passada única saiu diferente (plano %d, cabem %d, máximos %d, cleared %d, profundidades %d/%d, "
                     "turno %d/%d)", memcmp(a.ini, b.ini, sizeof(a.ini)) || memcmp(a.lo, b.lo, sizeof(a.lo)) ||
                     memcmp(a.nv, b.nv, sizeof(a.nv)), a.cabem != b.cabem, memcmp(a.maxV, b.maxV, sizeof(a.maxV)) ||
                     memcmp(a.maxI, b.maxI, sizeof(a.maxI)) || memcmp(a.maxT, b.maxT, sizeof(a.maxT)),
                     memcmp(a.limpa, b.limpa, sizeof(a.limpa)) != 0, a.profChamadas != b.profChamadas,
                     memcmp(a.quer, b.quer, sizeof(a.quer)) != 0, a.turnoCriado != b.turnoCriado, a.turnoSem != b.turnoSem);
            falha(m, k);
        }
        /* a conferência: a única à parte, as quatro valendo; 0 divergências, e a única envenenada é vista */
        {
            unsigned antes = sEu.divergentes, conf = sEu.conferidos;
            int veneno = nd > 0 && sorteia() % 4 == 0;
            poe_partida(&p);
            eu_confere_antes(&q);
            if (veneno) {
                sEu.ini[sorteia() % nd] ^= 1u;
            }
            vu_plano(&q);
            laco_limpa(&q, limpaB);
            prof_garante(&q);
            turno_garante(&q);
            eu_confere_depois(&q, limpaB);
            tira(&q, limpaB, &b);
            if (memcmp(&a, &b, sizeof(a)) != 0) {
                falha("com a conferência, as quatro de antes não valeram", k);
            }
            if (sEu.conferidos != conf + 1 || sEu.divergentes != antes + (unsigned)veneno) {
                falha(veneno ? "a conferência não viu o plano da VU1 envenenado" : "a conferência contou divergência na passada certa", k);
            }
        }
        usados[0] += a.cabem != 0 && q.vuJogo < 0;
        usados[1] += a.cabem != 0 && q.vuJogo >= 0;
        usados[2] += a.profChamadas != 0;
        usados[3] += a.turnoCriado != 0;
        usados[4] += a.turnoSem != p.turnoSem;
        for (n = 0; n < nd; n++) {
            if (a.ini[n] == ~0u && sDraws[n].vu >= 1 && sDraws[n].vu <= 3 && sDraws[n].native == 0 && sDraws[n].count != 0 &&
                sVuCapV != 0 && q.vuJogo < 0) {
                usados[5]++; /* (um que não coube) */
                break;
            }
        }
    }
    printf("%u listas: com o par %u, com a VU1 direto %u, profundidades pedidas %u, textura do turno criada %u, turno desligado pelo "
           "tamanho %u, com desenho que não coube %u\n", (unsigned)LISTAS, usados[0], usados[1], usados[2], usados[3], usados[4],
           usados[5]);
    for (n = 0; n < 6; n++) {
        if (usados[n] == 0) {
            falha("o sorteio não exercitou um dos casos", n);
        }
    }
    if (sFalhas) {
        printf("%d falhas\n", sFalhas);
        return 1;
    }
    printf("tudo certo\n");
    return 0;
}
