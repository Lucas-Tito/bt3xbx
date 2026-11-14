/* (BT3_CENARIO_CONTINUA) A decisão de continuar o lote do cenário (port/x360/include/vu4_continua.h) numa simulação da
   gravação, sem jogo e sem XDK. Roda pelo teste_continua.sh, que também o vê falhar com a decisão estragada.

   O modelo: a gravação do GsGpu_DrawVu4 duas vezes, lado a lado, com a mesma sequência de eventos. A referência faz sempre o
   caminho normal: o estado do desenho sai da entrada do estado (os registradores, o contexto, os alvos) e da textura que o
   cache acharia (a geração da textura: muda quando a memória do GS muda sem mudar os registradores); o uniforme, das 16
   palavras da matriz de tela, do XYOFFSET e do ZBUF; o fecho junta ao último desenho com o mesmo estado, os índices
   contíguos e o mesmo uniforme, senão abre outro. A outra gravação decide pelo vu4_continua.h (com a memória do estado
   conferida como o est_vale do gs_draw.c: a geração da textura do lote anterior) e, quando continua, só soma os índices ao
   último desenho. Os outros eventos: um desenho de outra família no meio, um lote que reaproveita índices de antes (o
   BT3_VISTAS_UNICO), o descarte (as contagens voltam no mesmo jogo de buffers), o quadro novo (outro jogo de buffers) e um
   lote que não desenha (sem espaço).
   A prova, a cada evento: as duas listas iguais (cada desenho com o mesmo primeiro índice, a mesma contagem, o mesmo estado
   e o mesmo uniforme) e os mesmos índices e vértices gravados; e cada desenho lê pelos índices os vértices que os lotes dele
   mandaram (o dado de origem mudando entre os lotes).
   1. Casos à mão, com a decisão esperada: o mesmo lote; a câmera (a matriz) diferente; o dado de origem mudado; cada palavra
      da entrada do estado mudada; a textura recarregada com os mesmos registradores; um objeto que quebra (os destroços, um
      desenho de outra família no meio); o reaproveitamento das vistas; o quadro novo; o descarte; os buffers trocados; o
      lote sem espaço no meio.
   2. Quadros aleatórios com todos esses eventos.
   Saída 0: tudo certo. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../include/vu4_continua.h"

static uint32_t sSem = 20261114u;
static uint32_t al(void) {
    sSem = sSem * 1664525u + 1013904223u;
    return sSem >> 8;
}

#define CAPV 200000u
#define CAPI 600000u
#define MAXD 40000u
static unsigned falhas;
static int sQuieto; /* (o caso do limite: a falha esperada conta, mas não se escreve) */
#define FALHA(...) do { if (!sQuieto) { fprintf(stderr, "FALHA: " __VA_ARGS__); fprintf(stderr, "\n"); } falhas++; } while (0)

typedef struct {
    uint32_t first, count, vu;
    uint64_t estado, uniforme;
} Des;

/* uma gravação (a referência ou a que continua) */
typedef struct {
    int continua;
    Des des[MAXD];
    uint32_t nd, nv, ni;
    uint32_t *verts[3], *idx[3];
    int jogo;
    V4Cont c;
    uint64_t texGenAnterior; /* (a memória do estado: a geração da textura que o lote anterior achou) */
    int memValida;
} Grav;
static Grav ref, con;

/* a entrada do mundo, igual para as duas */
static uint64_t chave[V4_CHAVE_N];
static uint32_t consts[16];
static uint64_t texGen; /* a textura que o cache acharia para o TEX0 atual */
static uint32_t quadro;
static uint32_t entrada[64 * 12]; /* os vértices do lote (a vu.mem) */
static int semEstVale; /* (só no caso que mostra o limite: a decisão sem a conferência da memória do estado) */

