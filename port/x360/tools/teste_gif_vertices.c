/*
 * (BT3_GIF_VERTICES) O teste no host do decodificador de GIFtag inteiro (gv_entra, gv_corre e gv_vertex do
 * port/src/gs/gs_core.c, incluído aqui como está) e do desenho seguido (segue_* do port/src/gs/gs_draw.c, compilado à parte
 * como está), contra o caminho de sempre (a chave em 0), com o gs_draw.c de verdade (draw_state, texture_get, est_acerta)
 * sobre um backend mínimo que só numera texturas e pipelines.
 *
 *   teste_gif_vertices            o sorteio; sai com 0 só se tudo passou
 *
 * O sorteio: quadros com pacotes de estado por A+D (FRAME, ZBUF, TEST com e sem DATE, ALPHA, TEX0 de texturas sorteadas,
 * texturas sobre o z e sobre um alvo, CLAMP, SCISSOR, XYOFFSET, PRIM, TEXA, FBA e os marcadores do port, a âncora do HUD e o
 * contorno, que abre um desenho nativo), GIFtags de partícula como os do jogo (REGLIST de 12 e 14 registradores com PRIM e
 * TEX0, o de triângulo sem textura, o de sprite com UV, o de PRIM, RGBAQ e dois XYZ2), GIFtags PACKED de vértices (com PRE,
 * ADC, XYZF2, XYZ3, FOG e NOP), as mesmas partículas repetidas com o PRIM e o TEX0 iguais (o desenho seguido), GIFtags
 * cortados entre dois pedaços, envios IMAGE para a textura, o retângulo na memória de textura (FBW 1), o Gs_RegWrite de fora
 * da GIF, quadros sem imagem (gPortResim) e listas quase cheias. Cada modo roda num processo filho, e depois de cada pedaço
 * a lista de desenhos, os vértices, o gs, os alvos, as gerações das páginas e os contadores sStat vão para uma digestão:
 *   A. sem a chave (a referência);
 *   B. com a chave: as digestões iguais às da A, e o decodificador e o desenho seguido usados (as contagens);
 *   C. com a chave e a conferência: iguais à A, as duas conferências usadas e 0 divergências;
 *   D. com a conferência e o decodificador estragado de propósito (sGvEstraga): iguais à A (a imagem é a do caminho de
 *      sempre) e divergências de vértices contadas;
 *   E. com a conferência e o desenho seguido estragado (sSegEstraga): iguais à A e divergências contadas;
 *   F. com a chave e o decodificador estragado, sem a conferência: as digestões diferentes da A (a comparação vê o erro);
 *   G. com a chave e o desenho seguido estragado: as digestões diferentes da A.
 * Montado pelo port/x360/tools/teste_gif_vertices.sh, com os mutantes que têm de falhar.
 */
#include "gs_core.c"
#include "gs_draw.h"
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

/* ---- o que o gs_core.c e o gs_draw.c pedem de fora (o resto do port não entra) ---- */
int gPortResim;
int gPortMenuMode;
int gPortMusicPercent, gPortSePercent, gPortVoicePercent, gPortStagePercent;
volatile uint32_t gPortDataStripped;
unsigned gPortVBlanks;
int gGsMainFbp; /* (o alvo principal: o FRAME 0 do sorteio) */
int gPortOverlayOpen, gPortNetWindowClose;
unsigned long long gPortSleptNs;
int MenuText_IsBattleTexture(const uint8_t *a, int b, int c, int d) { (void)a, (void)b, (void)c, (void)d; return 0; }
uint8_t *MenuText_Render(const uint8_t *a, int b, int c, int d, int e, int *f, int *g) {
    (void)a, (void)b, (void)c, (void)d, (void)e, (void)f, (void)g;
    return NULL;
}
uint8_t *MenuText_RenderGlyphs(const uint8_t *a, int b, int c, int d, int e, int f, int *g, int *h) {
    (void)a, (void)b, (void)c, (void)d, (void)e, (void)f, (void)g, (void)h;
    return NULL;
}
int MenuLabels_ArtSwap(unsigned char *a, int b, int c) { (void)a, (void)b, (void)c; return 0; }
int Passos_Medindo(void) { return 0; }
int MenuText_MayHaveBattleTexture(int a, int b, int c) { (void)a, (void)b, (void)c; return 0; }
int Port_Setting(const char *nome, int padrao) { (void)nome; return padrao; }
void GsVu1_StateKeep(int restore) { (void)restore; }
int Port_IsWide(void) { return 0; }
int Port_AspectMilli(void) { return 1333; }
int Port_PageAspectMilli(void) { return 1333; }
void TagView_HudRect(int v, int *r) { (void)v; r[0] = 0; r[1] = 0; r[2] = 512; r[3] = 448; }
void TexPack_Init(void) {}
int TexPack_Count(void) { return 0; }
const char *TexPack_Lookup(uint32_t tbp, uint32_t tbw, uint32_t psm, uint32_t tw, uint32_t th, uint32_t tcc, uint32_t cbp,
                           uint32_t cpsm, uint32_t *maxAlpha) {
    (void)tbp, (void)tbw, (void)psm, (void)tw, (void)th, (void)tcc, (void)cbp, (void)cpsm, (void)maxAlpha;
    return NULL;
}
void MenuText_SetFontId(int i) { (void)i; }
void MenuText_SetBattleFontId(int i) { (void)i; }
void MenuText_SetSharedFontId(int i) { (void)i; }
uint32_t MenuText_TexKey(int a, int b, int c, int d, int e, int f) { (void)a, (void)b, (void)c, (void)d, (void)e, (void)f; return 0; }
int MenuText_RasterScale(int s) { return s; }
uint32_t MenuLabels_ArtKey(void) { return 0; }
int MenuText_MapGlyph(int a, int b, int c, int d, float e, float f, float g, float h, float *r) {
    (void)a, (void)b, (void)c, (void)d, (void)e, (void)f, (void)g, (void)h, (void)r;
    return 0;
}

