/* O leitor real do console abre o pacote e o arquivo solto, com conversão contada. */
#define main ModSonda_Main
#include "teste_mods.c"
#undef main
#include <xtl.h>
#include "iso360.h"
#include "mods360.h"
#include "f2/blocos.h"
#include <stdarg.h>
static ModPacote pacote;
static unsigned conversoes;
void *Heap_Alloc(int n,unsigned a,int t,int h) {(void)a;(void)t;(void)h;return malloc((unsigned)n);}
int gX360Log=1;
long long gTesteLentaIni,gTesteLentaFim;
long gTesteLentaUs;
volatile int gTesteDentro;
void Diario_Escrever(const char *s,...) {va_list a;va_start(a,s);vfprintf(stderr,s,a);va_end(a);fputc('\n',stderr);}
void Port_Abortar(void) {fputs("FALHA: leitor abortou\n",stderr);exit(9);}
int Filme360_BlocoKb(void) {return 0;}
Blocos *Blocos_Abrir(BlocosLer l,void *c,long t,long b,int h) {(void)l;(void)c;(void)t;(void)b;(void)h;return NULL;}
long Blocos_Ler(Blocos *b,long p,void *d,long n) {(void)b;(void)p;(void)d;(void)n;return -1;}
void Blocos_Conta(Blocos *b,BlocosConta *c) {(void)b;memset(c,0,sizeof(*c));}
void Blocos_Fechar(Blocos *b) {(void)b;}
const conv_u8 *Mods360_Achar(const char *rel) {return Mod_Achar(&pacote,rel);}
int Mods360_Ler(conv_u64 pos,void *b,unsigned n) {return Mod_Ler(&pacote,pos,b,n);}
int Mods360_Conferir(const conv_u8 *e) {return Mod_Conferir(&pacote,e);}
int __real_Conv_Arquivo(const char *,conv_u8 *,conv_ofs,conv_u8 *,char *,int);
int __wrap_Conv_Arquivo(const char *rel,conv_u8 *b,conv_ofs n,conv_u8 *f,char *msg,int nm) {
    conversoes++;return __real_Conv_Arquivo(rel,b,n,f,msg,nm);
}
void *Iso_Abrir(const char *rel);
void *Iso_DeArquivo(FILE *f,const char *rel);
size_t Iso_Ler(void *b,size_t t,size_t n,void *f);
int Iso_Fechar(void *f);
int Iso_Posicionar(void *f,long pos,int origem);
int main(int argc,char **argv) {
    IsoArquivos arq;
    conv_u8 base[32];
    unsigned i,vez;
    if(argc!=4 && argc!=5)return 2;
    io(&arq,argv[1]);Mod_BaseUsa(base);
    if(Mod_Abrir(&pacote,&arq,base)!=1)return 3;
    if(dados_lidos)return 10;
    Iso_Iniciar();if(Iso_Recusada())return 4;
    if(argc==5) {
        char rel[256];sprintf(rel,"mods/%s",argv[4]);
        if(!Iso_Abrir(rel))return 11;
        fputs("FALHA: entregou handle adulterado\n",stderr);return 10;
    }
    for(i=0;i<pacote.n;i++)for(vez=0;vez<2;vez++) {
        const conv_u8 *e=pacote.idx+MOD_CAB+i*MOD_REG;
        unsigned n=Hb_Ler32(e+144),pos=0;
        conv_u8 *buf=(conv_u8 *)malloc(n+1),*ref=(conv_u8 *)malloc(n+1);
        char rel[256],nome[2048];void *f;FILE *r;
        const char *raiz=Hb_Ler32(e+148)==HB_LEGADO_BE?argv[2]:argv[3];
        conv_u64 antes=dados_lidos;
        sprintf(rel,"mods/%s",e);sprintf(nome,"%s/%s",raiz,e);
        f=Iso_Abrir(rel);r=fopen(nome,"rb");if(!f || f==(void *)-1 || !r)return 5;
        if(dados_lidos-antes!=(Conv_FormatoDe((const char *)e) || !vez?n:0))return 12;
        if(fread(ref,1,n,r)!=n)return 5;
        fclose(r);
        if(Conv_FormatoDe((const char *)e)) {
            unsigned z=n<17?n:17;
            if(Iso_Ler(buf,1,z,f)!=z || memcmp(buf,ref,z) || Iso_Posicionar(f,0,SEEK_SET))return 5;
        }
        /* A carga tipada exige arquivo inteiro. Opacos continuam permitindo blocos. */
        while(pos<n) {
            unsigned z=Conv_FormatoDe((const char *)e)?n:n-pos>997?997:n-pos;
            if(Iso_Ler(buf+pos,1,z,f)!=z)return 5;
            pos+=z;
        }
        if(memcmp(buf,ref,n))return 6;
        Iso_Fechar(f);free(buf);free(ref);
    }
    if(conversoes)return 7;
    if(Iso_Abrir("mods/disc/DATA/AUSENTE.DAT")!=(void *)-1)return 7;
    {
        char nome[2048];FILE *f;void *v;
        unsigned n=Hb_Ler32(pacote.idx+MOD_CAB+MOD_REG+144);
        conv_u8 *buf=(conv_u8 *)malloc(n+1),*ref=(conv_u8 *)malloc(n+1);
        sprintf(nome,"%s/pzs3us1/00453.bin",argv[3]);f=fopen(nome,"rb");if(!f)return 8;
        v=Iso_DeArquivo(f,"pzs3us1/00453.bin");fclose(f);
        sprintf(nome,"%s/pzs3us1/00453.bin",argv[2]);f=fopen(nome,"rb");if(!f)return 8;
        if(fread(ref,1,n,f)!=n || Iso_Ler(buf,1,n,v)!=n || memcmp(buf,ref,n))return 8;
        fclose(f);Iso_Fechar(v);free(buf);free(ref);
        if(conversoes!=1)return 8;
    }
    Mod_Fechar(&pacote);puts("leitor real: pacote sem conversão, duas cargas e solto com conversão: tudo certo");return 0;
}
