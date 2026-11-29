#!/usr/bin/env python3
"""Compara objetos x86 sem depuração, tolerando só o carimbo de passos.c.

A base já deve estar sem depuração. O único campo normalizado é kCarimbo,
de 64 bytes, na .rodata de x360_passos.o, com os dois valores explícitos.
Todos os outros bytes e a lista completa de objetos precisam ser iguais.
"""
import argparse
from pathlib import Path
import re
import subprocess
import sys
import tempfile


def confere(condicao, mensagem):
    if not condicao:
        raise ValueError(mensagem)


def normaliza(objeto, carimbo, temporario, prefixo=''):
    confere(re.fullmatch(r'[0-9a-f]{8} diff:[0-9a-f]{10}', carimbo),
            'carimbo inválido')
    simbolos = subprocess.check_output([prefixo + 'objdump', '-t', str(objeto)], text=True)
    confere(re.search(r'^0+\s+l\s+O\s+\.rodata\s+0*40\s+kCarimbo$',
                      simbolos, re.M), 'kCarimbo não ocupa os 64 bytes esperados')
    secao = temporario / 'rodata.bin'
    subprocess.run([prefixo + 'objcopy', '--dump-section', f'.rodata={secao}',
                    str(objeto), str(temporario / 'objeto.o')],
                   check=True, capture_output=True)
    esperado = carimbo.encode('ascii').ljust(64, b'\0')
    confere(secao.read_bytes() == esperado,
            'a .rodata não contém somente o carimbo e seu preenchimento')
    dados = objeto.read_bytes()
    confere(dados.count(esperado) == 1, 'carimbo ausente ou repetido no objeto')
    # Mantém seções, símbolos, relocações e os demais bytes do objeto intactos.
    return dados.replace(esperado, bytes(64), 1)


def compara(base, atual, saida, carimbo_base, carimbo_atual, prefixo=''):
    nomes = {p.name for p in base.glob('*.o')}
    novos = {p.name for p in atual.glob('*.o')}
    confere(nomes and nomes == novos,
            f'lista de objetos diferente: {sorted(nomes ^ novos)}')
    confere('x360_passos.o' in nomes, 'objeto do carimbo ausente')
    confere(saida.resolve() not in (base.resolve(), atual.resolve()),
            'a saída precisa ser distinta das duas entradas')
    saida.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp:
        for nome in sorted(nomes):
            a, b = base / nome, saida / nome
            subprocess.run([prefixo + 'objcopy', '--strip-debug', str(atual / nome), str(b)],
                           check=True, capture_output=True)
            if nome == 'x360_passos.o':
                iguais = (normaliza(a, carimbo_base, Path(tmp), prefixo) ==
                          normaliza(b, carimbo_atual, Path(tmp), prefixo))
                confere(iguais, f'{nome}: diferença fora do carimbo')
            else:
                subprocess.run(['cmp', str(a), str(b)], check=True,
                               capture_output=True)
    print(f'{len(nomes)} objetos conferidos: {len(nomes) - 1} idênticos por cmp; '
          'x360_passos.o idêntico salvo os 64 bytes validados de kCarimbo')


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('base', type=Path)
    p.add_argument('atual', type=Path)
    p.add_argument('saida', type=Path)
    p.add_argument('--carimbo-base', required=True)
    p.add_argument('--carimbo-atual', type=Path, required=True,
                   help='arquivo CARIMBO da build atual')
    a = p.parse_args()
    try:
        compara(a.base, a.atual, a.saida, a.carimbo_base,
                a.carimbo_atual.read_text().strip())
    except (ValueError, OSError, subprocess.CalledProcessError) as e:
        print(f'FALHA: {e}', file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
