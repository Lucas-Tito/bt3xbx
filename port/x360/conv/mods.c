#include "mods.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int Mod_Caminho(const char *s) {
    unsigned i,p,id;
    char b[32];
    size_t n=strlen(s);
    if(!n || n>=128 || strstr(s,"..") || strstr(s,"//") || s[n-1]=='/')return 0;
    for(i=0;i<n;i++)if(!((s[i]>='a' && s[i]<='z') || (s[i]>='A' && s[i]<='Z') ||
        (s[i]>='0' && s[i]<='9') || s[i]=='/' || s[i]=='_' || s[i]=='.' || s[i]=='-'))return 0;
    if(!strncmp(s,"disc/DATA/",10)) {
        for(i=10;i<n;i++)if(s[i]>='a' && s[i]<='z')return 0;
        return !strstr(s,".AFS");
    }
    if(sscanf(s,"pzs3us%u/%u.bin",&p,&id)!=2 || p>2 || id>99999)return 0;
    sprintf(b,"pzs3us%u/%05u.bin",p,id);return !strcmp(s,b);
}
/* Posição física não identifica um mod: remover o anterior desloca os demais. */
void Mod_HashEntrada(const conv_u8 *e,conv_u8 hash[32]) {
    conv_u8 b[240];memcpy(b,e,sizeof(b));memset(b+136,0,8);Hb_Hash(b,sizeof(b),hash);
}
void Mod_BaseUsa(conv_u8 h[32]) {
    static const conv_u8 usa[32]={0x93,0xf1,0xf9,0x11,0xe9,0xa2,0xbb,0xdf,0x92,0xe5,0x79,0x4f,0xc3,0x07,0x5d,0xdf,
        0x3f,0x87,0xdb,0x3d,0xf4,0xb1,0xcb,0x8c,0xfb,0xb0,0x44,0x87,0x21,0xc9,0x11,0x72};
    memcpy(h,usa,32);
}
void Mod_Fechar(ModPacote *p) {
    unsigned i;
    for(i=0;i<MOD_PARTES;i++)if(p->h[i])p->io->fechar(p->h[i]);
    free(p->conferidas);free(p->idx);memset(p,0,sizeof(*p));
}
int Mod_Ler(ModPacote *p,conv_u64 pos,void *b,unsigned n) {
    conv_u8 *out=(conv_u8 *)b;
    if(pos>p->total || n>p->total-pos)return 0;
    while(n) {
        unsigned parte=(unsigned)(pos/p->limite),ofs=(unsigned)(pos%p->limite),z=p->limite-ofs;
        if(z>n)z=n;
        if(parte>=p->partes || !p->io->ler(p->h[parte],ofs,out,z))return 0;
        pos+=z;out+=z;n-=z;
    }
    return 1;
}
const conv_u8 *Mod_Achar(const ModPacote *p,const char *rel) {
    unsigned lo=0,hi=p->n;
    while(lo<hi) {
        unsigned k=lo+(hi-lo)/2;
        const conv_u8 *e=p->idx+MOD_CAB+k*MOD_REG;
        if(strcmp((const char *)e,rel)<0)lo=k+1;else hi=k;
    }
    if(lo<p->n) {
        const conv_u8 *e=p->idx+MOD_CAB+lo*MOD_REG;
        if(!strcmp((const char *)e,rel))return e;
    }
    return NULL;
}
int Mod_Conferir(ModPacote *p,const conv_u8 *e) {
    unsigned k,resto,z;
    conv_u64 pos;
    conv_u8 *buf,hash[32];
    IsoSha sha;
    /* Entrada obtida de Mod_Achar no mesmo pacote, nunca descritor externo. */
    k=(unsigned)(e-(p->idx+MOD_CAB))/MOD_REG;
    if(k>=p->n || e!=p->idx+MOD_CAB+k*MOD_REG)return 0;
    if(p->conferidas[k])return p->conferidas[k]==1;
    p->conferidas[k]=2;
    buf=(conv_u8 *)malloc(64U*1024U);if(!buf)return 0;
    resto=Hb_Ler32(e+144);pos=Hb_Ler64(e+136);IsoSha_Iniciar(&sha);
    while(resto) {
        z=resto>64U*1024U?64U*1024U:resto;
        if(!Mod_Ler(p,pos,buf,z)) {free(buf);return 0;}
        IsoSha_Atualizar(&sha,buf,z);resto-=z;pos+=z;
    }
    free(buf);IsoSha_Final(&sha,hash);
    if(memcmp(hash,e+176,32))return 0;
    p->conferidas[k]=1;return 1;
}
int Mod_Abrir(ModPacote *p,IsoArquivos *io,const conv_u8 base[32]) {
    void *f;
    conv_u8 cab[MOD_CAB],hash[32],catalogo[32];
    conv_u64 tam,pos=0;
    unsigned n,i,j;
    int r=-1;
    memset(p,0,sizeof(*p));p->io=io;
    f=io->abrir(io->ctx,MOD_INDICE,0);if(!f)return io->existe && io->existe(io->ctx,MOD_INDICE)?-1:0;
    if(!io->tamanho(f,&tam) || !io->ler(f,0,cab,MOD_CAB))goto fim;
    n=Hb_Ler32(cab+24);
    if(memcmp(cab,"BT3-MODS-PACOTE\0",16) || Hb_Ler32(cab+16)!=1 || Hb_Ler32(cab+20)!=MOD_REG ||
       !n || n>MOD_MAX || tam!=MOD_CAB+n*MOD_REG || Hb_Ler32(cab+36)!=MOD_RECEITA)goto fim;
    p->idx=(conv_u8 *)malloc((unsigned)tam);if(!p->idx || !io->ler(f,0,p->idx,(unsigned)tam))goto fim;
    memset(p->idx+112,0,32);Hb_Hash(p->idx,(unsigned)tam,hash);memcpy(p->idx+112,cab+112,32);
    Hb_Catalogo(catalogo);
    if(memcmp(hash,cab+112,32) || memcmp(catalogo,cab+80,32))goto fim;
    for(j=144;j<MOD_CAB;j++)if(cab[j])goto fim;
    if(memcmp(base,cab+48,32)) {r=-2;goto fim;}
    p->n=n;p->partes=Hb_Ler32(cab+28);p->limite=Hb_Ler32(cab+32);p->total=Hb_Ler64(cab+40);
    if(!p->limite || p->limite>MOD_LIMITE || !p->partes || p->partes>MOD_PARTES ||
       p->total>(conv_u64)p->limite*MOD_PARTES ||
       p->partes!=(p->total?(p->total-1)/p->limite+1:1))goto fim;
    for(i=0;i<p->partes;i++) {
        char nome[32];
        conv_u64 esperado=i+1<p->partes?p->limite:p->total-(conv_u64)i*p->limite;
        sprintf(nome,"bt3-mods.%03u",i);p->h[i]=io->abrir(io->ctx,nome,0);
        if(!p->h[i] || !io->tamanho(p->h[i],&tam) || tam!=esperado)goto fim;
    }
    p->conferidas=(conv_u8 *)calloc(n,1);if(!p->conferidas)goto fim;
    for(i=0;i<n;i++) {
        const conv_u8 *e=p->idx+MOD_CAB+i*MOD_REG,*a=e+128;
        const char *tipo;
        unsigned resto=Hb_Ler32(a+16),estado=Hb_Ler32(a+20);
        if(!memchr(e,0,128) || !Mod_Caminho((const char *)e) || (i && strcmp((const char *)e-MOD_REG,(const char *)e)>=0) ||
           Hb_Ler64(a+8)!=pos || resto>0x7fffffffU || pos>p->total || resto>p->total-pos)goto fim;
        for(j=(unsigned)strlen((const char *)e)+1;j<128;j++)if(e[j])goto fim;
        for(j=272;j<MOD_REG;j++)if(e[j])goto fim;
        tipo=Conv_FormatoDe((const char *)e);
        if(!memchr(a+24,0,24) || (tipo?(strcmp(tipo,(const char *)a+24) || estado!=HB_LEGADO_BE):
           (a[24] || estado!=HB_OPACO)))goto fim;
        if(!tipo)p->sem_receita++;
        Mod_HashEntrada(e,hash);if(memcmp(hash,e+240,32))goto fim;
        pos+=resto;
    }
    if(pos!=p->total)goto fim;
    r=1;
fim:
    if(!io->fechar(f))r=-1;
    if(r!=1)Mod_Fechar(p);
    return r;
}
void Mod_Marca(char *s,unsigned pacote,unsigned sem_receita,unsigned soltos) {
    if(!pacote && !soltos)strcpy(s,"mods: nenhum");
    else sprintf(s,"mods: pacote %u arquivos (%u sem receita), soltos %u",pacote,sem_receita,soltos);
}
