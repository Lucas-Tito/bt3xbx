/* Instalação híbrida: somente a igualdade com o catálogo autoriza a receita
   legada. Os demais arquivos conservam todos os bytes da origem. */
#include "hibrido.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define HB_BLOCO (8U*1024U*1024U)

static int ordem(const void *a,const void *b) {
    const ImEntrada *x=(const ImEntrada *)a,*y=(const ImEntrada *)b;
    return x->pos<y->pos?-1:x->pos>y->pos;
}
static int escrever(IsoConvIO *io, IsoSha *sha, conv_u64 p,const void *b,unsigned n) {
    if(!n)return 1;
    IsoSha_Atualizar(sha,b,n);
    return io->enviar(io->ctx,p,b,n) && io->esperar_gravacao(io->ctx);
}
int Hb_Instalar(IsoConvIO *io,const conv_u8 origem[32],conv_u64 tamanho,char *erro,unsigned nmsg) {
    IsoImagem im;
    conv_u8 *b=NULL,*feito=NULL,*m=NULL,r[HB_RODAPE],h[32],esperado[32];
    ImEntrada *e=NULL;
    IsoSha fonte,payload,conjunto,releitura;
    conv_u64 pos=0,total,tam_saida;
    unsigned n=0,i,z,part,id;
    int codigo=IC_IO,criado=0;
    const char *msg="instalação híbrida: falha de E/S ou memória";
    char detalhe[512];
    memset(&im,0,sizeof(im));
    e=(ImEntrada *)malloc(HB_MAX*sizeof(*e));b=(conv_u8 *)io->alocar(HB_BLOCO);
    feito=(conv_u8 *)malloc(HB_BLOCO+1);
    if(!e || !b || !feito)goto fim;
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
            z=ate-pos>HB_BLOCO?HB_BLOCO:(unsigned)(ate-pos);
            if(!io->ler(io->ctx,0,pos,b,z))goto fim;
            IsoSha_Atualizar(&fonte,b,z);IsoSha_Atualizar(&payload,b,z);
            if(!escrever(io,&conjunto,pos,b,z))goto fim;
            pos+=z;
        }
        IsoSha_Iniciar(&arq);
        if(a && a[24]) {
            conv_u32 inicio;
            int estado,outra;
            ImEntrada receita;
            if(resto>HB_BLOCO || !io->ler(io->ctx,0,pos,b,resto))goto fim;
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
            if(!escrever(io,&conjunto,pos,b,resto))goto fim;
            pos+=resto;
        } else while(resto) {
            z=resto>HB_BLOCO?HB_BLOCO:resto;
            if(!io->ler(io->ctx,0,pos,b,z))goto fim;
            IsoSha_Atualizar(&fonte,b,z);IsoSha_Atualizar(&arq,b,z);IsoSha_Atualizar(&payload,b,z);
            if(!escrever(io,&conjunto,pos,b,z))goto fim;
            pos+=z;resto-=z;
            if(!resto) {
                IsoSha_Final(&arq,a+48);memcpy(a+80,a+48,32);Hb_Gravar32(a+20,HB_OPACO);
            }
        }
        if(io->progresso)io->progresso(io->ctx,IC_CONVERTER,(conv_u32)(pos>>10),(conv_u32)(2*total>>10));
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
    if(!escrever(io,&conjunto,pos,m,n))goto fim;
    pos+=n;
    z=(unsigned)(total-HB_RODAPE-pos);memset(b,0,z);
    if(!escrever(io,&conjunto,pos,b,z))goto fim;
    pos+=z;
    if(!escrever(io,&conjunto,pos,r,sizeof(r)))goto fim;
    IsoSha_Final(&conjunto,esperado);io->hash_saida(io->ctx,io->sha_saida);
    codigo=IC_CONFERE;msg="instalação híbrida: hash da gravação diverge";
    if(memcmp(esperado,io->sha_saida,32) || !io->reabrir(io->ctx) ||
       !io->tamanho(io->ctx,1,&tam_saida) || tam_saida!=total)goto fim;
    IsoSha_Iniciar(&releitura);io->relidos=0;
    for(pos=0;pos<total;pos+=z) {
        z=total-pos>HB_BLOCO?HB_BLOCO:(unsigned)(total-pos);
        if(!io->ler(io->ctx,1,pos,b,z))goto fim;
        IsoSha_Atualizar(&releitura,b,z);io->relidos+=z;
        if(io->progresso)io->progresso(io->ctx,IC_VERIFICAR,(conv_u32)((total+pos+z)>>10),(conv_u32)(2*total>>10));
    }
    IsoSha_Final(&releitura,h);msg="instalação híbrida: releitura integral diverge";
    if(memcmp(h,esperado,32) || !io->conferir_indices(io->ctx,&io->relidos))goto fim;
    codigo=IC_DESTINO;msg="instalação híbrida: publicação recusada";
    if(io->progresso)io->progresso(io->ctx,IC_PUBLICAR,1,1);
    if(!io->publicar(io->ctx))goto fim;
    criado=0;codigo=IC_OK;msg="tudo certo";
fim:
    if(criado)io->descartar(io->ctx);
    if(b)io->liberar(b);
    free(feito);free(m);free(e);
    if(nmsg) {strncpy(erro,msg,nmsg-1);erro[nmsg-1]=0;}
    return codigo;
}