static uint64_t mistura(uint64_t h, uint64_t x) {
    h ^= x + 0x9E3779B97F4A7C15ull + (h << 6) + (h >> 2);
    return h;
}
/* o draw_state: o estado do desenho pela entrada e pela textura achada */
static uint64_t estado_de(void) {
    uint64_t h = 1469598103934665603ull;
    uint32_t k;
    for (k = 0; k < V4_CHAVE_N; k++) {
        if (k == 11) {
            continue; /* (o XYOFFSET vai para o uniforme, não para o estado) */
        }
        h = mistura(h, chave[k]);
    }
    return mistura(h, texGen);
}
/* o uniforme: a matriz, o XYOFFSET e o ZBUF */
static uint64_t uniforme_de(void) {
    uint64_t h = 7;
    uint32_t k;
    for (k = 0; k < 16; k++) {
        h = mistura(h, consts[k]);
    }
    return mistura(mistura(h, chave[11]), chave[6]);
}

static void grav_inicia(Grav *g, int continua) {
    int k;
    memset(&g->c, 0, sizeof(g->c));
    g->continua = continua;
    g->nd = g->nv = g->ni = 0;
    g->jogo = 0;
    g->memValida = 0;
    for (k = 0; k < 3; k++) {
        if (g->verts[k] == NULL) {
            g->verts[k] = (uint32_t *)malloc((size_t)CAPV * 12 * 4);
            g->idx[k] = (uint32_t *)malloc((size_t)CAPI * 4);
        }
    }
}

/* um desenho aberto direto (outra família, ou o lote das vistas sem junção) */
static void abre(Grav *g, uint32_t first, uint32_t count, uint32_t vu, uint64_t estado, uint64_t uni) {
    if (g->nd > 0 && g->des[g->nd - 1].vu == vu && g->des[g->nd - 1].estado == estado && g->des[g->nd - 1].uniforme == uni &&
        g->des[g->nd - 1].first + g->des[g->nd - 1].count == first) {
        g->des[g->nd - 1].count += count;
        return;
    }
    g->des[g->nd].first = first;
    g->des[g->nd].count = count;
    g->des[g->nd].vu = vu;
    g->des[g->nd].estado = estado;
    g->des[g->nd].uniforme = uni;
    g->nd++;
}

/* os índices e os vértices de um lote de count vértices (a tira em triângulos) */
static uint32_t grava_tira(Grav *g, uint32_t count) {
    uint32_t i, first = g->ni, base = g->nv;
    for (i = 0; i + 2 < count; i++) {
        g->idx[g->jogo][g->ni++] = base + i;
        g->idx[g->jogo][g->ni++] = base + i + 1;
        g->idx[g->jogo][g->ni++] = base + i + 2;
    }
    memcpy(&g->verts[g->jogo][base * 12], entrada, count * 48);
    g->nv += count;
    return first;
}

/* o lote do programa 4 (o GsGpu_DrawVu4); devolve o motivo da decisão (V4_CONTINUA quando continuou), -1 na referência */
static int lote4(Grav *g, uint32_t count) {
    int m = -1;
    uint32_t first;
    if (g->nv + count > CAPV || g->ni + (count - 2) * 3 > CAPI || g->nd == MAXD) {
        return -2;
    }
    if (g->continua) {
        uint32_t fim = g->nd ? g->des[g->nd - 1].first + g->des[g->nd - 1].count : 0;
        m = v4_decide(&g->c, quadro, g->nd, fim, g->ni, g->verts[g->jogo], g->idx[g->jogo], chave, consts);
        if (m == V4_CONTINUA && !semEstVale && !(g->memValida && g->texGenAnterior == texGen)) {
            m = V4_MEMORIA; /* (o est_vale: a textura que o cache acharia mudou) */
        }
        v4_conta(&g->c, m);
        if (m == V4_CONTINUA) {
            Des *ul = &g->des[g->nd - 1];
            first = grava_tira(g, count);
            ul->count += g->ni - first;
            v4_estende(&g->c, g->ni);
            return m;
        }
        v4_esquece(&g->c);
    }
    /* o caminho normal: o estado, o uniforme, os índices e os vértices, o fecho */
    first = grava_tira(g, count);
    abre(g, first, g->ni - first, 2, estado_de(), uniforme_de());
    g->memValida = 1;
    g->texGenAnterior = texGen;
    if (g->continua) {
        const Des *ul = &g->des[g->nd - 1];
        if (ul->vu == 2 && ul->first + ul->count == g->ni && g->memValida) {
            v4_grava(&g->c, quadro, g->nd - 1, g->ni, g->verts[g->jogo], g->idx[g->jogo], chave, consts);
        } else {
            v4_esquece(&g->c);
        }
    }
    return m;
}

