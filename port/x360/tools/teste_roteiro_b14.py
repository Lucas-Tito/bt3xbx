#!/usr/bin/env python3
"""Confere GSCF B14 por regiões, incluindo valores partilhados e sem referência."""
import argparse
import ctypes
from pathlib import Path
import struct
import subprocess
import tempfile

from bt4_censo_formatos import Conversor, construir, receita
from teste_malhas_labios_b14 import trecho


def regioes(bruto):
    """Partição independente das leituras de Gsc_LoadFile e PeekOperand."""
    u32 = lambda o: struct.unpack_from('<I', bruto, o)[0]
    partes = []

    def numero(a, b):
        partes.append((a, b, 4))

    fim = u32(8) + 32
    numero(0, 16)
    h = 16
    numero(h, h + 16)
    numero(h + 16 + u32(h + 8), h + 32 + u32(h + 8))
    c = h + 32 + u32(h + 8)
    numero(c, c + 16)
    v = c + 32 + u32(c + 8)
    numero(v - 16, v + 16)
    numero(fim - 32, fim)
    refs = {}
    acao = c + 16
    while acao < v - 16:
        limite = acao + 16 + u32(acao + 8)
        numero(acao, acao + 16)
        p = acao + 16
        while True:
            w = u32(p)
            if w & 15 == 10:
                refs.setdefault(w >> 8, set()).add((w >> 4) & 15)
            p += 4
            if w & 15 == 0:
                break
        numero(acao + 16, p)
        numero(limite, limite + 16)
        acao = limite + 16
    dados = v + 16
    for i, tipos in sorted(refs.items()):
        if tipos <= {0, 1}:
            numero(dados + i * 4, dados + i * 4 + 4)
        elif tipos != {2}:
            raise ValueError('tipos incompatíveis na prova')
    pos = 0
    resultado = []
    for a, b, w in sorted(partes):
        if not pos <= a < b <= len(bruto):
            raise ValueError('regiões sobrepostas ou fora do arquivo')
        if pos < a:
            resultado.append((pos, a, 1))
        resultado.append((a, b, w))
        pos = b
    if pos < len(bruto):
        resultado.append((pos, len(bruto), 1))
    return resultado


