/* (BT3_VU0_BLOCOS) As rotinas de matriz de vu0_a.c com a chave contra as mesmas rotinas da base (Ant_), que
 * executam as instruções uma a uma. Compilado por teste_vu0_blocos.py, sem dados do jogo.
 *   teste_vu0_blocos CASOS CHAVE [PALAVRA_ESTRAGADA]
 * CHAVE 0: o estado inteiro da VU0 igual ao da base (flags inclusive), a regressão da chave desligada.
 * CHAVE 1: as saídas em memória, os retornos e o estado igual menos o status (as flags fora das janelas de
 *          leitura não são calculadas; as leituras de flags têm de dar o mesmo resultado).
 * CHAVE 2: o estado inteiro igual e nenhuma divergência contada pela conferência.
 * Com PALAVRA_ESTRAGADA o comparador estraga a cópia daquele nome e tem de sair com 1.
 * Sai com 1 na primeira diferença, imprimindo "FALHA ...". */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <fenv.h>
#include "port/vu0_a.h"
#include "vu0_nativo.h"

extern RefVu0State Ant_gRefVu0;
#define ANT(nome) extern void Ant_##nome
ANT(Ref_Mtx_Mul)(RefMtx44 *, RefMtx44 *, RefMtx44 *);
ANT(Ref_Mtx_RotateZ)(RefMtx44 *, RefMtx44 *, float);
ANT(Ref_Mtx_RotateX)(RefMtx44 *, RefMtx44 *, float);
ANT(Ref_Mtx_RotateY)(RefMtx44 *, RefMtx44 *, float);
ANT(Ref_Mtx_RotateZXY)(RefMtx44 *, RefMtx44 *, RefVec4 *);
ANT(Ref_Mtx_InverseRT)(RefMtx44 *, RefMtx44 *);
ANT(Ref_Vu0Cur_RotateZ)(float);
ANT(Ref_Vu0Cur_RotateX)(float);
ANT(Ref_Vu0Cur_RotateY)(float);
ANT(Ref_Vu0Cur_RotateZXY)(RefVec4 *);
ANT(Ref_Vu0Cur_MulMtx)(RefMtx44 *);
ANT(Ref_Vu0Cur_MulMtxRev)(RefMtx44 *);
ANT(Ref_Vu0Cur_MulVec4)(RefVec4 *, RefVec4 *);
ANT(Ref_Vu0Cur_MulVec3)(RefVec4 *, RefVec4 *);
ANT(Ref_Vu0Cur_TranslateLocal)(RefVec4 *);
ANT(Ref_Vu0_SinCos)(float);
ANT(Ref_ObjSeam_TransformVtx)(void *, void *, const void *, const void *);
extern int32_t Ant_Ref_IVec4_InGsRange(RefVec4 *);
extern int32_t Ant_Ref_IVec4_InGsRange3(RefVec4 *, RefVec4 *, RefVec4 *);
extern int32_t Ant_Ref_IVec4_InGsRange4(RefVec4 *, RefVec4 *, RefVec4 *, RefVec4 *);
extern void Ref_ObjSeam_TransformVtx(void *, void *, const void *, const void *);

