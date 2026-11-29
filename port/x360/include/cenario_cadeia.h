/* (BT3_CENARIO_CADEIA=1, padrão 0) A cadeia de um pedaço do cenário compilada uma vez e repetida nos quadros seguintes
   (gs_vu1.c, GsVu1_CenarioCadeia; gs_core.c, run_chain; gs_draw.c, GsGpu_DrawVu4Corrida).

   O cenário (StgModel_Draw, src/battle/stgm_a.c) manda por malha visível um CALL da lista do quadro para a cadeia da malha,
   que mora no arquivo do cenário e não muda (Vu1Pkt_CallProg4, src/sys/vu1_packet.c): uma etiqueta RET cujo fluxo VIF só
   tem NOP, MSCNT e UNPACK V4-32 (docs/x360/formatos/cenario.md, 4.5). O que depende do quadro fica na lista: a câmera
   (Vu1Pkt_LoadProg4, as constantes 0..11 da VU1), a textura do material (StgModel_SetTexture) e o MSCALF, BASE e OFFSET
   do próprio CALL. No 1x1 do BT4 em South City são uns 640 CALLs e 4.400 lotes do programa 4 por quadro, cada lote pago
   inteiro na gravação (VIF, Unpack, a chamada da VU1, o hle_program4, o estado e o uniforme do GsGpu_DrawVu4, o fecho).

   A compilação (cc_compila) lê o fluxo da cadeia uma vez e guarda: os códigos VIF e as posições deles, os lotes (o
   deslocamento do cabeçalho e o dos vértices de cada lote na cadeia e a contagem, o que o hle_program4 leria em TOP), as corridas
   (lotes seguidos com o mesmo cabeçalho fora a contagem: o mesmo registrador A+D, o mesmo PRIM, o mesmo contexto) e o
   estado que a cadeia deixa: o TOP, o TOPS e o DBF do double buffer e a imagem final da memória da VU1 (de onde veio a
   última escrita de cada quadword que a cadeia toca).

   A repetição confere antes (cc_verifica) todos os bytes da cadeia de que a compilação dependeu: cada código VIF na sua
   posição e os três quadwords de cabeçalho de cada lote. Os vértices não se conferem: a repetição os copia da cadeia
   como estão, como o Unpack e o GsGpu_DrawVu4 copiariam. Então, com a verificação certa, a saída é a do caminho normal
   para qualquer conteúdo dos vértices, sem supor que o arquivo do cenário fica parado: uma cadeia que mudou de forma é
   recusada e compilada de novo.

   Só inteiros e memória, C89, sem XDK: o cl do 360 (pelo c89.py) e o teste no host (port/x360/tools/teste_cenario.c) usam
   este arquivo como está. Quem inclui define CC_PKT64 (a ordem das metades de um u64 de pacote, PS2_PKT64). */
#ifndef CENARIO_CADEIA_H
#define CENARIO_CADEIA_H

#ifndef CC_PKT64
#define CC_PKT64(x) (x)
#endif

/* os motivos de recusa da compilação (CcEntrada.recusa) */
#define CC_OK 0
#define CC_NAO_RET 1      /* a etiqueta não é um RET (id 6) */
#define CC_CODIGO 2       /* um código VIF que o caminho normal executaria (fora NOP, MSCNT, UNPACK V4-32 e os ignorados) */
#define CC_TRUNCADA 3     /* um UNPACK passa do fim da cadeia (o caminho normal leria a etiqueta seguinte) */
#define CC_LOTE 4         /* um lote que o hle_program4 recusa (menos de 3 vértices, ou passa de 1024): o interpretador */
#define CC_ORIGEM 5       /* um lote cujo cabeçalho ou cujos vértices não vieram, cada um contíguo, de UNPACKs desta cadeia */
#define CC_CONSTANTES 6   /* um UNPACK nas quadwords 0..11 (as constantes do programa 4, que o uniforme lê) */
#define CC_GRANDE 7       /* a cadeia não cabe nas áreas */
#define CC_RECUSAS 8

