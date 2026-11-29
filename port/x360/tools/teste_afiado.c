/*
 * F5, etapa 8, 720p (docs/x360/plano/F5/08-720p.md, seção 10): o modelo do bilinear afiado da BT3_AFIADO no Linux, sobre
 * uma linha sintética de texels (nenhum dado do jogo). As contas são as do gs_d3d.hlsl em float: afiado_eixo (a arte 2D
 * no ps_gs_af, por eixo) e afiado_copia_eixo (a cópia para a tela no ps_copia_af).
 *
 * A arte 2D: um sprite de N texels no GS a partir de X0 (pixels do GS, com as frações de 1/16 do GS), com 1 pixel do GS
 * por texel (a arte desenhada texel a texel) ou 0,75 (o HUD estreitado do 16:9), desenhado na escala s: o pixel de saída
 * i entra se o centro i + 0,5 cai em [X0 s, X1 s) e lê o uv do centro, como a GPU interpola. Os casos: as escalas 1, 4/3,
 * 3/2 e 8/5, as 16 frações de X0, o filtro do jogo no ponto e linear. O que se confere:
 *   - na escala 1 com a arte alinhada, cada pixel lê o texel que o ponto lê (o do caminho de hoje, no canto do pixel do
 *     GS): nenhuma mudança (e o gs_d3d.cpp nem liga o ps_gs_af na escala 1);
 *   - na arte nítida (o ponto, ou um texel por pixel do GS) ampliada: no máximo 1 pixel misturado em cada borda entre dois
 *     texels, a mistura só entre texels vizinhos, o pixel sem mistura lê o texel do seu centro, e cada texel de dentro
 *     recebe peso total 1 / p (a média do pixel sobre os texels: nada some, nada engorda);
 *   - um texel por pixel de saída (o HUD estreitado na 1,33): cada texel de dentro em exatamente um pixel, sem mistura;
 *   - a cópia para a tela, nas razões de cada escala e forma: ampliada, no máximo 1 pixel misturado por borda e o peso
 *     certo; reduzida, o bilinear de sempre.
 * E imprime, contra o caminho de hoje (a leitura por pixel do GS), as colunas perdidas e as larguras dos texels.
 *
 * A peça numa folha (a correção depois da rodada de 23/10): a mesma linha de N texels no meio de uma folha cujos texels de
 * fora são de outra cor (a peça vizinha), com o uv dos vértices na borda do texel (fração 0) ou no centro (0,5: o HUD manda
 * u * 16 + 8), espelhada ou não, nas escalas maiores que 1, estreitada ou não, nas 16 frações e com o jogo no ponto e no
 * linear. Na arte nítida e com um texel por pixel: nenhum pixel com peso de um texel de fora; nenhum texel da peça perdido;
 * um texel por pixel com cada texel em exatamente um pixel; ampliada, cada texel de dentro com o peso 1 / p.
 *
 * A peça reduzida (pendência 27, 13/11/2026): o HUD de cada vista do Tag Team com a tela dividida é o do jogo levado a 0,5
 * pelo gs_draw.c (tagHudViewport), dois texels por pixel do GS (2,67 com o HUD estreitado do 16:9). A mesma peça na folha,
 * nas cinco escalas, com o afiado (o uv no centro do pixel de saída) e sem ele (no canto do pixel do GS, como o gs_pixel),
 * pelo reduzida_eixo do gs_d3d.hlsl: nenhum pixel com peso de um texel de fora; e o que lia dentro da peça lê o mesmo de
 * antes (sem o afiado, ou com a fração 0, ou com o jogo no ponto). Conta também quantos casos o caminho de antes (o
 * afiado_eixo com o jogo linear, que é o bilinear sem a caixa, e o canto do pixel do GS sem a caixa) puxava a vizinha.
 *
 *   gcc -std=c89 -pedantic -Wall -Wextra -Werror port/x360/tools/teste_afiado.c -lm -o /tmp/teste_afiado
 *   /tmp/teste_afiado            # 0: tudo bate
 *   /tmp/teste_afiado --estraga  # o controle: o bilinear comum no lugar do afiado; TEM de sair com 1
 *   /tmp/teste_afiado --sem-caixa  # o controle da peça: o afiado e a peça reduzida de antes (sem a caixa nem a fração);
 *                                  # TEM de sair com 1
 */
#include <math.h>
#include <stdio.h>
#include <string.h>

