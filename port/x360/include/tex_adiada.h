/* (BT3_TEX_ADIADA=1, padrão 0) A cópia adiada dos envios de textura (gs_core.c: o envio_faixa32 adia, os leitores e as
   escritas parciais da VRAM materializam antes, e o fim de cada trabalho da gravação materializa o resto).

   O custo: no Tag Team em quatro vistas o jogo reveza texturas no mesmo endereço a cada vista e manda uns 4 MB de envios
   por quadro de luta; a cópia para a VRAM emulada (o envio_faixa32) custa uns 3,7 ms da gravação por quadro (perfil do
   console, 14/11), e de 70% a 78% dos bytes (a estimativa do BT3_ENVIO_ORIGEM, fora da janela) são reescritos por outro
   envio no mesmo quadro sem ninguém ler a VRAM no meio: com o BT3_ENVIO_ORIGEM o hash de página e o da paleta vêm da
   assinatura dos blocos, sem ler a VRAM, e as texturas já estão no cache.

   A unidade é a linha de cache que o envio_faixa32 escreve inteira: 8 pixels de largura por 4 linhas da faixa (128 bytes,
   32 palavras, meio bloco do PSMCT32). Adiar uma linha é guardar de onde ela viria (a origem da primeira das 4 linhas do
   grupo de 8 pixels e a largura da faixa, o passo entre as 4) no lugar de escrevê-la; uma linha pendente que outra faixa
   adiada cobre é só trocada (é esse o ganho: a cópia dela nunca acontece); materializar é escrever a linha como o
   envio_faixa32 a escreveria, com a origem de agora.

   Quando a origem vale: o envio_faixa32 só adia o que o Gs_Gif lê da memória do jogo pelo DMA (o DIRECT do vif, que vem
   da cadeia da lista, e o canal da GIF): sAd.origem é 1 só em volta dessas chamadas. Um pacote da GIF de outra origem (o
   XGKICK do interpretador da VU1, num buffer da pilha) é copiado na hora. A memória do jogo citada pela lista é a que o
   PS2 também lê durante o DMA: o jogo só a reescreve depois de esperar a gravação (Port_GsEspera nos pontos do PS2, o
   render_wait da entrega e do canal da GIF), e os REF pequenos que ele refaz antes (o CLUT) já vão copiados na entrega
   para a sCopia, que só muda na entrega seguinte (com o BT3_COPIA_ANTES, copia_antes.h, a cópia vem antes da primeira
   espera do Gfx_EndFrame, com a lista anterior ainda em gravação, e por isso em duas áreas alternadas: a de uma lista só
   volta a ser escrita na cópia da lista seguinte à seguinte, depois do fim do trabalho desta). Por isso o fim de cada trabalho da gravação (o run_chain de uma lista,
   o gif_corpo de uma transferência pelo canal da GIF) materializa tudo antes de o jogo ser solto: a origem é lida dentro
   do mesmo trabalho que a citou, como no caminho normal. A conferência abaixo mede se a origem mudou nesse meio.

   Quem lê ou escreve parte de uma linha materializa antes (toda a VRAM passa por funções do gs_core.c):
     - o vram_rw (leitura e escrita, todos os formatos), a linha do pixel;
     - o Gs_BlockPtr, as duas linhas do bloco; o origem_bloco (Gs_TexOrigem), as duas do bloco;
     - o Gs_PageHash quando de fato lê a página (não quando a memória do BT3_ENVIO_ORIGEM devolve o hash), a página;
     - o Gs_TexDecode, as páginas do retângulo da textura (e a página seguinte de cada uma: a textura pode começar no meio
       de uma página); o envio_igual_soma, as páginas;
     - as escritas que não são de linha inteira: o transfer_data fora das faixas (as pontas, os de 16, 8 e 4 bits), as
       páginas de cada trecho de linha; o envio_pixel, a linha de cada pixel;
     - o Gs_StateKeep materializa tudo; o Gs_StateBack esquece tudo (a VRAM inteira volta de outro lugar);
     - a conferência do BT3_ENVIO_PIXEL (a cópia da VRAM inteira) materializa tudo.
   Uma faixa copiada na hora (origem que não vale) escreve a linha inteira: a pendência dela é solta, sem materializar.
   As assinaturas, as gerações das páginas e o resto do transfer_data não mudam: só a escrita das linhas é adiada.

   BT3_TEX_ADIADA_CONFERE=1 (com a chave): ao adiar, a linha que o caminho normal escreveria vai para uma cópia de 4 MB
   (sAd.ref) e a VRAM recebe um veneno no lugar; ao materializar, a linha feita da origem de agora é comparada com a da
   cópia (a origem mudou entre o envio e o fim do trabalho, ou a materialização errou): a diferença conta divergência e a
   linha da cópia é a que fica (a imagem fica a do caminho normal). Um leitor sem o gancho leria o veneno: a imagem e os
   hashes saem diferentes da referência (as capturas). Só inteiros e memória; incluído no gs_core.c depois da sVram e das
   tabelas. O teste no host: port/x360/tools/teste_tex_adiada.sh. */
