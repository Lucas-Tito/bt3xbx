/*
 * Arquivos de cenário da luta (pzs3us1, índices 368..445): o pacote de 25 entradas que a luta carrega em
 * BattleRes.stage. Especificação: docs/x360/formatos/cenario.md (as seções citadas abaixo).
 *
 * Estruturas apontadas por mais de um lugar (partes, malhas, cadeias VIF, malhas de colisão, listas de quadros,
 * listas de chaves, pontos de caminho...) se convertem uma vez só: antes de converter, ja() olha a marca do
 * primeiro byte.
 */
#include "conv.h"
#include "conv_pecas.h"
#include <stdlib.h>
#include <string.h>

/* entrada n de uma tabela já lida; b == a quando vazia */
#define ENT(n) (base + ent[n]), (base + ent[(n) + 1])

#define N_ENTRADAS 25

/* um s32 do arquivo (lido como conv_u32) é positivo */
#define POSITIVO(v) ((v) != 0 && (v) < 0x80000000u)

static void vazia(ConvCtx *c, const conv_u32 *ent, conv_u32 n) {
    if (ent[n] != ent[n + 1]) {
        Conv_Erro(c, "entrada %lu: esperada vazia (sem leitor)", (unsigned long)n);
    }
}

/* Modo de bits (a carga híbrida: hibrido_carga.c, Conv_FormatoMedido). O mapa de bits só diz "marcado", sem a
   largura que ja() confere nos aliases; sem isto, a receita recusava até os cenários da USA. Cada lugar que ja()
   acha livre fica anotado com a marca pedida (o chamador o converte em seguida com essa largura). Um alias depois só
   vale com a mesma marca; um lugar marcado sem anotação (convertido por outro caminho) é "outra coisa". A conversão
   em si não muda: só a conferência. Tabela de espalhamento aberta, criada e liberada por Conv_Cenario só no modo de
   bits do BT3 (o do B14 troca o mapa por larguras e roda no modo de bytes). */
typedef struct CenarioVisto {
    conv_ofs p;
    conv_u8 marca, usado;
} CenarioVisto;
static CenarioVisto *sVistos;
static conv_u32 sVistosCap, sVistosN, sVistosPico;

static CenarioVisto *visto_achar(conv_ofs p) {
    conv_u32 i = (conv_u32)(p * 2654435761UL) & (sVistosCap - 1);
    while (sVistos[i].usado && sVistos[i].p != p) {
        i = (i + 1) & (sVistosCap - 1);
    }
    return &sVistos[i];
}

static int visto_anotar(ConvCtx *c, conv_ofs p, conv_u8 marca) {
    CenarioVisto *e;
    if ((sVistosN + 1) * 2 > sVistosCap) {
        CenarioVisto *velho = sVistos;
        conv_u32 cap = sVistosCap, i;
        sVistos = (CenarioVisto *)calloc((size_t)cap * 2, sizeof(CenarioVisto));
        if (sVistos == NULL) {
            sVistos = velho;
            Conv_Erro(c, "cenário: sem memória para os aliases do modo de bits (%lu lugares)", (unsigned long)sVistosN);
            return 0;
        }
        sVistosCap = cap * 2;
        for (i = 0; i < cap; i++) {
            if (velho[i].usado) {
                *visto_achar(velho[i].p) = velho[i];
            }
        }
        free(velho);
    }
    if (sVistosCap > sVistosPico) {
        sVistosPico = sVistosCap;
    }
    e = visto_achar(p);
    if (!e->usado) {
        e->usado = 1;
        e->p = p;
        sVistosN++;
    }
    e->marca = marca;
    return 1;
}

/* o maior número de lugares da tabela desde o início do programa (a medida da memória, teste_hibrido_luta) */
unsigned long Conv_CenarioAliasesPico(void) {
    return (unsigned long)sVistosPico * (unsigned long)sizeof(CenarioVisto);
}

/* 1 se a estrutura em p já foi convertida por outro caminho (o primeiro byte tem a marca de começo esperada);
   se p cai no meio de outra coisa, é erro (devolve 1 para o chamador não converter) */
static int ja(ConvCtx *c, conv_ofs p, conv_u8 marca, const char *oque) {
    conv_u8 m = Conv_Marca(c, p);
    if (c->erro) {
        return 1;
    }
    if (m == CONV_LIVRE) {
        return c->bits && sVistos != NULL && !visto_anotar(c, p, marca);
    }
    if (c->bits && sVistos != NULL) {
        CenarioVisto *e = visto_achar(p);
        if (!e->usado || e->marca != marca) {
            Conv_Erro(c, "%s em 0x%lX: o lugar já foi convertido como outra coisa (modo de bits, marca %u)", oque,
                      (unsigned long)p, e->usado ? (unsigned)e->marca : 0U);
        }
        return 1;
    }
    if (m != marca) {
        Conv_Erro(c, "%s em 0x%lX: o lugar já foi convertido como outra coisa (marca %u)", oque, (unsigned long)p,
                  (unsigned)m);
    }
    return 1;
}

/* n registros de tam bytes em [p, p + n x tam) cabem em [p, fim)? senão erro */
static int cabem(ConvCtx *c, conv_ofs p, conv_u32 n, conv_ofs tam, conv_ofs fim, const char *oque) {
    if (c->erro) {
        return 0;
    }
    if (p > fim || (tam != 0 && n > (fim - p) / tam)) {
        Conv_Erro(c, "%s em 0x%lX: %lu registros de 0x%lX bytes passam de 0x%lX", oque, (unsigned long)p,
                  (unsigned long)n, (unsigned long)tam, (unsigned long)fim);
        return 0;
    }
    return 1;
}

/* ------------------------------------------------------------------ entrada 1 (§4) */

/* a entrada 1 em [ini, fim); todo deslocamento dela é em palavras a partir de ini (§4.1) */
typedef struct Ent1 {
    conv_ofs ini, fim;
    conv_ofs timers;  /* §4.4: os temporizadores, para conferir o `anim` dos materiais */
    conv_u32 ntimers;
    int bt4;
} Ent1;

/* deslocamento em palavras -> posição de n registros de tam bytes dentro da entrada 1; ini com erro se não cabe */
static conv_ofs em1(ConvCtx *c, const Ent1 *e, conv_u32 desl, conv_u32 n, conv_ofs tam, const char *oque) {
    conv_ofs p;
    if (c->erro) {
        return e->ini;
    }
    if (desl > (e->fim - e->ini) / 4) {
        Conv_Erro(c, "%s: deslocamento 0x%lX palavras fora da entrada 1", oque, (unsigned long)desl);
        return e->ini;
    }
    p = e->ini + (conv_ofs)desl * 4;
    return cabem(c, p, n, tam, e->fim, oque) ? p : e->ini;
}

/* §4.5: cadeia VIF de uma malha (etiqueta ret, fluxo, etiqueta end): toda palavra u32 (decisão 12) */
static void cadeia(ConvCtx *c, const Ent1 *e, conv_u32 desl) {
    conv_ofs p;
    if (desl == 0) {
        Conv_Erro(c, "malha com cadeia VIF de deslocamento 0");
        return;
    }
    p = em1(c, e, desl, 1, 16, "cadeia VIF");
    if (!ja(c, p, 4, "cadeia VIF")) {
        if (e->bt4) {
            conv_u32 tag = Conv_Ler32(c, p);
            conv_ofs tam = 16 + (conv_ofs)(tag & 0xFFFF) * 16;
            conv_ofs q = p + 8, fim = p + tam;
            /* A chamada DMA retorna no RET. O cenário não passa pelo
               MdlTex_RebaseChain, que exige a palavra END nos modelos. */
            if (((tag >> 28) & 7) != 6 || tam > e->fim - p) {
                Conv_Erro(c, "cadeia VIF B14: RET ausente ou fluxo fora da seção");
                return;
            }
            while (q < fim && !c->erro) {
                conv_u32 v = Conv_Ler32(c, q), op = (v >> 24) & 0x7F;
                q += 4;
                if (op == 0x6C) {
                    conv_ofs dados = ((v >> 16) & 0xFF) * 16;
                    if (!dados) dados = 256 * 16;
                    if (dados > fim - q) {
                        Conv_Erro(c, "cadeia VIF B14: UNPACK passa do RET");
                        return;
                    }
                    q += dados;
                } else if (op != 0 && op != 0x17) {
                    Conv_Erro(c, "cadeia VIF B14: comando fora de NOP, MSCNT e V4-32");
                    return;
                }
            }
            Conv_U32s(c, p, tam / 4);
            p += tam;
            if (e->fim - p >= 16 && Conv_Ler32(c, p) == 0x70000000u &&
                Conv_Ler32(c, p + 4) == 0 && Conv_Ler32(c, p + 8) == 0 && Conv_Ler32(c, p + 12) == 0) {
                Conv_U32s(c, p, 4);
            }
        } else {
            Conv_PacoteVif(c, p, e->fim);
        }
    }
}

/* §4.5: malha (StgMMesh, 0x10) */
static void malha(ConvCtx *c, const Ent1 *e, conv_u32 desl) {
    conv_ofs p;
    if (desl == 0) {
        Conv_Erro(c, "malha de deslocamento 0 (o cabeçalho)");
        return;
    }
    p = em1(c, e, desl, 1, 0x10, "malha");
    if (ja(c, p, 2, "malha")) {
        return;
    }
    Conv_U16(c, p);         /* visIdx */
    Conv_Bytes(c, p + 2, 6); /* unk2, prog, alpha, 3 sem leitor */
    cadeia(c, e, Conv_U32(c, p + 8));
    Conv_U32(c, p + 0x0C);  /* mtx: nó do destroço ou 0 (não seguido: os nós são convertidos em §4.3) */
}

