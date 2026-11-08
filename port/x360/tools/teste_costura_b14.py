#!/usr/bin/env python3
"""Confere tabelas vivas e espaços não lidos da costura B14 em cópias."""
import argparse
import ctypes
from pathlib import Path
import struct
import tempfile

from bt4_censo_formatos import Conversor, construir
from bt4_sonda_formatos import sem_cauda
from teste_malhas_labios_b14 import trecho, com_252_entradas


MODELOS = (2619, 2620, 2626, 2627, 2959, 2963, 3036, 3037, 3041, 3042,
           3564, 3565, 3566, 3567, 3568, 3569, 3570, 3571, 3614, 3615,
           3616, 3617, 3618, 3620)
ANIMACOES_PENDENTES = (2614, 2615, 2621, 2622)


def regioes(bruto):
    """Partição do trecho da costura a partir das contagens do arquivo."""
    a, b = struct.unpack_from('<II', bruto, 12)
    costura, = struct.unpack_from('<I', bruto, a + 0x70)
    s = a + costura
    nv, nt, ov, ot = struct.unpack_from('<4I', bruto, s)
    vivos = [(s, s + 16, 4)]
    if nv:
        vivos.append((a + ov, a + ov + nv * 112, 4))
    for i in range(nt):
        t = a + ot + i * 32
        vivos.extend(((t, t + 16, 4), (t + 16, t + 32, 8)))
    fim = s
    partes = []
    for ini, ultimo, largura in sorted(vivos):
        if ini < fim or ultimo > b:
            raise ValueError('intervalos da prova sobrepostos ou fora da seção')
        if ini > fim:
            partes.append((fim, ini, 1))
        partes.append((ini, ultimo, largura))
        fim = ultimo
    if fim < b:
        partes.append((fim, b, 1))
    return partes


def conferir(bruto, convertido, marcas):
    for ini, fim, largura in regioes(bruto):
        trecho(bruto, convertido, marcas, ini, fim, largura)


def modelo_isolado(bruto):
    """Mantém só a entrada 3 para julgar a costura sem liberar a animação."""
    a, b = struct.unpack_from('<II', bruto, 12)
    ini = 224
    fim = ini + b - a
    tabela = struct.pack('<54I', 52, ini, ini, ini, *([fim] * 50))
    copia = tabela.ljust(ini, b'\0') + bruto[a:b]
    return copia.ljust((len(copia) + 2047) // 2048 * 2048, b'\0')


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('dados', type=Path)
    a = p.parse_args()
    recusas = provas = 0
    with tempfile.TemporaryDirectory(prefix='b14-costura-', dir=Path.home()) as tmp:
        lib = Path(tmp) / 'conv.so'
        construir(lib)
        conv = Conversor(lib)
        bits_fn = conv.lib.Conv_FormatoBits
        bits_fn.argtypes = conv.fn.argtypes
        bits_fn.restype = ctypes.c_int

        def converter(bruto, formato, rel):
            convertido, marcas = conv.converter(bruto, formato, rel)
            corpo, cauda = sem_cauda(bruto, formato)
            buf = ctypes.create_string_buffer(corpo)
            bits = ctypes.create_string_buffer((len(corpo) + 7) // 8)
            msg = ctypes.create_string_buffer(512)
            rc = bits_fn(formato.encode(), rel.encode(), buf, len(corpo), bits, msg, len(msg))
            assert rc == 1, msg.value
            assert buf.raw[:len(corpo)] + cauda == convertido
            assert all(bits.raw[i // 8] & (1 << (i % 8)) for i in range(len(corpo)))
            assert len(convertido) == len(bruto) and all(marcas)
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

        for indice in MODELOS + ANIMACOES_PENDENTES:
            rel = f'pzs4us2/{indice:05d}.bin'
            original = (a.dados / rel).read_bytes()
            bruto = modelo_isolado(original) if indice in ANIMACOES_PENDENTES else original
            positivo = converter(bruto, 'bt4_personagem', rel)
            conferir(bruto, *positivo)
            if indice in ANIMACOES_PENDENTES:
                recusar(original, 'bt4_personagem', rel, rel + ' animação pendente', 'animação: byte')
            # Cada tipo de intervalo vivo e cada espaço preservado é provado
            # com byte e marca estragados. O positivo volta após cada recusa.
            for ini, fim, largura in regioes(bruto):
                for tipo in ('byte', 'marca'):
                    saida, marcas = map(bytearray, positivo)
                    if tipo == 'byte':
                        saida[ini] ^= 1
                    else:
                        marcas[ini] = 8 if largura != 8 else 4
                    try:
                        conferir(bruto, saida, marcas)
                    except ValueError:
                        provas += 1
                    else:
                        raise AssertionError('prova adulterada aceita: ' + tipo)
                    conferir(bruto, *positivo)
            assert converter(bruto, 'bt4_personagem', rel) == positivo
            print('CONFORME e restaurado', rel, 'modelo isolado' if indice in ANIMACOES_PENDENTES else 'recurso inteiro')

        rel = 'pzs4us2/02619.bin'
        bruto = (a.dados / rel).read_bytes()
        positivo = converter(bruto, 'bt4_personagem', rel)
        modelo, fim = struct.unpack_from('<II', bruto, 12)
        costura, = struct.unpack_from('<I', bruto, modelo + 0x70)
        s = modelo + costura
        nv, nt, ov, ot = struct.unpack_from('<4I', bruto, s)
        for off, valor, nome, mensagem in (
                (s, 0xFFFFFFFF, 'contagem de vértices excessiva', 'fora da costura'),
                (s + 4, 0xFFFFFFFF, 'contagem de triângulos excessiva', 'fora da costura'),
                (s + 8, costura, 'vértices no cabeçalho', 'fora da costura'),
                (s + 8, ov + 1, 'vértices desalinhados', 'fora da costura'),
                (s + 12, fim - modelo - 16, 'triângulos além da seção', 'fora da costura'),
                (s + 12, ot + 1, 'triângulos desalinhados', 'fora da costura'),
                (s + 12, ov + 16, 'tabelas sobrepostas', 'sobrepostas'),
                (s, 0, 'triângulos sem vértices', 'fora dos vértices')):
            ruim = bytearray(bruto)
            struct.pack_into('<I', ruim, off, valor)
            recusar(ruim, 'bt4_personagem', rel, nome, mensagem)
            assert converter(bruto, 'bt4_personagem', rel) == positivo
        for i in range(3):
            for valor in (nv, 0xFFFFFFFF):
                ruim = bytearray(bruto)
                struct.pack_into('<I', ruim, modelo + ot + i * 4, valor)
                recusar(ruim, 'bt4_personagem', rel, f'índice inválido {i}: {valor}', 'fora dos vértices')
                assert converter(bruto, 'bt4_personagem', rel) == positivo
        copia = bruto if struct.unpack_from('<I', bruto)[0] == 252 else com_252_entradas(bruto)
        converter(copia, 'bt4_personagem', rel)
        recusar(copia, 'personagem', rel, 'costura com espaços na receita USA', 'modelo: byte')
        assert converter(bruto, 'bt4_personagem', rel) == positivo
    print(f'== tudo certo: 24 recursos e quatro modelos isolados; {recusas} recusas; '
          f'{provas} provas adulteradas recusadas; bytes e bits iguais')


if __name__ == '__main__':
    main()
