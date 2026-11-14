/*
 * (BT3_ENVIO_ORIGEM) O teste no host do hash de página e do da paleta pela origem dos envios (port/x360/include/envio_origem.h
 * e o gs_core.c, incluído aqui como está).
 *
 *   teste_envio_origem            os casos e o sorteio; sai com 0 só se tudo passou
 *
 * O que tem de valer com a chave:
 *   - a assinatura de cada bloco determina o conteúdo dele: toda assinatura diferente de 0 vista no teste fica num mapa com o
 *     resumo dos 256 bytes do bloco na primeira vez, e toda vez seguinte o bloco com aquela assinatura tem de ter os mesmos
 *     bytes (a conferência de todos os blocos com assinatura, a cada poucos passos);
 *   - o Gs_PageHash e o hash da paleta (o clut_hash do gs_draw.c, refeito aqui com o Gs_EoClut e o Gs_EoClutFim) devolvem
 *     exatamente o que devolvem sem a chave, pedido a pedido, e o hash guardado de cada página é o do conteúdo dela;
 *   - a VRAM sai igual à de sem a chave (a cópia acontece sempre);
 *   - a memória evita hashes (o caso e o sorteio exercitam a chave) e, com a conferência, 0 divergências; com a memória
 *     envenenada de propósito, a conferência conta a divergência e devolve o hash certo.
 * Os casos: repetido, alternância (A, B, A, B no mesmo destino), origem reescrita no meio com o mesmo ponteiro, vram_rw no
 * meio, vram_rw entre pedaços, pedaços de tamanhos quebrados, o pedaço que para antes da última linha dos blocos, retângulo fora dos blocos (bordas), envio abandonado no meio,
 * StateBack, formato fora das tabelas (24 bits), retângulo mais largo que o buffer, os formatos de 8, 4 e 16 bits, paletas
 * de 256 e de 16 cores, outra assinatura na vaga da memória (o mutante memo sem depender do sorteio), a conferência com a
 * memória envenenada.
 * Depois o sorteio: cenas de envios repetidas em vistas, com origens reescritas entre os quadros, escritas pelo vram_rw,
 * pedidos de hash de página e de paleta, envios abandonados, StateKeep e StateBack; sem a chave, com ela e com a conferência.
 * Montado incluindo o gs_core.c, pelo port/x360/tools/teste_envio_origem.sh (com os mutantes que têm de falhar).
 */
#include "gs_core.c"

void GsVu1_StateKeep(int restore) { (void)restore; }
void GsGpu_PagesMoved(uint32_t delta) { (void)delta; }

static uint32_t sBase[1 << 20], sSemChave[1 << 20];
#define NORIG 4
#define TAMORIG (64 * 1024)
static uint32_t sOrig32[NORIG][TAMORIG / 4], sOrigBase[NORIG][TAMORIG / 4];
static uint64_t sSig[EO_BLOCOS];
static uint32_t sQuadroBl[EO_BLOCOS];
static uint8_t sLido[EO_BLOCOS];
static EoMemo sMemo[EO_MEMO], sClut[EO_CLUT];
static uint32_t sSemente;
static int sFalhas;
static int sSeparada; /* 1: a soma numa passada à parte, antes da cópia (o caminho de antes de 13/11, a referência) */
static uint64_t sSigSep[EO_BLOCOS], sSigSorteio[EO_BLOCOS];
static EoMemo sMemoSep[EO_MEMO], sClutSep[EO_CLUT];

static uint32_t sorteia(void) {
    sSemente = sSemente * 1103515245u + 12345u;
    return sSemente >> 8;
}

static void falha(const char *caso, const char *o_que) {
    printf("FALHA %s: %s\n", caso, o_que);
    sFalhas++;
}

/* ---- o mapa assinatura -> resumo dos 256 bytes do bloco (vale para o teste inteiro: a assinatura é absoluta) ---- */
#define MAPA (1u << 20)
static struct { uint64_t sig, resumo; } sMapa[MAPA];
static uint32_t sMapaN, sBlocosRuins, sBlocosVistos;

static uint64_t resumo_bloco(uint32_t b) {
    const uint32_t *w = &sVram[(b & 0x3FFF) << 6];
    uint64_t h = 1469598103934665603ull;
    uint32_t i;
    for (i = 0; i < 64; i++) {
        h = (h ^ w[i]) * 1099511628211ull;
    }
    return h;
}

static void confere_blocos(void) {
    uint32_t b;
    if (sEo.sig == NULL) {
        return;
    }
    for (b = 0; b < EO_BLOCOS; b++) {
        uint64_t s = sEo.sig[b], r;
        uint32_t i;
        if (s == 0) {
            continue;
        }
        r = resumo_bloco(b);
        sBlocosVistos++;
        for (i = (uint32_t)(s >> 20) & (MAPA - 1);; i = (i + 1) & (MAPA - 1)) {
            if (sMapa[i].sig == s) {
                if (sMapa[i].resumo != r) {
                    if (sBlocosRuins++ < 3) {
                        printf("  o bloco %04x tem uma assinatura que já valeu outro conteúdo\n", (unsigned)b);
                    }
                }
                break;
            }
            if (sMapa[i].sig == 0) {
                if (sMapaN < MAPA / 2) {
                    sMapa[i].sig = s;
                    sMapa[i].resumo = r;
                    sMapaN++;
                }
                break;
            }
        }
    }
}

