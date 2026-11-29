#!/usr/bin/env python3
"""Confere trilhas constantes e volumes efetivamente lidos nos eventos B14."""
import argparse
import ctypes
from pathlib import Path
import struct
import subprocess
import tempfile

from bt4_censo_formatos import Conversor, construir

CASOS = ((1958, 323), (1828, 323), (1828, 331), (1828, 386), (1889, 327), (1889, 328),
         (1860, 320), (1872, 320), (1963, 354), (1889, 322))
FORMATO = 'bt4_pose'


def u16(d, p):
    return struct.unpack_from('<H', d, p)[0]


def u32(d, p):
    return struct.unpack_from('<I', d, p)[0]


def esperado(d):
    """Partição dos campos lidos por SampleRot/SamplePosRot e UpdateEvents."""
    saida, marcas = bytearray(d), bytearray([1]) * len(d)
    ocupados = set()

    def campo(p, n, w):
        for q in range(p, p + n * w, w):
            if q + w > len(d) or any(k in ocupados for k in range(q, q + w)):
                raise ValueError('campo da prova fora ou sobreposto')
            ocupados.update(range(q, q + w))
            saida[q:q + w] = d[q:q + w][::-1]
            marcas[q:q + w] = bytes([w]) + bytes([128]) * (w - 1)

    campo(2, 73, 2)
    volumes = set()
    aberturas, fechamentos, ultimo = 0, 0, 0
    for i in range(d[1]):
        p = 148 + i * 16
        campo(p, 2, 4)
        campo(p + 8, 2, 2)
        campo(p + 12, 1, 4)
        attr = u32(d, p)
        if attr & 1:
            aberturas += 1
            ultimo = p
        if attr & 2:
            fechamentos += 1
            if aberturas and aberturas == fechamentos:
                volumes.add(u16(d, ultimo + 10) * 4)
    for p in volumes:
        campo(p, 8, 4)
    trilhas = {u16(d, 6 + 2 * i) * 4 for i in range(71)} - {0}
    constantes = 0
    for p in sorted(trilhas):
        flags, n = u16(d, p), u16(d, p + 2)
        campo(p, 2, 2)
        if flags & 1:
            campo(p + 4, n * 2, 4)
            if n > 1:
                campo(p + 4 + n * 8, n, 2)
            else:
                constantes += 1
        else:
            campo(p + 4, n * 6, 4)
    return bytes(saida), bytes(marcas), constantes


def conferir(d, saida, marcas):
    e, m, n = esperado(d)
    if saida != e or marcas != m:
        raise ValueError('bytes ou larguras diferentes dos campos do leitor')
    return n


