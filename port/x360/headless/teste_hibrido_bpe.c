/* Contêiner BPE sintético: dicionário identidade e os dois bytes A/B. */
#include "../src/hibrido_carga.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
void *Heap_Alloc(int n,unsigned a,int t,int h) {(void)a;(void)t;(void)h;return malloc((unsigned)n);}
int main(int argc,char **argv) {
    conv_u32 memoria[4];
    unsigned char *b=(unsigned char *)memoria;
    unsigned char entrada[15]={2,0,0,0,7,0,0,0,255,128,254,0,2,65,66};
    void *out=NULL;
    int n=0;
    unsigned g;
    const char *caso=argc>1?argv[1]:"ok";
    memcpy(b,entrada,sizeof(entrada));
    Port_HbCarga("pzs3us1/00477.bin",b,sizeof(entrada),!strcmp(caso,"estado")?9:HB_CRU_LE);
    g=Port_HbGeracao(b);
    if(!g)return 2;
    if(!strcmp(caso,"cabecalho"))b[2]=0xFF;
    if(!strcmp(caso,"geracao"))Port_HbInvalidar(b,sizeof(entrada));
    if(!Port_HbBpe(b,NULL,&n,&out) || n!=2 || memcmp(out,"AB",2))return 3;
    if(!Port_HbExigirGeracao(b,g) || !Port_HbConteudo(out,n,NULL))return 4;
    /* O cabeçalho é nativo uma vez; outra expansão é uma carga distinta. */
    if(((conv_u32 *)b)[0]!=2 || ((conv_u32 *)b)[1]!=7)return 5;
    Port_HbInvalidar(out,(unsigned)n);free(out);out=NULL;
    if(!Port_HbBpe(b,NULL,NULL,&out) || memcmp(out,"AB",2))return 6;
    Port_HbInvalidar(out,2);free(out);
    puts("BPE cru, tamanho opcional, cabeçalho único e gerações: tudo certo");return 0;
}