/* ---- o backend mínimo: texturas e pipelines numerados na ordem em que são pedidos (a mesma nos modos iguais) ---- */
static uint32_t sTexNum, sPipeChaves[4096], sPipeN;
static int b_init(void) { return 1; }
static void b_nada(void) {}
static GsTex b_white(void) { return 1; }
static GsTex b_tex_create(uint32_t w, uint32_t h, int f, int l) { (void)w, (void)h, (void)f, (void)l; return 100 + sTexNum++; }
static int b_tex_upload(GsTex t, int l, uint32_t w, uint32_t h, int f, const void *px, uint32_t b) {
    (void)t, (void)l, (void)w, (void)h, (void)f, (void)b;
    free((void *)px);
    return 1;
}
static void b_tex_destroy(GsTex t) { (void)t; }
static int b_slots(void) { return 1 << 20; }
static void b_alvo(int i) { (void)i; }
static GsTex b_cor(int i) { return 0x1000u + (uintptr_t)i; }
static GsTex b_aux(int i) { return 0x2000u + (uintptr_t)i; }
static GsTex b_prof(int i) { return 0x3000u + (uintptr_t)i; }
static int b_pipe(uint32_t k) {
    uint32_t i;
    for (i = 0; i < sPipeN; i++) {
        if (sPipeChaves[i] == k) {
            return (int)i + 1;
        }
    }
    if (sPipeN < 4096) {
        sPipeChaves[sPipeN++] = k;
    }
    return (int)sPipeN;
}
GsBackend sVulkanBackend = {"teste", b_init, b_nada, b_nada, b_white, b_tex_create, b_tex_upload, b_tex_destroy, b_slots,
                            b_alvo, b_alvo, b_cor, b_aux, b_prof, b_pipe};
GsBackend sGlBackend = {"teste", b_init, b_nada, b_nada, b_white, b_tex_create, b_tex_upload, b_tex_destroy, b_slots,
                        b_alvo, b_alvo, b_cor, b_aux, b_prof, b_pipe};

void GsDraw_SegueTeste(int estraga, uint32_t *n); /* gs_draw.c */
void GsDraw_SegueDiagTeste(uint32_t *n);         /* gs_draw.c */
const unsigned char *GsDraw_AlfaTeste(void) __attribute__((weak)); /* gs_draw.c, só com o BT3_ALFA_ORIGEM */
extern int gsSkipFrame;

/* ---- o sorteio ---- */
#ifndef QUADROS
#define QUADROS 160
#endif
#define PEDACOS 260 /* por quadro, no máximo */
#define PASSOS (QUADROS * PEDACOS * 4)
static uint32_t sSemente;
static uint32_t sorteia(void) {
    sSemente = sSemente * 1103515245u + 12345u;
    return sSemente >> 8;
}
#define S(n) (sorteia() % (n))

static uint64_t mistura(uint64_t h, const void *p, size_t n) {
    const uint8_t *b = (const uint8_t *)p;
    size_t i;
    uint64_t w;
    for (i = 0; i + 8 <= n; i += 8) {
        memcpy(&w, b + i, 8);
        h = (h ^ w) * 1099511628211ull;
        h ^= h >> 31;
    }
    for (; i < n; i++) {
        h = (h ^ b[i]) * 1099511628211ull;
    }
    return h;
}

/* o que a chave não pode mudar: a cada passo, o que ele pode ter mudado na lista (os desenhos a partir do penúltimo que já
   havia, que recebe as junções, e os vértices novos), o gs, as gerações das páginas, os contadores e os alvos; com tudo, a
   lista inteira (no fim de cada quadro) */
