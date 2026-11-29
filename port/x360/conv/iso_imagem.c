/* Identidade pelo executável e DBZP da USA; volume e tamanho da ISO podem mudar.
   Nada é publicado sem os limites, todos os conversores e a releitura integral. */
#include "iso_imagem.h"
#include "iso_conv.h"
#include "catalogo.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static conv_u32 u32(const conv_u8 *b) {
    return (conv_u32)b[0] | (conv_u32)b[1]<<8 | (conv_u32)b[2]<<16 | (conv_u32)b[3]<<24;
}
static conv_u32 b32(const conv_u8 *b) {
    return (conv_u32)b[0]<<24 | (conv_u32)b[1]<<16 | (conv_u32)b[2]<<8 | b[3];
}
static int cabe(IsoImagem *im, conv_u64 p, conv_u64 n) {
    return p<=im->volume && n<=im->volume-p;
}
/* Um componente, com duplicidade e ambas as ordens conferidas. */
static int achar(IsoImagem *im, conv_u64 p, unsigned n, const char *nome, conv_u64 *a, conv_u32 *t) {
    conv_u8 b[2048];
    unsigned s,k,z,achou=0;
    if (!n || n>1024U*1024U || !cabe(im,p,n)) return 0;
    for (s=0;s<n;s+=2048) {
        unsigned lim=n-s<2048?n-s:2048;
        if (!im->ler(im->ctx,0,p+s,b,lim)) return 0;
        for (k=0;k<lim && b[k];k+=z) {
            const conv_u8 *r=b+k;
            conv_u64 pos;
            unsigned tam;
            z=r[0];
            if (z<34 || z>lim-k || r[32]>z-33 || r[1] || r[26] || r[27] ||
                r[28]!=1 || r[29] || r[30] || r[31]!=1 || (r[25]!=0 && r[25]!=2) ||
                u32(r+2)!=b32(r+6) || u32(r+10)!=b32(r+14)) return 0;
            pos=(conv_u64)u32(r+2)*2048; tam=u32(r+10);
            if (!cabe(im,pos,tam)) return 0;
            if (strlen(nome)==r[32] && !memcmp(r+33,nome,r[32])) {
                if (achou++) return 0;
                *a=pos; *t=tam;
                if ((r[25]&2) != (strchr(nome,';')?0:2)) return 0;
            }
        }
    }
    return achou==1;
}
typedef struct Intervalo { conv_u64 pos; conv_u32 tam; } Intervalo;
static int ordem(const void *a, const void *b) {
    conv_u64 x=((const Intervalo *)a)->pos,y=((const Intervalo *)b)->pos;
    return x<y?-1:x>y;
}
static int identidade(IsoImagem *im, conv_u64 raiz, unsigned nt, const char *nome, unsigned tam,
                      const conv_u8 esperado[32], int bin) {
    conv_u64 a,dir=raiz;
    conv_u32 n=nt;
    conv_u8 b[65536],hash[32];
    IsoSha sha;
    if (bin && !achar(im,raiz,nt,"BIN",&dir,&n)) return 0;
    if (!achar(im,dir,n,nome,&a,&n) || n!=tam) return 0;
    IsoSha_Iniciar(&sha);
    while (n) {
        unsigned z=n>sizeof(b)?sizeof(b):n;
        if (!im->ler(im->ctx,2,a,b,z)) return 0;
        IsoSha_Atualizar(&sha,b,z); a+=z; n-=z;
    }
    IsoSha_Final(&sha,hash);
    return !memcmp(hash,esperado,32);
}
static int valor_cnf(const char *p,const char *chave,const char *valor) {
    unsigned achou=0;
    size_t nc=strlen(chave),nv=strlen(valor);
    while(*p) {
        const char *fim=p,*q,*v;
        while(*fim && *fim!='\r' && *fim!='\n')fim++;
        while(p<fim && (*p==' ' || *p=='\t'))p++;
        if((size_t)(fim-p)>=nc && !memcmp(p,chave,nc)) {
            q=p+nc;while(q<fim && (*q==' ' || *q=='\t'))q++;
            if(q<fim && *q=='=') {
                v=q+1;while(v<fim && (*v==' ' || *v=='\t'))v++;
                q=fim;while(q>v && (q[-1]==' ' || q[-1]=='\t'))q--;
                if(achou++ || (size_t)(q-v)!=nv || memcmp(v,valor,nv))return 0;
            }
        }
        p=fim;while(*p=='\r' || *p=='\n')p++;
    }
    return achou==1;
}
int IsoImagem_Inventariar(IsoImagem *im, char *erro, unsigned nmsg) {
    static const conv_u8 slus[32]={0x81,0x11,0x88,0xba,0x9b,0x41,0x65,0x00,0xd9,0x21,0xcd,0x4d,0x95,0x14,0xdf,0x0c,0xbf,0x42,0xf3,0xa4,0x1a,0x99,0xcf,0x5a,0xac,0x5a,0x3d,0xa3,0x71,0x71,0xbf,0x99};
    static const conv_u8 dbzp[32]={0x30,0xf6,0x1f,0x9c,0x78,0xc3,0x85,0x9e,0x5d,0xd4,0xfc,0xfd,0x8d,0xf6,0x75,0x3b,0x0f,0x2d,0x2c,0x64,0xbe,0xb9,0x24,0xb9,0x2d,0xa5,0xb2,0xea,0xaa,0x5e,0x09,0xcc};
    static const unsigned quantos[3]={1,3399,65201};
    conv_u8 b[2048], *tab=NULL;
    conv_u64 raiz,dir,ini,pa[3];
    conv_u32 nt,nd,tam,n,i,a,t,pt[3];
    Intervalo *v=NULL;
    conv_u64 fim_intervalo;
    int p,ok=0;
    const char *msg="ISO: descritor, estrutura ou limites inválidos";
    im->n=0;
    /* O teto é do planejamento/progresso, não do formato das posições. */
    if (im->tamanho<18*2048 || im->tamanho%2048 || im->tamanho>((conv_u64)32<<30) ||
        !im->ler(im->ctx,0,32768,b,2048) || memcmp(b,"\1CD001\1",7) ||
        u32(b+80)!=b32(b+84) || (conv_u64)u32(b+80)*2048>im->tamanho || u32(b+80)<18 ||
        memcmp(b+128,"\0\10\10\0",4) || b[156]<34 || !(b[181]&2) ||
        u32(b+158)!=b32(b+162) || u32(b+166)!=b32(b+170)) goto fim;
    im->volume=(conv_u64)u32(b+80)*2048;
    raiz=(conv_u64)u32(b+158)*2048; nt=u32(b+166);
    im->marca=im->original?IC_MARCA_POS:IM_MARCA_MOD;
    msg="ISO: SLUS_216.78 ou BIN/DBZP.BIN diferente do BT3 USA";
    if (!identidade(im,raiz,nt,"SLUS_216.78;1",2115684,slus,0) ||
        !identidade(im,raiz,nt,"DBZP.BIN;1",563996,dbzp,1)) goto fim;
    msg="ISO: SYSTEM.CNF incompatível com o BT3 USA";
    if(!achar(im,raiz,nt,"SYSTEM.CNF;1",&ini,&tam) || !tam || tam>1024 ||
       !im->ler(im->ctx,0,ini,b,tam) || memchr(b,0,tam))goto fim;
    b[tam]=0;
    if(!valor_cnf((char *)b,"BOOT2","cdrom0:\\SLUS_216.78;1") ||
       !valor_cnf((char *)b,"VER","1.00") || !valor_cnf((char *)b,"VMODE","NTSC"))goto fim;
    msg="ISO: DATA ou AFS inválido";
    if (!achar(im,raiz,nt,"DATA",&dir,&nd)) goto fim;
    for (p=0;p<3;p++) {
        char nome[32];
        sprintf(nome,"PZS3US%d.AFS;1",p);
        if (!achar(im,dir,nd,nome,&ini,&tam) || tam<16 ||
            !im->ler(im->ctx,0,ini,b,8) || memcmp(b,"AFS\0",4)) goto fim;
        pa[p]=ini; pt[p]=tam;
        n=u32(b+4);
        /* Entradas além da contagem da USA, em qualquer volume, ficam cruas: o executável da USA não as alcança por
           id global (File_OpenById e File_StartAdxById: ids <= 0 são do AFS0 com índice <= 0, 1..0xD47 do AFS1,
           0xD48 em diante do AFS2 com índice id-0xD48). Logo, AFS0 acima do índice 0 e AFS1 acima do 3398 não têm id
           global; no AFS2 o USA só pede os 65201 ids que o disco dele tem. As ids 0xD48+70000 em diante são das
           fases adicionadas pelo port (PORT_ADDED_STAGE_FILE): o AFS2 não passa de 70000 entradas. Os bytes são
           preservados e os limites validados, sem deslocar os ids. */
        if (n<quantos[p] || (p==2 && n>70000U) || 16+n*8>tam) goto fim;
        tab=(conv_u8 *)malloc(n*8+8); v=(Intervalo *)malloc((n+2)*sizeof(*v));
        if (!tab || !v || !im->ler(im->ctx,0,ini+8,tab,n*8+8)) goto fim;
        v[0].pos=0; v[0].tam=16+n*8;
        v[1].pos=u32(tab+n*8); v[1].tam=u32(tab+n*8+4);
        if (v[1].tam && v[1].tam!=n*48) goto fim;
        for (i=0;i<n;i++) {
            a=u32(tab+i*8);t=u32(tab+i*8+4);
            if (a>tam || t>tam-a || t>0x7fffffffU) goto fim;
            v[i+2].pos=a;v[i+2].tam=t;
            sprintf(nome,"pzs3us%d/%05u.bin",p,(unsigned)i);
            if (Conv_FormatoDe(nome) || im->todos) {
                ImEntrada *e;
                if ((!im->todos && (t>8U*1024U*1024U || !t)) ||
                    im->n>=(im->todos?70000U:IM_MAX_ENTRADAS-1)) goto fim;
                e=im->entradas+im->n; e->semantica=im->n++;
                e->pos=ini+a;e->tam=t;strcpy(e->nome,nome);
            }
        }
        qsort(v,n+2,sizeof(*v),ordem);
        fim_intervalo=0;
        for (i=0;i<n+2;i++) {
            if (v[i].pos>tam || v[i].tam>tam-v[i].pos ||
                (v[i].tam && v[i].pos<fim_intervalo)) goto fim;
            if(v[i].tam)fim_intervalo=v[i].pos+v[i].tam;
            if (im->original && p==0 && v[i].tam &&
                ini+v[i].pos<im->marca+512 && ini+v[i].pos+v[i].tam>im->marca) goto fim;
        }
        free(tab);tab=NULL;free(v);v=NULL;
    }
    for (p=0;p<3;p++) for (i=0;i<(unsigned)p;i++)
        if (pa[p]<pa[i]+pt[i] && pa[p]+pt[p]>pa[i]) goto fim;
    /* (Conversor global, 2a: o setor de sistema livre só servia ao selo v5 da modificada, que saiu; o híbrido grava
       o manifesto depois do volume e não toca nele. A USA, que tem dados ali, também passa pelo híbrido forçado.) */
    if (!im->todos && im->n!=3366) goto fim;
    ok=1;msg="tudo certo";
fim:
    free(tab);free(v);
    if (nmsg) {strncpy(erro,msg,nmsg-1);erro[nmsg-1]=0;}
    return ok;
}
typedef struct Original { unsigned id,tam; conv_u8 sha[32]; } Original;
static const Original originais[]={
#include "iso_originais.h"
};
int IsoImagem_HashIgual(const char *nome, unsigned n, const conv_u8 h[32]) {
    unsigned id,lo=0,hi=sizeof(originais)/sizeof(originais[0]);
    if (strncmp(nome,"pzs3us1/",8) || sscanf(nome+8,"%u.bin",&id)!=1) return 0;
    while (lo<hi) {unsigned m=lo+(hi-lo)/2;if (originais[m].id<id)lo=m+1;else hi=m;}
    if (lo==sizeof(originais)/sizeof(originais[0]) || originais[lo].id!=id || originais[lo].tam!=n) return 0;
    return !memcmp(h,originais[lo].sha,32);
}
int IsoImagem_Igual(const char *nome, const conv_u8 *b, unsigned n) {
    IsoSha s;conv_u8 h[32];
    IsoSha_Iniciar(&s);IsoSha_Atualizar(&s,b,n);IsoSha_Final(&s,h);
    return IsoImagem_HashIgual(nome,n,h);
}
void IsoImagem_HashCatalogo(conv_u8 h[32]) {
    /* Serialização canônica, sem padding nem dependência da ordem do host. */
    IsoSha s;unsigned i,j;conv_u8 b[8];
    IsoSha_Iniciar(&s);
    for(i=0;i<sizeof(originais)/sizeof(originais[0]);i++) {
        for(j=0;j<4;j++) {b[j]=(conv_u8)(originais[i].id>>(j*8));b[4+j]=(conv_u8)(originais[i].tam>>(j*8));}
        IsoSha_Atualizar(&s,b,8);IsoSha_Atualizar(&s,originais[i].sha,32);
    }
    IsoSha_Final(&s,h);
}
/* O catálogo do BT3 USA para a decisão por hash: as 3366 entradas de pzs3us1 com receita, na ordem do
   iso_originais.h, com o formato de cada posição pela tabela do conv.c. Montado na primeira chamada. */
const Catalogo *IsoImagem_Catalogo(void) {
    static Catalogo cat;
    static CatRegistro *r;
    unsigned i, n = sizeof(originais) / sizeof(originais[0]);
    char nome[32];
    if (cat.por_hash) return &cat;
    if (!r) r = (CatRegistro *)malloc(n * sizeof(*r));
    if (!r) return NULL;
    for (i = 0; i < n; i++) {
        sprintf(nome, "pzs3us1/%05u.bin", originais[i].id);
        r[i].parte = 1; r[i].id = originais[i].id; r[i].tam = originais[i].tam;
        r[i].formato = r[i].receita = Conv_FormatoDe(nome);
        memcpy(r[i].sha, originais[i].sha, 32);
    }
    cat.perfil = CAT_PERFIL_BT3; cat.r = r; cat.n = n; cat.formatos = NULL;
    return Cat_Preparar(&cat) ? &cat : NULL;
}