/* §4.5: material (StgMMat, 0x10) */
static void material(ConvCtx *c, const Ent1 *e, conv_ofs p) {
    conv_u32 n, malhas, anim, i;
    conv_ofs l;
    if (ja(c, p, 2, "material")) {
        return;
    }
    Conv_U16(c, p); /* tex */
    n = Conv_U16(c, p + 2);
    malhas = Conv_U32(c, p + 4);
    anim = Conv_U32(c, p + 8);
    Conv_U16s(c, p + 0x0C, 2); /* cur (u16, como o leitor; §4.5), unkE */
    if (anim != 0 && !c->erro) {
        /* §4.4: o `anim` aponta para um dos temporizadores, já convertidos */
        conv_ofs t = e->ini + (conv_ofs)anim * 4;
        if (anim > (e->fim - e->ini) / 4 || t < e->timers || t >= e->timers + (conv_ofs)e->ntimers * 0x10 ||
            (t - e->timers) % 0x10 != 0) {
            Conv_Erro(c, "material em 0x%lX: anim 0x%lX não é um temporizador", (unsigned long)p, (unsigned long)anim);
            return;
        }
    }
    if (n == 0) {
        return;
    }
    l = em1(c, e, malhas, n, 0x10, "malhas do material");
    for (i = 0; i < n && !c->erro; i++) {
        malha(c, e, (conv_u32)((l - e->ini) / 4 + i * 4));
    }
}

/* §4.6: parte (StgMPart, 0x20) e a lista de malhas dela */
static void parte(ConvCtx *c, const Ent1 *e, conv_u32 desl) {
    conv_ofs p, l;
    conv_u32 n, malhas, i;
    if (desl == 0) {
        Conv_Erro(c, "parte de deslocamento 0 (o cabeçalho)");
        return;
    }
    p = em1(c, e, desl, 1, 0x20, "parte");
    if (ja(c, p, 2, "parte")) {
        return;
    }
    n = Conv_U16(c, p);
    Conv_U16(c, p + 2);       /* flags */
    malhas = Conv_U32(c, p + 4);
    Conv_U32s(c, p + 8, 6);   /* node (não seguido: §4.3), radius, centro, unk1C */
    if (n == 0) {
        return;
    }
    l = em1(c, e, malhas, n, 4, "lista de malhas da parte");
    if (ja(c, l, 4, "lista de malhas da parte")) {
        return;
    }
    for (i = 0; i < n && !c->erro; i++) {
        malha(c, e, Conv_U32(c, l + i * 4));
    }
}

/* MODO TESTE (so as receitas *_teste ligam): aceita a lista de partes de uma celula que cai sobre cabecalhos de parte
   ja convertidos, desde que cada entrada (4 bytes) ja esteja marcada como dois u16 e as duas metades sejam iguais
   (o valor original e 0x00010001, que troca igual como u32 ou como dois u16). Sem prova de equivalencia com o
   leitor do jogo: decisao pendente do Lucas. Fora do modo teste nada muda. */
static int sTesteBT4 = 0;

static int lista_aliasada_teste(ConvCtx *c, conv_ofs l, conv_u32 n) {
    conv_u32 i;
    for (i = 0; i < n; i++) {
        conv_ofs p = l + (conv_ofs)i * 4;
        if (p + 4 > c->tam) {
            return 0;
        }
        if (Conv_Marca(c, p) != 2 || Conv_Marca(c, p + 1) != CONV_CONT || Conv_Marca(c, p + 2) != 2 ||
            Conv_Marca(c, p + 3) != CONV_CONT) {
            return 0;
        }
        if (c->buf[p] != c->buf[p + 2] || c->buf[p + 1] != c->buf[p + 3]) {
            return 0;
        }
    }
    return 1;
}

/* §4.7: célula da árvore de recorte (StgMCell, 0x40), recursiva */
static void celula(ConvCtx *c, const Ent1 *e, conv_u32 desl, int prof) {
    conv_ofs p, l;
    conv_u32 filhos[8], n, partes, i;
    if (prof > 64) {
        Conv_Erro(c, "árvore de recorte com mais de 64 níveis");
        return;
    }
    p = em1(c, e, desl, 1, 0x40, "célula");
    if (ja(c, p, 4, "célula")) {
        return;
    }
    Conv_U32(c, p); /* a mãe (não seguida) */
    for (i = 0; i < 8; i++) {
        filhos[i] = Conv_U32(c, p + 4 + i * 4);
    }
    Conv_U32s(c, p + 0x24, 5); /* vis, centro, depth */
    n = Conv_U32(c, p + 0x38);
    partes = Conv_U32(c, p + 0x3C);
    if (POSITIVO(n) && partes != 0) {
        l = em1(c, e, partes, n, 4, "lista de partes da célula");
        if (sTesteBT4 && !c->erro && Conv_Marca(c, l) == 2 && lista_aliasada_teste(c, l, n)) {
            /* modo teste: já convertida como dois u16; não converte de novo nem segue as entradas. Nas arenas
               11 e 46 do B14 a lista verdadeira (o deslocamento de uma parte) ficou logo depois da célula, sem
               referência: o jogo não a lê; preserva os bytes, como nos dados órfãos */
            conv_ofs prox = p + 0x40;
            if (prox <= e->fim && (conv_ofs)n <= (e->fim - prox) / 4 && Conv_Marca(c, prox) == CONV_LIVRE) {
                Conv_Bytes(c, prox, (conv_ofs)n * 4);
            }
        } else if (!ja(c, l, 4, "lista de partes da célula")) {
            for (i = 0; i < n && !c->erro; i++) {
                conv_u32 x = Conv_U32(c, l + i * 4);
                if (x != 0 && x != 0xFFFFFFFFu) { /* 0 e -1 = nenhuma */
                    parte(c, e, x);
                }
            }
        }
    }
    for (i = 0; i < 8 && !c->erro; i++) {
        if (filhos[i] != 0) {
            celula(c, e, filhos[i], prof + 1);
        }
    }
}

/* B14: malhas de objetos removidos que a receita com rebase esvaziou (contagem de nós 0, como o
   Port_TagStageRepair faz na carga). O resto delas (vértices, polígonos e nós) o jogo não lê mais: fica como
   bytes, como nas malhas órfãs. [ini, fim) de cada uma, só durante Conv_CenarioRebaseBT4. */
#define REMOVIDAS_MAX 512
static conv_ofs sRemovidaIni[REMOVIDAS_MAX], sRemovidaFim[REMOVIDAS_MAX];
static conv_u32 sRemovidas = 0;

static void cauda_removida_bt4(ConvCtx *c, conv_ofs ini) {
    conv_u32 i;
    for (i = 0; i < sRemovidas; i++) {
        if (sRemovidaIni[i] == ini) {
            if (Conv_Marca(c, ini) == CONV_LIVRE) {
                Conv_Bytes(c, ini, sRemovidaFim[i] - ini);
            }
            return;
        }
    }
}

/* §4.9: malha de colisão (ColMesh: cabeçalho de 0x30, vértices, polígonos, nós) */
static void colisao(ConvCtx *c, const Ent1 *e, conv_u32 desl) {
    conv_ofs p, pv, pp, pn;
    conv_u32 nos, npol, ono, opol, ovtx, maior = 0, i, k;
    p = em1(c, e, desl, 1, 0x30, "malha de colisão");
    if (ja(c, p, 4, "malha de colisão")) {
        return;
    }
    nos = Conv_U32(c, p);
    npol = Conv_U32(c, p + 4);
    Conv_U32(c, p + 8);
    ono = Conv_U32(c, p + 0x0C);
    opol = Conv_U32(c, p + 0x10);
    ovtx = Conv_U32(c, p + 0x14);
    Conv_U32s(c, p + 0x18, 6); /* caixa (sem leitor) */
    if (!POSITIVO(nos)) {
        if (e->bt4 && sRemovidas != 0) {
            cauda_removida_bt4(c, p + 0x30);
        }
        return; /* o código só testa nodeCount <= 0 e não anda */
    }
    if (npol >= 0x80000000u) {
        Conv_Erro(c, "malha de colisão em 0x%lX: %ld polígonos", (unsigned long)p, (long)(int)npol);
        return;
    }
    pp = em1(c, e, opol, npol, 0x20, "polígonos de colisão");
    pn = em1(c, e, ono, nos, 0x20, "nós de colisão");
    for (i = 0; i < npol && !c->erro; i++) {
        conv_ofs q = pp + i * 0x20;
        Conv_U32(c, q); /* flags */
        for (k = 0; k < 3; k++) {
            conv_u32 v = Conv_U32(c, q + 4 + k * 4);
            if (v >= 0x80000000u) {
                Conv_Erro(c, "polígono de colisão em 0x%lX: vértice %ld", (unsigned long)q, (long)(int)v);
            } else if (v + 1 > maior) {
                maior = v + 1; /* o arquivo não diz quantos vértices: o maior índice + 1 (§4.9) */
            }
        }
        Conv_U32s(c, q + 0x10, 4); /* plano */
    }
    pv = em1(c, e, ovtx, maior, 0x10, "vértices de colisão");
    Conv_U32s(c, pv, (conv_ofs)maior * 4);
    Conv_U32s(c, pn, (conv_ofs)nos * 8);
}

/* §4.8: zona (StgColZone, 0x40), vizinhas e registros */
static void zona(ConvCtx *c, const Ent1 *e, conv_ofs p) {
    conv_u32 mesh, nviz, viz, nreg, regs, i;
    conv_ofs l;
    Conv_U32(c, p); /* mark */
    mesh = Conv_U32(c, p + 4);
    nviz = Conv_U32(c, p + 8);
    viz = Conv_U32(c, p + 0x0C);
    Conv_U32(c, p + 0x10); /* unk10: 0 em todas, relocado e sem leitor */
    nreg = Conv_U32(c, p + 0x14);
    regs = Conv_U32(c, p + 0x18);
    Conv_U32s(c, p + 0x1C, 9); /* sem leitor, center, half */
    /* mesh 0 apontaria para o cabeçalho (§10, item 1): zona que o jogo não consulta, não se segue */
    if (mesh != 0) {
        colisao(c, e, mesh);
    }
    if (POSITIVO(nviz)) {
        l = em1(c, e, viz, nviz, 4, "vizinhas da zona");
        if (!ja(c, l, 4, "vizinhas da zona")) {
            Conv_U32s(c, l, nviz);
        }
    }
    if (POSITIVO(nreg)) {
        l = em1(c, e, regs, nreg, 0x10, "registros da zona");
        if (ja(c, l, 4, "registros da zona")) {
            return;
        }
        for (i = 0; i < nreg && !c->erro; i++) {
            conv_ofs r = l + i * 0x10;
            Conv_U32s(c, r, 2); /* broken, obj */
            mesh = Conv_U32(c, r + 8);
            Conv_U32(c, r + 0x0C);
            if (mesh == 0) {
                Conv_Erro(c, "registro de zona em 0x%lX: malha de colisão de deslocamento 0", (unsigned long)r);
                return;
            }
            colisao(c, e, mesh);
        }
    }
}