static uint32_t sPgSubiu[512], sEnvioN;

/* o envio pelo caminho do jogo; pedaco: bytes de cada IMAGE (0: um só; 1: tamanhos sorteados, múltiplos de 16); ate: bytes
   enviados ao todo (0: o envio inteiro) */
static void envia_ate(uint32_t psm, uint32_t dbp, uint32_t dbw, uint32_t tx, uint32_t ty, uint32_t tw, uint32_t th, const void *dados,
                      uint32_t pedaco, uint32_t ate) {
    uint32_t bytes = ((tw * th * (uint32_t)Gs_PsmBits(psm) + 7) / 8 + 15) & ~15u, feito = 0;
    gs.bitbltbuf = (uint64_t)dbp << 32 | (uint64_t)dbw << 48 | (uint64_t)psm << 56;
    gs.trxpos = (uint64_t)tx << 32 | (uint64_t)ty << 48;
    gs.trxreg = (uint64_t)tw | (uint64_t)th << 32;
    gs.trxdir = 0;
    transfer_begin();
    if (ate != 0 && ate < bytes) {
        bytes = ate;
    }
    while (feito < bytes) {
        uint32_t n = bytes - feito;
        if (pedaco == 1) {
            uint32_t k = 16 * (1 + sorteia() % 300);
            n = n > k ? k : n;
        } else if (pedaco != 0 && n > pedaco) {
            n = pedaco;
        }
        transfer_data((const uint8_t *)dados + feito, n);
        feito += n;
    }
    { /* (o teste: a geração sobe também nas páginas que um retângulo mais largo que o buffer alcança, que a conta do
         transfer_data não pega; igual com e sem a chave, para o "hash igual ao do conteúdo" valer) */
        uint32_t pw, ph, x, y;
        ei_dims(psm, &pw, &ph);
        for (y = ty & ~(ph - 1); y < ty + th; y += ph) {
            for (x = tx & ~(pw - 1); x < tx + tw; x += pw) {
                uint32_t pg = (ei_bloco(dbp, dbw, psm, x, y) >> 5) & 511;
                if (sPgSubiu[pg] != sEnvioN + 1) {
                    sPgSubiu[pg] = sEnvioN + 1;
                    gGsPageGen[pg]++;
                }
            }
        }
        sEnvioN++;
        gGsPageEpoch++;
    }
}
static void envia(uint32_t psm, uint32_t dbp, uint32_t dbw, uint32_t tx, uint32_t ty, uint32_t tw, uint32_t th, const void *dados,
                  uint32_t pedaco) {
    envia_ate(psm, dbp, dbw, tx, ty, tw, th, dados, pedaco, 0);
}

static uint32_t sMarcaGen = 0xD0000000u; /* gerações que nunca existem no jogo */

/* o texture_get pede o hash de uma página: sobe a geração antes se pedido (como um envio faria), e confere com o conteúdo */
static uint32_t sHashRuins;
static uint32_t pede_hash(uint32_t pg) {
    uint32_t h = Gs_PageHash(pg);
    uint64_t *s = sEo.sig;
    uint32_t g = gGsPageGen[pg & 511], f;
    sEo.sig = NULL; /* o hash do conteúdo, pelo caminho de sempre, numa geração que nunca existiu */
    gGsPageGen[pg & 511] = sMarcaGen++;
    f = Gs_PageHash(pg);
    gGsPageGen[pg & 511] = g;
    (void)Gs_PageHash(pg); /* (a geração de volta: o do conteúdo guardado com ela, sem a chave, igual a f) */
    sEo.sig = s;
    if (f != h) {
        if (sHashRuins++ < 3) {
            printf("  a página %03x: o hash devolvido %08x, o do conteúdo %08x\n", (unsigned)(pg & 511), (unsigned)h, (unsigned)f);
        }
    }
    return h;
}

/* o clut_hash do gs_draw.c, sem a memória por geração dele (a da origem fica no lugar dela) */
#define COR_MISTURA(h, c) ((h) = ((h) ^ (c)) * 16777619u, (h) ^= (h) >> 15)
static uint32_t clut_direto(uint32_t cbp, uint32_t cpsm, uint32_t count) {
    uint32_t h = 2166136261u, i;
    for (i = 0; i < count; i++) {
        COR_MISTURA(h, Gs_VramRead(cbp, 1, cpsm, count == 16 ? i & 7 : i & 15, count == 16 ? i >> 3 : i >> 4));
    }
    return h;
}
static uint32_t sClutRuins;
static uint32_t pede_clut(uint32_t cbp, uint32_t cpsm, uint32_t count) {
    uint64_t sig;
    uint32_t h, f;
    if (!Gs_EoClut(cbp, cpsm, count, &sig, &h)) {
        h = clut_direto(cbp, cpsm, count);
        Gs_EoClutFim(sig, h);
    }
    f = clut_direto(cbp, cpsm, count);
    if (f != h) {
        if (sClutRuins++ < 3) {
            printf("  a paleta %04x: o hash devolvido %08x, o do conteúdo %08x\n", (unsigned)cbp, (unsigned)h, (unsigned)f);
        }
    }
    return h;
}

