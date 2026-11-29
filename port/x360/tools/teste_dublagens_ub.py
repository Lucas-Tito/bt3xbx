#!/usr/bin/env python3
"""Missão 100 e textos ampliados do Disc Fusion, sem executar o jogo."""
import argparse
import ctypes as C
from pathlib import Path
import struct
import subprocess

from teste_menus_iso import RAIZ, abrir, conferir, exigir
from dublagens_casos import carregar


def u32(b, a, ordem='<'):
    return struct.unpack_from(ordem + 'I', b, a)[0]


def comparar_textos(b, convertido):
    fim = u32(b, 52)
    inicio = u32(b, 48)
    exigir(u32(convertido, 52, '>') == fim, 'sentinela externa alterada')
    exigir(convertido[fim:] == b''.join(b[i:i + 2][::-1] for i in range(fim, len(b), 2)),
           'extensão dos textos diferente')
    n = u32(b, inicio)
    exigir(u32(b, inicio + (n + 1) * 4) <= len(b) - inicio, 'fim dos textos fora do conteúdo')


def comparar_missoes(b, convertido):
    a = u32(b, 40)
    for i in range(100):
        exigir(struct.unpack_from('<13I', b, a + i * 52) == struct.unpack_from('>13I', convertido, a + i * 52),
               'campos da missão diferentes')


def main():
    casos = carregar('ub')
    nome = f"pzs3us1/{casos['arquivo']:05d}.bin"
    m2 = casos['mod2']
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--dados-mod1', type=Path, required=True)
    ap.add_argument('--dados-mod2', type=Path, required=True)
    ap.add_argument('--trabalho', type=Path, required=True)
    args = ap.parse_args()
    p = args.trabalho.resolve()
    exigir(not p.is_relative_to(RAIZ), 'trabalho precisa ficar fora do repositório')
    p.mkdir(parents=True, exist_ok=True)
    fontes = sorted((RAIZ / 'port/x360/conv').glob('*.c'))
    subprocess.run(['gcc', '-std=c89', '-O2', '-Wall', '-Wextra', '-Werror', '-shared', '-fPIC',
                    '-o', str(p / 'ub.so'), *map(str, (f for f in fontes
                    if f.name not in ('conv_tool.c', 'conv_jogo.c')))], check=True)
    lib = C.CDLL(str(p / 'ub.so'))
    lib.Conv_FormatoDe.argtypes = [C.c_char_p]
    lib.Conv_FormatoDe.restype = C.c_char_p
    lib.Conv_FormatoSecao.argtypes = [C.c_char_p, C.c_int]
    lib.Conv_FormatoSecao.restype = C.c_char_p
    lib.Conv_Arquivo.argtypes = [C.c_char_p, C.c_void_p, C.c_ulong, C.c_void_p, C.c_void_p, C.c_int]
    lib.Conv_Formato.argtypes = [C.c_char_p, *lib.Conv_Arquivo.argtypes]

    def converter(b, formato=None, motivo=None):
        buf = C.create_string_buffer(bytes(b), len(b))
        marcas = C.create_string_buffer(len(b))
        msg = C.create_string_buffer(256)
        params = [nome.encode(), buf, len(b), marcas, msg, 256]
        rc = lib.Conv_Formato(formato, *params) if formato else lib.Conv_Arquivo(*params)
        if motivo:
            exigir(rc == -1 and motivo in msg.value.decode(), f'negativo: {rc}, {msg.value!r}')
            print(f'cópia recusada por {motivo}', flush=True)
        else:
            exigir(rc == 1 and all(marcas.raw), f'{rc}, {msg.value!r}')
        return buf.raw

    for iso, dados in (('mod1', args.dados_mod1), ('mod2', args.dados_mod2)):
        b = (dados / nome).read_bytes()
        c = converter(b)
        n = conferir(lib, nome, b, c, reserva=True)
        print(f'{iso}: pacote completo, {n} conteúdos conferidos por leitor independente', flush=True)
    b = (args.dados_mod2 / nome).read_bytes()
    s = abrir(b[u32(b, 8):], '<')
    # Usar o nome da tabela de formatos da build, em vez de duplicá-lo aqui.
    formato = lib.Conv_FormatoSecao(nome.encode(), 2)
    c = converter(s, formato)
    a, t = u32(s, 40), u32(s, 72)
    ntextos = u32(s, t)
    comparar_missoes(s, c)
    ruim = bytearray(c); ruim[a + m2['missao'] * 52 + 28] ^= 1
    try:
        comparar_missoes(s, ruim)
    except ValueError as e:
        exigir('campos da missão diferentes' in str(e), str(e))
        print('verificador recusou DP alterado na saída', flush=True)
    else:
        raise ValueError('verificador aceitou saída adulterada')
    exigir(u32(s, a + m2['missao'] * 52 + 28) == m2['dp'] and ntextos == m2['ntextos'], 'amostra sem a variante de DP')
    for dp in (ntextos - 0x156, 0xffffffff):
        ruim = bytearray(s); struct.pack_into('<I', ruim, a + m2['missao'] * 52 + 28, dp)
        converter(ruim, formato, 'sem linha de texto')

    s = abrir(b[u32(b, 24):], '<')
    formato = lib.Conv_FormatoSecao(nome.encode(), 6)
    c = converter(s, formato)
    comparar_textos(s, c)
    exigir(len(s) - u32(s, 52) == m2['extensao'] and any(s[u32(s, 52):]), 'extensão do mod2 não conferida')
    ruim = bytearray(c); ruim[u32(s, 52)] ^= 1
    try:
        comparar_textos(s, ruim)
    except ValueError as e:
        exigir('extensão dos textos diferente' in str(e), str(e))
        print('verificador recusou byte alterado na extensão dos textos', flush=True)
    else:
        raise ValueError('verificador aceitou saída adulterada')
    for pos, valor, motivo in ((52, len(s) + 4, 'fim fora do pacote'),
                                (52, u32(s, 48) - 4, 'fora de ordem ou do arquivo'),
                                (48, 4, 'fora de ordem ou do arquivo')):
        ruim = bytearray(s); struct.pack_into('<I', ruim, pos, valor)
        converter(ruim, formato, motivo)
    converter(s[:-2], formato, 'fora de ordem ou do arquivo')
    print('Missão 100 e Disc Fusion: tudo certo', flush=True)


if __name__ == '__main__':
    main()
