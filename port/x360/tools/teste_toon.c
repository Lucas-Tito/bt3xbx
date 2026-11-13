/* (pendência 28, BT3_TOON_UNICO) O critério de estado do desenho único das duas camadas do programa 0
   (port/x360/include/toon_par.h) contra a simulação dos dois desenhos, sem jogo e sem XDK. Roda pelo teste_toon.sh, que
   também o vê falhar com o critério estragado.
   O modelo do alvo do backend: cada canal é um byte; a cor que chega (o shader já devolve 0..1, gs_rapido) vira byte por
   floor(x * 255 + 0,5) (a regra do D3D para UNORM; o autoteste do gs_d3d.cpp a confere no Xenos); a mistura é a do
   aplica_blend (fatores ZERO, ONE, SRCALPHA, DESTALPHA, BLENDFACTOR e os inversos; ADD, SUBTRACT, REVSUBTRACT), com o
   alfa sempre ONE/ZERO; a profundidade é um inteiro de 24 bits com os testes NEVER, ALWAYS, GEQUAL, GREATER. Duas versões
   da mistura: a fonte em float e a fonte já como byte (o que o hardware faz não se sabe daqui; o autoteste do console mede).
   1. Para todo par de estados (as chaves de mistura de todos os ALPHA do GS, FIX 0x80, 0x40 e 0xFF, com e sem ABE; as
      máscaras e as profundidades) que o toon_estados aceita, cenas aleatórias de um pixel com 1 a 5 triângulos de
      profundidades distintas: a sequência A depois B e o desenho único (ou A sozinho, no TOON_SO_A) deixam os mesmos
      bytes de cor e a mesma profundidade, com a mistura de fonte em byte; com a de fonte em float, só nos empates do
      meio de um byte (contados).
   2. A conta do GS em inteiros (A: ((Cs - Cd) * 0x80 >> 7) + Cd; B: ((0 - Cs) * 0x80 >> 7) + Cd; COLCLAMP) para todos os
      bytes de A e de B é a da composição.
   3. Os empates de profundidade (dois triângulos com o mesmo z no pixel): o único caso aceito em que a imagem pode
      mudar, contado e mostrado, sem falhar (toon_par.h).
   Saída 0: tudo certo. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../include/toon_par.h"

#define GS_CC_A 8

static uint32_t sSemente = 12345u;
static uint32_t aleat(void) {
    sSemente = sSemente * 1664525u + 1013904223u;
    return sSemente >> 8;
}
static float aleatf(void) { return (float)(aleat() & 0xFFFF) / 65535.0f; }

/* a chave de mistura do gs_draw.c (blend_key), igual */
static unsigned blend_key(uint64_t alpha, int abe) {
    int A = (int)(alpha & 3), B = (int)((alpha >> 2) & 3), C = (int)((alpha >> 4) & 3), D = (int)((alpha >> 6) & 3), k[2], i;
    if (!abe) {
        return 0;
    }
    for (i = 0; i < 2; i++) {
        int c = (A == i) - (B == i), one = D == i;
        k[i] = c == 0 ? one : c > 0 ? (one ? 5 : 2) : (one ? 4 : 3);
    }
    return 1u | (unsigned)k[0] << 1 | (unsigned)k[1] << 4 | (unsigned)C << 7;
}

static float satf(float x) { return x < 0.0f ? 0.0f : x > 1.0f ? 1.0f : x; }
static int q8(float x) { return (int)floorf(satf(x) * 255.0f + 0.5f); }

typedef struct { float rgb[3], a; } Cor;          /* a saída do shader (já presa em 0..1) */
typedef struct { int c[4]; uint32_t z; } Pixel;   /* R, G, B, A em bytes; profundidade */

static int passa(int ztst, uint32_t z, uint32_t zb) {
    return ztst == 0 ? 0 : ztst == 1 ? 1 : ztst == 2 ? z >= zb : z > zb;
}

/* um fragmento pelo pipeline de um lado: a mistura do aplica_blend, a máscara, a profundidade. fonteByte: a fonte vira
   byte antes da mistura. */
