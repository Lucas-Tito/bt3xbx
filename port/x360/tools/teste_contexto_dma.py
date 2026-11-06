#!/usr/bin/env python3
"""Recusa contexto DMA incorreto e conserva limites de comparação dos pacotes."""
import contextlib
import io
from pathlib import Path
import struct
import sys
import tempfile

import memdiff
import roteiros


def main():
    pasta, ex, ep, relatorio = sys.argv[1:]
    pasta = Path(pasta)
    x, p = (memdiff.ler(str(pasta/(a+'.txt.dump'))) for a in ('hm', 'hq'))
    lx, lp = memdiff.nm(ex, False), memdiff.nm(ep, True)
    hx = next(r for r in x if r[0] == 'heap')

    def julgar(pp=p):
        hp = next(r for r in pp if r[0] == 'heap')
        pares = memdiff.pares_heap('heap', hx[1], hx[2], hp[1], hp[2])
        return memdiff.contexto_dma(x, pp, lx, lp, pares)

    intacto = julgar()
    assert len(intacto) == 2, 'amostra precisa dos dois buffers completos'
    syms = {q[-1]: int(q[0], 16) for l in lp if len(q := l.split()) >= 3}

    def u32(a):
        return struct.unpack('>I', memdiff.ler_endereco(p, a, 4))[0]

    def alterado(a, valor):
        out, achou = [], False
        for nome, base, raw in p:
            if base <= a and a+4 <= base+len(raw):
                o = a-base
                raw = raw[:o]+struct.pack('>I', valor)+raw[o+4:]
                achou = True
            out.append((nome, base, raw))
        assert achou
        return out

    for nome, a, valor in (
        ('tamanho', syms['gDmaBufSize'], u32(syms['gDmaBufSize'])+4),
        ('limite', syms['gDmaBufEnd'], u32(syms['gDmaBufEnd'])-4),
        ('buffer desalinhado', syms['gDmaBuf'], u32(syms['gDmaBuf'])+4),
        ('ponteiro fora do heap', syms['gDmaBuf'], 0x1000),
    ):
        try:
            julgar(alterado(a, valor))
        except ValueError:
            print('RECUSOU '+nome)
        else:
            raise AssertionError('aceitou '+nome)
    # Os buffers completos de 16 MiB usam os mesmos tetos e formas do caso antigo.
    texto = Path(relatorio).read_text()
    marcas = ''.join(f'pacote DMA validado: {nome} capacidade {n:#x}\n' for nome, n in intacto.items())
    texto = marcas+texto
    primeiro = next(iter(intacto))
    with tempfile.TemporaryDirectory(prefix='dma-negativos-', dir=Path.home()) as temp:
        arq = Path(temp)/'memdiff.txt'
        def aceita(conteudo):
            arq.write_text(conteudo)
            with contextlib.redirect_stdout(io.StringIO()):
                return roteiros.memoria(arq, tela='ponto_combate')
        assert aceita(texto), 'relatório intacto não passou'
        assert not aceita(texto.replace(marcas, '')), 'aceitou sem testemunho DMA'
        assert not aceita(texto.replace(f'{primeiro} capacidade 0x1000000',
                                       f'{primeiro} capacidade 0x1000004')), 'aceitou capacidade falsa'
        linhas = texto.splitlines()
        inicio = next(i for i, l in enumerate(linhas) if l.startswith('região '+primeiro+' '))
        mudadas = linhas.copy()
        mudadas[inicio] = mudadas[inicio].replace('; ', ', u64 1; ', 1)
        assert not aceita('\n'.join(mudadas)), 'aceitou largura de GPU proibida'
        trecho = next(i for i in range(inicio+1, len(linhas)) if '+24 ' in linhas[i])
        mudadas = linhas.copy()
        mudadas[trecho] = mudadas[trecho].replace('+24 ', '+20 ', 1)
        assert not aceita('\n'.join(mudadas)), 'aceitou forma fora dos campos sem leitor'
        assert aceita(texto)
    print('TUDO CERTO: contexto, capacidade, largura e forma adulterados recusados; intacto/restaurado conformes')


if __name__ == '__main__':
    main()
