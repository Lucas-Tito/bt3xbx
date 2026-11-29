/* Decisão por hash contra o catálogo de uma base (conversor global, etapa 2a). Só identidades, nenhum byte do jogo. */
#include "catalogo.h"
#include "iso_conv.h"
#include <stdlib.h>
#include <string.h>

static const CatRegistro *sOrdem; /* só durante o qsort de Cat_Preparar */

static int compara_hash(const CatRegistro *a, conv_u32 tam, const conv_u8 *sha) {
    if (a->tam != tam) return a->tam < tam ? -1 : 1;
    return memcmp(a->sha, sha, 32);
}
static int ordem_hash(const void *x, const void *y) {
    const CatRegistro *a = sOrdem + *(const unsigned *)x, *b = sOrdem + *(const unsigned *)y;
    int r = compara_hash(a, b->tam, b->sha);
    if (r) return r;
    if (a->parte != b->parte) return a->parte < b->parte ? -1 : 1;
    return a->id < b->id ? -1 : a->id > b->id;
}
int Cat_Preparar(Catalogo *c) {
    unsigned i;
    if (c->por_hash) return 1;
    for (i = 1; i < c->n; i++) {
        const CatRegistro *a = c->r + i - 1, *b = c->r + i;
        if (a->parte > b->parte || (a->parte == b->parte && a->id >= b->id)) return 0;
    }
    for (i = 0; i < c->n; i++)
        if (!c->r[i].formato || !c->r[i].receita) return 0;
    c->por_hash = (unsigned *)malloc((c->n ? c->n : 1) * sizeof(unsigned));
    if (!c->por_hash) return 0;
    for (i = 0; i < c->n; i++) c->por_hash[i] = i;
    sOrdem = c->r;
    qsort(c->por_hash, c->n, sizeof(unsigned), ordem_hash);
    sOrdem = NULL;
    return 1;
}
void Cat_Liberar(Catalogo *c) {
    free(c->por_hash);
    c->por_hash = NULL;
}
const CatRegistro *Cat_Posicao(const Catalogo *c, conv_u32 parte, conv_u32 id) {
    unsigned lo = 0, hi = c->n;
    while (lo < hi) {
        unsigned m = lo + (hi - lo) / 2;
        const CatRegistro *r = c->r + m;
        if (r->parte < parte || (r->parte == parte && r->id < id)) lo = m + 1;
        else hi = m;
    }
    return lo < c->n && c->r[lo].parte == parte && c->r[lo].id == id ? c->r + lo : NULL;
}
int Cat_Decidir(const Catalogo *c, conv_u32 parte, conv_u32 id, const char *formato, conv_u32 tam,
                const conv_u8 sha[32], const CatRegistro **ref, int *outra) {
    const CatRegistro *r = Cat_Posicao(c, parte, id);
    unsigned lo = 0, hi = c->n, k;
    *ref = NULL;
    if (outra) *outra = 0;
    if (!formato) return CAT_OPACO;
    if (r && r->tam == tam && !memcmp(r->sha, sha, 32)) {
        *ref = r;
        return CAT_LEGADO_BE;
    }
    /* O primeiro registro com esse tamanho e hash; os iguais seguem em ordem de (parte, id). */
    while (lo < hi) {
        unsigned m = lo + (hi - lo) / 2;
        if (compara_hash(c->r + c->por_hash[m], tam, sha) < 0) lo = m + 1;
        else hi = m;
    }
    for (k = lo; k < c->n && !compara_hash(c->r + c->por_hash[k], tam, sha); k++) {
        const CatRegistro *o = c->r + c->por_hash[k];
        if (outra) *outra = 1;
        if (!strcmp(o->formato, formato)) {
            *ref = o;
            return CAT_LEGADO_BE;
        }
    }
    return CAT_CRU_LE;
}
static conv_u32 l32(const conv_u8 *b) {
    return (conv_u32)b[0] | (conv_u32)b[1] << 8 | (conv_u32)b[2] << 16 | (conv_u32)b[3] << 24;
}
static void g32(conv_u8 *b, conv_u32 v) {
    unsigned i;
    for (i = 0; i < 4; i++) b[i] = (conv_u8)(v >> (8 * i));
}
int Cat_Carregar(Catalogo *c, const conv_u8 *b, unsigned n) {
    Catalogo novo;
    conv_u32 versao, nreg, nform, i, ini;
    const char **nomes = NULL;
    unsigned pos;
    memset(c, 0, sizeof(*c));
    memset(&novo, 0, sizeof(novo));
    if (n < 24 || memcmp(b, "BT3CAT\0\0", 8)) return 0;
    versao = l32(b + 8); novo.perfil = l32(b + 12); nreg = l32(b + 16); nform = l32(b + 20);
    if (versao != 1 || !nform || nform > 256 || nreg > 200000U) return 0;
    /* Os nomes: nform cadeias terminadas em NUL, até o enchimento. */
    for (pos = 24, i = 0; i < nform; i++) {
        const conv_u8 *z = (const conv_u8 *)memchr(b + pos, 0, n - pos);
        if (!z || z == b + pos) return 0;
        pos = (unsigned)(z - b) + 1;
    }
    ini = (pos + 3) & ~3U;
    if (ini > n || (n - ini) / 52 < nreg || n - ini != nreg * 52) return 0;
    for (i = pos; i < ini; i++) if (b[i]) return 0;
    novo.formatos = (char *)malloc(pos - 24);
    nomes = (const char **)malloc(nform * sizeof(*nomes));
    novo.r = (CatRegistro *)malloc((nreg ? nreg : 1) * sizeof(CatRegistro));
    if (!novo.formatos || !nomes || !novo.r) goto falha;
    memcpy(novo.formatos, b + 24, pos - 24);
    for (pos = 0, i = 0; i < nform; i++) {
        nomes[i] = novo.formatos + pos;
        pos += (unsigned)strlen(nomes[i]) + 1;
    }
    for (i = 0; i < nreg; i++) {
        const conv_u8 *e = b + ini + i * 52;
        CatRegistro *r = novo.r + i;
        r->parte = l32(e); r->id = l32(e + 4); r->tam = l32(e + 8);
        if (l32(e + 12) >= nform || l32(e + 16) >= nform) goto falha;
        r->formato = nomes[l32(e + 12)];
        r->receita = nomes[l32(e + 16)];
        memcpy(r->sha, e + 20, 32);
    }
    novo.n = nreg;
    free((void *)nomes);
    nomes = NULL;
    if (!Cat_Preparar(&novo)) goto falha;
    *c = novo;
    return 1;
falha:
    free((void *)nomes);
    free(novo.formatos);
    free(novo.r);
    free(novo.por_hash);
    return 0;
}
void Cat_Hash(const Catalogo *c, conv_u8 h[32]) {
    /* Serialização canônica: perfil, n e cada registro (parte, id, tam, SHA256, nome do formato com NUL). */
    IsoSha s;
    conv_u8 b[12];
    unsigned i;
    IsoSha_Iniciar(&s);
    g32(b, c->perfil); g32(b + 4, c->n);
    IsoSha_Atualizar(&s, b, 8);
    for (i = 0; i < c->n; i++) {
        const CatRegistro *r = c->r + i;
        g32(b, r->parte); g32(b + 4, r->id); g32(b + 8, r->tam);
        IsoSha_Atualizar(&s, b, 12);
        IsoSha_Atualizar(&s, r->sha, 32);
        IsoSha_Atualizar(&s, r->formato, (unsigned)strlen(r->formato) + 1);
        IsoSha_Atualizar(&s, r->receita, (unsigned)strlen(r->receita) + 1);
    }
    IsoSha_Final(&s, h);
}
