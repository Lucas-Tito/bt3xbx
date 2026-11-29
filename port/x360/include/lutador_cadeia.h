/* (BT3_LUTADOR_CADEIA=1, padrão 0) A cadeia de uma parte de um lutador compilada uma vez e repetida nos quadros seguintes
   (gs_vu1.c, GsVu1_LutadorCadeia; gs_draw.c, GsGpu_LcEstado e GsGpu_LcDesenha). O par do cenario_cadeia.h (o programa 4)
   para os programas 0 (a parte desenhada com o toon, duas camadas por lote) e 2 (a mesma parte numa cor só: a sombra
   chapada e a silhueta).

   O lutador (ObjDraw_DrawParts, src/sys/gfxm_d_c.c) manda por parte visível um CALL da lista do quadro para a cadeia da
   parte, que mora no arquivo do modelo (ObjDrawPart.chain, part + 0x60) e não muda: Vu1Pkt_CallProg0 e Vu1Pkt_CallProg2
   (src/sys/vu1_packet.c) chamam a MESMA cadeia, com outro double buffer (BASE 0x22 e OFFSET 0x1EF no programa 0, 0x13 e
   0x1F6 no 2). O que depende do quadro fica no pacote do CALL: as matrizes dos ossos, a luz, a cor e a tela (as constantes
   do UNPACK do próprio CALL, abaixo do BASE). A cadeia é uma etiqueta RET cujo fluxo VIF só tem NOP, MSCNT e UNPACK V4-32
   relativos ao TOPS: por lote, o cabeçalho (cinco quadwords: a etiqueta A+D, o TEX0 da camada 0, o TEX0 da camada 1 e as
   duas etiquetas da tira, com a contagem e o PRIM) num UNPACK e os vértices (três quadwords cada) no seguinte. Nos 1.594
   modelos do BT4 (B14 Rev2) são 79.791 cadeias, todas nessa forma fora 2 truncadas; 12 lotes por cadeia e 12,6 vértices
   por lote em média, 3,5 lotes seguidos com o mesmo cabeçalho (a corrida). No Tag Team de quatro vistas são uns 140 CALLs
   de cada programa e uns 1.450 lotes de cada por quadro, cada lote pago inteiro na gravação (o VIF, o Unpack, a chamada da
   VU1, o hle_program0 com dois Gs_Gif, dois PRIM e dois GsGpu_DrawVu0, cada um com a busca das vistas, o estado, o
   uniforme e o fecho).

   A compilação (lc_compila) lê o fluxo uma vez e guarda: os códigos VIF e as posições deles, os lotes (o deslocamento do
   cabeçalho e o dos vértices na cadeia e a contagem) e as corridas (lotes seguidos com o mesmo cabeçalho fora as
   contagens). Por double buffer (a variante: um por programa), o estado que a cadeia deixa: o TOP, o TOPS e o DBF e a
   imagem final da memória da VU1 (de onde veio a última escrita de cada quadword que a cadeia toca). Os lotes têm de sair
   os mesmos nas duas variantes (os UNPACKs relativos ao TOPS, nenhum caindo nas constantes nem passando da memória).

   A repetição confere antes (lc_verifica) todos os bytes da cadeia de que a compilação dependeu: a etiqueta, cada código
   VIF na sua posição e os cinco quadwords de cabeçalho de cada lote, com as duas contagens. Os vértices não se conferem: a
   repetição os copia da cadeia como estão, como o Unpack e o GsGpu_DrawVu0 copiariam. Cada lote ainda vira os mesmos
   desenhos do caminho normal (as duas camadas alternadas), na mesma ordem: o que a repetição poupa é o caminho até eles.

   Só inteiros e memória, C89, sem XDK: o cl do 360 (pelo c89.py) e o teste no host (port/x360/tools/teste_lutador.c) usam
   este arquivo como está. Quem inclui define LC_PKT64 (a ordem das metades de um u64 de pacote, PS2_PKT64). */
#ifndef LUTADOR_CADEIA_H
#define LUTADOR_CADEIA_H

#ifndef LC_PKT64
#define LC_PKT64(x) (x)
#endif

