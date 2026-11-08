#!/usr/bin/env python3
"""Exercita as receitas B14 com cópias estragadas e restauração positiva."""
import argparse
import json
from pathlib import Path
import struct
import tempfile

from bt4_censo_formatos import Conversor, construir, identificar, receita, conferir_recurso, IDENTIDADE
from bt4_sonda_formatos import sem_cauda


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('dados', type=Path)
    a = p.parse_args()
    recusas = 0
    with tempfile.TemporaryDirectory(prefix='b14-negativos-', dir=Path.home()) as tmp:
        pasta = Path(tmp)
        lib = pasta/'conv.so'
        construir(lib)
        conv = Conversor(lib)

        def recusar(bruto, formato, rel, nome):
            nonlocal recusas
            try:
                conv.converter(bruto, formato, rel)
            except ValueError as erro:
                recusas += 1
                print('RECUSOU', nome, ':', erro)
                return str(erro)
            else:
                raise AssertionError('aceitou estrago: '+nome)

        for indice, formato in [(2005, 'bt4_personagem_efeitos'), (2007, 'bt4_personagem_efeitos'),
                                (2010, 'bt4_personagem_efeitos'), (2037, 'bt4_personagem_efeitos'),
                                (2318, 'bt4_personagem'), (2342, 'bt4_personagem'),
                                (2366, 'bt4_personagem'), (2648, 'bt4_personagem'),
                                (2390, 'bt4_personagem'), (2528, 'bt4_personagem'),
                                (750, 'bt4_metadados'), (1000, 'bt4_texto'), (1250, 'bt4_labios'),
                                (1500, 'bt4_labios'), (1749, 'bt4_labios')]:
            rel = f'pzs4us2/{indice:05d}.bin'
            bruto = (a.dados/rel).read_bytes()
            esperado, marcas = conv.converter(bruto, formato, rel)
            assert len(esperado) == len(bruto) and all(marcas)
            assert esperado != bruto, rel
            recusar(bruto[:-1], formato, rel, rel+' truncado')
            ruim = bytearray(bruto)
            struct.pack_into('<I', ruim, 0, 0xffffffff)
            recusar(ruim, formato, rel, rel+' contagem ou BOM inválido')
            if formato != 'bt4_texto':
                corpo, cauda = sem_cauda(bruto, formato)
                assert esperado[len(corpo):] == cauda
                ruim = bytearray(bruto)
                ruim[-1] = 1
                if formato in {'bt4_labios', 'bt4_personagem', 'bt4_metadados'}:
                    # Fora das referências vivas, a cauda não é lida.
                    # As câmeras dos metadados agora validam o grafo físico.
                    alterado, m = conv.converter(ruim, formato, rel)
                    assert alterado[-1] == 1 and m[-1] == 1
                else:
                    recusar(ruim, formato, rel, rel+' cauda não nula')
                ruim = bytearray(bruto)
                struct.pack_into('<I', ruim, 4, 4)
                recusar(ruim, formato, rel, rel+' início dentro do cabeçalho')
                # A receita BT3 deve continuar recusando o modelo/pacote B14.
                if formato in {'bt4_personagem', 'bt4_personagem_efeitos'} and indice != 2528:
                    recusar(bruto, formato.removeprefix('bt4_'), rel, rel+' receita BT3')
            if formato == 'bt4_personagem':
                for secao in (26, 52):
                    ini, fim = struct.unpack_from('<II', bruto, secao*4)
                    if ini != fim and bruto[ini:ini+2] != b'\xff\xfe':
                        assert marcas[ini] == 4, 'TexFile sem largura u32'
                        assert esperado[ini:ini+4] == bruto[ini:ini+4][::-1]
                ini, fim = struct.unpack_from('<II', bruto, 23*4)
                assert marcas[ini+0x355:ini+0x359] == bytes([1])*4
                assert esperado[ini+0x355:ini+0x359] == bruto[ini+0x355:ini+0x359]
                ruim = bytearray(bruto)
                ruim[ini+0x359] = 1
                recusar(ruim, formato, rel, rel+' dado desconhecido após os quatro s8')
                ruim = bytearray(bruto)
                tex = next(struct.unpack_from('<I', bruto, secao*4)[0]
                           for secao in (26, 12)
                           if struct.unpack_from('<I', bruto, secao*4)[0] !=
                           struct.unpack_from('<I', bruto, (secao+1)*4)[0])
                struct.pack_into('<I', ruim, tex+4, 0xffffffff)
                recusar(ruim, formato, rel, rel+' TexFile fora da seção')
            if formato == 'bt4_personagem_efeitos':
                ruim = bytearray(bruto)
                fim, = struct.unpack_from('<I', bruto, 8*4)
                struct.pack_into('<I', ruim, 7*4, fim-4)
                recusar(ruim, formato, rel, rel+' sétima entrada desconhecida')
            if formato == 'bt4_metadados':
                ini, = struct.unpack_from('<I', bruto, 8)
                for off in (0xcc, 0xce, 0xd0, 0xd2):
                    assert marcas[ini+off] == 2
                for off in (0xd4, 0x29d0+0x208):
                    assert marcas[ini+off] == 1
                assert marcas[ini+0x29d0+0x244] == 2
                ruim = bytearray(bruto)
                ruim[ini+0xe4] = 1
                recusar(ruim, formato, rel, rel+' parâmetro desconhecido')
                ruim = bytearray(bruto)
                struct.pack_into('<I', ruim, 12, ini+0x30cc)
                recusar(ruim, formato, rel, rel+' parâmetros com tamanho diferente')
            assert conv.converter(bruto, formato, rel) == (esperado, marcas), 'restauração'
            print('CONFORME e restaurado', rel, formato)

        rel = 'pzs4us0/00002.bin'
        adx = (a.dados/rel).read_bytes()
        assert conv.converter(adx, 'bt4_adx', rel)[0] == adx
        assert conferir_recurso(adx, None, rel, conv)[:2] == ('bt4_adx', 'convertido')
        for off, valor, nome in [(4, 4, 'codificação'), (5, 17, 'bloco'), (6, 8, 'bits'),
                                 (7, 0, 'canais'), (0x12, 2, 'versão'), (0x13, 8, 'cifra')]:
            ruim = bytearray(adx)
            ruim[off] = valor
            recusar(ruim, 'bt4_adx', rel, 'ADX '+nome)
            assert conferir_recurso(ruim, None, rel, conv)[1] == 'recusado'
        for off, valor, nome in [(2, 0xffff, 'cabeçalho fora do arquivo'),
                                 (8, 0, 'taxa zero'), (12, 0xffffffff, 'amostras fora do arquivo')]:
            ruim = bytearray(adx)
            struct.pack_into('>H' if off == 2 else '>I', ruim, off, valor)
            recusar(ruim, 'bt4_adx', rel, 'ADX '+nome)
        ruim = bytearray(adx)
        cab = struct.unpack_from('>H', adx, 2)[0]+4
        ruim[cab-1] ^= 1
        recusar(ruim, 'bt4_adx', rel, 'ADX assinatura')
        recusar(adx[:32], 'bt4_adx', rel, 'ADX truncado')
        assert conv.converter(adx, 'bt4_adx', rel)[0] == adx
        vazio = bytes(2048)
        assert conv.converter(vazio, 'bt4_vazio', rel)[0] == vazio
        ruim = vazio[:-1]+b'1'
        recusar(ruim, 'bt4_vazio', rel, 'entrada vazia com byte não nulo')
        assert conferir_recurso(vazio, None, rel, conv)[:2] == ('bt4_vazio', 'convertido')
        assert conferir_recurso(ruim, None, rel, conv)[1] == 'sem_receita'
        assert conv.converter(vazio, 'bt4_vazio', rel)[0] == vazio

        # A palavra final defeituosa é preservada, convertida como u32.
        rel = 'pzs4us2/01500.bin'
        original = (a.dados/rel).read_bytes()
        convertido, _ = conv.converter(original, 'bt4_labios', rel)
        assert convertido[404:408] == original[404:408][::-1]
        valido = (a.dados/'pzs4us2/00750.bin').read_bytes()
        assert recusar(valido, 'formato_inventado', rel, 'formato desconhecido') == 'formato sem conversor'
        trajes = identificar(a.dados)
        assert sum(trajes) == 783
        # Cópias pequenas dos metadados: a identidade deve parar antes dos volumes.
        perfil = json.loads((a.dados/'native-disc.json').read_text())
        for campo, valor in [('revision', 'b13'), ('language', 'es'), ('volumes', [1, 2, 3, 4])]:
            ruim = dict(perfil, **{campo: valor})
            (pasta/'native-disc.json').write_text(json.dumps(ruim))
            try:
                identificar(pasta)
            except ValueError as erro:
                assert 'revisão BT4 incompatível' in str(erro)
                recusas += 1
                print('RECUSOU perfil', campo)
            else:
                raise AssertionError('perfil incompatível aceito')
        (pasta/'native-disc.json').write_text(json.dumps(perfil))
        for rel, digest in IDENTIDADE.items():
            alvo = pasta/rel
            alvo.parent.mkdir(parents=True, exist_ok=True)
            alvo.write_bytes('cópia adulterada'.encode())
        try:
            identificar(pasta)
        except ValueError as erro:
            assert 'identidade B14 Rev2 incompatível' in str(erro)
            recusas += 1
            print('RECUSOU programas com hashes diferentes')
        else:
            raise AssertionError('programas adulterados aceitos')
        for rel in IDENTIDADE:
            alvo = pasta/rel
            alvo.unlink()
            alvo.symlink_to((a.dados/rel).resolve())
        for volume in range(4):
            (pasta/f'pzs4us{volume}').symlink_to((a.dados/f'pzs4us{volume}').resolve())
        assert identificar(pasta) == trajes
        # Um volume que sumiu, e depois um volume com uma entrada faltando
        # ou extra. Os outros três são somente links, nunca são alterados.
        volume = pasta/'pzs4us1'
        volume.unlink()
        volume.mkdir()
        for indice in range(3399):
            (volume/f'{indice:05d}.bin').touch()
        def recusar_volume(nome):
            nonlocal recusas
            try:
                identificar(pasta)
            except ValueError as erro:
                assert 'volume incompleto ou com entradas extras: pzs4us1' in str(erro)
                recusas += 1
                print('RECUSOU', nome)
            else:
                raise AssertionError('volume adulterado aceito: '+nome)
        recusar_volume('volume com entrada faltando')
        (volume/'03399.bin').touch()
        (volume/'extra.bin').touch()
        recusar_volume('volume com entrada extra')
        (volume/'extra.bin').unlink()
        (volume/'00003.bin').unlink()
        (volume/'00003.bin').symlink_to((a.dados/'pzs4us1/00003.bin').resolve())
        assert identificar(pasta) == trajes
        assert identificar(a.dados) == trajes
        assert receita(2, 3816, 3816) is None, 'faixa de modelos extrapolada'
    print(f'TUDO CERTO: quinze recursos restaurados; {recusas} recusas; revisão inglesa intacta')


if __name__ == '__main__':
    main()
