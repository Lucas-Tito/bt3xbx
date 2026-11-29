#!/usr/bin/env python3
"""Confere buffers vazios da Referência e recusa contexto adulterado em dumps reais."""
import copy
from pathlib import Path
import struct
import sys

import layout_vivo
import memdiff


def main():
    pasta, ex, ep = sys.argv[1:]
    pasta = Path(pasta)
    x, p = (memdiff.ler(str(pasta/(a+'.txt.dump'))) for a in ('hm', 'hq'))
    lx, lp = memdiff.nm(ex, False), memdiff.nm(ep, True)
    layout = layout_vivo.pareados((ex, ep))
    donos = memdiff.ler_donos(str(pasta/'donos'))

    def julgar(pp=p, dd=donos):
        hx = next(r for r in x if r[0] == 'heap')
        hp = next(r for r in pp if r[0] == 'heap')
        pares = memdiff.pares_heap('heap', hx[1], hx[2], hp[1], hp[2])
        return memdiff.contexto_charref(x, pp, lx, lp, pares, dd, layout)[1]

    intacto = julgar()
    assert len(intacto) == 2, 'a amostra deve ter os dois slots ainda sem modelo'
    syms = {q[-1]: int(q[0], 16) for l in lp if len(q := l.split()) >= 3}

    def palavra(a):
        return struct.unpack('>I', memdiff.ler_endereco(p, a, 4))[0]

    work = palavra(syms['gChrView'])
    slot = layout['ChrView']['slot']
    arq = work + slot[0] + layout['ChrViewSlot']['file'][0]
    arquivo = layout['ChrViewFile']
    buf = palavra(arq + arquivo['buf'][0])

    def estragar(a, valor):
        raw = struct.pack('>I', valor)
        out, achou = [], False
        for nome, base, dados in p:
            if base <= a and a+4 <= base+len(dados):
                o = a-base
                dados = dados[:o]+raw+dados[o+4:]
                achou = True
            out.append((nome, base, dados))
        assert achou, 'estrago fora do dump'
        return out

    for nome, a, valor in (
        ('tela', palavra(syms['gProgress'])+0x18, 59),
        ('carregamento', work+layout['ChrView']['loading'][0], 1),
        ('slot corrente', work+layout['ChrView']['cur'][0], work+slot[0]+1),
        ('arquivo carregado', arq+arquivo['size'][0], 4),
        ('id de arquivo', arq+arquivo['id'][0], 1),
        ('buffer deslocado', arq+arquivo['buf'][0], buf+4),
        ('primeira palavra', buf, 1),
    ):
        assert julgar(estragar(a, valor)) != intacto, 'aceitou '+nome
        print('RECUSOU '+nome)
    for nome, indice, valor in (
        ('tipo do trabalho', 0, 'Outro'),
        ('tamanho do trabalho', 1, bytes(layout['ChrView']['tamanho']-4)),
        ('dono do trabalho', 2, 'Outro_Init@outro.c:1'),
    ):
        dd = copy.deepcopy(donos)
        entrada = list(dd[work])
        entrada[indice] = valor
        dd[work] = tuple(entrada)
        assert julgar(dd=dd) != intacto, 'aceitou '+nome
        print('RECUSOU '+nome)
    assert julgar() == intacto
    print('TUDO CERTO: dois slots intactos; dez estragos recusados; restaurado conforme')


if __name__ == '__main__':
    main()