#define N 37    /* texels do sprite */
#define MAXPX 1024
/* um pixel é misturado quando o peso do outro texel muda um byte em meio passo ou mais: abaixo disso é o erro do float na
   conta (o centro do pixel a exatamente meio pixel da borda dá peso 0 na conta exata e uns 1e-4 em float) */
#define MISTURA (1.0f / 512.0f)

static int sFalhas, sCasos, sEstraga, sSemCaixa, sVerboso;

static void confere(int ok, const char *o_que) {
    sCasos++;
    if (!ok) {
        sFalhas++;
        if (sFalhas <= 40) {
            printf("FALHA: %s\n", o_que);
        }
    }
}

static float fl(float x) { return (float)floor(x); }
static float cl(float x, float a, float b) { return x < a ? a : x > b ? b : x; }
static float sg(float x) { return x > 0.0f ? 1.0f : x < 0.0f ? -1.0f : 0.0f; }

/* o afiado_eixo do gs_d3d.hlsl (jogo: o afiadoJogo.x, 1 com o filtro linear; lo e hi: a caixa da peça, o menor e o maior
   uv dos vértices em texels; sentido: a derivada do t no eixo da tela); com --estraga, o bilinear comum; com --sem-caixa, o de antes da correção (sem a fração do
   canto e sem prender as leituras à peça) */
static void afiado_eixo(float t, float p, float pGs, int jogo, float lo, float hi, float sentido, float *a, float *b,
                        float *w) {
    int um = fabs(p - 1.0f) < 0.02f;
    int nitido = jogo == 0 || fabs(pGs - 1.0f) < 0.02f;
    int afia = !um && nitido && p < 1.0f;
    int lin = !um && !nitido;
    float fr = lo - fl(lo + 1.0f / 64.0f);
    float e0 = lo - fr + 0.5f, e1 = hi - fr - 0.5f > e0 ? hi - fr - 0.5f : e0;
    float te, i, c, r, g, il = fl(t - 0.5f);
    if (sSemCaixa) {
        fr = 0.0f;
        e0 = -1e9f;
        e1 = 1e9f;
    }
    te = lin ? t : t - fr + (um && !sSemCaixa ? sg(sentido) / 64.0f : 0.0f);
    i = fl(te);
    c = te - i - 0.5f;
    r = 0.5f - 0.5f * p;
    g = (c - cl(c, -r, r)) / (p > 1.0f / 4096.0f ? p : 1.0f / 4096.0f);
    if (sEstraga) {
        lin = 1;
    }
    *a = lin ? il + 0.5f : cl(i + 0.5f, e0, e1);
    *b = lin ? il + 1.5f : afia ? cl(i + 0.5f + sg(g), e0, e1) : *a;
    *w = lin ? t - 0.5f - il : afia ? (float)fabs(g) : 0.0f;
}

/* o reduzida_eixo do gs_d3d.hlsl (pendência 27): a peça reduzida da vista, lida pelo filtro do jogo (jogo 1: o bilinear;
   0: o ponto) com as leituras presas aos centros dos texels da peça (lo - fr a hi - fr); afiado: t no centro do pixel de
   saída, levado à grade do GS pela fração; sem ele, t no canto do pixel do GS. prende 0 (ou --sem-caixa): o de antes,
   sem a caixa nem a fração (sem o afiado, o gs_pixel na arte 2D) */
static void reduzida_eixo(float t, int jogo, float lo, float hi, int afiado, int prende, float *a, float *b, float *w) {
    float fr = lo - fl(lo + 1.0f / 64.0f);
    float e0 = lo - fr + 0.5f, e1 = hi - fr - 0.5f > e0 ? hi - fr - 0.5f : e0;
    float te, il;
    if (!prende || sSemCaixa) {
        fr = 0.0f;
        e0 = -1e9f;
        e1 = 1e9f;
    }
    te = afiado ? t - fr : t;
    il = fl(te - 0.5f);
    *a = cl((jogo ? il : fl(te)) + 0.5f, e0, e1);
    *b = jogo ? cl(il + 1.5f, e0, e1) : *a;
    *w = jogo ? te - 0.5f - il : 0.0f;
}

/* o afiado_copia_eixo do gs_d3d.hlsl: o ponto que o bilinear da cópia lê */
static float afiado_copia_eixo(float t, float p) {
    float i = fl(t);
    float c = t - i - 0.5f;
    float r = 0.5f - 0.5f * p > 0.0f ? 0.5f - 0.5f * p : 0.0f;
    if (sEstraga) {
        return t;
    }
    return i + 0.5f + (c - cl(c, -r, r)) / cl(p, 1.0f / 4096.0f, 1.0f);
}

