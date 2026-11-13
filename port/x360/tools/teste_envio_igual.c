/*
 * (BT3_ENVIO_IGUAL) O teste no host da decisão de pular o pedaço de imagem que escreveria na VRAM o que já está lá
 * (port/x360/include/envio_igual.h e o transfer_data do port/src/gs/gs_core.c, incluído aqui como está).
 *
 *   teste_envio_igual            os casos e o sorteio; sai com 0 só se tudo passou
 *
 * Cada caso roda duas vezes a partir do mesmo estado (a VRAM sorteada, as gerações em 0, as origens): sem a chave e com
 * ela. Com a chave, a VRAM tem de sair igual byte a byte, cada alvo do backend tem de valer como textura nas mesmas horas
 * (a geração dele igual à da página), e os pulos têm de ser os esperados:
 *   repetido           o mesmo envio duas vezes no quadro: o segundo é pulado;
 *   outro conteúdo     outra origem no mesmo destino, depois a primeira de novo: nenhum pulo;
 *   outro destino      a mesma origem em outro dbp: nenhum pulo;
 *   outro formato      a mesma origem, o mesmo destino, 8 bits: nenhum pulo;
 *   vram_rw no meio    um pixel do destino escrito pelo vram_rw (o desenho no retângulo da memória de texturas): nenhum pulo;
 *   sobreposto         outro envio que cobre parte do destino: nenhum pulo;
 *   outro quadro       a origem reescrita entre os quadros, fora das marcas: nenhum pulo (só no mesmo quadro);
 *   alvo               um alvo válido na página do destino recusa o pulo; inválido, não;
 *   estado             a VRAM de volta do Gs_StateKeep (Gs_StateBack): nenhum pulo;
 *   marca              a primeira palavra da origem mudada no quadro: nenhum pulo;
 *   pedaços            um envio em vários pedaços IMAGE, repetido: todos pulados;
 *   conferência        a origem mudada no quadro fora das marcas (o que a identidade não vê): sem a conferência o pulo
 *                      erra (a VRAM difere, o limite conhecido); com BT3_ENVIO_CONFERE, 1 divergência e a VRAM certa.
 * Depois o sorteio: 4000 passos (envios de um conjunto pequeno de origens, destinos, formatos e pedaços; escritas pelo
 * vram_rw; quadros novos com origens reescritas; alvos desenhados; o hash de página pedido como o texture_get pede; o
 * StateKeep e o StateBack), sem a chave, com ela e com ela e a conferência: as VRAMs e os alvos iguais a cada passo, o hash
 * de página de cada página sempre o do conteúdo, mais de 0 pulos e 0 divergências.
 * Montado incluindo o gs_core.c, pelo port/x360/tools/teste_envio_igual.sh (com os mutantes que têm de falhar).
 */
#include "gs_core.c"

/* o que o gs_core.c chama fora dele, no teste (o Port_GsEspera é dele: sem a thread, nada) */

void GsVu1_StateKeep(int restore) { (void)restore; }
void GsGpu_PagesMoved(uint32_t delta) { (void)delta; }

/* os alvos do backend (gs_draw.c), a mesma conta do GsDraw_AlvoNasPaginas de lá */
#define NALVOS 4
static struct { uint32_t fbp, gen; int vivo; } sAlvo[NALVOS];
int GsDraw_AlvoNasPaginas(uint32_t first, uint32_t last) {
    int t;
    for (t = 0; t < NALVOS; t++) {
        uint32_t f = sAlvo[t].fbp & 511;
        if (sAlvo[t].vivo && ((f - first) & 511) <= last - first && sAlvo[t].gen == gGsPageGen[f]) {
            return 1;
        }
    }
    return 0;
}
static void alvo_desenha(int t) { /* um desenho no alvo: a geração dele passa a ser a da página */
    sAlvo[t].vivo = 1;
    sAlvo[t].gen = gGsPageGen[sAlvo[t].fbp & 511];
}
static uint32_t alvos_validos(void) {
    uint32_t m = 0;
    int t;
    for (t = 0; t < NALVOS; t++) {
        if (sAlvo[t].vivo && sAlvo[t].gen == gGsPageGen[sAlvo[t].fbp & 511]) {
            m |= 1u << t;
        }
    }
    return m;
}

