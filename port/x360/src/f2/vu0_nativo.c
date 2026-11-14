/* Núcleos da VU0: só ponteiros e inteiros cruzam a fronteira de ABI.
 * No 360 a thread já está em truncamento; a variante de teste restaura o
 * arredondamento do restante da build PPC, que usa float por software.
 */
#include "../../include/vu0_nativo.h"
/* (BT3_VU0_DIRETO2) a raiz da FPU em double: o fsqrt do 360 pelo intrínseco (sem a VMX), o sqrt do host no teste */
#ifdef _MSC_VER
#define NOVMX
#include <ppcintrinsics.h>
#define VN_RAIZ_DUPLA(x) __fsqrt(x)
#else
#include <math.h>
#define VN_RAIZ_DUPLA(x) sqrt(x)
#endif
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
/* (BT3_VU0_DIRETO2) Por que dá os mesmos bits que vu0_b.c no 360: lá cada conta é a mesma fadds/fmuls/fdivs da FPU em
 * truncamento (softfloat_ps2_inl.h do 360, float360.c), só que com o resultado indo para os bits e voltando pela
 * memória entre uma e outra. Aqui as mesmas contas, na mesma ordem, ficam nos registradores (um float de precisão
 * simples guardado e relido é o mesmo). As entradas com expoente 255 recusam; daí para a frente nada vira infinito nem
 * NaN (em truncamento o estouro dá o maior número), e a ordem dos operandos que o cl escolher não muda nada. Onde
 * vu0_b.c olha os bits de um resultado (o on_screen, o zero da divisão, o expoente da raiz) a comparação de float diz o
 * mesmo para todo número finito, denormais incluídos (o 360 calcula denormais: decisão 5). */
int gVnDireto2 = 0;
int gVnDireto2Estraga = 0;
void Vn_ConfigurarDireto2(const char *liga, const char *confere) {
    gVnDireto2 = vn_um(confere) ? 2 : vn_um(liga) ? 1 : 0;
}
int gVnLuz = 0;
int gVnLuzEstraga = 0;
void Vn_ConfigurarLuz(const char *liga, const char *confere) {
    gVnLuz = vn_um(confere) ? 2 : vn_um(liga) ? 1 : 0;
}
/* 2^-126 (o menor normal) e o maior float: lidos da memória, sem conversão de bits na conta */
static const VnBits vnMenorNormal = 0x00800000u, vnMaior = 0x7f7fffffu;
#define VN_F(b) (*(const float *)&(b))

/* RefVu0_SqrtBits (vu0_a.c): a raiz de |d| truncada; expoente 0 (zero e denormal) dá +0. A raiz em double truncada e
 * depois truncada para float é a raiz truncada direto (truncar duas vezes é truncar uma), e a raiz de um normal é
 * normal. d com expoente < 255. */
static VN_INLINE float vn_raiz_trunca(float d) {
    float a = d < 0.0f ? -d : d;
    return a >= VN_F(vnMenorNormal) ? (float)VN_RAIZ_DUPLA((double)a) : 0.0f;
}
void Vn_RaizTruncaBits(const VnBits *x, VnBits *out) {
    float r;
    VN_DECLARA_MODO;
    VN_TRUNCA;
    r = vn_raiz_trunca(*(const float *)x);
    VN_RESTAURA;
    *(float *)out = r;
}

/* Ref_Vec3_Normalize: d = (x x + y y) + vf3.x (z z); len = vf0.x + raiz(d); q = vf0.w / len (len = 0: o maior número,
 * com o sinal de vf0.w ^ len, que aqui é +); out = (x q, y q, z q, vf0.w - vf0.w = +0). */
int Vn_Normaliza(const VnBits *v, const VnBits *vf, VnBits *out) {
    const float *fv = (const float *)v, *ff = (const float *)vf;
    float x, y, z, u, tx, ty, tz, a, d, len, q, ox, oy, oz;
    VN_DECLARA_MODO;
    if (vn_255(v[0]) | vn_255(v[1]) | vn_255(v[2]) | vn_255(vf[12]) | (vf[0] != 0u) | (vf[3] != 0x3f800000u)) return 0;
    x = fv[0]; y = fv[1]; z = fv[2]; u = ff[12];
    VN_TRUNCA;
    tx = x * x; ty = y * y; tz = z * z;
    a = tx + ty;
    tz = u * tz;
    d = a + tz;
    len = ff[0] + vn_raiz_trunca(d);
    q = len == 0.0f ? VN_F(vnMaior) : ff[3] / len;
    ox = x * q; oy = y * q; oz = z * q;
    VN_RESTAURA;
    ((float *)out)[0] = ox; ((float *)out)[1] = oy; ((float *)out)[2] = oz; out[3] = 0u;
    return 1;
}

