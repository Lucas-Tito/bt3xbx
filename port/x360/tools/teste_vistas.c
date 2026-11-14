/* (BT3_VISTAS_UNICO) A decisão de reaproveitar os vértices e os índices de um lote da VU1 (port/x360/include/vu_origem.h e
   vistas_unico.h) numa simulação da gravação, sem jogo e sem XDK. Roda pelo teste_vistas.sh, que também o vê falhar com a
   decisão estragada.

   O modelo: a memória do jogo (ram), a vu.mem (mem), o buffer de passagem do VIF, os três caminhos do Unpack (a cópia
   direta, a cópia pelo buffer de passagem e o caminho geral com CL > WL, que pula quadwords e muda os bytes), o
   interpretador (escreve onde quiser) e a gravação de um lote como o gs_draw.c a faz: a decisão (vo_consulta, vv_decide),
   e, sem reaproveitar, os índices da tira (sem os triângulos marcados, no vu6 e nos destroços) e a cópia (os 48 bytes, ou a
   posição e a cor do vu6) nos buffers de um de três jogos, com a junção ao desenho anterior de mesmo estado (vv_contiguo).
   A prova, em todo quadro: cada desenho lê, pelos índices, exatamente os vértices que os lotes dele mandaram, na ordem, como
   a cópia de cada um os teria gravado (o esperado é calculado da mem na hora do lote, sem a decisão).
   1. Casos feitos à mão, com a decisão esperada: o mesmo ponteiro da vu.mem e a mesma contagem com outra origem; a mesma
      origem em outra vista e a segunda camada do toon (reaproveitam); a região de dois Unpack; o buffer de passagem com
      outro conteúdo; o interpretador no meio; a sobrescrita do meio e da última quadword; o quadro novo; o descarte (as
      contagens voltam no mesmo jogo); outra contagem e outro tipo com a mesma origem; a escrita do jogo numa palavra da
      marca (recusa pela marca) e fora dela (recusa e divergência contada na conferência total; sem ela, o limite
      conhecido, mostrado); o número que saiu do anel; a junção com um lote reaproveitado.
   2. Quadros aleatórios: quatro vistas de uma cena (objetos com origem fixa, uma ou duas camadas, vu6, destroços), os
      Unpack por todos os caminhos, a memória do jogo mudando entre os quadros, com e sem a conferência total, e com uma
      tabela pequena (cheia).
   3. (14/11/2026) Só nos quadros divididos: o quadro de uma vista começa parado (vv_quadro, vo_ativa(0): o gs_vu1.c não anota
      o Unpack) e o marcador do quadro dividido o liga (vv_dividido, vo_ativa(1)). Casos à mão (a segunda camada do toon não
      reaproveita no quadro de uma vista; reaproveita depois do marcador; a consulta parada, também a lembrada, dá NULL; o
      Unpack do trecho parado não deixa a origem antiga valer depois do marcador) e quadros aleatórios com quadros de uma
      vista e de quatro misturados. O VT_DIVIDIDO do vistas_turno.h é o mesmo VV_MARCA_DIVIDIDO e fica fora dos marcadores
      do turno.
   Saída 0: tudo certo. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../include/vu_origem.h"
#include "../include/vistas_unico.h"
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../include/vistas_turno.h" /* (só as constantes dos marcadores) */
#pragma GCC diagnostic pop

static uint32_t sSem = 20261113u;
static uint32_t al(void) {
    sSem = sSem * 1664525u + 1013904223u;
    return sSem >> 8;
}

#define RAM (1u << 18)
#define CAPV 30000u
#define CAPI 90000u
#define MAXD 20000u
static unsigned char ram[RAM];
static unsigned char mem[16384];
static unsigned char passagem[16384];
static VuOrigem sOrig;
static uint32_t bufV[3][CAPV * 12], bufI[3][CAPI];
static int jogo;
static uint32_t nv, ni;
static VvEntrada tabGrande[4096], tabPequena[32];
static uint64_t somas[4096];
static VuVistas vv;
static int ligado = 1;