#ifndef TEX_ADIADA_H
#define TEX_ADIADA_H

#define AD_LINHAS 32768u /* as linhas de 128 bytes dos 4 MB */

/* quem materializou (o diário) */
enum { AD_VRAMRW, AD_BLOCO, AD_HASH, AD_DECODE, AD_ORIGEM, AD_IGUAL, AD_ESCRITA, AD_PIXEL, AD_FIM, AD_ESTADO, AD_N };

typedef struct TexAdiada {
    const uint32_t **src; /* AD_LINHAS: a origem da primeira das 4 linhas do grupo; NULL: a linha não está pendente */
    uint32_t *tw;         /* AD_LINHAS: a largura da faixa (o passo entre as 4 linhas, em pixels) */
    uint32_t *ref;        /* (a conferência) 4 MB: a linha que o caminho normal escreveu */
    uint8_t pg[512];      /* as linhas pendentes de cada página (0 a 64) */
    uint32_t total;       /* as linhas pendentes */
    int origem;           /* 1 enquanto o Gs_Gif lê memória do jogo citada pelo DMA */
    int confere;
    /* contadores do trecho */
    uint32_t adiadas, superadas, soltas, esquecidas, conferidas, divergencias, chamadasTudo;
    uint32_t mat[AD_N];
} TexAdiada;
static TexAdiada sAd;

#if defined(PORT_X360)
void __dcbt(int offset, const void *base);
void __dcbz128(int offset, void *base);
#define AD_PEDE(o, b) __dcbt((int)(o), (b))
#define AD_ZERA(d) __dcbz128(0, (d))
#elif defined(BT3_TESTE_TEX_ADIADA)
#define AD_PEDE(o, b) ((void)(o), (void)(b))
#define AD_ZERA(d) memset((d), 0xEE, 128) /* (o teste: uma palavra não escrita aparece) */
#else
#define AD_PEDE(o, b) ((void)(o), (void)(b))
#define AD_ZERA(d) ((void)(d))
#endif

/* a linha d como o envio_faixa32 a escreve: a linha r da faixa nas palavras (r / 2) * 16 + (r % 2) * 2 + {0, 1, 4, 5, 8, 9,
   12, 13} */
static void ad_escreve(uint32_t *d, const uint32_t *s, uint32_t tw) {
    uint32_t r;
    for (r = 0; r < 4; r++) {
        const uint32_t *sr = s + r * tw;
        uint32_t *dr = d + (r >> 1) * 16 + (r & 1) * 2;
        dr[0] = sr[0];
        dr[1] = sr[1];
        dr[4] = sr[2];
        dr[5] = sr[3];
        dr[8] = sr[4];
        dr[9] = sr[5];
        dr[12] = sr[6];
        dr[13] = sr[7];
    }
}

static void ad_veneno(uint32_t *d, uint32_t l) {
    uint32_t k;
    for (k = 0; k < 32; k++) {
        d[k] = 0x7F3A9C5Du ^ (l * 2654435761u) ^ (k * 40503u);
    }
}

/* adia a linha l (índice da linha de 128 bytes) com a origem s e o passo tw */
static void ad_adia(uint32_t l, const uint32_t *s, uint32_t tw) {
    if (sAd.src[l] == NULL) {
        sAd.pg[l >> 6]++;
        sAd.total++;
        sAd.adiadas++;
    } else {
        sAd.superadas++; /* a cópia da anterior nunca acontece */
    }
    sAd.src[l] = s;
    sAd.tw[l] = tw;
    if (sAd.confere) {
        ad_escreve(&sAd.ref[l << 5], s, tw);
        ad_veneno(&sVram[l << 5], l);
    }
}

