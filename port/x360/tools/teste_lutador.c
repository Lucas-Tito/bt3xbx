/* (BT3_LUTADOR_CADEIA) O teste da compilação e da verificação das cadeias dos lutadores (port/x360/include/lutador_cadeia.h),
   no host, sem emulador: teste_lutador.sh compila este arquivo com o header como está e com mutantes, que têm de falhar.

   Um modelo de referência, escrito à parte, faz com uma cadeia o que o caminho normal faz (o vif() do gs_core.c, o Unpack
   V4-32 e o vu1_call / hle_program0 do gs_vu1.c) com um double buffer: a memória da VU1 no fim, o double buffer e, por
   lote, o cabeçalho e os vértices que o hle leria. Ele também diz se o lote é do jeito que o caminho rápido supõe (a etiqueta
   A+D de um registrador, o TEX0 de cada camada no contexto dela, as duas contagens iguais, os UNPACKs relativos ao TOPS e
   fora das constantes). Para cadeias aleatórias (as dos modelos, e estragadas de vários jeitos), nos dois double buffers
   (o do programa 0 e o do programa 2, a mesma cadeia):
     - a segurança: a compilação aceita só o que a referência executa pelo caminho que ela supõe, e a repetição de uma cadeia
       aceita (a imagem final da variante aplicada sobre a memória de antes, os lotes das corridas lidos da cadeia) dá a
       mesma memória, o mesmo double buffer e os mesmos lotes, nos mesmos bytes, nas duas variantes;
     - a verificação: a cadeia sem mudança passa; uma palavra do cabeçalho de um lote, uma palavra de código ou a etiqueta
       mudadas são recusadas; um vértice mudado passa, e a repetição o lê da cadeia como a referência;
     - a tabela das entradas (lc_acha / lc_nova) com colisões, e o zera.
   Com -DTESTE_BE, o LC_PKT64 troca as metades (a ordem do 360). */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef TESTE_BE
#define LC_PKT64(x) ((uint64_t)(x) << 32 | (uint64_t)(x) >> 32)
#else
#define LC_PKT64(x) (x)
#endif
#include "../include/lutador_cadeia.h"

static unsigned sFalhas;
#define FALHA(...) do { printf("FALHA: " __VA_ARGS__); printf("\n"); if (++sFalhas > 10) exit(1); } while (0)

static uint32_t sSemente = 4242;
static uint32_t aleat(void) {
    sSemente = sSemente * 1103515245u + 12345u;
    return sSemente >> 8;
}

/* ---- a referência ---- */
typedef struct RefLote {
    unsigned char cab[80];
    uint32_t count, top;
    unsigned char vbytes[100 * 48];
} RefLote;
typedef struct Ref {
    unsigned char mem[LC_QW * 16];
    uint32_t top, tops, dbf, itop, itops;
    int suporta;               /* 0: a compilação tem de recusar */
    RefLote lote[LC_MAX_LOTES];
    uint32_t nlotes;
} Ref;

static uint64_t le64(const unsigned char *p) {
    uint64_t v;
    memcpy(&v, p, 8);
    return LC_PKT64(v);
}

