#include "iso_conjunto.h"
#include <string.h>
static void nome(const IsoConjunto *c,unsigned i,int tmp,char *s) {
    if(c->dividido)IsoPartes_Nome(s,i,tmp);
    else strcpy(s,tmp?"bt3-x360.tmp":"bt3-x360.iso");
}
int IsoConjunto_Fechar(IsoConjunto *c) {
    unsigned i;int ok=1;
    for(i=0;i<c->partes.n;i++)if(c->h[i]) {
        if(!c->arq->fechar(c->h[i]))ok=0;
        c->h[i]=NULL;
    }
    return ok;
}
int IsoConjunto_Abrir(IsoConjunto *c,IsoArquivos *a,const char *s) {
    conv_u8 b[IP_TAM_MAX];
    conv_u64 tam;
    unsigned i;
    void *h;
    char caminho[512],*base;
    size_t n=strlen(s);
    memset(c,0,sizeof(*c));c->arq=a;
    if(n>=sizeof(caminho))return 0;
    c->dividido=n>=4 && !strcmp(s+n-4,".idx");
    if(!c->dividido) {
        c->h[0]=a->abrir(a->ctx,s,0);c->partes.n=1;
        if(!c->h[0] || !a->tamanho(c->h[0],&c->partes.total))goto falha;
        return 1;
    }
    h=a->abrir(a->ctx,s,0);
    if(!h)return 0;
    /* As duas versões do índice (iso_partes.h); o tamanho só limita a leitura. */
    i=a->tamanho(h,&tam) && tam>=IP_CAB && tam<=IP_TAM_MAX && a->ler(h,0,b,(unsigned)tam);
    if(!a->fechar(h))i=0;
    if(!i || !IsoPartes_Abrir(&c->partes,b,(unsigned)tam))return 0;
    strcpy(caminho,s);base=caminho;
    for(i=0;caminho[i];i++)if(caminho[i]=='/' || caminho[i]=='\\')base=caminho+i+1;
    if((size_t)(base-caminho)>sizeof(caminho)-32)return 0;
    for(i=0;i<c->partes.n;i++) {
        IsoPartes_Nome(base,i,0);
        c->h[i]=a->abrir(a->ctx,caminho,0);
        if(!c->h[i] || !a->tamanho(c->h[i],&tam) || tam!=IsoPartes_Tamanho(&c->partes,i))goto falha;
    }
    return 1;
falha:
    IsoConjunto_Fechar(c);return 0;
}
int IsoConjunto_Ler(IsoConjunto *c,conv_u64 pos,void *b,unsigned n) {
    conv_u8 *p=(conv_u8 *)b;
    if(pos>c->partes.total || n>c->partes.total-pos)return 0;
    if(!c->dividido)return c->arq->ler(c->h[0],pos,b,n);
    while(n) {
        unsigned i,z=n;conv_u32 ofs;
        if(!IsoPartes_Localizar(&c->partes,pos,&i,&ofs,&z) || !c->arq->ler(c->h[i],ofs,p,z))return 0;
        pos+=z;p+=z;n-=z;
    }
    return 1;
}
int IsoConjunto_Criar(IsoConjunto *c,IsoArquivos *a,conv_u64 total,conv_u32 limite,int dividido) {
    unsigned i;
    char s[40];
    memset(c,0,sizeof(*c));c->arq=a;c->dividido=dividido;c->escrita=1;
    if(!IsoPartes_Planejar(&c->partes,total,limite) || (!dividido && c->partes.n!=1))return 0;
    /* Os dois formatos públicos nunca coexistem numa pasta produzida por nós. */
    if(a->existe(a->ctx,"bt3-x360.iso") || a->existe(a->ctx,IP_MANIFESTO) ||
       (dividido && a->existe(a->ctx,"bt3-x360.itmp")))return 0;
    for(i=0;i<c->partes.n;i++) {
        nome(c,i,0,s);if(a->existe(a->ctx,s))return 0;
        nome(c,i,1,s);if(a->existe(a->ctx,s))return 0;
    }
    for(i=0;i<c->partes.n;i++) {
        nome(c,i,1,s);c->h[i]=a->abrir(a->ctx,s,1);
        if(!c->h[i]) {IsoConjunto_Descartar(c);return 0;}
        c->criados++;
    }
    return 1;
}
int IsoConjunto_Gravar(IsoConjunto *c,conv_u64 pos,const void *b,unsigned n) {
    const conv_u8 *p=(const conv_u8 *)b;
    if(!c->escrita || pos>c->partes.total || n>c->partes.total-pos)return 0;
    if(!c->dividido)return c->arq->gravar(c->h[0],pos,b,n);
    while(n) {
        unsigned i,z=n;conv_u32 ofs;
        if(!IsoPartes_Localizar(&c->partes,pos,&i,&ofs,&z) || !c->arq->gravar(c->h[i],ofs,p,z))return 0;
        pos+=z;p+=z;n-=z;
    }
    return 1;
}
int IsoConjunto_Reabrir(IsoConjunto *c) {
    unsigned i;
    conv_u64 tam;
    int ok=1;
    char s[40];
    for(i=0;i<c->partes.n;i++)if(c->h[i] && !c->arq->sincronizar(c->h[i]))ok=0;
    if(!IsoConjunto_Fechar(c))ok=0;
    c->escrita=0;
    if(!ok)return 0;
    for(i=0;i<c->partes.n;i++) {
        nome(c,i,1,s);c->h[i]=c->arq->abrir(c->arq->ctx,s,0);
        if(!c->h[i] || !c->arq->tamanho(c->h[i],&tam) || tam!=IsoPartes_Tamanho(&c->partes,i))return 0;
    }
    return 1;
}
int IsoConjunto_Publicar(IsoConjunto *c) {
    unsigned i;
    char s[40],t[40];
    conv_u8 b[IP_TAM_MAX],lido[IP_TAM_MAX];
    conv_u64 tamanho;
    void *h;
    int ok;
    unsigned n=0;
    if(!IsoConjunto_Fechar(c))return 0;
    if(c->dividido) {
        n=IsoPartes_Marca(&c->partes,b);
        h=c->arq->abrir(c->arq->ctx,"bt3-x360.itmp",1);
        if(!h)return 0;
        c->manifesto_criado=1;
        ok=c->arq->gravar(h,0,b,n) && c->arq->sincronizar(h);
        if(!c->arq->fechar(h))ok=0;
        if(!ok)return 0;
        h=c->arq->abrir(c->arq->ctx,"bt3-x360.itmp",0);
        if(!h)return 0;
        ok=c->arq->tamanho(h,&tamanho) && tamanho==n &&
            c->arq->ler(h,0,lido,n) && !memcmp(b,lido,n);
        if(!c->arq->fechar(h))ok=0;
        if(!ok)return 0;
    }
    for(i=0;i<c->partes.n;i++) {
        nome(c,i,1,s);nome(c,i,0,t);
        if(!c->arq->mover(c->arq->ctx,s,t))return 0;
        c->publicados++;
    }
    if(c->dividido && !c->arq->mover(c->arq->ctx,"bt3-x360.itmp",IP_MANIFESTO))return 0;
    c->manifesto_criado=0;c->criados=c->publicados=0;
    return 1;
}
void IsoConjunto_Descartar(IsoConjunto *c) {
    unsigned i;char s[40];
    IsoConjunto_Fechar(c);
    for(i=0;i<c->criados;i++) {
        nome(c,i,i>=c->publicados,s);c->arq->apagar(c->arq->ctx,s);
    }
    if(c->manifesto_criado)c->arq->apagar(c->arq->ctx,"bt3-x360.itmp");
    c->criados=c->publicados=0;c->manifesto_criado=0;
}
