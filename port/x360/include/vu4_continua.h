/* (BT3_CENARIO_CONTINUA=1, padrão 0) A continuação do lote do cenário (programa 4, GsGpu_DrawVu4 no gs_draw.c) dentro do
   quadro.

   O cenário chega em lotes pequenos (South City, 13/11/2026: uns 4.400 lotes de ~9 vértices por quadro) que viram uns 36
   desenhos: quase todo lote tem o mesmo estado do GS e o mesmo uniforme do lote anterior e se junta ao desenho dele no
   vu_fecho. Cada lote refazia o estado (draw_state_vu: a memória do est_acerta e a cópia do desenho), montava o uniforme
   (304 bytes) e o comparava com o do desenho anterior, para no fim só somar os índices dele ao anterior. Isso custava uns
   5,5 ms por quadro da gravação.

   O lote que continua o anterior pula essa parte e grava como sempre os índices e os vértices (a cópia dos 48 bytes de cada
   um, que não muda), somando-os ao último desenho. Ele continua quando:
     - o lote anterior do programa 4 abriu ou estendeu o último desenho da lista, neste quadro, e nada veio depois: a lista
       tem o mesmo número de desenhos, o último termina nos índices gravados até agora, que são os mesmos do fim daquele
       lote, nos mesmos buffers;
     - a entrada do estado é a mesma: os registradores do contexto que o draw_state lê (os da chave do est_acerta: PRIM,
       TEX0, TEST, CLAMP, SCISSOR, FRAME, ZBUF, ALPHA, FBA, TEX1, TEXA, a tabela de alvos, a textura branca, a chave dos
       pacotes), o XYOFFSET (vai para o uniforme) e o contexto;
     - as constantes da VU (as 16 palavras da matriz de tela, vu.mem 0..3) são as mesmas: com elas, o XYOFFSET e o ZBUF
       iguais, o uniforme é o mesmo;
     - e, verificado no gs_draw.c (est_vale), a memória do estado vale como no acerto do est_acerta sem o texture_get (o
       alvo como textura e a textura do cache conferidos como lá), e o mesmo efeito dele (o sLast) é posto.
   O que custa a decisão é ler umas 40 palavras. Qualquer diferença manda o lote pelo caminho normal, que decide a junção
   como antes. BT3_CENARIO_CONFERE=1: no lote que continuaria, o caminho normal roda e confere se ele também juntaria ao
   último desenho (mesmo estado, índices contíguos, uniforme igual), contando as divergências (têm de dar 0).

   Só inteiros e memória, sem XDK: o teste no host (port/x360/tools/teste_continua.c) usa este arquivo como está. */
#ifndef VU4_CONTINUA_H
#define VU4_CONTINUA_H

#define V4_CHAVE_N 16 /* as palavras da entrada do estado (quem chama preenche) */

/* a decisão: 0 continua; senão o motivo da recusa */
#define V4_CONTINUA 0
#define V4_SEM_ANTERIOR 1 /* sem lote anterior guardado (o começo do quadro, um lote que não juntou, um descarte) */
#define V4_QUADRO 2
#define V4_DESENHO 3      /* outro desenho entrou na lista depois */
#define V4_INDICES 4      /* outros índices depois, ou o último desenho não termina neles */
#define V4_BUFFERS 5
#define V4_ESTADO 6       /* um registrador do GS, o contexto, os alvos */
#define V4_CONSTANTES 7   /* a câmera ou o objeto (a matriz de tela) */
#define V4_MEMORIA 8      /* (gs_draw.c) a memória do estado não vale sem o texture_get */
#define V4_VISTAS 9       /* (gs_draw.c) o lote reaproveitou os índices de um anterior (BT3_VISTAS_UNICO) */
#define V4_MOTIVOS 10

typedef struct V4Cont {
    int valido;
    uint32_t quadro, desenho, idxFim; /* o desenho que o lote anterior deixou por último e o fim dos índices dele */
    const void *bufV, *bufI;
    uint64_t chave[V4_CHAVE_N];
    uint32_t consts[16];
    /* contadores (quem lê zera) */
    uint32_t quadros, lotes, continuados, recusa[V4_MOTIVOS], conferidos, divergencias;
    uint64_t tiques;
} V4Cont;

static void v4_esquece(V4Cont *c) {
    c->valido = 0;
}

static void v4_zera(V4Cont *c) {
    uint32_t k;
    c->quadros = c->lotes = c->continuados = c->conferidos = c->divergencias = 0;
    for (k = 0; k < V4_MOTIVOS; k++) {
        c->recusa[k] = 0;
    }
    c->tiques = 0;
}

/* nDesenhos: os desenhos da lista agora; ultimoFim: first + count do último; nIdx: os índices gravados */
static int v4_decide(const V4Cont *c, uint32_t quadro, uint32_t nDesenhos, uint32_t ultimoFim, uint32_t nIdx,
                     const void *bufV, const void *bufI, const uint64_t *chave, const uint32_t *consts) {
    uint32_t k;
    if (!c->valido) {
        return V4_SEM_ANTERIOR;
    }
    if (quadro != c->quadro) {
        return V4_QUADRO;
    }
    if (nDesenhos != c->desenho + 1u) {
        return V4_DESENHO;
    }
    if (ultimoFim != nIdx || nIdx != c->idxFim) {
        return V4_INDICES;
    }
    if (bufV != c->bufV || bufI != c->bufI) {
        return V4_BUFFERS;
    }
    for (k = 0; k < V4_CHAVE_N; k++) {
        if (chave[k] != c->chave[k]) {
            return V4_ESTADO;
        }
    }
    for (k = 0; k < 16; k++) {
        if (consts[k] != c->consts[k]) {
            return V4_CONSTANTES;
        }
    }
    return V4_CONTINUA;
}

static void v4_conta(V4Cont *c, int motivo) {
    c->lotes++;
    if (motivo == V4_CONTINUA) {
        c->continuados++;
    } else {
        c->recusa[motivo]++;
    }
}

/* o lote que abriu ou estendeu o desenho `desenho` (o último da lista), cujos índices terminam em idxFim */
static void v4_grava(V4Cont *c, uint32_t quadro, uint32_t desenho, uint32_t idxFim, const void *bufV, const void *bufI,
                     const uint64_t *chave, const uint32_t *consts) {
    uint32_t k;
    c->valido = 1;
    c->quadro = quadro;
    c->desenho = desenho;
    c->idxFim = idxFim;
    c->bufV = bufV;
    c->bufI = bufI;
    for (k = 0; k < V4_CHAVE_N; k++) {
        c->chave[k] = chave[k];
    }
    for (k = 0; k < 16; k++) {
        c->consts[k] = consts[k];
    }
}

/* o lote que continuou: o último desenho agora termina em idxFim */
static void v4_estende(V4Cont *c, uint32_t idxFim) {
    c->idxFim = idxFim;
}

#endif
