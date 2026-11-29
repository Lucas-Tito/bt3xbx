/* O manifesto inteiro e o payload são autenticados antes de iniciar o jogo.
   Cada registro também vincula representação, tipo e identidade do catálogo. */
#include "hibrido.h"
#include "catalogo.h"
#include <stdio.h>
#include <string.h>

conv_u32 Hb_Ler32(const conv_u8 *b) {
    return (conv_u32)b[0] | (conv_u32)b[1]<<8 | (conv_u32)b[2]<<16 | (conv_u32)b[3]<<24;
}
conv_u64 Hb_Ler64(const conv_u8 *b) { return Hb_Ler32(b) | (conv_u64)Hb_Ler32(b+4)<<32; }
void Hb_Gravar32(conv_u8 *b, conv_u32 n) {
    unsigned i; for(i=0;i<4;i++) b[i]=(conv_u8)(n>>(i*8));
}
void Hb_Gravar64(conv_u8 *b, conv_u64 n) {
    unsigned i; for(i=0;i<8;i++) b[i]=(conv_u8)(n>>(i*8));
}
void Hb_Hash(const void *b, unsigned n, conv_u8 h[32]) {
    IsoSha s; IsoSha_Iniciar(&s); IsoSha_Atualizar(&s,b,n); IsoSha_Final(&s,h);
}
void Hb_Catalogo(conv_u8 h[32]) { IsoImagem_HashCatalogo(h); }
const conv_u8 *Hb_Entrada(const HbManifesto *m, unsigned part, unsigned id) {
    unsigned lo=0, hi=m->n;
    while(lo<hi) {
        unsigned k=lo+(hi-lo)/2;
        const conv_u8 *e=m->b+HB_CAB+k*HB_REG;
        unsigned p=Hb_Ler32(e), j=Hb_Ler32(e+4);
        if(p<part || (p==part && j<id))lo=k+1;else hi=k;
    }
    if(lo<m->n) {
        const conv_u8 *e=m->b+HB_CAB+lo*HB_REG;
        if(Hb_Ler32(e)==part && Hb_Ler32(e+4)==id)return e;
    }
    return NULL;
}
int Hb_Decidir(unsigned part, unsigned id, const char *tipo, conv_u32 tam, const conv_u8 h[32], char base[32],
               int *outra) {
    const Catalogo *c = IsoImagem_Catalogo();
    const CatRegistro *r;
    int estado;
    base[0] = 0;
    if (outra) *outra = 0;
    if (!c) return 0;
    estado = Cat_Decidir(c, part, id, tipo, tam, h, &r, outra);
    if (estado == CAT_LEGADO_BE) sprintf(base, "pzs3us%u/%05u.bin", (unsigned)r->parte, (unsigned)r->id);
    return estado == CAT_LEGADO_BE ? (int)HB_LEGADO_BE : estado == CAT_CRU_LE ? (int)HB_CRU_LE : (int)HB_OPACO;
}
int Hb_ConferirEntrada(const conv_u8 *e, const void *b, unsigned n) {
    conv_u8 h[32];
    if(!e || Hb_Ler32(e+16)!=n)return 0;
    Hb_Hash(b,n,h);return !memcmp(h,e+48,32);
}
int Hb_Abrir(HbManifesto *m, conv_u8 *b, unsigned n, const conv_u8 r[HB_RODAPE], conv_u64 total) {
    HbManifesto novo;
    conv_u8 h[32];
    unsigned i, part=0, id=0;
    
    memset(m,0,sizeof(*m));memset(&novo,0,sizeof(novo));
    if(memcmp(r,"BT3HIB-PILOTO\0\0\0\0",16) || Hb_Ler32(r+16)!=HB_VERSAO ||
       Hb_Ler32(r+20)!=HB_RODAPE || Hb_Ler64(r+24)!=total || Hb_Ler32(r+40)!=n ||
       n<HB_CAB || n>HB_CAB+HB_MAX*HB_REG)return 0;
    for(i=44;i<48;i++)if(r[i])return 0;
    for(i=80;i<HB_RODAPE;i++)if(r[i])return 0;
    novo.origem=Hb_Ler64(r+32);
    if(novo.origem%2048 || novo.origem<18*2048 ||
       ((novo.origem+(conv_u64)n+HB_RODAPE+2047)&~(conv_u64)2047)!=total)return 0;
    Hb_Hash(b,n,h);if(memcmp(h,r+48,32))return 0;
    if(memcmp(b,"BT3HIB-SEMANTICO\0",16) || Hb_Ler32(b+16)!=HB_VERSAO ||
       Hb_Ler32(b+20)!=HB_REG || !(novo.n=Hb_Ler32(b+24)) || novo.n>HB_MAX ||
       HB_CAB+novo.n*HB_REG!=n || Hb_Ler32(b+28)!=1 || Hb_Ler64(b+32)!=novo.origem)return 0;
    Hb_Catalogo(h);if(memcmp(h,b+104,32))return 0;
    for(i=136;i<HB_CAB;i++)if(b[i])return 0;
    for(i=0;i<novo.n;i++) {
        const conv_u8 *e=b+HB_CAB+i*HB_REG;
        unsigned p=Hb_Ler32(e), j=Hb_Ler32(e+4), tam=Hb_Ler32(e+16), estado=Hb_Ler32(e+20);
        conv_u64 pos=Hb_Ler64(e+8);
        char nome[32];
        const char *tipo;
        char base[32];
        if(p>2 || j>=100000 || pos>novo.origem || tam>novo.origem-pos ||
           (i && (p<part || (p==part && j!=id+1))) || (!i && (p || j)) ||
           (i && p!=part && (p!=part+1 || j)))return 0;
        /* Os AFS são disjuntos, mas podem estar em qualquer ordem física.
           A sobreposição e a igualdade com os índices são conferidas no inventário.
           A mesma regra do inventário para as entradas extras: o AFS0 termina no índice 0 ou depois (extras cruas acima
           dele), o AFS1 no 3398 ou depois (a USA tem 3399). */
        if(i && p!=part && (part==1 && id<3398))return 0;
        part=p;id=j;

        sprintf(nome,"pzs3us%u/%05u.bin",p,j);tipo=Conv_FormatoDe(nome);
        if(tipo) {
            if(strlen(tipo)>=24 || memcmp(e+24,tipo,strlen(tipo)+1))return 0;
            { unsigned k; for(k=(unsigned)strlen(tipo)+1;k<24;k++)if(e[24+k])return 0; }
            /* A mesma decisão do instalador: hash igual na mesma posição, ou em outra do mesmo formato. */
            if((int)estado!=Hb_Decidir(p,j,tipo,tam,e+80,base,NULL))return 0;
            if(estado==HB_CRU_LE && memcmp(e+48,e+80,32))return 0;
        } else {
            unsigned k;for(k=24;k<48;k++)if(e[k])return 0;
            if(estado!=HB_OPACO || memcmp(e+48,e+80,32))return 0;
        }
    }
    if(part!=2 || id<65200)return 0;
    novo.b=b;novo.total=total;*m=novo;return 1;
}
