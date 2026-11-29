/*
 * (BT3_ENVIO_PIXEL) O teste no host do envio em 24 bits, 8H, 4HL e 4HH pela tabela do PSMCT32 (o envio_pixel do
 * port/src/gs/gs_core.c, incluído aqui como está), contra o laço do vram_rw pixel a pixel (a referência, a chave em 0).
 *
 *   teste_envio_pixel            o sorteio; sai com 0 só se tudo passou
 *
 * O sorteio: envios nos quatro formatos misturados com envios de 32 e de 8 bits (que completam blocos e lhes dão assinatura
 * no BT3_ENVIO_ORIGEM), destinos, larguras de buffer (0 inclusive), retângulos (cantos ímpares, mais largos que o buffer),
 * pedaços de tamanhos sorteados (múltiplos de 16, que no de 24 bits deixam um pixel pela metade), envios abandonados no meio.
 * Com o BT3_ENVIO_ORIGEM e o BT3_ENVIO_IGUAL ligados (os ganchos do vram_rw). Rodadas:
 *   A. sem a chave (a referência);
 *   B. com a chave: depois de cada envio, a VRAM, o gs.tpos, as assinaturas e as marcas de lido dos blocos (BT3_ENVIO_ORIGEM),
 *      os selos dos blocos (BT3_ENVIO_IGUAL), se o contador das escritas externas andou (os dois só comparam por igualdade), o
 *      R do envio e as gerações das páginas iguais às da rodada A; e o caminho novo usado (os pedaços contados);
 *   C. com a chave e a conferência: tudo igual à A e 0 divergências contadas;
 *   D. com a conferência e o caminho novo estragado de propósito na cópia (sEpEstraga): a VRAM igual à A (a imagem é a da
 *      referência) e as divergências contadas (a conferência vê a diferença).
 * Montado pelo port/x360/tools/teste_envio_pixel.sh, com os mutantes que têm de falhar.
 */
#include "gs_core.c"

void GsVu1_StateKeep(int restore) { (void)restore; }
void GsGpu_PagesMoved(uint32_t delta) { (void)delta; }
int GsDraw_AlvoNasPaginas(uint32_t first, uint32_t last) { (void)first; (void)last; return 0; }

#ifndef PASSOS
#define PASSOS 800
#endif
static uint32_t sBase[1 << 20];
static uint8_t sOrig[256 * 1024];
static uint64_t sSig[EO_BLOCOS];
static uint32_t sQuadroBl[EO_BLOCOS];
static uint8_t sLido[EO_BLOCOS];
static EoMemo sMemo[EO_MEMO], sClut[EO_CLUT];
static EiEntrada sTab[EI_TAM];
static uint32_t sBlocosEi[EI_BLOCOS];
static uint32_t sSemente;
static int sFalhas;

/* o que a rodada A deixou depois de cada passo */
static uint64_t sDigA[PASSOS];
static uint32_t sTposA[PASSOS], sExtA[PASSOS];
static uint32_t sVramA[1 << 20];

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

/* o estado que a chave não pode mudar */
static uint64_t digere(void) {
    uint64_t h = 1469598103934665603ull;
    h = mistura(h, sVram, sizeof(sVram));
    h = mistura(h, sSig, sizeof(sSig));
    h = mistura(h, sLido, sizeof(sLido));
    h = mistura(h, sBlocosEi, sizeof(sBlocosEi));
    h = mistura(h, gGsPageGen, sizeof(gGsPageGen));
    h = mistura(h, &sEo.envio, sizeof(sEo.envio));
    h = mistura(h, &gs.tpos, sizeof(gs.tpos));
    return h;
}

static void comeca(int chave, int confere) {
    memcpy(sVram, sBase, sizeof(sVram));
    memset(gGsPageGen, 0, sizeof(gGsPageGen));
    memset(&gs, 0, sizeof(gs));
    sFrame = 0;
    sGpu = 1;
    sEnvioRapido = 1;
    sEoLido = 1;
    eo_inicia(&sEo, sSig, sQuadroBl, sLido, sMemo, sClut, 0);
    sEiLido = 1;
    ei_inicia(&sEi, sTab, sBlocosEi, 0);
    memset(&sEp, 0, sizeof(sEp));
    sEpLido = 1;
    sEpLiga = chave;
    sEpConfere = confere;
    if (confere && sEpCopia == NULL) {
        sEpCopia = (uint32_t *)malloc(sizeof(sVram));
    }
    sSemente = 7;
}

static const uint32_t kPsm[8] = {0x01, 0x1B, 0x24, 0x2C, 0x01, 0x2C, 0x00, 0x13};