static uint32_t sDigDesenhos, sDigVertices;
static uint64_t digere(int tudo) {
    uint64_t h = 1469598103934665603ull;
    uint32_t d0 = tudo ? 0 : (sDigDesenhos < gsDrawCount ? sDigDesenhos : gsDrawCount);
    uint32_t v0 = tudo ? 0 : (sDigVertices < gsVertCount ? sDigVertices : gsVertCount);
    int i;
    d0 = d0 > 2 ? d0 - 2 : 0;
    h = mistura(h, &gsDrawCount, sizeof(gsDrawCount));
    h = mistura(h, &gsVertCount, sizeof(gsVertCount));
    h = mistura(h, gsDraws + d0, (gsDrawCount - d0) * sizeof(GsDraw));
    h = mistura(h, gsVerts + v0, (gsVertCount - v0) * sizeof(Vtx));
    h = mistura(h, &gGs, sizeof(gGs));
    h = mistura(h, gGsPageGen, sizeof(gGsPageGen));
    h = mistura(h, &gGsPageEpoch, sizeof(gGsPageEpoch));
    h = mistura(h, sStat + 3, 3 * sizeof(sStat[0]));
    if (GsDraw_AlfaTeste) {
        h = mistura(h, GsDraw_AlfaTeste() + d0, gsDrawCount - d0);
    }
    for (i = 0; i < gsTargetCount; i++) {
        h = mistura(h, &gsTargets[i], sizeof(gsTargets[i]));
    }
    sDigDesenhos = gsDrawCount;
    sDigVertices = gsVertCount;
    return h;
}

/* um pacote de GIF em montagem (quadwords) */
static uint64_t sPk[2 * 4096];
static uint32_t sQw;
static void qw(uint64_t lo, uint64_t hi) {
    sPk[2 * sQw] = PS2_PKT64(lo);
    sPk[2 * sQw + 1] = PS2_PKT64(hi);
    sQw++;
}
static uint64_t tag(uint32_t nloop, int eop, int pre, uint32_t prim, int flg, int nreg) {
    return (uint64_t)nloop | (uint64_t)eop << 15 | (uint64_t)pre << 46 | (uint64_t)(prim & 0x7FF) << 47 | (uint64_t)flg << 58 |
           (uint64_t)(nreg & 15) << 60;
}
static void ad(uint32_t reg, uint64_t v) {
    qw(tag(1, 0, 0, 0, 0, 1), 0xE);
    qw(v, reg);
}

/* um REGLIST: nloop voltas de nreg registradores em regs, os valores em v (nloop * nreg) */
static void reglist(uint32_t nloop, int nreg, uint64_t regs, const uint64_t *v) {
    uint32_t n = nloop * (uint32_t)nreg, i;
    qw(tag(nloop, 1, 0, 0, 1, nreg), regs);
    for (i = 0; i < n; i += 2) {
        qw(v[i], i + 1 < n ? v[i + 1] : 0);
    }
}

static uint64_t sTex0s[8]; /* as texturas do sorteio */
static float sVuV[3 * 12], sVuC[24 * 4]; /* (um lote da VU1 de três vértices zerados) */
static uint64_t xyz(int ctx, uint32_t z24) {
    uint64_t ox = 2048 * 16 - 320 * 16, oy = 2048 * 16 - 224 * 16;
    (void)ctx;
    return (ox + S(680 * 16)) | (oy + S(480 * 16)) << 16 | (uint64_t)(z24 & 0xFFFFFF) << 32;
}
static uint64_t rgbaq(void) {
    float q = S(4) == 0 ? 0.0f : 0.5f + (float)S(100) / 50.0f;
    uint32_t qb;
    memcpy(&qb, &q, 4);
    return (uint64_t)(S(256) | S(256) << 8 | S(256) << 16 | S(256) << 24) | (uint64_t)qb << 32;
}
static uint64_t st(void) {
    float s = (float)S(1000) / 1000.0f, t = (float)S(1000) / 1000.0f;
    uint32_t a, b;
    memcpy(&a, &s, 4);
    memcpy(&b, &t, 4);
    return a | (uint64_t)b << 32;
}

