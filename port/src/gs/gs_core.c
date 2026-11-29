/*
 * Graphics Synthesizer, reference implementation in software.
 *
 * The game's drawing code runs unchanged and produces what it produced on the PS2: one DMA chain per frame on the
 * VIF1 channel, carrying GIF packets (register writes, primitives, texture uploads) for the GS and data for the
 * VU1 vertex programs. This file interprets the chain and draws the GS part into an ordinary RGBA image:
 *     DMA chain  ->  VIF1 commands  ->  GIF packets  ->  GS registers and vertices  ->  rasteriser.
 * It is the readable, dependency-free reference: screenshots for tests, and the specification by example for the
 * GPU renderer, which will take over from the "GS registers and vertices" stage.
 *
 * Not here yet: the VU1 vertex programs (3D models: their data is skipped), reading the frame buffer back as a
 * texture, mip-mapping, fog, dithering, bilinear filtering.
 * GS memory is emulated with its real layout (4 MB, pages / blocks / columns per pixel format): the game uploads
 * 4-bit and 8-bit textures as 32-bit images whose bytes are already arranged for the indexed formats, and it
 * draws into memory that it later uses as a texture, so uploads, textures, palettes and frame buffers must all
 * address the same memory the same way.
 *
 * Compiled with the host's float unit (this is not simulation code). BT3_GS=1 (or any value) enables the
 * software rasteriser; BT3_GS=gpu sends the primitives to the GPU back end (gs_gpu.c) and opens a window.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <pthread.h>
#include <string.h>
#include <time.h>
#include "gs_internal.h"
#include "../port_addr.h"

#define SURF_W 1024
#define SURF_H 1024

/* ------------------------------------------------------------------------------------------------ GS state */

typedef struct Target {
    uint32_t fbp;
    uint32_t *z;    /* depth, one word per pixel (kept outside GS memory) */
    unsigned drawn; /* pixels written since the last frame end */
} Target;

GsState gGs;
uint32_t gGsPageGen[512];
#if defined(PORT_BIG_ENDIAN) || defined(BT3_TESTE_VU1)
uint32_t gGsPageEpoch; /* (F5, etapa 8) bumped with every change to any gGsPageGen entry: texture_get remembers by it */
#endif
#ifdef BT3_GS_ESPERAS /* (gs_internal.h) */
void Port_GsEspera(void);
void Port_GsParar(void);
/* (F5, etapa 8, gravação) o tempo por família da thread de gravação (gs_internal.h) */
int gGsFam, gGsFamNaVu1;
uint64_t gGsFamTiques[GS_FAM_N];
uint32_t gGsFamVezes[GS_FAM_N];
uint64_t gGsFamBytes;
uint32_t gGsFamUnpVet[3];
#ifdef PORT_X360
double gGsFamTbMs = 49875.0; /* (o mftb do Xenon anda a uns 50 MHz; o Gs_FamTrecho mede a cada trecho) */
int gGsVuMede; /* (a VU1 por dentro, gs_internal.h) */
uint64_t gGsVuT;
uint32_t gGsFamVuVet[2];
uint64_t Gs_FamTique(void) {
    return __mftb();
}
double Gs_FamMs(uint64_t tiques) {
    return (double)tiques / gGsFamTbMs;
}
#else
uint64_t Gs_FamTique(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000u + (uint64_t)ts.tv_nsec;
}
double Gs_FamMs(uint64_t tiques) {
    return (double)tiques / 1e6;
}
#endif
#endif
#if defined(PORT_BIG_ENDIAN) || defined(BT3_TESTE_VU1)
#include "../../x360/src/gs/cortes_impl.h"
#endif
unsigned gGsFbUploads; /* bit 0 / 1: pixels were uploaded into display buffer 0 / 0x70 since the back end last looked */
unsigned gGsFrame;
#define gs gGs
#define Vertex GsVertex
#define sFrame gGsFrame
static int sGpu; /* 1: the GPU back end draws (BT3_GS=gpu), 0: the software rasteriser below */

static Target sTargets[16];
static int sTargetCount;
static unsigned sMissingTex;
static unsigned sPix[5]; /* per frame: outside scissor, failed alpha test, failed depth test, colour written, depth written */
static int sDrawFrom;       /* BT3_GS_FROM=<frame>: draw only from this frame on (the reference is slow) */
static int sProbeX = -1, sProbeY = -1;
static int sDumpFrame = -1; /* BT3_GS_DUMP=<frame>: list that frame's primitives */
static unsigned sStat[8]; /* per frame: DMA tags, VIF codes, DIRECT quadwords, GIF tags, register writes, vertices, image quadwords, unknown VIF */

/* ---- GS local memory: 4 MB. A buffer pointer counts 256-byte blocks, a buffer width counts 64 pixels. Where a
   pixel lives depends on its format: pages of 32 blocks, blocks in a format-specific order inside the page,
   "columns" inside the block. The tables are the hardware's; the two indexed ones are generated from their first
   column (odd columns exchange the two halves of every group of eight). ---- */
#ifdef PORT_X360
/* (F5, etapa 8, gravação, seção 18) alinhada a 128 bytes, uma linha de cache: o envio de 32 bits zera a linha inteira
   (dcbz128) antes de escrevê-la */
static uint32_t sVram[1 << 20] __attribute__((aligned(128)));
#else
static uint32_t sVram[1 << 20];
#endif
static const uint8_t kBlock32[4][8] = {{0, 1, 4, 5, 16, 17, 20, 21}, {2, 3, 6, 7, 18, 19, 22, 23}, {8, 9, 12, 13, 24, 25, 28, 29}, {10, 11, 14, 15, 26, 27, 30, 31}};
static const uint8_t kBlock16[8][4] = {{0, 2, 8, 10}, {1, 3, 9, 11}, {4, 6, 12, 14}, {5, 7, 13, 15}, {16, 18, 24, 26}, {17, 19, 25, 27}, {20, 22, 28, 30}, {21, 23, 29, 31}};
static const uint8_t kBlock16S[8][4] = {{0, 2, 16, 18}, {1, 3, 17, 19}, {8, 10, 24, 26}, {9, 11, 25, 27}, {4, 6, 20, 22}, {5, 7, 21, 23}, {12, 14, 28, 30}, {13, 15, 29, 31}};
static const uint8_t kCol32[8][8] = {{0, 1, 4, 5, 8, 9, 12, 13}, {2, 3, 6, 7, 10, 11, 14, 15}, {16, 17, 20, 21, 24, 25, 28, 29}, {18, 19, 22, 23, 26, 27, 30, 31},
                                     {32, 33, 36, 37, 40, 41, 44, 45}, {34, 35, 38, 39, 42, 43, 46, 47}, {48, 49, 52, 53, 56, 57, 60, 61}, {50, 51, 54, 55, 58, 59, 62, 63}};
static const uint8_t kCol16[8][16] = {
    {0, 2, 8, 10, 16, 18, 24, 26, 1, 3, 9, 11, 17, 19, 25, 27}, {4, 6, 12, 14, 20, 22, 28, 30, 5, 7, 13, 15, 21, 23, 29, 31},
    {32, 34, 40, 42, 48, 50, 56, 58, 33, 35, 41, 43, 49, 51, 57, 59}, {36, 38, 44, 46, 52, 54, 60, 62, 37, 39, 45, 47, 53, 55, 61, 63},
    {64, 66, 72, 74, 80, 82, 88, 90, 65, 67, 73, 75, 81, 83, 89, 91}, {68, 70, 76, 78, 84, 86, 92, 94, 69, 71, 77, 79, 85, 87, 93, 95},
    {96, 98, 104, 106, 112, 114, 120, 122, 97, 99, 105, 107, 113, 115, 121, 123}, {100, 102, 108, 110, 116, 118, 124, 126, 101, 103, 109, 111, 117, 119, 125, 127}};
static const uint8_t kCol8First[4][16] = {{0, 4, 16, 20, 32, 36, 48, 52, 2, 6, 18, 22, 34, 38, 50, 54}, {8, 12, 24, 28, 40, 44, 56, 60, 10, 14, 26, 30, 42, 46, 58, 62},
                                          {33, 37, 49, 53, 1, 5, 17, 21, 35, 39, 51, 55, 3, 7, 19, 23}, {41, 45, 57, 61, 9, 13, 25, 29, 43, 47, 59, 63, 11, 15, 27, 31}};
static const uint8_t kCol4First[4][32] = {
    {0, 8, 32, 40, 64, 72, 96, 104, 2, 10, 34, 42, 66, 74, 98, 106, 4, 12, 36, 44, 68, 76, 100, 108, 6, 14, 38, 46, 70, 78, 102, 110},
    {16, 24, 48, 56, 80, 88, 112, 120, 18, 26, 50, 58, 82, 90, 114, 122, 20, 28, 52, 60, 84, 92, 116, 124, 22, 30, 54, 62, 86, 94, 118, 126},
    {65, 73, 97, 105, 1, 9, 33, 41, 67, 75, 99, 107, 3, 11, 35, 43, 69, 77, 101, 109, 5, 13, 37, 45, 71, 79, 103, 111, 7, 15, 39, 47},
    {81, 89, 113, 121, 17, 25, 49, 57, 83, 91, 115, 123, 19, 27, 51, 59, 85, 93, 117, 125, 21, 29, 53, 61, 87, 95, 119, 127, 23, 31, 55, 63}};
static uint8_t sCol8[16][16];
static uint16_t sCol4[16][32];

/* For the uploads: where the pixel (x, y) lies inside its page, as an index of pixels of its own size. A page is
   64 x 32 pixels of 32 bits, 64 x 64 of 16, 128 x 64 of 8, 128 x 128 of 4; the page's own number comes on top. */
static uint16_t sIn32[32][64], sIn16[2][64][64], sIn8[64][128], sIn4[128][128];

#if (defined(PORT_X360) || defined(BT3_TESTE_ENVIO_IGUAL)) && defined(BT3_GS_ESPERAS)
/* (BT3_ENVIO_IGUAL=1, padrão 0) o pedaço de imagem que escreveria na VRAM o que já está lá não é escrito
   (port/x360/include/envio_igual.h; a decisão no transfer_data). sEi.tab NULL: desligado. */
#define GS_ENVIO_IGUAL 1
#include "../../x360/include/envio_igual.h"
static EnvioIgual sEi;
#endif
#if (defined(PORT_X360) || defined(BT3_TESTE_ENVIO_ORIGEM)) && defined(BT3_GS_ESPERAS)
/* (BT3_ENVIO_ORIGEM, padrão 1 desde 13/11/2026; =0 desliga) o hash de página e o da paleta pela origem dos envios que
   escreveram cada bloco (port/x360/include/envio_origem.h). sEo.sig NULL: desligado. */
#define GS_ENVIO_ORIGEM 1
#include "../../x360/include/envio_origem.h"
static EnvioOrigem sEo;
static int sEoLido;
static void envio_origem_le(void);
#endif
#ifdef GS_ENVIO_ORIGEM
#define EO_SM_VALE(v) (sEoSm.vale = (v)) /* (BT3_SOMA_MEMO: só a memória do jogo citada pelo DMA, a regra da cópia adiada) */
#else
#define EO_SM_VALE(v) ((void)0)
#endif
#if (defined(PORT_X360) || defined(BT3_TESTE_TEX_ADIADA)) && defined(BT3_GS_ESPERAS)
/* (BT3_TEX_ADIADA=1; padrão 1 no 360 desde 14/11/2026, 0 no resto) a cópia adiada dos envios de textura: port/x360/include/tex_adiada.h. sAd.src NULL:
   desligada. */
#define GS_TEX_ADIADA 1
#include "../../x360/include/tex_adiada.h"
static int sAdLido;
static void tex_adiada_le(void);
/* o Gs_Gif de memória do jogo citada pelo DMA (o DIRECT do vif, o canal da GIF): só o que ele envia pode ser adiado */
#define AD_ORIGEM_JOGO() do { if (!sAdLido) tex_adiada_le(); sAd.origem = sAd.src != NULL; EO_SM_VALE(1); } while (0)
#define AD_ORIGEM_FIM() (sAd.origem = 0, EO_SM_VALE(0))
#else
#define AD_TUDO(m) ((void)0)
#define AD_LINHA(l, m) ((void)0)
#define AD_PAGINA(p, m) ((void)0)
#define AD_RET(bp, bw, psm, x, y, w, h, m) ((void)0)
#define AD_ORIGEM_JOGO() EO_SM_VALE(1)
#define AD_ORIGEM_FIM() EO_SM_VALE(0)
#endif
#if (defined(PORT_X360) || defined(BT3_TESTE_COPIA_ANTES)) && defined(BT3_GS_ESPERAS)
/* (BT3_COPIA_ANTES=1, padrão 0) a cópia dos REF pequenos da lista antes da primeira espera do Gfx_EndFrame, com duas áreas
   e o portão na entrega: port/x360/include/copia_antes.h. sCa.liga 0: desligada (a área 0, a cópia na entrega). */
#define GS_COPIA_ANTES 1
#include "../../x360/include/copia_antes.h"
static CopiaAntes sCa;
static int sCaLido;
#endif
/* (BT3_TEX_ADIADA) o fim de um trabalho da gravação (uma lista, uma transferência pelo canal da GIF), antes de o jogo ser
   solto: o que ficou pendente vai à VRAM enquanto a origem ainda é a que a lista citou; e (BT3_SOMA_MEMO) as somas
   lembradas no trabalho deixam de valer */
static void gs_trabalho_fim(void) {
    AD_TUDO(AD_FIM);
#ifdef GS_ENVIO_ORIGEM
    eo_soma_trabalho_fim();
#endif
}

static void tables_init(void) {
    int y, x;
    for (y = 0; y < 128; y++) {
        for (x = 0; x < 128; x++) {
            if (y < 32 && x < 64) {
                sIn32[y][x] = (uint16_t)((kBlock32[(y >> 3) & 3][(x >> 3) & 7] << 6) + kCol32[y & 7][x & 7]);
            }
            if (y < 64 && x < 64) {
                sIn16[0][y][x] = (uint16_t)((kBlock16[(y >> 3) & 7][(x >> 4) & 3] << 7) + kCol16[y & 7][x & 15]);
                sIn16[1][y][x] = (uint16_t)((kBlock16S[(y >> 3) & 7][(x >> 4) & 3] << 7) + kCol16[y & 7][x & 15]);
            }
        }
    }
    for (y = 0; y < 16; y++) {
        int col = y >> 2;
        for (x = 0; x < 16; x++) {
            int sx = (col & 1) ? (x ^ 4) : x;
            sCol8[y][x] = (uint8_t)(kCol8First[y & 3][sx] + col * 64);
        }
        for (x = 0; x < 32; x++) {
            int sx = (col & 1) ? (x ^ 4) : x;
            sCol4[y][x] = (uint16_t)(kCol4First[y & 3][sx] + col * 128);
        }
    }
    for (y = 0; y < 128; y++) { /* (after the two tables above, which these use) */
        for (x = 0; x < 128; x++) {
            if (y < 64) {
                sIn8[y][x] = (uint16_t)((kBlock32[(y >> 4) & 3][(x >> 4) & 7] << 8) + sCol8[y & 15][x & 15]);
            }
            sIn4[y][x] = (uint16_t)((kBlock16[(y >> 4) & 7][(x >> 5) & 3] << 9) + sCol4[y & 15][x & 31]);
        }
    }
}

/* Reads (write = 0) or writes the pixel (x, y) of a buffer at bp, width bw, format psm. Value: the stored bits.
   GS memory holds the PS2's bytes (GS_LE32: a 32-bit word of it as a number). */
static uint32_t vram_rw_nuc(uint32_t bp, uint32_t bw, uint32_t psm, uint32_t x, uint32_t y, int write, uint32_t v);
#if defined(GS_ENVIO_IGUAL) || defined(GS_ENVIO_ORIGEM)
/* (código frio, GS_FRIO em gs_internal.h) os ganchos do BT3_ENVIO_IGUAL e do BT3_ENVIO_ORIGEM, e então o pixel. Fora do
   vram_rw para o caminho de sempre (sem ganchos, uma chamada por pixel) não pagar o prólogo que as chamadas deles pedem. */
static GS_FRIO uint32_t vram_rw_ganchos(uint32_t bp, uint32_t bw, uint32_t psm, uint32_t x, uint32_t y, int write, uint32_t v) {
#ifdef GS_ENVIO_IGUAL
    if (write && sEi.tab != NULL) {
        ei_externa(&sEi, ei_bloco(bp, bw, psm, x, y)); /* (BT3_ENVIO_IGUAL) o bloco foi escrito por outro caminho */
    }
#endif
#ifdef GS_ENVIO_ORIGEM
    if (sEo.sig != NULL) { /* (BT3_ENVIO_ORIGEM) escrito por outro caminho: sem assinatura; lido: a estimativa da cópia adiada */
        if (write) {
            eo_externa(&sEo, ei_bloco(bp, bw, psm, x, y));
        } else {
            eo_lido(&sEo, ei_bloco(bp, bw, psm, x, y));
        }
    }
#endif
    return vram_rw_nuc(bp, bw, psm, x, y, write, v);
}
#endif

static uint32_t vram_rw(uint32_t bp, uint32_t bw, uint32_t psm, uint32_t x, uint32_t y, int write, uint32_t v) {
#ifdef GS_ENVIO_IGUAL
    if (write && sEi.tab != NULL) {
        return vram_rw_ganchos(bp, bw, psm, x, y, write, v);
    }
#endif
#ifdef GS_ENVIO_ORIGEM
    if (sEo.sig != NULL) {
        return vram_rw_ganchos(bp, bw, psm, x, y, write, v);
    }
#endif
    return vram_rw_nuc(bp, bw, psm, x, y, write, v);
}

static uint32_t vram_rw_nuc(uint32_t bp, uint32_t bw, uint32_t psm, uint32_t x, uint32_t y, int write, uint32_t v) {
    uint32_t a, *w;

    uint32_t zx = 0; /* the depth formats (0x30..0x3A) are the colour formats with the blocks of a page in another order */

    if (bw == 0) {
        bw = 1;
    }
    if ((psm & 0x30) == 0x30) {
        zx = 0x18;
        psm &= 0x0F;
    }
    switch (psm) {
    case 0x02: case 0x0A: /* 16 bits */
        a = ((bp + ((y >> 1) & ~0x1Fu) * bw + ((x >> 1) & ~0x1Fu) +
              ((psm == 0x0A ? kBlock16S : kBlock16)[(y >> 3) & 7][(x >> 4) & 3] ^ zx)) << 7) + kCol16[y & 7][x & 15];
        w = &sVram[(a >> 1) & 0xFFFFF];
        AD_LINHA((uint32_t)(w - sVram) >> 5, AD_VRAMRW); /* (BT3_TEX_ADIADA) */
        if (write) { *w = GS_LE32((GS_LE32(*w) & ~(0xFFFFu << ((a & 1) * 16))) | (v & 0xFFFF) << ((a & 1) * 16)); return 0; }
        return (GS_LE32(*w) >> ((a & 1) * 16)) & 0xFFFF;
    case 0x13: /* 8 bits */
        a = ((bp + ((y >> 1) & ~0x1Fu) * (bw >> 1) + ((x >> 2) & ~0x1Fu) + kBlock32[(y >> 4) & 3][(x >> 4) & 7]) << 8) + sCol8[y & 15][x & 15];
        w = &sVram[(a >> 2) & 0xFFFFF];
        AD_LINHA((uint32_t)(w - sVram) >> 5, AD_VRAMRW);
        if (write) { *w = GS_LE32((GS_LE32(*w) & ~(0xFFu << ((a & 3) * 8))) | (v & 0xFF) << ((a & 3) * 8)); return 0; }
        return (GS_LE32(*w) >> ((a & 3) * 8)) & 0xFF;
    case 0x14: /* 4 bits */
        a = ((bp + ((y >> 2) & ~0x1Fu) * (bw >> 1) + ((x >> 2) & ~0x1Fu) + kBlock16[(y >> 4) & 7][(x >> 5) & 3]) << 9) + sCol4[y & 15][x & 31];
        w = &sVram[(a >> 3) & 0xFFFFF];
        AD_LINHA((uint32_t)(w - sVram) >> 5, AD_VRAMRW);
        if (write) { *w = GS_LE32((GS_LE32(*w) & ~(0xFu << ((a & 7) * 4))) | (v & 0xF) << ((a & 7) * 4)); return 0; }
        return (GS_LE32(*w) >> ((a & 7) * 4)) & 0xF;
    default: /* 32 bits, and the formats that live inside a 32-bit pixel */
        a = ((bp + (y & ~0x1Fu) * bw + ((x >> 1) & ~0x1Fu) + (kBlock32[(y >> 3) & 3][(x >> 3) & 7] ^ zx)) << 6) + kCol32[y & 7][x & 7];
        w = &sVram[a & 0xFFFFF];
        AD_LINHA((uint32_t)(w - sVram) >> 5, AD_VRAMRW);
        switch (psm) {
        case 0x01: if (write) { *w = GS_LE32((GS_LE32(*w) & 0xFF000000u) | (v & 0xFFFFFF)); return 0; } return GS_LE32(*w) & 0xFFFFFF;
        case 0x1B: if (write) { *w = GS_LE32((GS_LE32(*w) & 0x00FFFFFFu) | v << 24); return 0; } return GS_LE32(*w) >> 24;
        case 0x24: if (write) { *w = GS_LE32((GS_LE32(*w) & 0xF0FFFFFFu) | (v & 15) << 24); return 0; } return (GS_LE32(*w) >> 24) & 15;
        case 0x2C: if (write) { *w = GS_LE32((GS_LE32(*w) & 0x0FFFFFFFu) | (v & 15) << 28); return 0; } return GS_LE32(*w) >> 28;
        default: if (write) { *w = GS_LE32(v); return 0; } return GS_LE32(*w);
        }
    }
}

const uint8_t *Gs_BlockPtr(uint32_t bp, uint32_t bw, uint32_t psm, uint32_t x, uint32_t y) {
    uint32_t bn;

    if (bw == 0) {
        bw = 1;
    }
    if (psm == 0x13) {
        bn = bp + ((y >> 1) & ~0x1Fu) * (bw >> 1) + ((x >> 2) & ~0x1Fu) + kBlock32[(y >> 4) & 3][(x >> 4) & 7];
    } else if (psm == 0x14) {
        bn = bp + ((y >> 2) & ~0x1Fu) * (bw >> 1) + ((x >> 2) & ~0x1Fu) + kBlock16[(y >> 4) & 7][(x >> 5) & 3];
    } else {
        bn = bp + (y & ~0x1Fu) * bw + ((x >> 1) & ~0x1Fu) + kBlock32[(y >> 3) & 3][(x >> 3) & 7];
    }
    AD_LINHA((bn & 0x3FFF) * 2, AD_BLOCO); /* (BT3_TEX_ADIADA) as duas linhas do bloco */
    AD_LINHA((bn & 0x3FFF) * 2 + 1, AD_BLOCO);
    return (const uint8_t *)sVram + ((bn & 0x3FFF) << 8);
}

/* The emulated GS as the game left it: its memory and registers. A snapshot of the game's state (gs/state.c) does
   not hold these, and a game put back to an earlier moment would find the textures of whatever ran in between in
   GS memory (it only uploads a menu's textures when the menu is loaded). Kept when the game switches to an
   online session, brought back when it returns. */
static struct { uint32_t *vram; GsState gs; uint32_t gen[512]; int valid; } sKept;

static uint32_t sMoved;

void Gs_StateKeep(void) {
    extern void GsVu1_StateKeep(int restore); /* gs_vu1.c: the vertex unit's memory and programs */
#ifdef BT3_GS_ESPERAS
    Port_GsEspera(); /* a lista que está sendo gravada mexe na VRAM e no estado */
#endif
    if (sKept.vram == NULL) {
        sKept.vram = malloc(sizeof(sVram));
    }
    AD_TUDO(AD_ESTADO); /* (BT3_TEX_ADIADA) */
    memcpy(sKept.vram, sVram, sizeof(sVram));
    sKept.gs = gGs;
    memcpy(sKept.gen, gGsPageGen, sizeof(sKept.gen));
    sKept.valid = 1;
    GsVu1_StateKeep(0);
}

void Gs_StateBack(void) {
    extern void GsVu1_StateKeep(int restore);
    int i;
#ifdef BT3_GS_ESPERAS
    Port_GsEspera();
#endif
    if (!sKept.valid) {
        return;
    }
#ifdef GS_TEX_ADIADA
    ad_esquece(); /* (BT3_TEX_ADIADA) a VRAM inteira volta: nada pendente vale */
#endif
    memcpy(sVram, sKept.vram, sizeof(sVram));
#ifdef GS_ENVIO_IGUAL
    if (sEi.tab != NULL) {
        ei_tudo_fora(&sEi); /* (BT3_ENVIO_IGUAL) a VRAM voltou de outro lugar */
    }
#endif
#ifdef GS_ENVIO_ORIGEM
    if (sEo.sig != NULL) {
        eo_tudo_fora(&sEo); /* (BT3_ENVIO_ORIGEM) a VRAM voltou de outro lugar: nenhum bloco tem assinatura */
    }
#endif
    gGs = sKept.gs;
    /* The pages' upload generations as they were, all moved on by one amount that no page has had: nothing
       decoded from the pages in between is taken for them. A page that was never uploaded to stays at 0, which
       is how the frame buffers are told from texture memory (the rectangle case of the drawing code: with every
       page moved, a full-screen pass went into GS memory instead of the picture, which came back darker). */
    sMoved += 0x01000000u;
    for (i = 0; i < 512; i++) {
        gGsPageGen[i] = sKept.gen[i] != 0 ? sKept.gen[i] + sMoved : 0;
    }
#if defined(PORT_BIG_ENDIAN) || defined(BT3_TESTE_VU1)
    gGsPageEpoch++;
#endif
    GsVu1_StateKeep(1);
    if (sGpu) {
        extern void GsGpu_PagesMoved(uint32_t delta); /* gs_gpu.c */
        GsGpu_PagesMoved(0x01000000u);
    }
}

uint32_t Gs_VramRead(uint32_t bp, uint32_t bw, uint32_t psm, uint32_t x, uint32_t y) {
    return vram_rw(bp, bw, psm, x, y, 0, 0);
}

#ifdef BT3_GS_ESPERAS
/* (F5, etapa 8, texturas: docs/x360/plano/F5/08-gravacao.md, seção 17) A decodificação de uma textura inteira, uma linha
   por vez, com as tabelas do envio (sIn32, sIn16, sIn8, sIn4: as mesmas contas do vram_rw, em páginas) e a paleta lida e
   expandida uma vez (256 ou 16 entradas) em vez de uma vez por pixel. No 360 o laço de antes, um vram_rw (e mais um da
   paleta) e um Gs_Expand por pixel, levava uns 110 ns por pixel. Os mesmos números, pixel a pixel, para os formatos que o
   jogo usa nas texturas (32, 16, 8 e 4 bits); os outros (24 bits, os de dentro de um pixel de 32, a profundidade) devolvem
   0 e ficam com o laço de antes. 1: px tem os tw x th pixels. */
int Gs_TexDecode(uint32_t *px, uint32_t tbp, uint32_t tbw, uint32_t psm, uint32_t tw, uint32_t th, uint32_t cbp, uint32_t cpsm) {
    const uint8_t *v8 = (const uint8_t *)sVram;
    uint32_t bw = tbw ? tbw : 1, x, y, i, pal[256];

    AD_RET(tbp, tbw, psm, 0, 0, tw, th, AD_DECODE); /* (BT3_TEX_ADIADA) as páginas da textura (a paleta: o vram_rw) */

    if (psm == 0x13 || psm == 0x14) {
        uint32_t n = psm == 0x13 ? 256 : 16;
        for (i = 0; i < n; i++) {
            uint32_t j = psm == 0x13 ? (i & 0xE7) | ((i & 8) << 1) | ((i & 0x10) >> 1) : i;
            pal[i] = psm == 0x13 ? Gs_Expand(vram_rw(cbp, 1, cpsm, j & 15, j >> 4, 0, 0), cpsm)
                                 : Gs_Expand(vram_rw(cbp, 1, cpsm, j & 7, j >> 3, 0, 0), cpsm);
        }
    }
    switch (psm) {
    case 0x13:
        for (y = 0; y < th; y++) {
            const uint16_t *in = sIn8[y & 63];
            uint32_t base = (tbp + (y >> 6) * 32 * (bw >> 1)) << 8, *o = px + y * tw;
            for (x = 0; x < tw; x++) {
                o[x] = pal[v8[(base + ((x >> 7) << 13) + in[x & 127]) & 0x3FFFFF]];
            }
        }
        return 1;
    case 0x14:
        for (y = 0; y < th; y++) {
            const uint16_t *in = sIn4[y & 127];
            uint32_t base = (tbp + (y >> 7) * 32 * (bw >> 1)) << 9, *o = px + y * tw;
            for (x = 0; x < tw; x++) {
                uint32_t a = base + ((x >> 7) << 14) + in[x & 127], b = v8[(a >> 1) & 0x3FFFFF];
                o[x] = pal[(a & 1) ? b >> 4 : b & 15];
            }
        }
        return 1;
    case 0x00:
        for (y = 0; y < th; y++) {
            const uint16_t *in = sIn32[y & 31];
            uint32_t base = (tbp + (y >> 5) * 32 * bw) << 6, *o = px + y * tw;
            for (x = 0; x < tw; x++) {
                o[x] = GS_LE32(sVram[(base + ((x >> 6) << 11) + in[x & 63]) & 0xFFFFF]);
            }
        }
        return 1;
    case 0x02:
    case 0x0A: {
        /* o Gs_Expand dos 16 bits, com o TEXA lido uma vez */
        uint32_t ta0 = gs.texa & 0xFF, ta1 = (gs.texa >> 32) & 0xFF, aem = (gs.texa >> 15) & 1;
        for (y = 0; y < th; y++) {
            const uint16_t *in = sIn16[psm == 0x0A][y & 63];
            uint32_t base = (tbp + (y >> 6) * 32 * bw) << 7, *o = px + y * tw;
            for (x = 0; x < tw; x++) {
                uint32_t a = base + ((x >> 6) << 12) + in[x & 63], c = (GS_LE32(sVram[(a >> 1) & 0xFFFFF]) >> ((a & 1) * 16)) & 0xFFFF;
                uint32_t al = (c & 0x8000) ? ta1 : (aem && (c & 0x7FFF) == 0 ? 0 : ta0);
                o[x] = (c & 31) << 3 | ((c >> 5) & 31) << 11 | ((c >> 10) & 31) << 19 | al << 24;
            }
        }
        return 1;
    }
    default:
        return 0;
    }
}

/* um bloco de 256 bytes (o número dá a volta nos 4 MB) nas quatro faixas do Gs_TexOrigem */
static void origem_bloco(uint64_t *l, uint32_t b) {
    const uint32_t *w = &sVram[(b & 0x3FFF) << 6];
    uint64_t q;
    uint32_t i, j;
    AD_LINHA((b & 0x3FFF) * 2, AD_ORIGEM); /* (BT3_TEX_ADIADA) */
    AD_LINHA((b & 0x3FFF) * 2 + 1, AD_ORIGEM);
    for (i = 0; i < 64; i += 8) {
        for (j = 0; j < 4; j++) {
            memcpy(&q, &w[i + j * 2], 8);
            l[j] = (l[j] ^ q) * 0x9FB21C651E98DF25ull;
            l[j] ^= l[j] >> 32;
        }
    }
}

/* (F5, etapa 8, texturas: 08-gravacao.md, seção 26) O hash do que a decodificação de uma textura lê, para o cache pela origem
   do texture_get (BT3_TEX_ORIGEM). O endereço de cada pixel no vram_rw é tbp * 256 bytes mais uma conta que só depende de
   tbw, do formato, de x e de y (o bloco é tbp mais um número da grade, e os 4 MB dão a volta): hasheando os blocos de 256
   bytes em que caem os pixels, em ordem de grade, a partir de tbp, a mesma imagem enviada a outro endereço dá o mesmo
   hash, e uma página mudada fora dos blocos da textura não o muda. A paleta (cores 256 ou 16) entra pelo que a
   decodificação lê dela: as 256 cores de 32 bits são os blocos cbp a cbp + 3 inteiros (16 x 16 pixels), as de 16 bits os
   blocos cbp e cbp + 1; as 16 cores (8 x 2) dividem o bloco com outras paletas, que o jogo reescreve sem mudar esta, e
   entram cor a cor, pelo vram_rw. Com o mesmo tbw, formato, tamanho, formato da paleta e TEXA (quando a expansão o lê), o
   mesmo hash é a mesma decodificação, a menos de uma colisão de 64 bits. Quatro faixas independentes de 64 bits (o laço sem __int128 do Gs_PageHash), juntadas no fim. */
uint64_t Gs_TexOrigem(uint32_t tbp, uint32_t tbw, uint32_t psm, uint32_t tw, uint32_t th, uint32_t cbp, uint32_t cpsm, uint32_t cores) {
    uint64_t l[4] = {0x9E3779B97F4A7C15ull, 0xC2B2AE3D27D4EB4Full, 0x165667B19E3779F9ull, 0x27D4EB2F165667C5ull}, q;
    uint32_t bw = tbw ? tbw : 1, zx = 0, pw, ph, x, y, b;

    if ((psm & 0x30) == 0x30) {
        zx = 0x18;
        psm &= 0x0F;
    }
    switch (psm) { /* o tamanho do bloco em pixels */
    case 0x02: case 0x0A: pw = 16; ph = 8; break;
    case 0x13: pw = 16; ph = 16; break;
    case 0x14: pw = 32; ph = 16; break;
    default: pw = 8; ph = 8; break;
    }
    for (y = 0; y < th; y += ph) {
        for (x = 0; x < tw; x += pw) {
            switch (psm) { /* as contas do vram_rw, sem a coluna */
            case 0x02: case 0x0A:
                b = ((y >> 1) & ~0x1Fu) * bw + ((x >> 1) & ~0x1Fu) + ((psm == 0x0A ? kBlock16S : kBlock16)[(y >> 3) & 7][(x >> 4) & 3] ^ zx);
                break;
            case 0x13: b = ((y >> 1) & ~0x1Fu) * (bw >> 1) + ((x >> 2) & ~0x1Fu) + kBlock32[(y >> 4) & 3][(x >> 4) & 7]; break;
            case 0x14: b = ((y >> 2) & ~0x1Fu) * (bw >> 1) + ((x >> 2) & ~0x1Fu) + kBlock16[(y >> 4) & 7][(x >> 5) & 3]; break;
            default: b = (y & ~0x1Fu) * bw + ((x >> 1) & ~0x1Fu) + (kBlock32[(y >> 3) & 3][(x >> 3) & 7] ^ zx); break;
            }
            origem_bloco(l, tbp + b);
        }
    }
    if (cores == 256) {
        for (b = 0; b < ((cpsm & 0x0F) == 0x02 || (cpsm & 0x0F) == 0x0A ? 2u : 4u); b++) {
            origem_bloco(l, cbp + b);
        }
    } else if (cores == 16) {
        for (b = 0; b < 16; b++) {
            q = vram_rw(cbp, 1, cpsm, b & 7, b >> 3, 0, 0);
            l[b & 3] = (l[b & 3] ^ q) * 0x9FB21C651E98DF25ull;
            l[b & 3] ^= l[b & 3] >> 32;
        }
    }
    q = (l[0] ^ (l[1] << 13 | l[1] >> 51) ^ (l[2] << 29 | l[2] >> 35) ^ (l[3] << 47 | l[3] >> 17)) * 0x9FB21C651E98DF25ull;
    return q ^ q >> 29;
}
#endif

/* A hash of one 8 KB page of GS memory, recomputed only after an upload touched the page. The GPU back end keys
   its texture cache on these, so a texture the game uploads again unchanged (it streams the stage's textures to
   one address many times per frame) is recognised instead of decoded again. */
