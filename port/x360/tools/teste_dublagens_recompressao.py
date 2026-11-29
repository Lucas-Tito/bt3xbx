#!/usr/bin/env python3
"""Confere os BPE de mod que exigem novas tentativas de compressão.

Compara a expansão inteira pelo leitor independente, preserva reserva, tamanho
e cauda não escrita, e exige que as cópias adulteradas sejam recusadas.
"""
import argparse
import ctypes as C
from pathlib import Path
import struct
import subprocess

from teste_menus_iso import RAIZ, conferir, exigir
from dublagens_casos import carregar


def comparar(lib, nome, original, saida):
    conferir(lib, nome, original, saida)
    pack, = struct.unpack_from('>I', saida, 4)
    exigir(saida[8 + pack:] == original[8 + pack:], 'cauda não escrita diferente')


def main():
    casos = carregar('recompressao')
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--dados-mod2', type=Path, required=True)
    ap.add_argument('--trabalho', type=Path, required=True)
    args = ap.parse_args()
    p = args.trabalho.resolve()
    exigir(not p.is_relative_to(RAIZ), 'trabalho precisa ficar fora do repositório')
    p.mkdir(parents=True)
    fontes = sorted((RAIZ / 'port/x360/conv').glob('*.c'))
    fontes = [f for f in fontes if f.name not in ('conv_tool.c', 'conv_jogo.c')]
    so = p / 'menus.so'
    subprocess.run(['gcc', '-std=c89', '-O2', '-Wall', '-Wextra', '-Werror', '-shared', '-fPIC',
                    '-o', str(so), *map(str, fontes)], check=True)
    lib = C.CDLL(str(so))
    lib.Conv_FormatoDe.argtypes = [C.c_char_p]
    lib.Conv_FormatoDe.restype = C.c_char_p
    lib.Conv_FormatoSecao.argtypes = [C.c_char_p, C.c_int]
    lib.Conv_FormatoSecao.restype = C.c_char_p
    lib.Conv_Arquivo.argtypes = [C.c_char_p, C.c_void_p, C.c_ulong, C.c_void_p, C.c_void_p, C.c_int]
    lib.Conv_Formato.argtypes = [C.c_char_p, *lib.Conv_Arquivo.argtypes]

    def converter(nome, b, motivo=None):
        buf = C.create_string_buffer(b, len(b))
        marcas = C.create_string_buffer(len(b)); msg = C.create_string_buffer(256)
        rc = lib.Conv_Arquivo(nome.encode(), buf, len(b), marcas, msg, 256)
        if motivo:
            exigir(rc == -1 and motivo in msg.value.decode(), f'negativo: {rc}, {msg.value!r}')
            print(f'cópia recusada por {motivo}', flush=True)
        else:
            exigir(rc == 1 and all(marcas.raw), f'{nome}: {rc}, {msg.value!r}')
        return buf.raw

    for i in casos['mod2']['ids']:
        nome = f'pzs3us1/{i:05d}.bin'
        b = (args.dados_mod2 / nome).read_bytes()
        saida = converter(nome, b)
        comparar(lib, nome, b, saida)
        (p / f'{i:05d}.bin').write_bytes(saida)
        print(f'{nome}: expansão inteira, reserva, tamanho e cauda conformes', flush=True)
        # Reserva, fluxo comprimido e cauda conservada fazem parte da prova.
        for pos in (0, 8, len(saida) - 1):
            ruim = bytearray(saida); ruim[pos] ^= 1
            try:
                comparar(lib, nome, b, ruim)
            except (ValueError, IndexError, struct.error):
                print(f'comparador recusou cópia adulterada em {pos}', flush=True)
            else:
                raise ValueError('comparador aceitou alteração')
        ruim = bytearray(b); struct.pack_into('<I', ruim, 4, len(b))
        converter(nome, bytes(ruim), 'BPE')
    print('Recompressão das dublagens: cinco arquivos completos e negativos; tudo certo', flush=True)


if __name__ == '__main__':
    main()
