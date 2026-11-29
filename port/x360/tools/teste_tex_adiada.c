/*
 * (BT3_TEX_ADIADA) O teste no host da cópia adiada dos envios de textura (port/x360/include/tex_adiada.h e o gs_core.c,
 * incluído aqui como está), contra o caminho normal (a chave em 0: a cópia na hora).
 *
 *   teste_tex_adiada            o sorteio; sai com 0 só se tudo passou
 *
 * O sorteio mistura, numa VRAM pequena de destinos (para os envios se sobreporem):
 *   - envios pelo caminho do jogo (sAd.origem 1, como o DIRECT do vif): de 32 bits em faixas (o que se adia), de 32 bits
 *     desalinhados e de 16, 8 e 4 bits (as escritas parciais), em 24 bits, 8H, 4HL e 4HH (o envio por pixel), em pedaços
 *     sorteados, com retângulos que se sobrepõem e destinos que começam no meio de uma página;
 *   - envios de outra origem (sAd.origem 0, como o XGKICK da VU1, num buffer que o teste reescreve logo depois);
 *   - escritas externas (o vram_rw de escrita, em todos os formatos);
 *   - leitores: o Gs_VramRead de pixels soltos, o Gs_PageHash (com e sem a memória do BT3_ENVIO_ORIGEM), o Gs_TexDecode de
 *     texturas de 32, 16, 8 e 4 bits, o Gs_TexOrigem, o Gs_BlockPtr com os 256 bytes do bloco;
 *   - o fim do trabalho (gs_trabalho_fim) seguido da reescrita de parte da origem pelo jogo (a memória volta a ser dele);
 *   - o StateKeep e o StateBack.
 * Rodadas com a mesma sequência:
 *   A. sem a chave (a referência);
 *   B. com a chave: o resultado de cada leitor e a VRAM depois de cada fim de trabalho iguais aos da A; e a chave usada
 *      (linhas adiadas, trocadas antes de escritas, soltas e materializadas por leitor);
 *   C. com a conferência (o veneno na VRAM no lugar de cada linha adiada): tudo igual à A e 0 divergências;
 *   D. com a conferência e a origem reescrita pelo jogo antes do fim do trabalho (o que a regra do PS2 não deixa): tudo
 *      igual à A (vale a linha do caminho normal) e as divergências contadas.
 * Montado pelo port/x360/tools/teste_tex_adiada.sh, com os mutantes que têm de falhar.
 */
#include "gs_core.c"

void GsVu1_StateKeep(int restore) { (void)restore; }
void GsGpu_PagesMoved(uint32_t delta) { (void)delta; }
int GsDraw_AlvoNasPaginas(uint32_t first, uint32_t last) { (void)first; (void)last; return 0; }

#ifndef PASSOS
#define PASSOS 6000
#endif
static uint32_t sBase[1 << 20];
#define JOGO_BYTES (512 * 1024)
static uint32_t sJogo32[JOGO_BYTES / 4], sJogoBase[JOGO_BYTES / 4]; /* a memória do jogo citada pelo DMA */
static uint32_t sPilha32[16384];                                    /* o buffer de um XGKICK */
static uint64_t sSig[EO_BLOCOS];
static uint32_t sQuadroBl[EO_BLOCOS];
static uint8_t sLido[EO_BLOCOS];
static EoMemo sMemo[EO_MEMO], sClut[EO_CLUT];
static const uint32_t *sAdSrc[AD_LINHAS];
static uint32_t sAdTw[AD_LINHAS];
static uint32_t *sAdRef;
static uint32_t sSemente;
static int sFalhas;
static uint64_t sDigA[PASSOS];
static uint32_t sTexPx[128 * 128];
static uint32_t *sUltOrig, sUltPalavras;
static uint32_t sUltLeitor; /* o último leitor sorteado (o diagnóstico de uma falha) */ /* a origem do último envio do jogo (a rodada D a reescreve) */

