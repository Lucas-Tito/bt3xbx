/* Instalação híbrida: somente a igualdade com o catálogo autoriza a receita
   legada. Os demais arquivos conservam todos os bytes da origem.
   E/S no contrato do DMA do 360 (guia, "A passagem única que autenticou errado no console"): a origem é lida em
   janelas que começam e terminam em múltiplo de 2048, num buffer de io->alocar, e as entradas saem dessa janela; a
   saída passa por um acumulador alinhado, descarregado em múltiplos de 2048. A imagem gerada é a mesma de antes
   (a saída é um fluxo contínuo de 0 a total); só o jeito de ler e gravar mudou. */
#include "hibrido.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define HB_BLOCO (8U*1024U*1024U)
#define HB_JAN (4U*1024U*1024U)
#define HB_SETOR 2048U

void Hb_Progresso(IsoConvIO *io,int fase,unsigned parte,conv_u64 pos,conv_u64 tamanho) {
    conv_u32 terco=(conv_u32)(tamanho>>10);
    if(!io->progresso)return;
    if(pos>tamanho)pos=tamanho;
    io->progresso(io->ctx,fase,parte*terco+(conv_u32)(pos>>10),3*terco);
}
static int ordem(const void *a,const void *b) {
    const ImEntrada *x=(const ImEntrada *)a,*y=(const ImEntrada *)b;
    return x->pos<y->pos?-1:x->pos>y->pos;
}
typedef struct HbEs {
    IsoConvIO *io;
    IsoSha *conjunto;
    conv_u8 *jan,*acc;
    conv_u64 tamanho,jpos,jlen,wpos;
    unsigned fill;
} HbEs;
/* Aponta pos dentro da janela de leitura, recarregando-a (setor inteiro, no início da janela) quando pos sai dela;
   disp é quanto sobra até o fim da janela. A leitura é sequencial: a janela só avança. */
