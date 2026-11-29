/* Abertura do conjunto sem confiar em nomes, em idx isolado ou no rodapé. Conferência curta, como a da USA: o
   rodapé, o tamanho, o hash do manifesto (r+48, conferido por Hb_Abrir), o enchimento zerado entre o manifesto e o
   rodapé (menos de um setor) e o inventário contra cada registro. O SHA256 do payload inteiro fica com o conversor,
   na gravação e na releitura; cada arquivo tipado tem o hash conferido ao abrir (Hb_ConferirEntrada). */
#include "hibrido.h"
#include <stdlib.h>
#include <string.h>
int Hb_Carregar(void *ctx,ImagemLer ler,conv_u64 total,HbManifesto *m) {
    conv_u8 r[HB_RODAPE],*b=NULL,enchimento[2048];
    unsigned n,i;
    IsoImagem im;
    char erro[240];
    int ok=0;
    memset(m,0,sizeof(*m));memset(&im,0,sizeof(im));
    if(total<HB_RODAPE || !ler(ctx,0,total-HB_RODAPE,r,sizeof(r)))return -1;
    if(memcmp(r,"BT3HIB-PILOTO\0\0\0\0",16))return 0;
    n=Hb_Ler32(r+40);
    if(n<HB_CAB || n>HB_CAB+HB_MAX*HB_REG || Hb_Ler64(r+32)>total ||
       n>total-Hb_Ler64(r+32))return -1;
    b=(conv_u8 *)malloc(n);if(!b)return -1;
    if(!ler(ctx,0,Hb_Ler64(r+32),b,n) || !Hb_Abrir(m,b,n,r,total))goto fim;
    n=(unsigned)(total-HB_RODAPE-m->origem-Hb_Ler32(r+40));
    if(n>sizeof(enchimento) || (n && !ler(ctx,0,m->origem+Hb_Ler32(r+40),enchimento,n)))goto fim;
    for(i=0;i<n;i++)if(enchimento[i])goto fim;
    im.ctx=ctx;im.ler=ler;im.tamanho=m->origem;im.convertida=1;im.todos=1;
    im.entradas=(ImEntrada *)malloc(HB_MAX*sizeof(ImEntrada));
    if(!im.entradas || !IsoImagem_Inventariar(&im,erro,sizeof(erro)) || im.n!=m->n)goto fim;
    for(i=0;i<im.n;i++) {
        const ImEntrada *a=im.entradas+i;
        const conv_u8 *e=b+HB_CAB+i*HB_REG;
        if(a->pos!=Hb_Ler64(e+8) || a->tam!=Hb_Ler32(e+16))goto fim;
    }
    ok=1;
fim:
    free(im.entradas);
    if(!ok) {free(b);memset(m,0,sizeof(*m));}
    return ok?1:-1;
}
