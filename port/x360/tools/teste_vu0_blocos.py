#!/usr/bin/env python3
"""BT3_VU0_BLOCOS no host: as rotinas de matriz da VU0 com a chave contra as da base, sem dados do jogo.

    python3 port/x360/tools/teste_vu0_blocos.py [--casos 200000] [--base b66791e2] [--pasta DIR] [--sem-mutantes]

x86_64 (SSE, truncamento pelo fesetround, -ffp-contract=off), nos dois modelos de número do código vetorial: o
inteiro (port/src/softfloat_ps2_inl.h) e o do 360 (port/x360/src/hw, a FPU). A base (vu0_a.c, vu0_nativo.c/.h de
--base) entra com os símbolos renomeados para Ant_. Roda as chaves 0, 1 e 2 (teste_vu0_blocos.c diz o que cada uma
cobra), depois o comparador com cada cópia estragada e os mutantes, que têm de sair com 1 e "FALHA". O VMX128 e o cl
do XDK não rodam aqui: o que é do console fica para o BT3_VU0_BLOCOS_CONFERE e para a guarda de fusão da build.
"""
import argparse
import pathlib
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[3]
FLAGS = ['-O2', '-g', '-std=gnu89', '-fno-strict-aliasing', '-ffp-contract=off', '-frounding-math',
         '-fno-tree-vectorize', '-fno-stack-protector', '-ffunction-sections', '-fdata-sections', '-DPORT_X360',
         '-DREF_VU0_EXTERN_ARITH']

NUCLEO = 'port/x360/src/f2/vu0_nativo.c'
CABECALHO = 'port/x360/include/vu0_nativo.h'
VU0A = 'src/port/vu0_a.c'

# Cada mutante: (arquivo, trecho, troca) aplicados a uma cópia do fonte novo; todos têm de ser recusados.
MUTANTES = {
    # (A + B) + C virou A + (B + C) nas três primeiras parcelas de cada linha
    'ordem': (NUCLEO,
              '        k0 = k0 + p0; k1 = k1 + p1; k2 = k2 + p2; k3 = k3 + p3;\n'
              '        p0 = c0 * z; p1 = c1 * z; p2 = c2 * z; p3 = c3 * z;\n',
              '        p0 = p0 + c0 * z; p1 = p1 + c1 * z; p2 = p2 + c2 * z; p3 = p3 + c3 * z;\n'),
    # a última soma fundida com o produto
    'fusao': (NUCLEO, '        p0 = k0 + p0; p1 = k1 + p1; p2 = k2 + p2; p3 = k3 + p3;\n',
              '        p0 = fmaf(d0, w, k0); p1 = fmaf(d1, w, k1); p2 = fmaf(d2, w, k2); p3 = fmaf(d3, w, k3);\n'),
    # um produto arredondado ao mais próximo (o modo volta antes de devolver)
    'arredondamento': (NUCLEO, '        p0 = b0 * y;', '        p0 = mut_prod(b0, y);'),
    # a faixa aceita também denormais e expoente 255
    'denormal': (CABECALHO, 'return a == 0 || (a >= 0x30800000u && a <= 0x4e800000u);', 'return a <= 0x7f800000u;'),
    # sem a recusa da sobreposição parcial com V
    'parcial': (NUCLEO, '    if (vn_parcial(s1, v, n) || (s2 && vn_parcial(s2, v, n))) return 0;\n', ''),
    # o ACC de outra componente
    'acc': (NUCLEO, '((float *)acc)[0] = k0;', '((float *)acc)[0] = k1;'),
    # o Mtx_Mul sem os registradores vf4..vf7 que as instruções deixam
    'registradores': (VU0A, '            memcpy(&VF(4), a, 64);', '            (void)0;'),
    # uma janela de leitura das flags sem as flags
    'flags': (VU0A, '    FLAGS_LIVE(1);\n    gRefVu0.status = 0;                    /* 11FEA4', '    gRefVu0.status = 0;                    /* 11FEA4'),
    # o Vu0Cur_MulVec4 sem a cópia na memória
    'memoria': (VU0A, 'v, 1, VF(4).u, out)) {', 'v, 1, VF(4).u, NULL)) {'),
}
AUXILIAR = ('#include <fenv.h>\n#include <math.h>\nstatic __attribute__((noinline, noclone)) float mut_prod(float a, float b) {\n'
            '    int modo = fegetround();\n    volatile float p;\n    fesetround(FE_TONEAREST);\n    p = a * b;\n'
            '    fesetround(modo);\n    return p;\n}\n')


def aplica(mutante, modelo, chave):
    """Onde o mutante tem de ser recusado. Na chave 2 o bloco vai para uma cópia e o estado que fica é o das
    instruções: lá só os mutantes do cálculo contam (pela conferência); os de vu0_a.c (registradores, memória,
    flags) e o da sobreposição não agem e são aceitos. O 'denormal' só muda bits no modelo inteiro: no do 360 as
    instruções uma a uma também fazem a conta pela FPU (port/x360/src/hw), qualquer que seja a faixa."""
    if chave == 2 and (MUTANTES[mutante][0] == VU0A or mutante == 'parcial'):
        return False
    if modelo == '360' and mutante == 'denormal':
        return False
    return True