static int ref_executa(const uint32_t *w, int tte, uint32_t base, uint32_t ofst, const unsigned char *mem0, Ref *r) {
    uint32_t pos, fim, qwc;
    unsigned char escrito[LC_QW];
    memcpy(r->mem, mem0, sizeof(r->mem));
    memset(escrito, 0, sizeof(escrito));
    r->tops = base;
    r->dbf = 0;
    r->top = 77;
    r->itop = 5;
    r->itops = 9;
    r->nlotes = 0;
    r->suporta = 1;
    if (((w[0] >> 28) & 7) != 6) {
        r->suporta = 0;
        return 0;
    }
    qwc = w[0] & 0xFFFF;
    pos = tte ? 2 : 4;
    fim = 4 + qwc * 4;
    while (pos < fim) {
        uint32_t code = w[pos++], cmd = (code >> 24) & 0x7F, num = (code >> 16) & 0xFF, imm = code & 0xFFFF;
        if (cmd == 0x17) {
            uint32_t t, n, n2, k;
            const unsigned char *h;
            uint64_t ad, adh, d1, d2, t3, t4;
            r->top = r->tops;
            r->itop = r->itops;
            if (r->dbf) {
                r->tops = base;
                r->dbf = 0;
            } else {
                r->tops = base + ofst;
                r->dbf = 1;
            }
            t = r->top & 0x3FF;
            if (t + 5 > 1024) {
                r->suporta = 0;
                return 0;
            }
            h = &r->mem[t * 16];
            t3 = le64(h + 48);
            t4 = le64(h + 64);
            n = (uint32_t)(t3 & 0x7FFF);
            n2 = (uint32_t)(t4 & 0x7FFF);
            if (n < 3 || t + 5 + n * 3 > 1024 || n != n2 || r->nlotes >= LC_MAX_LOTES || n > 100) {
                r->suporta = 0; /* (o interpretador, ou as camadas com contagens diferentes) */
                return 0;
            }
            /* o lote do jeito do caminho rápido: o A+D de um registrador, sem PRIM; o TEX0 de cada camada no contexto dela */
            ad = le64(h);
            adh = le64(h + 8);
            d1 = le64(h + 24) & 0xFF;
            d2 = le64(h + 40) & 0xFF;
            if ((ad & 0x7FFF) != 1 || (ad >> 46 & 1) || (ad >> 58 & 3) || (ad >> 60 & 15) != 1 || (adh & 15) != 14 ||
                !((d1 == 6 && (t3 >> 56 & 1) == 0) || (d1 == 7 && (t3 >> 56 & 1) == 1)) ||
                !((d2 == 6 && (t4 >> 56 & 1) == 0) || (d2 == 7 && (t4 >> 56 & 1) == 1)) || d1 == d2) {
                r->suporta = 0;
                return 0;
            }
            for (k = 0; k < 5 + 3 * n; k++) {
                if (!escrito[t + k]) {
                    r->suporta = 0; /* (um dado de antes da cadeia) */
                    return 0;
                }
            }
            memcpy(r->lote[r->nlotes].cab, h, 80);
            r->lote[r->nlotes].top = t;
            r->lote[r->nlotes].count = n;
            memcpy(r->lote[r->nlotes].vbytes, &r->mem[(t + 5) * 16], n * 48);
            r->nlotes++;
        } else if (cmd >= 0x60) {
            uint32_t n = num ? num : 256, addr, k;
            if (cmd != 0x6C || pos + n * 4 > fim || !(imm & 0x8000)) {
                r->suporta = 0; /* (outro formato, truncado, ou absoluto: os lotes dependeriam do double buffer) */
                return 0;
            }
            addr = (imm & 0x3FF) + r->tops;
            for (k = 0; k < n; k++) {
                uint32_t q = (addr + k) & 0x3FF;
                if (q < base) {
                    r->suporta = 0; /* (as constantes do CALL) */
                    return 0;
                }
                memcpy(&r->mem[q * 16], &w[pos + 4 * k], 16);
                escrito[q] = 1;
            }
            pos += n * 4;
        } else if (cmd == 0x00 || cmd == 0x06 || cmd == 0x07 || cmd == 0x10 || cmd == 0x11 || cmd == 0x13) {
            /* (o vif() não faz nada) */
        } else {
            r->suporta = 0;
            return 0;
        }
    }
    if (r->nlotes == 0) {
        r->suporta = 0;
    }
    return 1;
}

/* ---- as cadeias ---- */
static uint32_t sCad[1 << 16] __attribute__((aligned(16)));
enum { E_NADA, E_MASCARA, E_MSCAL, E_STCYCL, E_CONST, E_ABS, E_TRUNCA, E_POUCOS, E_LONGE, E_CONTAGENS, E_SEM_UNPACK,
       E_VERT_DIVIDIDOS, E_CAB_DIVIDIDO, E_AD, E_REG, E_REG2, E_CTX, E_CTX_IGUAIS, E_NAO_RET, E_VAZIA, E_N };

static uint64_t pkt(uint64_t logico) { return LC_PKT64(logico); }
static uint64_t sPrimVar; /* (bits do PRIM das tiras que mudam de uma corrida para outra: a mistura, a névoa) */