static uint32_t sBase[1 << 20], sSemChave[1 << 20];
#define NORIG 4
#define TAMORIG (64 * 1024)
static uint32_t sOrig32[NORIG][TAMORIG / 4], sOrigBase[NORIG][TAMORIG / 4];
static EiEntrada sTab[EI_TAM];
static uint32_t sBlocos[EI_BLOCOS];
static uint32_t sSemente;

static uint32_t sorteia(void) {
    sSemente = sSemente * 1103515245u + 12345u;
    return sSemente >> 8;
}

/* o envio pelo caminho do jogo; pedaco: bytes de cada IMAGE (0: um só) */
static void envia(uint32_t psm, uint32_t dbp, uint32_t dbw, uint32_t tx, uint32_t ty, uint32_t tw, uint32_t th, const void *dados,
                  uint32_t pedaco) {
    uint32_t bytes = ((tw * th * (uint32_t)Gs_PsmBits(psm) + 7) / 8 + 15) & ~15u, feito = 0;
    gs.bitbltbuf = (uint64_t)dbp << 32 | (uint64_t)dbw << 48 | (uint64_t)psm << 56;
    gs.trxpos = (uint64_t)tx << 32 | (uint64_t)ty << 48;
    gs.trxreg = (uint64_t)tw | (uint64_t)th << 32;
    gs.trxdir = 0;
    transfer_begin();
    while (feito < bytes) {
        uint32_t n = bytes - feito;
        if (pedaco != 0 && n > pedaco) {
            n = pedaco;
        }
        transfer_data((const uint8_t *)dados + feito, n);
        feito += n;
    }
}

/* o estado do começo de cada rodada; chave: 0 sem, 1 com, 2 com a conferência */
static uint32_t sMarcaGen = 0xD0000000u; /* gerações que nunca existem no jogo */
static void comeca(int chave) {
    uint32_t pg;
    memcpy(sVram, sBase, sizeof(sVram));
    sKept.valid = 0; /* (o Gs_StateKeep da rodada anterior não vale) */
    for (pg = 0; pg < 512; pg++) { /* (a memória do Gs_PageHash da rodada anterior também não) */
        gGsPageGen[pg] = sMarcaGen++;
        (void)Gs_PageHash(pg);
    }
    memcpy(sOrig32, sOrigBase, sizeof(sOrig32));
    memset(gGsPageGen, 0, sizeof(gGsPageGen));
    memset(sAlvo, 0, sizeof(sAlvo));
    sFrame = 0;
    sGpu = 1;
    sEnvioRapido = 1;
    sEiLido = 1;
    if (chave) {
        ei_inicia(&sEi, sTab, sBlocos, chave == 2);
    } else {
        memset(&sEi, 0, sizeof(sEi)); /* (tab NULL: desligado) */
    }
}

static int sFalhas;
static void falha(const char *caso, const char *o_que) {
    printf("FALHA %s: %s\n", caso, o_que);
    sFalhas++;
}

/* ---- os casos: cada um faz os envios e devolve a máscara dos alvos válidos no fim ---- */
#define O(k) ((const void *)sOrig32[k])
#define D1 0x1000u
#define D2 0x1800u

