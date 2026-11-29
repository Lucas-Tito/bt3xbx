/* Adaptador dos arquivos extraídos da instalação autenticada para a PPC.
   Usa os mesmos registros e o mesmo leitor da ISO, sem mapa por posição. */
#include "../src/hibrido_carga.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static HbManifesto sManifesto;
static int sIniciou;
int Port_HbTesteCarga(const char *nome,long ofs,void *buf,unsigned n) {
    unsigned p,id;
    const conv_u8 *e;
    if(!sIniciou) {
        FILE *f;
        long tam;
        conv_u8 r[HB_RODAPE],*b;
        const char *caminho=getenv("BT3_HIBRIDO_LISTA");
        sIniciou=1;
        f=fopen(caminho,"rb");if(!f)abort();
        if(fseek(f,0,SEEK_END) || (tam=ftell(f))<(long)(HB_CAB+HB_RODAPE) ||
           fseek(f,0,SEEK_SET))abort();
        b=malloc((unsigned)tam-HB_RODAPE);if(!b)abort();
        if(fread(b,1,tam-HB_RODAPE,f)!=(size_t)tam-HB_RODAPE ||
           fread(r,1,HB_RODAPE,f)!=HB_RODAPE || fclose(f) ||
           !Hb_Abrir(&sManifesto,b,(unsigned)tam-HB_RODAPE,r,Hb_Ler64(r+24)))abort();
    }
    if(sscanf(nome,"pzs3us%u/%u.bin",&p,&id)!=2)return 0;
    e=Hb_Entrada(&sManifesto,p,id);
    if(!e)abort();
    if(Hb_Ler32(e+20)==HB_OPACO)return 1;
    if(ofs || !Hb_ConferirEntrada(e,buf,n)) {
        fprintf(stderr,"híbrido: carga parcial ou hash incorreto: %s\n",nome);abort();
    }
    Port_HbCarga(nome,buf,n,Hb_Ler32(e+20));
    return 1;
}
