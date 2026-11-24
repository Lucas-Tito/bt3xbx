#!/usr/bin/env python3
"""Confere costuras por seus deslocamentos e caudas sem leitor das dublagens.

Usa cópias em memória e descompressão independente; não executa o jogo.
"""
import argparse
import ctypes as C
from pathlib import Path
import struct
import subprocess

from teste_menus_iso import RAIZ, abrir, conferir, exigir
from dublagens_casos import carregar


def u32(b, a, ordem='<'):
    return struct.unpack_from(ordem + 'I', b, a)[0]


def costura(original, convertido):
    """O leitor segue next até last e soma seamOfs ao modelo, independentemente."""
    a = u32(original, 12)
    r = a + u32(original, a + 0x6c)
    while not struct.unpack_from('<H', original, r + 6)[0]:
        r += u32(original, r)
    fim = r + 0x40
    s = a + u32(original, a + 0x70)
    exigir(fim < s, 'amostra sem lacuna')
    exigir(convertido[fim:s] == original[fim:s], 'lacuna alterada')
    nv, nt, ov, ot = struct.unpack_from('<4I', original, s)
    exigir(struct.unpack_from('>4I', convertido, s) == (nv, nt, ov, ot), 'cabeçalho da costura diferente')
    for x in range(a + ov, a + ov + nv * 0x70, 4):
        exigir(u32(original, x) == u32(convertido, x, '>'), 'vértice da costura diferente')
    for t in range(a + ot, a + ot + nt * 0x20, 0x20):
        exigir(struct.unpack_from('<4I2Q', original, t) == struct.unpack_from('>4I2Q', convertido, t),
               'triângulo da costura diferente')
    return fim, s


def main():
    casos = carregar('lacunas')
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--dados-mod1', type=Path, required=True)
    ap.add_argument('--dados-mod2', type=Path, required=True)
    ap.add_argument('--trabalho', type=Path, required=True)
    args = ap.parse_args()
    p = args.trabalho.resolve()
    exigir(not p.is_relative_to(RAIZ), 'trabalho precisa ficar fora do repositório')
    p.mkdir(parents=True, exist_ok=True)
    fontes = sorted((RAIZ / 'port/x360/conv').glob('*.c'))
    so = p / 'lacunas.so'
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

    def converter(nome, b, formato=None, motivo=None):
        buf = C.create_string_buffer(bytes(b), len(b))
        marcas = C.create_string_buffer(len(b))
        msg = C.create_string_buffer(256)
        params = [nome.encode(), buf, len(b), marcas, msg, 256]
        rc = lib.Conv_Formato(formato.encode(), *params) if formato else lib.Conv_Arquivo(*params)
        if motivo:
            exigir(rc == -1 and motivo in msg.value.decode(), f'negativo {nome}: {rc}, {msg.value!r}')
            print(f'cópia {nome}: recusada por {motivo}', flush=True)
        else:
            exigir(rc == 1 and all(marcas.raw), f'{nome}: {rc}, {msg.value!r}')
        return buf.raw

    def arquivo(dados, i):
        return (dados / f'pzs3us1/{i:05d}.bin').read_bytes()

    def reprova(funcao, motivo):
        try:
            funcao()
        except ValueError as e:
            exigir(motivo in str(e), str(e))
            print(f'verificador: cópia reprovada por {motivo}', flush=True)
        else:
            raise ValueError('verificador aceitou cópia estragada')

    for iso, dados in (('mod1', args.dados_mod1), ('mod2', args.dados_mod2)):
        for i in casos[iso]['costuras']:
            b = arquivo(dados, i)
            convertido = converter(f'pzs3us1/{i:05d}.bin', b)
            fim, s = costura(b, convertido)
            print(f'{iso}/{i:05d}: lacuna intacta e costura conforme', flush=True)

    controle = casos['mod1']['controle_costura']
    b = arquivo(args.dados_mod1, controle)
    convertido = converter(f'pzs3us1/{controle:05d}.bin', b)
    fim, s = costura(b, convertido)
    for x, motivo in ((fim, 'lacuna alterada'), (s, 'cabeçalho da costura diferente')):
        ruim = bytearray(convertido); ruim[x] ^= 1
        reprova(lambda: costura(b, ruim), motivo)
    a = u32(b, 12)
    for x, valor, motivo in ((a + 0x70, fim - a - 16, 'início inválido'),
                            (a + 0x70, len(b), 'início inválido'),
                            (s, 0xffffffff, 'fora do modelo')):
        ruim = bytearray(b); struct.pack_into('<I', ruim, x, valor)
        converter(f'pzs3us1/{controle:05d}.bin', ruim, motivo=motivo)

    for iso, dados in (('mod1', args.dados_mod1), ('mod2', args.dados_mod2)):
        for i in casos[iso]['menus']:
            nome = f'pzs3us1/{i:05d}.bin'
            b = arquivo(dados, i)
            saida = converter(nome, b)
            n = conferir(lib, nome, b, saida, reserva=True)
            print(f'{iso}/{i:05d}: {n} conteúdos iguais por leitor independente', flush=True)
    menu = casos['mod1']['menu_controle']
    b = arquivo(args.dados_mod1, menu)
    for x, valor in ((12, 128), (8, len(b) + 4), (0, 27)):
        ruim = bytearray(b); struct.pack_into('<I', ruim, x, valor)
        converter(f'pzs3us1/{menu:05d}.bin', ruim, motivo='fora de ordem ou do arquivo')
    converter('inativo', bytes(casos['tamanho_inativo']), formato='menu_inativo', motivo='extensão desconhecida')

    # ChrGrid_Build só percorre os n registros. A cauda contém uma célula excluída da contagem.
    selecao = casos['mod2']['selecao']
    b = arquivo(args.dados_mod2, selecao)
    raw = abrir(b[u32(b, 8):], '<')
    a, z = u32(raw, 29 * 4), u32(raw, 30 * 4)
    fim = a + 16 + 36 * u32(raw, a)
    # O formato público da seleção exerce também as guardas dos ids e do tamanho da grade.
    formato = lib.Conv_FormatoSecao(f'pzs3us1/{selecao:05d}.bin'.encode(), 2).decode()
    convertido = converter('selecao', raw, formato=formato)
    exigir(raw[fim:z] == convertido[fim:z] and any(raw[fim:z]), 'cauda das células alterada')
    for x, valor, motivo in ((a, 166, 'células'), (a + 16 + 4, 8, 'formas')):
        ruim = bytearray(raw); struct.pack_into('<I', ruim, x, valor)
        converter('selecao', ruim, formato=formato, motivo=motivo)
    print('lacunas e caudas das dublagens: tudo certo', flush=True)


if __name__ == '__main__':
    main()
