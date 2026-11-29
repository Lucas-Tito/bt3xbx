/* (BT3_VU0_DIRETO2) As funções de vu0_b.c que a chave faz direto e o EftAura_GetNodeFade com as raízes novas, contra
 * as da base (Ant_), compilado por teste_vu0_direto2.py, sem dados do jogo.
 *   teste_vu0_direto2 CASOS CHAVE [ALVO_ESTRAGADO]
 *   teste_vu0_direto2 raizes
 * Chave 0, 1 e 2: saída, retorno e estado da VU0 iguais aos da base, com saída solta e saída sobre a entrada; na chave 2
 * nenhuma divergência contada no diário; na 1 e na 2 cada núcleo aceito em pelo menos um décimo dos casos e recusado
 * em algum; na 0 nenhum chamado. "raizes": as duas raízes pela FPU contra as de referência em todas as mantissas de
 * alguns expoentes (a truncada contra o RefVu0_SqrtBits do vu0_a.c; a ao mais próximo contra o ef_sqrt.c da newlib).
 * Sai com 1 e "FALHA" na primeira diferença; ALVO_ESTRAGADO estraga a cópia daquele nome. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <fenv.h>
#include <math.h>
#include "port/vu0_a.h"
#include "vu0_nativo.h"

typedef struct { float x, y, z, w; } V4;
typedef struct { int x, y, z, w; } I4;
struct Prm { char pad[0x18]; float unk18; };
struct Prm sPrm, *gEftAuraPrm = &sPrm;
extern float EftAura_GetNodeFade(int, V4 *, V4 *, float);
extern float Ant_EftAura_GetNodeFade(int, V4 *, V4 *, float);
extern void Vec3_Normalize(V4 *, V4 *), Ant_Vec3_Normalize(V4 *, V4 *);
extern int Vu0Cur_ProjectPoint(I4 *, V4 *), Ant_Vu0Cur_ProjectPoint(I4 *, V4 *);
extern float Vec3_Dot(V4 *, V4 *), Ant_Vec3_Dot(V4 *, V4 *);
extern void Vec3_Cross(V4 *, V4 *, V4 *), Ant_Vec3_Cross(V4 *, V4 *, V4 *);
extern void Vec3_Scale(V4 *, V4 *, float), Ant_Vec3_Scale(V4 *, V4 *, float);
extern void Vec4_Scale(V4 *, V4 *, float), Ant_Vec4_Scale(V4 *, V4 *, float);
extern void Vec4_Sub(V4 *, V4 *, V4 *), Ant_Vec4_Sub(V4 *, V4 *, V4 *);
extern RefVu0State Ant_gRefVu0;
extern int Ant_gVnDireto;
extern uint32_t RefVu0_SqrtBits(uint32_t);
extern float Nl_sqrtf(float);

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
/* o float360.c do 360 */
uint32_t RefVu0_DivBits(uint32_t x, uint32_t y) {
    if ((y & 0x7FFFFFFFu) == 0) return ((x ^ y) & 0x80000000u) | 0x7F7FFFFFu;
    return bts(flt(x) / flt(y));
}
int Port_FastMtxApply(const uint32_t *r, const uint32_t *v, uint32_t *out) { return Vn_MtxApply(r, v, out); }
uint32_t Port_FastAdd(uint32_t a, uint32_t b) { return bts(flt(a) + flt(b)); }
uint32_t Port_FastMul(uint32_t a, uint32_t b) { return bts(flt(a) * flt(b)); }

/* -Wl,--wrap: quantas vezes cada núcleo aceitou e recusou */
enum { N_NORM, N_PROJ, N_DOT, N_CRUZ, N_ESC, N_SUB, N_RAIZ, N_NUCLEOS };
static const char *const sNomes[N_NUCLEOS] = {"Vn_Normaliza", "Vn_Projeta", "Vn_Dot3", "Vn_Cruz", "Vn_Escala", "Vn_Sub4",
                                              "Vn_RaizPerto"};
