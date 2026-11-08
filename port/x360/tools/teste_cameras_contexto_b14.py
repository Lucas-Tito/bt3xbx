#!/usr/bin/env python3
"""Confere a receita de câmeras B14 limitada pelos tipos das técnicas."""
import argparse
import ctypes
from pathlib import Path
import struct
import subprocess
import tempfile

from bt4_censo_formatos import (Conversor, construir, mascara_cameras,
                                conferir_efeitos_contextuais)
from bt4_sonda_formatos import sem_cauda
from teste_malhas_labios_b14 import trecho

REL = 'pzs4us2/02033.bin'
META = 'pzs4us2/00783.bin'
FORMATO = 'bt4_efeitos_camera2'


def u32(d, p):
    return struct.unpack_from('<I', d, p)[0]


def regioes(d):
    pessoal = u32(d, 24)
    a, b = [pessoal+u32(d, pessoal+i*4) for i in (8, 9)]
    x = a+u32(d, a+8)  # câmera 2, técnica do slot 3
    palavras = set(range(a, a+u32(d, a+4), 4))
    palavras.update(range(x+4, x+36, 4))
    pose = x+u32(d, x+24)
    palavras.update(range(pose, pose+32, 4))
    for i in range(u32(d, x+12)):
        ch = x+u32(d, x+8)+i*16
        palavras.update(range(ch, ch+16, 4))
        ini, n = x+u32(d, ch+4), u32(d, ch+8)
        palavras.update(range(ini, ini+n*32, 4))
    p = a
    out = []
    for q in sorted(palavras):
        if not p <= q < b or q+4 > b:
            raise ValueError('grafo da prova fora do pacote')
        if p < q:out.append((p, q, 1))
        out.append((q, q+4, 4))
        p = q+4
    if p < b:out.append((p, b, 1))
    return out


