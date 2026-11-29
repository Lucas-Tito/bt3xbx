#!/usr/bin/env python3
"""BPE, geração, carga e ligação repetida de modelos, com consumidores reais.

Uso: teste_hibrido_carga.py --trabalho PASTA --dados PASTA [--dados PASTA ...] [--ppc]
Cada --dados é a pasta de arquivos extraídos de uma ISO (qualquer uma, repetível; o número e o nome da pasta rotulam a saída):
o modelo pzs3us1/01473.bin de cada uma passa pela carga. Nada aqui sabe de ISO.

Com --ppc, executar exclusivamente pelo ~/vez.sh. O verificador deve recusar
uma cópia adulterada, além de conferir os casos positivos.
"""
import argparse
import os
from pathlib import Path
import resource
import subprocess
import sys

import headless
from hibrido_piloto import exigir

RAIZ = headless.ROOT


def compilar(d, alvo):
    cc = ['gcc', '-m32'] if alvo == 'x86' else ['powerpc-linux-gnu-gcc', '-static']
    be = alvo == 'ppc'
    flags = ['-std=gnu89', '-O2', '-g', '-ffunction-sections', '-fdata-sections',
             '-fno-strict-aliasing', '-ffp-contract=off', '-DM2CTX', '-DPORT', '-fsigned-char',
             '-Iinclude', '-Iport/include', '-Iport/x360/conv', '-include', 'port_compat.h']
    flags += ['-DPORT_BIG_ENDIAN'] if be else ['-msse2', '-mfpmath=sse']
    fontes = ['port/x360/headless/teste_hibrido_modelo.c', 'src/battle/bobj_a.c',
              'src/sys/gfxm_e_b.c', 'src/sys/gfxm_e_c.c', 'src/sys/gfxm_b_b.c']
    objs = []
    for i, nome in enumerate(fontes):
        o = d/f'{alvo}-{i}.o'
        r = headless.compile_ee(cc+flags+['-c'], nome, o, ee=False, be=be)
        exigir(r.returncode == 0, r.stderr)
        objs.append(o)
    if be:
        for f in [RAIZ/'port/x360/src/hibrido_carga.c',
                  *sorted((RAIZ/'port/x360/conv').glob('*.c'))]:
            if f.name in ('conv_tool.c', 'conv_jogo.c'):
                continue
            o = d/f'{alvo}-{f.stem}.o'
            subprocess.run([*cc, '-std=gnu89', '-O2', '-ffunction-sections', '-fdata-sections',
                            '-Iport/x360/conv', '-c', str(f), '-o', str(o)], cwd=RAIZ, check=True)
            objs.append(o)
    exe = d/alvo
    subprocess.run([*cc, '-Wl,--gc-sections', *map(str, objs), '-o', str(exe)], cwd=RAIZ, check=True)
    return exe


def main():
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--trabalho', type=Path, required=True)
    p.add_argument('--dados', type=Path, action='append', required=True,
                   help='pasta de arquivos extraídos de uma ISO (repetível)')
    p.add_argument('--ppc', action='store_true')
    a = p.parse_args()
    a.trabalho.mkdir(parents=True, exist_ok=True)
    x = compilar(a.trabalho, 'x86')
    pp = compilar(a.trabalho, 'ppc') if a.ppc else None
    for i, dados in enumerate(a.dados):
        tag = f'{i}-{dados.resolve().name}'
        nome = 'pzs3us1/01473.bin'
        bruto = dados/nome
        r = subprocess.run([str(x), str(bruto), nome], capture_output=True)
        exigir(r.returncode == 0 and b'carga 1 modelo' in r.stdout, f'{tag}: leitor x86: {r.stderr!r}')
        (a.trabalho/f'{tag}-x86.txt').write_bytes(r.stdout)
        if pp:
            q = subprocess.run(['qemu-ppc', str(pp), str(bruto), nome], capture_output=True,
                               env={**os.environ, 'BT3_HIBRIDO_MEDIR': '1'})
            (a.trabalho/f'{tag}-ppc.txt').write_bytes(q.stdout)
            (a.trabalho/f'{tag}-medidas.txt').write_bytes(q.stderr)
            exigir(q.returncode == 0 and q.stdout == r.stdout, f'{tag}: PPC diverge: {q.stderr!r}, {q.stdout!r}')
            q = subprocess.run(['qemu-ppc', str(pp), str(bruto), nome, 'geracao'], capture_output=True)
            exigir(q.returncode == 1 and b'antes da' in q.stdout, 'geração sabotada não foi recusada')
            print(f'{tag}: duas cargas, duas ligações por carga e geração sabotada: corretos', flush=True)
        # O julgador também precisa falhar, não apenas observar uma recusa.
        adulterado = bytearray(r.stdout)
        adulterado[-2] ^= 1
        try:
            exigir(bytes(adulterado) == r.stdout, 'leitor adulterado recusado')
        except ValueError:
            print(f'{tag}: julgador recusou cópia adulterada', flush=True)
        else:
            raise ValueError('julgador inoperante')
    print('tudo certo', flush=True)


if __name__ == '__main__':
    main()