typedef struct {
    uint32_t first, count, estado, eIni;
} Des;
static Des des[MAXD];
static uint32_t nd;
static uint32_t *esperado; /* 12 palavras por índice de cada desenho */
static uint32_t ne;
static unsigned falhas, cortes, quadrosVerif;

#define FALHA(...) do { fprintf(stderr, "FALHA: " __VA_ARGS__); fprintf(stderr, "\n"); falhas++; } while (0)

/* ---- os Unpack ---- */
static void up_direta(uint32_t addr, uint32_t n, uint32_t off) {
    uint32_t k;
    for (k = 0; k < n; k++) {
        memcpy(&mem[((addr + k) & 0x3FF) * 16], &ram[off + k * 16], 16);
    }
    if (sOrig.ativa) {
        vo_unpack(&sOrig, addr, n, &ram[off], 1);
    }
}
static void up_passagem(uint32_t addr, uint32_t n, uint32_t off) {
    uint32_t k;
    memcpy(passagem, &ram[off], n * 16);
    for (k = 0; k < n; k++) {
        memcpy(&mem[((addr + k) & 0x3FF) * 16], &passagem[k * 16], 16);
    }
    if (sOrig.ativa) {
        vo_unpack(&sOrig, addr, n, passagem, 0);
    }
}
/* o caminho geral: CL quadwords escritas, WL - CL puladas (com CL < WL aqui), os bytes mudados (a máscara, a linha) */
static void up_geral(uint32_t addr, uint32_t n, uint32_t off, uint32_t cl, uint32_t wl) {
    uint32_t k, a = addr, cyc = 0, j;
    for (k = 0; k < n; k++) {
        for (j = 0; j < 16; j++) {
            mem[(a & 0x3FF) * 16 + j] = (unsigned char)(ram[off + k * 16 + j] ^ 0x5A);
        }
        if (sOrig.ativa) {
            vo_apaga(&sOrig, a);
        }
        a++;
        if (++cyc == cl) {
            a += wl - cl;
            cyc = 0;
        }
    }
}
static void interp(void) {
    uint32_t k, n = 1 + al() % 6;
    for (k = 0; k < n; k++) {
        uint32_t q = al() % 1024;
        memset(&mem[q * 16 + (al() % 4) * 4], (int)(al() & 0xFF), 4);
    }
    vo_invalida(&sOrig);
}

