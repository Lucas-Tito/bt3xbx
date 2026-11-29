#!/usr/bin/env python3
"""Confere limites de pacotes, parâmetros e sprites B14, sem corrigir offsets."""
import argparse
import ctypes
from pathlib import Path
import struct
import subprocess
import tempfile

from bt4_censo_formatos import Conversor, construir
from bt4_sonda_formatos import sem_cauda
from teste_malhas_labios_b14 import trecho

CASOS = (2051, 2059, 2064, 2068, 2069, 2139, 2146, 2149, 2158, 2199, 2204)
# Pacote de técnica ou subpacote pessoal, com final lógico menor que o físico.
PACOTES = {2059: (5, None), 2064: (4, None), 2068: (4, None), 2139: (6, 2), 2199: (6, 2)}
PARTES = {2064: (5, 13, 0x114), 2068: (4, 48, 0x84), 2069: (3, 48, 0x84),
          2146: (3, 48, 0x84), 2149: (5, 37, 0x114)}
FORMATO = 'bt4_personagem_efeitos'


def u32(d, p):
    return struct.unpack_from('<I', d, p)[0]


def entrada(d, a, i):
    x, y = struct.unpack_from('<II', d, a + i * 4)
    return a + x, a + y


def regioes(d, i):
    """Partição das regiões alteradas, independente do mapa emitido pelo C."""
    out = []
    if i in PACOTES:
        topo, sub = PACOTES[i]
        a, b = entrada(d, 0, topo)
        if sub:
            a, b = entrada(d, a, sub)
        fim = a + u32(d, a + (u32(d, a) + 1) * 4)
        if not a < fim < b:
            raise ValueError('caso sem cauda de pacote')
        out.append((fim, b, 1))
    if i in PARTES:
        topo, parte, n = PARTES[i]
        a, _ = entrada(d, 0, topo)
        x, y = entrada(d, a, parte)
        if not x + n < y:
            raise ValueError('caso sem cauda de parâmetro')
        out.extend(((x, x + n, 4), (x + n, y, 1)))
    if i == 2051:
        x, y = entrada(d, 0, 7)
        if y - x != 16 or any(d[x:y]):
            raise ValueError('reserva diferente de dezesseis zeros')
        out.append((x, y, 1))
    if i == 2158:
        a, _ = entrada(d, 0, 5)
        x, y = entrada(d, a, 42)
        nl, ch = d[x + 4], x + u32(d, x + 8)
        out.extend(((x, x + 8, 1), (x + 8, x + 12, 4), (x + 12, x + 32, 1)))
        total = 0
        for l in range(nl):
            p = x + 32 + l * 32
            total += d[p + 4]
            out.extend(((p, p + 8, 1), (p + 8, p + 12, 2), (p + 12, p + 16, 1),
                        (p + 16, p + 28, 4), (p + 28, p + 32, 2)))
        out.append((x + 32 + nl * 32, ch, 1))
        for k in range(total):
            p = ch + k * 64
            out.extend(((p, p + 48, 4), (p + 48, p + 52, 1), (p + 52, p + 64, 4)))
        out.append((ch + total * 64, y, 1))
    if i == 2204:
        pai, _ = entrada(d, 0, 6)
        a, _ = entrada(d, pai, 8)
        n = u32(d, a)
        fim = a + u32(d, a + (n + 1) * 4)
        palavras = set(range(a, a + u32(d, a + 4), 4))
        for j in range(1, n + 1):
            x, y = entrada(d, a, j)
            if x == y:
                continue
            if d[x:x + 4] != b'CMAn':
                raise ValueError('câmera sem CMAn na prova')
            palavras.update(range(x + 4, x + 36, 4))
            pose = x + u32(d, x + 24)
            palavras.update(range(pose, pose + 32, 4))
            for k in range(u32(d, x + 12)):
                ch = x + u32(d, x + 8) + k * 16
                palavras.update(range(ch, ch + 16, 4))
                ofs = x + u32(d, ch + 4)
                palavras.update(range(ofs, ofs + u32(d, ch + 8) * 32, 4))
        p = a
        for q in sorted(palavras):
            if not p <= q < fim or q + 4 > fim:
                raise ValueError('referência fora na prova da câmera')
            if p < q:
                out.append((p, q, 1))
            if out and out[-1][1] == q and out[-1][2] == 4:
                out[-1] = (out[-1][0], q + 4, 4)
            else:
                out.append((q, q + 4, 4))
            p = q + 4
        if p < fim:
            out.append((p, fim, 1))
    return out


