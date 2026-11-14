/*
 * (BT3_PALETA_RAPIDA) O teste no host do retângulo na memória de textura pelo caminho novo (o sprite_rapido do
 * port/src/gs/gs_core.c, incluído aqui como está) contra o draw_sprite (a referência, a chave em 0).
 *
 *   teste_paleta            o sorteio; sai com 0 só se tudo passou
 *
 * O sorteio: sprites com o estado do GS sorteado (os do brilho e da passada das paletas de propósito, em boa parte): FBW 1 e
 * outros, quadro de 32 bits e outros (os que o caminho novo recusa), profundidade de 32, 24 e 16 bits, teste de alfa com os
 * oito métodos e os quatro modos de falha, teste de profundidade, mistura com os campos sorteados, máscara do quadro,
 * textura de 32, 24 e 8 bits, FST e STQ, os quatro modos do CLAMP, TCC e TFX, recorte que corta e que não corta, vértices
 * fora de ordem e com frações. Com o BT3_ENVIO_ORIGEM, o BT3_ENVIO_IGUAL e a cópia adiada (linhas pendentes sorteadas
 * antes de cada sprite) ligados: os ganchos do vram_rw. Rodadas:
 *   A. sem a chave (a referência);
 *   B. com a chave: depois de cada sprite, a VRAM da área usada, as assinaturas e as marcas de lido (BT3_ENVIO_ORIGEM), os
 *      selos (BT3_ENVIO_IGUAL), os contadores das escritas externas, as linhas pendentes e as materializações da cópia
 *      adiada, os contadores do quadro (sPix) e o do alvo iguais aos da rodada A; e o caminho novo usado e recusado;
 *   C. com a conferência: a VRAM final igual à A (a imagem é a do draw_sprite) e 0 divergências;
 *   D. com a conferência e o caminho novo estragado de propósito na cópia: a VRAM final igual à A e as divergências
 *      contadas.
 * No fim, o tempo dos dois caminhos num sprite do brilho (só informação: o host não é o Xenon).
 * Montado pelo port/x360/tools/teste_paleta.sh, com os mutantes que têm de falhar.
 */
#include "gs_core.c"

void GsVu1_StateKeep(int restore) { (void)restore; }
void GsGpu_PagesMoved(uint32_t delta) { (void)delta; }
int GsDraw_AlvoNasPaginas(uint32_t first, uint32_t last) { (void)first; (void)last; return 0; }

#ifndef PASSOS
#define PASSOS 1500
#endif
#define AREA (64 * 2048) /* as palavras das páginas 0 a 63, onde o sorteio põe quadros, profundidades e texturas */
static uint32_t sBase[1 << 20];
static uint32_t sOrig[4096];
static uint64_t sSig[EO_BLOCOS];
static uint32_t sQuadroBl[EO_BLOCOS];
static uint8_t sLido[EO_BLOCOS];
static EoMemo sMemo[EO_MEMO], sClut[EO_CLUT];
static EiEntrada sTab[EI_TAM];
static uint32_t sBlocosEi[EI_BLOCOS];
static const uint32_t *sAdSrc[AD_LINHAS];
static uint32_t sAdTw[AD_LINHAS];
static uint32_t sSemente;
static int sFalhas;
static Target sAlvo;
static uint64_t sDigA[PASSOS];
static uint32_t sVramA[1 << 20];
static uint32_t sRapidosB, sRecusadosB;

static uint32_t sorteia(void) {
    sSemente = sSemente * 1103515245u + 12345u;
    return sSemente >> 8;
}

static float fsorteia(float lo, float hi) {
    return lo + (hi - lo) * (float)(sorteia() & 0xFFFF) / 65536.0f;
}

static void falha(const char *o_que, uint32_t passo) {
    if (sFalhas < 10) {
        printf("FALHA: %s (passo %u)\n", o_que, (unsigned)passo);
    }
    sFalhas++;
}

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

/* o estado que a chave não pode mudar */
static uint64_t digere(void) {
    uint64_t h = 1469598103934665603ull;
    h = mistura(h, sVram, AREA * 4);
    h = mistura(h, sSig, sizeof(sSig));
    h = mistura(h, sLido, sizeof(sLido));
    h = mistura(h, sBlocosEi, sizeof(sBlocosEi));
    h = mistura(h, &sEo.externas, sizeof(sEo.externas));
    h = mistura(h, &sEi.externas, sizeof(sEi.externas));
    h = mistura(h, &sAd.total, sizeof(sAd.total));
    h = mistura(h, sAd.mat, sizeof(sAd.mat));
    h = mistura(h, sPix, sizeof(sPix));
    h = mistura(h, &sAlvo.drawn, sizeof(sAlvo.drawn));
    return h;
}

