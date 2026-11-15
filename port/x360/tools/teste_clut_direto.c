/*
 * (BT3_CLUT_DIRETO) O teste no host da leitura das cores da paleta direto da VRAM (o Gs_ClutLe do port/src/gs/gs_core.c,
 * incluído aqui como está), contra o laço do clut_hash pelo Gs_VramRead (a referência: o vram_rw cor a cor, com os ganchos
 * dele). Cada tentativa é sorteada por uma semente e feita duas vezes do mesmo estado:
 *   - uma VRAM de conteúdo sorteado e o cbp (inclusive perto do fim dos 4 MB, onde o endereço dá a volta), o formato da paleta
 *     (PSMCT32, PSMCT24, PSMCT16, PSMCT16S), 16 ou 256 cores;
 *   - a cópia adiada (BT3_TEX_ADIADA) com linhas pendentes nos blocos da paleta e nos vizinhos (a VRAM tem o conteúdo velho
 *     nelas: um leitor sem o gancho lê o velho; a referência materializa só as linhas dos pixels que lê);
 *   - com e sem a memória do BT3_ENVIO_ORIGEM (a marca de lido de cada bloco).
 * Compara: as cores (a mesma ordem), a VRAM inteira (as linhas materializadas), as linhas ainda pendentes, as marcas de lido,
 * e que as cores são as da referência. Depois: os formatos que o caminho direto não faz devolvem 0; a chave desligada devolve 0;
 * a conferência acusa uma cor errada e não acusa hashes iguais; o ESTRAGA muda uma cor.
 * Montado pelo port/x360/tools/teste_clut_direto.sh, com os mutantes que têm de falhar. Compilado com o BT3_TESTE_VU1
 * (a ordem das 16 cores do 360).
 */
#include "gs_core.c"

void GsVu1_StateKeep(int restore) { (void)restore; }
void GsGpu_PagesMoved(uint32_t delta) { (void)delta; }
int GsDraw_AlvoNasPaginas(uint32_t first, uint32_t last) { (void)first; (void)last; return 0; }

#ifndef TENTATIVAS
#define TENTATIVAS 800
#endif
static uint32_t sBase[1 << 20];
static uint32_t sOrig[1 << 16];
static uint64_t sSig[EO_BLOCOS];
static uint32_t sQuadroBl[EO_BLOCOS];
static uint8_t sLido[EO_BLOCOS];
static EoMemo sMemo[EO_MEMO], sClut[EO_CLUT];
static const uint32_t *sAdSrc[AD_LINHAS];
static uint32_t sAdTw[AD_LINHAS];
static uint32_t sSemente;
static int sFalhas;
static uint32_t sPeqEo, sPeqAd;

static uint32_t sorteia(void) {
    sSemente = sSemente * 1103515245u + 12345u;
    return sSemente >> 8;
}

static void falha(const char *o_que, uint32_t tentativa) {
    if (sFalhas < 10) {
        printf("FALHA: %s (tentativa %u)\n", o_que, (unsigned)tentativa);
    }
    sFalhas++;
}

typedef struct Par {
    uint32_t cbp, cpsm, count;
    int eo;
} Par;

/* o estado e os parâmetros da tentativa; a mesma semente dá o mesmo estado */
static Par prepara(uint32_t semente) {
    Par p;
    static const uint32_t kPsm[4] = {0x00, 0x01, 0x02, 0x0A};
    uint32_t n, i;
    memcpy(sVram, sBase, sizeof(sVram));
    memset(gGsPageGen, 0, sizeof(gGsPageGen));
    memset(&gs, 0, sizeof(gs));
    sFrame = 0;
    sGpu = 1;
    sEnvioRapido = 1;
    sEoLido = 1;
    sSemente = semente * 2654435761u + 99;
    memset(&sEo, 0, sizeof(sEo));
    memset(sLido, 0, sizeof(sLido));
    p.eo = sorteia() % 2;
    if (p.eo) {
        eo_inicia(&sEo, sSig, sQuadroBl, sLido, sMemo, sClut, 0);
    }
    sEiLido = 1;
    sAdLido = 1;
    memset(&sAd, 0, sizeof(sAd));
    memset(sAdSrc, 0, sizeof(sAdSrc));
    sAd.tw = sAdTw;
    sAd.src = sAdSrc;
    p.cpsm = kPsm[sorteia() % 4];
    p.count = sorteia() % 3 == 0 ? 16 : 256;
    p.cbp = sorteia() % 4 == 0 ? 0x4000 - (sorteia() % 12) : (sorteia() % 0x3FF0);
    if (sorteia() % 2) {
        p.cbp &= ~3u; /* (as paletas do jogo ficam em múltiplos de 4 blocos; as de 16 cores em qualquer bloco) */
    }
    n = sorteia() % 40; /* as linhas pendentes: perto da paleta, e algumas longe */
    for (i = 0; i < n; i++) {
        uint32_t l = (((p.cbp + sorteia() % 12) & 0x3FFF) * 2 + sorteia() % 2) & (AD_LINHAS - 1);
        if (sorteia() % 5 == 0) {
            l = sorteia() % AD_LINHAS;
        }
        ad_adia(l, &sOrig[(sorteia() % (1 << 15)) & ~3u], 8 + sorteia() % 32);
    }
    return p;
}

