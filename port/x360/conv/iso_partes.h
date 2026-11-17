/* Arquivo lógico de 64 bits. O manifesto não ocupa nem altera o índice dos AFS. */
#ifndef ISO_PARTES_H
#define ISO_PARTES_H
#include "conv.h"
#define IP_LIMITE 0xfff00000U
#define IP_MAX 32
#define IP_MANIFESTO "bt3-x360.idx"
#define IP_TAM 512
typedef struct IsoPartes {
    conv_u64 total;
    conv_u32 limite;
    unsigned n;
    conv_u8 sha[32];
} IsoPartes;
int IsoPartes_Planejar(IsoPartes *p,conv_u64 total,conv_u32 limite);
int IsoPartes_Abrir(IsoPartes *p,const conv_u8 b[IP_TAM]);
void IsoPartes_Marca(const IsoPartes *p,conv_u8 b[IP_TAM]);
conv_u32 IsoPartes_Tamanho(const IsoPartes *p,unsigned i);
int IsoPartes_Localizar(const IsoPartes *p,conv_u64 pos,unsigned *i,conv_u32 *ofs,unsigned *n);
void IsoPartes_Nome(char *s,unsigned i,int temporario);
#endif
