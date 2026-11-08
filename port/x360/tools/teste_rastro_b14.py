#!/usr/bin/env python3
"""Confere o EftBladeDef da subentrada 10 B14 pelos leitores MIPS."""
import argparse
import ctypes
from pathlib import Path
import struct
import subprocess
import tempfile

from bt4_censo_formatos import Conversor, construir
from bt4_sonda_formatos import sem_cauda
from teste_malhas_labios_b14 import trecho

RASTROS = (2039, 2040, 2060, 2062, 2072, 2097, 2111, 2138, 2148, 2149, 2157, 2225, 2226, 2246)
PARCIAIS = {2149: 'parte de efeito', 2157: '0 entradas'}
FORMATO = 'bt4_personagem_efeitos'


def limites(d):
    a, = struct.unpack_from('<I', d, 24)
    x, y = struct.unpack_from('<II', d, a + 40)
    return a + x, a + y


def isolado(d):
    """Duas tabelas sintéticas: topo 6, pacote 11, somente o rastro vivo."""
    a, x, fim = 0x30, 0x70, 0xB0
    topo = [a] * 6 + [fim]
    pacote = [x - a] * 10 + [fim - a] * 2
    out = bytearray(2048)
    struct.pack_into('<8I', out, 0, 6, *topo)
    struct.pack_into('<13I', out, a, 11, *pacote)
    out[x:fim] = d
    return bytes(out)


