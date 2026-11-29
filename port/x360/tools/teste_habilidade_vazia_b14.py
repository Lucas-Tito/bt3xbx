#!/usr/bin/env python3
"""Confere a palavra de parâmetro compartilhada com uma habilidade B14 sem efeito."""
import argparse
import ctypes
from pathlib import Path
import struct
import subprocess
import tempfile

from bt4_censo_formatos import Conversor, construir, conferir_efeitos_contextuais
from bt4_sonda_formatos import sem_cauda

REL = 'pzs4us2/02157.bin'
META = 'pzs4us2/00907.bin'
FORMATO = 'bt4_efeitos_habilidade2_vazia'


def u32(d, p):return struct.unpack_from('<I', d, p)[0]


def conferir(saida, marcas, referencia):
    if (bytes(saida), bytes(marcas)) != referencia:
        raise ValueError('diferença contra os pacotes separados')


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('dados', type=Path)
    p.add_argument('--ppc', type=Path)
    a = p.parse_args()
    raiz = Path(__file__).resolve().parents[3]
    d, meta = (a.dados/REL).read_bytes(), (a.dados/META).read_bytes()
    inicio, partilha, seguinte = [u32(d, i*4) for i in (1, 2, 3)]
    n = u32(d, inicio)
    assert seguinte-partilha == 16 and d[partilha:seguinte] == struct.pack('<4I', 0, 16, 0, 0)
    assert partilha-inicio-u32(d, inicio+n*4) == 0x80
    recusas = provas = 0
    with tempfile.TemporaryDirectory(prefix='bt4-habilidade-vazia-', dir=Path.home()) as tmp:
        t = Path(tmp);lib = t/'conv.so';construir(lib);conv = Conversor(lib)
        # Outra disposição válida, só na cópia: scroll[2] tem sua palavra
        # própria e o pacote sem consumidor vira uma entrada vazia do pai.
        separado = bytearray(d[:partilha]+bytes(16)+d[partilha:])
        separado.extend(bytes((-len(separado)) % 2048))
        for i in range(2, u32(d, 0)+2):struct.pack_into('<I', separado, i*4, u32(d, i*4)+16)
        struct.pack_into('<I', separado, 8, seguinte+16)
        struct.pack_into('<I', separado, inicio+(n+1)*4, partilha-inicio+4)
        sc, sm = conv.converter(separado, 'bt4_personagem_efeitos', 'controle.bin')
        ref = bytearray((sc[:partilha]+sc[partilha+16:])[:len(d)])
        rm = bytearray((sm[:partilha]+sm[partilha+16:])[:len(d)])
        for i in range(2, u32(d, 0)+2):struct.pack_into('>I', ref, i*4, u32(d, i*4))
        struct.pack_into('>I', ref, inicio+(n+1)*4, partilha-inicio)
        rm[partilha:partilha+4] = b'\4\x80\x80\x80'
        referencia = bytes(ref), bytes(rm)
        pos = conv.converter(d, FORMATO, REL)
        conferir(*pos, referencia)
        assert conferir_efeitos_contextuais(a.dados, 2157, d, REL, conv) == (FORMATO, 'convertido', '')
        corpo, cauda = sem_cauda(d, FORMATO)
        b, bits, msg = ctypes.create_string_buffer(corpo), ctypes.create_string_buffer((len(corpo)+7)//8), ctypes.create_string_buffer(512)
        fn = conv.lib.Conv_FormatoBits;fn.argtypes, fn.restype = conv.fn.argtypes, ctypes.c_int
        assert fn(FORMATO.encode(), REL.encode(), b, len(corpo), bits, msg, 512) == 1, msg.value
        assert b.raw[:len(corpo)]+cauda == pos[0]
        m = bits.raw
        assert all(m[k//8] & (1 << (k%8)) for k in range(len(corpo)))
        for off in (inicio+(n+1)*4, partilha-4, partilha):
            for tipo in ('byte', 'marca'):
                sd, marcas = map(bytearray, pos)
                if tipo == 'byte':sd[off] ^= 1
                else:marcas[off] = 8
                try:conferir(sd, marcas, referencia)
                except ValueError:provas += 1
                else:raise AssertionError('aceitou prova adulterada')
                conferir(*pos, referencia)
        casos = [(REL, d, 0, pos[0]), ('controle.bin', bytes(separado), 0, sc)]
        for k, (off, v, nome) in enumerate(((partilha, 1, 'cabeçalho não nulo'),
                                            (partilha+4, 20, 'limite do pacote nulo'),
                                            (partilha+8, 1, 'reserva não nula'),
                                            (inicio+n*4, u32(d, inicio+n*4)+4, 'faltam oito bytes'),
                                            (inicio+(n+1)*4, partilha-inicio-4, 'fim anterior ao compartilhamento'),
                                            (inicio, 0, 'contagem vazia'))):
            ruim = bytearray(d);struct.pack_into('<I', ruim, off, v)
            try:conv.converter(ruim, FORMATO, nome)
            except ValueError as erro:print('RECUSOU', nome, ':', erro, flush=True)
            else:raise AssertionError('aceitou '+nome)
            recusas += 1
            casos.extend(((f'negativo-{k}.bin', bytes(ruim), 1, None), (f'restaurado-{k}.bin', d, 0, pos[0])))
            assert conv.converter(d, FORMATO, REL) == pos
        contexto = t/'contexto';(contexto/'pzs4us2').mkdir(parents=True)
        ruim = bytearray(meta);ruim[u32(meta, 8)+0x2c50+0x61] = 0
        (contexto/META).write_bytes(ruim)
        assert conferir_efeitos_contextuais(contexto, 2157, d, REL, conv)[1] == 'recusado'
        recusas += 1
        (contexto/META).write_bytes(meta)
        assert conferir_efeitos_contextuais(contexto, 2157, d, REL, conv)[1] == 'convertido'
        for fmt in ('bt4_personagem_efeitos', 'personagem_efeitos'):
            try:conv.converter(d, fmt, REL)
            except ValueError:recusas += 1
            else:raise AssertionError('aceitou sem o contexto')
        if a.ppc:
            saida = a.ppc.resolve();saida.mkdir(parents=True, exist_ok=False)
            fontes = [str(f) for f in sorted((raiz/'port/x360/conv').glob('*.c')) if f.stem != 'conv_jogo']
            for v, cc in (('pc', ['gcc']), ('ppc', ['powerpc-linux-gnu-gcc', '-static', '-fsigned-char'])):
                subprocess.run(cc+['-std=c89', '-O2', '-Wall', '-o', str(saida/('conv_'+v))]+fontes, check=True)
            for nome, bruto, rc, esperado in casos:
                entrada = saida/'entrada'/nome;entrada.parent.mkdir(parents=True, exist_ok=True)
                corpo, cauda = sem_cauda(bruto, FORMATO);entrada.write_bytes(corpo)
                for v in ('pc', 'ppc'):
                    cmd = (['qemu-ppc'] if v == 'ppc' else [])+[str(saida/('conv_'+v)), '--formato',
                        'bt4_personagem_efeitos' if nome == 'controle.bin' else FORMATO, '--saida', str(saida/v), str(saida/'entrada'), nome]
                    r = subprocess.run(cmd, capture_output=True, text=True, timeout=300)
                    assert r.returncode == rc, (nome, v, r.stdout, r.stderr)
                    if not rc:assert (saida/v/nome).read_bytes()+cauda == esperado, (nome, v)
                    else:assert not (saida/v/nome).exists()
                print('RECUSOU PC/PPC' if rc else 'CONFORME PC/PPC', nome, flush=True)
    print(f'== tudo certo: palavra compartilhada e controle separado; {recusas} recusas; '
          f'{provas} provas adulteradas; bytes/bits; restaurações sem mudar offsets', flush=True)


if __name__ == '__main__':
    main()