/* um pixel de saída: os dois texels lidos (índices) e o peso do segundo */
typedef struct { int px, ta, tb; float w, t; } Px;

/* O sprite na escala s: os pixels que entram e o que cada um lê pelo afiado (hoje = 0) ou pelo caminho de hoje (hoje = 1:
   o canto do pixel do GS do pixel, no ponto; com um texel por pixel do GS, o texel inteiro com o 1/64 do shader). */
static int desenha(double s, double x0, double gsPorTexel, int jogo, int hoje, Px *o) {
    double e0 = x0 * s, e1 = (x0 + N * gsPorTexel) * s;
    float p = (float)(1.0 / (gsPorTexel * s)), sf = (float)s;
    int i, n = 0;
    for (i = (int)floor(e0) - 1; i <= (int)ceil(e1) + 1; i++) {
        double c = i + 0.5;
        float t, a, b, w;
        if (c < e0 || c >= e1) {
            continue;
        }
        t = (float)((c / s - x0) / gsPorTexel);
        if (hoje) {
            /* gs_pixel sem a chave: g = floor(f / s) * s, uv no canto; passo = texels por pixel do GS */
            float f = (float)c, g = fl(f / sf) * sf, tc = t - p * (f - g), passo = p * sf;
            a = fabs(passo - 1.0f) < 0.02f ? fl(tc + 1.0f / 64.0f) + 0.5f : fl(tc) + 0.5f; /* (o jogo no ponto) */
            b = a;
            w = 0.0f;
        } else {
            afiado_eixo(t, p, p * sf, jogo, 0.0f, (float)N, 1.0f, &a, &b, &w);
        }
        o[n].px = i;
        o[n].ta = (int)floor(a);
        o[n].tb = (int)floor(b);
        o[n].w = w;
        o[n].t = t;
        n++;
    }
    return n;
}

/* (F8, docs/x360/plano/F8/09-escala.md) e a 1,4 */
static const double kEsc[5] = {1.0, 4.0 / 3.0, 1.5, 1.6, 1.4};
static const char *const kEscNome[5] = {"1", "1,33", "1,5", "1,6", "1,4"};

