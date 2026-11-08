#!/usr/bin/env python3
"""Vê a preparação incompleta das globais falhar antes de iniciar o GDB."""
from pathlib import Path
import subprocess
import sys
import tempfile

from campos import fontes_das_globais


def main():
    ferramenta = Path(__file__).with_name('campos.py').resolve()
    with tempfile.TemporaryDirectory(prefix='bt4-campos-', dir=Path.home()) as tmp:
        raiz = Path(tmp)
        esqueleto = raiz / 'port/data'
        dados = raiz / 'port/build/gen/data'
        esqueleto.mkdir(parents=True)
        for nome in ('primeiro.data.s', 'segundo.bss.s'):
            (esqueleto / nome).write_text('.section .data\n')

        def recusa(nome):
            r = subprocess.run([sys.executable, str(ferramenta), '--globais',
                                'programa-inexistente', 'saida'], cwd=raiz,
                               capture_output=True, text=True)
            assert r.returncode != 0, nome
            assert 'tabelas das globais ausentes ou incompletas' in r.stderr, r.stderr
            assert 'gen_data.py --asm asm' in r.stderr, r.stderr
            assert not list(raiz.glob('saida*')), 'criou saída sem preparação válida'
            print('recusado antes do GDB: ' + nome)

        recusa('diretório ausente')
        dados.mkdir(parents=True)
        recusa('diretório vazio')
        for fonte in esqueleto.iterdir():
            (dados / fonte.name).write_text(fonte.read_text())

        def positivo():
            assert {p.name for p in fontes_das_globais(dados, esqueleto)} == {
                p.name for p in esqueleto.iterdir()}

        positivo()
        arquivo = dados / 'segundo.bss.s'
        conteudo = arquivo.read_text()
        arquivo.unlink()
        recusa('uma tabela faltante')
        arquivo.write_text(conteudo)
        positivo()
        extra = dados / 'antiga.data.s'
        extra.write_text('.section .data\n')
        recusa('tabela extra de outra preparação')
        extra.unlink()
        positivo()
    print('== tudo certo: quatro preparações recusadas e restauração')


if __name__ == '__main__':
    main()