/* f_toi (vu0_b.c): vezes 2^shift, truncado para zero, saturado. Sem NaN aqui. */
static VN_INLINE int vn_toi(float f, double escala) {
    double d = (double)f * escala;
    if (d >= 2147483648.0) return 0x7FFFFFFF;
    if (d <= -2147483648.0) return -2147483647 - 1;
    return (int)d;
}

/* Ref_Vu0Cur_ProjectPoint: p = mtx_apply(vf16..19, v) (((r0 v.x + r1 v.y) + r2 v.z) + r3 v.w, como o Vn_MtxApply);
 * q = vf0.w / p.w; p.xyz *= q; out = to_gs(p) (x e y em 12.4, z e w inteiros, w sem dividir); *tela = on_screen(p):
 * p.x - 0, p.y - 0, p.w - 0, 4096 - p.x e 4096 - p.y sem zero nem sinal, isto é, maiores que zero. */
int Vn_Projeta(const VnBits *cur, const VnBits *v, const VnBits *um, int *out, int *tela) {
    const float *fr = (const float *)cur, *fv = (const float *)v;
    float v0, v1, v2, v3, x, y, z, w, q;
    VnBits ruim = vn_255(*um);
    int i, ix, iy, iz, iw, ok;
    VN_DECLARA_MODO;
    for (i = 0; i < 16; i++) ruim |= vn_255(cur[i]);
    ruim |= vn_255(v[0]) | vn_255(v[1]) | vn_255(v[2]) | vn_255(v[3]);
    if (ruim) return 0;
    v0 = fv[0]; v1 = fv[1]; v2 = fv[2]; v3 = fv[3];
    VN_TRUNCA;
#define VN_PROJ_COLUNA(c, d) do { \
    float s = fr[c] * v0 + fr[4 + c] * v1; \
    s = s + fr[8 + c] * v2; \
    d = s + fr[12 + c] * v3; \
} while (0)
    VN_PROJ_COLUNA(0, x);
    VN_PROJ_COLUNA(1, y);
    VN_PROJ_COLUNA(2, z);
    VN_PROJ_COLUNA(3, w);
#undef VN_PROJ_COLUNA
    if (w == 0.0f) {
        VN_RESTAURA;
        return 0;
    }
    q = *(const float *)um / w;
    x = x * q; y = y * q; z = z * q;
    ok = (x > 0.0f) & (y > 0.0f) & (w > 0.0f) & (4096.0f + -x > 0.0f) & (4096.0f + -y > 0.0f);
    ix = vn_toi(x, 16.0); iy = vn_toi(y, 16.0); iz = vn_toi(z, 1.0); iw = vn_toi(w, 1.0);
    VN_RESTAURA;
    out[0] = ix; out[1] = iy; out[2] = iz; out[3] = iw;
    *tela = ok;
    return 1;
}

/* Ref_Vec3_Dot (dot3): (a.x b.x + a.y b.y) + vf3.x (a.z b.z) */
int Vn_Dot3(const VnBits *a, const VnBits *b, const VnBits *um, VnBits *out) {
    const float *fa = (const float *)a, *fb = (const float *)b;
    float tx, ty, tz, s;
    VN_DECLARA_MODO;
    if (vn_255(a[0]) | vn_255(a[1]) | vn_255(a[2]) | vn_255(b[0]) | vn_255(b[1]) | vn_255(b[2]) | vn_255(*um)) return 0;
    VN_TRUNCA;
    tx = fa[0] * fb[0]; ty = fa[1] * fb[1]; tz = fa[2] * fb[2];
    s = tx + ty;
    tz = *(const float *)um * tz;
    s = s + tz;
    VN_RESTAURA;
    *(float *)out = s;
    return 1;
}