static void arte(void) {
    static Px o[MAXPX], h[MAXPX];
    int ie, k, jogo, larg, n, i, j;
    char txt[200];
    printf("A arte 2D (N = %d texels; colunas perdidas e pixels sem mistura por texel de dentro, hoje e com o afiado):\n", N);
    for (ie = 0; ie < 5; ie++) {
        double s = kEsc[ie];
        for (larg = 0; larg < 2; larg++) {
            double gpt = larg ? 0.75 : 1.0;
            int perdHoje = 0, perdAf = 0, minH = 99, maxH = 0, minA = 99, maxA = 0, mistMax = 0, foraMax = 0;
            float pesoFora = 0.0f;
            for (jogo = 0; jogo < 2; jogo++) {
                for (k = 0; k < 16; k++) {
                    double x0 = 100.0 + k / 16.0;
                    float p = (float)(1.0 / (gpt * s)), pGs = p * (float)s;
                    int nitido = jogo == 0 || fabs(pGs - 1.0f) < 0.02f, um = fabs(p - 1.0f) < 0.02f;
                    int bordas[N + 2], cont[N + 2], puros[N + 2], contH[N + 2];
                    double peso[N + 2];
                    n = desenha(s, x0, gpt, jogo, 0, o);
                    memset(bordas, 0, sizeof(bordas));
                    memset(cont, 0, sizeof(cont));
                    memset(puros, 0, sizeof(puros));
                    memset(contH, 0, sizeof(contH));
                    for (j = 0; j < N + 2; j++) {
                        peso[j] = 0.0;
                    }
                    for (i = 0; i < n; i++) {
                        int misturado = o[i].w > MISTURA && o[i].ta != o[i].tb;
                        sprintf(txt, "escala %s, %s, jogo %s, X0 %.4f: pixel %d lê %d e %d (peso %.3f), só vizinhos",
                                kEscNome[ie], larg ? "estreitada" : "1 por pixel do GS", jogo ? "linear" : "ponto", x0,
                                o[i].px, o[i].ta, o[i].tb, o[i].w);
                        confere(o[i].tb - o[i].ta >= -1 && o[i].tb - o[i].ta <= 1, txt);
                        if (o[i].ta >= 0 && o[i].ta < N) {
                            peso[o[i].ta + 1] += 1.0 - o[i].w;
                            cont[o[i].ta + 1] += !misturado;
                        }
                        if (o[i].tb >= 0 && o[i].tb < N) {
                            peso[o[i].tb + 1] += o[i].w;
                        }
                        if ((o[i].ta < 0 || o[i].ta >= N || o[i].tb < 0 || o[i].tb >= N) && misturado) {
                            /* a borda da peça mistura com o texel de fora (numa folha, a peça vizinha) */
                            foraMax = 1;
                            if (o[i].w > pesoFora && (o[i].tb < 0 || o[i].tb >= N)) pesoFora = o[i].w;
                            if (1.0f - o[i].w > pesoFora && (o[i].ta < 0 || o[i].ta >= N)) pesoFora = 1.0f - o[i].w;
                        }
                        if (misturado) {
                            int bi = (o[i].ta < o[i].tb ? o[i].ta : o[i].tb) + 1;
                            if (bi >= 0 && bi < N + 2) {
                                bordas[bi]++;
                            }
                        } else if (nitido || um) {
                            sprintf(txt, "escala %s, %s, jogo %s, X0 %.4f: pixel %d sem mistura lê o texel do centro (%d, t %.4f)",
                                    kEscNome[ie], larg ? "estreitada" : "1 por pixel do GS", jogo ? "linear" : "ponto", x0,
                                    o[i].px, o[i].ta, o[i].t);
                            confere(o[i].ta == (int)floor(o[i].t), txt);
                        }
                    }
                    for (j = 1; j <= N && (nitido || um); j++) { /* (texel j - 1; o jogo linear fora: o bilinear de sempre) */
                        if (bordas[j] > mistMax) mistMax = bordas[j];
                    }
                    if (nitido || um) {
                        sprintf(txt, "escala %s, %s, jogo %s, X0 %.4f: no máximo 1 pixel misturado por borda",
                                kEscNome[ie], larg ? "estreitada" : "1 por pixel do GS", jogo ? "linear" : "ponto", x0);
                        for (j = 0; j < N + 2; j++) {
                            confere(bordas[j] <= 1, txt);
                        }
                    }
                    for (j = 2; j <= N - 1; j++) { /* os texels de dentro: 1 a N - 2 */
                        if (peso[j] < 1e-6) perdAf++;
                        if (cont[j] < minA) minA = cont[j];
                        if (cont[j] > maxA) maxA = cont[j];
                        if (nitido && p < 1.0f && !um) {
                            sprintf(txt, "escala %s, %s, jogo %s, X0 %.4f: texel %d com peso %.5f, esperado %.5f",
                                    kEscNome[ie], larg ? "estreitada" : "1 por pixel do GS", jogo ? "linear" : "ponto", x0,
                                    j - 1, peso[j], 1.0 / p);
                            confere(fabs(peso[j] - 1.0 / p) < 2e-3, txt);
                        }
                        if (um) {
                            sprintf(txt, "escala %s, %s, X0 %.4f: um texel por pixel, o texel %d em %d pixels sem mistura",
                                    kEscNome[ie], larg ? "estreitada" : "1 por pixel do GS", x0, j - 1, cont[j]);
                            confere(cont[j] == 1 && peso[j] > 0.999 && peso[j] < 1.001, txt);
                        }
                    }
                    /* hoje (o jogo no ponto) */
                    if (jogo == 0) {
                        int nh = desenha(s, x0, gpt, 0, 1, h);
                        for (i = 0; i < nh; i++) {
                            if (h[i].ta >= 0 && h[i].ta < N) contH[h[i].ta + 1]++;
                        }
                        for (j = 2; j <= N - 1; j++) {
                            if (contH[j] == 0) perdHoje++;
                            if (contH[j] < minH) minH = contH[j];
                            if (contH[j] > maxH) maxH = contH[j];
                        }
                        if (ie == 0 && larg == 0 && k == 0) {
                            /* a escala 1, alinhada: o afiado é o ponto de hoje, pixel a pixel */
                            sprintf(txt, "escala 1, alinhada: %d pixels com o afiado e %d hoje", n, nh);
                            confere(n == nh, txt);
                            for (i = 0; i < n && i < nh; i++) {
                                sprintf(txt, "escala 1, alinhada, jogo ponto: pixel %d lê %d (peso %.3f) com o afiado e %d hoje",
                                        o[i].px, o[i].ta, o[i].w, h[i].ta);
                                confere(o[i].px == h[i].px && o[i].ta == h[i].ta && o[i].w == 0.0f, txt);
                            }
                        }
                    }
                    if (ie == 0 && larg == 0 && k == 0 && jogo == 1) {
                        /* e com o jogo no linear: o mesmo ponto */
                        n = desenha(s, x0, gpt, 0, 1, h);
                        for (i = 0; i < n; i++) {
                            sprintf(txt, "escala 1, alinhada, jogo linear: pixel %d lê %d (peso %.3f), o ponto lê %d",
                                    o[i].px, o[i].ta, o[i].w, h[i].ta);
                            confere(o[i].ta == h[i].ta && o[i].w == 0.0f, txt);
                        }
                    }
                }
            }
            if (ie == 0 && larg == 1) {
                printf("  escala 1, estreitada: o gs_d3d.cpp não liga o afiado na escala 1 (hoje: %d colunas perdidas em 16 "
                       "posições, %d a %d pixels por texel)\n", perdHoje, minH, maxH);
                continue;
            }
            printf("  escala %-4s %-18s hoje: %3d colunas perdidas em 16 posições, %d a %d pixels por texel | afiado: %d "
                   "perdidas, %d a %d pixels sem mistura por texel, até %d misturado por borda na arte nítida%s\n",
                   kEscNome[ie], larg ? "estreitada (0,75):" : "1 por pixel do GS:", perdHoje, minH, maxH, perdAf, minA, maxA,
                   mistMax, foraMax ? "" : "");
            if (foraMax) {
                printf("               a borda da peça puxa o texel de fora com até %.0f%% (numa folha, a peça vizinha)\n",
                       pesoFora * 100.0);
            }
        }
    }
}

