#!/usr/bin/env python3
"""Exige contexto vivo dos retratos e recusa estragos em cópias da coleta real."""
import contextlib
import io
from pathlib import Path
import re
import struct
import sys
import tempfile

import layout_vivo
import memdiff
import memoria_retratos
import roteiros


def main():
    pasta, ex, ep = sys.argv[1:]
    pasta = Path(pasta)
    x, p = (memdiff.ler(str(pasta/(a+'.txt.dump'))) for a in ('hm', 'hq'))
    lx, lp = memdiff.nm(ex, False), memdiff.nm(ep, True)
    layout = layout_vivo.pareados((ex, ep))
    donos = memdiff.ler_donos(str(pasta/'donos'))
    texto = (pasta/'memdiff.txt').read_text()
    nomes = dict(re.findall(r'^marcas (heap#\d+) (\S+\.marcas):', texto, re.M))
    marcas = {n: (pasta/'marcas'/a).read_bytes() for n, a in nomes.items()}
    hx = next(r for r in x if r[0] == 'heap')

    def julgar(pp=p, dd=donos, mm=marcas, nn=nomes, ll=layout):
        hp = next(r for r in pp if r[0] == 'heap')
        pares = memdiff.pares_heap('heap', hx[1], hx[2], hp[1], hp[2])
        return memoria_retratos.caudas(x, pp, lx, lp, pares, dd, ll, mm, nn, memdiff.ler_endereco)

    intacto = julgar()
    assert len(intacto) == 2, 'precisa dos dois retratos vivos'
    sx, sp = ({q[-1]: int(q[0], 16) for l in ls if len(q := l.split()) >= 3} for ls in (lx, lp))

    def u32(regs, a, ordem):
        return struct.unpack(ordem+'I', memdiff.ler_endereco(regs, a, 4))[0]

    def alterar(a, valor):
        out, achou = [], False
        for nome, base, raw in p:
            if base <= a and a+4 <= base+len(raw):
                k = a-base
                raw = raw[:k]+struct.pack('>I', valor)+raw[k+4:]
                achou = True
            out.append((nome, base, raw))
        assert achou
        return out

    raiz = u32(p, sp['gBracket'], '>')
    rx = u32(x, sx['gBracket'], '<')
    prog = u32(p, sp['gProgress'], '>')
    tipo = layout['Bracket']
    buf = u32(p, raiz+tipo['imageRes'][0], '>')
    hp = next(r for r in p if r[0] == 'heap')
    pares = memdiff.pares_heap('heap', hx[1], hx[2], hp[1], hp[2])
    bloco = next(r for _, r in pares if r[0] in intacto and
                 struct.unpack_from('>I', r[2], 0x14)[0] == buf)
    for nome, addr, valor in (
        ('tela', prog+layout['ViewProgress']['mode'][0], 34),
        ('carregamento pendente', raiz+tipo['loadState'][0], 1),
        ('textura ausente', raiz+tipo['texVs'][0]+6*4, 0),
        ('raiz fora do heap', sp['gBracket'], 0x1000),
        ('ponteiro interior', raiz+tipo['imageRes'][0], buf+4),
        ('slots repetidos', raiz+tipo['imageRes'][0]+4, buf),
        ('bloco livre', bloco[1]+4, 0),
        ('pedido maior', bloco[1]+0x18, 0x20804),
        ('cabecalho inválido', bloco[1], 0),
    ):
        assert not julgar(pp=alterar(addr, valor)), 'aceitou '+nome
        print('RECUSOU '+nome)
    for nome, dd in (
        ('dono ausente', {a: d for a, d in donos.items() if a != rx}),
        ('outro dono', donos | {rx: (donos[rx][0], donos[rx][1], 'Outro_Init@menu_k_b.c:36')}),
    ):
        assert not julgar(dd=dd), 'aceitou '+nome
        print('RECUSOU '+nome)
    primeiro = next(iter(intacto))
    for nome, mm, nn in (
        ('marca curta', marcas | {primeiro: marcas[primeiro][:-4]}, nomes),
        ('arquivo BT4', marcas, nomes | {primeiro: 'pzs4us1_01820.bin@0x0#bpe.marcas'}),
        ('arquivo sem retrato', marcas, nomes | {primeiro: 'pzs3us1_00454.bin@0x0#bpe.marcas'}),
        ('conteudo ausente', {n: m for n, m in marcas.items() if n != primeiro}, nomes),
    ):
        assert not julgar(mm=mm, nn=nn), 'aceitou '+nome
        print('RECUSOU '+nome)
    linhas = ''.join(f'cauda retrato Bracket validada: {n} {a} [0x20560,0x20800)\n' for n, a in intacto.items())
    # A coleta antiga precisa falhar sem o novo contexto, inclusive com o mesmo tamanho.
    texto = re.sub(r'^cauda retrato Bracket validada:.*\n', '', texto, flags=re.M)
    with tempfile.TemporaryDirectory(prefix='retratos-negativos-', dir=Path.home()) as temp:
        arq = Path(temp)/'memdiff.txt'
        def aceita(t, tela=35):
            arq.write_text(t)
            with contextlib.redirect_stdout(io.StringIO()):
                return roteiros.memoria(arq, tela_fim=tela)
        assert not aceita(texto), 'coleta antiga não reproduz a falha'
        print('RECUSOU coleta sem contexto')
        assert aceita(linhas+texto), 'coleta com contexto não passou'
        for nome, t, tela in (
            ('outra tela', linhas+texto, 36),
            ('outro limite', linhas.replace('0x20560', '0x20564')+texto, 35),
            ('marca reprovada', linhas+texto.replace('conforme 132198, fora-do-formato 0',
                                                   'conforme 132197, fora-do-formato 1'), 35),
            ('teto excedido', linhas+texto.replace('igual-sem-inverter 168', 'igual-sem-inverter 169'), 35),
            ('classe proibida', linhas+texto.replace('igual-sem-inverter 168', 'u64 168'), 35),
            ('palavra diferente', linhas+texto.replace('igual-sem-inverter 168', 'diferente 168'), 35),
        ):
            assert not aceita(t, tela), 'aceitou '+nome
            print('RECUSOU '+nome)
        assert aceita(linhas+texto), 'restauração reprovou'
    assert julgar() == intacto
    print('CONFORME: dois retratos, conteúdo e teto preservados; restauração aprovada')


if __name__ == '__main__':
    main()
