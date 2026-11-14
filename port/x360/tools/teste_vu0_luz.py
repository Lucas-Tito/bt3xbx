#!/usr/bin/env python3
"""BT3_VU0_LUZ no host: o Mtx_MakeNormalLight lembrado (vu0_a.c) contra o da base, com o estado inteiro da VU0, sem dados
do jogo.

    python3 port/x360/tools/teste_vu0_luz.py [--casos 262144] [--base 3caccc58] [--pasta DIR] [--so MUTANTES]

x86_64 (SSE, truncamento pelo fesetround, -ffp-contract=off), com o modelo de número do 360 (port/x360/src/hw: a FPU),
o único em que a chave existe: nele a recusa do Vn_Bc4 não muda bits (o Sf_*Bits faz a mesma conta da FPU), e por isso
o ACC.yzw fica fora da chave da tabela. A base (vu0_a.c, vu0_b.c, vu0_nativo.c/.h de --base) entra renomeada para Ant_.
Roda as chaves 0, 1 e 2 (teste_vu0_luz.c), a conferência estragada de propósito, as cópias estragadas e os mutantes,
que têm de sair com 1 e "FALHA" onde se aplicam: na chave 1 pela saída ou pelo estado, na 2 pelas divergências que a
conferência conta no diário (a saída lá é a das instruções). O cl do XDK não roda aqui: o resto fica para o
BT3_VU0_LUZ_CONFERE no console.
"""
import argparse
import pathlib
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[3]
FLAGS = ['-O2', '-g', '-std=gnu89', '-fno-strict-aliasing', '-ffp-contract=off', '-frounding-math',
         '-fno-tree-vectorize', '-fno-stack-protector', '-ffunction-sections', '-fdata-sections',
         '-DREF_VU0_EXTERN_ARITH', '-Iinclude', '-Iport/x360/src/hw', '-Iport/src']
NUCLEO = 'port/x360/src/f2/vu0_nativo.c'
CABECALHO = 'port/x360/include/vu0_nativo.h'
VU0A = 'src/port/vu0_a.c'
VU0B = 'src/port/vu0_b.c'
# nome: ([(antes, depois)], chaves em que se aplica)
MUTANTES = {
    # a chave da tabela sem uma das entradas
    'chave_vf3': ([('    memcpy(&key[16], &VF(3), 16);', '    memset(&key[16], 0, 16);')], (1, 2)),
    'chave_vf0': ([('    memcpy(&key[12], &VF(0), 16);', '    memset(&key[12], 0, 16);')], (1, 2)),
    'chave_l2': ([('    memcpy(&key[8], l2, 16);', '    memset(&key[8], 0, 16);')], (1, 2)),
    # (sem a última palavra, o vf3.w, seria equivalente: as instruções só usam o vf3.x)
    'chave_curta': ([('    for (i = 0; i < LIGHT_KEY; i++) {', '    for (i = 1; i < LIGHT_KEY; i++) {')], (1, 2)),
    # o que as instruções deixam, escrito errado ou não escrito
    'vf5_w': ([('    uint32_t t0w = gRefVu0.gpr[T0].u[W];', '    uint32_t t0w = r->gpr[T0].u[W];')], (1, 2)),
    'acc_x': ([('    gRefVu0.acc.u[X] = r->accX;\n', '')], (1, 2)),
    'q': ([('    gRefVu0.q = r->q;\n    if (gVnBlocos', '    if (gVnBlocos')], (1, 2)),
    'gpr': ([('    memcpy(gRefVu0.gpr, r->gpr, sizeof(r->gpr));\n}', '}')], (1, 2)),
    'vf6': ([('    VF(6) = r->vf6;\n', '')], (1, 2)),
    'flags_sempre': ([('    if (gVnBlocos != 1 || sFlagsLive) {', '    if (1) {')], (1, 2)),
    'flags_nunca': ([('    if (gVnBlocos != 1 || sFlagsLive) {', '    if (0) {')], (1, 2)),
    'flags_fixas': ([('        gRefVu0.status = (gRefVu0.status & 0xFC0) | r->flags;', '        gRefVu0.status = r->flags;')],
                    (1, 2)),
    'flags_gravadas': ([('    gRefVu0.status = 0;\n    sFlagsLive = 1;\n', '    gRefVu0.status = 0;\n')], (1, 2)),
    # a gravação que não devolve o estado de antes (o status é o que a aplicação não reescreve inteiro)
    'grava_status': ([('    gRefVu0.status = status;\n    gRefVu0.q = q;', '    gRefVu0.q = q;')], (1, 2)),
    'grava_m': ([('    light_instructions(&r->m, l0, l1, l2);\n    memcpy(r->key', '    memcpy(r->key')], (1, 2)),
    # a última entrada usada aceita sem olhar a chave
    'ultima_sem_chave': ([('    if (!r->used || !light_same(r->key, key)) {', '    if (!r->used) {')], (1, 2)),
}


