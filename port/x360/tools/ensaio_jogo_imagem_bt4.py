#!/usr/bin/env python3
"""Piloto BT4 pela mesma imagem completa nas duas arquiteturas, dentro de ~/vez.sh.

Uso: ensaio_jogo_imagem_bt4.py menu|duelo|equipe IMAGEM.idx REFERENCIA SAIDA [--busca]
Com --busca (decisão 40, 11/11/2026), o IMAGEM.idx tem de se chamar bt4-x360.idx e o jogo não recebe BT3_ISO: o leitor do
produto faz a busca automática pelos nomes públicos na pasta da imagem (como no console, onde game: é a pasta do .xex) e
o ensaio exige no log a linha que diz qual imagem ele escolheu.
As builds x86/PPC precisam ser do HEAD limpo. Usa os comparadores existentes
de rastro e imagens. Não substitui o banco nem a conferência de memória.
"""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess

import headless

RAIZ = Path(__file__).resolve().parents[3]


def main(a):
    if a.busca and a.imagem.name != 'bt4-x360.idx':
        raise ValueError('--busca exige a imagem chamada bt4-x360.idx (partes bt4-x360.000, .001)')
    a.saida.mkdir(parents=True, exist_ok=False)
    carimbo = headless.carimbo()
    if subprocess.check_output(['git','status','--porcelain'],cwd=RAIZ).strip():
        raise ValueError('o ensaio exige HEAD limpo')
    for alvo in ('x86','ppc'):
        if (RAIZ/f'port/build/{alvo}/CARIMBO').read_text() != carimbo:
            raise ValueError('build de outra origem: '+alvo)
    # o leitor de roteiros junta o "inclui" com a pasta do roteiro: caminho absoluto não abre.
    # O boot.txt não inclui outro arquivo (conferido abaixo); a cópia fica ao lado do roteiro.
    boot = RAIZ/'port/x360/roteiros/boot.txt'
    if any(l.split('#')[0].split()[:1] == ['inclui'] for l in boot.read_text().splitlines()):
        raise ValueError('boot.txt passou a incluir outro arquivo: copiar a cadeia inteira')
    shutil.copy(boot, a.saida/'boot.txt')
    if a.modo == 'menu':
        roteiro = f'inclui boot.txt\nquadros 90\nmarca bt4_menu\nquadros 60\nfim\n'
        lista = 'titulo 16 tela 1\nmenu 16 marca bt4_menu\n'
    elif a.modo == 'duelo':
        roteiro = f'''inclui boot.txt
quadros 90
aperta BAIXO 3
aperta X ate tela 38
quadros 120
aperta X
quadros 40
aperta X
espera tela 39 max 600
quadros 150
repete ate luta max 4000
    aperta X
    quadros 60
volta
espera seq 3 max 4000
marca bt4_duelo
quadros 60
fim
'''
        lista = 'menu 16 tela 4\nduelo 16 marca bt4_duelo\n'
    else:
        roteiro = (RAIZ/'port/x360/roteiros/f9_equipe2.txt').read_text()
        roteiro = roteiro.replace('confere equipe 2 4 2','confere equipe 2 4 2\nmarca bt4_equipe\nquadros 30')
        roteiro = roteiro.replace('quadros 60\nfim','marca bt4_troca\nquadros 60\nfim')
        lista = 'equipe 16 marca bt4_equipe\ntroca 16 marca bt4_troca\n'
    r = (a.saida/'roteiro.txt').resolve()
    r.write_text(roteiro)
    (a.saida/'lista-imagens.txt').write_text(lista)
    resultados = {}
    for alvo in ('x86','ppc'):
        p = a.saida/alvo
        p.mkdir()
        (p/'saves').mkdir()
        (p/'lista.txt').write_text(lista)
        env = {k:v for k,v in os.environ.items() if not k.startswith('BT3_')}
        env.update(BT3_IMAGEM_TESTE='1',
                   BT3_DATA=str(a.saida.resolve()/'raiz-inexistente'), BT3_GS='1', BT3_GS_FROM='1000000000',
                   BT3_IMAGENS=str((p/'lista.txt').resolve()), BT3_IMAGENS_JANELA='8',
                   BT3_WIDE='1', BT3_SETTINGS='', BT3_SOUND_TICKS='1', BT3_NOMOVIE='1',
                   BT3_MENU_ITEM4='0', BT3_DESBLOQUEIO='1', BT3_ROTEIRO=str(r),
                   BT3_SAVES=str((p/'saves').resolve()), BT3_LEU='1', SEMMAPA='1')
        if a.busca:  # sem BT3_ISO: a busca pelos nomes públicos, na pasta que faz de game:
            env.update(BT3_ISO_BUSCA='1', TESTE_GAME=str(a.imagem.resolve().parent))
        else:
            env['BT3_ISO'] = str(a.imagem.resolve())
        if a.modo == 'equipe':
            # a fila rápida de carga usa o relógio do host (2 ms por atualização): x86 e qemu
            # divergem em vblanks. O passo legado dá quadros iguais (f9_equipes_imagens.sh).
            env.update(BT3_TAG_LEGACY_LOADING='1', BT3_DEMO='1', BT3_TAG_TEAM='1', BT3_TAG_PLAY='2', BT3_TAG_VIEWS='2', BT3_TAG_ROSTER='2,2')
        if alvo == 'x86':
            env['BT3_ISO_REFERENCIA'] = str(a.referencia.resolve())
        cmd = (['qemu-ppc'] if alvo == 'ppc' else [])+[str(RAIZ/f'port/build/{alvo}/bt3_{alvo}')]
        with (p/'output.txt').open('w') as f:
            try:
                rc = subprocess.run(cmd,cwd=RAIZ,env=env,stdout=f,stderr=subprocess.STDOUT,
                                    stdin=subprocess.DEVNULL,timeout=a.teto).returncode
            except subprocess.TimeoutExpired:
                rc = 124
        texto = (p/'output.txt').read_text(errors='replace')
        if rc == 0 and not any(l.startswith('roteiro: ') and ' fim vblank ' in l for l in texto.splitlines()):
            rc = 125
        if a.busca and rc == 0 and not any(l.startswith('iso: game:\\bt4-x360.idx;') for l in texto.splitlines()):
            rc = 126  # o leitor não escolheu a imagem pelo nome público
        resultados[alvo] = rc
        (p/'resultado.rc').write_text(str(rc)+'\n')
        with (p/'telas.txt').open('w') as f:
            subprocess.run(['python3','port/x360/tools/roteiros.py','telas',str(p/'output.txt')],
                           cwd=RAIZ,stdout=f,check=True)
        print(f'{a.modo} {alvo}: rc={rc}; log {p}/output.txt',flush=True)
    if not any(resultados.values()):
        comandos = [
            ['compara',str(a.saida/'x86/telas.txt'),str(a.saida/'ppc/telas.txt')],
            ['compara_imagens',str(a.saida/'lista-imagens.txt'),str(a.saida/'x86'),str(a.saida/'ppc'),
             '--saidas',str(a.saida/'x86/output.txt'),str(a.saida/'ppc/output.txt'),
             '--telas',str(a.saida/'x86/telas.txt')],
        ]
        for nome, cmd in zip(('rastro','imagens'),comandos):
            with (a.saida/(nome+'.txt')).open('w') as f:
                resultados[nome] = subprocess.run(['python3','port/x360/tools/roteiros.py']+cmd,
                                                  cwd=RAIZ,stdout=f,stderr=subprocess.STDOUT).returncode
    resumo = dict(modo=a.modo,carimbo=carimbo.strip(),resultados=resultados,
                  imagem=str(a.imagem.resolve()),referencia_x86=str(a.referencia.resolve()),
                  memoria=False,banco=False)
    (a.saida/'resumo.json').write_text(json.dumps(resumo,indent=2)+'\n')
    if any(resultados.values()):
        raise SystemExit('Piloto da imagem B14: falhou; julgar os logs, sem aceite da parte A')
    print('Piloto da imagem B14: tudo certo; rastro e duas imagens, memória e banco ainda pendentes')


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('modo',choices=('menu','duelo','equipe'))
    p.add_argument('imagem',type=Path); p.add_argument('referencia',type=Path)
    p.add_argument('saida',type=Path); p.add_argument('--teto',type=int,default=2400)
    p.add_argument('--busca',action='store_true',help='sem BT3_ISO: o leitor acha bt4-x360.idx pelo nome, na pasta da imagem')
    main(p.parse_args())
