#!/usr/bin/env python3
"""O reparo do corpo do Majin Time Patroller (traje 2, modelos 7205 e 7207) antecipado na receita bt4_personagem.

Uso: teste_reparo_corpo_bt4.py DADOS
O PortGame_RepairModelBody (port/src/plat_game.c) só repara se o FNV-1a do corpo little-endian bater; no 360 o corpo
chega big-endian e o reparo não rodava. A receita repara antes de trocar. Este teste refaz o reparo do jogo em Python,
sobre o original, e exige que a saída da receita, desfeita a troca, seja igual a ele, byte a byte, no arquivo inteiro.
Negativo: um byte mudado no corpo muda o FNV e a receita não pode reparar (só trocar).
"""
import argparse
import struct
import sys
import tempfile
from pathlib import Path

import bt4_censo_formatos as censo
from referencia_imagem_bt4 import projetar

CASOS = {'pzs4us2/03805.bin': 7205, 'pzs4us2/03807.bin': 7207}


def corpo(dados):
    p2, p3 = struct.unpack_from('<II', dados, 8)  # parts[2] e parts[3] (BtlObj_BindTables)
    return p2 & ~3, (p3 & ~3) - (p2 & ~3)


def fnv(b):
    h = 2166136261
    for x in b:
        h = ((h ^ x) * 16777619) & 0xFFFFFFFF
    return h


def reparo_do_jogo(dados):
    """O mesmo de PortGame_RepairModelBody, sobre a cópia little-endian."""
    a, n = corpo(dados)
    d = bytearray(dados)
    if n != 9792 or fnv(d[a:a + n]) != 0x855116AF:
        return d, False
    for i in range(0x314 // 4):
        v = struct.unpack_from('<I', d, a + 4 * i)[0]
        struct.pack_into('<I', d, a + 4 * i, (v - 0x1E450) & 0xFFFFFFFF)
    v = struct.unpack_from('<I', d, a + 0x2B4)[0]
    struct.pack_into('<I', d, a + 0x314, v ^ 0x80000000)
    return d, True


def receita(cv, bruto, rel):
    saida, marcas = cv.converter(bruto, 'bt4_personagem', rel)
    return projetar(saida, marcas)[0]


def main(a):
    falhas = []
    with tempfile.TemporaryDirectory(prefix='bt4-corpo-', dir=Path.home()) as t:
        lib = Path(t)/'conv.so'; censo.construir(lib); cv = censo.Conversor(lib)
        for rel in CASOS:
            orig = (a.dados/rel).read_bytes()
            esperado, reparou = reparo_do_jogo(orig)
            if not reparou:
                falhas.append(f'{rel}: o original não tem o corpo do reparo (FNV ou tamanho)')
                continue
            le = receita(cv, orig, rel)
            if le != bytes(esperado):
                i = next(i for i in range(len(le)) if le[i] != esperado[i])
                falhas.append(f'{rel}: receita difere do reparo do jogo em +0x{i:X}')
            else:
                print(f'{rel}: receita igual ao reparo do jogo ({len(le)} bytes)')
            # Negativo: corpo com um byte a mais no FNV não pode ser reparado, só trocado.
            ac, _ = corpo(orig)
            mut = bytearray(orig); mut[ac + 0x400] ^= 0x01
            le = receita(cv, bytes(mut), rel)
            if le != bytes(mut):
                falhas.append(f'{rel}: corpo adulterado foi alterado pela receita')
            else:
                print(f'RECUSOU e restaurou: {rel} adulterado não é reparado')
    if falhas:
        print('\n'.join(falhas)); sys.exit('Reparo do corpo B14: falhou')
    print('Reparo do corpo B14: tudo certo; dois modelos e dois negativos')


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('dados', type=Path)
    main(p.parse_args())