/* um desenho de outra família (os lutadores, os destroços de um objeto que quebra): outro estado, outro uniforme; a
   memória do estado do contexto passa a ser a dele */
static void outro(Grav *g, uint32_t count) {
    uint32_t first = grava_tira(g, count);
    abre(g, first, g->ni - first, 1, 0xABCDull + count, 0x1234ull);
    g->memValida = 0;
}
/* o lote do programa 4 que reaproveitou os índices de um anterior (BT3_VISTAS_UNICO): o fecho só junta se contíguo */
static void vistas(Grav *g) {
    uint32_t i, k = 0, first = 0, count = 0;
    for (i = 0; i < g->nd && k < 5; i++) {
        if (g->des[i].vu == 2 && g->des[i].count >= 3) {
            first = g->des[i].first;
            count = 3;
            k++;
        }
    }
    if (count == 0) {
        return;
    }
    if (g->continua) {
        v4_conta(&g->c, V4_VISTAS);
        v4_esquece(&g->c);
    }
    abre(g, first, count, 2, estado_de(), uniforme_de());
    g->memValida = 1;
    g->texGenAnterior = texGen;
}
static void descarte(Grav *g) {
    g->nd = g->nv = g->ni = 0;
    if (g->continua) {
        v4_esquece(&g->c);
    }
}
static void quadro_novo_g(Grav *g) {
    g->jogo = (g->jogo + 1) % 3;
    g->nd = g->nv = g->ni = 0;
    if (g->continua) {
        v4_esquece(&g->c);
        g->c.quadros++;
    }
}

/* ---- a prova ---- */
static unsigned sComparacoes;
static void compara(const char *onde) {
    uint32_t d, j;
    sComparacoes++;
    if (ref.nd != con.nd || ref.ni != con.ni || ref.nv != con.nv) {
        FALHA("%s: desenhos %u/%u, índices %u/%u, vértices %u/%u (referência/continuação)", onde, ref.nd, con.nd, ref.ni,
              con.ni, ref.nv, con.nv);
        return;
    }
    for (d = 0; d < ref.nd; d++) {
        const Des *a = &ref.des[d], *b = &con.des[d];
        if (a->first != b->first || a->count != b->count || a->vu != b->vu || a->estado != b->estado ||
            a->uniforme != b->uniforme) {
            FALHA("%s: desenho %u: first %u/%u, count %u/%u, estado %s, uniforme %s", onde, d, a->first, b->first, a->count,
                  b->count, a->estado == b->estado ? "igual" : "diferente", a->uniforme == b->uniforme ? "igual" : "diferente");
            return;
        }
    }
    if (memcmp(ref.idx[ref.jogo], con.idx[con.jogo], (size_t)ref.ni * 4) != 0 ||
        memcmp(ref.verts[ref.jogo], con.verts[con.jogo], (size_t)ref.nv * 48) != 0) {
        FALHA("%s: índices ou vértices gravados diferentes", onde);
        return;
    }
    for (j = 0; j < con.ni; j++) {
        if (con.idx[con.jogo][j] >= con.nv) {
            FALHA("%s: índice %u fora dos vértices", onde, j);
            return;
        }
    }
}

static void novos_vertices(void) {
    uint32_t k;
    for (k = 0; k < sizeof(entrada) / 4; k++) {
        entrada[k] = al();
    }
}
static void lote_ambos(uint32_t count, int quer, const char *caso) {
    int m;
    lote4(&ref, count);
    m = lote4(&con, count);
    if (quer >= 0 && m != quer) {
        FALHA("%s: motivo %d, esperado %d", caso, m, quer);
    }
    compara(caso);
}
static void quadro_ambos(void) {
    quadro++;
    quadro_novo_g(&ref);
    quadro_novo_g(&con);
}

