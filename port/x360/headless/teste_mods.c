/* Exercita o núcleo de boot real, inclusive E/S, registro e leitura atravessando partes. */
#define _FILE_OFFSET_BITS 64
#define _POSIX_C_SOURCE 200809L
#include "mods_pasta.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <fcntl.h>
static void *partes_abertas[MOD_PARTES];
static conv_u64 dados_lidos;
static void caminho(void *ctx,const char *nome,char *s) {sprintf(s,"%s/%s",(const char *)ctx,nome);}
static void *abrir(void *ctx,const char *nome,int modo) {
    char s[2048];int fd;
    caminho(ctx,nome,s);
    if(!modo) {
        FILE *f=fopen(s,"rb");unsigned parte;
        if(strlen(nome)==12 && sscanf(nome,"bt3-mods.%u",&parte)==1 && parte<MOD_PARTES)partes_abertas[parte]=f;
        return f;
    }
    fd=open(s,O_CREAT|O_EXCL|O_RDWR,0600);if(fd<0)return NULL;
    return fdopen(fd,"w+b");
}
static int fechar(void *f) {
    unsigned i;for(i=0;i<MOD_PARTES;i++)if(partes_abertas[i]==f)partes_abertas[i]=NULL;
    return !fclose((FILE *)f);
}
static int tamanho(void *h,conv_u64 *n) {
    FILE *f=(FILE *)h;
    if(fseeko(f,0,SEEK_END) || ftello(f)<0)return 0;
    *n=(conv_u64)ftello(f);return 1;
}
static int ler(void *h,conv_u64 p,void *b,unsigned n) {
    unsigned i;for(i=0;i<MOD_PARTES;i++)if(partes_abertas[i]==h) {dados_lidos+=n;break;}
    return !fseeko((FILE *)h,p,SEEK_SET) && fread(b,1,n,(FILE *)h)==n;
}
static int gravar(void *h,conv_u64 p,const void *b,unsigned n) {return !fseeko((FILE *)h,p,SEEK_SET) && fwrite(b,1,n,(FILE *)h)==n;}
static int sync_arq(void *h) {return !fflush((FILE *)h) && !fsync(fileno((FILE *)h));}
static int existe(void *ctx,const char *nome) {char s[2048];caminho(ctx,nome,s);return !access(s,F_OK);}
static int apagar(void *ctx,const char *nome) {char s[2048];caminho(ctx,nome,s);return !remove(s);}
static int mover(void *ctx,const char *de,const char *para) {
    char a[2048],b[2048];caminho(ctx,de,a);caminho(ctx,para,b);
    if(!access(b,F_OK))return 0;
    return !rename(a,b);
}
static void io(IsoArquivos *a,const char *p) {
    memset(a,0,sizeof(*a));a->ctx=(void *)p;a->abrir=abrir;a->fechar=fechar;a->tamanho=tamanho;
    a->ler=ler;a->gravar=gravar;a->sincronizar=sync_arq;a->existe=existe;a->mover=mover;a->apagar=apagar;
}
int main(int argc,char **argv) {
    IsoArquivos a,saves;
    ModSessao s;
    conv_u8 base[32];
    char marca[128];
    unsigned i;
    if(argc==6 && !strcmp(argv[1],"gerar"))return Mod_Gerar(argv[2],argv[3],argv[4],(unsigned)atoi(argv[5]));
    if(argc!=5 && argc!=6)return 2;
    Mod_BaseUsa(base);if(!strcmp(argv[3],"outra"))base[0]^=1;
    io(&a,argv[1]);io(&saves,argv[2]);
    if(!Mod_Preparar(&s,&a,&saves,argv[1],base)) {
        fprintf(stderr,"RECUSADO %d\n",s.erro);Mod_Encerrar(&s);return 1;
    }
    Mod_Marca(marca,s.pacote.n,s.pacote.sem_receita,s.soltos);puts(marca);
    printf("avisos: %u\n",s.avisos);
    if(dados_lidos) {fputs("FALHA: boot leu payload\n",stderr);return 5;}
    /* Índice, busca binária e leituras em blocos devem dar os hashes do índice. */
    for(i=0;i<s.pacote.n;i++) {
        const conv_u8 *e=s.pacote.idx+MOD_CAB+i*MOD_REG,*a0=e+128;
        conv_u64 at=Hb_Ler64(a0+8);
        unsigned resto=Hb_Ler32(a0+16);
        conv_u8 b[997],h[32];IsoSha sha;
        conv_u64 antes;
        if(Mod_Achar(&s.pacote,(const char *)e)!=e)return 3;
        if(!Mod_Conferir(&s.pacote,e)) {
            antes=dados_lidos;
            if(Mod_Conferir(&s.pacote,e) || dados_lidos!=antes)return 5;
            fprintf(stderr,"RECUSADO conteudo %s\n",e);return 3;
        }
        antes=dados_lidos;
        if(!Mod_Conferir(&s.pacote,e) || dados_lidos!=antes)return 5;
        IsoSha_Iniciar(&sha);
        while(resto) {
            unsigned z=resto>sizeof(b)?sizeof(b):resto;
            if(!Mod_Ler(&s.pacote,at,b,z))return 3;
            IsoSha_Atualizar(&sha,b,z);resto-=z;at+=z;
        }
        IsoSha_Final(&sha,h);if(memcmp(h,a0+48,32))return 3;
    }
    if(!strcmp(argv[4],"confirmar") && s.avisos && !Mod_Confirmar(&s,&saves))return 4;
    Mod_Encerrar(&s);puts("tudo certo");return 0;
}