static void c_repetido(void) { envia(0x00, D1, 2, 0, 0, 128, 64, O(0), 0); envia(0x00, D1, 2, 0, 0, 128, 64, O(0), 0); }
static void c_outro_conteudo(void) {
    envia(0x00, D1, 2, 0, 0, 128, 64, O(0), 0);
    envia(0x00, D1, 2, 0, 0, 128, 64, O(1), 0);
    envia(0x00, D1, 2, 0, 0, 128, 64, O(0), 0);
}
static void c_outro_destino(void) { envia(0x00, D1, 2, 0, 0, 128, 64, O(0), 0); envia(0x00, D2, 2, 0, 0, 128, 64, O(0), 0); }
static void c_outro_formato(void) { envia(0x00, D1, 2, 0, 0, 128, 64, O(0), 0); envia(0x13, D1, 2, 0, 0, 128, 128, O(0), 0); }
static void c_vram_rw(void) {
    envia(0x00, D1, 2, 0, 0, 128, 64, O(0), 0);
    vram_rw(D1, 2, 0x00, 77, 33, 1, 0x12345678u); /* (o draw_sprite do retângulo na memória de texturas escreve assim) */
    envia(0x00, D1, 2, 0, 0, 128, 64, O(0), 0);
}
static void c_sobreposto(void) {
    envia(0x00, D1, 2, 0, 0, 128, 64, O(0), 0);
    envia(0x00, D1, 2, 40, 16, 16, 8, O(2), 0);
    envia(0x00, D1, 2, 0, 0, 128, 64, O(0), 0);
}
static void c_outro_quadro(void) {
    envia(0x00, D1, 2, 0, 0, 128, 64, O(0), 0);
    sFrame++;
    sOrig32[0][1000] ^= 0x5A5A5A5Au; /* (o jogo reescreveu a origem entre os quadros, fora das três marcas) */
    envia(0x00, D1, 2, 0, 0, 128, 64, O(0), 0);
}
static void c_alvo_valido(void) {
    sAlvo[0].fbp = D1 / 32 + 1;
    envia(0x00, D1, 2, 0, 0, 128, 64, O(0), 0);
    alvo_desenha(0); /* o jogo desenhou no alvo: vale como textura até um envio na página dele */
    envia(0x00, D1, 2, 0, 0, 128, 64, O(0), 0);
}
static void c_alvo_invalido(void) {
    sAlvo[0].fbp = D1 / 32 + 1;
    alvo_desenha(0);
    envia(0x00, D1, 2, 0, 0, 128, 64, O(0), 0); /* invalida o alvo */
    envia(0x00, D1, 2, 0, 0, 128, 64, O(0), 0);
}
static void c_estado(void) {
    envia(0x00, D1, 2, 0, 0, 128, 64, O(1), 0);
    Gs_StateKeep();
    envia(0x00, D1, 2, 0, 0, 128, 64, O(0), 0);
    Gs_StateBack(); /* a VRAM volta com a O(1) no destino */
    envia(0x00, D1, 2, 0, 0, 128, 64, O(0), 0);
}
static void c_marca(void) {
    envia(0x00, D1, 2, 0, 0, 128, 64, O(0), 0);
    sOrig32[0][0] ^= 0xFFu;
    envia(0x00, D1, 2, 0, 0, 128, 64, O(0), 0);
}
static void c_pedacos(void) {
    envia(0x00, D1, 4, 0, 0, 256, 64, O(0), 4096);
    envia(0x14, D2, 2, 0, 0, 128, 128, O(1), 2048);
    envia(0x00, D1, 4, 0, 0, 256, 64, O(0), 4096);
    envia(0x14, D2, 2, 0, 0, 128, 128, O(1), 2048);
}
static void c_externa_entre(void) { /* 128 x 64 em pedaços de 2 KB (4 linhas): dois pedaços por linha de blocos */
    uint32_t feito;
    envia(0x00, D1, 2, 0, 0, 128, 64, O(0), 0);
    gs.bitbltbuf = (uint64_t)D1 << 32 | (uint64_t)2 << 48;
    gs.trxpos = 0;
    gs.trxreg = (uint64_t)128 | (uint64_t)64 << 32;
    gs.trxdir = 0;
    transfer_begin();
    for (feito = 0; feito < 32768; feito += 2048) {
        transfer_data((const uint8_t *)O(0) + feito, 2048);
        if (feito == 0) {
            vram_rw(D1, 2, 0x00, 5, 1, 1, 0xCAFEF00Du); /* no meio do envio, num pixel do primeiro pedaço */
        }
    }
    envia(0x00, D1, 2, 0, 0, 128, 64, O(0), 2048); /* o primeiro pedaço tem de ser escrito de novo */
}
static void c_conferencia(void) {
    envia(0x00, D1, 2, 0, 0, 128, 64, O(0), 0);
    sOrig32[0][1000] ^= 0x5A5A5A5Au; /* no quadro, fora das marcas: a identidade e a marca não veem */
    envia(0x00, D1, 2, 0, 0, 128, 64, O(0), 0);
}
static void c_conferencia_igual(void) { c_repetido(); }