def conferir(d, saida, marcas):
    for a, b, w in regioes(d):trecho(d, saida, marcas, a, b, w)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('dados', type=Path)
    p.add_argument('--ppc', type=Path)
    a = p.parse_args()
    raiz = Path(__file__).resolve().parents[3]
    d, meta = (a.dados/REL).read_bytes(), (a.dados/META).read_bytes()
    recusas = provas = 0
    with tempfile.TemporaryDirectory(prefix='bt4-camera-contexto-', dir=Path.home()) as tmp:
        t = Path(tmp)
        lib = t/'conv.so'
        construir(lib)
        conv = Conversor(lib)
        assert mascara_cameras(a.dados, 2033) == 2
        assert conferir_efeitos_contextuais(a.dados, 2033, d, REL, conv) == (FORMATO, 'convertido', '')
        pos = conv.converter(d, FORMATO, REL)
        conferir(d, *pos)
        corpo, cauda = sem_cauda(d, FORMATO)
        fn = conv.lib.Conv_FormatoBits
        fn.argtypes, fn.restype = conv.fn.argtypes, ctypes.c_int
        b, m, msg = ctypes.create_string_buffer(corpo), ctypes.create_string_buffer((len(corpo)+7)//8), ctypes.create_string_buffer(512)
        assert fn(FORMATO.encode(), REL.encode(), b, len(corpo), m, msg, 512) == 1, msg.value
        assert b.raw[:len(corpo)]+cauda == pos[0]
        bits = m.raw
        assert all(bits[k//8] & (1 << (k%8)) for k in range(len(corpo)))
        reg = regioes(d)
        for ini, fim, w in (reg[0], reg[len(reg)//2], reg[-1]):
            for tipo in ('byte', 'marca'):
                sd, marcas = map(bytearray, pos)
                if tipo == 'byte':sd[ini] ^= 1
                else:marcas[ini] = 8
                try:conferir(d, sd, marcas)
                except ValueError:provas += 1
                else:raise AssertionError('aceitou prova adulterada')
                conferir(d, *pos)
        pessoal = u32(d, 24)
        pacote = pessoal+u32(d, pessoal+8*4)
        cam = pacote+u32(d, pacote+8)
        ch = cam+u32(d, cam+8)
        estragos = []
        for off, v, nome in ((cam, 0, 'assinatura da câmera viva'),
                              (cam+8, len(d), 'canais fora'),
                              (cam+12, 65, 'canais excessivos'),
                              (cam+24, len(d), 'pose fora'),
                              (ch+8, 4097, 'chaves excessivas'),
                              (ch+4, len(d), 'chaves fora'),
                              (ch, 8, 'índice de canal inválido')):
            ruim = bytearray(d);struct.pack_into('<I', ruim, off, v)
            try:conv.converter(ruim, FORMATO, nome)
            except ValueError as e:print('RECUSOU', nome, ':', e, flush=True)
            else:raise AssertionError('aceitou '+nome)
            estragos.append(bytes(ruim));recusas += 1
            assert conv.converter(d, FORMATO, REL) == pos
        # A exceção depende do conteúdo dos metadados, nunca da recusa de
        # CMAn sozinha. Uma cópia que habilita a câmera 3 volta a recusar.
        contexto = t/'contexto'
        (contexto/'pzs4us2').mkdir(parents=True)
        for off, v, nome in ((u32(meta, 8)+0x29d0+0x13a, 2, 'terceira câmera oferecida'),
                              (u32(meta, 8)+0x29d0+0x13a, 10, 'classe desconhecida'),
                              (8, len(meta), 'parâmetros fora')):
            ruim = bytearray(meta)
            if off == u32(meta, 8)+0x29d0+0x13a:ruim[off] = v
            else:struct.pack_into('<I', ruim, off, v)
            (contexto/META).write_bytes(ruim)
            assert conferir_efeitos_contextuais(contexto, 2033, d, REL, conv)[1] == 'recusado', nome
            recusas += 1
            (contexto/META).write_bytes(meta)
            assert conferir_efeitos_contextuais(contexto, 2033, d, REL, conv)[1] == 'convertido'
            print('RECUSOU contexto', nome, flush=True)
        for formato in ('bt4_personagem_efeitos', 'personagem_efeitos'):
            try:conv.converter(d, formato, REL)
            except ValueError:recusas += 1
            else:raise AssertionError('aceitou sem contexto')
        if a.ppc:
            saida = a.ppc.resolve();saida.mkdir(parents=True, exist_ok=False)
            fontes = [str(f) for f in sorted((raiz/'port/x360/conv').glob('*.c')) if f.stem != 'conv_jogo']
            for v, cc in (('pc', ['gcc']), ('ppc', ['powerpc-linux-gnu-gcc', '-static', '-fsigned-char'])):
                subprocess.run(cc+['-std=c89', '-O2', '-Wall', '-o', str(saida/('conv_'+v))]+fontes, check=True)
            casos = [('original.bin', d, 0)]
            for i, ruim in enumerate(estragos):casos.extend(((f'negativo-{i}.bin', ruim, 1), (f'restaurado-{i}.bin', d, 0)))
            for nome, bruto, rc in casos:
                entrada = saida/'entrada'/nome;entrada.parent.mkdir(exist_ok=True)
                corpo, cauda = sem_cauda(bruto, FORMATO);entrada.write_bytes(corpo)
                for v in ('pc', 'ppc'):
                    cmd = (['qemu-ppc'] if v == 'ppc' else [])+[str(saida/('conv_'+v)), '--formato', FORMATO,
                            '--saida', str(saida/v), str(saida/'entrada'), nome]
                    r = subprocess.run(cmd, capture_output=True, text=True, timeout=300)
                    assert r.returncode == rc, (nome, v, r.stdout, r.stderr)
                    if not rc:assert (saida/v/nome).read_bytes()+cauda == pos[0]
                print('RECUSOU PC/PPC' if rc else 'CONFORME PC/PPC', nome, flush=True)
        print(f'== tudo certo: grafo da câmera viva, bytes/bits; {recusas} recusas; {provas} provas adulteradas; '
              'metadados restaurados; sem remover referências', flush=True)


if __name__ == '__main__':
    main()