/* os motivos de recusa (LcEntrada.recusa para a cadeia, LcVariante.recusa para um double buffer) */
#define LC_OK 0
#define LC_NAO_RET 1      /* a etiqueta não é um RET (id 6) */
#define LC_CODIGO 2       /* um código VIF que o caminho normal executaria (fora NOP, MSCNT, UNPACK V4-32 e os ignorados) */
#define LC_TRUNCADA 3     /* um UNPACK passa do fim da cadeia (o caminho normal leria a etiqueta seguinte) */
#define LC_LOTE 4         /* um lote que o hle recusa (menos de 3 vértices, passa de 1024) ou com as contagens diferentes */
#define LC_ORIGEM 5       /* um lote cujo cabeçalho ou cujos vértices não vieram, cada um contíguo, de UNPACKs desta cadeia */
#define LC_CONSTANTES 6   /* um UNPACK abaixo do BASE (as constantes do CALL, que o uniforme lê) */
#define LC_GRANDE 7       /* a cadeia não cabe nas áreas */
#define LC_CABECALHO 8    /* o +0 não é a etiqueta A+D de um registrador, ou o +1 / +2 não escrevem o TEX0 do contexto da camada */
#define LC_VAZIA 9        /* nenhum MSCNT */
#define LC_RELATIVO 10    /* um UNPACK sem o TOPS (o endereço absoluto: os lotes dependeriam do double buffer) */
#define LC_VARIANTE 11    /* o outro double buffer não dá os mesmos lotes */
#define LC_RECUSAS 12

#define LC_QW 1024u
#define LC_SEM 0xFFFFFFFFu
#define LC_MAX_LOTES 512u /* por cadeia */
#define LC_CAB 5u         /* quadwords do cabeçalho de um lote */

typedef struct LcLote {
    uint32_t off;          /* bytes da etiqueta ao +0 do lote (os cinco quadwords do cabeçalho, contíguos) */
    uint32_t voff;         /* bytes da etiqueta ao +5 (os vértices, contíguos; nos modelos vêm do UNPACK seguinte) */
    uint32_t count;        /* vértices */
    /* (a gravação) a primeira emissão dos índices e dos vértices do lote no quadro: a camada 1, as outras vistas e o
       programa 2 apontam para lá */
    uint32_t quadro, first, icount, lo, hi;
} LcLote;

typedef struct LcCorrida {
    uint64_t cab[10];      /* +0 a +4 do primeiro lote, com as duas contagens zeradas (LC_PKT64) */
    uint32_t lote, nlotes; /* os lotes dela (o primeiro relativo à entrada) */
} LcCorrida;

typedef struct LcCodigo {
    uint32_t pos;          /* palavras da etiqueta ao código */
    uint32_t codigo;
} LcCodigo;

typedef struct LcImagem {
    uint32_t vu, nq, off;  /* nq quadwords da memória da VU1 a partir de vu, copiadas da cadeia a partir de off bytes */
} LcImagem;

typedef struct LcVariante {
    uint32_t base, ofst;   /* o double buffer do CALL */
    uint32_t usada;        /* 0 a vaga livre */
    uint32_t recusa;       /* LC_OK ou o motivo, só deste double buffer */
    uint32_t top, tops, dbf;
    uint32_t imagem, nimagem;
} LcVariante;

typedef struct LcEntrada {
    const uint32_t *cadeia;   /* a etiqueta RET (a chave) */
    uint32_t tag[4];          /* a etiqueta como estava na compilação */
    uint32_t tte;             /* o TTE da compilação */
    uint32_t recusa;          /* LC_OK ou o motivo (vale para as duas variantes, até a etiqueta mudar) */
    uint32_t nlotes, ncorridas, ncodigos;
    uint32_t lotes, corridas, codigos; /* o primeiro de cada um nas áreas */
    uint32_t nv, ni;          /* vértices e índices de todos os lotes */
    LcVariante var[2];
    uint32_t quadroRecusa;    /* (para o diário) */
    uint32_t verificada;      /* (BT3_LUTADOR_RAPIDO) o quadro da última verificação ou compilação; 0 nenhum */
} LcEntrada;

/* as áreas de todas as entradas; cheias, tudo recomeça (lc_zera) */
typedef struct LcAreas {
    LcEntrada *ent;
    uint32_t *tab;            /* índice + 1 da entrada, 0 vazio (endereçamento aberto) */
    LcLote *lote;
    LcCorrida *corr;
    LcCodigo *cod;
    LcImagem *img;
    uint32_t maxEnt, mascara, maxLote, maxCorr, maxCod, maxImg;
    uint32_t nEnt, nLote, nCorr, nCod, nImg;
    uint32_t zeradas;         /* quantas vezes encheu */
    uint32_t origem[LC_QW];   /* (a compilação) a última escrita de cada quadword, em bytes da etiqueta; LC_SEM */
} LcAreas;

