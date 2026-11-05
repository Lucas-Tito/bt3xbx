#!/usr/bin/env python3
"""Inventário por função e ordem: linhas móveis, chamadas extras e conteúdo errado."""
import copy
import roteiros as r


def main():
    original = r.unpacks.levantar
    res, erros, funcs = original()
    esperado = r.lista_unpacks()
    deslocado = []
    for s, onde, f in res:
        pos, func = onde.split()
        arq, linha = pos.rsplit(':', 1)
        deslocado.append((s, f'{arq}:{int(linha) + 73} {func}', f))
    try:
        r.unpacks.levantar = lambda: (deslocado, erros, funcs)
        assert r.lista_unpacks() == esperado
        ruim = copy.copy(deslocado)
        ruim.append(next(q for q in ruim if q[0] != 'bpe-direto'))
        r.unpacks.levantar = lambda: (ruim, erros, funcs)
        try:
            r.lista_unpacks()
        except ValueError:
            pass
        else:
            raise AssertionError('chamada extra aceita')
        r.unpacks.levantar = original
        chave = next(iter(r.CONTEUDO))
        valor = r.CONTEUDO.pop(chave)
        try:
            try:
                r.lista_unpacks()
            except ValueError:
                pass
            else:
                raise AssertionError('conteúdo ausente aceito')
        finally:
            r.CONTEUDO[chave] = valor
    finally:
        r.unpacks.levantar = original
    print('inventário: linhas deslocadas iguais; chamada extra e conteúdo ausente recusados')


if __name__ == '__main__':
    main()