static uint32_t sorteia(void) {
    sSemente = sSemente * 1103515245u + 12345u;
    return sSemente >> 8;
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

static void comeca(int chave, int confere, int origemEo) {
    memcpy(sVram, sBase, sizeof(sVram));
    memcpy(sJogo32, sJogoBase, sizeof(sJogo32));
    memset(gGsPageGen, 0, sizeof(gGsPageGen));
    memset(&gs, 0, sizeof(gs));
    sKept.valid = 0;
    sMoved = 0; /* (o deslocamento das gerações do StateBack, que se acumula: cada rodada do zero) */
    sFrame = 0;
    sGpu = 1;
    sEnvioRapido = 1;
    sEoLido = 1;
    memset(&sEo, 0, sizeof(sEo));
    if (origemEo) {
        eo_inicia(&sEo, sSig, sQuadroBl, sLido, sMemo, sClut, 0);
    }
    sEiLido = 1;
    sEpLido = 1;
    sEpLiga = 1; /* (o envio por pixel ligado: o envio_pixel também escreve parte das palavras) */
    sEpConfere = 0;
    sAdLido = 1;
    memset(&sAd, 0, sizeof(sAd));
    memset(sAdSrc, 0, sizeof(sAdSrc));
    if (chave) {
        sAd.tw = sAdTw;
        sAd.src = sAdSrc;
        if (confere) {
            if (sAdRef == NULL) {
                sAdRef = (uint32_t *)malloc(sizeof(sVram));
            }
            sAd.ref = sAdRef;
            sAd.confere = 1;
        }
    }
    {   /* (a memória do Gs_PageHash da rodada anterior não vale: uma geração que o teste nunca usa) */
        uint32_t pg;
        static uint32_t marca = 0xC0000000u;
        for (pg = 0; pg < 512; pg++) {
            gGsPageGen[pg] = marca++;
        }
        for (pg = 0; pg < 512; pg++) {
            (void)Gs_PageHash(pg);
        }
        memset(gGsPageGen, 0, sizeof(gGsPageGen));
    }
    sSemente = 5;
    sUltOrig = NULL;
}

static const uint32_t kDest[6] = {0x1000, 0x1010, 0x1040, 0x1100, 0x1120, 0x2000}; /* (em blocos: páginas inteiras e meias) */

/* um envio: psm, destino, retângulo, a origem (o jogo ou a pilha) */
static void envia(int jogo) {
    static const uint32_t psms[10] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x13, 0x14, 0x01, 0x2C};
    uint32_t psm = psms[sorteia() % 10], dbp = kDest[sorteia() % 6], dbw = 1 + sorteia() % 4;
    int alinhado;
    if (!jogo && sorteia() % 2 == 0) {
        psm = 0x00; /* (a pilha em faixas por cima das linhas pendentes do jogo: a pendência tem de ser solta) */
    }
    alinhado = psm == 0x00 && sorteia() % 4 != 0;
    uint32_t tx = alinhado ? (sorteia() % 12) * 8 : sorteia() % 90, ty = alinhado ? (sorteia() % 8) * 4 : sorteia() % 60;
    uint32_t tw = alinhado ? 8 * (1 + sorteia() % 12) : 1 + sorteia() % 70, th = alinhado ? 4 * (1 + sorteia() % 12) : 1 + sorteia() % 40;
    uint32_t bits = (uint32_t)Gs_PsmBits(psm), bytes = ((tw * th * bits + 7) / 8 + 15) & ~15u, feito = 0;
    const uint8_t *orig;
    if (jogo && sorteia() % 4 == 0) { /* uma página inteira, de uma de quatro origens: o mesmo conteúdo volta (a memória do
                                         hash pela origem acerta) */
        static const uint32_t pags[4] = {0x1000, 0x1040, 0x1100, 0x2000};
        psm = 0x00;
        dbp = pags[sorteia() % 4];
        dbw = 1;
        tx = ty = 0;
        tw = 64;
        th = 32;
        bits = 32;
        bytes = 8192;
    }
    if (jogo) {
        uint32_t o = bytes == 8192 && tw == 64 && th == 32 && tx == 0 ? (sorteia() % 4) * 8192 : (sorteia() % 4096) * 16;
        if (o + bytes > JOGO_BYTES) {
            o = 0;
        }
        orig = (const uint8_t *)sJogo32 + o;
        sUltOrig = sJogo32 + o / 4;
        sUltPalavras = bytes / 4;
    } else {
        uint32_t k;
        if (bytes > sizeof(sPilha32)) {
            bytes = sizeof(sPilha32);
        }
        for (k = 0; k < bytes / 4; k++) {
            sPilha32[k] = sorteia() * 2654435761u;
        }
        orig = (const uint8_t *)sPilha32;
    }
    if (sorteia() % 8 == 0) {
        bytes = 16 * (1 + sorteia() % (bytes / 16)); /* abandonado no meio */
    }
    gs.bitbltbuf = (uint64_t)dbp << 32 | (uint64_t)dbw << 48 | (uint64_t)psm << 56;
    gs.trxpos = (uint64_t)tx << 32 | (uint64_t)ty << 48;
    gs.trxreg = (uint64_t)tw | (uint64_t)th << 32;
    gs.trxdir = 0;
    transfer_begin();
    while (feito < bytes) {
        uint32_t n = bytes - feito, k = 16 * (1 + sorteia() % 200);
        n = n > k ? k : n;
        if (jogo) {
            AD_ORIGEM_JOGO();
        }
        transfer_data(orig + feito, n);
        AD_ORIGEM_FIM();
        feito += n;
    }
    if (!jogo) { /* (a pilha do XGKICK é reescrita logo depois) */
        memset(sPilha32, 0x5A, sizeof(sPilha32));
    }
}