def conferir(bruto, convertido, marcas):
    if len(bruto) != len(convertido) or len(bruto) != len(marcas):
        raise ValueError('tamanho errado na prova')
    for a, b, w in regioes(bruto):
        trecho(bruto, convertido, marcas, a, b, w)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('dados', type=Path)
    p.add_argument('--ppc', type=Path)
    a = p.parse_args()
    raiz = Path(__file__).resolve().parents[3]
    with tempfile.TemporaryDirectory(prefix='bt4-roteiro-', dir=Path.home()) as t:
        lib = Path(t)/'conv.so'
        construir(lib)
        conv = Conversor(lib)
        bits_fn = conv.lib.Conv_FormatoBits
        bits_fn.argtypes = conv.fn.argtypes
        bits_fn.restype = ctypes.c_int
        positivos, vazios = {}, 0
        provas = recusas = 0
        for i in range(510, 622):
            assert receita(1, i, 0) == 'bt4_roteiro_luta', i
            rel = f'pzs4us1/{i:05d}.bin'
            bruto = (a.dados/rel).read_bytes()
            if not any(bruto):
                vazios += 1
                continue
            positivo = conv.converter(bruto, 'bt4_roteiro_luta', rel)
            conferir(bruto, *positivo)
            buf = ctypes.create_string_buffer(bruto)
            bits = ctypes.create_string_buffer((len(bruto) + 7) // 8)
            msg = ctypes.create_string_buffer(512)
            assert bits_fn(b'bt4_roteiro_luta', rel.encode(), buf, len(bruto), bits, msg, 512) == 1, msg.value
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
        assert len(positivos) == 67 and vazios == 45
        for fora in (509, 622):
            assert receita(1, fora, 0) != 'bt4_roteiro_luta', fora
        rel = 'pzs4us1/00518.bin'
        bom = (a.dados/rel).read_bytes()
        partes = regioes(bom)
        # Primeiro operando da primeira ação, para testar índices e tipos.
        operando = next(o for x, y, w in partes if w == 4 for o in range(x, y, 4)
                        if x > 0x60 and struct.unpack_from('<I', bom, o)[0] & 15 == 10)
        valor = struct.unpack_from('<I', bom, operando)[0]
        estragos = []
        for off, fmt, v, nome in (
            (8, 'I', len(bom) + 16, 'GSCF além do arquivo'),
            (8, 'I', 0xFFFFFFFC, 'GSCF excessivo'),
            (4, 'I', 32, 'headSize errado'),
            (operando, 'I', 0xFFFF0A, 'índice fora dos valores'),
            (operando, 'I', (valor & ~0xF0) | 0x30, 'tipo de valor desconhecido')):
            ruim = bytearray(bom)
            struct.pack_into('<' + fmt, ruim, off, v)
            estragos.append((nome, ruim))
        ruim = bytearray(bom); ruim[-1] = 1; estragos.append(('cauda não nula', ruim))
        ruim = bytearray(bom); ruim[0x10:0x14] = b'XXXX'; estragos.append(('GSHD trocado', ruim))
        ruim = bytearray(bom); ruim[0:4] = b'GSCX'; estragos.append(('sem GSCF', ruim))
        fim = struct.unpack_from('<I', bom, 8)[0] + 32
        ruim = bytearray(bom); ruim[fim - 32] ^= 1; estragos.append(('EOFC do GSDT trocado', ruim))
        for nome, ruim in estragos:
            try:
                conv.converter(ruim, 'bt4_roteiro_luta', rel)
            except ValueError as e:
                recusas += 1
                print('RECUSOU', nome, ':', e, flush=True)
            else:
                raise AssertionError('aceitou ' + nome)
            assert conv.converter(bom, 'bt4_roteiro_luta', rel) == positivos[rel]
        # O caminho USA conserva todas as recusas dos 40 recursos divergentes.
        divergentes = 0
        for rel, positivo in positivos.items():
            bom = (a.dados/rel).read_bytes()
            fim = struct.unpack_from('<I', bom, 8)[0] + 32
            buf = ctypes.create_string_buffer(bom[:fim])
            marcas = ctypes.create_string_buffer(fim)
            msg = ctypes.create_string_buffer(512)
            rc = conv.fn(b'roteiro_luta', rel.encode(), buf, fim, marcas, msg, 512)
            if rc == -1:
                divergentes += 1
        assert divergentes == 40, divergentes
        if a.ppc:
            saida = a.ppc
            saida.mkdir(parents=True, exist_ok=False)
            fontes = [str(f) for f in sorted((raiz/'port/x360/conv').glob('*.c')) if f.stem != 'conv_jogo']
            for v, cc in (('pc', ['gcc']), ('ppc', ['powerpc-linux-gnu-gcc', '-static', '-fsigned-char'])):
                subprocess.run(cc + ['-std=c89', '-O2', '-Wall', '-o', str(saida/('conv_'+v))] + fontes, check=True)
            casos = [(rel, (a.dados/rel).read_bytes(), 0) for rel in positivos]
            casos += [(f'negativos/{i:05}.bin', bytes(b), 1) for i, (_, b) in enumerate(estragos)]
            casos += [(rel, (a.dados/rel).read_bytes(), 0)]
            for caminho, bruto, rc in casos:
                e = saida/'entrada'/caminho
                e.parent.mkdir(parents=True, exist_ok=True)
                e.write_bytes(bruto)
                for v in ('pc', 'ppc'):
                    cmd = (['qemu-ppc'] if v == 'ppc' else []) + [str(saida/('conv_'+v)), '--formato', 'bt4_roteiro_luta',
                                                                 '--saida', str(saida/v), str(saida/'entrada'), caminho]
                    r = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=300)
                    assert r.returncode == rc, (v, caminho, r.returncode, r.stdout)
                    if rc == 0:
                        assert (saida/v/caminho).read_bytes() == positivos[caminho][0], (v, caminho)
                print('CONFORME PC/PPC' if rc == 0 else 'RECUSOU PC/PPC', caminho, flush=True)
        print(f'== tudo certo: {len(positivos)} roteiros; {recusas} recusas; {provas} provas adulteradas; '
              f'{divergentes} recusas USA mantidas; bytes e bits iguais; positivos restaurados', flush=True)


if __name__ == '__main__':
    main()
