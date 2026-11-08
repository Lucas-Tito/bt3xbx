#!/usr/bin/env python3
"""Confere as páginas do Treino B14 (pzs4us1 1025..1422, bt4_menu_treino) e as imagens únicas (retratos 1819..2068
e História 973..1020, bt4_menu_imagem), com negativos.

Uso: teste_treino_b14.py DADOS [--ppc PASTA]: com --ppc, compara também a ferramenta C89 do PC e a da PPC
(qemu-ppc) com a biblioteca numa amostra de páginas.
"""
import argparse
from pathlib import Path
import struct
import subprocess
import tempfile

from bt4_censo_formatos import Conversor, construir, receita

PAGINAS = [(i, 'bt4_menu_treino') for i in range(1025, 1423)]
IMAGENS = [(i, 'bt4_menu_imagem') for i in list(range(973, 1021)) + list(range(1819, 2069))]
FUNDOS = [(i, 'bt4_menu_fundo') for i in range(1720, 1819)]
TORNEIO = [(i, 'bt4_menu_imagem') for i in range(963, 968)] + [(i, 'bt4_menu_tourbg') for i in range(968, 973)]
IGUAIS_USA = [(331, 'bt4_som'), (332, 'bt4_som'), (462, 'menu_pacote')]
VAZIOS = [(i, 'menu_pacote') for i in range(479, 510)]
TRANSICOES = [(i, 'transicao') for i in range(442, 448)]
SAGAS = [(i, 'bt4_menu_saga') for i in range(464, 472)]


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('dados', type=Path)
    p.add_argument('--ppc', type=Path)
    a = p.parse_args()
    raiz = Path(__file__).resolve().parents[3]
    with tempfile.TemporaryDirectory(prefix='bt4-treino-', dir=Path.home()) as t:
        lib = Path(t)/'conv.so'
        construir(lib)
        conv = Conversor(lib)
        positivos = {}
        adx = 0
        for i, formato in PAGINAS + IMAGENS + FUNDOS + TORNEIO + IGUAIS_USA + TRANSICOES + SAGAS + VAZIOS:
            assert receita(1, i, 0) == formato, i
            rel = f'pzs4us1/{i:05d}.bin'
            bruto = (a.dados/rel).read_bytes()
            if bruto[:2] == b'\x80\x00':
                adx += 1  # marcadores ADX (01981 e 33 estágios sem imagem): o censo os trata como bt4_adx
                continue
            positivos[rel] = conv.converter(bruto, formato, rel)[0]
        for fora in (962, 1021, 1024, 1423, 1719, 2069):
            assert receita(1, fora, 0) != 'transicao', fora
        for fora in (463, 472):
            assert receita(1, fora, 0) != 'bt4_menu_saga', fora
        for fora in (441, 448):
            assert receita(1, fora, 0) != 'transicao', fora
        for fora in (962, 1021, 1024, 1423, 1719, 2069):
            assert receita(1, fora, 0) not in ('bt4_menu_treino', 'bt4_menu_imagem', 'bt4_menu_fundo'), fora
        print(f'CONFORME {len(positivos)} recursos, cobertura completa; {adx} marcadores ADX', flush=True)
        recusas = 0
        rel = 'pzs4us1/01025.bin'
        bom = (a.dados/rel).read_bytes()
        bruto_tam, comp = struct.unpack_from('<II', bom)
        estragos = []
        r = bytearray(bom); struct.pack_into('<I', r, 0, bruto_tam + 4); estragos.append(('tamanho descomprimido', r))
        r = bytearray(bom); struct.pack_into('<I', r, 4, comp + 2048); estragos.append(('comprimido além do setor', r))
        r = bytearray(bom); struct.pack_into('<I', r, 0, 0); estragos.append(('descomprimido vazio', r))
        r = bytearray(bom); struct.pack_into('<I', r, 4, 0); estragos.append(('comprimido vazio', r))
        for nome, ruim in estragos:
            try:
                conv.converter(bytes(ruim), 'bt4_menu_treino', rel)
            except ValueError as e:
                recusas += 1
                print('RECUSOU', nome, ':', e, flush=True)
            else:
                raise AssertionError('aceitou ' + nome)
            assert conv.converter(bom, 'bt4_menu_treino', rel)[0] == positivos[rel]
        # Uma página com cauda nula, para a recusa vir do conteúdo e não do corte da cauda.
        limpa = next(r for r in positivos
                     if not any((a.dados/r).read_bytes()[8 + struct.unpack_from('<I', (a.dados/r).read_bytes(), 4)[0]:]))
        try:
            conv.converter((a.dados/limpa).read_bytes(), 'bt4_menu_cartao', limpa)
        except ValueError as e:
            recusas += 1
            print('RECUSOU página como menu do cartão :', e, flush=True)
        else:
            raise AssertionError('página aceita como menu do cartão')
        # O fundo exige oito registros (Conv_TexFileMin); um retrato de um registro não passa por fundo.
        retrato = 'pzs4us1/01819.bin'
        try:
            conv.converter((a.dados/retrato).read_bytes(), 'bt4_menu_fundo', retrato)
        except ValueError as e:
            recusas += 1
            print('RECUSOU retrato como fundo de estágio :', e, flush=True)
        else:
            raise AssertionError('retrato aceito como fundo')
        # Os fundos do torneio não passam por imagem única (pacote de imagem vazio em 0x400).
        try:
            conv.converter((a.dados/'pzs4us1/00968.bin').read_bytes(), 'bt4_menu_imagem', 'pzs4us1/00968.bin')
        except ValueError as e:
            recusas += 1
            print('RECUSOU fundo do torneio como imagem única :', e, flush=True)
        else:
            raise AssertionError('fundo do torneio aceito como imagem única')
        ruim = bytearray((a.dados/'pzs4us1/00442.bin').read_bytes()); ruim[-1] = 1
        try:
            conv.converter(bytes(ruim), 'transicao', 'pzs4us1/00442.bin')
        except ValueError as e:
            recusas += 1
            print('RECUSOU transição com cauda suja :', e, flush=True)
        else:
            raise AssertionError('transição com cauda suja aceita')
        try:
            conv.converter((a.dados/'pzs4us1/00442.bin').read_bytes(), 'menu_pacote', 'pzs4us1/00442.bin')
        except ValueError as e:
            recusas += 1
            print('RECUSOU transição como menu_pacote :', e, flush=True)
        else:
            print('AVISO transição aceita também como menu_pacote', flush=True)
        try:
            conv.converter((a.dados/'pzs4us1/01819.bin').read_bytes(), 'bt4_menu_saga', 'pzs4us1/01819.bin')
        except ValueError as e:
            recusas += 1
            print('RECUSOU retrato como saga :', e, flush=True)
        else:
            raise AssertionError('retrato aceito como saga')
        # Os 31 pacotes vazios são o mesmo arquivo que o 462.
        vazio = (a.dados/'pzs4us1/00462.bin').read_bytes()
        assert all((a.dados/f'pzs4us1/{i:05d}.bin').read_bytes() == vazio for i in range(479, 510))
        # Os arquivos iguais aos da USA continuam iguais (só a cauda de setor a mais, nula).
        for i in (331, 332, 462, 963, 964, 965, 966, 968, 969, 970, 971):
            usa = Path('/srv/bt3/dados/gamedata/pzs3us1')/f'{i:05d}.bin'
            if usa.exists():
                u, b = usa.read_bytes(), (a.dados/f'pzs4us1/{i:05d}.bin').read_bytes()
                assert b[:len(u)] == u and not any(b[len(u):]), i
        if a.ppc:
            saida = a.ppc
            saida.mkdir(parents=True, exist_ok=False)
            fontes = [str(f) for f in sorted((raiz/'port/x360/conv').glob('*.c')) if f.stem != 'conv_jogo']
            for v, cc in (('pc', ['gcc']), ('ppc', ['powerpc-linux-gnu-gcc', '-static', '-fsigned-char'])):
                subprocess.run(cc + ['-std=c89', '-O2', '-Wall', '-o', str(saida/('conv_'+v))] + fontes, check=True)
            amostra = [(f'pzs4us1/{i:05d}.bin', f) for i, f in ((1025, 'bt4_menu_treino'), (1300, 'bt4_menu_treino'),
                       (1422, 'bt4_menu_treino'), (973, 'bt4_menu_imagem'), (1819, 'bt4_menu_imagem'),
                       (2068, 'bt4_menu_imagem'), (1721, 'bt4_menu_fundo'), (963, 'bt4_menu_imagem'), (968, 'bt4_menu_tourbg'),
                       (331, 'bt4_som'), (462, 'menu_pacote'), (442, 'transicao'), (447, 'transicao'), (464, 'bt4_menu_saga'), (471, 'bt4_menu_saga'))]
            for rel, formato in amostra:
                bruto = (a.dados/rel).read_bytes()
                if formato in ('bt4_som', 'menu_pacote', 'transicao'):
                    from bt4_sonda_formatos import sem_cauda
                    corpo, cauda = sem_cauda(bruto, formato)
                else:
                    corpo, cauda = bruto, b''
                e = saida/'entrada'/rel
                e.parent.mkdir(parents=True, exist_ok=True)
                e.write_bytes(corpo)
                for v in ('pc', 'ppc'):
                    cmd = (['qemu-ppc'] if v == 'ppc' else []) + [str(saida/('conv_'+v)), '--formato', formato,
                                                                 '--saida', str(saida/v), str(saida/'entrada'), rel]
                    r = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=300)
                    assert r.returncode == 0 and ': convertido' in r.stdout, (v, r.stdout)
                    if (saida/v/rel).read_bytes() + cauda != positivos[rel]:
                        raise AssertionError('ferramenta diferente da biblioteca: ' + rel + '/' + v)
                print('CONFORME PC/PPC', rel, flush=True)
        print(f'== tudo certo: {len(positivos)} recursos; {recusas} recusas; positivo restaurado', flush=True)


if __name__ == '__main__':
    main()