#define CC_QW 1024u
#define CC_SEM 0xFFFFFFFFu
#define CC_MAX_LOTES 1024u  /* por cadeia */

typedef struct CcLote {
    uint32_t off;          /* bytes da etiqueta ao +0 do lote (os três quadwords do cabeçalho, contíguos) */
    uint32_t voff;         /* bytes da etiqueta ao +3 (os vértices, contíguos; no cenário do BT3 e do BT4 vêm de outro
                              UNPACK, logo depois do cabeçalho: um código VIF entre os dois) */
    uint32_t count;        /* vértices */
} CcLote;

typedef struct CcCorrida {
    uint64_t cab[6];       /* +0, +1 e +2 do primeiro lote, com a contagem zerada (CC_PKT64) */
    uint32_t prim, ctx;    /* o PRIM e o contexto da etiqueta da tira (os do hle_program4) */
    uint32_t lote, nlotes; /* os lotes dela */
    uint32_t nv, ni;       /* vértices e índices */
    /* (a gravação) onde a última emissão completa da corrida ficou no quadro dela: a outra vista do mesmo quadro aponta
       para lá */
    uint32_t quadro, first, icount, lo, hi;
} CcCorrida;

typedef struct CcCodigo {
    uint32_t pos;          /* palavras da etiqueta ao código */
    uint32_t codigo;
} CcCodigo;

typedef struct CcImagem {
    uint32_t vu, nq, off;  /* nq quadwords da memória da VU1 a partir de vu, copiadas da cadeia a partir de off bytes */
} CcImagem;

typedef struct CcEntrada {
    const uint32_t *cadeia;   /* a etiqueta RET (a chave) */
    uint32_t tag[4];          /* a etiqueta como estava na compilação */
    uint32_t base, ofst, tte; /* o double buffer e o TTE da compilação (a repetição só vale com os mesmos) */
    uint32_t recusa;          /* CC_OK ou o motivo */
    uint32_t mscnt;           /* MSCNTs (o cabeçalho do objeto conta) */
    uint32_t nlotes, ncorridas, ncodigos, nimagem;
    uint32_t lotes, corridas, codigos, imagem; /* o primeiro de cada um nas áreas */
    uint32_t nv, ni;          /* vértices e índices de todos os lotes */
    uint32_t top, tops, dbf;  /* o double buffer no fim (TOP como o vu1_call o deixa, sem a máscara) */
    uint32_t quadroRecusa;    /* (a recusa vale até a cadeia mudar; o quadro em que foi dada, para o diário) */
    uint32_t verificada;      /* (BT3_CENARIO_ENXUTO) o quadro da gravação em que a cadeia foi lida por último (0: nenhum) */
} CcEntrada;

/* as áreas de todas as entradas; cheias, tudo recomeça (cc_zera) */
typedef struct CcAreas {
    CcEntrada *ent;
    uint32_t *tab;            /* índice + 1 da entrada, 0 vazio (endereçamento aberto) */
    CcLote *lote;
    CcCorrida *corr;
    CcCodigo *cod;
    CcImagem *img;
    uint32_t maxEnt, mascara, maxLote, maxCorr, maxCod, maxImg;
    uint32_t nEnt, nLote, nCorr, nCod, nImg;
    uint32_t zeradas;         /* quantas vezes encheu */
    uint32_t origem[CC_QW];   /* (a compilação) a última escrita de cada quadword, em bytes da etiqueta; CC_SEM */
} CcAreas;

static void cc_zera(CcAreas *a) {
    memset(a->tab, 0, (size_t)(a->mascara + 1) * sizeof(uint32_t));
    a->nEnt = a->nLote = a->nCorr = a->nCod = a->nImg = 0;
}

static uint32_t cc_balde(const CcAreas *a, const uint32_t *cadeia) {
    uint32_t h = (uint32_t)((uintptr_t)cadeia >> 4);
    h ^= h >> 13;
    h *= 0x9E3779B1u;
    return (h >> 7) & a->mascara;
}

