/* União cumulativa das identidades confirmadas; corrupção nunca dispensa o aviso. */
#include "mods.h"
#include <stdlib.h>
#include <string.h>
#define VISTOS "mods-vistos.bin"
#define VISTOS_TMP "mods-vistos.tmp"
#define VISTOS_MAX 1000000U
static int ordem(const void *a,const void *b) {return memcmp(a,b,32);}
void Mod_Identidade(const char *rel,conv_u64 tam,conv_u8 id[32]) {
    IsoSha s;conv_u8 b[8];Hb_Gravar64(b,tam);
    IsoSha_Iniciar(&s);IsoSha_Atualizar(&s,"solto\0",6);
    IsoSha_Atualizar(&s,rel,(unsigned)strlen(rel)+1);IsoSha_Atualizar(&s,b,8);IsoSha_Final(&s,id);
}
int Mod_Adicionar(ModLista *l,const conv_u8 id[32]) {
    if(l->n==l->capacidade) {
        unsigned cap=l->capacidade?l->capacidade*2:256;
        conv_u8 *b;
        if(cap>VISTOS_MAX)cap=VISTOS_MAX;
        if(cap<=l->n)return 0;
        b=(conv_u8 *)realloc(l->ids,cap*32);if(!b)return 0;
        l->ids=b;l->capacidade=cap;
    }
    memcpy(l->ids+32*l->n++,id,32);return 1;
}
void Mod_Ordenar(ModLista *l) {
    unsigned i,n=0;
    if(!l->n)return;
    qsort(l->ids,l->n,32,ordem);
    for(i=0;i<l->n;i++)if(!n || memcmp(l->ids+i*32,l->ids+(n-1)*32,32)) {
        memmove(l->ids+n*32,l->ids+i*32,32);n++;
    }
    l->n=n;
}
int Mod_Contem(const ModLista *l,const conv_u8 id[32]) {
    return l->n && bsearch(id,l->ids,l->n,32,ordem)!=NULL;
}
void Mod_Limpar(ModLista *l) {free(l->ids);memset(l,0,sizeof(*l));}
int Mod_VistosLer(ModLista *l,IsoArquivos *io) {
    void *f=io->abrir(io->ctx,VISTOS,0);
    conv_u8 cab[64],hash[32];conv_u64 tam;unsigned i,n;
    int ok=0;
    Mod_Limpar(l);if(!f)return 0;
    if(!io->tamanho(f,&tam) || !io->ler(f,0,cab,64) || memcmp(cab,"BT3-MODS-VISTOS\0",16) ||
       Hb_Ler32(cab+16)!=1)goto fim;
    for(i=24;i<32;i++)if(cab[i])goto fim;
    n=Hb_Ler32(cab+20);if(n>VISTOS_MAX || tam!=64+n*32)goto fim;
    l->ids=(conv_u8 *)malloc(n*32+1);if(!l->ids || !io->ler(f,64,l->ids,n*32))goto fim;
    l->n=l->capacidade=n;Hb_Hash(l->ids,n*32,hash);
    if(memcmp(hash,cab+32,32))goto fim;
    for(i=1;i<n;i++)if(memcmp(l->ids+(i-1)*32,l->ids+i*32,32)>=0)goto fim;
    ok=1;
fim:
    if(!io->fechar(f))ok=0;
    if(!ok)Mod_Limpar(l);
    return ok;
}
int Mod_VistosGravar(ModLista *l,IsoArquivos *io) {
    conv_u8 cab[64];void *f;int ok;
    Mod_Ordenar(l);memset(cab,0,sizeof(cab));memcpy(cab,"BT3-MODS-VISTOS\0",16);
    Hb_Gravar32(cab+16,1);Hb_Gravar32(cab+20,l->n);Hb_Hash(l->ids,l->n*32,cab+32);
    /* Temporário de uma confirmação interrompida nunca é interpretado como visto. */
    if(io->existe(io->ctx,VISTOS_TMP) && !io->apagar(io->ctx,VISTOS_TMP))return 0;
    f=io->abrir(io->ctx,VISTOS_TMP,1);if(!f)return 0;
    ok=io->gravar(f,0,cab,64) && io->gravar(f,64,l->ids,l->n*32) && io->sincronizar(f);
    if(!io->fechar(f))ok=0;
    if(ok && io->existe(io->ctx,VISTOS))ok=io->apagar(io->ctx,VISTOS);
    if(ok)ok=io->mover(io->ctx,VISTOS_TMP,VISTOS);
    if(!ok)io->apagar(io->ctx,VISTOS_TMP);
    return ok;
}
