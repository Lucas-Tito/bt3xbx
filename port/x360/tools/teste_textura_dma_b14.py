#!/usr/bin/env python3
"""Confere o cabeçalho DMA contado como último registro de textura B14."""
import argparse
import ctypes
import json
from pathlib import Path
import struct
import subprocess
import tempfile

from bt4_censo_formatos import Conversor, construir
from teste_malhas_labios_b14 import trecho
from teste_texturas_b14 import regioes_texfile

MODELOS = (2314, 2762, 2763, 2764, 2765, 3176)
FORMATO = 'bt4_personagem'


def u32(d, p):
    return struct.unpack_from('<I', d, p)[0]


def regioes(d):
    """Registros realmente presentes e DMA, sem a view TexEntry sobreposta."""
    out = []
    mdl = u32(d, 12)
    for sec in (12, 26):
        a, b = struct.unpack_from('<II', d, sec * 4)
        if a == b:
            continue
        n, ofs = struct.unpack_from('<II', d, a)
        ultimo = a + ofs * 4 + (n - 1) * 64
        if u32(d, ultimo) or u32(d, ultimo + 4) or a + u32(d, a + ofs * 4) * 4 != ultimo:
            continue
        assert d[mdl + 0x4E] + d[mdl + 0x4F] <= n - 1
        assert d[mdl + 0x4C] < n - 1
        copia = bytearray(d)
        struct.pack_into('<I', copia, a, n - 1)
        # A cópia só descreve a partição. Os bytes esperados continuam
        # sendo os do original, inclusive a contagem original do TexFile.
        out.extend(regioes_texfile(copia, a, b))
    if not out:
        raise ValueError('caso sem cabeçalho DMA sobreposto')
    return out


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('dados', type=Path)
    p.add_argument('--ppc', type=Path)
    p.add_argument('--mapas', type=Path)
    p.add_argument('--grupo', type=int, default=0)
    p.add_argument('--grupos', type=int, default=1)
    a = p.parse_args()
    if not 0 <= a.grupo < a.grupos:
        p.error('grupo fora do intervalo')
    raiz = Path(__file__).resolve().parents[3]
    recusas = provas = 0
    casos = []
    with tempfile.TemporaryDirectory(prefix='bt4-textura-dma-', dir=Path.home()) as tmp:
        lib = Path(tmp) / 'conv.so'
        construir(lib)
        conv = Conversor(lib)
        fn = conv.lib.Conv_FormatoBits
        fn.argtypes, fn.restype = conv.fn.argtypes, ctypes.c_int
        for i in MODELOS[a.grupo::a.grupos]:
            rel = f'pzs4us2/{i:05}.bin'
            d = (a.dados / rel).read_bytes()
            positivo = conv.converter(d, FORMATO, rel)
            reg = regioes(d)
            for x, y, w in reg:
                trecho(d, *positivo, x, y, w)
            for x, y, w in (reg[0], reg[len(reg) // 2], reg[-1]):
                for tipo in ('byte', 'marca'):
                    saida, marcas = map(bytearray, positivo)
                    if tipo == 'byte':
                        saida[x] ^= 1
                    else:
                        marcas[x] = 4 if w == 8 else 8
                    try:
                        trecho(d, saida, marcas, x, y, w)
                    except ValueError:
                        provas += 1
                    else:
                        raise AssertionError('aceitou prova adulterada')
                    trecho(d, *positivo, x, y, w)
            buf = ctypes.create_string_buffer(d)
            bits = ctypes.create_string_buffer((len(d) + 7) // 8)
            msg = ctypes.create_string_buffer(512)
            assert fn(FORMATO.encode(), rel.encode(), buf, len(d), bits, msg, 512) == 1, msg.value
            assert buf.raw[:len(d)] == positivo[0]
            assert bits.raw == bytes([255]) * len(bits)
            casos.append((rel, d, 0, positivo[0]))
            print('CONFORME', rel, '; TexFile, registros vivos e DMA; bytes e bits', flush=True)
        if a.grupo == 0:
            bom = (a.dados / 'pzs4us2/02314.bin').read_bytes()
            tex, mdl = u32(bom, 48), u32(bom, 12)
            n, ofs = struct.unpack_from('<II', bom, tex)
            ultimo = tex + ofs * 4 + (n - 1) * 64
            estragos = []
            for off, v, largura, nome in (
                    (ultimo, 1, 4, 'imagem não nula no registro sobreposto'),
                    (ultimo + 4, 1, 4, 'paleta não nula no registro sobreposto'),
                    (mdl + 0x4F, n, 1, 'material alcança o registro sobreposto'),
                    (mdl + 0x4C, n - 1, 1, 'rosto alcança o registro sobreposto'),
                    (ultimo + 12, 0, 4, 'DIRECT inválido'),
                    (tex + ofs * 4, (ultimo - tex) // 4 + 1, 4, 'imagem deslocada do registro')):
                ruim = bytearray(bom)
                struct.pack_into('<I' if largura == 4 else '<B', ruim, off, v)
                estragos.append((nome, bytes(ruim)))
            for k, (nome, ruim) in enumerate(estragos):
                try:
                    conv.converter(ruim, FORMATO, 'negativo.bin')
                except ValueError as erro:
                    recusas += 1
                    print('RECUSOU', nome, ':', erro, flush=True)
                else:
                    raise AssertionError('aceitou ' + nome)
                casos.append((f'negativo-{k}.bin', ruim, 1, None))
                casos.append((f'restaurado-{k}.bin', bom, 0, conv.converter(bom, FORMATO, 'positivo.bin')[0]))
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
        print(f'== tudo certo: grupo {a.grupo}/{a.grupos}; {recusas} recusas; {provas} provas adulteradas; '
              'positivos restaurados', flush=True)


if __name__ == '__main__':
    main()