/* uma partícula como as do jogo; com repete, a mesma de antes com outras cores e posições */
static uint64_t sPartPrim, sPartTex0;
static int sPartTipo, sPartCtx;
static void particula(int repete) {
    uint64_t v[16];
    int k, ctx;
    if (!repete) {
        sPartTipo = (int)S(6);
        sPartCtx = (int)S(4) == 0;
        sPartTex0 = sTex0s[S(8)];
        sPartPrim = (S(3) == 0 ? 3 : S(2) ? 4 : 5) | (uint64_t)(S(2)) << 3 /* IIP */ | (uint64_t)(S(5) != 0) << 4 /* TME */ |
                    (uint64_t)(S(2)) << 6 /* ABE */ | (uint64_t)(S(6) == 0) << 8 /* FST */ | (uint64_t)sPartCtx << 9;
    }
    ctx = sPartCtx;
    if (S(2)) { /* (o pacote dos efeitos antes da partícula: CLAMP_1 e CLAMP_2 por A+D, um GIFtag de duas voltas) */
        qw(tag(2, 1, 0, 0, 0, 1), 0xE);
        qw(0, 0x08);
        qw(0, 0x09);
    }
    switch (sPartTipo) {
    case 0: case 1: /* 0xF42142142160: PRIM, TEX0, 3 x (RGBAQ, ST, XYZ2), NOP */
        v[0] = sPartPrim;
        v[1] = sPartTex0;
        for (k = 0; k < 3; k++) {
            v[2 + 3 * k] = rgbaq();
            v[3 + 3 * k] = st();
            v[4 + 3 * k] = xyz(ctx, S(1 << 24));
        }
        v[11] = 0;
        reglist(1, 12, 0xF42142142160ull + ((uint64_t)ctx << 4), v);
        break;
    case 2: /* 0x42142142142160: PRIM, TEX0, 4 x (RGBAQ, ST, XYZ2) */
        v[0] = (sPartPrim & ~7ull) | 4;
        v[1] = sPartTex0;
        for (k = 0; k < 4; k++) {
            v[2 + 3 * k] = rgbaq();
            v[3 + 3 * k] = st();
            v[4 + 3 * k] = xyz(ctx, S(1 << 24));
        }
        reglist(1, 14, 0x42142142142160ull + ((uint64_t)ctx << 4), v);
        break;
    case 3: /* 0xF4141410: PRIM, 3 x (RGBAQ, XYZ2), NOP: o triângulo sem textura */
        v[0] = (sPartPrim & ~0x17ull) | 3;
        for (k = 0; k < 3; k++) {
            v[1 + 2 * k] = rgbaq();
            v[2 + 2 * k] = xyz(ctx, S(1 << 24));
        }
        v[7] = 0;
        reglist(1, 8, 0xF4141410ull, v);
        break;
    case 4: /* 0xF4343160: PRIM, TEX0, RGBAQ, UV, XYZ2, UV, XYZ2, NOP: o sprite */
        v[0] = (sPartPrim & ~7ull) | 6 | 1 << 8;
        v[1] = sPartTex0;
        v[2] = rgbaq();
        v[3] = S(256 * 16) | (uint64_t)S(256 * 16) << 16;
        v[4] = xyz(ctx, S(1 << 24));
        v[5] = S(256 * 16) | (uint64_t)S(256 * 16) << 16;
        v[6] = xyz(ctx, S(1 << 24));
        v[7] = 0;
        reglist(1, 8, 0xF4343160ull + ((uint64_t)ctx << 4), v);
        break;
    default: /* 0x4410: PRIM, RGBAQ, XYZ2, XYZ2 (linhas ou sprites), 1 a 3 voltas */
        {
            uint32_t n = 1 + S(3), i;
            for (i = 0; i < n; i++) {
                v[4 * i] = (sPartPrim & ~7ull) | (S(2) ? 1 : 6);
                v[4 * i + 1] = rgbaq();
                v[4 * i + 2] = xyz(ctx, S(1 << 24));
                v[4 * i + 3] = xyz(ctx, S(1 << 24));
            }
            reglist(n, 4, 0x4410ull, v);
        }
        break;
    }
}

/* um REGLIST com registradores sorteados (os de vértice, o XYZ3, o FOG, o TEX0, o CLAMP e os que o Gs_Gif pula) */
static void reglist_sorteado(void) {
    static const uint8_t rs[] = {0x1, 0x2, 0x3, 0x4, 0x5, 0xC, 0xD, 0xA, 0xE, 0xF, 0x6, 0x8, 0x5, 0x4, 0xD, 0xC};
    uint64_t v[64], regs = 0;
    uint32_t nloop = 1 + S(4), nreg = 1 + S(8), i, k;
    for (k = 0; k < nreg; k++) {
        regs |= (uint64_t)rs[S(sizeof(rs))] << (4 * k);
    }
    if (S(3) == 0) {
        regs &= ~0xFull; /* (o PRIM primeiro) */
    }
    for (i = 0; i < nloop; i++) {
        for (k = 0; k < nreg; k++) {
            uint32_t r = (uint32_t)((regs >> (4 * k)) & 15);
            uint64_t *x = &v[i * nreg + k];
            switch (r) {
            case 0x0: *x = S(7) | S(2) << 3 | S(2) << 4 | S(2) << 6 | (uint64_t)(S(6) == 0) << 8 | S(2) << 9; break;
            case 0x1: *x = rgbaq(); break;
            case 0x2: *x = st(); break;
            case 0x3: *x = S(4096) | (uint64_t)S(4096) << 16; break;
            case 0x4: case 0x5: case 0xC: case 0xD: *x = xyz(0, S(1 << 24)) | (uint64_t)S(256) << 56; break;
            case 0x6: *x = sTex0s[S(8)]; break;
            case 0x8: *x = S(4) | S(4) << 2; break;
            default: *x = (uint64_t)sorteia() << 32 | sorteia(); break;
            }
        }
    }
    reglist(nloop, (int)nreg, regs, v);
}

