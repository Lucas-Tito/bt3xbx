#!/usr/bin/env python3
"""Entradas extras do AFS: a regra genérica do inventário (C e Python), com cópias sintéticas da USA.

Regra: entradas além da contagem da USA (1, 3399, 65201), em qualquer volume, ficam cruas, com os limites validados e
sem deslocar os ids; o AFS2 não passa de 70000 entradas. A imagem sintética guarda só o necessário para o inventário
(descritor, diretórios, SLUS, DBZP, CNF e as tabelas dos AFS, esparsa): não é uma ISO utilizável.

  teste_afs_extras.py --trabalho PASTA [--iso bt3.iso] [--conversor conversor-bt3]

Aceitas: a USA sem extras; a USA com uma entrada extra no fim de cada volume; só no AFS0; só no AFS2 (69999 e 70000
entradas). Recusadas: contagem abaixo da USA, AFS2 com 70001, extra com limite estourado, extra sobreposta a outra,
tabela de nomes com tamanho errado. Cada recusa tem de ser acusada pelo C e pelo Python.

Com --conversor (o programa C de PC, construir_conversor_pc.sh), cada imagem aceita também passa pela instalação híbrida
inteira: o conversor tem de sair com 0 e a imagem que ele grava tem de ser aberta pela validação do manifesto
(Hb_Abrir roda no fim da instalação), com as entradas extras de cada volume no manifesto. A imagem sintética é de zeros
(esparsa), então todo arquivo de formato conhecido sai CRU_LE e os demais OPACO: o que se prova é a regra de posição
das extras no manifesto, não a conversão.
"""
from pathlib import Path
import argparse
import shutil
import struct
import subprocess
import convert_iso as pc

SETOR = 2048
USA = (1, 3399, 65201)
a = argparse.ArgumentParser(description=__doc__)
a.add_argument('--trabalho', type=Path, required=True)
a.add_argument('--iso', type=Path, default=Path('/srv/bt3/dados/iso/bt3.iso'))
a.add_argument('--conversor', type=Path, help='o conversor de PC: junta a instalação híbrida às imagens aceitas')
a.add_argument('--so', action='append', default=[], help='só este caso (repetível; para diagnóstico)')
args = a.parse_args()
p = args.trabalho.resolve()
pc.exigir(not p.is_relative_to(pc.RAIZ), 'o trabalho precisa ficar fora do repositório')
p.mkdir()

fonte = p / 'inventario.c'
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
fontes = [str(f) for f in Path('port/x360/conv').glob('*.c') if f.name not in ['conv_tool.c', 'conv_jogo.c']]
inv = p / 'inventario'
subprocess.run(['gcc', '-std=gnu89', '-O2', '-Iport/x360/conv', str(fonte), *fontes, '-o', str(inv)], check=True)


def c(imagem):
    r = subprocess.run([str(inv), str(imagem)], capture_output=True, encoding='utf-8')
    return r.returncode, r.stdout.strip()


def py(imagem):
    try:
        with imagem.open('rb') as f:
            return True, len(pc.inventario(f))
    except ValueError as e:
        return False, str(e)