static void comeca(int chave, int confere, int estraga) {
    memcpy(sVram, sBase, sizeof(sVram));
    memset(gGsPageGen, 0, sizeof(gGsPageGen));
    memset(&gs, 0, sizeof(gs));
    memset(sPix, 0, sizeof(sPix));
    memset(&sAlvo, 0, sizeof(sAlvo));
    sFrame = 0;
    sGpu = 1;
    sEoLido = 1;
    eo_inicia(&sEo, sSig, sQuadroBl, sLido, sMemo, sClut, 0);
    sEiLido = 1;
    ei_inicia(&sEi, sTab, sBlocosEi, 0);
    sAdLido = 1;
    memset(&sAd, 0, sizeof(sAd));
    memset(sAdSrc, 0, sizeof(sAdSrc));
    sAd.src = sAdSrc;
    sAd.tw = sAdTw;
    sPrLido = 1;
    sPrLiga = chave;
    sPrConfere = confere;
    sPrEstraga = estraga;
    if (confere && sPrCopia == NULL) {
        sPrCopia = (uint32_t *)malloc(sizeof(sVram));
    }
    memset(&sPr, 0, sizeof(sPr));
    sSemente = 7;
}

static const uint64_t kFbmsk[4] = {0, 0xFF000000u, 0x00FFFFFFu, 0x0F0F0F0Fu};

