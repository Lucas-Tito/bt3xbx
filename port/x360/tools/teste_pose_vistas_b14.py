#!/usr/bin/env python3
"""Confere a separação das vistas de pose com os amostradores reais PC/PPC."""
import argparse
import ctypes
import math
import re
from pathlib import Path
import struct
import subprocess
import tempfile

from bt4_censo_formatos import Conversor, construir
from teste_animacao_estatica_b14 import esperado

FORMATO = 'bt4_pose_vistas'
REL = 'pzs4us2/00738.bin'


def funcao(s, nome):
    ini = re.search(r'(?m)^(?:static (?:inline )?)?(?:void|s32|u32|f32|float|int|uint32_t) '+re.escape(nome), s).start()
    abre = s.index('{', ini)
    nivel = 1
    fim = abre+1
    while nivel:
        nivel += (s[fim] == '{')-(s[fim] == '}')
        fim += 1
    return s[ini:fim]+'\n'


def preparar_amostradores(raiz, destino):
    # Corpos do jogo extraídos sem reescrever operações ou trocar a matemática.
    # O suporte de tipos só corrige o long PS2 de 64 bits, como port_compat.h.
    tipos = '#define TYPES_H\ntypedef signed char s8; typedef unsigned char u8;\n'
    tipos += 'typedef short s16; typedef unsigned short u16; typedef int s32; typedef unsigned int u32;\n'
    tipos += 'typedef long long s64; typedef unsigned long long u64; typedef float f32;\n'
    (destino/'tipos.h').write_text(tipos)
    b = (raiz/'src/battle/bobj_a.c').read_text()
    m = (raiz/'src/sys/math3d.c').read_text()
    f = (raiz/'src/sys/mathf.c').read_text()
    fonte = '#include <math.h>\n#include <stddef.h>\n#include "battle/bobj_a.h"\n'
    fonte += 'extern Vec4 D_002EC2C0; extern void Vec4_Copy(void *, void *);\n'
    fonte += '#define QUAT64(q) ((u64)(q).lo + ((u64)(q).hi << 32))\n'
    fonte += funcao(f, 'Mathf_Acos(')
    for nome in ('Quat_Dot(', 'Quat_Slerp(', 'Quat_Unpack('):
        fonte += funcao(m, nome)
    ini = b.index('void BtlObjAnim_SampleRot(')
    fim = b.index('/* Returns motion', ini)
    fonte += b[ini:fim]
    for nome in ('BtlObjAnim_UpdateEvents(', 'BtlObjAnim_TestEvent(', 'BtlObjAnim_GetEventArg(', 'BtlObjAnim_MaskToNode('):
        fonte += funcao(b, nome)
    (destino/'amostradores.c').write_text(fonte)