/* ---- a gravação de um lote (o GsGpu_DrawVu* do gs_draw.c) ---- */
static void converte(int tipo, const uint32_t *vin, uint32_t *o) {
    if (tipo == VV_TIPO_VU6) {
        memcpy(o, vin, 16);
        memcpy(o + 4, vin + 8, 16);
        memset(o + 8, 0, 16);
    } else {
        memcpy(o, vin, 48);
    }
}
static int marcado(int tipo, int marcas, const uint32_t *w, uint32_t i) {
    uint32_t passo = tipo == VV_TIPO_VU6 ? 16 : 12;
    return (tipo == VV_TIPO_VU6 || marcas) && (w[(i + 2) * passo + 3] & 0xFFFF) != 0;
}
static unsigned sReusos, sLotes;
/* devolve 1 se reaproveitou, 0 se copiou, -1 se não coube ou não desenhou */
static int lote(int tipo, int marcas, uint32_t q0, uint32_t count, uint32_t estado) {
    uint32_t passo = tipo == VV_TIPO_VU6 ? 16 : 12, nq = count * passo / 4, nw = nq * 4, i, k, first, icount, lo, hi;
    uint32_t *w, eIni = ne;
    const void *src = NULL;
    const VvEntrada *e = NULL;
    VvEntrada *vaga = NULL;
    uint64_t soma = 0;
    int reuso, tchave = tipo == VV_TIPO_VU6 ? VV_TIPO_VU6 : marcas ? VV_TIPO_48M : VV_TIPO_48;
    if (q0 + nq > 1024 || count < 3) {
        return -1;
    }
    w = (uint32_t *)&mem[q0 * 16];
    sLotes++;
    /* o esperado, direto da mem */
    for (i = 0; i + 2 < count; i++) {
        if (marcado(tipo, marcas, w, i)) {
            continue;
        }
        for (k = 0; k < 3; k++) {
            converte(tipo, &w[(i + k) * passo], &esperado[ne]);
            ne += 12;
        }
    }
    if (ligado) {
        src = vo_consulta_lembra(&sOrig, q0, nq);
        e = vv_decide(&vv, src, vv_chave(nq, tchave), w, nw, count, bufV[jogo], bufI[jogo], nv, ni, &vaga, &soma);
    }
    if (e != NULL) {
        first = e->first;
        icount = e->icount;
        lo = e->lo;
        hi = e->hi;
        reuso = 1;
        sReusos++;
    } else {
        uint32_t base = nv;
        if (nv + count > CAPV || ni + (count - 2) * 3 > CAPI || nd == MAXD) {
            cortes++;
            ne = eIni;
            return -1;
        }
        first = ni;
        lo = 0xFFFFFFFFu;
        hi = 0;
        for (i = 0; i + 2 < count; i++) {
            if (marcado(tipo, marcas, w, i)) {
                continue;
            }
            for (k = 0; k < 3; k++) {
                bufI[jogo][ni++] = base + i + k;
            }
            if (base + i < lo) lo = base + i;
            if (base + i + 2 > hi) hi = base + i + 2;
        }
        icount = ni - first;
        if (icount == 0 && tipo == VV_TIPO_VU6) { /* (o vu6 volta antes da cópia) */
            return -1;
        }
        for (i = 0; i < count; i++) {
            converte(tipo, &w[i * passo], &bufV[jogo][(base + i) * 12]);
        }
        nv += count;
        if (ligado) {
            vv_grava(&vv, vaga, src, vv_chave(nq, tchave), w, nw, soma, base, first, icount, lo, hi, nv, ni);
        }
        reuso = 0;
    }
    /* a faixa guardada é a dos índices do lote */
    if (icount != 0) {
        uint32_t mn = 0xFFFFFFFFu, mx = 0;
        for (k = 0; k < icount; k++) {
            uint32_t x = bufI[jogo][first + k];
            if (x < mn) mn = x;
            if (x > mx) mx = x;
        }
        if (mn != lo || mx != hi) {
            FALHA("faixa %u..%u, os índices dão %u..%u", lo, hi, mn, mx);
        }
    }
    if (icount * 12 != ne - eIni) {
        FALHA("lote com %u índices, o esperado tem %u", icount, (ne - eIni) / 12);
        ne = eIni;
        return -1;
    }
    if (nd > 0 && des[nd - 1].estado == estado && (!ligado || vv_contiguo(des[nd - 1].first, des[nd - 1].count, first))) {
        des[nd - 1].count += icount;
    } else {
        des[nd].first = first;
        des[nd].count = icount;
        des[nd].estado = estado;
        des[nd].eIni = eIni;
        nd++;
    }
    return reuso;
}

/* a prova do quadro: cada desenho lê, pelos índices, o que os lotes dele mandaram */
static void verifica(const char *onde) {
    uint32_t d, j;
    for (d = 0; d < nd; d++) {
        for (j = 0; j < des[d].count; j++) {
            uint32_t x = bufI[jogo][des[d].first + j];
            if (x >= nv || memcmp(&bufV[jogo][x * 12], &esperado[des[d].eIni + j * 12], 48) != 0) {
                FALHA("%s: desenho %u, índice %u: o vértice gravado não é o que o lote mandou", onde, d, j);
                return;
            }
        }
    }
    quadrosVerif++;
}
static void quadro_novo(void) {
    jogo = (jogo + 1) % 3;
    nv = ni = 0;
    nd = 0;
    ne = 0;
    if (ligado) {
        vv_novo_quadro(&vv);
    }
}
/* (14/11/2026) o começo de um quadro na gravação (vu_direto_proximo): parado, ou ligado com o sempre */
static void quadro_vistas(int sempre) {
    jogo = (jogo + 1) % 3;
    nv = ni = 0;
    nd = 0;
    ne = 0;
    vo_ativa(&sOrig, vv_quadro(&vv, sempre));
}
/* o marcador do quadro dividido (GsGpu_Native) */
static void marcador_dividido(void) {
    if (vv_dividido(&vv)) {
        vo_ativa(&sOrig, 1);
    }
}
static void descarte(void) { /* (desenho_descarta: as contagens voltam no mesmo jogo, sem quadro novo) */
    nv = ni = 0;
    nd = 0;
    ne = 0;
}

