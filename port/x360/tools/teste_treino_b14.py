#!/usr/bin/env python3
"""Confere as 398 páginas do Treino B14 (pzs4us1 1025..1422) pela receita bt4_menu_treino, com negativos.

Uso: teste_treino_b14.py DADOS [--ppc PASTA]: com --ppc, compara também a ferramenta C89 do PC e a da PPC
(qemu-ppc) com a biblioteca numa amostra de páginas.
"""
import argparse
from pathlib import Path
import struct
import subprocess
import tempfile

from bt4_censo_formatos import Conversor, construir, receita

PAGINAS = range(1025, 1423)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('dados', type=Path)
    p.add_argument('--ppc', type=Path)
    a = p.parse_args()
    raiz = Path(__file__).resolve().parents[3]
    with tempfile.TemporaryDirectory(prefix='bt4-treino-', dir=Path.home()) as t:
        lib = Path(t)/'conv.so'
        construir(lib)
        conv = Conversor(lib)
        positivos = {}
        for i in PAGINAS:
            assert receita(1, i, 0) == 'bt4_menu_treino', i
            rel = f'pzs4us1/{i:05d}.bin'
            bruto = (a.dados/rel).read_bytes()
            positivos[rel] = conv.converter(bruto, 'bt4_menu_treino', rel)[0]
        assert receita(1, 1024, 0) != 'bt4_menu_treino' and receita(1, 1423, 0) != 'bt4_menu_treino'
        print(f'CONFORME {len(positivos)} páginas, cobertura completa', flush=True)
        recusas = 0
        rel = 'pzs4us1/01025.bin'
        bom = (a.dados/rel).read_bytes()
        bruto_tam, comp = struct.unpack_from('<II', bom)
        estragos = []
        r = bytearray(bom); struct.pack_into('<I', r, 0, bruto_tam + 4); estragos.append(('tamanho descomprimido', r))
        r = bytearray(bom); struct.pack_into('<I', r, 4, comp + 2048); estragos.append(('comprimido além do setor', r))
        r = bytearray(bom); struct.pack_into('<I', r, 0, 0); estragos.append(('descomprimido vazio', r))
        r = bytearray(bom); struct.pack_into('<I', r, 4, 0); estragos.append(('comprimido vazio', r))
        for nome, ruim in estragos:
            try:
                conv.converter(bytes(ruim), 'bt4_menu_treino', rel)
            except ValueError as e:
                recusas += 1
                print('RECUSOU', nome, ':', e, flush=True)
            else:
                raise AssertionError('aceitou ' + nome)
            assert conv.converter(bom, 'bt4_menu_treino', rel)[0] == positivos[rel]
        # Uma página com cauda nula, para a recusa vir do conteúdo e não do corte da cauda.
        limpa = next(r for r in positivos
                     if not any((a.dados/r).read_bytes()[8 + struct.unpack_from('<I', (a.dados/r).read_bytes(), 4)[0]:]))
        try:
            conv.converter((a.dados/limpa).read_bytes(), 'bt4_menu_cartao', limpa)
        except ValueError as e:
            recusas += 1
            print('RECUSOU página como menu do cartão :', e, flush=True)
        else:
            raise AssertionError('página aceita como menu do cartão')
        if a.ppc:
            saida = a.ppc
            saida.mkdir(parents=True, exist_ok=False)
            fontes = [str(f) for f in sorted((raiz/'port/x360/conv').glob('*.c')) if f.stem != 'conv_jogo']
            for v, cc in (('pc', ['gcc']), ('ppc', ['powerpc-linux-gnu-gcc', '-static', '-fsigned-char'])):
                subprocess.run(cc + ['-std=c89', '-O2', '-Wall', '-o', str(saida/('conv_'+v))] + fontes, check=True)
            amostra = [f'pzs4us1/{i:05d}.bin' for i in (1025, 1100, 1200, 1300, 1422)]
            for rel in amostra:
                bruto = (a.dados/rel).read_bytes()
                corpo, cauda = bruto, b''
                e = saida/'entrada'/rel
                e.parent.mkdir(parents=True, exist_ok=True)
                e.write_bytes(corpo)
                for v in ('pc', 'ppc'):
                    cmd = (['qemu-ppc'] if v == 'ppc' else []) + [str(saida/('conv_'+v)), '--formato', 'bt4_menu_treino',
                                                                 '--saida', str(saida/v), str(saida/'entrada'), rel]
                    r = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=300)
                    assert r.returncode == 0 and ': convertido' in r.stdout, (v, r.stdout)
                    if (saida/v/rel).read_bytes() + cauda != positivos[rel]:
                        raise AssertionError('ferramenta diferente da biblioteca: ' + rel + '/' + v)
                print('CONFORME PC/PPC', rel, flush=True)
        print(f'== tudo certo: {len(positivos)} páginas; {recusas} recusas; positivo restaurado', flush=True)


if __name__ == '__main__':
    main()
