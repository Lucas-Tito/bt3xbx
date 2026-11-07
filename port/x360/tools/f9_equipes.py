#!/usr/bin/env python3
"""Aceite e capturas das três sondas locais de equipe, sem substituir os menus."""
from pathlib import Path
import re
import sys


def confere(texto, humanos, rc):
    if humanos not in (1, 2, 4) or rc != 0:
        raise ValueError('caso inválido ou processo com erro')
    if 'FALHA:' in texto:
        raise ValueError('execução registrou falha')
    roteiro = rf'roteiro: f9_equipe{humanos}\.txt:\d+ '
    etapas = [roteiro + r'ok luta vblank \d+ quadro \d+',
              roteiro + r'ok seq 3 vblank \d+ quadro \d+',
              rf'roteiro: equipe vistas {humanos} lutadores 4 humanos {humanos} portas {(1 << humanos)-1:x}']
    etapas += [roteiro + rf'ok acao {i} 0x37-0x37 \(0x37\) vblank \d+ quadro \d+'
               for i in range(humanos)]
    etapas += [roteiro + r'fim vblank \d+ quadro \d+']
    linhas = texto.splitlines()
    inicio = 0
    for etapa in etapas:
        encontrado = next((i for i in range(inicio, len(linhas))
                           if re.fullmatch(etapa, linhas[i])), None)
        if encontrado is None:
            raise ValueError('etapa ausente ou fora de ordem: ' + etapa)
        inicio = encontrado + 1


def lista(humanos):
    if humanos not in (1, 2, 4):
        raise ValueError('quantidade de humanos inválida')
    imagens = [('inicio', 8, 'ok seq 3')]
    imagens += [(f'carga_p{i+1}', 1, f'ok acao {i} 0x37-0x37 (0x37)')
                for i in range(humanos)]
    imagens += [('combate', 50, f'ok acao {humanos-1} 0x37-0x37 (0x37)')]
    return '\n'.join(f'{nome} {n} {ancora}' for nome, n, ancora in imagens)+'\n'


if __name__ == '__main__':
    try:
        if sys.argv[1] == 'lista':
            print(lista(int(sys.argv[2])), end='')
        elif sys.argv[1] == 'confere':
            confere(Path(sys.argv[3]).read_text(errors='replace'), int(sys.argv[2]), int(sys.argv[4]))
            print('CONFORME: equipe, portas, ações individuais e fim')
        else:
            raise ValueError('use lista HUMANOS ou confere HUMANOS LOG RC')
    except ValueError as erro:
        print('FALHA:', erro)
        sys.exit(1)
