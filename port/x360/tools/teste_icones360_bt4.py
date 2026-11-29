#!/usr/bin/env python3
"""Prova a troca dos ícones do Xbox no pzs4us1/00004.bin do BT4, pelo caminho do imagem_bt4.py, sem emulador.

Uso: teste_icones360_bt4.py [--dados DIR]   (DIR tem pzs4us1/00004.bin; o padrão fica fora do git)
Sem os dados, avisa e sai com 0 (nunca vale como prova). A arte esperada vem do icones360_arte.h, lido como texto.
"""
import argparse
from pathlib import Path
import re
import struct
import sys
import tempfile

AQUI = Path(__file__).resolve().parent
RAIZ = AQUI.parents[2]
sys.path.insert(0, str(AQUI))
sys.path.insert(0, str(RAIZ/'port/tools'))

import bt4_censo_formatos as censo  # noqa: E402
import imagem_bt4  # noqa: E402

REL = 'pzs4us1/00004.bin'
PADRAO = Path('/home/codex/bt4-tagteam-dados')
FOLHA, TAM_FOLHA, N_TEX = 0x19a40, 0x8640, 28
PRIMEIRO, ULTIMO = 10, 27


def exigir(ok, texto):
    if not ok:
        raise ValueError(texto)


def arte_do_cabecalho():
    """{i: (pixels, paleta)} lidos do icones360_arte.h, sem passar pelo PNG nem por psmt4."""
    texto = (RAIZ/'port/x360/conv/icones360_arte.h').read_text(encoding='utf-8')
    achados = {}
    for tipo, i, corpo in re.findall(r'icone_(pix|pal)_(\d+)\[\] = \{(.*?)\};', texto, re.S):
        achados[(tipo, int(i))] = bytes(int(x, 16) for x in re.findall(r'0x([0-9a-f]{2})', corpo))
    exigir(sorted(i for t, i in achados if t == 'pix') == list(range(PRIMEIRO, ULTIMO+1)), 'arte do cabeçalho incompleta')
    return {i: (achados[('pix', i)], achados[('pal', i)]) for i in range(PRIMEIRO, ULTIMO+1)}


def texturas(dados):
    """Faixas (pixels, clut) de cada textura da folha big-endian: (ini_pix, tam_pix, ini_clut, tam_clut)."""
    exigir(struct.unpack_from('>I', dados, 0)[0] == 11, 'entrada sem 11 itens')
    folha, fim = struct.unpack_from('>II', dados, 32)
    exigir((folha, fim-folha) == (FOLHA, TAM_FOLHA), 'folha fora de lugar')
    exigir(struct.unpack_from('>II', dados, folha) == (N_TEX, 8), 'folha sem 28 texturas')
    r = []
    for i in range(N_TEX):
        p, c, pt, ct = struct.unpack_from('>IIII', dados, folha+32+i*64)
        r.append((folha+p*4+96, pt-128, folha+c*4+96, ct-128))
    return r


def conferir(original, base, novo, arte):
    exigir(len(base) == len(novo) == len(original), 'o tamanho da entrada mudou')
    faixas = texturas(base)
    esperado = bytearray(base)
    for i, (p, n, c, t) in enumerate(faixas):
        if i < PRIMEIRO:
            exigir(novo[p:p+n] == base[p:p+n] and novo[c:c+t] == base[c:c+t], f'textura {i} (0 a 9) mudou')
            continue
        pix, pal = arte[i]
        exigir(len(pix) == n and len(pal) == t == 64, f'tamanho da arte {i} difere da textura')
        exigir(novo[p:p+n] == pix and novo[c:c+t] == pal, f'a arte gravada na textura {i} não é a do cabeçalho')
        exigir(pix != base[p:p+n], f'a textura {i} continuou com o ícone do PS2')
        esperado[p:p+n] = pix
        esperado[c:c+t] = pal
    exigir(novo == esperado, 'bytes fora dos pixels e CLUT das texturas 10 a 27 mudaram')


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--dados', type=Path, default=PADRAO)
    a = ap.parse_args()
    fonte = a.dados/REL
    if not fonte.is_file():
        print(f'AVISO: {fonte} não existe; caso BT4 PULADO (nada foi provado)')
        return 0
    original = fonte.read_bytes()
    arte = arte_do_cabecalho()
    with tempfile.TemporaryDirectory(prefix='icones-bt4-') as t:
        lib = Path(t)/'conv.so'
        censo.construir(lib)
        conversor = censo.Conversor(lib)
        trajes = censo.trajes_da_tabela((a.dados/'pzs4us1/00003.bin').read_bytes())
        fim_modelos = censo.fim_dos_modelos(trajes)
        ler = lambda rel: (a.dados/rel).read_bytes()
        for teste in (False, True):
            formato, estado, motivo, base = censo.decidir_entrada(ler, 1, 4, fim_modelos, conversor, teste=teste)
            exigir(estado in ('convertido', 'teste') and base is not None, f'{REL}: {estado} {motivo}')
            exigir(len(base) == len(original) == 141312, 'tamanho da conversão diferente do arquivo')
            # O mesmo caminho do imagem_bt4.py: trocar_icones, sempre, na imagem normal e na de teste.
            novo = imagem_bt4.trocar_icones(conversor, REL, base)
            conferir(original, base, novo, arte)
            exigir(imagem_bt4.trocar_icones(conversor, 'pzs4us1/00005.bin', base) is base, 'outra entrada foi mexida')
            print(f'{REL} ({formato}, teste={teste}): 18 ícones do Xbox gravados nas texturas 10 a 27; '
                  '0 a 9, cabeçalhos e o resto iguais; tamanho igual')
        # Negativos, vistos falhando de propósito.
        estrago = bytearray(base)
        struct.pack_into('>I', estrago, FOLHA, 27)  # número de texturas trocado numa cópia
        antes = bytes(estrago)
        try:
            imagem_bt4.trocar_icones(conversor, REL, bytes(estrago))
        except ValueError as e:
            exigir('recusada' in str(e), 'recusa sem a mensagem esperada')
            print('folha adulterada (27 texturas): recusada com ValueError:', e)
        else:
            raise ValueError('a folha adulterada foi aceita')
        # A função não grava nada: chamada direta pela API com um buffer próprio, que tem de ficar intacto.
        import ctypes
        buf = ctypes.create_string_buffer(antes, len(antes))
        msg = ctypes.create_string_buffer(512)
        rc = conversor.lib.Conv_Icones360Padrao(ctypes.byref(buf), ctypes.c_ulong(len(antes)), msg)
        exigir(rc == -1 and buf.raw[:len(antes)] == antes, 'a função gravou numa folha recusada')
        print('mesma folha direto na função: -1 e buffer intacto')
        # O verificador também precisa falhar com arte adulterada.
        novo = bytearray(imagem_bt4.trocar_icones(conversor, REL, base))
        novo[texturas(base)[10][0]] ^= 1
        try:
            conferir(original, base, bytes(novo), arte)
        except ValueError as e:
            exigir('não é a do cabeçalho' in str(e), 'estrago falhou por outro motivo')
            print('arte adulterada: verificador visto falhando')
        else:
            raise ValueError('o verificador aceitou arte adulterada')
    print('teste_icones360_bt4: tudo certo')
    return 0


if __name__ == '__main__':
    try:
        raise SystemExit(main())
    except (ValueError, OSError) as e:
        raise SystemExit('FALHA: '+str(e))
