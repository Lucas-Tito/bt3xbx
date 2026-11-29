/* (BT3_VISTAS_TURNO) O teste no host da decisão das vistas por turno (port/x360/include/vistas_turno.h), usado como está.

   Um modelo da tela e da imagem guardada do backend (as nativas 6 e 7 do gs_d3d.cpp): cada vista desenhada recebe a imagem
   do quadro (o quadro, a vista, a disposição em retângulos de verdade e se o quadro era estável); "repõe" copia a imagem
   guardada no código do retângulo para a vista; "guarda" copia a vista para o código. Em todo quadro, toda vista visível
   tem de mostrar uma imagem dela mesma, da disposição atual, de um quadro estável quando reposta, e com no máximo um quadro
   de idade; repor um código nunca guardado é falha. E a economia: com 3 ou 4 vistas, estável e sem mudança, o quadro tem de
   ser revezado com os grupos pedidos (0 e 1 / 2 e 3; com 3, as duas primeiras / a terceira). Os casos à mão cobrem o
   começo, a pausa, o salto de quadro, a troca de disposição (a fusão), 2 vistas e o backend sem textura; depois uma
   sequência aleatória longa. Antes, o código do retângulo contra o TagView_HudMarker e o TagView_HudRect em todas as
   disposições (contagem, largura do trio e fusões), e códigos distintos para vistas visíveis distintas.

   port/x360/tools/teste_turno.sh compila e roda, e vê o teste recusar as decisões estragadas. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../../include/battle/tag_view_layout.h"
#include "../include/vistas_turno.h"

static int sFalhas;
#define FALHA(...) do { printf("FALHA: " __VA_ARGS__); printf("\n"); if (++sFalhas > 20) exit(1); } while (0)

typedef struct {
    int quadro, vista, estavel, valida;
    int rets[4][4]; /* a disposição inteira em que foi desenhada */
    unsigned vis;
} Imagem;

typedef struct {
    int count, wide, fusao[4];
    int rets[4][4], vis[4];
    unsigned mask;
    unsigned codigos[4];
} Disp;

static void disp_monta(Disp *d) {
    int i;
    TagView_Layout(d->count, d->wide, d->fusao, d->rets, d->vis);
    d->mask = 0;
    for (i = 0; i < 4; i++) {
        d->codigos[i] = 0;
        if (i < d->count && d->vis[i]) {
            d->mask |= 1u << i;
            d->codigos[i] = vt_codigo(d->rets[i]);
        }
    }
}

/* o código do retângulo: o do marcador do HUD, o retângulo de volta, distintos entre as vistas visíveis */
static void testa_codigos(void) {
    int count, wide, g, i, j, n = 0;
    for (count = 1; count <= 4; count++) {
        for (wide = 0; wide < 2; wide++) {
            for (g = 0; g < 81; g++) {
                Disp d;
                int k = g;
                memset(&d, 0, sizeof(d));
                d.count = count;
                d.wide = wide;
                for (i = 0; i < 4; i++) {
                    d.fusao[i] = k % 3 - 1;
                    k /= 3;
                }
                disp_monta(&d);
                for (i = 0; i < count; i++) {
                    int r[4];
                    if (!d.vis[i]) continue;
                    if (d.codigos[i] != (unsigned)(TagView_HudMarker(d.rets[i], 0) & 0x1F)) {
                        FALHA("código %u da vista %d (contagem %d, largura %d, fusão %d) diferente do marcador do HUD %d",
                              d.codigos[i], i, count, wide, g, TagView_HudMarker(d.rets[i], 0) & 0x1F);
                    }
                    TagView_HudRect(0x80 | (int)d.codigos[i], r);
                    if (memcmp(r, d.rets[i], sizeof(r)) != 0) {
                        FALHA("o código %u não volta ao retângulo %d,%d,%d,%d", d.codigos[i], d.rets[i][0], d.rets[i][1],
                              d.rets[i][2], d.rets[i][3]);
                    }
                    if ((VT_MARCA | VT_REPOE | (int)d.codigos[i]) >= VT_MARCA_FIM) {
                        FALHA("o marcador do código %u passa do fim", d.codigos[i]);
                    }
                    for (j = 0; j < i; j++) {
                        if (d.vis[j] && d.codigos[j] == d.codigos[i]) {
                            FALHA("as vistas %d e %d com o mesmo código %u", j, i, d.codigos[i]);
                        }
                    }
                    n++;
                }
            }
        }
    }
    printf("códigos: %d vistas visíveis conferidas\n", n);
}

