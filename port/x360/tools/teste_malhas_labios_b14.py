#!/usr/bin/env python3
"""Confere limites e regiões vivas das malhas e dos lábios B14 em cópias."""
import argparse
import ctypes
from pathlib import Path
import struct
import tempfile

from bt4_censo_formatos import Conversor, construir
from bt4_sonda_formatos import sem_cauda


MODELOS = (2308, 2332, 2338, 2541, 2548, 2794, 2800, 2811, 2828, 2832,
           3028, 3033, 3102, 3103, 3107, 3108, 3170, 3601, 3644, 3645,
           3646, 3647, 3648, 3649, 3650, 3651, 3656, 3657, 3658, 3659)
LABIOS = (1541, 1542, 1543, 1559, 1569, 1712)


def trecho(bruto, convertido, marcas, a, b, largura):
    """Exige bytes exatos e larguras, inclusive nas regiões não lidas."""
    if not 0 <= a < b <= len(bruto) or (b - a) % largura:
        raise ValueError('intervalo de prova inválido')
    esperado = b''.join(bruto[i:i + largura][::-1] for i in range(a, b, largura))
    marca = bytes((largura,)) + bytes((128,)) * (largura - 1)
    if convertido[a:b] != esperado or marcas[a:b] != marca * ((b - a) // largura):
        raise ValueError('bytes ou larguras diferentes no trecho vivo ou preservado')


def com_252_entradas(bruto):
    """Cópia com posições vazias para alcançar a receita do modelo USA."""
    n, = struct.unpack_from('<I', bruto)
    assert n == 52
    ent = struct.unpack_from('<53I', bruto, 4)
    delta = (252 - n) * 4
    offsets = [x + delta for x in ent] + [ent[-1] + delta] * (252 - n)
    copia = struct.pack('<254I', 252, *offsets) + bruto[(n + 2) * 4:ent[-1]]
    return copia.ljust((len(copia) + 2047) // 2048 * 2048, b'\0')


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('dados', type=Path)
    a = p.parse_args()
    recusas = 0
    with tempfile.TemporaryDirectory(prefix='b14-malhas-labios-', dir=Path.home()) as tmp:
        lib = Path(tmp) / 'conv.so'
        construir(lib)
        conv = Conversor(lib)
        bits_fn = conv.lib.Conv_FormatoBits
        bits_fn.argtypes = conv.fn.argtypes
        bits_fn.restype = ctypes.c_int

        def converter(bruto, formato, rel):
            bruto = bytes(bruto)
            convertido, marcas = conv.converter(bruto, formato, rel)
            corpo, cauda = sem_cauda(bruto, formato)
            buf = ctypes.create_string_buffer(corpo)
            bits = ctypes.create_string_buffer((len(corpo) + 7) // 8)
            msg = ctypes.create_string_buffer(512)
            rc = bits_fn(formato.encode(), rel.encode(), buf, len(corpo), bits, msg, len(msg))
            assert rc == 1, msg.value
            assert buf.raw[:len(corpo)] + cauda == convertido
            assert all(x == 255 for x in bits.raw[:len(corpo) // 8])
            for j in range(len(corpo) // 8 * 8, len(corpo)):
                assert bits.raw[j // 8] & (1 << (j % 8))
            assert all(marcas) and len(convertido) == len(bruto)
            return convertido, marcas

        def recusar(bruto, formato, rel, nome, mensagem):
            nonlocal recusas
            try:
                conv.converter(bruto, formato, rel)
            except ValueError as erro:
                assert mensagem in str(erro), (nome, str(erro))
                recusas += 1
                print('RECUSOU', nome, ':', erro)
            else:
                raise AssertionError('aceitou estrago: ' + nome)

        def adulterar_prova(bruto, convertido, marcas, ini, fim, largura):
            # O verificador desta prova também precisa recusar uma saída
            # errada e uma marca errada, restaurando o positivo em seguida.
            for tipo in ('byte', 'marca'):
                saida, m = bytearray(convertido), bytearray(marcas)
                if tipo == 'byte':
                    saida[ini] ^= 1
                else:
                    m[ini] = 8 if largura != 8 else 1
                try:
                    trecho(bruto, saida, m, ini, fim, largura)
                except ValueError:
                    print('RECUSOU prova com', tipo, 'adulterada' if tipo == 'marca' else 'adulterado')
                else:
                    raise AssertionError('verificador aceitou prova adulterada')
                trecho(bruto, convertido, marcas, ini, fim, largura)

        for indice in MODELOS:
            rel = f'pzs4us2/{indice:05d}.bin'
            bruto = (a.dados / rel).read_bytes()
            convertido, marcas = converter(bruto, 'bt4_personagem', rel)
            modelo, fim = struct.unpack_from('<II', bruto, 12)
            malhas, costura = struct.unpack_from('<II', bruto, modelo + 0x6C)
            trecho(bruto, convertido, marcas, modelo + 0x6C, modelo + 0x74, 4)
            r = modelo + malhas
            while True:
                prox, _, ultimo, ligado = struct.unpack_from('<IHHH', bruto, r)
                trecho(bruto, convertido, marcas, r, r + 4, 4)
                trecho(bruto, convertido, marcas, r + 4, r + 16, 2)
                trecho(bruto, convertido, marcas, r + 16, r + 64, 4)
                if ultimo:
                    fimregs = r + (prox if ligado else 64)
                    break
                if not ligado and prox > 64:
                    trecho(bruto, convertido, marcas, r + 64, r + prox, 1)
                r += prox
            if costura:
                s = modelo + costura
                trecho(bruto, convertido, marcas, fimregs, s, 1)
                trecho(bruto, convertido, marcas, s, s + 16, 4)
                adulterar_prova(bruto, convertido, marcas, fimregs, s, 1)
            adulterar_prova(bruto, convertido, marcas, modelo + 0x70, modelo + 0x74, 4)
            assert converter(bruto, 'bt4_personagem', rel) == (convertido, marcas)
            print('CONFORME e restaurado', rel, 'bt4_personagem')

        rel = 'pzs4us2/02308.bin'
        bruto = (a.dados / rel).read_bytes()
        positivo = converter(bruto, 'bt4_personagem', rel)
        modelo, fim = struct.unpack_from('<II', bruto, 12)
        malhas, costura = struct.unpack_from('<II', bruto, modelo + 0x6C)
        for off, valor, nome, msg in (
                (modelo + 0x6C, malhas + 1, 'malha desalinhada', 'desalinhadas'),
                (modelo + 0x6C, 0xFFFFFFF0, 'malha fora da seção', 'fora da seção'),
                (modelo + 0x70, costura + 1, 'costura desalinhada', 'desalinhadas'),
                (modelo + 0x70, 0xFFFFFFF0, 'costura fora da seção', 'fora da seção'),
                (modelo + 0x70, malhas, 'costura sobre as malhas', 'sobrepõe'),
                (modelo + malhas, 0, 'next sem avanço', 'sem avanço'),
                (modelo + malhas, 0xFFFFFFF0, 'next excessivo', 'fora da seção'),
                (modelo + malhas, 0x41, 'next desalinhado', 'sem avanço'),
                (modelo + costura, 0xFFFFFFFF, 'vértices excessivos', 'fora da costura'),
                (modelo + costura + 4, 0xFFFFFFFF, 'triângulos excessivos', 'fora da costura'),
                (modelo + costura + 8, costura, 'vértices no cabeçalho', 'fora da costura'),
                (modelo + costura + 12, fim - modelo - 16, 'triângulos fora da seção', 'fora da costura')):
            ruim = bytearray(bruto)
            struct.pack_into('<I', ruim, off, valor)
            recusar(ruim, 'bt4_personagem', rel, nome, msg)
            assert converter(bruto, 'bt4_personagem', rel) == positivo
        copia_usa = com_252_entradas(bruto)
        converter(copia_usa, 'bt4_personagem', rel)
        recusar(copia_usa, 'personagem', rel, 'costura B14 na receita USA', 'costura em')
        assert converter(bruto, 'bt4_personagem', rel) == positivo

        rel = 'pzs4us2/03648.bin'
        bruto = (a.dados / rel).read_bytes()
        positivo = converter(bruto, 'bt4_personagem', rel)
        modelo, = struct.unpack_from('<I', bruto, 12)
        r = modelo + 0x1020
        assert struct.unpack_from('<I', bruto, r)[0] == 0x80
        assert struct.unpack_from('<H', bruto, r + 8)[0] == 0
        for valor in (0, 0x30, 0x41, 0xFFFFFFF0):
            ruim = bytearray(bruto)
            struct.pack_into('<I', ruim, r, valor)
            recusar(ruim, 'bt4_personagem', rel, 'next inválido em malha desativada', 'sem avanço')
            assert converter(bruto, 'bt4_personagem', rel) == positivo
        copia_usa = com_252_entradas(bruto)
        converter(copia_usa, 'bt4_personagem', rel)
        recusar(copia_usa, 'personagem', rel, 'malha desativada B14 na receita USA', 'malha sem desenho')

        for indice in LABIOS:
            rel = f'pzs4us2/{indice:05d}.bin'
            bruto = (a.dados / rel).read_bytes()
            positivo = converter(bruto, 'bt4_labios', rel)
            convertido, marcas = positivo
            ent = struct.unpack_from('<101I', bruto, 4)
            for i, ini in enumerate(ent[:100]):
                fim = ent[i + 1]
                if i == 99 and not ini <= fim <= len(bruto):
                    fim = len(bruto)
                if ini == fim:
                    continue
                n, = struct.unpack_from('<H', bruto, ini + 8)
                trecho(bruto, convertido, marcas, ini + 8, ini + 10, 2)
                trecho(bruto, convertido, marcas, ini + 16, ini + 16 + n * 4, 2)
                if ini + 16 + n * 4 < fim:
                    trecho(bruto, convertido, marcas, ini + 16 + n * 4, fim, 1)
            if fim < len(bruto):
                trecho(bruto, convertido, marcas, fim, len(bruto), 1)
            ini = ent[0]
            adulterar_prova(bruto, convertido, marcas, ini + 8, ini + 10, 2)
            for off, tipo, valor, nome in ((ini, '<I', 0, 'assinatura LIPS'),
                                           (ini + 8, '<H', 0, 'count zero'),
                                           (ini + 8, '<H', 65535, 'count fora da fala')):
                ruim = bytearray(bruto)
                struct.pack_into(tipo, ruim, off, valor)
                recusar(ruim, 'bt4_labios', rel, rel + ' ' + nome, 'lábio B14')
                assert converter(bruto, 'bt4_labios', rel) == positivo
            print('CONFORME e restaurado', rel, 'bt4_labios')
    print(f'== tudo certo: 36 recursos restaurados; {recusas} entradas recusadas; bytes e bits iguais')


if __name__ == '__main__':
    main()
