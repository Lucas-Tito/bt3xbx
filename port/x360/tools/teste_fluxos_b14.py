#!/usr/bin/env python3
"""Confere folhas BPE e o banco B14 com início em 0x30, com estragos e restauração."""
import argparse
import ctypes
from pathlib import Path
import struct
import tempfile

from bt4_censo_formatos import Conversor, construir, receita
from bt4_sonda_formatos import sem_cauda


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('dados', type=Path)
    a = p.parse_args()
    recusas = 0
    with tempfile.TemporaryDirectory(prefix='b14-fluxos-', dir=Path.home()) as tmp:
        lib = Path(tmp)/'conv.so'
        construir(lib)
        conv = Conversor(lib)
        bits_fn = conv.lib.Conv_FormatoBits
        bits_fn.argtypes = conv.fn.argtypes
        bits_fn.restype = ctypes.c_int

        def converter(bruto, formato, rel):
            bruto = bytes(bruto)
            convertido, marcas = conv.converter(bruto, formato, rel)
            corpo, cauda = sem_cauda(bruto, formato)
            # Os dois contratos C, marcas por byte e por bit, precisam produzir
            # os mesmos bytes. A cauda de setor fica fora da biblioteca no som.
            buf = ctypes.create_string_buffer(corpo)
            bits = ctypes.create_string_buffer((len(corpo)+7)//8)
            msg = ctypes.create_string_buffer(512)
            rc = bits_fn(formato.encode(), rel.encode(), buf, len(corpo), bits, msg, len(msg))
            assert rc == 1, msg.value
            assert buf.raw[:len(corpo)]+cauda == convertido
            for i in range(len(corpo)):
                assert bits.raw[i//8] & (1 << (i % 8)), (rel, i)
            assert all(marcas)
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
                raise AssertionError('estrago aceito: '+nome)

        for i in (960, 961, 962):
            rel = f'pzs4us1/{i:05d}.bin'
            formato = 'bt4_folha_bpe'
            assert receita(1, i, 3816) == formato
            bruto = (a.dados/rel).read_bytes()
            esperado = converter(bruto, formato, rel)
            assert esperado[0][:8] == bruto[:4][::-1]+bruto[4:8][::-1]
            assert esperado[0][8:] == bruto[8:]
            assert esperado[1][:8] == bytes((4, 128, 128, 128))*2
            assert esperado[1][8:] == bytes([1])*(len(bruto)-8)
            tamanho, pack = struct.unpack_from('<II', bruto)
            assert pack+8 < len(bruto)
            # O leitor não inclui a cauda em packSize. Ela é preservada até
            # quando não nula, em vez de cortar um setor que ainda pertence ao AFS.
            ruim = bytearray(bruto)
            ruim[-1] ^= 1
            assert converter(ruim, formato, rel)[0][8:] == ruim[8:]
            for off, valor, nome in (
                    (0, 0, 'tamanho zero'), (0, 0xffffffff, 'tamanho excessivo'),
                    (4, 0, 'fluxo vazio'), (4, len(bruto), 'fluxo fora do arquivo'),
                    (0, tamanho+1, 'tamanho descomprimido maior'),
                    (0, tamanho-1, 'tamanho descomprimido menor'),
                    (4, pack-1, 'fluxo incompleto')):
                ruim = bytearray(bruto)
                struct.pack_into('<I', ruim, off, valor)
                recusar(ruim, formato, rel, rel+' '+nome,
                        'tamanho fora do limite' if nome in {
                            'tamanho zero', 'tamanho excessivo', 'fluxo vazio', 'fluxo fora do arquivo'}
                        else 'fluxo inválido')
                assert converter(bruto, formato, rel) == esperado
            recusar(bruto[:-1], formato, rel, rel+' setor truncado', 'setores')
            assert converter(bruto, formato, rel) == esperado
            # BPE íntegro que descomprime para um TexFile impossível. A tabela
            # identidade tem os saltos 128 e 127, sem pares de expansão.
            folha = struct.pack('<8I', 257, 5, 0, 0, 0, 0, 0, 0)
            fluxo = b'\xff\x80\xfe'+struct.pack('>H', len(folha))+folha
            ruim = struct.pack('<II', len(folha), len(fluxo))+fluxo
            ruim = ruim.ljust(2048, b'\0')
            recusar(ruim, formato, rel, rel+' TexFile inválido', 'texturas')
            assert converter(bruto, formato, rel) == esperado
            print('CONFORME e restaurado', rel, formato)

        rel = 'pzs4us0/50398.bin'
        bruto = (a.dados/rel).read_bytes()
        assert struct.unpack_from('<I', bruto, 4)[0] == 0x30
        esperado = converter(bruto, 'bt4_som', rel)
        hd, sq = struct.unpack_from('<II', bruto, 8)
        vagi = struct.unpack_from('<I', bruto, hd+0x30)[0]
        assert esperado[0][0x30:hd] == bruto[0x30:hd], 'amostras mudaram'
        for ofs in (0, 4, 8, 12, 16, hd+0x30, hd+vagi+12):
            assert esperado[1][ofs] == 4
            assert esperado[0][ofs:ofs+4] == bruto[ofs:ofs+4][::-1]
        for off, valor, nome, mensagem in (
                (4, 0x10, 'início dentro da tabela', 'dentro do cabeçalho'),
                (4, 0x24, 'início não reconhecido', 'amostras em'),
                (hd+0x30, sq-hd, 'Vagi fora do hd', 'Vagi'),
                (hd+vagi+12, 128, 'amostras excessivas', 'maxNumber')):
            ruim = bytearray(bruto)
            struct.pack_into('<I', ruim, off, valor)
            recusar(ruim, 'bt4_som', rel, nome, mensagem)
            assert converter(bruto, 'bt4_som', rel) == esperado
        recusar(bruto, 'som', rel, 'início B14 na receita USA', 'amostras em')
        assert converter(bruto, 'bt4_som', rel) == esperado
        print('CONFORME e restaurado', rel, 'bt4_som')
    print(f'== tudo certo: quatro recursos restaurados; {recusas} estragos recusados; bytes e bits iguais')


if __name__ == '__main__':
    main()
