#!/usr/bin/env python3
"""Confere a sentinela por palavra e a cauda não lida das cadeias de boca B14."""
import argparse
import ctypes
import json
from pathlib import Path
import struct
import subprocess
import tempfile

from bt4_censo_formatos import Conversor, construir
from bt4_sonda_formatos import sem_cauda
from teste_malhas_labios_b14 import trecho, com_252_entradas

MODELOS = (2688, 2696, 2700, 3192, 3193, 3194, 3195, 3361, 3364, 3366, 3367, 3368)


def sintetica(deslocamento=4):
    """Modelo com uma boca RET de dois quadwords e cauda artificial."""
    a, b = 224, 224 + 80
    ent = [a] * 4 + [b] * 49
    d = bytearray(struct.pack('<54I', 52, *ent).ljust(a, b'\0') + bytes(b - a))
    struct.pack_into('<I', d, a, 0x60000002)
    struct.pack_into('<I', d, a + 48 + deslocamento, 0x70000000)
    d[a + 64:b] = bytes([0xA5]) * 16
    return d.ljust(2048, b'\0')


def conferir_boca(bruto, convertido, marcas, a, b):
    qwc = struct.unpack_from('<I', bruto, a)[0] & 65535
    fim = a + 16 + qwc * 16 + 16
    trecho(bruto, convertido, marcas, a, fim, 4)
    if fim < b:
        trecho(bruto, convertido, marcas, fim, b, 1)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('dados', type=Path)
    p.add_argument('--ppc', type=Path)
    p.add_argument('--mapas', type=Path)
    a = p.parse_args()
    raiz = Path(__file__).resolve().parents[3]
    recusas = provas = 0
    with tempfile.TemporaryDirectory(prefix='b14-vif-', dir=Path.home()) as tmp:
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
            positivo = conv.converter(bruto, 'bt4_personagem', rel)
            corpo, cauda = sem_cauda(bruto, 'bt4_personagem')
            buf = ctypes.create_string_buffer(corpo)
            bits = ctypes.create_string_buffer((len(corpo) + 7) // 8)
            msg = ctypes.create_string_buffer(512)
            assert bits_fn(b'bt4_personagem', rel.encode(), buf, len(corpo), bits, msg, 512) == 1, msg.value
            assert buf.raw[:len(corpo)] + cauda == positivo[0]
            assert all(bits.raw[i // 8] & (1 << (i % 8)) for i in range(len(corpo)))
            ent = struct.unpack_from('<53I', bruto, 4)
            if i in MODELOS[:7]:
                ini = ent[2]
                parte = ini + struct.unpack_from('<I', bruto, ini + 0x6C)[0]
                while True:
                    prox, _, ultima, ligada = struct.unpack_from('<IHHH', bruto, parte)
                    if ligada:
                        x = parte + 0x60
                        fim = x + 16 + (struct.unpack_from('<I', bruto, x)[0] & 65535) * 16
                        trecho(bruto, *positivo, x, fim + 16, 4)
                    if ultima:
                        break
                    parte += prox
            else:
                for j in range(3, 11):
                    x, y = ent[j:j + 2]
                    if x == y:
                        continue
                    conferir_boca(bruto, *positivo, x, y)
                    fim = x + 32 + (struct.unpack_from('<I', bruto, x)[0] & 65535) * 16
                    for z, w in ((x, 4), (fim, 1)):
                        if z >= y:
                            continue
                        for tipo in ('byte', 'marca'):
                            saida, marcas = map(bytearray, positivo)
                            if tipo == 'byte':
                                saida[z] ^= 1
                            else:
                                marcas[z] = 8
                            try:
                                trecho(bruto, saida, marcas, z, z + w, w)
                            except ValueError:
                                provas += 1
                            else:
                                raise AssertionError('prova adulterada aceita')
                            conferir_boca(bruto, *positivo, x, y)
            positivos[rel] = positivo
            print('CONFORME', rel, '; bytes e bits iguais', flush=True)
        bom = sintetica()
        esperado = conv.converter(bom, 'bt4_personagem', 'sintetica.bin')
        conferir_boca(bom, *esperado, 224, 304)
        for off in (0, 8, 12):
            c = sintetica(off)
            conferir_boca(c, *conv.converter(c, 'bt4_personagem', 'sintetica.bin'), 224, 304)
        # Mantém a restrição USA, alcançando a cadeia com 252 posições.
        for deslocamento, cauda_viva in ((4, False), (0, True)):
            variante = sintetica(deslocamento)
            if not cauda_viva:
                variante[288:304] = bytes(16)
            variante = com_252_entradas(variante)
            try:
                conv.converter(variante, 'personagem', 'usa.bin')
            except ValueError as e:
                recusas += 1
                print('RECUSOU USA', deslocamento, cauda_viva, ':', e, flush=True)
            else:
                raise AssertionError('variante B14 aceita na USA')
            assert conv.converter(bom, 'bt4_personagem', 'sintetica.bin') == esperado
        estragos = []
        for off, valor, nome in (
            (224, 0x6000FFFF, 'qwc fora da seção'),
            (224, 0x10000002, 'DMA sem RET'),
            (224 + 52, 0, 'sentinela ausente'),
            (224 + 56, 1, 'rodapé deslocado com dado desconhecido'),
            (224 + 56, 0x70000000, 'duas sentinelas')):
            ruim = bytearray(bom)
            struct.pack_into('<I', ruim, off, valor)
            estragos.append((nome, ruim))
        for nome, ruim in estragos:
            try:
                conv.converter(ruim, 'bt4_personagem', 'sintetica.bin')
            except ValueError as e:
                recusas += 1
                print('RECUSOU', nome, ':', e, flush=True)
            else:
                raise AssertionError('aceitou ' + nome)
            assert conv.converter(bom, 'bt4_personagem', 'sintetica.bin') == esperado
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
            casos += [('sintetica.bin', bytes(bom), 0)]
            for caminho, bruto, rc in casos:
                e = saida/'entrada'/caminho
                e.parent.mkdir(parents=True, exist_ok=True)
                corpo, cauda = sem_cauda(bruto, 'bt4_personagem')
                e.write_bytes(corpo)
                for v in ('pc', 'ppc'):
                    cmd = (['qemu-ppc'] if v == 'ppc' else []) + [str(saida/('conv_'+v)), '--formato', 'bt4_personagem',
                                                                 '--saida', str(saida/v), str(saida/'entrada'), caminho]
                    r = subprocess.run(cmd, capture_output=True, text=True, timeout=300)
                    assert r.returncode == rc, (v, caminho, r.returncode, r.stdout)
                    if rc == 0:
                        exato = esperado if caminho == 'sintetica.bin' else positivos[caminho]
                        assert (saida/v/caminho).read_bytes() + cauda == exato[0], (v, caminho)
                if a.mapas and caminho in positivos:
                    assert caminho in mapas, 'sem mapa: ' + caminho
                    r = subprocess.run([str(saida/'conv_pc'), '--formato', 'bt4_personagem', '--mapa', str(mapas[caminho]),
                                        str(saida/'entrada'), caminho], capture_output=True, text=True, timeout=300)
                    (saida/(caminho.replace('/', '-') + '-mapa.log')).write_text(r.stdout + r.stderr)
                    assert r.returncode == 0, (caminho, r.stdout, r.stderr)
                    print('MAPA CONFORME', caminho, flush=True)
                print('CONFORME PC/PPC' if rc == 0 else 'RECUSOU PC/PPC', caminho, flush=True)
        print(f'== tudo certo: doze modelos; {recusas} recusas; {provas} provas adulteradas; positivos restaurados', flush=True)


if __name__ == '__main__':
    main()