static void desenha(const ToonLado *l, Cor s, uint32_t z, Pixel *p, int fonteByte) {
    int k0 = TOON_K0(l->bkey), k1 = TOON_K1(l->bkey), C = TOON_C(l->bkey), i;
    float fc, fs, fd, d, src, r;
    if (!passa(l->ztst, z, p->z)) {
        return;
    }
    fc = C == 0 ? s.a : C == 1 ? (float)p->c[3] / 255.0f : (float)l->fator / 255.0f;
    fs = k0 == 0 ? 0.0f : k0 == 1 || k0 == 5 ? 1.0f : k0 == 4 ? 1.0f - fc : fc;
    fd = k1 == 0 ? 0.0f : k1 == 1 || k1 == 5 ? 1.0f : k1 == 4 ? 1.0f - fc : fc;
    for (i = 0; i < 3; i++) {
        if (!(l->wmask & (1 << i))) {
            continue;
        }
        src = fonteByte ? (float)q8(s.rgb[i]) / 255.0f : s.rgb[i];
        d = (float)p->c[i] / 255.0f;
        if (!(l->bkey & 1)) {
            r = src;
        } else if (k0 == 3) {
            r = d * fd - src * fs;
        } else if (k1 == 3) {
            r = src * fs - d * fd;
        } else {
            r = src * fs + d * fd;
        }
        p->c[i] = q8(r);
    }
    if (l->wmask & GS_CC_A) {
        p->c[3] = q8(s.a);
    }
    if (l->zwrite) {
        p->z = z;
    }
}

/* a conta do ps_gsz_toon (toon_compoe no gs_d3d.hlsl), em float de 32 bits */
static Cor compoe(Cor a, Cor b) {
    Cor o;
    int i;
    for (i = 0; i < 3; i++) {
        float qa = floorf(a.rgb[i] * 255.0f + 0.5f), qb = floorf(b.rgb[i] * 255.0f + 0.5f);
        o.rgb[i] = (qa - qb > 0.0f ? qa - qb : 0.0f) / 255.0f;
    }
    o.a = a.a;
    return o;
}

/* o desenho único: o pipeline de A sem mistura (aplica_pipe_toon), com a cor composta */
static void desenha_unico(const ToonLado *a, Cor ca, Cor cb, uint32_t z, Pixel *p) {
    ToonLado u = *a;
    u.bkey = 0;
    desenha(&u, compoe(ca, cb), z, p, 0);
}

/* uma cor como o gs_rapido a dá (t * k * cor, a ordem do microcódigo), ou um valor qualquer */
static float valor(void) {
    static const int cores[] = {128, 128, 128, 64, 100, 255, 0, 200};
    uint32_t r = aleat();
    float k = 255.0f / 128.0f;
    switch (r & 3) {
    case 0:
    case 1:
        return satf((float)(aleat() & 255) / 255.0f * k * ((float)cores[aleat() & 7] / 255.0f));
    case 2:
        return aleatf();
    default:
        return (r & 4) ? 1.0f : 0.0f;
    }
}
static Cor cor(void) {
    Cor c;
    c.rgb[0] = valor(); c.rgb[1] = valor(); c.rgb[2] = valor(); c.a = valor();
    return c;
}

static unsigned sCenas, sDifByte, sDifFloat, sDifFloatMeio, sDifEmpate;

/* algum valor a menos de 1/1000 de byte do meio entre dois bytes */
static int perto_do_meio(const Cor *c, int k) {
    int i, j;
    for (i = 0; i < k; i++) {
        for (j = 0; j < 4; j++) {
            float v = (j < 3 ? c[i].rgb[j] : c[i].a) * 255.0f;
            if (fabsf(v - floorf(v) - 0.5f) < 0.001f) {
                return 1;
            }
        }
    }
    return 0;
}

/* cenas de um pixel para um par aceito; empate: profundidades com repetição. Devolve as cenas diferentes com a fonte em byte;
   *difFloat: as diferentes com a fonte em float sem nenhum valor perto do meio de um byte (as outras vão no sDifFloatMeio) */