/* um GIFtag PACKED de vértices, com registradores sorteados entre os de vértice */
static void packed(void) {
    static const uint8_t rs[] = {0x1, 0x2, 0x3, 0x4, 0x5, 0xC, 0xD, 0xA, 0xF, 0x1, 0x2, 0x5, 0x5, 0x4};
    uint32_t nloop = 1 + S(6), nreg = 2 + S(5), i, k;
    uint64_t regs = 0;
    int pre = (int)S(2);
    for (k = 0; k < nreg; k++) {
        regs |= (uint64_t)rs[S(sizeof(rs))] << (4 * k);
    }
    if (S(8) == 0) {
        regs &= ~0xFull; /* (PRIM no primeiro: o registrador 0 pelo PACKED) */
    }
    qw(tag(nloop, 1, pre, (uint32_t)(S(7) | S(2) << 3 | S(2) << 4 | S(2) << 6 | (S(6) == 0) << 8 | S(2) << 9), 0, (int)nreg),
       regs);
    for (i = 0; i < nloop; i++) {
        for (k = 0; k < nreg; k++) {
            uint32_t r = (uint32_t)((regs >> (4 * k)) & 15);
            uint64_t lo = 0, hi = 0, x = xyz(0, 0);
            switch (r) {
            case 0x0: lo = S(7) | S(2) << 4 | S(2) << 9; break;
            case 0x1: lo = S(256) | (uint64_t)S(256) << 32; hi = S(256) | (uint64_t)S(256) << 32; break;
            case 0x2: { uint64_t a = st(); float q = 1.0f + (float)S(9); uint32_t qb; memcpy(&qb, &q, 4); lo = a; hi = qb; } break;
            case 0x3: lo = S(4096) | (uint64_t)S(4096) << 32; break;
            case 0x4: case 0xC: lo = (x & 0xFFFF) | ((x >> 16) & 0xFFFF) << 32; hi = (uint64_t)S(1 << 24) << 4 | (uint64_t)S(256) << 36 |
                                                                                          (uint64_t)(S(5) == 0) << 47; break;
            case 0x5: case 0xD: lo = (x & 0xFFFF) | ((x >> 16) & 0xFFFF) << 32; hi = S(1 << 30) | (uint64_t)(S(5) == 0) << 47; break;
            default: lo = sorteia(); hi = sorteia(); break;
            }
            qw(lo, hi);
        }
    }
}

static void textura_envio(uint32_t tbp) { /* um envio IMAGE de 16 x 16 pixels de 32 bits */
    uint32_t i;
    ad(0x50, (uint64_t)tbp << 32 | (uint64_t)1 << 48 | 0ull << 56); /* BITBLTBUF: DBP, DBW 1, DPSM 0 */
    ad(0x51, 0);
    ad(0x52, 16 | (uint64_t)16 << 32);
    ad(0x53, 0);
    qw(tag(64, 1, 0, 0, 2, 0), 0);
    for (i = 0; i < 64; i++) {
        qw((uint64_t)sorteia() << 32 | sorteia(), (uint64_t)sorteia() << 32 | sorteia());
    }
}

static void estado(int ctx) {
    uint32_t k = S(14);
    switch (k) {
    case 0: ad(0x4C + ctx, (S(4) == 0 ? 0x70 : 0) | 10ull << 16); break; /* FRAME */
    case 1: ad(0x4E + ctx, 0xE0 | 0x30ull << 24 | (uint64_t)(S(4) == 0) << 32); break; /* ZBUF */
    case 2: ad(0x47 + ctx, S(2) | S(8) << 1 | S(256) << 4 | S(2) << 16 | S(4) << 17 | (uint64_t)(S(5) == 0) << 14); break; /* TEST */
    case 3: ad(0x42 + ctx, S(256) | (uint64_t)S(256) << 32); break; /* ALPHA */
    case 4: case 5: ad(0x06 + ctx, sTex0s[S(8)]); break; /* TEX0 */
    case 6: ad(0x14 + ctx, S(2) << 5); break; /* TEX1 */
    case 7: ad(0x08 + ctx, S(4) | S(4) << 2); break; /* CLAMP */
    case 8: ad(0x40 + ctx, 0 | 639ull << 16 | 0ull << 32 | 447ull << 48); break; /* SCISSOR */
    case 9: ad(0x18 + ctx, (2048 * 16 - 320 * 16 + S(2) * 16) | (uint64_t)(2048 * 16 - 224 * 16) << 32); break; /* XYOFFSET */
    case 10: ad(0x3B, S(256) | (uint64_t)S(256) << 32); break; /* TEXA */
    case 11: ad(0x4A + ctx, S(2)); break; /* FBA */
    case 12: ad(0x7F, S(3) == 0 ? 1 : 0x10 + S(5)); break; /* marcador: o contorno (desenho nativo) ou a âncora */
    default: ad(0x00, S(7) | S(2) << 4 | (uint64_t)ctx << 9); break; /* PRIM */
    }
}