def conferir(d, saida, marcas, i):
    for x, y, w in regioes(d, i):
        trecho(d, saida, marcas, x, y, w)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('dados', type=Path)
    p.add_argument('--ppc', type=Path)
    p.add_argument('--somente', nargs='+', type=int, choices=CASOS)
    p.add_argument('--grupo', type=int, default=0)
    p.add_argument('--grupos', type=int, default=1)
    a = p.parse_args()
    if not 0 <= a.grupo < a.grupos:
        p.error('grupo fora do intervalo')
    raiz = Path(__file__).resolve().parents[3]
    recusas = provas = 0
    casos = []
    with tempfile.TemporaryDirectory(prefix='bt4-cauda-efeitos-', dir=Path.home()) as tmp:
        lib = Path(tmp) / 'conv.so'
        construir(lib)
        conv = Conversor(lib)
        fn = conv.lib.Conv_FormatoBits
        fn.argtypes, fn.restype = conv.fn.argtypes, ctypes.c_int
        for i in (a.somente or CASOS)[a.grupo::a.grupos]:
            rel = f'pzs4us2/{i:05}.bin'
            d = (a.dados / rel).read_bytes()
            positivo = conv.converter(d, FORMATO, rel)
            conferir(d, *positivo, i)
            corpo, cauda = sem_cauda(d, FORMATO)
            buf = ctypes.create_string_buffer(corpo)
            bits = ctypes.create_string_buffer((len(corpo) + 7) // 8)
            msg = ctypes.create_string_buffer(512)
            assert fn(FORMATO.encode(), rel.encode(), buf, len(corpo), bits, msg, 512) == 1, msg.value
            assert buf.raw[:len(corpo)] + cauda == positivo[0]
            mapa = bits.raw
            assert mapa[:len(corpo) // 8] == bytes([255]) * (len(corpo) // 8)
            assert all(mapa[k // 8] & (1 << (k % 8)) for k in range(len(corpo) // 8 * 8, len(corpo)))
            for x, y, w in regioes(d, i):
                for tipo in ('byte', 'marca'):
                    saida, marcas = map(bytearray, positivo)
                    if tipo == 'byte':
                        saida[x] ^= 1
                    else:
                        marcas[x] = 8
                    try:
                        conferir(d, saida, marcas, i)
                    except ValueError:
                        provas += 1
                    else:
                        raise AssertionError('aceitou prova adulterada')
                    conferir(d, *positivo, i)
            casos.append((rel, d, 0, positivo[0]))
            print('CONFORME', rel, '; limites, bytes e bits', flush=True)

        estragos = []
        if a.grupo == 0 and a.somente != [2204]:
            d = (a.dados / 'pzs4us2/02059.bin').read_bytes()
            pacote, fim = entrada(d, 0, 5)
            for off, v, nome in ((pacote, 1025, 'contagem excessiva'),
                                 (pacote + 4, 4, 'entrada dentro da tabela'),
                                 (pacote + (u32(d, pacote) + 1) * 4, fim - pacote + 4, 'fim fora do bloco')):
                estragos.append((d, off, v, nome))
            d = (a.dados / 'pzs4us2/02069.bin').read_bytes()
            pacote, _ = entrada(d, 0, 3)
            x, y = entrada(d, pacote, 48)
            estragos.append((d, pacote + 49 * 4, x + 0x80 - pacote, 'parâmetro menor que 0x84'))
            d = (a.dados / 'pzs4us2/02158.bin').read_bytes()
            pacote, _ = entrada(d, 0, 5)
            x, y = entrada(d, pacote, 42)
            for off, v, nome in ((x, 0, 'assinatura de sprite ausente'), (x + 4, 255, 'camadas excessivas'),
                                 (x + 8, 4, 'chaves sobre o cabeçalho'),
                                 (x + 8, y - x, 'chaves fora do bloco')):
                estragos.append((d, off, v, nome))
            d = (a.dados / 'pzs4us2/02051.bin').read_bytes()
            x, y = entrada(d, 0, 7)
            estragos.append((d, x, 1, 'reserva com conteúdo não nulo'))
        if 2204 in (a.somente or CASOS)[a.grupo::a.grupos]:
            d = (a.dados / 'pzs4us2/02204.bin').read_bytes()
            pai, _ = entrada(d, 0, 6)
            tab, fim = entrada(d, pai, 8)
            cam, _ = entrada(d, tab, 2)
            for off, v, nome in ((tab + 20, len(d), 'fim da câmera fora do pacote físico'),
                                 (pai + 36, fim - pai - 16, 'extensão sobre outra subentrada'),
                                 (cam, 0, 'assinatura CMAn ausente'),
                                 (cam + 24, len(d), 'pose fora da câmera'),
                                 (cam + u32(d, cam + 8) + 4, len(d), 'chaves fora da câmera')):
                estragos.append((d, off, v, nome))
        for k, (bom, off, v, nome) in enumerate(estragos):
            ruim = bytearray(bom)
            struct.pack_into('<I', ruim, off, v)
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
            for caminho, bruto, rc, esperado in casos:
                corpo, cauda = sem_cauda(bruto, FORMATO)
                entrada_arq = saida / 'entrada' / caminho
                entrada_arq.parent.mkdir(parents=True, exist_ok=True)
                entrada_arq.write_bytes(corpo)
                for v in ('pc', 'ppc'):
                    cmd = (['qemu-ppc'] if v == 'ppc' else []) + [str(saida / ('conv_' + v)), '--formato', FORMATO,
                           '--saida', str(saida / v), str(saida / 'entrada'), caminho]
                    r = subprocess.run(cmd, capture_output=True, text=True, timeout=300)
                    assert r.returncode == rc, (v, caminho, r.returncode, r.stdout, r.stderr)
                    if rc == 0:
                        assert (saida / v / caminho).read_bytes() + cauda == esperado, (v, caminho)
                print('CONFORME PC/PPC' if rc == 0 else 'RECUSOU PC/PPC', caminho, flush=True)
        print(f'== tudo certo: grupo {a.grupo}/{a.grupos}; {recusas} recusas; {provas} provas adulteradas; '
              'positivos restaurados', flush=True)


if __name__ == '__main__':
    main()