def conferir_amostras(origem, outra):
    a, b = origem.splitlines(), outra.splitlines()
    if len(a) != len(b):raise ValueError('quantidade diferente de amostras')
    for x, y in zip(a, b):
        u, v = x.split(), y.split()
        if u[0] != 'AM':
            if u != v:raise ValueError('cabeçalho ou evento diferente')
        elif u[:5] != v[:5] or any(not math.isfinite(float(q)) or
                not math.isclose(float(p), float(q), rel_tol=2e-6, abs_tol=2e-6) for p, q in zip(u[5:], v[5:])):
            raise ValueError('amostra ou cursor diferente')


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('dados', type=Path)
    p.add_argument('--ppc', type=Path)
    a = p.parse_args();raiz = Path(__file__).resolve().parents[3]
    d = (a.dados/REL).read_bytes()
    assert len(d) == 4096
    # Controle independente: separar as duas vistas antes da receita normal.
    le = bytearray(d);le[0xa94:0xade] = d[148:222]
    struct.pack_into('<H', le, 6, 0xa94//4)
    recusas = provas = 0
    with tempfile.TemporaryDirectory(prefix='bt4-pose-vistas-', dir=Path.home()) as tmp:
        t = a.ppc.resolve() if a.ppc else Path(tmp)/'provas';t.mkdir(parents=True, exist_ok=False)
        lib = t/'conv.so';construir(lib);conv = Conversor(lib)
        referencia = esperado(le)[:2]
        assert conv.converter(le, 'bt4_pose', REL) == referencia
        pos = conv.converter(d, FORMATO, REL)
        assert pos == referencia
        b, bits, msg = ctypes.create_string_buffer(d), ctypes.create_string_buffer((len(d)+7)//8), ctypes.create_string_buffer(512)
        fn = conv.lib.Conv_FormatoBits;fn.argtypes, fn.restype = conv.fn.argtypes, ctypes.c_int
        assert fn(FORMATO.encode(), REL.encode(), b, len(d), bits, msg, 512) == 1, msg.value
        assert b.raw[:len(d)] == pos[0] and all(v == 255 for v in bits.raw[:len(d)//8])
        for off in (6, 148, 0xa94, 0xa94+4):
            for tipo in ('byte', 'marca'):
                sd, m = map(bytearray, pos)
                (sd if tipo == 'byte' else m)[off] ^= 1
                try:
                    if (bytes(sd), bytes(m)) != referencia:raise ValueError('prova diferente')
                except ValueError:provas += 1
                else:raise AssertionError('prova adulterada aceita')
                assert conv.converter(d, FORMATO, REL) == referencia
        casos = [('positivo.bin', d, 0)]
        for k, (off, fmt, v, nome) in enumerate(((1, 'B', 0, 'sem evento compartilhado'),
                (6, 'H', 1, 'origem dentro do cabeçalho'), (150, 'H', 65535, 'trilha excessiva'),
                (8, 'H', 38, 'outra trilha nos eventos'), (4095, 'B', 1, 'cauda não nula'),
                (148, 'I', 0x70003, 'volume vivo fora do arquivo'))):
            ruim = bytearray(d);struct.pack_into('<'+fmt, ruim, off, v)
            try:conv.converter(ruim, FORMATO, nome)
            except ValueError as erro:print('RECUSOU', nome, ':', erro, flush=True)
            else:raise AssertionError('aceitou '+nome)
            recusas += 1
            casos.extend(((f'negativo-{k}.bin', bytes(ruim), 1), (f'restaurado-{k}.bin', d, 0)))
            assert conv.converter(d, FORMATO, REL) == referencia
        curto = d[:2708]
        b, marcas = ctypes.create_string_buffer(curto), ctypes.create_string_buffer(len(curto))
        assert conv.fn(FORMATO.encode(), b'cauda-ausente', b, len(curto), marcas, msg, 512) == -1
        recusas += 1
        casos.append(('cauda-ausente.bin', curto, 1))
        preparar_amostradores(raiz, t)
        variantes = [('pc', ['gcc'])]
        if a.ppc:variantes.append(('ppc', ['powerpc-linux-gnu-gcc', '-static', '-fsigned-char']))
        fontes = [str(f) for f in sorted((raiz/'port/x360/conv').glob('*.c')) if f.stem != 'conv_jogo']
        for v, cc in variantes:
            subprocess.run(cc+['-std=c89', '-O2', '-Wall', '-o', str(t/('conv_'+v))]+fontes, check=True)
            subprocess.run(cc+['-std=gnu89', '-O2', '-ffp-contract=off', '-fno-strict-aliasing', '-Wno-sign-compare', '-Wall', '-Wextra', '-Werror',
                              '-I'+str(raiz/'include'), '-include', str(t/'tipos.h'), str(t/'amostradores.c'),
                              str(raiz/'port/x360/headless/amostra_animacao.c'), '-lm', '-o', str(t/('amostra_'+v))], check=True)
        for nome, bruto, rc in casos:
            e = t/'entrada'/nome;e.parent.mkdir(exist_ok=True);e.write_bytes(bruto)
            for v, cc in variantes:
                cmd = (['qemu-ppc'] if v == 'ppc' else [])+[str(t/('conv_'+v)), '--formato', FORMATO,
                    '--saida', str(t/v), str(t/'entrada'), nome]
                r = subprocess.run(cmd, capture_output=True, text=True, timeout=300)
                assert r.returncode == rc, (nome, v, r.stdout, r.stderr)
                if not rc:assert (t/v/nome).read_bytes() == referencia[0], (nome, v)
                else:assert not (t/v/nome).exists()
            print('RECUSOU ferramenta' if rc else 'CONFORME ferramenta', nome, flush=True)
        (t/'original.bin').write_bytes(d);(t/'normal-le.bin').write_bytes(le);(t/'normal-be.bin').write_bytes(pos[0])
        def amostrar(v, nome):
            cmd = (['qemu-ppc'] if v == 'ppc' else [])+[str(t/('amostra_'+v)), str(t/nome)]
            r = subprocess.run(cmd, capture_output=True, text=True, check=True, timeout=300)
            (t/(v+'-'+nome+'.txt')).write_text(r.stdout)
            return r.stdout
        original = amostrar('pc', 'original.bin')
        conferir_amostras(original, amostrar('pc', 'normal-le.bin'))
        for v, cc in variantes:
            if v == 'ppc':conferir_amostras(original, amostrar(v, 'normal-be.bin'))
        adulterado = bytearray(le)
        struct.pack_into('<I', adulterado, 0xa98, struct.unpack_from('<I', adulterado, 0xa98)[0] ^ 0x01000000)
        (t/'amostra-adulterada-le.bin').write_bytes(adulterado)
        try:conferir_amostras(original, amostrar('pc', 'amostra-adulterada-le.bin'))
        except ValueError:provas += 1
        else:raise AssertionError('aceitou chave adulterada no leitor real')
        conferir_amostras(original, amostrar('pc', 'normal-le.bin'))
        for ruim in (original.replace('CAB ', 'ERR ', 1), original.replace('AM 0 0 0 ', 'AM 1 0 0 ', 1)):
            try:conferir_amostras(original, ruim)
            except ValueError:provas += 1
            else:raise AssertionError('comparador aceitou amostra adulterada')
            conferir_amostras(original, original)
        print('AMOSTRAS', sum(l.startswith('AM ') for l in original.splitlines()), 'eventos preservados', flush=True)
    print(f'== tudo certo: pose com duas vistas; {recusas} recusas; {provas} provas adulteradas; '
          'bytes/bits; amostradores reais; cursores e eventos preservados', flush=True)


if __name__ == '__main__':main()
