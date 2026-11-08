#!/usr/bin/env python3
"""Prova o fim de pacote que compartilha a palavra 0 de um modelo B14."""
import argparse
import ctypes
from pathlib import Path
import struct
import subprocess
import tempfile

from bt4_censo_formatos import Conversor, construir
from bt4_sonda_formatos import sem_cauda

FORMATO = 'bt4_personagem_efeitos'
REL = 'pzs4us2/02156.bin'


def u32(d, p):
    return struct.unpack_from('<I', d, p)[0]


def conferir(d, saida, marcas, referencia):
    if saida != referencia[0] or marcas != referencia[1]:
        raise ValueError('diferença contra o pacote com tabelas separadas')
    pai = u32(d, 12)
    n = u32(d, pai)
    modelo = pai + u32(d, pai + 4)
    if struct.unpack_from('>I', saida, modelo)[0] != u32(d, pai + (n + 1)*4):
        raise ValueError('a contagem original foi corrigida ou trocada duas vezes')
    if marcas[modelo:modelo+4] != b'\4\x80\x80\x80':
        raise ValueError('palavra compartilhada sem largura u32')


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('dados', type=Path)
    p.add_argument('--ppc', type=Path)
    a = p.parse_args()
    raiz = Path(__file__).resolve().parents[3]
    d = (a.dados/REL).read_bytes()
    pai, fim = struct.unpack_from('<II', d, 12)
    n = u32(d, pai)
    modelo = pai + u32(d, pai+4)
    assert u32(d, pai+4) == (n+1)*4 and u32(d, modelo+4) == 0x400
    assert not any(d[-16:])
    recusas = provas = 0
    with tempfile.TemporaryDirectory(prefix='bt4-tabela-modelo-', dir=Path.home()) as tmp:
        lib = Path(tmp)/'conv.so'
        construir(lib)
        conv = Conversor(lib)
        fn = conv.lib.Conv_FormatoBits
        fn.argtypes, fn.restype = conv.fn.argtypes, ctypes.c_int
        # Controle: tabelas separadas por dezesseis bytes, só na cópia.
        # O conversor percorre o caminho regular, sem o caso compartilhado.
        separado = bytearray(d[:modelo]+bytes(16)+d[modelo:-16])
        for i in range(1, n+2):
            struct.pack_into('<I', separado, pai+4*i, u32(d, pai+4*i)+16)
        for i in range(4, u32(d, 0)+2):
            struct.pack_into('<I', separado, 4*i, u32(d, 4*i)+16)
        struct.pack_into('<I', separado, modelo+16, 252)
        sc, sm = conv.converter(separado, FORMATO, 'separado.bin')
        ref, rm = bytearray(sc[:modelo]+sc[modelo+16:]+bytes(16)), sm[:modelo]+sm[modelo+16:]+bytes([1])*16
        for i in range(1, n+2):
            struct.pack_into('>I', ref, pai+4*i, u32(d, pai+4*i))
        for i in range(4, u32(d, 0)+2):
            struct.pack_into('>I', ref, 4*i, u32(d, 4*i))
        # Os dezesseis bytes finais voltam à cauda original não lida.
        ref[-16:] = d[-16:]
        referencia = bytes(ref), bytes(rm)
        pos = conv.converter(d, FORMATO, REL)
        conferir(d, *pos, referencia)
        corpo, cauda = sem_cauda(d, FORMATO)
        b = ctypes.create_string_buffer(corpo)
        bits = ctypes.create_string_buffer((len(corpo)+7)//8)
        msg = ctypes.create_string_buffer(512)
        assert fn(FORMATO.encode(), REL.encode(), b, len(corpo), bits, msg, 512) == 1, msg.value
        assert b.raw[:len(corpo)]+cauda == pos[0]
        assert all(bits.raw[k//8] & (1 << (k%8)) for k in range(len(corpo)))
        for off in (0, pai, modelo, modelo+4, modelo+12, modelo+0x400, fim-1):
            for tipo in ('byte', 'marca'):
                sd, m = map(bytearray, pos)
                if tipo == 'byte':sd[off] ^= 1
                else:m[off] = 8
                try:conferir(d, sd, m, referencia)
                except ValueError:provas += 1
                else:raise AssertionError('aceitou prova adulterada')
                conferir(d, *pos, referencia)
        casos = [(REL, d, 0, pos[0]), ('separado.bin', bytes(separado), 0, sc)]
        estragos = []
        for off, v, nome in ((pai+4, (n+1)*4-4, 'sobreposição maior'),
                              (pai+4, (n+1)*4+4, 'tabela sem modelo'),
                              (pai+8, u32(d, pai+4)+512, 'modelo curto'),
                              (pai+(n+1)*4, len(d)+4, 'fim fora do pacote'),
                              (modelo+4, 4, 'modelo começa dentro da tabela'),
                              (modelo+253*4, u32(d, pai+8)-u32(d, pai+4)+4, 'fim de modelo fora'),
                              (modelo+12, 0x3fc, 'geometria dentro da tabela')):
            ruim = bytearray(d)
            struct.pack_into('<I', ruim, off, v)
            estragos.append((nome, bytes(ruim)))
        for k, (nome, ruim) in enumerate(estragos):
            try:conv.converter(ruim, FORMATO, nome)
            except ValueError as e:print('RECUSOU', nome, ':', e, flush=True)
            else:raise AssertionError('aceitou '+nome)
            recusas += 1
            casos.extend(((f'negativo-{k}.bin', ruim, 1, None), (f'restaurado-{k}.bin', d, 0, pos[0])))
            assert conv.converter(d, FORMATO, REL) == pos
        # A receita USA continua recusando o pacote sobreposto.
        try:conv.converter(d, 'personagem_efeitos', REL)
        except ValueError:recusas += 1
        else:raise AssertionError('aceitou variante B14 na USA')
        if a.ppc:
            saida = a.ppc.resolve()
            saida.mkdir(parents=True, exist_ok=False)
            fontes = [str(f) for f in sorted((raiz/'port/x360/conv').glob('*.c')) if f.stem != 'conv_jogo']
            for v, cc in (('pc', ['gcc']), ('ppc', ['powerpc-linux-gnu-gcc', '-static', '-fsigned-char'])):
                subprocess.run(cc+['-std=c89', '-O2', '-Wall', '-o', str(saida/('conv_'+v))]+fontes, check=True)
            for nome, bruto, rc, esperado in casos:
                arq = saida/'entrada'/nome
                arq.parent.mkdir(parents=True, exist_ok=True)
                corpo_caso, cauda_caso = sem_cauda(bruto, FORMATO)
                arq.write_bytes(corpo_caso)
                for v in ('pc', 'ppc'):
                    cmd = (['qemu-ppc'] if v == 'ppc' else [])+[str(saida/('conv_'+v)), '--formato', FORMATO,
                            '--saida', str(saida/v), str(saida/'entrada'), nome]
                    r = subprocess.run(cmd, capture_output=True, text=True, timeout=300)
                    assert r.returncode == rc, (nome, v, r.stdout, r.stderr)
                    if not rc:assert (saida/v/nome).read_bytes()+cauda_caso == esperado, (nome, v)
                print('CONFORME PC/PPC' if not rc else 'RECUSOU PC/PPC', nome, flush=True)
        print(f'== tudo certo: pacote inteiro e tabela separada; bytes e bits; {recusas} recusas; '
              f'{provas} provas adulteradas; restaurações; palavra original preservada', flush=True)


if __name__ == '__main__':
    main()
