#!/usr/bin/env python3
"""Confere as poses do visor B14 com os limites dos leitores de animação."""
import argparse
import ctypes
from pathlib import Path
import struct
import subprocess
import tempfile

from bt4_censo_formatos import Conversor, construir, receita
from teste_animacao_b14 import conferir, regioes
from teste_malhas_labios_b14 import trecho


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('dados', type=Path)
    p.add_argument('--ppc', type=Path)
    a = p.parse_args()
    raiz = Path(__file__).resolve().parents[3]
    provas = recusas = outros = 0
    with tempfile.TemporaryDirectory(prefix='bt4-pose-', dir=Path.home()) as t:
        lib = Path(t)/'conv.so'
        construir(lib)
        conv = Conversor(lib)
        bits_fn = conv.lib.Conv_FormatoBits
        bits_fn.argtypes = conv.fn.argtypes
        bits_fn.restype = ctypes.c_int
        positivos = {}
        for i in range(500, 750):
            rel = f'pzs4us2/{i:05}.bin'
            assert receita(2, i, 0) == 'bt4_pose'
            bruto = (a.dados/rel).read_bytes()
            if not any(bruto) or bruto[:2] == b'\x80\0':
                outros += 1
                continue
            if i == 738:
                try:
                    conv.converter(bruto, 'bt4_pose', rel)
                except ValueError as e:
                    assert 'intervalos vivos sobrepostos' in str(e), e
                    print('RECUSADO', rel, ':', e, flush=True)
                    recusas += 1
                else:
                    raise AssertionError('pose com trilha sobre evento aceita')
                continue
            positivo = conv.converter(bruto, 'bt4_pose', rel)
            conferir(bruto, *positivo)
            buf = ctypes.create_string_buffer(bruto)
            bits = ctypes.create_string_buffer((len(bruto) + 7) // 8)
            msg = ctypes.create_string_buffer(512)
            assert bits_fn(b'bt4_pose', rel.encode(), buf, len(bruto), bits, msg, 512) == 1, msg.value
            assert buf.raw[:len(bruto)] == positivo[0]
            assert all(bits.raw[i // 8] & (1 << (i % 8)) for i in range(len(bruto)))
            for x, y, w in regioes(bruto):
                for tipo in ('byte', 'marca'):
                    saida, marcas = map(bytearray, positivo)
                    if tipo == 'byte':
                        saida[x] ^= 1
                    else:
                        marcas[x] = 8
                    try:
                        trecho(bruto, saida, marcas, x, y, w)
                    except ValueError:
                        provas += 1
                    else:
                        raise AssertionError('prova adulterada aceita')
                    trecho(bruto, *positivo, x, y, w)
            positivos[rel] = positivo
        assert len(positivos) == 233 and outros == 16
        for fora in (499, 750):
            assert receita(2, fora, 0) != 'bt4_pose'
        rel = 'pzs4us2/00500.bin'
        bom = (a.dados/rel).read_bytes()
        trilha = struct.unpack_from('<H', bom, 6)[0] * 4
        estragos = []
        for off, fmt, v, nome in (
            (6, 'H', 1, 'trilha dentro do cabeçalho'),
            (6, 'H', 65535, 'trilha fora do arquivo'),
            (trilha + 2, 'H', 0, 'trilha sem chaves'),
            (trilha + 2, 'H', 65535, 'chaves excessivas'),
            (8, 'H', (trilha + 4) // 4, 'trilhas sobrepostas')):
            ruim = bytearray(bom)
            struct.pack_into('<' + fmt, ruim, off, v)
            if nome == 'trilhas sobrepostas':
                struct.pack_into('<HH', ruim, trilha + 4, 1, 1)
            estragos.append((nome, ruim))
        for nome, ruim in estragos:
            try:
                conv.converter(ruim, 'bt4_pose', rel)
            except ValueError as e:
                recusas += 1
                print('RECUSOU', nome, ':', e, flush=True)
            else:
                raise AssertionError('aceitou ' + nome)
            assert conv.converter(bom, 'bt4_pose', rel) == positivos[rel]
        if a.ppc:
            saida = a.ppc.resolve()
            saida.mkdir(parents=True, exist_ok=False)
            fontes = [str(f) for f in sorted((raiz/'port/x360/conv').glob('*.c')) if f.stem != 'conv_jogo']
            for v, cc in (('pc', ['gcc']), ('ppc', ['powerpc-linux-gnu-gcc', '-static', '-fsigned-char'])):
                subprocess.run(cc + ['-std=c89', '-O2', '-Wall', '-o', str(saida/('conv_'+v))] + fontes, check=True)
            casos = [(r, (a.dados/r).read_bytes(), 0) for r in positivos]
            casos += [('pzs4us2/00738.bin', (a.dados/'pzs4us2/00738.bin').read_bytes(), 1)]
            casos += [(f'negativos/{i:05}.bin', bytes(b), 1) for i, (_, b) in enumerate(estragos)]
            casos += [(rel, bom, 0)]
            for caminho, bruto, rc in casos:
                e = saida/'entrada'/caminho
                e.parent.mkdir(parents=True, exist_ok=True)
                e.write_bytes(bruto)
                for v in ('pc', 'ppc'):
                    cmd = (['qemu-ppc'] if v == 'ppc' else []) + [str(saida/('conv_'+v)), '--formato', 'bt4_pose',
                                                                 '--saida', str(saida/v), str(saida/'entrada'), caminho]
                    r = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=300)
                    assert r.returncode == rc, (v, caminho, r.returncode, r.stdout)
                    if rc == 0:
                        assert (saida/v/caminho).read_bytes() == positivos[caminho][0], (v, caminho)
                print('CONFORME PC/PPC' if rc == 0 else 'RECUSOU PC/PPC', caminho, flush=True)
        print(f'== tudo certo: 233 poses; {outros} ADX ou vazios; {recusas} recusas; {provas} provas adulteradas; '
              'bytes e bits iguais; positivos restaurados', flush=True)


if __name__ == '__main__':
    main()