/* a entrada da cadeia, ou NULL */
static CcEntrada *cc_acha(CcAreas *a, const uint32_t *cadeia) {
    uint32_t k = cc_balde(a, cadeia), i;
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
static CcEntrada *cc_nova(CcAreas *a, const uint32_t *cadeia) {
    uint32_t k = cc_balde(a, cadeia);
    CcEntrada *e;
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

static uint64_t cc_u64(const unsigned char *p) {
    uint64_t v;
    memcpy(&v, p, 8);
    return v;
}

/* o +2 (a etiqueta da tira) com a contagem zerada, na ordem da memória */
static uint64_t cc_sem_contagem(uint64_t bruto) {
    return CC_PKT64(CC_PKT64(bruto) & ~(uint64_t)0x7FFF);
}

/* um código que o vif() do gs_core.c não executa (o default do switch dele, abaixo de 0x60) */
static int cc_ignorado(uint32_t cmd) {
    switch (cmd) {
    case 0x01: case 0x02: case 0x03: case 0x04: case 0x05: case 0x14: case 0x15: case 0x17: case 0x20: case 0x30: case 0x31:
    case 0x4A: case 0x50: case 0x51:
        return 0;
    default:
        return cmd < 0x60;
    }
}

/* Compila a cadeia na entrada e (vazia, a chave posta), com o double buffer de entrada (base, ofst; TOPS = base e DBF 0,
   o que o OFFSET do CALL deixa) e o TTE do canal. Devolve CC_OK ou o motivo (também em e->recusa); recusada, a entrada
   guarda só a etiqueta (a recusa vale até ela mudar). As áreas cheias: CC_GRANDE (quem chama zera e tenta de novo). */
static uint32_t cc_compila(CcAreas *a, CcEntrada *e, uint32_t base, uint32_t ofst, int tte) {
    const uint32_t *w = e->cadeia;
    const unsigned char *b = (const unsigned char *)w;
    uint32_t qwc, pos, fim, tops = base & 0x3FF, dbf = 0, top = 0, mscnt = 0, k, q;
    uint32_t nl0 = a->nLote, nc0 = a->nCorr, nd0 = a->nCod, ni0 = a->nImg;
    CcCorrida *c = NULL;

    memcpy(e->tag, w, 16);
    e->base = base & 0x3FF;
    e->ofst = ofst & 0x3FF;
    e->tte = (uint32_t)(tte != 0);
    e->recusa = CC_OK;
    e->nlotes = e->ncorridas = e->ncodigos = e->nimagem = 0;
    e->nv = e->ni = 0;
    e->mscnt = 0;
    if (((w[0] >> 28) & 7) != 6) {
        e->recusa = CC_NAO_RET;
        return e->recusa;
    }
    qwc = w[0] & 0xFFFF;
    pos = tte ? 2 : 4;
    fim = 4 + qwc * 4;
    for (q = 0; q < CC_QW; q++) {
        a->origem[q] = CC_SEM;
    }
    while (pos < fim) {
        uint32_t codigo = w[pos], cmd = (codigo >> 24) & 0x7F, num = (codigo >> 16) & 0xFF, imm = codigo & 0xFFFF;
        if (a->nCod >= a->maxCod) {
            e->recusa = CC_GRANDE;
            break;
        }
        a->cod[a->nCod].pos = pos;
        a->cod[a->nCod].codigo = codigo;
        a->nCod++;
        pos++;
        if (cmd == 0x17) { /* MSCNT: o vu1_call */
            top = tops;
            if (dbf) {
                tops = e->base;
                dbf = 0;
            } else {
                tops = e->base + e->ofst;
                dbf = 1;
            }
            if (mscnt++ != 0) { /* (o primeiro depois do MSCALF é o cabeçalho do objeto: o hle_program4 não lê) */
                uint32_t t = top & 0x3FF, o, v, n, cont;
                uint64_t cab[6];
                if (t + 3 > CC_QW || a->origem[t] == CC_SEM) {
                    e->recusa = CC_ORIGEM;
                    break;
                }
                o = a->origem[t];
                for (k = 1; k < 3; k++) {
                    if (a->origem[t + k] != o + 16u * k) {
                        break;
                    }
                }
                if (k < 3) {
                    e->recusa = CC_ORIGEM;
                    break;
                }
                for (k = 0; k < 6; k++) {
                    cab[k] = cc_u64(b + o + 8u * k);
                }
                cont = (uint32_t)(CC_PKT64(cab[4]) & 0x7FFF);
                if (cont < 3 || t + 3 + cont * 3 > CC_QW) {
                    e->recusa = CC_LOTE;
                    break;
                }
                /* os vértices: contíguos entre si, de qualquer UNPACK desta cadeia (o do cabeçalho ou o seguinte) */
                n = cont * 3;
                v = a->origem[t + 3];
                for (k = 0; k < n && v != CC_SEM; k++) {
                    if (a->origem[t + 3 + k] != v + 16u * k) {
                        break;
                    }
                }
                if (v == CC_SEM || k < n) {
                    e->recusa = CC_ORIGEM;
                    break;
                }
                if (a->nLote >= a->maxLote || e->nlotes >= CC_MAX_LOTES) {
                    e->recusa = CC_GRANDE;
                    break;
                }
                cab[4] = cc_sem_contagem(cab[4]);
                if (c == NULL || memcmp(c->cab, cab, sizeof(cab)) != 0) {
                    if (a->nCorr >= a->maxCorr) {
                        e->recusa = CC_GRANDE;
                        break;
                    }
                    c = &a->corr[a->nCorr++];
                    memset(c, 0, sizeof(*c));
                    memcpy(c->cab, cab, sizeof(cab));
                    c->prim = (uint32_t)((CC_PKT64(cab[4]) >> 47) & 0x7FF);
                    c->ctx = (uint32_t)((CC_PKT64(cab[4]) >> 56) & 1);
                    c->lote = a->nLote - nl0;
                    e->ncorridas++;
                }
                a->lote[a->nLote].off = o;
                a->lote[a->nLote].voff = v;
                a->lote[a->nLote].count = cont;
                a->nLote++;
                e->nlotes++;
                c->nlotes++;
                c->nv += cont;
                c->ni += (cont - 2) * 3;
                e->nv += cont;
                e->ni += (cont - 2) * 3;
            }
        } else if (cmd >= 0x60) { /* UNPACK: só o V4-32 sem máscara (a cópia direta do vu1_unpack, com CL = WL) */
            uint32_t n = num ? num : 256, addr;
            if (cmd != 0x6C) {
                e->recusa = CC_CODIGO;
                break;
            }
            if (pos + n * 4 > fim) {
                e->recusa = CC_TRUNCADA;
                break;
            }
            addr = (imm & 0x3FF) + ((imm >> 15) & 1 ? tops : 0);
            for (k = 0; k < n; k++) {
                q = (addr + k) & 0x3FF;
                if (q < 12) {
                    break;
                }
                a->origem[q] = (pos + 4 * k) * 4;
            }
            if (k < n) {
                e->recusa = CC_CONSTANTES;
                break;
            }
            pos += n * 4;
        } else if (!cc_ignorado(cmd)) {
            e->recusa = CC_CODIGO;
            break;
        }
    }
    if (e->recusa == CC_OK) { /* a imagem final: as quadwords tocadas, em trechos de origem contígua */
        q = 0;
        while (q < CC_QW) {
            uint32_t ini = q;
            if (a->origem[q] == CC_SEM) {
                q++;
                continue;
            }
            q++;
            while (q < CC_QW && a->origem[q] == a->origem[q - 1] + 16u) {
                q++;
            }
            if (a->nImg >= a->maxImg) {
                e->recusa = CC_GRANDE;
                break;
            }
            a->img[a->nImg].vu = ini;
            a->img[a->nImg].nq = q - ini;
            a->img[a->nImg].off = a->origem[ini];
            a->nImg++;
            e->nimagem++;
        }
    }
    if (e->recusa != CC_OK) { /* (o que a compilação já pôs nas áreas fica perdido até elas zerarem; só a etiqueta vale) */
        if (e->recusa == CC_GRANDE) {
            a->nLote = nl0;
            a->nCorr = nc0;
            a->nCod = nd0;
            a->nImg = ni0;
        }
        e->nlotes = e->ncorridas = e->ncodigos = e->nimagem = 0;
        return e->recusa;
    }
    e->lotes = nl0;
    e->corridas = nc0;
    e->codigos = nd0;
    e->ncodigos = a->nCod - nd0;
    e->imagem = ni0;
    e->mscnt = mscnt;
    e->top = top;
    e->tops = tops;
    e->dbf = dbf;
    return CC_OK;
}

/* 1 se a cadeia na memória ainda é a compilada: a etiqueta, cada código VIF na posição dele e o cabeçalho de cada lote
   (fora os vértices, que a repetição copia como estão) */
static int cc_verifica(const CcAreas *a, const CcEntrada *e) {
    const uint32_t *w = e->cadeia;
    const unsigned char *b = (const unsigned char *)w;
    const CcCodigo *d = &a->cod[e->codigos];
    const CcCorrida *c = &a->corr[e->corridas];
    const CcLote *l = &a->lote[e->lotes];
    uint32_t k, j;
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
            const CcLote *x = &l[c[k].lote + j];
            const unsigned char *p = b + x->off;
            uint64_t t2 = cc_u64(p + 32);
            if (cc_u64(p) != c[k].cab[0] || cc_u64(p + 8) != c[k].cab[1] || cc_u64(p + 16) != c[k].cab[2] ||
                cc_u64(p + 24) != c[k].cab[3] || cc_sem_contagem(t2) != c[k].cab[4] || cc_u64(p + 40) != c[k].cab[5] ||
                (uint32_t)(CC_PKT64(t2) & 0x7FFF) != x->count) {
                return 0;
            }
        }
    }
    return 1;
}