/* §4.10: objeto destrutível (StgObj, 0x50) e a lista de pedaços */
static void objeto(ConvCtx *c, const Ent1 *e, conv_ofs p) {
    conv_u32 partes[6], n, pedacos, i;
    conv_ofs l;
    Conv_U32s(c, p, 3); /* state, unk4, hp */
    for (i = 0; i < 6; i++) {
        partes[i] = Conv_U32(c, p + 0x0C + i * 4);
    }
    n = Conv_U32(c, p + 0x24);
    pedacos = Conv_U32(c, p + 0x28);
    Conv_U32s(c, p + 0x2C, 9); /* animEnd, frame, type, parent, unk3C, hitPos */
    /* parte 0 apontaria para o cabeçalho (§10, item 1): não se segue */
    for (i = 0; i < 6 && !c->erro; i++) {
        if (partes[i] != 0) {
            parte(c, e, partes[i]);
        }
    }
    if (n == 0) {
        return;
    }
    l = em1(c, e, pedacos, n, 4, "pedaços do objeto");
    if (ja(c, l, 4, "pedaços do objeto")) {
        return;
    }
    for (i = 0; i < n && !c->erro; i++) {
        parte(c, e, Conv_U32(c, l + i * 4));
    }
}

/* palavra que celula() já trocou: no buffer ela está em big-endian */
static conv_u32 trocada32(ConvCtx *c, conv_ofs p) {
    const conv_u8 *q;
    if (!Conv_Cabe(c, p, 4, "célula")) {
        return 0;
    }
    q = c->buf + p;
    return (conv_u32)q[0] << 24 | (conv_u32)q[1] << 16 | (conv_u32)q[2] << 8 | (conv_u32)q[3];
}

/* B14: StgModel_CullCell e StgModel_CullCellNarrow (SLUS 0x1156E0..0x115950,
   iguais ao BT3) leem partCount palavras da lista da célula. O B14 deixa uma
   palavra antiga no alinhamento de 16 depois da lista; nenhum leitor a vê. */
static void vaos_arvore_bt4(ConvCtx *c, const Ent1 *e, conv_u32 desl, int prof) {
    conv_ofs p, fim, lim;
    conv_u32 n, partes, i;
    if (c->erro || prof > 64 || desl > (e->fim - e->ini) / 4 || e->fim - e->ini - desl * 4 < 0x40) {
        return; /* celula() já recusou ou conferiu estes limites */
    }
    p = e->ini + (conv_ofs)desl * 4;
    n = trocada32(c, p + 0x38);
    partes = trocada32(c, p + 0x3C);
    if (POSITIVO(n) && partes != 0 && partes <= (e->fim - e->ini) / 4 &&
        n <= (e->fim - e->ini - (conv_ofs)partes * 4) / 4) {
        fim = e->ini + (conv_ofs)partes * 4 + (conv_ofs)n * 4;
        lim = (fim + 15) & ~(conv_ofs)15;
        Conv_RestoBytes(c, fim, lim < e->fim ? lim : e->fim);
    }
    for (i = 0; i < 8 && !c->erro; i++) {
        conv_u32 f = trocada32(c, p + 4 + i * 4);
        if (f != 0) {
            vaos_arvore_bt4(c, e, f, prof + 1);
        }
    }
}

/* B14: malhas de colisão sem referência (nenhuma palavra do arquivo tem o
   deslocamento delas). Uma malha só é alcançada pelo ponteiro de uma zona ou
   registro (§4.8), relocado por BtlStage_Relocate (SLUS 0x114C60..0x115170,
   igual ao BT3); nós, polígonos e vértices vêm dela com gColMeshBase. Aceita
   só a forma exata da §4.9 (cabeçalho, vértices, polígonos e nós contíguos,
   nós = 2 x polígonos - 1, índices dentro) e preserva os bytes. */
static conv_ofs colisao_orfa_bt4(ConvCtx *c, const Ent1 *e, conv_ofs p) {
    conv_u32 h[6], nv, maior = 0, i, k;
    conv_ofs pv, pp, pn, fim, q;
    for (i = 0; i < 6; i++) {
        h[i] = Conv_Ler32(c, p + i * 4);
    }
    pv = p + 0x30;
    pp = e->ini + (conv_ofs)h[4] * 4;
    pn = e->ini + (conv_ofs)h[3] * 4;
    if (c->erro || h[1] == 0 || h[1] >= 0x10000000u || h[0] != 2 * h[1] - 1 || h[2] != 0 ||
        h[5] != (pv - e->ini) / 4 || h[4] < h[5] || h[4] > (e->fim - e->ini) / 4 || (pp - pv) % 0x10 != 0 ||
        h[3] != h[4] + h[1] * 8 || h[3] > (e->fim - e->ini) / 4 || h[0] > (e->fim - pn) / 0x20) {
        Conv_Erro(c, "entrada 1: byte 0x%lX não reconhecido (não é enchimento nem malha de colisão órfã)",
                  (unsigned long)p);
        return p;
    }
    nv = (conv_u32)((pp - pv) / 0x10);
    fim = pn + (conv_ofs)h[0] * 0x20;
    for (i = 0; i < h[1] && !c->erro; i++) {
        q = pp + i * 0x20;
        for (k = 0; k < 3; k++) {
            conv_u32 v = Conv_Ler32(c, q + 4 + k * 4);
            if (v >= nv) {
                Conv_Erro(c, "malha de colisão órfã em 0x%lX: vértice %lu de %lu", (unsigned long)p,
                          (unsigned long)v, (unsigned long)nv);
            } else if (v + 1 > maior) {
                maior = v + 1;
            }
        }
    }
    for (i = 0; i < h[0] && !c->erro; i++) {
        conv_u32 esq = Conv_Ler32(c, pn + i * 0x20 + 0x18), dir = Conv_Ler32(c, pn + i * 0x20 + 0x1C);
        if (dir == 0xFFFFFFFFu ? esq >= h[1] : esq >= h[0] || dir >= h[0]) {
            Conv_Erro(c, "malha de colisão órfã em 0x%lX: nó %lu fora", (unsigned long)p, (unsigned long)i);
        }
    }
    if (!c->erro && maior != nv) {
        Conv_Erro(c, "malha de colisão órfã em 0x%lX: %lu vértices, %lu usados", (unsigned long)p,
                  (unsigned long)nv, (unsigned long)maior);
    }
    if (!c->erro) {
        Conv_Bytes(c, p, fim - p);
    }
    return fim;
}

static void colisoes_orfas_bt4(ConvCtx *c, const Ent1 *e) {
    conv_ofs p = (e->ini + 15) & ~(conv_ofs)15;
    while (!c->erro && p < e->fim && e->fim - p >= 0x30) {
        if (Conv_Marca(c, p) == CONV_LIVRE && Conv_Ler32(c, p) != 0) {
            p = (colisao_orfa_bt4(c, e, p) + 15) & ~(conv_ofs)15;
        } else {
            p += 16;
        }
    }
}