/* o estado do começo de cada rodada; chave: 0 sem, 1 com, 2 com a conferência */
static void comeca(int chave) {
    uint32_t pg;
    memset(&sEo, 0, sizeof(sEo)); /* (sig NULL: desligado) */
    sEoLido = 1;
    memcpy(sVram, sBase, sizeof(sVram));
    sKept.valid = 0;
    for (pg = 0; pg < 512; pg++) { /* (a memória do Gs_PageHash da rodada anterior não vale) */
        gGsPageGen[pg] = sMarcaGen++;
        (void)Gs_PageHash(pg);
    }
    memcpy(sOrig32, sOrigBase, sizeof(sOrig32));
    memset(gGsPageGen, 0, sizeof(gGsPageGen));
    sFrame = 0;
    sGpu = 1;
    sEnvioRapido = 1;
    sHashRuins = sClutRuins = 0;
    if (chave) {
        eo_inicia(&sEo, sSig, sQuadroBl, sLido, sMemo, sClut, chave == 2);
        sEo.separada = sSeparada;
    }
}

/* ---- os casos ---- */
#define O(k) ((const void *)sOrig32[k])
#define D1 0x1000u
#define D2 0x1800u
#define P1 0x3000u
static void pede4(void) { uint32_t i; for (i = 0; i < 4; i++) { (void)pede_hash(D1 / 32 + i); } }

