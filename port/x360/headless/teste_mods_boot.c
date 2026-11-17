/* Mede só Mod_Abrir: índice e tamanhos, sem enumerar soltos nem confirmar avisos. */
#define _FILE_OFFSET_BITS 64
#define _POSIX_C_SOURCE 200809L
#include "mods.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static conv_u64 bytes;
static void *abrir(void *ctx,const char *nome,int modo) {
    char s[2048];(void)modo;sprintf(s,"%s/%s",(const char *)ctx,nome);return fopen(s,"rb");
}
static int fechar(void *f) {return !fclose((FILE *)f);}
static int tamanho(void *h,conv_u64 *n) {
    FILE *f=(FILE *)h;if(fseeko(f,0,SEEK_END) || ftello(f)<0)return 0;
    *n=(conv_u64)ftello(f);return 1;
}
static int ler(void *h,conv_u64 p,void *b,unsigned n) {
    bytes+=n;return !fseeko((FILE *)h,p,SEEK_SET) && fread(b,1,n,(FILE *)h)==n;
}
int main(int argc,char **argv) {
    IsoArquivos a;ModPacote p;conv_u8 base[32];struct timespec t0,t1;int r;
    if(argc!=2)return 2;
    memset(&a,0,sizeof(a));a.ctx=argv[1];a.abrir=abrir;a.fechar=fechar;a.tamanho=tamanho;a.ler=ler;
    Mod_BaseUsa(base);clock_gettime(CLOCK_MONOTONIC,&t0);r=Mod_Abrir(&p,&a,base);clock_gettime(CLOCK_MONOTONIC,&t1);
    printf("resultado=%d entradas=%u bytes=%llu segundos=%.6f\n",r,p.n,(unsigned long long)bytes,
        t1.tv_sec-t0.tv_sec+(t1.tv_nsec-t0.tv_nsec)/1e9);
    Mod_Fechar(&p);return r==1?0:1;
}