static void entrada1(ConvCtx *c, conv_ofs a, conv_ofs b, int bt4) {
    Ent1 e;
    conv_u32 h[24], i, j;
    conv_ofs p, l;
    e.ini = a;
    e.fim = b;
    e.timers = a;
    e.ntimers = 0;
    e.bt4 = bt4;
    if (b - a < 0x60) {
        Conv_Erro(c, "entrada 1 em 0x%lX: menor que o cabeçalho", (unsigned long)a);
        return;
    }
    /* §4.1: cabeçalho. A palavra 0 (unk0, sem leitor próprio) vai como dois u16: objetos com parte de
       deslocamento 0 apontam para o cabeçalho, e o jogo mexe no u16 em +0x02 (§10, item 1) */
    Conv_U16s(c, a, 2);
    h[0] = 0;
    for (i = 1; i < 24; i++) {
        h[i] = Conv_U32(c, a + i * 4);
    }
    if (c->erro) {
        return;
    }
    /* §4.4: temporizadores e listas de quadros */
    if (h[4] != 0) {
        e.timers = em1(c, &e, h[5], h[4], 0x10, "temporizadores");
        e.ntimers = h[4];
        for (i = 0; i < h[4] && !c->erro; i++) {
            conv_u32 n, q;
            p = e.timers + i * 0x10;
            Conv_U16(c, p); /* flags */
            n = Conv_U16(c, p + 2);
            q = Conv_U32(c, p + 4);
            Conv_U32s(c, p + 8, 2); /* time, period */
            if (n != 0) {
                l = em1(c, &e, q, n, 4, "quadros do temporizador");
                if (!ja(c, l, 4, "quadros do temporizador")) {
                    Conv_U32s(c, l, n);
                }
            }
        }
        Conv_Onde(c, "temporizadores", 0);
    }
    if (c->erro) {
        return;
    }
    /* §4.3: nós de transformação e chaves */
    if (h[12] != 0) {
        conv_ofs nos = em1(c, &e, h[13], h[12], 0x50, "nós");
        for (i = 0; i < h[12] && !c->erro; i++) {
            conv_u32 n, k;
            p = nos + i * 0x50;
            Conv_U32s(c, p, 16); /* mtx */
            n = Conv_U32(c, p + 0x40);
            k = Conv_U32(c, p + 0x44);
            Conv_U32s(c, p + 0x48, 2); /* endFrame, body */
            if (POSITIVO(n)) {
                l = em1(c, &e, k, n, 0x20, "chaves do nó");
                if (!ja(c, l, 4, "chaves do nó")) {
                    Conv_U32s(c, l, (conv_ofs)n * 8);
                }
            }
        }
        Conv_Onde(c, "nós", 0);
    }
    if (c->erro) {
        return;
    }
    /* §4.5: grupos, materiais, malhas, cadeias */
    if (h[6] != 0) {
        conv_ofs g = em1(c, &e, h[7], h[6], 8, "grupos");
        for (i = 0; i < h[6] && !c->erro; i++) {
            conv_u32 n, m;
            p = g + i * 8;
            Conv_U16(c, p); /* unk0 */
            n = Conv_U16(c, p + 2);
            m = Conv_U32(c, p + 4);
            if (n != 0) {
                l = em1(c, &e, m, n, 0x10, "materiais");
                for (j = 0; j < n && !c->erro; j++) {
                    material(c, &e, l + j * 0x10);
                }
            }
        }
        Conv_Onde(c, "grupos", 0);
    }
    if (c->erro) {
        return;
    }
    /* §4.6: tabela de visibilidade (bytes, reescrita a cada vista) */
    if (POSITIVO(h[10])) {
        Conv_Bytes(c, em1(c, &e, h[11], h[10], 1, "tabela de visibilidade"), h[10]);
    }
    /* §4.6: listas de partes (vetores de partes contíguas) */
    if (h[8] != 0) {
        conv_ofs lp = em1(c, &e, h[9], h[8], 8, "listas de partes");
        for (i = 0; i < h[8] && !c->erro; i++) {
            conv_u32 n, it;
            p = lp + i * 8;
            n = Conv_U32(c, p);
            it = Conv_U32(c, p + 4);
            if (n != 0) {
                l = em1(c, &e, it, n, 0x20, "partes da lista");
                for (j = 0; j < n && !c->erro; j++) {
                    parte(c, &e, (conv_u32)((l - a) / 4 + j * 8));
                }
            }
        }
        Conv_Onde(c, "listas de partes", 0);
    }
    if (c->erro) {
        return;
    }
    /* §4.7: árvore de recorte */
    if (h[20] == 0) {
        Conv_Erro(c, "árvore de recorte de deslocamento 0");
    }
    celula(c, &e, h[20], 0);
    Conv_Onde(c, "árvore", 0);
    if (c->erro) {
        return;
    }
    /* §4.8, §4.9: zonas e malhas de colisão */
    if (h[14] != 0) {
        conv_ofs z = em1(c, &e, h[15], h[14], 0x40, "zonas");
        for (i = 0; i < h[14] && !c->erro; i++) {
            zona(c, &e, z + i * 0x40);
            Conv_Onde(c, "zona %lu", (unsigned long)i);
        }
    }
    if (c->erro) {
        return;
    }
    /* §4.10: objetos e limites */
    if (h[17] != 0) {
        conv_ofs o = em1(c, &e, h[18], h[17], 0x50, "objetos");
        for (i = 0; i < h[17] && !c->erro; i++) {
            objeto(c, &e, o + i * 0x50);
            Conv_Onde(c, "objeto %lu", (unsigned long)i);
        }
    }
    if (c->erro) {
        return;
    }
    if (h[16] == 0) {
        Conv_Erro(c, "limites de deslocamento 0");
    }
    Conv_U32s(c, em1(c, &e, h[16], 1, 0xC, "limites"), 3);
    /* §4.11: o arquivo de textura, com os deslocamentos a partir do início da entrada 1. Por último: o
       Conv_Zeros dele vai até o fim da entrada */
    p = em1(c, &e, h[21], 1, 0x14, "texturas do cenário");
    if (!c->erro && bt4) {
        /* No B14 a árvore e as zonas vêm depois das texturas: os vãos e as
           malhas órfãs só se reconhecem com tudo o mais já marcado. */
        Conv_TexFileRegistros(c, a, p, b, 0);
        Conv_Onde(c, "texturas", 0);
        vaos_arvore_bt4(c, &e, h[20], 0);
        colisoes_orfas_bt4(c, &e);
    } else if (!c->erro) {
        Conv_TexFileEm(c, a, p, b, 0);
        Conv_Onde(c, "texturas", 0);
    }
    if (c->erro) {
        return;
    }
    /* §4.12: todo byte que nenhuma parte cobre é zero */
    Conv_Zeros(c, a, b, "entrada 1");
}

/* ------------------------------------------------------------------ entrada 2 (§5) */

/* tamanho de registro de cada uma das 20 listas (sizeof da struct do leitor) */
static const conv_u8 sTamLista[20] = {
    0x40, 0x10, 0x20, 0x10, 0x20, 0x20, 0x20, 0x10, 0x0C, 0x0C,
    0x20, 0x18, 0x18, 0x04, 0x0C, 0x08, 0x04, 0x08, 0x04, 0x18,
};

static void registro2(ConvCtx *c, conv_u32 k, conv_ofs r, int bt4) {
    switch (k) {
    case 0: Conv_U32s(c, r, 16); break;                  /* objDefs (0x10..0x1B sem leitor: palavras) */
    case 1: /* env; (13/11/2026) o B14 guarda o destino da troca de cenário como byte em +0xD (src/battle/stg_b.c,
               BtlStage_GetChangeTarget) e não lê +0xC como palavra, que o BT3 lê (changeKind) */
        if (bt4) {
            Conv_U32s(c, r, 3);
            Conv_Bytes(c, r + 0xC, 4);
        } else {
            Conv_U32s(c, r, 4);
        }
        break;
    case 2: Conv_U32s(c, r, 8); break;                   /* light */
    case 3: Conv_U32s(c, r, 4); break;                   /* points */
    case 4: case 5: case 6: Conv_U32s(c, r, 8); break;   /* starts, altStarts, places */
    case 7: Conv_U32(c, r); Conv_Bytes(c, r + 4, 10); break;            /* StgDepthTintParam */
    case 8: Conv_U32s(c, r, 2); Conv_Bytes(c, r + 8, 4); break;         /* StgGlareParam */
    case 9: Conv_U32(c, r); Conv_Bytes(c, r + 4, 6); break;             /* StgFogParams */
    case 10: /* StgSurfRec */
        Conv_U32s(c, r, 5);
        Conv_U16(c, r + 0x14);
        Conv_Bytes(c, r + 0x16, 9);
        /* modo teste: na arena 11 do B14 o enchimento +0x1F (sem leitor) não é zero; preserva o byte */
        if (sTesteBT4 && Conv_Marca(c, r + 0x1F) == CONV_LIVRE) {
            Conv_Bytes(c, r + 0x1F, 1);
        }
        break;
    case 11: Conv_U32s(c, r, 5); Conv_U16s(c, r + 0x14, 2); break;      /* StgWeatherRec */
    case 12: /* EftGndDustStage */
        Conv_U32(c, r);
        Conv_Bytes(c, r + 4, 8);
        Conv_U32s(c, r + 0x0C, 2);
        Conv_U16(c, r + 0x14);
        Conv_Bytes(c, r + 0x16, 2);
        break;
    case 13: case 18: Conv_U32(c, r); break;             /* flags (list70, list98) */
    case 14: Conv_Bytes(c, r, 12); break;                /* cores de luz */
    case 15: Conv_Bytes(c, r, 8); break;                 /* cores do escurecimento */
    case 16: Conv_Bytes(c, r, 4); break;                 /* luz ambiente */
    case 17: Conv_U32(c, r); Conv_Bytes(c, r + 4, 4); break;            /* GfxWaterStage */
    default: Conv_U32(c, r); Conv_Bytes(c, r + 4, 16); Conv_U32(c, r + 0x14); break; /* StgHazeParam */
    }
}

/* §5: StgDataA, cabeçalho de 0xA8 (unk0, unk4, 20 pares contagem / deslocamento em bytes a partir de a) */
static void entrada2(ConvCtx *c, conv_ofs a, conv_ofs b, int bt4) {
    conv_u32 n[20], o[20], k, i;
    if (b - a < 0xA8) {
        Conv_Erro(c, "entrada 2 em 0x%lX: menor que o cabeçalho", (unsigned long)a);
        return;
    }
    Conv_U32s(c, a, 2);
    for (k = 0; k < 20; k++) {
        n[k] = Conv_U32(c, a + 8 + k * 8);
        o[k] = Conv_U32(c, a + 12 + k * 8);
    }
    for (k = 0; k < 20 && !c->erro; k++) {
        if (n[k] == 0) {
            continue;
        }
        if (o[k] < 0xA8 || o[k] > b - a || !cabem(c, a + o[k], n[k], sTamLista[k], b, "lista da entrada 2")) {
            Conv_Erro(c, "entrada 2: lista do par 0x%lX com %lu registros em +0x%lX", (unsigned long)(8 + k * 8),
                      (unsigned long)n[k], (unsigned long)o[k]);
            return;
        }
        for (i = 0; i < n[k] && !c->erro; i++) {
            registro2(c, k, a + o[k] + i * sTamLista[k], bt4);
        }
    }
    Conv_Zeros(c, a, b, "entrada 2");
}

/* ------------------------------------------------------------------ entradas de efeito (§7) */

