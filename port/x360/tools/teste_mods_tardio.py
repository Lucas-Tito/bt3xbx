#!/usr/bin/env python3
"""Faz os julgadores de boot e cache falharem com cópias sabotadas do leitor."""
from pathlib import Path
import argparse
import subprocess
import tempfile

RAIZ=Path(__file__).resolve().parents[3]


def main(a):
    fonte=(RAIZ/'port/x360/conv/mods.c').read_text()
    alvos=[
        ('boot-com-payload','    if(pos!=p->total)goto fim;',
         '    {conv_u8 b; if(p->total && !Mod_Ler(p,0,&b,1))goto fim;}\n    if(pos!=p->total)goto fim;',
         'FALHA: boot leu payload'),
        ('sem-cache','    if(p->conferidas[k])return p->conferidas[k]==1;',
         '    if(0)return p->conferidas[k]==1;',None),
    ]
    fontes=[str(p) for p in sorted((RAIZ/'port/x360/conv').glob('*.c'))
            if p.name not in ('conv_tool.c','conv_jogo.c','mods.c')]
    with tempfile.TemporaryDirectory(prefix='mods-tardio-') as t:
        d=Path(t)
        for nome,de,para,mensagem in alvos:
            if fonte.count(de)!=1:raise ValueError(f'{nome}: alvo ausente ou duplicado')
            f=d/f'{nome}.c';f.write_text(fonte.replace(de,para));exe=d/nome
            subprocess.run(['gcc','-m32','-isystem','/usr/include/x86_64-linux-gnu','-D_GNU_SOURCE',
                '-D_FILE_OFFSET_BITS=64','-std=gnu89','-O2','-Wall','-Wextra','-Werror',
                '-Iport/x360/conv','port/x360/headless/teste_mods.c',str(f),*fontes,'-o',str(exe)],cwd=RAIZ,check=True)
            r=subprocess.run([str(exe),str(a.pacote),str(d),'usa','ler'],capture_output=True,text=True)
            if r.returncode!=5 or (mensagem and mensagem not in r.stderr):
                raise ValueError(f'{nome}: julgador não detectou sabotagem: {r.returncode}: {r.stdout}{r.stderr}')
            print(f'{nome}: julgador visto falhando com saída 5',flush=True)
    print('julgadores de boot e cache: tudo certo')


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--pacote',type=Path,required=True);a=p.parse_args()
    try:main(a)
    except (ValueError,subprocess.SubprocessError) as e:raise SystemExit(f'FALHA: {e}')
