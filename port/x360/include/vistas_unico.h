/* (BT3_VISTAS_UNICO) O lote da VU1 que reaproveita os vértices e os índices já gravados no quadro (gs_draw.c, GsGpu_DrawVu*).

   Na tela dividida (o Tag Team com quatro vistas, Battle_DrawSplit e BtlObjDraw_DrawLists) cada vista manda a cena inteira
   de novo: os mesmos lotes de cada parte de cada lutador e do estágio, desempacotados dos mesmos lugares da memória do jogo,
   com outra câmera. E o programa 0 manda cada lote duas vezes (as duas camadas do toon). A gravação copiava os vértices e
   escrevia os índices de cada um, e os 98304 vértices dos buffers (BT3_VU_VERTS) não bastavam: as vistas de baixo perdiam
   os lutadores (pendência 39).

   A identidade de um lote: a origem dos vértices na memória do jogo (vu_origem.h: todas as quadwords da região de entrada
   vieram do mesmo Unpack de cópia direta, contíguas), o número de quadwords e o tipo da cópia e dos índices (os 48 bytes
   como vieram, vu0 e vu4; a posição e a cor do vu6; os destroços, que pulam os triângulos marcados), dentro de um quadro (a geração; uma cadeia de DMA por quadro). Dentro de uma cadeia
   o jogo não reescreve o que ela lê (no PS2 a DMA lê enquanto o jogo já monta o quadro seguinte, e o jogo é feito para
   isso), então a mesma origem traz os mesmos bytes. A conferência leve (três palavras do bloco: a primeira, a do meio e a
   última) pega uma escrita do jogo fora dessa regra; a total (BT3_VISTAS_CONFERE: uma soma de 64 bits de todas as palavras
   do bloco, na entrada e em cada reaproveitamento) conta as divergências que a identidade e a conferência leve deixariam
   passar (tem de dar 0).

   O que vai junto: os mesmos bytes de entrada dão os mesmos vértices copiados e os mesmos índices (a tira vira triângulos
   só pelos sinalizadores dos vértices, que estão nos bytes, e pela base). Então o lote reaproveitado aponta o desenho para
   os índices do lote igual (first e count) e a faixa (lo, hi) dele; o que muda (o uniforme: câmera, ossos, luz, contexto,
   camada) é montado como sempre. O desenho só se junta ao anterior quando os índices dele continuam os do anterior
   (vv_contiguo): antes era sempre assim; com o reaproveitamento, não.

   (Desde 14/11/2026) Só nos quadros divididos. No quadro de uma vista (o 1x1) o reaproveitamento só pegava a segunda camada
   do toon e custava mais que poupava (South City, 13/11: a decisão e a origem 4,2 ms por quadro da gravação para 10,6 mil
   vértices não copiados). A gravação começa cada quadro com ele parado (a origem também: vo_ativa) e o liga quando o
   marcador VV_MARCA_DIVIDIDO chega, no começo da Battle_DrawSplit, antes de qualquer lote do quadro dividido.
   BT3_VISTAS_SEMPRE=1 volta ao de antes: ligado em todo quadro.

   Só inteiros e memória, sem XDK: o teste no host (port/x360/tools/teste_vistas.c) usa este arquivo como está. */
#ifndef VISTAS_UNICO_H
#define VISTAS_UNICO_H

#define VV_MARCA_DIVIDIDO 0x440 /* o marcador do quadro dividido (o VT_DIVIDIDO do vistas_turno.h) */

#define VV_TIPO_48 0  /* vu0 e vu4: os 48 bytes do vértice como vieram, todos os triângulos da tira */
#define VV_TIPO_VU6 1 /* vu6: de cada 64 bytes, a posição e a cor; sem os triângulos marcados */
#define VV_TIPO_48M 2 /* vu0 camada 4 (destroços): os 48 bytes, sem os triângulos marcados (os índices são outros) */
#define VV_SONDA 16u  /* vagas olhadas por procura */

typedef struct VvEntrada {
    const void *src;     /* a origem dos vértices na memória do jogo */
    uint32_t chave, gen; /* quadwords e tipo (vv_chave); o quadro */
    uint32_t base, first, icount, lo, hi; /* onde a gravação pôs: o primeiro vértice, os índices, a faixa */
    uint32_t marca[3];   /* a conferência leve */
} VvEntrada;