/* §7.2: entrada 7, quatro s32 e EftMeshData (deslocamentos em bytes a partir do EftMeshData) */
static void entrada7(ConvCtx *c, conv_ofs a, conv_ofs b, int bt4) {
    conv_ofs d = a + 0x10;
    conv_u32 ng, tris, vtx, g, nt = 0, nv = 0, i, k;
    if (b - a < 0x20) {
        Conv_Erro(c, "entrada 7 em 0x%lX: curta", (unsigned long)a);
        return;
    }
    Conv_U32s(c, a, 4); /* tamanho, unk2B8, velocidade, ângulo */
    Conv_U32(c, d);     /* unk0 */
    ng = Conv_U32(c, d + 4);
    tris = Conv_U32(c, d + 8);
    vtx = Conv_U32(c, d + 12);
    if (c->erro || !cabem(c, d + 0x10, ng, 0x10, b, "grupos da malha rolante") || tris > b - d || vtx > b - d) {
        Conv_Erro(c, "entrada 7: %lu grupos, triângulos em +0x%lX, vértices em +0x%lX", (unsigned long)ng,
                  (unsigned long)tris, (unsigned long)vtx);
        return;
    }
    if (bt4 && ng == 0) {
        /* EftMesh_Init e as quatro rotinas de desenho, SLUS
           0x1A7608..0x1A8720, iguais ao BT3: somente os grupos levam
           aos triângulos e vértices. 01560 guarda uma malha antiga
           depois do cabeçalho, mas numGroups=0 não a alcança. */
        Conv_RestoBytes(c, d + 0x10, b);
        return;
    }
    for (g = 0; g < ng; g++) {
        conv_u32 num = Conv_U32(c, d + 0x10 + g * 16), primeiro;
        Conv_U32(c, d + 0x14 + g * 16);
        primeiro = Conv_U32(c, d + 0x18 + g * 16);
        Conv_U32(c, d + 0x1C + g * 16);
        if (num >= 0x10000000u || primeiro >= 0x10000000u) {
            Conv_Erro(c, "entrada 7: grupo %lu com %lu triângulos a partir de %lu", (unsigned long)g,
                      (unsigned long)num, (unsigned long)primeiro);
            return;
        }
        if (primeiro + num > nt) {
            nt = primeiro + num; /* a contagem é o maior firstTri + numTris */
        }
    }
    if (!cabem(c, d + tris, nt, 0x10, b, "triângulos da malha rolante")) {
        return;
    }
    for (i = 0; i < nt && !c->erro; i++) {
        for (k = 0; k < 3; k++) {
            conv_u32 v = Conv_U32(c, d + tris + i * 16 + k * 4);
            if (v >= 0x10000000u) {
                Conv_Erro(c, "entrada 7: triângulo %lu com vértice %lu", (unsigned long)i, (unsigned long)v);
                return;
            }
            if (v + 1 > nv) {
                nv = v + 1; /* o maior índice usado + 1 */
            }
        }
        Conv_U32(c, d + tris + i * 16 + 12); /* tex */
    }
    if (!cabem(c, d + vtx, nv, 0x30, b, "vértices da malha rolante")) {
        return;
    }
    Conv_U32s(c, d + vtx, (conv_ofs)nv * 12);
    Conv_Zeros(c, a, b, "entrada 7");
}

/* §7.3: entrada 13, superfície refletora (EftSurfParam + EftSurfFile; deslocamentos em bytes a partir do
   EftSurfFile) */
static void entrada13(ConvCtx *c, conv_ofs a, conv_ofs b) {
    conv_ofs f = a + 0x40;
    conv_u32 versao, nbloco, bloco, ntex, texs, nmalhas, malhas, i;
    if (b - a < 0x60) {
        Conv_Erro(c, "entrada 13 em 0x%lX: curta", (unsigned long)a);
        return;
    }
    Conv_U32s(c, a, 16);   /* EftSurfParam */
    Conv_Bytes(c, f, 4);   /* assinatura (sem leitor) */
    versao = Conv_U32(c, f + 4);
    nbloco = Conv_U32(c, f + 8);
    bloco = Conv_U32(c, f + 0x0C);
    ntex = Conv_U32(c, f + 0x10);
    texs = Conv_U32(c, f + 0x14);
    nmalhas = Conv_U32(c, f + 0x18);
    malhas = Conv_U32(c, f + 0x1C);
    if (c->erro) {
        return;
    }
    if (versao != 4) {
        Conv_Erro(c, "entrada 13: version %lu (o código exige 4)", (unsigned long)versao);
        return;
    }
    /* bloco unkC: só relocado, ninguém o lê; u32 por hipótese (§7.3, §11) */
    if (POSITIVO(nbloco)) {
        if (bloco > b - f || !cabem(c, f + bloco, nbloco, 0x100, b, "bloco unkC da entrada 13")) {
            Conv_Erro(c, "entrada 13: bloco unkC em +0x%lX", (unsigned long)bloco);
            return;
        }
        Conv_U32s(c, f + bloco, (conv_ofs)nbloco * 0x40);
    }
    if (ntex != 0) {
        if (texs > b - f || !cabem(c, f + texs, ntex, 0x40, b, "texturas da entrada 13")) {
            Conv_Erro(c, "entrada 13: texturas em +0x%lX", (unsigned long)texs);
            return;
        }
        for (i = 0; i < ntex && !c->erro; i++) {
            conv_ofs t = f + texs + i * 0x40;
            conv_u32 pix = Conv_U32(c, t), clut = Conv_U32(c, t + 4);
            conv_u32 ptam = Conv_U32(c, t + 8), ctam = Conv_U32(c, t + 12);
            Conv_U32s(c, t + 0x10, 6);
            Conv_U64(c, t + 0x28); /* tex0 */
            Conv_U64(c, t + 0x30); /* unk30, lido inteiro */
            Conv_U32s(c, t + 0x38, 2);
            if (pix != 0) {
                Conv_PacoteImagem(c, f + pix, ptam);
            }
            if (clut != 0) {
                Conv_PacoteImagem(c, f + clut, ctam);
            }
        }
    }
    if (nmalhas != 0) {
        if (malhas > b - f || !cabem(c, f + malhas, nmalhas, 0x60, b, "superfícies da entrada 13")) {
            Conv_Erro(c, "entrada 13: superfícies em +0x%lX", (unsigned long)malhas);
            return;
        }
        for (i = 0; i < nmalhas && !c->erro; i++) {
            conv_ofs m = f + malhas + i * 0x60;
            conv_u32 nt, tri;
            Conv_U32(c, m); /* tex */
            nt = Conv_U32(c, m + 4);
            tri = Conv_U32(c, m + 8);
            Conv_U32s(c, m + 0x0C, 0x15);
            if (POSITIVO(nt)) {
                if (tri > b - f || !cabem(c, f + tri, nt, 0x90, b, "triângulos da entrada 13")) {
                    Conv_Erro(c, "entrada 13: superfície %lu com triângulos em +0x%lX", (unsigned long)i,
                              (unsigned long)tri);
                    return;
                }
                if (!ja(c, f + tri, 4, "triângulos da entrada 13")) {
                    Conv_U32s(c, f + tri, (conv_ofs)nt * 36);
                }
            }
        }
    }
    Conv_Zeros(c, a, b, "entrada 13");
}

/* ------------------------------------------------------------------ entrada 9 (§8) */

/* fim do bloco que começa em x: o menor deslocamento da tabela maior que x, ou o fim da entrada */
static conv_ofs fim_bloco(ConvCtx *c, conv_ofs a, conv_ofs b, conv_u32 n, conv_ofs x) {
    conv_ofs fim = b;
    conv_u32 i;
    for (i = 0; i < n; i++) {
        conv_ofs y = a + Conv_Ler32(c, a + 0x10 + i * 4);
        if (y > x && y < fim) {
            fim = y;
        }
    }
    return fim;
}

/* §8.2: contêiner de nós (cabeçalho de 0x10 e Vu1Node encadeados) e o bloco até as trilhas; devolve os nós */
static conv_u32 nos_vu1(ConvCtx *c, conv_ofs nd, conv_ofs tr) {
    conv_u32 prim, n = 0;
    conv_ofs o;
    if (nd + 0x10 > tr) {
        Conv_Erro(c, "nós em 0x%lX: contêiner curto", (unsigned long)nd);
        return 0;
    }
    prim = Conv_U32(c, nd);
    Conv_U32s(c, nd + 4, 3);
    if (prim < 0x10 || prim % 4 != 0 || prim > tr - nd) {
        Conv_Erro(c, "nós em 0x%lX: primeiro nó em +0x%lX", (unsigned long)nd, (unsigned long)prim);
        return 0;
    }
    for (o = nd + prim; !c->erro;) {
        conv_u32 tam, ultimo, malha;
        if (o + 0xF0 > tr) {
            Conv_Erro(c, "nó em 0x%lX passa das trilhas", (unsigned long)o);
            return 0;
        }
        n++;
        tam = Conv_U32(c, o);
        Conv_U32(c, o + 4); /* popCount */
        ultimo = Conv_U32(c, o + 8);
        malha = Conv_U32(c, o + 0x0C);
        Conv_U32s(c, o + 0x10, (0xF0 - 0x10) / 4); /* f32 */
        if (tam < 0xF0 || tam % 4 != 0 || tam > tr - o) {
            Conv_Erro(c, "nó em 0x%lX: size 0x%lX", (unsigned long)o, (unsigned long)tam);
            return 0;
        }
        /* com hasMesh, o pacote DMA/VIF em +0xF0 termina exatamente no fim do nó */
        if (malha != 0 && Conv_PacoteVif(c, o + 0xF0, o + tam) != o + tam && !c->erro) {
            Conv_Erro(c, "nó em 0x%lX: o pacote VIF não fecha com size 0x%lX", (unsigned long)o, (unsigned long)tam);
        }
        o += tam;
        if (ultimo != 0) {
            break;
        }
    }
    /* depois do último nó, até as trilhas: bloco que ninguém lê (u32 por hipótese, §8, §11) */
    if (!c->erro && (tr - o) % 4 != 0) {
        Conv_Erro(c, "nós em 0x%lX: o resto até as trilhas não é múltiplo de 4", (unsigned long)nd);
    }
    Conv_U32s(c, o, (tr - o) / 4);
    return n;
}

/* §8.3: trilhas (Vu1Track), uma por nó, em sequência */
static void trilhas(ConvCtx *c, conv_ofs t, conv_ofs fim, conv_u32 n) {
    conv_u32 i, k;
    for (i = 0; i < n && !c->erro; i++) {
        if (t + 0x10 > fim) {
            Conv_Erro(c, "trilha em 0x%lX passa do bloco", (unsigned long)t);
            return;
        }
        Conv_U32s(c, t, 2);  /* 0x00..0x07 sem leitor */
        Conv_U16(c, t + 8);  /* 0x08..0x09 sem leitor (zero) */
        k = Conv_U16(c, t + 0x0A); /* keyCount */
        Conv_U16s(c, t + 0x0C, 2); /* length (u16 de StgAnimTrack), zero */
        if (!cabem(c, t + 0x10, k, 0x20, fim, "chaves da trilha")) {
            return;
        }
        Conv_U32s(c, t + 0x10, (conv_ofs)k * 8);
        t += 0x10 + (conv_ofs)k * 0x20;
    }
}

