#include "iso_partes.h"
#include <stdio.h>
#include <string.h>
static conv_u32 ip32(const conv_u8 *b) {
    return (conv_u32)b[0]|(conv_u32)b[1]<<8|(conv_u32)b[2]<<16|(conv_u32)b[3]<<24;
}
static void gravar(conv_u8 *b,conv_u32 v) {
    unsigned i;for(i=0;i<4;i++)b[i]=(conv_u8)(v>>(8*i));
}
/* CRC32 (o do zlib) do índice inteiro com o campo do CRC (36..39) zerado: o mesmo do dividir_imagem.py. */
static conv_u32 crc(const conv_u8 *b,unsigned n) {
    conv_u32 c=0xFFFFFFFFu;unsigned i,k;
    for(i=0;i<n;i++) {
        c^=i>=36 && i<40?0:b[i];
        for(k=0;k<8;k++)c=(c>>1)^((0u-(c&1))&0xEDB88320u);
    }
    return ~c;
}
int IsoPartes_Planejar(IsoPartes *p,conv_u64 total,conv_u32 limite) {
    conv_u64 n;
    if (!total || !limite || limite>IP_LIMITE || limite%2048 || total%2048) return 0;
    n=(total-1)/limite+1;
    if (n>IP_MAX) return 0;
    memset(p,0,sizeof(*p));p->total=total;p->limite=limite;p->n=(unsigned)n;p->versao=IP_V2;return 1;
}
unsigned IsoPartes_Bytes(unsigned versao,unsigned n) {
    if (!n || n>IP_MAX) return 0;
    return versao==IP_V1?IP_CAB+8*n:versao==IP_V2?IP_CAB+8*n+32:0;
}
int IsoPartes_Abrir(IsoPartes *p,const conv_u8 *b,unsigned n) {
    IsoPartes novo;
    unsigned i,k;
    if (n<IP_CAB || memcmp(b,"BT3X360-PARTES\0\0",16)) return 0;
    memset(&novo,0,sizeof(novo));
    novo.versao=ip32(b+16);novo.n=ip32(b+20);
    novo.total=(conv_u64)ip32(b+24)|((conv_u64)ip32(b+28)<<32);novo.limite=ip32(b+32);
    if (!IsoPartes_Bytes(novo.versao,novo.n) || n!=IsoPartes_Bytes(novo.versao,novo.n) || crc(b,n)!=ip32(b+36) ||
        !novo.limite || novo.limite>IP_PARTE_MAX || novo.limite%2048 || !novo.total ||
        novo.total>(conv_u64)novo.n*novo.limite || novo.total<=(conv_u64)(novo.n-1)*novo.limite) return 0;
    for (i=0;i<novo.n;i++) {
        k=IP_CAB+8*i;
        if (ip32(b+k)!=IsoPartes_Tamanho(&novo,i) || ip32(b+k+4)) return 0;
    }
    if (novo.versao==IP_V2) memcpy(novo.sha,b+IP_CAB+8*novo.n,32);
    *p=novo;return 1;
}
unsigned IsoPartes_Marca(const IsoPartes *p,conv_u8 b[IP_TAM_MAX]) {
    unsigned i,n=IsoPartes_Bytes(IP_V2,p->n);
    memset(b,0,IP_TAM_MAX);memcpy(b,"BT3X360-PARTES",14);
    gravar(b+16,IP_V2);gravar(b+20,p->n);gravar(b+24,(conv_u32)p->total);
    gravar(b+28,(conv_u32)(p->total>>32));gravar(b+32,p->limite);
    for(i=0;i<p->n;i++)gravar(b+IP_CAB+8*i,IsoPartes_Tamanho(p,i));
    memcpy(b+IP_CAB+8*p->n,p->sha,32);
    gravar(b+36,crc(b,n));
    return n;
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