static uint64_t le(void) {
    static const uint32_t fmts[6] = {0x00, 0x02, 0x13, 0x14, 0x1B, 0x01};
    uint64_t h = 7;
    uint32_t k = sorteia() % 6, dbp = kDest[sorteia() % 6], bw = 1 + sorteia() % 4;
    sUltLeitor = k;
    switch (k) {
    case 0: { /* pixels soltos */
        uint32_t i, v;
        for (i = 0; i < 8; i++) {
            v = Gs_VramRead(dbp, bw, fmts[sorteia() % 6], sorteia() % 128, sorteia() % 64);
            h = mistura(h, &v, 4);
        }
        break;
    }
    case 1: { /* o hash de página (com o BT3_ENVIO_ORIGEM, pela memória quando der) */
        uint32_t pg = (dbp >> 5) + sorteia() % 4, v;
        gGsPageGen[pg & 511]++; /* (pedido de novo) */
        v = Gs_PageHash(pg);
        h = mistura(h, &v, 4);
        break;
    }
    case 2: { /* a decodificação de uma textura */
        static const uint32_t tps[4] = {0x00, 0x02, 0x13, 0x14};
        uint32_t psm = tps[sorteia() % 4], tw = 8u << (sorteia() % 4), th = 8u << (sorteia() % 4);
        memset(sTexPx, 0, sizeof(sTexPx));
        (void)Gs_TexDecode(sTexPx, dbp + (sorteia() % 3) * 8, bw, psm, tw, th, 0x2000, 0x00);
        h = mistura(h, sTexPx, tw * th * 4);
        break;
    }
    case 3: { /* a chave pela origem do cache de texturas */
        uint64_t v = Gs_TexOrigem(dbp, bw, sorteia() % 2 ? 0x00 : 0x13, 64, 64, 0x2000, 0x00, 256);
        h = mistura(h, &v, 8);
        break;
    }
    default: { /* o bloco pelo ponteiro */
        const uint8_t *b = Gs_BlockPtr(dbp, bw, sorteia() % 3 == 0 ? 0x13 : 0x00, sorteia() % 128, sorteia() % 64);
        h = mistura(h, b, 256);
        break;
    }
    }
    return h;
}

static void escreve_externo(void) {
    static const uint32_t fmts[6] = {0x00, 0x02, 0x13, 0x14, 0x1B, 0x2C};
    uint32_t i, dbp = kDest[sorteia() % 6], bw = 1 + sorteia() % 4, psm = fmts[sorteia() % 6];
    for (i = 0; i < 6; i++) {
        vram_rw(dbp, bw, psm, sorteia() % 128, sorteia() % 64, 1, sorteia() * 2654435761u);
    }
}

