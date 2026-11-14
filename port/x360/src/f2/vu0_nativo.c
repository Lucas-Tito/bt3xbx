/* Núcleos da VU0: só ponteiros e inteiros cruzam a fronteira de ABI.
 * No 360 a thread já está em truncamento; a variante de teste restaura o
 * arredondamento do restante da build PPC, que usa float por software.
 */
#include "../../include/vu0_nativo.h"
/* Configuração antes de iniciar a thread do jogo, sem getenv nas contas. */
int gVnAtivo = 1;
void Vn_Configurar(const char *valor) {
    gVnAtivo = !(valor && valor[0] == '0' && valor[1] == 0);
}
#ifdef BT3_TESTE_VU0_NATIVO
#include <fenv.h>
#define VN_DECLARA_MODO int vn_modo
#define VN_TRUNCA vn_modo = fegetround(); fesetround(FE_TOWARDZERO)
#define VN_RESTAURA fesetround(vn_modo)
#else
#define VN_DECLARA_MODO
#define VN_TRUNCA
#define VN_RESTAURA
#endif

/* O produto arredonda antes da soma, na mesma função. Conservar /fp:precise
 * e conferir o binário depois do link; no GCC usar -ffp-contract=off.
 */
#ifdef _MSC_VER
#pragma fp_contract(off)
#endif
int Vn_Op4(const VnBits *a, const VnBits *b,
                         const VnBits *acc, VnBits *out, int op) {
    const float *fa = (const float *)a, *fb = (const float *)b;
    const float *fc = (const float *)acc;
    float *fo = (float *)out;
    float x, y, z, w;
    VN_DECLARA_MODO;
    if (!gVnAtivo) return 0;
    if (!Vn_Entradas(a, 4) || !Vn_Entradas(b, 4) ||
        (acc && !Vn_Entradas(acc, 4))) return 0;
    VN_TRUNCA;
    /* Todos os resultados precedem a escrita, inclusive com saída sobreposta. */
#define VN_COMPONENTE(i, d) do { \
    if (!op) d = fa[i] + fb[i]; \
    else { float p = fa[i] * fb[i]; d = acc ? fc[i] + p : p; } \
} while (0)
    VN_COMPONENTE(0, x);
    VN_COMPONENTE(1, y);
    VN_COMPONENTE(2, z);
    VN_COMPONENTE(3, w);
#undef VN_COMPONENTE
    fo[0] = x; fo[1] = y; fo[2] = z; fo[3] = w;
    VN_RESTAURA;
    return 1;
}

int Vn_Bc4(const VnBits *a, VnBits b,
                         const VnBits *acc, VnBits *out, int op) {
    VnBits bb[4];
    bb[0] = bb[1] = bb[2] = bb[3] = b;
    return Vn_Op4(a, bb, acc, out, op);
}

int Vn_MtxApply(const VnBits *r, const VnBits *v, VnBits *out) {
    const float *fr = (const float *)r, *fv = (const float *)v;
    float *fo = (float *)out;
    float v0, v1, v2, v3, x, y, z, w;
    VN_DECLARA_MODO;
    if (!gVnAtivo) return 0;
    if (!Vn_Entradas(r, 16) || !Vn_Entradas(v, 4)) return 0;
    VN_TRUNCA;
    v0 = fv[0]; v1 = fv[1]; v2 = fv[2]; v3 = fv[3];
#define VN_COLUNA(c, d) do { \
    float a = fr[c] * v0 + fr[4 + c] * v1; \
    a = a + fr[8 + c] * v2; \
    d = a + fr[12 + c] * v3; \
} while (0)
    VN_COLUNA(0, x);
    VN_COLUNA(1, y);
    VN_COLUNA(2, z);
    VN_COLUNA(3, w);
#undef VN_COLUNA
    fo[0] = x; fo[1] = y; fo[2] = z; fo[3] = w;
    VN_RESTAURA;
    return 1;
}
/* (BT3_VU0_BLOCOS) Por que o bloco dá os mesmos bits que as 4n instruções uma a uma: com as 16 + 4n
 * entradas em zero ou 2^-30 <= |x| <= 2^30, todo produto fica entre 2^-60 e 2^60 e toda soma parcial é
 * zero ou tem módulo entre 2^-83 e 2^62: nunca denormal, infinito nem NaN. Nessa faixa as duas
 * aritméticas da VU0 (o modelo inteiro e a FPU do 360 em truncamento) dão o resultado exato truncado,
 * a mesma conta do IEEE, tanto quando a instrução passa pelo Vn_Op4 quanto quando cai no Sf_*Bits.
 * Por isso o ACC intermediário não precisa da guarda: a instrução seguinte daria os mesmos bits pelos
 * dois caminhos. Os produtos são R * V e as somas ACC + produto, na ordem do Vn_Op4. */