static void estado_inicial(void) {
    int ctx;
    for (ctx = 0; ctx < 2; ctx++) {
        ad(0x4C + ctx, 10ull << 16);
        ad(0x4E + ctx, 0xE0 | 0x30ull << 24);
        ad(0x47 + ctx, 0);
        ad(0x42 + ctx, 0x44);
        ad(0x06 + ctx, sTex0s[0]);
        ad(0x40 + ctx, 639ull << 16 | 447ull << 48);
        ad(0x18 + ctx, (2048 * 16 - 320 * 16) | (uint64_t)(2048 * 16 - 224 * 16) << 32);
    }
}

/* manda o pacote ao Gs_Gif, às vezes em dois pedaços (um GIFtag cortado) */
static void manda(void) {
    if (sQw > 1 && S(6) == 0) {
        uint32_t c = 1 + S(sQw - 1);
        Gs_Gif((const uint8_t *)sPk, c);
        Gs_Gif((const uint8_t *)(sPk + 2 * c), sQw - c);
    } else if (sQw != 0) {
        Gs_Gif((const uint8_t *)sPk, sQw);
    }
    sQw = 0;
}

typedef struct Resultado {
    uint64_t dig[PASSOS], vram[QUADROS];
    uint32_t passos;
    uint32_t gv[16], seg[8], diag[8];
} Resultado;