/* O diário da conferência: conta as divergências e as linhas. */
static unsigned sDivergencias, sLinhas;
void Diario_Escrever(const char *f, ...) {
    char linha[400];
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
/* A divisão do 360 (port/x360/src/f2/float360.c), comum aos dois lados. */
static float flt(uint32_t u) { float x; memcpy(&x, &u, 4); return x; }
static uint32_t bts(float x) { uint32_t u; memcpy(&u, &x, 4); return u; }
uint32_t RefVu0_DivBits(uint32_t x, uint32_t y) {
    if ((y & 0x7FFFFFFFu) == 0) return ((x ^ y) & 0x80000000u) | 0x7F7FFFFFu;
    return bts(flt(x) / flt(y));
}

/* -Wl,--wrap=Vn_Bloco: quantos blocos o núcleo aceitou e recusou (o teste tem de exercitar os dois). */
static unsigned sAceitos, sRecusados;
extern int __real_Vn_Bloco(const VnBits *, const VnBits *, const VnBits *, const VnBits *, const VnBits *, int,
                           VnBits *, VnBits *, VnBits *);
int __wrap_Vn_Bloco(const VnBits *r0, const VnBits *r1, const VnBits *r2, const VnBits *r3, const VnBits *v, int n,
                    VnBits *s1, VnBits *s2, VnBits *acc) {
    int ok = __real_Vn_Bloco(r0, r1, r2, r3, v, n, s1, s2, acc);
    if (ok) sAceitos++; else sRecusados++;
    return ok;
}

static const char *estraga;
static int chave;
static unsigned estado = 0x6d2b79f5u;
static unsigned rnd(void) { estado ^= estado << 13; estado ^= estado >> 17; estado ^= estado << 5; return estado; }
static const uint32_t limites[] = {0, 0x80000000, 1, 0x80000001, 0x7fffff, 0x807fffff, 0x800000, 0x800001,
    0x7f7fffff, 0xff7fffff, 0x7f800000, 0x7fc00001, 0x7f800001, 0xff800000, 0x30800000, 0x307fffff, 0xb0800000,
    0x4e800000, 0x4e800001, 0xce800000, 0x3f800000, 0x3f800001, 0x3f7fffff, 0xbf800000, 0x31000000, 0x31800001};
/* Quase sempre na faixa nativa (para o bloco ser aceito e conferido), às vezes nos limites ou em qualquer coisa. */
static int sSoNaFaixa; /* metade dos casos só com números da faixa nativa e zeros, para o bloco ser aceito */
static uint32_t numero(void) {
    unsigned r = rnd(), k = rnd() % 16;
    if (sSoNaFaixa && k < 2) k = 9 + k;
    if (k == 0) return r;
    if (k == 1) return limites[rnd() % (sizeof limites / sizeof *limites)];
    if (k == 2) return 0;
    if (k < 9) return (r & 0x807fffff) | ((97 + rnd() % 61) << 23);   /* 2^-30 .. 2^30 */
    return (r & 0x807fffff) | ((120 + rnd() % 14) << 23);              /* perto de 1 */
}
static float angulo(void) {
    unsigned r = rnd() % 8;
    if (r == 0) return flt(numero());
    return ((float)(int)(rnd() % 20001) - 10000.0f) * 3.14159265f / 10000.0f;
}

static void falha(const char *nome, unsigned caso, const void *a, const void *b, size_t n) {
    const uint32_t *x = a, *y = b;
    size_t k;
    for (k = 0; k < n / 4; k++)
        if (x[k] != y[k]) {
            printf("FALHA %s caso %u palavra %u: %08x != %08x\n", nome, caso, (unsigned)k, x[k], y[k]);
            break;
        }
    if (k == n / 4) printf("FALHA %s caso %u\n", nome, caso);
    exit(1);
}
static void confere(const char *nome, unsigned caso, void *a, const void *b, size_t n) {
    if (estraga && !strcmp(estraga, nome)) ((uint32_t *)a)[n / 4 - 1] ^= 1u;
    if (memcmp(a, b, n)) falha(nome, caso, a, b, n);
}
/* O estado: inteiro nas chaves 0 e 2; sem o status na chave 1. */
static void estados(const char *nome, unsigned caso) {
    RefVu0State x = gRefVu0, y = Ant_gRefVu0;
    char rotulo[80];
    if (chave == 1) x.status = y.status = 0;
    snprintf(rotulo, sizeof rotulo, "%s (estado)", nome);
    confere(rotulo, caso, &x, &y, sizeof x);
}
static void prepara(void) {
    int k, c;
    sSoNaFaixa = rnd() % 2;
    for (k = 0; k < 32; k++)
        for (c = 0; c < 4; c++) gRefVu0.vf[k].u[c] = numero();
    if (rnd() % 2) { /* o boot do jogo: vf0 e os eixos */
        static const uint32_t eixo[4][4] = {{0, 0, 0, 0x3f800000}, {0, 0, 0x3f800000, 0}, {0, 0x3f800000, 0, 0},
                                            {0x3f800000, 0, 0, 0}};
        memcpy(gRefVu0.vf, eixo, sizeof eixo);
    }
    for (c = 0; c < 4; c++) gRefVu0.acc.u[c] = numero();
    gRefVu0.status = rnd();
    gRefVu0.q = numero();
    for (k = 0; k < 16; k++) gRefVu0.vi[k] = (uint16_t)rnd();
    for (k = 0; k < 256; k++)
        for (c = 0; c < 4; c++) gRefVu0.mem[k].u[c] = numero();
    Ant_gRefVu0 = gRefVu0;
}

/* Memória dos argumentos: 16 linhas iguais nos dois lados; os ponteiros caem em linhas sorteadas, com sobreposição
   total ou parcial (de linha em linha) entre destino e entradas. */
#define LINHAS 16
static RefVec4 memN[LINHAS], memA[LINHAS];
static void enche(void) {
    int k, c;
    for (k = 0; k < LINHAS; k++)
        for (c = 0; c < 4; c++) memN[k].u[c] = numero();
    memcpy(memA, memN, sizeof memN);
}
static int linha(int tamanho) { return (int)(rnd() % (unsigned)(LINHAS - tamanho + 1)); }

int main(int argc, char **argv) {
    unsigned n = argc > 1 ? (unsigned)strtoul(argv[1], 0, 10) : 200000, caso, chamadas = 0;
    unsigned porRotina[20] = {0};
    chave = argc > 2 ? atoi(argv[2]) : 1;
    estraga = argc > 3 ? argv[3] : NULL;
    if (fesetround(FE_TOWARDZERO)) return 2;
    gVnBlocos = chave;
    for (caso = 0; caso < n; caso++) {
        int passo, passos = 1 + (int)(rnd() % 8);
        prepara();
        /* Vários passos sobre o mesmo estado: flags velhas de um bloco não podem vazar para uma leitura. */
        for (passo = 0; passo < passos; passo++) {
            int r = (int)(rnd() % 19), d = linha(4), a = linha(4), b = linha(4), e = linha(1), o;
            const char *nome = "?";
            char curto[64];
            int32_t ra = 0, rb = 0;
            float ang = angulo();
            if (caso % 4 == 0) { a = b = d; } /* alias total */
            o = d + (int)(rnd() % 2);
            enche();
            chamadas++;
            porRotina[r]++;
            switch (r) {
#define DUAS(N, chamada_n, chamada_a) case N: nome = #chamada_n; chamada_n; chamada_a; break
            DUAS(0, Ref_Mtx_Mul((RefMtx44 *)&memN[d], (RefMtx44 *)&memN[a], (RefMtx44 *)&memN[b]),
                 Ant_Ref_Mtx_Mul((RefMtx44 *)&memA[d], (RefMtx44 *)&memA[a], (RefMtx44 *)&memA[b]));
            DUAS(1, Ref_Mtx_RotateZ((RefMtx44 *)&memN[d], (RefMtx44 *)&memN[a], ang),
                 Ant_Ref_Mtx_RotateZ((RefMtx44 *)&memA[d], (RefMtx44 *)&memA[a], ang));
            DUAS(2, Ref_Mtx_RotateX((RefMtx44 *)&memN[d], (RefMtx44 *)&memN[a], ang),
                 Ant_Ref_Mtx_RotateX((RefMtx44 *)&memA[d], (RefMtx44 *)&memA[a], ang));
            DUAS(3, Ref_Mtx_RotateY((RefMtx44 *)&memN[d], (RefMtx44 *)&memN[a], ang),
                 Ant_Ref_Mtx_RotateY((RefMtx44 *)&memA[d], (RefMtx44 *)&memA[a], ang));
            DUAS(4, Ref_Mtx_RotateZXY((RefMtx44 *)&memN[d], (RefMtx44 *)&memN[a], &memN[e]),
                 Ant_Ref_Mtx_RotateZXY((RefMtx44 *)&memA[d], (RefMtx44 *)&memA[a], &memA[e]));
            DUAS(5, Ref_Vu0Cur_RotateZ(ang), Ant_Ref_Vu0Cur_RotateZ(ang));
            DUAS(6, Ref_Vu0Cur_RotateX(ang), Ant_Ref_Vu0Cur_RotateX(ang));
            DUAS(7, Ref_Vu0Cur_RotateY(ang), Ant_Ref_Vu0Cur_RotateY(ang));
            DUAS(8, Ref_Vu0Cur_RotateZXY(&memN[e]), Ant_Ref_Vu0Cur_RotateZXY(&memA[e]));
            DUAS(9, Ref_Vu0Cur_MulMtx((RefMtx44 *)&memN[a]), Ant_Ref_Vu0Cur_MulMtx((RefMtx44 *)&memA[a]));
            DUAS(10, Ref_Vu0Cur_MulMtxRev((RefMtx44 *)&memN[a]), Ant_Ref_Vu0Cur_MulMtxRev((RefMtx44 *)&memA[a]));
            DUAS(11, Ref_Vu0Cur_MulVec4(&memN[o], &memN[d]), Ant_Ref_Vu0Cur_MulVec4(&memA[o], &memA[d]));
            DUAS(12, Ref_Vu0Cur_MulVec3(&memN[e], &memN[d]), Ant_Ref_Vu0Cur_MulVec3(&memA[e], &memA[d]));
            DUAS(13, Ref_Vu0Cur_TranslateLocal(&memN[e]), Ant_Ref_Vu0Cur_TranslateLocal(&memA[e]));
            DUAS(14, Ref_Mtx_InverseRT((RefMtx44 *)&memN[d], (RefMtx44 *)&memN[a]),
                 Ant_Ref_Mtx_InverseRT((RefMtx44 *)&memA[d], (RefMtx44 *)&memA[a]));
            DUAS(15, Ref_Vu0_SinCos(ang), Ant_Ref_Vu0_SinCos(ang));
            case 16:
                nome = "IVec4_InGsRange";
                ra = Ref_IVec4_InGsRange(&memN[e]);
                rb = Ant_Ref_IVec4_InGsRange(&memA[e]);
                break;
            case 17:
                nome = rnd() % 2 ? "IVec4_InGsRange3" : "IVec4_InGsRange4";
                if (nome[15] == '3') {
                    ra = Ref_IVec4_InGsRange3(&memN[d], &memN[a], &memN[b]);
                    rb = Ant_Ref_IVec4_InGsRange3(&memA[d], &memA[a], &memA[b]);
                } else {
                    ra = Ref_IVec4_InGsRange4(&memN[d], &memN[a], &memN[b], &memN[e]);
                    rb = Ant_Ref_IVec4_InGsRange4(&memA[d], &memA[a], &memA[b], &memA[e]);
                }
                break;
            default:
                nome = "ObjSeam_TransformVtx";
                Ref_ObjSeam_TransformVtx(&memN[0], &memN[2], &memN[5], &memN[14]);
                Ant_Ref_ObjSeam_TransformVtx(&memA[0], &memA[2], &memA[5], &memA[14]);
                break;
#undef DUAS
            }
            {   /* o nome curto: até o parêntese */
                size_t k = strcspn(nome, "(");
                if (k >= sizeof curto) k = sizeof curto - 1;
                memcpy(curto, nome, k);
                curto[k] = 0;
                nome = curto;
            }
            if (ra != rb) {
                printf("FALHA %s caso %u: retorno %d != %d\n", nome, caso, (int)ra, (int)rb);
                return 1;
            }
            confere(nome, caso, memN, memA, sizeof memN);
            estados(nome, caso);
        }
    }
    if (chave == 2 && sDivergencias) {
        printf("FALHA conferência: %u divergências contadas no diário\n", sDivergencias);
        return 1;
    }
    if (chave && (sAceitos < chamadas / 10 || sRecusados == 0)) {
        printf("FALHA cobertura: blocos aceitos %u, recusados %u em %u chamadas\n", sAceitos, sRecusados, chamadas);
        return 1;
    }
    printf("tudo certo: chave %d, %u casos, %u chamadas; blocos aceitos %u, recusados %u; divergências no diário %u, "
           "linhas %u\n", chave, n, chamadas, sAceitos, sRecusados, sDivergencias, sLinhas);
    return 0;
}
