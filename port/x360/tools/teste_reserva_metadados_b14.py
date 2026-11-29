#!/usr/bin/env python3
"""Confere o ADX de reserva dos metadados de nove posições indisponíveis."""
import argparse
import ctypes
from pathlib import Path
import struct
import subprocess
import tempfile

from bt4_censo_formatos import Conversor, construir, identificar, receita, RESERVAS_METADATA
from bt4_sonda_formatos import sem_cauda
from teste_malhas_labios_b14 import trecho


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('dados', type=Path)
    p.add_argument('--ppc', type=Path)
    a = p.parse_args()
    raiz = Path(__file__).resolve().parents[3]
    trajes = identificar(a.dados)
    assert all(750 + c in RESERVAS_METADATA for c in (161, 162, 163, 164))
    assert all(trajes[c] == 0 for c in range(231, 236))
    for i in (910, 915, 980, 986):
        assert receita(2, i, 0) == 'bt4_metadados'
    recusas = provas = 0
    formato = 'bt4_reserva_metadados'
    with tempfile.TemporaryDirectory(prefix='bt4-reserva-', dir=Path.home()) as tmp:
        lib = Path(tmp)/'conv.so'
        construir(lib)
        conv = Conversor(lib)
        bits_fn = conv.lib.Conv_FormatoBits
        bits_fn.argtypes = conv.fn.argtypes
        bits_fn.restype = ctypes.c_int
        positivos = {}
        for i in sorted(RESERVAS_METADATA):
            rel = f'pzs4us2/{i:05}.bin'
            assert receita(2, i, 0) == formato
            bruto = (a.dados/rel).read_bytes()
            corpo, cauda = sem_cauda(bruto, formato)
            positivo = conv.converter(bruto, formato, rel)
            ent = struct.unpack_from('<4I', bruto, 4)
            assert ent[1] == ent[2] == ent[3]
            for x, y, w in ((0, ent[0], 4), (ent[0], len(bruto), 1)):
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
            buf = ctypes.create_string_buffer(corpo)
            bits = ctypes.create_string_buffer((len(corpo) + 7) // 8)
            msg = ctypes.create_string_buffer(512)
            assert bits_fn(formato.encode(), rel.encode(), buf, len(corpo), bits, msg, 512) == 1, msg.value
            assert buf.raw[:len(corpo)] + cauda == positivo[0]
            assert all(bits.raw[i // 8] & (1 << (i % 8)) for i in range(len(corpo)))
            try:
                conv.converter(bruto, 'bt4_metadados', rel)
            except ValueError:
                recusas += 1
            else:
                raise AssertionError('reserva aceita como metadado de lutador')
            positivos[rel] = positivo[0]
            print('CONFORME reserva', rel, '; nunca rosto de lutador', flush=True)
        rel = 'pzs4us2/00911.bin'
        bom = (a.dados/rel).read_bytes()
        adx = struct.unpack_from('<I', bom, 4)[0]
        estragos = []
        for off, fmt, v, nome in (
            (0, '<I', 2, 'tabela com duas seções'),
            (12, '<I', len(bom) - 4, 'parâmetros não vazios'),
            (adx, '>H', 0, 'ADX sem assinatura'),
            (adx + 12, '>I', 0xFFFFFFFF, 'amostras fora do ADX'),
            (len(bom) - 1, 'B', 1, 'cauda de setor não nula')):
            ruim = bytearray(bom)
            struct.pack_into(fmt, ruim, off, v)
            estragos.append((nome, ruim))
        for nome, ruim in estragos:
            try:
                conv.converter(ruim, formato, rel)
            except ValueError as e:
                recusas += 1
                print('RECUSOU', nome, ':', e, flush=True)
            else:
                raise AssertionError('aceitou ' + nome)
            assert conv.converter(bom, formato, rel)[0] == positivos[rel]
        vivo = (a.dados/'pzs4us2/00750.bin').read_bytes()
        try:
            conv.converter(vivo, formato, rel)
        except ValueError:
            recusas += 1
        else:
            raise AssertionError('metadado de lutador aceito como reserva')
        if a.ppc:
            saida = a.ppc.resolve()
            saida.mkdir(parents=True, exist_ok=False)
            fontes = [str(f) for f in sorted((raiz/'port/x360/conv').glob('*.c')) if f.stem != 'conv_jogo']
            for v, cc in (('pc', ['gcc']), ('ppc', ['powerpc-linux-gnu-gcc', '-static', '-fsigned-char'])):
                subprocess.run(cc + ['-std=c89', '-O2', '-Wall', '-o', str(saida/('conv_'+v))] + fontes, check=True)
            casos = [(r, (a.dados/r).read_bytes(), 0) for r in positivos]
            casos += [(f'negativos/{i:05}.bin', b, 1) for i, (_, b) in enumerate(estragos[:-1])]
            casos += [('negativos/vivo.bin', vivo, 1), (rel, bom, 0)]
            for caminho, bruto, rc in casos:
                # Não passa os estragos pelo corte Python: testa o C diretamente.
                corpo = sem_cauda(bruto, formato)[0] if rc == 0 else bytes(bruto)
                e = saida/'entrada'/caminho
                e.parent.mkdir(parents=True, exist_ok=True)
                e.write_bytes(corpo)
                for v in ('pc', 'ppc'):
                    cmd = (['qemu-ppc'] if v == 'ppc' else []) + [str(saida/('conv_'+v)), '--formato', formato,
                                                                 '--saida', str(saida/v), str(saida/'entrada'), caminho]
                    r = subprocess.run(cmd, capture_output=True, text=True, timeout=300)
                    assert r.returncode == rc, (v, caminho, r.returncode, r.stdout)
                    if rc == 0:
                        assert (saida/v/caminho).read_bytes() == positivos[caminho][:len(corpo)], (v, caminho)
                print('CONFORME PC/PPC' if rc == 0 else 'RECUSOU PC/PPC', caminho, flush=True)
        print(f'== tudo certo: nove reservas; {recusas} recusas; {provas} provas adulteradas; positivos restaurados')


if __name__ == '__main__':
    main()
