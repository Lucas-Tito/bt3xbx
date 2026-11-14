/*
 * (BT3_SOMA_MEMO) O teste no host da soma lembrada dentro do trabalho (port/x360/include/envio_origem.h e o gs_core.c,
 * incluído aqui como está), contra a soma feita a cada pedaço (a chave em 0).
 *
 *   teste_soma_memo            o sorteio; sai com 0 só se tudo passou
 *
 * O sorteio imita o Tag Team: em cada trabalho, quatro vistas reenviam as mesmas texturas (os mesmos ponteiros da memória
 * do jogo, em pedaços do mesmo tamanho, e também em pedaços de outro tamanho do mesmo ponteiro) para destinos que as vistas
 * revezam, com pedidos de hash de página e de paleta entre elas; pacotes de um XGKICK (fora da memória do jogo) num buffer
 * só, com outros bytes a cada vez; e, entre dois trabalhos, o jogo reescreve parte das texturas no mesmo lugar. Com o
 * BT3_ENVIO_ORIGEM ligado, e a cópia adiada desligada e ligada. Rodadas com a mesma sequência:
 *   A. sem a chave (a referência);
 *   B. com a chave: a VRAM, as assinaturas dos blocos e os hashes de página e de paleta iguais aos da A depois de cada
 *      passo; e a memória usada (acertos acima de um quarto das somas pedidas da memória do jogo);
 *   C. com a conferência: tudo igual à A e 0 divergências;
 *   D. com a conferência e o jogo reescrevendo uma textura dentro do trabalho (o que a regra do PS2 não deixa): tudo igual
 *      à A e as divergências contadas.
 * Montado pelo port/x360/tools/teste_soma_memo.sh, com os mutantes que têm de falhar.
 */
#include "gs_core.c"

void GsVu1_StateKeep(int restore) { (void)restore; }
void GsGpu_PagesMoved(uint32_t delta) { (void)delta; }
int GsDraw_AlvoNasPaginas(uint32_t first, uint32_t last) { (void)first; (void)last; return 0; }

#ifndef TRABALHOS
#define TRABALHOS 300
#endif
#define NTEX 6
#define TEX_BYTES (64 * 32 * 4) /* uma página de 32 bits */
static uint32_t sBase[1 << 20];
static uint32_t sTex32[NTEX][TEX_BYTES / 4], sTexBase[NTEX][TEX_BYTES / 4]; /* a memória do jogo: as texturas */
static uint32_t sKick32[TEX_BYTES / 4];                                     /* o buffer do XGKICK */
static uint64_t sSig[EO_BLOCOS];
static uint32_t sQuadroBl[EO_BLOCOS];
static uint8_t sLido[EO_BLOCOS];
static EoMemo sMemo[EO_MEMO], sClut[EO_CLUT];
static EoSomaMemo sVagas[EO_SOMA_MEMO];
static const uint32_t *sAdSrc[AD_LINHAS];
static uint32_t sAdTw[AD_LINHAS];
static uint32_t sSemente;
static int sFalhas;
#define PASSOS_MAX (TRABALHOS * 64)
static uint64_t sDigA[PASSOS_MAX];
static uint32_t sPassos;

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

/* um envio de página inteira (64 x 32 em 32 bits) em pedaços de `pedaco` bytes, da origem o; jogo: a memória do jogo */
static void envia(uint32_t dbp, const uint8_t *o, uint32_t pedaco, int jogo) {
    uint32_t feito = 0;
    gs.bitbltbuf = (uint64_t)dbp << 32 | (uint64_t)1 << 48;
    gs.trxpos = 0;
    gs.trxreg = (uint64_t)64 | (uint64_t)32 << 32;
    gs.trxdir = 0;
    transfer_begin();
    while (feito < TEX_BYTES) {
        uint32_t n = TEX_BYTES - feito < pedaco ? TEX_BYTES - feito : pedaco;
        if (jogo) {
            AD_ORIGEM_JOGO();
        }
        transfer_data(o + feito, n);
        AD_ORIGEM_FIM();
        feito += n;
    }
}

