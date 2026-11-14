/*
 * VU1: the vertex unit. The game uploads nine vertex programs (its own machine code for this unit) and, per
 * object, a block of matrices and vertices; the program transforms, lights and clips them and "kicks" finished
 * GIF packets to the GS. This file is an interpreter for the unit, so the ORIGINAL programs run unchanged:
 *     VIF1 UNPACK / MPG / MSCAL  ->  VU1 memory and program  ->  interpreter  ->  XGKICK  ->  GIF (gs_core.c)
 * It is the reference for the 3D scene, as gs_core.c's rasteriser is for the GS: once the picture is right, each
 * program can be replaced by a GPU vertex shader that is checked against it.
 *
 * Implemented: the instructions the nine programs use (see docs/port/README.md for the survey) and a few
 * neighbours; anything else is counted and reported once. Timing: the Q register's latency and the four-step
 * delay of the clipping flags are modelled (the programs read them), MAC / status flags are not (never read).
 * Arithmetic is the host's float unit with infinities and NaNs clamped: this is drawing, not simulation.
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gs_internal.h"

typedef union Reg {
    float f[4];
    uint32_t u[4];
    int32_t i[4];
} Reg;

static struct {
    Reg vf[32], acc;
    uint16_t vi[16];
    float q, i, p;
    float qPending;
    uint32_t qReady, cycle;
    uint32_t clip;                      /* what the flag instructions see */
    uint32_t clipLatest;                /* clipping results including those still in the pipeline */
    struct { uint32_t cycle, value; } clipQueue[8];
    int clipHead, clipCount;
    uint32_t pc;                        /* in instructions */
#ifdef PORT_X360
    /* (F5, etapa 8, (d1) da seção 12 da nota da gravação) alinhada a 128 bytes, uma linha de cache: sem isso ela caía
       no deslocamento 668 da estrutura, em 4 módulo 8, e o memcpy do CRT, que escolhe a largura pelo alinhamento da
       origem e do destino, copiava de 4 em 4 bytes no Unpack e na cópia dos vértices para o gsVuVerts */
    uint8_t mem[0x4000] __attribute__((aligned(128)));
    uint8_t micro[0x4000];
#else
    uint8_t mem[0x4000], micro[0x4000];
#endif
    /* VIF1 side */
    uint32_t top, tops, base, ofst, dbf, itop, itops, mode, mask, cl, wl, row[4], col[4];
} vu;

#ifdef PORT_X360
/* (BT3_VISTAS_UNICO) De onde veio cada quadword da vu.mem (port/x360/include/vu_origem.h), para a gravação (gs_draw.c)
   reaproveitar os vértices de um lote igual a um anterior do quadro. Só com a chave (GsVu1_OrigemLiga, pela gravação, que a
   recusa sem o BT3_VU1_DIRETO): sem ela, cada Unpack paga um teste. gGsVu1Passagem: o gs_core.c avisa que os dados do Unpack
   estão no buffer de passagem do VIF (o ponteiro é reaproveitado, não é origem). */
#include "../../x360/include/vu_origem.h"
static VuOrigem sOrig;
static int sOrigLiga;
int gGsVu1Passagem;
void GsVu1_OrigemLiga(void) {
    vo_inicia(&sOrig);
    sOrigLiga = 1;
}
void GsVu1_OrigemInvalida(void) {
    if (sOrigLiga) {
        vo_invalida(&sOrig);
    }
}
/* (14/11/2026) parada (0) no quadro de uma vista só, em que a gravação não a consulta; de volta (1) no quadro dividido */
void GsVu1_OrigemAtiva(int ativa) {
    if (sOrigLiga) {
        vo_ativa(&sOrig, ativa);
    }
}
/* a origem na memória do jogo das nq quadwords de entrada que começam em p (dentro da vu.mem), ou NULL */
const void *GsVu1_Origem(const void *p, uint32_t nq) {
    uintptr_t d = (uintptr_t)p - (uintptr_t)vu.mem;
    if (!sOrigLiga || (uintptr_t)p < (uintptr_t)vu.mem || d >= sizeof(vu.mem) || (d & 15) != 0) {
        return NULL;
    }
    return vo_consulta_lembra(&sOrig, (uint32_t)(d >> 4), nq);
}
#define ORIG_UNPACK(addr, n, src, direta) do { if (sOrigLiga && sOrig.ativa) { vo_unpack(&sOrig, (addr), (n), (src), (direta) && !gGsVu1Passagem); } } while (0)
#define ORIG_APAGA(q) do { if (sOrigLiga && sOrig.ativa) { vo_apaga(&sOrig, (q)); } } while (0)
#endif

/* See Gs_StateKeep (gs_core.c): the vertex unit's memory and loaded programs, kept (0) or brought back (1). */
void GsVu1_StateKeep(int restore) {
    static unsigned char *kept;
    if (!restore) {
        if (kept == NULL) {
            kept = malloc(sizeof(vu));
        }
        memcpy(kept, &vu, sizeof(vu));
    } else if (kept != NULL) {
        memcpy(&vu, kept, sizeof(vu));
#ifdef PORT_X360
        GsVu1_OrigemInvalida(); /* (BT3_VISTAS_UNICO: a memória voltou de outro lugar) */
#endif
    }
}

static unsigned sUnknown[2][128];
static unsigned sStatRuns, sStatInstr, sStatKicks;
static unsigned sProgSize;
static unsigned sHle; /* program calls served by shader versions this frame */
#ifdef PORT_X360
/* The Xbox 360's main thread watches the game thread (port/x360/src/f2/main360.cpp) and reports, when a frame stalls,
   how far the vertex unit got: instructions interpreted so far and the program running (its size). */
volatile unsigned gGsVu1Instr, gGsVu1Prog;
/* F5, etapa 6: o que a VU1 fez desde a última leitura do backend (gs_d3d.cpp, o log de 60 quadros), por família de
   shader: 0 vu0 (programas 0, 1, 2a, 2b, 7 e 8: lutadores, sombra deles, destroços e objetos do estágio), 1 vu4
   (programa 4, o estágio), 2 vu6 (programa 6, a sombra no chão), 3 nenhuma (programa não reconhecido pelo tamanho:
   sempre interpretado, e o tamanho vai para gGsVu1Desconhecido). Lotes: [0] servidos pelo caminho do shader (gravados
   na lista do quadro), [1] rodados no interpretador, [2] não executados (BT3_VU1 desligado ou quadro só refeito). */
unsigned gGsVu1Lotes[4][3];
unsigned gGsVu1Desconhecido[8][2]; /* tamanho, chamadas (os 8 primeiros tamanhos; o resto soma em gGsVu1Lotes[3]) */
unsigned gGsVu1InstrDesc;          /* instruções que o interpretador não conhece (também no output.txt) */
double gGsVu1Ms;                   /* tempo dentro de GsVu1_Call neste quadro, em ms (o backend lê e zera) */
double GsD3d_Ms(uint64_t tiques);  /* gs_d3d.cpp */
uint64_t GsD3d_Tique(void);
#endif
static struct { unsigned size, runs, instr, kicks; } sProg[16]; /* per loaded program, this frame */

static inline float clampf(float v) {
    uint32_t u;
    memcpy(&u, &v, 4);
    if ((u & 0x7F800000u) == 0x7F800000u) {
        u = (u & 0x80000000u) | 0x7F7FFFFFu;
        memcpy(&v, &u, 4);
    }
    return v;
}

/* ---------------------------------------------------------------------------------------------- VIF1 side */

void GsVu1_SetCycle(uint32_t cl, uint32_t wl) { vu.cl = cl; vu.wl = wl; }
void GsVu1_SetBase(uint32_t v) { vu.base = v & 0x3FF; }
void GsVu1_SetOffset(uint32_t v) { vu.ofst = v & 0x3FF; vu.dbf = 0; vu.tops = vu.base; }
void GsVu1_SetItop(uint32_t v) { vu.itops = v & 0x3FF; }
void GsVu1_SetMode(uint32_t v) { vu.mode = v & 3; }
void GsVu1_SetMask(uint32_t v) { vu.mask = v; }
void GsVu1_SetRow(const uint32_t *v) { memcpy(vu.row, v, 16); }
void GsVu1_SetCol(const uint32_t *v) { memcpy(vu.col, v, 16); }

void GsVu1_Program(uint32_t addr, const uint32_t *words, uint32_t count) {
    uint32_t i;
    /* which program is loaded: identified by its size in instructions (an upload at 0 starts a new one) */
    sProgSize = addr == 0 ? count / 2 : sProgSize + count / 2;
    for (i = 0; i < count; i++) {
        memcpy(&vu.micro[((addr * 8) + i * 4) & 0x3FFC], &words[i], 4);
    }
}

/* Words of data an UNPACK command with these parameters is followed by. */
uint32_t GsVu1_UnpackWords(uint32_t cmd, uint32_t num) {
    uint32_t vn = (cmd >> 2) & 3, vl = cmd & 3, n = num ? num : 256;
    uint32_t bits = vn == 3 && vl == 3 ? 16 : (32u >> vl) * (vn + 1);

    if (vu.wl > vu.cl && vu.wl != 0) {
        n = vu.cl * (n / vu.wl) + (n % vu.wl > vu.cl ? vu.cl : n % vu.wl);
    }
    return (n * bits + 31) / 32;
}

#ifdef PORT_BIG_ENDIAN
/* An element of 8 or 16 bits at byte b of an UNPACK's data. The data is 32-bit words of the host (decision 19), and
   the PS2 packs the narrow elements from the low end of each word: the element at byte b of the PS2's memory is in
   the word at b & ~3, (b & 3) * 8 bits up. */
static inline uint32_t unpack_elem(const uint8_t *data, uint32_t b, uint32_t bits) {
    uint32_t w;
    memcpy(&w, data + (b & ~3u), 4);
    return (w >> ((b & 3) * 8)) & (bits == 8 ? 0xFFu : 0xFFFFu);
}
#endif

#ifdef BT3_TESTE_VU1
/* (F5, etapa 8, estudo do Unpack) BT3_UNPACK_CONTA=1, só na build x86gv (headless.py --gpu --vu1; nem a x86 plana nem o 360
   têm): o que a cópia V4-32 põe na vu.mem e quanto disso se lê. Cada vetor copiado fica pendente até uma leitura do caminho
   do shader (as regiões que os hle_program* e os GsGpu_DrawVu* leem, CONTA_LE) ou até uma chamada que roda o interpretador,
   que conta a memória toda como lida (o limite de cima). Um pendente que outro Unpack sobrescreve não foi lido nunca. Conta
   também as origens (ponteiro, vetores) que se repetem no quadro. Uma linha "vu1 unpack:" por quadro (GsVu1_FrameEnd). */
static int sConta = -1;
static uint8_t sPend[1024];
static uint32_t sCt[6]; /* vetores V4-32, lidos, perdidos, chamadas V4-32, vetores de origem repetida, vetores dos outros caminhos */
static struct { const void *src; uint32_t n; } sVisto[16384];
static uint32_t sVistos;
static void conta_le(uint32_t q, uint32_t n) {
    for (; n != 0; n--, q++) {
        if (sPend[q & 0x3FF]) {
            sPend[q & 0x3FF] = 0;
            sCt[1]++;
        }
    }
}
static void conta_unpack(int v4, const void *src, uint32_t addr, uint32_t n) {
    uint32_t k, h;
    if (!v4) {
        sCt[5] += n;
        for (k = 0; k < n; k++) {
            if (sPend[(addr + k) & 0x3FF]) {
                sPend[(addr + k) & 0x3FF] = 0;
                sCt[2]++;
            }
        }
        return;
    }
    sCt[0] += n;
    sCt[3]++;
    for (k = 0; k < n; k++) {
        if (sPend[(addr + k) & 0x3FF]) {
            sCt[2]++;
        }
        sPend[(addr + k) & 0x3FF] = 1;
    }
    h = (uint32_t)((((uintptr_t)src >> 4) * 2654435761u) & 0xFFFFFFFFu) >> 18;
    while (sVisto[h].src != NULL && (sVisto[h].src != src || sVisto[h].n != n)) {
        h = (h + 1) & 16383;
    }
    if (sVisto[h].src != NULL) {
        sCt[4] += n;
    } else if (sVistos < 12000) {
        sVisto[h].src = src;
        sVisto[h].n = n;
        sVistos++;
    }
}
#define CONTA_LE(q, n) do { if (sConta > 0) { conta_le((uint32_t)(q), (uint32_t)(n)); } } while (0)
#else
#define CONTA_LE(q, n) ((void)0)
#endif

#ifdef PORT_X360
/* (F5, etapa 8, estudo do Unpack; só no 360, ligada por padrão desde 22/10) BT3_UNPACK_PRE=N: a cópia V4-32 pede antes, com dcbt, as linhas de
   128 bytes da origem inteira e mais D bytes depois dela (o começo do Unpack seguinte, que na cadeia vem logo atrás), para a
   memória atender várias faltas de uma vez em vez de uma por vez. N = 1 usa D = 1024; N >= 128 é o próprio D; sem a chave ou
   com 0, a cópia de sempre. Com a chave, o run_chain (gs_core.c) pede também as duas primeiras linhas da etiqueta seguinte
   antes de passar os dados da atual ao VIF (o CALL para a cadeia de um modelo cai longe). O dcbt é só um aviso: não falha
   nem muda o que se copia. No console, uns 9 mil Unpack por quadro de luta de uns 16 vetores cada (264 bytes, 2 ou 3
   linhas) a uns 440 ns cada: perto de uma falta de memória por chamada, que o dcbt de dentro do memcpy não esconde. */
void __dcbt(int offset, const void *base); /* o intrínseco do cl (o mesmo do ppcintrinsics.h), em linha */
static int sPre = -1;
int GsVu1_Pre(void) { /* a distância da pré-carga em bytes, 0 desligada */
    if (sPre < 0) {
        const char *e = getenv("BT3_UNPACK_PRE");
        /* (22/10) ligada por padrão com D = 1024: no console a cópia caiu de 439 para 360 ns; com 4096 subiu para 538 e
           a VU1 piorou 3,6 ms (a pré-carga longe tira do cache o que a VU1 usa). BT3_UNPACK_PRE=0 desliga */
        sPre = e == NULL ? 1024 : atoi(e) <= 0 ? 0 : atoi(e) < 128 ? 1024 : atoi(e);
    }
    return sPre;
}
#endif

#ifdef BT3_GS_ESPERAS
/* (F5, etapa 8, gravação) o tempo do Unpack por família (gs_internal.h), e por caminho: o corpo diz qual tomou em
   sUnpVia (0 a cópia V4-32, 1 o laço rápido, 2 o geral), com a mesma leitura do relógio */