def sintetico(n):
    d = bytearray(148 + n * 12)
    d[0] = 97
    struct.pack_into('<H', d, 2, 94)
    for i in range(n):
        p = 148 + i * 12
        struct.pack_into('<H', d, 6 + i * 2, p // 4)
        struct.pack_into('<HHII', d, p, 1, 1, 0xfff7ffff, 0x37ffff7f)
    return bytes(d)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('dados', type=Path)
    p.add_argument('--ppc', type=Path)
    p.add_argument('--grupo', type=int, default=0)
    p.add_argument('--grupos', type=int, default=1)
    a = p.parse_args()
    if not 0 <= a.grupo < a.grupos:
        p.error('grupo fora do intervalo')
    raiz = Path(__file__).resolve().parents[3]
    recusas = provas = constantes = 0
    with tempfile.TemporaryDirectory(prefix='bt4-animacao-estatica-', dir=Path.home()) as tmp:
        lib = Path(tmp) / 'conv.so'
        construir(lib)
        conv = Conversor(lib)
        fn = conv.lib.Conv_FormatoBits
        fn.argtypes, fn.restype = conv.fn.argtypes, ctypes.c_int
        abrir = conv.lib.Conv_BpeAbrir
        abrir.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_void_p, ctypes.c_ulong]
        abrir.restype = ctypes.c_int

        def converter(d, bits=False):
            b = ctypes.create_string_buffer(d)
            marcas = ctypes.create_string_buffer((len(d) + 7) // 8 if bits else len(d))
            msg = ctypes.create_string_buffer(512)
            rc = (fn if bits else conv.fn)(FORMATO.encode(), b'animacao', b, len(d), marcas, msg, 512)
            if rc != 1:
                raise ValueError(msg.value.decode(errors='replace'))
            return b.raw[:len(d)], marcas.raw[:len(d)]

        isolado = bytearray(sintetico(1))
        isolado[148:148] = bytes(16)
        isolado[1] = 1
        struct.pack_into('<H', isolado, 6, 41)
        struct.pack_into('<IIHHI', isolado, 148, 1, 0, 10, 0xffff, 7)
        entradas = [('constante.bin', sintetico(1)), ('adjacentes.bin', sintetico(2)),
                    ('volume-nao-lido.bin', bytes(isolado))]
        for banco, entrada in CASOS:
            rel = f'pzs4us2/{banco:05}.bin'
            b = (a.dados / rel).read_bytes()
            ini, fim = struct.unpack_from('<II', b, entrada * 4)
            bruto, pack = struct.unpack_from('<II', b, ini)
            assert ini + 8 + pack <= fim <= len(b)
            out = ctypes.create_string_buffer(bruto)
            assert abrir(b[ini + 8:ini + 8 + pack], pack, out, bruto) == 1
            entradas.append((f'{banco:05}-{entrada:03}.bin', out.raw[:bruto]))
        casos = []
        for nome, d in entradas[a.grupo::a.grupos]:
            pos = converter(d)
            constantes += conferir(d, *pos)
            dados_bits, bits = converter(d, True)
            assert dados_bits == pos[0]
            assert all(bits[k // 8] & (1 << (k % 8)) for k in range(len(d)))
            for off in (2, 6, 148, 150, 152, 156, len(d) - 1):
                for tipo in ('byte', 'marca'):
                    saida, marcas = map(bytearray, pos)
                    if tipo == 'byte':
                        saida[off] ^= 1
                    else:
                        marcas[off] = 8
                    try:
                        conferir(d, saida, marcas)
                    except ValueError:
                        provas += 1
                    else:
                        raise AssertionError('aceitou prova adulterada')
                    conferir(d, *pos)
            casos.append((nome, d, 0, pos[0]))
            print('CONFORME', nome, '; campos, bits e complemento', flush=True)
        if a.grupo == 0:
            bom = sintetico(1)
            estragos = [('quaternion truncado', bom[:-1])]
            for off, val, nome in ((150, 2, 'duas chaves sem quadros'), (150, 0, 'trilha sem chaves'),
                                   (6, 40, 'trilha fora do arquivo'), (8, 38, 'trilhas sobrepostas')):
                ruim = bytearray(bom)
                struct.pack_into('<H', ruim, off, val)
                estragos.append((nome, bytes(ruim)))
            for volume, nome in ((0xffff, 'volume vivo fora'), (37, 'volume vivo sobre o evento')):
                ruim = bytearray(isolado)
                struct.pack_into('<I', ruim, 148, 3)
                struct.pack_into('<H', ruim, 158, volume)
                estragos.append((nome, bytes(ruim)))
            for k, (nome, ruim) in enumerate(estragos):
                for bits in (False, True):
                    try:
                        converter(ruim, bits)
                    except ValueError as erro:
                        print('RECUSOU', nome, 'bits' if bits else 'bytes', ':', erro, flush=True)
                    else:
                        raise AssertionError('aceitou ' + nome)
                recusas += 1
                casos.extend(((f'negativo-{k}.bin', ruim, 1, None),
                              (f'restaurado-{k}.bin', bom, 0, converter(bom)[0])))
                conferir(bom, *converter(bom))
        if a.ppc:
            saida = a.ppc.resolve()
            saida.mkdir(parents=True, exist_ok=False)
            fontes = [str(f) for f in sorted((raiz / 'port/x360/conv').glob('*.c')) if f.stem != 'conv_jogo']
            for v, cc in (('pc', ['gcc']), ('ppc', ['powerpc-linux-gnu-gcc', '-static', '-fsigned-char'])):
                subprocess.run(cc + ['-std=c89', '-O2', '-Wall', '-o', str(saida / ('conv_' + v))] + fontes,
                               check=True)
                ponte = [f for f in fontes if not f.endswith('/conv_tool.c')]
                ponte.extend((str(raiz / 'port/x360/conv/conv_jogo.c'),
                              str(raiz / 'port/x360/headless/animacao_b14.c')))
                subprocess.run(cc + ['-std=c89', '-O2', '-Wall', '-ffunction-sections', '-fdata-sections',
                                    '-Wl,--gc-sections', '-Wl,--wrap=abort',
                                    '-o', str(saida / ('ponte_' + v))] + ponte, check=True)
            for nome, d, rc, esperado_dados in casos:
                arq = saida / 'entrada' / nome
                arq.parent.mkdir(exist_ok=True)
                arq.write_bytes(d)
                for v in ('pc', 'ppc'):
                    cmd = (['qemu-ppc'] if v == 'ppc' else []) + [str(saida / ('conv_' + v)), '--formato', FORMATO,
                           '--saida', str(saida / v), str(saida / 'entrada'), nome]
                    r = subprocess.run(cmd, capture_output=True, text=True, timeout=300)
                    assert r.returncode == rc, (nome, v, r.returncode, r.stdout, r.stderr)
                    if not rc:
                        assert (saida / v / nome).read_bytes() == esperado_dados, (nome, v)
                    destino = saida / ('ponte-' + v + '-' + nome)
                    cmd = (['qemu-ppc'] if v == 'ppc' else []) + [str(saida / ('ponte_' + v)), '1',
                           str(arq), str(destino)]
                    r = subprocess.run(cmd, capture_output=True, text=True, timeout=300)
                    assert r.returncode == (37 if rc else 0), (nome, v, r.returncode, r.stderr)
                    if not rc:
                        assert destino.read_bytes() == esperado_dados, (nome, v, 'ponte B14')
                    else:
                        assert not destino.exists(), (nome, v, 'publicou após recusa')
                print('CONFORME PC/PPC' if not rc else 'RECUSOU PC/PPC', nome, flush=True)
            if a.grupo == 0:
                arq = saida / 'entrada/usa.bin'
                d = sintetico(1) + b'\0\0'
                arq.write_bytes(d)
                b = ctypes.create_string_buffer(d)
                m, msg = ctypes.create_string_buffer(len(d)), ctypes.create_string_buffer(512)
                assert conv.fn(b'animacao', b'USA', b, len(d), m, msg, 512) == 1, msg.value
                for v in ('pc', 'ppc'):
                    destino = saida / ('usa-' + v + '.bin')
                    prefixo = (['qemu-ppc'] if v == 'ppc' else []) + [str(saida / ('ponte_' + v)), '0']
                    r = subprocess.run(prefixo + [str(arq), str(destino)], capture_output=True, text=True)
                    assert r.returncode == 0 and destino.read_bytes() == b.raw[:len(d)], (v, r.stderr)
                    arq.write_bytes(sintetico(1))
                    r = subprocess.run(prefixo + [str(arq), str(saida / ('usa-recusado-' + v))],
                                       capture_output=True, text=True)
                    assert r.returncode == 37, (v, r.stderr)
                    arq.write_bytes(d)
                print('CONFORME PC/PPC ponte do perfil USA; conserva exigência dos quadros', flush=True)
        print(f'== tudo certo: {len(entradas[a.grupo::a.grupos])} animações, {constantes} trilhas constantes, '
              f'{recusas} recusas e {provas} provas adulteradas; restauração', flush=True)


if __name__ == '__main__':
    main()