def conferir(bruto, convertido, marcas):
    x, y = limites(bruto)
    if y - x != 64:
        raise ValueError('a prova exige um EftBladeDef de 64 bytes')
    trecho(bruto, convertido, marcas, x, x + 56, 4)
    trecho(bruto, convertido, marcas, x + 56, y, 1)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('dados', type=Path)
    p.add_argument('--ppc', type=Path)
    p.add_argument('--grupo', type=int, default=0)
    p.add_argument('--grupos', type=int, default=1)
    a = p.parse_args()
    if not 0 <= a.grupo < a.grupos:
        p.error('grupo fora do intervalo')
    raiz = Path(__file__).resolve().parents[3]
    recusas = provas = inteiros = 0
    casos = []
    with tempfile.TemporaryDirectory(prefix='bt4-rastro-', dir=Path.home()) as tmp:
        lib = Path(tmp) / 'conv.so'
        construir(lib)
        conv = Conversor(lib)
        fn = conv.lib.Conv_FormatoBits
        fn.argtypes, fn.restype = conv.fn.argtypes, ctypes.c_int

        def converter(d, rel):
            pos = conv.converter(d, FORMATO, rel)
            conferir(d, *pos)
            corpo, cauda = sem_cauda(d, FORMATO)
            buf = ctypes.create_string_buffer(corpo)
            bits = ctypes.create_string_buffer((len(corpo) + 7) // 8)
            msg = ctypes.create_string_buffer(512)
            assert fn(FORMATO.encode(), rel.encode(), buf, len(corpo), bits, msg, 512) == 1, msg.value
            assert buf.raw[:len(corpo)] + cauda == pos[0]
            mapa = bits.raw
            assert mapa[:len(corpo) // 8] == bytes([255]) * (len(corpo) // 8)
            assert all(mapa[i // 8] & (1 << (i % 8)) for i in range(len(corpo) // 8 * 8, len(corpo)))
            return pos

        for i in RASTROS[a.grupo::a.grupos]:
            rel = f'pzs4us2/{i:05}.bin'
            bruto = (a.dados / rel).read_bytes()
            x, y = limites(bruto)
            assert y - x == 64
            bom = isolado(bruto[x:y])
            positivo = converter(bom, rel)
            casos.append((f'isolado-{i}.bin', bom, FORMATO, 0, positivo[0]))
            for off in (0x70, 0x80, 0x90, 0xA0, 0xA8):
                for tipo in ('byte', 'marca'):
                    saida, marcas = map(bytearray, positivo)
                    if tipo == 'byte':
                        saida[off] ^= 1
                    else:
                        marcas[off] = 8
                    try:
                        conferir(bom, saida, marcas)
                    except ValueError:
                        provas += 1
                    else:
                        raise AssertionError('aceitou prova adulterada')
                    conferir(bom, *positivo)
            try:
                inteiro = converter(bruto, rel)
            except ValueError as erro:
                assert i in PARCIAIS and PARCIAIS[i] in str(erro), (i, erro)
                recusas += 1
                casos.append((rel, bruto, FORMATO, 1, None))
                print('MANTEVE RECUSA', rel, ':', erro, '; rastro isolado conforme', flush=True)
            else:
                assert i not in PARCIAIS, i
                inteiros += 1
                casos.append((rel, bruto, FORMATO, 0, inteiro[0]))
                print('CONFORME', rel, '; rastro e arquivo inteiro; bytes e bits', flush=True)

        if a.grupo == 0:
            bom = isolado(struct.pack('<14I', *range(12), 1, 39) + bytes(8))
            positivo = converter(bom, 'sintetico.bin')
            for off, v, nome in ((0xA0, 4, 'camada inválida'), (0xA4, 250, 'personagem fora'),
                                 (0x30 + 44, 0x7C, 'tamanho diferente de 64'),
                                 (0x34, 4, 'subentrada dentro da tabela')):
                ruim = bytearray(bom)
                struct.pack_into('<I', ruim, off, v)
                try:
                    conv.converter(ruim, FORMATO, 'sintetico.bin')
                except ValueError as erro:
                    recusas += 1
                    print('RECUSOU', nome, ':', erro, flush=True)
                else:
                    raise AssertionError('aceitou ' + nome)
                casos.append((f'negativo-{off}.bin', ruim, FORMATO, 1, None))
                assert converter(bom, 'sintetico.bin') == positivo
            try:
                conv.converter(bom, 'personagem_efeitos', 'sintetico.bin')
            except ValueError as erro:
                assert 'subentrada 10 não determinada' in str(erro), erro
                recusas += 1
                print('MANTEVE RECUSA USA', erro, flush=True)
            else:
                raise AssertionError('receita USA ampliada')
            casos.append(('usa.bin', bom, 'personagem_efeitos', 1, None))
            casos.append(('restaurado.bin', bom, FORMATO, 0, positivo[0]))

        if a.ppc:
            saida = a.ppc.resolve()
            saida.mkdir(parents=True, exist_ok=False)
            fontes = [str(f) for f in sorted((raiz / 'port/x360/conv').glob('*.c')) if f.stem != 'conv_jogo']
            for v, cc in (('pc', ['gcc']), ('ppc', ['powerpc-linux-gnu-gcc', '-static', '-fsigned-char'])):
                subprocess.run(cc + ['-std=c89', '-O2', '-Wall', '-o', str(saida / ('conv_' + v))] + fontes,
                               check=True)
            for caminho, bruto, formato, rc, esperado in casos:
                corpo, cauda = sem_cauda(bruto, formato)
                entrada = saida / 'entrada' / caminho
                entrada.parent.mkdir(parents=True, exist_ok=True)
                entrada.write_bytes(corpo)
                for v in ('pc', 'ppc'):
                    cmd = (['qemu-ppc'] if v == 'ppc' else []) + [str(saida / ('conv_' + v)), '--formato', formato,
                           '--saida', str(saida / v), str(saida / 'entrada'), caminho]
                    r = subprocess.run(cmd, capture_output=True, text=True, timeout=300)
                    assert r.returncode == rc, (v, caminho, r.returncode, r.stdout, r.stderr)
                    if rc == 0:
                        assert (saida / v / caminho).read_bytes() + cauda == esperado, (v, caminho)
                print('CONFORME PC/PPC' if rc == 0 else 'RECUSOU PC/PPC', caminho, flush=True)
        print(f'== tudo certo: grupo {a.grupo}/{a.grupos}; {inteiros} arquivos inteiros; '
              f'{recusas} recusas; {provas} provas adulteradas; positivos restaurados', flush=True)


if __name__ == '__main__':
    main()