static void lc_zera(LcAreas *a) {
    memset(a->tab, 0, (size_t)(a->mascara + 1) * sizeof(uint32_t));
    a->nEnt = a->nLote = a->nCorr = a->nCod = a->nImg = 0;
}

static uint32_t lc_balde(const LcAreas *a, const uint32_t *cadeia) {
    uint32_t h = (uint32_t)((uintptr_t)cadeia >> 4);
    h ^= h >> 13;
    h *= 0x9E3779B1u;
    return (h >> 7) & a->mascara;
}

/* a entrada da cadeia, ou NULL */
static LcEntrada *lc_acha(LcAreas *a, const uint32_t *cadeia) {
    uint32_t k = lc_balde(a, cadeia), i;
    for (;;) {
        i = a->tab[k];
        if (i == 0) {
            return NULL;
        }
        if (a->ent[i - 1].cadeia == cadeia) {
            return &a->ent[i - 1];
        }
        k = (k + 1) & a->mascara;
    }
}

/* a vaga de uma cadeia nova (nunca cheia: as entradas param em três quartos da tabela), ou NULL se as entradas acabaram */
static LcEntrada *lc_nova(LcAreas *a, const uint32_t *cadeia) {
    uint32_t k = lc_balde(a, cadeia);
    LcEntrada *e;
    if (a->nEnt >= a->maxEnt || a->nEnt >= (a->mascara + 1) / 4 * 3) {
        return NULL;
    }
    while (a->tab[k] != 0) {
        k = (k + 1) & a->mascara;
    }
    e = &a->ent[a->nEnt++];
    a->tab[k] = a->nEnt;
    memset(e, 0, sizeof(*e));
    e->cadeia = cadeia;
    return e;
}

static uint64_t lc_u64(const unsigned char *p) {
    uint64_t v;
    memcpy(&v, p, 8);
    return v;
}

/* uma etiqueta da tira (+3 ou +4) com a contagem zerada, na ordem da memória */
static uint64_t lc_sem_contagem(uint64_t bruto) {
    return LC_PKT64(LC_PKT64(bruto) & ~(uint64_t)0x7FFF);
}

/* um código que o vif() do gs_core.c não executa (o default do switch dele, abaixo de 0x60) */
static int lc_ignorado(uint32_t cmd) {
    switch (cmd) {
    case 0x01: case 0x02: case 0x03: case 0x04: case 0x05: case 0x14: case 0x15: case 0x17: case 0x20: case 0x30: case 0x31:
    case 0x4A: case 0x50: case 0x51:
        return 0;
    default:
        return cmd < 0x60;
    }
}

/* o cabeçalho (cab[0..9], na ordem da memória) é o que o caminho rápido supõe: o +0 a etiqueta A+D de um registrador sem
   PRIM (o Gs_Gif do hle escreve só o registrador do dado), o +1 e o +2 o TEX0 do contexto da camada 0 e o da camada 1, em
   contextos diferentes (então o estado de cada camada só depende do próprio TEX0 e do próprio PRIM) */
static int lc_cabecalho_ok(const uint64_t *cab) {
    uint64_t t0 = LC_PKT64(cab[0]), t0h = LC_PKT64(cab[1]);
    uint32_t r1 = (uint32_t)(LC_PKT64(cab[3]) & 0xFF), r2 = (uint32_t)(LC_PKT64(cab[5]) & 0xFF);
    uint32_t c0 = (uint32_t)((LC_PKT64(cab[6]) >> 56) & 1), c1 = (uint32_t)((LC_PKT64(cab[8]) >> 56) & 1);
    if ((t0 & 0x7FFF) != 1 || ((t0 >> 46) & 1) != 0 || ((t0 >> 58) & 3) != 0 || ((t0 >> 60) & 15) != 1 || (t0h & 0xF) != 0xE) {
        return 0;
    }
    return (r1 == 6 || r1 == 7) && (r2 == 6 || r2 == 7) && r1 - 6 == c0 && r2 - 6 == c1 && c0 != c1;
}

/* Compila a cadeia na variante vi da entrada e (o double buffer base, ofst de entrada: TOPS = base e DBF 0, o que o OFFSET do
   CALL deixa; o TTE do canal). A primeira variante (a entrada sem lotes) grava os códigos, os lotes e as corridas; a outra
   confere que dá os mesmos lotes. Devolve LC_OK ou o motivo: da cadeia em e->recusa (a primeira variante) ou só da variante
   em e->var[vi].recusa. As áreas cheias: LC_GRANDE (quem chama zera e tenta de novo). */
