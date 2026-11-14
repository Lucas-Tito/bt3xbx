#!/usr/bin/env python3
"""BT3_VU0_DIRETO no host: EftAura_GetNodeFade e Mtx_MulVec4 com a chave contra os da base, sem dados do jogo.

    python3 port/x360/tools/teste_vu0_direto.py [--casos 300000] [--base 557c8517] [--pasta DIR]

x86_64 (SSE, truncamento pelo fesetround, -ffp-contract=off), com o modelo de número do 360 (port/x360/src/hw: a FPU),
que é o único em que a chave existe. A base (vu0_a.c, vu0_b.c, vu0_nativo.c/.h e o GetNodeFade de eft_n.c de --base)
entra renomeada para Ant_; o GetNodeFade novo é o ramo PORT_X360 do eft_n.c atual, tirado do próprio arquivo. Roda as
chaves 0, 1 e 2 (teste_vu0_direto.c), a cópia estragada e os mutantes, que têm de sair com 1 e "FALHA". O cl do XDK
não roda aqui: a fusão fica para a guarda da build e o resto para o BT3_VU0_DIRETO_CONFERE no console.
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
PRELUDIO = '''#include <math.h>
typedef float f32;
typedef int s32;
typedef struct { f32 x, y, z, w; } Vec4;
struct Prm { char pad[0x18]; f32 unk18; };
extern struct Prm *gEftAuraPrm;
extern void Vec4_Sub(Vec4 *, Vec4 *, Vec4 *);
extern f32 Vec3_LengthSq(Vec4 *);
'''
MUTANTES = {
    # (tx + ty) + u*tz virou tx + (ty + u*tz)
    'ordem': (NUCLEO, '        a = tx + ty;\n        tz = u * tz;\n        ((float *)out)[i] = a + tz;',
              '        a = ty + u * tz;\n        ((float *)out)[i] = tx + a;'),
    'fusao': (NUCLEO, '        ((float *)out)[i] = a + tz;', '        ((float *)out)[i] = fmaf(u, dz * dz, a);'),
    'arredondamento': (NUCLEO, 'float tx = dx * dx,', 'float tx = mut_prod(dx, dx),'),
    # sem o vf3.x
    'um': (NUCLEO, '        tz = u * tz;\n', ''),
    # o laço do GetNodeFade usando sempre a primeira distância
    'laco': (EFTN, '            t = nearDist[i];', '            t = nearDist[0];'),
    # o Mtx_MulVec4 que calcula e não grava a saída
    'saida': (VU0B, 'gVnDireto == 1 ? (uint32_t *)out : (uint32_t *)&fast);', '(uint32_t *)&fast);'),
    # sem a recusa do expoente 255
    'guarda': (NUCLEO, '    if (vn_255(p[0]) | vn_255(p[1]) | vn_255(p[2]) | vn_255(*um)) return 0;\n', ''),
    # a cópia de v depois do caminho direto esquecida
    'copia': (VU0B, '    in = *v; /* the copy the declaration made before', '    /* the copy the declaration made before'),
}
AUXILIAR = ('#include <fenv.h>\n#include <math.h>\nstatic __attribute__((noinline, noclone)) float mut_prod(float a, float b) {\n'
            '    int modo = fegetround();\n    volatile float p;\n    fesetround(FE_TONEAREST);\n    p = a * b;\n'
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


def compilar(pasta, textos, porta):
    """vu0_a, vu0_b, o núcleo e o GetNodeFade de um lado; porta: com PORT_X360."""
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
    run(['gcc', *FLAGS, *(['-DPORT_X360'] if porta else []), '-c', pasta / 'fade.c', '-o', o])
    objs.append(o)
    return objs


def montar(pasta, base, mutante=None):
    nomes = [NUCLEO, CABECALHO, 'src/port/vu0_a.c', VU0B, EFTN]
    ant = {k: run(['git', 'show', f'{base}:{k}']).stdout for k in nomes}
    objs_ant = compilar(pasta / 'ant', ant, porta=False)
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
        arq, antes, depois = MUTANTES[mutante]
        if novo[arq].count(antes) != 1:
            raise SystemExit('mutante sem alvo único: ' + mutante)
        novo[arq] = novo[arq].replace(antes, depois)
        if mutante in ('arredondamento', 'fusao'):
            novo[NUCLEO] = AUXILIAR + novo[NUCLEO]
    objs_novo = compilar(pasta / 'novo', novo, porta=True)
    exe = pasta / 'confere'
    run(['gcc', *FLAGS, '-I' + str(pasta / 'novo'), '-Wl,--gc-sections', '-Wl,--wrap=Vn_Dist2',
         ROOT / 'port/x360/tools/teste_vu0_direto.c', *objs_ant, *objs_novo, '-lm', '-o', exe])
    return exe


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--casos', type=int, default=300000)
    ap.add_argument('--base', default='557c8517')
    ap.add_argument('--pasta', type=pathlib.Path, default=ROOT / 'local/teste_vu0_direto')
    a = ap.parse_args()
    falhas = 0
    exe = montar(a.pasta / 'base', a.base)
    for chave in (0, 1, 2):
        p = run([exe, a.casos, chave])
        print('chave', chave, p.stdout.strip().splitlines()[-1], flush=True)
    for alvo in ['GetNodeFade', 'Mtx_MulVec4', 'estado']:
        for chave in (1, 2):
            p = run([exe, 1000, chave, alvo], falha=True)
            ok = p.returncode == 1 and 'FALHA ' in p.stdout
            print('cópia estragada', alvo, 'chave', chave, 'recusada' if ok else 'ACEITA', flush=True)
            falhas += not ok
    for mutante in MUTANTES:
        exe_m = montar(a.pasta / ('mut_' + mutante), a.base, mutante)
        for chave in (1, 2):
            p = run([exe_m, 30000, chave], falha=True)
            ok = p.returncode == 1 and 'FALHA ' in p.stdout
            linha = (p.stdout.strip().splitlines() or [''])[-1]
            print('mutante', mutante, 'chave', chave, 'recusado' if ok else 'ACEITO', '|', linha[:140], flush=True)
            # Na chave 2 o caminho direto vai para uma cópia: os mutantes que só mexem no que é publicado (a saída do
            # Mtx_MulVec4, o laço do GetNodeFade) não agem ali. O 'guarda' não se aplica no host: sem a recusa do
            # expoente 255 o x86 escolhe o mesmo NaN pelos dois caminhos; a guarda existe pela ordem de operandos que
            # o cl pode escolher diferente em cada função (vu0_nativo.h).
            if (chave == 2 and mutante in ('laco', 'saida')) or mutante == 'guarda':
                if ok:
                    print('   (não se aplica e mesmo assim foi recusado: rever a tabela)', flush=True)
                    falhas += 1
                continue
            falhas += not ok
    print('falhas:', falhas)
    sys.exit(1 if falhas else 0)


if __name__ == '__main__':
    main()
