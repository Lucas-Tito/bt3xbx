#!/usr/bin/env python3
"""Confere as variantes dos cenários B14 (pzs4us1 1621..1719, estágio + 0x656) pela receita cenario, com negativos.

Uso: teste_cenarios_alt_b14.py DADOS [--ppc PASTA]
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
    with tempfile.TemporaryDirectory(prefix='bt4-cenarios-', dir=Path.home()) as t:
        lib = Path(t)/'conv.so'
        construir(lib)
        conv = Conversor(lib)
        positivos, recusados, outros = {}, {}, 0
        for i in range(1621, 1720):
            assert receita(1, i, 0) == 'bt4_cenario', i
            rel = f'pzs4us1/{i:05d}.bin'
            bruto = (a.dados/rel).read_bytes()
            if not any(bruto) or bruto[:2] == b'\x80\x00':
                outros += 1
                continue
            try:
                positivos[rel] = conv.converter(bruto, 'cenario', rel)[0]
            except ValueError as e:
                recusados[rel] = str(e)
        assert receita(1, 1720, 0) != 'bt4_cenario'
        for rel, motivo in sorted(recusados.items()):
            print('RECUSADO pela receita', rel, ':', motivo, flush=True)
        print(f'CONFORME {len(positivos)} variantes; {len(recusados)} recusadas; {outros} vazias ou ADX', flush=True)
        assert (len(positivos), len(recusados), outros) == (53, 19, 27)
        rel = sorted(positivos)[0]
        bom = (a.dados/rel).read_bytes()
        estragos = []
        r = bytearray(bom); r[-1] = 1; estragos.append(('cauda de setor', r))
        r = bytearray(bom); struct.pack_into('<I', r, 0, 24); estragos.append(('24 entradas', r))
        r = bytearray(bom); o = struct.unpack_from('<I', r, 8)[0]; r[o:o + 64] = b'\xff' * 64
        estragos.append(('início da entrada 1 estragado', r))
        recusas = 0
        for nome, ruim in estragos:
            try:
                conv.converter(bytes(ruim), 'cenario', rel)
            except ValueError as e:
                recusas += 1
                print('RECUSOU', nome, ':', e, flush=True)
            else:
                raise AssertionError('aceitou ' + nome)
            assert conv.converter(bom, 'cenario', rel)[0] == positivos[rel]
        if a.ppc:
            saida = a.ppc
            saida.mkdir(parents=True, exist_ok=False)
            fontes = [str(f) for f in sorted((raiz/'port/x360/conv').glob('*.c')) if f.stem != 'conv_jogo']
            for v, cc in (('pc', ['gcc']), ('ppc', ['powerpc-linux-gnu-gcc', '-static', '-fsigned-char'])):
                subprocess.run(cc + ['-std=c89', '-O2', '-Wall', '-o', str(saida/('conv_'+v))] + fontes, check=True)
            for rel in sorted(positivos)[::18]:
                corpo, cauda = sem_cauda((a.dados/rel).read_bytes(), 'cenario')
                e = saida/'entrada'/rel
                e.parent.mkdir(parents=True, exist_ok=True)
                e.write_bytes(corpo)
                for v in ('pc', 'ppc'):
                    cmd = (['qemu-ppc'] if v == 'ppc' else []) + [str(saida/('conv_'+v)), '--formato', 'cenario',
                                                                 '--saida', str(saida/v), str(saida/'entrada'), rel]
                    r = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=600)
                    assert r.returncode == 0 and ': convertido' in r.stdout, (v, r.stdout)
                    if (saida/v/rel).read_bytes() + cauda != positivos[rel]:
                        raise AssertionError('ferramenta diferente da biblioteca: ' + rel + '/' + v)
                print('CONFORME PC/PPC', rel, flush=True)
        print(f'== tudo certo: {len(positivos)} variantes; {len(recusados)} recusadas com motivo; {recusas} recusas; '
              'positivo restaurado', flush=True)


if __name__ == '__main__':
    main()