int gVnBlocos = 0;
static int vn_um(const char *v) { return v && v[0] == '1' && v[1] == 0; }
void Vn_ConfigurarBlocos(const char *liga, const char *confere) {
    gVnBlocos = vn_um(confere) ? 2 : vn_um(liga) ? 1 : 0;
}
/* s cobre só parte das linhas de V: a linha i de s seria gravada antes de uma linha de V que ela cobre
 * ser lida. s igual a V (ou sem nada em comum) é seguro, linha por linha. */
static int vn_parcial(const VnBits *s, const VnBits *v, int n) {
    const char *a = (const char *)s, *b = (const char *)v;
    return s != v && a < b + 16 * n && b < a + 16 * n;
}
int Vn_Bloco(const VnBits *r0, const VnBits *r1, const VnBits *r2, const VnBits *r3,
             const VnBits *v, int n, VnBits *s1, VnBits *s2, VnBits *acc) {
    const float *f0 = (const float *)r0, *f1 = (const float *)r1;
    const float *f2 = (const float *)r2, *f3 = (const float *)r3;
    float a0, a1, a2, a3, b0, b1, b2, b3, c0, c1, c2, c3, d0, d1, d2, d3;
    float k0 = 0, k1 = 0, k2 = 0, k3 = 0;
    int i;
    VN_DECLARA_MODO;
    if (!gVnAtivo) return 0;
    if (!Vn_Entradas(r0, 4) || !Vn_Entradas(r1, 4) || !Vn_Entradas(r2, 4) ||
        !Vn_Entradas(r3, 4) || !Vn_Entradas(v, 4 * n)) return 0;
    if (vn_parcial(s1, v, n) || (s2 && vn_parcial(s2, v, n))) return 0;
    /* R inteira antes da primeira escrita: s pode ser a própria R. */
    a0 = f0[0]; a1 = f0[1]; a2 = f0[2]; a3 = f0[3];
    b0 = f1[0]; b1 = f1[1]; b2 = f1[2]; b3 = f1[3];
    c0 = f2[0]; c1 = f2[1]; c2 = f2[2]; c3 = f2[3];
    d0 = f3[0]; d1 = f3[1]; d2 = f3[2]; d3 = f3[3];
    VN_TRUNCA;
    for (i = 0; i < n; i++) {
        const float *fv = (const float *)v + 4 * i;
        float x = fv[0], y = fv[1], z = fv[2], w = fv[3], p0, p1, p2, p3;
        float *o = (float *)s1 + 4 * i;
        k0 = a0 * x; k1 = a1 * x; k2 = a2 * x; k3 = a3 * x;
        p0 = b0 * y; p1 = b1 * y; p2 = b2 * y; p3 = b3 * y;
        k0 = k0 + p0; k1 = k1 + p1; k2 = k2 + p2; k3 = k3 + p3;
        p0 = c0 * z; p1 = c1 * z; p2 = c2 * z; p3 = c3 * z;
        k0 = k0 + p0; k1 = k1 + p1; k2 = k2 + p2; k3 = k3 + p3;
        p0 = d0 * w; p1 = d1 * w; p2 = d2 * w; p3 = d3 * w;
        p0 = k0 + p0; p1 = k1 + p1; p2 = k2 + p2; p3 = k3 + p3;
        o[0] = p0; o[1] = p1; o[2] = p2; o[3] = p3;
        if (s2) {
            float *q = (float *)s2 + 4 * i;
            q[0] = p0; q[1] = p1; q[2] = p2; q[3] = p3;
        }
    }
    ((float *)acc)[0] = k0; ((float *)acc)[1] = k1; ((float *)acc)[2] = k2; ((float *)acc)[3] = k3;
    VN_RESTAURA;
    return 1;
}
/* (BT3_VU0_DIRETO) */
int gVnDireto = 0;
void Vn_ConfigurarDireto(const char *liga, const char *confere) {
    gVnDireto = vn_um(confere) ? 2 : vn_um(liga) ? 1 : 0;
}
static VN_INLINE int vn_255(VnBits u) { return (u & 0x7f800000u) == 0x7f800000u; }
int Vn_Dist2(const VnBits *p, const VnBits *nos, int n, const VnBits *um, VnBits *out) {
    const float *fp = (const float *)p;
    float px, py, pz, u;
    int i;
    VN_DECLARA_MODO;
    if (vn_255(p[0]) | vn_255(p[1]) | vn_255(p[2]) | vn_255(*um)) return 0;
    for (i = 0; i < n; i++) {
        if (vn_255(nos[4 * i]) | vn_255(nos[4 * i + 1]) | vn_255(nos[4 * i + 2])) return 0;
    }
    px = fp[0]; py = fp[1]; pz = fp[2]; u = *(const float *)um;
    VN_TRUNCA;
    for (i = 0; i < n; i++) {
        const float *q = (const float *)nos + 4 * i;
        float dx = px + -q[0], dy = py + -q[1], dz = pz + -q[2];
        float tx = dx * dx, ty = dy * dy, tz = dz * dz, a;
        a = tx + ty;
        tz = u * tz;
        ((float *)out)[i] = a + tz;
    }
    VN_RESTAURA;
    return 1;
}
#ifdef _MSC_VER
#pragma fp_contract(on)
#endif