/* o cabeçalho de um lote (cinco quadwords, em p) */
static void cabecalho(uint32_t *p, const uint64_t *tex, uint32_t c, uint32_t c2, int e) {
    uint64_t q[10];
    q[0] = pkt(0x0001ull | 1ull << 60 | (e == E_AD ? 1ull << 46 : 0)); /* o A+D: um laço, um registrador */
    q[1] = pkt(0xEull);
    q[2] = pkt(tex[0]);
    q[3] = pkt(e == E_REG ? 0x18 : e == E_REG2 ? 0x07 : 0x06); /* TEX0_1 (no estrago, outro registrador) */
    q[4] = pkt(tex[1]);
    q[5] = pkt(e == E_CTX_IGUAIS ? 0x06 : 0x07); /* TEX0_2 (no estrago, o das duas camadas no contexto 0) */
    q[6] = pkt((uint64_t)c | 1ull << 46 | ((0x5Cull ^ sPrimVar) | (e == E_CTX ? 1ull : 0ull) << 9) << 47 | 3ull << 60);
    q[7] = pkt(0x412ull);
    q[8] = pkt((uint64_t)c2 | 1ull << 15 | 1ull << 46 | ((0x25Cull ^ (sPrimVar << 1)) & (e == E_CTX_IGUAIS ? ~0x200ull : ~0ull)) << 47 |
               3ull << 60);
    q[9] = pkt(0x412ull);
    memcpy(p, q, 80);
}

/* uma cadeia do jeito dos modelos (o UNPACK do cabeçalho na palavra 2 da etiqueta, com o tte), com o estrago e */
static uint32_t gera(int e, int tte, uint32_t *nlotesOut) {
    uint32_t p = 4, nl = 1 + aleat() % 14, l, k, qwc;
    uint64_t tex[2];
    int estragou = 0;
    tex[0] = ((uint64_t)aleat() << 32) | aleat();
    tex[1] = ((uint64_t)aleat() << 32) | aleat();
    memset(sCad, 0, 8192 * 4);
    sCad[1] = 0;
    sCad[2] = 0x10000000u; /* (com tte: FLUSHE, NOP) */
    sCad[3] = 0;
    if (tte && aleat() % 4 != 0) {
        p = 2;
    }
    if (e == E_VAZIA) {
        nl = 0;
        sCad[p++] = 0;
        estragou = 1;
    }
    for (l = 0; l < nl; l++) {
        const int ult = l == nl - 1;
        uint32_t c = 3 + aleat() % 40, c2;
        if (aleat() % 4 == 0) { /* (outro material no meio: outra corrida) */
            tex[aleat() & 1] = ((uint64_t)aleat() << 32) | aleat();
        }
        if (aleat() % 6 == 0) { /* (outra mistura numa das camadas: outra corrida, com as mesmas texturas) */
            sPrimVar = (aleat() % 2) ? 0x40 : 0x20; /* (ABE ou FGE; o contexto, bit 9, fica) */
        }
        if (e == E_POUCOS && ult) { c = 2; estragou = 1; }
        if (e == E_LONGE && ult) { c = 330; estragou = 1; }
        c2 = c;
        if (e == E_CONTAGENS && ult) { c2 = c + 1; estragou = 1; }
        if ((e == E_AD || e == E_REG || e == E_REG2 || e == E_CTX || e == E_CTX_IGUAIS) && ult) estragou = 1;
        if (e == E_CONST && l == 0) { /* um UNPACK a mais antes do primeiro lote que, com o TOPS, dá a volta às constantes */
            sCad[p++] = 0x6C0183FCu;
            for (k = 0; k < 4; k++) sCad[p++] = aleat();
            estragou = 1;
        }
        if (e == E_CAB_DIVIDIDO && ult) { /* o +4 escrito de novo por outro UNPACK (outra mistura, a mesma contagem) */
            uint32_t q[20];
            uint64_t t4;
            cabecalho(q, tex, c, c2, e);
            sCad[p++] = 0x6C058000u;
            memcpy(&sCad[p], q, 80); p += 20;
            memcpy(&t4, q + 16, 8);
            t4 = pkt(LC_PKT64(t4) ^ 0x40ull << 47);
            memcpy(q + 16, &t4, 8);
            sCad[p++] = 0x6C018004u;
            memcpy(&sCad[p], q + 16, 16); p += 4;
            estragou = 1;
        } else {
            uint32_t cmd = (e == E_MASCARA && ult) ? 0x7C : 0x6C, imm = 0x8000;
            if (e == E_ABS && ult) { imm = 0x0300; estragou = 1; }
            if (cmd != 0x6C) estragou = 1;
            sCad[p++] = cmd << 24 | 5u << 16 | imm;
            cabecalho(&sCad[p], tex, c, c2, e);
            p += 20;
        }
        if (aleat() % 8 == 0) sCad[p++] = 0; /* (um NOP entre os dois) */
        if (e == E_VERT_DIVIDIDOS && ult) { /* os vértices em dois UNPACKs */
            uint32_t m = 1 + aleat() % (c * 3 - 1);
            sCad[p++] = 0x6C008005u | (m & 0xFF) << 16;
            for (k = 0; k < m * 4; k++) sCad[p++] = aleat();
            sCad[p++] = 0x6C008000u | ((c * 3 - m) & 0xFF) << 16 | (5 + m);
            for (k = 0; k < (c * 3 - m) * 4; k++) sCad[p++] = aleat();
            estragou = 1;
        } else {
            uint32_t n = c * 3 > 255 ? 255 : c * 3; /* (no lote longe o UNPACK não cobre todos: recusado antes) */
            sCad[p++] = 0x6C008005u | (n & 0xFF) << 16;
            for (k = 0; k < n * 4; k++) sCad[p++] = aleat();
        }
        if (e == E_SEM_UNPACK && ult) { /* um MSCNT a mais, sem dado: lê o buffer de antes */
            sCad[p++] = 0x17000000u; /* (sem estrago marcado: a referência diz se o caminho normal leria de fora) */
        }
        if (aleat() % 9 == 0) sCad[p++] = 0x10000000u; /* FLUSHE (o vif ignora) */
        sCad[p++] = 0x17000000u;
        if (aleat() % 3 == 0) sCad[p++] = 0; /* NOP */
    }
    if (e == E_MSCAL) { sCad[p++] = 0x14000000u; estragou = 1; }
    if (e == E_STCYCL) { sCad[p++] = 0x01000101u; estragou = 1; }
    while (p & 3) sCad[p++] = 0;
    qwc = (p - 4) / 4;
    if (e == E_TRUNCA) { /* o último UNPACK passa do fim: a etiqueta corta um quadword antes */
        sCad[p++] = 0x6C048000u;
        for (k = 0; k < 16; k++) sCad[p++] = aleat();
        while (p & 3) sCad[p++] = 0;
        qwc = (p - 4) / 4 - 1;
        estragou = 1;
    }
    sCad[0] = (e == E_NAO_RET ? 1u : 6u) << 28 | qwc;
    sCad[p] = 0x70000000u; /* (o END depois do RET, como nos modelos) */
    if (e == E_NAO_RET) estragou = 1;
    *nlotesOut = nl;
    return (uint32_t)estragou;
}

