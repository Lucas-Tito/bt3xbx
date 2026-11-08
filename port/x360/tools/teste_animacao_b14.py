#!/usr/bin/env python3
"""Confere trilhas, eventos, volumes e espaços não referenciados do B14."""
import argparse
import ctypes
from pathlib import Path
import struct
import tempfile

from bt4_censo_formatos import Conversor, construir
from bt4_sonda_formatos import sem_cauda
from teste_malhas_labios_b14 import trecho

MODELOS = (2614, 2615, 2621, 2622, 2657, 2661)


def regioes(anim):
    """Partição independente, incluindo as lacunas entre as referências."""
    eventos = anim[1]
    partes = [(0, 2, 1), (2, 0x94, 2)]
    volumes = set()
    abertos = fechados = 0
    ultimo = None
    for i in range(eventos):
        e = 0x94 + i * 16
        partes.extend(((e, e + 8, 4), (e + 8, e + 12, 2), (e + 12, e + 16, 4)))
        attr = struct.unpack_from('<I', anim, e)[0]
        if attr & 1:
            abertos += 1
            ultimo = struct.unpack_from('<H', anim, e + 10)[0] * 4
        if attr & 2:
            fechados += 1
            if abertos and abertos == fechados:
                volumes.add(ultimo)
    partes.extend((v, v + 32, 4) for v in volumes)
    for t in sorted(set(struct.unpack_from('<71H', anim, 6)) - {0}):
        t *= 4
        fl, n = struct.unpack_from('<HH', anim, t)
        partes.append((t, t + 4, 2))
        if fl & 1:
            partes.append((t + 4, t + 4 + n * 8, 4))
            if n > 1:
                partes.append((t + 4 + n * 8, t + 4 + n * 10, 2))
        else:
            partes.append((t + 4, t + 4 + n * 24, 4))
    fim = 0
    resultado = []
    for a, b, w in sorted(partes):
        if not fim <= a < b <= len(anim):
            raise ValueError('partição inválida ou sobreposta')
        if fim < a:
            resultado.append((fim, a, 1))
        resultado.append((a, b, w))
        fim = b
    if fim < len(anim):
        resultado.append((fim, len(anim), 1))
    return resultado


def conferir(anim, convertido, marcas):
    if len(anim) != len(convertido) or len(anim) != len(marcas):
        raise ValueError('tamanho diferente na prova')
    for a, b, w in regioes(anim):
        trecho(anim, convertido, marcas, a, b, w)


