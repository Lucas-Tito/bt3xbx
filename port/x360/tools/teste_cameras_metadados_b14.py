#!/usr/bin/env python3
"""Confere o grafo de câmeras dos metadados B14, incluindo alias e cauda física."""
import argparse
import ctypes
from pathlib import Path
import struct
import subprocess
import tempfile

from bt4_censo_formatos import Conversor, construir, RESERVAS_METADATA
from teste_malhas_labios_b14 import trecho

FORMATO = 'bt4_metadados'


def regioes(d):
    """União das palavras acessadas por FixupAnim/EvalAnim e dos campos antigos."""
    u = lambda a: struct.unpack_from('<I', d, a)[0]
    a = u(12)
    palavras = set(range(a, a + u(a + 4), 4))
    for i in range(u(a)):
        x, y = a + u(a + 4 + i * 4), a + u(a + 8 + i * 4)
        if x == y:
            continue
        assert d[x:x + 4] == b'CMAn'
        palavras.update(range(x + 4, x + 36, 4))
        pose = x + u(x + 24)
        palavras.update(range(pose, pose + 32, 4))
        for j in range(u(x + 12)):
            ch = x + u(x + 8) + j * 16
            palavras.update(range(ch, ch + 16, 4))
            k = x + u(ch + 4)
            palavras.update(range(k, k + u(ch + 8) * 32, 4))
    for p in palavras:
        assert a <= p and p + 4 <= len(d)
    # Agrupar palavras adjacentes e o complemento, sem seguir o laço do C.
    larguras = bytearray([1]) * (len(d) - a)
    for p in palavras:
        larguras[p - a:p - a + 4] = bytes([4]) * 4
    out, p = [], a
    while p < len(d):
        w = larguras[p - a]
        f = p + 1
        while f < len(d) and larguras[f - a] == w:
            f += 1
        out.append((p, f, w))
        p = f
    return out


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('dados', type=Path)
    p.add_argument('--ppc', type=Path)
    a = p.parse_args()
    raiz = Path(__file__).resolve().parents[3]
    provas = recusas = 0
    with tempfile.TemporaryDirectory(prefix='bt4-cameras-metadados-', dir=Path.home()) as tmp:
        lib = Path(tmp)/'conv.so'
        construir(lib)
        conv = Conversor(lib)
        bits_fn = conv.lib.Conv_FormatoBits
        bits_fn.argtypes = conv.fn.argtypes
        bits_fn.restype = ctypes.c_int
        positivos = {}
        for i in range(750, 1000):
            if i in RESERVAS_METADATA:
                continue
            rel = f'pzs4us2/{i:05}.bin'
            bruto = (a.dados/rel).read_bytes()
            positivo = conv.converter(bruto, FORMATO, rel)
            for x, y, w in regioes(bruto):
                trecho(bruto, *positivo, x, y, w)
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
            buf = ctypes.create_string_buffer(bruto)
            bits = ctypes.create_string_buffer((len(bruto) + 7) // 8)
            msg = ctypes.create_string_buffer(512)
            assert bits_fn(FORMATO.encode(), rel.encode(), buf, len(bruto), bits, msg, 512) == 1, msg.value
            assert buf.raw[:len(bruto)] == positivo[0]
            assert all(bits.raw[j // 8] & (1 << (j % 8)) for j in range(len(bruto)))
            positivos[rel] = positivo[0]
            print('CONFORME', rel, '; grafo vivo, bytes e bits iguais', flush=True)
        rel = 'pzs4us2/00962.bin'
        bom = (a.dados/rel).read_bytes()
        x, ch = 0x5FA0, 0x5FF0
        estragos = []
        for off, v, nome in (
            (16, len(bom) + 4, 'fim lógico fora do arquivo'),
            (x, 0, 'assinatura ausente'),
            (x + 4, 0, 'ponteiros sem rebase'),
            (x + 8, len(bom), 'canais fora do arquivo'),
            (x + 8, 0x51, 'canais desalinhados'),
            (x + 12, 65, 'contagem de canais excessiva'),
            (x + 24, len(bom), 'pose fora do arquivo'),
            (ch, 8, 'canal fora da pose'),
            (ch + 4, len(bom), 'chaves fora do arquivo'),
            (ch + 8, 4097, 'contagem de chaves excessiva'),
            (ch + 4, 0xB1, 'chaves desalinhadas'),
            (x + 8, 0xFFFFFFF0, 'deslocamento com estouro PPC'),
            (12, 0x5BA0, 'câmera sobre outra seção')):
            ruim = bytearray(bom)
            struct.pack_into('<I', ruim, off, v)
            estragos.append((nome, ruim))
        estragos.append(('cauda física truncada', bom[:-2048]))
        for nome, ruim in estragos:
            try:
                conv.converter(ruim, FORMATO, rel)
            except ValueError as e:
                recusas += 1
                print('RECUSOU', nome, ':', e, flush=True)
            else:
                raise AssertionError('aceitou ' + nome)
            assert conv.converter(bom, FORMATO, rel)[0] == positivos[rel]
        if a.ppc:
            saida = a.ppc.resolve()
            saida.mkdir(parents=True, exist_ok=False)
            fontes = [str(f) for f in sorted((raiz/'port/x360/conv').glob('*.c')) if f.stem != 'conv_jogo']
            for v, cc in (('pc', ['gcc']), ('ppc', ['powerpc-linux-gnu-gcc', '-static', '-fsigned-char'])):
                subprocess.run(cc + ['-std=c89', '-O2', '-Wall', '-o', str(saida/('conv_' + v))] + fontes, check=True)
            casos = [(r, (a.dados/r).read_bytes(), 0) for r in positivos]
            casos += [(f'negativos/{i:05}.bin', bytes(b), 1) for i, (_, b) in enumerate(estragos)]
            casos.append((rel, bom, 0))
            for caminho, bruto, rc in casos:
                e = saida/'entrada'/caminho
                e.parent.mkdir(parents=True, exist_ok=True)
                e.write_bytes(bruto)
                for v in ('pc', 'ppc'):
                    cmd = (['qemu-ppc'] if v == 'ppc' else []) + [str(saida/('conv_' + v)), '--formato', FORMATO,
                            '--saida', str(saida/v), str(saida/'entrada'), caminho]
                    r = subprocess.run(cmd, capture_output=True, text=True, timeout=300)
                    assert r.returncode == rc, (v, caminho, r.returncode, r.stdout)
                    if rc == 0:
                        assert (saida/v/caminho).read_bytes() == positivos[caminho], (v, caminho)
                print('CONFORME PC/PPC' if rc == 0 else 'RECUSOU PC/PPC', caminho, flush=True)
        print(f'== tudo certo: 241 metadados; {recusas} recusas; {provas} provas adulteradas; positivos restaurados', flush=True)


if __name__ == '__main__':
    main()