/* roda o caso sem a chave e com ela; pulos e divergências: os esperados com a chave (com a conferência, chave 2);
   vramIgual: 1 se a VRAM tem de sair igual à de sem a chave */
static void caso(const char *nome, void (*f)(void), int chave, uint32_t pulos, uint32_t diverg, int vramIgual) {
    uint32_t alvosSem, alvosCom;
    char m[200];
    comeca(0);
    f();
    memcpy(sSemChave, sVram, sizeof(sVram));
    alvosSem = alvos_validos();
    comeca(chave);
    f();
    alvosCom = alvos_validos();
    if ((memcmp(sVram, sSemChave, sizeof(sVram)) == 0) != vramIgual) {
        falha(nome, vramIgual ? "a VRAM com a chave difere da de sem a chave" : "a VRAM devia diferir (o limite conhecido)");
    }
    if (alvosSem != alvosCom) {
        sprintf(m, "os alvos válidos diferem: %x sem a chave, %x com", (unsigned)alvosSem, (unsigned)alvosCom);
        falha(nome, m);
    }
    if (sEi.pulados != pulos || sEi.divergencias != diverg) {
        sprintf(m, "%u pulos e %u divergências, esperados %u e %u", (unsigned)sEi.pulados, (unsigned)sEi.divergencias,
                (unsigned)pulos, (unsigned)diverg);
        falha(nome, m);
    }
    printf("caso %-22s chave %d: %u pulos, %u divergências, %u novos, %u reescritos, %u de quadro anterior, %u pela marca, "
           "%u pelo alvo, %u pela página nunca enviada\n", nome, chave, (unsigned)sEi.pulados, (unsigned)sEi.divergencias,
           (unsigned)sEi.novos, (unsigned)sEi.reescritos, (unsigned)sEi.anteriores, (unsigned)sEi.marcaDif,
           (unsigned)sEi.recusaAlvo, (unsigned)sEi.recusaPagina);
}

/* ---- o sorteio ---- */
#ifndef PASSOS
#define PASSOS 4000
#endif
static uint64_t sDig[PASSOS];
static uint32_t sAlvosPasso[PASSOS];

static uint64_t digere(void) {
    uint64_t h = 1469598103934665603ull;
    uint32_t i;
    for (i = 0; i < (1u << 20); i++) {
        h = (h ^ sVram[i]) * 1099511628211ull;
    }
    return h;
}

/* o hash de página guardado (o que o texture_get usaria) é o do conteúdo? */
static int hash_confere(uint32_t pg) {
    uint32_t g = gGsPageGen[pg], guardado = Gs_PageHash(pg), fresco;
    gGsPageGen[pg] = sMarcaGen++; /* uma geração que nunca existiu: o hash refeito do conteúdo */
    fresco = Gs_PageHash(pg);
    gGsPageGen[pg] = g;
    return guardado == fresco;
}

/* Um quadro do sorteio é uma cena de 2 a 6 envios (sorteados de um conjunto pequeno) desenhada de 1 a 4 vezes (as vistas),
   com as outras escritas e pedidos no meio; às vezes o jogo reescreve uma origem entre os quadros. */
