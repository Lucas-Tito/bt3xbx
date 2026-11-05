#!/usr/bin/env python3
"""Recusa símbolos de lobby ou rede Tag Team na tabela nm de uma build local.

Uso: nm PROGRAMA > simbolos.txt; sem_online.py simbolos.txt
Não substitui a seleção de fontes nem prova ausência de sockets de outros módulos.
"""
from pathlib import Path
import re,sys
PADRAO=re.compile(r'\b(?:TagNet_|TagOnline_|TagLobby_|TagLobbyMenu_|TagLobbyRoster_)\w+\b')
def conferir(texto):
    return sorted(set(PADRAO.findall(texto)))
if __name__=='__main__':
    nomes=conferir(Path(sys.argv[1]).read_text())
    if nomes:
        print('FALHA: símbolos online na build local: '+', '.join(nomes));sys.exit(1)
    print('Sem símbolos de lobby ou rede Tag Team: tudo certo')
