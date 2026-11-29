#!/usr/bin/env python3
"""Compara uma USA convertida com a referência da 1.2.0: todos os bytes iguais fora do selo, e o selo com o formato e
os campos esperados.

O selo (512 bytes em 0x3DF400) leva o SHA256 das fontes dos conversores e do conv_tool (bytes 80..143): esses 64 bytes
mudam com o código, como os 32 do conv_tool entre o pacote do zig e o conv_tool direto nas provas da 1.2.0. O resto do
selo tem de ser igual ao da referência: assinatura, versão 4, tamanho do selo, tamanho da origem, MD5 e SHA256 da USA
e o enchimento zerado. Com --conv-tool, os 64 bytes também têm de ser os que o convert_iso.py deste commit grava com
aquele conv_tool.

Uso: compara_usa.py IMAGEM REFERENCIA [--conv-tool CONV_TOOL]
"""
import argparse
from pathlib import Path
import struct
import sys

AQUI = Path(__file__).resolve().parent
sys.path.insert(0, str(AQUI))

import convert_iso as pc  # noqa: E402

BLOCO = 1 << 22


def comparar(imagem, referencia, conv_tool=None):
    imagem, referencia = Path(imagem), Path(referencia)
    n = imagem.stat().st_size
    if n != referencia.stat().st_size or n != pc.TAMANHO:
        raise ValueError(f'tamanho {n} diferente da referência ou da USA')
    ini, fim = pc.MARCA_POS, pc.MARCA_POS + pc.MARCA_TAM
    with imagem.open('rb') as a, referencia.open('rb') as b:
        for pos in range(0, n, BLOCO):
            x, y = a.read(BLOCO), b.read(BLOCO)
            if pos < fim and pos + len(x) > ini:
                lo, hi = max(ini, pos) - pos, min(fim, pos + len(x)) - pos
                x, y = x[:lo] + x[hi:], y[:lo] + y[hi:]
            if x != y:
                k = next(i for i in range(len(x)) if x[i] != y[i])
                raise ValueError(f'bytes diferentes fora do selo no bloco em {pos} (índice {k} do bloco sem o selo)')
        a.seek(ini)
        b.seek(ini)
        s, r = a.read(pc.MARCA_TAM), b.read(pc.MARCA_TAM)
    magia, versao, tam, origem = struct.unpack_from('<16sIIQ', s)
    if (magia, versao, tam, origem) != (pc.MAGIA, pc.VERSAO, pc.MARCA_TAM, pc.TAMANHO):
        raise ValueError('selo: assinatura, versão, tamanho do selo ou tamanho da origem fora do formato')
    if s[:80] != r[:80]:
        raise ValueError('selo: cabeçalho, MD5 ou SHA256 da origem diferentes da referência')
    if s[144:] != bytes(pc.MARCA_TAM - 144) or r[144:] != s[144:]:
        raise ValueError('selo: enchimento depois dos hashes não está zerado')
    if conv_tool is not None and s != pc.marca(str(conv_tool)):
        raise ValueError('selo: hashes das fontes ou do conv_tool diferentes dos deste commit')
    return dict(bytes=n, selo_fontes=s[80:112].hex(), selo_conv_tool=s[112:144].hex(),
                referencia_fontes=r[80:112].hex(), referencia_conv_tool=r[112:144].hex())


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('imagem')
    p.add_argument('referencia')
    p.add_argument('--conv-tool')
    a = p.parse_args()
    try:
        r = comparar(a.imagem, a.referencia, a.conv_tool)
    except ValueError as e:
        print('FALHA:', e)
        return 1
    print(r)
    print('tudo certo: igual à referência fora do selo; selo no formato da 1.2.0')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
