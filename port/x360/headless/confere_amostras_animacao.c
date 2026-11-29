/* Comparador PC dos registros canônicos dos leitores isolados.
   Metadados/cursores são exatos; libm admite erro relativo/absoluto 2e-6. */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

typedef unsigned int u32;
static double absoluto(double a) { return a < 0 ? -a : a; }
static int iguais(u32 a, u32 b, double *nao_finitos) {
    float fa, fb;
    double da, db, escala;
    if (a == b) {
        if ((a & 0x7F800000u) == 0x7F800000u) *nao_finitos += 1;
        return 1;
    }
    if ((a & 0x7F800000u) == 0x7F800000u || (b & 0x7F800000u) == 0x7F800000u) {
        if ((a & 0x7FFFFFFFu) > 0x7F800000u && (b & 0x7FFFFFFFu) > 0x7F800000u) {
            *nao_finitos += 1; return 1;
        }
        return 0;
    }
    memcpy(&fa, &a, 4); memcpy(&fb, &b, 4);
    da = fa; db = fb;
    escala = absoluto(da) > absoluto(db) ? absoluto(da) : absoluto(db);
    if (escala < 1) escala = 1;
    return absoluto(da - db) <= 2e-6 * escala;
}
int main(int argc, char **argv) {
    FILE *a, *b;
    u32 x[12] = {0}, y[12] = {0};
    double linhas = 0, amostras = 0, eventos = 0, animacoes = 0, nao_finitos = 0;
    size_t n, m;
    unsigned i;
    if (argc != 3 || sizeof(float) != 4 || sizeof(u32) != 4) return 2;
    a = fopen(argv[1], "rb"); b = fopen(argv[2], "rb");
    if (!a || !b) return 2;
    for (;;) {
        n = fread(x, 1, sizeof(x), a); m = fread(y, 1, sizeof(y), b);
        if (!n && !m) break;
        if (n != sizeof(x) || m != sizeof(y)) goto diferente;
        for (i = 0; i < 12; i++) {
            if (i >= 4 && (x[0] == 1 || x[0] == 3)) {
                if (!iguais(x[i], y[i], &nao_finitos)) goto diferente;
            } else if (x[i] != y[i]) goto diferente;
        }
        if (x[0] != 1 && x[0] != 3 && x[0] != 10 && x[0] != 11 && x[0] != 12 && x[0] != 13) goto diferente;
        linhas += 1;
        if (x[0] == 1) amostras += 1;
        if (x[0] == 10) animacoes += 1;
        if (x[0] == 12) eventos += 1;
    }
    if (ferror(a) || ferror(b) || !linhas) goto diferente;
    fclose(a); fclose(b);
    printf("CONFORME linhas=%.0f amostras=%.0f eventos=%.0f animacoes=%.0f componentes_nao_finitos=%.0f\n",
           linhas, amostras, eventos, animacoes, nao_finitos);
    return 0;
diferente:
    fprintf(stderr, "DIFERENÇA após %.0f registros; tipos %u/%u\n", linhas, x[0], y[0]);
    fclose(a); fclose(b);
    return 1;
}
