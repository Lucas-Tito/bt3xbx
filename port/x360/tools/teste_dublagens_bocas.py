#!/usr/bin/env python3
"""Bocas das falas: bytes integrais e índices pelo leitor real x86/PPC.

Com --ppc, executar pela vez do emulador. Não inicia episódios nem prova
que todas as falas sejam alcançadas pelos seus roteiros.
"""
import argparse
import ctypes as C
from pathlib import Path
import struct
import subprocess

from teste_menus_iso import RAIZ, exigir
from dublagens_casos import carregar


def esperado(b):
    n, = struct.unpack_from('<I', b)
    exigir(n == 300, 'contagem diferente')
    indices = struct.unpack_from('<301I', b, 4)
    exigir(indices[-1] == len(b), 'fim diferente')
    saida = bytearray(b)
    campos = {p: 4 for p in range(0, min(indices), 4)}
    for a in indices[:-1]:
        if a == len(b):
            continue
        exigir(1208 <= a <= len(b) - 16 and a % 4 == 0, 'início inválido')
        n, = struct.unpack_from('<H', b, a + 8)
        exigir(0 < n <= (len(b) - a - 16) // 4, 'chaves inválidas')
        campos[a + 8] = 2
        for p in range(a + 16, a + 16 + n * 4, 2):
            campos[p] = 2
    for p, largura in campos.items():
        saida[p:p + largura] = b[p:p + largura][::-1]
    return bytes(saida)


def comparar(b, convertido):
    exigir(convertido == esperado(b), 'índice, chave ou bytes sem leitor diferentes')


def main():
    casos = carregar('bocas')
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
                    '-o', str(p / 'bocas.so'), *map(str, (f for f in fontes
                    if f.name not in ('conv_tool.c', 'conv_jogo.c')))], check=True)
    lib = C.CDLL(str(p / 'bocas.so'))
    lib.Conv_Arquivo.argtypes = [C.c_char_p, C.c_void_p, C.c_ulong, C.c_void_p, C.c_void_p, C.c_int]

    nome_conv = f"pzs3us1/{casos['mod2']['negativo']:05d}.bin".encode()

    def converter(b, motivo=None):
        buf = C.create_string_buffer(b, len(b))
        marcas = C.create_string_buffer(len(b))
        msg = C.create_string_buffer(256)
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
        # btl_script.c ganhou laços com declaração no `for` (C99) com os modos de equipe do upstream
        subprocess.run([*cc, '-DM2CTX', '-std=gnu99', '-O2', '-ffunction-sections', '-fdata-sections',
                        '-I', str(RAIZ / 'include'), '-Wl,--gc-sections', '-o', str(p / alvo),
                        str(RAIZ / 'port/x360/headless/teste_bocas_luta.c'),
                        str(RAIZ / 'src/battle/btl_script.c')], check=True, capture_output=True)
    desordenados = []
    for iso, dados, faixa in [('usa', args.dados_usa, (660, 760)),
                              ('mod1', args.dados_mod1, casos['mod1']['faixa']),
                              ('mod2', args.dados_mod2, casos['mod2']['faixa'])]:
        for i in range(*faixa):
            b = (dados / f'pzs3us1/{i:05d}.bin').read_bytes()
            saida = converter(b)
            comparar(b, saida)
            ix = struct.unpack_from('<301I', b, 4)
            if list(ix) != sorted(ix):
                desordenados.append((iso, i))
            raw = p / 'cru.bin'; raw.write_bytes(b)
            conv = p / 'convertido.bin'; conv.write_bytes(saida)
            x = subprocess.run([str(p / 'x86'), str(raw)], check=True, capture_output=True).stdout
            exigir(len(x.splitlines()) == 300, 'faltaram índices na sonda')
            if args.ppc:
                y = subprocess.run(['qemu-ppc', str(p / 'ppc'), str(conv)], check=True, capture_output=True).stdout
                exigir(x == y, f'{iso}/{i}: leitor real ou chaves diferentes')
            (p / f'{iso}-{i}-leitores.txt').write_bytes(x)
        print(f'{iso}: 100 arquivos completos, 300 índices por arquivo conformes', flush=True)
    exigir(desordenados == [(s, i) for s in ('mod1', 'mod2') for i in casos[s]['desordenados']],
           'variantes reais mudaram')
    b = (args.dados_mod2 / nome_conv.decode()).read_bytes()
    saida = converter(b)
    a, = struct.unpack_from('<I', b, 4)
    for pos in (81 * 4, a + 16, a):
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
        ruim = bytearray(saida); ruim[a + 16] ^= 1; conv.write_bytes(ruim)
        y = subprocess.run(['qemu-ppc', str(p / 'ppc'), str(conv)], check=True, capture_output=True).stdout
        exigir(x != y, 'comparador dos leitores aceitou chave alterada')
        print('comparador dos leitores reais recusou chave alterada', flush=True)
    for pos, formato, valor, motivo in [
            (0, '<I', 299, 'esperado 300'),
            (81 * 4, '<I', 16, 'início fora dos dados'),
            (81 * 4, '<I', len(b) + 4, 'início fora dos dados'),
            (81 * 4, '<I', a + 1, 'desalinhado'),
            (81 * 4, '<I', a + 16, 'chaves'),
            (301 * 4, '<I', 0xffffffff, 'fim fora do arquivo'),
            (a + 8, '<H', 0xffff, 'chaves'),
            (a + 8, '<H', 0, 'sem chaves')]:
        ruim = bytearray(b); struct.pack_into(formato, ruim, pos, valor)
        converter(bytes(ruim), motivo)
    converter(b[:1207], 'tabela truncada')
    print('Bocas: 300 arquivos e leitores reais, negativos conformes; tudo certo', flush=True)


if __name__ == '__main__':
    main()
