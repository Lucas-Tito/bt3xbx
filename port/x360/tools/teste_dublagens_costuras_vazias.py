#!/usr/bin/env python3
"""Costuras vazias com TEX0 sobre o cabeçalho, pelo desenho real x86/PPC.

Com --ppc, executar pela vez. Não executa GPU ou luta. A referência antiga
usa seamOfs zero somente na cópia dos demais recursos. O leitor x86 recebe
o modelo cru intacto; o leitor PPC recebe a conversão da origem intacta.
"""
import argparse
import ctypes as C
import os
from pathlib import Path
import resource
import struct
import subprocess

from teste_menus_iso import RAIZ, exigir
from dublagens_casos import carregar


def u32(b, p):
    return struct.unpack_from('<I', b, p)[0]


def conferir_arquivo(saida, referencia):
    exigir(saida == referencia, 'recursos anteriores ou cauda mudaram')


def conferir_vazia(b, texto):
    """Constrói o DMA vazio esperado a partir dos dois u64 crus sobrepostos."""
    exigir(texto.startswith(b'costura 0 0 0 0\ndma 128\n'), 'costura ou tamanho DMA diferente')
    regs = []
    for ofs, tbp, cbp in [(16, u32(b, 88), u32(b, 92)), (24, 0x3d40, u32(b, 96))]:
        raw, = struct.unpack_from('<Q', b, ofs)
        tex = (raw & ~0x3fff) | ((raw & 0x3fff) + tbp)
        tex = (tex & 0xfff8001fffffffff) | ((((raw >> 37) & 0x3fff) + cbp) << 37)
        regs.append((tex | 0x400000000) & 0xffffffffffffffff)
    valores = []
    for reg, addr, prim in zip(regs, [6, 7], [0xc0b7, 0xc4b7]):
        valores += [(1 << 60) | 2, 14, 0, 63, reg, addr, 0x8000 | (prim << 46), 0x412]
    palavras = [w for v in valores for w in [v & 0xffffffff, v >> 32]]
    esperado = 'costura 0 0 0 0\ndma 128\n'+''.join(
        f'{i*4:04x} {v:08x}\n' for i, v in enumerate(palavras))
    exigir(texto == esperado.encode(), 'registros TEX0 ou DMA diferentes')


