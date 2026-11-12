#!/usr/bin/env python3
"""Compara, no no a no, as malhas de colisao de um cenario do BT4 original com o convertido (pendencia 33).

Uso: teste_colisao_arvore_b14.py DADOS [ARENA ...]     (padrao: a 01568, a arena da queda)

Para cada zona do cenario (entrada 1 do pacote) e cada registro de quebra, le a malha no original (little-endian), acha
cabecalho, nos (ColNode, 0x20 bytes), poligonos (ColPoly) e vertices e exige que cada palavra de 4 bytes da saida
convertida seja a da entrada com os bytes invertidos. Nao usa as marcas do conversor. Diz tambem quais zonas tem malha
no deslocamento 0 (o proprio cabecalho do cenario lido como malha, que o jogo so le se uma zona dessas for consultada).
O verificador e visto falhando: um no destrocado numa copia da saida.
"""
import argparse
import struct
import sys
from pathlib import Path

AQUI = Path(__file__).resolve().parent
sys.path.insert(0, str(AQUI))

import bt4_censo_formatos as censo  # noqa: E402

ARENAS = (1568,)  # a da queda; as outras tres da receita de teste tem as zonas em outro arranjo (nao conferidas aqui)


class Falha(AssertionError):
    pass


def u32(b, p):
    return struct.unpack_from('<I', b, p)[0]


def s32(b, p):
    return struct.unpack_from('<i', b, p)[0]


def malhas(b):
    """(base A, [(origem, deslocamento em palavras)]) de todas as malhas citadas pela entrada 1 do cenario."""
    a = u32(b, 4)  # entrada 1 do pacote
    zonas, ofs_zonas = u32(b, a + 14 * 4), u32(b, a + 15 * 4)
    achadas = []
    for i in range(zonas):
        z = a + ofs_zonas * 4 + i * 0x40
        achadas.append((f'zona {i}', u32(b, z + 4)))
        nreg, regs = u32(b, z + 20), u32(b, z + 24)
        if 0 < nreg < 100:
            for j in range(nreg):
                achadas.append((f'zona {i} registro {j}', u32(b, a + regs * 4 + j * 16 + 8)))
    return a, achadas


def palavras_da_malha(b, a, ofs):
    """Os deslocamentos (em bytes) das palavras lidas da malha em `ofs`, ou None se a malha e vazia/ausente."""
    h = a + ofs * 4
    nos, polis, nofs, pofs, vofs = s32(b, h), s32(b, h + 4), s32(b, h + 12), s32(b, h + 16), s32(b, h + 20)
    if ofs == 0 or nos <= 0:
        return None
    if h + 24 > len(b) or not (0 < nos < 100000 and 0 <= polis < 100000):
        raise Falha(f'malha em palavra {ofs}: cabecalho implausivel (nos {nos}, poligonos {polis})')
    pal = set(range(h, h + 24, 4))
    pal.update(range(a + nofs * 4, a + nofs * 4 + nos * 0x20, 4))
    pal.update(range(a + pofs * 4, a + pofs * 4 + polis * 0x20, 4))
    maxv = -1
    for k in range(polis):
        p = a + pofs * 4 + k * 0x20
        maxv = max(maxv, s32(b, p + 4), s32(b, p + 8), s32(b, p + 12))
    if maxv >= 1000000 or a + vofs * 4 + (maxv + 1) * 0x10 > len(b):
        raise Falha(f'malha em palavra {ofs}: vertices fora do arquivo (maior indice {maxv})')
    pal.update(range(a + vofs * 4, a + vofs * 4 + (maxv + 1) * 0x10, 4))
    return sorted(pal)


def comparar(b, saida, rel):
    a, achadas = malhas(b)
    vistas, palavras, ruins, vazias = set(), 0, [], []
    zeros = [nome for nome, ofs in achadas if ofs == 0]
    for nome, ofs in achadas:
        if ofs in vistas:
            continue
        vistas.add(ofs)
        pal = palavras_da_malha(b, a, ofs)
        if pal is None:
            continue
        h = a + ofs * 4
        if struct.unpack_from('>i', saida, h)[0] == 0:
            # malha de objeto removido que a receita com rebase esvaziou (nodeCount 0, como o Port_TagStageRepair na
            # carga): so o cabecalho e trocado e o jogo nao anda nela; o resto fica como bytes
            if 'registro' not in nome or any(saida[q:q + 4] != b[q:q + 4][::-1] for q in pal[1:6]):
                ruins.append((nome, h, 'malha esvaziada fora de um registro ou com cabecalho mal trocado'))
            vazias.append(nome)
            continue
        for q in pal:
            if q + 4 > len(b):
                ruins.append((nome, q, 'fora do arquivo'))
                continue
            palavras += 1
            if saida[q:q + 4] != b[q:q + 4][::-1]:
                ruins.append((nome, q, 'palavra nao trocada'))
    return len(vistas) - len(vazias), palavras, ruins, (zeros, len(vazias))


def main():
    pa = argparse.ArgumentParser(description=__doc__)
    pa.add_argument('dados', type=Path)
    pa.add_argument('arenas', nargs='*', type=int, default=list(ARENAS))
    a = pa.parse_args()
    import tempfile
    with tempfile.TemporaryDirectory(prefix='bt4-colarv-', dir=Path.home()) as tmp:
        lib = Path(tmp) / 'conv.so'
        censo.construir(lib)
        cv = censo.Conversor(lib)
        ler = censo._lerdir(a.dados)
        fim = censo.fim_dos_modelos(censo.identificar(a.dados))
        ultima = None
        for ind in a.arenas:
            rel = f'pzs4us1/{ind:05d}.bin'
            bruto = ler(rel)
            formato, estado, motivo, saida = censo.decidir_entrada(ler, 1, ind, fim, cv, teste=True)
            if saida is None:
                raise Falha(f'{rel}: nao converteu ({estado}: {motivo})')
            malhas_n, palavras, ruins, zeros = comparar(bruto, saida, rel)
            if ruins:
                raise Falha(f'{rel}: {len(ruins)} palavras erradas, a primeira: {ruins[0]}')
            print(f'  [ok] {rel} ({formato}, {estado}): {malhas_n} malhas, {palavras} palavras de cabecalho, nos, poligonos '
                  f'e vertices, todas trocadas; esvaziadas pela receita com rebase (nodeCount 0, so cabecalho): {zeros[1]}; '
                  f'zonas com malha no deslocamento 0: {zeros[0]}', flush=True)
            ultima = (rel, bruto, saida)
        rel, bruto, saida = ultima
        a0, achadas = malhas(bruto)
        ofs = next(o for _, o in achadas if o)
        no = s32(bruto, a0 + ofs * 4 + 12) * 4 + a0 + 0x20 * 2  # o terceiro no da primeira malha com nos
        ruim = bytearray(saida)
        ruim[no:no + 4] = bruto[no:no + 4]  # um float do no, destrocado
        if not comparar(bruto, bytes(ruim), rel)[2]:
            raise Falha('o verificador aceitou um no destrocado')
        print('  [verificador visto falhando] no destrocado numa copia da saida', flush=True)
    print('== tudo certo', flush=True)


if __name__ == '__main__':
    main()