static uint32_t lc_compila(LcAreas *a, LcEntrada *e, uint32_t vi, uint32_t base, uint32_t ofst, int tte) {
    const uint32_t *w = e->cadeia;
    const unsigned char *b = (const unsigned char *)w;
    LcVariante *v = &e->var[vi];
    int primeira = e->nlotes == 0;
    uint32_t qwc, pos, fim, tops, dbf = 0, top = 0, nl = 0, k, q, recusa = LC_OK;
    uint32_t nl0 = a->nLote, nc0 = a->nCorr, nd0 = a->nCod, ni0 = a->nImg;
    LcCorrida *c = NULL;

    base &= 0x3FF;
    ofst &= 0x3FF;
    tops = base;
    memset(v, 0, sizeof(*v));
    v->base = base;
    v->ofst = ofst;
    v->usada = 1;
    if (primeira) {
        memcpy(e->tag, w, 16);
        e->tte = (uint32_t)(tte != 0);
        e->recusa = LC_OK;
        e->ncorridas = e->ncodigos = 0;
        e->nv = e->ni = 0;
        e->lotes = nl0;
        e->corridas = nc0;
        e->codigos = nd0;
        if (((w[0] >> 28) & 7) != 6) {
            e->recusa = LC_NAO_RET;
            return e->recusa;
        }
    }
    qwc = w[0] & 0xFFFF;
    pos = tte ? 2 : 4;
    fim = 4 + qwc * 4;
    for (q = 0; q < LC_QW; q++) {
        a->origem[q] = LC_SEM;
    }
    while (pos < fim && recusa == LC_OK) {
        uint32_t codigo = w[pos], cmd = (codigo >> 24) & 0x7F, num = (codigo >> 16) & 0xFF, imm = codigo & 0xFFFF;
        if (primeira) {
            if (a->nCod >= a->maxCod) {
                recusa = LC_GRANDE;
                break;
            }
            a->cod[a->nCod].pos = pos;
            a->cod[a->nCod].codigo = codigo;
            a->nCod++;
        }
        pos++;
        if (cmd == 0x17) { /* MSCNT: o vu1_call; cada um é um lote (o MSCALF do CALL só prepara as constantes) */
            uint32_t t, o, vo, n, cont, cont2;
            uint64_t cab[10];
            top = tops;
            if (dbf) {
                tops = base;
                dbf = 0;
            } else {
                tops = base + ofst;
                dbf = 1;
            }
            t = top & 0x3FF;
            if (t + LC_CAB > LC_QW || a->origem[t] == LC_SEM) {
                recusa = LC_ORIGEM;
                break;
            }
            o = a->origem[t];
            for (k = 1; k < LC_CAB; k++) {
                if (a->origem[t + k] != o + 16u * k) {
                    break;
                }
            }
            if (k < LC_CAB) {
                recusa = LC_ORIGEM;
                break;
            }
            for (k = 0; k < 10; k++) {
                cab[k] = lc_u64(b + o + 8u * k);
            }
            if (!lc_cabecalho_ok(cab)) {
                recusa = LC_CABECALHO;
                break;
            }
            cont = (uint32_t)(LC_PKT64(cab[6]) & 0x7FFF);
            cont2 = (uint32_t)(LC_PKT64(cab[8]) & 0x7FFF);
            if (cont < 3 || cont != cont2 || t + LC_CAB + cont * 3 > LC_QW) {
                recusa = LC_LOTE;
                break;
            }
            /* os vértices: contíguos entre si, de qualquer UNPACK desta cadeia */
            n = cont * 3;
            vo = a->origem[t + LC_CAB];
            for (k = 0; k < n && vo != LC_SEM; k++) {
                if (a->origem[t + LC_CAB + k] != vo + 16u * k) {
                    break;
                }
            }
            if (vo == LC_SEM || k < n) {
                recusa = LC_ORIGEM;
                break;
            }
            if (!primeira) { /* a outra variante: o mesmo lote, na mesma ordem */
                const LcLote *x = &a->lote[e->lotes + nl];
                if (nl >= e->nlotes || x->off != o || x->voff != vo || x->count != cont) {
                    recusa = LC_VARIANTE;
                    break;
                }
                nl++;
                continue;
            }
            if (a->nLote >= a->maxLote || nl >= LC_MAX_LOTES) {
                recusa = LC_GRANDE;
                break;
            }
            cab[6] = lc_sem_contagem(cab[6]);
            cab[8] = lc_sem_contagem(cab[8]);
            if (c == NULL || memcmp(c->cab, cab, sizeof(cab)) != 0) {
                if (a->nCorr >= a->maxCorr) {
                    recusa = LC_GRANDE;
                    break;
                }
                c = &a->corr[a->nCorr++];
                memset(c, 0, sizeof(*c));
                memcpy(c->cab, cab, sizeof(cab));
                c->lote = nl;
                e->ncorridas++;
            }
            memset(&a->lote[a->nLote], 0, sizeof(LcLote));
            a->lote[a->nLote].off = o;
            a->lote[a->nLote].voff = vo;
            a->lote[a->nLote].count = cont;
            a->nLote++;
            nl++;
            c->nlotes++;
            e->nv += cont;
            e->ni += (cont - 2) * 3;
        } else if (cmd >= 0x60) { /* UNPACK: só o V4-32 sem máscara (a cópia direta do vu1_unpack, com CL = WL), relativo ao TOPS */
            uint32_t n = num ? num : 256, addr;
            if (cmd != 0x6C) {
                recusa = LC_CODIGO;
                break;
            }
            if (((imm >> 15) & 1) == 0) {
                recusa = LC_RELATIVO;
                break;
            }
            if (pos + n * 4 > fim) {
                recusa = LC_TRUNCADA;
                break;
            }
            addr = (imm & 0x3FF) + tops;
            for (k = 0; k < n; k++) {
                q = (addr + k) & 0x3FF;
                if (q < base) {
                    break;
                }
                a->origem[q] = (pos + 4 * k) * 4;
            }
            if (k < n) {
                recusa = LC_CONSTANTES;
                break;
            }
            pos += n * 4;
        } else if (!lc_ignorado(cmd)) {
            recusa = LC_CODIGO;
            break;
        }
    }
    if (recusa == LC_OK && nl == 0) {
        recusa = LC_VAZIA;
    }
    if (recusa == LC_OK && !primeira && nl != e->nlotes) {
        recusa = LC_VARIANTE;
    }
    if (recusa == LC_OK) { /* a imagem final: as quadwords tocadas, em trechos de origem contígua */
        v->imagem = a->nImg;
        q = 0;
        while (q < LC_QW) {
            uint32_t ini = q;
            if (a->origem[q] == LC_SEM) {
                q++;
                continue;
            }
            q++;
            while (q < LC_QW && a->origem[q] == a->origem[q - 1] + 16u) {
                q++;
            }
            if (a->nImg >= a->maxImg) {
                recusa = LC_GRANDE;
                break;
            }
            a->img[a->nImg].vu = ini;
            a->img[a->nImg].nq = q - ini;
            a->img[a->nImg].off = a->origem[ini];
            a->nImg++;
            v->nimagem++;
        }
    }
    if (recusa != LC_OK) { /* (o que a compilação já pôs nas áreas fica perdido até elas zerarem) */
        if (recusa == LC_GRANDE) {
            a->nLote = nl0;
            a->nCorr = nc0;
            a->nCod = nd0;
            a->nImg = ni0;
        }
        v->nimagem = 0;
        if (primeira) {
            e->recusa = recusa;
            e->nlotes = e->ncorridas = e->ncodigos = 0;
            e->nv = e->ni = 0;
            v->usada = 0;
        } else {
            v->recusa = recusa;
        }
        return recusa;
    }
    if (primeira) {
        e->nlotes = nl;
        e->ncodigos = a->nCod - nd0;
    }
    v->top = top;
    v->tops = tops;
    v->dbf = dbf;
    return LC_OK;
}