/* ---- o modelo -------------------------------------------------------------------------------------------------- */

static VtEstado sEst;
static Imagem sTela[4], sGuardada[32];
static unsigned sReveza, sCheios, sQuadros;

static void modelo_zera(void) {
    memset(&sEst, 0, sizeof(sEst));
    memset(sTela, 0, sizeof(sTela));
    memset(sGuardada, 0, sizeof(sGuardada));
}

static int rets_iguais(const int a[4][4], const int b[4][4], unsigned vis) {
    int i;
    for (i = 0; i < 4; i++) {
        if (((vis >> i) & 1u) && memcmp(a[i], b[i], sizeof(a[i])) != 0) return 0;
    }
    return 1;
}

/* um quadro; anterior: o quadro antes deste foi estável, com a mesma disposição e continuo (então tem de revezar) */
static VtQuadro quadro(int q, const Disp *d, int estavel, int deveRevezar, const char *caso) {
    VtQuadro o;
    int v;
    unsigned assin = vt_assinatura(d->mask, d->codigos);
    vt_decide(&sEst, (unsigned)q, d->mask, assin, estavel, &o);
    sQuadros++;
    if (o.motivo == VT_REVEZA) sReveza++; else sCheios++;
    if ((o.desenha | o.repoe) != d->mask || (o.desenha & o.repoe) != 0) {
        FALHA("%s, quadro %d: desenha %x e repõe %x não repartem as visíveis %x", caso, q, o.desenha, o.repoe, d->mask);
    }
    if ((o.guarda & ~o.desenha) != 0) {
        FALHA("%s, quadro %d: guarda %x vista não desenhada (desenha %x)", caso, q, o.guarda, o.desenha);
    }
    if (o.motivo == VT_REVEZA) {
        int n = vt_conta(d->mask);
        unsigned a = 0;
        int k = 0;
        for (v = 0; v < 4 && k < 2; v++) {
            if ((d->mask >> v) & 1u) { a |= 1u << v; k++; }
        }
        if (!estavel || n < 3) {
            FALHA("%s, quadro %d: revezado sem poder (estável %d, %d vistas)", caso, q, estavel, n);
        }
        if (o.desenha != a && o.desenha != (d->mask & ~a)) {
            FALHA("%s, quadro %d: o grupo desenhado %x não é %x nem %x", caso, q, o.desenha, a, d->mask & ~a);
        }
    } else if (deveRevezar) {
        FALHA("%s, quadro %d: cheio (motivo %d) quando devia revezar", caso, q, o.motivo);
    }
    if (o.motivo != VT_REVEZA && (o.guarda != 0) != (estavel && vt_conta(d->mask) >= 3)) {
        FALHA("%s, quadro %d: o quadro cheio (estável %d, %d vistas) guarda %x", caso, q, estavel, vt_conta(d->mask), o.guarda);
    }
    /* a tela: as desenhadas e as repostas */
    for (v = 0; v < 4; v++) {
        if ((o.desenha >> v) & 1u) {
            sTela[v].quadro = q;
            sTela[v].vista = v;
            sTela[v].estavel = estavel;
            sTela[v].valida = 1;
            sTela[v].vis = d->mask;
            memcpy(sTela[v].rets, d->rets, sizeof(d->rets));
        } else if ((o.repoe >> v) & 1u) {
            Imagem *g = &sGuardada[d->codigos[v] & 31u];
            if (!g->valida) {
                FALHA("%s, quadro %d: a vista %d reposta do código %u nunca guardado", caso, q, v, d->codigos[v]);
            }
            sTela[v] = *g;
        }
    }
    for (v = 0; v < 4; v++) {
        if (!((d->mask >> v) & 1u)) continue;
        if (!sTela[v].valida || sTela[v].vista != v || sTela[v].vis != d->mask ||
            !rets_iguais((const int(*)[4])sTela[v].rets, (const int(*)[4])d->rets, d->mask)) {
            FALHA("%s, quadro %d: a vista %d mostra a imagem da vista %d de outra disposição", caso, q, v, sTela[v].vista);
        } else if (sTela[v].quadro < q - 1) {
            FALHA("%s, quadro %d: a vista %d mostra o quadro %d (idade %d)", caso, q, v, sTela[v].quadro, q - sTela[v].quadro);
        } else if (((o.repoe >> v) & 1u) && !sTela[v].estavel) {
            FALHA("%s, quadro %d: a vista %d reposta de um quadro instável (%d)", caso, q, v, sTela[v].quadro);
        }
    }
    /* o ponto P: guarda */
    for (v = 0; v < 4; v++) {
        if ((o.guarda >> v) & 1u) {
            sGuardada[d->codigos[v] & 31u] = sTela[v];
        }
    }
    return o;
}