static unsigned sOk[N_NUCLEOS], sNao[N_NUCLEOS], sNaTela;
static int conta(int k, int r) { if (r) sOk[k]++; else sNao[k]++; return r; }
#define EMBRULHO(k, nome, params, args) \
    extern int __real_##nome params; \
    int __wrap_##nome params { return conta(k, __real_##nome args); }
EMBRULHO(N_NORM, Vn_Normaliza, (const VnBits *v, const VnBits *vf, VnBits *o), (v, vf, o))
EMBRULHO(N_DOT, Vn_Dot3, (const VnBits *a, const VnBits *b, const VnBits *u, VnBits *o), (a, b, u, o))
EMBRULHO(N_CRUZ, Vn_Cruz, (const VnBits *a, const VnBits *b, VnBits *o), (a, b, o))
EMBRULHO(N_ESC, Vn_Escala, (const VnBits *v, const VnBits *s, int n, VnBits *o), (v, s, n, o))
EMBRULHO(N_SUB, Vn_Sub4, (const VnBits *a, const VnBits *b, VnBits *o), (a, b, o))
EMBRULHO(N_RAIZ, Vn_RaizPerto, (const VnBits *x, VnBits *o), (x, o))
extern int __real_Vn_Projeta(const VnBits *, const VnBits *, const VnBits *, int *, int *);
int __wrap_Vn_Projeta(const VnBits *c, const VnBits *v, const VnBits *u, int *o, int *t) {
    int r = conta(N_PROJ, __real_Vn_Projeta(c, v, u, o, t));
    if (r && *t) sNaTela++;
    return r;
}

static const char *estraga;
static unsigned estado = 0x9e3779b9u;
static unsigned rnd(void) { estado ^= estado << 13; estado ^= estado >> 17; estado ^= estado << 5; return estado; }
static const uint32_t limites[] = {0, 0x80000000, 1, 0x80000001, 0x7fffff, 0x807fffff, 0x800000, 0x7f7fffff,
    0xff7fffff, 0x7f800000, 0xff800000, 0x7fc00001, 0xffc00002, 0x7f800001, 0x3f800000, 0xbf800000, 0x5f000000,
    0x1f800000, 0x20000001, 0x45800000, 0x00800001, 0x1fffffff};
