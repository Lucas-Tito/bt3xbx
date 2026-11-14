#ifndef BT3_VU0_NATIVO_H
#define BT3_VU0_NATIVO_H
/* FPU em truncamento, sem fast-math. A faixa conservadora evita todo limite
 * diferente entre o modelo inteiro e a FPU: zero ou 2^-30 <= |x| <= 2^30.
 * Produtos ficam entre 2^-60 e 2^60; a menor parcela tem passo 2^-83.
 * Mesmo as três somas da matriz não podem produzir denormal nem estouro.
 * A classificação usa os bits de entrada, inclusive sob flush-to-zero.
 * Compilar com -fno-strict-aliasing (ou o modelo de alias do cl do XDK).
 * Saída e estado só são publicados depois de aceitar todos os operandos.
 */
#include <string.h>
#ifdef _MSC_VER
/* A CRT do XDK não fornece stdint.h nem a palavra inline em C. */
typedef unsigned int VnBits;
#define VN_INLINE __inline
#define VN_SEM_INLINE __declspec(noinline)
#else
#include <stdint.h>
typedef uint32_t VnBits;
#define VN_INLINE inline
#define VN_SEM_INLINE __attribute__((noinline, noclone))
#endif

static VN_INLINE int Vn_Aceita(VnBits u) {
    VnBits a = u & 0x7fffffffu;
    return a == 0 || (a >= 0x30800000u && a <= 0x4e800000u);
}

static VN_INLINE int Vn_Entradas(const VnBits *u, int n) {
    int i;
    for (i = 0; i < n; ++i) {
        if (!Vn_Aceita(u[i])) return 0;
    }
    return 1;
}

/* A implementação só recebe ponteiros e inteiros, inclusive na build de teste
 * PPC que chama estes núcleos de hardware a partir da ABI soft-float. */
void Vn_Configurar(const char *valor);
extern int gVnAtivo;
int Vn_Op4(const VnBits *a, const VnBits *b, const VnBits *acc, VnBits *out, int op);
int Vn_Bc4(const VnBits *a, VnBits b, const VnBits *acc, VnBits *out, int op);
int Vn_MtxApply(const VnBits *r, const VnBits *v, VnBits *out);

/* (BT3_VU0_BLOCOS; padrão 1 no 360 desde 14/11/2026, "0" desliga) As rotinas de matriz de vu0_a.c numa chamada só, no lugar de 4n instruções
 * emuladas uma a uma, e sem as flags que ninguém lê. gVnBlocos: 0 desligado, 1 ligado, 2 conferência
 * (BT3_VU0_BLOCOS_CONFERE=1: calcula pelo bloco e pelas instruções e conta as divergências no diário).
 * Lido antes de a thread do jogo começar, como o gVnAtivo. */
void Vn_ConfigurarBlocos(const char *liga, const char *confere);
extern int gVnBlocos;
/* n linhas (1 a 4), todas com máscara xyzw, na forma das rotinas de matriz da VU0:
 *   ACC = R0 * V[i].x; ACC = ACC + R1 * V[i].y; ACC = ACC + R2 * V[i].z; s[i] = ACC + R3 * V[i].w
 * (vmulax, vmadday, vmaddaz, vmaddw). Grava s1 (e s2, se não for NULL) e o ACC da última linha, só
 * depois de aceitar as 16 + 4n entradas pela mesma faixa dos núcleos acima. s1 e s2 podem ser as
 * próprias linhas de V ou as de R; sobreposição parcial com V recusa. */
int Vn_Bloco(const VnBits *r0, const VnBits *r1, const VnBits *r2, const VnBits *r3,
             const VnBits *v, int n, VnBits *s1, VnBits *s2, VnBits *acc);

/* (BT3_VU0_DIRETO, padrão 0) Contas que o jogo faz por funções da VU0 de vu0_b.c sem nada de estado (Vec4_Sub,
 * Vec3_LengthSq, Mtx_MulVec4) feitas direto, sem as cópias de estrutura entre elas. gVnDireto: 0, 1 ligado, 2
 * conferência (BT3_VU0_DIRETO_CONFERE=1: calcula pelos dois caminhos, fica o de antes, conta as divergências). */
void Vn_ConfigurarDireto(const char *liga, const char *confere);
extern int gVnDireto;
/* out[i] = Vec3_LengthSq(p - nos[i]) para i < n, como vu0_b.c no 360: dx = p.x + (-no.x) (o f_sub), depois
 * (dx * dx + dy * dy) + um * (dz * dz), com um = vf3.x. Recusa (sem escrever) com expoente 255 em qualquer
 * entrada: sem infinito nem NaN, as contas do IEEE em truncamento têm um resultado só, qualquer que seja a
 * ordem dos operandos que o compilador escolher. out não pode cobrir p nem nos. */
int Vn_Dist2(const VnBits *p, const VnBits *nos, int n, const VnBits *um, VnBits *out);

