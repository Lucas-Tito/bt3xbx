#!/usr/bin/env python3
"""Confere o preparo PC de BPE cujo volume B14 ocupa o último evento."""
import argparse
import ctypes
from pathlib import Path
import struct
import subprocess
import tempfile

from bt4_censo_formatos import Conversor, construir
from bt4_sonda_formatos import sem_cauda
from teste_animacao_estatica_b14 import esperado
from teste_pose_vistas_b14 import preparar_amostradores, conferir_amostras

REL = 'pzs4us2/01896.bin'
FORMATO = 'bt4_personagem_anim'


def u32(d, p, endian='<'):return struct.unpack_from(endian+'I', d, p)[0]


def literal(d):return bytes((255, 128, 254))+struct.pack('>H', len(d))+d


def banco(d):
    fluxo = literal(d)
    b = struct.pack('<6I', 1, 16, 24+len(fluxo), 0, len(d), len(fluxo))+fluxo
    return b.ljust((len(b)+2047)//2048*2048, b'\0')


def main():
    p = argparse.ArgumentParser(description=__doc__);p.add_argument('dados', type=Path);p.add_argument('--ppc', type=Path)
    a = p.parse_args();raiz = Path(__file__).resolve().parents[3];d = (a.dados/REL).read_bytes()
    recusas = provas = 0
    with tempfile.TemporaryDirectory(prefix='bt4-volume-evento-', dir=Path.home()) as tmp:
        t = a.ppc.resolve() if a.ppc else Path(tmp)/'provas';t.mkdir(parents=True, exist_ok=False)
        lib = t/'conv.so';construir(lib);conv = Conversor(lib)
        f = conv.lib.Conv_BpeAbrir;f.argtypes, f.restype = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_void_p, ctypes.c_ulong], ctypes.c_int
        def abrir(b, at, endian):
            n, pack = u32(b, at, endian), u32(b, at+4, endian);saida = ctypes.create_string_buffer(n)
            assert f(b[at+8:at+8+pack], pack, saida, n) == 1
            return saida.raw[:n]
        ini, fim = struct.unpack_from('<II', d, 261*4)
        original = abrir(d, ini, '<');assert len(original) == 4428
        le = bytearray(original);le[212:244] = original[196:228];struct.pack_into('<H', le, 148+16+10, 53)
        # Partição independente e receita normal validam ambas as vistas já separadas.
        b, m, msg = ctypes.create_string_buffer(bytes(le)), ctypes.create_string_buffer(len(le)), ctypes.create_string_buffer(512)
        assert conv.fn(b'bt4_pose', b'normalizada', b, len(le), m, msg, 512) == 1, msg.value
        normal_be = b.raw[:len(le)];assert (normal_be, m.raw[:len(le)]) == esperado(le)[:2]
        pos = conv.converter(d, FORMATO, REL)
        antigo = conv.converter(d, 'personagem_anim', REL)
        assert pos[1] == antigo[1]
        novo = abrir(pos[0], ini, '>');assert novo == le
        assert pos[0][:ini+4] == antigo[0][:ini+4] and pos[0][fim:] == antigo[0][fim:]
        assert len(pos[0]) == len(d)
        # O fluxo normalizado precisa caber na capacidade exata da entrada original.
        assert u32(pos[0], ini+4, '>') <= fim-ini-8
        corpo, cauda = sem_cauda(d, FORMATO)
        b, bits = ctypes.create_string_buffer(corpo), ctypes.create_string_buffer((len(corpo)+7)//8)
        fn = conv.lib.Conv_FormatoBits;fn.argtypes, fn.restype = conv.fn.argtypes, ctypes.c_int
        assert fn(FORMATO.encode(), REL.encode(), b, len(corpo), bits, msg, 512) == 1, msg.value
        assert b.raw[:len(corpo)]+cauda == pos[0] and all(x == 255 for x in bits.raw[:len(corpo)//8])
        # O banco com BPE literal é um segundo codificador de entrada, não usa o compressor provado.
        controle = banco(original);controle_pos = conv.converter(controle, FORMATO, 'literal')
        assert abrir(controle_pos[0], 16, '>') == le
        casos = [(REL, d, 0, pos[0]), ('literal.bin', controle, 0, controle_pos[0])]
        for k, (off, fmt, v, nome) in enumerate(((148+16+10, 'H', 48, 'outra sobreposição com evento'),
                    (6, 'H', 54, 'trilha sobre o novo volume'), (1, 'B', 255, 'eventos fora do arquivo'))):
            ruim = bytearray(original);struct.pack_into('<'+fmt, ruim, off, v);entrada = banco(ruim)
            try:conv.converter(entrada, FORMATO, nome)
            except ValueError as erro:print('RECUSOU', nome, ':', erro, flush=True)
            else:raise AssertionError('aceitou '+nome)
            recusas += 1;casos.extend(((f'negativo-{k}.bin', entrada, 1, None), (f'restaurado-{k}.bin', controle, 0, controle_pos[0])))
            assert conv.converter(d, FORMATO, REL) == pos
        for k, (off, v, nome) in enumerate(((ini, 65537, 'expansão excessiva'), (ini+4, fim-ini, 'BPE fora da entrada'),
                                            (ini+8, 0xffffffff, 'dicionário BPE inválido'))):
            ruim = bytearray(d);struct.pack_into('<I', ruim, off, v)
            try:conv.converter(ruim, FORMATO, nome)
            except ValueError as erro:print('RECUSOU', nome, ':', erro, flush=True)
            else:raise AssertionError('aceitou '+nome)
            recusas += 1;casos.extend(((f'header-{k}.bin', bytes(ruim), 1, None), (f'header-restaurado-{k}.bin', d, 0, pos[0])))
        preparar_amostradores(raiz, t)
        variantes = [('pc', ['gcc'])]
        if a.ppc:variantes.append(('ppc', ['powerpc-linux-gnu-gcc', '-static', '-fsigned-char']))
        fontes = [str(f) for f in sorted((raiz/'port/x360/conv').glob('*.c')) if f.stem != 'conv_jogo']
        for v, cc in variantes:
            subprocess.run(cc+['-std=c89', '-O2', '-Wall', '-o', str(t/('conv_'+v))]+fontes, check=True)
            subprocess.run(cc+['-std=gnu89', '-O2', '-ffp-contract=off', '-fno-strict-aliasing', '-Wno-sign-compare', '-Wall', '-Wextra', '-Werror',
                              '-I'+str(raiz/'include'), '-include', str(t/'tipos.h'), str(t/'amostradores.c'),
                              str(raiz/'port/x360/headless/amostra_animacao.c'), '-lm', '-o', str(t/('amostra_'+v))], check=True)
        for nome, bruto, rc, saida in casos:
            e = t/'entrada'/nome;e.parent.mkdir(parents=True, exist_ok=True);corpo, cauda = sem_cauda(bruto, FORMATO);e.write_bytes(corpo)
            for v, cc in variantes:
                cmd = (['qemu-ppc'] if v == 'ppc' else [])+[str(t/('conv_'+v)), '--formato', FORMATO, '--saida', str(t/v), str(t/'entrada'), nome]
                r = subprocess.run(cmd, capture_output=True, text=True, timeout=300)
                assert r.returncode == rc, (nome, v, r.stdout, r.stderr)
                if not rc:assert (t/v/nome).read_bytes()+cauda == saida
                else:assert not (t/v/nome).exists()
            print('RECUSOU ferramenta' if rc else 'CONFORME ferramenta', nome, flush=True)
        (t/'original.bin').write_bytes(original);(t/'normal-le.bin').write_bytes(novo);(t/'normal-be.bin').write_bytes(normal_be)
        def amostrar(v, nome):
            cmd = (['qemu-ppc'] if v == 'ppc' else [])+[str(t/('amostra_'+v)), '--eventos', str(t/nome)]
            r = subprocess.run(cmd, capture_output=True, text=True, check=True, timeout=300);(t/(v+'-'+nome+'.txt')).write_text(r.stdout);return r.stdout
        ref = amostrar('pc', 'original.bin');conferir_amostras(ref, amostrar('pc', 'normal-le.bin'))
        if a.ppc:conferir_amostras(ref, amostrar('ppc', 'normal-be.bin'))
        for off in (212, 212+8, 212+24):
            ruim = bytearray(novo);ruim[off] ^= 0x40;(t/'adulterado.bin').write_bytes(ruim)
            try:conferir_amostras(ref, amostrar('pc', 'adulterado.bin'))
            except ValueError:provas += 1
            else:raise AssertionError('aceitou volume adulterado')
            conferir_amostras(ref, amostrar('pc', 'normal-le.bin'))
        for off in (ini+4, ini+8):
            for tipo in ('byte', 'marca'):
                sd, sm = map(bytearray, pos);(sd if tipo == 'byte' else sm)[off] ^= 1
                try:
                    if (bytes(sd), bytes(sm)) != pos:raise ValueError('diferença da prova')
                except ValueError:provas += 1
                else:raise AssertionError('prova adulterada aceita')
        print('AMOSTRAS', sum(l.startswith('AM ') for l in ref.splitlines()), 'PASSOS_EVENTOS', sum(l.startswith('HI ') for l in ref.splitlines()), flush=True)
    print(f'== tudo certo: preparo BPE no PC; {recusas} recusas; {provas} provas adulteradas; bytes/bits; '
          'amostradores e UpdateEvents reais; eventos, volumes e cursores preservados', flush=True)


if __name__ == '__main__':main()
