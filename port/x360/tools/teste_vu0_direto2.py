#!/usr/bin/env python3
"""BT3_VU0_DIRETO2 no host: as funções de vu0_b.c feitas direto e o EftAura_GetNodeFade com as raízes novas, contra os
da base, sem dados do jogo.

    python3 port/x360/tools/teste_vu0_direto2.py [--casos 300000] [--base 7d06fe4b] [--pasta DIR]

x86_64 (SSE, truncamento pelo fesetround, -ffp-contract=off), com o modelo de número do 360 (port/x360/src/hw: a FPU),
o único em que a chave existe. A base (vu0_a.c, vu0_b.c, vu0_nativo.c/.h e o GetNodeFade do eft_n.c de --base, este com
PORT_X360) entra renomeada para Ant_; o sqrtf do GetNodeFade é o ef_sqrt.c da newlib do port nos dois lados, compilado
sem -frounding-math porque o cl do XDK calcula o "one - tiny" dele na compilação (nl_ef_sqrt.obj: ao mais próximo).
Roda as chaves 0, 1 e 2 (teste_vu0_direto2.c), as raízes em todas as mantissas de alguns expoentes, as cópias estragadas
e os mutantes, que têm de sair com 1 e "FALHA" onde se aplicam. O cl do XDK não roda aqui: a fusão fica para a guarda da
build (guarda_vu0_fusao.py cobre vu0_nativo e pc_vu0_b) e o resto para o BT3_VU0_DIRETO2_CONFERE no console.
"""
import argparse
import pathlib
import re
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[3]
FLAGS = ['-O2', '-g', '-std=gnu89', '-fno-strict-aliasing', '-ffp-contract=off', '-frounding-math',
         '-fno-tree-vectorize', '-fno-stack-protector', '-ffunction-sections', '-fdata-sections',
         '-DREF_VU0_EXTERN_ARITH', '-Iinclude', '-Iport/x360/src/hw', '-Iport/src']
