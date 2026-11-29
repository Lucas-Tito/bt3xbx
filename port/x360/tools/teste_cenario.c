/* (BT3_CENARIO_CADEIA) O teste da compilação e da verificação das cadeias do cenário (port/x360/include/cenario_cadeia.h),
   no host, sem emulador: teste_cenario.sh compila este arquivo com o header como está e com mutantes, que têm de falhar.

   Um modelo de referência, escrito à parte, faz com uma cadeia o que o caminho normal faz (o vif() do gs_core.c, o Unpack
   V4-32 e o vu1_call/hle_program4 do gs_vu1.c): a memória da VU1 no fim, o double buffer, os MSCNTs e, por lote, o
   cabeçalho e os vértices que o hle_program4 leria. Para cadeias aleatórias (as do cenário, e estragadas de vários jeitos):
     - a segurança: a compilação aceita só o que a referência executa pelo caminho que ela supõe (sem código fora dele, sem
       dado de fora da cadeia, sem lote que o hle recuse), e a repetição de uma cadeia aceita (a imagem final aplicada sobre
       a memória de antes, os lotes das corridas lidos da cadeia) dá a mesma memória, o mesmo double buffer e os mesmos
       lotes, nos mesmos bytes;
     - a verificação: a cadeia sem mudança passa; uma palavra de código, um cabeçalho de lote, uma contagem ou a etiqueta
       mudados são recusados; um vértice mudado passa, e a repetição o lê da cadeia como a referência;
     - a tabela das entradas (cc_acha / cc_nova) com colisões, e o zera;
     - (BT3_CENARIO_ENXUTO) o pacote do A+D de cada corrida tirado da compilação igual ao +0 e +1 do lote na referência, e a
       verificação uma vez por quadro (cc_vale_no_quadro): a primeira vez no quadro verifica, as seguintes poupam, o quadro
       seguinte verifica de novo e recusa a cadeia mudada, o quadro 0 (sem a chave) verifica sempre, e a conferência verifica
       sempre e conta a poupança que teria deixado passar a mudança; o A+D estragado (BT3_CENARIO_ENXUTO_ESTRAGA=1) lido como
       o Gs_Gif lê: o mesmo GIFtag, o mesmo registrador (o TEX0 do cenário) e o valor escrito diferente do da referência.
   Com -DTESTE_BE, o CC_PKT64 troca as metades (a ordem do 360). */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef TESTE_BE
#define CC_PKT64(x) ((uint64_t)(x) << 32 | (uint64_t)(x) >> 32)
#else
#define CC_PKT64(x) (x)
#endif
#include "../include/cenario_cadeia.h"

static unsigned sFalhas;
#define FALHA(...) do { printf("FALHA: " __VA_ARGS__); printf("\n"); if (++sFalhas > 10) exit(1); } while (0)

static uint32_t sSemente = 12345;
static uint32_t aleat(void) {
    sSemente = sSemente * 1103515245u + 12345u;
    return sSemente >> 8;
}

/* ---- a referência ---- */
typedef struct RefLote {
    unsigned char cab[48];
    uint32_t count;
    const unsigned char *vert; /* (os bytes na memória da referência no momento do MSCNT, copiados) */
    unsigned char vbytes[72 * 48];
} RefLote;
typedef struct Ref {
    unsigned char mem[CC_QW * 16];
    uint32_t top, tops, dbf, itop, itops, p4;
    int suporta;               /* 0: a compilação tem de recusar */
    RefLote lote[CC_MAX_LOTES];
    uint32_t nlotes;
} Ref;