static void enche(uint32_t off, uint32_t nbytes, int marcas, uint32_t passo) {
    uint32_t k;
    for (k = 0; k < nbytes; k += 4) {
        uint32_t x = al() ^ (al() << 8);
        memcpy(&ram[off + k], &x, 4);
    }
    if (marcas) { /* (um em cada três vértices marcado) */
        for (k = 3 * 4; k < nbytes; k += passo * 4) {
            uint32_t x = al() % 3 == 0 ? 1u : 0x10000u;
            memcpy(&ram[off + k], &x, 4);
        }
    }
}

static void espera(int obtido, int quer, const char *caso) {
    if (obtido != quer) {
        FALHA("%s: %s, esperado %s", caso, obtido == 1 ? "reaproveitou" : obtido == 0 ? "copiou" : "não desenhou",
              quer == 1 ? "reaproveitar" : "copiar");
    }
}

static void casos(void) {
    uint32_t A = 0x1000, B = 0x3000, C = 0x5000, q0 = 21, n = 20, nq = 60;
    uint32_t div0, x;
    vo_inicia(&sOrig);
    vv_inicia(&vv, tabGrande, NULL, 4096);
    enche(A, 4096, 0, 12);
    enche(B, 4096, 0, 12);
    enche(C, 4096, 1, 16);
    quadro_novo();

    up_direta(q0, nq, A);
    espera(lote(VV_TIPO_48, 0, q0, n, 1), 0, "primeira vez");
    espera(lote(VV_TIPO_48, 0, q0, n, 2), 1, "segunda camada do toon");
    up_direta(q0, nq, B);
    espera(lote(VV_TIPO_48, 0, q0, n, 1), 0, "o mesmo ponteiro da vu.mem e a mesma contagem, outra origem");
    up_direta(q0 - 5, nq + 5, A - 80); /* (outra vista: o cabeçalho e os vértices num Unpack só) */
    espera(lote(VV_TIPO_48, 0, q0, n, 3), 1, "a mesma origem em outra vista");
    up_direta(q0, 30, A);
    up_direta(q0 + 30, 30, A + 480);
    espera(lote(VV_TIPO_48, 0, q0, n, 1), 0, "a região de dois Unpack");
    up_passagem(q0, nq, A);
    espera(lote(VV_TIPO_48, 0, q0, n, 1), 0, "o buffer de passagem");
    memcpy(&ram[0xB000], &ram[A], nq * 16); /* (A com uma palavra fora da marca diferente) */
    x = 0xFEEDFACEu;
    memcpy(&ram[0xB000 + 16 * 9], &x, 4);
    up_passagem(q0, nq, 0xB000);
    espera(lote(VV_TIPO_48, 0, q0, n, 1), 0, "o buffer de passagem com outro conteúdo");
    up_direta(q0, nq, A);
    interp();
    espera(lote(VV_TIPO_48, 0, q0, n, 1), 0, "o interpretador no meio");
    up_direta(q0, nq, A);
    up_direta(q0 + 31, 1, B);
    espera(lote(VV_TIPO_48, 0, q0, n, 1), 0, "a sobrescrita do meio");
    memcpy(&ram[0x9000], &ram[A + (nq - 1) * 16], 16); /* (a última quadword com outra primeira palavra: a marca igual) */
    x = 0x0BADF00Du;
    memcpy(&ram[0x9000], &x, 4);
    up_direta(q0, nq, A);
    up_direta(q0 + nq - 1, 1, 0x9000);
    espera(lote(VV_TIPO_48, 0, q0, n, 1), 0, "a sobrescrita da última quadword");
    up_direta(q0, nq, A);
    up_geral(q0 + 7, 2, B, 1, 2);
    espera(lote(VV_TIPO_48, 0, q0, n, 1), 0, "o caminho geral no meio");
    up_direta(q0, nq, A);
    espera(lote(VV_TIPO_48, 0, q0, n - 1, 1), 0, "a mesma origem com outra contagem");
    for (x = 0; x < 4096; x += 4) { /* (palavras todas iguais: a marca não distingue a contagem) */
        uint32_t c = 0x3F800000u;
        memcpy(&ram[0xD000 + x], &c, 4);
    }
    up_direta(q0, nq, 0xD000);
    espera(lote(VV_TIPO_48, 0, q0, n, 1), 0, "palavras iguais");
    up_direta(q0, nq, 0xD000);
    espera(lote(VV_TIPO_48, 0, q0, n - 2, 1), 0, "palavras iguais, outra contagem");
    up_direta(q0, n * 4, C);
    espera(lote(VV_TIPO_48, 0, q0, n * 4 / 3, 1), 0, "a origem do vu6 lida como 48 bytes");
    up_direta(q0, n * 4, C);
    espera(lote(VV_TIPO_VU6, 0, q0, n, 1), 0, "a mesma origem com outro tipo");
    up_direta(q0, n * 4, C);
    espera(lote(VV_TIPO_VU6, 0, q0, n, 4), 1, "vu6 com marcas, de novo");
    up_direta(q0 + 100, n * 4, C);
    espera(lote(VV_TIPO_VU6, 0, q0 + 100, n, 5), 1, "vu6 com marcas, outra vista");
    up_direta(q0, nq, A);
    espera(lote(VV_TIPO_48, 1, q0, n, 6), 0, "destroços (a mesma origem, outra leitura das marcas)");
    verifica("casos, quadro 1");

    quadro_novo();
    up_direta(q0, nq, B);
    espera(lote(VV_TIPO_48, 0, q0, n, 1), 0, "quadro novo, outra origem no começo do buffer");
    up_direta(q0, nq, A);
    espera(lote(VV_TIPO_48, 0, q0, n, 1), 0, "quadro novo, a origem do quadro anterior");
    verifica("casos, quadro 2");
    descarte();
    enche(0xE000, 4096, 0, 12);
    up_direta(q0, 2 * nq, 0xE000);
    espera(lote(VV_TIPO_48, 0, q0, 2 * n, 1), 0, "descarte, outra origem no começo do buffer");
    up_direta(q0, nq, A);
    espera(lote(VV_TIPO_48, 0, q0, n, 1), 0, "descarte, a origem de antes dele");
    verifica("casos, descarte");

    /* a escrita do jogo na origem dentro do quadro (fora da regra do PS2) */
    quadro_novo();
    up_direta(q0, nq, A);
    espera(lote(VV_TIPO_48, 0, q0, n, 1), 0, "antes da escrita");
    x = 0xDEADBEEFu;
    memcpy(&ram[A], &x, 4); /* (a primeira palavra: da marca) */
    up_direta(q0, nq, A);
    espera(lote(VV_TIPO_48, 0, q0, n, 2), 0, "a escrita numa palavra da marca");
    if (vv.marcaDif != 1) FALHA("a marca não contou a recusa (%u)", vv.marcaDif);
    verifica("casos, marca");

    /* a mesma escrita fora da marca, com a conferência total */
    vv_inicia(&vv, tabGrande, somas, 4096);
    quadro_novo();
    up_direta(q0, nq, A);
    espera(lote(VV_TIPO_48, 0, q0, n, 1), 0, "conferência: antes da escrita");
    up_direta(q0, nq, A);
    espera(lote(VV_TIPO_48, 0, q0, n, 2), 1, "conferência: a mesma origem sem escrita");
    x = 0x12345678u;
    memcpy(&ram[A + 16 * 7 + 4], &x, 4);
    div0 = vv.divergencias;
    up_direta(q0, nq, A);
    espera(lote(VV_TIPO_48, 0, q0, n, 3), 0, "conferência: a escrita fora da marca");
    if (vv.divergencias != div0 + 1) FALHA("a conferência total não contou a divergência");
    verifica("casos, conferência");

    /* sem a conferência total, a escrita fora da marca passa: o limite conhecido (só fora da regra do PS2) */
    vv_inicia(&vv, tabGrande, NULL, 4096);
    quadro_novo();
    up_direta(q0, nq, A);
    lote(VV_TIPO_48, 0, q0, n, 1);
    x = 0x87654321u;
    memcpy(&ram[A + 16 * 7 + 4], &x, 4);
    up_direta(q0, nq, A);
    printf("limite conhecido (sem a conferência total, o jogo escrevendo fora da marca dentro do quadro): %s\n",
           lote(VV_TIPO_48, 0, q0, n, 2) == 1 ? "reaproveita" : "copia");
    quadro_novo();

    /* o número que saiu do anel: o anel guarda, na vaga dele, um Unpack que apontaria para a origem de A */
    up_direta(q0, nq, A);
    espera(lote(VV_TIPO_48, 0, q0, n, 1), 0, "anel: A");
    memcpy(&ram[B], &ram[A], nq * 16); /* B: A com uma palavra fora da marca diferente */
    x = 0xCAFEF00Du;
    memcpy(&ram[B + 16 * 9], &x, 4);
    up_direta(q0, nq, B);
    for (x = 0; x < VO_ANEL - 1; x++) {
        up_direta(600 + x % 50, 1, C + x * 16);
    }
    up_direta(q0 - 1, 1, A - 16); /* (o número do de B mais VO_ANEL: addr q0 - 1, src A - 16) */
    espera(lote(VV_TIPO_48, 0, q0, n, 1), 0, "anel: B depois de o número dele sair");
    verifica("casos, anel");

    /* a junção: o lote reaproveitado não continua os índices do desenho anterior de mesmo estado */
    quadro_novo();
    up_direta(q0, nq, A);
    lote(VV_TIPO_48, 0, q0, n, 7);
    up_direta(q0, nq, B);
    lote(VV_TIPO_48, 0, q0, n, 8);
    up_direta(q0, nq, A);
    espera(lote(VV_TIPO_48, 0, q0, n, 8), 1, "junção com um lote reaproveitado");
    verifica("casos, junção");

    /* (14/11/2026) só nos quadros divididos */
    if (VT_DIVIDIDO != VV_MARCA_DIVIDIDO || (VT_DIVIDIDO >= VT_MARCA && VT_DIVIDIDO < VT_MARCA_FIM)) {
        FALHA("o marcador do quadro dividido (0x%x) não é o do vistas_unico.h ou cai nos do turno", (unsigned)VT_DIVIDIDO);
    }
    quadro_vistas(0);
    div0 = vv.lotes;
    up_direta(q0, nq, A);
    espera(lote(VV_TIPO_48, 0, q0, n, 1), 0, "uma vista: primeira camada");
    espera(lote(VV_TIPO_48, 0, q0, n, 2), 0, "uma vista: a segunda camada do toon não reaproveita");
    if (vv.lotes != div0) FALHA("uma vista: a decisão parada contou %u lotes (o diário diria que ela rodou)", vv.lotes - div0);
    if (vo_consulta_lembra(&sOrig, q0, nq) != NULL) FALHA("uma vista: a consulta parada achou origem");
    verifica("casos, uma vista");
    quadro_vistas(0);
    marcador_dividido();
    up_direta(q0, nq, A);
    espera(lote(VV_TIPO_48, 0, q0, n, 1), 0, "dividido: primeira camada");
    espera(lote(VV_TIPO_48, 0, q0, n, 2), 1, "dividido: a segunda camada do toon reaproveita");
    if (vo_consulta_lembra(&sOrig, q0, nq) == NULL) FALHA("dividido: a consulta não achou a origem");
    vo_ativa(&sOrig, 0); /* (a lembrança da consulta não vale parada) */
    if (vo_consulta_lembra(&sOrig, q0, nq) != NULL) FALHA("parada: a consulta lembrada achou origem");
    verifica("casos, dividido");
    /* o Unpack do trecho parado: a quadword fica com o número antigo, que não pode valer depois do marcador */
    memcpy(&ram[B], &ram[A], nq * 16); /* B: A com uma palavra fora da marca diferente */
    x = 0x5EED5EEDu;
    memcpy(&ram[B + 16 * 11 + 8], &x, 4);
    quadro_vistas(1);
    up_direta(q0, nq, A);
    espera(lote(VV_TIPO_48, 0, q0, n, 1), 0, "volta: A num quadro com o sempre");
    quadro_vistas(0);
    up_direta(q0, nq, B); /* (parado: não anotado) */
    marcador_dividido();
    espera(lote(VV_TIPO_48, 0, q0, n, 1), 0, "volta: B do trecho parado, depois do marcador");
    up_direta(q0, nq, A);
    espera(lote(VV_TIPO_48, 0, q0, n, 1), 0, "volta: A depois de B (a origem de B não pode ter ficado como a de A)");
    verifica("casos, volta");
    vo_ativa(&sOrig, 1);
    vv.ativo = 1;
}

