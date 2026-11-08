#!/usr/bin/env python3
"""Confere cenários B14 com RET sem END e tabelas de 24 posições."""
import argparse
import ctypes
import json
from pathlib import Path
import struct
import subprocess
import tempfile

from bt4_censo_formatos import Conversor, construir
from bt4_sonda_formatos import sem_cauda
from teste_malhas_labios_b14 import trecho

NOVOS = (1525, 1528, 1536, 1553, 1554, 1561, 1566, 1575, 1598, 1602,
         1624, 1627, 1635, 1652, 1653, 1660, 1665, 1697, 1701)
FORMATO = 'bt4_cenario'


def cadeias(d):
    """Percorre grupos/materiais do leitor StgModel_Draw, usando o original."""
    u = lambda p: struct.unpack_from('<I', d, p)[0]
    s = lambda p: struct.unpack_from('<H', d, p)[0]
    a = u(4)
    vistos = set()
    for i in range(u(a + 24)):
        g = a + 4 * u(a + 28) + i * 8
        for j in range(s(g + 2)):
            m = a + 4 * u(g + 4) + j * 16
            for k in range(s(m + 2)):
                mesh = a + 4 * u(m + 4) + k * 16
                vistos.add(a + 4 * u(mesh + 8))
    out = []
    for p in sorted(vistos):
        assert (u(p) >> 28) & 7 == 6
        fim = p + 16 + (u(p) & 65535) * 16
        q = p + 8
        while q < fim:
            v = u(q)
            op = (v >> 24) & 127
            q += 4
            assert op in (0, 23, 108), (hex(q), hex(v))
            if op == 108:
                q += (((v >> 16) & 255) or 256) * 16
        assert q == fim
        if d[fim:fim + 16] == struct.pack('<4I', 0x70000000, 0, 0, 0):
            fim += 16
        out.append((p, fim))
    return out


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('dados', type=Path)
    p.add_argument('--ppc', type=Path)
    p.add_argument('--mapas', type=Path)
    a = p.parse_args()
    raiz = Path(__file__).resolve().parents[3]
    provas = recusas = total = 0
    with tempfile.TemporaryDirectory(prefix='bt4-cenario-ret-', dir=Path.home()) as tmp:
        lib = Path(tmp)/'conv.so'
        construir(lib)
        conv = Conversor(lib)
        bits_fn = conv.lib.Conv_FormatoBits
        bits_fn.argtypes = conv.fn.argtypes
        bits_fn.restype = ctypes.c_int
        positivos = {}
        for i in NOVOS:
            rel = f'pzs4us1/{i:05}.bin'
            bruto = (a.dados/rel).read_bytes()
            corpo, cauda = sem_cauda(bruto, FORMATO)
            positivo = conv.converter(bruto, FORMATO, rel)
            regioes = cadeias(bruto)
            total += len(regioes)
            for x, y in regioes:
                trecho(bruto, *positivo, x, y, 4)
            trecho(bruto, *positivo, 0, int.from_bytes(bruto[4:8], 'little'), 4)
            for j in sorted({0, len(regioes)//2, len(regioes)-1}):
                x, y = regioes[j]
                for tipo in ('byte', 'marca'):
                    saida, marcas = map(bytearray, positivo)
                    if tipo == 'byte':
                        saida[x] ^= 1
                    else:
                        marcas[x] = 1
                    try:
                        trecho(bruto, saida, marcas, x, y, 4)
                    except ValueError:
                        provas += 1
                    else:
                        raise AssertionError('prova adulterada aceita')
                    trecho(bruto, *positivo, x, y, 4)
            buf = ctypes.create_string_buffer(corpo)
            bits = ctypes.create_string_buffer((len(corpo) + 7)//8)
            msg = ctypes.create_string_buffer(512)
            assert bits_fn(FORMATO.encode(), rel.encode(), buf, len(corpo), bits, msg, 512) == 1, msg.value
            assert buf.raw[:len(corpo)] + cauda == positivo[0]
            mapa_bits = bits.raw
            assert all(v == 255 for v in mapa_bits[:len(corpo)//8])
            assert all(mapa_bits[j//8] & (1 << (j%8)) for j in range(len(corpo)//8*8, len(corpo)))
            try:
                conv.converter(bruto, 'cenario', rel)
            except ValueError:
                recusas += 1
            else:
                raise AssertionError('receita USA ampliada')
            positivos[rel] = positivo[0]
            print('CONFORME', rel, len(regioes), 'cadeias; bytes e bits iguais; USA ainda recusa', flush=True)
        rel = 'pzs4us1/01525.bin'
        bom = (a.dados/rel).read_bytes()
        p = 0x204AB0
        estragos = []
        for off, v, nome in ((0, 23, 'contagem não reconhecida'), (4, 0x70, 'início indevido para 25'),
                             (p, 0x50000011, 'CALL em vez de RET'), (p, 0x6000FFFF, 'QWC absorve outras cadeias'),
                             (p + 8, 0x6D018000, 'UNPACK V4-16 não provado'),
                             (p + 8, 0x6CFF8000, 'UNPACK além do RET'),
                             (p + 8, 0x50000000, 'DIRECT não provado')):
            ruim = bytearray(bom)
            struct.pack_into('<I', ruim, off, v)
            estragos.append((nome, ruim))
        fim_original = len(sem_cauda(bom, FORMATO)[0])
        for nome, ruim in estragos:
            for fn in (conv.fn, bits_fn):
                buf = ctypes.create_string_buffer(bytes(ruim[:fim_original]))
                mapa = ctypes.create_string_buffer(fim_original)
                msg = ctypes.create_string_buffer(512)
                assert fn(FORMATO.encode(), rel.encode(), buf, fim_original, mapa, msg, 512) == -1, (nome, msg.value)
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
            mapas = {}
            if a.mapas:
                for mapa in sorted(a.mapas.glob('grupo*/caso-*/mapa.tsv')):
                    origem = json.loads((mapa.parent/'origem.json').read_text())
                    for r in origem['alvos']:
                        mapas.setdefault(r, mapa)
            casos = [(r, (a.dados/r).read_bytes(), 0) for r in positivos]
            casos += [(f'negativos/{i:05}.bin', bytes(b), 1) for i, (_, b) in enumerate(estragos)]
            casos.append((rel, bom, 0))
            for caminho, bruto, rc in casos:
                corpo, cauda = (bruto[:fim_original], b'') if rc else sem_cauda(bruto, FORMATO)
                e = saida/'entrada'/caminho
                e.parent.mkdir(parents=True, exist_ok=True)
                e.write_bytes(corpo)
                for v in ('pc', 'ppc'):
                    cmd = (['qemu-ppc'] if v == 'ppc' else []) + [str(saida/('conv_' + v)), '--formato', FORMATO,
                            '--saida', str(saida/v), str(saida/'entrada'), caminho]
                    r = subprocess.run(cmd, capture_output=True, text=True, timeout=300)
                    assert r.returncode == rc, (v, caminho, r.returncode, r.stdout)
                    if rc == 0:
                        assert (saida/v/caminho).read_bytes() + cauda == positivos[caminho], (v, caminho)
                if rc == 0 and caminho in mapas:
                    r = subprocess.run([str(saida/'conv_pc'), '--formato', FORMATO, '--mapa', str(mapas[caminho]),
                                        str(saida/'entrada'), caminho], capture_output=True, text=True, timeout=300)
                    (saida/(caminho.replace('/', '-') + '-mapa.log')).write_text(r.stdout + r.stderr)
                    assert r.returncode == 0, (caminho, r.stdout)
                    print('MAPA CONFORME', caminho, flush=True)
                print('CONFORME PC/PPC' if rc == 0 else 'RECUSOU PC/PPC', caminho, flush=True)
        print(f'== tudo certo: {len(positivos)} cenários; {total} cadeias; {recusas} recusas; {provas} provas adulteradas; restauração', flush=True)


if __name__ == '__main__':
    main()
