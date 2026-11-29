#!/usr/bin/env python3
"""Confere as builds arquivadas antes de aceitar o carimbo dos logs antigos."""
import argparse
import contextlib
from pathlib import Path
import re
import subprocess
import sys
import tempfile

from headless_objetos import compara, confere

ALVOS = ('x86', 'x86r', 'ppc', 'x86a', 'ppca', 'x86g', 'x86gv', 'ppcg')


def verifica(base, atual, alvos=ALVOS):
    confere(alvos and len(set(alvos)) == len(alvos) and set(alvos) <= set(ALVOS),
            'lista de variantes vazia, repetida ou desconhecida')
    origem = None
    origem_atual = None
    with tempfile.TemporaryDirectory() as tmp:
        pasta = Path(tmp)
        for alvo in alvos:
            antes, agora = base / alvo, atual / alvo
            carimbo = (antes / 'CARIMBO').read_text().strip()
            novo = (agora / 'CARIMBO').read_text().strip()
            confere(re.fullmatch(r'[0-9a-f]{8} diff:da39a3ee5e', carimbo),
                    f'{alvo}: origem fora de commit')
            confere(re.fullmatch(r'[0-9a-f]{8} diff:da39a3ee5e', novo),
                    f'{alvo}: build atual fora de commit')
            if origem is None:
                origem = carimbo
                origem_atual = novo
            confere(origem == carimbo, 'origens arquivadas diferentes')
            confere(origem_atual == novo, 'origens atuais diferentes')
            prefixo = 'powerpc-linux-gnu-' if alvo.startswith('ppc') else ''
            sem_debug = pasta / alvo / 'base'
            sem_debug.mkdir(parents=True)
            for objeto in (antes / 'obj').glob('*.o'):
                subprocess.run([prefixo + 'objcopy', '--strip-debug', str(objeto),
                                str(sem_debug / objeto.name)], check=True, capture_output=True)
            with contextlib.redirect_stdout(sys.stderr):
                compara(sem_debug, agora / 'obj', pasta / alvo / 'atual',
                        carimbo, novo, prefixo)
            for entrada, nome in ((antes, 'antes.text'), (agora, 'agora.text')):
                subprocess.run([prefixo + 'objcopy', '-O', 'binary', '--only-section=.text',
                                str(entrada / ('bt3_' + alvo)), str(pasta / nome)],
                               check=True, capture_output=True)
            subprocess.run(['cmp', str(pasta / 'antes.text'), str(pasta / 'agora.text')],
                           check=True, capture_output=True)
            print(f'{alvo}: objetos e .text exatos, salvo carimbo validado', file=sys.stderr)
    return origem


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('base', type=Path)
    p.add_argument('atual', type=Path)
    p.add_argument('--alvos', nargs='+', choices=ALVOS, default=ALVOS,
                   help='variantes exigidas pela rodada; por padrão, todas as oito')
    a = p.parse_args()
    try:
        print(verifica(a.base, a.atual, a.alvos))
    except (OSError, ValueError, subprocess.CalledProcessError) as e:
        print(f'FALHA: {e}', file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