/* o estado que o caminho direto tem de deixar igual ao da referência */
typedef struct Foto {
    uint8_t lido[EO_BLOCOS];
    uint8_t pend[AD_LINHAS];
    uint8_t pg[512];
    uint32_t total;
} Foto;
static Foto sFotoA, sFotoB;
static uint32_t sVramA[1 << 20], sVramB[1 << 20];

static void fotografa(Foto *f, uint32_t *vram) {
    uint32_t i;
    memcpy(f->lido, sLido, sizeof(sLido));
    for (i = 0; i < AD_LINHAS; i++) {
        f->pend[i] = sAd.src[i] != NULL;
    }
    memcpy(f->pg, sAd.pg, sizeof(sAd.pg));
    f->total = sAd.total;
    memcpy(vram, sVram, sizeof(sVram));
}

/* a referência: o laço do clut_hash */
static void referencia(const Par *p, uint32_t *cor) {
    uint32_t i;
    for (i = 0; i < p->count; i++) {
#if defined(PORT_BIG_ENDIAN) || defined(BT3_TESTE_VU1)
        cor[i] = Gs_VramRead(p->cbp, 1, p->cpsm, p->count == 16 ? i & 7 : i & 15, p->count == 16 ? i >> 3 : i >> 4);
#else
        cor[i] = Gs_VramRead(p->cbp, 1, p->cpsm, i & 15, i >> 4);
#endif
    }
}

int main(void) {
    uint32_t t, i, corA[256], corB[256];
    Par p;
    int conf = 0, r;

    sSemente = 12345;
    for (i = 0; i < (1u << 20); i++) {
        sBase[i] = sorteia() * 2654435761u ^ sorteia();
    }
    for (i = 0; i < (1u << 16); i++) {
        sOrig[i] = sorteia() * 40503u ^ sorteia() << 13;
    }
    sCdLido = 1;
    sCdLiga = 1;
    for (t = 0; t < TENTATIVAS; t++) {
        p = prepara(t);
        referencia(&p, corA);
        fotografa(&sFotoA, sVramA);
        p = prepara(t);
        r = Gs_ClutLe(p.cbp, p.cpsm, p.count, corB, &conf);
        fotografa(&sFotoB, sVramB);
        if (!r) {
            falha("o caminho direto recusou um formato que faz", t);
            continue;
        }
        if (memcmp(corA, corB, p.count * sizeof(uint32_t)) != 0) {
            falha("as cores diferem da referencia", t);
        }
        if (memcmp(&sFotoA, &sFotoB, sizeof(Foto)) != 0 || memcmp(sVramA, sVramB, sizeof(sVramA)) != 0) {
            falha("a VRAM, as linhas pendentes ou as marcas de lido diferem da referencia", t);
        }
        if (conf != 0) {
            falha("a conferencia veio ligada sem pedir", t);
        }
        sPeqEo += p.eo;
        sPeqAd += sAd.total == 0;
    }
    /* os formatos que o caminho direto não faz, e a contagem */
    p = prepara(1);
    if (Gs_ClutLe(p.cbp, 0x13, 256, corB, &conf) || Gs_ClutLe(p.cbp, 0x30, 256, corB, &conf) || Gs_ClutLe(p.cbp, 0x00, 64, corB, &conf)) {
        falha("o caminho direto aceitou um formato ou uma contagem que nao faz", 0);
    }
    /* a chave desligada */
    sCdLiga = 0;
    if (Gs_ClutLe(p.cbp, 0x00, 256, corB, &conf)) {
        falha("o caminho direto leu com a chave desligada", 0);
    }
    sCdLiga = 1;
    /* a conferência: o que ela acusa e o que não */
    sCdConfere = 1;
    p = prepara(2);
    if (!Gs_ClutLe(p.cbp, p.cpsm, p.count, corB, &conf) || !conf) {
        falha("a conferencia pedida nao veio", 0);
    }
    sCdConferidas = sCdDivergencias = 0;
    Gs_ClutConfere(0x1234u, 0x1234u);
    if (sCdConferidas != 1 || sCdDivergencias != 0) {
        falha("a conferencia acusou hashes iguais", 0);
    }
    Gs_ClutConfere(0x1234u, 0x1235u);
    if (sCdConferidas != 1 || sCdDivergencias != 1) {
        falha("a conferencia nao acusou hashes diferentes", 0);
    }
    /* o estraga muda uma cor (e só ele) */
    p = prepara(3);
    sCdEstraga = 0;
    Gs_ClutLe(p.cbp, p.cpsm, p.count, corA, &conf);
    p = prepara(3);
    sCdEstraga = 1;
    Gs_ClutLe(p.cbp, p.cpsm, p.count, corB, &conf);
    sCdEstraga = 0;
    for (i = 0, t = 0; i < p.count; i++) {
        t += corA[i] != corB[i];
    }
    if (t != 1) {
        falha("o ESTRAGA nao mudou exatamente uma cor", 0);
    }
    if (sPeqEo < TENTATIVAS / 4 || sPeqEo > TENTATIVAS * 3 / 4) {
        falha("o sorteio nao misturou com e sem a memoria do ENVIO_ORIGEM", 0);
    }
    printf("%u tentativas; %u com a memoria do ENVIO_ORIGEM; %u sem linha adiada pendente depois\n", (unsigned)TENTATIVAS,
           (unsigned)sPeqEo, (unsigned)sPeqAd);
    if (sFalhas == 0) {
        printf("tudo certo\n");
        return 0;
    }
    printf("%d falhas\n", sFalhas);
    return 1;
}