#if defined(PORT_BIG_ENDIAN) || defined(BT3_TESTE_VU1)
uint32_t Gs_PageHash_cortes_corpo(uint32_t page);
uint32_t Gs_PageHash(uint32_t page) {
    uint32_t resultado;
    GS_CORTES_ENTRA(COR_HASH);
    resultado = Gs_PageHash_cortes_corpo(page);
    GS_CORTES_SAI();
    return resultado;
}
uint32_t Gs_PageHash_cortes_corpo(uint32_t page) {
#else
uint32_t Gs_PageHash(uint32_t page) {
#endif
    static uint32_t hash[512], seen[512];
    static uint8_t valid[512];
    uint32_t h = 2166136261u, i;
    const uint32_t *w;
#ifdef BT3_GS_ESPERAS
    uint64_t famT;
#endif

#ifdef GS_ENVIO_ORIGEM
    uint64_t eoSig = 0, eoT0 = 0;
    uint32_t eoHash = 0;
    int eoTinha = 0;
#endif

    page &= 511;
    if (valid[page] && seen[page] == gGsPageGen[page]) {
        return hash[page];
    }
#ifdef GS_ENVIO_ORIGEM
    /* (BT3_ENVIO_ORIGEM) o conteúdo da página já foi hasheado: o mesmo hash, sem ler os 8 KB */
    if (sEo.sig != NULL) {
        eoT0 = GS_FAM_TIQUE();
        sEo.pgPedidos++;
        eoSig = eo_pagina(&sEo, page);
        if (eoSig == 0) {
            sEo.pgSemSig++;
        } else if (eo_acha(sEo.memo, EO_MEMO, eoSig, &eoHash)) {
            if (!sEo.confere) {
                sEo.pgEvitados++;
                hash[page] = eoHash;
                seen[page] = gGsPageGen[page];
                valid[page] = 1;
                sEo.tMemo += GS_FAM_TIQUE() - eoT0;
                return eoHash;
            }
            eoTinha = 1; /* (BT3_ENVIO_ORIGEM_CONFERE) calculado também, abaixo, e comparado */
        }
        sEo.tMemo += GS_FAM_TIQUE() - eoT0;
        {
            uint32_t i0;
            for (i0 = 0; i0 < 32; i0++) {
                eo_lido(&sEo, page * 32 + i0); /* (a estimativa da cópia adiada: esta leitura precisa dos bytes) */
            }
        }
    }
#endif
#ifdef BT3_GS_ESPERAS
    GS_FAM_INI(famT);
#endif
#ifdef PORT_X360
    gPicosHash++;
#endif
    AD_PAGINA(page, AD_HASH); /* (BT3_TEX_ADIADA) a página é lida */
    w = &sVram[page * 2048];
    {   /* four independent 64-bit lanes (the processor runs them side by side), folded at the end */
        uint64_t l[4] = {0x9E3779B97F4A7C15ull, 0xC2B2AE3D27D4EB4Full, 0x165667B19E3779F9ull, 0x27D4EB2F165667C5ull}, q;
#ifdef __SIZEOF_INT128__
        /* 16 bytes per multiplication (the two halves of the 128-bit product folded together): twice the pace
           of the loop below. The game sends several megabytes of textures to the same addresses in every frame
           of a fight, and all of it is hashed; this was 7% of a frame. */
        static const uint64_t kMul[4] = {0xA0761D6478BD642Full, 0xE7037ED1A0B428DBull, 0x8EBC6AF09C88C6E3ull, 0x589965CC75374CC3ull};
        for (i = 0; i < 2048; i += 16) {
            uint32_t j;
            for (j = 0; j < 4; j++) {
                uint64_t b;
                unsigned __int128 m;
                memcpy(&q, &w[i + j * 4], 8);
                memcpy(&b, &w[i + j * 4 + 2], 8);
                m = (unsigned __int128)(l[j] ^ q) * (kMul[j] ^ b);
                l[j] = (uint64_t)m ^ (uint64_t)(m >> 64) ^ q; /* (^ q: a zero factor does not lose the lane) */
            }
        }
#else
        for (i = 0; i < 2048; i += 8) {
            uint32_t j;
            for (j = 0; j < 4; j++) {
                memcpy(&q, &w[i + j * 2], 8);
                l[j] = (l[j] ^ q) * 0x9FB21C651E98DF25ull;
                l[j] ^= l[j] >> 32;
            }
        }
#endif
        q = (l[0] ^ (l[1] << 13 | l[1] >> 51) ^ (l[2] << 29 | l[2] >> 35) ^ (l[3] << 47 | l[3] >> 17)) * 0x9FB21C651E98DF25ull;
        h = (uint32_t)(q ^ q >> 32);
    }
    hash[page] = h;
    seen[page] = gGsPageGen[page];
    valid[page] = 1;
#ifdef GS_ENVIO_ORIGEM
    if (eoSig != 0) {
        if (eoTinha) {
            if (eoHash == h) {
                sEo.pgConferidos++;
            } else {
                sEo.pgDivergencias++; /* o calculado vale; a memória é corrigida abaixo */
            }
        } else {
            sEo.pgNovos++;
        }
        eo_poe(&sEo, sEo.memo, EO_MEMO, eoSig, h);
    }
#endif
#ifdef BT3_GS_ESPERAS
    if (gGsFam) {
        uint64_t d = GS_FAM_TIQUE() - famT;
        gGsFamTiques[GS_FAM_HASH] += d;
        gGsFamVezes[GS_FAM_HASH]++;
        if (gGsFamNaVu1) {
            gGsFamTiques[GS_FAM_HASH_VU1] += d;
            gGsFamVezes[GS_FAM_HASH_VU1]++;
        }
    }
#endif
    return h;
}

static Target *target_get(uint32_t fbp) {
    int i;
    for (i = 0; i < sTargetCount; i++) {
        if (sTargets[i].fbp == fbp) {
            return &sTargets[i];
        }
    }
    if (sTargetCount == 16) {
        return &sTargets[0];
    }
    sTargets[sTargetCount].fbp = fbp;
    sTargets[sTargetCount].z = calloc(SURF_W * SURF_H, 4);
    return &sTargets[sTargetCount++];
}

/* ------------------------------------------------------------------------------------------------ textures */

int Gs_PsmBits(uint32_t psm) {
    if ((psm & 0x30) == 0x30) {
        psm &= 0x0F; /* a depth buffer read as a texture: 32, 24 or 16 bits like the colour formats */
    }
    switch (psm) {
    case 0x00: return 32;
    case 0x01: return 24;
    case 0x02: case 0x0A: return 16;
    case 0x13: case 0x1B: return 8;
    case 0x14: case 0x24: case 0x2C: return 4;
    default: return 32;
    }
}

/* A stored colour of format psm as R, G, B, A (TEXA supplies alpha where the format has none or one bit). */
uint32_t Gs_Expand(uint32_t c, uint32_t psm) {
    uint32_t ta0 = gs.texa & 0xFF, ta1 = (gs.texa >> 32) & 0xFF, aem = (gs.texa >> 15) & 1;

    if ((psm & 0x30) == 0x30) {
        psm &= 0x0F;
    }

    if (psm == 0x00) {
        return c;
    }
    if (psm == 0x01) {
        c &= 0xFFFFFF;
        return c | ((aem && c == 0 ? 0 : ta0) << 24);
    }
    {
        uint32_t r = (c & 31) << 3, g = ((c >> 5) & 31) << 3, b = ((c >> 10) & 31) << 3;
        uint32_t a = (c & 0x8000) ? ta1 : (aem && (c & 0x7FFF) == 0 ? 0 : ta0);
        return r | g << 8 | b << 16 | a << 24;
    }
}

static uint32_t texel(int ctx, int u, int v) {
    uint64_t t0 = gs.tex0[ctx], cl = gs.clamp[ctx];
    uint32_t tbp = t0 & 0x3FFF, tbw = (t0 >> 14) & 0x3F, psm = (t0 >> 20) & 0x3F, tw = 1u << ((t0 >> 26) & 15), th = 1u << ((t0 >> 30) & 15);
    uint32_t cbp = (t0 >> 37) & 0x3FFF, cpsm = (t0 >> 51) & 15, csa = (t0 >> 56) & 31;
    uint32_t wms = cl & 3, wmt = (cl >> 2) & 3;
    int minu = (cl >> 4) & 0x3FF, maxu = (cl >> 14) & 0x3FF, minv = (cl >> 24) & 0x3FF, maxv = (cl >> 34) & 0x3FF;
    uint32_t c;

    if (wms == 0) { u &= (int)tw - 1; } else if (wms == 1) { u = u < 0 ? 0 : u >= (int)tw ? (int)tw - 1 : u; }
    else if (wms == 2) { u = u < minu ? minu : u > maxu ? maxu : u; } else { u = (u & minu) | maxu; }
    if (wmt == 0) { v &= (int)th - 1; } else if (wmt == 1) { v = v < 0 ? 0 : v >= (int)th ? (int)th - 1 : v; }
    else if (wmt == 2) { v = v < minv ? minv : v > maxv ? maxv : v; } else { v = (v & minv) | maxv; }
    c = vram_rw(tbp, tbw, psm, (uint32_t)u, (uint32_t)v, 0, 0);
    if (Gs_PsmBits(psm) > 8) {
        return Gs_Expand(c, psm);
    }
    /* Palette (CSM1): a 16-colour palette is an 8 x 2 block at CBP, a 256-colour one 16 x 16 read in the GS's order.
       CSA only moves a 16-colour palette inside the GS's internal buffer, not in memory. */
    (void)csa;
    if (Gs_PsmBits(psm) == 8) {
        c = (c & 0xE7) | ((c & 8) << 1) | ((c & 0x10) >> 1);
        return Gs_Expand(vram_rw(cbp, 1, cpsm, c & 15, c >> 4, 0, 0), cpsm);
    }
    return Gs_Expand(vram_rw(cbp, 1, cpsm, c & 7, c >> 3, 0, 0), cpsm);
}

/* ------------------------------------------------------------------------------------------------ pixels */

static void pixel(Target *sf, int ctx, int x, int y, uint32_t z, uint32_t src) {
    uint64_t test = gs.test[ctx], al = gs.alpha[ctx], zb = gs.zbuf[ctx], pr = gs.prim;
    uint64_t sc = gs.scissor[ctx], fr = gs.frame[ctx];
    uint32_t fbp = (fr & 0x1FF) << 5, fbw = (fr >> 16) & 0x3F, fpsm = (fr >> 24) & 0x3F;
    uint32_t d, sr, sg, sb, sa, out[3], zbp, zpsm, zmax;
    int i, write_rgb = 1, write_z = !((zb >> 32) & 1);

    /* BT3_GS_PROBE=x,y: in the BT3_GS_DUMP frame, report every primitive that reaches this pixel */
    if (sDumpFrame == (int)sFrame && x == sProbeX && y == sProbeY) {
        uint64_t t0 = gs.tex0[ctx];
        fprintf(stderr, "  probe: prim %llx z %08x src %08x | tex %04x psm %02x %ux%u tcc %u tfx %u cbp %04x | alpha %llx test %llx frame %llx zbuf %llx clamp %llx | depth there %08x\n",
                (unsigned long long)gs.prim, z, src, (unsigned)(t0 & 0x3FFF), (unsigned)((t0 >> 20) & 0x3F), 1u << ((t0 >> 26) & 15),
                1u << ((t0 >> 30) & 15), (unsigned)((t0 >> 34) & 1), (unsigned)((t0 >> 35) & 3), (unsigned)((t0 >> 37) & 0x3FFF),
                (unsigned long long)gs.alpha[ctx], (unsigned long long)gs.test[ctx], (unsigned long long)gs.frame[ctx],
                (unsigned long long)gs.zbuf[ctx], (unsigned long long)gs.clamp[ctx],
                vram_rw((uint32_t)(gs.zbuf[ctx] & 0x1FF) << 5, (uint32_t)((gs.frame[ctx] >> 16) & 0x3F), 0x30 | (uint32_t)((gs.zbuf[ctx] >> 24) & 15), (uint32_t)x, (uint32_t)y, 0, 0));
    }

    if (x < (int)(sc & 0x7FF) || x > (int)((sc >> 16) & 0x7FF) || y < (int)((sc >> 32) & 0x7FF) || y > (int)((sc >> 48) & 0x7FF) ||
        x < 0 || y < 0 || x >= SURF_W || y >= SURF_H) {
        sPix[0]++;
        return;
    }
    sa = src >> 24;
    if (test & 1) { /* alpha test */
        uint32_t ref = (test >> 4) & 0xFF;
        int pass;
        switch ((test >> 1) & 7) {
        case 0: pass = 0; break;
        case 1: pass = 1; break;
        case 2: pass = sa < ref; break;
        case 3: pass = sa <= ref; break;
        case 4: pass = sa == ref; break;
        case 5: pass = sa >= ref; break;
        case 6: pass = sa > ref; break;
        default: pass = sa != ref; break;
        }
        if (!pass) {
            switch ((test >> 12) & 3) {
            case 0: sPix[1]++; return;             /* keep */
            case 1: write_z = 0; break;            /* frame buffer only */
            case 2: write_rgb = 0; break;          /* z only */
            default: write_z = 0; break;           /* RGB only */
            }
        }
    }
    /* The depth buffer lives in GS memory like everything else (the game clears it by drawing into it as a frame
       buffer and reads it as a texture): ZBUF.ZBP, the frame's width, format 0x30 + ZBUF.PSM. */
    zbp = (uint32_t)(zb & 0x1FF) << 5;
    zpsm = 0x30 | (uint32_t)((zb >> 24) & 15);
    zmax = Gs_PsmBits(zpsm) == 32 ? 0xFFFFFFFFu : Gs_PsmBits(zpsm) == 24 ? 0xFFFFFFu : 0xFFFFu;
    if (z > zmax) {
        z = zmax;
    }
    if ((test >> 16) & 1) { /* depth test */
        uint32_t zd = vram_rw(zbp, fbw, zpsm, (uint32_t)x, (uint32_t)y, 0, 0);
        switch ((test >> 17) & 3) {
        case 0: sPix[2]++; return;
        case 1: break;
        case 2: if (z < zd) { sPix[2]++; return; } break;
        default: if (z <= zd) { sPix[2]++; return; } break;
        }
    }
    d = vram_rw(fbp, fbw, fpsm, (uint32_t)x, (uint32_t)y, 0, 0);
    if (Gs_PsmBits(fpsm) == 16) {
        d = (d & 31) << 3 | ((d >> 5) & 31) << 11 | ((d >> 10) & 31) << 19 | ((d & 0x8000) ? 0x80000000u : 0);
    } else if (fpsm == 1) {
        d |= 0x80000000u;
    }
    sr = src & 0xFF; sg = (src >> 8) & 0xFF; sb = (src >> 16) & 0xFF;
    out[0] = sr; out[1] = sg; out[2] = sb;
    if ((pr >> 6) & 1) { /* blending: ((A - B) * C >> 7) + D */
        uint32_t s[3] = {sr, sg, sb};
        uint32_t c = ((al >> 4) & 3) == 0 ? sa : ((al >> 4) & 3) == 1 ? d >> 24 : (uint32_t)((al >> 32) & 0xFF);
        for (i = 0; i < 3; i++) {
            int dc = (int)((d >> (8 * i)) & 0xFF);
            int a = (al & 3) == 0 ? (int)s[i] : (al & 3) == 1 ? dc : 0;
            int b = ((al >> 2) & 3) == 0 ? (int)s[i] : ((al >> 2) & 3) == 1 ? dc : 0;
            int dd = ((al >> 6) & 3) == 0 ? (int)s[i] : ((al >> 6) & 3) == 1 ? dc : 0;
            int v = (((a - b) * (int)c) >> 7) + dd;
            out[i] = v < 0 ? 0 : v > 255 ? 255 : (uint32_t)v;
        }
    }
    if (write_rgb) {
        /* FRAME.FBMSK: bits that are set are NOT written. The game depends on it (it moves single channels
           between the depth buffer, the frame's alpha byte and work buffers, sometimes through a 16-bit view
           of 32-bit memory). The mask is given for 32-bit pixels and narrows with the format. */
        uint32_t c = out[0] | out[1] << 8 | out[2] << 16 | sa << 24, m = (uint32_t)(fr >> 32), old;
        if (Gs_PsmBits(fpsm) == 16) {
            c = out[0] >> 3 | (out[1] >> 3) << 5 | (out[2] >> 3) << 10 | (sa & 0x80) << 8;
            m = ((m >> 3) & 0x1F) | ((m >> 6) & 0x3E0) | ((m >> 9) & 0x7C00) | ((m >> 16) & 0x8000);
        }
        if (m != 0) {
            old = vram_rw(fbp, fbw, fpsm, (uint32_t)x, (uint32_t)y, 0, 0);
            c = (old & m) | (c & ~m);
        }
        vram_rw(fbp, fbw, fpsm, (uint32_t)x, (uint32_t)y, 1, c);
        sf->drawn++;
        sPix[3]++;
    }
    if (write_z) {
        vram_rw(zbp, fbw, zpsm, (uint32_t)x, (uint32_t)y, 1, z);
    }
}

/* Vertex colour and texture combined (TEX0.TFX / TCC). */
static uint32_t shade(int ctx, uint32_t vc, float s, float t, float q, int u, int v) {
    uint64_t pr = gs.prim, t0 = gs.tex0[ctx];
    uint32_t tc, c[4], out = 0, tfx = (t0 >> 35) & 3, tcc = (t0 >> 34) & 1;
    int i;

    if (!((pr >> 4) & 1)) {
        return vc;
    }
    if ((pr >> 8) & 1) {
        tc = texel(ctx, u >> 4, v >> 4);
    } else {
        float w = q != 0.0f ? 1.0f / q : 1.0f;
        tc = texel(ctx, (int)(s * w * (float)(1u << ((t0 >> 26) & 15))), (int)(t * w * (float)(1u << ((t0 >> 30) & 15))));
    }
    for (i = 0; i < 3; i++) {
        uint32_t cv = (vc >> (8 * i)) & 0xFF, ct = (tc >> (8 * i)) & 0xFF, av = vc >> 24;
        c[i] = tfx == 0 ? (ct * cv) >> 7 : tfx == 1 ? ct : ((ct * cv) >> 7) + av;
        if (c[i] > 255) { c[i] = 255; }
        out |= c[i] << (8 * i);
    }
    {
        uint32_t av = vc >> 24, at = tc >> 24;
        c[3] = !tcc ? av : tfx == 0 ? (at * av) >> 7 : tfx == 2 ? at + av : at;
        if (c[3] > 255) { c[3] = 255; }
    }
    return out | c[3] << 24;
}

/* ------------------------------------------------------------------------------------------------ primitives */

static uint32_t vcol(const Vertex *v) {
    return v->r | v->g << 8 | v->b << 16 | (uint32_t)v->a << 24;
}

static void draw_sprite(Target *sf, int ctx, const Vertex *a, const Vertex *b) {
    float x0 = a->x, x1 = b->x, y0 = a->y, y1 = b->y;
    int xa, xb, ya, yb, x, y;
    uint32_t col = vcol(b);

    if (x0 > x1) { const Vertex *t = a; a = b; b = t; x0 = a->x; x1 = b->x; }
    xa = (int)(x0 + 0.9375f); xb = (int)(x1 + 0.9375f);
    if (y0 <= y1) { ya = (int)(y0 + 0.9375f); yb = (int)(y1 + 0.9375f); } else { ya = (int)(y1 + 0.9375f); yb = (int)(y0 + 0.9375f); }
    for (y = ya; y < yb; y++) {
        float fy = y1 != y0 ? ((float)y - y0) / (y1 - y0) : 0.0f;
        for (x = xa; x < xb; x++) {
            float fx = x1 != x0 ? ((float)x - x0) / (x1 - x0) : 0.0f;
            pixel(sf, ctx, x, y, b->z, shade(ctx, col, a->s + (b->s - a->s) * fx, a->t + (b->t - a->t) * fy, b->q,
                                             (int)((float)a->u + (float)(b->u - a->u) * fx), (int)((float)a->v + (float)(b->v - a->v) * fy)));
        }
    }
}

#if defined(PORT_X360) || defined(BT3_TESTE_PALETA)
/* (BT3_PALETA_RAPIDA=1, padrão 0) O retângulo na memória de TEXTURA (o caso do sprite com FBW 1 numa página que já recebeu
   envio, no vertex e no gv_vertex) vai sempre ao rasterizador de software, porque quem lê o resultado lê a VRAM: as
   paletas dos lutadores pintadas pelo ObjDraw_AddClutPass (src/sys/gfxm_d_c.c: até quatro sprites de 64x64 sem textura) e,
   desde que uma página de trabalho do brilho recebeu um envio, as passadas de 64x64 do GfxPost_DrawGlow
   (src/sys/gfxm_a.c: as páginas 0x1F6 e 0x1F8, com textura). Depois do especial do Hit no BT4 isso custava uns 92 ms da
   gravação por quadro (perfil do console, 14/11: pixel, vram_rw, shade, texel, Gs_PsmBits, as conversões de float do
   draw_sprite em cada pixel). Aqui o mesmo retângulo com as coordenadas de textura de cada coluna e de cada linha
   calculadas uma vez (as mesmas expressões do draw_sprite, que só dependem de x ou de y), o texel de 32 e 24 bits e o
   pixel do quadro de 32 bits em linha, com o endereço do vram_rw e os ganchos dele (BT3_ENVIO_IGUAL, BT3_ENVIO_ORIGEM,
   BT3_TEX_ADIADA) em cada acesso, na mesma ordem: a VRAM, o estado dos blocos, os contadores do quadro e o alvo ficam
   como os do draw_sprite. O que não cabe (quadro que não é PSMCT32, profundidade de 16 bits em uso, textura indexada ou
   de 16 bits, retângulo de mais de 1024 pixels de lado, o quadro do BT3_GS_DUMP) segue pelo draw_sprite e é contado.
   BT3_PALETA_RAPIDA_CONFERE=1 (com a chave): o caminho novo numa cópia dos 4 MB (sem ganchos, com o que estava adiado já
   materializado) e o draw_sprite na VRAM (a imagem fica a de sem a chave); as palavras diferentes contam divergências.
   BT3_PALETA_RAPIDA_ESTRAGA=1 (com a conferência): o caminho novo erra o bit 0 de cada pixel na cópia, para ver a
   conferência acusar. BT3_PALETA_DIAG=1 (independente): por quadro, os sprites de FBW 1 por página (os que vão à memória
   e os que vão à GPU), a área, o recorte, a textura, o alfa e o teste, e o primeiro e o último envio de cada página.
   O teste no host: port/x360/tools/teste_paleta.sh. */
#define GS_PALETA 1
typedef struct PaletaRapida {
    uint32_t rapidos, recusados, conferidos, divergentes, palavras, quadros;
    uint64_t pixels;
} PaletaRapida;
static int sPrLido, sPrLiga, sPrConfere, sPrEstraga, sPdLiga, sBgLiga;
static PaletaRapida sPr, sPrTotal;
static uint32_t *sPrCopia; /* (a conferência) a cópia da VRAM */
static int sPrU[1024], sPrV[1024]; /* a coordenada de textura já dobrada pelo CLAMP, por coluna e por linha */

/* (BT3_PALETA_DIAG) os grupos do quadro e o primeiro e o último envio de cada página */
typedef struct PdGrupo {
    uint32_t fbp, gpu, n, area, dentro, fbmsk;
    uint64_t tex0, alpha, test, scissor, prim;
} PdGrupo;
#define PD_GRUPOS 8
static PdGrupo sPdG[PD_GRUPOS];
static uint32_t sPdN, sPdFora, sPdAssin, sPdIguais, sPdIgualDesde, sPdVistaQ[512];
static struct { uint32_t quadro, ultimo; uint64_t bitblt, pos, reg; } sPdEnvio[512]; /* quadro: o do primeiro + 1 (0: nenhum) */
static int pd_dentro(uint32_t pg, uint64_t bb, uint64_t ps, uint64_t rg);

#ifdef PORT_X360
extern void Diario_Escrever(const char *formato, ...);
#define PR_ESCREVE Diario_Escrever
#else
#define PR_ESCREVE(...) (printf(__VA_ARGS__), printf("\n"))
#endif

static void paleta_le(void) {
    const char *e = getenv("BT3_PALETA_RAPIDA"), *c = getenv("BT3_PALETA_RAPIDA_CONFERE"), *s = getenv("BT3_PALETA_RAPIDA_ESTRAGA");
    const char *d = getenv("BT3_PALETA_DIAG"), *g = getenv("BT3_BRILHO_GPU");
    sPrLido = 1;
    sPrLiga = e != NULL && atoi(e) != 0; /* (padrão 0 em toda parte: não é GS_CHAVE) */
    sPdLiga = d != NULL && atoi(d) != 0;
    sBgLiga = GS_CHAVE(g); /* (BT3_BRILHO_GPU: padrão 1 no 360 desde 14/11/2026, consolidado 7; "0" desliga) */
    if (sPrLiga && c != NULL && atoi(c) != 0) {
        sPrCopia = (uint32_t *)malloc(sizeof(sVram));
        sPrConfere = sPrCopia != NULL;
        sPrEstraga = sPrConfere && s != NULL && atoi(s) != 0;
    }
    if (sPrLiga) {
        PR_ESCREVE("gs: BT3_PALETA_RAPIDA=1: o ret\303\242ngulo na mem\303\263ria de textura (sprite de FBW 1 numa p\303\241gina com "
                   "envio) com as coordenadas por coluna e por linha e o texel e o pixel de 32 bits em linha, no lugar do "
                   "draw_sprite%s%s", sPrConfere ? "; confer\303\252ncia total (BT3_PALETA_RAPIDA_CONFERE=1): o caminho novo numa "
                   "c\303\263pia da VRAM, o draw_sprite na VRAM, os 4 MB comparados" : c != NULL && atoi(c) != 0 ?
                   "; ERRO: sem mem\303\263ria para a c\303\263pia da confer\303\252ncia" : "",
                   sPrEstraga ? "; ESTRAGADO de prop\303\263sito (BT3_PALETA_RAPIDA_ESTRAGA=1): a confer\303\252ncia tem de acusar" : "");
    }
    if (sPdLiga) {
        PR_ESCREVE("gs: BT3_PALETA_DIAG=1: por quadro, os sprites de FBW 1 por p\303\241gina (mem\303\263ria ou GPU), a \303\241rea, o "
                   "recorte, a textura, o alfa, o teste, e o primeiro e o \303\272ltimo envio de cada p\303\241gina");
    }
    if (sBgLiga) {
        PR_ESCREVE("gs: BT3_BRILHO_GPU=1: o sprite de FBW 1 numa p\303\241gina com envio vai \303\240 GPU quando o que vale na "
                   "p\303\241gina est\303\241 num alvo da GPU (o \303\272ltimo a escrever nela foi a GPU) ou quando a textura dele "
                   "\303\251 um alvo da GPU; \303\240 mem\303\263ria de textura s\303\263 quando o que vale nela e o que ele l\303\252 "
                   "est\303\243o na VRAM");
    }
}

/* o bloco do pixel (x, y) num buffer de 32 bits (zx 0x18: o de profundidade), como o vram_rw o calcula */
#define PR_BLOCO(bp, bw, x, y, zx) ((bp) + ((y) & ~0x1Fu) * (bw) + (((x) >> 1) & ~0x1Fu) + (kBlock32[((y) >> 3) & 3][((x) >> 3) & 7] ^ (zx)))

/* a palavra do pixel, com os ganchos do vram_rw (ganchos 1: os da sVram; 0: a cópia da conferência, sem ganchos) */
static __inline uint32_t *pr_palavra(uint32_t *vram, int ganchos, int escreve, uint32_t b, uint32_t col) {
    uint32_t a = (b << 6) + col;
    if (ganchos) {
#ifdef GS_ENVIO_IGUAL
        if (escreve && sEi.tab != NULL) {
            ei_externa(&sEi, b & (EI_BLOCOS - 1));
        }
#endif
#ifdef GS_ENVIO_ORIGEM
        if (sEo.sig != NULL) {
            if (escreve) {
                eo_externa(&sEo, b & (EI_BLOCOS - 1));
            } else {
                eo_lido(&sEo, b & (EI_BLOCOS - 1));
            }
        }
#endif
        AD_LINHA((a & 0xFFFFF) >> 5, AD_VRAMRW);
    }
    (void)escreve;
    return &vram[a & 0xFFFFF];
}

/* 1: o caminho novo faz este retângulo igual ao draw_sprite */
static int sprite_rapido_cabe(int ctx, const Vertex *a, const Vertex *b) {
    uint64_t fr = gs.frame[ctx], zb = gs.zbuf[ctx], test = gs.test[ctx], t0 = gs.tex0[ctx];
    uint32_t zpsm = 0x30 | (uint32_t)((zb >> 24) & 15), tpsm = (uint32_t)((t0 >> 20) & 0x3F);
    float x0 = a->x < b->x ? a->x : b->x, x1 = a->x < b->x ? b->x : a->x, y0 = a->y < b->y ? a->y : b->y, y1 = a->y < b->y ? b->y : a->y;
    if (((fr >> 24) & 0x3F) != 0 || sDumpFrame == (int)sFrame) {
        return 0;
    }
    if ((((test >> 16) & 1) || !((zb >> 32) & 1)) && zpsm != 0x30 && zpsm != 0x31) {
        return 0; /* (a profundidade de 16 bits em uso) */
    }
    if (((gs.prim >> 4) & 1) && tpsm != 0x00 && tpsm != 0x01) {
        return 0;
    }
    if (!(x1 - x0 < 1000.0f) || !(y1 - y0 < 1000.0f) || !(x0 > -4096.0f) || !(y0 > -4096.0f) || !(x1 < 8192.0f) || !(y1 < 8192.0f)) {
        return 0; /* (as tabelas de coluna e de linha têm 1024 vagas) */
    }
    return 1;
}

/* O draw_sprite (e o pixel e o shade que ele chama) para um quadro PSMCT32, na VRAM vram. ganchos 1: a sVram, com os
   ganchos do vram_rw e os contadores do quadro e do alvo; 0: a cópia da conferência, sem nada disso. */
static void sprite_rapido(uint32_t *vram, Target *sf, int ctx, const Vertex *a, const Vertex *b, int ganchos) {
    float x0 = a->x, x1 = b->x, y0 = a->y, y1 = b->y;
    int xa, xb, ya, yb, x, y, i;
    uint32_t col = vcol(b);
    uint64_t pr = gs.prim, t0 = gs.tex0[ctx], cl = gs.clamp[ctx], test = gs.test[ctx], al = gs.alpha[ctx], zb = gs.zbuf[ctx];
    uint64_t sc = gs.scissor[ctx], fr = gs.frame[ctx];
    uint32_t fbp = (uint32_t)(fr & 0x1FF) << 5, fbw = (uint32_t)(fr >> 16) & 0x3F, m = (uint32_t)(fr >> 32), bwq = fbw ? fbw : 1;
    uint32_t zbp = (uint32_t)(zb & 0x1FF) << 5, zpsm = 0x30 | (uint32_t)((zb >> 24) & 15), zmax, z;
    uint32_t tbp = (uint32_t)(t0 & 0x3FFF), tbw = (uint32_t)(t0 >> 14) & 0x3F, tpsm = (uint32_t)(t0 >> 20) & 0x3F;
    uint32_t tw = 1u << ((t0 >> 26) & 15), th = 1u << ((t0 >> 30) & 15), tfx = (uint32_t)(t0 >> 35) & 3, tcc = (uint32_t)(t0 >> 34) & 1;
    uint32_t wms = (uint32_t)cl & 3, wmt = (uint32_t)(cl >> 2) & 3;
    int minu = (int)((cl >> 4) & 0x3FF), maxu = (int)((cl >> 14) & 0x3FF), minv = (int)((cl >> 24) & 0x3FF), maxv = (int)((cl >> 34) & 0x3FF);
    int sx0 = (int)(sc & 0x7FF), sx1 = (int)((sc >> 16) & 0x7FF), sy0 = (int)((sc >> 32) & 0x7FF), sy1 = (int)((sc >> 48) & 0x7FF);
    int tme = (int)((pr >> 4) & 1), abe = (int)((pr >> 6) & 1), ate = (int)(test & 1), zte = (int)((test >> 16) & 1);
    uint32_t atst = (uint32_t)(test >> 1) & 7, aref = (uint32_t)(test >> 4) & 0xFF, afail = (uint32_t)(test >> 12) & 3, ztst = (uint32_t)(test >> 17) & 3;
    int zw0 = !((zb >> 32) & 1);
    uint32_t ca = (uint32_t)(al >> 4) & 3, sa_ = (uint32_t)al & 3, sb_ = (uint32_t)(al >> 2) & 3, sd_ = (uint32_t)(al >> 6) & 3, fix = (uint32_t)(al >> 32) & 0xFF;

    if (tbw == 0) {
        tbw = 1;
    }
    if (x0 > x1) { const Vertex *t = a; a = b; b = t; x0 = a->x; x1 = b->x; }
    xa = (int)(x0 + 0.9375f); xb = (int)(x1 + 0.9375f);
    if (y0 <= y1) { ya = (int)(y0 + 0.9375f); yb = (int)(y1 + 0.9375f); } else { ya = (int)(y1 + 0.9375f); yb = (int)(y0 + 0.9375f); }
    if (xb <= xa || yb <= ya) {
        return;
    }
    zmax = zpsm == 0x30 ? 0xFFFFFFFFu : 0xFFFFFFu;
    z = b->z > zmax ? zmax : b->z;
    if (tme) {
        /* as coordenadas de cada coluna e de cada linha, pelas expressões do draw_sprite e do shade, dobradas como o texel */
        float q = b->q, w = q != 0.0f ? 1.0f / q : 1.0f;
        for (x = xa; x < xb; x++) {
            float fx = x1 != x0 ? ((float)x - x0) / (x1 - x0) : 0.0f, s = a->s + (b->s - a->s) * fx;
            int u = (int)((float)a->u + (float)(b->u - a->u) * fx);
            if ((pr >> 8) & 1) {
                u = u >> 4;
            } else {
                u = (int)(s * w * (float)(1u << ((t0 >> 26) & 15)));
            }
            if (wms == 0) { u &= (int)tw - 1; } else if (wms == 1) { u = u < 0 ? 0 : u >= (int)tw ? (int)tw - 1 : u; }
            else if (wms == 2) { u = u < minu ? minu : u > maxu ? maxu : u; } else { u = (u & minu) | maxu; }
            sPrU[x - xa] = u;
        }
        for (y = ya; y < yb; y++) {
            float fy = y1 != y0 ? ((float)y - y0) / (y1 - y0) : 0.0f, t = a->t + (b->t - a->t) * fy;
            int v = (int)((float)a->v + (float)(b->v - a->v) * fy);
            if ((pr >> 8) & 1) {
                v = v >> 4;
            } else {
                v = (int)(t * w * (float)(1u << ((t0 >> 30) & 15)));
            }
            if (wmt == 0) { v &= (int)th - 1; } else if (wmt == 1) { v = v < 0 ? 0 : v >= (int)th ? (int)th - 1 : v; }
            else if (wmt == 2) { v = v < minv ? minv : v > maxv ? maxv : v; } else { v = (v & minv) | maxv; }
            sPrV[y - ya] = v;
        }
    }
    for (y = ya; y < yb; y++) {
        for (x = xa; x < xb; x++) {
            uint32_t src = col, sa, d, out[3], *pw;
            int write_rgb = 1, write_z = zw0;
            if (tme) { /* o shade com o texel de 32 ou 24 bits */
                uint32_t uu = (uint32_t)sPrU[x - xa], vv = (uint32_t)sPrV[y - ya], tc, c[4], o = 0;
                pw = pr_palavra(vram, ganchos, 0, PR_BLOCO(tbp, tbw, uu, vv, 0u), kCol32[vv & 7][uu & 7]);
                tc = GS_LE32(*pw);
                if (tpsm == 0x01) {
                    tc = Gs_Expand(tc & 0xFFFFFF, 0x01);
                }
                for (i = 0; i < 3; i++) {
                    uint32_t cv = (col >> (8 * i)) & 0xFF, ct = (tc >> (8 * i)) & 0xFF, av = col >> 24;
                    c[i] = tfx == 0 ? (ct * cv) >> 7 : tfx == 1 ? ct : ((ct * cv) >> 7) + av;
                    if (c[i] > 255) { c[i] = 255; }
                    o |= c[i] << (8 * i);
                }
                {
                    uint32_t av = col >> 24, at = tc >> 24;
                    c[3] = !tcc ? av : tfx == 0 ? (at * av) >> 7 : tfx == 2 ? at + av : at;
                    if (c[3] > 255) { c[3] = 255; }
                }
                src = o | c[3] << 24;
            }
            if (x < sx0 || x > sx1 || y < sy0 || y > sy1 || x < 0 || y < 0 || x >= SURF_W || y >= SURF_H) {
                if (ganchos) {
                    sPix[0]++;
                }
                continue;
            }
            sa = src >> 24;
            if (ate) {
                int pass;
                switch (atst) {
                case 0: pass = 0; break;
                case 1: pass = 1; break;
                case 2: pass = sa < aref; break;
                case 3: pass = sa <= aref; break;
                case 4: pass = sa == aref; break;
                case 5: pass = sa >= aref; break;
                case 6: pass = sa > aref; break;
                default: pass = sa != aref; break;
                }
                if (!pass) {
                    if (afail == 0) {
                        if (ganchos) {
                            sPix[1]++;
                        }
                        continue;
                    }
                    if (afail == 2) {
                        write_rgb = 0;
                    } else {
                        write_z = 0;
                    }
                }
            }
            if (zte) {
                uint32_t zd;
                pw = pr_palavra(vram, ganchos, 0, PR_BLOCO(zbp, bwq, (uint32_t)x, (uint32_t)y, 0x18u), kCol32[y & 7][x & 7]);
                zd = zpsm == 0x30 ? GS_LE32(*pw) : GS_LE32(*pw) & 0xFFFFFF;
                if (ztst == 0 || (ztst == 2 && z < zd) || (ztst == 3 && z <= zd)) {
                    if (ganchos) {
                        sPix[2]++;
                    }
                    continue;
                }
            }
            pw = pr_palavra(vram, ganchos, 0, PR_BLOCO(fbp, bwq, (uint32_t)x, (uint32_t)y, 0u), kCol32[y & 7][x & 7]);
            d = GS_LE32(*pw);
            out[0] = src & 0xFF; out[1] = (src >> 8) & 0xFF; out[2] = (src >> 16) & 0xFF;
            if (abe) {
                uint32_t cc = ca == 0 ? sa : ca == 1 ? d >> 24 : fix;
                for (i = 0; i < 3; i++) {
                    int dc = (int)((d >> (8 * i)) & 0xFF), si = (int)((src >> (8 * i)) & 0xFF);
                    int av = sa_ == 0 ? si : sa_ == 1 ? dc : 0;
                    int bv = sb_ == 0 ? si : sb_ == 1 ? dc : 0;
                    int dd = sd_ == 0 ? si : sd_ == 1 ? dc : 0;
                    int v = (((av - bv) * (int)cc) >> 7) + dd;
                    out[i] = v < 0 ? 0 : v > 255 ? 255 : (uint32_t)v;
                }
            }
            if (write_rgb) {
                uint32_t c = out[0] | out[1] << 8 | out[2] << 16 | sa << 24;
                if (m != 0) {
                    pw = pr_palavra(vram, ganchos, 0, PR_BLOCO(fbp, bwq, (uint32_t)x, (uint32_t)y, 0u), kCol32[y & 7][x & 7]);
                    c = (GS_LE32(*pw) & m) | (c & ~m);
                }
                if (!ganchos && sPrEstraga) { /* (BT3_PALETA_RAPIDA_ESTRAGA: só na cópia da conferência) */
                    c ^= 1u;
                }
                pw = pr_palavra(vram, ganchos, 1, PR_BLOCO(fbp, bwq, (uint32_t)x, (uint32_t)y, 0u), kCol32[y & 7][x & 7]);
                *pw = GS_LE32(c);
                if (ganchos) {
                    sf->drawn++;
                    sPix[3]++;
                }
            }
            if (write_z) {
                pw = pr_palavra(vram, ganchos, 1, PR_BLOCO(zbp, bwq, (uint32_t)x, (uint32_t)y, 0x18u), kCol32[y & 7][x & 7]);
                *pw = zpsm == 0x30 ? GS_LE32(z) : GS_LE32((GS_LE32(*pw) & 0xFF000000u) | (z & 0xFFFFFF));
            }
        }
    }
}

/* (BT3_PALETA_DIAG) um sprite de FBW 1 no grupo do quadro (gpu 1: o que foi à GPU, a página sem envio) */
static void pd_conta(int ctx, const Vertex *a, const Vertex *b, int gpu) {
    uint64_t sc = gs.scissor[ctx], t0 = (gs.prim >> 4) & 1 ? gs.tex0[ctx] : 0;
    float x0 = a->x < b->x ? a->x : b->x, x1 = a->x < b->x ? b->x : a->x, y0 = a->y < b->y ? a->y : b->y, y1 = a->y < b->y ? b->y : a->y;
    int xa = (int)(x0 + 0.9375f), xb = (int)(x1 + 0.9375f), ya = (int)(y0 + 0.9375f), yb = (int)(y1 + 0.9375f);
    int cx0 = xa, cx1 = xb, cy0 = ya, cy1 = yb;
    uint32_t fbp = (uint32_t)(gs.frame[ctx] & 0x1FF), fbmsk = (uint32_t)(gs.frame[ctx] >> 32), k;
    PdGrupo *g = NULL;
    if (cx0 < (int)(sc & 0x7FF)) { cx0 = (int)(sc & 0x7FF); }
    if (cx1 > (int)((sc >> 16) & 0x7FF) + 1) { cx1 = (int)((sc >> 16) & 0x7FF) + 1; }
    if (cy0 < (int)((sc >> 32) & 0x7FF)) { cy0 = (int)((sc >> 32) & 0x7FF); }
    if (cy1 > (int)((sc >> 48) & 0x7FF) + 1) { cy1 = (int)((sc >> 48) & 0x7FF) + 1; }
    for (k = 0; k < sPdN; k++) {
        PdGrupo *h = &sPdG[k];
        if (h->fbp == fbp && h->gpu == (uint32_t)gpu && h->tex0 == t0 && h->alpha == gs.alpha[ctx] && h->test == gs.test[ctx] &&
            h->scissor == sc && h->fbmsk == fbmsk && h->prim == (gs.prim & 0x7FF)) {
            g = h;
            break;
        }
    }
    if (g == NULL) {
        if (sPdN == PD_GRUPOS) {
            sPdFora++;
            return;
        }
        g = &sPdG[sPdN++];
        memset(g, 0, sizeof(*g));
        g->fbp = fbp; g->gpu = (uint32_t)gpu; g->tex0 = t0; g->alpha = gs.alpha[ctx]; g->test = gs.test[ctx];
        g->scissor = sc; g->fbmsk = fbmsk; g->prim = gs.prim & 0x7FF;
    }
    g->n++;
    if (xb > xa && yb > ya) {
        g->area += (uint32_t)(xb - xa) * (uint32_t)(yb - ya);
    }
    if (cx1 > cx0 && cy1 > cy0) {
        g->dentro += (uint32_t)(cx1 - cx0) * (uint32_t)(cy1 - cy0);
    }
}

/* (BT3_PALETA_DIAG) o fim do quadro: a linha do quadro (as iguais à anterior contadas) e a das páginas novas */
static void pd_fim(void) {
    char linha[1400];
    uint32_t k, assin = 2166136261u, n = 0, area = 0;
    size_t o = 0;
    if (!sPdLiga) {
        return;
    }
    if (sPdN == 0 && sPdFora == 0) {
        if (sPdIguais != 0) {
            PR_ESCREVE("paleta: quadros %u a %u iguais ao %u", sPdIgualDesde, sFrame - 1, sPdIgualDesde - 1);
            sPdIguais = 0;
        }
        sPdAssin = 0;
        return;
    }
    for (k = 0; k < sPdN; k++) {
        const PdGrupo *g = &sPdG[k];
        const uint32_t *p = (const uint32_t *)g;
        uint32_t j;
        for (j = 0; j < sizeof(*g) / 4; j++) {
            assin = (assin ^ p[j]) * 16777619u;
        }
        if (!g->gpu) {
            n += g->n;
            area += g->dentro;
        }
        if (sPdVistaQ[g->fbp] != sPdEnvio[g->fbp].quadro + 1) { /* a página pela primeira vez, ou com outro primeiro envio */
            sPdVistaQ[g->fbp] = sPdEnvio[g->fbp].quadro + 1;
            if (sPdEnvio[g->fbp].quadro == 0) {
                PR_ESCREVE("paleta: p\303\241gina %03X: gera\303\247\303\243o %u, nenhum envio desde o come\303\247o", g->fbp,
                           gGsPageGen[g->fbp]);
            } else {
                uint64_t bb = sPdEnvio[g->fbp].bitblt, ps = sPdEnvio[g->fbp].pos, rg = sPdEnvio[g->fbp].reg;
                PR_ESCREVE("paleta: p\303\241gina %03X: gera\303\247\303\243o %u; primeiro envio no quadro %u (dbp %04X dbw %u psm %02X, "
                           "%u,%u %ux%u; %s); \303\272ltimo no quadro %u", g->fbp, gGsPageGen[g->fbp], sPdEnvio[g->fbp].quadro - 1,
                           (unsigned)((bb >> 32) & 0x3FFF), (unsigned)((bb >> 48) & 0x3F), (unsigned)((bb >> 56) & 0x3F),
                           (unsigned)((ps >> 32) & 0x7FF), (unsigned)((ps >> 48) & 0x7FF), (unsigned)(rg & 0xFFF),
                           (unsigned)((rg >> 32) & 0xFFF), pd_dentro(g->fbp, bb, ps, rg) ? "dentro do ret\303\242ngulo do envio" :
                           "FORA do ret\303\242ngulo do envio: a p\303\241gina a mais do la\303\247o do transfer_data", sPdEnvio[g->fbp].ultimo);
            }
        }
    }
    assin ^= sPdFora;
    if (assin == sPdAssin && sPdIguais < 600) {
        if (sPdIguais++ == 0) {
            sPdIgualDesde = sFrame;
        }
    } else {
        if (sPdIguais != 0) {
            PR_ESCREVE("paleta: quadros %u a %u iguais ao %u", sPdIgualDesde, sFrame - 1, sPdIgualDesde - 1);
            sPdIguais = 0;
        }
        sPdAssin = assin;
        o += (size_t)snprintf(linha + o, sizeof(linha) - o, "paleta: quadro %u: %u sprites \303\240 mem\303\263ria (%u pixels no recorte)",
                              sFrame, n, area);
        for (k = 0; k < sPdN && o < sizeof(linha) - 200; k++) {
            const PdGrupo *g = &sPdG[k];
            o += (size_t)snprintf(linha + o, sizeof(linha) - o, "; %03X %s %ux, %u px (%u no recorte), prim %03X tex %s%04X/%02X "
                                  "recorte %u-%u,%u-%u alfa %llX teste %llX m\303\241scara %08X ultimo envio %u", g->fbp,
                                  g->gpu ? "gpu" : "mem", g->n, g->area, g->dentro, (unsigned)g->prim, g->tex0 ? "" : "sem ",
                                  (unsigned)(g->tex0 & 0x3FFF), (unsigned)((g->tex0 >> 20) & 0x3F), (unsigned)(g->scissor & 0x7FF),
                                  (unsigned)((g->scissor >> 16) & 0x7FF), (unsigned)((g->scissor >> 32) & 0x7FF),
                                  (unsigned)((g->scissor >> 48) & 0x7FF), (unsigned long long)g->alpha,
                                  (unsigned long long)g->test, g->fbmsk, sPdEnvio[g->fbp].ultimo);
        }
        if (sPdFora != 0) {
            snprintf(linha + o, sizeof(linha) - o, "; e %u fora dos grupos", sPdFora);
        }
        PR_ESCREVE("%s", linha);
    }
    sPdN = 0;
    sPdFora = 0;
}

/* (BT3_PALETA_DIAG) um envio tocou a página pg (o laço das páginas do transfer_data) */
#define PD_ENVIO(pg) do { if (sPdEnvio[(pg)].quadro == 0 && gGsPageGen[(pg)] == 0) { sPdEnvio[(pg)].quadro = sFrame + 1; \
    sPdEnvio[(pg)].bitblt = gs.bitbltbuf; sPdEnvio[(pg)].pos = gs.trxpos; sPdEnvio[(pg)].reg = gs.trxreg; } sPdEnvio[(pg)].ultimo = sFrame; } while (0)