/* ---- as áreas do teste ---- */
static LcAreas sA;
static void areas(uint32_t ent, uint32_t mascara) {
    static LcEntrada e[4096];
    static uint32_t tab[8192];
    static LcLote lt[200000];
    static LcCorrida cr[50000];
    static LcCodigo cd[400000];
    static LcImagem im[50000];
    memset(&sA, 0, sizeof(sA));
    sA.ent = e; sA.tab = tab; sA.lote = lt; sA.corr = cr; sA.cod = cd; sA.img = im;
    sA.maxEnt = ent; sA.mascara = mascara; sA.maxLote = 200000; sA.maxCorr = 50000; sA.maxCod = 400000; sA.maxImg = 50000;
    lc_zera(&sA);
}

/* a repetição da variante vi de uma entrada aceita, contra a referência */
static void confere_repeticao(const LcEntrada *e, uint32_t vi, const unsigned char *mem0, const Ref *r, const char *onde) {
    static unsigned char mem[LC_QW * 16];
    const unsigned char *b = (const unsigned char *)e->cadeia;
    const LcVariante *v = &e->var[vi];
    uint32_t k, j, n = 0, nv = 0;
    memcpy(mem, mem0, sizeof(mem));
    for (k = 0; k < v->nimagem; k++) {
        const LcImagem *im = &sA.img[v->imagem + k];
        memcpy(&mem[im->vu * 16], b + im->off, im->nq * 16);
    }
    if (memcmp(mem, r->mem, sizeof(mem)) != 0) FALHA("%s (variante %u): a memória da VU1 da repetição difere da referência", onde, vi);
    if (v->top != r->top || v->tops != r->tops || v->dbf != r->dbf)
        FALHA("%s (variante %u): double buffer %u %u %u, a referência %u %u %u", onde, vi, v->top, v->tops, v->dbf, r->top, r->tops, r->dbf);
    if (e->nlotes != r->nlotes) FALHA("%s: %u lotes, a referência %u", onde, e->nlotes, r->nlotes);
    for (k = 0; k < e->ncorridas; k++) {
        const LcCorrida *c = &sA.corr[e->corridas + k];
        if (c->lote != n) FALHA("%s: a corrida %u começa no lote %u, não no %u", onde, k, c->lote, n);
        for (j = 0; j < c->nlotes; j++, n++) {
            const LcLote *l = &sA.lote[e->lotes + c->lote + j];
            uint64_t cab[10];
            if (n >= r->nlotes) { FALHA("%s: lote %u a mais", onde, n); return; }
            if (memcmp(b + l->off, r->lote[n].cab, 80) != 0) FALHA("%s: o cabeçalho do lote %u difere", onde, n);
            if (l->count != r->lote[n].count) FALHA("%s: lote %u com %u vértices, a referência %u", onde, n, l->count, r->lote[n].count);
            if (memcmp(b + l->voff, r->lote[n].vbytes, r->lote[n].count * 48) != 0) FALHA("%s: os vértices do lote %u diferem", onde, n);
            memcpy(cab, r->lote[n].cab, 80);
            cab[6] = pkt(LC_PKT64(cab[6]) & ~0x7FFFull);
            cab[8] = pkt(LC_PKT64(cab[8]) & ~0x7FFFull);
            if (memcmp(cab, c->cab, 80) != 0) FALHA("%s: o lote %u não tem o cabeçalho da corrida", onde, n);
            /* (BT3_LUTADOR_ENXUTO) o que se manda ao GS e o TOP do lote, tirados da compilação, contra o que o hle leria */
            {
                uint64_t pkt[8], t3, t4;
                const unsigned char *rc = r->lote[n].cab;
                memset(pkt, 0xA5, sizeof(pkt));
                lc_pacote_ad(c, pkt, 1);
                if (memcmp(pkt, rc, 32) != 0 || pkt[4] != 0xA5A5A5A5A5A5A5A5ull)
                    FALHA("%s: o pacote A+D do programa 2 do lote %u difere do +0 e do +1", onde, n);
                lc_pacote_ad(c, pkt, 2);
                if (memcmp(pkt, rc, 32) != 0 || memcmp(pkt + 4, rc, 16) != 0 || memcmp(pkt + 6, rc + 32, 16) != 0)
                    FALHA("%s: o pacote A+D das duas camadas do lote %u difere do +0, +1, +0, +2", onde, n);
                t3 = le64(rc + 48);
                t4 = le64(rc + 64);
                if (lc_prim(c, 0) != (uint32_t)((t3 >> 47) & 0x7FF) || lc_prim(c, 1) != (uint32_t)((t4 >> 47) & 0x7FF) ||
                    lc_ctx(c, 0) != (int)((t3 >> 56) & 1) || lc_ctx(c, 1) != (int)((t4 >> 56) & 1))
                    FALHA("%s: o PRIM ou o contexto das camadas do lote %u", onde, n);
                if (lc_topo(v->base, v->ofst, c->lote + j) != r->lote[n].top)
                    FALHA("%s (variante %u): o TOP do lote %u é %u, a referência %u", onde, vi, n,
                          lc_topo(v->base, v->ofst, c->lote + j), r->lote[n].top);
            }
            nv += l->count;
        }
        if (k > 0 && memcmp(sA.corr[e->corridas + k - 1].cab, c->cab, sizeof(c->cab)) == 0)
            FALHA("%s: corridas %u e %u com o mesmo cabeçalho (não juntou)", onde, k - 1, k);
    }
    if (n != e->nlotes) FALHA("%s: as corridas cobrem %u lotes de %u", onde, n, e->nlotes);
    if (nv != e->nv) FALHA("%s: %u vértices nas corridas, a entrada diz %u", onde, nv, e->nv);
}