def run(cmd, falha=False):
    p = subprocess.run([str(c) for c in cmd], cwd=ROOT, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if p.returncode and not falha:
        raise SystemExit(' '.join(map(str, cmd)) + '\n' + p.stdout[-4000:])
    return p


def compilar(pasta, textos):
    pasta.mkdir(parents=True, exist_ok=True)
    (pasta / 'vu0_nativo.h').write_text(textos[CABECALHO])
    (pasta / 'vu0_nativo.c').write_text(textos[NUCLEO].replace('#include "../../include/vu0_nativo.h"',
                                                               '#include "vu0_nativo.h"'))
    (pasta / 'vu0_a.c').write_text(textos[VU0A])
    (pasta / 'vu0_b.c').write_text(textos[VU0B])
    objs = []
    for f in ['vu0_a', 'vu0_b', 'vu0_nativo']:
        o = pasta / (f + '.o')
        run(['gcc', *FLAGS, '-DPORT_X360', '-I' + str(pasta), '-include', 'port/src/vu0_names.h', '-c', pasta / (f + '.c'),
             '-o', o])
        objs.append(o)
    return objs


def montar(pasta, base, mutante=None):
    nomes = [NUCLEO, CABECALHO, VU0A, VU0B]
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
        for antes, depois in MUTANTES[mutante][0]:
            if novo[VU0A].count(antes) != 1:
                raise SystemExit('mutante sem alvo único: ' + mutante + ': ' + antes)
            novo[VU0A] = novo[VU0A].replace(antes, depois)
    objs_novo = compilar(pasta / 'novo', novo)
    exe = pasta / 'confere'
    run(['gcc', *FLAGS, '-I' + str(pasta / 'novo'), '-Wl,--gc-sections', ROOT / 'port/x360/tools/teste_vu0_luz.c',
         *objs_ant, *objs_novo, '-lm', '-o', exe])
    return exe


def recusou(p):
    return p.returncode == 1 and 'FALHA ' in p.stdout


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--casos', type=int, default=262144, help='múltiplo de 2^18 para a cobertura pelo diário')
    ap.add_argument('--base', default='3caccc58')
    ap.add_argument('--pasta', type=pathlib.Path, default=ROOT / 'local/teste_vu0_luz')
    ap.add_argument('--so', help='só estes mutantes (separados por vírgula)')
    a = ap.parse_args()
    falhas = 0
    exe = montar(a.pasta / 'base', a.base)
    if not a.so:
        for chave in (0, 1, 2):
            p = run([exe, a.casos, chave], falha=True)
            print('chave', chave, (p.stdout.strip().splitlines() or [''])[-1], flush=True)
            falhas += p.returncode != 0
        ok = recusou(run([exe, 30000, 3], falha=True))
        print('conferência estragada de propósito (BT3_VU0_LUZ_ESTRAGA)', 'recusada' if ok else 'ACEITA', flush=True)
        falhas += not ok
        for alvo in ['m', 'estado']:
            for chave in (0, 1, 2):
                ok = recusou(run([exe, 1000, chave, alvo], falha=True))
                print('cópia estragada', alvo, 'chave', chave, 'recusada' if ok else 'ACEITA', flush=True)
                falhas += not ok
    escolhidos = a.so.split(',') if a.so else list(MUTANTES)
    for mutante in escolhidos:
        chaves = MUTANTES[mutante][1]
        exe_m = montar(a.pasta / ('mut_' + mutante), a.base, mutante)
        for chave in (1, 2):
            p = run([exe_m, 30000, chave], falha=True)
            ok = recusou(p)
            linha = (p.stdout.strip().splitlines() or [''])[-1]
            aplica = chave in chaves
            print('mutante', mutante, 'chave', chave, 'recusado' if ok else 'ACEITO', '' if aplica else '(não se aplica)',
                  '|', linha[:140], flush=True)
            if not aplica:
                continue
            falhas += not ok
    print('falhas:', falhas)
    sys.exit(1 if falhas else 0)


if __name__ == '__main__':
    main()