static void passo_digere(int chave, uint32_t pg) {
    uint64_t h = 3;
    uint32_t v = Gs_PageHash(pg), c;
    uint64_t sig;
    h = mistura(h, &v, 4);
    if (Gs_EoClut(pg * 32, 0x00, 16, &sig, &c)) { /* (a paleta pela memória, ou nada) */
        h = mistura(h, &c, 4);
    }
    h = mistura(h, &sig, 8);
    h = mistura(h, sSig, sizeof(sSig));
    if (sPassos < PASSOS_MAX) {
        if (!chave) {
            sDigA[sPassos] = h;
        } else if (sDigA[sPassos] != h) {
            falha("o hash de página ou de paleta, ou as assinaturas dos blocos, saíram diferentes da referência", sPassos);
        }
    }
    sPassos++;
}

static void rodada(int chave, int confere, int adiada, int dentro, const char *nome) {
    uint32_t t, v, k;
    static const uint32_t dests[3] = {0x1000, 0x1020, 0x1040};
    memcpy(sVram, sBase, sizeof(sVram));
    memcpy(sTex32, sTexBase, sizeof(sTex32));
    memset(gGsPageGen, 0, sizeof(gGsPageGen));
    memset(&gs, 0, sizeof(gs));
    sFrame = 0;
    sGpu = 1;
    sEnvioRapido = 1;
    sEoLido = 1;
    eo_inicia(&sEo, sSig, sQuadroBl, sLido, sMemo, sClut, 0);
    sEiLido = 1;
    sAdLido = 1;
    memset(&sAd, 0, sizeof(sAd));
    memset(sAdSrc, 0, sizeof(sAdSrc));
    if (adiada) {
        sAd.src = sAdSrc;
        sAd.tw = sAdTw;
    }
    memset(&sEoSm, 0, sizeof(sEoSm));
    memset(sVagas, 0, sizeof(sVagas));
    if (chave) {
        sEoSm.vagas = sVagas;
        sEoSm.trabalho = 1;
        sEoSm.confere = confere;
    }
    {   /* (a memória do Gs_PageHash da rodada anterior não vale) */
        static uint32_t marca = 0xC0000000u;
        uint32_t pg;
        for (pg = 0; pg < 512; pg++) {
            gGsPageGen[pg] = marca++;
            (void)Gs_PageHash(pg);
        }
        memset(gGsPageGen, 0, sizeof(gGsPageGen));
    }
    sSemente = 9;
    sPassos = 0;
    for (t = 0; t < TRABALHOS; t++) {
        for (v = 0; v < 4; v++) { /* as vistas */
            uint32_t n = 2 + sorteia() % 3;
            for (k = 0; k < n; k++) {
                uint32_t tex = sorteia() % NTEX, d = dests[sorteia() % 3], pedaco = sorteia() % 5 == 0 ? 1024 : 2048;
                envia(d, (const uint8_t *)sTex32[tex], pedaco, 1);
                if (dentro && sorteia() % 7 == 0) { /* (D) o jogo mexe na textura antes do fim do trabalho */
                    sTex32[tex][sorteia() % (TEX_BYTES / 4)] ^= 0x00010001u;
                }
                passo_digere(chave, d / 32);
            }
            if (sorteia() % 2 == 0) { /* um XGKICK com outros bytes no mesmo buffer */
                uint32_t i, d = dests[sorteia() % 3];
                for (i = 0; i < TEX_BYTES / 4; i++) {
                    sKick32[i] = sorteia() * 2654435761u;
                }
                envia(d, (const uint8_t *)sKick32, 2048, 0);
                passo_digere(chave, d / 32);
            }
        }
        gs_trabalho_fim();
        sFrame++;
        for (k = 0; k < 2; k++) { /* o jogo, solto, reescreve parte de uma textura no mesmo lugar */
            uint32_t tex = sorteia() % NTEX, i = sorteia() % (TEX_BYTES / 4);
            sTex32[tex][i] = sorteia() * 2246822519u;
        }
    }
    if (sPassos > PASSOS_MAX) {
        falha("passos demais para a tabela da referência", sPassos);
    }
    printf("%s (a cópia adiada %s): %u passos; somas pedidas da memória do jogo %u, da memória do trabalho %u, vagas sobrescritas "
           "%u, trabalhos %u; conferidas %u, divergências %u; hashes de página pela memória da origem %u\n", nome,
           adiada ? "ligada" : "desligada", (unsigned)sPassos, (unsigned)sEoSm.pedidas, (unsigned)sEoSm.acertos,
           (unsigned)sEoSm.sobrescritas, (unsigned)sEoSm.trabalhos, (unsigned)sEoSm.conferidas, (unsigned)sEoSm.divergencias,
           (unsigned)sEo.pgEvitados);
}