static const conv_u8 *janela(HbEs *s,conv_u64 pos,unsigned *disp) {
    if(pos>=s->tamanho)return NULL;
    if(pos<s->jpos || pos>=s->jpos+s->jlen) {
        conv_u64 ini=pos&~(conv_u64)(HB_SETOR-1),resta=s->tamanho-ini;
        unsigned z=resta>HB_JAN?HB_JAN:(unsigned)resta;
        s->jlen=0;
        if(z%HB_SETOR || !s->io->ler(s->io->ctx,0,ini,s->jan,z))return NULL;
        s->jpos=ini;s->jlen=z;
    }
    *disp=(unsigned)(s->jpos+s->jlen-pos);
    return s->jan+(pos-s->jpos);
}
static int copiar(HbEs *s,conv_u64 pos,conv_u8 *dst,unsigned n) {
    while(n) {
        unsigned disp,z;
        const conv_u8 *q=janela(s,pos,&disp);
        if(!q)return 0;
        z=n>disp?disp:n;memcpy(dst,q,z);
        pos+=z;dst+=z;n-=z;
    }
    return 1;
}
/* O acumulador só vai ao disco cheio ou no fim, sempre em múltiplo de 2048 e a partir de um buffer alinhado. */
static int descarregar(HbEs *s) {
    if(!s->fill)return 1;
    if(s->fill%HB_SETOR || s->wpos%HB_SETOR)return 0;
    IsoSha_Atualizar(s->conjunto,s->acc,s->fill);
    if(!s->io->enviar(s->io->ctx,s->wpos,s->acc,s->fill) || !s->io->esperar_gravacao(s->io->ctx))return 0;
    s->wpos+=s->fill;s->fill=0;return 1;
}
static int saida(HbEs *s,const void *b,unsigned n) {
    const conv_u8 *p=(const conv_u8 *)b;
    while(n) {
        unsigned z=HB_JAN-s->fill;
        if(z>n)z=n;
        memcpy(s->acc+s->fill,p,z);s->fill+=z;p+=z;n-=z;
        if(s->fill==HB_JAN && !descarregar(s))return 0;
    }
    return 1;
}
int Hb_Instalar(IsoConvIO *io,const conv_u8 origem[32],conv_u64 tamanho,char *erro,unsigned nmsg) {
    IsoImagem im;
    conv_u8 *b=NULL,*feito=NULL,*m=NULL,r[HB_RODAPE],h[32],esperado[32];
    ImEntrada *e=NULL;
    IsoSha fonte,payload,conjunto,releitura;
    HbEs es;
    conv_u64 pos=0,total,tam_saida;
    unsigned n=0,i,z,part,id;
    int codigo=IC_IO,criado=0;
    const char *msg="instalação híbrida: falha de E/S ou memória";
    char detalhe[512];
    memset(&im,0,sizeof(im));memset(&es,0,sizeof(es));
    e=(ImEntrada *)malloc(HB_MAX*sizeof(*e));b=(conv_u8 *)io->alocar(HB_BLOCO);
    feito=(conv_u8 *)malloc(HB_BLOCO+1);
    es.io=io;es.conjunto=&conjunto;es.tamanho=tamanho;
    es.jan=(conv_u8 *)io->alocar(HB_JAN);es.acc=(conv_u8 *)io->alocar(HB_JAN);
    if(!e || !b || !feito || !es.jan || !es.acc || tamanho%HB_SETOR)goto fim;
    im.ctx=io->ctx;im.ler=io->ler;im.tamanho=tamanho;im.entradas=e;im.todos=1;
    codigo=IC_ORIGEM;
    if(!IsoImagem_Inventariar(&im,detalhe,sizeof(detalhe))) {msg=detalhe;goto fim;}
    n=HB_CAB+im.n*HB_REG;
    total=(tamanho+n+HB_RODAPE+2047)&~(conv_u64)2047;
    m=(conv_u8 *)calloc(n,1);if(!m)goto fim;
    memcpy(m,"BT3HIB-SEMANTICO\0",16);Hb_Gravar32(m+16,HB_VERSAO);
    Hb_Gravar32(m+20,HB_REG);Hb_Gravar32(m+24,im.n);Hb_Gravar32(m+28,1);
    Hb_Gravar64(m+32,tamanho);memcpy(m+40,origem,32);Hb_Catalogo(m+104);
    for(i=0;i<im.n;i++) {
        conv_u8 *a=m+HB_CAB+i*HB_REG;
        const char *tipo=Conv_FormatoDe(e[i].nome);
        if(sscanf(e[i].nome,"pzs3us%u/%u.bin",&part,&id)!=2)goto fim;
        Hb_Gravar32(a,part);Hb_Gravar32(a+4,id);Hb_Gravar64(a+8,e[i].pos);Hb_Gravar32(a+16,e[i].tam);
        if(tipo) {if(strlen(tipo)>=24)goto fim;strcpy((char *)a+24,tipo);}
        if(!e[i].tam) {
            Hb_Hash("",0,a+48);memcpy(a+80,a+48,32);
            Hb_Gravar32(a+20,tipo?HB_CRU_LE:HB_OPACO);
        }
    }
    qsort(e,im.n,sizeof(*e),ordem);
    codigo=IC_ESPACO;
    if(!io->dimensionar || !io->dimensionar(io->ctx,total) || !io->espaco(io->ctx))goto fim;
    codigo=IC_DESTINO;if(!io->iniciar(io->ctx))goto fim;criado=1;
    codigo=IC_IO;
    IsoSha_Iniciar(&fonte);IsoSha_Iniciar(&payload);IsoSha_Iniciar(&conjunto);
    io->originais=io->modificadas=io->realocadas=io->realocadas_cruas=0;
    for(i=0;i<=im.n;i++) {
        conv_u64 ate=i<im.n?e[i].pos:tamanho;
        unsigned resto=i<im.n?e[i].tam:0;
        conv_u8 *a=i<im.n?m+HB_CAB+e[i].semantica*HB_REG:NULL;
        IsoSha arq;
        if(i<im.n && !resto)continue;
        if(ate<pos)goto fim;
        while(pos<ate) {
            const conv_u8 *q=janela(&es,pos,&z);
            if(!q)goto fim;
            if(ate-pos<z)z=(unsigned)(ate-pos);
            IsoSha_Atualizar(&fonte,q,z);IsoSha_Atualizar(&payload,q,z);
            if(!saida(&es,q,z))goto fim;
            pos+=z;
            Hb_Progresso(io,IC_CONVERTER,1,pos,tamanho);
        }
        IsoSha_Iniciar(&arq);
        if(a && a[24]) {
            conv_u32 inicio;
            int estado,outra;
            ImEntrada receita;
            if(resto>HB_BLOCO || !copiar(&es,pos,b,resto))goto fim;
            IsoSha_Atualizar(&fonte,b,resto);Hb_Hash(b,resto,a+80);
            /* Pelo hash: a entrada da USA com esses bytes, na mesma posição ou em outra do mesmo formato,
               dá a receita; nada mais autoriza a conversão. */
            receita=e[i];
            estado=Hb_Decidir(Hb_Ler32(a),Hb_Ler32(a+4),(const char *)a+24,resto,a+80,receita.nome,&outra);
            if(!estado) {msg="instalação híbrida: catálogo sem memória";goto fim;}
            if(estado==(int)HB_LEGADO_BE) {
                Hb_Gravar32(a+20,HB_LEGADO_BE);io->originais++;
                if(strcmp(receita.nome,e[i].nome))io->realocadas++;
                inicio=io->relogio();
                if(!IsoConv_Entrada(&receita,b,feito,detalhe)) {msg=detalhe;codigo=IC_FORMATO;goto fim;}
                io->conversao_ms+=io->relogio()-inicio;
            } else {
                Hb_Gravar32(a+20,HB_CRU_LE);io->modificadas++;
                if(outra)io->realocadas_cruas++;
            }
            Hb_Hash(b,resto,a+48);IsoSha_Atualizar(&payload,b,resto);
            if(!saida(&es,b,resto))goto fim;
            pos+=resto;
        } else while(resto) {
            const conv_u8 *q=janela(&es,pos,&z);
            if(!q)goto fim;
            if(resto<z)z=resto;
            IsoSha_Atualizar(&fonte,q,z);IsoSha_Atualizar(&arq,q,z);IsoSha_Atualizar(&payload,q,z);
            if(!saida(&es,q,z))goto fim;
            pos+=z;resto-=z;
            Hb_Progresso(io,IC_CONVERTER,1,pos,tamanho);
            if(!resto) {
                IsoSha_Final(&arq,a+48);memcpy(a+80,a+48,32);Hb_Gravar32(a+20,HB_OPACO);
            }
        }
        Hb_Progresso(io,IC_CONVERTER,1,pos,tamanho);
    }
    IsoSha_Final(&fonte,h);codigo=IC_ORIGEM;
    msg="instalação híbrida: origem mudou durante a passagem";if(memcmp(h,origem,32))goto fim;
    IsoSha_Final(&payload,m+72);
    memset(r,0,sizeof(r));memcpy(r,"BT3HIB-PILOTO\0\0\0\0",16);
    Hb_Gravar32(r+16,HB_VERSAO);Hb_Gravar32(r+20,HB_RODAPE);Hb_Gravar64(r+24,total);
    Hb_Gravar64(r+32,tamanho);Hb_Gravar32(r+40,n);Hb_Hash(m,n,r+48);
    codigo=IC_CONFERE;msg="instalação híbrida: contrato interno inválido";
    { HbManifesto teste;if(!Hb_Abrir(&teste,m,n,r,total))goto fim; }
    codigo=IC_IO;
    if(es.wpos+es.fill!=pos)goto fim;
    if(!saida(&es,m,n))goto fim;
    pos+=n;
    z=(unsigned)(total-HB_RODAPE-pos);memset(b,0,z);
    if(!saida(&es,b,z))goto fim;
    pos+=z;
    if(!saida(&es,r,sizeof(r)) || !descarregar(&es) || es.wpos!=total)goto fim;
    IsoSha_Final(&conjunto,esperado);io->hash_saida(io->ctx,io->sha_saida);
    codigo=IC_CONFERE;msg="instalação híbrida: hash da gravação diverge";
    if(memcmp(esperado,io->sha_saida,32) || !io->reabrir(io->ctx) ||
       !io->tamanho(io->ctx,1,&tam_saida) || tam_saida!=total)goto fim;
    IsoSha_Iniciar(&releitura);io->relidos=0;
    for(pos=0;pos<total;pos+=z) {
        z=total-pos>HB_BLOCO?HB_BLOCO:(unsigned)(total-pos);
        if(!io->ler(io->ctx,1,pos,b,z))goto fim;
        IsoSha_Atualizar(&releitura,b,z);io->relidos+=z;
        Hb_Progresso(io,IC_VERIFICAR,2,pos+z,tamanho);
    }
    IsoSha_Final(&releitura,h);msg="instalação híbrida: releitura integral diverge";
    if(memcmp(h,esperado,32) || !io->conferir_indices(io->ctx,&io->relidos))goto fim;
    codigo=IC_DESTINO;msg="instalação híbrida: publicação recusada";
    Hb_Progresso(io,IC_PUBLICAR,2,tamanho,tamanho);
    if(!io->publicar(io->ctx))goto fim;
    criado=0;codigo=IC_OK;msg="tudo certo";
fim:
    if(criado)io->descartar(io->ctx);
    if(b)io->liberar(b);
    if(es.jan)io->liberar(es.jan);
    if(es.acc)io->liberar(es.acc);
    free(feito);free(m);free(e);
    if(nmsg) {strncpy(erro,msg,nmsg-1);erro[nmsg-1]=0;}
    return codigo;
}