NUCLEO = 'port/x360/src/f2/vu0_nativo.c'
CABECALHO = 'port/x360/include/vu0_nativo.h'
VU0B = 'src/port/vu0_b.c'
EFTN = 'src/battle/eft_n.c'
NUCLEOS = ['Vn_Normaliza', 'Vn_Projeta', 'Vn_Dot3', 'Vn_Cruz', 'Vn_Escala', 'Vn_Sub4', 'Vn_RaizPerto']
PRELUDIO = '''#include <math.h>
#define sqrtf Nl_sqrtf
float Nl_sqrtf(float);
typedef float f32;
typedef int s32;
typedef struct { f32 x, y, z, w; } Vec4;
struct Prm { char pad[0x18]; f32 unk18; };
extern struct Prm *gEftAuraPrm;
extern void Vec4_Sub(Vec4 *, Vec4 *, Vec4 *);
extern f32 Vec3_LengthSq(Vec4 *);
'''
# nome: (arquivo, [(antes, depois)], chaves em que se aplica, raízes)
MUTANTES = {
    # a ordem das somas do Normaliza: tx + (ty + u tz)
    'norm_ordem': (NUCLEO, [('    a = tx + ty;\n    tz = u * tz;\n    d = a + tz;', '    a = ty + u * tz;\n    d = tx + a;')],
                   (1, 2), False),
    'norm_um': (NUCLEO, [('    tz = u * tz;\n    d = a + tz;', '    d = a + tz;')], (1, 2), False),
    'norm_zero': (NUCLEO, [('q = len == 0.0f ? VN_F(vnMaior) : ff[3] / len;', 'q = ff[3] / len;')], (1, 2), False),
    'norm_w': (NUCLEO, [('out[3] = 0u;', 'out[3] = v[3];')], (1, 2), False),
    'norm_guarda': (NUCLEO, [('if (vn_255(v[0]) | vn_255(v[1]) | vn_255(v[2]) | vn_255(vf[12]) | (vf[0] != 0u)',
                              'if ((vf[0] != 0u)')], (1, 2), False),
    'fusao': (NUCLEO, [('    d = a + tz;\n    len', '    d = fmaf(u, z * z, a);\n    len')], (1, 2), False),
    'arredondamento': (NUCLEO, [('tx = x * x;', 'tx = mut_prod(x, x);')], (1, 2), False),
    'raiz_limiar': (NUCLEO, [('a >= VN_F(vnMenorNormal)', 'a > VN_F(vnMenorNormal)')], (), True),
    'raiz_modo': (NUCLEO, [('(float)VN_RAIZ_DUPLA((double)a)', 'mut_raiz(a)')], (1, 2), True),
    'proj_ordem': (NUCLEO, [('float s = fr[c] * v0 + fr[4 + c] * v1; \\', 'float s = fr[4 + c] * v1 + fr[8 + c] * v2; \\'),
                            ('s = s + fr[8 + c] * v2; \\', 's = fr[c] * v0 + s; \\')], (1, 2), False),
    'proj_tela_w': (NUCLEO, [('(w > 0.0f) & ', '')], (1, 2), False),
    'proj_toi': (NUCLEO, [('iy = vn_toi(y, 16.0)', 'iy = vn_toi(y, 1.0)')], (1, 2), False),
    'proj_satura': (NUCLEO, [('    if (d >= 2147483648.0) return 0x7FFFFFFF;\n', '')], (1, 2), False),
    'proj_zero': (NUCLEO, [('    if (w == 0.0f) {', '    if (0) {')], (1, 2), False),
    'proj_guarda': (NUCLEO, [('    if (ruim) return 0;\n', '')], (1, 2), False),
    'dot_ordem': (NUCLEO, [('    s = tx + ty;\n    tz = *(const float *)um * tz;\n    s = s + tz;',
                            '    s = ty + *(const float *)um * tz;\n    s = tx + s;')], (1, 2), False),
    'dot_um': (NUCLEO, [('    tz = *(const float *)um * tz;\n', '')], (1, 2), False),
    'cruz_sinal': (NUCLEO, [('x = ay * bz; y = by * az; x = x + -y;', 'x = ay * bz; y = by * az; x = y + -x;')], (1, 2),
                   False),
    'cruz_w': (NUCLEO, [('w = bw + -bw;', 'w = bw;')], (1, 2), False),
    'esc_w3': (NUCLEO, [('else out[3] = bw;', 'else out[3] = 0u;')], (1, 2), False),
    'esc_w4': (NUCLEO, [('if (n == 4) w = fv[3] * f;', 'if (n == 4) w = fv[3];')], (1, 2), False),
    'sub_sinal': (NUCLEO, [('x = fa[0] + -fb[0];', 'x = fb[0] + -fa[0];')], (1, 2), False),
    # sem a guarda do expoente 255 numa conta simples: com NaN nos dois operandos o NaN que sai depende da ordem dos
    # operandos que o compilador escolheu (no x86 também: ffc00002 contra 7fc00002)
    'sub_guarda': (NUCLEO, [('    if (vn_255(a[0]) | vn_255(a[1]) | vn_255(a[2]) | vn_255(a[3]) | vn_255(b[0]) | vn_255(b[1]) | vn_255(b[2]) |\n        vn_255(b[3])) return 0;\n', '')],
                   (1, 2), False),
    'perto_sem_meio': (NUCLEO, [('        if ((double)f > m * m) r = ru;\n', '')], (1, 2), True),
    'perto_seguinte': (NUCLEO, [('rd * (1.0 / 8388608.0)', 'rd * (1.0 / 4194304.0)')], (1, 2), True),
    # o caminho direto que calcula e não grava (chave 1; na 2 ele vai para uma cópia)
    'saida_norm': (VU0B, [('(const uint32_t *)&VF(0), gVnDireto2 == 1 ? (uint32_t *)out : (uint32_t *)&fast);',
                           '(const uint32_t *)&VF(0), (uint32_t *)&fast);')], (1,), False),
    'tela_ret': (VU0B, [('            return fast[4];', '            return 1;')], (1,), False),
    'fade_raiz': (EFTN, [('        best[0] = root[0];', '        best[0] = root[1];')], (1, 2), False),
}
AUXILIAR = ('#include <fenv.h>\n#include <math.h>\n'
            'static __attribute__((noinline, noclone)) float mut_prod(float a, float b) {\n'
            '    int modo = fegetround();\n    volatile float p;\n    fesetround(FE_TONEAREST);\n    p = a * b;\n'
            '    fesetround(modo);\n    return p;\n}\n'
            'static __attribute__((noinline, noclone)) float mut_raiz(float a) {\n'
            '    int modo = fegetround();\n    volatile float p;\n    fesetround(FE_TONEAREST);\n    p = (float)sqrt((double)a);\n'
            '    fesetround(modo);\n    return p;\n}\n')