/* (BT3_BRILHO_GPU=1; padrão 1 no 360 desde 14/11/2026, consolidado 7) A regra do caso 6 com volta. A de sempre manda à memória de textura (o rasterizador de
   software, sprite_memoria) todo sprite de FBW 1 numa página com gGsPageGen diferente de 0, e a geração só sobe: um único
   envio que toque a página a manda ao software para sempre, e o próprio desenho em software sobe a geração de novo. É o
   que acontece ao brilho (GfxPost_DrawGlow, src/sys/gfxm_a.c: dois sprites da 0x170 para a 0x1F6 e dez passadas entre a
   0x1F6 e a 0x1F8, todo quadro) depois do especial do Hit no BT4: uns 90 ms por quadro e o software lendo a 0x170 da VRAM,
   onde ela não está (é alvo da GPU: o que a VRAM tem ali são as texturas dos efeitos, que começam na 0x2A00).
   A regra nova olha quem escreveu por último o que o sprite lê (o destino, que a mistura lê, e a textura):
     - o destino num alvo da GPU (a vaga da página com a geração dela: nada foi enviado nem desenhado em software depois do
       último desenho da GPU ali, gs_draw.c) -> GPU: o que vale na página está na GPU, e o software misturaria com a VRAM
       velha e ainda tiraria a validade do alvo (motivo "destino");
     - a textura num alvo da GPU, nas condições em que o draw_state a lê como alvo (página inteira, 32 ou 24 bits, a vaga
       limpa, não perdida, com a geração da página e não a do próprio destino) -> GPU: o software leria a VRAM velha
       (motivo "textura");
     - senão (o que vale na página e o que o sprite lê estão na VRAM) -> memória de textura, como antes.
   O desenho da GPU grava a geração da página na vaga (GsGpu_Draw), então a página volta a ser da GPU no primeiro sprite
   com textura da GPU e fica nela até o próximo envio. A passada das paletas dos lutadores (ObjDraw_AddClutPass,
   src/sys/gfxm_d_c.c) continua na memória: cada modelo envia a faixa de CLUT dele em todo quadro logo antes da passada
   (ObjDraw_UploadTextures), o que tira a validade de qualquer vaga da página (e o BT3_ENVIO_IGUAL não pula um envio sobre
   vaga válida, GsDraw_AlvoNasPaginas), e os sprites dela não têm textura (PRIM 0x46: o TEX0 que sobrou de outro desenho não
   conta). Por página, contados no diário: os sprites que a regra nova mandou à GPU e a antiga mandaria à memória (com a
   chave em 0 e o BT3_PALETA_DIAG=1, os que ela mandaria). O teste no host: port/x360/tools/teste_brilho.sh. */
extern int GsDraw_AlvoEstado(uint32_t fbp, uint32_t *gen, int *limpo, unsigned *desenhos, int *perdido); /* gs_draw.c */
static uint32_t sBgDest[512], sBgTex[512], sBgDestT[512], sBgTexT[512];

/* 1: o que vale na página p está num alvo da GPU (o último a escrever nela foi um desenho da GPU) */
static int bg_destino_gpu(uint32_t p) {
    uint32_t gen;
    int limpo, perdido;
    unsigned desenhos;
    if (!GsDraw_AlvoEstado(p, &gen, &limpo, &desenhos, &perdido)) {
        return 0;
    }
    return gen == gGsPageGen[p & 511] && (limpo || desenhos != 0);
}

/* 1: o sprite tem textura e ela é um alvo da GPU que o draw_state leria como alvo (fb: a página do destino) */
static int bg_textura_gpu(int ctx, uint32_t fb) {
    uint64_t t0 = gs.tex0[ctx];
    uint32_t tbp = (uint32_t)(t0 & 0x3FFF), tp = (uint32_t)((t0 >> 20) & 0x3F), gen;
    int limpo, perdido;
    unsigned desenhos;
    if (!((gs.prim >> 4) & 1) || (tbp & 0x1F) != 0 || tp > 1 || tbp / 32 == fb) {
        return 0;
    }
    if (!GsDraw_AlvoEstado(tbp / 32, &gen, &limpo, &desenhos, &perdido)) {
        return 0;
    }
    return limpo && !perdido && gen == gGsPageGen[(tbp / 32) & 511];
}

/* O caso 6 (o vertex e o gv_vertex): 1 manda o sprite de FBW 1 na página fb à memória de textura, 0 à GPU. conta: 0 na
   gravação da conferência do decodificador (a mesma primitiva passa duas vezes). */
static int caso6_memoria(int ctx, uint32_t fb, int conta) {
    int motivo;
    if (gGsPageGen[fb] == 0) {
        return 0; /* (a página nunca recebeu envio: como sempre) */
    }
    if (!sPrLido) {
        paleta_le();
    }
    if (!sBgLiga && !sPdLiga) {
        return 1; /* (a regra de sempre, sem procurar vaga) */
    }
    motivo = bg_destino_gpu(fb) ? 1 : bg_textura_gpu(ctx, fb) ? 2 : 0;
    if (conta) {
        if (motivo == 1) {
            sBgDest[fb]++;
        } else if (motivo == 2) {
            sBgTex[fb]++;
        }
    }
    return sBgLiga ? motivo == 0 : 1;
}

/* (BT3_BRILHO_GPU, ou o BT3_PALETA_DIAG com ela em 0) o trecho no diário e, com final 1, a rodada inteira */
void Gs_BrilhoResumo(int final) {
    static unsigned sQuadroAntes, sQuadrosT;
    char linha[900];
    size_t o = 0;
    uint32_t p, d = 0, t = 0, *pd = sBgDest, *pt = sBgTex, quadros = sFrame - sQuadroAntes, listadas = 0;
    if (!sPrLido || (!sBgLiga && !sPdLiga)) {
        return;
    }
    sQuadroAntes = sFrame;
    sQuadrosT += quadros;
    for (p = 0; p < 512; p++) {
        sBgDestT[p] += sBgDest[p];
        sBgTexT[p] += sBgTex[p];
    }
    if (final) {
        pd = sBgDestT;
        pt = sBgTexT;
        quadros = sQuadrosT;
    }
    for (p = 0; p < 512; p++) {
        d += pd[p];
        t += pt[p];
    }
    o += (size_t)snprintf(linha + o, sizeof(linha) - o, "gs: brilho na GPU (BT3_BRILHO_GPU=%d)%s: %u quadros; %u sprites de FBW 1 "
                          "que a regra antiga manda \303\240 mem\303\263ria de textura %s \303\240 GPU (%u pelo destino na GPU, %u pela "
                          "textura na GPU)", sBgLiga, final ? ", a rodada inteira" : "", quadros, d + t, sBgLiga ? "foram" :
                          "iriam (s\303\263 contados)", d, t);
    for (p = 0; p < 512 && o < sizeof(linha) - 40; p++) {
        if (pd[p] + pt[p] != 0) {
            o += (size_t)snprintf(linha + o, sizeof(linha) - o, "%s%03X %u+%u", listadas++ ? ", " : "; por p\303\241gina (destino+textura): ",
                                  p, pd[p], pt[p]);
        }
    }
    PR_ESCREVE("%s", linha);
    memset(sBgDest, 0, sizeof(sBgDest));
    memset(sBgTex, 0, sizeof(sBgTex));
}

/* (BT3_PALETA_DIAG) 1: a página pg está entre os blocos do retângulo do envio (as contas do vram_rw); 0: o laço das
   páginas do transfer_data a marcou sem que o envio a tocasse (ele vai até a página seguinte à última) */
static int pd_dentro(uint32_t pg, uint64_t bb, uint64_t ps, uint64_t rg) {
    uint32_t dbp = (uint32_t)((bb >> 32) & 0x3FFF), bw = (uint32_t)((bb >> 48) & 0x3F), psm = (uint32_t)((bb >> 56) & 0x3F);
    uint32_t tx = (uint32_t)((ps >> 32) & 0x7FF), ty = (uint32_t)((ps >> 48) & 0x7FF), tw = (uint32_t)(rg & 0xFFF), th = (uint32_t)((rg >> 32) & 0xFFF);
    uint32_t zx = 0, pw, ph, x, y, b;
    if (bw == 0) {
        bw = 1;
    }
    if ((psm & 0x30) == 0x30) {
        zx = 0x18;
        psm &= 0x0F;
    }
    switch (psm) { /* o tamanho do bloco em pixels */
    case 0x02: case 0x0A: pw = 16; ph = 8; break;
    case 0x13: pw = 16; ph = 16; break;
    case 0x14: pw = 32; ph = 16; break;
    default: pw = 8; ph = 8; break;
    }
    for (y = ty & ~(ph - 1); y < ty + th; y += ph) {
        for (x = tx & ~(pw - 1); x < tx + tw; x += pw) {
            switch (psm) { /* as contas do vram_rw, sem a coluna */
            case 0x02: case 0x0A:
                b = ((y >> 1) & ~0x1Fu) * bw + ((x >> 1) & ~0x1Fu) + ((psm == 0x0A ? kBlock16S : kBlock16)[(y >> 3) & 7][(x >> 4) & 3] ^ zx);
                break;
            case 0x13: b = ((y >> 1) & ~0x1Fu) * (bw >> 1) + ((x >> 2) & ~0x1Fu) + kBlock32[(y >> 4) & 3][(x >> 4) & 7]; break;
            case 0x14: b = ((y >> 2) & ~0x1Fu) * (bw >> 1) + ((x >> 2) & ~0x1Fu) + kBlock16[(y >> 4) & 7][(x >> 5) & 3]; break;
            default: b = (y & ~0x1Fu) * bw + ((x >> 1) & ~0x1Fu) + (kBlock32[(y >> 3) & 3][(x >> 3) & 7] ^ zx); break;
            }
            if ((((dbp + b) >> 5) & 511) == pg) {
                return 1;
            }
        }
    }
    return 0;
}

/* o retângulo na memória de textura: pelo draw_sprite, ou pelo caminho novo (BT3_PALETA_RAPIDA), com a conferência */
static void sprite_memoria(Target *sf, int ctx, const Vertex *a, const Vertex *b) {
    if (!sPrLido) {
        paleta_le();
    }
    if (sPdLiga) {
        pd_conta(ctx, a, b, 0);
    }
    if (!sPrLiga || !sprite_rapido_cabe(ctx, a, b)) {
        if (sPrLiga) {
            sPr.recusados++;
        }
        draw_sprite(sf, ctx, a, b);
        return;
    }
    sPr.rapidos++;
    {
        float dx = a->x - b->x, dy = a->y - b->y;
        sPr.pixels += (uint64_t)((dx < 0 ? -dx : dx) * (dy < 0 ? -dy : dy));
    }
    if (sPrConfere) {
        uint32_t k, dif = 0;
        AD_TUDO(AD_ESTADO); /* (a cópia com o que estava adiado já escrito) */
        memcpy(sPrCopia, sVram, sizeof(sVram));
        sprite_rapido(sPrCopia, sf, ctx, a, b, 0);
        draw_sprite(sf, ctx, a, b);
        sPr.conferidos++;
        if (memcmp(sPrCopia, sVram, sizeof(sVram)) != 0) {
            for (k = 0; k < (uint32_t)(sizeof(sVram) / 4); k++) {
                dif += sPrCopia[k] != sVram[k];
            }
            sPr.divergentes++;
            sPr.palavras += dif;
        }
        return;
    }
    sprite_rapido(sVram, sf, ctx, a, b, 1);
}

/* (BT3_PALETA_RAPIDA) o trecho no diário (gs_draw.c, GsDraw_DesenhoResumo) e, com final 1, a rodada inteira (o Port_Sair) */
void Gs_PaletaResumo(int final) {
    static unsigned sQuadroAntes;
    PaletaRapida *e = &sPr;
    double q;
    if (!sPrLiga) {
        return;
    }
    sPr.quadros = sFrame - sQuadroAntes;
    sQuadroAntes = sFrame;
    sPrTotal.rapidos += sPr.rapidos;
    sPrTotal.recusados += sPr.recusados;
    sPrTotal.pixels += sPr.pixels;
    sPrTotal.conferidos += sPr.conferidos;
    sPrTotal.divergentes += sPr.divergentes;
    sPrTotal.palavras += sPr.palavras;
    sPrTotal.quadros += sPr.quadros;
    if (final) {
        e = &sPrTotal;
    }
    q = e->quadros ? (double)e->quadros : 1.0;
    PR_ESCREVE("gs: paleta r\303\241pida (BT3_PALETA_RAPIDA)%s: %u quadros; por quadro %.2f ret\303\242ngulos na mem\303\263ria de "
               "textura pelo caminho novo (%.0f pixels), %.2f pelo draw_sprite (n\303\243o cabiam)", final ? ", a rodada inteira" : "",
               e->quadros, e->rapidos / q, (double)e->pixels / q, e->recusados / q);
    if (sPrConfere) {
        PR_ESCREVE("gs: paleta r\303\241pida: confer\303\252ncia total (BT3_PALETA_RAPIDA_CONFERE)%s: %u ret\303\242ngulos pelos dois "
                   "caminhos, %u com a VRAM diferente (%u palavras)", final ? ", a rodada inteira" : "", e->conferidos,
                   e->divergentes, e->palavras);
    }
    memset(&sPr, 0, sizeof(sPr));
}
#else
#define sprite_memoria draw_sprite
#define PD_ENVIO(pg) ((void)0)
#define caso6_memoria(ctx, fb, conta) (gGsPageGen[(fb)] != 0)
#endif

static float edge(const Vertex *a, const Vertex *b, float x, float y) {
    return (b->x - a->x) * (y - a->y) - (b->y - a->y) * (x - a->x);
}

static void draw_triangle(Target *sf, int ctx, const Vertex *a, const Vertex *b, const Vertex *c) {
    float area = edge(a, b, c->x, c->y);
    int gouraud = (gs.prim >> 3) & 1;
    float minx = a->x, maxx = a->x, miny = a->y, maxy = a->y;
    int x, y;

    if (area == 0.0f) {
        return;
    }
    if (b->x < minx) { minx = b->x; } if (c->x < minx) { minx = c->x; }
    if (b->x > maxx) { maxx = b->x; } if (c->x > maxx) { maxx = c->x; }
    if (b->y < miny) { miny = b->y; } if (c->y < miny) { miny = c->y; }
    if (b->y > maxy) { maxy = b->y; } if (c->y > maxy) { maxy = c->y; }
    if (minx < 0) { minx = 0; } if (miny < 0) { miny = 0; }
    if (maxx > SURF_W - 1) { maxx = SURF_W - 1; } if (maxy > SURF_H - 1) { maxy = SURF_H - 1; }
    for (y = (int)miny; y <= (int)maxy; y++) {
        for (x = (int)minx; x <= (int)maxx; x++) {
            /* weights in double precision and results rounded, not truncated: with float weights that sum to just
               under 1 a flat triangle's depth came out one unit low on some pixels, and the fighters' black outline
               hull (drawn at almost the same depth as the body) showed through as speckles */
            double w0 = (double)edge(b, c, (float)x, (float)y) / (double)area, w1 = (double)edge(c, a, (float)x, (float)y) / (double)area, w2 = 1.0 - w0 - w1;
            uint32_t col;

            if (w0 < 0.0 || w1 < 0.0 || w2 < -1e-9) {
                continue;
            }
            if (gouraud) {
                col = (uint32_t)(a->r * w0 + b->r * w1 + c->r * w2 + 0.5) | (uint32_t)(a->g * w0 + b->g * w1 + c->g * w2 + 0.5) << 8 |
                      (uint32_t)(a->b * w0 + b->b * w1 + c->b * w2 + 0.5) << 16 | (uint32_t)(a->a * w0 + b->a * w1 + c->a * w2 + 0.5) << 24;
            } else {
                col = vcol(c);
            }
            pixel(sf, ctx, x, y, (uint32_t)((double)a->z * w0 + (double)b->z * w1 + (double)c->z * w2 + 0.5),
                  shade(ctx, col, (float)(a->s * w0 + b->s * w1 + c->s * w2), (float)(a->t * w0 + b->t * w1 + c->t * w2),
                        (float)(a->q * w0 + b->q * w1 + c->q * w2), (int)(a->u * w0 + b->u * w1 + c->u * w2),
                        (int)(a->v * w0 + b->v * w1 + c->v * w2)));
        }
    }
}

static void draw_line(Target *sf, int ctx, const Vertex *a, const Vertex *b) {
    float dx = b->x - a->x, dy = b->y - a->y;
    int n = (int)((dx < 0 ? -dx : dx) > (dy < 0 ? -dy : dy) ? (dx < 0 ? -dx : dx) : (dy < 0 ? -dy : dy)), i;

    for (i = 0; i <= n; i++) {
        float f = n ? (float)i / (float)n : 0.0f;
        pixel(sf, ctx, (int)(a->x + dx * f), (int)(a->y + dy * f), b->z, vcol(b));
    }
}

/* A vertex arrives (XYZ2 / XYZF2 with kick = 1, XYZ3 / XYZF3 with kick = 0). */
static void vertex(uint32_t x, uint32_t y, uint32_t z, int kick) {
    int ctx = (gs.prim >> 9) & 1, type = gs.prim & 7;
    Target *sf;
    Vertex v;

    if (GS_NO_PICTURE && !(type == 6 && ((gs.frame[ctx] >> 16) & 0x3F) == 1)) {
        /* A frame that is only being re-run draws nothing, so its vertices are not even collected: all but the
           sprites into TEXTURE memory (the rectangle case below, which changes what later frames read). */
        return;
    }
    sStat[5]++;
    v.x = ((float)(int)x - (float)(gs.xyoffset[ctx] & 0xFFFF)) / 16.0f;
    v.y = ((float)(int)y - (float)((gs.xyoffset[ctx] >> 32) & 0xFFFF)) / 16.0f;
    v.z = z;
    v.r = gs.rgbaq & 0xFF; v.g = (gs.rgbaq >> 8) & 0xFF; v.b = (gs.rgbaq >> 16) & 0xFF; v.a = (gs.rgbaq >> 24) & 0xFF;
#ifdef PORT_BIG_ENDIAN /* S is the low half of the register's value, which a big-endian host stores second */
    { uint32_t ss = (uint32_t)gs.st; memcpy(&v.s, &ss, 4); }
#else
    memcpy(&v.s, &gs.st, 4);
#endif
    { uint32_t tt = (uint32_t)(gs.st >> 32); memcpy(&v.t, &tt, 4); }
    v.q = gs.q;
    v.u = gs.uv & 0x3FFF; v.v = (gs.uv >> 16) & 0x3FFF;
    if (gs.vcount < 3) {
        gs.vtx[gs.vcount++] = v;
    } else {
        gs.vtx[0] = gs.vtx[1]; gs.vtx[1] = gs.vtx[2]; gs.vtx[2] = v;
    }
    gs.strip++;
    sf = target_get(gs.frame[ctx] & 0x1FF);
    {   /* BT3_GS_STOP=<n>: in the frame named by BT3_GS_FROM, draw only the first n primitives (to find what covers what) */
        static int stop = -1;
        static unsigned count, frame = 0xFFFFFFFFu;
        if (stop < 0) { stop = getenv("BT3_GS_STOP") != NULL ? atoi(getenv("BT3_GS_STOP")) : 0; }
        if (frame != sFrame) { frame = sFrame; count = 0; }
        /* counted in complete primitives, the unit of the BT3_GS_DUMP listing */
        if (kick && gs.vcount >= (type == 6 || type == 1 || type == 2 ? 2 : type == 0 ? 1 : 3)) { count++; }
        if (stop > 0 && (int)sFrame == sDrawFrom && count > (unsigned)stop) { kick = 0; }
    }
    if ((int)sFrame < sDrawFrom) {
        kick = 0; /* BT3_GS_FROM: uploads and state are processed, nothing is drawn yet */
    }
    if (sDumpFrame == (int)sFrame && kick && gs.vcount >= (type == 6 || type == 1 || type == 2 ? 2 : type == 0 ? 1 : 3)) {
        const Vertex *p0 = &gs.vtx[0], *p1 = &gs.vtx[gs.vcount - 1];
        fprintf(stderr, "  prim %d ctx %d fbp %03x abe %d tme %d fst %d | (%.1f,%.1f)-(%.1f,%.1f) z %08x uv (%d,%d)-(%d,%d) st (%.3f,%.3f) q %.3f "
                        "rgba %02x%02x%02x%02x | tbp %04x psm %02x tw %d th %d cbp %04x | xyoff %d,%d scis %d..%d,%d..%d alpha %llx test %llx frame %llx zbuf %llx\n",
                type, ctx, (unsigned)(gs.frame[ctx] & 0x1FF), (int)((gs.prim >> 6) & 1), (int)((gs.prim >> 4) & 1), (int)((gs.prim >> 8) & 1),
                p0->x, p0->y, p1->x, p1->y, p1->z, p0->u >> 4, p0->v >> 4, p1->u >> 4, p1->v >> 4, p1->s, p1->t, p1->q, p1->r, p1->g, p1->b, p1->a,
                (unsigned)(gs.tex0[ctx] & 0x3FFF), (unsigned)((gs.tex0[ctx] >> 20) & 0x3F), 1 << ((gs.tex0[ctx] >> 26) & 15),
                1 << ((gs.tex0[ctx] >> 30) & 15), (unsigned)((gs.tex0[ctx] >> 37) & 0x3FFF),
                (int)(gs.xyoffset[ctx] & 0xFFFF) >> 4, (int)((gs.xyoffset[ctx] >> 32) & 0xFFFF) >> 4,
                (int)(gs.scissor[ctx] & 0x7FF), (int)((gs.scissor[ctx] >> 16) & 0x7FF), (int)((gs.scissor[ctx] >> 32) & 0x7FF),
                (int)((gs.scissor[ctx] >> 48) & 0x7FF), (unsigned long long)gs.alpha[ctx], (unsigned long long)gs.test[ctx],
                (unsigned long long)gs.frame[ctx], (unsigned long long)gs.zbuf[ctx]);
        if ((gs.prim >> 4) & 1) {
            uint32_t tx = texel(ctx, 8, 8), cb = (uint32_t)((gs.tex0[ctx] >> 37) & 0x3FFF), cp = (uint32_t)((gs.tex0[ctx] >> 51) & 15);
            fprintf(stderr, "    tex: tbw %u cpsm %x csm %u csa %u tcc %u tfx %u texa %llx | texel(8,8) %08x | clut[0..3] %08x %08x %08x %08x\n",
                    (unsigned)((gs.tex0[ctx] >> 14) & 0x3F), cp, (unsigned)((gs.tex0[ctx] >> 55) & 1), (unsigned)((gs.tex0[ctx] >> 56) & 31),
                    (unsigned)((gs.tex0[ctx] >> 34) & 1), (unsigned)((gs.tex0[ctx] >> 35) & 3), (unsigned long long)gs.texa, tx,
                    vram_rw(cb, 1, cp, 0, 0, 0, 0), vram_rw(cb, 1, cp, 1, 0, 0, 0), vram_rw(cb, 1, cp, 2, 0, 0, 0), vram_rw(cb, 1, cp, 3, 0, 0, 0));
        }
    }
    /* BT3_GS_ZDUMP=<frame>: when that frame first draws through the depth tint's table (CLUT 0x3E64), write the
       depth page (512 x 448 words: depth in the low 24 bits, the byte the effects index on top) to zdump.bin */
    if (kick && type == 6 && gs.vcount == 2 && getenv("BT3_GS_ZDUMP") != NULL && (int)sFrame == atoi(getenv("BT3_GS_ZDUMP")) &&
        ((gs.tex0[ctx] >> 37) & 0x3FFF) == 0x3E64) {
        static int done;
        if (!done) {
            FILE *f = fopen("zdump.bin", "wb");
            uint32_t x, y;
            done = 1;
            for (y = 0; y < 448; y++) {
                for (x = 0; x < 512; x++) {
                    uint32_t w = Gs_VramRead(0xE0 * 32, 8, 0, x, y);
                    fwrite(&w, 4, 1, f);
                }
            }
            fclose(f);
        }
    }
    switch (type) {
    case 0: if (kick) { if (sGpu) { GsGpu_Draw(0, ctx, &v); } else { pixel(sf, ctx, (int)v.x, (int)v.y, v.z, vcol(&v)); } } gs.vcount = 0; break;
    case 1: if (gs.vcount == 2) { if (kick) { if (sGpu) { GsGpu_Draw(1, ctx, gs.vtx); } else { draw_line(sf, ctx, &gs.vtx[0], &gs.vtx[1]); } } gs.vcount = 0; } break;
    case 2: if (gs.vcount == 2) { if (kick) { if (sGpu) { GsGpu_Draw(1, ctx, gs.vtx); } else { draw_line(sf, ctx, &gs.vtx[0], &gs.vtx[1]); } } gs.vtx[0] = gs.vtx[1]; gs.vcount = 1; } break;
    case 3: if (gs.vcount == 3) { if (kick) { if (sGpu) { GsGpu_Draw(3, ctx, gs.vtx); } else { draw_triangle(sf, ctx, &gs.vtx[0], &gs.vtx[1], &gs.vtx[2]); } } gs.vcount = 0; } break;
    case 4: if (gs.vcount == 3 && kick) { if (sGpu) { GsGpu_Draw(3, ctx, gs.vtx); } else { draw_triangle(sf, ctx, &gs.vtx[0], &gs.vtx[1], &gs.vtx[2]); } } break;
    case 5:
        if (gs.vcount == 3) {
            if (kick) { if (sGpu) { GsGpu_Draw(3, ctx, gs.vtx); } else { draw_triangle(sf, ctx, &gs.vtx[0], &gs.vtx[1], &gs.vtx[2]); } }
            gs.vtx[1] = gs.vtx[2]; /* fan: keep the first vertex */
            gs.vcount = 2;
        }
        break;
    case 6:
        if (gs.vcount == 2) {
            /* A rectangle drawn into TEXTURE memory (a page the game uploads to, addressed as a 64-pixel-wide
               buffer): the game paints over its fighters' palettes this way, to give them all one alpha before the
               see-through pass. That has to happen in GS memory, where the GPU back end reads palettes from. */
            uint32_t fb = (uint32_t)(gs.frame[ctx] & 0x1FF);
            if (kick && sGpu && ((gs.frame[ctx] >> 16) & 0x3F) == 1 && caso6_memoria(ctx, fb, 1)) {
                sprite_memoria(sf, ctx, &gs.vtx[0], &gs.vtx[1]);
                gGsPageGen[fb]++;
                gGsPageGen[(fb + 1) & 511]++;
#if defined(PORT_BIG_ENDIAN) || defined(BT3_TESTE_VU1)
                gGsPageEpoch++;
#endif
            } else if (kick) {
#ifdef GS_PALETA
                if (!sPrLido) {
                    paleta_le();
                }
                if (sPdLiga && sGpu && ((gs.frame[ctx] >> 16) & 0x3F) == 1) {
                    pd_conta(ctx, &gs.vtx[0], &gs.vtx[1], 1); /* (BT3_PALETA_DIAG: o de FBW 1 que vai à GPU) */
                }
#endif
                if (sGpu) { GsGpu_Draw(6, ctx, gs.vtx); } else { draw_sprite(sf, ctx, &gs.vtx[0], &gs.vtx[1]); }
            }
            gs.vcount = 0;
        }
        break;
    default: break;
    }
}

