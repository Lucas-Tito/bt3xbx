#!/usr/bin/env python3
"""Confere a entrada 52 B14 com BOM antigo quando não há olhos na 13."""
import argparse
import ctypes
import json
from pathlib import Path
import struct
import subprocess
import tempfile

from bt4_censo_formatos import Conversor, construir
from teste_malhas_labios_b14 import trecho

MODELOS = (2828, 3684)
FORMATO = 'bt4_personagem'


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('dados', type=Path)
    p.add_argument('--ppc', type=Path)
    p.add_argument('--mapas', type=Path)
    a = p.parse_args()
    raiz = Path(__file__).resolve().parents[3]
    recusas = provas = 0
    casos = []
    with tempfile.TemporaryDirectory(prefix='bt4-olhos-ausentes-', dir=Path.home()) as tmp:
        lib = Path(tmp) / 'conv.so'
        construir(lib)
        conv = Conversor(lib)
        fn = conv.lib.Conv_FormatoBits
        fn.argtypes, fn.restype = conv.fn.argtypes, ctypes.c_int
        for i in MODELOS:
            rel = f'pzs4us2/{i:05}.bin'
            d = (a.dados / rel).read_bytes()
            ent = struct.unpack_from('<53I', d, 4)
            x, y = ent[51:53]
            assert ent[12] == ent[13] and ent[25] != ent[26] and d[x:x + 2] == b'\xff\xfe'
            pos = conv.converter(d, FORMATO, rel)
            trecho(d, *pos, x, y, 1)
            buf = ctypes.create_string_buffer(d)
            bits = ctypes.create_string_buffer((len(d) + 7) // 8)
            msg = ctypes.create_string_buffer(512)
            assert fn(FORMATO.encode(), rel.encode(), buf, len(d), bits, msg, 512) == 1, msg.value
            assert buf.raw[:len(d)] == pos[0]
            assert bits.raw == bytes([255]) * len(bits)
            for tipo in ('byte', 'marca'):
                saida, marcas = map(bytearray, pos)
                if tipo == 'byte':
                    saida[x] ^= 1
                else:
                    marcas[x] = 2
                try:
                    trecho(d, saida, marcas, x, y, 1)
                except ValueError:
                    provas += 1
                else:
                    raise AssertionError('aceitou prova adulterada')
                trecho(d, *pos, x, y, 1)
            casos.append((rel, d, 0, pos[0]))
            print('CONFORME', rel, '; 13 vazia, BOM da 52 preservado; bytes e bits', flush=True)
            ruim = bytearray(d)
            # A 13 passa a apontar o TexFile válido que antes ocupava a
            # 12. Os offsets internos continuam relativos à mesma base.
            struct.pack_into('<I', ruim, 13 * 4, ent[11])
            try:
                conv.converter(ruim, FORMATO, 'olhos-presentes.bin')
            except ValueError as erro:
                assert '[entrada 52]' in str(erro) and 'texturas' in str(erro), erro
                recusas += 1
                print('RECUSOU olhos presentes com BOM na 52:', erro, flush=True)
            else:
                raise AssertionError('BOM aceito como olhos vivos')
            casos.append((f'negativo-{i}.bin', ruim, 1, None))
            casos.append((f'restaurado-{i}.bin', d, 0, pos[0]))
            assert conv.converter(d, FORMATO, rel) == pos
        if a.ppc:
            saida = a.ppc.resolve()
            saida.mkdir(parents=True, exist_ok=False)
            fontes = [str(f) for f in sorted((raiz / 'port/x360/conv').glob('*.c')) if f.stem != 'conv_jogo']
            for v, cc in (('pc', ['gcc']), ('ppc', ['powerpc-linux-gnu-gcc', '-static', '-fsigned-char'])):
                subprocess.run(cc + ['-std=c89', '-O2', '-Wall', '-o', str(saida / ('conv_' + v))] + fontes,
                               check=True)
            mapas = {}
            if a.mapas:
                for mapa in a.mapas.glob('grupo*/caso-*/mapa.tsv'):
                    origem = json.loads((mapa.parent / 'origem.json').read_text())
                    for r in origem['alvos']:
                        mapas.setdefault(r, mapa)
            for caminho, bruto, rc, esperado in casos:
                entrada = saida / 'entrada' / caminho
                entrada.parent.mkdir(parents=True, exist_ok=True)
                entrada.write_bytes(bruto)
                for v in ('pc', 'ppc'):
                    cmd = (['qemu-ppc'] if v == 'ppc' else []) + [str(saida / ('conv_' + v)), '--formato', FORMATO,
                           '--saida', str(saida / v), str(saida / 'entrada'), caminho]
                    r = subprocess.run(cmd, capture_output=True, text=True, timeout=300)
                    assert r.returncode == rc, (v, caminho, r.returncode, r.stdout, r.stderr)
                    if rc == 0:
                        assert (saida / v / caminho).read_bytes() == esperado, (v, caminho)
                if caminho.startswith('pzs') and a.mapas:
                    assert caminho in mapas, 'mapa ausente: ' + caminho
                    r = subprocess.run([str(saida / 'conv_pc'), '--formato', FORMATO, '--mapa', str(mapas[caminho]),
                                        str(saida / 'entrada'), caminho], capture_output=True, text=True, timeout=300)
                    (saida / (Path(caminho).stem + '-mapa.log')).write_text(r.stdout + r.stderr)
                    assert r.returncode == 0, (caminho, r.stdout, r.stderr)
                    print('MAPA CONFORME', caminho, flush=True)
                print('CONFORME PC/PPC' if rc == 0 else 'RECUSOU PC/PPC', caminho, flush=True)
        print(f'== tudo certo: dois modelos; {recusas} recusas; {provas} provas adulteradas; '
              'positivos restaurados', flush=True)


if __name__ == '__main__':
    main()