static int ref_executa(const uint32_t *w, int tte, uint32_t base, uint32_t ofst, const unsigned char *mem0, Ref *r) {
    uint32_t pos, fim, qwc;
    unsigned char escrito[CC_QW];
    memcpy(r->mem, mem0, sizeof(r->mem));
    memset(escrito, 0, sizeof(escrito));
    r->tops = base;
    r->dbf = 0;
    r->top = 77;
    r->itop = 5;
    r->itops = 9;
    r->p4 = 0;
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
            r->top = r->tops;
            r->itop = r->itops;
            if (r->dbf) {
                r->tops = base;
                r->dbf = 0;
            } else {
                r->tops = base + ofst;
                r->dbf = 1;
            }
            if (r->p4++ > 0) {
                uint32_t t = r->top & 0x3FF, n, k;
                uint64_t tag[2];
                memcpy(tag, &r->mem[(t + 2) * 16], 16);
                n = (uint32_t)(CC_PKT64(tag[0]) & 0x7FFF);
                if (n < 3 || t + 3 + n * 3 > 1024) {
                    r->suporta = 0; /* (o interpretador) */
                    return 0;
                }
                for (k = 0; k < 3 + 3 * n; k++) {
                    if (!escrito[t + k]) {
                        r->suporta = 0; /* (um dado de antes da cadeia) */
                        return 0;
                    }
                }
                memcpy(r->lote[r->nlotes].cab, &r->mem[t * 16], 48);
                r->lote[r->nlotes].count = n;
                memcpy(r->lote[r->nlotes].vbytes, &r->mem[(t + 3) * 16], n * 48);
                r->nlotes++;
            }
        } else if (cmd >= 0x60) {
            uint32_t n = num ? num : 256, addr, k;
            if (cmd != 0x6C || pos + n * 4 > fim) {
                r->suporta = 0;
                return 0;
            }
            addr = (imm & 0x3FF) + ((imm >> 15) & 1 ? r->tops : 0);
            for (k = 0; k < n; k++) {
                uint32_t q = (addr + k) & 0x3FF;
                if (q < 12) {
                    r->suporta = 0;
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
    return 1;
}

/* ---- as cadeias ---- */
static uint32_t sCad[1 << 16] __attribute__((aligned(16)));
enum { E_NADA, E_MASCARA, E_MSCAL, E_STCYCL, E_CONST, E_TRUNCA, E_POUCOS, E_LONGE, E_SEM_UNPACK, E_VERT_DIVIDIDOS, E_NAO_RET, E_N };

static uint64_t pkt(uint64_t logico) { return CC_PKT64(logico); }

/* uma cadeia do jeito do cenário: o cabeçalho do objeto e lotes, com o estrago e */
static uint32_t gera(int e, int tte, uint32_t *nlotesOut) {
    uint32_t p = 4, nl = 1 + aleat() % 12, l, k, qwc;
    uint64_t ad[2], tex[2];
    int estragou = 0;
    ad[0] = pkt(0x8001ull | 1ull << 60); /* (o A+D: um laço, EOP, um registrador) */
    ad[1] = pkt(0xEull);
    tex[0] = ((uint64_t)aleat() << 32) | aleat();
    tex[1] = pkt(0x06); /* TEX0_1 */
    memset(sCad, 0, 4096 * 4);
    sCad[1] = 0;
    sCad[2] = 0x10000000u; /* (com tte: FLUSHE, NOP) */
    sCad[3] = 0;
    /* o cabeçalho do objeto: UNPACK de 1 quadword em TOP e o MSCNT; como no arquivo do cenário, o UNPACK pode ser a
       palavra 2 da etiqueta, com os dados a partir da 3 (só lido com o tte) */
    if (tte && aleat() % 2) {
        p = 2;
    }
    sCad[p++] = 0x6C018000u;
    for (k = 0; k < 4; k++) sCad[p++] = aleat();
    sCad[p++] = 0x17000000u;
    for (l = 0; l < nl; l++) {
        uint32_t c = 3 + aleat() % 30, n, prim = (aleat() % 3 == 0) ? 0x15 : 0x14, ctx = aleat() & 1;
        uint64_t tira;
        if (aleat() % 5 == 0) { /* (outro material no meio: outra corrida) */
            tex[0] = ((uint64_t)aleat() << 32) | aleat();
        }
        if (e == E_POUCOS && l == nl - 1) { c = 2; estragou = 1; }
        if (e == E_LONGE && l == nl - 1) { c = 400; estragou = 1; }
        n = 3 + 3 * c;
        tira = (uint64_t)c | 1ull << 15 | 1ull << 46 | ((uint64_t)prim | (uint64_t)ctx << 9) << 47 | 3ull << 60;
        if (e == E_VERT_DIVIDIDOS && l == nl - 1) { /* o cabeçalho e os vértices em três UNPACKs (os vértices em dois) */
            uint32_t m = 1 + aleat() % (c * 3 - 1);
            sCad[p++] = 0x6C038000u;
            memcpy(&sCad[p], ad, 16); memcpy(&sCad[p + 4], tex, 16);
            { uint64_t t2[2]; t2[0] = pkt(tira); t2[1] = pkt(0x512ull); memcpy(&sCad[p + 8], t2, 16); }
            p += 12;
            sCad[p++] = 0x6C008003u | (m & 0xFF) << 16;
            for (k = 0; k < m * 4; k++) sCad[p++] = aleat();
            sCad[p++] = 0x6C008000u | ((c * 3 - m) & 0xFF) << 16 | (3 + m);
            for (k = 0; k < (c * 3 - m) * 4; k++) sCad[p++] = aleat();
            estragou = 1;
        } else if (e != E_MASCARA && e != E_CONST && e != E_LONGE && aleat() % 4 != 0) {
            /* o formato do cenário do BT4 (e do BT3): o cabeçalho num UNPACK de 3 e os vértices em outro, em TOP + 3 */
            sCad[p++] = 0x6C038000u;
            memcpy(&sCad[p], ad, 16); memcpy(&sCad[p + 4], tex, 16);
            { uint64_t t2[2]; t2[0] = pkt(tira); t2[1] = pkt(0x512ull); memcpy(&sCad[p + 8], t2, 16); }
            p += 12;
            if (aleat() % 8 == 0) sCad[p++] = 0; /* (um NOP entre os dois) */
            sCad[p++] = 0x6C008003u | ((c * 3) & 0xFF) << 16;
            for (k = 0; k < c * 12; k++) sCad[p++] = aleat();
        } else {
            uint32_t cmd = (e == E_MASCARA && l == nl - 1) ? 0x7C : 0x6C;
            uint32_t imm = (e == E_CONST && l == nl - 1) ? 0x0004 : 0x8000;
            if (cmd != 0x6C || imm != 0x8000) estragou = 1;
            if (n > 255) n = 0; /* (num 0 = 256: só no lote longe, que é recusado antes) */
            sCad[p++] = cmd << 24 | (n & 0xFF) << 16 | imm;
            if (n == 0) n = 256;
            memcpy(&sCad[p], ad, 16); memcpy(&sCad[p + 4], tex, 16);
            { uint64_t t2[2]; t2[0] = pkt(tira); t2[1] = pkt(0x512ull); memcpy(&sCad[p + 8], t2, 16); }
            for (k = 12; k < n * 4; k++) sCad[p + k] = aleat();
            p += n * 4;
        }
        if (e == E_SEM_UNPACK && l == nl - 1) { /* um MSCNT a mais, sem dado: lê o buffer de antes */
            sCad[p++] = 0x17000000u; /* (sem estrago marcado: a referência diz se o caminho normal leria de fora) */
        }
        if (aleat() % 4 == 0) sCad[p++] = 0; /* NOP */
        if (aleat() % 9 == 0) sCad[p++] = 0x10000000u; /* FLUSHE (o vif ignora) */
        sCad[p++] = 0x17000000u;
    }
    if (e == E_MSCAL) { sCad[p++] = 0x14000000u; estragou = 1; }
    if (e == E_STCYCL) { sCad[p++] = 0x01000101u; estragou = 1; }
    while (p & 3) sCad[p++] = 0;
    qwc = (p - 4) / 4;
    if (e == E_TRUNCA) { /* o último UNPACK passa do fim: a etiqueta corta um quadword antes */
        sCad[p++] = 0x6C048000u;
        for (k = 0; k < 12; k++) sCad[p++] = aleat();
        while (p & 3) sCad[p++] = 0;
        qwc = (p - 4) / 4 - 1;
        estragou = 1;
    }
    sCad[0] = (e == E_NAO_RET ? 1u : 6u) << 28 | qwc;
    if (e == E_NAO_RET) estragou = 1;
    (void)tte;
    *nlotesOut = nl;
    return (uint32_t)estragou;
}

/* ---- as áreas do teste ---- */
static CcAreas sA;
static void areas(uint32_t ent, uint32_t mascara) {
    static CcEntrada e[4096];
    static uint32_t tab[8192];
    static CcLote lt[200000];
    static CcCorrida cr[50000];
    static CcCodigo cd[400000];
    static CcImagem im[50000];
    memset(&sA, 0, sizeof(sA));
    sA.ent = e; sA.tab = tab; sA.lote = lt; sA.corr = cr; sA.cod = cd; sA.img = im;
    sA.maxEnt = ent; sA.mascara = mascara; sA.maxLote = 200000; sA.maxCorr = 50000; sA.maxCod = 400000; sA.maxImg = 50000;
    cc_zera(&sA);
}

/* o que o Gs_Gif faz com um pacote de dois quadwords só de A+D (gs_core.c): 1 e o registrador e o valor escritos; 0 se o
   GIFtag não é um laço de um registrador A+D em PACKED */
static int gif_ad(const unsigned char *p, uint32_t *reg, uint64_t *val) {
    const uint64_t tag = CC_PKT64(cc_u64(p)), regs = CC_PKT64(cc_u64(p + 8));
    if ((tag & 0x7FFF) != 1 || ((tag >> 58) & 3) != 0 || ((tag >> 60) & 15) != 1 || (regs & 15) != 0xE) {
        return 0;
    }
    *val = CC_PKT64(cc_u64(p + 16));
    *reg = (uint32_t)(CC_PKT64(cc_u64(p + 24)) & 0xFF);
    return 1;
}
static uint32_t sEstragados;

/* a repetição de uma entrada aceita, contra a referência */
static void confere_repeticao(const CcEntrada *e, const unsigned char *mem0, const Ref *r, const char *onde) {
    static unsigned char mem[CC_QW * 16];
    const unsigned char *b = (const unsigned char *)e->cadeia;
    uint32_t k, j, n = 0;
    memcpy(mem, mem0, sizeof(mem));
    for (k = 0; k < e->nimagem; k++) {
        const CcImagem *im = &sA.img[e->imagem + k];
        memcpy(&mem[im->vu * 16], b + im->off, im->nq * 16);
    }
    if (memcmp(mem, r->mem, sizeof(mem)) != 0) FALHA("%s: a memória da VU1 da repetição difere da referência", onde);
    if (e->mscnt != r->p4) FALHA("%s: %u MSCNTs, a referência %u", onde, e->mscnt, r->p4);
    if (e->mscnt != 0 && (e->top != r->top || e->tops != r->tops || e->dbf != r->dbf))
        FALHA("%s: double buffer %u %u %u, a referência %u %u %u", onde, e->top, e->tops, e->dbf, r->top, r->tops, r->dbf);
    if (e->nlotes != r->nlotes) FALHA("%s: %u lotes, a referência %u", onde, e->nlotes, r->nlotes);
    for (k = 0; k < e->ncorridas; k++) {
        const CcCorrida *c = &sA.corr[e->corridas + k];
        uint32_t nv = 0;
        for (j = 0; j < c->nlotes; j++, n++) {
            const CcLote *l = &sA.lote[e->lotes + c->lote + j];
            uint64_t t2;
            if (n >= r->nlotes) { FALHA("%s: lote %u a mais", onde, n); return; }
            if (memcmp(b + l->off, r->lote[n].cab, 48) != 0) FALHA("%s: o cabeçalho do lote %u difere", onde, n);
            if (l->count != r->lote[n].count) FALHA("%s: lote %u com %u vértices, a referência %u", onde, n, l->count, r->lote[n].count);
            if (memcmp(b + l->voff, r->lote[n].vbytes, r->lote[n].count * 48) != 0) FALHA("%s: os vértices do lote %u diferem", onde, n);
            if (j == 0 && memcmp(cc_pacote_ad(c), r->lote[n].cab, 32) != 0)
                FALHA("%s: o pacote do A+D da corrida %u difere do +0 e +1 do lote na referência", onde, k);
            if (j == 0) { /* (BT3_CENARIO_ENXUTO_ESTRAGA=1) o estrago sempre muda o valor escrito, no mesmo registrador */
                uint64_t copia[4], vr, ve;
                uint32_t rr, re;
                const unsigned char *pe = (const unsigned char *)cc_pacote_estragado(c, copia);
                if (!gif_ad(r->lote[n].cab, &rr, &vr) || rr != 0x06) FALHA("%s: o lote %u da referência não é o A+D do TEX0", onde, n);
                else if (!gif_ad(pe, &re, &ve) || re != rr || ve == vr || memcmp(pe, r->lote[n].cab, 16) != 0)
                    FALHA("%s: o A+D estragado da corrida %u não escreve outro valor no mesmo registrador", onde, k);
                else sEstragados++;
            }
            if (memcmp(b + l->off, c->cab, 32) != 0 || cc_u64(b + l->off + 40) != c->cab[5] ||
                cc_sem_contagem(cc_u64(b + l->off + 32)) != c->cab[4]) FALHA("%s: o lote %u não tem o cabeçalho da corrida", onde, n);
            memcpy(&t2, r->lote[n].cab + 32, 8);
            if (c->prim != (uint32_t)((CC_PKT64(t2) >> 47) & 0x7FF) || c->ctx != (uint32_t)((CC_PKT64(t2) >> 56) & 1))
                FALHA("%s: PRIM ou contexto da corrida %u", onde, k);
            nv += l->count;
        }
        if (nv != c->nv) FALHA("%s: vértices da corrida %u", onde, k);
        if (k > 0 && memcmp(sA.corr[e->corridas + k - 1].cab, c->cab, sizeof(c->cab)) == 0)
            FALHA("%s: corridas %u e %u com o mesmo cabeçalho (não juntou)", onde, k - 1, k);
    }
}

/* (BT3_CENARIO_ENXUTO) a verificação uma vez por quadro, numa entrada aceita (a cadeia em sCad) */
static uint32_t sPoupadas, sPegas;
static void enxuto(CcEntrada *en, uint32_t it, const char *onde) {
    uint32_t c[3] = {0, 0, 0}, q0 = 2 + it * 2, guarda, pos;
    const CcCodigo *d = &sA.cod[en->codigos + aleat() % en->ncodigos];
    en->verificada = 0;
    if (!cc_vale_no_quadro(&sA, en, q0, 0, c) || c[0] != 1 || c[1] != 0) FALHA("%s: a primeira vez no quadro não verificou", onde);
    if (!cc_vale_no_quadro(&sA, en, q0, 0, c) || c[0] != 1 || c[1] != 1) FALHA("%s: a segunda vez no quadro não poupou", onde);
    pos = d->pos;
    guarda = sCad[pos];
    sCad[pos] ^= 1u << (16 + aleat() % 16); /* a cadeia muda */
    if (!cc_vale_no_quadro(&sA, en, q0, 0, c) || c[1] != 2) FALHA("%s: no mesmo quadro a verificação não foi poupada", onde);
    if (cc_vale_no_quadro(&sA, en, q0, 1, c) || c[2] != 1 || c[0] != 2)
        FALHA("%s: a conferência não verificou ou não contou a poupança que deixaria passar", onde);
    if (cc_vale_no_quadro(&sA, en, q0, 0, c) || c[0] != 3) FALHA("%s: depois de uma recusa, o mesmo quadro poupou", onde);
    sCad[pos] = guarda;
    if (!cc_vale_no_quadro(&sA, en, q0 + 1, 0, c) || c[0] != 4) FALHA("%s: de volta, o quadro seguinte não verificou", onde);
    sCad[pos] ^= 1u << (16 + aleat() % 16);
    if (cc_vale_no_quadro(&sA, en, q0 + 2, 0, c) || c[0] != 5) FALHA("%s: o quadro seguinte poupou a cadeia mudada", onde);
    sCad[pos] = guarda;
    if (!cc_vale_no_quadro(&sA, en, 0, 0, c) || !cc_vale_no_quadro(&sA, en, 0, 0, c) || c[0] != 7 || c[1] != 2)
        FALHA("%s: sem a chave (quadro 0) a verificação foi poupada", onde);
    sCad[pos] ^= 1u << (16 + aleat() % 16);
    if (cc_vale_no_quadro(&sA, en, 0, 0, c)) FALHA("%s: sem a chave, a cadeia mudada passou", onde);
    sCad[pos] = guarda;
    sPoupadas += c[1];
    sPegas += c[2];
}

int main(void) {
    static unsigned char mem0[CC_QW * 16];
    static Ref r;
    uint32_t it, k, aceitas = 0, recusas[E_N], conservadoras = 0, verif = 0;
    int e;
    memset(recusas, 0, sizeof(recusas));
    areas(4096, 8191);
    for (it = 0; it < 6000; it++) {
        uint32_t nl, base = 0x8D, ofst = 0x1B4, est;
        int tte = (int)(aleat() & 1);
        CcEntrada *en;
        uint32_t res;
        char onde[64];
        e = (int)(it % 3 == 0 ? aleat() % E_N : E_NADA);
        if (aleat() % 7 == 0) { base = 0x40 + aleat() % 0x80; ofst = 0x100 + aleat() % 0x100; }
        for (k = 0; k < sizeof(mem0); k++) mem0[k] = (unsigned char)aleat();
        est = gera(e, tte, &nl);
        ref_executa(sCad, tte, base, ofst, mem0, &r);
        cc_zera(&sA);
        en = cc_nova(&sA, sCad);
        res = cc_compila(&sA, en, base, ofst, tte);
        sprintf(onde, "cadeia %u (estrago %d)", it, e);
        if (res == CC_OK && !r.suporta) {
            FALHA("%s: a compilação aceitou o que o caminho normal não faz como ela supõe", onde);
            continue;
        }
        if (res != CC_OK) {
            if (r.suporta) {
                conservadoras++;
                if (!est) FALHA("%s: cadeia do cenário sem estrago recusada (motivo %u)", onde, res);
            }
            recusas[e]++;
            continue;
        }
        if (est) FALHA("%s: estragada e aceita", onde);
        aceitas++;
        confere_repeticao(en, mem0, &r, onde);
        if (!cc_verifica(&sA, en)) FALHA("%s: a cadeia sem mudança não passou na verificação", onde);
        /* a verificação: cada mudança */
        if (en->nlotes > 0) {
            const CcLote *l = &sA.lote[en->lotes + aleat() % en->nlotes];
            uint32_t *w = (uint32_t *)((unsigned char *)sCad + l->off), *wv = (uint32_t *)((unsigned char *)sCad + l->voff), guarda, q;
            static const uint32_t palavras[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
            for (q = 0; q < 12; q++) { /* cada palavra do cabeçalho */
                guarda = w[palavras[q]];
                w[palavras[q]] ^= 1u << (aleat() % 32);
                if (cc_verifica(&sA, en)) FALHA("%s: a palavra %u do cabeçalho mudou e passou", onde, q);
                w[palavras[q]] = guarda;
            }
            /* um vértice: passa, e a repetição lê o novo como a referência */
            q = aleat() % (l->count * 12);
            wv[q] ^= 0x5A5A5A5Au;
            if (!cc_verifica(&sA, en)) FALHA("%s: um vértice mudou e a verificação recusou", onde);
            ref_executa(sCad, tte, base, ofst, mem0, &r);
            confere_repeticao(en, mem0, &r, onde);
            wv[q] ^= 0x5A5A5A5Au;
            verif++;
        }
        {   /* cada palavra de código */
            uint32_t q = aleat() % en->ncodigos, guarda;
            const CcCodigo *d = &sA.cod[en->codigos + q];
            guarda = sCad[d->pos];
            sCad[d->pos] ^= 1u << (16 + aleat() % 16);
            if (cc_verifica(&sA, en)) FALHA("%s: o código %u mudou e passou", onde, q);
            sCad[d->pos] = guarda;
            guarda = sCad[0];
            sCad[0] ^= 1;
            if (cc_verifica(&sA, en)) FALHA("%s: a etiqueta mudou e passou", onde);
            sCad[0] = guarda;
            if (!cc_verifica(&sA, en)) FALHA("%s: de volta, não passou", onde);
        }
        enxuto(en, it, onde);
    }
    /* a tabela: colisões e o zera */
    {
        CcEntrada *x;
        areas(4096, 4095);
        for (k = 0; k < 3000; k++) {
            x = cc_nova(&sA, (const uint32_t *)(uintptr_t)(0x10000000u + k * 0x40000u));
            if (k < 3072 && x == NULL) FALHA("tabela: a entrada %u não coube", k);
            if (x != NULL) x->mscnt = k + 1;
        }
        for (k = 0; k < 3000; k++) {
            x = cc_acha(&sA, (const uint32_t *)(uintptr_t)(0x10000000u + k * 0x40000u));
            if (x == NULL || x->mscnt != k + 1) FALHA("tabela: a entrada %u não foi achada", k);
        }
        if (cc_acha(&sA, (const uint32_t *)(uintptr_t)0x0FFFFFF0u) != NULL) FALHA("tabela: achou uma chave que não entrou");
        cc_zera(&sA);
        if (cc_acha(&sA, (const uint32_t *)(uintptr_t)0x10000000u) != NULL) FALHA("tabela: achou depois do zera");
    }
    printf("cadeias: %u aceitas (repetição igual à referência), %u verificações com mudanças; recusas por estrago:", aceitas, verif);
    for (e = 0; e < E_N; e++) printf(" %u", recusas[e]);
    printf("; %u recusas conservadoras (só os vértices de um lote em dois UNPACKs); enxuto: %u verificações poupadas, %u "
           "mudanças pegas pela conferência, %u A+D estragados com outro valor no TEX0\n", conservadoras, sPoupadas, sPegas,
           sEstragados);
    if (sEstragados == 0) FALHA("nenhum A+D estragado conferido");
    if (sFalhas) {
        printf("FALHA: %u\n", sFalhas);
        return 1;
    }
    printf("tudo certo\n");
    return 0;
}