/* a variante do double buffer (base, ofst) da entrada, ou -1: a que já tem, senão uma vaga (a 1 é reaproveitada) */
static int lc_variante(const LcEntrada *e, uint32_t base, uint32_t ofst, int *nova) {
    uint32_t k;
    base &= 0x3FF;
    ofst &= 0x3FF;
    *nova = 0;
    for (k = 0; k < 2; k++) {
        if (e->var[k].usada && e->var[k].base == base && e->var[k].ofst == ofst) {
            return (int)k;
        }
    }
    *nova = 1;
    return e->var[0].usada ? 1 : 0;
}

/* (BT3_LUTADOR_ENXUTO) O que o hle manda ao GS no lote, tirado da corrida compilada (o cabeçalho conferido pelo lc_verifica)
   em vez da cadeia. lc_pacote_ad: o pacote do Gs_Gif, as camadas seguidas (programa 0: a etiqueta A+D e o TEX0 da camada 0,
   depois a etiqueta e o TEX0 da camada 1, quatro quadwords; programa 2: só a primeira metade, dois); o caminho normal manda
   as duas metades em dois Gs_Gif com o PRIM e o desenho da camada 0 no meio, e o desenho da camada 0 não lê o TEX0 da 1 (o
   contexto dela é o outro: lc_cabecalho_ok). lc_prim e lc_ctx: o PRIM e o contexto da etiqueta da tira da camada (0 o +3,
   1 o +4). lc_topo: o TOP do lote i da cadeia no double buffer (base, ofst): BASE nos pares, BASE + OFFSET nos ímpares. */
