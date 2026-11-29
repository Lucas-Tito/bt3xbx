/* (BT3_VU0_LUZ) O Mtx_MakeNormalLight lembrado contra o da base (Ant_), compilado por teste_vu0_luz.py, sem dados do
 * jogo.
 *   teste_vu0_luz CASOS CHAVE [ALVO_ESTRAGADO]
 * Cada caso sorteia o modelo inteiro da VU0 (vf, ACC, Q, vi, status, $t0..$t7; vf0 e vf3 às vezes fora do valor do
 * jogo), a BT3_VU0_BLOCOS (0, 1 ou 2, que decide se as flags são escritas) e as três entradas, quase sempre como no
 * desenho dos modelos (a luz de um conjunto pequeno e o vetor zero duas vezes), com a saída solta ou sobre as entradas.
 * Saída, memória e estado inteiro têm de ser iguais aos da base. Chave 0: nenhuma linha "vu0 luz" no diário. Chaves 1 e
 * 2: a última linha do diário (CASOS múltiplo de 2^18) com lembradas e calculadas em pelo menos um décimo e um
 * centésimo; na 2, nenhuma divergência contada. Chave 3: a conferência com BT3_VU0_LUZ_ESTRAGA, que tem de contar.
 * Sai com 1 e "FALHA" na primeira diferença; ALVO_ESTRAGADO ("m" ou "estado") estraga a cópia daquele nome. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <fenv.h>
#include "port/vu0_a.h"
#include "vu0_nativo.h"

extern void Mtx_MakeNormalLight(RefVec4 *m, RefVec4 *l0, RefVec4 *l1, RefVec4 *l2);
extern void Ant_Mtx_MakeNormalLight(RefVec4 *m, RefVec4 *l0, RefVec4 *l1, RefVec4 *l2);
extern RefVu0State Ant_gRefVu0;
extern int Ant_gVnBlocos;

static unsigned sDivergencias, sLinhasLuz, sChamadas, sLembradas, sCalculadas;
void Diario_Escrever(const char *f, ...) {
    char linha[300];
    unsigned a, b, c;
    va_list ap;
    va_start(ap, f);
    vsnprintf(linha, sizeof linha, f, ap);
    va_end(ap);
    if (strstr(linha, "DIVERG")) {
        sDivergencias++;
        if (sDivergencias <= 3) printf("diário: %s\n", linha);
    }
    if (sscanf(linha, "vu0 luz: %u chamadas, %u lembradas, %u calculadas", &a, &b, &c) == 3) {
        sLinhasLuz++;
        sChamadas = a, sLembradas = b, sCalculadas = c;
    }
}
static float flt(uint32_t u) { float x; memcpy(&x, &u, 4); return x; }
static uint32_t bts(float x) { uint32_t u; memcpy(&u, &x, 4); return u; }
/* o float360.c do 360 */
uint32_t RefVu0_DivBits(uint32_t x, uint32_t y) {
    if ((y & 0x7FFFFFFFu) == 0) return ((x ^ y) & 0x80000000u) | 0x7F7FFFFFu;
    return bts(flt(x) / flt(y));
}
int Port_FastMtxApply(const uint32_t *r, const uint32_t *v, uint32_t *out) { return Vn_MtxApply(r, v, out); }
uint32_t Port_FastAdd(uint32_t a, uint32_t b) { return bts(flt(a) + flt(b)); }
uint32_t Port_FastMul(uint32_t a, uint32_t b) { return bts(flt(a) * flt(b)); }

static const char *estraga;
static unsigned estado = 0x2545f491u;
static unsigned rnd(void) { estado ^= estado << 13; estado ^= estado >> 17; estado ^= estado << 5; return estado; }
static const uint32_t limites[] = {0, 0x80000000, 1, 0x80000001, 0x7fffff, 0x807fffff, 0x800000, 0x7f7fffff,
    0xff7fffff, 0x7f800000, 0xff800000, 0x7fc00001, 0xffc00002, 0x7f800001, 0x3f800000, 0xbf800000, 0x5f000000,
    0x1f800000, 0x20000001, 0x45800000, 0x00800001, 0x1fffffff};
static uint32_t numero(void) {
    unsigned k = rnd() % 16;
    if (k == 0) return rnd();
    if (k == 1 || k == 2) return limites[rnd() % (sizeof limites / sizeof *limites)];
    if (k < 6) return (rnd() & 0x807fffff) | ((1 + rnd() % 254) << 23);
    return (rnd() & 0x807fffff) | ((122 + rnd() % 8) << 23); /* direções perto de 1 */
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
    if (estraga && !strcmp(estraga, nome) && caso == 77) ((uint32_t *)a)[0] ^= 1u;
    if (memcmp(a, b, n)) falha(nome, caso, a, b, n);
}

