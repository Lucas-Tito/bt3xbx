#include "iso_partes.h"
#include <stdio.h>
#include <string.h>
static conv_u32 ip32(const conv_u8 *b) {
    return (conv_u32)b[0]|(conv_u32)b[1]<<8|(conv_u32)b[2]<<16|(conv_u32)b[3]<<24;
}
static void gravar(conv_u8 *b,conv_u32 v) {
    unsigned i;for(i=0;i<4;i++)b[i]=(conv_u8)(v>>(8*i));
}
int IsoPartes_Planejar(IsoPartes *p,conv_u64 total,conv_u32 limite) {
    conv_u64 n;
    if (!total || !limite || limite>IP_LIMITE || limite%2048 || total%2048) return 0;
    n=(total-1)/limite+1;
    if (n>IP_MAX) return 0;
    memset(p,0,sizeof(*p));p->total=total;p->limite=limite;p->n=(unsigned)n;return 1;
}
int IsoPartes_Abrir(IsoPartes *p,const conv_u8 b[IP_TAM]) {
    unsigned i;
    if (memcmp(b,"BT3X360-PARTES\0\0\0",16) || ip32(b+16)!=1 || ip32(b+20)!=IP_TAM ||
        !IsoPartes_Planejar(p,(conv_u64)ip32(b+24)|((conv_u64)ip32(b+28)<<32),ip32(b+32)) ||
        p->n!=ip32(b+36)) return 0;
    for(i=72;i<IP_TAM;i++)if(b[i])return 0;
    memcpy(p->sha,b+40,32);return 1;
}
void IsoPartes_Marca(const IsoPartes *p,conv_u8 b[IP_TAM]) {
    memset(b,0,IP_TAM);memcpy(b,"BT3X360-PARTES",14);
    gravar(b+16,1);gravar(b+20,IP_TAM);gravar(b+24,(conv_u32)p->total);
    gravar(b+28,(conv_u32)(p->total>>32));gravar(b+32,p->limite);gravar(b+36,p->n);
    memcpy(b+40,p->sha,32);
}
conv_u32 IsoPartes_Tamanho(const IsoPartes *p,unsigned i) {
    conv_u64 resto;
    if (i>=p->n)return 0;
    resto=p->total-(conv_u64)i*p->limite;
    return resto>p->limite?p->limite:(conv_u32)resto;
}
int IsoPartes_Localizar(const IsoPartes *p,conv_u64 pos,unsigned *i,conv_u32 *ofs,unsigned *n) {
    conv_u32 resto;
    if (pos>=p->total)return 0;
    *i=(unsigned)(pos/p->limite);*ofs=(conv_u32)(pos%p->limite);
    resto=IsoPartes_Tamanho(p,*i)-*ofs;
    if (*n>resto)*n=resto;
    return *n!=0;
}
void IsoPartes_Nome(char *s,unsigned i,int temporario) {
    sprintf(s,temporario?"bt3-x360.t%02u":"bt3-x360.%03u",i);
}
