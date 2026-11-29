/* Leitura e publicação do arquivo lógico sobre uma API pequena, sem SO. */
#ifndef ISO_CONJUNTO_H
#define ISO_CONJUNTO_H
#include "iso_partes.h"
typedef struct IsoArquivos {
    void *ctx;
    /* modo 0: somente leitura; 1: criação exclusiva com leitura/escrita. */
    void *(*abrir)(void *,const char *,int);
    int (*fechar)(void *);
    int (*tamanho)(void *,conv_u64 *);
    int (*ler)(void *,conv_u64,void *,unsigned);
    int (*gravar)(void *,conv_u64,const void *,unsigned);
    int (*sincronizar)(void *);
    int (*existe)(void *,const char *);
    int (*mover)(void *,const char *,const char *); /* nunca substitui */
    int (*apagar)(void *,const char *);
} IsoArquivos;
typedef struct IsoConjunto {
    IsoArquivos *arq;
    IsoPartes partes;
    void *h[IP_MAX];
    unsigned criados, publicados;
    int dividido, escrita, manifesto_criado;
} IsoConjunto;
int IsoConjunto_Abrir(IsoConjunto *c,IsoArquivos *a,const char *nome);
int IsoConjunto_Ler(IsoConjunto *c,conv_u64 pos,void *b,unsigned n);
int IsoConjunto_Fechar(IsoConjunto *c);
/* dividido=0 conserva o nome bt3-x360.iso e o temporário histórico. */
int IsoConjunto_Criar(IsoConjunto *c,IsoArquivos *a,conv_u64 total,conv_u32 limite,int dividido);
int IsoConjunto_Gravar(IsoConjunto *c,conv_u64 pos,const void *b,unsigned n);
int IsoConjunto_Reabrir(IsoConjunto *c);
int IsoConjunto_Publicar(IsoConjunto *c);
void IsoConjunto_Descartar(IsoConjunto *c);
#endif
