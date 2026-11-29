#!/usr/bin/env python3
"""Teste de host (sem ISO) das cinco receitas _teste liberadas no modo normal (decisão 40, 1.2.0).

Entradas sintéticas com um conversor falso: a base recusa, a receita _teste converte (ou falha). Prova:
na lista, convertida em modo normal; fora da lista, recusada em modo normal; na lista com a receita _teste
falhando, recusada; no modo teste, o estado continua 'teste'. Três mutantes têm de ser acusados: a lista
aceitando qualquer caminho, o modo normal sem a lista e a lista passando sem conferir que a receita converteu.
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import bt4_censo_formatos as censo  # noqa: E402

CINCO = [(1, 1533), (1, 1568), (1, 1632), (1, 1667), (2, 2209)]
FORA = [(1, 1534), (1, 1569)]   # cenários vizinhos fora da lista
FIM = 2750
ORIGINAL = b'\x07' * 4096
CONVERTIDO = b'\x09' * 4096


class Falso:
    """Conversor falso: a base e a variante rebase recusam; as receitas _teste convertem, ou falham."""
    def __init__(self, teste_falha=False):
        self.teste_falha = teste_falha

    def converter(self, bruto, formato, rel):
        if formato.endswith('_teste') and not self.teste_falha:
            return CONVERTIDO, b'\x01' * len(bruto)
        raise ValueError(f'{formato}: recusa sintética')


def ler(rel):
    # metadados de contexto dos efeitos curtos demais: a base dos efeitos recusa sem a receita _teste
    return ORIGINAL if not rel.startswith('pzs4us2/009') else b''


def decidir(v, i, conv, **kw):
    return censo.decidir_entrada(ler, v, i, FIM, conv, **kw)


def exige(ok, msg):
    if not ok:
        raise AssertionError(msg)


def verificar():
    for v, i in CINCO:
        rel = f'pzs4us{v}/{i:05d}.bin'
        f, estado, _, dados = decidir(v, i, Falso())
        exige(estado == 'convertido' and dados == CONVERTIDO, f'{rel}: na lista devia converter, deu {estado}')
        f, estado, _, dados = decidir(v, i, Falso(teste_falha=True))
        exige(estado == 'recusado' and dados is None, f'{rel}: receita falhando devia recusar, deu {estado}')
        f, estado, _, dados = decidir(v, i, Falso(), teste=True)
        exige(estado == 'teste' and dados == CONVERTIDO, f'{rel}: modo teste devia dar teste, deu {estado}')
    for v, i in FORA:
        rel = f'pzs4us{v}/{i:05d}.bin'
        f, estado, _, dados = decidir(v, i, Falso())
        exige(estado == 'recusado' and dados is None, f'{rel}: fora da lista devia recusar, deu {estado}')
        f, estado, _, dados = decidir(v, i, Falso(), teste=True)
        exige(estado == 'teste', f'{rel}: o modo teste segue valendo para qualquer entrada, deu {estado}')
    # a lista explícita do chamador substitui a da release
    f, estado, _, _ = decidir(1, 1534, Falso(), liberadas=frozenset(['pzs4us1/01534.bin']))
    exige(estado == 'convertido', 'lista do chamador ignorada')
    exige(len(censo.LIBERADAS_TESTE) == 5, 'a lista da release tem de ter cinco entradas')


class Qualquer:
    def __contains__(self, _):
        return True

    def __len__(self):
        return 5


def mutante(nome, aplica):
    orig = (censo.LIBERADAS_TESTE, censo._tentar_teste)
    aplica()
    try:
        try:
            verificar()
        except AssertionError as e:
            print(f'  [mutante visto falhando] {nome}: {e}')
            return
        raise SystemExit(f'mutante {nome} NÃO foi acusado')
    finally:
        censo.LIBERADAS_TESTE, censo._tentar_teste = orig


def sem_conferir():
    original = censo._tentar_teste

    def mut(bruto, formato, rel, conversor, original_, normal=False):
        if normal and formato in censo.RECEITAS_TESTE:
            return formato, 'convertido', '', CONVERTIDO   # passa sem a receita ter convertido
        return original(bruto, formato, rel, conversor, original_, normal)
    censo._tentar_teste = mut


def main():
    verificar()
    print('  [ok] na lista converte, fora recusa, receita falhando recusa, modo teste igual')
    mutante('lista aceita qualquer caminho', lambda: setattr(censo, 'LIBERADAS_TESTE', Qualquer()))
    mutante('modo normal sem a lista', lambda: setattr(censo, 'LIBERADAS_TESTE', frozenset()))
    mutante('passa sem conferir que a receita converteu', sem_conferir)
    verificar()
    print('TESTE OK')


if __name__ == '__main__':
    main()