/* ------------------------------------------------------------------------------------------------ registers */

/* (código frio, fora do transfer_begin para o cl não salvar os registradores dele no prólogo do caminho de sempre: o
   diagnóstico por quadro, GS_FRIO em gs_internal.h) */
static GS_FRIO void transfer_dump_dir(void) {
    fprintf(stderr, "  transfer dir %u: sbp %04x sbw %u spsm %02x -> dbp %04x dbw %u dpsm %02x, from %u,%u to %u,%u size %ux%u\n",
            (unsigned)(gs.trxdir & 3), (unsigned)(gs.bitbltbuf & 0x3FFF), (unsigned)((gs.bitbltbuf >> 16) & 0x3F),
            (unsigned)((gs.bitbltbuf >> 24) & 0x3F), (unsigned)((gs.bitbltbuf >> 32) & 0x3FFF), (unsigned)((gs.bitbltbuf >> 48) & 0x3F),
            (unsigned)((gs.bitbltbuf >> 56) & 0x3F), (unsigned)(gs.trxpos & 0x7FF), (unsigned)((gs.trxpos >> 16) & 0x7FF),
            (unsigned)((gs.trxpos >> 32) & 0x7FF), (unsigned)((gs.trxpos >> 48) & 0x7FF), (unsigned)(gs.trxreg & 0xFFF),
            (unsigned)((gs.trxreg >> 32) & 0xFFF));
}

static GS_FRIO void transfer_dump_envio(void) {
    fprintf(stderr, "  upload dbp %04x dbw %u psm %02x at %u,%u size %ux%u\n", (unsigned)((gs.bitbltbuf >> 32) & 0x3FFF),
            (unsigned)((gs.bitbltbuf >> 48) & 0x3F), (unsigned)((gs.bitbltbuf >> 56) & 0x3F), gs.tx, gs.ty, gs.tw, gs.th);
}

static void transfer_begin(void) {
    if (sDumpFrame == (int)sFrame && (gs.trxdir & 3) != 0) {
        transfer_dump_dir();
    }
    gs.transfer = (gs.trxdir & 3) == 0; /* only host -> GS */
    gs.tx = (gs.trxpos >> 32) & 0x7FF;
    gs.ty = (gs.trxpos >> 48) & 0x7FF;
    gs.tw = gs.trxreg & 0xFFF;
    gs.th = (gs.trxreg >> 32) & 0xFFF;
    gs.tpos = 0;
#ifdef GS_ENVIO_IGUAL
    ei_envio_novo(&sEi); /* (BT3_ENVIO_IGUAL) */
#endif
#ifdef GS_ENVIO_ORIGEM
    if (!sEoLido) {
        envio_origem_le();
    }
    if (sEo.sig != NULL && gs.transfer) { /* (BT3_ENVIO_ORIGEM) a semente do destino */
        eo_envio_novo(&sEo, (uint32_t)((gs.bitbltbuf >> 32) & 0x3FFF), (uint32_t)((gs.bitbltbuf >> 48) & 0x3F),
                      (uint32_t)((gs.bitbltbuf >> 56) & 0x3F), gs.tx, gs.ty, gs.tw, gs.th);
    }
#endif
    if (sDumpFrame == (int)sFrame) {
        transfer_dump_envio();
    }
}

#ifdef BT3_GS_ESPERAS
/* (F5, etapa 8, gravação: docs/x360/plano/F5/08-gravacao.md, seção 18) O envio de 32 bits por linhas de cache, sob
   BT3_ENVIO_RAPIDO. O jogo envia tudo em PSMCT32 (as texturas de 8 e de 4 bits vão como imagens de 32 bits já arrumadas,
   o comentário do começo), uns 2,5 MB por quadro de combate, e no 360 esse envio custa uns 2,6 ns por byte contra uns
   0,13 na x86: o tempo é da memória (a origem fria, e cada linha de destino lida antes de ser escrita), não das contas.
   Uma linha de 128 bytes da VRAM no PSMCT32 é meio bloco: 8 pixels de largura por 4 linhas alinhadas a 4 (as colunas 0
   e 1 ou 2 e 3 do bloco, kCol32). Numa faixa de 4 linhas inteiras do retângulo, cada grupo de 8 pixels alinhado a 8
   enche uma linha inteira: no 360 ela é zerada antes (dcbz128: a linha fica no cache sem ser lida da memória) e escrita
   em seguida, e a origem da faixa seguinte é pedida antes (dcbt), para as faltas dela correrem juntas. A linha r da
   faixa vai às palavras (r / 2) * 16 + (r % 2) * 2 + {0, 1, 4, 5, 8, 9, 12, 13} da linha de cache. As cópias são de uma
   palavra, lida e gravada como uint32_t: a origem é o IMAGE de um pacote da GIF, em quadwords (o Gs_Gif passa um ponteiro
   de uint32_t), e a faixa começa num pixel inteiro, então é alinhada a 4; o memcpy de 4 bytes de um uint8_t * o cl faz
   byte a byte (quatro lbz e quatro stb), sem saber o alinhamento. Os mesmos bytes nos mesmos lugares que o laço por grupos; a ordem
   só muda dentro de uma faixa, onde nenhum par de pixels cai na mesma palavra. BT3_ENVIO_RAPIDO=1: as faixas com o dcbt
   e o dcbz128; 2: sem o dcbz128 (para separar os dois na medida); 0 ou ausente: o laço por grupos de antes. */
static int sEnvioRapido = -1; /* lida uma vez; desligada por padrão até o console */
#if defined(PORT_X360)
void __dcbt(int offset, const void *base);  /* os intrínsecos do cl (os mesmos do ppcintrinsics.h), em linha */
void __dcbz128(int offset, void *base);
#define ENVIO_PEDE(o, b) __dcbt((int)(o), (b))
#define ENVIO_ZERA(d) __dcbz128(0, (d))
#elif defined(BT3_TESTE_ENVIO)
#define ENVIO_PEDE(o, b) ((void)(o), (void)(b))
#define ENVIO_ZERA(d) memset((d), 0, 128) /* (o teste_envio.c: a linha zerada tem de sair inteira escrita) */
#else
#define ENVIO_PEDE(o, b) ((void)(o), (void)(b))
#define ENVIO_ZERA(d) ((void)(d))
#endif

/* s: a origem da faixa (4 linhas de tw pixels seguidas); pede: os bytes da origem a pedir antes, a partir de s (a faixa
   seguinte, e esta também na primeira faixa de um pedaço); zera: 1 com o dcbz128 */