static unsigned confere(const ToonLado *a, const ToonLado *b, int veredito, int cenas, int empate, unsigned *difFloat) {
    unsigned dif = 0;
    int n;
    *difFloat = 0;
    for (n = 0; n < cenas; n++) {
        Cor ca[5], cb[5];
        uint32_t z[5];
        Pixel ini, s[2], u[2];
        int k = 1 + (int)(aleat() % 5), i, j, f;
        for (i = 0; i < k; i++) {
            ca[i] = cor();
            cb[i] = cor();
            do {
                z[i] = empate ? (aleat() % 3) * 1000u : aleat() & 0xFFFFFFu;
                for (j = 0; j < i && z[j] != z[i]; j++) {
                }
            } while (!empate && j < i);
        }
        for (i = 0; i < 4; i++) {
            ini.c[i] = (int)(aleat() & 255);
        }
        ini.z = (aleat() & 1) ? 0 : aleat() & 0xFFFFFFu;
        for (f = 0; f < 2; f++) { /* a sequência, com a fonte em float (0) e em byte (1) */
            s[f] = ini;
            for (i = 0; i < k; i++) {
                desenha(a, ca[i], z[i], &s[f], f);
            }
            for (i = 0; i < k; i++) {
                desenha(b, cb[i], z[i], &s[f], f);
            }
        }
        for (f = 0; f < 2; f++) { /* o desenho único (sem mistura), ou A sozinho com a mesma versão da mistura */
            u[f] = ini;
            for (i = 0; i < k; i++) {
                if (veredito == TOON_FUNDE) {
                    desenha_unico(a, ca[i], cb[i], z[i], &u[f]);
                } else {
                    desenha(a, ca[i], z[i], &u[f], f);
                }
            }
        }
        if (memcmp(&s[1], &u[1], sizeof(Pixel)) != 0) {
            if (dif++ == 0 && !empate) {
                printf("  diferente: k %d, A bkey %03x fator %d z %d/%d máscara %x; B bkey %03x fator %d z %d/%d máscara %x; "
                       "sequência %d %d %d %d z %u, único %d %d %d %d z %u\n", k, a->bkey, a->fator, a->ztst, a->zwrite,
                       a->wmask, b->bkey, b->fator, b->ztst, b->zwrite, b->wmask, s[1].c[0], s[1].c[1], s[1].c[2], s[1].c[3],
                       (unsigned)s[1].z, u[1].c[0], u[1].c[1], u[1].c[2], u[1].c[3], (unsigned)u[1].z);
            }
        }
        if (memcmp(&s[0], &u[0], sizeof(Pixel)) != 0) {
            if (perto_do_meio(ca, k) || perto_do_meio(cb, k)) {
                sDifFloatMeio += !empate;
            } else {
                (*difFloat)++;
            }
        }
    }
    return dif;
}

