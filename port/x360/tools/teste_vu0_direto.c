/* (BT3_VU0_DIRETO) EftAura_GetNodeFade e Mtx_MulVec4 com a chave contra os da base (Ant_), compilado por
 * teste_vu0_direto.py, sem dados do jogo. O GetNodeFade vem do próprio src/battle/eft_n.c: o ramo PORT_X360 (o
 * novo) e o outro (o de antes, com o Vec4_Sub e o Vec3_LengthSq da base).
 *   teste_vu0_direto CASOS CHAVE [ALVO_ESTRAGADO]
 * Chave 0, 1 e 2: o retorno do GetNodeFade, a saída do Mtx_MulVec4 (com sobreposição total e parcial) e o estado
 * da VU0 iguais aos da base; na chave 2 nenhuma divergência contada no diário. Sai com 1 e "FALHA" na primeira
 * diferença; ALVO_ESTRAGADO estraga a cópia daquele nome. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <fenv.h>
#include "port/vu0_a.h"
#include "vu0_nativo.h"

typedef struct { float x, y, z, w; } V4;
struct Prm { char pad[0x18]; float unk18; };
struct Prm sPrm, *gEftAuraPrm = &sPrm;
extern float EftAura_GetNodeFade(int, V4 *, V4 *, float);
extern float Ant_EftAura_GetNodeFade(int, V4 *, V4 *, float);
extern void Mtx_MulVec4(V4 *, V4 *, V4 *);
extern void Ant_Mtx_MulVec4(V4 *, V4 *, V4 *);
extern RefVu0State Ant_gRefVu0;

static unsigned sDivergencias, sLinhas;
void Diario_Escrever(const char *f, ...) {
    char linha[300];
    va_list ap;
    va_start(ap, f);
    vsnprintf(linha, sizeof linha, f, ap);
    va_end(ap);
    sLinhas++;
    if (strstr(linha, "DIVERG")) {
        sDivergencias++;
        if (sDivergencias <= 3) printf("diário: %s\n", linha);
    }
}
static float flt(uint32_t u) { float x; memcpy(&x, &u, 4); return x; }
static uint32_t bts(float x) { uint32_t u; memcpy(&u, &x, 4); return u; }
uint32_t RefVu0_DivBits(uint32_t x, uint32_t y) {
    if ((y & 0x7FFFFFFFu) == 0) return ((x ^ y) & 0x80000000u) | 0x7F7FFFFFu;
    return bts(flt(x) / flt(y));
}
/* o gancho da matriz do 360 (float360.c) */
int Port_FastMtxApply(const uint32_t *r, const uint32_t *v, uint32_t *out) { return Vn_MtxApply(r, v, out); }
uint32_t Port_FastAdd(uint32_t a, uint32_t b) { return bts(flt(a) + flt(b)); }
uint32_t Port_FastMul(uint32_t a, uint32_t b) { return bts(flt(a) * flt(b)); }

/* -Wl,--wrap: quantas vezes o núcleo aceitou (o teste tem de exercitar aceitas e recusadas) */
static unsigned sDistOk, sDistNao;
extern int __real_Vn_Dist2(const VnBits *, const VnBits *, int, const VnBits *, VnBits *);
int __wrap_Vn_Dist2(const VnBits *p, const VnBits *n, int k, const VnBits *u, VnBits *o) {
    int r = __real_Vn_Dist2(p, n, k, u, o);
    if (r) sDistOk++; else sDistNao++;
    return r;
}

static const char *estraga;
static unsigned estado = 0x2545f491u;
static unsigned rnd(void) { estado ^= estado << 13; estado ^= estado >> 17; estado ^= estado << 5; return estado; }
static const uint32_t limites[] = {0, 0x80000000, 1, 0x80000001, 0x7fffff, 0x807fffff, 0x800000, 0x7f7fffff,
    0xff7fffff, 0x7f800000, 0xff800000, 0x7fc00001, 0xffc00002, 0x7f800001, 0x3f800000, 0xbf800000, 0x5f000000,
    0x1f800000, 0x20000001};
