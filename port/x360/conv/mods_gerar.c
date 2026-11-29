/* Geração no PC; o console só liga o leitor. Publica índice por último. */
#ifndef _XBOX
#define _FILE_OFFSET_BITS 64
#define _POSIX_C_SOURCE 200809L
#include "mods_pasta.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#define pos64 _fseeki64
#define conta64 _ftelli64
#define criar_pasta(p) _mkdir(p)
#else
#define pos64 fseeko
#define conta64 ftello
#define criar_pasta(p) mkdir(p,0700)
#endif
static int coletar(void *ctx,const char *nome,conv_u64 tam) {
    ModPacote *p=(ModPacote *)ctx;
    conv_u8 *e;
    if(!Mod_Caminho(nome) || tam>0x7fffffffU || p->n==MOD_MAX)return 0;
    e=p->idx+MOD_CAB+p->n++*MOD_REG;
    strcpy((char *)e,nome);Hb_Gravar32(e+128+16,(unsigned)tam);return 1;
}
static int ordem(const void *a,const void *b) {return strcmp((const char *)a,(const char *)b);}
static int imagem_ler(void *ctx,int qual,conv_u64 pos,void *b,unsigned n) {
    FILE *f=(FILE *)ctx;(void)qual;
    return !pos64(f,pos,SEEK_SET) && fread(b,1,n,f)==n;
}
static int gravar(ModPacote *p,const char *pasta,conv_u64 pos,const void *b,unsigned n) {
    const conv_u8 *de=(const conv_u8 *)b;
    do {
        unsigned parte=(unsigned)(pos/p->limite),ofs=(unsigned)(pos%p->limite),z=p->limite-ofs;
        if(parte>=MOD_PARTES)return 0;
        if(z>n)z=n;
        if(!p->h[parte]) {
            char nome[1200];sprintf(nome,"%s/bt3-mods.%03u",pasta,parte);
            p->h[parte]=fopen(nome,"wb");if(!p->h[parte])return 0;
            if(parte>=p->partes)p->partes=parte+1;
        }
        if(fwrite(de,1,z,(FILE *)p->h[parte])!=z)return 0;
        pos+=z;de+=z;n-=z;
    } while(n);
    return 1;
}
int Mod_Gerar(const char *iso,const char *mods,const char *destino,unsigned limite) {
    ModPacote p;
    IsoImagem im;
    IsoSha sha;
    FILE *f=NULL,*entrada=NULL,*indice=NULL;
    conv_u8 *buf=NULL,*feito=NULL,base[32],h[32];
    char nome[1200],msg[240]="falha de E/S, caminho ou formato";
    unsigned i,z,criado=0;
    int ok=0;
    memset(&p,0,sizeof(p));memset(&im,0,sizeof(im));p.limite=limite;
    if(!limite || limite>MOD_LIMITE || strlen(mods)>1000 || strlen(destino)>1000)goto fim;
    p.idx=(conv_u8 *)calloc(MOD_CAB+MOD_MAX*MOD_REG,1);
    buf=(conv_u8 *)malloc(8U*1024U*1024U);feito=(conv_u8 *)malloc(8U*1024U*1024U+1);
    im.entradas=(ImEntrada *)malloc(HB_MAX*sizeof(ImEntrada));
    f=fopen(iso,"rb");if(!p.idx || !buf || !feito || !im.entradas || !f)goto fim;
    /* Autenticação da ISO inteira antes de aceitar mods para um perfil BT3. */
    if(pos64(f,0,SEEK_END) || conta64(f)<0)goto fim;
    im.tamanho=(conv_u64)conta64(f);im.ctx=f;im.ler=imagem_ler;im.todos=1;
    IsoSha_Iniciar(&sha);if(pos64(f,0,SEEK_SET))goto fim;
    while((z=(unsigned)fread(buf,1,8U*1024U*1024U,f))!=0)IsoSha_Atualizar(&sha,buf,z);
    if(ferror(f))goto fim;
    IsoSha_Final(&sha,base);
    Mod_BaseUsa(h);im.original=!memcmp(base,h,32);
    if(!IsoImagem_Inventariar(&im,msg,sizeof(msg)))goto fim;
    if(!Mod_Varrer(mods,coletar,&p) || !p.n)goto fim;
    qsort(p.idx+MOD_CAB,p.n,MOD_REG,ordem);
    if(criar_pasta(destino))goto fim;
    criado=1;
    for(i=0;i<p.n;i++) {
        conv_u8 *e=p.idx+MOD_CAB+i*MOD_REG,*a=e+128;
        unsigned resto=Hb_Ler32(a+16),part=0,id=0;
        const char *tipo=Conv_FormatoDe((const char *)e);
        conv_u64 total_lido=0;
        IsoSha origem,saida;
        if(i && !strcmp((const char *)e-MOD_REG,(const char *)e))goto fim;
        Hb_Gravar64(a+8,p.total);
        if(sscanf((const char *)e,"pzs3us%u/%u.bin",&part,&id)==2) {Hb_Gravar32(a,part);Hb_Gravar32(a+4,id);}
        sprintf(nome,"%s/%s",mods,e);entrada=fopen(nome,"rb");if(!entrada)goto fim;
        IsoSha_Iniciar(&origem);IsoSha_Iniciar(&saida);
        if(tipo) {
            ImEntrada item;
            if(resto>8U*1024U*1024U || strlen(tipo)>=24 || strlen((const char *)e)>=sizeof(item.nome))goto fim;
            memset(&item,0,sizeof(item));strcpy(item.nome,(const char *)e);item.tam=resto;
            if(fread(buf,1,resto,entrada)!=resto)goto fim;
            IsoSha_Atualizar(&origem,buf,resto);
            if(!IsoConv_Entrada(&item,buf,feito,msg))goto fim;
            IsoSha_Atualizar(&saida,buf,resto);
            if(!gravar(&p,destino,p.total,buf,resto))goto fim;
            total_lido=resto;strcpy((char *)a+24,tipo);Hb_Gravar32(a+20,HB_LEGADO_BE);
        } else {
            p.sem_receita++;Hb_Gravar32(a+20,HB_OPACO);
            do {
                z=resto>8U*1024U*1024U?8U*1024U*1024U:resto;
                if(fread(buf,1,z,entrada)!=z)goto fim;
                IsoSha_Atualizar(&origem,buf,z);IsoSha_Atualizar(&saida,buf,z);
                if(!gravar(&p,destino,p.total+total_lido,buf,z))goto fim;
                resto-=z;total_lido+=z;
            } while(resto);
        }
        if(fgetc(entrada)!=EOF || ferror(entrada))goto fim;
        {int fechado=fclose(entrada);entrada=NULL;if(fechado)goto fim;}
        IsoSha_Final(&origem,a+80);IsoSha_Final(&saida,a+48);Mod_HashEntrada(e,e+240);
        p.total+=total_lido;
        printf("mods: %s: %s\n",e,tipo?tipo:"global/experimental (OPACO do piloto)");
    }
    for(i=0;i<p.partes;i++) {int fechado=fclose((FILE *)p.h[i]);p.h[i]=NULL;if(fechado)goto fim;}
    memcpy(p.idx,"BT3-MODS-PACOTE\0",16);Hb_Gravar32(p.idx+16,1);Hb_Gravar32(p.idx+20,MOD_REG);
    Hb_Gravar32(p.idx+24,p.n);Hb_Gravar32(p.idx+28,p.partes);Hb_Gravar32(p.idx+32,p.limite);
    Hb_Gravar32(p.idx+36,MOD_RECEITA);Hb_Gravar64(p.idx+40,p.total);memcpy(p.idx+48,base,32);Hb_Catalogo(p.idx+80);
    Hb_Hash(p.idx,MOD_CAB+p.n*MOD_REG,h);memcpy(p.idx+112,h,32);
    sprintf(nome,"%s/%s",destino,MOD_INDICE);indice=fopen(nome,"wb");
    if(!indice || fwrite(p.idx,1,MOD_CAB+p.n*MOD_REG,indice)!=MOD_CAB+p.n*MOD_REG)goto fim;
    {int fechado=fclose(indice);indice=NULL;if(fechado)goto fim;}
    printf("mods: pacote %u arquivos (%u sem receita), %u partes, tudo certo\n",p.n,p.sem_receita,p.partes);ok=1;
fim:
    if(f)fclose(f);
    if(entrada)fclose(entrada);
    if(indice)fclose(indice);
    for(i=0;i<MOD_PARTES;i++)if(p.h[i])fclose((FILE *)p.h[i]);
    if(!ok && criado) {
        sprintf(nome,"%s/%s",destino,MOD_INDICE);remove(nome);
        for(i=0;i<p.partes;i++) {sprintf(nome,"%s/bt3-mods.%03u",destino,i);remove(nome);}
    }
    free(p.idx);free(buf);free(feito);free(im.entradas);
    if(!ok)fprintf(stderr,"mods: recusado: %s\n",msg);
    return ok?0:1;
}
#endif