static void vu1_unpack(uint32_t cmd, uint32_t num, uint32_t imm, const uint32_t *data);
static int sUnpVia;
void GsVu1_Unpack(uint32_t cmd, uint32_t num, uint32_t imm, const uint32_t *data) {
    uint64_t t;
    GS_FAM_INI(t);
    sUnpVia = 2;
#if defined(PORT_BIG_ENDIAN) || defined(BT3_TESTE_VU1)
    GS_CORTES_ENTRA(COR_UNPACK);
#endif
    vu1_unpack(cmd, num, imm, data);
#if defined(PORT_BIG_ENDIAN) || defined(BT3_TESTE_VU1)
    GS_CORTES_SAI();
#endif
    if (gGsFam) {
        uint64_t d = GS_FAM_TIQUE() - t;
        gGsFamTiques[GS_FAM_UNPACK] += d;
        gGsFamVezes[GS_FAM_UNPACK]++;
        gGsFamTiques[GS_FAM_UNP_COPIA + sUnpVia] += d;
        gGsFamVezes[GS_FAM_UNP_COPIA + sUnpVia]++;
        gGsFamUnpVet[sUnpVia] += num ? num : 256;
    }
}
static void vu1_unpack(uint32_t cmd, uint32_t num, uint32_t imm, const uint32_t *data) {
#else
void GsVu1_Unpack(uint32_t cmd, uint32_t num, uint32_t imm, const uint32_t *data) {
#endif
    uint32_t vn = (cmd >> 2) & 3, vl = cmd & 3, masked = (cmd >> 4) & 1, usn = (imm >> 14) & 1;
    uint32_t addr = (imm & 0x3FF) + ((imm >> 15) & 1 ? vu.tops : 0), n = num ? num : 256;
    uint32_t cl = vu.cl ? vu.cl : 1, wl = vu.wl ? vu.wl : 1, cyc = 0, bitpos = 0, k, c;
    const uint8_t *src = (const uint8_t *)data;

#ifdef BT3_TESTE_VU1
    if (sConta < 0) {
        sConta = getenv("BT3_UNPACK_CONTA") != NULL && atoi(getenv("BT3_UNPACK_CONTA")) != 0;
    }
    if (sConta > 0) {
        conta_unpack(!masked && vu.mode == 0 && cl == wl && vn == 3 && vl == 0, data, addr, n);
    }
#endif
    /* The usual case by far (every vertex of every model): no mask, no row arithmetic, consecutive vectors. The
       same result as the general loop below, one tight loop per format. */
    if (!masked && vu.mode == 0 && cl == wl && !(vn == 3 && vl == 3) && vn != 0 && vl != 3) {
        uint32_t comps = vn + 1;
        if (vn == 3 && vl == 0) { /* four words per vector, which is all the game's models and effects send: a copy */
#ifdef BT3_GS_ESPERAS
            sUnpVia = 0;
#endif
#ifdef PORT_X360
            if (sPre < 0) {
                GsVu1_Pre();
            }
            if (sPre > 0) {
                uint32_t o, fim = n * 16 + (uint32_t)sPre + (uint32_t)((uintptr_t)src & 127);
                const uint8_t *linha = (const uint8_t *)((uintptr_t)src & ~(uintptr_t)127);
                for (o = 0; o < fim; o += 128) {
                    __dcbt((int)o, linha);
                }
            }
#endif
            for (k = 0; k < n; k++) {
                uint32_t at = (addr + k) & 0x3FF, run = 0x400 - at;
                if (run > n - k) {
                    run = n - k;
                }
                memcpy(&vu.mem[at * 16], src + k * 16, run * 16);
                k += run - 1;
            }
#ifdef PORT_X360
            ORIG_UNPACK(addr, n, src, 1);
#endif
            return;
        }
#ifdef BT3_GS_ESPERAS
        sUnpVia = 1;
#endif
        for (k = 0; k < n; k++) {
            uint32_t out[4] = {0, 0, 0, 0};
            if (vl == 0) {
                for (c = 0; c < comps; c++) {
                    memcpy(&out[c], src + c * 4, 4);
                }
                src += comps * 4;
            } else if (vl == 1) {
                for (c = 0; c < comps; c++) {
#ifdef PORT_BIG_ENDIAN
                    uint16_t w = (uint16_t)unpack_elem((const uint8_t *)data, (uint32_t)(src - (const uint8_t *)data) + c * 2, 16);
#else
                    uint16_t w;
                    memcpy(&w, src + c * 2, 2);
#endif
                    out[c] = usn ? (uint32_t)w : (uint32_t)(int32_t)(int16_t)w;
                }
                src += comps * 2;
            } else {
                for (c = 0; c < comps; c++) {
#ifdef PORT_BIG_ENDIAN
                    uint8_t b = (uint8_t)unpack_elem((const uint8_t *)data, (uint32_t)(src - (const uint8_t *)data) + c, 8);
                    out[c] = usn ? (uint32_t)b : (uint32_t)(int32_t)(int8_t)b;
#else
                    out[c] = usn ? (uint32_t)src[c] : (uint32_t)(int32_t)(int8_t)src[c];
#endif
                }
                src += comps;
            }
            memcpy(&vu.mem[((addr + k) & 0x3FF) * 16], out, 16);
        }
#ifdef PORT_X360
        ORIG_UNPACK(addr, n, src, 0);
#endif
        return;
    }
    for (k = 0; k < n; k++) {
        uint32_t v[4] = {0, 0, 0, 0}, out[4];
        int have = !(wl > cl && cyc >= cl); /* filling write: vectors beyond CL come from the registers only */

        if (have) {
            if (vn == 3 && vl == 3) {
#ifdef PORT_BIG_ENDIAN
                uint32_t w = unpack_elem(src, bitpos / 8, 16);
#else
                uint32_t w = src[bitpos / 8] | src[bitpos / 8 + 1] << 8;
#endif
                v[0] = (w & 31) << 3; v[1] = ((w >> 5) & 31) << 3; v[2] = ((w >> 10) & 31) << 3; v[3] = ((w >> 15) & 1) << 7;
                bitpos += 16;
            } else {
                uint32_t size = 32u >> vl;
                for (c = 0; c <= vn; c++) {
                    uint32_t w = 0;
#ifdef PORT_BIG_ENDIAN
                    if (size < 32) {
                        w = unpack_elem(src, bitpos / 8, size);
                    } else {
                        memcpy(&w, &src[bitpos / 8], 4);
                    }
#else
                    memcpy(&w, &src[bitpos / 8], size / 8);
#endif
                    if (!usn && size == 16) { w = (uint32_t)(int32_t)(int16_t)w; }
                    if (!usn && size == 8) { w = (uint32_t)(int32_t)(int8_t)w; }
                    v[c] = w;
                    bitpos += size;
                }
                if (vn == 0) {
                    v[1] = v[2] = v[3] = v[0];
                }
            }
        }
        for (c = 0; c < 4; c++) {
            uint32_t m = masked ? (vu.mask >> (2 * ((cyc > 3 ? 3 : cyc) * 4 + c))) & 3 : 0;
            if (m == 0) {
                out[c] = v[c];
                if (vu.mode == 1) {
                    out[c] = v[c] + vu.row[c];
                } else if (vu.mode == 2) {
                    vu.row[c] += v[c];
                    out[c] = vu.row[c];
                }
            } else if (m == 1) {
                out[c] = vu.row[c];
            } else if (m == 2) {
                out[c] = vu.col[cyc > 3 ? 3 : cyc];
            } else {
                memcpy(&out[c], &vu.mem[((addr & 0x3FF) * 16) + c * 4], 4);
            }
        }
        memcpy(&vu.mem[(addr & 0x3FF) * 16], out, 16);
#ifdef PORT_X360
        ORIG_APAGA(addr);
#endif
        addr++;
        if (++cyc == (wl > cl ? wl : wl)) {
            if (cl > wl) {
                addr += cl - wl;
            }
            cyc = 0;
        }
    }
}

/* ---------------------------------------------------------------------------------------------- interpreter */

static void kick(uint32_t addr) {
    uint8_t buf[0x4000];
    uint32_t a = (addr & 0x3FF) * 16, len = 0;

    sStatKicks++;
    /* the packet may wrap around the end of VU memory; hand the GIF interpreter one tag at a time until EOP */
    for (;;) {
        uint64_t lo, hi;
        uint32_t nloop, flg, nreg, qw;
        memcpy(&lo, &vu.mem[a & 0x3FFF], 8);
        memcpy(&hi, &vu.mem[(a + 8) & 0x3FFF], 8);
        lo = PS2_PKT64(lo); /* VU memory is 32-bit words: a 64-bit field is two of them, the low one first */
        hi = PS2_PKT64(hi);
        nloop = lo & 0x7FFF;
        flg = (lo >> 58) & 3;
        nreg = (lo >> 60) & 15;
        if (nreg == 0) { nreg = 16; }
        qw = 1 + (flg == 0 ? nloop * nreg : flg == 1 ? (nloop * nreg + 1) / 2 : nloop);
        if (len + qw * 16 > sizeof(buf)) {
            break;
        }
        for (; qw != 0; qw--, a += 16, len += 16) {
            memcpy(&buf[len], &vu.mem[a & 0x3FFF], 16);
        }
        if ((lo >> 15) & 1) {
            break;
        }
    }
    Gs_Gif(buf, len / 16);
}

#define DEST(n) ((dest >> (3 - (n))) & 1) /* field order in the instruction: x y z w */

/* Runs the program at instruction `start` until its end (E bit). */
static void run(uint32_t start) {
    int ending = 0, branch = 0;
    uint32_t target = 0, guard;

    unsigned slot, before = sStatInstr, kbefore = sStatKicks;

    vu.pc = start & 0x7FF;
    sStatRuns++;
#ifdef PORT_X360
    GsVu1_OrigemInvalida(); /* (BT3_VISTAS_UNICO: o programa escreve na vu.mem sem dizer onde) */
#endif
    for (slot = 0; slot < 15 && sProg[slot].size != 0 && sProg[slot].size != sProgSize; slot++) {
    }
    sProg[slot].size = sProgSize;
    sProg[slot].runs++;
    for (guard = 0; guard < 4000000; guard++) {
        uint32_t lo, hi, dest, ft, fs, fd, op, bc, c;
        Reg res, *wr = NULL;
        uint32_t wmask = 0;
        int wacc = 0, lower = 1;
        uint32_t next = (vu.pc + 1) & 0x7FF;

        memcpy(&lo, &vu.micro[vu.pc * 8], 4);
        memcpy(&hi, &vu.micro[vu.pc * 8 + 4], 4);
        vu.cycle++;
        sStatInstr++;
#ifdef PORT_X360
        gGsVu1Instr++;
#endif
        if (vu.qReady != 0 && vu.cycle >= vu.qReady) {
            vu.q = vu.qPending;
            vu.qReady = 0;
        }
        while (vu.clipCount != 0 && vu.clipQueue[vu.clipHead].cycle <= vu.cycle) {
            vu.clip = vu.clipQueue[vu.clipHead].value;
            vu.clipHead = (vu.clipHead + 1) & 7;
            vu.clipCount--;
        }
        dest = (hi >> 21) & 15;
        ft = (hi >> 16) & 31;
        fs = (hi >> 11) & 31;
        fd = (hi >> 6) & 31;
        op = hi & 0x3F;
        bc = hi & 3;
        if (hi & 0x80000000u) { /* I bit: the lower word is a float for the I register */
            memcpy(&vu.i, &lo, 4);
            lower = 0;
        }
        /* ---- upper instruction: result into `res`, committed after the lower one has read its operands ---- */
#define A(c) vu.vf[fs].f[c]
#define B(c) vu.vf[ft].f[c]
#define BC vu.vf[ft].f[bc]
#define EACH for (c = 0; c < 4; c++) if (DEST(c))
#define TO_FD wr = &vu.vf[fd]; wmask = dest
#define TO_ACC wacc = 1; wmask = dest
        if (hi == 0x000002FFu) {
            goto upper_done; /* NOP: three quarters of the programs' upper instructions */
        }
        res = op >= 0x3C ? vu.acc : vu.vf[fd];
        if (op < 0x3C) {
            switch (op) {
            case 0x00: case 0x01: case 0x02: case 0x03: EACH res.f[c] = clampf(A(c) + BC); TO_FD; break;
            case 0x04: case 0x05: case 0x06: case 0x07: EACH res.f[c] = clampf(A(c) - BC); TO_FD; break;
            case 0x08: case 0x09: case 0x0A: case 0x0B: EACH res.f[c] = clampf(vu.acc.f[c] + A(c) * BC); TO_FD; break;
            case 0x0C: case 0x0D: case 0x0E: case 0x0F: EACH res.f[c] = clampf(vu.acc.f[c] - A(c) * BC); TO_FD; break;
            case 0x10: case 0x11: case 0x12: case 0x13: EACH res.f[c] = A(c) > BC ? A(c) : BC; TO_FD; break;
            case 0x14: case 0x15: case 0x16: case 0x17: EACH res.f[c] = A(c) < BC ? A(c) : BC; TO_FD; break;
            case 0x18: case 0x19: case 0x1A: case 0x1B: EACH res.f[c] = clampf(A(c) * BC); TO_FD; break;
            case 0x1C: EACH res.f[c] = clampf(A(c) * vu.q); TO_FD; break;
            case 0x1D: EACH res.f[c] = A(c) > vu.i ? A(c) : vu.i; TO_FD; break;
            case 0x1E: EACH res.f[c] = clampf(A(c) * vu.i); TO_FD; break;
            case 0x1F: EACH res.f[c] = A(c) < vu.i ? A(c) : vu.i; TO_FD; break;
            case 0x20: EACH res.f[c] = clampf(A(c) + vu.q); TO_FD; break;
            case 0x21: EACH res.f[c] = clampf(vu.acc.f[c] + A(c) * vu.q); TO_FD; break;
            case 0x22: EACH res.f[c] = clampf(A(c) + vu.i); TO_FD; break;
            case 0x23: EACH res.f[c] = clampf(vu.acc.f[c] + A(c) * vu.i); TO_FD; break;
            case 0x24: EACH res.f[c] = clampf(A(c) - vu.q); TO_FD; break;
            case 0x25: EACH res.f[c] = clampf(vu.acc.f[c] - A(c) * vu.q); TO_FD; break;
            case 0x26: EACH res.f[c] = clampf(A(c) - vu.i); TO_FD; break;
            case 0x27: EACH res.f[c] = clampf(vu.acc.f[c] - A(c) * vu.i); TO_FD; break;
            case 0x28: EACH res.f[c] = clampf(A(c) + B(c)); TO_FD; break;
            case 0x29: EACH res.f[c] = clampf(vu.acc.f[c] + A(c) * B(c)); TO_FD; break;
            case 0x2A: EACH res.f[c] = clampf(A(c) * B(c)); TO_FD; break;
            case 0x2B: EACH res.f[c] = A(c) > B(c) ? A(c) : B(c); TO_FD; break;
            case 0x2C: EACH res.f[c] = clampf(A(c) - B(c)); TO_FD; break;
            case 0x2D: EACH res.f[c] = clampf(vu.acc.f[c] - A(c) * B(c)); TO_FD; break;
            case 0x2E: /* OPMSUB: cross product, second half */
                res.f[0] = clampf(vu.acc.f[0] - A(1) * B(2)); res.f[1] = clampf(vu.acc.f[1] - A(2) * B(0));
                res.f[2] = clampf(vu.acc.f[2] - A(0) * B(1)); wr = &vu.vf[fd]; wmask = 0xE; break;
            case 0x2F: EACH res.f[c] = A(c) < B(c) ? A(c) : B(c); TO_FD; break;
            default: sUnknown[0][op]++; break;
            }
        } else {
            uint32_t sp = (fd << 2) | bc;
            switch (sp) {
            case 0x00: case 0x01: case 0x02: case 0x03: EACH res.f[c] = clampf(A(c) + BC); TO_ACC; break;
            case 0x04: case 0x05: case 0x06: case 0x07: EACH res.f[c] = clampf(A(c) - BC); TO_ACC; break;
            case 0x08: case 0x09: case 0x0A: case 0x0B: EACH res.f[c] = clampf(vu.acc.f[c] + A(c) * BC); TO_ACC; break;
            case 0x0C: case 0x0D: case 0x0E: case 0x0F: EACH res.f[c] = clampf(vu.acc.f[c] - A(c) * BC); TO_ACC; break;
            case 0x10: res = vu.vf[ft]; EACH res.f[c] = (float)vu.vf[fs].i[c]; wr = &vu.vf[ft]; wmask = dest; break;
            case 0x11: res = vu.vf[ft]; EACH res.f[c] = (float)vu.vf[fs].i[c] * (1.0f / 16.0f); wr = &vu.vf[ft]; wmask = dest; break;
            case 0x12: res = vu.vf[ft]; EACH res.f[c] = (float)vu.vf[fs].i[c] * (1.0f / 4096.0f); wr = &vu.vf[ft]; wmask = dest; break;
            case 0x13: res = vu.vf[ft]; EACH res.f[c] = (float)vu.vf[fs].i[c] * (1.0f / 32768.0f); wr = &vu.vf[ft]; wmask = dest; break;
            case 0x14: case 0x15: case 0x16: case 0x17: {
                static const float k[4] = {1.0f, 16.0f, 4096.0f, 32768.0f};
                res = vu.vf[ft];
                EACH {
                    double v = (double)A(c) * k[sp - 0x14];
                    res.i[c] = v >= 2147483647.0 ? 0x7FFFFFFF : v <= -2147483648.0 ? (int32_t)0x80000000u : (int32_t)v;
                }
                wr = &vu.vf[ft]; wmask = dest; break;
            }
            case 0x18: case 0x19: case 0x1A: case 0x1B: EACH res.f[c] = clampf(A(c) * BC); TO_ACC; break;
            case 0x1C: EACH res.f[c] = clampf(A(c) * vu.q); TO_ACC; break;
            case 0x1D: res = vu.vf[ft]; EACH res.u[c] = vu.vf[fs].u[c] & 0x7FFFFFFFu; wr = &vu.vf[ft]; wmask = dest; break;
            case 0x1E: EACH res.f[c] = clampf(A(c) * vu.i); TO_ACC; break;
            case 0x1F: { /* CLIP: fs.xyz against +/-|ft.w| */
                float w = fabsf(B(3));
                uint32_t f = (A(0) > w) | (A(0) < -w) << 1 | (A(1) > w) << 2 | (A(1) < -w) << 3 | (A(2) > w) << 4 | (A(2) < -w) << 5;
                int slot = (vu.clipHead + vu.clipCount) & 7;
                vu.clipLatest = ((vu.clipLatest << 6) | f) & 0xFFFFFF;
                vu.clipQueue[slot].cycle = vu.cycle + 4;
                vu.clipQueue[slot].value = vu.clipLatest;
                if (vu.clipCount < 8) { vu.clipCount++; }
                break;
            }
            case 0x20: EACH res.f[c] = clampf(A(c) + vu.q); TO_ACC; break;
            case 0x21: EACH res.f[c] = clampf(vu.acc.f[c] + A(c) * vu.q); TO_ACC; break;
            case 0x22: EACH res.f[c] = clampf(A(c) + vu.i); TO_ACC; break;
            case 0x23: EACH res.f[c] = clampf(vu.acc.f[c] + A(c) * vu.i); TO_ACC; break;
            case 0x24: EACH res.f[c] = clampf(A(c) - vu.q); TO_ACC; break;
            case 0x26: EACH res.f[c] = clampf(A(c) - vu.i); TO_ACC; break;
            case 0x28: EACH res.f[c] = clampf(A(c) + B(c)); TO_ACC; break;
            case 0x29: EACH res.f[c] = clampf(vu.acc.f[c] + A(c) * B(c)); TO_ACC; break;
            case 0x2A: EACH res.f[c] = clampf(A(c) * B(c)); TO_ACC; break;
            case 0x2C: EACH res.f[c] = clampf(A(c) - B(c)); TO_ACC; break;
            case 0x2D: EACH res.f[c] = clampf(vu.acc.f[c] - A(c) * B(c)); TO_ACC; break;
            case 0x2E: /* OPMULA: cross product, first half */
                res.f[0] = clampf(A(1) * B(2)); res.f[1] = clampf(A(2) * B(0)); res.f[2] = clampf(A(0) * B(1)); wacc = 1; wmask = 0xE; break;
            case 0x2F: break; /* NOP */
            default: sUnknown[0][64 + (sp & 63)]++; break;
            }
        }
upper_done:
        /* ---- lower instruction ---- */
        if (lower && lo != 0x8000033Cu) { /* 0x8000033C: the lower NOP (move vf0, vf0) */
            uint32_t lop = lo >> 25, it = (lo >> 16) & 31, is = (lo >> 11) & 31, id = (lo >> 6) & 31, ld = (lo >> 21) & 15;
            int32_t imm11 = (int32_t)(lo << 21) >> 21;
            uint32_t imm15 = ((lo >> 10) & 0x7800) | (lo & 0x7FF);
#define LDEST(n) ((ld >> (3 - (n))) & 1)
#define MEM(a) (&vu.mem[((uint32_t)(a) & 0x3FF) * 16])
#define SETVI(r, v) do { if ((r) & 15) { vu.vi[(r) & 15] = (uint16_t)(v); } } while (0)
            switch (lop) {
            case 0x00: { Reg m; memcpy(&m, MEM((int32_t)vu.vi[is & 15] + imm11), 16); for (c = 0; c < 4; c++) if (LDEST(c) && it) vu.vf[it].u[c] = m.u[c]; break; }
            case 0x01: { uint8_t *m = MEM((int32_t)vu.vi[it & 15] + imm11); for (c = 0; c < 4; c++) if (LDEST(c)) memcpy(m + c * 4, &vu.vf[is].u[c], 4); break; }
            case 0x04: { uint8_t *m = MEM((int32_t)vu.vi[is & 15] + imm11); for (c = 0; c < 4; c++) if (LDEST(c)) { uint32_t w; memcpy(&w, m + c * 4, 4); SETVI(it, w); } break; }
            case 0x05: { uint8_t *m = MEM((int32_t)vu.vi[is & 15] + imm11); for (c = 0; c < 4; c++) if (LDEST(c)) { uint32_t w = vu.vi[it & 15]; memcpy(m + c * 4, &w, 4); } break; }
            case 0x08: SETVI(it, vu.vi[is & 15] + imm15); break;
            case 0x09: SETVI(it, vu.vi[is & 15] - imm15); break;
            case 0x10: SETVI(1, (vu.clip & 0xFFFFFF) == (lo & 0xFFFFFF)); break;
            case 0x11: vu.clip = vu.clipLatest = lo & 0xFFFFFF; vu.clipCount = 0; break;
            case 0x12: SETVI(1, (vu.clip & lo & 0xFFFFFF) != 0); break;
            case 0x13: SETVI(1, ((vu.clip | lo) & 0xFFFFFF) == 0xFFFFFF); break;
            case 0x1C: SETVI(it, vu.clip & 0xFFF); break;
            case 0x20: branch = 2; target = (vu.pc + 1 + (uint32_t)imm11) & 0x7FF; break;
            case 0x21: SETVI(it, (vu.pc + 2) & 0x7FF); branch = 2; target = (vu.pc + 1 + (uint32_t)imm11) & 0x7FF; break;
            case 0x24: branch = 2; target = vu.vi[is & 15] & 0x7FF; break; /* JR: the register holds an instruction number */
            case 0x25: { uint32_t t = vu.vi[is & 15] & 0x7FF; SETVI(it, (vu.pc + 2) & 0x7FF); branch = 2; target = t; break; }
            case 0x28: if (vu.vi[it & 15] == vu.vi[is & 15]) { branch = 2; target = (vu.pc + 1 + (uint32_t)imm11) & 0x7FF; } break;
            case 0x29: if (vu.vi[it & 15] != vu.vi[is & 15]) { branch = 2; target = (vu.pc + 1 + (uint32_t)imm11) & 0x7FF; } break;
            case 0x2C: if ((int16_t)vu.vi[is & 15] < 0) { branch = 2; target = (vu.pc + 1 + (uint32_t)imm11) & 0x7FF; } break;
            case 0x2D: if ((int16_t)vu.vi[is & 15] > 0) { branch = 2; target = (vu.pc + 1 + (uint32_t)imm11) & 0x7FF; } break;
            case 0x2E: if ((int16_t)vu.vi[is & 15] <= 0) { branch = 2; target = (vu.pc + 1 + (uint32_t)imm11) & 0x7FF; } break;
            case 0x2F: if ((int16_t)vu.vi[is & 15] >= 0) { branch = 2; target = (vu.pc + 1 + (uint32_t)imm11) & 0x7FF; } break;
            case 0x40: {
                uint32_t f = lo & 0x3F;
                if (f < 0x3C) {
                    switch (f) {
                    case 0x30: SETVI(id, vu.vi[is & 15] + vu.vi[it & 15]); break;
                    case 0x31: SETVI(id, vu.vi[is & 15] - vu.vi[it & 15]); break;
                    case 0x32: SETVI(it, vu.vi[is & 15] + (uint32_t)((int32_t)(lo << 21) >> 27)); break;
                    case 0x34: SETVI(id, vu.vi[is & 15] & vu.vi[it & 15]); break;
                    case 0x35: SETVI(id, vu.vi[is & 15] | vu.vi[it & 15]); break;
                    default: sUnknown[1][f]++; break;
                    }
                } else {
                    uint32_t sp = (id << 2) | (lo & 3), fsf = (lo >> 21) & 3, ftf = (lo >> 23) & 3;
                    switch (sp) {
                    case 0x30: if (it) { for (c = 0; c < 4; c++) if (LDEST(c)) vu.vf[it].u[c] = vu.vf[is].u[c]; } break; /* MOVE */
                    case 0x31: if (it) { Reg s = vu.vf[is]; if (LDEST(0)) vu.vf[it].u[0] = s.u[1]; if (LDEST(1)) vu.vf[it].u[1] = s.u[2];
                                         if (LDEST(2)) vu.vf[it].u[2] = s.u[3]; if (LDEST(3)) vu.vf[it].u[3] = s.u[0]; } break; /* MR32 */
                    case 0x34: { Reg m; memcpy(&m, MEM(vu.vi[is & 15]), 16); if (it) { for (c = 0; c < 4; c++) if (LDEST(c)) vu.vf[it].u[c] = m.u[c]; }
                                 SETVI(is, vu.vi[is & 15] + 1); break; } /* LQI */
                    case 0x35: { uint8_t *m = MEM(vu.vi[it & 15]); for (c = 0; c < 4; c++) if (LDEST(c)) memcpy(m + c * 4, &vu.vf[is].u[c], 4);
                                 SETVI(it, vu.vi[it & 15] + 1); break; } /* SQI */
                    case 0x36: { Reg m; SETVI(is, vu.vi[is & 15] - 1); memcpy(&m, MEM(vu.vi[is & 15]), 16);
                                 if (it) { for (c = 0; c < 4; c++) if (LDEST(c)) vu.vf[it].u[c] = m.u[c]; } break; } /* LQD */
                    case 0x37: { uint8_t *m; SETVI(it, vu.vi[it & 15] - 1); m = MEM(vu.vi[it & 15]);
                                 for (c = 0; c < 4; c++) if (LDEST(c)) memcpy(m + c * 4, &vu.vf[is].u[c], 4); break; } /* SQD */
                    case 0x38: { float d = vu.vf[it].f[ftf], n = vu.vf[is].f[fsf]; /* DIV */
                                 vu.qPending = d != 0.0f ? clampf(n / d) : ((n < 0.0f) != (d < 0.0f) || (n < 0.0f && d == 0.0f) ? -3.4028235e38f : 3.4028235e38f);
                                 vu.qReady = vu.cycle + 7; break; }
                    case 0x39: vu.qPending = sqrtf(fabsf(vu.vf[it].f[ftf])); vu.qReady = vu.cycle + 7; break;
                    case 0x3A: { float d = sqrtf(fabsf(vu.vf[it].f[ftf])); vu.qPending = d != 0.0f ? clampf(vu.vf[is].f[fsf] / d) : 3.4028235e38f;
                                 vu.qReady = vu.cycle + 13; break; }
                    case 0x3B: if (vu.qReady != 0) { vu.q = vu.qPending; vu.qReady = 0; } break; /* WAITQ */
                    case 0x3C: SETVI(it, vu.vf[is].u[fsf]); break;                                /* MTIR */
                    case 0x3D: if (it) { for (c = 0; c < 4; c++) if (LDEST(c)) vu.vf[it].i[c] = (int16_t)vu.vi[is & 15]; } break; /* MFIR */
                    case 0x3E: { uint8_t *m = MEM(vu.vi[is & 15]); for (c = 0; c < 4; c++) if (LDEST(c)) { uint32_t w; memcpy(&w, m + c * 4, 4); SETVI(it, w); } break; } /* ILWR */
                    case 0x3F: { uint8_t *m = MEM(vu.vi[is & 15]); for (c = 0; c < 4; c++) if (LDEST(c)) { uint32_t w = vu.vi[it & 15]; memcpy(m + c * 4, &w, 4); } break; } /* ISWR */
                    case 0x64: if (it) { for (c = 0; c < 4; c++) if (LDEST(c)) vu.vf[it].f[c] = vu.p; } break; /* MFP */
                    case 0x68: SETVI(it, vu.top); break;   /* XTOP */
                    case 0x69: SETVI(it, vu.itop); break;  /* XITOP */
                    case 0x6C: kick(vu.vi[is & 15]); break; /* XGKICK */
                    case 0x7B: break;                       /* WAITP */
                    default: sUnknown[1][64 + (sp & 63)]++; break;
                    }
                }
                break;
            }
            default:
                sUnknown[1][lop & 63]++;
                break;
            }
        }
        /* ---- commit the upper instruction's result ---- */
        if (wr != NULL && wr != &vu.vf[0]) {
            for (c = 0; c < 4; c++) if ((wmask >> (3 - c)) & 1) wr->u[c] = res.u[c];
        } else if (wacc) {
            for (c = 0; c < 4; c++) if ((wmask >> (3 - c)) & 1) vu.acc.u[c] = res.u[c];
        }
        vu.vf[0].f[0] = vu.vf[0].f[1] = vu.vf[0].f[2] = 0.0f;
        vu.vf[0].f[3] = 1.0f;
        /* ---- next instruction: branches take effect after one more instruction; so does the end ---- */
        if (ending) {
            vu.pc = next;
            sProg[slot].instr += sStatInstr - before;
            sProg[slot].kicks += sStatKicks - kbefore;
            return;
        }
        if (hi & 0x40000000u) {
            ending = 1;
        }
        if (branch == 1) {
            vu.pc = target;
            branch = 0;
        } else {
            if (branch == 2) {
                branch = 1;
            }
            vu.pc = next;
        }
    }
    {
        static int reported;
        if (!reported++) {
            uint32_t k, lo2, hi2;
            { FILE *fp = fopen("port/build/vu1_micro.bin", "wb"); if (fp) { fwrite(vu.micro, 1, sizeof(vu.micro), fp); fclose(fp); }
              fp = fopen("port/build/vu1_mem.bin", "wb"); if (fp) { fwrite(vu.mem, 1, sizeof(vu.mem), fp); fclose(fp); } }
            fprintf(stderr, "vu1: program at %u did not end; pc %u, vi:", start, vu.pc);
            for (k = 0; k < 16; k++) { fprintf(stderr, " %04x", vu.vi[k]); }
            fprintf(stderr, "\n  top %u tops %u base %u ofst %u itop %u; code around pc:\n", vu.top, vu.tops, vu.base, vu.ofst, vu.itop);
            for (k = (vu.pc > 24 ? vu.pc - 24 : 0); k < vu.pc + 12; k++) {
                memcpy(&lo2, &vu.micro[(k & 0x7FF) * 8], 4);
                memcpy(&hi2, &vu.micro[(k & 0x7FF) * 8 + 4], 4);
                fprintf(stderr, "  %4u: %08x %08x\n", k, hi2, lo2);
            }
        }
    }
}

/* ---------------------------------------------------------------------------------------------- shader versions */

/* Program 0 (the fighters' models; 127 instructions uploaded) without the interpreter: the batch at TOP is two
   GIF headers and one strip; both layers go to the GPU back end with the constants, which does the vertex work in
   shaders/vu0.vert. Layout of the batch (verified on dumps): +0 GIF tag "one A+D register", +1 TEX0_1 of the
   texture layer, +2 TEX0_2 of the toon layer, +3 / +4 the primitive tags of the two layers (NLOOP = vertices,
   PRIM in the tag), +5 the vertices, three quadwords each. */
static int hle_program0(void) {
    uint8_t pkt[32];
    uint64_t tag[2];
    uint32_t top = vu.top & 0x3FF, count;
    int layer;

    memcpy(tag, &vu.mem[(top + 3) * 16], 16);
    count = (uint32_t)(PS2_PKT64(tag[0]) & 0x7FFF);
    if (count < 3 || top + 5 + count * 3 > 1024) {
        return 0;
    }
    CONTA_LE(top, 5 + count * 3);
    CONTA_LE(0, 24);
    for (layer = 0; layer < 2; layer++) {
        memcpy(pkt, &vu.mem[top * 16], 16);
        memcpy(pkt + 16, &vu.mem[(top + 1 + (uint32_t)layer) * 16], 16);
        Gs_Gif(pkt, 2); /* the layer's TEX0 */
        memcpy(tag, &vu.mem[(top + 3 + (uint32_t)layer) * 16], 16);
        Gs_RegWrite(0, (PS2_PKT64(tag[0]) >> 47) & 0x7FF); /* PRIM from the tag */
        GsGpu_DrawVu0(layer, (int)((PS2_PKT64(tag[0]) >> 56) & 1), (const float *)&vu.mem[(top + 5) * 16], count, (const float *)vu.mem);
    }
    sStatKicks++;
    return 1;
}

/* Program 1 (124 instructions): a second pass over some fighters' parts. The batch is program 0's. Layer 0 is
   program 0's layer 0 (model texture, colour from constant 22); layer 1 takes its texture from constant 26 and
   its coordinates from the normal in a camera-aligned frame (vu0.vert layer 5). A batch whose first normal has
   0 in the low 16 bits of its 4th word is not drawn. */
static int hle_program1(void) {
    uint8_t pkt[32];
    uint64_t tag[2];
    uint32_t top = vu.top & 0x3FF, count, mark;
    int layer;

    memcpy(tag, &vu.mem[(top + 3) * 16], 16);
    count = (uint32_t)(PS2_PKT64(tag[0]) & 0x7FFF);
    if (count < 3 || top + 5 + count * 3 > 1024) {
        return 0;
    }
    memcpy(&mark, &vu.mem[(top + 6) * 16 + 12], 4);
    CONTA_LE(top + 3, 1);
    CONTA_LE(top + 6, 1);
    if ((mark & 0xFFFF) == 0) {
        return 1;
    }
    CONTA_LE(top, 5 + count * 3);
    CONTA_LE(0, 24);
    CONTA_LE(26, 1);
    for (layer = 0; layer < 2; layer++) {
        memcpy(pkt, &vu.mem[top * 16], 16);
        memcpy(pkt + 16, layer == 0 ? &vu.mem[(top + 1) * 16] : &vu.mem[26 * 16], 16);
        Gs_Gif(pkt, 2); /* the layer's TEX0 */
        memcpy(tag, &vu.mem[(top + 3 + (uint32_t)layer) * 16], 16);
        Gs_RegWrite(0, (PS2_PKT64(tag[0]) >> 47) & 0x7FF); /* PRIM from the tag */
        GsGpu_DrawVu0(layer == 0 ? 0 : 5, (int)((PS2_PKT64(tag[0]) >> 56) & 1), (const float *)&vu.mem[(top + 5) * 16], count, (const float *)vu.mem);
    }
    sStatKicks++;
    return 1;
}

/* Program 4 (the stage; 399 instructions uploaded). After MSCALF 0 the first MSCNT only takes a one-quadword
   object header; every later MSCNT is a batch: +0 GIF tag "one A+D register" with EOP, +1 its data (the texture),
   +2 the primitive tag (NLOOP = vertices, PRIM in the tag, registers ST, RGBAQ, XYZ2), +3 the vertices, three
   quadwords each (position, colour as floats, texture coordinates). One batch is one strip. */
static int sP4Batches; /* MSCNTs since the last MSCALF */
#ifdef PORT_X360
static int sCcVu1On; /* (BT3_CENARIO_CADEIA) o BT3_VU1 que o vu1_call leu */
#endif

static int hle_program4(void) {
    uint64_t tag[2];
    uint32_t top = vu.top & 0x3FF, count;

    memcpy(tag, &vu.mem[(top + 2) * 16], 16);
    count = (uint32_t)(PS2_PKT64(tag[0]) & 0x7FFF);
    if (count < 3 || top + 3 + count * 3 > 1024) {
        return 0;
    }
    CONTA_LE(top, 3 + count * 3);
    CONTA_LE(0, 4);
    Gs_Gif(&vu.mem[top * 16], 2);
    Gs_RegWrite(0, (PS2_PKT64(tag[0]) >> 47) & 0x7FF);
    GsGpu_DrawVu4((int)((PS2_PKT64(tag[0]) >> 56) & 1), (const float *)&vu.mem[(top + 3) * 16], count, (const float *)vu.mem);
    sStatKicks++;
    return 1;
}

/* Programs 2a / 2b (99 / 101 instructions; a fighter model in one flat colour: the flat shadow and the silhouette
   drawn into the shadow page; decomp src/vu1/prog2a.vsm, prog2b.vsm). The chains are the fighters' own, so the
   batch is program 0's: +0 A+D tag, +1 its data, +4 the primitive tag (count in the low 15 bits), vertices from
   +5, three quadwords each (position with the bone weight in w, normal (not used), s t 1). Constants: 0..3 bone
   A, 4..7 bone B, 8 / 9 pivots, 10 the colour, 11..14 the screen matrix. That is program 0's first layer with
   the constants in other places, so the same shader draws it. (2a also drops triangles with a vertex outside
   the view volume; the GPU clips them instead.) */
static int hle_program2(void) {
    float consts[96];
    uint64_t tag[2];
    uint32_t top = vu.top & 0x3FF, count;

    memcpy(tag, &vu.mem[(top + 4) * 16], 16);
    count = (uint32_t)(PS2_PKT64(tag[0]) & 0x7FFF);
    if (count < 3 || top + 5 + count * 3 > 1024) {
        return 0;
    }
    CONTA_LE(top, 2);
    CONTA_LE(top + 4, 1 + count * 3);
    CONTA_LE(0, 15);
    memset(consts, 0, sizeof(consts));
    memcpy(&consts[0], &vu.mem[0], 10 * 16);          /* bones and pivots: as in program 0 */
    memcpy(&consts[56], &vu.mem[11 * 16], 4 * 16);    /* screen matrix: program 0 has it at 14..17 */
    memcpy(&consts[88], &vu.mem[10 * 16], 16);        /* colour: program 0's layer 0 colour at 22 */
    Gs_Gif(&vu.mem[top * 16], 2);
    Gs_RegWrite(0, (PS2_PKT64(tag[0]) >> 47) & 0x7FF); /* PRIM from the tag */
    /* the context is the one of the PRIM in force, not the tag's: the shadow passes run with PRMODECONT.AC = 0,
       where the attributes (texturing, blending, context) come from PRMODE and the tag only gives the type */
    GsGpu_DrawVu0(2, (int)((gGs.prim >> 9) & 1), (const float *)&vu.mem[(top + 5) * 16], count, consts);
    sStatKicks++;
    return 1;
}

/* Program 6 (451 instructions; the ground shadow: decomp src/vu1/prog6.vsm). After MSCALF 0 the first MSCNT only
   takes one quadword (the tag for the clipper's fans); every later MSCNT is a batch: +0 / +1 a TEX0 tag and data
   that the program never sends, +2 the primitive tag (PRE set, NLOOP = vertices), +3 the vertices, four
   quadwords each. */
/* Programs 8 (animated stage objects; 94 instructions) and 7 (debris; 104). Both take the stage's batch: +0 GIF
   tag "one A+D register", +1 the texture, +2 the primitive tag, +3 the vertices (position, colour as floats,
   texture coordinates). 8 is the fighters' two-matrix skinning with the colour of each vertex; 7 is rigid, takes
   its alpha from the mesh and does not draw a triangle whose last vertex carries a flag (low 16 bits of the
   position's 4th word). Both go through the fighter shader (vu0.vert, layers 3 and 4). */
static int hle_program78(int layer) {
    float consts[96];
    uint64_t tag[2];
    uint32_t top = vu.top & 0x3FF, count;

    memcpy(tag, &vu.mem[(top + 2) * 16], 16);
    count = (uint32_t)(PS2_PKT64(tag[0]) & 0x7FFF);
    if (count < 3 || top + 3 + count * 3 > 1024) {
        return 0;
    }
    CONTA_LE(top, 3 + count * 3);
    CONTA_LE(0, layer == 3 ? 14 : 8);
    CONTA_LE(12, layer == 3 ? 0 : 1);
    memset(consts, 0, sizeof(consts));
    if (layer == 3) {
        memcpy(&consts[0], &vu.mem[0], 10 * 16);        /* matrices A, B and their pivots */
        memcpy(&consts[56], &vu.mem[10 * 16], 4 * 16);  /* screen matrix */
    } else {
        memcpy(&consts[0], &vu.mem[0], 4 * 16);         /* the mesh's matrix, for both halves of the blend */
        memcpy(&consts[16], &vu.mem[0], 4 * 16);
        memcpy(&consts[56], &vu.mem[4 * 16], 4 * 16);   /* screen matrix */
        memcpy(&consts[91], &vu.mem[12 * 16 + 12], 4);  /* the mesh's alpha */
    }
    Gs_Gif(&vu.mem[top * 16], 2);
    Gs_RegWrite(0, (PS2_PKT64(tag[0]) >> 47) & 0x7FF);
    GsGpu_DrawVu0(layer, (int)((PS2_PKT64(tag[0]) >> 56) & 1), (const float *)&vu.mem[(top + 3) * 16], count, consts);
    sStatKicks++;
    return 1;
}

static int sP6Batches;

static int hle_program6(void) {
    uint64_t tag[2];
    uint32_t top = vu.top & 0x3FF, count;

    memcpy(tag, &vu.mem[(top + 2) * 16], 16);
    count = (uint32_t)(PS2_PKT64(tag[0]) & 0x7FFF);
    if (count < 3 || top + 3 + count * 4 > 1024) {
        return 0;
    }
#ifdef BT3_TESTE_VU1
    {
        uint32_t i;
        CONTA_LE(top + 2, 1);
        for (i = 0; i < count; i++) { /* o GsGpu_DrawVu6 lê a posição e a cor de cada vértice, não a normal nem o s, t */
            CONTA_LE(top + 3 + i * 4, 1);
            CONTA_LE(top + 3 + i * 4 + 2, 1);
        }
        CONTA_LE(0, 4);
        CONTA_LE(0x0C, 5);
    }
#endif
    Gs_RegWrite(0, (PS2_PKT64(tag[0]) >> 47) & 0x7FF);
    GsGpu_DrawVu6((int)((gGs.prim >> 9) & 1), (const float *)&vu.mem[(top + 3) * 16], count, (const float *)vu.mem);
    sStatKicks++;
    return 1;
}

/* MSCAL / MSCALF (addr = instruction address) or MSCNT (addr < 0: continue where the last run stopped). */
#if defined(PORT_X360) || defined(BT3_GS_ESPERAS)
static void vu1_call(int addr);
#endif
#ifdef PORT_X360
/* (F5, etapa 8, (d2) da seção 12 da nota da gravação) no 360 o getenv é o Port_GetEnv, uma busca na tabela a cada
   chamada, e o vu1_call fazia três por lote (uns 5 mil lotes por quadro de luta): as três respostas lidas uma vez, na
   primeira chamada com a VU1 ligada (o ambiente não muda com o jogo rodando). Fora do 360 cada getenv já se lembra da
   resposta (gs_internal.h). */
static const char *sEnvDump, *sEnvCalls, *sEnvInterp;
#define VU_ENV_DUMP sEnvDump
#define VU_ENV_CALLS sEnvCalls
#define VU_ENV_INTERP sEnvInterp
/* (a VU1 por dentro, gs_internal.h) o interpretador como parte própria nos lotes da amostra: as chamadas ao run daqui
   em diante passam por aqui */
static void run_medido(uint32_t start) {
    GS_VU_MARCA(GS_FAM_V_PROG);
    run(start);
    GS_VU_MARCA(GS_FAM_V_INTERP);
}
#define run(start) run_medido(start)
#else
#define VU_ENV_DUMP getenv("BT3_VU_DUMP")
#define VU_ENV_CALLS getenv("BT3_VU_CALLS")
#define VU_ENV_INTERP getenv("BT3_VU_INTERP")
#endif
#ifdef PORT_X360

/* F5, etapa 6: cada chamada contada pela família do programa e pelo caminho que tomou, e o tempo dela */
void GsVu1_Call(int addr) {
    unsigned hle = sHle, runs = sStatRuns, tam = sProgSize;
    /* (seção 15 da nota da gravação) o tempo do gGsVu1Ms (o log do backend) só com a medição ligada: eram duas chamadas ao
       QueryPerformanceCounter por lote, uns 10 mil por quadro de luta, também com BT3_TEMPOS=0 */
    int mede = gGsFam;
    uint64_t t0 = mede ? GsD3d_Tique() : 0, t1, ft;
    int fam = tam == 127 || tam == 124 || tam == 99 || tam == 101 || tam == 94 || tam == 104 ? 0 : tam == 399 ? 1 : tam == 451 ? 2 : 3;
    int k;
    static unsigned amostra; /* (a VU1 por dentro: um lote em cada GS_VU_AMOSTRA, gs_internal.h) */

    GS_FAM_INI(ft);
    gGsVuMede = gGsFam && ++amostra % GS_VU_AMOSTRA == 0;
    if (gGsVuMede) {
        gGsVuT = ft;
        gGsFamVezes[GS_FAM_V_PROG]++; /* (os lotes da amostra) */
    }
    gGsFamNaVu1 = 1;
#if defined(PORT_BIG_ENDIAN) || defined(BT3_TESTE_VU1)
    GS_CORTES_ENTRA(COR_VU1);
#endif
    vu1_call(addr);
#if defined(PORT_BIG_ENDIAN) || defined(BT3_TESTE_VU1)
    GS_CORTES_SAI();
#endif
    gGsFamNaVu1 = 0;
    GS_VU_MARCA(GS_FAM_V_PROG);
    gGsVuMede = 0;
    GS_FAM_FIM(GS_FAM_VU1, ft); /* (F5, etapa 8, gravação) a família da VU1, pelo relógio das famílias */
    gGsVu1Lotes[fam][sHle != hle ? 0 : sStatRuns != runs ? 1 : 2]++;
    if (fam == 3) {
        for (k = 0; k < 8 && gGsVu1Desconhecido[k][1] != 0 && gGsVu1Desconhecido[k][0] != tam; k++) {
        }
        if (k < 8) {
            gGsVu1Desconhecido[k][0] = tam;
            gGsVu1Desconhecido[k][1]++;
        }
    }
    if (mede) {
        t1 = GsD3d_Tique();
        gGsVu1Ms += GsD3d_Ms(t1 - t0);
    }
}
#elif defined(BT3_GS_ESPERAS)
/* (F5, etapa 8, gravação) o tempo da VU1 por família fora do 360 (gs_internal.h) */
void GsVu1_Call(int addr) {
    uint64_t t;
#ifdef BT3_TESTE_VU1
    unsigned runs = sStatRuns;
#endif
    GS_FAM_INI(t);
    gGsFamNaVu1 = 1;
#if defined(PORT_BIG_ENDIAN) || defined(BT3_TESTE_VU1)
    GS_CORTES_ENTRA(COR_VU1);
#endif
    vu1_call(addr);
#if defined(PORT_BIG_ENDIAN) || defined(BT3_TESTE_VU1)
    GS_CORTES_SAI();
#endif
    gGsFamNaVu1 = 0;
#ifdef BT3_TESTE_VU1
    if (sStatRuns != runs) {
        CONTA_LE(0, 1024);
    }
#endif
    GS_FAM_FIM(GS_FAM_VU1, t);
}
#endif

#if defined(PORT_X360) || defined(BT3_GS_ESPERAS)
static void vu1_call(int addr) {
#else
void GsVu1_Call(int addr) {
#endif
    vu.top = vu.tops;
    vu.itop = vu.itops;
    if (vu.dbf) {
        vu.tops = vu.base;
        vu.dbf = 0;
    } else {
        vu.tops = vu.base + vu.ofst;
        vu.dbf = 1;
    }
    if (GS_NO_PICTURE) {
        /* A frame that is only being re-run (rollback, an online session's silent start-up): the program is not
           run. A vertex program's whole output is primitives for the GS, none of which would be drawn; what a
           later frame's programs need (their code, the data unpacked for them, the registers above) is kept up
           by the rest of the list, which is still walked. */
        return;
    }
#ifdef PORT_X360
    gGsVu1Prog = sProgSize;
    {
        /* Not run unless BT3_VU1=1. (F5, etapa 6) The microcode's byte order was fixed in F4, etapa 6
           (docs/x360/formatos/gpu.md, section 6), and the Xbox 360 back end now draws the vu0 family (the fighters);
           the vu4 and vu6 families are recorded, counted and not drawn yet (docs/x360/plano/F5/06.md). The switch stays
           until the three families are drawn. The calls skipped here are counted too (gGsVu1Lotes[..][2]). */
        static int on = -1;
        if (on < 0) {
            on = getenv("BT3_VU1") != NULL && atoi(getenv("BT3_VU1")) != 0;
            sEnvDump = getenv("BT3_VU_DUMP");
            sEnvCalls = getenv("BT3_VU_CALLS");
            sEnvInterp = getenv("BT3_VU_INTERP");
            sCcVu1On = on; /* (BT3_CENARIO_CADEIA: a repetição só com a VU1 ligada) */
        }
        if (!on) {
            return;
        }
    }
#endif
    if (VU_ENV_DUMP != NULL && (int)gGsFrame == atoi(VU_ENV_DUMP) && sProgSize == 127) {
        static int shown;
        if (shown < 3 && addr < 0) {
            uint32_t q, w[4];
            float f[4];
            shown++;
            fprintf(stderr, "vu1 dump: program %u, MSCNT, top %u, itop %u\n", sProgSize, vu.top, vu.itop);
            for (q = 0; q < 24; q++) {
                memcpy(w, &vu.mem[q * 16], 16); memcpy(f, w, 16);
                fprintf(stderr, "  const %2u: %08x %08x %08x %08x  %10.4g %10.4g %10.4g %10.4g\n", q, w[0], w[1], w[2], w[3], f[0], f[1], f[2], f[3]);
            }
            for (q = 0; q < 11; q++) {
                memcpy(w, &vu.mem[((vu.top + q) & 0x3FF) * 16], 16); memcpy(f, w, 16);
                fprintf(stderr, "  top+%2u: %08x %08x %08x %08x  %10.4g %10.4g %10.4g %10.4g\n", q, w[0], w[1], w[2], w[3], f[0], f[1], f[2], f[3]);
            }
        }
    }
    if (VU_ENV_CALLS != NULL) { /* which entry addresses each program is called with (-1 = MSCNT) */
        static struct { unsigned size; int addr; unsigned n; } seen[64];
        static unsigned total;
        int k;
        for (k = 0; k < 63 && seen[k].n != 0 && !(seen[k].size == sProgSize && seen[k].addr == addr); k++) {
        }
        seen[k].size = sProgSize;
        seen[k].addr = addr;
        seen[k].n++;
        if (++total % 20000 == 0) {
            for (k = 0; k < 64 && seen[k].n != 0; k++) {
                fprintf(stderr, "vucalls: program of %u instructions, entry %d: %u calls\n", seen[k].size, seen[k].addr, seen[k].n);
            }
        }
    }
    if (sProgSize == 399 && GsGpu_Enabled() && VU_ENV_INTERP == NULL) {
        if (addr >= 0) {          /* MSCALF 0: constants only */
            sP4Batches = 0;
            sHle++;
            return;
        }
        if (sP4Batches++ == 0) {  /* the object header: only the clipper used it */
            sHle++;
            return;
        }
        if (hle_program4()) {
            sHle++;
            return;
        }
        /* a batch the shader path cannot take: the interpreter needs the state the skipped calls would have left */
        run(0);
        vu.pc = 21;
    }
    if (sProgSize == 451 && GsGpu_Enabled() && VU_ENV_INTERP == NULL) {
        if (addr >= 0) {          /* MSCALF 0: constants to registers only */
            sP6Batches = 0;
            sHle++;
            return;
        }
        if (sP6Batches++ == 0 || hle_program6()) { /* the first MSCNT: the fan tag, only the clipper uses it */
            sHle++;
            return;
        }
        /* a batch the shader path cannot take (fewer than 3 vertices): nothing to draw either */
        sHle++;
        return;
    }
    if ((sProgSize == 94 || sProgSize == 104) && GsGpu_Enabled() && VU_ENV_INTERP == NULL) {
        /* MSCALF 0 only loads registers; every MSCNT is one batch */
        if (addr >= 0 || hle_program78(sProgSize == 94 ? 3 : 4)) {
            sHle++;
            return;
        }
        run(0); /* a batch the shader path cannot take: give the interpreter the registers the setup loads */
        vu.pc = sProgSize == 94 ? 15 : 52;
    }
    if ((sProgSize == 99 || sProgSize == 101) && GsGpu_Enabled() && VU_ENV_INTERP == NULL) {
        /* MSCALF 0 only loads registers; every MSCNT is one batch */
        if (addr >= 0 || hle_program2()) {
            sHle++;
            return;
        }
        run(0); /* a batch the shader path cannot take: give the interpreter the registers the setup loads */
        vu.pc = 16;
    }
    if (sProgSize == 124 && GsGpu_Enabled() && VU_ENV_INTERP == NULL) {
        /* MSCALF 0 only loads registers; every MSCNT is one batch */
        if (addr >= 0 || hle_program1()) {
            sHle++;
            return;
        }
        run(0);
        vu.pc = 15;
    }
    if (sProgSize == 127 && GsGpu_Enabled() && VU_ENV_INTERP == NULL) {
        /* MSCALF 0 only prepares derived constants (the shader derives them itself); every MSCNT is one batch */
        if (addr >= 0 || hle_program0()) {
            sHle++;
            return;
        }
    }
    run(addr < 0 ? vu.pc : (uint32_t)addr);
}

#ifdef PORT_X360
/* ---------------------------------------------------------------------------------------------- (BT3_CENARIO_CADEIA)

   A cadeia de uma malha do cenário compilada uma vez e repetida (port/x360/include/cenario_cadeia.h). O run_chain do
   gs_core.c pergunta aqui, depois de passar os dados de um CALL (o FLUSHE, o MSCALF 0, o BASE e o OFFSET do
   Vu1Pkt_CallProg4), se a cadeia chamada pode ser repetida: 1 é sim, e ele volta do CALL sem passar por ela; 0 é o
   caminho normal; 2 (só com a conferência) é o caminho normal numa sombra das listas, e o GsVu1_CenarioCadeiaFim depois
   do RET dela compara.

   A repetição faz, sem o VIF, o Unpack e o vu1_call de cada lote: por corrida (lotes seguidos com o mesmo cabeçalho), o
   A+D e o PRIM do lote (o que o hle_program4 manda ao GS) e o GsGpu_DrawVu4Corrida (o estado, o uniforme, os índices e a
   cópia dos vértices de todos os lotes dela, um fecho só); no fim, o estado que a cadeia deixaria: o TOP, o TOPS, o DBF e o
   ITOP do double buffer, o sP4Batches e a imagem final da vu.mem (as quadwords que a cadeia toca, copiadas da cadeia). A
   origem dos dados da vu.mem (BT3_VISTAS_UNICO) é invalidada: a vu.mem foi escrita por fora dos Unpack.

   Condições, todas do caminho normal que a compilação supôs: o programa 4 carregado e servido pelo shader (o BT3_VU1, a
   GPU, sem o BT3_VU_INTERP), um quadro com imagem, o VIF sem comando pela metade, o sP4Batches zerado pelo MSCALF, o double
   buffer do OFFSET (TOPS = BASE, DBF 0) com o BASE e o OFFSET da compilação, CL = WL e o modo 0 (a cópia direta do
   Unpack), e tudo o que a cadeia desenha cabendo no quadro (senão o caminho normal decide lote a lote o que cabe). */
#define CC_PKT64(x) PS2_PKT64(x)
#include "../../x360/include/cenario_cadeia.h"
#define LC_PKT64(x) PS2_PKT64(x)
#include "../../x360/include/lutador_cadeia.h"
int gGsCenarioCadeia; /* (gs_core.c, run_chain) o gancho dos CALLs ligado: 1 o cenário (BT3_CENARIO_CADEIA), 2 os lutadores
                          (BT3_LUTADOR_CADEIA, mais abaixo) */
int GsVu1_LutadorCadeia(const uint32_t *cadeia, int tte); /* (BT3_LUTADOR_CADEIA, mais abaixo) */
static int lc_conferindo(void);
static void lc_fim(void);
static CcAreas sCc;
static int sCcConfere;
/* os contadores do trecho (GsVu1_CenarioResumo, no diário; quem lê zera) */
static struct {
    uint32_t chamadas, repetidas, compiladas, mudaram, recusadas, condicao, semEspaco, zeradas, semEntrada;
    uint32_t lotes, corridas, conferidas, naoConferidas, divergencias, div[8];
    uint32_t motivo[CC_RECUSAS], cond[12];
    uint32_t prog[7]; /* (o motivo "programa", pelo carregado: 0/1 lutadores, 2 sombra, 8 objetos, 7 destroços, 6 chão, outro) */
} sCcN;
int GsGpu_Vu4CadeiaCabe(uint32_t nv, uint32_t ni, uint32_t ncorr);                       /* gs_draw.c */
void GsGpu_DrawVu4Corrida(int ctx, const unsigned char *cadeia, const CcLote *lotes, CcCorrida *c); /* gs_draw.c */
int GsGpu_CcColeta(int liga);                                                            /* gs_draw.c (a conferência) */
int GsGpu_CcSombra(int liga, uint32_t nv, uint32_t ni, uint32_t ncorr);
extern int gGsVifLimpo;                                                                  /* gs_core.c */
uint32_t GsGpu_CcQuadro(void);                                                           /* gs_draw.c (BT3_CENARIO_ENXUTO) */
void GsGpu_CcEstConta(uint32_t *c);

/* (BT3_CENARIO_ENXUTO=1, padrão 0; só com o BT3_CENARIO_CADEIA; gs_draw.c cenario_liga) O trabalho fixo de cada repetição
   do cenário que não depende do quadro. Perfil do console com tudo ligado (bt4-consolidado6, Tag Team, quadros lentos, em
   quatro vistas: uns 660 CALLs repetidos e 4.200 lotes por quadro, cada CALL uma corrida): o cc_verifica a 0,58 ms (a
   mesma cadeia verificada em cada vista), o GsGpu_DrawVu4Corrida a 2,2 ms inclusivos. Os desenhos, a ordem e o estado que a
   cadeia deixa são os mesmos; sai:
     - a verificação da cadeia uma vez por quadro da gravação (cc_vale_no_quadro, cenario_cadeia.h), como no
       BT3_LUTADOR_RAPIDO: a memória citada pela lista não muda até o jogo ser solto;
     - o A+D de cada corrida lido da compilação (cc_pacote_ad), não da cadeia: com a verificação poupada, a repetição das
       outras vistas não toca o cabeçalho dos lotes na memória do jogo;
     - no gs_draw.c, o estado de cada corrida numa memória com vagas escolhidas pela chave (como a dos lutadores no
       BT3_LUTADOR_RAPIDO; a da VU1 guarda um estado por contexto, trocado a cada corrida de outro material) e o
       date_snapshot chamado só quando faria algo.
   BT3_CENARIO_ENXUTO_CONFERE=1: a conferência total do BT3_CENARIO_CADEIA_CONFERE (a repetição contra o caminho normal na
   sombra das listas) e mais: a verificação feita toda vez (contando a poupança que teria deixado passar uma cadeia mudada),
   o A+D da compilação contra a cadeia, e cada acerto da memória do estado refeito pelo draw_state completo.
   BT3_CENARIO_ENXUTO_ESTRAGA (para ver a conferência acusar), bits: 1, uma corrida em cada sete manda o A+D com o bit 0 do
   dado trocado (cc_pacote_estragado); 2, um acerto em cada sete da memória do estado sai com o blendc mudado (gs_draw.c).
   (A primeira versão mandava o A+D da corrida anterior, só a partir da segunda corrida da cadeia: cada CALL do cenário é
   uma corrida só, e o estrago nunca agiu.) */
static int sCcEnx, sCcEnxConf, sCcEnxEstraga;
typedef struct CcEnxConta {
    uint32_t quadros, repetidas, corridas, verif[3], ad, divAd, estragadas, conferidas, divergencias;
    uint32_t est[6]; /* (gs_draw.c) pedidos, pela memória, completos, recusados, acertos refeitos, diferentes */
} CcEnxConta;
static CcEnxConta sCcE, sCcET;

/* liga a chave (gs_draw.c, cenario_liga) */
void GsVu1_CenarioEnxuto(int liga, int confere, int estraga) {
    sCcEnx = liga;
    sCcEnxConf = liga && confere;
    sCcEnxEstraga = liga && estraga;
}

/* a vu.mem, de onde o GsGpu_DrawVu4Corrida tira a matriz da tela (as constantes 0..3, como o hle_program4) */
const void *GsVu1_Constantes(void) {
    return vu.mem;
}

/* liga a chave (gs_draw.c, no fim do GsGpu_Init, só com o BT3_VU1_DIRETO); 0 sem memória */
int GsVu1_CenarioLiga(int confere) {
    memset(&sCc, 0, sizeof(sCc));
    sCc.maxEnt = 16384;
    sCc.mascara = 32767;
    sCc.maxLote = 262144;
    sCc.maxCorr = 65536;
    sCc.maxCod = 524288;
    sCc.maxImg = 65536;
    sCc.ent = (CcEntrada *)malloc(sCc.maxEnt * sizeof(CcEntrada));
    sCc.tab = (uint32_t *)malloc((sCc.mascara + 1) * sizeof(uint32_t));
    sCc.lote = (CcLote *)malloc(sCc.maxLote * sizeof(CcLote));
    sCc.corr = (CcCorrida *)malloc(sCc.maxCorr * sizeof(CcCorrida));
    sCc.cod = (CcCodigo *)malloc(sCc.maxCod * sizeof(CcCodigo));
    sCc.img = (CcImagem *)malloc(sCc.maxImg * sizeof(CcImagem));
    if (sCc.ent == NULL || sCc.tab == NULL || sCc.lote == NULL || sCc.corr == NULL || sCc.cod == NULL || sCc.img == NULL) {
        free(sCc.ent);
        free(sCc.tab);
        free(sCc.lote);
        free(sCc.corr);
        free(sCc.cod);
        free(sCc.img);
        memset(&sCc, 0, sizeof(sCc));
        return 0;
    }
    cc_zera(&sCc);
    sCcConfere = confere;
    gGsCenarioCadeia |= 1;
    return 1;
}

/* os bytes das áreas (o diário do init) */
unsigned GsVu1_CenarioBytes(void) {
    return (unsigned)(sCc.maxEnt * sizeof(CcEntrada) + (sCc.mascara + 1) * sizeof(uint32_t) + sCc.maxLote * sizeof(CcLote) +
                      sCc.maxCorr * sizeof(CcCorrida) + sCc.maxCod * sizeof(CcCodigo) + sCc.maxImg * sizeof(CcImagem));
}

/* (a conferência) o estado de antes da repetição e o que ela deixou */
static struct {
    CcEntrada *e;
    GsState gs0, gsR;
    uint32_t top, tops, dbf, itop, p4, hle, kicks;
    uint32_t topR, topsR, dbfR, itopR, p4R;
    uint64_t memR;
    unsigned char img[CC_QW * 16]; /* (o conteúdo de antes das quadwords que a repetição reescreveu) */
} sCcC;

static uint64_t cc_mem_soma(void) {
    const uint32_t *w = (const uint32_t *)vu.mem;
    uint64_t h = 1469598103934665603ull;
    uint32_t k;
    for (k = 0; k < sizeof(vu.mem) / 4; k++) {
        h = (h ^ w[k]) * 1099511628211ull;
    }
    return h;
}

/* o motivo de não repetir agora (sCcN.cond), ou -1 */
static int cc_condicao(int limpo) {
    if (!limpo) return 0;
    if (sProgSize != 399) { /* (um CALL de outro programa: o run_chain pergunta em todo CALL) */
        sCcN.prog[sProgSize == 127 || sProgSize == 124 ? 0 : sProgSize == 99 || sProgSize == 101 ? 1 : sProgSize == 94 ? 2 :
                  sProgSize == 104 ? 3 : sProgSize == 451 ? 4 : sProgSize == 0 ? 5 : 6]++;
        return 1;
    }
    if (!sCcVu1On || !GsGpu_Enabled() || VU_ENV_INTERP != NULL) return 2;
    if (GS_NO_PICTURE) return 3;
    if (sP4Batches != 0) return 4;
    if (vu.dbf != 0 || vu.tops != vu.base) return 5;
    if (vu.cl != vu.wl || vu.mode != 0) return 6;
    return -1;
}

int GsVu1_CenarioCadeia(const uint32_t *cadeia, int tte) {
    CcEntrada *e;
    CcCorrida *c;
    const CcLote *l;
    const CcImagem *im;
    const unsigned char *b = (const unsigned char *)cadeia;
    uint32_t k, quadro;
    int m;

    if ((gGsCenarioCadeia & 2) && (sProgSize == 127 || sProgSize == 99 || sProgSize == 101)) {
        return GsVu1_LutadorCadeia(cadeia, tte); /* (BT3_LUTADOR_CADEIA: os programas 0 e 2) */
    }
    if (!(gGsCenarioCadeia & 1)) {
        return 0;
    }
    sCcN.chamadas++;
    m = cc_condicao(gGsVifLimpo);
    if (m >= 0) {
        sCcN.condicao++;
        sCcN.cond[m]++;
        return 0;
    }
    e = cc_acha(&sCc, cadeia);
    if (e != NULL && e->recusa != CC_OK) {
        if (memcmp(cadeia, e->tag, 16) == 0 && e->base == vu.base && e->ofst == vu.ofst && e->tte == (uint32_t)(tte != 0)) {
            sCcN.recusadas++;
            return 0;
        }
        e->recusa = CC_OK; /* (a etiqueta mudou: compila de novo, abaixo) */
        e->ncodigos = 0;
    }
    quadro = sCcEnx ? GsGpu_CcQuadro() : 0; /* (BT3_CENARIO_ENXUTO: a verificação uma vez por quadro; sem a chave, sempre) */
    if (e != NULL && (e->base != vu.base || e->ofst != vu.ofst || e->tte != (uint32_t)(tte != 0) || e->ncodigos == 0 ||
                      !cc_vale_no_quadro(&sCc, e, quadro, sCcEnxConf, sCcE.verif))) {
        sCcN.mudaram++;
        if (cc_compila(&sCc, e, vu.base, vu.ofst, tte) == CC_GRANDE) {
            sCcN.zeradas++;
            cc_zera(&sCc);
            e = NULL; /* (de novo, nas áreas vazias) */
        } else {
            sCcN.compiladas++;
            e->verificada = quadro; /* (a compilação acabou de ler a cadeia) */
        }
    }
    if (e == NULL) {
        e = cc_nova(&sCc, cadeia);
        if (e == NULL) {
            sCcN.zeradas++;
            cc_zera(&sCc);
            e = cc_nova(&sCc, cadeia);
        }
        if (e == NULL || cc_compila(&sCc, e, vu.base, vu.ofst, tte) == CC_GRANDE) {
            sCcN.semEntrada++;
            if (e != NULL) {
                e->recusa = CC_GRANDE;
                memcpy(e->tag, cadeia, 16);
            }
            return 0;
        }
        sCcN.compiladas++;
        e->verificada = quadro;
    }
    if (e->recusa != CC_OK) {
        sCcN.motivo[e->recusa]++;
        e->quadroRecusa = gGsFrame;
        return 0;
    }
    if (!GsGpu_Vu4CadeiaCabe(e->nv, e->ni, e->ncorridas)) {
        sCcN.semEspaco++;
        return 0;
    }
    if (sCcConfere) {
        if (!GsGpu_CcSombra(-1, e->nv, e->ni, e->ncorridas)) { /* (a sombra não comporta esta cadeia: só repete) */
            sCcN.naoConferidas++;
        } else {
            sCcC.e = e;
            sCcC.gs0 = gGs;
            sCcC.top = vu.top;
            sCcC.tops = vu.tops;
            sCcC.dbf = vu.dbf;
            sCcC.itop = vu.itop;
            sCcC.p4 = (uint32_t)sP4Batches;
            sCcC.hle = sHle;
            sCcC.kicks = sStatKicks;
            im = &sCc.img[e->imagem];
            for (k = 0; k < e->nimagem; k++) {
                memcpy(&sCcC.img[im[k].vu * 16], &vu.mem[im[k].vu * 16], im[k].nq * 16);
            }
            GsGpu_CcColeta(1);
        }
    }
    /* os lotes, por corrida: o que o hle_program4 manda ao GS e o desenho */
    c = &sCc.corr[e->corridas];
    l = &sCc.lote[e->lotes];
    for (k = 0; k < e->ncorridas; k++) {
        const void *ad = b + l[c[k].lote].off;
        uint64_t estragado[4];
        if (sCcEnx) { /* (BT3_CENARIO_ENXUTO) o A+D da compilação, sem ler a cadeia */
            ad = cc_pacote_ad(&c[k]);
            if ((sCcEnxEstraga & 1) && ++sCcE.estragadas % 7 == 0) {
                ad = cc_pacote_estragado(&c[k], estragado); /* (BT3_CENARIO_ENXUTO_ESTRAGA: o erro de propósito) */
            }
            if (sCcEnxConf && memcmp(ad, b + l[c[k].lote].off, 32) != 0) {
                sCcE.divAd++;
            }
            sCcE.ad++;
        }
        Gs_Gif((const uint8_t *)ad, 2);
        Gs_RegWrite(0, c[k].prim);
        GsGpu_DrawVu4Corrida((int)c[k].ctx, b, &l[c[k].lote], &c[k]);
    }
    /* o estado que a cadeia deixa */
    if (e->mscnt != 0) {
        vu.top = e->top;
        vu.tops = e->tops;
        vu.dbf = e->dbf;
        vu.itop = vu.itops;
    }
    im = &sCc.img[e->imagem];
    for (k = 0; k < e->nimagem; k++) {
        memcpy(&vu.mem[im[k].vu * 16], b + im[k].off, im[k].nq * 16);
    }
    GsVu1_OrigemInvalida(); /* (BT3_VISTAS_UNICO: a vu.mem escrita fora dos Unpack) */
    sP4Batches = (int)e->mscnt;
    sHle += e->mscnt;
    sStatKicks += e->nlotes;
    gGsVu1Lotes[1][0] += e->mscnt;
    sCcN.repetidas++;
    sCcN.lotes += e->nlotes;
    sCcN.corridas += e->ncorridas;
    if (sCcConfere && sCcC.e == e) {
        GsGpu_CcColeta(0);
        sCcC.gsR = gGs;
        sCcC.topR = vu.top;
        sCcC.topsR = vu.tops;
        sCcC.dbfR = vu.dbf;
        sCcC.itopR = vu.itop;
        sCcC.p4R = (uint32_t)sP4Batches;
        sCcC.memR = cc_mem_soma();
        /* de volta ao estado de antes, e o caminho normal na sombra das listas */
        gGs = sCcC.gs0;
        vu.top = sCcC.top;
        vu.tops = sCcC.tops;
        vu.dbf = sCcC.dbf;
        vu.itop = sCcC.itop;
        sP4Batches = (int)sCcC.p4;
        sHle = sCcC.hle;
        sStatKicks = sCcC.kicks;
        gGsVu1Lotes[1][0] -= e->mscnt;
        for (k = 0; k < e->nimagem; k++) {
            memcpy(&vu.mem[im[k].vu * 16], &sCcC.img[im[k].vu * 16], im[k].nq * 16);
        }
        GsVu1_OrigemInvalida();
        GsGpu_CcSombra(1, e->nv, e->ni, e->ncorridas);
        return 2;
    }
    return 1;
}

/* (a conferência) depois do RET da cadeia que foi pelo caminho normal na sombra: as listas da sombra contra a coleta da
   repetição (gs_draw.c) e o estado final contra o da repetição; as divergências contadas por tipo */
void GsVu1_CenarioCadeiaFim(void) {
    int d;
    if (lc_conferindo()) { /* (BT3_LUTADOR_CADEIA_CONFERE: a cadeia era de um lutador) */
        lc_fim();
        return;
    }
    d = GsGpu_CcSombra(0, 0, 0, 0); /* bits: 0 os desenhos, 1 os vértices, 2 os índices da repetição */
    if (memcmp(&gGs, &sCcC.gsR, sizeof(gGs)) != 0) d |= 8;
    if (vu.top != sCcC.topR || vu.tops != sCcC.topsR || vu.dbf != sCcC.dbfR || vu.itop != sCcC.itopR) d |= 16;
    if ((uint32_t)sP4Batches != sCcC.p4R) d |= 32;
    if (cc_mem_soma() != sCcC.memR) d |= 64;
    sCcN.conferidas++;
    if (d != 0) {
        int k;
        sCcN.divergencias++;
        for (k = 0; k < 7; k++) {
            if (d & (1 << k)) sCcN.div[k]++;
        }
    }
    sCcC.e = NULL;
}

/* o trecho no diário (gs_draw.c, GsDraw_DesenhoResumo), por quadro */
void GsVu1_CenarioResumo(unsigned quadros) {
    extern void Diario_Escrever(const char *formato, ...);
    double q = quadros ? (double)quadros : 1.0;
    if (!(gGsCenarioCadeia & 1)) {
        return;
    }
    Diario_Escrever("gs: cen\303\241rio (BT3_CENARIO_CADEIA): %u quadros; por quadro %.1f CALLs, %.1f repetidos (%.1f lotes em %.1f "
                    "corridas), %.2f compilados, %.2f que mudaram, %.2f recusados, %.2f fora das condi\303\247\303\265es "
                    "(VIF %u, programa %u, VU1/GPU %u, sem imagem %u, lote %u, double buffer %u, Unpack %u), %.2f sem espa\303\247o "
                    "no quadro; recusas na compila\303\247\303\243o: RET %u, c\303\263digo %u, truncada %u, lote %u, origem %u, "
                    "constantes %u, grande %u; %u entradas, %u vezes zeradas, %u sem entrada; CALLs de outro programa: "
                    "0/1 %u, 2 %u, 8 %u, 7 %u, 6 %u, nenhum %u, outro %u",
                    quadros, sCcN.chamadas / q, sCcN.repetidas / q, sCcN.lotes / q, sCcN.corridas / q, sCcN.compiladas / q,
                    sCcN.mudaram / q, sCcN.recusadas / q, sCcN.condicao / q, sCcN.cond[0], sCcN.cond[1], sCcN.cond[2],
                    sCcN.cond[3], sCcN.cond[4], sCcN.cond[5], sCcN.cond[6], sCcN.semEspaco / q, sCcN.motivo[CC_NAO_RET],
                    sCcN.motivo[CC_CODIGO], sCcN.motivo[CC_TRUNCADA], sCcN.motivo[CC_LOTE], sCcN.motivo[CC_ORIGEM],
                    sCcN.motivo[CC_CONSTANTES], sCcN.motivo[CC_GRANDE], sCc.nEnt, sCcN.zeradas, sCcN.semEntrada,
                    sCcN.prog[0], sCcN.prog[1], sCcN.prog[2], sCcN.prog[3], sCcN.prog[4], sCcN.prog[5], sCcN.prog[6]);
    if (sCcConfere) {
        Diario_Escrever("gs: cen\303\241rio: confer\303\252ncia total (BT3_CENARIO_CADEIA_CONFERE): %u repeti\303\247\303\265es "
                        "conferidas contra o caminho normal, %u diverg\303\252ncias (desenhos %u, v\303\251rtices %u, \303\255ndices "
                        "%u, GS %u, double buffer %u, lotes %u, mem\303\263ria da VU1 %u), %u n\303\243o conferidas (a sombra "
                        "pequena)", sCcN.conferidas, sCcN.divergencias, sCcN.div[0], sCcN.div[1], sCcN.div[2], sCcN.div[3],
                        sCcN.div[4], sCcN.div[5], sCcN.div[6], sCcN.naoConferidas);
    }
    memset(&sCcN, 0, sizeof(sCcN));
}

/* (BT3_CENARIO_ENXUTO) o trecho no diário (gs_draw.c, GsDraw_DesenhoResumo, antes do GsVu1_CenarioResumo, que zera os
   contadores do cenário) e, com final 1, o acumulado da rodada inteira (o Port_Sair: a janela do roteiro emudece os trechos,
   e é nela que fica a luta) */
void GsVu1_CenarioEnxutoResumo(int final) {
    extern void Diario_Escrever(const char *formato, ...);
    static unsigned sQuadroAntes;
    const CcEnxConta *t = final ? &sCcET : &sCcE;
    uint32_t est[6], k;
    double q;
    if (!sCcEnx) {
        return;
    }
    GsGpu_CcEstConta(est); /* (o trecho, ou o que ainda não entrou num trecho, entra no acumulado) */
    sCcE.quadros = gGsFrame - sQuadroAntes;
    sQuadroAntes = gGsFrame;
    sCcE.repetidas = sCcN.repetidas;
    sCcE.corridas = sCcN.corridas;
    sCcE.conferidas = sCcN.conferidas;
    sCcE.divergencias = sCcN.divergencias;
    for (k = 0; k < 6; k++) {
        sCcE.est[k] += est[k];
        sCcET.est[k] += sCcE.est[k];
    }
    for (k = 0; k < 3; k++) {
        sCcET.verif[k] += sCcE.verif[k];
    }
    sCcET.quadros += sCcE.quadros;
    sCcET.repetidas += sCcE.repetidas;
    sCcET.corridas += sCcE.corridas;
    sCcET.ad += sCcE.ad;
    sCcET.divAd += sCcE.divAd;
    sCcET.conferidas += sCcE.conferidas;
    sCcET.divergencias += sCcE.divergencias;
    q = t->quadros ? (double)t->quadros : 1.0;
    Diario_Escrever("gs: cen\303\241rio enxuto (BT3_CENARIO_ENXUTO)%s: %u quadros; por quadro %.1f repeti\303\247\303\265es (%.1f "
                    "corridas), verifica\303\247\303\265es da cadeia %.1f feitas e %.1f poupadas (uma vez por quadro), %.1f A+D "
                    "da compila\303\247\303\243o; estados %.1f pedidos, %.1f pela mem\303\263ria das vagas (%.1f%%), %.1f "
                    "pelo draw_state completo, %.1f recusados", final ? ", a rodada inteira" : "", t->quadros, t->repetidas / q,
                    t->corridas / q, t->verif[0] / q, t->verif[1] / q, t->ad / q, t->est[0] / q, t->est[1] / q,
                    t->est[0] ? 100.0 * t->est[1] / t->est[0] : 0.0, t->est[2] / q, t->est[3] / q);
    if (sCcEnxConf) {
        Diario_Escrever("gs: cen\303\241rio enxuto: confer\303\252ncia (BT3_CENARIO_ENXUTO_CONFERE)%s: %u repeti\303\247\303\265es "
                        "conferidas contra o caminho normal, %u diverg\303\252ncias; %u verifica\303\247\303\265es que a "
                        "poupan\303\247a teria pulado com a cadeia mudada; %u A+D da compila\303\247\303\243o diferentes da "
                        "cadeia%s; %u acertos da mem\303\263ria do estado refeitos pelo draw_state completo, %u diferentes",
                        final ? ", a rodada inteira" : "", t->conferidas, t->divergencias, t->verif[2], t->divAd,
                        sCcEnxEstraga ? " (BT3_CENARIO_ENXUTO_ESTRAGA: o erro de prop\303\263sito)" : "",
                        t->est[4], t->est[5]);
    }
    {
        const uint32_t estragadas = sCcE.estragadas;
        memset(&sCcE, 0, sizeof(sCcE));
        sCcE.estragadas = estragadas;
    }
}

/* ---------------------------------------------------------------------------------------------- (BT3_LUTADOR_CADEIA)

   A cadeia de uma parte de lutador compilada uma vez e repetida (port/x360/include/lutador_cadeia.h), pelo mesmo gancho do
   run_chain que o cenário: depois dos dados do CALL (o FLUSHE, o UNPACK das constantes, o MSCALF 0, o BASE e o OFFSET do
   Vu1Pkt_CallProg0 ou do Vu1Pkt_CallProg2), o GsVu1_CenarioCadeia passa para cá os CALLs dos programas 0 e 2. 1 é repetida
   (o run_chain volta do CALL sem passar por ela), 0 o caminho normal, 2 (só com a conferência) o caminho normal na sombra
   das listas, comparado no GsVu1_CenarioCadeiaFim depois do RET dela.

   A repetição faz, sem o VIF, o Unpack e o vu1_call de cada lote, o que o hle_program0 (ou o hle_program2) faria: por
   corrida, no primeiro lote, o A+D e o PRIM de cada camada e o estado dela (GsGpu_LcEstado); se o estado vale para os lotes
   seguintes (GsGpu_LcReusa), eles só desenham; senão cada lote manda de novo o A+D e o PRIM e pede o estado, como o caminho
   normal. Cada lote de cada camada é um GsGpu_LcDesenha (gs_draw.c). No fim, o estado que a cadeia deixa: o TOP, o TOPS, o
   DBF e o ITOP do double buffer e a imagem final da vu.mem; a origem dos dados da vu.mem (BT3_VISTAS_UNICO) é invalidada.

   Condições, as do caminho normal que a compilação supôs: o programa servido pelo shader (o BT3_VU1, a GPU, sem o
   BT3_VU_INTERP, o BT3_VU_DUMP e o BT3_VU_CALLS), um quadro com imagem, o VIF sem comando pela metade, o double buffer do
   OFFSET (TOPS = BASE, DBF 0), CL = WL e o modo 0 (a cópia direta do Unpack), e tudo o que a cadeia desenha cabendo no quadro
   mesmo pelo caminho normal (GsGpu_LcCabe). */
static LcAreas sLc;
static int sLcConfere;
static int sLcRapidoV; /* (BT3_LUTADOR_RAPIDO, gs_draw.c) */
static int sLcEnxutoV; /* (BT3_LUTADOR_ENXUTO, gs_draw.c) */
static struct {
    uint32_t chamadas[2], repetidas[2], lotes[2], corridas[2], rapidas, compiladas, variantes, mudaram, recusadas;
    uint32_t semEspaco, zeradas, semEntrada, conferidas, naoConferidas, divergencias, div[8];
    uint32_t verificadas, verifPoupadas;
    uint32_t motivo[LC_RECUSAS], cond[5];
} sLcN;
int GsGpu_LcCabe(uint32_t nv, uint32_t ni, uint32_t nlotes);                                       /* gs_draw.c */
void GsGpu_LcInicio(void);
void GsGpu_LcEstado(int layer, int ctx, const float *consts);
int GsGpu_LcReusa(int layer);
void GsGpu_LcDesenha(int layer, int rapido, const unsigned char *vdados, const void *vident, uint32_t count, LcLote *m);
int GsGpu_LcGuarda(int modo);
void GsGpu_LcConta(uint32_t *c);
void GsGpu_LcRapidos(int prog2, const unsigned char *b, LcLote *l, uint32_t i0, uint32_t n, const unsigned char *vmem, uint32_t base,
                     uint32_t ofst);
uint32_t GsGpu_LcQuadro(void);

/* (BT3_LUTADOR_RAPIDO, gs_draw.c lutador_liga) */
void GsVu1_LutadorRapido(int liga) {
    sLcRapidoV = liga;
}
void GsVu1_LutadorEnxuto(int liga) {
    sLcEnxutoV = liga;
}
void GsGpu_LcEnxLote(int prog2, int layer, const unsigned char *b, LcLote *l, uint32_t i, const unsigned char *vmem, uint32_t base,
                     uint32_t ofst);
void GsGpu_LcEnxRapidos(int prog2, const unsigned char *b, LcLote *l, uint32_t i0, uint32_t n, const unsigned char *vmem, uint32_t base,
                        uint32_t ofst);

/* liga a chave (gs_draw.c, no fim do GsGpu_Init, só com o BT3_VU1_DIRETO); 0 sem memória */
int GsVu1_LutadorLiga(int confere) {
    memset(&sLc, 0, sizeof(sLc));
    sLc.maxEnt = 2048;
    sLc.mascara = 4095;
    sLc.maxLote = 32768;
    sLc.maxCorr = 12288;
    sLc.maxCod = 98304;
    sLc.maxImg = 12288;
    sLc.ent = (LcEntrada *)malloc(sLc.maxEnt * sizeof(LcEntrada));
    sLc.tab = (uint32_t *)malloc((sLc.mascara + 1) * sizeof(uint32_t));
    sLc.lote = (LcLote *)malloc(sLc.maxLote * sizeof(LcLote));
    sLc.corr = (LcCorrida *)malloc(sLc.maxCorr * sizeof(LcCorrida));
    sLc.cod = (LcCodigo *)malloc(sLc.maxCod * sizeof(LcCodigo));
    sLc.img = (LcImagem *)malloc(sLc.maxImg * sizeof(LcImagem));
    if (sLc.ent == NULL || sLc.tab == NULL || sLc.lote == NULL || sLc.corr == NULL || sLc.cod == NULL || sLc.img == NULL) {
        free(sLc.ent);
        free(sLc.tab);
        free(sLc.lote);
        free(sLc.corr);
        free(sLc.cod);
        free(sLc.img);
        memset(&sLc, 0, sizeof(sLc));
        return 0;
    }
    lc_zera(&sLc);
    sLcConfere = confere;
    gGsCenarioCadeia |= 2;
    return 1;
}

/* os bytes das áreas (o diário do init) */
unsigned GsVu1_LutadorBytes(void) {
    return (unsigned)(sLc.maxEnt * sizeof(LcEntrada) + (sLc.mascara + 1) * sizeof(uint32_t) + sLc.maxLote * sizeof(LcLote) +
                      sLc.maxCorr * sizeof(LcCorrida) + sLc.maxCod * sizeof(LcCodigo) + sLc.maxImg * sizeof(LcImagem));
}

/* (a conferência) o estado de antes da repetição e o que ela deixou */
static struct {
    LcEntrada *e;
    LcVariante *v;
    GsState gs0, gsR;
    uint32_t top, tops, dbf, itop, hle, kicks, lotes0;
    uint32_t topR, topsR, dbfR, itopR;
    uint64_t memR;
    unsigned char img[LC_QW * 16]; /* (o conteúdo de antes das quadwords que a repetição reescreveu) */
} sLcC;

static int lc_conferindo(void) {
    return sLcC.e != NULL;
}

/* o motivo de não repetir agora (sLcN.cond), ou -1 */
static int lc_condicao(int limpo) {
    if (!limpo) return 0;
    if (!sCcVu1On || !GsGpu_Enabled() || VU_ENV_INTERP != NULL || VU_ENV_DUMP != NULL || VU_ENV_CALLS != NULL) return 1;
    if (GS_NO_PICTURE) return 2;
    if (vu.dbf != 0 || vu.tops != vu.base) return 3;
    if (vu.cl != vu.wl || vu.mode != 0) return 4;
    return -1;
}

/* a entrada volta a vazia (a cadeia mudou): compila de novo; o que ela tinha nas áreas fica perdido até elas zerarem */
static void lc_limpa(LcEntrada *e) {
    const uint32_t *c = e->cadeia;
    memset(e, 0, sizeof(*e));
    e->cadeia = c;
}

/* as constantes do hle_program2, as mesmas contas */
static void lc_constantes2(float *consts) {
    memset(consts, 0, 96 * sizeof(float));
    memcpy(&consts[0], &vu.mem[0], 10 * 16);
    memcpy(&consts[56], &vu.mem[11 * 16], 4 * 16);
    memcpy(&consts[88], &vu.mem[10 * 16], 16);
}

/* os lotes, por corrida: o que o hle_program0 (prog2 = 0) ou o hle_program2 manda ao GS e os desenhos */
/* (BT3_LUTADOR_ENXUTO) o lc_emite com o A+D das duas camadas num Gs_Gif só, tirado da corrida compilada, e cada lote pelo
   GsGpu_LcEnxLote / GsGpu_LcEnxRapidos (gs_draw.c). A ordem do que vai ao GS e aos desenhos é a do hle_program0, fora o
   TEX0 da camada 1, escrito antes do PRIM e do desenho da camada 0, que não o leem (lutador_cadeia.h, lc_pacote_ad). */
static void lc_emite_enxuto(const LcEntrada *e, const LcVariante *v, int prog2, const unsigned char *b, const float *c2) {
    const LcCorrida *c = &sLc.corr[e->corridas];
    LcLote *l = &sLc.lote[e->lotes];
    const unsigned char *vm = (const unsigned char *)vu.mem;
    uint64_t pkt[8];
    uint32_t k, j;
    int rapido;

    GsGpu_LcInicio();
    for (k = 0; k < e->ncorridas; k++) {
        lc_pacote_ad(&c[k], pkt, prog2 ? 1 : 2);
        for (j = 0; j < c[k].nlotes; j++) {
            const uint32_t i = c[k].lote + j;
            if (!prog2) {
                Gs_Gif((const uint8_t *)pkt, 4); /* the TEX0 of both layers */
                Gs_RegWrite(0, lc_prim(&c[k], 0));
                GsGpu_LcEstado(0, lc_ctx(&c[k], 0), (const float *)vu.mem);
                GsGpu_LcEnxLote(0, 0, b, l, i, vm, v->base, v->ofst);
                Gs_RegWrite(0, lc_prim(&c[k], 1));
                GsGpu_LcEstado(1, lc_ctx(&c[k], 1), (const float *)vu.mem);
                GsGpu_LcEnxLote(0, 1, b, l, i, vm, v->base, v->ofst);
            } else {
                Gs_Gif((const uint8_t *)pkt, 2);
                Gs_RegWrite(0, lc_prim(&c[k], 1));
                /* (o contexto do PRIM em vigor: o PRMODECONT das passadas da sombra, como no hle_program2) */
                GsGpu_LcEstado(2, (int)((gGs.prim >> 9) & 1), c2);
                GsGpu_LcEnxLote(1, 2, b, l, i, vm, v->base, v->ofst);
            }
            if (j == 0 && c[k].nlotes > 1) {
                rapido = prog2 ? GsGpu_LcReusa(2) : GsGpu_LcReusa(0) && GsGpu_LcReusa(1);
                sLcN.rapidas += (uint32_t)rapido;
                if (rapido) { /* o resto da corrida de uma vez */
                    GsGpu_LcEnxRapidos(prog2, b, l, i + 1, c[k].nlotes - 1, vm, v->base, v->ofst);
                    break;
                }
            }
        }
    }
}

static void lc_emite(const LcEntrada *e, const LcVariante *v, int prog2, const unsigned char *b, const float *c2) {
    const LcCorrida *c = &sLc.corr[e->corridas];
    LcLote *l = &sLc.lote[e->lotes];
    uint64_t pkt[4], tg;
    uint32_t k, j, i;
    int layer, rapido;

    GsGpu_LcInicio();
    for (k = 0; k < e->ncorridas; k++) {
        rapido = 0;
        for (j = 0; j < c[k].nlotes; j++) {
            LcLote *x = &l[c[k].lote + j];
            const unsigned char *h = b + x->off;
            /* (o lote i da cadeia fica no TOP do MSCNT i: BASE nos pares, BASE + OFFSET nos ímpares) */
            i = c[k].lote + j;
            {
                const uint32_t t = (v->base + ((i & 1) ? v->ofst : 0)) & 0x3FF;
                const void *vid = &vu.mem[(t + LC_CAB) * 16];
                if (!prog2) {
                    for (layer = 0; layer < 2; layer++) {
                        if (!rapido) {
                            memcpy(pkt, h, 16);
                            memcpy(pkt + 2, h + 16 * (1 + layer), 16);
                            Gs_Gif((const uint8_t *)pkt, 2); /* the layer's TEX0 */
                            memcpy(&tg, h + 16 * (3 + layer), 8);
                            Gs_RegWrite(0, (PS2_PKT64(tg) >> 47) & 0x7FF); /* PRIM from the tag */
                            GsGpu_LcEstado(layer, (int)((PS2_PKT64(tg) >> 56) & 1), (const float *)vu.mem);
                        }
                        GsGpu_LcDesenha(layer, rapido, b + x->voff, vid, x->count, x);
                    }
                } else {
                    if (!rapido) {
                        memcpy(pkt, h, 32);
                        Gs_Gif((const uint8_t *)pkt, 2);
                        memcpy(&tg, h + 64, 8);
                        Gs_RegWrite(0, (PS2_PKT64(tg) >> 47) & 0x7FF);
                        /* (o contexto do PRIM em vigor: o PRMODECONT das passadas da sombra, como no hle_program2) */
                        GsGpu_LcEstado(2, (int)((gGs.prim >> 9) & 1), c2);
                    }
                    GsGpu_LcDesenha(2, rapido, b + x->voff, vid, x->count, x);
                }
            }
            if (j == 0 && c[k].nlotes > 1) {
                rapido = prog2 ? GsGpu_LcReusa(2) : GsGpu_LcReusa(0) && GsGpu_LcReusa(1);
                sLcN.rapidas += (uint32_t)rapido;
                if (rapido && sLcRapidoV) { /* (BT3_LUTADOR_RAPIDO) o resto da corrida de uma vez */
                    GsGpu_LcRapidos(prog2, b, l, c[k].lote + 1, c[k].nlotes - 1, (const unsigned char *)vu.mem, v->base, v->ofst);
                    break;
                }
            }
        }
    }
}

int GsVu1_LutadorCadeia(const uint32_t *cadeia, int tte) {
    const int prog2 = sProgSize != 127;
    LcEntrada *e;
    LcVariante *v;
    const LcImagem *im;
    const unsigned char *b = (const unsigned char *)cadeia;
    float c2[96];
    uint32_t k, r, quadro;
    int m, vi, nova;

    sLcN.chamadas[prog2]++;
    m = lc_condicao(gGsVifLimpo);
    if (m >= 0) {
        sLcN.cond[m]++;
        return 0;
    }
    e = lc_acha(&sLc, cadeia);
    if (e != NULL && e->recusa != LC_OK) {
        if (memcmp(cadeia, e->tag, 16) == 0 && e->tte == (uint32_t)(tte != 0)) {
            sLcN.recusadas++;
            sLcN.motivo[e->recusa]++;
            return 0;
        }
        lc_limpa(e); /* (a etiqueta mudou: compila de novo, abaixo) */
    }
    quadro = sLcRapidoV ? GsGpu_LcQuadro() : 0;
    if (e != NULL && e->nlotes != 0) {
        const int verifica = lc_precisa_verificar(e, quadro); /* (BT3_LUTADOR_RAPIDO: uma vez por quadro; sem a chave, sempre) */
        sLcN.verificadas += (uint32_t)verifica;
        sLcN.verifPoupadas += (uint32_t)!verifica;
        if (e->tte != (uint32_t)(tte != 0) || (verifica && !lc_verifica(&sLc, e))) {
            sLcN.mudaram++;
            lc_limpa(e);
        } else {
            e->verificada = quadro;
        }
    }
    if (e == NULL) {
        e = lc_nova(&sLc, cadeia);
        if (e == NULL) {
            sLcN.zeradas++;
            lc_zera(&sLc);
            e = lc_nova(&sLc, cadeia);
        }
        if (e == NULL) {
            sLcN.semEntrada++;
            return 0;
        }
    }
    if (e->nlotes == 0) {
        r = lc_compila(&sLc, e, 0, vu.base, vu.ofst, tte);
        if (r == LC_GRANDE) {
            sLcN.zeradas++;
            lc_zera(&sLc);
            e = lc_nova(&sLc, cadeia);
            r = e == NULL ? LC_GRANDE : lc_compila(&sLc, e, 0, vu.base, vu.ofst, tte);
            if (r == LC_GRANDE) {
                sLcN.semEntrada++;
                if (e != NULL) {
                    e->recusa = LC_GRANDE;
                    memcpy(e->tag, cadeia, 16);
                    e->tte = (uint32_t)(tte != 0);
                }
                return 0;
            }
        }
        if (r != LC_OK) {
            sLcN.motivo[r]++;
            e->quadroRecusa = gGsFrame;
            return 0;
        }
        sLcN.compiladas++;
        e->verificada = quadro;
    }
    vi = lc_variante(e, vu.base, vu.ofst, &nova);
    if (nova) {
        r = lc_compila(&sLc, e, (uint32_t)vi, vu.base, vu.ofst, tte);
        if (r == LC_GRANDE) { /* (as áreas cheias: tudo recomeça; esta vez pelo caminho normal) */
            sLcN.zeradas++;
            lc_zera(&sLc);
            return 0;
        }
        sLcN.variantes++;
    }
    v = &e->var[vi];
    if (v->recusa != LC_OK) {
        sLcN.recusadas++;
        sLcN.motivo[v->recusa]++;
        return 0;
    }
    if (!GsGpu_LcCabe(e->nv, e->ni, e->nlotes)) {
        sLcN.semEspaco++;
        return 0;
    }
    im = &sLc.img[v->imagem];
    if (sLcConfere) {
        if (!GsGpu_CcSombra(-1, 2 * e->nv, 2 * e->ni, 2 * e->nlotes)) { /* (a sombra não comporta esta cadeia: só repete) */
            sLcN.naoConferidas++;
        } else {
            sLcC.e = e;
            sLcC.v = v;
            sLcC.gs0 = gGs;
            sLcC.top = vu.top;
            sLcC.tops = vu.tops;
            sLcC.dbf = vu.dbf;
            sLcC.itop = vu.itop;
            sLcC.hle = sHle;
            sLcC.kicks = sStatKicks;
            sLcC.lotes0 = gGsVu1Lotes[0][0];
            for (k = 0; k < v->nimagem; k++) {
                memcpy(&sLcC.img[im[k].vu * 16], &vu.mem[im[k].vu * 16], im[k].nq * 16);
            }
            GsGpu_CcColeta(1);
            GsGpu_LcGuarda(0);
        }
    }
    if (prog2) {
        lc_constantes2(c2);
    }
    if (sLcEnxutoV) {
        lc_emite_enxuto(e, v, prog2, b, c2); /* (BT3_LUTADOR_ENXUTO) */
    } else {
        lc_emite(e, v, prog2, b, c2);
    }
    /* o estado que a cadeia deixa */
    vu.top = v->top;
    vu.tops = v->tops;
    vu.dbf = v->dbf;
    vu.itop = vu.itops;
    for (k = 0; k < v->nimagem; k++) {
        memcpy(&vu.mem[im[k].vu * 16], b + im[k].off, im[k].nq * 16);
    }
    GsVu1_OrigemInvalida(); /* (BT3_VISTAS_UNICO: a vu.mem escrita fora dos Unpack) */
    sHle += e->nlotes;
    sStatKicks += e->nlotes;
    gGsVu1Lotes[0][0] += e->nlotes;
    sLcN.repetidas[prog2]++;
    sLcN.lotes[prog2] += e->nlotes;
    sLcN.corridas[prog2] += e->ncorridas;
    if (sLcConfere && sLcC.e == e) {
        GsGpu_CcColeta(0);
        GsGpu_LcGuarda(1);
        sLcC.gsR = gGs;
        sLcC.topR = vu.top;
        sLcC.topsR = vu.tops;
        sLcC.dbfR = vu.dbf;
        sLcC.itopR = vu.itop;
        sLcC.memR = cc_mem_soma();
        /* de volta ao estado de antes, e o caminho normal na sombra das listas */
        gGs = sLcC.gs0;
        vu.top = sLcC.top;
        vu.tops = sLcC.tops;
        vu.dbf = sLcC.dbf;
        vu.itop = sLcC.itop;
        sHle = sLcC.hle;
        sStatKicks = sLcC.kicks;
        gGsVu1Lotes[0][0] = sLcC.lotes0;
        for (k = 0; k < v->nimagem; k++) {
            memcpy(&vu.mem[im[k].vu * 16], &sLcC.img[im[k].vu * 16], im[k].nq * 16);
        }
        GsVu1_OrigemInvalida();
        GsGpu_CcSombra(1, 2 * e->nv, 2 * e->ni, 2 * e->nlotes);
        return 2;
    }
    return 1;
}

/* (a conferência) depois do RET da cadeia que foi pelo caminho normal na sombra: as listas da sombra contra a coleta da
   repetição, o estado final contra o da repetição e a memória do estado do desenho; as divergências contadas por tipo */
static void lc_fim(void) {
    int d = GsGpu_CcSombra(0, 0, 0, 0); /* bits: 0 os desenhos, 1 os vértices, 2 os índices da repetição */
    if (memcmp(&gGs, &sLcC.gsR, sizeof(gGs)) != 0) d |= 8;
    if (vu.top != sLcC.topR || vu.tops != sLcC.topsR || vu.dbf != sLcC.dbfR || vu.itop != sLcC.itopR) d |= 16;
    if (GsGpu_LcGuarda(2)) d |= 32;
    if (cc_mem_soma() != sLcC.memR) d |= 64;
    sLcN.conferidas++;
    if (d != 0) {
        int k;
        sLcN.divergencias++;
        for (k = 0; k < 7; k++) {
            if (d & (1 << k)) sLcN.div[k]++;
        }
    }
    sLcC.e = NULL;
}

/* o trecho no diário (gs_draw.c, GsDraw_DesenhoResumo), por quadro */
void GsVu1_LutadorResumo(unsigned quadros) {
    extern void Diario_Escrever(const char *formato, ...);
    double q = quadros ? (double)quadros : 1.0;
    uint32_t c[8];
    if (!(gGsCenarioCadeia & 2)) {
        return;
    }
    GsGpu_LcConta(c);
    Diario_Escrever("gs: lutadores (BT3_LUTADOR_CADEIA): %u quadros; por quadro, programa 0: %.1f CALLs, %.1f repetidos (%.1f "
                    "lotes em %.1f corridas); programa 2: %.1f CALLs, %.1f repetidos (%.1f lotes em %.1f corridas); %.1f corridas "
                    "sem refazer o estado; desenhos %.1f (%.1f sem refazer o estado, %.1f estados pedidos), lotes gravados %.1f e "
                    "reaproveitados %.1f, juntados ao anterior %.1f; %.2f compilados, %.2f variantes, %.2f que mudaram, %.2f "
                    "recusados, fora das condi\303\247\303\265es: VIF %u, VU1/GPU %u, sem imagem %u, double buffer %u, Unpack %u; "
                    "%.2f sem espa\303\247o no quadro; recusas: RET %u, c\303\263digo %u, truncada %u, lote %u, origem %u, "
                    "constantes %u, grande %u, cabe\303\247alho %u, vazia %u, relativo %u, variante %u; %u entradas, %u vezes "
                    "zeradas, %u sem entrada",
                    quadros, sLcN.chamadas[0] / q, sLcN.repetidas[0] / q, sLcN.lotes[0] / q, sLcN.corridas[0] / q,
                    sLcN.chamadas[1] / q, sLcN.repetidas[1] / q, sLcN.lotes[1] / q, sLcN.corridas[1] / q, sLcN.rapidas / q,
                    c[0] / q, c[1] / q, c[2] / q, c[3] / q, c[4] / q, c[5] / q, sLcN.compiladas / q, sLcN.variantes / q,
                    sLcN.mudaram / q, sLcN.recusadas / q, sLcN.cond[0], sLcN.cond[1], sLcN.cond[2], sLcN.cond[3], sLcN.cond[4],
                    sLcN.semEspaco / q, sLcN.motivo[LC_NAO_RET], sLcN.motivo[LC_CODIGO], sLcN.motivo[LC_TRUNCADA],
                    sLcN.motivo[LC_LOTE], sLcN.motivo[LC_ORIGEM], sLcN.motivo[LC_CONSTANTES], sLcN.motivo[LC_GRANDE],
                    sLcN.motivo[LC_CABECALHO], sLcN.motivo[LC_VAZIA], sLcN.motivo[LC_RELATIVO], sLcN.motivo[LC_VARIANTE],
                    sLc.nEnt, sLcN.zeradas, sLcN.semEntrada);
    if (sLcRapidoV) {
        Diario_Escrever("gs: lutadores, BT3_LUTADOR_RAPIDO: por quadro %.1f estados pela mem\303\263ria por chave e %.1f pelo "
                        "draw_state completo; %.1f verifica\303\247\303\265es da cadeia e %.1f poupadas (j\303\241 "
                        "verificada no quadro)", c[6] / q, c[7] / q, sLcN.verificadas / q, sLcN.verifPoupadas / q);
    }
    if (sLcConfere) {
        Diario_Escrever("gs: lutadores: confer\303\252ncia total (BT3_LUTADOR_CADEIA_CONFERE): %u repeti\303\247\303\265es "
                        "conferidas contra o caminho normal, %u diverg\303\252ncias (desenhos %u, v\303\251rtices %u, \303\255ndices "
                        "%u, GS %u, double buffer %u, estado do desenho %u, mem\303\263ria da VU1 %u), %u n\303\243o conferidas (a "
                        "sombra pequena)", sLcN.conferidas, sLcN.divergencias, sLcN.div[0], sLcN.div[1], sLcN.div[2],
                        sLcN.div[3], sLcN.div[4], sLcN.div[5], sLcN.div[6], sLcN.naoConferidas);
    }
    memset(&sLcN, 0, sizeof(sLcN));
}
#endif

void GsVu1_FrameEnd(void) {
    int k, i;

    if (getenv("BT3_GS_VERBOSE") != NULL && (gGsFrame < 4 || gGsFrame % 60 == 0)) {
        fprintf(stderr, "vu1: frame %u: %u interpreted runs, %u instructions, %u kicks; %u calls served by shaders\n", gGsFrame, sStatRuns, sStatInstr, sStatKicks, sHle);
        for (k = 0; k < 16 && sProg[k].size != 0; k++) {
            fprintf(stderr, "vu1:   program of %u instructions: %u runs, %u instructions (%u%%), %u kicks\n", sProg[k].size, sProg[k].runs,
                    sProg[k].instr, sStatInstr ? sProg[k].instr * 100 / sStatInstr : 0, sProg[k].kicks);
        }
    }
#ifdef BT3_TESTE_VU1
    if (sConta > 0) {
        uint32_t q, pend = 0;
        for (q = 0; q < 1024; q++) {
            pend += sPend[q];
        }
        fprintf(stderr, "vu1 unpack: quadro %u: v4 %u em %u chamadas, lidos %u, perdidos %u, pendentes no fim %u, origem repetida %u, "
                        "outros caminhos %u\n", gGsFrame, sCt[0], sCt[3], sCt[1], sCt[2], pend, sCt[4], sCt[5]);
        memset(sCt, 0, sizeof(sCt));
        memset(sVisto, 0, sizeof(sVisto));
        sVistos = 0;
    }
#endif
    sStatRuns = sStatInstr = sStatKicks = 0;
    sHle = 0;
    memset(sProg, 0, sizeof(sProg));
    for (k = 0; k < 2; k++) {
        for (i = 0; i < 128; i++) {
            if (sUnknown[k][i] != 0) {
#ifdef PORT_X360
                gGsVu1InstrDesc += sUnknown[k][i];
#endif
                fprintf(stderr, "vu1: unimplemented %s instruction %s%02x, %u times\n", k ? "lower" : "upper", i >= 64 ? "special " : "", i & 63, sUnknown[k][i]);
                sUnknown[k][i] = 0;
            }
        }
    }
}