int main(int argc, char **argv) {
    unsigned n = argc > 1 ? (unsigned)strtoul(argv[1], 0, 10) : 262144, caso, k, c;
    int chave = argc > 2 ? atoi(argv[2]) : 1;
    static const RefVec4 zero = {{0, 0, 0, 0}};
    RefVec4 luzes[3], memN[16], memA[16];
    estraga = argc > 3 ? argv[3] : NULL;
    if (fesetround(FE_TOWARDZERO)) return 2;
    gVnLuzEstraga = chave == 3;
    if (chave == 3) chave = 2;
    gVnLuz = chave;
    for (k = 0; k < 3; k++) {
        for (c = 0; c < 4; c++) luzes[k].u[c] = numero();
    }
    for (caso = 0; caso < n; caso++) {
        int a, b, d, o;
        RefVec4 *l[3];
        if (rnd() % 64 == 0) {
            k = rnd() % 3; /* uma luz nova de vez em quando, às vezes só com um componente trocado */
            if (rnd() % 2) {
                luzes[k].u[rnd() % 4] = numero();
            } else {
                for (c = 0; c < 4; c++) luzes[k].u[c] = numero();
            }
        }
        /* o estado da VU0 inteiro, vf0 = (0, 0, 0, 1) e vf3 = (1, 0, 0, 0) quase sempre */
        for (k = 0; k < 32; k++) {
            for (c = 0; c < 4; c++) gRefVu0.vf[k].u[c] = numero();
        }
        if (rnd() % 8) {
            gRefVu0.vf[0].u[0] = gRefVu0.vf[0].u[1] = gRefVu0.vf[0].u[2] = 0;
            gRefVu0.vf[0].u[3] = 0x3f800000;
        }
        if (rnd() % 8) {
            gRefVu0.vf[3].u[0] = 0x3f800000;
            if (rnd() % 8) gRefVu0.vf[3].u[1] = gRefVu0.vf[3].u[2] = gRefVu0.vf[3].u[3] = 0;
        }
        for (c = 0; c < 4; c++) gRefVu0.acc.u[c] = numero();
        gRefVu0.q = numero();
        gRefVu0.status = rnd() & 0xFFF;
        for (k = 0; k < 16; k++) gRefVu0.vi[k] = (uint16_t)rnd();
        for (k = 0; k < 8; k++) {
            for (c = 0; c < 4; c++) gRefVu0.gpr[k].u[c] = rnd() % 4 ? rnd() : numero();
        }
        Ant_gRefVu0 = gRefVu0;
        Ant_gVnBlocos = gVnBlocos = (int)(rnd() % 3);
        for (k = 0; k < 16; k++) {
            for (c = 0; c < 4; c++) memN[k].u[c] = numero();
        }
        /* as entradas em lugares distintos da memória; a saída (quatro linhas) solta ou sobre elas */
        a = (int)(rnd() % 16);
        do b = (int)(rnd() % 16); while (b == a);
        do d = (int)(rnd() % 16); while (d == a || d == b);
        memN[a] = luzes[rnd() % 3];
        if (rnd() % 4) {
            memN[b] = zero;
            memN[d] = zero;
        } else {
            memN[b] = rnd() % 2 ? zero : luzes[rnd() % 3];
            memN[d] = rnd() % 2 ? zero : luzes[rnd() % 3];
        }
        if (rnd() % 64 == 0) memN[a] = zero;
        o = (int)(rnd() % 13);
        memcpy(memA, memN, sizeof memN);
        l[0] = &memN[a], l[1] = &memN[b], l[2] = &memN[d];
        Mtx_MakeNormalLight(&memN[o], l[0], l[1], l[2]);
        Ant_Mtx_MakeNormalLight(&memA[o], &memA[a], &memA[b], &memA[d]);
        confere("m", caso, memN, memA, sizeof memN);
        confere("estado", caso, &gRefVu0, &Ant_gRefVu0, sizeof gRefVu0);
    }
    if (chave == 2 && sDivergencias) {
        printf("FALHA conferência: %u divergências contadas no diário\n", sDivergencias);
        return 1;
    }
    /* a cobertura pela última linha do diário, que sai a cada 2^18 chamadas (os mutantes rodam menos casos) */
    if (chave == 0 ? sLinhasLuz != 0
                   : n % 0x40000 == 0 && (sChamadas != n || sLembradas < n / 10 || sCalculadas < n / 100 ||
                                          sLembradas + sCalculadas != n)) {
        printf("FALHA cobertura: chave %d, %u linhas do diário, %u chamadas, %u lembradas, %u calculadas\n", chave,
               sLinhasLuz, sChamadas, sLembradas, sCalculadas);
        return 1;
    }
    printf("tudo certo: chave %d, %u casos; lembradas %u, calculadas %u; divergências %u\n", chave, n, sLembradas,
           sCalculadas, sDivergencias);
    return 0;
}