def run(cmd, falha=False):
    p = subprocess.run([str(c) for c in cmd], cwd=ROOT, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if p.returncode and not falha:
        raise SystemExit(' '.join(map(str, cmd)) + '\n' + p.stdout[-4000:])
    return p


def montar(pasta, modelo, base, mutante=None):
    pasta.mkdir(parents=True, exist_ok=True)
    inc = ['-Iinclude'] + (['-Iport/x360/src/hw'] if modelo == '360' else []) + ['-Iport/src']
    objetos = []
    # A base, renomeada para Ant_
    ant = pasta / 'ant'
    ant.mkdir(exist_ok=True)
    (ant / 'vu0_nativo.h').write_text(run(['git', 'show', f'{base}:{CABECALHO}']).stdout)
    (ant / 'vu0_a.c').write_text(run(['git', 'show', f'{base}:{VU0A}']).stdout)
    (ant / 'vu0_nativo.c').write_text(run(['git', 'show', f'{base}:{NUCLEO}']).stdout.replace(
        '#include "../../include/vu0_nativo.h"', '#include "vu0_nativo.h"'))
    antigos = []
    for f in ['vu0_a', 'vu0_nativo']:
        o = ant / (f + '.o')
        run(['gcc', *FLAGS, '-I' + str(ant), *inc, '-c', ant / (f + '.c'), '-o', o])
        antigos.append(o)
    nomes = set()
    for o in antigos:
        for l in run(['nm', '-g', '--defined-only', o]).stdout.splitlines():
            if len(l.split()) == 3:
                nomes.add(l.split()[2])
    mapa = ant / 'renomes.txt'
    mapa.write_text(''.join(f'{n} Ant_{n}\n' for n in sorted(nomes)))
    for o in antigos:
        run(['objcopy', '--redefine-syms=' + str(mapa), o])
    objetos += antigos
    # O novo (ou a cópia mutante)
    novo = pasta / 'novo'
    novo.mkdir(exist_ok=True)
    textos = {k: (ROOT / k).read_text() for k in (NUCLEO, CABECALHO, VU0A)}
    textos[NUCLEO] = textos[NUCLEO].replace('#include "../../include/vu0_nativo.h"', '#include "vu0_nativo.h"')
    if mutante:
        arq, antes, depois = MUTANTES[mutante]
        if textos[arq].count(antes) != 1:
            raise SystemExit(f'mutante sem alvo único: {mutante}')
        textos[arq] = textos[arq].replace(antes, depois)
        if mutante in ('arredondamento', 'fusao'):
            textos[NUCLEO] = AUXILIAR + textos[NUCLEO]
    (novo / 'vu0_nativo.h').write_text(textos[CABECALHO])
    (novo / 'vu0_nativo.c').write_text(textos[NUCLEO])
    (novo / 'vu0_a.c').write_text(textos[VU0A])
    for f in ['vu0_a', 'vu0_nativo']:
        o = novo / (f + '.o')
        run(['gcc', *FLAGS, '-I' + str(novo), *inc, '-c', novo / (f + '.c'), '-o', o])
        objetos.append(o)
    exe = pasta / 'confere'
    run(['gcc', *FLAGS, '-I' + str(novo), *inc, '-Wl,--gc-sections', '-Wl,--wrap=Vn_Bloco',
         ROOT / 'port/x360/tools/teste_vu0_blocos.c', *objetos, '-lm', '-o', exe])
    return exe


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--casos', type=int, default=200000)
    ap.add_argument('--base', default='b66791e2')
    ap.add_argument('--pasta', type=pathlib.Path, default=ROOT / 'local/teste_vu0_blocos')
    ap.add_argument('--sem-mutantes', action='store_true')
    a = ap.parse_args()
    falhas = 0
    for modelo in ['inteiro', '360']:
        exe = montar(a.pasta / modelo, modelo, a.base)
        for chave in (0, 1, 2):
            p = run([exe, a.casos, chave])
            print(modelo, 'chave', chave, p.stdout.strip().splitlines()[-1], flush=True)
        # o comparador tem de recusar uma cópia estragada (saída, estado e retorno de flags)
        for nome in ['Ref_Mtx_Mul', 'Ref_Vu0Cur_MulVec4', 'Ref_Mtx_RotateZ (estado)', 'IVec4_InGsRange (estado)']:
            for chave in (1, 2):
                p = run([exe, 2000, chave, nome], falha=True)
                ok = p.returncode == 1 and 'FALHA ' in p.stdout
                print(modelo, 'cópia estragada', chave, nome[:40], 'recusada' if ok else 'ACEITA', flush=True)
                falhas += not ok
        if a.sem_mutantes:
            continue
        for mutante in MUTANTES:
            exe_m = montar(a.pasta / modelo / ('mut_' + mutante), modelo, a.base, mutante)
            for chave in (1, 2):
                p = run([exe_m, 20000, chave], falha=True)
                ok = p.returncode == 1 and 'FALHA ' in p.stdout
                linha = (p.stdout.strip().splitlines() or [''])[-1]
                print(modelo, 'mutante', mutante, 'chave', chave, 'recusado' if ok else 'ACEITO', '|', linha[:150],
                      flush=True)
                if not aplica(mutante, modelo, chave):
                    if ok:
                        print('   (não se aplica e mesmo assim foi recusado: rever a tabela)', flush=True)
                        falhas += 1
                    continue
                falhas += not ok
    print('falhas:', falhas)
    sys.exit(1 if falhas else 0)


if __name__ == '__main__':
    main()