def sintetica(destino, extras=(0, 0, 0), total=None, defeito=None):
    """USA com `extras[p]` entradas a mais no volume p (ou total[p] entradas). defeito: um mutante da última extra."""
    origem = args.iso
    with origem.open('rb') as f, destino.open('w+b') as g:
        prefixo = pc.ler(f, 0, 8 * 1024 * 1024)
        g.write(prefixo)
        fim = origem.stat().st_size // SETOR * SETOR
        for nome in ['SLUS_216.78', 'DBZP.BIN']:
            k = prefixo.index((nome + ';1').encode()) - 33
            ini = struct.unpack_from('<I', prefixo, k + 2)[0] * SETOR
            tam = struct.unpack_from('<I', prefixo, k + 10)[0]
            g.seek(ini)
            g.write(pc.ler(f, ini, tam))
        for i in range(3):
            k = prefixo.index(f'PZS3US{i}.AFS;1'.encode()) - 33
            ini = struct.unpack_from('<I', prefixo, k + 2)[0] * SETOR
            tam = struct.unpack_from('<I', prefixo, k + 10)[0]
            n = struct.unpack_from('<I', pc.ler(f, ini, 8), 4)[0]
            pc.exigir(n == USA[i], 'a ISO de origem não é a USA')
            tab = pc.ler(f, ini + 8, n * 8)
            ent = [struct.unpack_from('<II', tab, j * 8) for j in range(n)]
            novo_n = total[i] if total else n + extras[i]
            quantas = novo_n - n
            # Tabela maior que a original: desloca todos os dados (a imagem é esparsa, só os limites contam).
            desl = max(0, (16 + max(novo_n, n) * 8 - min(a_ for a_, t in ent if t) + SETOR - 1) // SETOR * SETOR)
            ent = [(x + desl, y) for x, y in ent]
            tam += desl
            # Entradas novas (se houver) e a tabela de nomes ao fim do volume novo, depois dos dados originais.
            ent = ent[:novo_n] + [(tam + SETOR * j, 16) for j in range(max(quantas, 0))]
            if quantas < 0:
                ent = ent[:novo_n]
            novo_tam = tam + SETOR * max(quantas, 0)
            meta = (novo_tam + SETOR - 1) // SETOR * SETOR
            meta_tam = novo_n * 48
            if defeito == 'nomes':
                meta_tam += 48
            if defeito == 'limite' and quantas > 0:
                ent[-1] = (ent[-1][0], 0xffffffff)
            if defeito == 'sobreposta' and quantas > 0:
                ent[-1] = (ent[0][0] if ent[0][1] else 16, 32)
            novo_tam = meta + meta_tam
            nova = (fim + SETOR - 1) // SETOR * SETOR
            cab = b'AFS\0' + struct.pack('<I', novo_n) + b''.join(struct.pack('<II', x, y) for x, y in ent)
            cab += struct.pack('<II', meta, meta_tam)
            g.seek(nova)
            g.write(cab)
            g.truncate(nova + novo_tam)
            fim = nova + novo_tam
            # O registro do diretório aponta para o volume novo (localização e tamanho, little e big endian).
            g.seek(k + 2)
            g.write(struct.pack('<I', nova // SETOR) + struct.pack('>I', nova // SETOR))
            g.write(struct.pack('<I', novo_tam) + struct.pack('>I', novo_tam))
        fim = (fim + SETOR - 1) // SETOR * SETOR
        g.truncate(fim)
        g.seek(16 * SETOR + 80)
        g.write(struct.pack('<I', fim // SETOR) + struct.pack('>I', fim // SETOR))


def instala(nome, im):
    """A instalação híbrida inteira sobre a imagem sintética: o manifesto que ela grava tem de passar no Hb_Abrir."""
    saida = p / ('saida-' + nome)
    saida.mkdir()
    r = subprocess.run([str(args.conversor.resolve()), str(im), str(saida)], capture_output=True, encoding='utf-8',
                       input='', timeout=3600)
    pc.exigir(r.returncode == 0, f'{nome}: o conversor saiu com {r.returncode}: {(r.stdout + r.stderr)[-400:]}')
    print(f'{nome}: instalação híbrida ok ({sorted(x.name for x in saida.iterdir())})', flush=True)
    shutil.rmtree(saida)


def aceita(nome, **kw):
    if args.so and nome not in args.so:
        return
    im = p / (nome + '.iso')
    sintetica(im, **kw)
    rc, saida = c(im)
    ok, r = py(im)
    pc.exigir(rc == 0 and 'tudo certo' in saida and 'entradas=3366' in saida, f'{nome}: C recusou ({rc}): {saida}')
    pc.exigir(ok, f'{nome}: Python recusou: {r}')
    print(f'{nome}: aceita (C: {saida}; Python: {r} entradas)', flush=True)
    if args.conversor and nome != 'afs2-70000':
        instala(nome, im)
    im.unlink()


def recusa(nome, **kw):
    if args.so and nome not in args.so:
        return
    im = p / (nome + '.iso')
    sintetica(im, **kw)
    rc, saida = c(im)
    ok, r = py(im)
    pc.exigir(rc == 1 and 'inválidos' in saida or rc == 1 and 'AFS' in saida, f'{nome}: C não recusou como devia ({rc}): {saida}')
    pc.exigir(not ok, f'{nome}: Python aceitou')
    print(f'{nome}: recusada (C: {saida}; Python: {r})', flush=True)
    im.unlink()


aceita('usa-sem-extras')
aceita('extra-em-cada-volume', extras=(1, 1, 1))
aceita('extra-so-afs0', extras=(1, 0, 0))
aceita('extra-so-afs1', extras=(0, 1, 0))
aceita('extra-varias-afs1', extras=(0, 5, 0))
aceita('extra-so-afs2', extras=(0, 0, 1))
aceita('afs2-70000', total=(1, 3399, 70000))
recusa('afs2-70001', total=(1, 3399, 70001))
recusa('abaixo-afs1', total=(1, 3398, 65201))
recusa('abaixo-afs2', total=(1, 3399, 65200))
recusa('extra-limite', extras=(0, 1, 0), defeito='limite')
recusa('extra-sobreposta', extras=(0, 1, 0), defeito='sobreposta')
recusa('extra-limite-afs2', extras=(0, 0, 1), defeito='limite')
recusa('extra-nomes', extras=(0, 1, 0), defeito='nomes')
print('entradas extras do AFS: tudo certo', flush=True)
