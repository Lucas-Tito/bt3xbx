#!/usr/bin/env python3
"""Compara a antecipação de offsets ao reparo nativo real, sem jogo nem imagem parcial."""
import argparse
import ctypes
from pathlib import Path
import struct
import subprocess
import tempfile

from bt4_censo_formatos import Conversor, construir
from bt4_sonda_formatos import sem_cauda
from tag_cxx03 import preparar

CASOS = (1545, 1580, 1644, 1679)
FORMATO = 'bt4_cenario_rebase'


def u32(d, p):
    return struct.unpack_from('<I', d, p)[0]


def conferir(saida, marcas, referencia):
    if (bytes(saida), bytes(marcas)) != referencia:
        raise ValueError('bytes ou marcas diferentes do reparo nativo real')


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('dados', type=Path)
    p.add_argument('--ppc', type=Path)
    p.add_argument('--grupo', type=int, default=0)
    p.add_argument('--grupos', type=int, default=1)
    a = p.parse_args()
    if not 0 <= a.grupo < a.grupos:p.error('grupo fora do intervalo')
    raiz = Path(__file__).resolve().parents[3]
    recusas = provas = 0
    with tempfile.TemporaryDirectory(prefix='bt4-cenario-rebase-', dir=Path.home()) as tmp:
        t = a.ppc.resolve() if a.ppc else Path(tmp)/'provas'
        t.mkdir(parents=True, exist_ok=False)
        lib = t/'conv.so';construir(lib);conv = Conversor(lib)
        cpp = t/'nativo.cpp'
        cpp.write_text('#define TAG_STAGE_SCALE_TOOL\n#define main teste_escala_original\n'+preparar())
        variantes = [('pc', ['gcc'], ['g++'])]
        if a.ppc:variantes.append(('ppc', ['powerpc-linux-gnu-gcc', '-static'], ['powerpc-linux-gnu-g++', '-static']))
        fontes = [str(f) for f in sorted((raiz/'port/x360/conv').glob('*.c')) if f.stem != 'conv_jogo']
        for v, cc, cxx in variantes:
            subprocess.run(cc+['-std=c89', '-O2', '-Wall', '-o', str(t/('conv_'+v))]+fontes, check=True)
            obj = t/('ponte_'+v+'.o')
            subprocess.run(cc+['-std=c89', '-O2', '-Wall', '-Wextra', '-Werror', '-Wdeclaration-after-statement',
                               '-c', str(raiz/'port/x360/headless/reparo_cenario.c'), '-o', str(obj)], check=True)
            subprocess.run(cxx+['-std=c++03', '-O2', str(cpp), str(obj), '-o', str(t/('nativo_'+v))], check=True)
        for ind in CASOS[a.grupo::a.grupos]:
            rel = f'pzs4us1/{ind:05}.bin';d = (a.dados/rel).read_bytes()
            origem, normal = t/f'{ind}-original.bin', t/f'{ind}-nativo-le.bin'
            origem.write_bytes(d)
            subprocess.run([str(t/'nativo_pc'), str(origem), str(normal)], check=True)
            le = normal.read_bytes()
            mudancas = [i for i in range(0, len(d), 4) if d[i:i+4] != le[i:i+4]]
            assert len(mudancas) == 3 and mudancas == list(range(mudancas[0], mudancas[0]+12, 4))
            referencia = conv.converter(le, 'bt4_cenario', rel)
            pos = conv.converter(d, FORMATO, rel)
            conferir(*pos, referencia)
            corpo, cauda = sem_cauda(d, FORMATO)
            b, bits, msg = ctypes.create_string_buffer(corpo), ctypes.create_string_buffer((len(corpo)+7)//8), ctypes.create_string_buffer(512)
            fn = conv.lib.Conv_FormatoBits;fn.argtypes, fn.restype = conv.fn.argtypes, ctypes.c_int
            assert fn(FORMATO.encode(), rel.encode(), b, len(corpo), bits, msg, 512) == 1, msg.value
            assert b.raw[:len(corpo)]+cauda == pos[0]
            mapa = bits.raw
            assert all(mapa[k//8] & (1 << (k%8)) for k in range(len(corpo)))
            casos = [(f'{ind}-positivo.bin', d, 0)]
            if ind == CASOS[0]:
                cabecalho = mudancas[0]-12
                base = u32(d, 4)
                novo_pp, novo_pn = base+u32(le, cabecalho+16)*4, base+u32(le, cabecalho+12)*4
                novo_vp = base+u32(le, cabecalho+20)*4
                vertice = novo_vp+u32(le, novo_pp+4)*16
                estragos = ((vertice, 0x7fc00000, 'coordenada nova não finita'),
                            (cabecalho+20, 0xffffffff, 'offset com estouro PPC'),
                            (novo_pp+4, 0xffffffff, 'índice da geometria nova'),
                            (novo_pn+28, 0xfffffffe, 'nó da geometria nova'),
                            (novo_pn, 0x7fc00000, 'caixa nova inconsistente'),
                            (base+56, 0xffffffff, 'zonas excessivas'),
                            (base+60, 0xffffffff, 'zonas fora'))
                for k, (off, v, nome) in enumerate(estragos):
                    ruim = bytearray(d);struct.pack_into('<I', ruim, off, v)
                    try:conv.converter(ruim, FORMATO, nome)
                    except ValueError as erro:print('RECUSOU', nome, ':', erro, flush=True)
                    else:raise AssertionError('aceitou '+nome)
                    recusas += 1
                    assert conv.converter(d, FORMATO, rel) == pos
                    casos.extend(((f'negativo-{k}.bin', bytes(ruim), 1), (f'restaurado-{k}.bin', d, 0)))
                for off in mudancas:
                    for tipo in ('byte', 'marca'):
                        sd, m = map(bytearray, pos)
                        if tipo == 'byte':sd[off] ^= 1
                        else:m[off] = 8
                        try:conferir(sd, m, referencia)
                        except ValueError:provas += 1
                        else:raise AssertionError('prova adulterada aceita')
                        conferir(*pos, referencia)
            if ind == CASOS[0]:
                casos.append(('cabecalho-curto.bin', d[:11], 1))
                recusas += 1
            for nome, bruto, rc in casos:
                entrada = t/'entrada'/nome;entrada.parent.mkdir(exist_ok=True)
                corpo, cauda = sem_cauda(bruto, FORMATO) if len(bruto) % 2048 == 0 else (bruto, b'')
                entrada.write_bytes(corpo)
                for v, cc, cxx in variantes:
                    prefixo = ['qemu-ppc'] if v == 'ppc' else []
                    cmd = prefixo+[str(t/('conv_'+v)), '--formato', FORMATO, '--saida', str(t/v), str(t/'entrada'), nome]
                    r = subprocess.run(cmd, capture_output=True, text=True, timeout=300)
                    assert r.returncode == rc, (nome, v, r.stdout, r.stderr)
                    if not rc:assert (t/v/nome).read_bytes()+cauda == pos[0], (nome, v)
                    else:assert not (t/v/nome).exists(), (nome, v, 'publicou a recusa')
                print('RECUSOU ferramenta' if rc else 'CONFORME ferramenta', nome, flush=True)
            # Em cada arquitetura o reparo real vê o grafo já normalizado
            # e não escreve byte algum. Nada de emular só o teste de uma flag.
            for v, cc, cxx in variantes:
                arq = t/f'{ind}-{v}-nativo-entrada.bin'
                arq.write_bytes(le if v == 'pc' else pos[0])
                fim = t/f'{ind}-{v}-nativo-saida.bin'
                cmd = (['qemu-ppc'] if v == 'ppc' else [])+[str(t/('nativo_'+v)), str(arq), str(fim)]
                subprocess.run(cmd, check=True, timeout=300)
                assert fim.read_bytes() == arq.read_bytes(), (ind, v, 'reparo nativo escreveu novamente')
            print('CONFORME', rel, 'três offsets iguais ao nativo; reparo idempotente',
                  '/'.join(v.upper() for v, _, _ in variantes), '; bytes e bits', flush=True)
    print(f'== tudo certo: {len(CASOS[a.grupo::a.grupos])} cenários; {recusas} recusas; '
          f'{provas} provas adulteradas; restaurações; parser nativo real', flush=True)


if __name__ == '__main__':
    main()