static void casos(void) {
    uint32_t k;
    unsigned c0;
    grav_inicia(&ref, 0);
    grav_inicia(&con, 1);
    for (k = 0; k < V4_CHAVE_N; k++) {
        chave[k] = 0x1000u + k;
    }
    for (k = 0; k < 16; k++) {
        consts[k] = 0x3F800000u + k;
    }
    texGen = 1;
    quadro_ambos();
    novos_vertices();
    lote_ambos(9, V4_SEM_ANTERIOR, "o primeiro lote do quadro");
    lote_ambos(9, V4_CONTINUA, "o mesmo lote");
    novos_vertices();
    lote_ambos(12, V4_CONTINUA, "o dado de origem mudado (os vértices são outros, o estado e a câmera não)");
    consts[5] ^= 0x10u;
    lote_ambos(9, V4_CONSTANTES, "a câmera diferente");
    lote_ambos(9, V4_CONTINUA, "a câmera nova, de novo");
    consts[15] ^= 0x80000000u;
    lote_ambos(9, V4_CONSTANTES, "a última palavra da matriz diferente");
    consts[0] ^= 1u;
    lote_ambos(9, V4_CONSTANTES, "a primeira palavra da matriz diferente");
    lote_ambos(9, V4_CONTINUA, "a matriz nova, de novo");
    /* índices de fora no fim da lista, sem desenho (o último desenho não termina mais neles) */
    {
        Grav *gs[2];
        int q;
        gs[0] = &ref;
        gs[1] = &con;
        for (q = 0; q < 2; q++) {
            Grav *g = gs[q];
            g->idx[g->jogo][g->ni] = g->idx[g->jogo][g->ni + 1] = g->idx[g->jogo][g->ni + 2] = 0;
            g->ni += 3;
        }
    }
    lote_ambos(9, V4_INDICES, "índices gravados depois do último desenho");
    lote_ambos(9, V4_CONTINUA, "e o seguinte");
    for (k = 0; k < V4_CHAVE_N; k++) { /* (cada palavra da entrada do estado, mudada e depois de volta) */
        char caso[80];
        chave[k] ^= 4u;
        sprintf(caso, "a palavra %u da entrada do estado mudada", k);
        lote_ambos(9, V4_ESTADO, caso);
        lote_ambos(9, V4_CONTINUA, "a mesma entrada de novo");
        chave[k] ^= 4u;
        sprintf(caso, "a palavra %u de volta", k);
        lote_ambos(9, V4_ESTADO, caso);
    }
    texGen++;
    lote_ambos(9, V4_MEMORIA, "a textura recarregada com os mesmos registradores");
    lote_ambos(9, V4_CONTINUA, "a textura nova, de novo");
    outro(&ref, 6);
    outro(&con, 6);
    compara("um objeto que quebra: os destroços");
    lote_ambos(9, V4_DESENHO, "o lote depois dos destroços");
    lote_ambos(9, V4_CONTINUA, "e o seguinte");
    vistas(&ref);
    vistas(&con);
    compara("o lote das vistas");
    lote_ambos(9, V4_SEM_ANTERIOR, "o lote depois do das vistas");
    if (lote4(&ref, CAPV) != -2 || lote4(&con, CAPV) != -2) {
        FALHA("o lote sem espaço desenhou");
    }
    lote_ambos(9, V4_CONTINUA, "o lote depois de um sem espaço");
    quadro_ambos();
    lote_ambos(9, V4_SEM_ANTERIOR, "o quadro novo");
    lote_ambos(9, V4_CONTINUA, "o quadro novo, o segundo lote");
    descarte(&ref);
    descarte(&con);
    lote_ambos(9, V4_SEM_ANTERIOR, "o descarte");
    lote_ambos(9, V4_CONTINUA, "o descarte, o segundo lote");
    /* o quadro sem esquecer (o número do quadro e os buffers mudam) */
    quadro++;
    ref.jogo = (ref.jogo + 1) % 3;
    ref.nd = ref.nv = ref.ni = 0;
    con.jogo = (con.jogo + 1) % 3;
    con.nd = con.nv = con.ni = 0;
    lote_ambos(9, V4_QUADRO, "o quadro novo sem esquecer");
    /* os buffers trocados no mesmo quadro, com as contagens de antes (o que só a troca de buffers distingue) */
    lote_ambos(9, V4_CONTINUA, "antes da troca de buffers");
    ref.jogo = (ref.jogo + 1) % 3;
    con.jogo = (con.jogo + 1) % 3;
    memcpy(ref.idx[ref.jogo], ref.idx[(ref.jogo + 2) % 3], (size_t)ref.ni * 4);
    memcpy(con.idx[con.jogo], con.idx[(con.jogo + 2) % 3], (size_t)con.ni * 4);
    memcpy(ref.verts[ref.jogo], ref.verts[(ref.jogo + 2) % 3], (size_t)ref.nv * 48);
    memcpy(con.verts[con.jogo], con.verts[(con.jogo + 2) % 3], (size_t)con.nv * 48);
    {
        int m = v4_decide(&con.c, quadro, con.nd, con.des[con.nd - 1].first + con.des[con.nd - 1].count, con.ni,
                          con.verts[con.jogo], con.idx[con.jogo], chave, consts);
        if (m != V4_BUFFERS) {
            FALHA("os buffers trocados: motivo %d, esperado %d", m, V4_BUFFERS);
        }
    }
    /* o limite: sem a conferência da memória do estado (o est_vale), a textura recarregada passa */
    c0 = falhas;
    quadro_ambos();
    lote_ambos(9, -1, "limite: antes");
    texGen++;
    semEstVale = 1;
    sQuieto = 1;
    lote_ambos(9, -1, "limite: a textura recarregada sem o est_vale");
    sQuieto = 0;
    semEstVale = 0;
    printf("limite conhecido (a decisão sem a memória do estado conferida, a textura recarregada com os mesmos "
           "registradores): %s\n", falhas != c0 ? "as listas divergem, como esperado" : "passa (não deveria)");
    if (falhas == c0) {
        FALHA("o caso do limite não divergiu: o teste não vê a textura recarregada");
    } else {
        falhas = c0;
    }
}