static uint32_t sCena[6][9], sCenaN, sCenaVistas, sCenaPos;
static void cena_nova(void) {
    static const uint32_t dests[3] = {0x1000, 0x1040, 0x2000}, psms[5] = {0x00, 0x00, 0x13, 0x14, 0x02};
    static const uint32_t rets[4][4] = {{0, 0, 64, 32}, {0, 0, 128, 64}, {64, 32, 64, 32}, {8, 4, 32, 16}};
    uint32_t k;
    sFrame++;
    if (sorteia() % 2) {
        sOrig32[sorteia() % NORIG][sorteia() % (TAMORIG / 4)] ^= sorteia() | 1;
    }
    sCenaN = 2 + sorteia() % 5;
    sCenaVistas = 1 + sorteia() % 4;
    sCenaPos = 0;
    for (k = 0; k < sCenaN; k++) {
        const uint32_t *t = rets[sorteia() % 4];
        sCena[k][0] = psms[sorteia() % 5];
        sCena[k][1] = dests[sorteia() % 3];
        sCena[k][2] = t[0];
        sCena[k][3] = t[1];
        sCena[k][4] = t[2];
        sCena[k][5] = t[3];
        sCena[k][6] = sorteia() % NORIG;
        sCena[k][7] = (sorteia() % 2) * 4096;
        sCena[k][8] = (sorteia() % 2) * 2048;
    }
}

static void passo(uint32_t k) {
    static const uint32_t dests[3] = {0x1000, 0x1040, 0x2000}, psms[5] = {0x00, 0x00, 0x13, 0x14, 0x02};
    uint32_t r = sorteia() % 100;
    if (k == 0 || sCenaPos == sCenaN * sCenaVistas) {
        cena_nova();
    }
    if (r < 75) { /* o envio seguinte da cena */
        const uint32_t *c = sCena[sCenaPos % sCenaN];
        envia(c[0], c[1], 2, c[2], c[3], c[4], c[5], (const uint8_t *)sOrig32[c[6]] + c[7], c[8]);
        sCenaPos++;
    } else if (r < 79) { /* o vram_rw de escrita num dos destinos, com a geração da página como o desenho no retângulo da
                            memória de texturas faz (gs_core.c, o sprite na página da paleta) */
        uint32_t d = dests[sorteia() % 3], psm = psms[sorteia() % 5], x = sorteia() % 128, y = sorteia() % 64;
        vram_rw(d, 2, psm, x, y, 1, sorteia());
        gGsPageGen[(ei_bloco(d, 2, psm, x, y) >> 5) & 511]++;
        gGsPageEpoch++;
    } else if (r < 84) { /* um alvo desenhado numa página dos destinos */
        int t = (int)(sorteia() % NALVOS);
        sAlvo[t].fbp = dests[sorteia() % 3] / 32 + sorteia() % 4;
        alvo_desenha(t);
    } else if (r < 98) { /* o texture_get pede o hash de uma página */
        uint32_t pg = dests[sorteia() % 3] / 32 + sorteia() % 8;
        (void)Gs_PageHash(pg);
    } else if (r < 99) {
        Gs_StateKeep();
    } else {
        Gs_StateBack();
    }
}

static void sorteio(int chave) {
    uint32_t k, pg, ruins = 0, vramDif = 0, alvosDif = 0;
    char m[200];
    comeca(chave);
    sSemente = 7;
    for (k = 0; k < PASSOS; k++) {
        passo(k);
        if (chave == 0) {
            sDig[k] = digere();
            sAlvosPasso[k] = alvos_validos();
        } else {
            if (sDig[k] != digere()) {
                if (vramDif++ == 0) {
                    printf("  o primeiro passo com a VRAM diferente: %u\n", (unsigned)k);
                }
            }
            alvosDif += sAlvosPasso[k] != alvos_validos();
        }
        if (k % 200 == 199) {
            for (pg = 0; pg < 512; pg++) {
                ruins += !hash_confere(pg);
            }
        }
    }
    printf("sorteio chave %d: %u passos, %u pedaços, %u pulos (%u KB), %u divergências, %u conferidos; %u passos com a VRAM "
           "diferente, %u com os alvos diferentes, %u hashes de página guardados errados\n", chave, (unsigned)PASSOS,
           (unsigned)sEi.pedacos, (unsigned)sEi.pulados, (unsigned)(sEi.bytesPulados >> 10), (unsigned)sEi.divergencias,
           (unsigned)sEi.conferidos, (unsigned)vramDif, (unsigned)alvosDif, (unsigned)ruins);
    if (chave != 0) {
        sprintf(m, "chave %d", chave);
        if (vramDif != 0) falha(m, "a VRAM difere da de sem a chave");
        if (alvosDif != 0) falha(m, "os alvos válidos diferem");
        if (sEi.pulados == 0) falha(m, "nenhum pulo: o sorteio não exercitou a chave");
        if (sEi.divergencias != 0) falha(m, "divergências");
        if (chave == 2 && sEi.conferidos != sEi.pulados) falha(m, "pulos não conferidos");
    }
    if (ruins != 0) {
        sprintf(m, "chave %d", chave);
        falha(m, "hash de página guardado diferente do conteúdo");
    }
}

