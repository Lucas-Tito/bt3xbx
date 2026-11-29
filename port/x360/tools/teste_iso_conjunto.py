#!/usr/bin/env python3
"""Arquivo lógico real em imagem esparsa de 5,9 GB, fronteiras e cópias estragadas."""
from pathlib import Path
import os
import subprocess
import tempfile
from preparar_iso_console import preparar
import convert_iso as pc
import dividir_imagem


def executar():
    with tempfile.TemporaryDirectory(prefix='bt3-partes-') as tmp:
        d = Path(tmp)
        preparar(d / 'selo')
        fonte = d / 'teste.c'
        fonte.write_text(r'''
#define main programa_pc
#include "conversor.c"
#undef main
#include <assert.h>
int main(int argc,char **argv) {
    Pc p;
    IsoConjunto c,r;
    IsoPartes partes;
    unsigned i,j;
    conv_u64 total=(conv_u64)5914853376U,teste[6];
    unsigned char b[4096],a[4096],m[IP_TAM_MAX],copia[IP_TAM_MAX];
    unsigned nm;
    static const unsigned estragos[7]={0,16,20,32,36,44,60};
    char nome[40],nome2[2048];
    FILE *f;
    (void)argc;
    memset(&p,0,sizeof(p));strcpy(p.pasta,argv[1]);
    p.arquivos.ctx=&p;p.arquivos.abrir=abrir;p.arquivos.fechar=fechar;p.arquivos.tamanho=tamanho;
    p.arquivos.ler=ler_arq;p.arquivos.gravar=gravar_arq;p.arquivos.sincronizar=sincronizar;
    p.arquivos.existe=existe;p.arquivos.mover=mover;p.arquivos.apagar=apagar;
    assert(IsoPartes_Planejar(&partes,total,IP_LIMITE));
    assert(partes.n==2);
    assert(!IsoPartes_Planejar(&partes,total,0xffffffffU));
    assert(!IsoPartes_Planejar(&partes,total,2048));
    assert(IsoConjunto_Criar(&c,&p.arquivos,total,IP_LIMITE,1));
    for(i=0;i<c.partes.n;i++) {
        unsigned char z=0;
        assert(IsoConjunto_Gravar(&c,(conv_u64)i*c.partes.limite+IsoPartes_Tamanho(&c.partes,i)-1,&z,1));
    }
    teste[0]=0;teste[1]=IP_LIMITE-2048;teste[2]=(conv_u64)IP_LIMITE+4096;
    teste[3]=((conv_u64)1<<32)-2048;teste[4]=((conv_u64)1<<32)+8192;teste[5]=total-4096;
    for(i=0;i<6;i++) {
        for(j=0;j<sizeof(b);j++)b[j]=(unsigned char)(i*31+j%251);
        assert(IsoConjunto_Gravar(&c,teste[i],b,sizeof(b)));
    }
    assert(IsoConjunto_Reabrir(&c));
    assert(IsoConjunto_Publicar(&c));
    assert(IsoConjunto_Abrir(&r,&p.arquivos,IP_MANIFESTO));
    for(i=0;i<6;i++) {
        for(j=0;j<sizeof(b);j++)b[j]=(unsigned char)(i*31+j%251);
        assert(IsoConjunto_Ler(&r,teste[i],a,sizeof(a)) && !memcmp(a,b,sizeof(a)));
    }
    assert(!IsoConjunto_Ler(&r,total-1,a,2));
    assert(IsoConjunto_Fechar(&r));
    assert(!IsoConjunto_Criar(&c,&p.arquivos,total,IP_LIMITE,1));
    puts("partes: 5.914.853.376 bytes, seis fronteiras/posições, acima de 4 GiB, destino preservado");
    /* O conjunto grava o índice v2 (iso_partes.h): 40 + 8 N + 32 bytes, com o SHA256 lógico. */
    f=(FILE *)abrir(&p,IP_MANIFESTO,0);assert(f);nm=(unsigned)fread(m,1,sizeof(m),f);assert(!fclose(f));
    assert(nm==IsoPartes_Bytes(IP_V2,2) && nm==40+16+32);
    assert(IsoPartes_Abrir(&partes,m,nm) && partes.versao==IP_V2 && partes.n==2 && partes.total==total);
    for(i=0;i<7;i++) {
        memcpy(copia,m,nm);
        copia[estragos[i]]^=1;
        assert(!IsoPartes_Abrir(&partes,copia,nm));
        printf("manifesto estragado em %u: recusado\n",estragos[i]);
    }
    assert(!IsoPartes_Abrir(&partes,m,nm-1) && !IsoPartes_Abrir(&partes,m,nm-32));
    puts("manifesto truncado (um byte e sem o SHA256): recusado");
    /* A v1 (dividir_imagem.py, a 1.2.0 e o BT4) é o mesmo formato: o mesmo leitor a aceita pela versão. */
    f=fopen(argv[2],"rb");assert(f);nm=(unsigned)fread(m,1,sizeof(m),f);assert(!fclose(f));
    assert(IsoPartes_Abrir(&partes,m,nm) && partes.versao==IP_V1 && partes.n==2 && partes.total==total);
    assert(!IsoPartes_Abrir(&partes,m,nm-1));
    puts("índice v1 da 1.2.0 aceito pela versão; truncado, recusado");
    IsoPartes_Nome(nome,1,0);assert(caminho(&p,nome,nome2));
    f=fopen(nome2,"r+b");assert(f && !ftruncate(fileno(f),2048));assert(!fclose(f));
    assert(!IsoConjunto_Abrir(&r,&p.arquivos,IP_MANIFESTO));
    puts("parte truncada: recusada");
    assert(!remove(nome2));assert(!IsoConjunto_Abrir(&r,&p.arquivos,IP_MANIFESTO));
    puts("parte ausente: recusada");
    return 0;
}
''')
        fontes = [str(f) for f in (pc.RAIZ / 'port/x360/conv').glob('*.c')
                  if f.name not in ('conv_tool.c', 'conv_jogo.c')]
        exe = d / 'teste'
        subprocess.run(['gcc', '-std=gnu89', '-O2', '-Wall', '-Wextra', '-Werror',
                        '-Wno-unused-function', '-Wdeclaration-after-statement',
                        '-I'+str(pc.RAIZ / 'port/x360/conv'), '-I'+str(pc.RAIZ / 'port/x360/pc'),
                        '-I'+str(d / 'selo'), str(fonte), *fontes, '-o', str(exe)], check=True)
        saida = d / 'saida'
        saida.mkdir()
        v1 = d / 'v1.idx'
        v1.write_bytes(dividir_imagem.indice(5914853376, dividir_imagem.PADRAO))
        subprocess.run([str(exe), str(saida), str(v1)], check=True)
    print('partes: tudo certo; nove cópias estragadas e duas truncadas recusadas; v1 e v2 pelo mesmo leitor', flush=True)


if __name__ == '__main__':
    executar()