def run(cmd, falha=False):
    p = subprocess.run([str(c) for c in cmd], cwd=ROOT, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if p.returncode and not falha:
        raise SystemExit(' '.join(map(str, cmd)) + '\n' + p.stdout[-4000:])
    return p


def funcao(texto, nome):
    m = re.search(r'^f32 ' + nome + r'\(.*?^}\n', texto, re.M | re.S)
    if not m:
        raise SystemExit('função não encontrada: ' + nome)
    return m.group(0)


def compilar(pasta, textos):
    pasta.mkdir(parents=True, exist_ok=True)
    (pasta / 'vu0_nativo.h').write_text(textos[CABECALHO])
    (pasta / 'vu0_nativo.c').write_text(textos[NUCLEO].replace('#include "../../include/vu0_nativo.h"',
                                                               '#include "vu0_nativo.h"'))
    (pasta / 'vu0_a.c').write_text(textos['src/port/vu0_a.c'])
    (pasta / 'vu0_b.c').write_text(textos[VU0B])
    (pasta / 'fade.c').write_text(PRELUDIO + funcao(textos[EFTN], 'EftAura_GetNodeFade'))
    objs = []
    for f in ['vu0_a', 'vu0_b', 'vu0_nativo']:
        o = pasta / (f + '.o')
        run(['gcc', *FLAGS, '-DPORT_X360', '-I' + str(pasta), '-include', 'port/src/vu0_names.h', '-c', pasta / (f + '.c'),
             '-o', o])
        objs.append(o)
    o = pasta / 'fade.o'
    run(['gcc', *FLAGS, '-DPORT_X360', '-c', pasta / 'fade.c', '-o', o])
    objs.append(o)
    return objs


def montar(pasta, base, mutante=None):
    nomes = [NUCLEO, CABECALHO, 'src/port/vu0_a.c', VU0B, EFTN]
    ant = {k: run(['git', 'show', f'{base}:{k}']).stdout for k in nomes}
    objs_ant = compilar(pasta / 'ant', ant)
    definidos = set()
    for o in objs_ant:
        for l in run(['nm', '-g', '--defined-only', o]).stdout.splitlines():
            if len(l.split()) == 3:
                definidos.add(l.split()[2])
    mapa = pasta / 'ant' / 'renomes.txt'
    mapa.write_text(''.join(f'{n} Ant_{n}\n' for n in sorted(definidos)))
    for o in objs_ant:
        run(['objcopy', '--redefine-syms=' + str(mapa), o])
    novo = {k: (ROOT / k).read_text() for k in nomes}
    if mutante:
        arq, trocas, _, _ = MUTANTES[mutante]
        for antes, depois in trocas:
            if novo[arq].count(antes) != 1:
                raise SystemExit('mutante sem alvo único: ' + mutante)
            novo[arq] = novo[arq].replace(antes, depois)
        if arq == NUCLEO:
            novo[NUCLEO] = AUXILIAR + novo[NUCLEO]
    objs_novo = compilar(pasta / 'novo', novo)
    # o sqrtf da newlib do port, o mesmo nos dois lados (sem -frounding-math: o cl dobra o "one - tiny" ao mais próximo)
    nl = pasta / 'nl_sqrt.o'
    run(['gcc', '-O2', '-w', '-std=gnu89', '-fno-strict-aliasing', '-Iport/include', '-Iport/third_party/newlib_libm',
         '-include', 'newlib_shim.h', '-D__ieee754_sqrtf=Nl_sqrtf', '-c', 'port/third_party/newlib_libm/ef_sqrt.c',
         '-o', nl])
    exe = pasta / 'confere'
    run(['gcc', *FLAGS, '-I' + str(pasta / 'novo'), '-Wl,--gc-sections', *[f'-Wl,--wrap={n}' for n in NUCLEOS],
         ROOT / 'port/x360/tools/teste_vu0_direto2.c', *objs_ant, *objs_novo, nl, '-lm', '-o', exe])
    return exe


def recusou(p):
    return p.returncode == 1 and 'FALHA ' in p.stdout


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--casos', type=int, default=300000)
    ap.add_argument('--base', default='7d06fe4b')
    ap.add_argument('--pasta', type=pathlib.Path, default=ROOT / 'local/teste_vu0_direto2')
    ap.add_argument('--so', help='só estes mutantes (separados por vírgula)')
    a = ap.parse_args()
    falhas = 0
    exe = montar(a.pasta / 'base', a.base)
    if not a.so:
        for chave in (0, 1, 2):
            p = run([exe, a.casos, chave])
            print('chave', chave, p.stdout.strip().splitlines()[-1], flush=True)
        ok = recusou(run([exe, 30000, 3], falha=True))
        print('conferência estragada de propósito (BT3_VU0_DIRETO2_ESTRAGA)', 'recusada' if ok else 'ACEITA', flush=True)
        falhas += not ok
        p = run([exe, 'raizes'])
        print(p.stdout.strip().splitlines()[-1], flush=True)
        for alvo in ['GetNodeFade', 'Vec3_Normalize', 'Vu0Cur_ProjectPoint', 'Vu0Cur_ProjectPoint tela', 'Vec3_Dot',
                     'Vec3_Cross', 'Vec3_Scale', 'Vec4_Scale', 'Vec4_Sub', 'estado']:
            for chave in (1, 2):
                ok = recusou(run([exe, 1000, chave, alvo], falha=True))
                print('cópia estragada', alvo, 'chave', chave, 'recusada' if ok else 'ACEITA', flush=True)
                falhas += not ok
        for alvo in ['raiz truncada', 'raiz perto']:
            ok = recusou(run([exe, 'raizes', alvo], falha=True))
            print('cópia estragada', alvo, 'recusada' if ok else 'ACEITA', flush=True)
            falhas += not ok
    escolhidos = a.so.split(',') if a.so else list(MUTANTES)
    for mutante in escolhidos:
        _, _, chaves, raiz = MUTANTES[mutante]
        exe_m = montar(a.pasta / ('mut_' + mutante), a.base, mutante)
        provas = [(c, [exe_m, 30000, c]) for c in (1, 2)]
        if raiz:
            provas.append(('raízes', [exe_m, 'raizes']))
        for nome, cmd in provas:
            p = run(cmd, falha=True)
            ok = recusou(p)
            linha = (p.stdout.strip().splitlines() or [''])[-1]
            aplica = nome in chaves or nome == 'raízes'
            print('mutante', mutante, nome, 'recusado' if ok else 'ACEITO', '' if aplica else '(não se aplica)', '|',
                  linha[:140], flush=True)
            if not aplica:
                if ok:
                    print('   (não se aplica e mesmo assim foi recusado: rever a tabela)', flush=True)
                    falhas += 1
                continue
            falhas += not ok
    print('falhas:', falhas)
    sys.exit(1 if falhas else 0)


if __name__ == '__main__':
    main()