static void c_repetido(void) { envia(0x00, D1, 2, 0, 0, 128, 64, O(0), 0); pede4(); envia(0x00, D1, 2, 0, 0, 128, 64, O(0), 0); pede4(); }
static void c_alternancia(void) {
    int k;
    for (k = 0; k < 2; k++) {
        envia(0x00, D1, 2, 0, 0, 128, 64, O(0), 4096);
        pede4();
        envia(0x00, D1, 2, 0, 0, 128, 64, O(1), 4096);
        pede4();
    }
}
static void c_reescrita(void) {
    envia(0x00, D1, 2, 0, 0, 128, 64, O(0), 0);
    pede4();
    sFrame++;
    sOrig32[0][1000] ^= 0x5A5A5A5Au; /* (o mesmo ponteiro, uma palavra no meio) */
    envia(0x00, D1, 2, 0, 0, 128, 64, O(0), 0);
    pede4();
}
static void c_vram_rw(void) {
    envia(0x00, D1, 2, 0, 0, 128, 64, O(0), 0);
    pede4();
    vram_rw(D1, 2, 0x00, 77, 33, 1, 0x12345678u); /* (o desenho no retângulo da memória de texturas) */
    gGsPageGen[(D1 / 32 + 3) & 511]++;
    gGsPageEpoch++;
    pede4();
    envia(0x00, D1, 2, 0, 0, 128, 64, O(0), 0);
    pede4();
}
static void c_externa_entre(void) {
    uint32_t feito;
    envia(0x00, D1, 2, 0, 0, 128, 64, O(0), 0);
    pede4();
    gs.bitbltbuf = (uint64_t)D1 << 32 | (uint64_t)2 << 48;
    gs.trxpos = 0;
    gs.trxreg = (uint64_t)128 | (uint64_t)64 << 32;
    gs.trxdir = 0;
    transfer_begin();
    for (feito = 0; feito < 32768; feito += 2048) {
        transfer_data((const uint8_t *)O(1) + feito, 2048);
        if (feito == 0) {
            vram_rw(D1, 2, 0x00, 5, 1, 1, 0xCAFEF00Du); /* no meio do envio, num pixel do primeiro pedaço */
        }
    }
    pede4();
    envia(0x00, D1, 2, 0, 0, 128, 64, O(1), 2048); /* o mesmo envio sem a escrita: outro conteúdo */
    pede4();
}
static void c_quebrados(void) {
    sSemente = 99;
    envia(0x00, D1, 2, 0, 0, 128, 64, O(0), 1);
    pede4();
    envia(0x00, D1, 2, 0, 0, 128, 64, O(1), 1);
    pede4();
    sSemente = 99; /* os mesmos tamanhos: a mesma assinatura */
    envia(0x00, D1, 2, 0, 0, 128, 64, O(0), 1);
    pede4();
}
static void c_linha(void) { /* o primeiro pedaço para no fim da sétima linha: a oitava, que fecha os blocos, vem no segundo */
    envia(0x00, D1, 1, 0, 0, 64, 32, O(3), 0); /* a página inteira conhecida */
    envia(0x00, D1, 1, 0, 0, 64, 8, O(0), 7 * 256);
    (void)pede_hash(D1 / 32);
    sOrig32[0][(7 * 256 + 8) / 4] ^= 0x00FF00FFu; /* um pixel da oitava linha, o mesmo ponteiro */
    envia(0x00, D1, 1, 0, 0, 64, 8, O(0), 7 * 256);
    (void)pede_hash(D1 / 32);
}
static void c_bordas(void) {
    int k;
    for (k = 0; k < 2; k++) {
        envia(0x00, D1, 2, 0, 0, 128, 64, O(0), 0);
        envia(0x00, D1, 2, 3, 5, 21, 13, O(2), 0);
        envia(0x00, D1, 2, 70, 30, 9, 7, O(3), 0);
        pede4();
    }
}
static void c_abandonado(void) {
    envia(0x00, D1, 2, 0, 0, 128, 64, O(0), 0);
    pede4();
    envia_ate(0x00, D1, 2, 0, 0, 128, 64, O(1), 2048, 2048 * 3 + 16 * 5); /* um pedaço que para no meio de uma linha de blocos */
    envia(0x00, D2, 2, 0, 0, 64, 32, O(2), 0);
    gGsPageGen[(D1 / 32) & 511]++;
    pede4();
}
static void c_estado(void) {
    envia(0x00, D1, 2, 0, 0, 128, 64, O(1), 0);
    Gs_StateKeep();
    envia(0x00, D1, 2, 0, 0, 128, 64, O(0), 0);
    pede4();
    Gs_StateBack(); /* a VRAM volta com a O(1) no destino */
    pede4();
    envia(0x00, D1, 2, 0, 0, 128, 64, O(0), 0);
    pede4();
}
static void c_formato(void) {
    envia(0x00, D1, 2, 0, 0, 128, 64, O(0), 0);
    pede4();
    envia(0x01, D1, 2, 0, 0, 128, 64, O(1), 0); /* 24 bits: pelo vram_rw */
    pede4();
    envia(0x01, D1, 2, 0, 0, 128, 64, O(1), 0);
    pede4();
}
static void c_largo(void) { /* mais largo que o buffer (dbw 1: 64 pixels): os pixels de fora caem nas páginas de baixo */
    int k;
    for (k = 0; k < 2; k++) {
        envia(0x00, D1, 1, 0, 0, 160, 40, O(k), 2048);
        envia(0x00, D1, 1, 0, 0, 160, 40, O(2), 2048);
        (void)pede_hash(D1 / 32);
        (void)pede_hash(D1 / 32 + 1);
        (void)pede_hash(D1 / 32 + 3); /* (sem assinatura: os blocos de baixo dela nunca foram escritos) */
    }
}
static void c_formatos(void) {
    int k;
    for (k = 0; k < 2; k++) {
        envia(0x13, D1, 2, 0, 0, 128, 128, O(0), 4096);
        pede4();
        envia(0x14, D1, 2, 0, 0, 128, 256, O(1), 4096);
        pede4();
        envia(0x02, D1, 2, 0, 0, 128, 64, O(2), 2048);
        pede4();
        envia(0x0A, D1, 2, 16, 8, 64, 32, O(3), 0);
        pede4();
    }
}
static void c_paletas(void) {
    int k;
    for (k = 0; k < 2; k++) {
        envia(0x00, P1, 1, 0, 0, 16, 16, O(0), 0);
        (void)pede_clut(P1, 0x00, 256);
        envia(0x00, P1, 1, 0, 0, 16, 16, O(1), 0);
        (void)pede_clut(P1, 0x00, 256);
        envia(0x00, P1 + 4, 1, 0, 0, 8, 8, O(2), 0); /* um bloco inteiro, depois 16 cores no começo dele */
        (void)pede_clut(P1 + 4, 0x00, 16);
        envia(0x02, P1 + 8, 1, 0, 0, 16, 16, O(3), 0);
        (void)pede_clut(P1 + 8, 0x02, 256);
    }
    sOrig32[1][3] ^= 1; /* uma cor da paleta mudada, o mesmo ponteiro */
    envia(0x00, P1, 1, 0, 0, 16, 16, O(1), 0);
    (void)pede_clut(P1, 0x00, 256);
}
static void c_envenenada(void) { /* a memória com um hash errado para o conteúdo de agora */
    uint32_t i;
    envia(0x00, D1, 2, 0, 0, 128, 64, O(0), 0);
    pede4();
    for (i = 0; i < 4 && sEo.sig != NULL; i++) {
        eo_poe(&sEo, sEo.memo, EO_MEMO, eo_pagina(&sEo, D1 / 32 + i), 0xBAD0BAD0u + i);
    }
    envia(0x00, D1, 2, 0, 0, 128, 64, O(0), 0);
    pede4();
}

static void c_vizinha(void) { /* outra assinatura na vaga da de agora (a mesma vaga, um bit diferente), com outro hash: a
                                memória não pode devolvê-lo (o caso feito à mão do mutante memo: o sorteio só cai nele quando
                                duas assinaturas dividem a vaga, o que depende dos ponteiros da origem) */
    uint32_t i;
    envia(0x00, D1, 2, 0, 0, 128, 64, O(2), 0);
    for (i = 0; i < 4 && sEo.sig != NULL; i++) {
        uint64_t sig = eo_pagina(&sEo, D1 / 32 + i);
        eo_poe(&sEo, sEo.memo, EO_MEMO, sig ^ 1, 0xBAD1BAD1u + i);
        eo_poe(&sEo, sEo.clut, EO_CLUT, eo_paleta(&sEo, D1 + 32 * i, 0x00, 256) ^ 1, 0xBAD2BAD2u + i);
    }
    pede4();
    for (i = 0; i < 4; i++) {
        (void)pede_clut(D1 + 32 * i, 0x00, 256);
    }
}

