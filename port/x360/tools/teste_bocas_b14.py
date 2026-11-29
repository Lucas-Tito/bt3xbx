#!/usr/bin/env python3
"""Confere larguras e limites dos nove bancos de boca de evento B14 divergentes."""
import argparse
import ctypes
from pathlib import Path
import struct
import subprocess
import tempfile

from bt4_censo_formatos import Conversor, construir
from bt4_sonda_formatos import sem_cauda
from teste_malhas_labios_b14 import trecho

INDICES = (751, 764, 798, 849, 863, 869, 878, 879, 910)


def regioes(bruto):
    n = struct.unpack_from('<I', bruto)[0]
    ent = struct.unpack_from('<' + str(n + 1) + 'I', bruto, 4)
    partes = [(0, ent[0], 4)]
    for a, b in zip(ent, ent[1:]):
        if a == b:
            continue
        k = struct.unpack_from('<H', bruto, a + 8)[0]
        partes.extend(((a, a + 8, 1), (a + 8, a + 10, 2), (a + 10, a + 16, 1),
                       (a + 16, a + 16 + k * 4, 2)))
        if a + 16 + k * 4 < b:
            partes.append((a + 16 + k * 4, b, 1))
    if ent[-1] < len(bruto):
        partes.append((ent[-1], len(bruto), 1))
    return partes


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('dados', type=Path)
    p.add_argument('--ferramentas', type=Path, help='pasta já compilada por teste_falas_b14 --ppc')
    a = p.parse_args()
    provas = recusas = 0
    with tempfile.TemporaryDirectory(prefix='b14-bocas-', dir=Path.home()) as tmp:
        lib = Path(tmp)/'conv.so'
        construir(lib)
        conv = Conversor(lib)
        bits_fn = conv.lib.Conv_FormatoBits
        bits_fn.argtypes = conv.fn.argtypes
        bits_fn.restype = ctypes.c_int
        for indice in INDICES:
            rel = f'pzs4us1/{indice:05}.bin'
            bruto = (a.dados/rel).read_bytes()
            positivo = conv.converter(bruto, 'bt4_labio_luta', rel)
            corpo, cauda = sem_cauda(bruto, 'bt4_labio_luta')
            buf = ctypes.create_string_buffer(corpo)
            bits = ctypes.create_string_buffer((len(corpo) + 7) // 8)
            msg = ctypes.create_string_buffer(512)
            assert bits_fn(b'bt4_labio_luta', rel.encode(), buf, len(corpo), bits, msg, 512) == 1, msg.value
            assert buf.raw[:len(corpo)] + cauda == positivo[0]
            assert all(bits.raw[i // 8] & (1 << (i % 8)) for i in range(len(corpo)))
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
            # A USA continua recusando as variantes, sem enfraquecer sua receita.
            try:
                conv.converter(bruto, 'labio_luta', rel)
            except ValueError:
                recusas += 1
            else:
                raise AssertionError('variante B14 aceita pela USA')
            n = struct.unpack_from('<I', bruto)[0]
            ent = struct.unpack_from('<' + str(n + 1) + 'I', bruto, 4)
            boca = next(x for x, y in zip(ent, ent[1:]) if x != y)
            estragos = []
            for off, fmt, v, nome in (
                (0, 'I', 301, 'contagem excessiva'),
                (4, 'I', 4, 'início dentro da tabela'),
                (4, 'I', ent[0] + 1, 'início desalinhado'),
                (boca, 'I', 0, 'LIPS ausente'),
                (boca + 8, 'H', 0, 'nenhuma chave'),
                (boca + 8, 'H', 65535, 'chaves além da fala')):
                ruim = bytearray(bruto)
                struct.pack_into('<' + fmt, ruim, off, v)
                estragos.append((nome, ruim))
            for nome, ruim in estragos:
                try:
                    conv.converter(ruim, 'bt4_labio_luta', rel)
                except ValueError as e:
                    recusas += 1
                    print('RECUSOU', rel, nome, ':', e, flush=True)
                else:
                    raise AssertionError('aceitou ' + nome)
                assert conv.converter(bruto, 'bt4_labio_luta', rel) == positivo
            if a.ferramentas:
                # Entradas diretas do C, inclusive os estragos que a sonda Python
                # já recusaria antes dele. Sem recompilar a ferramenta existente.
                raiz = a.ferramentas.resolve()
                entrada = raiz/'bocas-negativas'/rel
                entrada.parent.mkdir(parents=True, exist_ok=True)
                for nome, ruim in estragos:
                    ruim = bytes(ruim[:len(corpo)])
                    for v in ('pc', 'ppc'):
                        cmd = (['qemu-ppc'] if v == 'ppc' else []) + [str(raiz/('conv_' + v)),
                               '--formato', 'bt4_labio_luta', '--saida', str(raiz/('bocas-' + v)),
                               str(raiz/'bocas-negativas'), rel]
                        for dados, rc in ((ruim, 1), (corpo, 0)):
                            entrada.write_bytes(dados)
                            r = subprocess.run(cmd, capture_output=True, text=True, timeout=300)
                            assert r.returncode == rc, (v, nome, r.stdout, r.stderr)
                            if rc == 0:
                                assert (raiz/('bocas-' + v)/rel).read_bytes() + cauda == positivo[0]
                    print('RECUSOU PC/PPC e restaurou', rel, nome, flush=True)
            print('CONFORME', rel, '; bytes e bits iguais, positivo restaurado')
        print(f'== tudo certo: nove bancos; {recusas} recusas; {provas} provas adulteradas; positivos restaurados')


if __name__ == '__main__':
    main()