/* Ref_Vec3_Cross: (a.y b.z - b.y a.z, a.z b.x - b.z a.x, a.x b.y - b.x a.y, b.w - b.w), cada "-" como a + (-b) */
int Vn_Cruz(const VnBits *a, const VnBits *b, VnBits *out) {
    const float *fa = (const float *)a, *fb = (const float *)b;
    float ax, ay, az, bx, by, bz, bw, x, y, z, w;
    VN_DECLARA_MODO;
    if (vn_255(a[0]) | vn_255(a[1]) | vn_255(a[2]) | vn_255(b[0]) | vn_255(b[1]) | vn_255(b[2]) | vn_255(b[3])) return 0;
    ax = fa[0]; ay = fa[1]; az = fa[2]; bx = fb[0]; by = fb[1]; bz = fb[2]; bw = fb[3];
    VN_TRUNCA;
    x = ay * bz; y = by * az; x = x + -y;
    y = az * bx; z = bz * ax; y = y + -z;
    z = ax * by; w = bx * ay; z = z + -w;
    w = bw + -bw;
    VN_RESTAURA;
    ((float *)out)[0] = x; ((float *)out)[1] = y; ((float *)out)[2] = z; ((float *)out)[3] = w;
    return 1;
}

/* Ref_Vec4_Scale (n = 4) e Ref_Vec3_Scale (n = 3, w copiado de v) */
int Vn_Escala(const VnBits *v, const VnBits *s, int n, VnBits *out) {
    const float *fv = (const float *)v;
    float f, x, y, z, w = 0.0f;
    VnBits bw = v[3];
    VN_DECLARA_MODO;
    if (vn_255(v[0]) | vn_255(v[1]) | vn_255(v[2]) | vn_255(*s) | (n == 4 && vn_255(bw))) return 0;
    f = *(const float *)s;
    VN_TRUNCA;
    x = fv[0] * f; y = fv[1] * f; z = fv[2] * f;
    if (n == 4) w = fv[3] * f;
    VN_RESTAURA;
    ((float *)out)[0] = x; ((float *)out)[1] = y; ((float *)out)[2] = z;
    if (n == 4) ((float *)out)[3] = w;
    else out[3] = bw;
    return 1;
}

/* Ref_Vec4_Sub: a + (-b), quatro componentes */
int Vn_Sub4(const VnBits *a, const VnBits *b, VnBits *out) {
    const float *fa = (const float *)a, *fb = (const float *)b;
    float x, y, z, w;
    VN_DECLARA_MODO;
    if (vn_255(a[0]) | vn_255(a[1]) | vn_255(a[2]) | vn_255(a[3]) | vn_255(b[0]) | vn_255(b[1]) | vn_255(b[2]) |
        vn_255(b[3])) return 0;
    VN_TRUNCA;
    x = fa[0] + -fb[0]; y = fa[1] + -fb[1]; z = fa[2] + -fb[2]; w = fa[3] + -fb[3];
    VN_RESTAURA;
    ((float *)out)[0] = x; ((float *)out)[1] = y; ((float *)out)[2] = z; ((float *)out)[3] = w;
    return 1;
}

/* A raiz ao mais próximo de um normal positivo com a FPU em truncamento, sem trocar o modo (2,4 us no 360, decisão 5):
 * r = raiz truncada (como acima); ru = o float seguinte (r + r 2^-23 é exato em double e fica entre r + 1 ulp e
 * r + 2 ulp, e o truncamento para float dá r + 1 ulp); o meio m = (r + ru) / 2 e m m são exatos em double (25 e 50 bits).
 * A raiz de x nunca cai no meio (o quadrado de um número de 25 bits terminado em 1 não cabe em 24 bits), então ela
 * passa do meio se e só se x > m m. Em arredondamento ao mais próximo o r já sai certo e a escolha também. */
int Vn_RaizPerto(const VnBits *x, VnBits *out) {
    float f, r, ru;
    double rd, m;
    if (*x < 0x00800000u || *x > 0x7f7fffffu) return 0;
    f = *(const float *)x;
    {
        VN_DECLARA_MODO;
        VN_TRUNCA;
        r = (float)VN_RAIZ_DUPLA((double)f);
        rd = (double)r;
        ru = (float)(rd + rd * (1.0 / 8388608.0));
        m = (rd + (double)ru) * 0.5;
        if ((double)f > m * m) r = ru;
        VN_RESTAURA;
    }
    *(float *)out = r;
    return 1;
}
#ifdef _MSC_VER
#pragma fp_contract(on)
#endif