#define CONTA_MAIS_DE_0 0xFFFFFFFFu
/* roda o caso sem a chave e com ela; evitados: os hashes de página e de paleta que a memória tem de evitar (com a
   conferência: conferidos); diverg: as divergências esperadas; certo: 1 se os hashes têm de sair os do conteúdo */
static void caso(const char *nome, void (*f)(void), int chave, uint32_t evitados, uint32_t diverg, int certo) {
    char m[240];
    uint32_t ev;
    comeca(0);
    sSemente = 5;
    f();
    memcpy(sSemChave, sVram, sizeof(sVram));
    /* a referência: a soma numa passada à parte (as assinaturas e as memórias têm de sair as mesmas da soma junto da cópia) */
    sSeparada = 1;
    comeca(chave);
    sSeparada = 0;
    sSemente = 5;
    f();
    memcpy(sSigSep, sSig, sizeof(sSig));
    memcpy(sMemoSep, sMemo, sizeof(sMemo));
    memcpy(sClutSep, sClut, sizeof(sClut));
    if (sEo.bytesNaCopia != 0 || sEo.somaConferidas != 0) {
        falha(nome, "a passada à parte somou junto da cópia");
    }
    comeca(chave);
    sSemente = 5;
    f();
    confere_blocos();
    if (memcmp(sVram, sSemChave, sizeof(sVram)) != 0) {
        falha(nome, "a VRAM com a chave difere da de sem a chave");
    }
    if (memcmp(sSig, sSigSep, sizeof(sSig)) != 0 || memcmp(sMemo, sMemoSep, sizeof(sMemo)) != 0 ||
        memcmp(sClut, sClutSep, sizeof(sClut)) != 0) {
        falha(nome, "as assinaturas ou as memórias com a soma junto da cópia diferem das da passada à parte");
    }
    if (sEo.somaDivergentes != 0 || sEo.somaConferidas == 0) {
        sprintf(m, "a soma junto da cópia: %u pedaços iguais aos da passada à parte, %u diferentes", (unsigned)sEo.somaConferidas,
                (unsigned)sEo.somaDivergentes);
        falha(nome, m);
    }
    if (certo && (sHashRuins != 0 || sClutRuins != 0)) {
        sprintf(m, "%u hashes de página e %u de paleta diferentes dos do conteúdo", (unsigned)sHashRuins, (unsigned)sClutRuins);
        falha(nome, m);
    }
    if (!certo && sHashRuins == 0) {
        falha(nome, "o hash devia sair errado sem a conferência (o limite conhecido)");
    }
    ev = chave == 2 ? sEo.pgConferidos + sEo.clConferidos : sEo.pgEvitados + sEo.clEvitados;
    if ((evitados == CONTA_MAIS_DE_0 ? ev == 0 : ev != evitados) || sEo.pgDivergencias + sEo.clDivergencias != diverg) {
        sprintf(m, "%u evitados (ou conferidos) e %u divergências, esperados %u e %u", (unsigned)ev,
                (unsigned)(sEo.pgDivergencias + sEo.clDivergencias), (unsigned)evitados, (unsigned)diverg);
        falha(nome, m);
    }
    printf("caso %-20s chave %d: página %u pedidos, %u evitados, %u sem assinatura, %u novos; paleta %u pedidas, %u evitadas, "
           "%u sem assinatura; %u conferidos, %u divergências; blocos %u completos, %u parciais, %u de borda (%u sem); recusas "
           "%u formato, %u externa; a soma junto da cópia em %u pedaços (%u KB em lotes, %u KB no fim, %u KB não lidos)\n", nome, chave, (unsigned)sEo.pgPedidos, (unsigned)sEo.pgEvitados, (unsigned)sEo.pgSemSig,
           (unsigned)sEo.pgNovos, (unsigned)sEo.clPedidos, (unsigned)sEo.clEvitados, (unsigned)sEo.clSemSig,
           (unsigned)(sEo.pgConferidos + sEo.clConferidos), (unsigned)(sEo.pgDivergencias + sEo.clDivergencias),
           (unsigned)sEo.blCompletos, (unsigned)sEo.blParciais, (unsigned)sEo.blBorda, (unsigned)sEo.blBordaSem,
           (unsigned)sEo.recFormato, (unsigned)sEo.recExterna, (unsigned)sEo.somaConferidas, (unsigned)(sEo.bytesNaCopia >> 10),
           (unsigned)(sEo.bytesDepois >> 10), (unsigned)(sEo.bytesNaoLidos >> 10));
}

/* ---- o sorteio ---- */
#ifndef PASSOS
#define PASSOS 4000
#endif
static uint64_t sDig[PASSOS];
static uint32_t sResp[PASSOS];

static uint64_t digere(void) {
    uint64_t h = 1469598103934665603ull;
    uint32_t i;
    for (i = 0; i < (1u << 20); i += 4) {
        h = (h ^ sVram[i] ^ (uint64_t)sVram[i + 3] << 32) * 1099511628211ull;
    }
    return h;
}

static const uint32_t kDests[3] = {0x1000, 0x1040, 0x2000}, kPsms[8] = {0x00, 0x00, 0x00, 0x13, 0x14, 0x02, 0x0A, 0x01};
static const uint32_t kRets[7][4] = {{0, 0, 64, 32}, {0, 0, 128, 64}, {64, 32, 64, 32}, {8, 4, 32, 16}, {3, 5, 21, 13},
                                     {0, 0, 160, 16}, {16, 16, 48, 40}};