static Disp disp(int count, int wide, int f0, int f1, int f2, int f3) {
    Disp d;
    memset(&d, 0, sizeof(d));
    d.count = count;
    d.wide = wide;
    d.fusao[0] = f0; d.fusao[1] = f1; d.fusao[2] = f2; d.fusao[3] = f3;
    disp_monta(&d);
    return d;
}

static void espera_desenho(const char *caso, int q, VtQuadro o, unsigned desenha, int motivo) {
    if (o.desenha != desenha || o.motivo != motivo) {
        FALHA("%s, quadro %d: desenhou %x (motivo %d), esperado %x (motivo %d)", caso, q, o.desenha, o.motivo, desenha, motivo);
    }
}

static void casos(void) {
    Disp q4 = disp(4, 0, -1, -1, -1, -1), q3 = disp(3, 0, -1, -1, -1, -1), q3l = disp(3, 1, -1, -1, -1, -1);
    Disp q2 = disp(2, 0, -1, -1, -1, -1), q4f = disp(4, 0, 0, 0, -1, -1); /* 0 e 1 fundidos: três vistas */
    Disp q4d = disp(4, 0, 0, -1, -1, 0); /* 0 e 3 na diagonal: as quatro seguem */
    VtQuadro o;
    int q;

    /* quatro vistas: o primeiro quadro cheio e guarda todas, depois 0 e 1, 2 e 3 */
    modelo_zera();
    o = quadro(1, &q4, 1, 0, "4 vistas");
    espera_desenho("4 vistas", 1, o, 15, VT_MUDOU);
    if (o.guarda != 15) FALHA("4 vistas: o primeiro quadro guarda %x", o.guarda);
    for (q = 2; q < 12; q++) {
        o = quadro(q, &q4, 1, 1, "4 vistas");
        espera_desenho("4 vistas", q, o, q % 2 == 0 ? 3u : 12u, VT_REVEZA);
    }
    /* a pausa: cheio sem guardar; o primeiro estável depois dela cheio de novo; depois reveza */
    o = quadro(q, &q4, 0, 0, "pausa");
    espera_desenho("pausa", q, o, 15, VT_INSTAVEL);
    if (o.guarda != 0) FALHA("pausa: guardou %x", o.guarda);
    q++;
    o = quadro(q, &q4, 1, 0, "depois da pausa");
    espera_desenho("depois da pausa", q, o, 15, VT_SEM_IMAGEM);
    q++;
    o = quadro(q, &q4, 1, 1, "volta a revezar");
    espera_desenho("volta a revezar", q, o, 3, VT_REVEZA);
    q++;
    /* um salto de quadro (o quadro com uma vista só, pelo Battle_Draw) */
    q += 2;
    o = quadro(q, &q4, 1, 0, "salto");
    espera_desenho("salto", q, o, 15, VT_MUDOU);
    q++;
    o = quadro(q, &q4, 1, 1, "salto");
    q++;
    /* a fusão de 0 e 1: três vistas noutra disposição, cheio; depois as duas primeiras visíveis e a terceira */
    o = quadro(q, &q4f, 1, 0, "fusão");
    espera_desenho("fusão", q, o, q4f.mask, VT_MUDOU);
    q++;
    {
        unsigned a = vt_primeiro(q4f.mask);
        int k;
        for (k = 0; k < 6; k++, q++) {
            o = quadro(q, &q4f, 1, 1, "fusão");
            espera_desenho("fusão", q, o, k % 2 == 0 ? a : q4f.mask & ~a, VT_REVEZA);
        }
    }
    /* a diagonal: as quatro, com retângulos de antes; a troca de disposição é cheia */
    o = quadro(q, &q4d, 1, 0, "diagonal");
    q++;
    for (; q < 60; q++) quadro(q, &q4d, 1, 1, "diagonal");
    /* três vistas: 0 e 1 / 2; o trio largo é outra disposição */
    modelo_zera();
    quadro(100, &q3, 1, 0, "3 vistas");
    for (q = 101; q < 110; q++) {
        o = quadro(q, &q3, 1, 1, "3 vistas");
        espera_desenho("3 vistas", q, o, q % 2 ? 3u : 4u, VT_REVEZA);
    }
    o = quadro(q, &q3l, 1, 0, "3 vistas largas");
    espera_desenho("3 vistas largas", q, o, 7, VT_MUDOU);
    for (q++; q < 120; q++) quadro(q, &q3l, 1, 1, "3 vistas largas");
    /* duas vistas: sempre cheio, nada guardado */
    for (; q < 130; q++) {
        o = quadro(q, &q2, 1, 0, "2 vistas");
        espera_desenho("2 vistas", q, o, 3, VT_POUCAS);
        if (o.guarda != 0) FALHA("2 vistas: guardou %x", o.guarda);
    }
    /* o backend sem a textura (o jogo passa estável 0): sempre cheio */
    for (; q < 140; q++) {
        o = quadro(q, &q4, 0, 0, "sem textura");
        espera_desenho("sem textura", q, o, 15, VT_INSTAVEL);
    }
}