/* ---- os quadros aleatórios ---- */
typedef struct {
    uint32_t off, count, marcas, duas;
    int tipo;
} Obj;
#define NOBJ 48
static Obj obj[NOBJ];

static void cena(void) {
    uint32_t i, off = 0x10000;
    for (i = 0; i < NOBJ; i++) {
        Obj *o = &obj[i];
        o->tipo = al() % 5 == 0 ? VV_TIPO_VU6 : VV_TIPO_48;
        o->count = 3 + al() % 70;
        o->marcas = o->tipo == VV_TIPO_48 && al() % 5 == 0;
        o->duas = o->tipo == VV_TIPO_48 && !o->marcas && al() % 2 == 0;
        o->off = off + 80; /* (5 quadwords de cabeçalho antes) */
        enche(off, 80 + o->count * 64, o->marcas || o->tipo == VV_TIPO_VU6, o->tipo == VV_TIPO_VU6 ? 16 : 12);
        off += 80 + o->count * 64 + 16 * (al() % 4);
    }
}

static void quadros(unsigned n, int conf, VvEntrada *tab, uint32_t tam, int mistura) {
    unsigned f, v, i, nvistas;
    vo_inicia(&sOrig);
    vv_inicia(&vv, tab, conf ? somas : NULL, tam);
    vv.quadros = 7;
    vv_zera(&vv);
    if (vv.quadros != 0) FALHA("vv_zera não zerou");
    for (f = 0; f < n; f++) {
        nvistas = 4;
        if (mistura) { /* (quadros de uma vista e divididos misturados: parado, ou ligado no marcador) */
            nvistas = al() % 3 == 0 ? 4 : 1;
            quadro_vistas(0);
        } else {
            quadro_novo();
        }
        if (f % 7 == 3) { /* (o jogo muda a origem entre os quadros) */
            Obj *o = &obj[al() % NOBJ];
            enche(o->off, o->count * 64, o->marcas || o->tipo == VV_TIPO_VU6, o->tipo == VV_TIPO_VU6 ? 16 : 12);
        }
        for (v = 0; v < 4; v++) {
            uint32_t top = (v & 1) ? 0 : 340;
            if (mistura && v == 0 && nvistas == 4) {
                up_direta(top, 30, obj[al() % NOBJ].off); /* (algo do quadro antes do marcador) */
                marcador_dividido();
            }
            if (v >= nvistas) {
                break;
            }
            up_geral(0, 24, 0x100 * (v + 1), 1, 1 + al() % 2); /* (as constantes da vista) */
            for (i = 0; i < NOBJ; i++) {
                Obj *o = &obj[i];
                uint32_t passo = o->tipo == VV_TIPO_VU6 ? 16 : 12, nq = o->count * passo / 4, q0 = top + 5, r = al() % 100;
                if (al() % 100 < 15 || q0 + nq > 1024) {
                    continue; /* (fora da vista) */
                }
                if (r < 70) {
                    up_direta(top, nq + 5, o->off - 80);
                } else if (r < 78) {
                    up_direta(top, 5, o->off - 80);
                    up_direta(q0, nq / 2, o->off);
                    up_direta(q0 + nq / 2, nq - nq / 2, o->off + nq / 2 * 16);
                } else if (r < 86) {
                    up_passagem(q0, nq, o->off);
                } else if (r < 91) {
                    up_geral(q0, nq, o->off, 1, 1);
                } else if (r < 96) {
                    up_direta(q0, nq, o->off);
                    up_direta(q0 + al() % nq, 1, obj[(i + 1) % NOBJ].off);
                } else {
                    up_direta(q0, nq, o->off);
                    interp();
                }
                lote(o->tipo, (int)o->marcas, q0, o->count, (i / 3) * 4 + (al() % 3 == 0));
                if (o->duas) {
                    lote(o->tipo, 0, q0, o->count, 1000 + i);
                }
                top = top == 0 ? 340 : 0;
            }
        }
        verifica("quadros");
        if (falhas) {
            return;
        }
    }
}

