#!/usr/bin/env python3
"""Confere os modelos extras B14 (BTL_FILE_OBJECT, pzs4us1 3355..3398) pela receita bt4_personagem, com negativos.

Uso: teste_objetos_b14.py DADOS [--ppc PASTA]
"""
import argparse
from pathlib import Path
import struct
import subprocess
import tempfile

from bt4_censo_formatos import Conversor, construir, receita
from bt4_sonda_formatos import sem_cauda


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('dados', type=Path)
    p.add_argument('--ppc', type=Path)
    a = p.parse_args()
    raiz = Path(__file__).resolve().parents[3]
    with tempfile.TemporaryDirectory(prefix='bt4-objetos-', dir=Path.home()) as t:
        lib = Path(t)/'conv.so'
        construir(lib)
        conv = Conversor(lib)
        positivos = {}
        for i in range(3355, 3399):
            assert receita(1, i, 0) == 'bt4_personagem', i
            rel = f'pzs4us1/{i:05d}.bin'
            positivos[rel] = conv.converter((a.dados/rel).read_bytes(), 'bt4_personagem', rel)[0]
        for fora in (3354, 3399):
            assert receita(1, fora, 0) != 'bt4_personagem', fora
        print(f'CONFORME {len(positivos)} modelos extras, cobertura completa', flush=True)
        rel = 'pzs4us1/03355.bin'
        bom = (a.dados/rel).read_bytes()
        n = struct.unpack_from('<I', bom)[0]
        estragos = []
        r = bytearray(bom); r[-1] = 1
        alterado, marcas = conv.converter(r, 'bt4_personagem', rel)
        assert alterado[-1] == 1 and marcas[-1] == 1
        assert conv.converter(bom, 'bt4_personagem', rel)[0] == positivos[rel]
        r = bytearray(bom); struct.pack_into('<I', r, 0, n - 1); estragos.append(('tabela com uma entrada a menos', r))
        r = bytearray(bom); m = struct.unpack_from('<I', r, 16)[0]; struct.pack_into('<I', r, m, 0xFFFFFFFF)
        estragos.append(('cabeçalho do modelo estragado', r))
        recusas = 0
        for nome, ruim in estragos:
            try:
                conv.converter(bytes(ruim), 'bt4_personagem', rel)
            except ValueError as e:
                recusas += 1
                print('RECUSOU', nome, ':', e, flush=True)
            else:
                raise AssertionError('aceitou ' + nome)
            assert conv.converter(bom, 'bt4_personagem', rel)[0] == positivos[rel]
        if a.ppc:
            saida = a.ppc
            saida.mkdir(parents=True, exist_ok=False)
            fontes = [str(f) for f in sorted((raiz/'port/x360/conv').glob('*.c')) if f.stem != 'conv_jogo']
            for v, cc in (('pc', ['gcc']), ('ppc', ['powerpc-linux-gnu-gcc', '-static', '-fsigned-char'])):
                subprocess.run(cc + ['-std=c89', '-O2', '-Wall', '-o', str(saida/('conv_'+v))] + fontes, check=True)
            for rel in sorted(positivos)[::11]:
                corpo, cauda = sem_cauda((a.dados/rel).read_bytes(), 'bt4_personagem')
                e = saida/'entrada'/rel
                e.parent.mkdir(parents=True, exist_ok=True)
                e.write_bytes(corpo)
                for v in ('pc', 'ppc'):
                    cmd = (['qemu-ppc'] if v == 'ppc' else []) + [str(saida/('conv_'+v)), '--formato', 'bt4_personagem',
                                                                 '--saida', str(saida/v), str(saida/'entrada'), rel]
                    r = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=300)
                    assert r.returncode == 0 and ': convertido' in r.stdout, (v, r.stdout)
                    if (saida/v/rel).read_bytes() + cauda != positivos[rel]:
                        raise AssertionError('ferramenta diferente da biblioteca: ' + rel + '/' + v)
                print('CONFORME PC/PPC', rel, flush=True)
        print(f'== tudo certo: {len(positivos)} modelos; {recusas} recusas; positivo restaurado', flush=True)


if __name__ == '__main__':
    main()
