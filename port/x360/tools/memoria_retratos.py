"""Identifica a cauda nunca escrita dos dois retratos vivos da chave BT3.

Bracket_LoadImages e Bracket_UpdateImages descomprimem 0x20560 bytes em
imageRes de 0x20800. Os leitores recebem o MTexRes, sem acessar a cauda.
O conteúdo continua comparado pelas marcas; só a classe já conhecida dos
672 bytes restantes pode receber o teto na tela 35, inclusive no fim.
"""
import os
import re
import struct


def caudas(x, p, lx, lp, pares, donos, layout, marcas, nomes, ler):
    simbolos = [{q[-1]: int(q[0], 16) for l in ls if len(q := l.split()) >= 3} for ls in (lx, lp)]
    tipo = layout['Bracket']
    if tipo['imageRes'][1:] != [8, 4]:
        return {}
    raizes, buffers = [], []
    for regs, ss, ordem in zip((x, p), simbolos, ('<', '>')):
        def u32(a):
            raw = ler(regs, a, 4)
            return struct.unpack(ordem+'I', raw)[0] if raw is not None else None
        if not all(n in ss for n in ('gBracket', 'gProgress')):
            return {}
        raiz, prog = (u32(ss[n]) for n in ('gBracket', 'gProgress'))
        if not raiz or not prog or u32(prog+layout['ViewProgress']['mode'][0]) != 35:
            return {}
        if u32(raiz+tipo['loadState'][0]) != 0:
            return {}
        raizes.append(raiz)
        imagens = tuple(u32(raiz+tipo['imageRes'][0]+i*4) for i in range(2))
        for imagem, slot in zip(imagens, (6, 5)):
            if not imagem:
                return {}
            tex = u32(imagem+layout['MTexRes']['tex'][0])
            if tex is None or not imagem <= tex < imagem+0x20560 or \
                    u32(raiz+tipo['texVs'][0]+slot*4) != tex:
                return {}
        buffers.append(imagens)
    dono = donos.get(raizes[0])
    if not dono or dono[0] != 'Bracket' or len(dono[1]) != tipo['tamanho'] or \
            not dono[2].startswith('Bracket_Init@menu_k_b.c:'):
        return {}

    def vivo(par, ptrs, tamanho):
        for (_, base, raw), ordem, ptr in zip(par, ('<', '>'), ptrs):
            if len(raw) < 0x20 or struct.unpack_from(ordem+'II', raw) != (0x53484254, 1) or \
                    struct.unpack_from(ordem+'II', raw, 0x14) != (ptr, tamanho) or \
                    ptr-base < 0x20 or ptr-base+tamanho > len(raw):
                return False
        return True

    heaps = [par for par in pares if all(r[0].startswith('heap#') for r in par)]
    if sum(vivo(par, raizes, tipo['tamanho']) for par in heaps) != 1:
        return {}
    out = {}
    for i in range(2):
        ptrs = (buffers[0][i], buffers[1][i])
        achados = [par for par in heaps if vivo(par, ptrs, 0x20800)]
        if len(achados) != 1:
            return {}
        nome = achados[0][0][0]
        arq = os.path.basename(nomes.get(nome, ''))
        m = re.fullmatch(r'pzs3us1_(\d{5})\.bin@0x0#bpe\.marcas', arq)
        if nome in out or not m or not 760 <= int(m[1]) <= 923 or len(marcas.get(nome, b'')) != 0x20560:
            return {}
        out[nome] = arq
    return out