static int sModo;
static uint32_t numero(void) {
    unsigned k = rnd() % 16;
    if (sModo == 0 && k < 3) k = 3 + rnd() % 13; /* metade dos casos sem limites: os núcleos aceitam */
    if (k == 0) return rnd();
    if (k == 1 || k == 2) return limites[rnd() % (sizeof limites / sizeof *limites)];
    if (k < 6) return (rnd() & 0x807fffff) | ((1 + rnd() % 254) << 23);
    return (rnd() & 0x807fffff) | ((122 + rnd() % 12) << 23); /* perto de 1 a 1000 */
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

/* As raízes em todas as mantissas de alguns expoentes (e dos dois sinais na truncada, que é de |x|). */
static int raizes(void) {
    static const int expoentes[] = {1, 2, 3, 63, 64, 125, 126, 127, 128, 129, 190, 252, 253, 254};
    unsigned e, m, s, n = 0, perto = 0;
    if (fesetround(FE_TONEAREST)) return 2;
    /* a referência é a do console: o cl calcula o "one - tiny" do ef_sqrt.c na compilação (nl_ef_sqrt.obj não tem a
       subtração: q += q & 1), e o gcc sem -frounding-math também; então ela arredonda ao mais próximo */
    for (m = 0; m < (1u << 23); m += 4099) {
        float x = flt((127u << 23) | m), r = (float)sqrt((double)x);
        if (bts(Nl_sqrtf(x)) != bts(r)) {
            printf("FALHA referência: o ef_sqrt.c deste teste não arredonda ao mais próximo (%08x: %08x, perto %08x); "
                   "compilar sem -frounding-math, como o cl dobra a conta\n", bts(x), bts(Nl_sqrtf(x)), bts(r));
            return 1;
        }
    }
    if (fesetround(FE_TOWARDZERO)) return 2;
    for (e = 0; e < sizeof expoentes / sizeof *expoentes; e++) {
        for (m = 0; m < (1u << 23); m++) {
            uint32_t x = ((uint32_t)expoentes[e] << 23) | m, a, b;
            float f = flt(x), g;
            for (s = 0; s < 2; s++) {
                uint32_t xs = x | (s << 31);
                Vn_RaizTruncaBits(&xs, &a);
                b = RefVu0_SqrtBits(xs);
                if (estraga && !strcmp(estraga, "raiz truncada") && n == 77) a ^= 1u;
                if (a != b) { printf("FALHA raiz truncada %08x: %08x != %08x\n", xs, a, b); return 1; }
                n++;
            }
            g = Nl_sqrtf(f);
            if (!Vn_RaizPerto(&x, &a)) { printf("FALHA raiz ao mais próximo recusou %08x\n", x); return 1; }
            if (estraga && !strcmp(estraga, "raiz perto") && perto == 77) a ^= 1u;
            if (a != bts(g)) { printf("FALHA raiz ao mais próximo %08x: %08x != %08x\n", x, a, bts(g)); return 1; }
            perto++;
        }
    }
    /* a truncada com expoente 0 (zero e denormais dos dois sinais) dá +0 */
    for (m = 0; m < (1u << 23); m += 7) {
        uint32_t x = m | ((m & 1) << 31), a;
        Vn_RaizTruncaBits(&x, &a);
        if (a != RefVu0_SqrtBits(x)) { printf("FALHA raiz truncada %08x\n", x); return 1; }
    }
    printf("tudo certo: raízes, %u truncadas e %u ao mais próximo\n", n, perto);
    return 0;
}

int main(int argc, char **argv) {
    unsigned n = argc > 1 ? (unsigned)strtoul(argv[1], 0, 10) : 200000, caso, k;
    int chave = argc > 2 ? atoi(argv[2]) : 1;
    estraga = argc > 3 ? argv[3] : NULL;
    if (argc > 1 && !strcmp(argv[1], "raizes")) {
        estraga = argc > 2 ? argv[2] : NULL;
        return raizes();
    }
    if (fesetround(FE_TOWARDZERO)) return 2;
    /* chave 3: a conferência com BT3_VU0_DIRETO2_ESTRAGA, que tem de contar divergências */
    gVnDireto2Estraga = chave == 3;
    if (chave == 3) chave = 2;
    gVnDireto2 = chave;
    for (caso = 0; caso < n; caso++) {
        V4 memN[12], memA[12], *pos;
        I4 iN, iA;
        float rn, ra, s;
        int c, o, a, b, tn, ta;
        sModo = (int)(rnd() % 2);
        /* o estado da VU0: vf0 = (0, 0, 0, 1) e vf3.x = 1.0 no jogo, às vezes outra coisa aqui */
        for (k = 0; k < 32; k++) {
            for (c = 0; c < 4; c++) gRefVu0.vf[k].u[c] = numero();
        }
        if (rnd() % 8) {
            gRefVu0.vf[0].u[0] = gRefVu0.vf[0].u[1] = gRefVu0.vf[0].u[2] = 0;
            gRefVu0.vf[0].u[3] = 0x3f800000;
        }
        if (rnd() % 4) gRefVu0.vf[3].u[0] = 0x3f800000;
        Ant_gRefVu0 = gRefVu0;
        for (k = 0; k < 12; k++) {
            uint32_t *u = (uint32_t *)&memN[k];
            u[0] = numero(); u[1] = numero(); u[2] = numero(); u[3] = numero();
            if (rnd() % 16 == 0) u[0] = u[1] = u[2] = rnd() % 2 ? 0 : (rnd() & 0x803fffff); /* zero e minúsculos */
        }
        if (rnd() % 16 == 0) memset(&memN[rnd() % 12], 0, 16); /* p.w = 0 na projeção */
        memcpy(memA, memN, sizeof memN);
        Ant_gVnDireto = gVnDireto = (int)(rnd() % 2); /* a BT3_VU0_DIRETO, nos dois lados */
        sPrm.unk18 = flt(rnd() % 3 ? 0x3f400000 : numero());
        s = flt(rnd() % 3 ? 0x3f800000 : numero());
        pos = &memN[8 + rnd() % 4];
        rn = EftAura_GetNodeFade(0, pos, memN, s);
        ra = Ant_EftAura_GetNodeFade(0, &memA[pos - memN], memA, s);
        confere("GetNodeFade", caso, &rn, &ra, 4);
        /* saída solta ou sobre uma das entradas */
        a = (int)(rnd() % 12); b = (int)(rnd() % 12);
        o = rnd() % 3 == 0 ? a : rnd() % 3 == 0 ? b : (int)(rnd() % 12);
        Vec3_Normalize(&memN[o], &memN[a]);
        Ant_Vec3_Normalize(&memA[o], &memA[a]);
        confere("Vec3_Normalize", caso, memN, memA, sizeof memN);
        tn = Vu0Cur_ProjectPoint(&iN, &memN[a]);
        ta = Ant_Vu0Cur_ProjectPoint(&iA, &memA[a]);
        confere("Vu0Cur_ProjectPoint", caso, &iN, &iA, sizeof iN);
        confere("Vu0Cur_ProjectPoint tela", caso, &tn, &ta, 4);
        rn = Vec3_Dot(&memN[a], &memN[b]);
        ra = Ant_Vec3_Dot(&memA[a], &memA[b]);
        confere("Vec3_Dot", caso, &rn, &ra, 4);
        o = rnd() % 3 == 0 ? a : rnd() % 3 == 0 ? b : (int)(rnd() % 12);
        Vec3_Cross(&memN[o], &memN[a], &memN[b]);
        Ant_Vec3_Cross(&memA[o], &memA[a], &memA[b]);
        confere("Vec3_Cross", caso, memN, memA, sizeof memN);
        s = flt(numero());
        o = rnd() % 3 == 0 ? a : (int)(rnd() % 12);
        Vec3_Scale(&memN[o], &memN[a], s);
        Ant_Vec3_Scale(&memA[o], &memA[a], s);
        confere("Vec3_Scale", caso, memN, memA, sizeof memN);
        o = rnd() % 3 == 0 ? b : (int)(rnd() % 12);
        Vec4_Scale(&memN[o], &memN[b], s);
        Ant_Vec4_Scale(&memA[o], &memA[b], s);
        confere("Vec4_Scale", caso, memN, memA, sizeof memN);
        o = rnd() % 3 == 0 ? a : rnd() % 3 == 0 ? b : (int)(rnd() % 12);
        Vec4_Sub(&memN[o], &memN[a], &memN[b]);
        Ant_Vec4_Sub(&memA[o], &memA[a], &memA[b]);
        confere("Vec4_Sub", caso, memN, memA, sizeof memN);
        confere("estado", caso, &gRefVu0, &Ant_gRefVu0, sizeof gRefVu0);
    }
    if (chave == 2 && sDivergencias) {
        printf("FALHA conferência: %u divergências contadas no diário\n", sDivergencias);
        return 1;
    }
    for (k = 0; k < N_NUCLEOS; k++) {
        if (chave == 0 ? sOk[k] + sNao[k] != 0 : sOk[k] < n / 10 || sNao[k] == 0) {
            printf("FALHA cobertura: %s aceito %u, recusado %u na chave %d\n", sNomes[k], sOk[k], sNao[k], chave);
            return 1;
        }
    }
    if (chave && sNaTela < n / 100) {
        printf("FALHA cobertura: só %u pontos na tela\n", sNaTela);
        return 1;
    }
    printf("tudo certo: chave %d, %u casos; aceitos/recusados", chave, n);
    for (k = 0; k < N_NUCLEOS; k++) printf(" %s %u/%u", sNomes[k] + 3, sOk[k], sNao[k]);
    printf("; na tela %u; divergências %u, linhas do diário %u\n", sNaTela, sDivergencias, sLinhas);
    return 0;
}
