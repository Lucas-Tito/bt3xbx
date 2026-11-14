/* (BT3_ENTREGA_UNICA=1, padrão 0) A entrega do quadro numa passada só pelos desenhos (gs_d3d.cpp, entrega).

   O custo: na entrega, com a gravação parada esperando, a lista de desenhos do quadro era andada cinco vezes: o cleared
   da gravação no desenho_entrega do gs_draw.c (que o backend refaz do zero logo depois: o resultado ia fora), o vu_plano
   (o que cabe no par de buffers da VU1), o cleared do backend, as profundidades que faltam (prof_garante) e a procura das
   nativas das vistas por turno (turno_garante, que anda a lista inteira enquanto não acha nenhuma). No Tag Team em quatro
   vistas são uns 5.000 desenhos de uns 130 bytes por quadro, já fora do cache quando a entrega começa: as cinco passadas
   custavam uns 3,3 ms da gravação por quadro de luta (perfil do console, 14/11: desenho_entrega 1,18 ms próprio, vu_plano
   0,83, entrega 0,55, prof_garante 0,52, turno_garante 0,23), quase tudo faltas de cache.

   Aqui as quatro do backend viram uma, com a linha do desenho seguinte pedida antes (dcbt), e a do gs_draw.c não é feita
   quando o backend tem a entrega (o cleared dela era apagado pelo memset da entrega). Por desenho, na ordem da lista, as
   mesmas contas de cada passada, que só dependem do próprio desenho e dos acumuladores que andam na ordem da lista (o que
   já entrou no par de buffers): o resultado é o mesmo das passadas separadas. As decisões que vêm depois (criar as
   profundidades, a textura das vistas por turno, as vagas sem textura) ficam com o gs_d3d.cpp, com o mesmo quer[] e a
   mesma resposta da procura.

   Quem inclui define EU_PIPE_Z(p): 1 se o pipeline p escreve e testa a profundidade (o critério do prof_garante). Só
   inteiros e memória. O teste no host: port/x360/tools/teste_entrega_unica.sh. */
#ifndef ENTREGA_UNICA_H
#define ENTREGA_UNICA_H

#if defined(PORT_X360)
#define EU_PEDE(p) __dcbt(0, (p)) /* (o intrínseco do cl, do ppcintrinsics.h que o xtl.h do gs_d3d.cpp já traz) */
#else
#define EU_PEDE(p) ((void)(p))
#endif
#define EU_ADIANTE 6 /* desenhos pedidos adiante */

typedef struct EuEntrada {
    const GsDraw *draws;
    uint32_t drawCount;
    const uint32_t *vuFaixa; /* 2 por desenho: o menor e o maior vértice (gs_draw.c, vu_faixa) */
    int vuJogo;              /* >= 0: BT3_VU1_DIRETO (tudo cabe, na posição da lista) */
    uint32_t vuVertCount, capV, capI;
    int semBuffers;   /* 1: sem o par de buffers (os da VU1 de fora, sem conta) */
    int targetCount;  /* (prof_garante) */
    int modoZ;        /* (prof_garante) 0: não procura */
    int procuraTurno; /* (turno_garante) 1: procura as nativas 6 e 7 */
} EuEntrada;

typedef struct EuSaida {
    uint32_t *vuIni, *vuLo, *vuNv; /* drawCount posições (as do gs_d3d.cpp) */
    uint32_t cabem, pedV[3], pedI[3];
    unsigned char limpa[MAX_TARGETS], quer[MAX_TARGETS];
    int achouTurno;
} EuSaida;

static void eu_passada(const EuEntrada *e, EuSaida *s) {
    uint32_t n, nv = 0, ni = 0;
    memset(s->limpa, 0, sizeof(s->limpa));
    memset(s->quer, 0, sizeof(s->quer));
    memset(s->pedV, 0, sizeof(s->pedV));
    memset(s->pedI, 0, sizeof(s->pedI));
    s->cabem = 0;
    s->achouTurno = 0;
    for (n = 0; n < e->drawCount; n++) {
        const GsDraw *d = &e->draws[n];
        if (n + EU_ADIANTE < e->drawCount) {
            EU_PEDE(&e->draws[n + EU_ADIANTE]);
        }
        /* o vu_plano */
        s->vuIni[n] = ~0u;
        if (!e->semBuffers && d->vu >= 1 && d->vu <= 3 && d->native == 0 && d->count != 0) {
            uint32_t f = (uint32_t)d->vu - 1, lo = e->vuFaixa[2 * n], hi = e->vuFaixa[2 * n + 1];
            s->pedV[f] += hi >= lo ? hi - lo + 1 : 0;
            s->pedI[f] += d->count;
            if (e->vuJogo >= 0) {
                s->vuIni[n] = d->first;
                s->cabem++;
            } else if (!(hi >= e->vuVertCount || hi - lo + 1 > e->capV - nv || d->count > e->capI - ni)) {
                s->vuIni[n] = ni;
                s->vuLo[n] = lo;
                s->vuNv[n] = hi - lo + 1;
                nv += hi - lo + 1;
                ni += d->count;
                s->cabem++;
            }
        }
        /* o cleared do backend: todo alvo com desenho não nativo que vai ser feito (o da VU1 que não coube não conta) */
        if (d->native == 0 && d->target >= 0 && d->target < MAX_TARGETS && !(d->vu && s->vuIni[n] == ~0u)) {
            s->limpa[d->target] = 1;
        }
        /* o prof_garante: os alvos em que algum desenho escreve e testa z */
        if (e->modoZ && d->native == 0 && d->count != 0 && d->target >= 0 && d->target < e->targetCount &&
            EU_PIPE_Z(d->pipeline)) {
            s->quer[d->target] = 1;
        }
        /* o turno_garante: alguma nativa das vistas por turno */
        if (e->procuraTurno && (d->native == 6 || d->native == 7)) {
            s->achouTurno = 1;
        }
    }
}

#endif