/* escreve a linha pendente l; m: quem pediu */
static void ad_materializa(uint32_t l, int m) {
    const uint32_t *s = sAd.src[l];
    uint32_t *d = &sVram[l << 5];
    sAd.src[l] = NULL;
    sAd.pg[l >> 6]--;
    sAd.total--;
    sAd.mat[m]++;
    AD_ZERA(d);
    ad_escreve(d, s, sAd.tw[l]);
    if (sAd.confere) {
        sAd.conferidas++;
        if (memcmp(d, &sAd.ref[l << 5], 128) != 0) {
            sAd.divergencias++;
            memcpy(d, &sAd.ref[l << 5], 128); /* (vale o caminho normal) */
        }
    }
}

/* a linha l vai ser escrita inteira na hora (uma faixa de origem que não vale): a pendência sai sem materializar */
static void ad_solta(uint32_t l) {
    if (sAd.src[l] != NULL) {
        sAd.src[l] = NULL;
        sAd.pg[l >> 6]--;
        sAd.total--;
        sAd.soltas++;
    }
}

static void ad_pagina(uint32_t pg, int m) {
    uint32_t l;
    pg &= 511;
    if (sAd.pg[pg] == 0) {
        return;
    }
    for (l = pg << 6; l < (pg << 6) + 64; l++) {
        if (sAd.src[l] != NULL) {
            ad_materializa(l, m);
        }
    }
}

/* tudo (o fim de um trabalho da gravação, o StateKeep), com a origem da linha pendente seguinte pedida antes */
static void ad_tudo(int m) {
    uint32_t pg, l, prox = AD_LINHAS;
    if (sAd.total == 0) {
        return;
    }
    sAd.chamadasTudo++;
    for (pg = 0; pg < 512 && sAd.total != 0; pg++) {
        if (sAd.pg[pg] == 0) {
            continue;
        }
        for (l = pg << 6; l < (pg << 6) + 64; l++) {
            if (sAd.src[l] == NULL) {
                continue;
            }
            for (prox = l + 1; prox < (pg << 6) + 64 && sAd.src[prox] == NULL; prox++) {
            }
            if (prox < (pg << 6) + 64) {
                const uint32_t *ps = sAd.src[prox];
                uint32_t pt = sAd.tw[prox] * 4, r;
                for (r = 0; r < 4; r++) {
                    AD_PEDE(r * pt, ps);
                }
            }
            ad_materializa(l, m);
        }
    }
}

/* a VRAM inteira voltou de outro lugar (o StateBack): nada pendente vale */
static void ad_esquece(void) {
    if (sAd.total == 0) {
        return;
    }
    sAd.esquecidas += sAd.total;
    memset((void *)sAd.src, 0, AD_LINHAS * sizeof(sAd.src[0]));
    memset(sAd.pg, 0, sizeof(sAd.pg));
    sAd.total = 0;
}

/* as páginas que o retângulo (x0, y0, w, h) do buffer bp, bw, psm toca, e a seguinte de cada uma (o buffer pode começar no
   meio de uma página): as contas do vram_rw, com a coluna de fora (a página de um pixel é a do canto da célula de página
   dele, ou a seguinte) */
static void ad_ret(uint32_t bp, uint32_t bw, uint32_t psm, uint32_t x0, uint32_t y0, uint32_t w, uint32_t h, int m) {
    uint32_t pw, ph, ppl, x, y;
    if (sAd.total == 0 || w == 0 || h == 0) {
        return;
    }
    if (bw == 0) {
        bw = 1;
    }
    if ((psm & 0x30) == 0x30) {
        psm &= 0x0F;
    }
    switch (psm) {
    case 0x02: case 0x0A: pw = 64; ph = 64; ppl = bw; break;
    case 0x13: pw = 128; ph = 64; ppl = bw >> 1; break;
    case 0x14: pw = 128; ph = 128; ppl = bw >> 1; break;
    default: pw = 64; ph = 32; ppl = bw; break;
    }
    for (y = y0 & ~(ph - 1); y < y0 + h; y += ph) {
        for (x = x0 & ~(pw - 1); x < x0 + w; x += pw) {
            uint32_t pg = (bp >> 5) + (y / ph) * ppl + x / pw;
            ad_pagina(pg, m);
            ad_pagina(pg + 1, m);
        }
    }
}

#define AD_LINHA(l, m) do { if (sAd.total != 0 && sAd.src[(l)] != NULL) ad_materializa((l), (m)); } while (0)
#define AD_PAGINA(p, m) do { if (sAd.total != 0) ad_pagina((p), (m)); } while (0)
#define AD_RET(bp, bw, psm, x, y, w, h, m) do { if (sAd.total != 0) ad_ret((bp), (bw), (psm), (x), (y), (w), (h), (m)); } while (0)
#define AD_TUDO(m) do { if (sAd.total != 0) ad_tudo(m); } while (0)

#endif
