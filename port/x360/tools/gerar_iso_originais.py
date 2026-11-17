#!/usr/bin/env python3
"""Gera somente tamanhos e SHA256 da USA, nunca conteúdo do jogo."""
import argparse
import hashlib
from pathlib import Path
import subprocess
import convert_iso as pc


def gerar(iso, tool, destino):
    with iso.open('rb') as f:
        pc.exigir(pc.original(f) == (pc.MD5, pc.SHA256), "a tabela exige a USA original autenticada")
        entradas = pc.inventario(f)
        nomes = pc.selecionados(str(tool), entradas)
        linhas = ['/* Gerado da USA autenticada: id, tamanho, SHA256. Nenhum dado do jogo. */']
        for nome in nomes:
            assert nome.startswith('pzs3us1/')
            pos, n = entradas[nome]
            h = hashlib.sha256(pc.ler(f, pos, n)).digest()
            linhas.append('{%d,%d,{%s}},' % (int(Path(nome).stem), n, ','.join('0x%02x' % x for x in h)))
    destino.write_text('\n'.join(linhas) + '\n')


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('iso', type=Path)
    p.add_argument('tool', type=Path)
    p.add_argument('destino', type=Path)
    a = p.parse_args()
    gerar(a.iso, a.tool, a.destino)