def main():
    casos = carregar('costuras_vazias')
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--dados-mod1', type=Path, required=True)
    ap.add_argument('--dados-usa', type=Path, default=RAIZ/'gamedata')
    ap.add_argument('--conv-anterior', type=Path, required=True)
    ap.add_argument('--trabalho', type=Path, required=True)
    ap.add_argument('--ppc', action='store_true')
    args = ap.parse_args()
    p = args.trabalho.resolve()
    exigir(not p.is_relative_to(RAIZ), 'trabalho dentro do repositório')
    p.mkdir(parents=True)
    (p/'origem/pzs3us1').mkdir(parents=True)
    (p/'referencia').mkdir()
    fontes = [str(f) for f in sorted((RAIZ/'port/x360/conv').glob('*.c'))
              if f.name not in ('conv_tool.c', 'conv_jogo.c')]
    subprocess.run(['gcc', '-std=c89', '-O2', '-Wall', '-Wextra', '-Werror', '-shared', '-fPIC',
                    '-o', str(p/'costura.so'), *fontes], check=True)
    lib = C.CDLL(str(p/'costura.so'))
    tipos = [C.c_char_p, C.c_void_p, C.c_ulong, C.c_void_p, C.c_void_p, C.c_int]
    lib.Conv_Arquivo.argtypes = tipos
    lib.Conv_FormatoBits.argtypes = [C.c_char_p, *tipos]

    def converter(b, nome, bits=False, motivo=None):
        buf = C.create_string_buffer(bytes(b), len(b))
        mapa = C.create_string_buffer((len(b)+7)//8 if bits else len(b))
        msg = C.create_string_buffer(256)
        params = [nome.encode(), buf, len(b), mapa, msg, 256]
        rc = lib.Conv_FormatoBits(b'personagem', *params) if bits else lib.Conv_Arquivo(*params)
        if motivo:
            exigir(rc == -1 and motivo in msg.value.decode(), f'recusa: {rc}, {msg.value!r}')
            print('cópia recusada: '+motivo, flush=True)
        else:
            exigir(rc == 1, f'conversor: {rc}, {msg.value!r}')
            m = mapa.raw
            exigir(all((m[i//8] >> (i%8)) & 1 for i in range(len(b))) if bits else all(m),
                   'cobertura incompleta')
        return buf.raw, mapa.raw

    alvos = [('x86', ['gcc', '-m32', '-include', str(RAIZ / 'port/x360/headless/teste_dublagens_compat.h'), str(RAIZ / 'port/x360/headless/teste_dublagens_compat.c')], [])]
    if args.ppc:
        alvos += [('ppc', ['powerpc-linux-gnu-gcc', '-include', str(RAIZ / 'port/x360/headless/teste_dublagens_compat.h'), str(RAIZ / 'port/x360/headless/teste_dublagens_compat.c'), '-static', '-fsigned-char',
                           '-DPORT_BIG_ENDIAN'], ['qemu-ppc'])]
    for alvo, cc, _ in alvos:
        cmd = [*cc, '-g', '-DM2CTX', '-DPORT', '-std=gnu89', '-O0', '-fno-strict-aliasing',
               '-ffunction-sections', '-fdata-sections', '-I', str(RAIZ/'include'),
               '-include', str(RAIZ/'port/include/port_compat.h'), '-Wl,--gc-sections',
               '-o', str(p/alvo), str(RAIZ/'port/x360/headless/teste_costura_vazia.c'),
               str(RAIZ/'src/sys/gfxm_d_c.c')]
        r = subprocess.run(cmd, capture_output=True)
        (p/f'build-{alvo}.log').write_bytes(r.stdout+r.stderr)
        r.check_returncode()

    for iso, dados, ids, caso in [('usa', args.dados_usa, [1493, 1623], {'vazia': False}),
                                  ('mod1', args.dados_mod1, casos['mod1']['ids'], casos['mod1'])]:
        for id in ids:
            nome = f'pzs3us1/{id:05d}.bin'
            b = (dados/nome).read_bytes()
            a, z = u32(b, 12), u32(b, 16)
            s = a+u32(b, a+112)
            exigir(a < s and s+16 <= z <= len(b), 'costura ausente')
            vazia = caso['vazia']
            exigir((b[s:s+16] == bytes(16)) == vazia, 'contagens diferentes')
            origem = p/'origem'/nome; origem.write_bytes(b)
            antes = subprocess.run([str(args.conv_anterior), str(p/'origem'), nome], capture_output=True)
            exigir(antes.returncode == (1 if vazia else 0), 'resultado anterior diferente')
            if vazia:
                exigir(b'modelo: byte' in antes.stdout+antes.stderr, 'motivo anterior diferente')
            normal = bytearray(b)
            if vazia:
                struct.pack_into('<I', normal, a+112, 0)
            origem.write_bytes(normal)
            subprocess.run([str(args.conv_anterior), '--saida', str(p/'referencia'), str(p/'origem'), nome],
                           check=True, stdout=subprocess.DEVNULL)
            ref = bytearray((p/'referencia'/nome).read_bytes())
            ref[a+112:a+116] = b[a+112:a+116][::-1]
            saida, mapa = converter(b, nome)
            exigir(converter(b, nome, bits=True)[0] == saida, 'mapas bytes/bits diferentes')
            conferir_arquivo(saida, ref)
            if vazia:
                exigir(mapa[s:z] == bytes([4,128,128,128])*4+bytes([1])*(z-s-16),
                       'cobertura da costura vazia diferente')
                exigir(saida[s+16:z] == b[s+16:z], 'cauda alterada')
            textos = []
            for alvo, _, prefixo in alvos:
                entrada = p/f'{iso}-{id}-{alvo}.bin'
                entrada.write_bytes(b[a:z] if alvo == 'x86' else saida[a:z])
                r = subprocess.run([*prefixo, str(p/alvo), str(entrada)], capture_output=True)
                exigir(r.returncode == 0, 'leitor real falhou')
                (p/f'{iso}-{id}-{alvo}.txt').write_bytes(r.stdout)
                textos.append(r.stdout)
                if vazia:
                    conferir_vazia(b[a:z], r.stdout)
                    entrada.write_bytes((b if alvo == 'x86' else saida)[a:s+16])
                    curto = subprocess.run([*prefixo, str(p/alvo), str(entrada)], capture_output=True)
                    exigir(curto.returncode == 0 and curto.stdout == r.stdout, 'cauda tem leitor')
                    # Mesmo com triCount zero, a primeira leitura TEX0 existe.
                    ruim = bytearray((b if alvo == 'x86' else saida)[a:z])
                    struct.pack_into('<I' if alvo == 'x86' else '>I', ruim, s-a+12, z-a-16)
                    entrada.write_bytes(ruim)
                    guarda = subprocess.run([*prefixo, str(p/alvo), str(entrada)], capture_output=True)
                    exigir(guarda.returncode in (-11, 139), 'guarda não acusou TEX0 ausente')
                    print(alvo+': guarda acusou TEX0 ausente com zero triângulos', flush=True)
                    if alvo == 'x86':
                        gdb = subprocess.run(['gdb', '-batch', '-nx', '-ex', 'set pagination off',
                                              '-ex', 'run', '-ex', 'bt', '--args', str(p/alvo), str(entrada)],
                                             capture_output=True, timeout=30,
                                             env=dict(os.environ, DEBUGINFOD_URLS=''))
                        texto = (gdb.stdout+gdb.stderr).decode()
                        (p/f'{iso}-{id}-guarda-gdb.log').write_text(texto)
                        exigir('Program received signal SIGSEGV' in texto and 'ObjSeam_Draw' in texto
                               and 'rawBase = tri->tex0Base;' in texto, 'guarda fora da leitura TEX0 real')
                    # Sem trocar os campos, alterar o TEX0 precisa mudar o DMA.
                    ruim = bytearray((b if alvo == 'x86' else saida)[a:z]); ruim[24] ^= 1
                    entrada.write_bytes(ruim)
                    mutante = subprocess.run([*prefixo, str(p/alvo), str(entrada)], capture_output=True)
                    try:
                        exigir(mutante.returncode == 0, 'leitor interrompido')
                        conferir_vazia(b[a:z], mutante.stdout)
                    except ValueError:
                        print(alvo+': comparador recusou TEX0 adulterado', flush=True)
                    else:
                        raise ValueError('comparador aceitou TEX0 adulterado')
            exigir(all(t == textos[0] for t in textos), 'DMA x86/PPC diferente')
            if vazia:
                for campo in [0, 4, 8, 12]:
                    ruim = bytearray(b); struct.pack_into('<I', ruim, s+campo, len(b)+16)
                    converter(ruim, nome, motivo='fora do modelo')
                for campo in [8, 12]:
                    ruim = bytearray(b); struct.pack_into('<I', ruim, s+campo, 16)
                    converter(ruim, nome, motivo='modelo: byte')
                for pos in [a+112, a+24, s+16, z-1]:
                    ruim = bytearray(saida); ruim[pos] ^= 1
                    try:
                        conferir_arquivo(ruim, ref)
                    except ValueError:
                        print(f'comparador integral recusou byte adulterado em {pos:x}', flush=True)
                    else:
                        raise ValueError('comparador integral aceitou cópia adulterada')
            print(f'{iso}/{id:05d}: arquivo, mapas, cauda e DMA reais conformes', flush=True)
    print('Costuras vazias: quatro arquivos, duas recusas antigas; tudo certo', flush=True)


if __name__ == '__main__':
    main()
