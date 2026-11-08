#!/usr/bin/env python3
"""Confere a malha rolante B14 sem grupos, incluindo cópias inválidas."""
import argparse
import ctypes
from pathlib import Path
import struct
import subprocess
import tempfile

from bt4_censo_formatos import Conversor, construir
from bt4_sonda_formatos import sem_cauda
from teste_malhas_labios_b14 import trecho


def conferir(bruto, convertido, marcas):
    """Cabeçalhos numéricos e complemento sem leitor, pela tabela original."""
    ini, fim = struct.unpack_from('<II', bruto, 7 * 4)
    if struct.unpack_from('<I', bruto, ini + 20)[0] != 0:
        raise ValueError('a prova exige zero grupos')
    trecho(bruto, convertido, marcas, ini, ini + 32, 4)
    trecho(bruto, convertido, marcas, ini + 32, fim, 1)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('dados', type=Path)
    p.add_argument('--ppc', type=Path)
    a = p.parse_args()
    raiz = Path(__file__).resolve().parents[3]
    rel, formato = 'pzs4us1/01560.bin', 'bt4_cenario'
    bom = (a.dados / rel).read_bytes()
    ini, fim = struct.unpack_from('<II', bom, 28)
    recusas = provas = 0
    with tempfile.TemporaryDirectory(prefix='bt4-malha-vazia-', dir=Path.home()) as tmp:
        lib = Path(tmp) / 'conv.so'
        construir(lib)
        conv = Conversor(lib)
        positivo = conv.converter(bom, formato, rel)
        conferir(bom, *positivo)
        assert any(bom[ini + 32:fim]), 'caso sem dados antigos não prova a correção'
        corpo, cauda = sem_cauda(bom, formato)
        buf = ctypes.create_string_buffer(corpo)
        bits = ctypes.create_string_buffer((len(corpo) + 7) // 8)
        msg = ctypes.create_string_buffer(512)
        fn = conv.lib.Conv_FormatoBits
        fn.argtypes, fn.restype = conv.fn.argtypes, ctypes.c_int
        assert fn(formato.encode(), rel.encode(), buf, len(corpo), bits, msg, 512) == 1, msg.value
        assert buf.raw[:len(corpo)] + cauda == positivo[0]
        assert bits.raw == bytes([255]) * len(bits), 'bits sem cobertura'
        for off in (ini, ini + 16, ini + 32, fim - 1):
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
                    print('RECUSOU prova adulterada', tipo, hex(off), flush=True)
                else:
                    raise AssertionError('aceitou prova adulterada')
                conferir(bom, *positivo)

        estragos = []
        for off, valor, nome in (
                (ini + 20, 0xFFFFFFFF, 'grupos excessivos'),
                (ini + 24, fim - ini, 'triângulos fora da seção'),
                (ini + 28, 0xFFFFFFFF, 'vértices fora da seção'),
                (ini + 20, 1, 'grupo vivo não pode preservar geometria antiga')):
            ruim = bytearray(bom)
            struct.pack_into('<I', ruim, off, valor)
            estragos.append((nome, bytes(ruim)))
        for nome, ruim in estragos:
            try:
                conv.converter(ruim, formato, rel)
            except ValueError as erro:
                recusas += 1
                print('RECUSOU', nome, ':', erro, flush=True)
            else:
                raise AssertionError('aceitou ' + nome)
            assert conv.converter(bom, formato, rel) == positivo
        usa = bytearray(bom)
        # A entrada 6 também tem cauda antiga, já coberta pela receita
        # B14. Removê-la só nesta cópia isola a recusa USA da entrada 7.
        usa[0x43E5A0:ini] = bytes(ini - 0x43E5A0)
        try:
            conv.converter(usa, 'cenario', rel)
        except ValueError as erro:
            assert 'não reconhecido' in str(erro) and '[entrada 7]' in str(erro), erro
            recusas += 1
            print('MANTEVE RECUSA USA', erro, flush=True)
        else:
            raise AssertionError('receita USA ampliada')

        # Fora de numGroups, o complemento é conservado mesmo se não nulo.
        novo = bytearray(bom)
        novo[ini + 32:fim] = bytes([0xA5]) * (fim - ini - 32)
        copia = conv.converter(novo, formato, rel)
        conferir(novo, *copia)
        print('CONFORME complemento artificial; bytes e larguras', flush=True)
        if a.ppc:
            saida = a.ppc.resolve()
            saida.mkdir(parents=True, exist_ok=False)
            fontes = [str(f) for f in sorted((raiz / 'port/x360/conv').glob('*.c')) if f.stem != 'conv_jogo']
            for v, cc in (('pc', ['gcc']), ('ppc', ['powerpc-linux-gnu-gcc', '-static', '-fsigned-char'])):
                subprocess.run(cc + ['-std=c89', '-O2', '-Wall', '-o', str(saida / ('conv_' + v))] + fontes,
                               check=True)
            casos = [(rel, bom, 0, positivo[0]), ('artificial.bin', novo, 0, copia[0])]
            casos += [(f'negativo-{i}.bin', d, 1, None) for i, (_, d) in enumerate(estragos)]
            casos.append(('restaurado.bin', bom, 0, positivo[0]))
            for caminho, bruto, rc, esperado in casos:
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
        print(f'== tudo certo: malha sem grupos; {recusas} recusas; {provas} provas adulteradas; '
              'bytes e bits iguais; positivos restaurados', flush=True)


if __name__ == '__main__':
    main()