int main(void) {
    esperado = (uint32_t *)malloc((size_t)CAPI * 12 * sizeof(uint32_t));
    if (esperado == NULL) {
        return 2;
    }
    casos();
    printf("casos: %u lotes, %u reaproveitados, %u falhas\n", sLotes, sReusos, falhas);
    if (falhas == 0) {
        unsigned l0 = sLotes, r0 = sReusos;
        cena();
        quadros(300, 0, tabGrande, 4096, 0);
        printf("quadros: %u lotes, %u reaproveitados (%u vértices e %u índices poupados), %u sem origem única, %u sem vaga, "
               "%u recusas pela marca\n", sLotes - l0, sReusos - r0, vv.vertsPoupados, vv.idxPoupados, vv.semOrigem,
               vv.semVaga, vv.marcaDif);
        if (sReusos - r0 < (sLotes - l0) / 3) FALHA("reaproveitou pouco: %u de %u", sReusos - r0, sLotes - l0);
        l0 = sLotes;
        r0 = sReusos;
        quadros(200, 1, tabGrande, 4096, 0);
        printf("quadros com a conferência total: %u lotes, %u reaproveitados, %u conferidos, %u divergências\n",
               sLotes - l0, sReusos - r0, vv.conferidos, vv.divergencias);
        if (vv.conferidos == 0 || vv.divergencias != 0) FALHA("conferência total: %u conferidos, %u divergências",
                                                              vv.conferidos, vv.divergencias);
        quadros(100, 0, tabPequena, 32, 0);
        printf("quadros com a tabela de 32: %u sem vaga\n", vv.semVaga);
        if (vv.semVaga == 0) FALHA("a tabela pequena não encheu");
        l0 = sLotes;
        r0 = sReusos;
        quadros(300, 1, tabGrande, 4096, 1);
        printf("quadros de uma vista e divididos misturados (só nos divididos): %u lotes, %u reaproveitados, %u quadros com "
               "ele ligado de 300, %u conferidos, %u divergências\n", sLotes - l0, sReusos - r0, vv.quadrosAtivos,
               vv.conferidos, vv.divergencias);
        if (vv.quadrosAtivos == 0 || vv.quadrosAtivos == 300 || sReusos == r0 || vv.divergencias != 0) {
            FALHA("mistura: %u quadros ligados, %u reaproveitados, %u divergências", vv.quadrosAtivos, sReusos - r0,
                  vv.divergencias);
        }
    }
    printf("%u quadros conferidos, %u cortes por espaço; %s\n", quadrosVerif, cortes, falhas ? "FALHA" : "tudo certo");
    return falhas ? 1 : 0;
}