static void roda(Resultado *r, int liga, int confere, int estragaGv, int estragaSeg, int diag) {
    uint32_t quadro, p, passo = 0, i;
    if (liga) {
        setenv("BT3_GIF_VERTICES", "1", 1);
    }
    if (confere) {
        setenv("BT3_GIF_VERTICES_CONFERE", "1", 1);
    }
    if (diag) {
        setenv("BT3_GIF_VERTICES_DIAG", "1", 1);
    }
    sSemente = 12345;
    tables_init();
    gs.prmodecont = 1;
    sGpu = 1;
    if (!GsGpu_Init()) {
        printf("FALHA: GsGpu_Init\n");
        exit(2);
    }
    sGvEstraga = estragaGv;
    {
        uint32_t n[8];
        GsDraw_SegueTeste(estragaSeg, n);
    }
    for (i = 0; i < 8; i++) { /* as texturas: 32 bits, 16 x 16, em páginas sorteadas (uma sobre o z, uma sobre o alvo 0x70) */
        uint32_t tbp = i == 6 ? 0xE0 * 32 : i == 7 ? 0x70 * 32 : 0x2000 + i * 64;
        sTex0s[i] = tbp | 1ull << 14 | 0ull << 20 | 4ull << 26 | 4ull << 30 | 1ull << 34 | (uint64_t)(i & 1) << 35;
        if (i < 6) {
            textura_envio(tbp);
        }
    }
    estado_inicial();
    manda();
    for (quadro = 0; quadro < QUADROS; quadro++) {
        uint32_t n = 40 + S(PEDACOS - 40);
        gGsFrame++;
        gsDrawCount = 0;
        gsVertCount = 0;
        sDigDesenhos = sDigVertices = 0;
        gsVuVertCount = gsVuIdxCount = gsVuUniCount = 0;
        gPortResim = S(12) == 0;
        for (p = 0; p < n && passo < PASSOS; p++) {
            uint32_t k = S(100), rep;
            if (k < 8) {
                estado((int)S(2));
            } else if (k < 10) {
                textura_envio(0x2000 + S(6) * 64);
            } else if (k < 11) {
                /* o retângulo na memória de textura: FRAME com FBW 1 sobre uma página enviada */
                ad(0x4C, (0x2000 / 32) | 1ull << 16);
                ad(0x00, 6);
                qw(tag(1, 1, 0, 0, 1, 4), 0x4410);
                qw(6, rgbaq());
                qw(xyz(0, 1), xyz(0, 2));
                ad(0x4C, 10ull << 16);
            } else if (k < 13) {
                Gs_RegWrite(0x06 + S(2), sTex0s[S(8)]); /* (de fora da GIF, como a VU1) */
            } else if (k < 20) {
                packed();
            } else if (k < 25) {
                reglist_sorteado();
            } else {
                particula(0);
                for (rep = S(12); rep != 0; rep--) {
                    manda();
                    r->dig[passo++] = digere(0);
                    if (passo >= PASSOS) {
                        break;
                    }
                    switch (S(24)) { /* entre duas partículas iguais, o que a testemunha do desenho seguido tem de ver */
                    case 0: if ((sPartTex0 & 0x3FFF) < 0x2000 + 6 * 64) { textura_envio((uint32_t)(sPartTex0 & 0x3FFF)); } break;
                    case 1: Gs_RegWrite(0x06 + sPartCtx, sPartTex0); break; /* (o mesmo valor: segue) */
                    case 2: ad(0x7F, 1); break; /* (o contorno: um desenho nativo no meio) */
                    case 3: ad(0x7F, 0x10 + S(5)); break;
                    case 4: estado((int)S(2)); break;
                    case 5: Gs_RegWrite(0x06 + !sPartCtx, sTex0s[S(8)]); break;
                    case 6: case 7: /* (um desenho da VU1 no meio: sem vértices da CPU nem marcador, e o sLast mexido) */
                        manda();
                        GsGpu_DrawVu4((int)S(2), sVuV, 3, sVuC);
                        break;
                    default: break;
                    }
                    particula(1);
                }
            }
            manda();
            if (passo < PASSOS) {
                r->dig[passo++] = digere(0);
            }
            if (S(400) == 0) { /* a lista quase cheia */
                gsVertCount = MAX_VERTS - 8 - S(4);
                sDigVertices = gsVertCount;
            }
        }
        r->vram[quadro] = mistura(digere(1), sVram, sizeof(sVram));
    }
    r->passos = passo;
    r->gv[0] = sGv.tags[0];
    r->gv[1] = sGv.tags[1];
    r->gv[2] = sGv.vertices;
    r->gv[3] = sGv.conferidas;
    r->gv[4] = sGv.naoConferidas;
    r->gv[5] = sGv.divergencias;
    r->gv[6] = sGv.divDesenhos;
    r->gv[7] = sGv.divVertices;
    r->gv[8] = sGv.divEstado;
    r->gv[9] = sGv.foraAd;
    r->gv[10] = sGv.foraPedaco;
    r->gv[11] = sGv.foraConfig;
    r->gv[12] = sGv.ad;
    r->gv[13] = sGv.adRegs;
    GsDraw_SegueDiagTeste(r->diag);
    GsDraw_SegueTeste(estragaSeg, r->seg);
}

