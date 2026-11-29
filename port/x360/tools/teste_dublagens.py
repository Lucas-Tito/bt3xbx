#!/usr/bin/env python3
"""Inventário e censo individual de uma dublagem fornecida pelo usuário.

Não aprova a ISO: grava cada recusa, inclusive as posteriores à primeira do instalador.
Todo dado extraído e toda saída ficam na pasta privada indicada, fora do repositório.
"""
import argparse
import json
from pathlib import Path
import subprocess
import convert_iso as pc


def censo(iso, dados, tool, saida):
    pc.exigir(not dados.resolve().is_relative_to(pc.RAIZ), 'os dados precisam ficar fora do repositório')
    with iso.open('rb') as f:
        entradas = pc.inventario(f)
        nomes = pc.selecionados(str(tool), entradas)
        for nome, regiao in entradas.items():
            arquivo = dados / nome
            arquivo.parent.mkdir(parents=True, exist_ok=True)
            if arquivo.exists():
                pc.exigir(arquivo.read_bytes() == pc.ler(f, *regiao), f'extração diferente: {nome}')
            else:
                arquivo.write_bytes(pc.ler(f, *regiao))
    resultados = []
    for nome in nomes:
        r = subprocess.run([str(tool), str(dados), nome], capture_output=True, text=True)
        texto = r.stdout + r.stderr
        pc.exigir(r.returncode in (0, 1), f'conversor interrompido em {nome}: {r.returncode}')
        pc.exigir(texto.startswith(nome + ': ') and '; cobertura ' in texto,
                  f'resultado ausente em {nome}')
        if not r.returncode:
            pc.exigir('(100.0%)' in texto and ': convertido;' in texto, f'cobertura incompleta: {nome}')
        resultados.append({'nome': nome, 'codigo': r.returncode, 'resultado': texto.strip()})
    resumo = {'iso': iso.name, 'entradas': len(entradas), 'conversores': len(nomes),
              'aceitas': sum(x['codigo'] == 0 for x in resultados),
              'recusadas': sum(x['codigo'] != 0 for x in resultados), 'resultados': resultados}
    saida.write_text(json.dumps(resumo, ensure_ascii=False, indent=2) + '\n')
    print(f"{iso.name}: {resumo['aceitas']} aceitas, {resumo['recusadas']} recusadas de {len(nomes)}; "
          'censo encerrado, sem aprovação da ISO', flush=True)


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('iso', type=Path)
    p.add_argument('--dados', type=Path, required=True)
    p.add_argument('--conv-tool', type=Path, required=True)
    p.add_argument('--saida', type=Path, required=True)
    a = p.parse_args()
    pc.exigir(not a.saida.exists(), 'o relatório já existe')
    a.saida.parent.mkdir(parents=True, exist_ok=True)
    censo(a.iso, a.dados, a.conv_tool, a.saida)