static void envio_faixa32(const uint32_t *s, const uint8_t *pede_de, uint32_t pede, uint32_t tw, uint32_t dbp, uint32_t bw,
                          uint32_t x, uint32_t y, int zera) {
    const uint16_t *in = sIn32[y & 31];
    uint32_t base = (dbp + (y >> 5) * 32 * bw) << 6, fim = x + tw, o, r;

#ifdef GS_TEX_ADIADA
    if (sAd.origem) { /* (BT3_TEX_ADIADA) a origem é a memória do jogo citada pelo DMA: cada linha só lembra de onde viria */
        for (; x < fim; x += 8, s += 8) {
            ad_adia(((base + ((x >> 6) << 11) + (in[x & 63] & ~31u)) & 0xFFFFF) >> 5, s, tw);
        }
        return;
    }
#endif
    for (o = 0; o < pede; o += 128) {
        ENVIO_PEDE(o, pede_de);
    }
    for (; x < fim; x += 8, s += 8) {
        uint32_t *d = &sVram[(base + ((x >> 6) << 11) + (in[x & 63] & ~31u)) & 0xFFFFF];
#ifdef GS_TEX_ADIADA
        if (sAd.total != 0) {
            ad_solta((uint32_t)(d - sVram) >> 5); /* (escrita inteira agora: a pendência não vale mais) */
        }
#endif
        if (zera) {
            ENVIO_ZERA(d);
        }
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
}
#endif

#ifdef GS_ENVIO_IGUAL
int GsDraw_AlvoNasPaginas(uint32_t first, uint32_t last); /* gs_draw.c: um alvo válido (a geração dele é a da página) ali */
static int sEiLido;

/* As páginas que o envio inteiro toca (as que a geração sobe no fim do transfer_data): o hash do conteúdo delas
   (BT3_ENVIO_CONFERE) e se alguma nunca recebeu envio (gGsPageGen 0). */
static void envio_igual_paginas(uint32_t dbp, uint32_t dbw, uint32_t bits, uint32_t *first, uint32_t *last) {
    uint32_t rowbytes = (dbw ? dbw : 1) * 64 * bits / 8;
    *first = dbp / 32 + (gs.ty * rowbytes) / 8192;
    *last = dbp / 32 + ((gs.ty + gs.th) * rowbytes + 8191) / 8192;
    if (*last - *first > 511) {
        *last = *first + 511;
    }
}

static uint64_t envio_igual_soma(uint32_t first, uint32_t last) {
    uint64_t l[4] = {0x9E3779B97F4A7C15ull, 0xC2B2AE3D27D4EB4Full, 0x165667B19E3779F9ull, 0x27D4EB2F165667C5ull}, q;
    uint32_t pg, i, j;
    for (pg = first; pg <= last; pg++) {
        const uint32_t *w = &sVram[(pg & 511) * 2048];
        AD_PAGINA(pg, AD_IGUAL); /* (BT3_TEX_ADIADA) */
        for (i = 0; i < 2048; i += 8) {
            for (j = 0; j < 4; j++) {
                memcpy(&q, &w[i + j * 2], 8);
                l[j] = (l[j] ^ q) * 0x9FB21C651E98DF25ull;
                l[j] ^= l[j] >> 32;
            }
        }
    }
    q = (l[0] ^ (l[1] << 13 | l[1] >> 51) ^ (l[2] << 29 | l[2] >> 35) ^ (l[3] << 47 | l[3] >> 17)) * 0x9FB21C651E98DF25ull;
    return q ^ q >> 29;
}

static int envio_igual_nunca(uint32_t first, uint32_t last) {
    uint32_t pg;
    for (pg = first; pg <= last; pg++) {
        if (gGsPageGen[pg & 511] == 0) {
            return 1;
        }
    }
    return 0;
}

/* confere: BT3_ENVIO_CONFERE (o pulo é escrito e conferido). Uns 260 KB: a tabela e os selos dos blocos. */
static void envio_igual_liga(int confere) {
    EiEntrada *tab = (EiEntrada *)malloc(EI_TAM * sizeof(EiEntrada));
    uint32_t *blocos = (uint32_t *)malloc(EI_BLOCOS * sizeof(uint32_t));
#ifdef PORT_X360
    extern void Diario_Escrever(const char *formato, ...);
#endif
    if (tab == NULL || blocos == NULL) {
        free(tab);
        free(blocos);
#ifdef PORT_X360
        Diario_Escrever("gs: BT3_ENVIO_IGUAL=1: ERRO: sem mem\303\263ria para a tabela; o envio segue como antes");
#endif
        return;
    }
    ei_inicia(&sEi, tab, blocos, confere);
#ifdef PORT_X360
    Diario_Escrever("gs: BT3_ENVIO_IGUAL=1: o peda\303\247o de imagem com a mesma origem, o mesmo destino e o destino intacto desde "
                    "a vez anterior no quadro n\303\243o \303\251 escrito (tabela de %u vagas e %u blocos, %u KB)%s", EI_TAM, EI_BLOCOS,
                    (unsigned)((EI_TAM * sizeof(EiEntrada) + EI_BLOCOS * sizeof(uint32_t)) >> 10),
                    confere ? "; confer\303\252ncia total (BT3_ENVIO_CONFERE=1): cada pulo \303\251 escrito e conferido" : "");
#endif
}

static void envio_igual_le(void) {
    const char *e = getenv("BT3_ENVIO_IGUAL"), *c = getenv("BT3_ENVIO_CONFERE");
    sEiLido = 1;
#ifdef GS_ENVIO_ORIGEM
    if (sEo.sig != NULL) { /* (BT3_ENVIO_ORIGEM: as duas não andam juntas; o pulo deixaria o envio sem a vez do pedaço) */
#ifdef PORT_X360
        extern void Diario_Escrever(const char *formato, ...);
        if (e != NULL && atoi(e) != 0) {
            Diario_Escrever("gs: BT3_ENVIO_IGUAL=1 ignorada: o BT3_ENVIO_ORIGEM est\303\241 ligado");
        }
#endif
        return;
    }
#endif
    if (e != NULL && atoi(e) != 0) {
        envio_igual_liga(c != NULL && atoi(c) != 0);
    }
}

#ifdef PORT_X360
/* (BT3_ENVIO_IGUAL) o trecho no diário, junto da divisão (gs_draw.c, GsDraw_DesenhoResumo) */
void Gs_EnvioIgualResumo(void) {
    extern void Diario_Escrever(const char *formato, ...);
    static unsigned sQuadroAntes;
    EnvioIgual *e = &sEi;
    unsigned nq = sFrame - sQuadroAntes;
    double q = nq ? (double)nq : 1.0;
    if (e->tab == NULL) {
        return;
    }
    sQuadroAntes = sFrame;
    Diario_Escrever("gs: envio igual (BT3_ENVIO_IGUAL): %u quadros; por quadro %.1f peda\303\247os de imagem (%.0f KB), %.1f pulados "
                    "(%.0f KB sem c\303\263pia e sem subir a gera\303\247\303\243o), %.1f sem vez anterior, %.1f com o destino "
                    "reescrito desde a vez anterior (%.0f KB), %.1f de quadro anterior com o destino intacto (%.0f KB, n\303\243o "
                    "pulados), %.2f recusados pela marca, %.2f pelo alvo v\303\241lido, %.2f pela p\303\241gina nunca enviada, %.2f "
                    "fora (sem a GPU ou no quadro de exibi\303\247\303\243o); a decis\303\243o e os selos %.3f ms por quadro",
                    nq, e->pedacos / q, (double)e->bytes / 1024.0 / q, e->pulados / q, (double)e->bytesPulados / 1024.0 / q,
                    e->novos / q, e->reescritos / q, (double)e->bytesReescritos / 1024.0 / q, e->anteriores / q,
                    (double)e->bytesAnteriores / 1024.0 / q, e->marcaDif / q, e->recusaAlvo / q, e->recusaPagina / q, e->fora / q,
                    Gs_FamMs(e->tiques) / q);
    if (e->confere) {
        Diario_Escrever("gs: envio igual: confer\303\252ncia total (BT3_ENVIO_CONFERE): %u pulos escritos e conferidos pelo hash das "
                        "p\303\241ginas antes e depois, %u diverg\303\252ncias (a identidade, a marca e os selos diriam igual)",
                        e->conferidos, e->divergencias);
    }
    ei_zera(e);
}
#endif
#endif

#ifdef GS_ENVIO_ORIGEM
/* (BT3_ENVIO_ORIGEM) confere: BT3_ENVIO_ORIGEM_CONFERE. Uns 370 KB: as assinaturas dos blocos, a estimativa e as memórias. */
static void envio_origem_liga(int confere) {
    uint64_t *sig = (uint64_t *)malloc(EO_BLOCOS * sizeof(uint64_t));
    uint32_t *quadroBl = (uint32_t *)malloc(EO_BLOCOS * sizeof(uint32_t));
    uint8_t *lido = (uint8_t *)malloc(EO_BLOCOS);
    EoMemo *memo = (EoMemo *)malloc(EO_MEMO * sizeof(EoMemo)), *clut = (EoMemo *)malloc(EO_CLUT * sizeof(EoMemo));
    unsigned kb = (unsigned)((EO_BLOCOS * (sizeof(uint64_t) + sizeof(uint32_t) + 1) + (EO_MEMO + EO_CLUT) * sizeof(EoMemo)) >> 10);
#ifdef PORT_X360
    extern void Diario_Escrever(const char *formato, ...);
#endif
    if (sig == NULL || quadroBl == NULL || lido == NULL || memo == NULL || clut == NULL) {
        free(sig);
        free(quadroBl);
        free(lido);
        free(memo);
        free(clut);
#ifdef PORT_X360
        Diario_Escrever("gs: BT3_ENVIO_ORIGEM=1: ERRO: sem mem\303\263ria para as assinaturas (%u KB); o hash segue como antes", kb);
#endif
        return;
    }
    eo_inicia(&sEo, sig, quadroBl, lido, memo, clut, confere);
#ifdef PORT_X360
    Diario_Escrever("gs: BT3_ENVIO_ORIGEM=1: o hash de p\303\241gina e o da paleta pela origem dos envios (a soma de cada peda\303\247o, "
                    "o destino e a posi\303\247\303\243o), sem reler a VRAM quando o conte\303\272do volta (%u blocos, mem\303\263ria de "
                    "%u p\303\241ginas e %u paletas, %u KB)%s", EO_BLOCOS, EO_MEMO, EO_CLUT, kb,
                    confere ? "; confer\303\252ncia total (BT3_ENVIO_ORIGEM_CONFERE=1): cada hash da mem\303\263ria \303\251 "
                              "calculado tamb\303\251m e comparado" : "");
#else
    (void)kb;
#endif
}

static void envio_origem_le(void) {
    const char *e = getenv("BT3_ENVIO_ORIGEM"), *c = getenv("BT3_ENVIO_ORIGEM_CONFERE");
    sEoLido = 1;
    if (e == NULL || atoi(e) != 0) { /* (13/11/2026) ligado por padrão; BT3_ENVIO_ORIGEM=0 desliga */
        envio_origem_liga(c != NULL && atoi(c) != 0);
    }
    if (sEo.sig != NULL) { /* (BT3_SOMA_PEDE, envio_origem.h) a distância do pedido adiante da soma, em bytes */
        const char *pd = getenv("BT3_SOMA_PEDE");
        if (pd != NULL) {
            long n = atol(pd);
            sEoPede = n < 0 ? 0 : n > 65536 ? 65536u : (uint32_t)n;
        }
#ifdef PORT_X360
        {
            extern void Diario_Escrever(const char *formato, ...);
            Diario_Escrever("gs: BT3_SOMA_PEDE: a soma pede a mem\303\263ria %u bytes adiante (%s)", sEoPede,
                            pd != NULL ? "pelo environment.txt" : "por padr\303\243o");
        }
#endif
    }
    if (sEo.sig != NULL) { /* (BT3_SOMA_MEMO, envio_origem.h; padrão 1 no 360 desde 14/11/2026, "0" desliga) a soma lembrada dentro do trabalho */
        const char *m = getenv("BT3_SOMA_MEMO"), *mc = getenv("BT3_SOMA_MEMO_CONFERE");
        if (GS_CHAVE(m)) {
            EoSomaMemo *v = (EoSomaMemo *)calloc(EO_SOMA_MEMO, sizeof(EoSomaMemo));
            if (v != NULL) {
                sEoSm.trabalho = 1;
                sEoSm.confere = mc != NULL && atoi(mc) != 0;
                sEoSm.vagas = v;
            }
#ifdef PORT_X360
            {
                extern void Diario_Escrever(const char *formato, ...);
                Diario_Escrever(v == NULL ? "gs: BT3_SOMA_MEMO=1: ERRO: sem mem\303\263ria para as vagas; a soma segue como antes" :
                                "gs: BT3_SOMA_MEMO=1 (%s): a soma de cada peda\303\247o da mem\303\263ria do jogo lembrada dentro do "
                                "trabalho da grava\303\247\303\243o (%u vagas)%s", GS_CHAVE_ORIGEM(m), EO_SOMA_MEMO, sEoSm.confere ?
                                "; confer\303\252ncia total (BT3_SOMA_MEMO_CONFERE=1): todo acerto somado tamb\303\251m e "
                                "comparado" : "");
            }
#endif
        }
    }
}

/* (gs_draw.c, clut_hash) 1: h tem o hash da paleta, da memória (contado como evitado); 0: quem chama calcula e, com *sig
   diferente de 0, chama o Gs_EoClutFim com o resultado. Desligado: 0 e *sig 0. */
int Gs_EoClut(uint32_t cbp, uint32_t cpsm, uint32_t count, uint64_t *sig, uint32_t *h) {
    uint64_t t0;
    *sig = 0;
    if (sEo.sig == NULL) {
        return 0;
    }
    t0 = GS_FAM_TIQUE();
    sEo.clPedidos++;
    sEo.clutTinha = 0;
    *sig = eo_paleta(&sEo, cbp, cpsm, count);
    if (*sig == 0) {
        sEo.clSemSig++;
    } else if (eo_acha(sEo.clut, EO_CLUT, *sig, &sEo.clutHash)) {
        if (!sEo.confere) {
            *h = sEo.clutHash;
            sEo.clEvitados++;
            sEo.tMemo += GS_FAM_TIQUE() - t0;
            return 1;
        }
        sEo.clutTinha = 1;
    }
    sEo.tMemo += GS_FAM_TIQUE() - t0;
    return 0;
}

void Gs_EoClutFim(uint64_t sig, uint32_t h) {
    if (sEo.sig == NULL || sig == 0) {
        return;
    }
    if (sEo.clutTinha) {
        if (sEo.clutHash == h) {
            sEo.clConferidos++;
        } else {
            sEo.clDivergencias++;
        }
        sEo.clutTinha = 0;
    }
    eo_poe(&sEo, sEo.clut, EO_CLUT, sig, h);
}

#if defined(PORT_X360) || defined(BT3_TESTE_CLUT_DIRETO)
/* (BT3_CLUT_DIRETO=1, padrão 0) As cores de uma paleta sem assinatura lidas direto da VRAM emulada, no lugar de um vram_rw por
   cor (gs_draw.c, clut_hash: 186 por quadro no bloco das quatro vistas do Tag Team, 16 a 42 nos outros trechos; cada um com
   a chamada, o ei_bloco e os ganchos do BT3_ENVIO_ORIGEM e da cópia adiada, uns 0,45 ms por quadro no perfil do console, 14/11).
   As mesmas cores, na mesma ordem (o hash que o clut_hash faz delas não muda): o endereço é a conta do vram_rw com a largura
   1 (PSMCT32, PSMCT24, PSMCT16 e PSMCT16S; os outros formatos de paleta voltam 0 e seguem pelo vram_rw), e a ordem é a da
   decodificação (CSM1: 16 x 16 cores para as 256; para as 16, duas linhas de oito no 360 e uma de dezesseis no resto). Os
   ganchos do vram_rw de leitura, uma vez por bloco tocado: o BT3_TEX_ADIADA materializa as duas linhas de 128 bytes do bloco
   (a cópia adiada pode ter a linha ainda não escrita) e o BT3_ENVIO_ORIGEM marca o bloco como lido. Nada mais é tocado.
   BT3_CLUT_DIRETO_CONFERE=1 (com a chave): o clut_hash calcula também pelo vram_rw, compara os dois hashes e usa o do vram_rw
   (a imagem fica a de sem a chave); as diferenças contam no diário. BT3_CLUT_DIRETO_ESTRAGA=1 (só com a conferência): o
   caminho direto erra um bit de uma cor, para ver a conferência acusar. O teste no host: port/x360/tools/teste_clut_direto.sh. */
static int sCdLido, sCdLiga, sCdConfere, sCdEstraga;
static uint32_t sCdDiretas, sCdConferidas, sCdDivergencias, sCdTotal[3];

static void clut_direto_le(void) {
    const char *e = getenv("BT3_CLUT_DIRETO"), *c = getenv("BT3_CLUT_DIRETO_CONFERE"), *x = getenv("BT3_CLUT_DIRETO_ESTRAGA");
    sCdLido = 1;
    sCdLiga = GS_CHAVE(e); /* (BT3_CLUT_DIRETO: padrão 1 no 360 desde 14/11/2026, consolidado 9; "0" desliga) */
    sCdConfere = sCdLiga && c != NULL && atoi(c) != 0;
    sCdEstraga = sCdConfere && x != NULL && atoi(x) != 0;
#ifdef PORT_X360
    if (sCdLiga) {
        extern void Diario_Escrever(const char *formato, ...);
        Diario_Escrever("gs: BT3_CLUT_DIRETO=1: as cores das paletas sem assinatura lidas direto da VRAM, com os ganchos uma vez por "
                        "bloco, no lugar de um vram_rw por cor%s", sCdConfere ? sCdEstraga ?
                        "; confer\303\252ncia total (BT3_CLUT_DIRETO_CONFERE=1) com o caminho direto estragado de prop\303\263sito "
                        "(BT3_CLUT_DIRETO_ESTRAGA=1): tem de acusar diverg\303\252ncias" :
                        "; confer\303\252ncia total (BT3_CLUT_DIRETO_CONFERE=1): cada hash tamb\303\251m pelo vram_rw e comparado" : "");
    }
#endif
}

/* o bloco do pixel (x, y) de uma paleta em cbp (largura 1), como o vram_rw o calcula */
static uint32_t cd_bloco(uint32_t cbp, uint32_t cpsm, uint32_t x, uint32_t y) {
    if (cpsm == 0x02 || cpsm == 0x0A) {
        return cbp + ((y >> 1) & ~0x1Fu) + ((x >> 1) & ~0x1Fu) + (cpsm == 0x0A ? kBlock16S : kBlock16)[(y >> 3) & 7][(x >> 4) & 3];
    }
    return cbp + (y & ~0x1Fu) + ((x >> 1) & ~0x1Fu) + kBlock32[(y >> 3) & 3][(x >> 3) & 7];
}

/* 1: cor[0..count) tem as cores da paleta, como o vram_rw as lê; *confere: o clut_hash também calcula pelo vram_rw e chama o
   Gs_ClutConfere. 0: quem chama lê pelo vram_rw */
int Gs_ClutLe(uint32_t cbp, uint32_t cpsm, uint32_t count, uint32_t *cor, int *confere) {
    uint32_t w, h, x, y, i, pw, ph;
    int c16 = cpsm == 0x02 || cpsm == 0x0A;

    if (!sCdLido) {
        clut_direto_le();
    }
    if (!sCdLiga || (cpsm != 0x00 && cpsm != 0x01 && !c16) || (count != 16 && count != 256)) {
        return 0;
    }
#if defined(PORT_BIG_ENDIAN) || defined(BT3_TESTE_VU1)
    w = count == 16 ? 8 : 16; /* CLUT16 em CSM1: duas linhas de oito cores, como na decodificação */
#else
    w = 16;
#endif
    h = count / w;
    pw = c16 ? 16 : 8;
    ph = 8;
    for (y = 0; y < h; y += ph) { /* o gancho do BT3_ENVIO_ORIGEM (o bloco lido), uma vez por bloco */
        for (x = 0; x < w; x += pw) {
#ifdef GS_ENVIO_ORIGEM
            if (sEo.sig != NULL) {
                eo_lido(&sEo, cd_bloco(cbp, cpsm, x, y) & (EI_BLOCOS - 1));
            }
#endif
        }
    }
    for (i = 0; i < count; i++) {
        uint32_t b, k;
        x = i % w;
        y = i / w;
        b = cd_bloco(cbp, cpsm, x, y);
        if (c16) {
            uint32_t a = (b << 7) + kCol16[y & 7][x & 15];
            k = (a >> 1) & 0xFFFFF;
            AD_LINHA(k >> 5, AD_VRAMRW); /* (BT3_TEX_ADIADA) a linha do pixel, como o vram_rw (um teste e um desvio) */
            cor[i] = (GS_LE32(sVram[k]) >> ((a & 1) * 16)) & 0xFFFF;
        } else {
            k = ((b << 6) + kCol32[y & 7][x & 7]) & 0xFFFFF;
            AD_LINHA(k >> 5, AD_VRAMRW);
            cor[i] = GS_LE32(sVram[k]);
            if (cpsm == 0x01) {
                cor[i] &= 0xFFFFFF;
            }
        }
    }
    if (sCdEstraga) {
        cor[count >> 1] ^= 0x100;
    }
    sCdDiretas++;
    *confere = sCdConfere;
    return 1;
}

/* (a conferência) o hash do caminho direto e o do vram_rw */
void Gs_ClutConfere(uint32_t hDireto, uint32_t hVram) {
    if (hDireto == hVram) {
        sCdConferidas++;
    } else {
        sCdDivergencias++;
    }
}

#ifdef PORT_X360
/* (BT3_CLUT_DIRETO) o trecho no diário (gs_draw.c, GsDraw_DesenhoResumo) e, com final 1, a rodada inteira (o Port_Sair) */
void Gs_ClutDiretoResumo(int final) {
    extern void Diario_Escrever(const char *formato, ...);
    static unsigned sQuadroAntes, tQuadros;
    unsigned quadros = sFrame - sQuadroAntes;
    double q;
    if (!sCdLiga) {
        return;
    }
    sQuadroAntes = sFrame;
    tQuadros += quadros;
    sCdTotal[0] += sCdDiretas;
    sCdTotal[1] += sCdConferidas;
    sCdTotal[2] += sCdDivergencias;
    if (final) {
        quadros = tQuadros;
    }
    q = quadros ? (double)quadros : 1.0;
    Diario_Escrever("gs: paletas diretas (BT3_CLUT_DIRETO)%s: %u quadros; %.1f paletas lidas direto por quadro (%u no total)",
                    final ? ", a rodada inteira" : "", quadros, (final ? sCdTotal[0] : sCdDiretas) / q, sCdTotal[0]);
    if (sCdConfere) {
        Diario_Escrever("gs: paletas diretas: confer\303\252ncia total (BT3_CLUT_DIRETO_CONFERE)%s: %u paletas com o hash dos dois "
                        "caminhos igual, %u diverg\303\252ncias", final ? ", a rodada inteira" : "",
                        final ? sCdTotal[1] : sCdConferidas, final ? sCdTotal[2] : sCdDivergencias);
    }
    sCdDiretas = sCdConferidas = sCdDivergencias = 0;
}
#endif
#endif

#ifdef PORT_X360
/* (BT3_ENVIO_ORIGEM) o trecho no diário, junto da divisão (gs_draw.c, GsDraw_DesenhoResumo) */
void Gs_SomaMemoResumo(int final);
void Gs_EnvioOrigemResumo(void) {
    extern void Diario_Escrever(const char *formato, ...);
    static unsigned sQuadroAntes;
    EnvioOrigem *e = &sEo;
    unsigned nq = sFrame - sQuadroAntes;
    double q = nq ? (double)nq : 1.0;
    if (e->sig == NULL) {
        return;
    }
    sQuadroAntes = sFrame;
    Diario_Escrever("gs: envio pela origem (BT3_ENVIO_ORIGEM): %u quadros; por quadro %.1f peda\303\247os de imagem (%.0f KB), %.1f "
                    "rastreados pela origem (%.0f KB somados), recusados %.2f pelo formato e %.2f por escrita externa no envio, "
                    "%.2f fora do ret\303\242ngulo; blocos %.1f completos, %.1f parciais, %.1f de borda com assinatura e %.1f sem",
                    nq, e->pedacos / q, (double)e->bytes / 1024.0 / q, e->rastreados / q, (double)e->bytesRastreados / 1024.0 / q,
                    e->recFormato / q, e->recExterna / q, e->fora / q, e->blCompletos / q, e->blParciais / q, e->blBorda / q,
                    e->blBordaSem / q);
    Diario_Escrever("gs: envio pela origem: por quadro, hash de p\303\241gina %.1f pedidos com a gera\303\247\303\243o mudada, %.1f "
                    "evitados pela mem\303\263ria (%.0f KB n\303\243o relidos), %.1f sem assinatura, %.1f novos na mem\303\263ria; "
                    "paleta %.1f pedidas, %.1f evitadas, %.1f sem assinatura; bytes n\303\243o copiados 0 (a c\303\263pia segue); a "
                    "c\303\263pia adiada pularia %.0f KB (blocos completos de novo no quadro sem leitura no meio); custo por quadro: "
                    "a soma %.3f ms, os blocos %.3f ms, as mem\303\263rias %.3f ms",
                    e->pgPedidos / q, e->pgEvitados / q, e->pgEvitados * 8.0 / q, e->pgSemSig / q, e->pgNovos / q, e->clPedidos / q,
                    e->clEvitados / q, e->clSemSig / q, (double)e->bytesSuperados / 1024.0 / q, Gs_FamMs(e->tSoma) / q,
                    Gs_FamMs(e->tBlocos) / q, Gs_FamMs(e->tMemo) / q);
    if (e->confere) {
        Diario_Escrever("gs: envio pela origem: confer\303\252ncia total (BT3_ENVIO_ORIGEM_CONFERE): %u hashes de p\303\241gina e %u "
                        "de paleta da mem\303\263ria calculados e iguais, %u e %u diverg\303\252ncias (a assinatura diria igual)",
                        e->pgConferidos, e->clConferidos, e->pgDivergencias, e->clDivergencias);
    }
    eo_zera(e);
    Gs_SomaMemoResumo(0); /* (BT3_SOMA_MEMO) */
}

/* (BT3_SOMA_MEMO) o trecho no diário (com o do BT3_ENVIO_ORIGEM) e, com final 1, a rodada inteira (o Port_Sair: a janela do
   roteiro emudece os trechos) */
void Gs_SomaMemoResumo(int final) {
    extern void Diario_Escrever(const char *formato, ...);
    static unsigned sQuadroAntes, tQuadros;
    static uint32_t tPedidas, tAcertos, tConferidas, tDiverg, tSobrescritas, tTrabalhos;
    static uint64_t tBytesPedidos, tBytesEvitados;
    EoSomaLembra *m = &sEoSm;
    unsigned quadros;
    double q;
    if (m->vagas == NULL) {
        return;
    }
    quadros = sFrame - sQuadroAntes;
    sQuadroAntes = sFrame;
    tQuadros += quadros;
    tPedidas += m->pedidas;
    tAcertos += m->acertos;
    tConferidas += m->conferidas;
    tDiverg += m->divergencias;
    tSobrescritas += m->sobrescritas;
    tTrabalhos += m->trabalhos;
    tBytesPedidos += m->bytesPedidos;
    tBytesEvitados += m->bytesEvitados;
    if (final) {
        quadros = tQuadros;
    }
    q = quadros ? (double)quadros : 1.0;
    Diario_Escrever("gs: soma lembrada (BT3_SOMA_MEMO)%s: %u quadros; por quadro %.1f somas pedidas (%.0f KB), %.1f da mem\303\263ria "
                    "do trabalho (%.0f KB n\303\243o somados, %.1f%%), %.2f vagas sobrescritas, %.2f trabalhos",
                    final ? ", a rodada inteira" : "", quadros, (final ? tPedidas : m->pedidas) / q,
                    (double)(final ? tBytesPedidos : m->bytesPedidos) / 1024.0 / q, (final ? tAcertos : m->acertos) / q,
                    (double)(final ? tBytesEvitados : m->bytesEvitados) / 1024.0 / q,
                    (final ? tBytesPedidos : m->bytesPedidos) ? 100.0 * (double)(final ? tBytesEvitados : m->bytesEvitados) /
                    (double)(final ? tBytesPedidos : m->bytesPedidos) : 0.0, (final ? tSobrescritas : m->sobrescritas) / q,
                    (final ? tTrabalhos : m->trabalhos) / q);
    if (m->confere) {
        Diario_Escrever("gs: soma lembrada: confer\303\252ncia total (BT3_SOMA_MEMO_CONFERE)%s: %u acertos somados tamb\303\251m "
                        "e iguais, %u diverg\303\252ncias (a mem\303\263ria do jogo mudou dentro do trabalho)",
                        final ? ", a rodada inteira" : "", (final ? tConferidas : m->conferidas) - (final ? tDiverg : m->divergencias),
                        final ? tDiverg : m->divergencias);
    }
    m->pedidas = m->acertos = m->conferidas = m->divergencias = m->sobrescritas = m->trabalhos = 0;
    m->bytesPedidos = m->bytesEvitados = 0;
}
#endif
#endif

#if (defined(PORT_X360) || defined(BT3_TESTE_ENVIO_PIXEL)) && defined(BT3_GS_ESPERAS)
/* (BT3_ENVIO_PIXEL=1; padrão 1 no 360 desde 14/11/2026) O envio nos formatos que moram dentro de um pixel de 32 bits e ficavam fora das tabelas: o
   PSMCT24 (0x01, os 24 bits de baixo), o PSMT8H (0x1B, o byte de cima), o PSMT4HL (0x24, os bits 24 a 27) e o PSMT4HH (0x2C,
   os bits 28 a 31). Eles iam pixel a pixel pelo vram_rw (uma chamada, o ei_bloco e os ganchos do BT3_ENVIO_ORIGEM em cada
   pixel): no Tag Team em quatro vistas uns 1,2 ms da gravação por quadro de luta (perfil do console, 13/11: o vram_rw
   chamado pelo transfer_data, o ei_bloco dele e o salvamento dos registradores). Aqui pela tabela do PSMCT32 (sIn32: o
   endereço desses formatos é o do pixel de 32 bits), linha a linha como os formatos das tabelas, com a mesma leitura e
   escrita da palavra que o vram_rw faz (só os bits do formato mudam) e os ganchos do vram_rw (o bloco escrito por outro
   caminho do BT3_ENVIO_IGUAL e do BT3_ENVIO_ORIGEM) uma vez por bloco tocado em cada linha, não por pixel: os ganchos
   só zeram a assinatura do bloco, marcam o bloco lido e sobem um contador que só se compara por igualdade, então o estado
   que eles deixam é o mesmo. Os mesmos pixels que o laço do vram_rw escreve: (bytes * 8 + bits - 1) / bits a partir de
   gs.tpos, até o fim do retângulo, com os mesmos bytes da origem (o de 24 bits lê de 3 em 3, como ele). Os formatos de
   profundidade (0x30 em diante) seguem pelo vram_rw e são contados à parte.
   BT3_ENVIO_PIXEL_CONFERE=1 (com a chave): o pedaço vai pelos dois caminhos, o novo numa cópia dos 4 MB da VRAM e o do
   vram_rw na VRAM (a imagem fica a de sem a chave), e as palavras diferentes nos 4 MB contam divergências no diário. O teste
   no host: port/x360/tools/teste_envio_pixel.sh. */
#define GS_ENVIO_PIXEL 1
typedef struct EnvioPixel {
    uint32_t pedacos[5]; /* 0x01, 0x1B, 0x24, 0x2C pelo caminho novo; 4: outros formatos pelo vram_rw */
    uint64_t pixels[5];
    uint32_t conferidos, divergentes, palavras; /* pedaços conferidos, com diferença, palavras diferentes */
    uint32_t quadros;
} EnvioPixel;
static int sEpLido, sEpLiga, sEpConfere;
static EnvioPixel sEp, sEpTotal;
static uint32_t *sEpCopia; /* (a conferência) a cópia da VRAM */
#ifdef BT3_TESTE_ENVIO_PIXEL
static int sEpEstraga; /* (o teste no host) 1: o caminho novo erra um bit na cópia da conferência */
#endif

static int ep_formato(uint32_t psm) {
    return psm == 0x01 ? 0 : psm == 0x1B ? 1 : psm == 0x24 ? 2 : psm == 0x2C ? 3 : -1;
}

static void envio_pixel_le(void) {
    const char *e = getenv("BT3_ENVIO_PIXEL"), *c = getenv("BT3_ENVIO_PIXEL_CONFERE");
    sEpLido = 1;
    sEpLiga = GS_CHAVE(e);
    if (sEpLiga && c != NULL && atoi(c) != 0) {
        sEpCopia = (uint32_t *)malloc(sizeof(sVram));
        sEpConfere = sEpCopia != NULL;
    }
#ifdef PORT_X360
    if (sEpLiga) {
        extern void Diario_Escrever(const char *formato, ...);
        Diario_Escrever("gs: BT3_ENVIO_PIXEL=1 (%s): o envio em 24 bits, 8H, 4HL e 4HH pela tabela do PSMCT32, linha a linha, no "
                        "lugar do vram_rw pixel a pixel%s", GS_CHAVE_ORIGEM(e), sEpConfere ? "; confer\303\252ncia total (BT3_ENVIO_PIXEL_CONFERE=1): "
                        "cada peda\303\247o tamb\303\251m pelo vram_rw, numa c\303\263pia da VRAM, e os 4 MB comparados" :
                        c != NULL && atoi(c) != 0 ? "; ERRO: sem mem\303\263ria para a c\303\263pia da confer\303\252ncia" : "");
    }
#endif
}

/* os ganchos que o vram_rw de escrita chama, para o bloco do pixel (x, y) */
static void envio_pixel_ganchos(uint32_t bp, uint32_t bw, uint32_t psm, uint32_t x, uint32_t y) {
#ifdef GS_ENVIO_IGUAL
    if (sEi.tab != NULL) {
        ei_externa(&sEi, ei_bloco(bp, bw, psm, x, y));
    }
#endif
#ifdef GS_ENVIO_ORIGEM
    if (sEo.sig != NULL) {
        eo_externa(&sEo, ei_bloco(bp, bw, psm, x, y));
    }
#endif
    (void)bp, (void)bw, (void)psm, (void)x, (void)y;
}

/* n pixels do pedaço p, a partir da posição tpos do retângulo do envio corrente, na VRAM vram (a sVram, ou a cópia da
   conferência, sem os ganchos) */
static void envio_pixel(uint32_t *vram, const uint8_t *p, uint32_t n, uint32_t tpos, uint32_t dbp, uint32_t dbw, uint32_t dpsm,
                        int ganchos) {
    uint32_t bw = dbw ? dbw : 1, k = 0;
    while (k < n) {
        uint32_t col = tpos % gs.tw, y = gs.ty + tpos / gs.tw, x = gs.tx + col, run = gs.tw - col, j;
        const uint16_t *in = sIn32[y & 31];
        uint32_t base = (dbp + (y >> 5) * 32 * bw) << 6;
        if (run > n - k) {
            run = n - k;
        }
        for (j = 0; j < run; j++, x++, k++) {
            uint32_t *w = &vram[(base + ((x >> 6) << 11) + in[x & 63]) & 0xFFFFF], v;
            if (ganchos && (j == 0 || (x & 7) == 0)) { /* (um bloco tem 8 pixels de largura, alinhados a 8) */
                envio_pixel_ganchos(dbp, dbw, dpsm, x, y);
            }
            if (ganchos) {
                AD_LINHA((uint32_t)(w - sVram) >> 5, AD_PIXEL); /* (BT3_TEX_ADIADA) a palavra é lida e reescrita em parte */
            }
            v = GS_LE32(*w);
            switch (dpsm) {
            case 0x01: v = (v & 0xFF000000u) | (p[k * 3] | p[k * 3 + 1] << 8 | (uint32_t)p[k * 3 + 2] << 16); break;
            case 0x1B: v = (v & 0x00FFFFFFu) | (uint32_t)p[k] << 24; break;
            case 0x24: v = (v & 0xF0FFFFFFu) | ((uint32_t)(p[k >> 1] >> ((k & 1) * 4)) & 15) << 24; break;
            default: v = (v & 0x0FFFFFFFu) | ((uint32_t)(p[k >> 1] >> ((k & 1) * 4)) & 15) << 28; break;
            }
#ifdef BT3_TESTE_ENVIO_PIXEL
            if (sEpEstraga && !ganchos) {
                v ^= 1u;
            }
#endif
            *w = GS_LE32(v);
        }
        tpos += run;
    }
}

#ifdef PORT_X360
/* (BT3_ENVIO_PIXEL) o trecho no diário (gs_draw.c, GsDraw_DesenhoResumo) e, com final 1, a rodada inteira (o Port_Sair) */
void Gs_EnvioPixelResumo(int final) {
    extern void Diario_Escrever(const char *formato, ...);
    static unsigned sQuadroAntes;
    EnvioPixel *e = &sEp;
    double q;
    int k;
    if (!sEpLiga) {
        return;
    }
    sEp.quadros = sFrame - sQuadroAntes; /* o trecho (no final, o que ainda não entrou num trecho) entra no acumulado */
    sQuadroAntes = sFrame;
    for (k = 0; k < 5; k++) {
        sEpTotal.pedacos[k] += sEp.pedacos[k];
        sEpTotal.pixels[k] += sEp.pixels[k];
    }
    sEpTotal.conferidos += sEp.conferidos;
    sEpTotal.divergentes += sEp.divergentes;
    sEpTotal.palavras += sEp.palavras;
    sEpTotal.quadros += sEp.quadros;
    if (final) {
        e = &sEpTotal;
    }
    q = e->quadros ? (double)e->quadros : 1.0;
    Diario_Escrever("gs: envio por pixel (BT3_ENVIO_PIXEL)%s: %u quadros; por quadro, pela tabela do PSMCT32: 24 bits %.2f "
                    "peda\303\247os (%.0f pixels), 8H %.2f (%.0f), 4HL %.2f (%.0f), 4HH %.2f (%.0f); outros formatos ainda pelo "
                    "vram_rw %.2f (%.0f)", final ? ", a rodada inteira" : "", e->quadros, e->pedacos[0] / q, e->pixels[0] / q,
                    e->pedacos[1] / q, e->pixels[1] / q, e->pedacos[2] / q, e->pixels[2] / q, e->pedacos[3] / q, e->pixels[3] / q,
                    e->pedacos[4] / q, e->pixels[4] / q);
    if (sEpConfere) {
        Diario_Escrever("gs: envio por pixel: confer\303\252ncia total (BT3_ENVIO_PIXEL_CONFERE)%s: %u peda\303\247os pelos dois "
                        "caminhos, %u com a VRAM diferente (%u palavras)", final ? ", a rodada inteira" : "", e->conferidos,
                        e->divergentes, e->palavras);
    }
    memset(&sEp, 0, sizeof(sEp));
}
#endif
#endif

#ifdef GS_TEX_ADIADA
/* (BT3_TEX_ADIADA, tex_adiada.h) a chave e a conferência, lidas uma vez (o primeiro Gs_Gif de memória do jogo) */
static void tex_adiada_le(void) {
    const char *e = getenv("BT3_TEX_ADIADA"), *c = getenv("BT3_TEX_ADIADA_CONFERE");
    int confere = c != NULL && atoi(c) != 0;
    const uint32_t **src;
    uint32_t *tw, *ref = NULL;
    sAdLido = 1;
    if (!GS_CHAVE(e)) {
        return;
    }
    src = (const uint32_t **)calloc(AD_LINHAS, sizeof(src[0]));
    tw = (uint32_t *)calloc(AD_LINHAS, sizeof(tw[0]));
    if (confere) {
        ref = (uint32_t *)malloc(sizeof(sVram));
    }
    if (src == NULL || tw == NULL || (confere && ref == NULL)) {
        free((void *)src);
        free(tw);
        free(ref);
#ifdef PORT_X360
        {
            extern void Diario_Escrever(const char *formato, ...);
            Diario_Escrever("gs: BT3_TEX_ADIADA=1: ERRO: sem mem\303\263ria para a tabela das linhas; a c\303\263pia segue na hora");
        }
#endif
        return;
    }
    memset(&sAd, 0, sizeof(sAd));
    sAd.tw = tw;
    sAd.ref = ref;
    sAd.confere = confere;
    sAd.src = src; /* (por último: liga) */
#ifdef PORT_X360
    {
        extern void Diario_Escrever(const char *formato, ...);
        Diario_Escrever("gs: BT3_TEX_ADIADA=1 (%s): a c\303\263pia dos envios de textura adiada por linha de 128 bytes at\303\251 algu\303\251m "
                        "ler a VRAM ou o fim do trabalho da grava\303\247\303\243o (%u linhas, %u KB de tabela)%s", GS_CHAVE_ORIGEM(e), AD_LINHAS,
                        (unsigned)(AD_LINHAS * (sizeof(src[0]) + sizeof(tw[0])) >> 10),
                        confere ? "; confer\303\252ncia total (BT3_TEX_ADIADA_CONFERE=1): a linha do caminho normal guardada "
                                  "ao adiar, um veneno na VRAM e cada linha materializada comparada com a guardada" : "");
    }
#endif
}

#ifdef PORT_X360
/* (BT3_TEX_ADIADA) o trecho no diário (gs_draw.c, GsDraw_DesenhoResumo) e, com final 1, a rodada inteira (o Port_Sair: a
   janela do roteiro emudece os trechos) */
void Gs_TexAdiadaResumo(int final) {
    extern void Diario_Escrever(const char *formato, ...);
    static unsigned sQuadroAntes, tQuadros;
    static uint32_t tAdiadas, tSuperadas, tSoltas, tEsquecidas, tConferidas, tDiverg, tTudo, tMat[AD_N];
    uint32_t adiadas, superadas, soltas, esquecidas, conferidas, diverg, tudo, mat[AD_N], quadros, k, matTotal = 0;
    double q;
    if (sAd.src == NULL) {
        return;
    }
    quadros = sFrame - sQuadroAntes;
    sQuadroAntes = sFrame;
    tQuadros += quadros;
    tAdiadas += sAd.adiadas;
    tSuperadas += sAd.superadas;
    tSoltas += sAd.soltas;
    tEsquecidas += sAd.esquecidas;
    tConferidas += sAd.conferidas;
    tDiverg += sAd.divergencias;
    tTudo += sAd.chamadasTudo;
    for (k = 0; k < AD_N; k++) {
        tMat[k] += sAd.mat[k];
    }
    if (final) {
        quadros = tQuadros; adiadas = tAdiadas; superadas = tSuperadas; soltas = tSoltas; esquecidas = tEsquecidas;
        conferidas = tConferidas; diverg = tDiverg; tudo = tTudo;
        memcpy(mat, tMat, sizeof(mat));
    } else {
        adiadas = sAd.adiadas; superadas = sAd.superadas; soltas = sAd.soltas; esquecidas = sAd.esquecidas;
        conferidas = sAd.conferidas; diverg = sAd.divergencias; tudo = sAd.chamadasTudo;
        memcpy(mat, sAd.mat, sizeof(mat));
    }
    for (k = 0; k < AD_N; k++) {
        matTotal += mat[k];
    }
    q = quadros ? (double)quadros : 1.0;
    Diario_Escrever("gs: c\303\263pia adiada (BT3_TEX_ADIADA)%s: %u quadros; por quadro, linhas de 128 bytes: %.0f adiadas, %.0f "
                    "trocadas antes de escritas e %.0f soltas por uma escrita inteira (%.0f KB n\303\243o copiados), %.0f "
                    "materializadas (%.0f KB): pelo vram_rw %.0f, bloco %.0f, hash %.0f, decodifica\303\247\303\243o %.0f, "
                    "origem %.0f, envio igual %.0f, escrita parcial %.0f, envio por pixel %.0f, fim do trabalho %.0f, estado %.0f; "
                    "esquecidas pelo StateBack %u; %.1f materializa\303\247\303\265es inteiras",
                    final ? ", a rodada inteira" : "", quadros, adiadas / q, superadas / q, soltas / q,
                    (superadas + soltas) * 0.125 / q, matTotal / q, matTotal * 0.125 / q, mat[AD_VRAMRW] / q, mat[AD_BLOCO] / q,
                    mat[AD_HASH] / q, mat[AD_DECODE] / q, mat[AD_ORIGEM] / q, mat[AD_IGUAL] / q, mat[AD_ESCRITA] / q,
                    mat[AD_PIXEL] / q, mat[AD_FIM] / q, mat[AD_ESTADO] / q, esquecidas, tudo / q);
    if (sAd.confere) {
        Diario_Escrever("gs: c\303\263pia adiada: confer\303\252ncia total (BT3_TEX_ADIADA_CONFERE)%s: %u linhas materializadas "
                        "comparadas com a do caminho normal, %u diverg\303\252ncias (a origem mudou antes do fim do trabalho, ou a "
                        "materializa\303\247\303\243o errou); pendentes agora %u", final ? ", a rodada inteira" : "", conferidas,
                        diverg, (unsigned)sAd.total);
    }
    sAd.adiadas = sAd.superadas = sAd.soltas = sAd.esquecidas = sAd.conferidas = sAd.divergencias = sAd.chamadasTudo = 0;
    memset(sAd.mat, 0, sizeof(sAd.mat));
}
#endif
#endif

#if defined(PORT_BIG_ENDIAN) || defined(BT3_TESTE_VU1)
static void transfer_data_cortes_corpo(const uint8_t *p, uint32_t bytes);
static void transfer_data(const uint8_t *p, uint32_t bytes) {
    GS_CORTES_ENTRA(COR_ENVIO);
    transfer_data_cortes_corpo(p, bytes);
    GS_CORTES_SAI();
}
static void transfer_data_cortes_corpo(const uint8_t *p, uint32_t bytes) {
#else
static void transfer_data(const uint8_t *p, uint32_t bytes) {
#endif
    uint32_t dbp = (gs.bitbltbuf >> 32) & 0x3FFF, dbw = (gs.bitbltbuf >> 48) & 0x3F, dpsm = (gs.bitbltbuf >> 56) & 0x3F;
    uint32_t bits, total, i;
#ifdef BT3_GS_ESPERAS
    uint64_t famT;
    int faixas; /* o envio por linhas de cache serve a este envio (o formato e o alinhamento do retângulo) */
    uint32_t primeira = 1;
#endif
#if defined(BT3_GS_ESPERAS) && defined(BT3_GPU_FALSO)
    static FILE *sEnvioConta;
    static int sEnvioContaLida;
    struct timespec ct0;
    uint32_t ctpos = gs.tpos, cfaixas = 0;
#endif
#ifdef GS_ENVIO_ORIGEM
    int eoTem = 0;                /* (BT3_ENVIO_ORIGEM) os blocos do pedaço são atualizados depois da cópia */
    uint32_t eoT0 = 0, eoT1 = 0;  /* os pixels do retângulo que este pedaço escreve */
    uint64_t eoR = 0, eoTq = 0;
#endif
#ifdef GS_ENVIO_PIXEL
    int epConf = 0; /* (BT3_ENVIO_PIXEL_CONFERE) o pedaço foi pelo caminho novo na cópia; o laço do vram_rw escreve a VRAM */
#endif
#ifdef GS_ENVIO_IGUAL
    int eiTem = 0, eiConf = 0; /* (BT3_ENVIO_IGUAL) o pedaço entra na tabela depois de escrito; o pulo vai ser conferido */
    uint32_t eiYa = 0, eiYb = 0, eiDst = 0, eiPos = 0, eiReg = 0, eiTpos = 0, eiFirst = 0, eiLast = 0;
    uint64_t eiAntes = 0, eiT0 = 0;
#endif

    if (!gs.transfer || gs.tw == 0) {
        return;
    }
#ifdef BT3_GS_ESPERAS
    GS_FAM_INI(famT);
    gGsFamBytes += bytes;
#endif
#if defined(BT3_GS_ESPERAS) && defined(BT3_GPU_FALSO)
    /* (F5, etapa 8, gravação, seção 18; só nas builds --gpu do WSL) BT3_ENVIO_CONTA=arquivo: uma linha por chamada (um
       pedaço IMAGE de um envio): o quadro, o formato, dbp, dbw, o retângulo, a posição no começo, os bytes, o tempo em ns
       e os pixels que foram pelo envio por linhas de cache. O envio_conta.py soma por formato e por alinhamento. */
    if (!sEnvioContaLida) {
        sEnvioContaLida = 1;
        if (getenv("BT3_ENVIO_CONTA") != NULL) {
            sEnvioConta = fopen(getenv("BT3_ENVIO_CONTA"), "w");
        }
    }
    if (sEnvioConta != NULL) {
        clock_gettime(CLOCK_MONOTONIC, &ct0);
    }
#endif
#ifdef PORT_X360
    gPicosEnvios++;
    gPicosEnvioBytes += bytes;
#endif
    /* A picture uploaded straight into a display buffer (the movies: page 0, 512 wide, the second buffer 448 lines
       down): the GPU back end has to copy it from GS memory into that buffer's texture at the end of the frame. */
    if (dbp == 0 && dbw == 8 && Gs_PsmBits(dpsm) == 32) {
        unsigned bit = gs.ty < 448 ? 1u : 2u;
#ifdef PORT_X360
        /* (F6, etapa 6) The movie drawn on the 360 (port/x360/src/f2/filme360.c): the picture is already in a texture
           of the back end. Its draw, carrying its number, at the first of its 896 uploads (the numbers only grow, and
           the 360's back end never clears gGsFbUploads); GS memory is not written. */
        if (gFilme360Imagem != 0) {
            static unsigned sGravada;
            uint32_t px = bytes * 8 / (uint32_t)Gs_PsmBits(dpsm), total0 = gs.tw * gs.th;
            if (sGravada != gFilme360Imagem && sGpu) {
                sGravada = gFilme360Imagem;
                GsGpu_FbUpload(bit == 2);
            }
            gs.tpos = gs.tpos + px > total0 ? total0 : gs.tpos + px;
#ifdef BT3_GS_ESPERAS
            GS_FAM_FIM(GS_FAM_ENVIO, famT);
#endif
            return;
        }
#endif
        if (!(gGsFbUploads & bit) && sGpu) {
            GsGpu_FbUpload(bit == 2); /* its place among the frame's draws: after the clear, before a fade */
        }
        gGsFbUploads |= bit;
    }
    bits = (uint32_t)Gs_PsmBits(dpsm);
    total = gs.tw * gs.th;
#ifdef GS_ENVIO_ORIGEM
    /* (BT3_ENVIO_ORIGEM, envio_origem.h) a identidade do pedaço, antes da cópia (a soma deixa a origem no cache dela) */
    if (!sEoLido) {
        envio_origem_le();
    }
    if (sEo.sig != NULL) {
        sEo.pedacos++;
        sEo.bytes += bytes;
        if (gs.tpos < total && eo_formato_tabela(dpsm)) {
            uint32_t n = bytes * 8 / bits;
            eoTq = GS_FAM_TIQUE();
            eoTem = 1;
            eoT0 = gs.tpos;
            eoT1 = gs.tpos + n > total ? total : gs.tpos + n;
            eoR = eo_pedaco(&sEo, p, bytes, gs.tpos);
            sEo.tSoma += GS_FAM_TIQUE() - eoTq;
        } else if (gs.tpos >= total) {
            sEo.fora++; /* (nada escrito) */
        } else {
            (void)eo_pedaco(&sEo, p, bytes, gs.tpos); /* (só conta a recusa: o vram_rw zera os blocos que escreve) */
        }
    }
#endif
#ifdef GS_ENVIO_IGUAL
    /* (BT3_ENVIO_IGUAL, envio_igual.h) os formatos do envio por tabelas; o pedaço que o destino já tem não é escrito */
    if (!sEiLido) {
        envio_igual_le();
    }
    if (sEi.tab != NULL && gs.tpos < total && (dpsm == 0x00 || dpsm == 0x02 || dpsm == 0x0A || dpsm == 0x13 || dpsm == 0x14)) {
        uint32_t n = bytes * 8 / bits, fim = gs.tpos + n > total ? total : gs.tpos + n;
        int r = -1;
        eiT0 = GS_FAM_TIQUE();
        eiTem = 1;
        eiYa = gs.ty + gs.tpos / gs.tw;
        eiYb = gs.ty + (fim - 1) / gs.tw;
        eiDst = dbp | dbw << 14 | dpsm << 20;
        eiPos = gs.tx | gs.ty << 11;
        eiReg = gs.tw | gs.th << 12;
        eiTpos = gs.tpos;
        sEi.pedacos++;
        sEi.bytes += bytes;
        if (sGpu && !(dbp == 0 && dbw == 8 && bits == 32)) {
            r = ei_decide(&sEi, p, bytes, eiDst, eiPos, eiReg, eiTpos, sFrame, eiYa, eiYb);
        }
        switch (r) {
        case EI_NOVO: sEi.novos++; break;
        case EI_MARCA: sEi.marcaDif++; break;
        case EI_REESCRITO: sEi.reescritos++; sEi.bytesReescritos += bytes; break;
        case EI_ANTERIOR: sEi.anteriores++; sEi.bytesAnteriores += bytes; break;
        case EI_PULA:
            envio_igual_paginas(dbp, dbw, bits, &eiFirst, &eiLast);
            if (envio_igual_nunca(eiFirst, eiLast)) {
                sEi.recusaPagina++;
            } else if (GsDraw_AlvoNasPaginas(eiFirst, eiLast)) {
                sEi.recusaAlvo++;
            } else {
                sEi.pulados++;
                sEi.bytesPulados += bytes;
                if (sEi.confere) {
                    eiConf = 1;
                    eiAntes = envio_igual_soma(eiFirst, eiLast);
                } else {
                    gs.tpos = fim; /* os mesmos bytes já estão lá: nada escrito, a geração das páginas fica */
                    sEi.tiques += GS_FAM_TIQUE() - eiT0;
                    GS_FAM_FIM(GS_FAM_ENVIO, famT);
                    return;
                }
            }
            break;
        default: sEi.fora++; break;
        }
        sEi.tiques += GS_FAM_TIQUE() - eiT0;
    }
#endif
    /* The formats textures and palettes come in, a row at a time with the tables (the game uploads the stage's
       textures again and again in every frame: this loop was a quarter of the renderer's time). The same writes
       as vram_rw makes. */
    i = 0;
#ifdef BT3_GS_ESPERAS
    if (sEnvioRapido < 0) {
#ifdef PORT_X360
        sEnvioRapido = getenv("BT3_ENVIO_RAPIDO") != NULL ? atoi(getenv("BT3_ENVIO_RAPIDO")) : 1; /* (ligado no 360 desde 23/10) */
#else
        sEnvioRapido = getenv("BT3_ENVIO_RAPIDO") != NULL ? atoi(getenv("BT3_ENVIO_RAPIDO")) : 0;
#endif
        if (sEnvioRapido == 1 && ((uintptr_t)sVram & 127) != 0) {
            sEnvioRapido = 2; /* (a VRAM fora da linha: o dcbz128 zeraria o vizinho) */
        }
        if (sEnvioRapido != 1 && sEnvioRapido != 2) {
            sEnvioRapido = 0;
        }
    }
    faixas = sEnvioRapido != 0 && dpsm == 0x00 && (gs.tx & 7) == 0 && (gs.tw & 7) == 0;
#endif
    if (dpsm == 0x00 || dpsm == 0x02 || dpsm == 0x0A || dpsm == 0x13 || dpsm == 0x14) {
        uint32_t bw = dbw ? dbw : 1, count = bytes * 8 / bits;
        uint8_t *vram8 = (uint8_t *)sVram; /* GS memory and the IMAGE data are the PS2's bytes, on any host */
        uint16_t *vram16 = (uint16_t *)sVram;
        while (i < count && gs.tpos < total) {
            uint32_t col = gs.tpos % gs.tw, y = gs.ty + gs.tpos / gs.tw, x = gs.tx + col, run = gs.tw - col, j;
#ifdef BT3_GS_ESPERAS
            /* uma faixa de 4 linhas inteiras, começando numa linha alinhada a 4, toda neste pedaço e no retângulo */
            if (faixas && col == 0 && (y & 3) == 0 && count - i >= 4 * gs.tw && total - gs.tpos >= 4 * gs.tw) {
                uint32_t resto = (count - i) * 4, pede = 8 * gs.tw * 4; /* esta (na primeira) e a seguinte */
                if (pede > resto) {
                    pede = resto;
                }
                if (!primeira) { /* só a seguinte: esta já foi pedida */
                    pede = pede > 4 * gs.tw * 4 ? pede - 4 * gs.tw * 4 : 0;
                }
                envio_faixa32((const uint32_t *)(p + i * 4), p + i * 4 + (primeira ? 0 : 4 * gs.tw * 4), pede, gs.tw, dbp, bw, x, y, sEnvioRapido == 1);
                primeira = 0;
                i += 4 * gs.tw;
                gs.tpos += 4 * gs.tw;
#ifdef BT3_GPU_FALSO
                cfaixas += 4 * gs.tw;
#endif
                continue;
            }
#endif
            if (run > count - i) {
                run = count - i;
            }
            AD_RET(dbp, bw, dpsm, x, y, run, 1, AD_ESCRITA); /* (BT3_TEX_ADIADA) um trecho de linha: as linhas dele em parte */
            if (dpsm == 0x13) {
                const uint16_t *in = sIn8[y & 63];
                uint32_t base = (dbp + (y >> 6) * 32 * (bw >> 1)) << 8;
                for (j = 0; j < run; j++, x++) {
                    vram8[(base + ((x >> 7) << 13) + in[x & 127]) & 0x3FFFFF] = p[i + j];
                }
            } else if (dpsm == 0x14) {
                const uint16_t *in = sIn4[y & 127];
                uint32_t base = (dbp + (y >> 7) * 32 * (bw >> 1)) << 9;
                for (j = 0; j < run; j++, x++) {
                    uint32_t a = base + ((x >> 7) << 14) + in[x & 127], k = i + j;
                    uint8_t *b = &vram8[(a >> 1) & 0x3FFFFF];
                    uint32_t c = (p[k >> 1] >> ((k & 1) * 4)) & 15;
                    *b = (a & 1) ? (uint8_t)((*b & 0x0F) | c << 4) : (uint8_t)((*b & 0xF0) | c);
                }
            } else if (dpsm == 0x00) {
                const uint16_t *in = sIn32[y & 31];
                uint32_t base = (dbp + (y >> 5) * 32 * bw) << 6;
#ifdef BT3_GS_ESPERAS
                /* (F5, etapa 8, gravação) Em grupos de 8 pixels: com x múltiplo de 8 os 8 pixels caem no mesmo bloco, nas
                   palavras o, o+1, o+4, o+5, o+8, o+9, o+12 e o+13 (kCol32: cada linha é c, c+1, c+4, c+5, ... com c par),
                   e o + 13 não sai do bloco de 64 palavras (nem passa da volta da máscara, que é múltipla de 64). Uma
                   consulta por grupo no lugar de 8; as pontas fora de um grupo pelo laço de antes. As cópias seguem de 4
                   bytes, como antes: a origem (o pacote do jogo) só é alinhada a 4 quando o grupo começa num pixel
                   ímpar, e no Xenon um acesso de 8 bytes desalinhado pode custar uma exceção. Os mesmos bytes nos
                   mesmos lugares. */
                const uint8_t *src = &p[i * 4];
                j = 0;
                for (; j < run && (x & 7) != 0; j++, x++, src += 4) {
                    memcpy(&sVram[(base + ((x >> 6) << 11) + in[x & 63]) & 0xFFFFF], src, 4);
                }
                for (; j + 8 <= run; j += 8, x += 8, src += 32) {
                    uint32_t *d = &sVram[(base + ((x >> 6) << 11) + in[x & 63]) & 0xFFFFF];
                    memcpy(d, src, 4);
                    memcpy(d + 1, src + 4, 4);
                    memcpy(d + 4, src + 8, 4);
                    memcpy(d + 5, src + 12, 4);
                    memcpy(d + 8, src + 16, 4);
                    memcpy(d + 9, src + 20, 4);
                    memcpy(d + 12, src + 24, 4);
                    memcpy(d + 13, src + 28, 4);
                }
                for (; j < run; j++, x++, src += 4) {
                    memcpy(&sVram[(base + ((x >> 6) << 11) + in[x & 63]) & 0xFFFFF], src, 4);
                }
#else
                for (j = 0; j < run; j++, x++) {
                    memcpy(&sVram[(base + ((x >> 6) << 11) + in[x & 63]) & 0xFFFFF], &p[(i + j) * 4], 4);
                }
#endif
            } else {
                const uint16_t *in = sIn16[dpsm == 0x0A][y & 63];
                uint32_t base = (dbp + (y >> 6) * 32 * bw) << 7;
                for (j = 0; j < run; j++, x++) {
                    memcpy(&vram16[(base + ((x >> 6) << 12) + in[x & 63]) & 0x1FFFFF], &p[(i + j) * 2], 2);
                }
            }
            i += run;
            gs.tpos += run;
        }
    }
#ifdef GS_ENVIO_PIXEL
    /* (BT3_ENVIO_PIXEL) os formatos de dentro de um pixel de 32 bits pela tabela; os outros contados (ficam no laço abaixo) */
    if (i * bits < bytes * 8 && gs.tpos < total) {
        int f = ep_formato(dpsm);
        uint32_t n = (bytes * 8 + bits - 1) / bits - i;
        if (!sEpLido) {
            envio_pixel_le();
        }
        if (n > total - gs.tpos) {
            n = total - gs.tpos;
        }
        if (sEpLiga) {
            sEp.pedacos[f < 0 ? 4 : f]++;
            sEp.pixels[f < 0 ? 4 : f] += n;
        }
        if (sEpLiga && f >= 0 && i == 0) {
            if (sEpConfere) {
                AD_TUDO(AD_PIXEL); /* (BT3_TEX_ADIADA: a VRAM inteira é lida) */
                memcpy(sEpCopia, sVram, sizeof(sVram));
                envio_pixel(sEpCopia, p, n, gs.tpos, dbp, dbw, dpsm, 0);
                epConf = 1;
            } else {
                envio_pixel(sVram, p, n, gs.tpos, dbp, dbw, dpsm, 1);
                gs.tpos += n;
                i = n;
            }
        }
    }
#endif
    for (; i * bits < bytes * 8 && gs.tpos < total; gs.tpos++, i++) {
        uint32_t x = gs.tx + gs.tpos % gs.tw, y = gs.ty + gs.tpos / gs.tw, c;

        switch (bits) {
        case 32: c = p[i * 4] | p[i * 4 + 1] << 8 | p[i * 4 + 2] << 16 | (uint32_t)p[i * 4 + 3] << 24; break;
        case 24: c = p[i * 3] | p[i * 3 + 1] << 8 | p[i * 3 + 2] << 16; break;
        case 16: c = p[i * 2] | p[i * 2 + 1] << 8; break;
        case 8: c = p[i]; break;
        default: c = (p[i / 2] >> ((i & 1) * 4)) & 15; break;
        }
        vram_rw(dbp, dbw, dpsm, x, y, 1, c);
    }
#ifdef GS_ENVIO_PIXEL
    if (epConf) { /* (BT3_ENVIO_PIXEL_CONFERE) a VRAM do vram_rw contra a cópia do caminho novo */
        uint32_t k, dif = 0;
        sEp.conferidos++;
        if (memcmp(sEpCopia, sVram, sizeof(sVram)) != 0) {
            for (k = 0; k < (uint32_t)(sizeof(sVram) / 4); k++) {
                dif += sEpCopia[k] != sVram[k];
            }
            sEp.divergentes++;
            sEp.palavras += dif;
        }
    }
#endif
#ifdef GS_ENVIO_IGUAL
    if (eiConf) { /* (BT3_ENVIO_CONFERE) o pulo escrito: sem mudança, a geração fica como no pulo; com, é uma divergência */
        if (envio_igual_soma(eiFirst, eiLast) == eiAntes) {
            sEi.conferidos++;
            GS_FAM_FIM(GS_FAM_ENVIO, famT);
            return;
        }
        sEi.divergencias++;
    }
#endif
    /* which pages changed: every page the rectangle can touch (pages are 8 KB = 32 blocks) */
    {
        uint32_t rowbytes = (dbw ? dbw : 1) * 64 * bits / 8, first = dbp / 32 + (gs.ty * rowbytes) / 8192;
        uint32_t last = dbp / 32 + ((gs.ty + gs.th) * rowbytes + 8191) / 8192;
        for (i = first; i <= last; i++) {
            PD_ENVIO(i & 511); /* (BT3_PALETA_DIAG) o primeiro e o último envio da página */
            gGsPageGen[i & 511]++;
        }
#if defined(PORT_BIG_ENDIAN) || defined(BT3_TESTE_VU1)
        gGsPageEpoch++;
#endif
    }
#ifdef GS_ENVIO_ORIGEM
    if (eoTem) { /* (BT3_ENVIO_ORIGEM) escrito: as assinaturas dos blocos que o pedaço tocou */
        eoTq = GS_FAM_TIQUE();
        eo_blocos(&sEo, dbp, dbw, dpsm, gs.tx, gs.ty, gs.tw, gs.th, eoT0, eoT1, eoR, sFrame);
        sEo.tBlocos += GS_FAM_TIQUE() - eoTq;
    }
#endif
#ifdef GS_ENVIO_IGUAL
    if (eiTem) { /* (BT3_ENVIO_IGUAL) escrito: um selo novo nos blocos dele, e a vez na tabela */
        eiT0 = GS_FAM_TIQUE();
        ei_grava(&sEi, p, bytes, eiDst, eiPos, eiReg, eiTpos, sFrame, eiYa, eiYb);
        sEi.tiques += GS_FAM_TIQUE() - eiT0;
    }
#endif
#if defined(BT3_GS_ESPERAS) && defined(BT3_GPU_FALSO)
    if (sEnvioConta != NULL) {
        struct timespec ct1;
        clock_gettime(CLOCK_MONOTONIC, &ct1);
        fprintf(sEnvioConta, "%u %x %x %u %u %u %u %u %u %u %lld %u\n", (unsigned)sFrame, (unsigned)dpsm, (unsigned)dbp,
                (unsigned)dbw, (unsigned)gs.tx, (unsigned)gs.ty, (unsigned)gs.tw, (unsigned)gs.th, (unsigned)ctpos,
                (unsigned)bytes, (long long)(ct1.tv_sec - ct0.tv_sec) * 1000000000LL + (ct1.tv_nsec - ct0.tv_nsec),
                (unsigned)cfaixas);
    }
#endif
#ifdef BT3_GS_ESPERAS
    GS_FAM_FIM(GS_FAM_ENVIO, famT);
#endif
}

/* PRMODECONT.AC = 1: the attributes (shading, texturing, fogging, blending, ...) are PRIM's own; AC = 0: they come
   from PRMODE and PRIM only gives the primitive type. The game switches to PRMODE for its shadow passes. */
static void prim_update(void) {
    gs.prim = (gs.prmodecont & 1) ? gs.primRaw : (gs.primRaw & 7) | (gs.prmode & 0x7F8);
}

static void reg_write(uint32_t addr, uint64_t d) {
    sStat[4]++;
    if (sDumpFrame == (int)sFrame && (addr == 0x4C || addr == 0x4D || addr == 0x18 || addr == 0x19 || addr == 0x40 || addr == 0x41 ||
                                       addr == 0x4E || addr == 0x4F || addr == 0x1A || addr == 0x1B)) {
        fprintf(stderr, "  reg %02x = %llx\n", addr, (unsigned long long)d);
    }
    switch (addr) {
    case 0x00: gs.primRaw = d; prim_update(); gs.vcount = 0; gs.strip = 0; break;
    case 0x01: gs.rgbaq = d; { uint32_t q = (uint32_t)(d >> 32); memcpy(&gs.q, &q, 4); } break;
    case 0x02: gs.st = d; break;
    case 0x03: gs.uv = d; break;
    case 0x04: vertex(d & 0xFFFF, (d >> 16) & 0xFFFF, (uint32_t)((d >> 32) & 0xFFFFFF), 1); break;
    case 0x05: vertex(d & 0xFFFF, (d >> 16) & 0xFFFF, (uint32_t)(d >> 32), 1); break;
    case 0x06: case 0x07: gs.tex0[addr - 6] = d; break;
    case 0x08: case 0x09: gs.clamp[addr - 8] = d; break;
    case 0x0C: vertex(d & 0xFFFF, (d >> 16) & 0xFFFF, (uint32_t)((d >> 32) & 0xFFFFFF), 0); break;
    case 0x0D: vertex(d & 0xFFFF, (d >> 16) & 0xFFFF, (uint32_t)(d >> 32), 0); break;
    case 0x14: case 0x15: gs.tex1[addr - 0x14] = d; break;
    case 0x16: case 0x17: gs.tex0[addr - 0x16] = (gs.tex0[addr - 0x16] & ~0x1FFFFFE003F00000ull) | (d & 0x1FFFFFE003F00000ull); break; /* TEX2: PSM and CLUT fields */
    case 0x18: case 0x19: gs.xyoffset[addr - 0x18] = d; break;
    case 0x1A: gs.prmodecont = d; prim_update(); break;
    case 0x1B: gs.prmode = d; prim_update(); break;
    case 0x3B: gs.texa = d; break;
    case 0x40: case 0x41: gs.scissor[addr - 0x40] = d; break;
    case 0x42: case 0x43: gs.alpha[addr - 0x42] = d; break;
    case 0x47: case 0x48: gs.test[addr - 0x47] = d; break;
    case 0x4A: case 0x4B: gs.fba[addr - 0x4A] = d & 1; break;
    case 0x4C: case 0x4D: gs.frame[addr - 0x4C] = d; break;
    case 0x4E: case 0x4F: gs.zbuf[addr - 0x4E] = d; break;
    case 0x50: gs.bitbltbuf = d; break;
    case 0x51: gs.trxpos = d; break;
    case 0x52: gs.trxreg = d; break;
    case 0x53: gs.trxdir = d; transfer_begin(); break;
    case 0x7F: if (sGpu) { GsGpu_Native((int)d); } break; /* not a GS register: the port's marker (gs_marker.c) */
    default: break;
    }
}

void Gs_RegWrite(uint32_t addr, uint64_t d) {
    reg_write(addr, d);
}

int GsGpu_Enabled(void) {
    return sGpu;
}

#ifdef GS_GIF_VERT
/* (BT3_GIF_VERTICES=1; padrão 1 no 360 desde 14/11/2026) O decodificador de um GIFtag inteiro. Os efeitos, as partículas e o HUD chegam como um
   GIFtag por primitiva (src/battle/eft_*.c: REGLIST de 12 ou 14 registradores, PRIM, TEX0 e três ou quatro vezes RGBAQ, ST
   e XYZ2), e cada registrador passava pelo laço do Gs_Gif, pelo reg_write (uma chamada, o switch, o contador e a pergunta do
   BT3_GS_DUMP) e cada XYZ pelo vertex (a busca do alvo do rasterizador de software, o BT3_GS_STOP, o BT3_GS_DUMP, um getenv
   por sprite e o salvamento de quase todos os registradores): no Tag Team em quatro vistas uns 6.240 vértices diretos por
   quadro, o reg_write com 7,8 ms inclusivos e o vertex com 6,9 (perfil do console, 14/11). Aqui o GIFtag inteiro (PACKED ou
   REGLIST, com os dados todos neste pedaço e sem A+D no PACKED) num laço só, cada registrador com o efeito que o reg_write e
   o caminho do Gs_Gif lhe dão (os registradores 0x00 a 0x0D só gravam no gs; os contadores sStat iguais), e cada XYZ pelo
   gv_vertex, o vertex sem o que só vale nas chaves de diagnóstico (que levam o GIFtag ao caminho de sempre: o rasterizador
   de software, BT3_GS_DUMP, BT3_GS_FROM, BT3_GS_STOP, BT3_GS_ZDUMP) e com a busca do alvo lembrada por fbp (o target_get só
   cria um alvo na primeira vez que vê o fbp e depois devolve sempre o mesmo). O GsGpu_Draw é chamado com os mesmos
   vértices e o mesmo gs.
   BT3_GIF_VERTICES_CONFERE=1 (com a chave): cada GIFtag vai primeiro pelo decodificador sem desenhar (as chamadas ao
   GsGpu_Draw gravadas, com o gs de cada uma), o gs e os contadores voltam, e o GIFtag vai pelo caminho de sempre, com as
   chamadas gravadas pelo próprio GsGpu_Draw (gGsGifVertGrava) e desenhadas: a imagem fica a de sem a chave, e as chamadas,
   os vértices e o gs diferentes contam divergências no diário. O teste no host: port/x360/tools/teste_gif_vertices.sh.

   (Segunda rodada, 14/11) O decodificador é perguntado só no começo de cada GIFtag: antes, pelo reg == 0, um GIFtag
   recusado era perguntado de novo a cada volta, e os uns 15.000 A+D por quadro de luta (o TEX0 de cada lote da VU1, o
   CLAMP antes de cada partícula) custavam o gv_entra inteiro cada um (0,85 ms próprios no perfil do console). O GIFtag
   só de A+D (NREG 1, A+D) vai por um laço próprio com as mesmas chamadas ao reg_write, na mesma ordem.
   BT3_GIF_VERTICES_DIAG=1 (com a chave): as escritas por A+D por endereço (e quantas regravam o valor que já estava) e,
   no gs_draw.c, por que um desenho completo não armou e por que um triângulo armado não seguiu, na saída do jogo. */
typedef struct GifVert {
    uint32_t tags[2], regs, vertices; /* GIFtags pelo decodificador (PACKED, REGLIST), registradores e vértices deles */
    uint32_t foraAd, foraPedaco, foraConfig, foraImagem; /* GIFtags pelo caminho de sempre: A+D, além do pedaço, chaves, IMAGE */
    uint32_t ad, adRegs; /* GIFtags só de A+D pelo laço do A+D, e as escritas deles */
    uint32_t conferidas, naoConferidas, divergencias, divDesenhos, divVertices, divEstado;
    uint32_t quadros;
} GifVert;
static GifVert sGv, sGvTotal;
int gGsGifVert = -1, gGsGifVertConf;
void (*gGsGifVertGrava)(int type, int ctx, const GsVertex *v);
static int sGvStop, sGvZdump, sGvGenerico, sGvTagNovo;
int gGsGifVertDiag; /* BT3_GIF_VERTICES_DIAG=1: as contagens do diagnóstico (A+D por registrador, por que não segue) */
/* (o diagnóstico) as escritas por A+D por endereço, as que regravam o valor que já estava, e os GIFtags A+D por voltas */
static uint32_t sGvAdN[128], sGvAdIgual[128], sGvAdVoltas[4];
static uint32_t sGvAlvoFbp = 0xFFFFFFFFu;
static Target *sGvAlvo;
#ifdef BT3_TESTE_GIF_VERT
static int sGvEstraga; /* (o teste no host) 1: o decodificador erra o x de um vértice em cada 7 */
#endif

/* (a conferência) uma chamada ao GsGpu_Draw: o tipo, o contexto, os vértices que ele lê e o gs */
#define GV_GRAVA_MAX 64
typedef struct GvChamada {
    int type, ctx, n;
    GsVertex v[3];
    GsState gs;
} GvChamada;
static GvChamada *sGvA, *sGvB;
static int sGvNa, sGvNb, sGvGravando, sGvAborta;

void Gs_Gif_cortes_corpo(const uint8_t *p, uint32_t qwc);

void Gs_GifVertLe(void) {
    const char *e = getenv("BT3_GIF_VERTICES"), *c = getenv("BT3_GIF_VERTICES_CONFERE");
    gGsGifVert = GS_CHAVE(e);
    sGvStop = getenv("BT3_GS_STOP") != NULL ? atoi(getenv("BT3_GS_STOP")) : 0;
    sGvZdump = getenv("BT3_GS_ZDUMP") != NULL;
    gGsGifVertDiag = gGsGifVert && getenv("BT3_GIF_VERTICES_DIAG") != NULL && atoi(getenv("BT3_GIF_VERTICES_DIAG")) != 0;
    if (gGsGifVert && c != NULL && atoi(c) != 0) {
        sGvA = (GvChamada *)malloc(GV_GRAVA_MAX * sizeof(GvChamada));
        sGvB = (GvChamada *)malloc(GV_GRAVA_MAX * sizeof(GvChamada));
        gGsGifVertConf = sGvA != NULL && sGvB != NULL;
    }
#ifdef PORT_X360
    if (gGsGifVert) {
        extern void Diario_Escrever(const char *formato, ...);
        Diario_Escrever("gs: BT3_GIF_VERTICES=1 (%s): o GIFtag inteiro dos v\303\251rtices diretos num la\303\247o s\303\263 (sem o "
                        "reg_write e o vertex por registrador) e o desenho seguido com o mesmo estado sem refazer o estado%s", GS_CHAVE_ORIGEM(e),
                        gGsGifVertConf ? "; confer\303\252ncia total (BT3_GIF_VERTICES_CONFERE=1): cada GIFtag tamb\303\251m "
                        "pelo caminho de sempre e as chamadas ao GsGpu_Draw comparadas, e cada desenho seguido tamb\303\251m pelo "
                        "GsGpu_Draw completo" : c != NULL && atoi(c) != 0 ? "; ERRO: sem mem\303\263ria para a confer\303\252ncia" : "");
    }
#endif
}

static void gv_grava(GvChamada *l, int *n, int type, int ctx, const GsVertex *v) {
    GvChamada *c;
    if (*n >= GV_GRAVA_MAX) {
        sGvAborta = 1;
        return;
    }
    c = &l[(*n)++];
    memset(c, 0, sizeof(*c));
    c->type = type;
    c->ctx = ctx;
    c->n = type == 6 ? 2 : type == 3 ? 3 : type == 1 ? 2 : 1;
    memcpy(c->v, v, c->n * sizeof(GsVertex));
    c->gs = gs;
}

/* (a conferência) o gancho do GsGpu_Draw durante a passada pelo caminho de sempre */
static void gv_grava_b(int type, int ctx, const GsVertex *v) {
    gv_grava(sGvB, &sGvNb, type, ctx, v);
}

static void gv_desenha(int type, int ctx, const Vertex *v) {
    if (sGvGravando) {
        gv_grava(sGvA, &sGvNa, type, ctx, v);
        return;
    }
    GsGpu_Draw(type, ctx, v);
}

/* O vertex com o rasterizador da GPU e as chaves de diagnóstico desligadas (gv_config): os mesmos v, fila e chamadas. */
static void gv_vertex(uint32_t x, uint32_t y, uint32_t z, int kick) {
    int ctx = (gs.prim >> 9) & 1, type = gs.prim & 7;
    uint32_t fbp;
    Vertex v;

    if (GS_NO_PICTURE) {
        if (sGvGravando) {
            sGvAborta = 1; /* (o vertex de sempre desenharia de verdade: esta passada não se compara) */
            return;
        }
        vertex(x, y, z, kick);
        return;
    }
    sStat[5]++;
    v.x = ((float)(int)x - (float)(gs.xyoffset[ctx] & 0xFFFF)) / 16.0f;
    v.y = ((float)(int)y - (float)((gs.xyoffset[ctx] >> 32) & 0xFFFF)) / 16.0f;
#ifdef BT3_TESTE_GIF_VERT
    if (sGvEstraga && sStat[5] % 7 == 0) {
        v.x += 1.0f;
    }
#endif
    v.z = z;
    v.r = gs.rgbaq & 0xFF; v.g = (gs.rgbaq >> 8) & 0xFF; v.b = (gs.rgbaq >> 16) & 0xFF; v.a = (gs.rgbaq >> 24) & 0xFF;
#ifdef PORT_BIG_ENDIAN
    { uint32_t ss = (uint32_t)gs.st; memcpy(&v.s, &ss, 4); }
#else
    memcpy(&v.s, &gs.st, 4);
#endif
    { uint32_t tt = (uint32_t)(gs.st >> 32); memcpy(&v.t, &tt, 4); }
    v.q = gs.q;
    v.u = gs.uv & 0x3FFF; v.v = (gs.uv >> 16) & 0x3FFF;
    if (gs.vcount < 3) {
        gs.vtx[gs.vcount++] = v;
    } else {
        gs.vtx[0] = gs.vtx[1]; gs.vtx[1] = gs.vtx[2]; gs.vtx[2] = v;
    }
    gs.strip++;
    fbp = (uint32_t)(gs.frame[ctx] & 0x1FF);
    if (fbp != sGvAlvoFbp) { /* (o target_get de cada vértice do vertex: só a primeira vez de um fbp cria o alvo) */
        sGvAlvo = target_get(fbp);
        sGvAlvoFbp = fbp;
    }
    switch (type) {
    case 0: if (kick) { gv_desenha(0, ctx, &v); } gs.vcount = 0; break;
    case 1: if (gs.vcount == 2) { if (kick) { gv_desenha(1, ctx, gs.vtx); } gs.vcount = 0; } break;
    case 2: if (gs.vcount == 2) { if (kick) { gv_desenha(1, ctx, gs.vtx); } gs.vtx[0] = gs.vtx[1]; gs.vcount = 1; } break;
    case 3: if (gs.vcount == 3) { if (kick) { gv_desenha(3, ctx, gs.vtx); } gs.vcount = 0; } break;
    case 4: if (gs.vcount == 3 && kick) { gv_desenha(3, ctx, gs.vtx); } break;
    case 5:
        if (gs.vcount == 3) {
            if (kick) { gv_desenha(3, ctx, gs.vtx); }
            gs.vtx[1] = gs.vtx[2];
            gs.vcount = 2;
        }
        break;
    case 6:
        if (gs.vcount == 2) {
            /* (o retângulo na memória de TEXTURA: o mesmo do vertex) */
            if (kick && ((gs.frame[ctx] >> 16) & 0x3F) == 1 && caso6_memoria(ctx, fbp, !sGvGravando)) {
                if (sGvGravando) {
                    sGvAborta = 1; /* (mexe na VRAM: só o caminho de sempre o faz, e esta passada não se compara) */
                } else {
                    sprite_memoria(sGvAlvo, ctx, &gs.vtx[0], &gs.vtx[1]);
                    gGsPageGen[fbp]++;
                    gGsPageGen[(fbp + 1) & 511]++;
                    gGsPageEpoch++;
                }
            } else if (kick) {
#ifdef GS_PALETA
                if (!sPrLido) {
                    paleta_le();
                }
                if (sPdLiga && !sGvGravando && ((gs.frame[ctx] >> 16) & 0x3F) == 1) {
                    pd_conta(ctx, &gs.vtx[0], &gs.vtx[1], 1); /* (BT3_PALETA_DIAG: o de FBW 1 que vai à GPU) */
                }
#endif
                gv_desenha(6, ctx, gs.vtx);
            }
            gs.vcount = 0;
        }
        break;
    default: break;
    }
}

/* as chaves de diagnóstico que só o caminho de sempre atende, e a imagem do quadro */
static int gv_config(void) {
    return sGpu && sDumpFrame < 0 && sDrawFrom <= 0 && sGvStop <= 0 && !sGvZdump && !GS_NO_PICTURE;
}

/* O resto do GIFtag (loops voltas de nreg registradores, a partir do registrador 0) pelo decodificador. */
static void gv_corre(const uint64_t *q, uint64_t tag_lo, uint64_t tag_hi, uint32_t loops) {
    uint32_t flg = (tag_lo >> 58) & 3, nreg = (tag_lo >> 60) & 15, total, k, i = 0, regs = 0;
    uint8_t r[16];

    if (nreg == 0) {
        nreg = 16;
    }
    for (k = 0; k < nreg; k++) {
        r[k] = (uint8_t)((tag_hi >> (4 * k)) & 15);
    }
    total = loops * nreg;
    if (flg == 0) { /* PACKED: um quadword por registrador (as conversões do Gs_Gif) */
        for (k = 0; k < total; k++, q += 2) {
            uint64_t lo = PS2_PKT64(q[0]), hi = PS2_PKT64(q[1]);
            switch (r[i]) {
            case 0x0: gs.primRaw = lo & 0x7FF; prim_update(); gs.vcount = 0; gs.strip = 0; regs++; break;
            case 0x1:
                gs.rgbaq = (lo & 0xFF) | ((lo >> 32) & 0xFF) << 8 | (hi & 0xFF) << 16 | ((hi >> 32) & 0xFF) << 24 |
                           (uint64_t)*(uint32_t *)&gs.q << 32;
                { uint32_t qq = (uint32_t)(gs.rgbaq >> 32); memcpy(&gs.q, &qq, 4); }
                regs++;
                break;
            case 0x2: gs.st = lo; { uint32_t qq = (uint32_t)hi; memcpy(&gs.q, &qq, 4); } break;
            case 0x3: gs.uv = (lo & 0x3FFF) | ((lo >> 32) & 0x3FFF) << 16; regs++; break;
            case 0x4: gv_vertex(lo & 0xFFFF, (lo >> 32) & 0xFFFF, (uint32_t)((hi >> 4) & 0xFFFFFF), !((hi >> 47) & 1)); break;
            case 0x5: gv_vertex(lo & 0xFFFF, (lo >> 32) & 0xFFFF, (uint32_t)hi, !((hi >> 47) & 1)); break;
            case 0x6: case 0x7: gs.tex0[r[i] - 6] = lo; regs++; break;
            case 0x8: case 0x9: gs.clamp[r[i] - 8] = lo; regs++; break;
            case 0xC: gv_vertex(lo & 0xFFFF, (lo >> 32) & 0xFFFF, (uint32_t)((hi >> 4) & 0xFFFFFF), 0); break;
            case 0xD: gv_vertex(lo & 0xFFFF, (lo >> 32) & 0xFFFF, (uint32_t)hi, 0); break;
            case 0xF: break;
            default: regs++; break; /* 0xA (FOG) e 0xB: o reg_write não guarda */
            }
            if (++i == nreg) {
                i = 0;
            }
        }
        sGv.tags[0]++;
    } else { /* REGLIST: 64 bits por registrador, os quadwords em sequência (as metades sem registrador no fim) */
        for (k = 0; k < total; k++) {
            uint64_t d = PS2_PKT64(q[k]);
            switch (r[i]) {
            case 0x0: gs.primRaw = d; prim_update(); gs.vcount = 0; gs.strip = 0; regs++; break;
            case 0x1: gs.rgbaq = d; { uint32_t qq = (uint32_t)(d >> 32); memcpy(&gs.q, &qq, 4); } regs++; break;
            case 0x2: gs.st = d; regs++; break;
            case 0x3: gs.uv = d; regs++; break;
            case 0x4: gv_vertex(d & 0xFFFF, (d >> 16) & 0xFFFF, (uint32_t)((d >> 32) & 0xFFFFFF), 1); regs++; break;
            case 0x5: gv_vertex(d & 0xFFFF, (d >> 16) & 0xFFFF, (uint32_t)(d >> 32), 1); regs++; break;
            case 0x6: case 0x7: gs.tex0[r[i] - 6] = d; regs++; break;
            case 0x8: case 0x9: gs.clamp[r[i] - 8] = d; regs++; break;
            case 0xC: gv_vertex(d & 0xFFFF, (d >> 16) & 0xFFFF, (uint32_t)((d >> 32) & 0xFFFFFF), 0); regs++; break;
            case 0xD: gv_vertex(d & 0xFFFF, (d >> 16) & 0xFFFF, (uint32_t)(d >> 32), 0); regs++; break;
            case 0xE: case 0xF: break; /* (o Gs_Gif pula os dois) */
            default: regs++; break;
            }
            if (++i == nreg) {
                i = 0;
            }
        }
        sGv.tags[1]++;
    }
    sStat[4] += regs;
    sGv.regs += regs;
}

/* (o diagnóstico) uma escrita por A+D: o endereço e se regrava o valor que já estava (nos registradores que só guardam) */
static void gv_diag_ad(uint32_t a, uint64_t d) {
    int igual;
    switch (a) {
    case 0x00: igual = gs.primRaw == d; break;
    case 0x01: igual = gs.rgbaq == d; break;
    case 0x06: case 0x07: igual = gs.tex0[a - 6] == d; break;
    case 0x08: case 0x09: igual = gs.clamp[a - 8] == d; break;
    case 0x14: case 0x15: igual = gs.tex1[a - 0x14] == d; break;
    case 0x18: case 0x19: igual = gs.xyoffset[a - 0x18] == d; break;
    case 0x1A: igual = gs.prmodecont == d; break;
    case 0x1B: igual = gs.prmode == d; break;
    case 0x3B: igual = gs.texa == d; break;
    case 0x40: case 0x41: igual = gs.scissor[a - 0x40] == d; break;
    case 0x42: case 0x43: igual = gs.alpha[a - 0x42] == d; break;
    case 0x47: case 0x48: igual = gs.test[a - 0x47] == d; break;
    case 0x4A: case 0x4B: igual = gs.fba[a - 0x4A] == (d & 1); break;
    case 0x4C: case 0x4D: igual = gs.frame[a - 0x4C] == d; break;
    case 0x4E: case 0x4F: igual = gs.zbuf[a - 0x4E] == d; break;
    default: igual = 0; break;
    }
    sGvAdN[a & 127]++;
    sGvAdIgual[a & 127] += igual;
}

/* A conferência do decodificador (BT3_GIF_VERTICES_CONFERE=1): o GIFtag pelos dois caminhos, comparados. Fora do gv_entra
   (GS_FRIO) para os dois GsState da pilha e o laço de comparação não custarem o prólogo do caminho de sempre. */
static GS_FRIO uint32_t gv_confere(const uint64_t *q, uint64_t tag_lo, uint64_t tag_hi, uint32_t loops, uint32_t nq, uint32_t v0) {
    GsState g0 = gs, gA;
    unsigned st0[8], stA[8];
    int i, dd = 0, dv = 0, de = 0;
    memcpy(st0, sStat, sizeof(st0));
    sGvNa = sGvNb = 0;
    sGvAborta = 0;
    sGvGravando = 1;
    gv_corre(q, tag_lo, tag_hi, loops);
    sGvGravando = 0;
    sGv.vertices += sStat[5] - v0;
    gA = gs;
    memcpy(stA, sStat, sizeof(stA));
    gs = g0;
    memcpy(sStat, st0, sizeof(st0));
    /* o caminho de sempre, o mesmo código: o Gs_Gif com o GIFtag ainda aberto (os loops e o reg estáticos dele), só com
       os quadwords dele */
    gGsGifVertGrava = gv_grava_b;
    sGvGenerico = 1;
    Gs_Gif_cortes_corpo((const uint8_t *)q, nq);
    sGvGenerico = 0;
    gGsGifVertGrava = NULL;
    if (sGvAborta) {
        sGv.naoConferidas++;
        return nq;
    }
    sGv.conferidas++;
    dd = sGvNa != sGvNb;
    for (i = 0; i < sGvNa && i < sGvNb; i++) {
        const GvChamada *a = &sGvA[i], *b = &sGvB[i];
        dd |= a->type != b->type || a->ctx != b->ctx || a->n != b->n;
        dv |= a->n == b->n && memcmp(a->v, b->v, a->n * sizeof(GsVertex)) != 0;
        de |= memcmp(&a->gs, &b->gs, sizeof(GsState)) != 0;
    }
    de |= memcmp(&gA, &gs, sizeof(GsState)) != 0 || memcmp(stA, sStat, sizeof(stA)) != 0;
    if (dd || dv || de) {
        sGv.divergencias++;
        sGv.divDesenhos += dd;
        sGv.divVertices += dv;
        sGv.divEstado += de;
    }
    return nq;
}

/* O GIFtag corrente (loops voltas a partir do registrador 0) pelo decodificador: os quadwords consumidos (o resto do GIFtag),
   ou 0 para o caminho de sempre. Na conferência, também pelo caminho de sempre, que fica valendo. */
static uint32_t gv_entra(const uint64_t *q, uint32_t qwc, uint64_t tag_lo, uint64_t tag_hi, uint32_t loops) {
    uint32_t flg = (tag_lo >> 58) & 3, nreg = (tag_lo >> 60) & 15, nq, k, v0;

    if (nreg == 0) {
        nreg = 16;
    }
    if (flg > 1) {
        sGv.foraImagem++;
        return 0;
    }
    if (flg == 0 && nreg == 1 && (tag_hi & 15) == 0xE && loops <= qwc && !gGsGifVertConf) {
        /* Só A+D (o estado entre as primitivas, o TEX0 de cada lote da VU1): as mesmas chamadas ao reg_write, na mesma ordem,
           sem o laço do Gs_Gif por quadword. (Na conferência vai pelo caminho de sempre: o A+D tem efeitos fora do gs.) */
        for (k = 0; k < loops; k++) {
            uint64_t lo = PS2_PKT64(q[2 * k]), hi = PS2_PKT64(q[2 * k + 1]);
            if (gGsGifVertDiag) {
                gv_diag_ad((uint32_t)(hi & 0xFF), lo);
            }
            reg_write((uint32_t)(hi & 0xFF), lo);
        }
        if (gGsGifVertDiag) {
            sGvAdVoltas[loops < 3 ? loops : 3]++;
        }
        sGv.ad++;
        sGv.adRegs += loops;
        return loops;
    }
    if (!gv_config()) {
        sGv.foraConfig++;
        return 0;
    }
    if (flg == 0) {
        for (k = 0; k < nreg; k++) {
            if (((tag_hi >> (4 * k)) & 15) == 0xE) {
                sGv.foraAd++; /* (A+D: qualquer registrador, com efeitos fora do gs) */
                return 0;
            }
        }
    }
    nq = flg == 0 ? loops * nreg : (loops * nreg + 1) / 2;
    if (nq > qwc) {
        sGv.foraPedaco++;
        return 0;
    }
    v0 = sStat[5];
    if (!gGsGifVertConf) {
        gv_corre(q, tag_lo, tag_hi, loops);
        sGv.vertices += sStat[5] - v0;
        return nq;
    }
    return gv_confere(q, tag_lo, tag_hi, loops, nq, v0);
}

#ifdef PORT_X360
/* (BT3_GIF_VERTICES) o trecho no diário (gs_draw.c, GsDraw_DesenhoResumo) e, com final 1, a rodada inteira (o Port_Sair) */
void Gs_GifVertResumo(int final) {
    extern void Diario_Escrever(const char *formato, ...);
    static unsigned sQuadroAntes;
    GifVert *g = &sGv;
    double q;
    if (gGsGifVert != 1) {
        return;
    }
    sGv.quadros = sFrame - sQuadroAntes;
    sQuadroAntes = sFrame;
    sGvTotal.tags[0] += sGv.tags[0];
    sGvTotal.tags[1] += sGv.tags[1];
    sGvTotal.regs += sGv.regs;
    sGvTotal.vertices += sGv.vertices;
    sGvTotal.foraAd += sGv.foraAd;
    sGvTotal.foraPedaco += sGv.foraPedaco;
    sGvTotal.foraConfig += sGv.foraConfig;
    sGvTotal.foraImagem += sGv.foraImagem;
    sGvTotal.ad += sGv.ad;
    sGvTotal.adRegs += sGv.adRegs;
    sGvTotal.conferidas += sGv.conferidas;
    sGvTotal.naoConferidas += sGv.naoConferidas;
    sGvTotal.divergencias += sGv.divergencias;
    sGvTotal.divDesenhos += sGv.divDesenhos;
    sGvTotal.divVertices += sGv.divVertices;
    sGvTotal.divEstado += sGv.divEstado;
    sGvTotal.quadros += sGv.quadros;
    if (final) {
        g = &sGvTotal;
    }
    q = g->quadros ? (double)g->quadros : 1.0;
    Diario_Escrever("gs: v\303\251rtices da GIF (BT3_GIF_VERTICES)%s: %u quadros; por quadro, pelo decodificador %.1f GIFtags "
                    "PACKED e %.1f REGLIST (%.0f registradores, %.0f v\303\251rtices); pelo caminho de sempre %.1f com A+D, %.1f "
                    "al\303\251m do peda\303\247o, %.1f pelas chaves de diagn\303\263stico, %.1f IMAGE",
                    final ? ", a rodada inteira" : "", g->quadros, g->tags[0] / q, g->tags[1] / q, g->regs / q,
                    g->vertices / q, g->foraAd / q, g->foraPedaco / q, g->foraConfig / q, g->foraImagem / q);
    Diario_Escrever("gs: v\303\251rtices da GIF: por quadro %.1f GIFtags s\303\263 de A+D pelo la\303\247o do A+D (%.1f escritas)",
                    g->ad / q, g->adRegs / q);
    if (gGsGifVertDiag && final) { /* (BT3_GIF_VERTICES_DIAG) as escritas por A+D da rodada inteira, por endereço */
        char linha[1024];
        int k, n = 0;
        uint32_t tot = 0;
        for (k = 0; k < 128; k++) {
            tot += sGvAdN[k];
        }
        for (k = 0; k < 128 && n < 900; k++) {
            if (sGvAdN[k] * 200u >= tot && sGvAdN[k] != 0) { /* (os que passam de 0,5%) */
                n += sprintf(linha + n, " %02x:%.1f(%.0f%% iguais)", k, sGvAdN[k] / q, 100.0 * sGvAdIgual[k] / sGvAdN[k]);
            }
        }
        linha[n] = 0;
        Diario_Escrever("gs: v\303\251rtices da GIF: diagn\303\263stico do A+D, a rodada inteira: GIFtags com 1 volta %.1f, 2 voltas %.1f, "
                        "3 ou mais %.1f por quadro; escritas por endere\303\247o (por quadro e quantas regravam o valor):%s",
                        sGvAdVoltas[1] / q, sGvAdVoltas[2] / q, sGvAdVoltas[3] / q, linha);
    }
    if (gGsGifVertConf) {
        Diario_Escrever("gs: v\303\251rtices da GIF: confer\303\252ncia do decodificador (BT3_GIF_VERTICES_CONFERE)%s: %u GIFtags "
                        "pelos dois caminhos, %u diverg\303\252ncias (chamadas ao GsGpu_Draw %u, v\303\251rtices %u, gs %u), %u "
                        "n\303\243o comparados (desenho fora do quadro, ret\303\242ngulo na textura, mais de %d chamadas)",
                        final ? ", a rodada inteira" : "", g->conferidas, g->divergencias, g->divDesenhos, g->divVertices,
                        g->divEstado, g->naoConferidas, GV_GRAVA_MAX);
    }
    memset(&sGv, 0, sizeof(sGv));
}
#endif
#endif

/* ------------------------------------------------------------------------------------------------ GIF */

/* One run of GIF data (whole quadwords). */
#if defined(PORT_BIG_ENDIAN) || defined(BT3_TESTE_VU1)
void Gs_Gif_cortes_corpo(const uint8_t *p, uint32_t qwc);
void Gs_Gif(const uint8_t *p, uint32_t qwc) {
    GS_CORTES_ENTRA(COR_GIF);
    Gs_Gif_cortes_corpo(p, qwc);
    GS_CORTES_SAI();
}
void Gs_Gif_cortes_corpo(const uint8_t *p, uint32_t qwc) {
#else
void Gs_Gif(const uint8_t *p, uint32_t qwc) {
#endif
    static uint64_t tag_lo, tag_hi; /* current tag: persists across runs */
    static uint32_t loops, reg;     /* loops left, register index within the loop */
    const uint64_t *q = (const uint64_t *)p;

    while (qwc != 0) {
        uint32_t flg, nreg;

        if (loops == 0) {
            sStat[3]++;
            tag_lo = PS2_PKT64(q[0]);
            tag_hi = PS2_PKT64(q[1]);
            q += 2;
            qwc--;
            loops = tag_lo & 0x7FFF;
            reg = 0;
            if (loops != 0 && ((tag_lo >> 46) & 1) && ((tag_lo >> 58) & 3) == 0) {
                reg_write(0, (tag_lo >> 47) & 0x7FF);
            }
#ifdef GS_GIF_VERT
            sGvTagNovo = loops != 0;
#endif
            continue;
        }
#ifdef GS_GIF_VERT
        /* (BT3_GIF_VERTICES) o GIFtag inteiro de uma vez, só no começo dele: um GIFtag recusado (A+D, IMAGE, além do
           pedaço) não é perguntado de novo a cada volta, como era pelo reg == 0 */
        if (sGvTagNovo && gGsGifVert != 0 && !sGvGenerico) {
            uint32_t n;
            sGvTagNovo = 0;
            if (gGsGifVert < 0) {
                Gs_GifVertLe();
            }
            n = gGsGifVert ? gv_entra(q, qwc, tag_lo, tag_hi, loops) : 0;
            if (n != 0) {
                q += 2 * n;
                qwc -= n;
                loops = 0;
                continue;
            }
        }
#endif
        flg = (tag_lo >> 58) & 3;
        nreg = (tag_lo >> 60) & 15;
        if (nreg == 0) {
            nreg = 16;
        }
        if (flg == 0) { /* PACKED: one quadword per register */
            uint32_t r = (tag_hi >> (4 * reg)) & 15;
            uint64_t lo = PS2_PKT64(q[0]), hi = PS2_PKT64(q[1]);

            switch (r) {
            case 0x0: reg_write(0, lo & 0x7FF); break;
            case 0x1: reg_write(1, (lo & 0xFF) | ((lo >> 32) & 0xFF) << 8 | (hi & 0xFF) << 16 | ((hi >> 32) & 0xFF) << 24 |
                                   (uint64_t)*(uint32_t *)&gs.q << 32); break;
            case 0x2: gs.st = lo; { uint32_t qq = (uint32_t)hi; memcpy(&gs.q, &qq, 4); } break;
            case 0x3: reg_write(3, (lo & 0x3FFF) | ((lo >> 32) & 0x3FFF) << 16); break;
            case 0x4: vertex(lo & 0xFFFF, (lo >> 32) & 0xFFFF, (uint32_t)((hi >> 4) & 0xFFFFFF), !((hi >> 47) & 1)); break;
            case 0x5: vertex(lo & 0xFFFF, (lo >> 32) & 0xFFFF, (uint32_t)hi, !((hi >> 47) & 1)); break;
            case 0xC: vertex(lo & 0xFFFF, (lo >> 32) & 0xFFFF, (uint32_t)((hi >> 4) & 0xFFFFFF), 0); break;
            case 0xD: vertex(lo & 0xFFFF, (lo >> 32) & 0xFFFF, (uint32_t)hi, 0); break;
            case 0xE: reg_write((uint32_t)(hi & 0xFF), lo); break;
            case 0xF: break;
            default: reg_write(r, lo); break;
            }
            q += 2;
            qwc--;
            if (++reg == nreg) {
                reg = 0;
                loops--;
            }
        } else if (flg == 1) { /* REGLIST: 64 bits per register */
            int half;
            for (half = 0; half < 2 && loops != 0; half++) {
                uint32_t r = (tag_hi >> (4 * reg)) & 15;
                if (r != 0xE && r != 0xF) {
                    reg_write(r, PS2_PKT64(q[half]));
                }
                if (++reg == nreg) {
                    reg = 0;
                    loops--;
                }
            }
            q += 2;
            qwc--;
        } else { /* IMAGE */
            uint32_t n = loops < qwc ? loops : qwc;
            sStat[6] += n;
            transfer_data((const uint8_t *)q, n * 16);
            q += 2 * n;
            qwc -= n;
            loops -= n;
        }
    }
}

/* ------------------------------------------------------------------------------------------------ VIF1 */

#ifdef PORT_X360
int gGsVifLimpo; /* (BT3_CENARIO_CADEIA, run_chain) o VIF sem comando pela metade no fim da última passada */
#endif
/* One run of VIF data (32-bit words): GIF data (DIRECT) goes to the GS, everything else to VU1 (gs_vu1.c).
   A command's data may continue in the next run (the command word often sits in the DMA tag, its data behind):
   DIRECT data is passed on as it comes, the data of the other commands is collected first. */
static GS_FRIO void vif_dump_cmd(uint32_t cmd, uint32_t num, uint32_t imm) { /* (código frio: o diagnóstico por quadro) */
    fprintf(stderr, "  vif %02x num %3u imm %04x\n", cmd, num, imm);
}
#if defined(PORT_BIG_ENDIAN) || defined(BT3_TESTE_VU1)
static void vif_cortes_corpo(const uint32_t *w, uint32_t count);
static void vif(const uint32_t *w, uint32_t count) {
    GS_CORTES_ENTRA(COR_VIF);
    vif_cortes_corpo(w, count);
    GS_CORTES_SAI();
}
static void vif_cortes_corpo(const uint32_t *w, uint32_t count) {
#else
static void vif(const uint32_t *w, uint32_t count) {
#endif
    static uint32_t direct;                    /* quadwords of GIF data still to come */
    static uint32_t pend, need, have, buf[2048]; /* a command waiting for `need` words of data */
    uint32_t i = 0;

    while (i < count) {
        uint32_t code, cmd, num, imm;

        if (direct != 0) {
            uint32_t qwc = (count - i) / 4 < direct ? (count - i) / 4 : direct;
            if (qwc == 0) {
                break; /* misaligned run: drop it */
            }
            sStat[2] += qwc;
            AD_ORIGEM_JOGO(); /* (BT3_TEX_ADIADA) os dados do DMA da lista */
            Gs_Gif((const uint8_t *)&w[i], qwc);
            AD_ORIGEM_FIM();
            i += qwc * 4;
            direct -= qwc;
            continue;
        }
        if (need != 0 && have == 0 && count - i >= need && need <= 2048) {
            /* The command's data is all here, which is the usual case: used where it lies. (Copying it to `buf`
               first was a fifth of all the copying of a frame; the vertex data is copied again by the unpack.) */
            const uint32_t *b = &w[i];
            uint32_t c = (pend >> 24) & 0x7F, pn = (pend >> 16) & 0xFF;
            if (c == 0x20) { GsVu1_SetMask(b[0]); }
            else if (c == 0x30) { GsVu1_SetRow(b); }
            else if (c == 0x31) { GsVu1_SetCol(b); }
            else if (c == 0x4A) { GsVu1_Program(pend & 0xFFFF, b, need); }
            else { GsVu1_Unpack(c, pn, pend & 0xFFFF, b); }
            i += need;
            need = 0;
            continue;
        }
        if (need != 0) {
            uint32_t n = count - i < need - have ? count - i : need - have;
            if (have + n <= 2048) {
                memcpy(&buf[have], &w[i], n * 4);
            }
            have += n;
            i += n;
            if (have == need) {
                uint32_t c = (pend >> 24) & 0x7F, pn = (pend >> 16) & 0xFF;
                if (need <= 2048) {
                    if (c == 0x20) { GsVu1_SetMask(buf[0]); }
                    else if (c == 0x30) { GsVu1_SetRow(buf); }
                    else if (c == 0x31) { GsVu1_SetCol(buf); }
                    else if (c == 0x4A) { GsVu1_Program(pend & 0xFFFF, buf, need); }
#ifdef PORT_X360
                    else { /* (BT3_VISTAS_UNICO, gs_vu1.c: o buffer de passagem não é a origem dos dados) */
                        extern int gGsVu1Passagem;
                        gGsVu1Passagem = 1;
                        GsVu1_Unpack(c, pn, pend & 0xFFFF, buf);
                        gGsVu1Passagem = 0;
                    }
#else
                    else { GsVu1_Unpack(c, pn, pend & 0xFFFF, buf); }
#endif
                }
                need = have = 0;
            }
            continue;
        }
        code = w[i++];
        cmd = (code >> 24) & 0x7F;
        num = (code >> 16) & 0xFF;
        imm = code & 0xFFFF;
        sStat[1]++;
        pend = code;
        if (sDumpFrame == (int)sFrame && cmd != 0 && cmd != 0x50) {
            vif_dump_cmd(cmd, num, imm);
        }
        switch (cmd) {
        case 0x01: GsVu1_SetCycle(imm & 0xFF, (imm >> 8) & 0xFF); break;
        case 0x02: GsVu1_SetOffset(imm); break;
        case 0x03: GsVu1_SetBase(imm); break;
        case 0x04: GsVu1_SetItop(imm); break;
        case 0x05: GsVu1_SetMode(imm); break;
        case 0x14: case 0x15: GsVu1_Call((int)imm); break;
        case 0x17: GsVu1_Call(-1); break;
        case 0x20: need = 1; break;
        case 0x30: case 0x31: need = 4; break;
        case 0x4A: need = (num ? num : 256) * 2; break;
        case 0x50: case 0x51: direct = imm ? imm : 65536; break;
        default:
            if (cmd >= 0x60) {
                need = GsVu1_UnpackWords(cmd, num);
            }
            break;
        }
    }
#ifdef PORT_X360
    gGsVifLimpo = direct == 0 && need == 0; /* (BT3_CENARIO_CADEIA: nenhum comando pela metade no fim desta passada) */
#endif
}

/* ------------------------------------------------------------------------------------------------ DMA and frames */

static void screenshot(void) {
    static int every = -1;
    static uint64_t shown; /* FRAME register of the buffer that received the most pixels */
    Target *best = NULL;
    char name[64];
    FILE *fp;
    int i, x, y;

    if (every < 0) {
        every = getenv("BT3_SHOT") != NULL ? atoi(getenv("BT3_SHOT")) : 0;
    }
    {
        extern int gGsMainFbp; /* the frame's own buffer (sceGsSwapDBuff), else the one that received most pixels */
        for (i = 0; i < sTargetCount; i++) {
            if (GS_FBP_QUADRO >= 0 ? sTargets[i].fbp == (uint32_t)GS_FBP_QUADRO : (best == NULL || sTargets[i].drawn > best->drawn)) {
                best = &sTargets[i];
            }
        }
    }
    {
        /* BT3_XFADE_AT=<frame> (testing): the fight's screen cross-fade is asked for at that frame, as the game does
           between the shots of an intro, so a run without a window can show it in any fight. */
        static int at = -2;
        if (at == -2) {
            at = getenv("BT3_XFADE_AT") != NULL ? atoi(getenv("BT3_XFADE_AT")) : -1;
        }
        if (at >= 0 && (int)sFrame == at) {
            extern void ScrXfade_RequestCapture(void);
            extern void ScrXfade_Start(int request, uint32_t seconds); /* (the game's float, as its 32 bits) */
            ScrXfade_RequestCapture();
            ScrXfade_Start(1, 0x3F800000u);
        }
    }
    if (every > 0 && best != NULL && !sGpu && sFrame % (unsigned)every == 0 &&
        (getenv("BT3_SHOT_FROM") == NULL || (int)sFrame >= atoi(getenv("BT3_SHOT_FROM"))) &&
        (getenv("BT3_SHOT_TO") == NULL || (int)sFrame <= atoi(getenv("BT3_SHOT_TO")))) {
        uint64_t fr = (gs.frame[0] & 0x1FF) == best->fbp ? gs.frame[0] : (gs.frame[1] & 0x1FF) == best->fbp ? gs.frame[1] : shown;
        uint32_t fbw = (fr >> 16) & 0x3F, fpsm = (fr >> 24) & 0x3F;

        shown = fr;
        snprintf(name, sizeof(name), "port/build/shots/frame_%05u.ppm", sFrame);
        fp = fopen(name, "wb");
        if (fp != NULL) {
            fprintf(fp, "P6\n640 448\n255\n");
            for (y = 0; y < 448; y++) {
                for (x = 0; x < 640; x++) {
                    uint32_t c = x < (int)(fbw ? fbw : 10) * 64 ? vram_rw(best->fbp << 5, fbw ? fbw : 10, fpsm, (uint32_t)x, (uint32_t)y, 0, 0) : 0;
                    if (Gs_PsmBits(fpsm) == 16) {
                        c = (c & 31) << 3 | ((c >> 5) & 31) << 11 | ((c >> 10) & 31) << 19;
                    }
#ifdef PORT_BIG_ENDIAN /* R, G, B: the low three bytes of c */
                    { uint8_t rgb[3] = {(uint8_t)c, (uint8_t)(c >> 8), (uint8_t)(c >> 16)}; fwrite(rgb, 1, 3, fp); }
#else
                    fwrite(&c, 1, 3, fp);
#endif
                }
            }
            fclose(fp);
        }
    }
    for (i = 0; i < sTargetCount; i++) {
        sTargets[i].drawn = 0;
    }
    if (!gPortResim) { /* (a frame that is only being re-run is not a frame of the picture; a skipped one is counted) */
        sFrame++;
    }
}

/* ---- The render thread (GPU back end only).
   On the PS2 the frame's list is executed by DMA while the CPU already runs the next frame's game logic; the game
   is built for that (two list buffers, and it waits for the previous list before sending the next one). The PC
   build does the same: the game thread hands a finished list to this thread and goes on; anything else that
   touches the GS (uploads on the GIF channel, the per-frame clear) first waits until the thread is idle, which
   is the game's own sceGsSyncPath point. The window and all drawing belong to this thread. ---- */
static pthread_t sThread;
static pthread_mutex_t sLock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t sWake = PTHREAD_COND_INITIALIZER, sDone = PTHREAD_COND_INITIALIZER;
static int sThreaded;
static int sJob;            /* 0 none, 1 start the GPU back end, 2 run a list */
static uint32_t sJobTadr;
static int sJobTte, sInitResult;
static void run_chain(uint32_t tadr, int tte);

/* BT3_GS_RACE=1 (with the render thread): finds data of a frame's list that the game changes while the list is
   being drawn. The list's blocks are hashed when the game hands the list over and again when the drawing is
   done; a block that differs is reported with its address. */
static struct { uint32_t tag, data, qwc, id; uint64_t hash; } sRace[2][8192];
static uint32_t sRaceCount[2];

static void race_walk(uint32_t tadr, int which) {
    uint32_t stack[2], sp = 0, n = 0;
    int guard;

    for (guard = 0; guard < 8192; guard++) {
        const uint32_t *tag = (const uint32_t *)Port_Ptr(tadr), *data;
        uint32_t qwc = tag[0] & 0xFFFF, id = (tag[0] >> 28) & 7, addr = tag[1], i;
        uint64_t h = 1469598103934665603ull;
        int end = 0;

        switch (id) {
        case 0: data = (const uint32_t *)Port_Ptr(addr); end = 1; break;
        case 1: data = tag + 4; tadr += 16 + qwc * 16; break;
        case 2: data = tag + 4; tadr = addr; break;
        case 3: case 4: data = (const uint32_t *)Port_Ptr(addr); tadr += 16; break;
        case 5: data = tag + 4; if (sp < 2) { stack[sp++] = tadr + 16 + qwc * 16; } tadr = addr; break;
        case 6: data = tag + 4; if (sp > 0) { tadr = stack[--sp]; } else { end = 1; } break;
        default: data = tag + 4; end = 1; break;
        }
        for (i = 0; i < 4; i++) {
            h = (h ^ tag[i]) * 1099511628211ull;
        }
        for (i = 0; i < qwc * 4; i++) {
            h = (h ^ data[i]) * 1099511628211ull;
        }
        sRace[which][n].tag = Port_Addr(tag);
        sRace[which][n].data = Port_Addr(data);
        sRace[which][n].qwc = qwc;
        sRace[which][n].id = id;
        sRace[which][n].hash = h;
        n++;
        if (end) {
            break;
        }
    }
    sRaceCount[which] = n;
}

static void race_compare(void) {
    uint32_t i, shown = 0;
    if (sRaceCount[0] != sRaceCount[1]) {
        fprintf(stderr, "race: frame %u: the list had %u blocks when handed over and %u after drawing\n", sFrame, sRaceCount[0], sRaceCount[1]);
    }
    for (i = 0; i < sRaceCount[0] && i < sRaceCount[1] && shown < 6; i++) {
        if (sRace[0][i].hash != sRace[1][i].hash || sRace[0][i].tag != sRace[1][i].tag) {
            fprintf(stderr, "race: frame %u: block %u of %u changed while drawn: tag at %08x id %u, %u quadwords of data at %08x\n", sFrame, i,
                    sRaceCount[0], sRace[0][i].tag, sRace[0][i].id, sRace[0][i].qwc, sRace[0][i].data);
            shown++;
        }
    }
}

#ifdef BT3_GS_ESPERAS
/* (F5, etapa 8, degrau 1) A gravação inteira na thread, com as esperas que o PS2 já fazia:
     - Port_GsEspera() é o ponto de espera do jogo (sceGsSyncPath, Dma_ResetBuffers, Dma_LendBufferTails,
       Dma_ReclaimBufferTails, o começo de uma leitura de disco, Gs_StateKeep/Gs_StateBack): a thread de gravação já
       acabou a lista entregue. Sem a espera o jogo reescreve a lista e os dados que ela cita enquanto são lidos.
     - Uma transferência pelo canal da GIF (o clear do quadro, envio de textura fora da lista) também vai para a
       thread, como trabalho que o jogo espera: a gravação toda (e o dispositivo do 360) é de uma thread só.
     - gGsFrameJogo é o contador de quadros do lado do jogo: avança na entrega, não no fim do desenho. gGsFrame é
       o da thread de gravação e só ela o lê (o descarte de texturas dos dois quadros, o gs_d3d). */
unsigned gGsFrameJogo;
volatile int gGsThreadEstado; /* 0 sem thread, 1 ociosa, 2 gravando, 3 gravando a pedido do canal da GIF (o vigia do 360) */
unsigned gGsCopiaMax, gGsCopiaEstouros; /* a cópia dos REF pequenos: o maior uso da área por quadro, REF sem cópia por falta de área */
static volatile int sParar;
static int sParado;
static uint32_t sJobQwc;
static int sJobFbp; /* o gGsMainFbp na entrega do trabalho (render_post) */
#ifdef PORT_X360
static unsigned sJobJogo; /* (picos) o gGsFrameJogo na entrega da lista (gs_internal.h) */
#endif
int gGsFbpEntregue = -1;
static void render_wait(void);
static void gif_corpo(uint32_t addr, uint32_t qwc, int chain);
#ifdef PORT_X360
extern void Port_GsInterromperJogo360(void); /* encerra só o jogo, fora de qualquer trava do GS */
extern void Port_GsThreadPartida(void);                                   /* main360.cpp: processador e identidade da thread */
extern int GsD3d_Repete(void);                                             /* gs_d3d.cpp: mostra de novo o último quadro */
extern void GsD3d_Soltar(void);                                            /* gs_d3d.cpp: o dispositivo volta para a main */
extern int Port_X360CondEsperaMs(pthread_cond_t *c, pthread_mutex_t *m, unsigned ms); /* posix360.c: 1 se o tempo acabou */
#endif
#ifdef BT3_GPU_FALSO
static int sAtrasoUs = -1; /* BT3_GS_ATRASO_US: a thread de gravação demora de propósito (teste das corridas) */
#endif
#endif

static void *render_thread(void *arg) {
    (void)arg;
#if defined(BT3_GS_ESPERAS) && defined(PORT_X360)
    Port_GsThreadPartida();
#endif
    pthread_mutex_lock(&sLock);
    for (;;) {
#ifdef PORT_X360
        uint64_t ocioso = gPicos != 0 && sJob == 0 ? __mftb() : 0; /* (picos: a gravação sem trabalho, gs_internal.h) */
#endif
        while (sJob == 0) {
#if defined(BT3_GS_ESPERAS) && defined(PORT_X360)
            /* o jogo que passa de 50 ms sem entregar quadro (carga) deixa o último na tela: a Guide só abre se alguém
               apresenta, e o dispositivo é desta thread */
            gGsThreadEstado = 1;
            if (Port_X360CondEsperaMs(&sWake, &sLock, 50) && sJob == 0 && !sParar) {
                pthread_mutex_unlock(&sLock);
                GsD3d_Repete();
                pthread_mutex_lock(&sLock);
            }
            if (sParar && sJob == 0) {
                sJob = 3;
            }
#else
            pthread_cond_wait(&sWake, &sLock);
#endif
        }
#ifdef PORT_X360
        if (ocioso != 0) {
            gPicosGOcioso += __mftb() - ocioso;
        }
#endif
        if (sJob == 1) {
            sInitResult = GsGpu_Init();
#ifdef BT3_GS_ESPERAS
        } else if (sJob == 3) { /* parar: o dispositivo volta para quem o criou */
#ifdef PORT_X360
            /* Na queda, a main espera ambos os handles. O join do desenho fecharia o handle antes dela.
               O pedido ao desenho é separado; a callback síncrona continua para a parada normal antiga. */
            if (sParar) {
                gGsDesenhoParar = NULL;
            }
            if (gGsDesenhoParar != NULL) {
                void (*parar)(void) = gGsDesenhoParar;
                gGsDesenhoParar = NULL;
                pthread_mutex_unlock(&sLock);
                parar();
                pthread_mutex_lock(&sLock);
            }
            GsD3d_Soltar(); /* (com a divisão, não é a dona: nada) */
#endif
            gGsThreadEstado = 0;
            sJob = 0;
            pthread_cond_broadcast(&sDone);
            pthread_mutex_unlock(&sLock);
            return NULL;
        } else if (sJob == 4) { /* uma transferência pelo canal da GIF, a pedido do jogo (que espera) */
            uint32_t addr = sJobTadr, qwc = sJobQwc;
            int chain = sJobTte;
            gGsFbpEntregue = sJobFbp;
            gGsThreadEstado = 3;
            pthread_mutex_unlock(&sLock);
            gif_corpo(addr, qwc, chain);
            pthread_mutex_lock(&sLock);
#endif
        } else {
            uint32_t tadr = sJobTadr;
            int tte = sJobTte;
#ifdef BT3_GS_ESPERAS
            gGsFbpEntregue = sJobFbp;
            gGsThreadEstado = 2;
#endif
#ifdef PORT_X360
            gPicosQJogo = sJobJogo; /* (picos: o quadro do jogo desta lista, para a gravação achar a vaga dele) */
#endif
            pthread_mutex_unlock(&sLock);
#if defined(BT3_GS_ESPERAS) && defined(BT3_GPU_FALSO)
            if (sAtrasoUs < 0) {
                sAtrasoUs = getenv("BT3_GS_ATRASO_US") != NULL ? atoi(getenv("BT3_GS_ATRASO_US")) : 0;
            }
            if (sAtrasoUs > 0) { /* antes de a lista andar: o jogo, rápido, tem de esperar nos pontos certos */
                struct timespec ts;
                ts.tv_sec = sAtrasoUs / 1000000;
                ts.tv_nsec = (long)(sAtrasoUs % 1000000) * 1000L;
                nanosleep(&ts, NULL);
            }
#endif
            run_chain(tadr, tte);
            if (getenv("BT3_GS_RACE") != NULL) {
                race_walk(tadr, 1);
                race_compare();
            }
            pthread_mutex_lock(&sLock);
        }
        sJob = 0;
#ifdef BT3_GS_ESPERAS
        gGsThreadEstado = 1;
#endif
        pthread_cond_broadcast(&sDone);
    }
    return NULL;
}

/* Blocks until the render thread has nothing to do. */
static void render_wait(void) {
#ifdef PORT_X360
    uint64_t t0 = 0; /* (picos: o jogo esperando a gravação, gs_internal.h; só quem espera de fato lê o relógio) */
    Port_GsInterromperJogo360();
    pthread_mutex_lock(&sLock);
    if (gPicos != 0 && sJob != 0) {
        t0 = __mftb();
    }
    while (sJob != 0) {
        Port_X360CondEsperaMs(&sDone, &sLock, 50);
        if (sParar) {
            pthread_mutex_unlock(&sLock);
            Port_GsInterromperJogo360();
            pthread_mutex_lock(&sLock);
        }
    }
    pthread_mutex_unlock(&sLock);
    if (t0 != 0) {
        gPicosJEspera += __mftb() - t0;
        gPicosJEsperas++;
    }
#else
    pthread_mutex_lock(&sLock);
    while (sJob != 0) {
        pthread_cond_wait(&sDone, &sLock);
    }
    pthread_mutex_unlock(&sLock);
#endif
}

#ifdef BT3_TESTE_COPIA_ANTES
static void ca_teste_soltura(int job, uint32_t tadr); /* (o teste: o que a gravação leria no instante da soltura) */
#endif
static void render_post(int job, uint32_t tadr, int tte) {
#ifdef PORT_X360
    Port_GsInterromperJogo360();
#endif
    pthread_mutex_lock(&sLock);
#ifdef BT3_TESTE_COPIA_ANTES
    ca_teste_soltura(job, tadr);
#endif
    sJob = job;
    sJobTadr = tadr;
    sJobTte = tte;
#ifdef BT3_GS_ESPERAS
    sJobFbp = gGsMainFbp; /* (degrau 2, etapa 2) o do quadro entregue, antes de o jogo seguir */
#endif
    pthread_cond_signal(&sWake);
    pthread_mutex_unlock(&sLock);
}

#ifdef BT3_GS_ESPERAS
/* O ponto de espera do jogo: a thread de gravação acabou o que tinha. Sem a thread, não faz nada. */
void Port_GsEspera(void) {
#ifdef GS_COPIA_ANTES
    sCa.esperas++; /* (BT3_COPIA_ANTES: o portão conta as esperas entre a cópia antes e a entrega) */
#endif
    if (sThreaded) {
        render_wait();
    }
}

int Port_GsComThread(void) {
    return sThreaded;
}
void (*gGsDesenhoParar)(void);

/* Para a thread de gravação (saída do jogo): espera o que ela tem, manda parar e junta. O dispositivo do 360 volta
   para a main por ela mesma (GsD3d_Soltar, no trabalho de parar). Pode ser chamada mais de uma vez. */
void Port_GsParar(void) {
    if (!sThreaded) {
        return;
    }
    render_wait();
    if (gGsDesenhoParar != NULL) { /* (degrau 2) a thread de desenho acaba o último retrato e sai */
        gGsDesenhoParar();
        gGsDesenhoParar = NULL;
    }
    render_post(3, 0, 0);
    pthread_join(sThread, NULL);
    if (getenv("BT3_GS_RACE") != NULL) {
        fprintf(stderr, "gs: cópia dos REF pequenos: no máximo %u bytes por quadro, %u REF sem cópia por falta de área\n", gGsCopiaMax, gGsCopiaEstouros);
    }
    sParado = 1; /* o que o jogo ainda mandar na saída se perde: o dispositivo já não é desta thread */
}

#ifdef PORT_X360
/* Handle emprestado: só a desmontagem do título o espera, sem fechar nem pegar a trava do GS. */
void *Port_GsThread360(void) {
    return sThreaded ? (void *)sThread : NULL;
}
#endif

/* Pede a parada sem esperar (uma queda do jogo): a thread acaba o trabalho em andamento, solta o dispositivo e sai. */
void Port_GsPararJa(void) {
    sParar = 1;
}
#endif

#ifdef BT3_GS_ESPERAS
/* Os REF pequenos da lista (as etiquetas dentro dos dois buffers de lista) levam uma cópia dos dados, feita na entrega.
   Há pacotes que o jogo monta em estruturas persistentes e refaz na lógica do quadro seguinte (o CLUT em tempo de execução,
   gfxm_b_b.c: GfxClut_InitPacket, 73 quadwords): nenhuma espera do PS2 cobre esse caso (ele só espera o GS no fim do quadro, e
   a lógica vem antes), e a thread de gravação lê o REF no meio da lista, depois de o jogo ter mexido. Copiar na entrega dá o
   que a gravação na thread do jogo sempre deu: os bytes do instante da entrega. Os REF grandes (texturas, modelos) não se
   copiam: é o volume que a espera dos pontos do PS2 já cobre (seção 3.4 do estudo). O jogo espera a lista anterior antes de
   copiar (render_wait na entrega), por isso uma área só basta. (BT3_COPIA_ANTES, copia_antes.h: a cópia antes da espera do
   Gfx_EndFrame acontece com a lista anterior em gravação, e alterna duas áreas.) */
#define COPIA_QWC_MAX 128u
#define COPIA_BYTES (1u << 20)
static uint64_t sCopia64[COPIA_BYTES / 8]; /* os dados vêm em quadwords e o Gs_Gif lê em 8 bytes: a área alinhada como eles */
#define sCopia ((uint8_t *)sCopia64)

static void ref_copia(uint32_t tadr) {
    extern uint32_t gDmaBuf[2];
    uint32_t stack[2], sp = 0, usado = 0;
    int guard;
#ifdef GS_COPIA_ANTES
    uint8_t *copia = sCa.dest != NULL ? sCa.dest : sCopia; /* (BT3_COPIA_ANTES: a área da lista, ou a da conferência) */
#else
    uint8_t *copia = sCopia;
#endif

    for (guard = 0; guard < 100000; guard++) {
        uint32_t *tag = (uint32_t *)(uintptr_t)tadr;
        uint32_t qwc = tag[0] & 0xFFFF, id = (tag[0] >> 28) & 7, addr = tag[1];
        uint32_t at = (uint32_t)(uintptr_t)tag;
        int end = 0;

        switch (id) {
        case 0: case 3: case 4:
            if (qwc != 0 && qwc <= COPIA_QWC_MAX && ((at >= gDmaBuf[0] && at < gDmaBuf[0] + 0x100000u) || (at >= gDmaBuf[1] && at < gDmaBuf[1] + 0x100000u))) {
                if (usado + qwc * 16 <= COPIA_BYTES) {
                    memcpy(copia + usado, (const void *)(uintptr_t)addr, qwc * 16);
                    tag[1] = (uint32_t)(uintptr_t)(copia + usado);
                    usado += qwc * 16;
                } else {
                    gGsCopiaEstouros++;
                }
            }
            if (id == 0) { end = 1; } else { tadr += 16; }
            break;
        case 1: tadr += 16 + qwc * 16; break;
        case 2: tadr = addr; break;
        case 5: if (sp < 2) { stack[sp++] = tadr + 16 + qwc * 16; } tadr = addr; break;
        case 6: if (sp > 0) { tadr = stack[--sp]; } else { end = 1; } break;
        default: end = 1; break;
        }
        if (end) {
            break;
        }
    }
    if (usado > gGsCopiaMax) {
        gGsCopiaMax = usado;
    }
#ifdef GS_COPIA_ANTES
    sCa.ultimoUsado = usado; /* (a conferência compara o total) */
#endif
}
#endif

#ifdef GS_COPIA_ANTES
/* (BT3_COPIA_ANTES, copia_antes.h) a chave, as áreas e a conferência */
#ifdef PORT_X360
extern void Diario_Escrever(const char *formato, ...);
#define CA_ESCREVE Diario_Escrever
#else
#define CA_ESCREVE(...) (printf(__VA_ARGS__), printf("\n"))
#endif
#ifdef BT3_TESTE_COPIA_ANTES
static uint64_t sCaTesteArea[2][COPIA_BYTES / 8]; /* (o teste: as áreas nos 32 bits de baixo, como os endereços do 360) */
#define CA_AREA(i) ((uint8_t *)sCaTesteArea[(i)])
#else
static uint8_t *ca_area_nova(void) { /* nunca devolvida: vale até a saída */
    uint8_t *p = (uint8_t *)malloc(COPIA_BYTES + 128);
    return p == NULL ? NULL : (uint8_t *)(((uintptr_t)p + 127) & ~(uintptr_t)127);
}
#define CA_AREA(i) ca_area_nova()
#endif

/* liga (ou desliga) com a área 0 de sempre na próxima lista; o teste chama direto (o getenv dele é lembrado por ponto) */
static void copia_antes_inicia(int liga, int confere, int estraga) {
    sCaLido = 1;
    sCa.liga = 0;
    sCa.tem = 0;
    sCa.n = 0;
    sCa.prox = 0;
    sCa.area[0] = sCopia;
    sCa.dest = sCopia;
    if (!liga) {
        return;
    }
    if (sCa.area[1] == NULL) {
        sCa.area[1] = CA_AREA(1);
    }
    if (sCa.e == NULL) {
        sCa.e = (CaEntrada *)malloc(CA_ENTRADAS * sizeof(CaEntrada));
    }
    if (confere && sCa.conf == NULL) {
        sCa.conf = CA_AREA(0);
    }
    if (sCa.area[1] == NULL || sCa.e == NULL || (confere && sCa.conf == NULL)) {
        CA_ESCREVE("gs: BT3_COPIA_ANTES=1: ERRO: sem mem\303\263ria para a segunda \303\241rea e a tabela; a c\303\263pia segue na entrega");
        return;
    }
    sCa.confere = confere;
    sCa.estraga = confere && estraga;
    sCa.liga = 1;
}

static void copia_antes_le(void) {
    const char *e = getenv("BT3_COPIA_ANTES"), *c = getenv("BT3_COPIA_ANTES_CONFERE"), *s = getenv("BT3_COPIA_ANTES_ESTRAGA");
    copia_antes_inicia(GS_CHAVE(e), c != NULL && atoi(c) != 0, s != NULL && atoi(s) != 0); /* (padrão 1 no 360 desde 14/11/2026, consolidado 9; "0" desliga) */
    if (sCa.liga) {
        CA_ESCREVE("gs: BT3_COPIA_ANTES=1: os REF pequenos da lista copiados antes da primeira espera do Gfx_EndFrame, em duas "
                   "\303\241reas alternadas (%u KB cada), e a lista vai com essa c\303\263pia se na entrega for a mesma, com o "
                   "mesmo fim e s\303\263 as duas esperas e o clear do Gfx_EndFrame no meio; \303\241reas em %08x e %08x (as "
                   "linhas 'race:' do BT3_GS_RACE com dado nelas seriam a \303\241rea reescrita em grava\303\247\303\243o)%s%s",
                   COPIA_BYTES >> 10, (unsigned)(uintptr_t)sCa.area[0], (unsigned)(uintptr_t)sCa.area[1],
                   sCa.confere ? "; confer\303\252ncia total (BT3_COPIA_ANTES_CONFERE=1): a c\303\263pia de hoje refeita na "
                                 "entrega numa terceira \303\241rea e comparada byte a byte com a antecipada" : "",
                   sCa.estraga ? "; ESTRAGADO de prop\303\263sito (BT3_COPIA_ANTES_ESTRAGA=1): uma c\303\263pia em cada sete com "
                                 "o bit 0 trocado, a confer\303\252ncia tem de acusar" : "");
    }
}

/* (a conferência) a cópia antes desfeita e refeita pelo ref_copia de hoje na terceira área, comparada byte a byte; com a
   estrutura igual a área da lista recebe os bytes de hoje e as etiquetas voltam para ela */
static void ca_confere_entrega(uint32_t tadr) {
    uint8_t *ant = sCa.area[sCa.prox];
    uint32_t k, usado = sCa.usado, n = sCa.n, dif = 0, restauradas = sCa.restauradas;
    int igual;

    ca_restaura(&sCa);
    sCa.restauradas = restauradas; /* (desfazer aqui é da conferência, não do portão) */
    sCa.dest = sCa.conf;
    ref_copia(tadr);
    sCa.dest = ant;
    igual = sCa.ultimoUsado == usado;
    for (k = 0; igual && k < n; k++) { /* (a etiqueta visitada duas vezes fica com o deslocamento da última visita) */
        if (((uint32_t *)(uintptr_t)sCa.e[k].tag)[1] != (uint32_t)(uintptr_t)(sCa.conf + sCa.e[k].off)) {
            uint32_t j;
            igual = 0;
            for (j = k + 1; j < n && !igual; j++) {
                igual = sCa.e[j].tag == sCa.e[k].tag;
            }
        }
    }
    for (k = 0; k < usado && k < sCa.ultimoUsado; k++) {
        dif += ant[k] != sCa.conf[k];
    }
    sCa.conferidas++;
    if (dif != 0) {
        sCa.divergentes++;
        sCa.bytesDiferentes += dif;
    }
    if (!igual) {
        sCa.estruturais++; /* (a lista fica com a terceira área: a cópia de hoje) */
        return;
    }
    if (dif != 0) {
        memcpy(ant, sCa.conf, usado);
    }
    for (k = 0; k < n; k++) {
        ((uint32_t *)(uintptr_t)sCa.e[k].tag)[1] = (uint32_t)(uintptr_t)(ant + sCa.e[k].off);
    }
}

/* O portão, na entrega da lista (Port_GsVif1Chain, antes da soltura): 1 se a lista vai com a cópia feita antes; 0 se a
   entrega copia como hoje (sem cópia antes, ou ela desfeita) */
static int ca_entrega(uint32_t tadr) {
    extern uint32_t *gDmaCur;
    uint64_t t0;
    int motivo = -1;

    if (!sCa.liga) {
        return 0;
    }
    if (!sCa.tem) {
        sCa.semAntes++;
        return 0;
    }
    t0 = Gs_FamTique();
    sCa.tem = 0;
    if (tadr != sCa.inicio) {
        motivo = CA_D_LISTA;
    } else if ((uint32_t)(uintptr_t)gDmaCur != sCa.cur) {
        motivo = CA_D_CURSOR;
    } else if (sCa.esperas != 2) {
        motivo = CA_D_ESPERAS;
    } else if (sCa.gif != 1) {
        motivo = CA_D_GIF;
    }
    if (motivo >= 0) {
        sCa.desc[motivo]++;
        ca_restaura(&sCa);
        sCa.tEntrega += Gs_FamTique() - t0;
        return 0;
    }
    sCa.usadas++;
    if (sCa.confere) {
        ca_confere_entrega(tadr); /* (o ref_copia dela conta os estouros e o máximo) */
    } else {
        gGsCopiaEstouros += sCa.estouros;
        if (sCa.usado > gGsCopiaMax) {
            gGsCopiaMax = sCa.usado;
        }
    }
    sCa.tEntrega += Gs_FamTique() - t0;
    return 1;
}

/* depois da soltura de uma lista: a próxima usa a outra área */
static void ca_soltou(void) {
    sCa.tem = 0;
    if (sCa.liga) {
        sCa.prox ^= 1;
        sCa.dest = sCa.area[sCa.prox];
    }
}
#endif

#ifdef BT3_GS_ESPERAS
/* (BT3_COPIA_ANTES) src/sys/gfx.c, Gfx_EndFrame, antes do primeiro sceGsSyncPath: a lista do quadro está fechada e a
   gravação ainda lê a anterior. Sem a chave (e fora do 360) não faz nada. */
void Port_GsCopiaAntes(void) {
#ifdef GS_COPIA_ANTES
    extern uint32_t gDmaBuf[2];
    extern int32_t gDmaBufIdx;
    extern uint32_t *gDmaCur;
    uint64_t t0;

    if (!sCaLido) {
        copia_antes_le();
    }
    if (!sCa.liga) {
        return;
    }
    if (sCa.tem) { /* uma cópia antes sem entrega (dois Gfx_EndFrame seguidos): a lista é a mesma, desfaz e refaz */
        sCa.tem = 0;
        sCa.desc[CA_D_REFEITA]++;
        ca_restaura(&sCa);
    }
    if (!sThreaded || !sGpu || sParado || getenv("BT3_GS_SEM_COPIA") != NULL) {
        return;
    }
    t0 = Gs_FamTique();
    sCa.inicio = gDmaBuf[gDmaBufIdx];
    sCa.cur = (uint32_t)(uintptr_t)gDmaCur;
    if (ca_antecipa(&sCa, sCa.inicio, sCa.cur, gDmaBuf, 0x100000u, COPIA_QWC_MAX, COPIA_BYTES)) {
        sCa.esperas = 0;
        sCa.gif = 0;
        sCa.tem = 1;
        sCa.antecipadas++;
    }
    sCa.tAntes += Gs_FamTique() - t0;
#endif
}

/* (BT3_COPIA_ANTES) src/sys/dma.c, Dma_ResetBuffers: a lista em montagem vai embora; a cópia antes dela também, sem desfazer
   (o buffer vai ser reescrito) */
void Port_GsCopiaDescarta(void) {
#ifdef GS_COPIA_ANTES
    if (sCa.tem) {
        sCa.tem = 0;
        sCa.n = 0;
        sCa.desc[CA_D_ZERADA]++;
    }
#endif
}
#endif

#if defined(GS_COPIA_ANTES) && defined(PORT_X360)
/* (BT3_COPIA_ANTES) o trecho no diário (gs_draw.c, GsDraw_DesenhoResumo) e, com final 1, a rodada inteira (o Port_Sair). Os
   contadores só crescem (o jogo conta, a gravação lê): o trecho é a diferença. */
void Gs_CopiaAntesResumo(int final) {
    static unsigned sQuadroAntes, tQuadros;
    static CopiaAntes a; /* (os contadores no fim do trecho anterior) */
    static int temA;
    CopiaAntes d, *b = final ? NULL : &a;
    uint32_t quadros, k, desc = 0;
    double q;
    if (!sCa.liga) {
        return;
    }
    quadros = sFrame - sQuadroAntes;
    sQuadroAntes = sFrame;
    tQuadros += quadros;
    d = sCa;
    if (b != NULL && temA) {
        d.antecipadas -= a.antecipadas; d.usadas -= a.usadas; d.semAntes -= a.semAntes; d.restauradas -= a.restauradas;
        d.naoRestauradas -= a.naoRestauradas; d.estragadas -= a.estragadas; d.conferidas -= a.conferidas;
        d.divergentes -= a.divergentes; d.estruturais -= a.estruturais; d.bytes -= a.bytes;
        d.bytesDiferentes -= a.bytesDiferentes; d.tAntes -= a.tAntes; d.tEntrega -= a.tEntrega;
        for (k = 0; k < CA_D_N; k++) {
            d.desc[k] -= a.desc[k];
        }
    }
    if (!final) {
        a = sCa;
        temA = 1;
    } else {
        quadros = tQuadros;
    }
    for (k = 0; k < CA_D_N; k++) {
        desc += d.desc[k];
    }
    q = quadros ? (double)quadros : 1.0;
    Diario_Escrever("gs: c\303\263pia antes (BT3_COPIA_ANTES)%s: %u quadros; %u c\303\263pias antes, %u listas foram com elas, "
                    "%u sem c\303\263pia antes; recusadas %u: outra lista %u, fim mudado %u, esperas %u, canal da GIF %u, lista "
                    "zerada %u, refeita %u, passeio al\303\251m do fim %u; etiquetas desfeitas %u (%u n\303\243o apontavam para a "
                    "c\303\263pia); por quadro %.0f KB copiados antes, %.3f ms na c\303\263pia antes e %.3f ms no port\303\243o",
                    final ? ", a rodada inteira" : "", quadros, d.antecipadas, d.usadas, d.semAntes, desc, d.desc[CA_D_LISTA],
                    d.desc[CA_D_CURSOR], d.desc[CA_D_ESPERAS], d.desc[CA_D_GIF], d.desc[CA_D_ZERADA], d.desc[CA_D_REFEITA],
                    d.desc[CA_D_RUIM], d.restauradas, d.naoRestauradas, (double)d.bytes / 1024.0 / q, Gs_FamMs(d.tAntes) / q,
                    Gs_FamMs(d.tEntrega) / q);
    if (sCa.confere) {
        Diario_Escrever("gs: c\303\263pia antes: confer\303\252ncia total (BT3_COPIA_ANTES_CONFERE)%s: %u entregas refeitas pela "
                        "c\303\263pia de hoje e comparadas byte a byte, %u com diferen\303\247a (%llu bytes diferentes), %u com a "
                        "estrutura diferente; %u c\303\263pias estragadas de prop\303\263sito", final ? ", a rodada inteira" : "",
                        d.conferidas, d.divergentes, (unsigned long long)d.bytesDiferentes, d.estruturais, d.estragadas);
    }
}
#endif

static uint64_t now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

/* getenv for the renderer's files (gs_internal.h): remembered per name. The names are string literals, so the
   same call site always passes the same pointer and the search is a few pointer comparisons. */
#undef getenv
#ifdef BT3_GS_ESPERAS
/* (F5, etapa 8, degrau 1) Com duas threads no GS (o jogo e a de gravação) a tabela é publicada com barreira: na PowerPC o
   leitor pode ver a entrada antes dos campos. Cada entrada é preenchida inteira, a barreira vem antes do ponteiro dela
   aparecer na tabela, e o leitor chega aos campos pelo ponteiro (a dependência de endereço o ordena); um ponteiro que ainda
   não apareceu só leva ao caminho lento (o getenv de novo, uma entrada repetida que não faz mal). */
#ifdef PORT_X360
extern void Port_X360Barreira(void); /* posix360.c: __lwsync */
#define BARREIRA_ENV() Port_X360Barreira()
#else
#define BARREIRA_ENV() __sync_synchronize()
#endif
/* (13/11/2026) No 360 o getenv de cada ponto vira esta busca (o C89 do XDK não guarda a resposta no ponto, como o
   PC): no Tag Team em quatro vistas, os ~18 mil lotes da VU1 por quadro perguntavam BT3_TAG_RENDER_TRACE e a busca
   linear custava 2,75 ms por quadro na gravação (amostrador, q4_grav). Um atalho pelo endereço do nome (os nomes são
   literais) acha a entrada já publicada sem percorrer a lista; a lista continua sendo a fonte, e o atalho só aponta para
   entradas inteiras, publicadas pela mesma barreira. */
#define ENV_ATALHO 512
const char *Port_GetEnv(const char *name) {
    struct EnvEntrada { const char *name, *value; };
    static struct EnvEntrada pool[256];
    static struct EnvEntrada *volatile known[256];
    static struct EnvEntrada *volatile atalho[ENV_ATALHO];
    static volatile int count;
    static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
    const char *value;
    unsigned h = ((unsigned)(uintptr_t)name >> 2) & (ENV_ATALHO - 1);
    struct EnvEntrada *a = atalho[h];
    int i, n;

    if (a != NULL && a->name == name) {
        return a->value;
    }
    n = count;
    for (i = 0; i < n; i++) {
        struct EnvEntrada *e = known[i];
        if (e != NULL && e->name == name) {
            atalho[h] = e; /* (a entrada já foi publicada inteira; a troca de um ponteiro é atômica) */
            return e->value;
        }
    }
    value = getenv(name);
    pthread_mutex_lock(&lock);
    if (count < 256) {
        pool[count].name = name;
        pool[count].value = value;
        BARREIRA_ENV();
        known[count] = &pool[count];
        BARREIRA_ENV();
        atalho[h] = &pool[count];
        count++; /* published last: a reader never sees a half-written entry */
    }
    pthread_mutex_unlock(&lock);
    return value;
}
#else
const char *Port_GetEnv(const char *name) {
    static struct { const char *name, *value; } known[256];
    static volatile int count;
    static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
    const char *value;
    int i, n = count;

    for (i = 0; i < n; i++) {
        if (known[i].name == name) {
            return known[i].value;
        }
    }
    value = getenv(name);
    pthread_mutex_lock(&lock);
    if (count < 256) {
        known[count].name = name;
        known[count].value = value;
        count++; /* published last: a reader never sees a half-written entry */
    }
    pthread_mutex_unlock(&lock);
    return value;
}
#endif
/* Each place a variable is asked for remembers its answer (the names are literals; the environment does not
   change while the game runs). Asked in the middle of drawing, the search in Port_GetEnv was 3% of a frame. */
#ifdef PORT_X360 /* the Xbox 360's compiler is C89 (no statement expressions); see gs_internal.h */
#undef getenv
#define getenv(name) Port_GetEnv(name)
#else
#define getenv(name) (__extension__({ static const char *v_; static int k_; if (!k_) { v_ = Port_GetEnv(name); k_ = 1; } v_; }))
#endif

/* Which renderer: BT3_GS = "gpu" (the window), "1" (the software reference), "none" (nothing is drawn: tests).
   Without the variable a release program opens its window, so that it can be started by a double click; a
   developer's build draws nothing, as the checks expect. */
static const char *gs_mode(void) {
    extern volatile uint32_t gPortDataStripped; /* plat_mem.c: 1 in a release program */
    const char *m = getenv("BT3_GS");

    if (m == NULL) {
        return gPortDataStripped == 1 ? "gpu" : NULL;
    }
    return strcmp(m, "none") == 0 || strcmp(m, "off") == 0 || strcmp(m, "0") == 0 ? NULL : m;
}

static int gs_on(void) {
    static int on = -1;

    if (on < 0) {
        on = gs_mode() != NULL;
        tables_init();
        gs.prmodecont = 1; /* the GS starts with the attributes in PRIM */
        sDrawFrom = getenv("BT3_GS_FROM") != NULL ? atoi(getenv("BT3_GS_FROM")) : 0;
        sDumpFrame = getenv("BT3_GS_DUMP") != NULL ? atoi(getenv("BT3_GS_DUMP")) : -1;
        if (getenv("BT3_GS_PROBE") != NULL) {
            sscanf(getenv("BT3_GS_PROBE"), "%d,%d", &sProbeX, &sProbeY);
        }
        if (on && strcmp(gs_mode(), "gpu") == 0) {
            /* BT3_GS_THREAD=1: the back end and the list run on the render thread (experimental: the game was seen
               to change data a list still refers to, which shows as a jumping camera). Default: this thread. */
#ifdef BT3_GS_ESPERAS
#ifdef PORT_X360
            /* (degrau 1) no environment.txt do 360: BT3_GS_THREAD=1 liga; sem a linha, ou com 0, fica na thread do jogo */
#else
            /* (degrau 1) no environment.txt do 360: BT3_GS_THREAD=1 liga; sem a linha, ou com 0, fica na thread do jogo */
#endif
            sThreaded = getenv("BT3_GS_THREAD") != NULL && strcmp(getenv("BT3_GS_THREAD"), "0") != 0;
#else
            sThreaded = getenv("BT3_GS_THREAD") != NULL;
#endif
            if (sThreaded) {
#ifdef BT3_GS_ESPERAS
                {
                    pthread_attr_t at;
                    pthread_attr_init(&at);
                    pthread_attr_setstacksize(&at, 4u * 1024u * 1024u); /* a gravação anda fundo (VU1, texturas): 4 MB */
                    pthread_create(&sThread, &at, render_thread, NULL);
                }
                gGsFrameJogo = gGsFrame;
#else
                pthread_create(&sThread, NULL, render_thread, NULL);
#endif
                render_post(1, 0, 0);
                render_wait();
                sGpu = sInitResult;
#if defined(BT3_GS_ESPERAS) && !defined(PORT_X360)
                /* a saída espera o último quadro (no 360 é o Port_Sair que para a thread). Registrada depois da
                   inicialização do backend: o atexit dele (o resumo do backend falso) roda depois deste */
                atexit(Port_GsParar);
#endif
            } else {
                sGpu = GsGpu_Init();
            }
#ifdef PORT_X360
            /* A chamada volta à thread do jogo mesmo quando a GPU inicia em outra thread. */
            if (!sGpu) {
                extern void Port_FalhaVideo360(void);
                Port_FalhaVideo360();
            }
#endif
        }
    }
    return on;
}

/* A transfer on the GIF channel itself (the game uses it for texture uploads outside the frame's list):
   `qwc` quadwords of GIF data at `addr`, or with chain = 1 a source chain of them starting at `addr`. */
void Port_GsGifChannel(uint32_t addr, uint32_t qwc, int chain) {
#ifdef BT3_GS_ESPERAS
#ifdef GS_COPIA_ANTES
    sCa.gif++; /* (BT3_COPIA_ANTES: o portão conta as transferências pelo canal da GIF) */
#endif
    if (!gs_on()) {
        return;
    }
    if (sParado) {
        return;
    }
    if (sThreaded) { /* depois da lista que está sendo gravada, e na thread dela: o jogo espera o fim da transferência */
        render_wait();
        sJobQwc = qwc;
        render_post(4, addr, chain);
        render_wait();
        return;
    }
    gGsFbpEntregue = gGsMainFbp; /* (sem a thread: o mesmo valor, na mesma thread) */
    gif_corpo(addr, qwc, chain);
}

static void gif_corpo(uint32_t addr, uint32_t qwc, int chain) {
    int guard;
#else
    int guard;

    if (!gs_on()) {
        return;
    }
    if (sThreaded) {
        render_wait(); /* the GS is one device: this transfer goes after the list that is being drawn */
    }
#endif
    if (!chain) {
        AD_ORIGEM_JOGO(); /* (BT3_TEX_ADIADA) a memória do jogo, pelo canal da GIF */
        Gs_Gif((const uint8_t *)Port_Ptr(addr), qwc);
        AD_ORIGEM_FIM();
        gs_trabalho_fim(); /* (o fim do trabalho: o jogo vai ser solto) */
        return;
    }
    for (guard = 0; guard < 100000; guard++) {
        const uint32_t *tag = (const uint32_t *)Port_Ptr(addr);
        uint32_t n = tag[0] & 0xFFFF, id = (tag[0] >> 28) & 7, ref = tag[1];

        AD_ORIGEM_JOGO();
        if (id == 0 || id == 3 || id == 4) {
            Gs_Gif((const uint8_t *)Port_Ptr(ref), n);
            addr += 16;
        } else {
            Gs_Gif((const uint8_t *)(tag + 4), n);
            addr = id == 2 ? ref : addr + 16 + n * 16;
        }
        AD_ORIGEM_FIM();
        if (id == 0 || id == 7) {
            break;
        }
    }
    gs_trabalho_fim();
}

/* Carries out a source-chain transfer on VIF1 that starts at `tadr` (PS2 address = host address). */
void Port_GsVif1Chain(uint32_t tadr, int tte) {
    static uint64_t next, start, sum, worst, sumGame, sumList, sumTex, sumPipe, sumEnd, perMin = ~0ull, perMax;
    static unsigned n, over;
    uint64_t t, tChain;
#ifdef PORT_X360
    uint64_t picoVb = 0; /* (picos: a espera de vblank do quadro, gs_internal.h) */
#endif

    if (!gs_on()) {
        return;
    }
#ifdef BT3_GS_ESPERAS
    if (sParado) {
        return;
    }
    if (!sGpu) {
        gGsFbpEntregue = gGsMainFbp;
        run_chain(tadr, tte);
        gGsFrameJogo = gGsFrame;
        return;
    }
    tChain = now_ns();
    if (sThreaded) {
        render_wait(); /* the previous list must be finished before this one starts (the PS2's sceGsSyncPath) */
    } else {
        gGsFbpEntregue = gGsMainFbp;
        run_chain(tadr, tte);
        gGsFrameJogo = gGsFrame;
    }
#else
    if (!sGpu) {
        run_chain(tadr, tte);
        return;
    }
    tChain = now_ns();
    if (sThreaded) {
        render_wait(); /* the previous list must be finished before this one starts (the PS2's sceGsSyncPath) */
    } else {
        run_chain(tadr, tte);
    }
#endif
    /* The frame's work ends here. Time it (BT3_GS_VERBOSE), then keep 30 frames per second. */
    t = now_ns();
    if (start != 0) {
        extern unsigned long long gPortSleptNs;
        uint64_t waited = (uint64_t)gPortSleptNs;
        uint64_t work = t - start > waited ? t - start - waited : 0; /* without the waiting for the vertical blank */
        gPortSleptNs = 0;
#ifdef PORT_X360
        picoVb = waited;
#endif
        {   /* a frame over budget: where the time went and what was created in it */
            extern unsigned gGpuNewTex, gGpuNewTexPixels, gGpuNewPipes;
            extern uint64_t gGpuTexNs, gGpuPipeNs, gGpuEndNs;
            if (work > 33366700ull && getenv("BT3_GS_VERBOSE") != NULL) {
                fprintf(stderr, "slow: frame %u: %.1f ms = game %.1f ms + display list %.1f ms; %u new textures (%u pixels), %u new pipelines\n",
                        sFrame, (double)work / 1e6, (double)(tChain - start) / 1e6, (double)(t - tChain) / 1e6, gGpuNewTex, gGpuNewTexPixels,
                        gGpuNewPipes);
                fprintf(stderr, "slow:   of the display list time: texture decoding %.1f ms, pipeline creation %.1f ms, submitting the frame %.1f ms\n",
                        (double)gGpuTexNs / 1e6, (double)gGpuPipeNs / 1e6, (double)gGpuEndNs / 1e6);
            }
            /* per second: where the work goes (the game's own code, walking the list, and of that the GPU side) */
            sumGame += tChain - start > waited ? tChain - start - waited : 0;
            sumList += t - tChain;
            sumTex += gGpuTexNs;
            sumPipe += gGpuPipeNs;
            sumEnd += gGpuEndNs;
            gGpuNewTex = gGpuNewTexPixels = gGpuNewPipes = 0;
            gGpuTexNs = gGpuPipeNs = gGpuEndNs = 0;
        }
        if (getenv("BT3_BURN_MS") != NULL) { /* testing: a slower machine, by burning time in every frame */
            uint64_t until = now_ns() + (uint64_t)atoi(getenv("BT3_BURN_MS")) * 1000000ull;
            while (now_ns() < until) {
            }
        }
        sum += work;
        if (work > worst) { worst = work; }
        if (work > 33366700ull) { over++; }
        if (++n == 60) {
            if (getenv("BT3_GS_VERBOSE") != NULL) {
                fprintf(stderr, "time: frame %u: work per frame: average %.1f ms, worst %.1f ms, %u of 60 over the 33.4 ms budget\n",
                        sFrame, (double)sum / 60e6, (double)worst / 1e6, over);
                fprintf(stderr, "time:   of the average: game code %.1f ms, display list %.1f ms (of which: texture decoding %.1f, "
                                "pipeline creation %.1f, ending and submitting the frame %.1f)\n",
                        (double)sumGame / 60e6, (double)sumList / 60e6, (double)sumTex / 60e6, (double)sumPipe / 60e6, (double)sumEnd / 60e6);
            }
            if (getenv("BT3_GS_VERBOSE") != NULL) {
                fprintf(stderr, "time:   frames lasted %.1f to %.1f ms (33.4 in a fight, 16.7 in the menus)\n", (double)perMin / 1e6, (double)perMax / 1e6);
            }
            n = 0; sum = 0; worst = 0; over = 0;
            sumGame = sumList = sumTex = sumPipe = sumEnd = 0;
            perMin = ~0ull;
            perMax = 0;
        }
    }
    /* pacing is done at the vertical blank (Port_VBlank in plat_stub.c): 60 per second, the game waits for one
       per menu frame and two per battle frame */
    (void)next;
    t = now_ns();
    if (start != 0) { /* the frame from start to start, waiting included */
        if (t - start < perMin) { perMin = t - start; }
        if (t - start > perMax) { perMax = t - start; }
    }
    start = t;
    if (sThreaded) {
#ifdef BT3_GS_ESPERAS
        if (getenv("BT3_GS_SEM_COPIA") == NULL) { /* (teste: sem a cópia, a corrida do CLUT volta) */
#ifdef GS_COPIA_ANTES
            if (!ca_entrega(tadr)) /* (BT3_COPIA_ANTES: a cópia feita antes da espera, se o portão deixar) */
#endif
            ref_copia(tadr);
        }
#endif
        if (getenv("BT3_GS_RACE") != NULL) {
            race_walk(tadr, 0);
        }
#ifdef PORT_X360
        if (gPicos != 0 && !gPortResim) {
            Picos_Jogo(gGsFrameJogo, picoVb); /* (antes do render_post: o fim do período do jogo neste quadro) */
        }
        sJobJogo = gGsFrameJogo; /* (lido pela gravação ao pegar a lista, sob o sLock do render_post) */
#endif
        render_post(2, tadr, tte);
#ifdef GS_COPIA_ANTES
        ca_soltou(); /* (BT3_COPIA_ANTES: a próxima lista usa a outra área) */
#endif
#ifdef BT3_GS_ESPERAS
        if (!gPortResim) {
            gGsFrameJogo++; /* o quadro do lado do jogo avança na entrega (o gGsFrame, quando a thread acaba de gravar) */
        }
#endif
    }
}

#ifdef BT3_GPU_FALSO
/* (F5, etapa 8, degrau 1) Medida das builds --gpu (headless.py): quantos bytes cada quadro leva pela cadeia, para decidir
   entre esperar a thread e copiar a cadeia na entrega. gGsBytes, na ordem: etiquetas, bytes da lista (as etiquetas e os
   dados dentro dos dois buffers de lista do jogo), bytes de cadeia externa (CNT e CALL fora dos buffers: as cadeias de
   vértices dos modelos), bytes de REF/REFS/REFE (dados do jogo apontados, contando cada REF), os mesmos sem contar o mesmo
   (endereço, tamanho) duas vezes, e os bytes de imagem (envio de textura, 16 vezes as palavras de quatro que o IMAGE leva). */
uint32_t gGsBytes[8];
static void bytes_walk(uint32_t tadr) {
    extern uint32_t gDmaBuf[2];
    static struct { uint32_t addr, qwc; } seen[8192];
    uint32_t stack[2], sp = 0, k, nseen = 0;
    int guard;

    memset(gGsBytes, 0, sizeof(gGsBytes));
    memset(seen, 0, sizeof(seen));
    for (guard = 0; guard < 100000; guard++) {
        const uint32_t *tag = (const uint32_t *)(uintptr_t)tadr;
        uint32_t qwc = tag[0] & 0xFFFF, id = (tag[0] >> 28) & 7, addr = tag[1];
        uint32_t at = (uint32_t)(uintptr_t)tag;
        int inlist = (at >= gDmaBuf[0] && at < gDmaBuf[0] + 0x100000u) || (at >= gDmaBuf[1] && at < gDmaBuf[1] + 0x100000u);
        int end = 0, ref = 0;

        gGsBytes[0]++;
        switch (id) {
        case 0: ref = 1; end = 1; break;
        case 1: tadr += 16 + qwc * 16; break;
        case 2: tadr = addr; break;
        case 3: case 4: ref = 1; tadr += 16; break;
        case 5: if (sp < 2) { stack[sp++] = tadr + 16 + qwc * 16; } tadr = addr; break;
        case 6: if (sp > 0) { tadr = stack[--sp]; } else { end = 1; } break;
        default: end = 1; break;
        }
        if (ref) {
            gGsBytes[inlist ? 1 : 2] += 16;
            gGsBytes[3] += qwc * 16;
            k = ((addr >> 4) * 2654435761u + qwc) >> 19;
            while (seen[k].qwc != 0 && (seen[k].addr != addr || seen[k].qwc != qwc)) {
                k = (k + 1) & 8191;
            }
            if (seen[k].qwc == 0 && nseen < 6000) { /* (a tabela cheia só deixa de contar o que é igual) */
                seen[k].addr = addr;
                seen[k].qwc = qwc;
                nseen++;
                gGsBytes[4] += qwc * 16;
            } else if (seen[k].qwc == 0) {
                gGsBytes[4] += qwc * 16;
            }
        } else {
            gGsBytes[inlist ? 1 : 2] += 16 + (id == 7 ? 0 : qwc * 16);
        }
        if (end) {
            break;
        }
    }
}
#endif

/* Executes one frame's list: the DMA chain at `tadr` on VIF1, then the end-of-frame work of the back end. */
#ifdef PORT_X360
int GsVu1_Pre(void);                       /* gs_vu1.c: BT3_UNPACK_PRE, a pré-carga do Unpack (protótipo, só no 360) */
void __dcbt(int offset, const void *base); /* o intrínseco do cl (o mesmo do ppcintrinsics.h), em linha */
#endif

#ifdef PORT_X360
/* (BT3_CENARIO_CADEIA, gs_vu1.c) a cadeia do cenário chamada por um CALL: 1 repetida (volta do CALL sem passar por ela), 0
   o caminho normal, 2 o caminho normal com a conferência (GsVu1_CenarioCadeiaFim depois do RET dela) */
extern int gGsCenarioCadeia;
int GsVu1_CenarioCadeia(const uint32_t *cadeia, int tte);
void GsVu1_CenarioCadeiaFim(void);
#endif

static void run_chain(uint32_t tadr, int tte) {
    uint32_t stack[2], sp = 0;
    int guard;
#ifdef PORT_X360
    int pre = GsVu1_Pre();
    uint32_t ccFim = 0, ccAqui, ccSp; /* (BT3_CENARIO_CADEIA) a etiqueta da cadeia em conferência; a de agora; o sp antes */
#endif

#if defined(PORT_BIG_ENDIAN) || defined(BT3_TESTE_VU1)
    Gs_CortesInicio(gGsFrame);
#endif

#ifdef BT3_GPU_FALSO
    bytes_walk(tadr);
#endif

    for (guard = 0; guard < 100000; guard++) {
        const uint32_t *tag = (const uint32_t *)Port_Ptr(tadr);
        uint32_t qwc = tag[0] & 0xFFFF, id = (tag[0] >> 28) & 7, addr = tag[1]; /* a game address: all 32 bits */
        const uint32_t *data;
        int end = 0;

#ifdef PORT_X360
        ccAqui = tadr;
        ccSp = sp;
#endif
        switch (id) {
        case 0: data = (const uint32_t *)Port_Ptr(addr); end = 1; break;                 /* REFE */
        case 1: data = tag + 4; tadr += 16 + qwc * 16; break;                             /* CNT */
        case 2: data = tag + 4; tadr = addr; break;                                       /* NEXT */
        case 3: case 4: data = (const uint32_t *)Port_Ptr(addr); tadr += 16; break;      /* REF, REFS */
        case 5: data = tag + 4; if (sp < 2) { stack[sp++] = tadr + 16 + qwc * 16; } tadr = addr; break; /* CALL */
        case 6: data = tag + 4; if (sp > 0) { tadr = stack[--sp]; } else { end = 1; } break;          /* RET */
        default: data = tag + 4; end = 1; break;                                          /* END */
        }
        if (sDumpFrame == (int)sFrame) {
            fprintf(stderr, "  dma tag at %08x: id %u qwc %u addr %08x | %08x %08x (depth %u)\n", (unsigned)Port_Addr(tag), id, qwc, addr, tag[2], tag[3], sp);
        }
        sStat[0]++;
#ifdef PORT_X360
        if (pre > 0 && !end) { /* a etiqueta seguinte e o começo dos dados dela, enquanto o VIF passa os desta */
            __dcbt(0, (const void *)(uintptr_t)tadr);
            __dcbt(128, (const void *)(uintptr_t)tadr);
        }
#endif
        if (tte) {
            vif(tag + 2, 2);
        }
        vif(data, qwc * 4);
#ifdef PORT_X360
        if (gGsCenarioCadeia) {
            if (ccFim != 0 && ccAqui == ccFim) { /* (a cadeia conferida acabou de passar pelo caminho normal) */
                ccFim = 0;
                GsVu1_CenarioCadeiaFim();
            }
            if (id == 5 && sp > ccSp && !end) { /* um CALL: a cadeia chamada pode ser repetida? */
                int r = GsVu1_CenarioCadeia((const uint32_t *)Port_Ptr(addr), tte);
                if (r == 1) {
                    tadr = stack[--sp]; /* (o RET dela) */
                } else if (r == 2) {
                    ccFim = addr;
                }
            }
        }
#endif
        if (end) {
            break;
        }
    }
    if (getenv("BT3_GS_VERBOSE") != NULL && (sFrame < 4 || sFrame % 60 == 0)) {
        fprintf(stderr, "gs: frame %u: %u DMA tags, %u VIF codes, %u DIRECT qwords, %u GIF tags, %u register writes, %u vertices, "
                        "%u image qwords, %d targets\n", sFrame, sStat[0], sStat[1], sStat[2], sStat[3], sStat[4], sStat[5],
                sStat[6], sTargetCount);
    }
    if (sDumpFrame == (int)sFrame) {
        static const int pt[5][2] = {{360, 330}, {362, 331}, {100, 100}, {400, 250}, {364, 300}};
        int k;
        for (k = 0; k < 5; k++) {
            fprintf(stderr, "  end of frame at (%d,%d): frame %08x, depth memory %08x\n", pt[k][0], pt[k][1],
                    vram_rw(0, 8, 0, (uint32_t)pt[k][0], (uint32_t)pt[k][1], 0, 0), vram_rw(0x1C00, 8, 0x30, (uint32_t)pt[k][0], (uint32_t)pt[k][1], 0, 0));
        }
    }
    if (sDumpFrame == (int)sFrame) {
        fprintf(stderr, "  pixels: %u outside scissor, %u failed alpha test, %u failed depth test, %u written\n", sPix[0], sPix[1], sPix[2], sPix[3]);
    }
#ifdef BT3_GPU_FALSO
    gGsBytes[5] = sStat[6] * 16;
#endif
    memset(sPix, 0, sizeof(sPix));
    memset(sStat, 0, sizeof(sStat));
    GsVu1_FrameEnd();
    if (sGpu) {
#if defined(PORT_BIG_ENDIAN) || defined(BT3_TESTE_VU1)
        GS_CORTES_ENTRA(COR_ENTREGA);
#endif
        GsGpu_FrameEnd();
#if defined(PORT_BIG_ENDIAN) || defined(BT3_TESTE_VU1)
        GS_CORTES_SAI();
#endif
    }
#if defined(PORT_BIG_ENDIAN) || defined(BT3_TESTE_VU1)
    Gs_CortesFim();
#endif
#ifdef GS_PALETA
    pd_fim(); /* (BT3_PALETA_DIAG) a linha do quadro */
#endif
    screenshot();
    gs_trabalho_fim(); /* (BT3_TEX_ADIADA) o fim da lista */
    if (sMissingTex != 0 && getenv("BT3_GS_VERBOSE") != NULL) {
        fprintf(stderr, "gs: frame %u: %u texel reads from textures that were never uploaded\n", sFrame, sMissingTex);
    }
    sMissingTex = 0;
}

/* The game reads a piece of a frame buffer back (sceGsExecStoreImage; the cross-fade of the fight's scenes takes the
   frame being shown, 512 x 224 at a time). `bp` in units of 64 pixels: 0xE00 a frame buffer (32 a page), 8 a row of
   512. Delivered as 3 bytes a pixel, top row first.
     - software renderer: from its GS memory;
     - GPU back end: the frame buffer's picture is read from the card once and kept for the calls that follow in the
       same frame (two halves), reduced to the GS's 512 x 448;
     - nothing drawn (tests) or the back end on a thread of its own: black, and the game is not told otherwise. */
void Gs_StoreImage(unsigned bp, unsigned w, unsigned h, unsigned char *rgb) {
    extern int GsGpu_ReadFrame(uint32_t fbp, uint8_t *rgba); /* gs_draw.c */
    static uint8_t kept[512 * 448 * 4];
    static unsigned keptFrame = ~0u, keptFbp = ~0u;
    unsigned fbp = bp / 0xE00 * 0x70, y0 = bp % 0xE00 / 8, x, y;

    if (w > 512) { w = 512; }
    memset(rgb, 0, (size_t)w * h * 3);
    if (getenv("BT3_GS_VERBOSE") != NULL || getenv("BT3_STORE_LOG") != NULL) {
        fprintf(stderr, "gs: frame %u: the game reads %ux%u back from buffer %#x, row %u\n", sFrame, w, h, fbp, y0);
    }
    if (sGpu) {
        if (sThreaded) {
            return;
        }
        {
            /* First choice: the frame stays on the card as it was drawn and the cross-fade draws from that (the
               game is handed black, which it uploads and never shows). BT3_XFADE_READ=1: the game's own way. */
            extern int GsGpu_Snapshot(uint32_t fbp);
            static unsigned snapFrame = ~0u, snapFbp = ~0u;
            if (getenv("BT3_XFADE_READ") == NULL) {
                if (snapFrame == sFrame && snapFbp == fbp) {
                    return;
                }
                if (GsGpu_Snapshot(fbp)) {
                    snapFrame = sFrame;
                    snapFbp = fbp;
                    return;
                }
            }
        }
        if (keptFrame != sFrame || keptFbp != fbp) {
            if (!GsGpu_ReadFrame(fbp, kept)) {
                return;
            }
            keptFrame = sFrame;
            keptFbp = fbp;
        }
        for (y = 0; y < h && y0 + y < 448; y++) {
            for (x = 0; x < w; x++) {
                memcpy(rgb + (y * w + x) * 3, kept + ((y0 + y) * 512 + x) * 4, 3);
            }
        }
    } else if (gs_mode() != NULL) {
        for (y = 0; y < h && y0 + y < 448; y++) {
            for (x = 0; x < w; x++) {
                uint32_t c = vram_rw(fbp << 5, 8, 0, x, y0 + y, 0, 0);
#ifdef PORT_BIG_ENDIAN
                rgb[(y * w + x) * 3] = (uint8_t)c;
                rgb[(y * w + x) * 3 + 1] = (uint8_t)(c >> 8);
                rgb[(y * w + x) * 3 + 2] = (uint8_t)(c >> 16);
#else
                memcpy(rgb + (y * w + x) * 3, &c, 3);
#endif
            }
        }
    }
}