static uint32_t sCena[6][9], sCenaN, sCenaVistas, sCenaPos;
static void cena_nova(void) {
    uint32_t k;
    sFrame++;
    if (sorteia() % 2) {
        sOrig32[sorteia() % NORIG][sorteia() % (TAMORIG / 4)] ^= sorteia() | 1;
    }
    sCenaN = 2 + sorteia() % 5;
    sCenaVistas = 1 + sorteia() % 4;
    sCenaPos = 0;
    for (k = 0; k < sCenaN; k++) {
        const uint32_t *t = kRets[sorteia() % 7];
        sCena[k][0] = kPsms[sorteia() % 8];
        sCena[k][1] = kDests[sorteia() % 3];
        sCena[k][2] = t[0];
        sCena[k][3] = t[1];
        sCena[k][4] = t[2];
        sCena[k][5] = t[3];
        sCena[k][6] = sorteia() % NORIG;
        sCena[k][7] = (sorteia() % 2) * 4096;
        sCena[k][8] = sorteia() % 4 == 0 ? 1 : (sorteia() % 2) * 2048;
    }
}

/* a resposta do passo (o hash pedido, ou 0): tem de ser a mesma com e sem a chave */
static uint32_t passo(uint32_t k) {
    uint32_t r = sorteia() % 100;
    if (k == 0 || sCenaPos == sCenaN * sCenaVistas) {
        cena_nova();
    }
    if (r < 60) { /* o envio seguinte da cena */
        const uint32_t *c = sCena[sCenaPos % sCenaN];
        envia(c[0], c[1], 2, c[2], c[3], c[4], c[5], (const uint8_t *)sOrig32[c[6]] + c[7], c[8]);
        sCenaPos++;
    } else if (r < 64) { /* um envio de paleta (256 cores, 16 cores ou 256 de 16 bits) */
        uint32_t t = sorteia() % 3, o = sorteia() % NORIG;
        if (t == 0) {
            envia(0x00, P1, 1, 0, 0, 16, 16, O(o), 0);
        } else if (t == 1) {
            envia(0x00, P1 + 4, 1, 0, 0, 8, 2, O(o), 0);
        } else {
            envia(0x02, P1 + 8, 1, 0, 0, 16, 16, O(o), 0);
        }
    } else if (r < 67) { /* o vram_rw de escrita num dos destinos, com a geração da página */
        uint32_t d = kDests[sorteia() % 3], psm = kPsms[sorteia() % 7], x = sorteia() % 128, y = sorteia() % 64;
        vram_rw(d, 2, psm, x, y, 1, sorteia());
        gGsPageGen[(ei_bloco(d, 2, psm, x, y) >> 5) & 511]++;
        gGsPageEpoch++;
    } else if (r < 69) { /* um envio abandonado no meio */
        const uint32_t *t = kRets[sorteia() % 7];
        envia_ate(kPsms[sorteia() % 7], kDests[sorteia() % 3], 2, t[0], t[1], t[2], t[3], O(sorteia() % NORIG), 1,
                  16 * (1 + sorteia() % 200));
    } else if (r < 92) { /* o texture_get pede o hash de uma página */
        return pede_hash(kDests[sorteia() % 3] / 32 + sorteia() % 8);
    } else if (r < 98) { /* e o de uma paleta */
        uint32_t t = sorteia() % 3;
        return t == 0 ? pede_clut(P1, 0x00, 256) : t == 1 ? pede_clut(P1 + 4, 0x00, 16) : pede_clut(P1 + 8, 0x02, 256);
    } else if (r < 99) {
        Gs_StateKeep();
    } else {
        Gs_StateBack();
    }
    return 0;
}