int main(void) {
    uint32_t i;
    int adiada;
    tables_init();
    sSemente = 1;
    for (i = 0; i < (1u << 20); i++) {
        sBase[i] = sorteia() * 2654435761u ^ sorteia();
    }
    for (i = 0; i < sizeof(sTexBase) / 4; i++) {
        ((uint32_t *)sTexBase)[i] = sorteia() * 2246822519u ^ sorteia();
    }
    {   /* o caso direto: dois ponteiros da mesma vaga e o mesmo ponteiro em dois tamanhos, no mesmo trabalho */
        const uint8_t *p1 = (const uint8_t *)sBase, *p2 = NULL; /* (4 MB de candidatos: a vaga se repete com certeza) */
        uint32_t k;
        for (k = 16; k < sizeof(sBase) - 4096; k += 16) {
            if (eo_sm_vaga((const uint8_t *)sBase + k) == eo_sm_vaga(p1)) {
                p2 = (const uint8_t *)sBase + k;
                break;
            }
        }
        memset(&sEoSm, 0, sizeof(sEoSm));
        memset(sVagas, 0, sizeof(sVagas));
        sEoSm.vagas = sVagas;
        sEoSm.trabalho = 1;
        sEoSm.vale = 1;
        if (p2 == NULL) {
            falha("o caso direto não achou dois ponteiros da mesma vaga", 0);
        } else if (eo_soma_pedaco(p1, 2048) != eo_soma(p1, 2048) || eo_soma_pedaco(p2, 2048) != eo_soma(p2, 2048) ||
                   eo_soma_pedaco(p1, 1024) != eo_soma(p1, 1024) || eo_soma_pedaco(p1, 2048) != eo_soma(p1, 2048) ||
                   sEoSm.acertos != 1) {
            falha("o caso direto: a memória deu a soma de outro ponteiro ou de outro tamanho da mesma vaga", 0);
        }
        memset(&sEoSm, 0, sizeof(sEoSm));
    }
    for (adiada = 0; adiada < 2; adiada++) {
        rodada(0, 0, adiada, 0, "A, sem a chave");
        rodada(1, 0, adiada, 0, "B, com a chave");
        if (sEoSm.acertos * 4 < sEoSm.pedidas || sEoSm.trabalhos != TRABALHOS || sEo.pgEvitados == 0) {
            falha("o sorteio não exercitou a chave (poucos acertos, trabalhos que não fecharam ou nenhum hash pela memória)",
                  sPassos);
        }
        rodada(1, 1, adiada, 0, "C, com a conferência");
        if (sEoSm.conferidas == 0 || sEoSm.divergencias != 0) {
            falha("a conferência não conferiu ou contou divergência na memória certa", sPassos);
        }
        rodada(0, 0, adiada, 1, "A', sem a chave, a textura mexida dentro do trabalho");
        rodada(1, 1, adiada, 1, "D, com a conferência e a textura mexida dentro do trabalho");
        if (sEoSm.divergencias == 0) {
            falha("a conferência não viu a textura mexida dentro do trabalho", sPassos);
        }
    }
    if (sFalhas) {
        printf("%d falhas\n", sFalhas);
        return 1;
    }
    printf("tudo certo\n");
    return 0;
}
