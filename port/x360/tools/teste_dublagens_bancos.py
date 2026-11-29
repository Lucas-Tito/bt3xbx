#!/usr/bin/env python3
"""Bancos completos e limites pelo Snd_SetupBank real x86/PPC.

Não toca áudio nem demonstra a alcançabilidade de todas as vozes. Com --ppc,
executar pela vez do emulador. As origens nunca são alteradas.
"""
import argparse
import ctypes as C
from pathlib import Path
import struct
import subprocess

from teste_menus_iso import RAIZ, exigir
from dublagens_casos import carregar


def esperado(b):
    n, body, hd, seq, fim = struct.unpack_from('<5I', b)
    exigir(n == 3 and body == 64 and body <= hd <= seq <= fim <= len(b), 'tabela inválida')
    vagi, = struct.unpack_from('<I', b, hd + 48)
    exigir(80 <= vagi <= seq - hd - 16, 'Vagi inválido')
    maximo, = struct.unpack_from('<I', b, hd + vagi + 12)
    exigir(maximo <= 127, 'maxNumber inválido')
    saida = bytearray(b)
    for p in [*range(0, body, 4), hd + 48, hd + vagi + 12]:
        saida[p:p + 4] = b[p:p + 4][::-1]
    return bytes(saida), fim


def comparar(b, saida):
    exigir(saida == esperado(b)[0], 'banco completo diferente')


def main():
    casos = carregar('bancos')
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--dados-mod1', type=Path, required=True)
    ap.add_argument('--dados-mod2', type=Path, required=True)
    ap.add_argument('--dados-usa', type=Path, default=RAIZ / 'gamedata')
    ap.add_argument('--trabalho', type=Path, required=True)
    ap.add_argument('--ppc', action='store_true')
    args = ap.parse_args()
    p = args.trabalho.resolve()
    exigir(not p.is_relative_to(RAIZ), 'trabalho precisa ficar fora do repositório')
    p.mkdir(parents=True)
    fontes = sorted((RAIZ / 'port/x360/conv').glob('*.c'))
    subprocess.run(['gcc', '-std=c89', '-O2', '-Wall', '-Wextra', '-Werror', '-shared', '-fPIC',
                    '-o', str(p / 'bancos.so'), *map(str, (f for f in fontes
                    if f.name not in ('conv_tool.c', 'conv_jogo.c')))], check=True)
    lib = C.CDLL(str(p / 'bancos.so'))
    lib.Conv_Arquivo.argtypes = [C.c_char_p, C.c_void_p, C.c_ulong, C.c_void_p, C.c_void_p, C.c_int]

    nome_conv = f"pzs3us1/{casos['mod2']['negativo']:05d}.bin".encode()

    def converter(b, motivo=None):
        buf = C.create_string_buffer(b, len(b))
        marcas = C.create_string_buffer(len(b)); msg = C.create_string_buffer(256)
        rc = lib.Conv_Arquivo(nome_conv, buf, len(b), marcas, msg, 256)
        if motivo:
            exigir(rc == -1 and motivo in msg.value.decode(), f'negativo: {rc}, {msg.value!r}')
            print(f'cópia recusada por {motivo}', flush=True)
        else:
            exigir(rc == 1 and all(marcas.raw), f'conversor: {rc}, {msg.value!r}')
        return buf.raw

    comandos = [('x86', ['gcc', '-m32', '-include', str(RAIZ / 'port/x360/headless/teste_dublagens_compat.h'), str(RAIZ / 'port/x360/headless/teste_dublagens_compat.c')])]
    if args.ppc:
        comandos.append(('ppc', ['powerpc-linux-gnu-gcc', '-include', str(RAIZ / 'port/x360/headless/teste_dublagens_compat.h'), str(RAIZ / 'port/x360/headless/teste_dublagens_compat.c'), '-static', '-fsigned-char', '-DPORT_BIG_ENDIAN']))
    for alvo, cc in comandos:
        subprocess.run([*cc, '-DM2CTX', '-DPORT', '-std=gnu89', '-O2', '-ffunction-sections', '-fdata-sections',
                        '-I', str(RAIZ / 'include'), '-Wl,--gc-sections', '-o', str(p / alvo),
                        str(RAIZ / 'port/x360/headless/teste_bancos_dublagens.c'),
                        str(RAIZ / 'src/sys/snd.c')], check=True)
    caudas = []
    faixas_usa = [(329, 368), (3033, 3355)]
    for iso, dados, faixas in [('usa', args.dados_usa, faixas_usa),
                               ('mod1', args.dados_mod1, casos['mod1']['faixas']),
                               ('mod2', args.dados_mod2, casos['mod2']['faixas'])]:
        for i in [j for a, z in faixas for j in range(a, z)]:
            b = (dados / f'pzs3us1/{i:05d}.bin').read_bytes()
            saida = converter(b)
            comparar(b, saida)
            _, fim = esperado(b)
            if any(b[fim:]):
                caudas.append((iso, i))
            raw = p / 'cru.bin'; raw.write_bytes(b)
            conv = p / 'convertido.bin'; conv.write_bytes(saida)
            x = subprocess.run([str(p / 'x86'), str(raw)], check=True, capture_output=True).stdout
            if args.ppc:
                y = subprocess.run(['qemu-ppc', str(p / 'ppc'), str(conv)], check=True, capture_output=True).stdout
                exigir(x == y, f'{iso}/{i}: leitor real diferente')
            (p / f'{iso}-{i}-leitor.txt').write_bytes(x)
        print(f'{iso}: 361 bancos completos e limites pelo leitor real conformes', flush=True)
    exigir(caudas == [(s, i) for s in ('mod1', 'mod2') for i in casos[s]['caudas']], 'caudas reais mudaram')
    b = (args.dados_mod2 / nome_conv.decode()).read_bytes()
    saida = converter(b); _, fim = esperado(b)
    hd, = struct.unpack_from('<I', b, 8)
    vagi, = struct.unpack_from('<I', b, hd + 48)
    for pos in (8, hd + vagi + 12, fim):
        ruim = bytearray(saida); ruim[pos] ^= 1
        try:
            comparar(b, ruim)
        except ValueError:
            print(f'comparador integral recusou cópia adulterada em {pos}', flush=True)
        else:
            raise ValueError('comparador aceitou alteração')
    if args.ppc:
        raw.write_bytes(b)
        x = subprocess.run([str(p / 'x86'), str(raw)], check=True, capture_output=True).stdout
        ruim = bytearray(saida); struct.pack_into('>I', ruim, 16, fim + 1); conv.write_bytes(ruim)
        y = subprocess.run(['qemu-ppc', str(p / 'ppc'), str(conv)], check=True, capture_output=True).stdout
        exigir(x != y, 'comparador dos leitores aceitou fim alterado')
        print('comparador dos leitores reais recusou fim alterado', flush=True)
    for pos, valor, motivo in [(0, 2, 'tabela'), (4, 60, 'amostras'),
                               (8, len(b) + 4, 'fora de ordem'), (12, hd - 4, 'fora de ordem'),
                               (16, len(b) + 1, 'fim fora'), (16, 63, 'fim fora'),
                               (hd + 48, 0xffffffff, 'Vagi'), (hd + vagi + 12, 128, 'maxNumber')]:
        ruim = bytearray(b); struct.pack_into('<I', ruim, pos, valor)
        converter(bytes(ruim), motivo)
    converter(b[:63], 'cabeçalho curto')
    print('Bancos: 1.083 arquivos completos, leitores reais e negativos; tudo certo', flush=True)


if __name__ == '__main__':
    main()