typedef struct VuVistas {
    VvEntrada *tab;      /* mascara + 1 vagas */
    uint64_t *soma;      /* (BT3_VISTAS_CONFERE) a soma de cada vaga; NULL sem a conferência total */
    uint32_t mascara, limite, ocupadas, gen;
    const void *bufV, *bufI; /* os buffers e as contagens depois da última gravação (vv_grava) */
    uint32_t nv, ni;
    int ativo;           /* 0: parado neste quadro (vv_quadro, vv_dividido); vv_decide não acha nada e vv_grava não grava */
    /* contadores (quem lê zera) */
    uint32_t quadros, lotes, reusos, semOrigem, novos, semVaga, marcaDif, conferidos, divergencias, pegasMarca;
    uint32_t vertsPoupados, idxPoupados;
    uint32_t quadrosAtivos; /* os quadros em que ele ligou (todos, com o sempre) */
} VuVistas;

static uint32_t vv_chave(uint32_t nq, int tipo) {
    return nq | (uint32_t)tipo << 16;
}

/* nada do que está na tabela vale mais (a geração das vagas) */
static void vv_geracao(VuVistas *v) {
    v->gen++;
    if (v->gen == 0) { /* (a volta da geração: as vagas recomeçam vazias) */
        memset(v->tab, 0, (size_t)(v->mascara + 1) * sizeof(VvEntrada));
        v->gen = 1;
    }
    v->ocupadas = 0;
}

/* um quadro novo */
static void vv_novo_quadro(VuVistas *v) {
    vv_geracao(v);
    v->quadros++;
}

/* o começo de um quadro na gravação: parado, ou ligado com sempre (BT3_VISTAS_SEMPRE=1). Devolve se ficou ligado. */
static int vv_quadro(VuVistas *v, int sempre) {
    vv_novo_quadro(v);
    v->ativo = sempre != 0;
    v->quadrosAtivos += (uint32_t)v->ativo;
    return v->ativo;
}

/* o marcador do quadro dividido: liga no resto do quadro. Devolve 1 se ligou agora (quem chama volta a anotar a origem). */
static int vv_dividido(VuVistas *v) {
    if (v->ativo) {
        return 0;
    }
    v->ativo = 1;
    v->quadrosAtivos++;
    return 1;
}

/* tamanho: potência de 2; soma: NULL ou tamanho posições. A tabela e a soma são de quem chama. */
static void vv_inicia(VuVistas *v, VvEntrada *tab, uint64_t *soma, uint32_t tamanho) {
    memset(v, 0, sizeof(*v));
    memset(tab, 0, (size_t)tamanho * sizeof(VvEntrada));
    v->tab = tab;
    v->soma = soma;
    v->mascara = tamanho - 1;
    v->limite = tamanho / 4 * 3;
    v->gen = 1;
    v->ativo = 1;
}

/* os contadores do trecho (o diário os lê e zera; a tabela fica) */
static void vv_zera(VuVistas *v) {
    v->quadros = v->lotes = v->reusos = v->semOrigem = v->novos = v->semVaga = 0;
    v->marcaDif = v->conferidos = v->divergencias = v->pegasMarca = 0;
    v->vertsPoupados = v->idxPoupados = 0;
    v->quadrosAtivos = 0;
}

static uint32_t vv_vaga_de(const void *src, uint32_t chave, uint32_t mascara) {
    uint32_t h = (uint32_t)((uintptr_t)src >> 4) * 2654435761u ^ chave * 0x85EBCA77u;
    return (h ^ (h >> 15)) & mascara;
}

static void vv_marca(const uint32_t *w, uint32_t nw, uint32_t m[3]) {
    m[0] = w[0];
    m[1] = w[nw / 2];
    m[2] = w[nw - 1];
}

/* a soma de todas as palavras do bloco, em duas faixas de 32 bits (a conferência total) */
static uint64_t vv_soma(const uint32_t *w, uint32_t nw) {
    uint32_t a = 0x811C9DC5u, b = 0x01000193u, k;
    for (k = 0; k < nw; k++) {
        a = (a ^ w[k]) * 16777619u;
        b = (b + w[k]) * 2246822519u;
        b ^= b >> 13;
    }
    return (uint64_t)a << 32 | b;
}