/* §8: entrada 9, objetos animados (StgOfsTable + trincas TexFile, nós, trilhas; deslocamentos em bytes a partir
   da tabela) */
static void entrada9(ConvCtx *c, conv_ofs a, conv_ofs b) {
    conv_u32 n, i, k;
    if (b - a < 0x10) {
        Conv_Erro(c, "entrada 9 em 0x%lX: curta", (unsigned long)a);
        return;
    }
    Conv_Bytes(c, a, 4); /* assinatura (sem leitor) */
    Conv_U32(c, a + 4);
    n = Conv_U32(c, a + 8);
    Conv_U32(c, a + 0x0C);
    if (c->erro || n % 3 != 0 || !cabem(c, a + 0x10, n, 4, b, "tabela da entrada 9")) {
        Conv_Erro(c, "entrada 9: count %lu", (unsigned long)n);
        return;
    }
    for (i = 0; i < n; i++) {
        conv_u32 x = Conv_Ler32(c, a + 0x10 + i * 4);
        if (x < 0x10 + n * 4 || x >= b - a) {
            Conv_Erro(c, "entrada 9: deslocamento %lu = 0x%lX fora da entrada", (unsigned long)i, (unsigned long)x);
            return;
        }
    }
    for (i = 0; i < n && !c->erro; i += 3) {
        conv_ofs nd = a + Conv_Ler32(c, a + 0x14 + i * 4);
        conv_ofs tr = a + Conv_Ler32(c, a + 0x18 + i * 4);
        if (tr <= nd) {
            Conv_Erro(c, "entrada 9: animação %lu com as trilhas antes dos nós", (unsigned long)(i / 3));
            return;
        }
        k = nos_vu1(c, nd, tr);
        trilhas(c, tr, fim_bloco(c, a, b, n, tr), k);
        Conv_Onde(c, "animação %lu", (unsigned long)(i / 3));
    }
    /* os TexFile (base no próprio TexFile, como 7.1) depois dos nós e trilhas: cada um vai até o bloco seguinte */
    for (i = 0; i < n && !c->erro; i += 3) {
        conv_ofs tx = a + Conv_Ler32(c, a + 0x10 + i * 4);
        Conv_TexFile(c, tx, fim_bloco(c, a, b, n, tx), 0);
        Conv_Onde(c, "texturas da animação %lu", (unsigned long)(i / 3));
    }
    Conv_U32s(c, a + 0x10, n); /* os deslocamentos, lidos acima sem trocar */
    Conv_Zeros(c, a, b, "entrada 9");
}

/* ------------------------------------------------------------------ navegação, MEF0, caminhos (§9) */

/* §9.1: entrada 16, StgNavData */
static void entrada16(ConvCtx *c, conv_ofs a, conv_ofs b) {
    conv_u32 versao, n, i;
    if (b - a < 0x10) {
        Conv_Erro(c, "entrada 16 em 0x%lX: curta", (unsigned long)a);
        return;
    }
    versao = Conv_U32(c, a);
    n = Conv_U32(c, a + 4);
    Conv_U32s(c, a + 8, 2); /* unk8, nodes (gravado) */
    if (c->erro || versao != 1 || !cabem(c, a + 0x10, n, 0x30, b, "nós de navegação")) {
        Conv_Erro(c, "entrada 16: version %lu, %lu nós", (unsigned long)versao, (unsigned long)n);
        return;
    }
    for (i = 0; i < n && !c->erro; i++) {
        conv_ofs p = a + 0x10 + i * 0x30;
        Conv_U32s(c, p, 8);        /* pos, flags, obj, unk18 */
        Conv_U16s(c, p + 0x20, 8); /* link: s16 */
    }
    Conv_Zeros(c, a, b, "entrada 16");
}

/* §9.2: entrada 19, pontos de efeito MEF0 (deslocamentos em bytes a partir de a) */
static void entrada19(ConvCtx *c, conv_ofs a, conv_ofs b) {
    conv_u32 magic, n[3], o[3], k, i;
    if (b - a < 0x20) {
        Conv_Erro(c, "entrada 19 em 0x%lX: curta", (unsigned long)a);
        return;
    }
    magic = Conv_U32(c, a); /* comparado como u32 por BtlStage_BindMef */
    Conv_U32(c, a + 4);
    for (k = 0; k < 3; k++) {
        n[k] = Conv_U32(c, a + 8 + k * 8);
        o[k] = Conv_U32(c, a + 12 + k * 8);
    }
    if (!c->erro && magic != 0x3046454Du) {
        Conv_Erro(c, "entrada 19: magic 0x%08lX não é MEF0", (unsigned long)magic);
        return;
    }
    for (k = 0; k < 3 && !c->erro; k++) {
        if (n[k] == 0) {
            continue;
        }
        if (o[k] < 0x20 || o[k] > b - a || !cabem(c, a + o[k], n[k], 0x30, b, "lista da entrada 19")) {
            Conv_Erro(c, "entrada 19: lista %lu em +0x%lX", (unsigned long)k, (unsigned long)o[k]);
            return;
        }
        for (i = 0; i < n[k] && !c->erro; i++) {
            conv_ofs r = a + o[k] + i * 0x30;
            Conv_U32s(c, r, 6); /* f32 x6 */
            switch (k) {
            case 0: Conv_U16s(c, r + 0x18, 3); Conv_Bytes(c, r + 0x1E, 0x12); break; /* EftGeyserRec */
            case 1: Conv_U16s(c, r + 0x18, 2); Conv_Bytes(c, r + 0x1C, 0x14); break; /* EftSmokeSrc */
            default: Conv_U16(c, r + 0x18); Conv_Bytes(c, r + 0x1A, 0x16); break;    /* EftStageMarker */
            }
        }
    }
    Conv_Zeros(c, a, b, "entrada 19");
}

/* §9.3: entrada 24, StgPathTable (deslocamentos em bytes a partir de a) */
static void entrada24(ConvCtx *c, conv_ofs a, conv_ofs b) {
    conv_u32 n, cam, i;
    if (b - a < 0x14) {
        Conv_Erro(c, "entrada 24 em 0x%lX: curta", (unsigned long)a);
        return;
    }
    Conv_Bytes(c, a, 4); /* assinatura (sem leitor) */
    Conv_U32(c, a + 4);
    n = Conv_U32(c, a + 8);
    cam = Conv_U32(c, a + 0x0C);
    Conv_U32(c, a + 0x10); /* relocated */
    if (c->erro) {
        return;
    }
    if (n != 0 && (cam > b - a || !cabem(c, a + cam, n, 0x10, b, "caminhos"))) {
        Conv_Erro(c, "entrada 24: %lu caminhos em +0x%lX", (unsigned long)n, (unsigned long)cam);
        return;
    }
    for (i = 0; i < n && !c->erro; i++) {
        conv_ofs p = a + cam + i * 0x10;
        conv_u32 fim = Conv_U32(c, p), pts = Conv_U32(c, p + 4);
        Conv_U32s(c, p + 8, 2); /* first, unkC */
        if (!POSITIVO(fim)) {
            continue;
        }
        if (pts > b - a || !cabem(c, a + pts, fim, 0x30, b, "pontos do caminho")) {
            Conv_Erro(c, "entrada 24: caminho %lu com %lu pontos em +0x%lX", (unsigned long)i, (unsigned long)fim,
                      (unsigned long)pts);
            return;
        }
        if (!ja(c, a + pts, 4, "pontos do caminho")) {
            Conv_U32s(c, a + pts, (conv_ofs)fim * 12); /* f32 x, y, z e 0x24 bytes em palavras */
        }
    }
    Conv_Zeros(c, a, b, "entrada 24");
}

/* §7.4: entradas 22 (f32[4]) e 23 (EftBoundParam: f32 x14, s32 otZ) */
static void palavras(ConvCtx *c, conv_ofs a, conv_ofs b, conv_u32 n, const char *oque) {
    if (b - a < n * 4) {
        Conv_Erro(c, "%s em 0x%lX: curta", oque, (unsigned long)a);
        return;
    }
    Conv_U32s(c, a, n);
    Conv_Zeros(c, a, b, oque);
}

/* ------------------------------------------------------------------ o arquivo (§2, §3) */

static void cenario_versao(ConvCtx *c, conv_ofs base, conv_ofs tam, int bt4) {
    conv_u32 ent[N_ENTRADAS + 2], n, i;
    n = Conv_Tabela(c, base, tam, ent, N_ENTRADAS);
    /* A entrada 25 não tem leitor (stg_a..stg_c; cenario.md 11). Na
       variante com 24, a palavra 25 já é o fim, sem deslocar os recursos. */
    if (!c->erro && n != 24 && n != N_ENTRADAS) {
        Conv_Erro(c, "cenário com %lu entradas (esperado 24 ou %d)", (unsigned long)n, N_ENTRADAS);
    }
    if (!c->erro && ent[1] != (n == 24 ? 0x70 : 0x80)) {
        Conv_Erro(c, "cenário com a entrada 1 em 0x%lX (esperado 0x70 ou 0x80 conforme a contagem)", (unsigned long)ent[1]);
    }
    if (c->erro) {
        return;
    }
    for (i = 1; i <= n && !c->erro; i++) {
        conv_ofs a = base + ent[i], b = base + ent[i + 1];
        if (a == b) {
            continue;
        }
        switch (i) {
        case 1: entrada1(c, a, b, bt4); break;
        case 2: entrada2(c, a, b, bt4); break;
        case 3: case 4: case 5: Conv_Camera(c, a, b); break; /* §6: DemoCamAnim */
        case 6: case 10: case 11: case 14: case 18: case 20: case 21: /* §7.1 */
            if (bt4) {
                Conv_TexFileBT4(c, a, b); /* EftStageScroll_Load 0x135420 e EftTexSet_Load*, iguais ao BT3 */
            } else {
                Conv_TexFile(c, a, b, 0);
            }
            break;
        case 7: entrada7(c, a, b, bt4); break;
        case 9: entrada9(c, a, b); break;
        case 13: entrada13(c, a, b); break;
        case 16: entrada16(c, a, b); break;
        case 19: entrada19(c, a, b); break;
        case 22: palavras(c, a, b, 4, "entrada 22"); break;
        case 23: palavras(c, a, b, 15, "entrada 23"); break;
        case 24: entrada24(c, a, b); break;
        default: vazia(c, ent, i); break; /* 8, 12, 15, 17, 25: sem leitor (§11) */
        }
        Conv_Onde(c, "entrada %lu", (unsigned long)i);
    }
}