static void lc_pacote_ad(const LcCorrida *c, uint64_t *pkt, int camadas) {
    pkt[0] = c->cab[0];
    pkt[1] = c->cab[1];
    pkt[2] = c->cab[2];
    pkt[3] = c->cab[3];
    if (camadas == 2) {
        pkt[4] = c->cab[0];
        pkt[5] = c->cab[1];
        pkt[6] = c->cab[4];
        pkt[7] = c->cab[5];
    }
}

static uint32_t lc_prim(const LcCorrida *c, int camada) {
    return (uint32_t)((LC_PKT64(c->cab[camada ? 8 : 6]) >> 47) & 0x7FF);
}

static int lc_ctx(const LcCorrida *c, int camada) {
    return (int)((LC_PKT64(c->cab[camada ? 8 : 6]) >> 56) & 1);
}

static uint32_t lc_topo(uint32_t base, uint32_t ofst, uint32_t i) {
    return (base + ((i & 1) ? ofst : 0)) & 0x3FF;
}

/* (BT3_LUTADOR_RAPIDO) 1 se a cadeia tem de ser verificada antes de repetir no quadro (quadro: o número do quadro em
   gravação, 0 sem número): uma vez por quadro. Dentro do quadro a mesma cadeia volta nas outras vistas e no programa 2, e
   os dados dela são do arquivo do modelo, que o jogo não muda com a lista do quadro na gravação: a mesma suposição do
   reaproveitamento dos lotes e do BT3_VISTAS_UNICO, que reaproveitam os vértices sem os ler de novo no quadro. */
static int lc_precisa_verificar(const LcEntrada *e, uint32_t quadro) {
    return quadro == 0 || e->verificada != quadro;
}

/* 1 se a cadeia na memória ainda é a compilada: a etiqueta, cada código VIF na posição dele e o cabeçalho de cada lote com
   as duas contagens (fora os vértices, que a repetição copia como estão) */
static int lc_verifica(const LcAreas *a, const LcEntrada *e) {
    const uint32_t *w = e->cadeia;
    const unsigned char *b = (const unsigned char *)w;
    const LcCodigo *d = &a->cod[e->codigos];
    const LcCorrida *c = &a->corr[e->corridas];
    const LcLote *l = &a->lote[e->lotes];
    uint32_t k, j, i;
    if (memcmp(w, e->tag, 16) != 0) {
        return 0;
    }
    for (k = 0; k < e->ncodigos; k++) {
        if (w[d[k].pos] != d[k].codigo) {
            return 0;
        }
    }
    for (k = 0; k < e->ncorridas; k++) {
        for (j = 0; j < c[k].nlotes; j++) {
            const LcLote *x = &l[c[k].lote + j];
            const unsigned char *p = b + x->off;
            uint64_t t3 = lc_u64(p + 48), t4 = lc_u64(p + 64);
            for (i = 0; i < 6; i++) {
                if (lc_u64(p + 8 * i) != c[k].cab[i]) {
                    return 0;
                }
            }
            if (lc_sem_contagem(t3) != c[k].cab[6] || lc_u64(p + 56) != c[k].cab[7] || lc_sem_contagem(t4) != c[k].cab[8] ||
                lc_u64(p + 72) != c[k].cab[9] || (uint32_t)(LC_PKT64(t3) & 0x7FFF) != x->count ||
                (uint32_t)(LC_PKT64(t4) & 0x7FFF) != x->count) {
                return 0;
            }
        }
    }
    return 1;
}

#endif
