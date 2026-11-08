#!/usr/bin/env python3
"""Confere os limites vivos da tabela de modelo B14 e sua cauda não referenciada."""
import argparse
import ctypes
import json
from pathlib import Path
import struct
import subprocess
import tempfile

from bt4_censo_formatos import Conversor, construir
from teste_malhas_labios_b14 import trecho

MODELOS = (2704, 2705, 2706, 2707, 2708, 2709, 2712, 2714, 2716, 3347)
TRUNCADOS = (2880, 2881, 2882, 2883, 3549, 3550, 3551, 3607, 3789)


def sintetico():
    """TexFile artificial, imagem em 512 e fim lógico em 640."""
    a, fim = 224, 640
    ent = [a] + [fim] * 52
    d = bytearray(struct.pack('<54I', 52, *ent).ljust(2048, b'\0'))
    struct.pack_into('<II', d, a, 1, 8)
    struct.pack_into('<4I', d, a + 32, (512 - a) // 4, 0, 128, 0)
    struct.pack_into('<I', d, 512 + 12, 7)  # DIRECT cobre 128 bytes.
    d[fim:] = bytes([0xA5]) * (len(d) - fim)
    return d


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('dados', type=Path)
    p.add_argument('--ppc', type=Path)
    p.add_argument('--mapas', type=Path)
    a = p.parse_args()
    raiz = Path(__file__).resolve().parents[3]
    provas = recusas = 0
    with tempfile.TemporaryDirectory(prefix='bt4-cauda-modelo-', dir=Path.home()) as tmp:
        lib = Path(tmp)/'conv.so'
        construir(lib)
        conv = Conversor(lib)
        bits_fn = conv.lib.Conv_FormatoBits
        bits_fn.argtypes = conv.fn.argtypes
        bits_fn.restype = ctypes.c_int
        positivos = {}
        for i in MODELOS:
            rel = f'pzs4us2/{i:05}.bin'
            bruto = (a.dados/rel).read_bytes()
            n = struct.unpack_from('<I', bruto)[0]
            fim = struct.unpack_from('<I', bruto, (n + 1) * 4)[0]
            assert any(bruto[fim:]), rel
            positivo = conv.converter(bruto, 'bt4_personagem', rel)
            trecho(bruto, *positivo, fim, len(bruto), 1)
            buf = ctypes.create_string_buffer(bruto)
            bits = ctypes.create_string_buffer((len(bruto) + 7) // 8)
            msg = ctypes.create_string_buffer(512)
            assert bits_fn(b'bt4_personagem', rel.encode(), buf, len(bruto), bits, msg, 512) == 1, msg.value
            assert buf.raw[:len(bruto)] == positivo[0]
            assert all(bits.raw[i // 8] & (1 << (i % 8)) for i in range(len(bruto)))
            for tipo in ('byte', 'marca'):
                saida, marcas = map(bytearray, positivo)
                if tipo == 'byte':
                    saida[fim] ^= 1
                else:
                    marcas[fim] = 4
                try:
                    trecho(bruto, saida, marcas, fim, len(bruto), 1)
                except ValueError:
                    provas += 1
                else:
                    raise AssertionError('prova adulterada aceita')
                trecho(bruto, *positivo, fim, len(bruto), 1)
            positivos[rel] = positivo[0]
            print('CONFORME', rel, '; cauda preservada, bytes e bits iguais', flush=True)
        for i in TRUNCADOS:
            rel = f'pzs4us2/{i:05}.bin'
            try:
                conv.converter((a.dados/rel).read_bytes(), 'bt4_personagem', rel)
            except ValueError as e:
                assert 'fora do arquivo' in str(e), (rel, e)
                recusas += 1
                print('MANTEVE RECUSA', rel, ':', e, flush=True)
            else:
                raise AssertionError('modelo truncado aceito')
        bom = sintetico()
        positivo = conv.converter(bom, 'bt4_personagem', 'sintetico.bin')[0]
        estragos = []
        for off, v, nome in (
            (0, 256, 'contagem excessiva'),
            (53 * 4, 4096, 'fim fora do arquivo'),
            (53 * 4, 4, 'fim dentro da tabela'),
            (4, 4, 'primeira seção dentro da tabela'),
            (8, 200, 'seções fora de ordem')):
            ruim = bytearray(bom)
            struct.pack_into('<I', ruim, off, v)
            estragos.append((nome, ruim))
        ruim = bytearray(bom)
        for j in range(2, 54):
            struct.pack_into('<I', ruim, j * 4, 320)
        estragos.append(('imagem referenciada além do fim lógico', ruim))
        for nome, ruim in estragos:
            try:
                conv.converter(ruim, 'bt4_personagem', 'sintetico.bin')
            except ValueError as e:
                recusas += 1
                print('RECUSOU', nome, ':', e, flush=True)
            else:
                raise AssertionError('aceitou ' + nome)
            assert conv.converter(bom, 'bt4_personagem', 'sintetico.bin')[0] == positivo
        if a.ppc:
            saida = a.ppc.resolve()
            saida.mkdir(parents=True, exist_ok=False)
            fontes = [str(f) for f in sorted((raiz/'port/x360/conv').glob('*.c')) if f.stem != 'conv_jogo']
            for v, cc in (('pc', ['gcc']), ('ppc', ['powerpc-linux-gnu-gcc', '-static', '-fsigned-char'])):
                subprocess.run(cc + ['-std=c89', '-O2', '-Wall', '-o', str(saida/('conv_'+v))] + fontes, check=True)
            mapas = {}
            if a.mapas:
                for mapa in sorted(a.mapas.glob('grupo*/caso-*/mapa.tsv')):
                    origem = json.loads((mapa.parent/'origem.json').read_text())
                    for r in origem['alvos']:
                        mapas.setdefault(r, mapa)
            casos = [(r, (a.dados/r).read_bytes(), 0) for r in positivos]
            casos += [(f'negativos/{i:05}.bin', bytes(b), 1) for i, (_, b) in enumerate(estragos)]
            casos += [(f'pzs4us2/{i:05}.bin', (a.dados/f'pzs4us2/{i:05}.bin').read_bytes(), 1) for i in TRUNCADOS]
            casos += [('sintetico.bin', bom, 0)]
            for caminho, bruto, rc in casos:
                e = saida/'entrada'/caminho
                e.parent.mkdir(parents=True, exist_ok=True)
                e.write_bytes(bruto)
                for v in ('pc', 'ppc'):
                    cmd = (['qemu-ppc'] if v == 'ppc' else []) + [str(saida/('conv_'+v)), '--formato', 'bt4_personagem',
                                                                 '--saida', str(saida/v), str(saida/'entrada'), caminho]
                    r = subprocess.run(cmd, capture_output=True, text=True, timeout=300)
                    assert r.returncode == rc, (v, caminho, r.returncode, r.stdout)
                    if rc == 0:
                        exato = positivo if caminho == 'sintetico.bin' else positivos[caminho]
                        assert (saida/v/caminho).read_bytes() == exato, (v, caminho)
                if a.mapas and caminho in positivos:
                    assert caminho in mapas, 'sem mapa: ' + caminho
                    r = subprocess.run([str(saida/'conv_pc'), '--formato', 'bt4_personagem', '--mapa', str(mapas[caminho]),
                                        str(saida/'entrada'), caminho], capture_output=True, text=True, timeout=300)
                    (saida/(caminho.replace('/', '-') + '-mapa.log')).write_text(r.stdout + r.stderr)
                    assert r.returncode == 0, (caminho, r.stdout, r.stderr)
                    print('MAPA CONFORME', caminho, flush=True)
                print('CONFORME PC/PPC' if rc == 0 else 'RECUSOU PC/PPC', caminho, flush=True)
        print(f'== tudo certo: dez modelos; {recusas} recusas; {provas} provas adulteradas; positivos restaurados', flush=True)


if __name__ == '__main__':
    main()
