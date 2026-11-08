#!/usr/bin/env python3
"""Confere os textos e as bocas da luta B14; tabelas curtas e caudas de chaves têm receita própria.

Uso: teste_falas_b14.py DADOS [--ppc PASTA]
"""
import argparse
from pathlib import Path
import struct
import subprocess
import tempfile

from bt4_censo_formatos import Conversor, construir, receita
from bt4_sonda_formatos import sem_cauda

FAIXAS = ((range(622, 733), 'textos_luta'), (range(733, 957), 'bt4_labio_luta'))


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('dados', type=Path)
    p.add_argument('--ppc', type=Path)
    a = p.parse_args()
    raiz = Path(__file__).resolve().parents[3]
    with tempfile.TemporaryDirectory(prefix='bt4-falas-', dir=Path.home()) as t:
        lib = Path(t)/'conv.so'
        construir(lib)
        conv = Conversor(lib)
        positivos, recusados, outros = {}, {}, 0
        for faixa, formato in FAIXAS:
            for i in faixa:
                assert receita(1, i, 0) == formato, i
                rel = f'pzs4us1/{i:05d}.bin'
                bruto = (a.dados/rel).read_bytes()
                if not any(bruto) or bruto[:2] == b'\x80\x00':
                    outros += 1  # vazio ou ADX: o censo decide antes da receita
                    continue
                try:
                    positivos[rel] = (formato, conv.converter(bruto, formato, rel)[0])
                except ValueError as e:
                    recusados[rel] = str(e)
        for fora, formato in ((621, 'textos_luta'), (733, 'textos_luta'), (732, 'bt4_labio_luta'), (957, 'bt4_labio_luta')):
            assert receita(1, fora, 0) != formato, fora
        for rel, motivo in sorted(recusados.items()):
            print('RECUSADO pela receita USA', rel, ':', motivo, flush=True)
        textos = sum(f == 'textos_luta' for f, _ in positivos.values())
        print(f'CONFORME {textos} textos e {len(positivos) - textos} bocas; {len(recusados)} recusados; {outros} vazios ou ADX',
              flush=True)
        assert (textos, len(positivos) - textos, len(recusados)) == (67, 134, 0)
        recusas = 0
        for formato in ('textos_luta', 'bt4_labio_luta'):
            rel = next(r for r, (f, _) in sorted(positivos.items()) if f == formato)
            bom = (a.dados/rel).read_bytes()
            estragos = []
            r = bytearray(bom); r[-1] = 1; estragos.append(('cauda de setor', r))
            r = bytearray(bom); struct.pack_into('<I', r, 0, 301); estragos.append(('contagem excessiva', r))
            r = bytearray(bom); struct.pack_into('<I', r, 8, 0xFFFFFF); estragos.append(('segunda entrada fora', r))
            for nome, ruim in estragos:
                try:
                    conv.converter(bytes(ruim), formato, rel)
                except ValueError as e:
                    recusas += 1
                    print('RECUSOU', formato, nome, ':', e, flush=True)
                else:
                    raise AssertionError('aceitou ' + formato + ' ' + nome)
                assert conv.converter(bom, formato, rel)[0] == positivos[rel][1]
            outro = 'bt4_labio_luta' if formato == 'textos_luta' else 'textos_luta'
            try:
                conv.converter(bom, outro, rel)
            except ValueError as e:
                recusas += 1
                print('RECUSOU', formato, 'lido como', outro, ':', e, flush=True)
            else:
                print('AVISO', formato, 'aceito também como', outro, flush=True)
        if a.ppc:
            saida = a.ppc
            saida.mkdir(parents=True, exist_ok=False)
            fontes = [str(f) for f in sorted((raiz/'port/x360/conv').glob('*.c')) if f.stem != 'conv_jogo']
            for v, cc in (('pc', ['gcc']), ('ppc', ['powerpc-linux-gnu-gcc', '-static', '-fsigned-char'])):
                subprocess.run(cc + ['-std=c89', '-O2', '-Wall', '-o', str(saida/('conv_'+v))] + fontes, check=True)
            for rel in sorted(set(sorted(positivos)[::40]) | {f'pzs4us1/{i:05}.bin' for i in (751, 764, 798, 849, 863, 869, 878, 879, 910)}):
                formato, esperado = positivos[rel]
                corpo, cauda = sem_cauda((a.dados/rel).read_bytes(), formato)
                e = saida/'entrada'/rel
                e.parent.mkdir(parents=True, exist_ok=True)
                e.write_bytes(corpo)
                for v in ('pc', 'ppc'):
                    cmd = (['qemu-ppc'] if v == 'ppc' else []) + [str(saida/('conv_'+v)), '--formato', formato,
                                                                 '--saida', str(saida/v), str(saida/'entrada'), rel]
                    r = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=300)
                    assert r.returncode == 0 and ': convertido' in r.stdout, (v, r.stdout)
                    if (saida/v/rel).read_bytes() + cauda != esperado:
                        raise AssertionError('ferramenta diferente da biblioteca: ' + rel + '/' + v)
                print('CONFORME PC/PPC', rel, formato, flush=True)
        print(f'== tudo certo: {len(positivos)} falas; {len(recusados)} recusadas com motivo; {recusas} recusas; '
              'positivos restaurados', flush=True)


if __name__ == '__main__':
    main()
