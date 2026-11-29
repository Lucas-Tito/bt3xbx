"""Casos dos testes teste_dublagens_*: ids de arquivo e resultados esperados de ISOs de mod, fora do repositório.

O JSON de casos mora fora do repo (`BT3_DUBLAGENS_CASOS`, ou `~/.config/bt3xbx/dublagens_casos.json`) e tem uma
seção por teste, com os rótulos de ISO como chaves ("mod1", "mod2"; a USA fica no código, é a do jogo normal):

    {"fins": {"mod1": {"ids": [..]}, "mod2": {"ids": [..], "antes": 1}}, "bancos": {...}}

O formato de cada seção é de cada teste (o que ele precisa para comparar). Sem o JSON, ou sem a seção do teste, o
teste não roda: diz que PULOU e por quê, e sai com 0 (nunca imprime "tudo certo", que seria prova de nada).
"""
import json
import os
import sys
from pathlib import Path

PADRAO = Path.home() / '.config/bt3xbx/dublagens_casos.json'


def caminho():
    return Path(os.environ.get('BT3_DUBLAGENS_CASOS') or PADRAO)


def pular(nome, motivo):
    print(f'PULADO ({nome}): {motivo}. Este teste só vale com os casos das ISOs de mod; '
          f'não prova nada sem eles.', flush=True)
    sys.exit(0)


def carregar(nome):
    """A seção `nome` do JSON de casos; sem o JSON ou sem a seção, pula o teste (sai 0 com aviso)."""
    c = caminho()
    if not c.is_file():
        pular(nome, f'falta o JSON de casos ({c}; defina BT3_DUBLAGENS_CASOS)')
    try:
        todos = json.loads(c.read_text())
    except ValueError as e:
        # JSON estragado não é "pulou": é erro de quem montou os casos
        sys.exit(f'{nome}: o JSON de casos {c} não lê: {e}')
    if nome not in todos:
        pular(nome, f'o JSON de casos {c} não tem a seção {nome!r}')
    return todos[nome]