/* um sprite sorteado (o vertex do caso 6 com FBW 1 e a página com envio chama o sprite_memoria) */
static void passo(void) {
    int ctx = (int)(sorteia() & 1), brilho = sorteia() % 3 == 0, k;
    uint32_t fbp = sorteia() % 48, fbw = sorteia() % 5 == 0 ? 1 + sorteia() % 2 : 1, fpsm = sorteia() % 10 == 0 ? 2 : 0;
    uint32_t zbp = 48 + sorteia() % 8, zpsm = sorteia() % 8 == 0 ? 2 : sorteia() & 1, zmsk = sorteia() & 1;
    uint32_t tbp = (sorteia() % 60) * 32 + (sorteia() % 4 == 0 ? sorteia() % 32 : 0), tbw = sorteia() % 4;
    uint32_t tpsm = sorteia() % 8 == 0 ? 0x13 : sorteia() % 4 == 0 ? 0x01 : 0x00, tw = 3 + sorteia() % 5, th = 3 + sorteia() % 5;
    uint32_t cbp = (sorteia() % 60) * 32, tcc = sorteia() & 1, tfx = sorteia() & 3;
    uint64_t prim = 6 | (uint64_t)(sorteia() & 1) << 4 | (uint64_t)(sorteia() & 1) << 6 | (uint64_t)(sorteia() & 1) << 8 | (uint64_t)ctx << 9;
    GsVertex v[2];

    /* linhas pendentes da cópia adiada, nas páginas da área */
    for (k = (int)(sorteia() % 6); k > 0; k--) {
        uint32_t l = sorteia() % (AREA / 32);
        ad_adia(l, &sOrig[(sorteia() % 64) * 32], 8);
    }
    gs.frame[ctx] = fbp | (uint64_t)fbw << 16 | (uint64_t)fpsm << 24 | (sorteia() % 3 == 0 ? kFbmsk[sorteia() & 3] : 0) << 32;
    gs.zbuf[ctx] = zbp | (uint64_t)zpsm << 24 | (uint64_t)zmsk << 32;
    gs.tex0[ctx] = tbp | (uint64_t)tbw << 14 | (uint64_t)tpsm << 20 | (uint64_t)tw << 26 | (uint64_t)th << 30 | (uint64_t)tcc << 34 |
                   (uint64_t)tfx << 35 | (uint64_t)cbp << 37;
    gs.clamp[ctx] = (sorteia() & 3) | (uint64_t)(sorteia() & 3) << 2 | (uint64_t)(sorteia() % 64) << 4 | (uint64_t)(sorteia() % 128) << 14 |
                    (uint64_t)(sorteia() % 64) << 24 | (uint64_t)(sorteia() % 128) << 34;
    gs.test[ctx] = (sorteia() & 1) | (uint64_t)(sorteia() & 7) << 1 | (uint64_t)(sorteia() & 0xFF) << 4 | (uint64_t)(sorteia() & 3) << 12 |
                   (uint64_t)(sorteia() & 1) << 16 | (uint64_t)(sorteia() & 3) << 17;
    gs.alpha[ctx] = (sorteia() & 0xFF) | (uint64_t)(sorteia() & 0xFF) << 32;
    gs.texa = (sorteia() & 0xFF) | (uint64_t)(sorteia() & 1) << 15 | (uint64_t)(sorteia() & 0xFF) << 32;
    {
        uint32_t x0 = sorteia() % 70, y0 = sorteia() % 70;
        gs.scissor[ctx] = x0 | (uint64_t)(x0 + sorteia() % 80) << 16 | (uint64_t)y0 << 32 | (uint64_t)(y0 + sorteia() % 80) << 48;
        if (sorteia() % 3 == 0) {
            gs.scissor[ctx] = (uint64_t)0x3F << 16 | (uint64_t)0x3F << 48;
        }
    }
    for (k = 0; k < 2; k++) {
        v[k].x = fsorteia(-8.0f, 90.0f);
        v[k].y = fsorteia(-8.0f, 90.0f);
        v[k].z = sorteia() * 977u;
        v[k].s = fsorteia(-1.5f, 2.5f);
        v[k].t = fsorteia(-1.5f, 2.5f);
        v[k].q = sorteia() % 8 == 0 ? 0.0f : fsorteia(0.25f, 2.0f);
        v[k].u = (int)(sorteia() % 4096);
        v[k].v = (int)(sorteia() % 4096);
        v[k].r = (uint8_t)sorteia(); v[k].g = (uint8_t)sorteia(); v[k].b = (uint8_t)sorteia(); v[k].a = (uint8_t)sorteia();
    }
    if (brilho) { /* uma passada do brilho (GfxPost_DrawGlow) ou das paletas (ObjDraw_AddClutPass), como o jogo as manda */
        int clut = sorteia() & 1;
        gs.frame[ctx] = fbp | (uint64_t)1 << 16 | (clut && (sorteia() & 1) ? (uint64_t)0xFF000000u << 32 : 0);
        gs.zbuf[ctx] = 56 | (uint64_t)1 << 24 | (uint64_t)1 << 32;
        gs.scissor[ctx] = (uint64_t)0x3F << 16 | (uint64_t)0x3F << 48;
        gs.test[ctx] = 0x30000;
        gs.alpha[ctx] = sorteia() % 3 == 0 ? 0x44 : sorteia() & 1 ? 0x8000000064ull : 0x4000000068ull;
        gs.clamp[ctx] = 2 | 2 << 2 | (uint64_t)0x3F << 14 | (uint64_t)0x3F << 34;
        gs.tex0[ctx] = (fbp + 2) * 32 | (uint64_t)1 << 14 | (uint64_t)6 << 26 | (uint64_t)6 << 30;
        prim = clut ? 0x46 : 0x156 | (uint64_t)ctx << 9;
        v[0].x = 0.0f; v[0].y = 0.0f; v[1].x = 64.0f; v[1].y = 64.0f;
        v[0].u = (int)(sorteia() & 0x10); v[0].v = v[0].u; v[1].u = v[0].u + 0x400; v[1].v = v[0].v + 0x400;
        if (sorteia() & 1) {
            GsVertex t = v[0];
            v[0] = v[1];
            v[1] = t;
        }
    }
    gs.prim = prim;
    sprite_memoria(&sAlvo, ctx, &v[0], &v[1]);
    sFrame += sorteia() % 4 == 0;
}

static void rodada(int chave, int confere, int estraga, const char *nome) {
    uint32_t k;
    comeca(chave, confere, estraga);
    for (k = 0; k < PASSOS; k++) {
        passo();
        if (!confere) {
            uint64_t d = digere();
            if (!chave) {
                sDigA[k] = d;
            } else if (d != sDigA[k]) {
                falha("a VRAM, o estado dos blocos ou os contadores diferentes dos da referência", k);
            }
        }
    }
    AD_TUDO(AD_FIM);
    if (!chave) {
        memcpy(sVramA, sVram, sizeof(sVram));
    } else if (memcmp(sVramA, sVram, sizeof(sVram)) != 0) {
        falha("a VRAM final diferente da referência", PASSOS);
    }
    printf("%s: pelo caminho novo %u, pelo draw_sprite %u, pixels %llu; conferidos %u, com diferença %u (%u palavras)\n", nome,
           (unsigned)sPr.rapidos, (unsigned)sPr.recusados, (unsigned long long)sPr.pixels, (unsigned)sPr.conferidos,
           (unsigned)sPr.divergentes, (unsigned)sPr.palavras);
}