/* os buffers da gravação recomeçaram (outro jogo de buffers, ou as contagens voltaram, como no descarte): nada vale */
static void vv_buffers(VuVistas *v, const void *bufV, const void *bufI, uint32_t nv, uint32_t ni) {
    if (bufV != v->bufV || bufI != v->bufI || nv < v->nv || ni < v->ni) {
        vv_geracao(v);
        v->bufV = bufV;
        v->bufI = bufI;
        v->nv = nv;
        v->ni = ni;
    }
}

/* A decisão. src: a origem (vo_consulta) ou NULL; w, nw: as palavras do bloco de entrada (a região da vu.mem); nverts: os
   vértices do lote; bufV, bufI, nv, ni: os buffers e as contagens da gravação agora. Devolve a vaga a reaproveitar, ou NULL;
   em *vaga, onde gravar o lote depois da cópia (vv_grava; NULL: não grava) e em *soma a soma dele (com a conferência). */
static const VvEntrada *vv_decide(VuVistas *v, const void *src, uint32_t chave, const uint32_t *w, uint32_t nw,
                                  uint32_t nverts, const void *bufV, const void *bufI, uint32_t nv, uint32_t ni,
                                  VvEntrada **vaga, uint64_t *soma) {
    uint32_t i, s, m[3];
    VvEntrada *e;
    *vaga = NULL;
    *soma = 0;
    if (!v->ativo) {
        return NULL;
    }
    vv_buffers(v, bufV, bufI, nv, ni);
    v->lotes++;
    if (src == NULL || nw == 0) {
        v->semOrigem++;
        return NULL;
    }
    i = vv_vaga_de(src, chave, v->mascara);
    for (s = 0; s < VV_SONDA; s++, i = (i + 1) & v->mascara) {
        e = &v->tab[i];
        if (e->gen != v->gen) { /* (vaga livre: a origem não está no quadro) */
            if (v->ocupadas < v->limite) {
                *vaga = e;
            }
            break;
        }
        if (e->src == src && e->chave == chave) {
            int marcaIgual;
            vv_marca(w, nw, m);
            marcaIgual = m[0] == e->marca[0] && m[1] == e->marca[1] && m[2] == e->marca[2];
            *vaga = e; /* (se não servir, o lote novo toma o lugar) */
            if (v->soma != NULL) {
                *soma = vv_soma(w, nw);
                v->conferidos++;
                if (*soma != v->soma[e - v->tab]) {
                    if (marcaIgual) {
                        v->divergencias++; /* (a identidade e a marca diriam igual com bytes diferentes) */
                    } else {
                        v->pegasMarca++;
                    }
                    return NULL;
                }
            }
            if (!marcaIgual) {
                v->marcaDif++;
                return NULL;
            }
            if (e->base + nverts > nv || e->first + e->icount > ni) { /* (não deveria: a geração já cuida) */
                v->semOrigem++;
                return NULL;
            }
            v->reusos++;
            v->vertsPoupados += nverts;
            v->idxPoupados += e->icount;
            return e;
        }
    }
    if (*vaga == NULL) {
        v->semVaga++;
    }
    return NULL;
}

/* Depois da cópia de um lote que não reaproveitou: guarda onde ele ficou (vaga de vv_decide, ou NULL) e as contagens. */
static void vv_grava(VuVistas *v, VvEntrada *vaga, const void *src, uint32_t chave, const uint32_t *w, uint32_t nw,
                     uint64_t soma, uint32_t base, uint32_t first, uint32_t icount, uint32_t lo, uint32_t hi, uint32_t nv,
                     uint32_t ni) {
    if (!v->ativo) {
        return;
    }
    v->nv = nv;
    v->ni = ni;
    if (vaga == NULL) {
        return;
    }
    if (vaga->gen != v->gen) {
        v->ocupadas++;
        v->novos++;
    }
    vaga->src = src;
    vaga->chave = chave;
    vaga->gen = v->gen;
    vaga->base = base;
    vaga->first = first;
    vaga->icount = icount;
    vaga->lo = lo;
    vaga->hi = hi;
    vv_marca(w, nw, vaga->marca);
    if (v->soma != NULL) {
        v->soma[vaga - v->tab] = soma != 0 ? soma : vv_soma(w, nw);
    }
}

/* o desenho que se junta ao anterior tem de continuar os índices dele */
static int vv_contiguo(uint32_t antFirst, uint32_t antCount, uint32_t first) {
    return antFirst + antCount == first;
}

#endif
