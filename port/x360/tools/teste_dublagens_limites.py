#!/usr/bin/env python3
"""Limites de AFS, origem FATX e avisos multilíngues, com mutantes em cópias privadas."""
from pathlib import Path
import hashlib
import os
import subprocess
import struct
import convert_iso as pc
from teste_iso_console import compilar
from teste_conversor_mods import rodar,exigir
from dublagens_casos import carregar
casos=carregar('limites')
m1,m2,ic,cm=casos['mod1'],casos['mod2'],casos['indices'],casos['comum']
import argparse
a=argparse.ArgumentParser(description=__doc__)
a.add_argument('--trabalho',type=Path,required=True)
a.add_argument('--isos',type=Path,default=Path('/srv/bt3/dados/iso'))
a.add_argument('--dados-mod1',type=Path,required=True)
args=a.parse_args()
p=args.trabalho.resolve()
pc.exigir(not p.is_relative_to(pc.RAIZ), 'o trabalho precisa ficar fora do repositório')
p.mkdir()
exe=compilar(p/'host')
# Inventário C real com leitura de 64 bits, antes de converter os conteúdos.
fonte=p/'inventario.c'
fonte.write_text('''#define _FILE_OFFSET_BITS 64
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "iso_imagem.h"
static int ler(void *ctx,int qual,conv_u64 pos,void *b,unsigned n) {
 FILE *f=(FILE *)ctx;(void)qual;return !fseeko(f,pos,SEEK_SET) && fread(b,1,n,f)==n;
}
int main(int argc,char **argv) {
 IsoImagem im;char erro[256];FILE *f;int ok;
 if(argc!=2)return 2;
 f=fopen(argv[1],"rb");if(!f)return 2;
 memset(&im,0,sizeof(im));fseeko(f,0,SEEK_END);im.tamanho=ftello(f);im.ctx=f;im.ler=ler;
 im.entradas=(ImEntrada *)malloc(IM_MAX_ENTRADAS*sizeof(ImEntrada));
 if(!im.entradas)return 2;
 ok=IsoImagem_Inventariar(&im,erro,sizeof(erro));
 printf("%s; entradas=%u\\n",erro,im.n);free(im.entradas);fclose(f);return !ok;
}
''')
fontes=[str(f) for f in Path('port/x360/conv').glob('*.c') if f.name not in ['conv_tool.c','conv_jogo.c']]
inv=p/'inventario'
subprocess.run(['gcc','-std=gnu89','-O2','-Iport/x360/conv',str(fonte),*fontes,'-o',str(inv)],check=True)
for iso,m in [('mod1',m1),('mod2',m2)]:
 origem=args.isos/(iso+'.iso')
 rodar([inv,origem],p/(iso+'-inventario.log'),contem=f"entradas={m['entradas']}")
 dest=p/iso;dest.mkdir()
 texto=rodar([exe,origem],p/(iso+'-host.log'),m['retorno'],dict(os.environ,TESTE_GAME=str(dest)),
             m['contem'])
 if m['retorno']:
  exigir(not list(dest.iterdir()),'recusa deixou saída')
 else:
  # A origem cabe no arquivo do console (menos de 4 GiB) e não é a USA: o instalador híbrido converte e publica uma
  # imagem só, com o rodapé do piloto no fim e o hash gravado igual ao do arquivo publicado.
  saida=sorted(x.name for x in dest.iterdir())
  exigir(saida==['bt3-x360.iso'],f'{iso}: a conversão devia publicar só bt3-x360.iso, e saiu {saida}')
  img=dest/'bt3-x360.iso';tam=img.stat().st_size
  exigir(tam%2048==0 and tam>origem.stat().st_size,f'{iso}: tamanho da imagem híbrida inválido: {tam}')
  with img.open('rb') as f:
   f.seek(tam-512);exigir(f.read(16)==b'BT3HIB-PILOTO\0\0\0','rodapé do piloto ausente')
  h=hashlib.sha256()
  with img.open('rb') as f:
   while blk:=f.read(8<<20):h.update(blk)
  exigir(f'SHA256 saída {h.hexdigest()}' in texto,f'{iso}: o hash do diário não é o do arquivo publicado')
  img.unlink()
# A cópia esparsa só guarda os metadados necessários: não é uma ISO utilizável.
origem=args.isos/(ic['iso']+'.iso');copia=p/'indices.iso'
with origem.open('rb') as f,copia.open('w+b') as g:
 g.truncate(origem.stat().st_size)
 # Copiar até o começo dos AFS inclui descritores, diretórios, executáveis e CNF.
 prefixo=pc.ler(f,0,8*1024*1024);g.write(prefixo)
 # Localizar os três AFS pelos registros ISO, copiando suas tabelas completas.
 afs=[]
 for i in range(3):
  k=prefixo.index(f'PZS3US{i}.AFS;1'.encode())-33
  a=struct.unpack_from('<I',prefixo,k+2)[0]*2048
  n=struct.unpack_from('<I',pc.ler(f,a,8),4)[0]
  b=pc.ler(f,a,16+n*8);g.seek(a);g.write(b);afs.append(a)
 for nome in ['SLUS_216.78','DBZP.BIN']:
  k=prefixo.index((nome+';1').encode())-33
  a=struct.unpack_from('<I',prefixo,k+2)[0]*2048;t=struct.unpack_from('<I',prefixo,k+10)[0]
  g.seek(a);g.write(pc.ler(f,a,t))