/* (BT3_CENARIO_ENXUTO) A verificação de uma entrada compilada uma vez por quadro da gravação: a memória citada pela lista
   não muda até o jogo ser solto (a mesma regra do BT3_LUTADOR_RAPIDO), então a cadeia lida neste quadro (verificada ou
   compilada) vale nas outras vistas dele. quadro 0 (sem a chave): toda vez, como antes. sempre (a conferência): verifica
   toda vez e conta em conta[2] as vezes em que poupar teria deixado passar uma cadeia mudada. conta[0] as verificações
   feitas, conta[1] as poupadas. 1 se a cadeia vale. */
static int cc_vale_no_quadro(const CcAreas *a, CcEntrada *e, uint32_t quadro, int sempre, uint32_t *conta) {
    const int poupa = quadro != 0 && e->verificada == quadro;
    int ok;
    if (poupa && !sempre) {
        conta[1]++;
        return 1;
    }
    conta[0]++;
    ok = cc_verifica(a, e);
    if (poupa && !ok) {
        conta[2]++;
    }
    e->verificada = ok ? quadro : 0;
    return ok;
}

/* (BT3_CENARIO_ENXUTO) o pacote do A+D de uma corrida (os quadwords +0 e +1 dos lotes dela, como estão na cadeia: o que o
   hle_program4 manda ao Gs_Gif), tirado da compilação em vez da cadeia; vale enquanto a verificação vale */
static const void *cc_pacote_ad(const CcCorrida *c) {
    return c->cab;
}

/* (BT3_CENARIO_ENXUTO_ESTRAGA, o erro de propósito para ver a conferência acusar) o pacote do A+D da corrida numa cópia, com
   o bit 0 do dado trocado (o +1, que o Gs_Gif escreve no registrador do endereço: no cenário o TEX0, então o TBP). O
   registrador é o mesmo; o valor escrito sempre difere do da cadeia. */
static const void *cc_pacote_estragado(const CcCorrida *c, uint64_t *copia) {
    memcpy(copia, c->cab, 32);
    copia[2] = CC_PKT64(CC_PKT64(copia[2]) ^ 1u);
    return copia;
}

#endif
