#!/usr/bin/env python3
"""Executa a tela C++ real; cada mutante precisa compilar e falhar na execução."""
from pathlib import Path
import subprocess
import tempfile
import re
import sys
import argparse

RAIZ=Path(__file__).resolve().parents[3]
FONTE=RAIZ/'port/x360/src/f2/mods_tela.cpp'


def compilar(pasta,fonte,arquitetura):
    exe=pasta/'tela'
    cc,flags=('powerpc-linux-gnu-g++',['-static','-fsigned-char']) if arquitetura=='ppc' else ('g++',[])
    subprocess.run([cc,*flags,'-std=c++03','-O2','-Wall','-Wextra','-Werror','-Wno-unused-function',
                    '-Iport/x360/src/teste_instalar/ui','-Iport/x360/src','-Iport/x360/src/f2',
                    '-Iport/x360/conv',str(fonte),'port/x360/src/teste_instalar/ui/teste_mods_tela.cpp',
                    '-o',str(exe)],cwd=RAIZ,check=True)
    return exe


def rodar(exe,caso,rc=0,prefixo=()):
    r=subprocess.run([*prefixo,str(exe),caso],capture_output=True,text=True)
    if r.returncode!=rc or (rc and 'FALHA:' not in r.stderr):
        raise ValueError(f'{caso}: {r.returncode}: {r.stdout}{r.stderr}')
    print(f'{caso}: saída {rc}',flush=True)


def textos(fonte=None):
    fonte=fonte if fonte is not None else (RAIZ/'port/x360/conv/mods.h').read_text()
    aprovado=('WARNING: unconverted mod files detected. This game is loading files that were not converted or verified for Xbox 360. '
              'Crashes, freezes and broken saves are likely. Do not report problems from this setup on the official bt3xbx repo. Press A to continue.')
    if re.search(r'#define MOD_SOLTO_AVISO "([^"]*)"',fonte)[1]!=aprovado:
        raise ValueError('texto aprovado alterado')
    return aprovado


def main(arquitetura):
    textos()
    prefixo=['qemu-ppc'] if arquitetura=='ppc' else []
    with tempfile.TemporaryDirectory(prefix='mods-tela-') as tmp:
        d=Path(tmp);exe=compilar(d,FONTE,arquitetura)
        ruim=d/'texto.h';ruim.write_text((RAIZ/'port/x360/conv/mods.h').read_text().replace('Crashes, freezes','Falhas, freezes'))
        r=subprocess.run([sys.executable,__file__,'--texto',str(ruim)],capture_output=True,text=True)
        if r.returncode!=1 or 'texto aprovado alterado' not in r.stderr:raise ValueError('verificador aceitou texto errado')
        print('verificador do texto visto falhando: texto aprovado alterado',flush=True)
        for c in ('nenhum','visto','soltos','pacote','ambos','outra-porta','outra-base','recusado','sem-thread'):
            rodar(exe,c,prefixo=prefixo)
        for i,(de,para,caso) in enumerate([
            ('if(!Mods360_Ativo())return 1;','if(0)return 1;','nenhum'),
            ('0xffff3030U','TELA_TEXTO','soltos'),
            ('!(anterior[p]&XINPUT_GAMEPAD_A)','!(anterior[p]&0)','soltos'),
            ('Mods360_Confirmar();','(void)0;','soltos'),
            ('dev->Present(NULL,NULL,NULL,NULL);','(void)0;','visto'),
            ('if(avisos&2)','if(0)','soltos'),
            ('if(avisos&1)','if(0)','pacote'),
        ]):
            p=d/str(i);p.mkdir();f=p/'mods_tela.cpp'
            if de not in FONTE.read_text():raise ValueError('mutação não encontrou alvo')
            f.write_text(FONTE.read_text().replace(de,para));rodar(compilar(p,f,arquitetura),caso,1,prefixo)
    print('telas de mods: tudo certo',flush=True)


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__+' Na PPC, chamar pelo ~/vez.sh.')
    p.add_argument('--arquitetura',choices=['x86','ppc'],default='x86')
    p.add_argument('--texto',type=Path);a=p.parse_args()
    try:
        if a.texto:textos(a.texto.read_text())
        else:main(a.arquitetura)
    except (ValueError,subprocess.SubprocessError) as e:raise SystemExit(f'FALHA: {e}')