/* um modo num processo filho (os sete rodam juntos); espera() junta o resultado */
typedef struct Modo {
    Resultado *r;
    pid_t f;
    int liga, confere, estragaGv, estragaSeg, diag;
} Modo;
static Modo modo(int liga, int confere, int estragaGv, int estragaSeg, int diag) {
    Modo m;
    m.r = mmap(NULL, sizeof(Resultado), PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    m.liga = liga, m.confere = confere, m.estragaGv = estragaGv, m.estragaSeg = estragaSeg, m.diag = diag;
    m.f = fork();
    if (m.f == 0) {
        roda(m.r, liga, confere, estragaGv, estragaSeg, diag);
        _exit(0);
    }
    return m;
}
static Resultado *espera(Modo m) {
    int st;
    waitpid(m.f, &st, 0);
    if (!WIFEXITED(st) || WEXITSTATUS(st) != 0) {
        printf("FALHA: o modo (chave %d, conferência %d, estragos %d %d) caiu\n", m.liga, m.confere, m.estragaGv, m.estragaSeg);
        m.r->passos = 0;
    }
    return m.r;
}

static int sFalhas;
static void falha(const char *o_que) {
    printf("FALHA: %s\n", o_que);
    sFalhas++;
}

static uint32_t difere(const Resultado *a, const Resultado *b) { /* o primeiro passo diferente + 1, ou 0 */
    uint32_t i;
    if (a->passos != b->passos) {
        return 1;
    }
    for (i = 0; i < a->passos; i++) {
        if (a->dig[i] != b->dig[i]) {
            return i + 1;
        }
    }
    for (i = 0; i < QUADROS; i++) {
        if (a->vram[i] != b->vram[i]) {
            return PASSOS + i + 1;
        }
    }
    return 0;
}

static void mostra(const char *nome, const Resultado *r) {
    printf("%s: %u passos; decodificador %u PACKED e %u REGLIST (%u vértices), conferidos %u (não %u), divergências %u "
           "(chamadas %u, vértices %u, gs %u); fora: A+D %u, pedaço %u, chaves %u | desenho seguido: %u chamadas, %u seguidas, "
           "%u armados, %u conferidas, %u divergências (desenhos %u, vértices %u, estado %u)\n",
           nome, r->passos, r->gv[0], r->gv[1], r->gv[2], r->gv[3], r->gv[4], r->gv[5], r->gv[6], r->gv[7], r->gv[8], r->gv[9],
           r->gv[10], r->gv[11], r->seg[0], r->seg[1], r->seg[2], r->seg[3], r->seg[4], r->seg[5], r->seg[6], r->seg[7]);
}

int main(void) {
    printf("%s\n", GsDraw_AlfaTeste ? "com o BT3_ALFA_ORIGEM (o alfa de cada desenho na digestão)" : "sem o BT3_ALFA_ORIGEM");
    Modo ma = modo(0, 0, 0, 0, 0), mb = modo(1, 0, 0, 0, 0), mc = modo(1, 1, 0, 0, 0), md = modo(1, 1, 1, 0, 0);
    Modo me = modo(1, 1, 0, 1, 0), mf = modo(1, 0, 1, 0, 0), mg = modo(1, 0, 0, 1, 0), mh = modo(1, 0, 0, 0, 1);
    Resultado *a = espera(ma), *b = espera(mb), *c = espera(mc), *d = espera(md), *e = espera(me), *f = espera(mf), *g = espera(mg);
    Resultado *h = espera(mh);
    uint32_t x;
    mostra("A", a);
    mostra("B", b);
    mostra("C", c);
    mostra("D", d);
    mostra("E", e);
    mostra("F", f);
    mostra("G", g);
    mostra("H", h);
    printf("H: diagnóstico: %u completos, %u chegaram ao fim, %u armaram, %u motivos de não armar; %u triângulos, %u desarmados, "
           "%u motivos de não seguir, %u seguidos; A+D pelo laço: %u GIFtags (%u escritas)\n", h->diag[0], h->diag[1], h->diag[2],
           h->diag[3], h->diag[6], h->diag[4], h->diag[5], h->seg[1], h->gv[12], h->gv[13]);
    if (a->passos < PASSOS / 4) {
        falha("a referência andou pouco");
    }
    if (a->gv[0] + a->gv[1] != 0 || a->seg[0] != 0) {
        falha("a referência usou a chave");
    }
    if ((x = difere(a, b)) != 0) {
        printf("  (passo %u)\n", x - 1);
        falha("B: com a chave, a lista, o gs ou os alvos diferentes da referência");
    }
    if (b->gv[0] < 100 || b->gv[1] < 1000 || b->seg[1] < 1000) {
        falha("B: o decodificador ou o desenho seguido pouco usados");
    }
    if ((x = difere(a, c)) != 0) {
        printf("  (passo %u)\n", x - 1);
        falha("C: com a conferência, diferente da referência");
    }
    if (c->gv[3] < 1000 || c->seg[3] < 1000 || c->gv[5] != 0 || c->seg[4] != 0) {
        falha("C: a conferência pouco usada ou com divergências");
    }
    if (c->gv[4] == 0) {
        falha("C: nenhum GIFtag ficou fora da comparação (o retângulo na textura e o quadro sem imagem não apareceram)");
    }
    if ((x = difere(a, d)) != 0 || d->gv[7] == 0) {
        falha("D: o decodificador estragado com a conferência: a imagem mudou ou a divergência não foi vista");
    }
    if ((x = difere(a, e)) != 0 || e->seg[6] == 0) {
        falha("E: o desenho seguido estragado com a conferência: a imagem mudou ou a divergência não foi vista");
    }
    if (difere(a, f) == 0) {
        falha("F: o decodificador estragado sem a conferência e as digestões iguais (a comparação não vê)");
    }
    if (difere(a, g) == 0) {
        falha("G: o desenho seguido estragado e as digestões iguais (a comparação não vê)");
    }
    if (difere(a, h) != 0) {
        falha("H: o diagnóstico mudou a lista, o gs ou os alvos");
    }
    if (h->diag[3] != h->diag[1] - h->diag[2] || h->diag[3] == 0) {
        falha("H: os motivos de não armar não somam os que chegaram ao fim e não armaram");
    }
    if (h->diag[6] != h->diag[4] + h->diag[5] + h->seg[1] || h->diag[5] == 0) {
        falha("H: os triângulos não somam desarmados, motivos de não seguir e seguidos");
    }
    if (b->gv[12] < 1000) {
        falha("B: o laço do A+D pouco usado");
    }
    if (c->gv[12] != 0) {
        falha("C: o laço do A+D usado na conferência (lá o A+D vai pelo caminho de sempre)");
    }
    if (sFalhas == 0) {
        printf("tudo certo\n");
    }
    return sFalhas != 0;
}