static int sModo;
static uint32_t numero(void) {
    unsigned k = rnd() % 16;
    if (sModo == 0 && k < 3) k = 3 + rnd() % 13; /* metade dos casos sem limites: o núcleo aceita */
    if (k == 0) return rnd();
    if (k == 1 || k == 2) return limites[rnd() % (sizeof limites / sizeof *limites)];
    if (k < 6) return (rnd() & 0x807fffff) | ((1 + rnd() % 254) << 23);
    return (rnd() & 0x807fffff) | ((122 + rnd() % 12) << 23); /* posições perto de 1 a 1000 */
}
static void falha(const char *nome, unsigned caso, const void *a, const void *b, size_t n) {
    const uint32_t *x = a, *y = b;
    size_t k;
    for (k = 0; k < n / 4 && x[k] == y[k]; k++) {}
    printf("FALHA %s caso %u palavra %u: %08x != %08x\n", nome, caso, (unsigned)k, k < n / 4 ? x[k] : 0,
           k < n / 4 ? y[k] : 0);
    exit(1);
}
static void confere(const char *nome, unsigned caso, void *a, const void *b, size_t n) {
    if (estraga && !strcmp(estraga, nome)) ((uint32_t *)a)[0] ^= 1u;
    if (memcmp(a, b, n)) falha(nome, caso, a, b, n);
}

int main(int argc, char **argv) {
    unsigned n = argc > 1 ? (unsigned)strtoul(argv[1], 0, 10) : 200000, caso;
    int chave = argc > 2 ? atoi(argv[2]) : 1;
    estraga = argc > 3 ? argv[3] : NULL;
    if (fesetround(FE_TOWARDZERO)) return 2;
    gVnDireto = chave;
    for (caso = 0; caso < n; caso++) {
        V4 memN[12], memA[12], *pos;
        float rn, ra, escala;
        int k, o, m, v;
        sModo = (int)(rnd() % 2);
        /* o estado da VU0: vf3.x é 1.0 no jogo, às vezes outra coisa aqui */
        for (k = 0; k < 32; k++) {
            int c;
            for (c = 0; c < 4; c++) gRefVu0.vf[k].u[c] = numero();
        }
        if (rnd() % 4) gRefVu0.vf[3].u[0] = 0x3f800000;
        Ant_gRefVu0 = gRefVu0;
        for (k = 0; k < 12; k++) {
            uint32_t *u = (uint32_t *)&memN[k];
            u[0] = numero(); u[1] = numero(); u[2] = numero(); u[3] = numero();
        }
        memcpy(memA, memN, sizeof memN);
        sPrm.unk18 = flt(rnd() % 3 ? 0x3f400000 : numero());
        escala = flt(rnd() % 3 ? 0x3f800000 : numero());
        pos = &memN[8 + rnd() % 4];
        rn = EftAura_GetNodeFade(0, pos, memN, escala);
        ra = Ant_EftAura_GetNodeFade(0, &memA[pos - memN], memA, escala);
        confere("GetNodeFade", caso, &rn, &ra, 4);
        confere("GetNodeFade memória", caso, memN, memA, sizeof memN);
        /* Mtx_MulVec4: destino solto, igual a v ou dentro da matriz (linha a linha) */
        m = (int)(rnd() % 9);
        v = (int)(rnd() % 12);
        o = rnd() % 3 == 0 ? v : (int)(rnd() % 12);
        Mtx_MulVec4(&memN[o], &memN[m], &memN[v]);
        Ant_Mtx_MulVec4(&memA[o], &memA[m], &memA[v]);
        confere("Mtx_MulVec4", caso, memN, memA, sizeof memN);
        confere("estado", caso, &gRefVu0, &Ant_gRefVu0, sizeof gRefVu0);
    }
    if (chave == 2 && sDivergencias) {
        printf("FALHA conferência: %u divergências contadas no diário\n", sDivergencias);
        return 1;
    }
    if (chave && (sDistOk < n / 10 || sDistNao == 0)) {
        printf("FALHA cobertura: distâncias aceitas %u, recusadas %u\n", sDistOk, sDistNao);
        return 1;
    }
    printf("tudo certo: chave %d, %u casos; distâncias aceitas %u, recusadas %u; divergências %u, linhas do diário %u\n",
           chave, n, sDistOk, sDistNao, sDivergencias, sLinhas);
    return 0;
}
