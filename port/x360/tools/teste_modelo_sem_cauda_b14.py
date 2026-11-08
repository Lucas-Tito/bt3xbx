#!/usr/bin/env python3
"""Confere os nove modelos B14 que acabam numa animação inteiramente nula."""
import argparse
import ctypes
import json
from pathlib import Path
import struct
import subprocess
import tempfile

from bt4_censo_formatos import Conversor, construir
from teste_malhas_labios_b14 import trecho

MODELOS = (2880, 2881, 2882, 2883, 3549, 3550, 3551, 3607, 3789)
FORMATO = 'bt4_personagem'


def u32(d, p):
    return struct.unpack_from('<I', d, p)[0]


def conferir(d, pos):
    ent = struct.unpack_from('<53I', d, 4)
    cruza = [(i, x) for i, (x, y) in enumerate(zip(ent, ent[1:]), 1) if x < len(d) < y]
    if len(cruza) != 1 or not 29 <= cruza[0][0] <= 36:
        raise ValueError('a prova exige somente uma animação nula cruzando o fim')
    i, a = cruza[0]
    if len(d) - a < 148 or any(d[a:]) or ent[25] != ent[26]:
        raise ValueError('a prova exige animação nula e a 26 vazia')
    trecho(d, *pos, 0, ent[0], 4)
    trecho(d, *pos, a, a + 2, 1)
    trecho(d, *pos, a + 2, a + 148, 2)
    trecho(d, *pos, a + 148, len(d), 1)
    return i, a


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
    with tempfile.TemporaryDirectory(prefix='bt4-modelo-sem-cauda-', dir=Path.home()) as tmp:
        lib = Path(tmp) / 'conv.so'
        construir(lib)
        conv = Conversor(lib)
        fn = conv.lib.Conv_FormatoBits
        fn.argtypes, fn.restype = conv.fn.argtypes, ctypes.c_int
        for i in MODELOS[a.grupo::a.grupos]:
            rel = f'pzs4us2/{i:05}.bin'
            d = (a.dados / rel).read_bytes()
            pos = conv.converter(d, FORMATO, rel)
            indice, ini = conferir(d, pos)
            copia = bytearray(d)
            for k in range(indice + 1, 54):
                struct.pack_into('<I', copia, k * 4, len(d))
            padrao = conv.converter(copia, FORMATO, 'tabela-limitada-na-copia.bin')
            inicio_dados = u32(d, 4)
            assert pos[0][inicio_dados:] == padrao[0][inicio_dados:]
            assert pos[1][inicio_dados:] == padrao[1][inicio_dados:]
            buf = ctypes.create_string_buffer(d)
            bits = ctypes.create_string_buffer((len(d) + 7) // 8)
            msg = ctypes.create_string_buffer(512)
            assert fn(FORMATO.encode(), rel.encode(), buf, len(d), bits, msg, 512) == 1, msg.value
            assert buf.raw[:len(d)] == pos[0]
            assert bits.raw == bytes([255]) * len(bits)
            for off in (4, 212, ini, ini + 2, ini + 148, len(d) - 1):
                for tipo in ('byte', 'marca'):
                    saida, marcas = map(bytearray, pos)
                    if tipo == 'byte':
                        saida[off] ^= 1
                    else:
                        marcas[off] = 8
                    try:
                        conferir(d, (saida, marcas))
                    except ValueError:
                        provas += 1
                    else:
                        raise AssertionError('aceitou prova adulterada')
                    conferir(d, pos)
            casos.append((rel, d, 0, pos[0]))
            print('CONFORME', rel, '; offsets originais, dados e marcas iguais ao percurso limitado na cópia',
                  flush=True)
        if a.grupo == 0:
            bom = (a.dados / 'pzs4us2/02880.bin').read_bytes()
            ini = u32(bom, 29 * 4)
            estragos = []
            for off, valor, largura, nome in (
                    (len(bom) - 1, 1, 1, 'byte não nulo na animação final'),
                    (ini + 1, 1, 1, 'evento na animação final'),
                    (ini + 6, 1, 2, 'trilha na animação final'),
                    (29 * 4, len(bom) - 128, 4, 'cabeçalho vivo menor que 0x94'),
                    (0, 252, 4, 'tabela virtual de outra forma')):
                ruim = bytearray(bom)
                struct.pack_into({1: '<B', 2: '<H', 4: '<I'}[largura], ruim, off, valor)
                estragos.append((nome, bytes(ruim)))
            ruim = bytearray(bom)
            for k in range(27, 30):
                struct.pack_into('<I', ruim, k * 4, ini + 16)
            estragos.append(('26 presente exige TexFile vivo na 52', bytes(ruim)))
            ruim = bytearray(bom)
            for k in range(38, 45):
                struct.pack_into('<I', ruim, k * 4, u32(bom, 38 * 4) + 4)
            estragos.append(('câmera viva fora do arquivo', bytes(ruim)))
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