int main(void) {
    uint32_t i;
    tables_init();
    sSemente = 1;
    for (i = 0; i < (1u << 20); i++) {
        sBase[i] = sorteia() * 2654435761u ^ sorteia();
    }
    for (i = 0; i < sizeof(sOrigBase) / 4; i++) {
        ((uint32_t *)sOrigBase)[i] = sorteia() * 2246822519u ^ sorteia();
    }
    /* o bloco do pixel: o ei_bloco tem de dar o bloco onde o vram_rw escreve, em todos os formatos */
    {
        static const uint32_t ps[] = {0x00, 0x01, 0x02, 0x0A, 0x13, 0x14, 0x1B, 0x24, 0x2C, 0x30, 0x31, 0x32, 0x3A};
        uint32_t erros = 0, k;
        for (k = 0; k < 20000; k++) {
            uint32_t psm = ps[sorteia() % 13], bp = sorteia() % 0x4000, bw = sorteia() % 12, x = sorteia() % 2048, y = sorteia() % 2048;
            uint32_t w, b = ei_bloco(bp, bw, psm, x, y);
            memset(sVram, 0, sizeof(sVram));
            vram_rw(bp, bw, psm, x, y, 1, 0xFFFFFFFFu);
            for (w = 0; w < (1u << 20) && sVram[w] == 0; w++) {
            }
            if (w == (1u << 20) || (w >> 6) != b) {
                erros++;
            }
        }
        printf("bloco do pixel: 20000 pixels sorteados, %u no bloco errado\n", (unsigned)erros);
        if (erros) falha("bloco do pixel", "o ei_bloco difere do vram_rw");
    }
    /* (o vram_rw acima rodou com a chave desligada: sEi.tab NULL) */
    caso("repetido", c_repetido, 1, 1, 0, 1);
    caso("outro conteúdo", c_outro_conteudo, 1, 0, 0, 1);
    caso("outro destino", c_outro_destino, 1, 0, 0, 1);
    caso("outro formato", c_outro_formato, 1, 0, 0, 1);
    caso("vram_rw no meio", c_vram_rw, 1, 0, 0, 1);
    caso("sobreposto", c_sobreposto, 1, 0, 0, 1);
    caso("outro quadro", c_outro_quadro, 1, 0, 0, 1);
    caso("alvo válido", c_alvo_valido, 1, 0, 0, 1);
    caso("alvo inválido", c_alvo_invalido, 1, 1, 0, 1);
    caso("estado", c_estado, 1, 0, 0, 1);
    caso("marca", c_marca, 1, 0, 0, 1);
    caso("pedaços", c_pedacos, 1, 16 + 4, 0, 1);
    caso("vram_rw entre pedaços", c_externa_entre, 1, 14, 0, 1);
    caso("conferência sem ela", c_conferencia, 1, 1, 0, 0);
    caso("conferência", c_conferencia, 2, 1, 1, 1);
    caso("conferência igual", c_conferencia_igual, 2, 1, 0, 1);
    sorteio(0);
    sorteio(1);
    sorteio(2);
    printf(sFalhas ? "%d falhas\n" : "tudo certo\n", sFalhas);
    return sFalhas != 0;
}