void Conv_Cenario(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    if (!c->bits) {
        cenario_versao(c, base, tam, 0);
        return;
    }
    /* a carga híbrida (modo de bits): a tabela dos aliases no lugar das larguras, só durante esta conversão */
    sVistosCap = 4096;
    sVistosN = 0;
    sVistos = (CenarioVisto *)calloc(sVistosCap, sizeof(CenarioVisto));
    if (sVistos == NULL) {
        Conv_Erro(c, "cenário: sem memória para os aliases do modo de bits");
        return;
    }
    if (sVistosCap > sVistosPico) {
        sVistosPico = sVistosCap;
    }
    cenario_versao(c, base, tam, 0);
    free(sVistos);
    sVistos = NULL;
}

void Conv_CenarioBT4(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    conv_u8 *bits, *larguras;
    conv_ofs p;
    if (!c->bits) {
        cenario_versao(c, base, tam, 1);
        return;
    }
    /* Só preparo offline: ja() precisa das larguras, ausentes nos bits.
       A mesma validação por byte decide aliases nas duas interfaces. */
    if (base != 0 || tam != c->tam) {
        Conv_Erro(c, "cenário B14 em bits: esperado arquivo inteiro");
        return;
    }
    larguras = (conv_u8 *)calloc(tam, 1);
    if (!larguras) {
        Conv_Erro(c, "cenário B14: memória para as larguras");
        return;
    }
    bits = c->feito;
    c->feito = larguras;
    c->bits = 0;
    cenario_versao(c, base, tam, 1);
    for (p = 0; p < tam; p++) {
        if (larguras[p]) bits[p >> 3] |= (conv_u8)(1u << (p & 7));
    }
    c->feito = bits;
    c->bits = 1;
    free(larguras);
}


/* Antecipação no PC de um caso já existente em Port_TagStageRepair
   (port/src/gs/stage_scale.cpp, Tag Team nativo integrado, AGPL-3.0).
   Não é um comportamento deduzido do MIPS original: a referência é a
   normalização que a build x86 atual faz antes de BtlStage_Relocate.
   Só o caso de malha autocontida com três offsets antigos é aceito;
   não esvazia polígonos nem substitui malha de zona distante. */
static int coord_rebase_bt4(ConvCtx *c, conv_ofs p, conv_u32 n) {
    conv_u32 i;
    for (i = 0; i < n; i++) {
        /* Bits IEEE-754 de abs(x) <= 10000000.0f; exclui NaN/Inf. */
        if ((Conv_Ler32(c, p + i * 4) & 0x7FFFFFFFu) > 0x4B189680u) return 0;
    }
    return !c->erro;
}

static void rebase_gravar32_bt4(ConvCtx *c, conv_ofs p, conv_u32 x) {
    c->buf[p] = (conv_u8)x;
    c->buf[p + 1] = (conv_u8)(x >> 8);
    c->buf[p + 2] = (conv_u8)(x >> 16);
    c->buf[p + 3] = (conv_u8)(x >> 24);
}

static int rebase_malha_bt4(ConvCtx *c, conv_ofs a, conv_ofs b, conv_u32 ofs) {
    conv_ofs p, vp, pp, pn, novo_vp, novo_pp, novo_pn, q;
    conv_u32 nc, nt, nv, i, j, ono, opol, ovtx, negativo = 0;
    if (ofs > (b - a) / 4 || b - a - (conv_ofs)ofs * 4 < 0x30) return 0;
    p = a + (conv_ofs)ofs * 4;
    nc = Conv_Ler32(c, p);
    nt = Conv_Ler32(c, p + 4);
    if (!nc || nc >= 100000 || !nt || nt > nc || nc != 2 * nt - 1) return 0;
    ono = Conv_Ler32(c, p + 12);
    opol = Conv_Ler32(c, p + 16);
    ovtx = Conv_Ler32(c, p + 20);
    if (ono > (b - a) / 4 || opol > (b - a) / 4 || ovtx > (b - a) / 4) return 0;
    pn = a + (conv_ofs)ono * 4;
    pp = a + (conv_ofs)opol * 4;
    vp = a + (conv_ofs)ovtx * 4;
    if (vp == p + 0x30 || pp <= vp || pp > b || pn > b ||
        (pp - vp) % 16 || nt > (b - pp) / 32 || pn != pp + (conv_ofs)nt * 32) return 0;
    /* Um índice negativo basta para o parser nativo recusar a malha
       antiga. Sem isso, não antecipar seu reparo por aproximação. */
    for (i = 0; i < nt && !negativo; i++) {
        for (j = 0; j < 3; j++) {
            if (Conv_Ler32(c, pp + (conv_ofs)i * 32 + 4 + j * 4) >= 0x80000000u) negativo = 1;
        }
    }
    if (!negativo) return 0;
    nv = (conv_u32)((pp - vp) / 16);
    novo_vp = p + 0x30;
    if (pp - vp > b - novo_vp) return 0;
    novo_pp = novo_vp + pp - vp;
    if ((conv_ofs)nt * 32 > b - novo_pp) return 0;
    novo_pn = novo_pp + (conv_ofs)nt * 32;
    if (nc > (b - novo_pn) / 32 || memcmp(c->buf + p + 24, c->buf + novo_pn, 24)) return 0;
    if (!coord_rebase_bt4(c, p + 24, 6)) return 0;
    for (i = 0; i < nc && !c->erro; i++) {
        conv_u32 esq, dir;
        q = novo_pn + (conv_ofs)i * 32;
        if (!coord_rebase_bt4(c, q, 6)) return 0;
        esq = Conv_Ler32(c, q + 24);
        dir = Conv_Ler32(c, q + 28);
        if (dir == 0xFFFFFFFFu ? esq >= nt : esq >= nc || dir >= nc) return 0;
    }
    for (i = 0; i < nt && !c->erro; i++) {
        q = novo_pp + (conv_ofs)i * 32;
        for (j = 0; j < 3; j++) {
            conv_u32 v = Conv_Ler32(c, q + 4 + j * 4);
            if (v >= nv || !coord_rebase_bt4(c, novo_vp + (conv_ofs)v * 16, 3)) return 0;
        }
        if (!coord_rebase_bt4(c, q + 28, 1)) return 0;
    }
    if (c->erro) return 0;
    /* Ainda little-endian e sem marcas. O conversor normal valida e
       troca o grafo final; os mesmos offsets já são usados na x86. */
    rebase_gravar32_bt4(c, p + 12, (conv_u32)((novo_pn - a) / 4));
    rebase_gravar32_bt4(c, p + 16, (conv_u32)((novo_pp - a) / 4));
    rebase_gravar32_bt4(c, p + 20, (conv_u32)((novo_vp - a) / 4));
    return 1;
}

/* Antecipação do outro caso do Port_TagStageRepair (port/src/gs/stage_scale.cpp, Tag Team nativo, AGPL-3.0):
   objeto removido do mapa pelo exportador do B14, com o marcador inválido 0xFFFF4785, 0xFFFF4786 e 0xFFFF4787 em
   todo triângulo. Os índices negativos caem em dados sem relação; o reparo nativo zera a contagem de nós e a malha
   nunca é percorrida (ColMesh.nodeCount <= 0). Mesmas condições do reparo, mais os nós dentro da seção (para
   preservar a cauda inteira). */
static int removida_bt4(ConvCtx *c, conv_ofs a, conv_ofs b, conv_u32 ofs) {
    conv_ofs p, vp, tp, np;
    conv_u32 nc, tc, i, j;
    if (ofs > (b - a) / 4 || b - a - (conv_ofs)ofs * 4 < 0x30) return 0;
    p = a + (conv_ofs)ofs * 4;
    nc = Conv_Ler32(c, p);
    tc = Conv_Ler32(c, p + 4);
    if (!nc || nc >= 100000 || !tc) return 0;
    if (Conv_Ler32(c, p + 12) > (b - a) / 4 || Conv_Ler32(c, p + 16) > (b - a) / 4 ||
        Conv_Ler32(c, p + 20) > (b - a) / 4) return 0;
    np = a + (conv_ofs)Conv_Ler32(c, p + 12) * 4;
    tp = a + (conv_ofs)Conv_Ler32(c, p + 16) * 4;
    vp = a + (conv_ofs)Conv_Ler32(c, p + 20) * 4;
    if (vp != p + 0x30 || tp <= vp || (tp - vp) % 16 || tc > (b - tp) / 32 || np != tp + (conv_ofs)tc * 32 ||
        nc > (b - np) / 32) return 0;
    for (i = 0; i < tc; i++) {
        for (j = 0; j < 3; j++) {
            if (Conv_Ler32(c, tp + (conv_ofs)i * 32 + 4 + j * 4) != 0xFFFF4785u + j) return 0;
        }
    }
    if (c->erro) return 0;
    if (sRemovidas >= REMOVIDAS_MAX) {
        Conv_Erro(c, "rebase B14: mais de %u malhas removidas", (unsigned)REMOVIDAS_MAX);
        return 0;
    }
    sRemovidaIni[sRemovidas] = vp;
    sRemovidaFim[sRemovidas] = np + (conv_ofs)nc * 32;
    sRemovidas++;
    rebase_gravar32_bt4(c, p, 0);
    return 1;
}

/* Validade de uma malha de colisão como o Plan::collider do Port_TagStageRepair a julga (deslocamentos em bytes a
   partir de a, limites da entrada 1, coordenadas finitas e de módulo até 1e7). 1: válida (contagem de nós <= 0
   também é válida: o jogo não anda). */