static void rodada(int chave, int confere, int dentro, int origemEo, const char *nome) {
    uint32_t k;
    comeca(chave, confere, origemEo);
    for (k = 0; k < PASSOS; k++) {
        uint32_t o = sorteia() % 100;
        uint64_t h = (uint64_t)k * 0x9E3779B97F4A7C15ull;
        if (o < 40) {
            envia(1);
        } else if (o < 47) {
            envia(0);
        } else if (o < 52) {
            escreve_externo();
        } else if (o < 85) {
            h = le();
        } else if (o < 95) { /* o fim do trabalho; o jogo, solto, reescreve parte da origem */
            uint32_t a = sorteia() % (JOGO_BYTES / 4 - 256), n;
            gs_trabalho_fim();
            for (n = 0; n < 256; n++) {
                sJogo32[a + n] = sorteia() * 2246822519u;
            }
            sFrame++;
            h = mistura(h, sVram, sizeof(sVram));
        } else if (o < 98) {
            Gs_StateKeep();
        } else {
            Gs_StateBack();
        }
        if (dentro && o >= 40 && o < 47 && sUltOrig != NULL) { /* (D) o jogo reescreve a origem do último envio dele antes
                                                                    do fim do trabalho */
            uint32_t n;
            for (n = 0; n < sUltPalavras; n++) {
                sUltOrig[n] ^= 0x01010101u;
            }
        }
        if (!chave) {
            sDigA[k] = h;
        } else if (sDigA[k] != h) {
            char m[160];
            snprintf(m, sizeof(m), "um leitor viu outra coisa, ou a VRAM no fim do trabalho saiu diferente da referência (operação "
                     "%u, leitor %u)", (unsigned)o, (unsigned)sUltLeitor);
            falha(m, k);
        }
    }
    gs_trabalho_fim();
    printf("%s (o hash pela origem %s): linhas adiadas %u, trocadas antes de escritas %u, soltas %u, esquecidas %u; "
           "materializadas pelo vram_rw %u, bloco %u, hash %u, decodificação %u, origem %u, escrita parcial %u, envio por pixel %u, "
           "fim %u, estado %u; conferidas %u, divergências %u; hashes de página pela memória da origem %u\n", nome, origemEo ? "ligado" : "desligado", (unsigned)sAd.adiadas,
           (unsigned)sAd.superadas, (unsigned)sAd.soltas, (unsigned)sAd.esquecidas, (unsigned)sAd.mat[AD_VRAMRW],
           (unsigned)sAd.mat[AD_BLOCO], (unsigned)sAd.mat[AD_HASH], (unsigned)sAd.mat[AD_DECODE], (unsigned)sAd.mat[AD_ORIGEM],
           (unsigned)sAd.mat[AD_ESCRITA], (unsigned)sAd.mat[AD_PIXEL], (unsigned)sAd.mat[AD_FIM], (unsigned)sAd.mat[AD_ESTADO],
           (unsigned)sAd.conferidas, (unsigned)sAd.divergencias, (unsigned)sEo.pgEvitados);
}

int main(void) {
    uint32_t i;
    int eo;
    tables_init();
    sSemente = 1;
    for (i = 0; i < (1u << 20); i++) {
        sBase[i] = sorteia() * 2654435761u ^ sorteia();
    }
    for (i = 0; i < JOGO_BYTES / 4; i++) {
        sJogoBase[i] = sorteia() * 2246822519u ^ sorteia();
    }
    for (eo = 1; eo >= 0; eo--) {
        uint32_t k, usados = 0;
        rodada(0, 0, 0, eo, "A, sem a chave");
        rodada(1, 0, 0, eo, "B, com a chave");
        if (sAd.adiadas == 0 || sAd.superadas == 0 || sAd.soltas == 0 || sAd.mat[AD_FIM] == 0 || sAd.esquecidas == 0) {
            falha("o sorteio não exercitou a chave (nada adiado, trocado, solto, materializado no fim ou esquecido)", PASSOS);
        }
        for (k = 0; k < AD_N; k++) {
            usados += sAd.mat[k] != 0;
        }
        if (sAd.mat[AD_VRAMRW] == 0 || sAd.mat[AD_BLOCO] == 0 || sAd.mat[AD_DECODE] == 0 || sAd.mat[AD_ESCRITA] == 0 ||
            sAd.mat[AD_ORIGEM] == 0 || sAd.mat[AD_PIXEL] == 0 || (!eo && sAd.mat[AD_HASH] == 0)) {
            falha("algum leitor ou escrita parcial nunca materializou: o sorteio não o exercitou", PASSOS);
        }
        rodada(1, 1, 0, eo, "C, com a conferência");
        if (sAd.conferidas == 0 || sAd.divergencias != 0) {
            falha("a conferência não conferiu ou contou divergência no caminho certo", PASSOS);
        }
        rodada(0, 0, 1, eo, "A', sem a chave, a origem reescrita dentro do trabalho");
        rodada(1, 1, 1, eo, "D, com a conferência e a origem reescrita dentro do trabalho");
        if (sAd.divergencias == 0) {
            falha("a conferência não viu a origem reescrita dentro do trabalho", PASSOS);
        }
    }
    if (sFalhas) {
        printf("%d falhas\n", sFalhas);
        return 1;
    }
    printf("tudo certo\n");
    return 0;
}