/* chave 3: a 1 com a soma numa passada à parte (a referência da 1: as mesmas assinaturas e memórias no fim) */
static void sorteio(int chave) {
    uint32_t k, vramDif = 0, respDif = 0;
    char m[200];
    sSeparada = chave == 3;
    comeca(chave == 3 ? 1 : chave);
    sSeparada = 0;
    /* os destinos inteiros escritos uma vez (as páginas que o sorteio pede passam a ter assinatura) */
    envia(0x00, 0x1000, 2, 0, 0, 128, 128, O(0), 4096);
    envia(0x00, 0x1100, 2, 0, 0, 128, 128, O(1), 4096);
    envia(0x00, 0x2000, 2, 0, 0, 128, 128, O(2), 4096);
    sSemente = 7;
    for (k = 0; k < PASSOS; k++) {
        uint32_t resp = passo(k);
        if (chave == 0) {
            sDig[k] = digere();
            sResp[k] = resp;
        } else {
            if (sDig[k] != digere() && vramDif++ == 0) {
                printf("  o primeiro passo com a VRAM diferente: %u\n", (unsigned)k);
            }
            if (sResp[k] != resp && respDif++ == 0) {
                printf("  o primeiro passo com o hash diferente do de sem a chave: %u\n", (unsigned)k);
            }
        }
        if (k % 25 == 24) {
            confere_blocos();
        }
    }
    printf("sorteio chave %d: %u passos; página %u pedidos, %u evitados (%u%%), %u sem assinatura; paleta %u pedidas, %u evitadas; "
           "%u conferidos, %u divergências; %u passos com a VRAM diferente, %u com o hash diferente do de sem a chave, %u hashes "
           "diferentes dos do conteúdo; %u blocos conferidos, %u com assinatura que já valeu outro conteúdo; blocos %u completos, "
           "%u parciais, %u de borda (%u sem); recusas %u formato, %u externa; superados %u KB; a soma junto da cópia em %u "
           "pedaços (%u KB em lotes, %u KB no fim, %u B não lidos), %u diferentes da passada à parte\n", chave, (unsigned)PASSOS,
           (unsigned)sEo.pgPedidos, (unsigned)sEo.pgEvitados, sEo.pgPedidos ? (unsigned)(100u * sEo.pgEvitados / sEo.pgPedidos) : 0u,
           (unsigned)sEo.pgSemSig, (unsigned)sEo.clPedidos, (unsigned)sEo.clEvitados,
           (unsigned)(sEo.pgConferidos + sEo.clConferidos), (unsigned)(sEo.pgDivergencias + sEo.clDivergencias), (unsigned)vramDif,
           (unsigned)respDif, (unsigned)(sHashRuins + sClutRuins), (unsigned)sBlocosVistos, (unsigned)sBlocosRuins,
           (unsigned)sEo.blCompletos, (unsigned)sEo.blParciais, (unsigned)sEo.blBorda, (unsigned)sEo.blBordaSem,
           (unsigned)sEo.recFormato, (unsigned)sEo.recExterna, (unsigned)(sEo.bytesSuperados >> 10),
           (unsigned)sEo.somaConferidas, (unsigned)(sEo.bytesNaCopia >> 10), (unsigned)(sEo.bytesDepois >> 10),
           (unsigned)sEo.bytesNaoLidos, (unsigned)sEo.somaDivergentes);
    sprintf(m, "sorteio chave %d", chave);
    if (sHashRuins + sClutRuins != 0) falha(m, "hash diferente do do conteúdo");
    if (chave != 0) {
        if (vramDif != 0) falha(m, "a VRAM difere da de sem a chave");
        if (respDif != 0) falha(m, "um hash difere do de sem a chave");
        if (chave != 2 && (sEo.pgEvitados == 0 || sEo.clEvitados == 0)) falha(m, "nada evitado: o sorteio não exercitou a chave");
        if (sEo.somaDivergentes != 0) falha(m, "a soma junto da cópia difere da passada à parte");
        if (chave != 3 && (sEo.somaConferidas == 0 || sEo.bytesNaCopia == 0 || sEo.bytesDepois == 0 || sEo.bytesNaoLidos == 0)) {
            falha(m, "a soma junto da cópia não passou pelos lotes, pelo fim do pedaço e pelo que a cópia não leu");
        }
        if (chave == 3 && (sEo.somaConferidas != 0 || sEo.bytesNaCopia != 0)) falha(m, "a passada à parte somou junto da cópia");
        if (chave == 1) {
            memcpy(sSigSorteio, sSig, sizeof(sSig));
        }
        if (chave == 3 && memcmp(sSig, sSigSorteio, sizeof(sSig)) != 0) {
            falha(m, "as assinaturas no fim diferem das da soma junto da cópia");
        }
        if (chave == 2 && (sEo.pgConferidos == 0 || sEo.clConferidos == 0)) falha(m, "nada conferido");
        if (sEo.pgDivergencias + sEo.clDivergencias != 0) falha(m, "divergências");
        if (sEo.blBorda == 0 || sEo.recFormato == 0) falha(m, "o sorteio não passou pelas bordas e recusas");
    }
}