rodar([inv,copia],p/'copia-valida.log',contem=f"entradas={m2['entradas']}")
with copia.open('rb') as f:pc.inventario(f)
# A contagem acima da da USA passou a valer (entradas extras cruas, 959ca933); a que recusa é a abaixo dela: o AFS1 da USA
# tem 3399 entradas e uma tabela menor não alcança os ids que o executável pede.
for nome,pos,novo in [('contagem',afs[1]+4,struct.pack('<I',3398)),
                       ('extra-limite',afs[1]+8+ic['extra']*8,struct.pack('<I',0xffffffff)),
                       ('extra-sobreposta',afs[1]+8+ic['extra']*8,struct.pack('<II',16,32))]:
 with copia.open('r+b') as f:f.seek(pos);velho=f.read(len(novo));f.seek(pos);f.write(novo)
 try:
  rodar([inv,copia],p/(nome+'-c.log'),1,contem='AFS inválido')
  try:
   with copia.open('rb') as f:pc.inventario(f)
  except ValueError as e:print(nome,'Python recusou:',e,flush=True)
  else:raise ValueError('Python aceitou índices estragados')
 finally:
  with copia.open('r+b') as f:f.seek(pos);f.write(velho)
copia.unlink()
# Um mutante remove a guarda de tamanho; deve ser acusado pelo mesmo ensaio de recusa.
s=Path('port/x360/src/iso_instalar.c').read_text();alvo='if(c.total>((conv_u64)0xffffffffU))'
exigir(alvo in s,'alvo do mutante ausente');m=p/'mutante.c';m.write_text(s.replace(alvo,'if(0)'))
ruim=compilar(p/'mutante',adaptador=m);dest=p/'mutante-saida';dest.mkdir()
try:
 rodar([ruim,args.isos/'mod1.iso'],p/'mutante-limite.log',m1['retorno'],dict(os.environ,TESTE_GAME=str(dest)), m1['contem'])
except ValueError:
 # Sem a guarda, a Latino (mais de 4 GiB) já não para na conversão: o híbrido a converte (resultado 0) e grava as
 # partes. Foi só a guarda que a recusou com 7 no caso normal, e é isso que o mutante prova.
 exigir('resultado: 0' in (p/'mutante-limite.log').read_text(), 'o mutante falhou por motivo inesperado')
 print('verificador de tamanho viu o mutante sem guarda falhar',flush=True)
else:raise ValueError('ensaio aceitou mutante sem guarda')
print('limites e recusas: tudo certo',flush=True)

# O pacote comum multilíngue mantém as posições lidas pelo jogo.
tool=p/'host/selo/conv_tool';origem=args.dados_mod1;nome=cm['nome']
saida=p/'saida';saida.mkdir(exist_ok=True)
rodar([tool,'--icones360','--saida',saida,origem,nome],p/'positivo.log',contem='(100.0%)')
original=(origem/nome).read_bytes();b=(saida/nome).read_bytes()
n=struct.unpack_from('<I',original)[0];ini=struct.unpack_from('<I',original,48)[0]
# Avisos extras têm a mesma leitura u16 dos avisos existentes, sem misturar o índice de outro idioma.
exigir(n==cm['n'] and len(original)==len(b),'tamanho ou contagem diferente')
exigir(b[ini:]==b''.join(original[i:i+2][::-1] for i in range(ini,len(original),2)),'avisos extras diferentes')
ruim=p/'ruim'/nome;ruim.parent.mkdir(parents=True,exist_ok=True)
for caso,pos,valor in [('contagem',0,struct.pack('<I',cm['n']-1)),('indice',4,struct.pack('<I',16))]:
 c=bytearray(original);c[pos:pos+len(valor)]=valor
 if caso=='contagem':struct.pack_into('<I',c,cm['n']*4,len(c))
 ruim.write_bytes(c)
 rodar([tool,p/'ruim',nome],p/(caso+'.log'),1,contem=cm['contem_contagem'] if caso=='contagem' else 'dentro da tabela')
# O censo tem de acusar uma extração divergente antes de avaliar conversores.
from teste_dublagens import censo
ruim=p/'extracao'/cm['nome_censo'];ruim.parent.mkdir(parents=True,exist_ok=True)
with (args.isos/'mod1.iso').open('rb') as f:
 import convert_iso as pc
 ix=pc.inventario(f);b=bytearray(pc.ler(f,*ix[cm['nome_censo']]));b[0]^=1;ruim.write_bytes(b)
try:censo(args.isos/'mod1.iso',p/'extracao',tool,p/'nao-publicar.json')
except ValueError as e:exigir('extração diferente' in str(e),'recusou por outro motivo');print('censo recusou cópia estragada',flush=True)
else:raise ValueError('censo aceitou extração corrompida')
print('comum4: tudo certo',flush=True)
