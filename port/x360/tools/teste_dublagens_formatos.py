#!/usr/bin/env python3
"""Tabelas MPACK compactas e variantes medidas de uma ISO de mod, com cópias estragadas.

Confere os conteúdos por um leitor BPE independente, sem executar o jogo.
As provas dinâmicas dos consumidores continuam a cargo dos roteiros x86/PPC.
"""
import argparse
import ctypes as C
from pathlib import Path
import struct
import subprocess

from teste_menus_iso import abrir, conferir, exigir, RAIZ
from dublagens_casos import carregar


def main():
    casos = carregar('formatos')['mod1']
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--dados-mod1', type=Path, required=True)
    ap.add_argument('--trabalho', type=Path, required=True)
    args = ap.parse_args()
    p = args.trabalho.resolve()
    exigir(not p.is_relative_to(RAIZ), 'trabalho precisa ficar fora do repositório')
    p.mkdir(parents=True, exist_ok=True)
    so = p / 'formatos.so'
    fontes = sorted((RAIZ / 'port/x360/conv').glob('*.c'))
    subprocess.run(['gcc', '-std=c89', '-O2', '-Wall', '-Wextra', '-Werror', '-shared', '-fPIC',
                    '-o', str(so), *map(str, (f for f in fontes if f.name not in ('conv_tool.c', 'conv_jogo.c')))],
                   check=True)
    lib = C.CDLL(str(so))
    lib.Conv_FormatoDe.argtypes = [C.c_char_p]
    lib.Conv_FormatoDe.restype = C.c_char_p
    lib.Conv_FormatoSecao.argtypes = [C.c_char_p, C.c_int]
    lib.Conv_FormatoSecao.restype = C.c_char_p
    lib.Conv_Arquivo.argtypes = [C.c_char_p, C.c_void_p, C.c_ulong, C.c_void_p, C.c_void_p, C.c_int]
    lib.Conv_Formato.argtypes = [C.c_char_p, *lib.Conv_Arquivo.argtypes]

    def converter(nome, b, formato=None):
        buf = C.create_string_buffer(bytes(b), len(b))
        marcas = C.create_string_buffer(len(b))
        msg = C.create_string_buffer(256)
        parametros = [nome.encode(), buf, len(b), marcas, msg, 256]
        r = lib.Conv_Formato(formato.encode(), *parametros) if formato else lib.Conv_Arquivo(*parametros)
        return r, buf.raw, marcas.raw, msg.value.decode()

    def positivo(nome, b, formato=None):
        r, saida, marcas, msg = converter(nome, b, formato)
        exigir(r == 1, f'{nome}: {msg}')
        exigir(all(marcas), f'{nome}: cobertura incompleta')
        return saida

    def negativo(nome, b, formato, motivo):
        r, _, _, msg = converter(nome, b, formato)
        exigir(r == -1 and motivo in msg, f'{nome}: recusa inesperada {r}: {msg}')
        print(f'cópia {nome}: recusada por {motivo}', flush=True)

    def arquivo(i):
        return (args.dados_mod1 / f'pzs3us1/{i:05d}.bin').read_bytes()

    def conteudo(i, secao):
        b = arquivo(i)
        a = struct.unpack_from('<I', b, secao * 4)[0]
        return abrir(b[a:], '<', exato=False)

    estragavel = casos['pacote_estragado']
    for i in casos['pacotes']:
        nome = f'pzs3us1/{i:05d}.bin'
        original = arquivo(i)
        saida = positivo(nome, original)
        n = conferir(lib, nome, original, saida, reserva=True)
        print(f'{nome}: {n} conteúdos iguais por leitor independente; reserva e índices preservados', flush=True)
        if i == estragavel:
            # O próprio verificador precisa acusar uma saída estragada.
            estragado = bytearray(saida)
            struct.pack_into('>I', estragado, 8, 0)
            try:
                conferir(lib, nome, original, estragado, reserva=True)
            except ValueError as e:
                exigir('tabela externa mudou' in str(e), str(e))
                print('verificador independente: saída com índice estragado reprovada', flush=True)
            else:
                raise AssertionError('verificador aceitou índice estragado')

    # Tabela compacta externa: não se pode sobrepor os índices obrigatórios.
    b = bytearray(arquivo(estragavel))
    struct.pack_into('<I', b, 4, 12)
    negativo('compacta-sobreposta', b, 'menu_pacote', 'dentro da tabela')
    b = bytearray(arquivo(estragavel))
    struct.pack_into('<I', b, 12, len(b) + 4)
    negativo('compacta-limite', b, 'menu_pacote', 'fora de ordem ou do arquivo')
    # Reserva menor que a expansão continua proibida.
    b = bytearray(arquivo(estragavel))
    a = struct.unpack_from('<I', b, 8)[0]
    struct.pack_into('<I', b, a, 1)
    negativo(f'pzs3us1/{estragavel:05d}.bin', b, None, 'BPE, cobertura ou memória inválidos')

    for i, formato in ((casos['menu_duelo'], 'menu_duelo'), (casos['menu_torneio'], 'menu_torneio')):
        # O nome do formato do Torneio vem da tabela real.
        if formato == 'menu_torneio':
            formato = lib.Conv_FormatoSecao(f'pzs3us1/{i:05d}.bin'.encode(), 1).decode()
        bruto = conteudo(i, 1)
        saida = positivo(f'{i}-s1', bruto, formato)
        exigir(struct.unpack_from('>I', saida)[0] == casos['contagem_menu'], 'contagem declarada mudou')
        for palavra in (28, 29):
            b = bytearray(bruto)
            struct.pack_into('<I', b, palavra * 4, 4 if palavra == 29 else len(b) - 4)
            negativo(f'{i}-indice-{palavra}', b, formato, 'menu de 27 seções')

    contagem = casos['contagem_cenario']
    for i in casos['cenarios']:
        b = arquivo(i)
        saida = positivo(f'pzs3us1/{i:05d}.bin', b)
        exigir(struct.unpack_from('>I', saida)[0] == contagem, 'contagem do cenário mudou')
        estragado = bytearray(b)
        struct.pack_into('<I', estragado, 0, contagem - 1)
        # Manter o fim coerente para atingir a guarda da contagem.
        struct.pack_into('<I', estragado, contagem * 4, len(b))
        negativo(f'{i}-contagem', estragado, 'cenario', 'esperado 24 ou 25')

    b = conteudo(casos['selecao'], 2)
    positivo('selecao', b, 'menu_selecao')
    a = struct.unpack_from('<I', b, 56 * 4)[0]
    n = struct.unpack_from('<I', b, a)[0]
    for indice, valor in ((0, 26), (n - 5, 32)):
        estragado = bytearray(b)
        struct.pack_into('<I', estragado, a + 16 + indice * 4, valor)
        negativo(f'musicas-{indice}', estragado, 'menu_selecao', 'acima de')
    print('formatos e negativos: tudo certo', flush=True)


if __name__ == '__main__':
    main()