static void aleatorio(unsigned nquadros) {
    unsigned f, e, nev;
    uint32_t k;
    quadro_ambos();
    for (f = 0; f < nquadros; f++) {
        quadro_ambos();
        nev = 200 + al() % 800;
        for (e = 0; e < nev; e++) {
            uint32_t r = al() % 1000;
            if (r < 40) {
                consts[al() % 16] ^= 1u << (al() % 32); /* (outro objeto ou a câmera) */
            } else if (r < 60) {
                k = al() % V4_CHAVE_N;
                chave[k] ^= 1u << (al() % 8); /* (um registrador) */
            } else if (r < 70) {
                texGen++;
            } else if (r < 90) {
                uint32_t cnt = 3 + al() % 20;
                outro(&ref, cnt);
                outro(&con, cnt);
                compara("aleatório, outro desenho");
            } else if (r < 100) {
                vistas(&ref);
                vistas(&con);
                compara("aleatório, vistas");
            } else if (r < 102) {
                descarte(&ref);
                descarte(&con);
            } else {
                if (al() % 3 == 0) {
                    novos_vertices();
                }
                lote_ambos(3 + al() % 30, -1, "aleatório");
            }
            if (falhas) {
                return;
            }
        }
    }
}

int main(void) {
    casos();
    printf("casos: %u lotes, %u continuados, %u falhas\n", con.c.lotes, con.c.continuados, falhas);
    if (falhas == 0) {
        v4_zera(&con.c);
        aleatorio(400);
        printf("aleatório: %u quadros, %u lotes, %u continuados; recusas: sem anterior %u, quadro %u, desenho %u, índices %u, "
               "buffers %u, estado %u, constantes %u, memória %u, vistas %u\n", con.c.quadros, con.c.lotes, con.c.continuados,
               con.c.recusa[V4_SEM_ANTERIOR], con.c.recusa[V4_QUADRO], con.c.recusa[V4_DESENHO], con.c.recusa[V4_INDICES],
               con.c.recusa[V4_BUFFERS], con.c.recusa[V4_ESTADO], con.c.recusa[V4_CONSTANTES], con.c.recusa[V4_MEMORIA],
               con.c.recusa[V4_VISTAS]);
        if (con.c.continuados < con.c.lotes / 2) {
            FALHA("continuou pouco: %u de %u", con.c.continuados, con.c.lotes);
        }
    }
    printf("%u comparações; %s\n", sComparacoes, falhas ? "FALHA" : "tudo certo");
    return falhas ? 1 : 0;
}