int main(void) {
    static const int fix[3] = {0x80, 0x40, 0xFF};
    static const int mascaras[4] = {0, 7, 8, 15};
    unsigned aceitos = 0, soA = 0, funde = 0, dif, df;
    int ia, ib, fa, fb, abeA, abeB, ok = 1;
    int qa, qb, ma, mb, za, zb;
    ToonLado A, B;

    /* 1a. todas as misturas do GS dos dois lados, com as máscaras e a profundidade do jogo */
    for (ia = 0; ia < 81; ia++) for (fa = 0; fa < 3; fa++) for (abeA = 0; abeA < 2; abeA++) {
        if (!abeA && (ia != 0 || fa != 0)) continue;
        A.bkey = blend_key((uint64_t)((ia % 3) | (ia / 3 % 3) << 2 | (ia / 9 % 3) << 4 | (ia / 27 % 3) << 6), abeA);
        A.fator = (int)((float)fix[fa] / 128.0f * 255.0f + 0.5f);
        A.fator = A.fator > 255 ? 255 : A.fator;
        A.ztst = 2; A.zwrite = 1; A.wmask = 15;
        for (ib = 0; ib < 81; ib++) for (fb = 0; fb < 3; fb++) for (abeB = 0; abeB < 2; abeB++) {
            int v;
            if (!abeB && (ib != 0 || fb != 0)) continue;
            B.bkey = blend_key((uint64_t)((ib % 3) | (ib / 3 % 3) << 2 | (ib / 9 % 3) << 4 | (ib / 27 % 3) << 6), abeB);
            B.fator = (int)((float)fix[fb] / 128.0f * 255.0f + 0.5f);
            B.fator = B.fator > 255 ? 255 : B.fator;
            B.ztst = 2; B.zwrite = 1; B.wmask = 7;
            v = toon_estados(&A, &B);
            if (v != TOON_FUNDE && v != TOON_SO_A) continue;
            aceitos++;
            dif = confere(&A, &B, v, 300, 0, &df);
            sCenas += 300; sDifByte += dif; sDifFloat += df;
            if (dif) {
                printf("FALHA: mistura A %03x B %03x aceita (%s) e %u de 300 cenas diferentes\n", A.bkey, B.bkey,
                       v == TOON_FUNDE ? "funde" : "só A", dif);
                ok = 0;
            }
        }
    }
    /* 1b. as máscaras e a profundidade de todo jeito, com as misturas de qualquer um dos lados que o jogo usa (0x64 e 0x62 de
       FIX 0x80, e a 0x44 e a 0x48 de alguns ramos) */
    {
        static const uint64_t mA[2] = {0x64, 0x44}, mB[2] = {0x62, 0x48};
        int xa, xb;
        for (xa = 0; xa < 2; xa++) for (xb = 0; xb < 2; xb++)
        for (ma = 0; ma < 4; ma++) for (mb = 0; mb < 4; mb++) for (za = 0; za < 8; za++) for (zb = 0; zb < 8; zb++) {
            int v;
            A.bkey = blend_key(mA[xa], 1); A.fator = 255; A.wmask = mascaras[ma]; A.ztst = za & 3; A.zwrite = za >> 2;
            B.bkey = blend_key(mB[xb], 1); B.fator = 255; B.wmask = mascaras[mb]; B.ztst = zb & 3; B.zwrite = zb >> 2;
            v = toon_estados(&A, &B);
            if (v != TOON_FUNDE && v != TOON_SO_A) continue;
            aceitos++;
            funde += v == TOON_FUNDE;
            soA += v == TOON_SO_A;
            dif = confere(&A, &B, v, 300, 0, &df);
            sCenas += 300; sDifByte += dif; sDifFloat += df;
            if (dif) {
                printf("FALHA: máscaras %x/%x, z %d/%d e %d/%d aceitos (%s) e %u de 300 cenas diferentes\n", A.wmask, B.wmask,
                       A.ztst, A.zwrite, B.ztst, B.zwrite, v == TOON_FUNDE ? "funde" : "só A", dif);
                ok = 0;
            }
        }
    }
    /* o estado do jogo (ObjDraw_SetLight, quase todos os ramos) tem de ser aceito: senão o teste não prova nada */
    A.bkey = blend_key(0x64, 1); A.fator = 255; A.ztst = 2; A.zwrite = 1; A.wmask = 7;
    B.bkey = blend_key(0x62, 1); B.fator = 255; B.ztst = 2; B.zwrite = 1; B.wmask = 7;
    if (toon_estados(&A, &B) != TOON_FUNDE) {
        printf("FALHA: o estado do jogo (A 0x64, B 0x62, GEQUAL com escrita) não é aceito\n");
        ok = 0;
    }
    /* 2. a conta do GS em inteiros, todos os bytes */
    for (qa = 0; qa < 256; qa++) for (qb = 0; qb < 256; qb++) {
        int cd = (int)(aleat() & 255), gsA, gsB;
        Cor a, b, o;
        gsA = ((qa - cd) * 0x80 >> 7) + cd;
        gsA = gsA < 0 ? 0 : gsA > 255 ? 255 : gsA;
        gsB = ((0 - qb) * 0x80 >> 7) + gsA;
        gsB = gsB < 0 ? 0 : gsB > 255 ? 255 : gsB;
        a.rgb[0] = a.rgb[1] = a.rgb[2] = (float)qa / 255.0f; a.a = 1.0f;
        b.rgb[0] = b.rgb[1] = b.rgb[2] = (float)qb / 255.0f; b.a = 1.0f;
        o = compoe(a, b);
        if (q8(o.rgb[0]) != gsB) {
            printf("FALHA: GS em inteiros: A %d B %d dá %d, a composição %d\n", qa, qb, gsB, q8(o.rgb[0]));
            ok = 0;
        }
    }
    /* 3. os empates de profundidade no estado do jogo: contados, não falham */
    A.bkey = blend_key(0x64, 1); A.fator = 255; A.ztst = 2; A.zwrite = 1; A.wmask = 7;
    B.bkey = blend_key(0x62, 1); B.fator = 255; B.ztst = 2; B.zwrite = 1; B.wmask = 7;
    sDifEmpate = confere(&A, &B, TOON_FUNDE, 10000, 1, &df);
    printf("teste_toon: %u pares de estado aceitos (%u fundem e %u pulam B nas máscaras e profundidades), %u cenas: "
           "%u diferentes com a fonte em byte na mistura; com a fonte em float, %u longe do meio de um byte e %u com um valor no meio "
           "(o que o autoteste do console mede); "
           "conta do GS em inteiros: os 65536 pares iguais; empates de profundidade: %u de 10000 cenas diferentes (o caso "
           "aceito sem prova, toon_par.h)\n", aceitos, funde, soA, sCenas, sDifByte, sDifFloat, sDifFloatMeio, sDifEmpate);
    if (funde == 0 || soA == 0 || sDifEmpate == 0) {
        printf("FALHA: o teste não exercitou o que devia (fundidos %u, só A %u, empates %u)\n", funde, soA, sDifEmpate);
        ok = 0;
    }
    if (sDifFloat != 0) {
        printf("FALHA: com a fonte em float, %u cenas diferentes sem valor no meio de um byte\n", sDifFloat);
        ok = 0;
    }
    puts(ok ? "tudo certo" : "FALHA");
    return ok ? 0 : 1;
}