int main(void) {
    uint32_t i, ruinsAntes;
    tables_init();
    sSemente = 1;
    for (i = 0; i < (1u << 20); i++) {
        sBase[i] = sorteia() * 2654435761u ^ sorteia();
    }
    for (i = 0; i < sizeof(sOrigBase) / 4; i++) {
        ((uint32_t *)sOrigBase)[i] = sorteia() * 2246822519u ^ sorteia();
    }
    /* a soma acha uma palavra mudada e duas trocadas de lugar, inclusive só no bit de cima a uma distância par */
    {
        uint64_t q[64], s0;
        uint32_t erros = 0, k;
        for (k = 0; k < 64; k++) {
            q[k] = (uint64_t)sorteia() << 40 ^ sorteia();
        }
        s0 = eo_soma((const uint8_t *)q, sizeof(q));
        for (k = 0; k < 2000; k++) {
            uint32_t a = sorteia() % 64, b = sorteia() % 64;
            uint64_t t;
            q[a] ^= 1ull << (sorteia() % 64); /* uma palavra mudada num bit (fica: a volta seguinte parte daqui) */
            erros += eo_soma((const uint8_t *)q, sizeof(q)) == s0;
            s0 = eo_soma((const uint8_t *)q, sizeof(q));
            if (a != b && q[a] != q[b]) { /* duas trocadas de lugar (desfeito) */
                t = q[a];
                q[a] = q[b];
                q[b] = t;
                erros += eo_soma((const uint8_t *)q, sizeof(q)) == s0;
                q[b] = q[a];
                q[a] = t;
            }
        }
        q[2] = 0x8000000000000000ull;
        q[4] = 0;
        s0 = eo_soma((const uint8_t *)q, sizeof(q));
        q[2] = 0;
        q[4] = 0x8000000000000000ull;
        erros += eo_soma((const uint8_t *)q, sizeof(q)) == s0;
        printf("a soma: 4000 mudanças e trocas sorteadas e a troca só no bit de cima, %u não vistas\n", (unsigned)erros);
        if (erros) falha("a soma", "uma mudança passou sem mudar a soma");
    }
    /* a soma em partes (junto da cópia) dá o número do eo_soma: pedaços de 0 a 8 KB, alinhados ou não, com cauda ou não,
       repartidos em lotes sorteados (de 0 a 600 bytes, fora dos quadwords, além do fim, repetidos), como a cópia chamaria */
    {
        static uint8_t buf[8192 + 64];
        uint32_t k, difs = 0, partes = 0;
        for (k = 0; k < sizeof(buf); k++) {
            buf[k] = (uint8_t)sorteia();
        }
        for (k = 0; k < 3000; k++) {
            uint32_t desl = k % 3 == 0 ? sorteia() % 16 : (sorteia() % 4) * 16, bytes, ate = 0;
            EoSoma es;
            bytes = k % 5 == 0 ? sorteia() % 64 : k % 2 ? 16 * (sorteia() % 513) : sorteia() % 8193;
            eo_soma_comeca(&es, buf + desl, bytes);
            while (sorteia() % 8 != 0) {
                ate += sorteia() % 601;
                eo_soma_ate(&es, sorteia() % 9 == 0 ? ate + 4096 : ate);
                partes++;
            }
            difs += eo_soma_fim(&es) != eo_soma(buf + desl, bytes);
        }
        printf("a soma em partes: 3000 pedaços em %u partes, %u diferentes da soma de uma vez\n", (unsigned)partes, (unsigned)difs);
        if (difs) falha("a soma em partes", "o número difere do da soma de uma vez");
    }
    { /* a memória: uma assinatura ausente não acha o hash de outra na mesma vaga, e a presente acha o dela */
        uint32_t h = 0, ruins = 0;
        static EoMemo m[EO_MEMO];
        EnvioOrigem e;
        memset(&e, 0, sizeof(e));
        eo_poe(&e, m, EO_MEMO, 0x1234567800000010ull, 111u);
        eo_poe(&e, m, EO_MEMO, 0x1234567800000020ull, 222u);
        ruins += eo_acha(m, EO_MEMO, 0x1234567800000011ull, &h) != 0; /* a mesma vaga, ausente */
        ruins += !eo_acha(m, EO_MEMO, 0x1234567800000020ull, &h) || h != 222u;
        ruins += !eo_acha(m, EO_MEMO, 0x1234567800000010ull, &h) || h != 111u;
        printf("a memória: a vizinha ausente e as duas presentes, %u erradas\n", (unsigned)ruins);
        if (ruins) falha("a memória", "achou o hash de outra assinatura, ou não achou o da própria");
    }
    caso("repetido", c_repetido, 1, 4, 0, 1);
    caso("alternância", c_alternancia, 1, 8, 0, 1);
    caso("origem reescrita", c_reescrita, 1, 0, 0, 1); /* (um pedaço só: todas as páginas mudam de assinatura) */
    caso("vram_rw no meio", c_vram_rw, 1, 4, 0, 1);
    caso("vram_rw entre pedaços", c_externa_entre, 1, 0, 0, 1);
    caso("pedaços quebrados", c_quebrados, 1, 4, 0, 1);
    caso("última linha", c_linha, 1, 0, 0, 1);
    caso("bordas", c_bordas, 1, 4, 0, 1);
    caso("abandonado", c_abandonado, 1, 2, 0, 1); /* (as duas páginas de baixo, que o envio não alcançou) */
    caso("estado", c_estado, 1, 4, 0, 1);
    caso("formato fora", c_formato, 1, 0, 0, 1);
    caso("mais largo", c_largo, 1, 2, 0, 1);
    caso("formatos", c_formatos, 1, CONTA_MAIS_DE_0, 0, 1);
    caso("paletas", c_paletas, 1, 4, 0, 1);
    caso("vizinha na memória", c_vizinha, 1, 0, 0, 1);
    caso("envenenada sem", c_envenenada, 1, 4, 0, 0);
    caso("envenenada", c_envenenada, 2, 0, 4, 1);
    caso("repetido conferido", c_repetido, 2, 4, 0, 1);
    ruinsAntes = sBlocosRuins;
    sorteio(0);
    sorteio(1);
    sorteio(2);
    sorteio(3);
    if (sBlocosRuins != 0) {
        char m[120];
        sprintf(m, "%u blocos com uma assinatura que já valeu outro conteúdo (%u nos casos)", (unsigned)sBlocosRuins,
                (unsigned)ruinsAntes);
        falha("assinaturas", m);
    }
    printf("assinaturas: %u blocos conferidos, %u assinaturas distintas no mapa, %u ruins\n", (unsigned)sBlocosVistos,
           (unsigned)sMapaN, (unsigned)sBlocosRuins);
    printf(sFalhas ? "%d falhas\n" : "tudo certo\n", sFalhas);
    return sFalhas != 0;
}