def recurso(anim):
    """Tabela de 52 posições, só a animação da entrada 29 preenchida."""
    ini = 224
    fim = ini + len(anim)
    ent = [ini] * 29 + [fim] * 24
    bruto = struct.pack('<54I', 52, *ent).ljust(ini, b'\0') + anim
    return bruto.ljust((len(bruto) + 2047) // 2048 * 2048, b'\0')


def sintetica():
    """Duas trilhas e um volume artificiais, sem bytes do disco."""
    anim = bytearray(0x140)
    anim[1] = 1
    struct.pack_into('<HH', anim, 6, 0xD0 // 4, 0x110 // 4)
    struct.pack_into('<IIHHI', anim, 0x94, 3, 0, 2, 0xB0 // 4, 3)
    struct.pack_into('<HH', anim, 0xD0, 0, 2)
    struct.pack_into('<HH', anim, 0x110, 1, 2)
    # Dados artificiais não nulos também nas regiões que ninguém referencia.
    for a, b in ((0xA4, 0xB0), (0x104, 0x110), (0x128, 0x140)):
        anim[a:b] = b'\xA5' * (b - a)
    return anim


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('dados', type=Path)
    a = p.parse_args()
    recusas = provas = 0
    with tempfile.TemporaryDirectory(prefix='b14-animacao-', dir=Path.home()) as tmp:
        lib = Path(tmp) / 'conv.so'
        construir(lib)
        conv = Conversor(lib)
        bits_fn = conv.lib.Conv_FormatoBits
        bits_fn.argtypes = conv.fn.argtypes
        bits_fn.restype = ctypes.c_int

        def converter(bruto):
            convertido, marcas = conv.converter(bruto, 'bt4_personagem', 'prova.bin')
            corpo, cauda = sem_cauda(bruto, 'bt4_personagem')
            buf = ctypes.create_string_buffer(corpo)
            bits = ctypes.create_string_buffer((len(corpo) + 7) // 8)
            msg = ctypes.create_string_buffer(512)
            assert bits_fn(b'bt4_personagem', b'prova.bin', buf, len(corpo), bits, msg, 512) == 1, msg.value
            assert buf.raw[:len(corpo)] + cauda == convertido
            assert all(bits.raw[i // 8] & (1 << (i % 8)) for i in range(len(corpo)))
            return convertido, marcas

        def recusar(anim, nome, mensagem):
            nonlocal recusas
            try:
                converter(recurso(anim))
            except ValueError as erro:
                assert mensagem in str(erro), (nome, erro)
                recusas += 1
                print('RECUSOU', nome, ':', erro)
            else:
                raise AssertionError('aceitou estrago: ' + nome)

        for indice in MODELOS:
            rel = f'pzs4us2/{indice:05d}.bin'
            bruto = (a.dados / rel).read_bytes()
            convertido, marcas = converter(bruto)
            ent = struct.unpack_from('<53I', bruto, 4)
            j = 30 if indice in MODELOS[:4] else 32
            ini, fim = ent[j - 1:j + 1]
            anim = bruto[ini:fim]
            positivo = (convertido[ini:fim], marcas[ini:fim])
            conferir(anim, *positivo)
            for x, y, w in regioes(anim):
                for tipo in ('byte', 'marca'):
                    saida, m = map(bytearray, positivo)
                    if tipo == 'byte':
                        saida[x] ^= 1
                    else:
                        m[x] = 8 if w != 8 else 4
                    try:
                        conferir(anim, saida, m)
                    except ValueError:
                        provas += 1
                    else:
                        raise AssertionError('prova adulterada aceita')
                    conferir(anim, *positivo)
            # A receita USA de animação descomprimida ainda recusa o vão.
            buf = ctypes.create_string_buffer(anim)
            m = ctypes.create_string_buffer(len(anim))
            msg = ctypes.create_string_buffer(512)
            assert conv.fn(b'animacao', rel.encode(), buf, len(anim), m, msg, 512) == -1
            assert b'n\xc3\xa3o reconhecido' in msg.value, msg.value
            recusas += 1
            assert converter(bruto) == (convertido, marcas)
            print('CONFORME e restaurado', rel, '; receita USA recusada')

        anim = sintetica()
        positivo = converter(recurso(anim))
        conferir(anim, positivo[0][224:224 + len(anim)], positivo[1][224:224 + len(anim)])
        # Dois eventos compartilham o volume 120..140 e dois nós a trilha
        # D0..104. A segunda trilha é retirada, deixando espaço ao volume.
        copia = bytearray(anim)
        struct.pack_into('<H', copia, 10, 0xD0 // 4)
        struct.pack_into('<H', copia, 8, 0)
        copia[1] = 2
        struct.pack_into('<IIHHI', copia, 0xA4, 3, 0, 3, 0x120 // 4, 4)
        struct.pack_into('<H', copia, 0x9E, 0x120 // 4)
        compartilhado = converter(recurso(copia))
        conferir(copia, compartilhado[0][224:224 + len(copia)],
                 compartilhado[1][224:224 + len(copia)])
        for off, fmt, valor, nome, mensagem in (
            (1, 'B', 255, 'eventos fora da seção', 'eventos fora'),
            (6, 'H', 1, 'trilha no cabeçalho', 'sobrepostos'),
            (6, 'H', 0xFFFF, 'trilha fora da seção', 'cabeçalho de trilha fora'),
            (0xD2, 'H', 0, 'trilha completa vazia', 'sem chaves'),
            (0x112, 'H', 0, 'trilha de rotação vazia', 'sem chaves'),
            (0xD2, 'H', 0xFFFF, 'chaves completas excessivas', 'intervalo fora'),
            (0x112, 'H', 0xFFFF, 'chaves de rotação excessivas', 'intervalo fora'),
            (8, 'H', 0xD4 // 4, 'trilhas sobrepostas', 'sobrepostos'),
            (8, 'H', 0xB0 // 4, 'trilha sobre volume', 'sobrepostos'),
            (0x9E, 'H', 1, 'volume no cabeçalho', 'sobrepostos'),
            (0x9E, 'H', 0xFFFF, 'volume fora da seção', 'intervalo fora'),
            (0x9E, 'H', 0xD0 // 4, 'volume sobre trilha', 'sobrepostos')):
            ruim = bytearray(anim)
            struct.pack_into('<' + fmt, ruim, off, valor)
            # A trilha dentro do volume precisa ter count válido para
            # exercitar a sobreposição em vez de parar por contagem zero.
            if nome in ('trilhas sobrepostas', 'trilha sobre volume'):
                struct.pack_into('<HH', ruim, valor * 4, 1, 1)
            recusar(ruim, nome, mensagem)
            assert converter(recurso(anim)) == positivo
        print(f'== tudo certo: seis recursos; {recusas} recusas; {provas} provas adulteradas; '
              'referências compartilhadas; bytes e bits iguais; positivos restaurados')


if __name__ == '__main__':
    main()