/* A peça numa folha: a linha de N texels começa no texel P0 de uma folha; os texels fora de [P0, P0 + N) são da peça
   vizinha. Os vértices levam o uv P0 + fr e P0 + N + fr (espelhada: ao contrário), como o gs_draw.c os grava; a GPU
   interpola o uv no centro do pixel, e o afiado_eixo recebe a caixa dos vértices. */
#define P0 64
static void folha(void) {
    static const double kFr[3] = {0.0, 0.5, 0.25};
    int ie, larg, ifr, esp, jogo, k, i, j, n;
    int vizinho = 0, perdidos = 0, dobrados = 0, pesoErr = 0, casosNit = 0, casosLin = 0, linFora = 0;
    char txt[240];
    for (ie = 1; ie < 5; ie++) {
        double s = kEsc[ie];
        for (larg = 0; larg < 2; larg++) {
            double gpt = larg ? 0.75 : 1.0;
            float p = (float)(1.0 / (gpt * s)), pGs = p * (float)s;
            int um = fabs(p - 1.0f) < 0.02f;
            for (ifr = 0; ifr < 3; ifr++) {
                float lo = (float)(P0 + kFr[ifr]), hi = (float)(P0 + N + kFr[ifr]);
                for (esp = 0; esp < 2; esp++) {
                    for (jogo = 0; jogo < 2; jogo++) {
                        int nitido = jogo == 0 || fabs(pGs - 1.0f) < 0.02f;
                        for (k = 0; k < 16; k++) {
                            double x0 = 100.0 + k / 16.0, e0 = x0 * s, e1 = (x0 + N * gpt) * s;
                            int cont[N], fora = 0;
                            double peso[N];
                            const char *nome;
                            for (j = 0; j < N; j++) {
                                cont[j] = 0;
                                peso[j] = 0.0;
                            }
                            n = 0;
                            for (i = (int)floor(e0) - 1; i <= (int)ceil(e1) + 1; i++) {
                                double c = i + 0.5, d;
                                float t, a, b, w;
                                int ta, tb, mist;
                                if (c < e0 || c >= e1) {
                                    continue;
                                }
                                d = (c / s - x0) / gpt; /* texels desde a borda esquerda da peça na tela */
                                t = (float)(esp ? hi - d : lo + d);
                                afiado_eixo(t, p, pGs, jogo, lo, hi, esp ? -1.0f : 1.0f, &a, &b, &w);
                                ta = (int)floor(a);
                                tb = (int)floor(b);
                                mist = w > MISTURA && ta != tb;
                                n++;
                                if ((ta < P0 || ta >= P0 + N) && (1.0f - w > MISTURA || !mist)) {
                                    fora = 1;
                                }
                                if ((tb < P0 || tb >= P0 + N) && mist) {
                                    fora = 1;
                                }
                                if (ta >= P0 && ta < P0 + N) {
                                    peso[ta - P0] += mist ? 1.0 - w : 1.0;
                                    cont[ta - P0] += !mist;
                                }
                                if (tb >= P0 && tb < P0 + N && mist) {
                                    peso[tb - P0] += w;
                                }
                            }
                            nome = larg ? "estreitada" : "1 por pixel do GS";
                            if (!nitido && !um) {
                                /* o linear do jogo: o bilinear de sempre no centro do pixel (fora da correção): só contado */
                                casosLin++;
                                linFora += fora;
                                continue;
                            }
                            casosNit++;
                            sprintf(txt, "folha: escala %s, %s, fração %.2f%s, jogo %s, X0 %.4f: um pixel com a cor da peça "
                                         "vizinha", kEscNome[ie], nome, kFr[ifr], esp ? ", espelhada" : "",
                                    jogo ? "linear" : "ponto", x0);
                            confere(!fora, txt);
                            vizinho += fora;
                            for (j = 0; j < N; j++) {
                                sprintf(txt, "folha: escala %s, %s, fração %.2f%s, jogo %s, X0 %.4f: texel %d da peça com "
                                             "peso %.4f em %d pixels sem mistura", kEscNome[ie], nome, kFr[ifr],
                                        esp ? ", espelhada" : "", jogo ? "linear" : "ponto", x0, j, peso[j], cont[j]);
                                confere(peso[j] > 1e-6, txt);
                                perdidos += peso[j] <= 1e-6;
                                if (um) {
                                    confere(cont[j] == 1 && peso[j] > 0.999 && peso[j] < 1.001, txt);
                                    dobrados += cont[j] > 1;
                                } else if (j > 0 && j < N - 1) {
                                    confere(fabs(peso[j] - 1.0 / p) < 2e-3, txt);
                                    pesoErr += fabs(peso[j] - 1.0 / p) >= 2e-3;
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    printf("A peça numa folha (N = %d texels a partir do %d, os de fora de outra cor; uv dos vértices com a fração 0, 0,5 "
           "e 0,25, espelhada ou não, escalas 1,33, 1,5 e 1,6, estreitada ou não, 16 posições):\n", N, P0);
    printf("  arte nítida e um texel por pixel: %d casos; com a cor da vizinha %d, com texel da peça perdido %d, com texel "
           "em dois pixels %d, com peso fora de 1 / p %d\n", casosNit, vizinho, perdidos, dobrados, pesoErr);
    printf("  o linear do jogo (o bilinear de sempre, fora da correção): %d casos, %d com a cor da vizinha\n", casosLin,
           linFora);
}

/* um pixel lê fora da peça [P0, P0 + N): o primeiro texel com peso, ou o segundo misturado */
static int le_fora(float a, float b, float w) {
    int ta = (int)floor(a), tb = (int)floor(b), mist = w > MISTURA && ta != tb;
    float wf = 0.0f;
    if ((ta < P0 || ta >= P0 + N) && (1.0f - w > MISTURA || !mist)) {
        wf = mist ? 1.0f - w : 1.0f;
    }
    if ((tb < P0 || tb >= P0 + N) && mist && w > wf) {
        wf = w;
    }
    return wf > 0.0f ? (int)(wf * 1000.0f + 0.5f) + 1 : 0; /* 0: dentro; senão o peso de fora em milésimos, mais 1 */
}

/* duas leituras que dão a mesma cor: o mesmo texel com o mesmo peso (o peso perto de 0 ou de 1 é um texel só) */
static void normaliza(float *a, float *b, float *w) {
    if (*w <= MISTURA || *a == *b) {
        *b = *a;
        *w = 0.0f;
    } else if (*w >= 1.0f - MISTURA) {
        *a = *b;
        *w = 0.0f;
    }
}
static int mesma_leitura(float a, float b, float w, float a0, float b0, float w0) {
    normaliza(&a, &b, &w);
    normaliza(&a0, &b0, &w0);
    return a == a0 && b == b0 && fabs(w - w0) < 1e-6;
}

/* A peça reduzida da vista (pendência 27): a peça da folha desenhada com gpt pixels do GS por texel (0,5: a vista do Tag
   Team; 0,375: ela no HUD estreitado do 16:9), nas cinco escalas, 16 posições, as três frações do uv, espelhada ou não, o
   jogo no ponto e no linear; com o afiado (só nas escalas maiores que 1, como o afiado_init) e sem ele. */
static void reduzida(void) {
    static const double kFr[3] = {0.0, 0.5, 0.25}, kGpt[2] = {0.5, 0.375};
    int ie, ig, ifr, esp, jogo, af, k, i;
    int casos[2] = {0, 0}, novoFora[2] = {0, 0}, antesFora[2] = {0, 0}, antesMax[2] = {0, 0}, mudou[2] = {0, 0};
    char txt[260];
    for (ie = 0; ie < 5; ie++) {
        double s = kEsc[ie];
        for (ig = 0; ig < 2; ig++) {
            double gpt = kGpt[ig];
            float p = (float)(1.0 / (gpt * s)), pGs = p * (float)s;
            for (ifr = 0; ifr < 3; ifr++) {
                float lo = (float)(P0 + kFr[ifr]), hi = (float)(P0 + N + kFr[ifr]);
                for (esp = 0; esp < 2; esp++) {
                    for (jogo = 0; jogo < 2; jogo++) {
                        for (af = 0; af < 2; af++) {
                            if (af && ie == 0) {
                                continue; /* (o afiado não liga na escala 1) */
                            }
                            for (k = 0; k < 16; k++) {
                                double x0 = 100.0 + k / 16.0, e0 = x0 * s, e1 = (x0 + N * gpt) * s;
                                int foraN = 0, foraA = 0;
                                for (i = (int)floor(e0) - 1; i <= (int)ceil(e1) + 1; i++) {
                                    double c = i + 0.5, d;
                                    float t, tc, a, b, w, a0, b0, w0, f, g;
                                    int fn, fa;
                                    if (c < e0 || c >= e1) {
                                        continue;
                                    }
                                    d = (c / s - x0) / gpt;
                                    t = (float)(esp ? hi - d : lo + d);
                                    /* sem o afiado: o canto do pixel do GS, uv0 - dx (f - g) como o gs_pixel */
                                    f = (float)c;
                                    g = fl(f / (float)s) * (float)s;
                                    tc = t - (esp ? -p : p) * (f - g);
                                    reduzida_eixo(af ? t : tc, jogo, lo, hi, af, 1, &a, &b, &w);
                                    if (af) { /* o de antes com o afiado: o ps_gs_af (afiado_eixo) */
                                        afiado_eixo(t, p, pGs, jogo, lo, hi, esp ? -1.0f : 1.0f, &a0, &b0, &w0);
                                    } else {  /* sem: o gs_pixel na arte 2D (passo 2 ou mais: sem o ponto do 1/64) */
                                        reduzida_eixo(tc, jogo, lo, hi, 0, 0, &a0, &b0, &w0);
                                    }
                                    fn = le_fora(a, b, w);
                                    fa = le_fora(a0, b0, w0);
                                    sprintf(txt, "reduzida: escala %s, %.3f pixel do GS por texel, fração %.2f%s, jogo %s, %s, "
                                                 "X0 %.4f: pixel %d lê %.2f e %.2f (peso %.3f), fora da peça [%d, %d)",
                                            kEscNome[ie], gpt, kFr[ifr], esp ? ", espelhada" : "", jogo ? "linear" : "ponto",
                                            af ? "afiado" : "sem afiado", x0, i, a, b, w, P0, P0 + N);
                                    confere(fn == 0, txt);
                                    foraN += fn != 0;
                                    foraA += fa != 0;
                                    if (fa - 1 > antesMax[af]) antesMax[af] = fa - 1;
                                    if (fa == 0 && (!af || jogo == 0 || ifr == 0)) {
                                        /* o que já lia dentro da peça lê o mesmo (com o afiado e o jogo linear, a fração
                                           0,5 leva a leitura à grade do GS: muda de propósito) */
                                        sprintf(txt, "reduzida: escala %s, %.3f, fração %.2f%s, jogo %s, %s, X0 %.4f: pixel %d "
                                                     "lia %.2f %.2f %.3f, agora %.2f %.2f %.3f",
                                                kEscNome[ie], gpt, kFr[ifr], esp ? ", espelhada" : "",
                                                jogo ? "linear" : "ponto", af ? "afiado" : "sem afiado", x0, i, a0, b0, w0, a,
                                                b, w);
                                        confere(mesma_leitura(a, b, w, a0, b0, w0), txt);
                                    } else if (fa != 0) {
                                        mudou[af]++;
                                    }
                                }
                                casos[af]++;
                                novoFora[af] += foraN != 0;
                                antesFora[af] += foraA != 0;
                            }
                        }
                    }
                }
            }
        }
    }
    printf("A peça reduzida da vista (pendência 27; 0,5 e 0,375 pixel do GS por texel, as cinco escalas, frações 0, 0,5 e "
           "0,25, espelhada ou não, ponto e linear, 16 posições):\n");
    for (af = 0; af < 2; af++) {
        printf("  %-11s %4d casos: antes %4d com a cor da vizinha (até %.0f%% dela num pixel), agora %d; %d pixels "
               "que liam fora mudaram\n", af ? "com afiado:" : "sem afiado:", casos[af], antesFora[af],
               antesMax[af] / 10.0, novoFora[af], mudou[af]);
    }
}

/* A cópia para a tela: src texels da imagem do GS para dst pixels; o bilinear do hardware no ponto do afiado_copia_eixo */
static void copia(const char *nome, double src, int dst) {
    float p = (float)(src / dst);
    int i, j, bordas[2048], misturados = 0, maxb = 0, puros = 0;
    double peso[2048];
    char txt[200];
    memset(bordas, 0, sizeof(bordas));
    for (j = 0; j < 2048; j++) {
        peso[j] = 0.0;
    }
    for (i = 0; i < dst; i++) {
        float t = (float)((i + 0.5) * src / dst), q = afiado_copia_eixo(t, p);
        float a = fl(q - 0.5f), w = q - 0.5f - a;
        int ia = (int)a;
        if (w <= MISTURA) {
            w = 0.0f;
        } else if (w >= 1.0f - MISTURA) {
            w = 0.0f;
            ia++;
        }
        if (ia >= 0 && ia < 2047) {
            peso[ia] += 1.0 - w;
            peso[ia + 1] += w;
            if (w > 0.0f) {
                bordas[ia]++;
                misturados++;
            } else {
                puros++;
            }
        }
        if (p >= 1.0f) {
            sprintf(txt, "cópia %s: reduzida, o bilinear de sempre no pixel %d (%.5f e %.5f)", nome, i, q, t);
            confere(q == t, txt); /* (a mesma conta: o ponto da leitura é o t) */
        }
    }
    if (p < 1.0f) {
        for (j = 0; j < 2048; j++) {
            if (bordas[j] > maxb) maxb = bordas[j];
            sprintf(txt, "cópia %s: borda %d com %d pixels misturados", nome, j, bordas[j]);
            confere(bordas[j] <= 1, txt);
        }
        for (j = 2; j < (int)src - 2; j++) {
            sprintf(txt, "cópia %s: texel %d com peso %.5f, esperado %.5f", nome, j, peso[j], 1.0 / p);
            confere(fabs(peso[j] - 1.0 / p) < 2e-3, txt);
        }
        printf("  %-34s %7.2f -> %4d (%.3f): %4d pixels sem mistura, %4d misturados, até %d por borda\n", nome, src, dst,
               1.0 / p, puros, misturados, maxb);
    } else {
        printf("  %-34s %7.2f -> %4d (%.3f): reduzida, o bilinear de sempre\n", nome, src, dst, 1.0 / p);
    }
}

int main(int argc, char **argv) {
    int i;
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--estraga") == 0) sEstraga = 1;
        if (strcmp(argv[i], "--sem-caixa") == 0) sSemCaixa = 1;
        if (strcmp(argv[i], "-v") == 0) sVerboso = 1;
    }
    arte();
    folha();
    reduzida();
    printf("A cópia para a tela (a área de 512 x 448 do GS na escala, para 1280 x 720 no 16:9 ou 960 x 720 no 4:3):\n");
    copia("escala 1, 16:9, horizontal", 512.0, 1280);
    copia("escala 1, 16:9 e 4:3, vertical", 448.0, 720);
    copia("escala 1, 4:3, horizontal", 512.0, 960);
    copia("escala 1,33, 16:9, horizontal", 512.0 * 4.0 / 3.0, 1280);
    copia("escala 1,33, vertical", 448.0 * 4.0 / 3.0, 720);
    copia("escala 1,5, 16:9, horizontal", 768.0, 1280);
    copia("escala 1,5, vertical", 672.0, 720);
    copia("escala 1,6, 16:9, horizontal", 819.2, 1280);
    copia("escala 1,6, vertical", 716.8, 720);
    copia("escala 1,4, 16:9, horizontal", 716.8, 1280);
    copia("escala 1,4, vertical", 627.2, 720);
    copia("escala 2, 16:9, horizontal", 1024.0, 1280);
    copia("escala 2, vertical", 896.0, 720);
    printf("%d casos, %d falhas%s%s\n", sCasos, sFalhas, sEstraga ? " (com --estraga: o bilinear comum)" : "",
           sSemCaixa ? " (com --sem-caixa: o afiado de antes da correção)" : "");
    return sFalhas != 0;
}
