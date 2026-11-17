#!/usr/bin/env python3
"""Mede Mod_Abrir anterior/atual com 29 mil entradas e mais de 2 GiB, fora do git.

preparar gera as entradas OPACO de amostra da ISO própria, não um pacote jogável.
medir --arquitetura ppc precisa ser chamado pelo ~/vez.sh.
"""
from pathlib import Path
import argparse
import hashlib
import json
import re
import struct
import subprocess
import sys

RAIZ=Path(__file__).resolve().parents[3]
sys.path.insert(0,str(RAIZ/'port/x360/tools'))
from teste_mods_caminho import exigir,identidade


def preparar(a):
    d=a.trabalho;d.mkdir(parents=True,exist_ok=True)
    p=d/'grande';p.mkdir()
    b=bytearray((a.pacote/'bt3-mods.idx').read_bytes()[:160])
    n,tam=29000,74240;total=n*tam
    with a.iso.open('rb') as f:
        f.seek(1024*1024);amostra=f.read(tam)
    exigir(len(amostra)==tam,'ISO curta')
    h=hashlib.sha256(amostra).digest()
    struct.pack_into('<6I',b,16,1,288,n,1,0xfff00000,1);struct.pack_into('<Q',b,40,total)
    with (p/'bt3-mods.000').open('wb') as f:
        for i in range(n):
            e=bytearray(288);nome=f'disc/DATA/C{i:05}.DAT'.encode();e[:len(nome)]=nome
            struct.pack_into('<IIQII',e,128,0,i,i*tam,tam,3)
            e[176:208]=e[208:240]=h;e[240:272]=identidade(e);b+=e;f.write(amostra)
    b[112:144]=bytes(32);b[112:144]=hashlib.sha256(b).digest();(p/'bt3-mods.idx').write_bytes(b)
    (d/'dados.json').write_text(json.dumps(dict(entradas=n,tamanho_entrada=tam,bytes=total,indice=len(b),
        origem=str(a.iso),sha256_amostra=h.hex(),base=a.base),indent=2)+'\n')
    antigo=d/'mods-anterior.c'
    antigo.write_bytes(subprocess.check_output(['git','show',a.base+':port/x360/conv/mods.c'],cwd=RAIZ))
    conv=sorted((RAIZ/'port/x360/conv').glob('*.c'))
    conv=[str(p) for p in conv if p.name not in ('conv_tool.c','conv_jogo.c','mods.c')]
    for arq,cc,flags in [('x86','gcc',['-m32','-isystem','/usr/include/x86_64-linux-gnu']),
                         ('ppc','powerpc-linux-gnu-gcc',['-static','-fsigned-char'])]:
        for fase,fonte in [('antes',antigo),('depois',RAIZ/'port/x360/conv/mods.c')]:
            subprocess.run([cc,*flags,'-D_GNU_SOURCE','-D_FILE_OFFSET_BITS=64','-std=gnu89','-O2',
                '-Wall','-Wextra','-Werror','-Wdeclaration-after-statement','-Iport/x360/conv',
                'port/x360/headless/teste_mods_boot.c',str(fonte),*conv,'-o',str(d/f'{fase}-{arq}')],cwd=RAIZ,check=True)
    print(f'pacote grande: {total} bytes, {n} entradas; preparo: tudo certo',flush=True)


def julgar(texto,esperado):
    m=re.fullmatch(r'resultado=1 entradas=29000 bytes=(\d+) segundos=([\d.]+)\n',texto)
    exigir(m is not None,'medição recusada ou saída incompleta')
    exigir(int(m[1])==esperado,'E/S diferente do esperado no boot')
    return dict(bytes=int(m[1]),segundos=float(m[2]))


def medir(a):
    d=a.trabalho;dados=json.loads((d/'dados.json').read_text());r={}
    for fase in ('antes','depois'):
        cmd=[str(d/f'{fase}-{a.arquitetura}'),str(d/'grande')]
        if a.arquitetura=='ppc':cmd.insert(0,'qemu-ppc')
        p=subprocess.run(cmd,capture_output=True,text=True)
        (d/f'{fase}-{a.arquitetura}.log').write_text(p.stdout+p.stderr)
        exigir(p.returncode==0,f'{fase}: saída {p.returncode}: {p.stderr}')
        esperado=160+dados['indice']+(dados['bytes'] if fase=='antes' else 0)
        r[fase]=julgar(p.stdout,esperado)
        print(f'{fase} {a.arquitetura}: {p.stdout.strip()}',flush=True)
        # O julgador precisa recusar uma cópia com E/S adulterada.
        try:julgar(p.stdout.replace(f'bytes={esperado}',f'bytes={esperado+1}'),esperado)
        except ValueError:print('julgador visto recusando E/S adulterada',flush=True)
        else:raise ValueError('julgador aceitou E/S adulterada')
    (d/f'medida-{a.arquitetura}.json').write_text(json.dumps(r,indent=2)+'\n')
    print('custo do pacote: tudo certo',flush=True)


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('acao',choices=['preparar','medir']);p.add_argument('--trabalho',type=Path,required=True)
    p.add_argument('--pacote',type=Path);p.add_argument('--iso',type=Path,default=Path('/srv/bt3/dados/iso/bt3.iso'))
    p.add_argument('--base',default='9c7b2af0abe81ecc0b2bfff51671a1d8747bf722')
    p.add_argument('--arquitetura',choices=['x86','ppc'],default='x86');a=p.parse_args()
    exigir(not a.trabalho.resolve().is_relative_to(RAIZ),'dados precisam ficar fora do repositório')
    try:{'preparar':preparar,'medir':medir}[a.acao](a)
    except (ValueError,subprocess.SubprocessError) as e:raise SystemExit(f'FALHA: {e}')