/* uma sequência aleatória: pausas, saltos e trocas de disposição */
static void aleatorio(unsigned n) {
    Disp ds[16];
    int nd = 0, atual = 0, q = 1, estAnt = 0, mesma = 0, k;
    unsigned i, semente = 12345;
    modelo_zera();
    for (k = 0; k < 16; k++) {
        int count = 2 + k % 3, g = (k * 7) % 81, f[4], j;
        for (j = 0; j < 4; j++) { f[j] = g % 3 - 1; g /= 3; }
        ds[nd++] = disp(count, k & 1, f[0], f[1], f[2], f[3]);
    }
    for (i = 0; i < n; i++) {
        int estavel, continuo = 1, deve;
        semente = semente * 1103515245u + 12345u;
        if ((semente >> 16) % 97 == 0) { atual = (int)((semente >> 8) % (unsigned)nd); mesma = 0; }
        if ((semente >> 20) % 89 == 0) { q += 1 + (int)((semente >> 4) % 3); continuo = 0; }
        estavel = (semente >> 12) % 23 != 0;
        deve = estavel && estAnt && mesma && continuo && vt_conta(ds[atual].mask) >= 3;
        quadro(q, &ds[atual], estavel, deve, "aleatório");
        estAnt = estavel;
        mesma = 1;
        q++;
    }
}

int main(void) {
    testa_codigos();
    casos();
    aleatorio(200000);
    printf("%u quadros: %u revezados, %u cheios\n", sQuadros, sReveza, sCheios);
    if (sReveza == 0) FALHA("nenhum quadro revezado");
    if (sFalhas) {
        printf("FALHA: %d\n", sFalhas);
        return 1;
    }
    printf("ok\n");
    return 0;
}