static int tabela_nativa_bt4(conv_ofs a, conv_ofs b, conv_ofs p, conv_ofs n, conv_ofs tam) {
    if (n > 1000000) return 0;
    return p <= b - a && n * tam <= b - a - p;
}

static int malha_valida_bt4(ConvCtx *c, conv_ofs a, conv_ofs b, conv_u32 ofs) {
    conv_ofs at = (conv_ofs)ofs * 4, np, tp, vp, q;
    conv_u32 nc, tc, i, k;
    if (at > b - a || 24 > b - a - at) return 0;
    nc = Conv_Ler32(c, a + at);
    if (nc == 0 || nc >= 0x80000000u) return 1;
    tc = Conv_Ler32(c, a + at + 4);
    np = (conv_ofs)Conv_Ler32(c, a + at + 12) * 4;
    tp = (conv_ofs)Conv_Ler32(c, a + at + 16) * 4;
    vp = (conv_ofs)Conv_Ler32(c, a + at + 20) * 4;
    if (!tc || !tabela_nativa_bt4(a, b, np, nc, 32) || !tabela_nativa_bt4(a, b, tp, tc, 32)) return 0;
    if (!tabela_nativa_bt4(a, b, at + 24, 6, 4) || !coord_rebase_bt4(c, a + at + 24, 6)) return 0;
    for (i = 0; i < nc; i++) {
        conv_u32 esq, dir;
        q = a + np + (conv_ofs)i * 32;
        if (!coord_rebase_bt4(c, q, 6)) return 0;
        esq = Conv_Ler32(c, q + 24);
        dir = Conv_Ler32(c, q + 28);
        if (dir == 0xFFFFFFFFu ? esq >= tc : esq >= nc || dir >= nc) return 0;
    }
    for (i = 0; i < tc; i++) {
        q = a + tp + (conv_ofs)i * 32;
        for (k = 0; k < 3; k++) {
            conv_u32 v = Conv_Ler32(c, q + 4 + k * 4);
            if (v >= 0x80000000u || !tabela_nativa_bt4(a, b, vp + (conv_ofs)v * 16, 3, 4) ||
                !coord_rebase_bt4(c, a + vp + (conv_ofs)v * 16, 3)) return 0;
        }
        if (!coord_rebase_bt4(c, q + 28, 1)) return 0;
    }
    return !c->erro;
}

static float float_de_bt4(ConvCtx *c, conv_ofs p) {
    conv_u32 w = Conv_Ler32(c, p);
    float f;
    memcpy(&f, &w, 4);
    return f;
}

static int finito_bt4(float f) {
    conv_u32 w;
    memcpy(&w, &f, 4);
    return (w & 0x7F800000u) != 0x7F800000u;
}

/* std::max(0.0f, x) do reparo nativo: (0 < x) ? x : 0 (NaN dá 0) */
static float fora_bt4(float centro, float meio) {
    float x = (centro < 0 ? -centro : centro) - meio;
    return (0.0f < x) ? x : 0.0f;
}

/* malha referenciada por algum registro (objeto) de zona? o caso 3 só vale para malhas só estáticas */
static int malha_de_objeto_bt4(ConvCtx *c, conv_ofs a, conv_ofs zonas, conv_u32 nz, conv_u32 malha) {
    conv_u32 i, j;
    for (i = 0; i < nz; i++) {
        conv_ofs z = zonas + (conv_ofs)i * 64;
        conv_u32 nr = Conv_Ler32(c, z + 20), regs = Conv_Ler32(c, z + 24);
        for (j = 0; j < nr; j++) {
            if (Conv_Ler32(c, a + (conv_ofs)regs * 4 + (conv_ofs)j * 16 + 8) == malha) return 1;
        }
    }
    return 0;
}

/* Antecipa o Port_TagStageRepair inteiro (port/src/gs/stage_scale.cpp, Tag Team nativo, AGPL-3.0), tudo ou nada:
   toda malha referenciada que o colisor nativo recusa tem de ser reparada por um dos três casos dele (objeto
   removido, deslocamentos antigos, zona estática inteira fora do cilindro jogável apontada para a primeira malha
   vazia); senão o reparo nativo não muda nada e aqui o cenário é recusado. Grava little-endian, sem marcas. */
static int reparo_nativo_bt4(ConvCtx *c, conv_ofs base, conv_ofs tam, conv_ofs *pa, conv_ofs *pb) {
    conv_ofs a, b, zonas, z, r, limites;
    conv_u32 n, nz, i, j, mudancas = 0, vazia = 0, malha;
    float raio;
    sRemovidas = 0;
    if (!Conv_Cabe(c, base, tam, "cenário B14 para rebase")) return 0;
    if (tam < 12) {
        Conv_Erro(c, "rebase B14: cabeçalho ausente");
        return 0;
    }
    n = Conv_Ler32(c, base);
    a = base + Conv_Ler32(c, base + 4);
    b = base + Conv_Ler32(c, base + 8);
    if ((n != 24 && n != 25) || a < base + (n + 2) * 4 || a > b || b > base + tam || b - a < 0x60) {
        Conv_Erro(c, "rebase B14: cabeçalho ou primeira seção inválidos");
        return 0;
    }
    nz = Conv_Ler32(c, a + 56);
    zonas = Conv_Ler32(c, a + 60);
    if (zonas > (b - a) / 4 || nz > (b - a - (conv_ofs)zonas * 4) / 64) {
        Conv_Erro(c, "rebase B14: zonas fora da seção");
        return 0;
    }
    zonas = a + zonas * 4;
    for (i = 0; i < nz; i++) {
        conv_u32 regs, nr;
        z = zonas + (conv_ofs)i * 64;
        nr = Conv_Ler32(c, z + 20);
        regs = Conv_Ler32(c, z + 24);
        if (regs > (b - a) / 4 || nr > (b - a - (conv_ofs)regs * 4) / 16) {
            Conv_Erro(c, "rebase B14: registros fora da seção");
            return 0;
        }
        /* a primeira malha vazia (menor deslocamento), lida antes de qualquer reparo, como no nativo */
        for (j = 0; j <= nr; j++) {
            malha = j == 0 ? Conv_Ler32(c, z + 4) : Conv_Ler32(c, a + (conv_ofs)regs * 4 + (conv_ofs)(j - 1) * 16 + 8);
            if (malha && (conv_ofs)malha * 4 <= b - a && 24 <= b - a - (conv_ofs)malha * 4 &&
                Conv_Ler32(c, a + (conv_ofs)malha * 4) == 0 && (vazia == 0 || malha < vazia)) {
                vazia = malha;
            }
        }
    }
    for (i = 0; i < nz && !c->erro; i++) {
        conv_u32 regs, nr;
        z = zonas + (conv_ofs)i * 64;
        nr = Conv_Ler32(c, z + 20);
        regs = Conv_Ler32(c, z + 24);
        for (j = 0; j <= nr && !c->erro; j++) {
            r = j == 0 ? z + 4 : a + (conv_ofs)regs * 4 + (conv_ofs)(j - 1) * 16 + 8;
            malha = Conv_Ler32(c, r);
            if (!malha || malha_valida_bt4(c, a, b, malha)) continue;
            if (removida_bt4(c, a, b, malha) || rebase_malha_bt4(c, a, b, malha)) {
                mudancas++;
                continue;
            }
            /* caso 3: só malha estática (ponteiro de zona, nenhum registro), com malha vazia e raio válidos */
            if (j != 0 || !vazia || malha_de_objeto_bt4(c, a, zonas, nz, malha)) {
                Conv_Erro(c, "rebase B14: malha de colisão em +0x%lX inválida e sem reparo nativo",
                          (unsigned long)malha * 4);
                return 0;
            }
            limites = (conv_ofs)Conv_Ler32(c, a + 64) * 4;
            if (limites > b - a || 4 > b - a - limites) {
                Conv_Erro(c, "rebase B14: limites fora da seção");
                return 0;
            }
            raio = float_de_bt4(c, a + limites);
            if (!finito_bt4(raio) || !(raio > 0.0f)) {
                Conv_Erro(c, "rebase B14: raio dos limites inválido");
                return 0;
            }
            {
                float x = fora_bt4(float_de_bt4(c, z + 32), float_de_bt4(c, z + 48));
                float y = fora_bt4(float_de_bt4(c, z + 40), float_de_bt4(c, z + 56));
                if (!finito_bt4(x + y) || x * x + y * y <= raio * raio) {
                    Conv_Erro(c, "rebase B14: zona %lu com malha inválida dentro do cilindro jogável",
                              (unsigned long)i);
                    return 0;
                }
            }
            rebase_gravar32_bt4(c, z + 4, vazia);
            mudancas++;
        }
    }
    if (c->erro) return 0;
    if (!mudancas) {
        Conv_Erro(c, "rebase B14: nenhuma malha autocontida com offsets antigos");
        return 0;
    }
    *pa = a;
    *pb = b;
    return 1;
}

void Conv_CenarioRebaseBT4(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    conv_ofs a, b;
    if (reparo_nativo_bt4(c, base, tam, &a, &b)) {
        Conv_CenarioBT4(c, base, tam);
    }
    sRemovidas = 0;
}

/* DIAGNÓSTICO (prova contra a ferramenta nativa, nunca release): só o reparo, little-endian, sem converter */
void Conv_CenarioReparoDiagBT4(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    conv_ofs a, b;
    if (reparo_nativo_bt4(c, base, tam, &a, &b)) {
        Conv_Bytes(c, base, tam);
    }
    sRemovidas = 0;
}

/* Receitas de TESTE (nunca release): ligam o modo teste, rodam a receita de sempre e desligam, mesmo com erro. */
void Conv_CenarioTesteBT4(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    sTesteBT4 = 1;
    Conv_CenarioBT4(c, base, tam);
    sTesteBT4 = 0;
}

void Conv_CenarioRebaseTesteBT4(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    sTesteBT4 = 1;
    Conv_CenarioRebaseBT4(c, base, tam);
    sTesteBT4 = 0;
}