/* compila as duas variantes como a gravação: a primeira grava os lotes, a segunda confere */
static uint32_t compila(LcEntrada *en, uint32_t vi, uint32_t base, uint32_t ofst, int tte) {
    int nova;
    int k = lc_variante(en, base, ofst, &nova);
    if ((uint32_t)k != vi || !nova) FALHA("lc_variante deu a vaga %d (nova %d), esperada %u nova", k, nova, vi);
    return lc_compila(&sA, en, vi, base, ofst, tte);
}

int main(void) {
    static unsigned char mem0[LC_QW * 16];
    static Ref r[2];
    uint32_t it, k, aceitas = 0, aceitas2 = 0, recusas[E_N], conservadoras = 0, verif = 0;
    int e;
    memset(recusas, 0, sizeof(recusas));
    areas(4096, 8191);
    for (it = 0; it < 8000; it++) {
        uint32_t nl, base[2] = {0x22, 0x13}, ofst[2] = {0x1EF, 0x1F6}, est, res, res2, vi;
        int tte = (int)(aleat() & 1);
        LcEntrada *en;
        char onde[64];
        e = (int)(it % 3 == 0 ? aleat() % E_N : E_NADA);
        if (aleat() % 7 == 0) { base[1] = 0x20 + aleat() % 0x60; ofst[1] = 0x100 + aleat() % 0xE0; }
        for (k = 0; k < sizeof(mem0); k++) mem0[k] = (unsigned char)aleat();
        est = gera(e, tte, &nl);
        ref_executa(sCad, tte, base[0], ofst[0], mem0, &r[0]);
        ref_executa(sCad, tte, base[1], ofst[1], mem0, &r[1]);
        lc_zera(&sA);
        en = lc_nova(&sA, sCad);
        res = compila(en, 0, base[0], ofst[0], tte);
        sprintf(onde, "cadeia %u (estrago %d)", it, e);
        if (res == LC_OK && !r[0].suporta) {
            FALHA("%s: a compilação aceitou o que o caminho normal não faz como ela supõe", onde);
            continue;
        }
        if (res != LC_OK) {
            if (en->recusa != res) FALHA("%s: recusa %u e a entrada diz %u", onde, res, en->recusa);
            if (r[0].suporta) {
                conservadoras++;
                if (!est) FALHA("%s: cadeia de modelo sem estrago recusada (motivo %u)", onde, res);
            }
            recusas[e]++;
            continue;
        }
        if (est) FALHA("%s: estragada e aceita", onde);
        aceitas++;
        confere_repeticao(en, 0, mem0, &r[0], onde);
        /* a outra variante (o double buffer do programa 2) */
        res2 = compila(en, 1, base[1], ofst[1], tte);
        if (res2 == LC_OK && !r[1].suporta) FALHA("%s: a variante 1 aceitou o que o caminho normal não faz", onde);
        if (res2 == LC_OK) {
            confere_repeticao(en, 1, mem0, &r[1], onde);
            confere_repeticao(en, 0, mem0, &r[0], onde); /* (a variante 0 continua valendo) */
            aceitas2++;
        } else if (en->recusa != LC_OK || en->var[1].recusa != res2) {
            FALHA("%s: a recusa da variante 1 (%u) foi parar na cadeia", onde, res2);
        } else if (base[0] == 0x22 && base[1] == 0x13 && r[1].suporta) {
            FALHA("%s: a variante do programa 2 recusada (motivo %u)", onde, res2);
        }
        if (res2 == LC_OK) { /* a outra variante tem de dar os mesmos lotes: a compilação gravada estragada é recusada */
            LcLote *l0 = &sA.lote[en->lotes + aleat() % en->nlotes];
            uint32_t guarda = l0->voff;
            l0->voff += 16;
            if (lc_compila(&sA, en, 1, base[1], ofst[1], tte) != LC_VARIANTE) FALHA("%s: um lote diferente na outra variante passou", onde);
            l0->voff = guarda;
            en->nlotes++; /* (um lote a mais esperado: a outra variante acaba antes) */
            if (lc_compila(&sA, en, 1, base[1], ofst[1], tte) != LC_VARIANTE) FALHA("%s: um lote a menos na outra variante passou", onde);
            en->nlotes--;
            if (lc_compila(&sA, en, 1, base[1], ofst[1], tte) != LC_OK) FALHA("%s: a outra variante não voltou", onde);
        }
        if (!lc_verifica(&sA, en)) FALHA("%s: a cadeia sem mudança não passou na verificação", onde);
        /* (BT3_LUTADOR_RAPIDO) a verificação uma vez por quadro: nova, sem número de quadro e em outro quadro, verifica */
        if (en->verificada != 0 || !lc_precisa_verificar(en, 0) || !lc_precisa_verificar(en, 5))
            FALHA("%s: a cadeia nova ou sem número de quadro não pediu a verificação", onde);
        en->verificada = 5;
        if (lc_precisa_verificar(en, 5)) FALHA("%s: verificada no quadro e pedida de novo no mesmo quadro", onde);
        if (!lc_precisa_verificar(en, 6) || !lc_precisa_verificar(en, 4) || !lc_precisa_verificar(en, 0))
            FALHA("%s: outro quadro não pediu a verificação", onde);
        en->verificada = 0;
        /* a verificação: cada mudança */
        {
            const LcLote *l = &sA.lote[en->lotes + aleat() % en->nlotes];
            uint32_t *w = (uint32_t *)((unsigned char *)sCad + l->off), *wv = (uint32_t *)((unsigned char *)sCad + l->voff), guarda, q;
            for (q = 0; q < 20; q++) { /* cada palavra do cabeçalho */
                guarda = w[q];
                w[q] ^= 1u << (aleat() % 32);
                if (lc_verifica(&sA, en)) FALHA("%s: a palavra %u do cabeçalho mudou e passou", onde, q);
                w[q] = guarda;
            }
            /* um vértice: passa, e a repetição lê o novo como a referência */
            q = aleat() % (l->count * 12);
            wv[q] ^= 0x5A5A5A5Au;
            if (!lc_verifica(&sA, en)) FALHA("%s: um vértice mudou e a verificação recusou", onde);
            for (vi = 0; vi < 2; vi++) {
                if (en->var[vi].usada && en->var[vi].recusa == LC_OK) {
                    ref_executa(sCad, tte, base[vi], ofst[vi], mem0, &r[vi]);
                    confere_repeticao(en, vi, mem0, &r[vi], onde);
                }
            }
            wv[q] ^= 0x5A5A5A5Au;
            verif++;
        }
        {   /* cada palavra de código, e a etiqueta */
            uint32_t q = aleat() % en->ncodigos, guarda;
            const LcCodigo *d = &sA.cod[en->codigos + q];
            guarda = sCad[d->pos];
            sCad[d->pos] ^= 1u << (16 + aleat() % 16);
            if (lc_verifica(&sA, en)) FALHA("%s: o código %u mudou e passou", onde, q);
            sCad[d->pos] = guarda;
            guarda = sCad[0];
            sCad[0] ^= 1;
            if (lc_verifica(&sA, en)) FALHA("%s: a etiqueta mudou e passou", onde);
            sCad[0] = guarda;
            if (!lc_verifica(&sA, en)) FALHA("%s: de volta, não passou", onde);
        }
    }
    /* a tabela: colisões e o zera */
    {
        LcEntrada *x;
        areas(4096, 4095);
        for (k = 0; k < 3000; k++) {
            x = lc_nova(&sA, (const uint32_t *)(uintptr_t)(0x10000000u + k * 0x40000u));
            if (x == NULL) FALHA("tabela: a entrada %u não coube", k);
            else x->nlotes = k + 1;
        }
        for (k = 0; k < 3000; k++) {
            x = lc_acha(&sA, (const uint32_t *)(uintptr_t)(0x10000000u + k * 0x40000u));
            if (x == NULL || x->nlotes != k + 1) FALHA("tabela: a entrada %u não foi achada", k);
        }
        if (lc_acha(&sA, (const uint32_t *)(uintptr_t)0x0FFFFFF0u) != NULL) FALHA("tabela: achou uma chave que não entrou");
        lc_zera(&sA);
        if (lc_acha(&sA, (const uint32_t *)(uintptr_t)0x10000000u) != NULL) FALHA("tabela: achou depois do zera");
    }
    printf("cadeias: %u aceitas (repetição igual à referência), %u também na outra variante, %u verificações com mudanças; "
           "recusas por estrago:", aceitas, aceitas2, verif);
    for (e = 0; e < E_N; e++) printf(" %u", recusas[e]);
    printf("; %u recusas conservadoras\n", conservadoras);
    for (e = 1; e < E_N; e++) {
        if (e != E_SEM_UNPACK && recusas[e] == 0) FALHA("o estrago %d nunca foi recusado (o gerador não o produziu?)", e);
    }
    if (aceitas < 1000 || aceitas2 < 900) FALHA("poucas cadeias aceitas: %u e %u", aceitas, aceitas2);
    if (sFalhas) {
        printf("FALHA: %u\n", sFalhas);
        return 1;
    }
    printf("tudo certo\n");
    return 0;
}