/* um envio sorteado, pelo caminho do jogo (o TRXDIR, os pedaços IMAGE) */
static void passo(void) {
    uint32_t psm = kPsm[sorteia() % 8], dbw = sorteia() % 5, dbp = (sorteia() % 8) * 0x100 + (sorteia() % 4) * 32;
    uint32_t tx = sorteia() % 4 == 0 ? (sorteia() % 8) * 8 : sorteia() % 100, ty = sorteia() % 4 == 0 ? (sorteia() % 4) * 8 : sorteia() % 70;
    uint32_t tw = 1 + sorteia() % 70, th = 1 + sorteia() % 40, bits = (uint32_t)Gs_PsmBits(psm);
    uint32_t bytes = ((tw * th * bits + 7) / 8 + 15) & ~15u, feito = 0, o = (sorteia() % 1024) * 16;
    if (sorteia() % 6 == 0) {
        bytes = 16 * (1 + sorteia() % (bytes / 16)); /* abandonado no meio */
    }
    if (sorteia() % 8 == 0) {
        bytes += 16 * (1 + sorteia() % 4); /* mais do que o retângulo pede */
    }
    if (o + bytes > sizeof(sOrig)) {
        o = 0;
    }
    gs.bitbltbuf = (uint64_t)dbp << 32 | (uint64_t)dbw << 48 | (uint64_t)psm << 56;
    gs.trxpos = (uint64_t)tx << 32 | (uint64_t)ty << 48;
    gs.trxreg = (uint64_t)tw | (uint64_t)th << 32;
    gs.trxdir = 0;
    transfer_begin();
    while (feito < bytes) {
        uint32_t n = bytes - feito, k = 16 * (1 + sorteia() % 40);
        n = n > k ? k : n;
        transfer_data(sOrig + o + feito, n);
        feito += n;
    }
    sFrame += sorteia() % 3 == 0;
}

static void rodada(int chave, int confere, const char *nome) {
    uint32_t k, ext, eoAntes, eiAntes;
    comeca(chave, confere);
    for (k = 0; k < PASSOS; k++) {
        eoAntes = sEo.externas;
        eiAntes = sEi.externas;
        passo();
        ext = (sEo.externas != eoAntes ? 1u : 0u) | (sEi.externas != eiAntes ? 2u : 0u);
        if (!chave) {
            sDigA[k] = digere();
            sTposA[k] = gs.tpos;
            sExtA[k] = ext;
        } else {
            if (sTposA[k] != gs.tpos) {
                falha("o gs.tpos diferente do da referência", k);
            }
            if (sExtA[k] != ext) {
                falha("as escritas externas andaram diferente da referência", k);
            }
            if (sDigA[k] != digere()) {
                falha("a VRAM ou o estado dos blocos diferente do da referência", k);
            }
        }
    }
    if (!chave) {
        memcpy(sVramA, sVram, sizeof(sVram));
    } else if (memcmp(sVramA, sVram, sizeof(sVram)) != 0) {
        falha("a VRAM final diferente da referência", PASSOS);
    }
    printf("%s: pedaços pelo caminho novo 24 bits %u, 8H %u, 4HL %u, 4HH %u (%u pixels); outros pelo vram_rw %u; conferidos %u, "
           "com diferença %u (%u palavras)\n", nome, (unsigned)sEp.pedacos[0], (unsigned)sEp.pedacos[1], (unsigned)sEp.pedacos[2],
           (unsigned)sEp.pedacos[3], (unsigned)(sEp.pixels[0] + sEp.pixels[1] + sEp.pixels[2] + sEp.pixels[3]),
           (unsigned)sEp.pedacos[4], (unsigned)sEp.conferidos, (unsigned)sEp.divergentes, (unsigned)sEp.palavras);
}

int main(void) {
    uint32_t i, k;
    tables_init();
    sSemente = 1;
    for (i = 0; i < (1u << 20); i++) {
        sBase[i] = sorteia() * 2654435761u ^ sorteia();
    }
    for (i = 0; i < sizeof(sOrig); i++) {
        sOrig[i] = (uint8_t)(sorteia() >> 3);
    }
    rodada(0, 0, "A, sem a chave");
    rodada(1, 0, "B, com a chave");
    for (k = 0; k < 4; k++) {
        if (sEp.pedacos[k] == 0) {
            falha("um formato nunca passou pelo caminho novo: o sorteio não o exercitou", PASSOS);
        }
    }
    if (sEo.blCompletos == 0) {
        falha("nenhum bloco completo com assinatura: os ganchos não foram exercitados", PASSOS);
    }
    rodada(1, 1, "C, com a conferência");
    if (sEp.conferidos == 0 || sEp.divergentes != 0) {
        falha("a conferência não conferiu ou contou divergência no caminho certo", PASSOS);
    }
    sEpEstraga = 1;
    rodada(1, 1, "D, com a conferência e o caminho novo estragado na cópia");
    sEpEstraga = 0;
    if (sEp.divergentes == 0 || sEp.divergentes != sEp.conferidos) {
        falha("a conferência não viu o caminho novo estragado", PASSOS);
    }
    if (sFalhas) {
        printf("%d falhas\n", sFalhas);
        return 1;
    }
    printf("tudo certo\n");
    return 0;
}