/* o tempo de n sprites do brilho por um caminho (0: draw_sprite, 1: o novo) */
static double tempo(int novo, int n) {
    struct timespec a, b;
    GsVertex v[2];
    int k;
    comeca(novo, 0, 0);
    gs.frame[0] = 10 | (uint64_t)1 << 16;
    gs.zbuf[0] = 56 | (uint64_t)1 << 24 | (uint64_t)1 << 32;
    gs.scissor[0] = (uint64_t)0x3F << 16 | (uint64_t)0x3F << 48;
    gs.test[0] = 0x30000;
    gs.alpha[0] = 0x8000000064ull;
    gs.clamp[0] = 2 | 2 << 2 | (uint64_t)0x3F << 14 | (uint64_t)0x3F << 34;
    gs.tex0[0] = 20 * 32 | (uint64_t)1 << 14 | (uint64_t)6 << 26 | (uint64_t)6 << 30;
    gs.prim = 0x156;
    memset(v, 0, sizeof(v));
    v[1].x = 64.0f; v[1].y = 64.0f; v[1].u = 0x400; v[1].v = 0x400; v[1].r = v[1].g = v[1].b = v[1].a = 0x80;
    clock_gettime(CLOCK_MONOTONIC, &a);
    for (k = 0; k < n; k++) {
        sprite_memoria(&sAlvo, 0, &v[0], &v[1]);
    }
    clock_gettime(CLOCK_MONOTONIC, &b);
    return ((double)(b.tv_sec - a.tv_sec) * 1e9 + (double)(b.tv_nsec - a.tv_nsec)) / n;
}

int main(void) {
    uint32_t i;
    double t0, t1;
    tables_init();
    sSemente = 1;
    for (i = 0; i < (1u << 20); i++) {
        sBase[i] = sorteia() * 2654435761u ^ sorteia();
    }
    for (i = 0; i < 4096; i++) {
        sOrig[i] = sorteia() * 40503u ^ sorteia();
    }
    rodada(0, 0, 0, "A, sem a chave");
    if (sAd.mat[AD_VRAMRW] == 0) {
        falha("nenhuma linha pendente materializada pelo vram_rw: a cópia adiada não foi exercitada", PASSOS);
    }
    rodada(1, 0, 0, "B, com a chave");
    sRapidosB = sPr.rapidos;
    sRecusadosB = sPr.recusados;
    if (sRapidosB < PASSOS / 3 || sRecusadosB == 0) {
        falha("o sorteio não exercitou o caminho novo e a recusa", PASSOS);
    }
    rodada(1, 1, 0, "C, com a conferência");
    if (sPr.conferidos == 0 || sPr.divergentes != 0) {
        falha("a conferência não conferiu ou contou divergência no caminho certo", PASSOS);
    }
    rodada(1, 1, 1, "D, com a conferência e o caminho novo estragado na cópia");
    if (sPr.divergentes == 0) {
        falha("a conferência não viu o caminho novo estragado", PASSOS);
    }
    /* o diagnóstico roda (a saída não se compara) */
    comeca(0, 0, 0);
    sPdLiga = 1;
    for (i = 0; i < 40; i++) {
        passo();
        if (i % 4 == 3) {
            pd_fim();
            sFrame++;
        }
    }
    sPdLiga = 0;
    t0 = tempo(0, 300);
    t1 = tempo(1, 300);
    printf("tempo de um sprite do brilho (64x64 com textura e mistura) no host: draw_sprite %.0f us, caminho novo %.0f us (%.1fx)\n",
           t0 / 1000.0, t1 / 1000.0, t1 > 0 ? t0 / t1 : 0.0);
    if (sFalhas != 0) {
        printf("%d falhas\n", sFalhas);
        return 1;
    }
    printf("tudo certo\n");
    return 0;
}