/* (BT3_VU0_DIRETO2, padrão 0) O que restava emulado nas chamas da aura, feito direto pela FPU sem passar pelos bits a
 * cada conta (cada passagem float -> bits -> float é um load-hit-store no Xenon): Vec3_Normalize, Vu0Cur_ProjectPoint,
 * Vec3_Dot, Vec3_Cross, Vec3_Scale, Vec4_Scale e Vec4_Sub de vu0_b.c, e as duas raízes do EftAura_GetNodeFade.
 * gVnDireto2: 0, 1 ligado, 2 conferência (BT3_VU0_DIRETO2_CONFERE=1: calcula pelos dois caminhos, fica o de antes,
 * conta as divergências). Independente da BT3_VU0_DIRETO. Lido antes de a thread do jogo começar.
 * Todos recusam (devolvem 0 sem escrever nada) com expoente 255 em qualquer entrada que entra numa conta: sem infinito
 * nem NaN na entrada, as contas do IEEE em truncamento nunca dão infinito nem NaN (o estouro dá o maior número) e têm um
 * resultado só, qualquer que seja a ordem dos operandos. As saídas só são escritas depois de lidas todas as entradas:
 * podem ser a própria entrada. As contas são as de vu0_b.c no 360 (soma e produto da FPU em truncamento, f_sub como
 * a + (-b), a divisão do float360.c e a raiz inteira truncada do vu0_a.c), na mesma ordem. */
void Vn_ConfigurarDireto2(const char *liga, const char *confere);
extern int gVnDireto2;
/* BT3_VU0_DIRETO2_ESTRAGA=1 (só com a conferência): a conferência estraga uma de cada 1024 comparações de propósito,
 * para se ver no console que ela conta divergências. */
extern int gVnDireto2Estraga;
/* vf: os registradores vf0..vf3 (gRefVu0.vf). Exige vf0.x = +0 e vf0.w = 1.0 (os do jogo) e recusa o resto. */
int Vn_Normaliza(const VnBits *v, const VnBits *vf, VnBits *out);
/* cur: vf16..vf19 (a matriz corrente); um: vf0.w. out: os quatro inteiros do to_gs; *tela: o on_screen. Recusa também
 * com p.w = 0 depois da matriz (a divisão daria o maior número com o sinal do zero: raro, fica com o caminho de antes). */
int Vn_Projeta(const VnBits *cur, const VnBits *v, const VnBits *um, int *out, int *tela);
/* um: vf3.x. out: um float. */
int Vn_Dot3(const VnBits *a, const VnBits *b, const VnBits *um, VnBits *out);
int Vn_Cruz(const VnBits *a, const VnBits *b, VnBits *out);
/* n = 4 (Vec4_Scale) ou 3 (Vec3_Scale, que copia o w de v). */
int Vn_Escala(const VnBits *v, const VnBits *s, int n, VnBits *out);
int Vn_Sub4(const VnBits *a, const VnBits *b, VnBits *out);
/* A raiz do sqrtf da biblioteca do jogo no 360 (a newlib, ef_sqrt.c, compilada pelo cl): ao mais próximo, porque o cl
 * calcula o "one - tiny" do arredondamento na compilação (nl_ef_sqrt.obj: q += q & 1), não em truncamento. Só para
 * 2^-126 <= x <= o maior float positivo; recusa o resto (zero, denormal, negativo, infinito, NaN). */
int Vn_RaizPerto(const VnBits *x, VnBits *out);
/* A raiz truncada do vu0_a.c (RefVu0_SqrtBits: a raiz de |x|, zero com expoente 0) pela FPU, para o teste no host;
 * só para expoente < 255. */
void Vn_RaizTruncaBits(const VnBits *x, VnBits *out);

/* (BT3_VU0_LUZ, padrão 0) O Mtx_MakeNormalLight de vu0_a.c (uma vez por parte no desenho dos modelos, sempre com a
 * mesma direção da luz e o vetor zero duas vezes) lembrado: o resultado e tudo o que as instruções deixam no modelo da
 * VU0 (vf4, vf5, vf6, ACC.x, Q, as flags e $t0..$t7) ficam numa tabela pelas entradas (l0, l1, l2, vf0, vf3), e a
 * chamada repetida escreve o registro em vez de emular as instruções (vu0_a.c diz por que é o mesmo estado).
 * gVnLuz: 0, 1 ligado, 2 conferência (BT3_VU0_LUZ_CONFERE=1: aplica o registro numa cópia, roda as instruções, compara
 * m e o modelo inteiro dos registradores, fica o das instruções e conta as divergências no diário). Lido antes de a
 * thread do jogo começar. */
void Vn_ConfigurarLuz(const char *liga, const char *confere);
extern int gVnLuz;
/* BT3_VU0_LUZ_ESTRAGA=1 (só com a conferência): estraga uma comparação em 1024, para se ver no console que ela conta. */
extern int gVnLuzEstraga;
#endif
