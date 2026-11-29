/* Conversor de PC sem dependência de Python em execução. Núcleo e formatos do console. */
#define _FILE_OFFSET_BITS 64
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <time.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <windows.h>
#include <io.h>
#define abrir_fd _open
#define fechar_fd _close
#define fd_arquivo _fdopen
#define pos64 _fseeki64
#define conta64 _ftelli64
#define numero_fd _fileno
#define sync_fd _commit
#define EXTRA_BIN _O_BINARY
#else
#include <unistd.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#define abrir_fd open
#define fechar_fd close
#define fd_arquivo fdopen
#define pos64 fseeko
#define conta64 ftello
#define numero_fd fileno
#define sync_fd fsync
#define EXTRA_BIN 0
extern long syscall(long,...);
#endif
#include "iso_conv.h"
#include "mods_pasta.h"
#include "iso_conjunto.h"
#include "iso_selo.h"
typedef struct Pc {
    FILE *origem;
    IsoArquivos arquivos;
    IsoConjunto saida;
    char pasta[1024];
    conv_u64 total;
    conv_u32 limite;
    IsoSha sha;
    int porcento;
} Pc;
static int caminho(void *ctx,const char *nome,char *b) {
    Pc *p=(Pc *)ctx;
    if(strlen(p->pasta)+strlen(nome)+2>=2048)return 0;
    sprintf(b,"%s/%s",p->pasta,nome);return 1;
}
static void *abrir(void *ctx,const char *nome,int modo) {
    char b[2048];FILE *f;int fd;
    if(!caminho(ctx,nome,b))return NULL;
    if(!modo)return fopen(b,"rb");
    fd=abrir_fd(b,O_RDWR|O_CREAT|O_EXCL|EXTRA_BIN,0600);
    if(fd<0)return NULL;
    f=fd_arquivo(fd,"w+b");if(!f)fechar_fd(fd);return f;
}
static int fechar(void *h) {return fclose((FILE *)h)==0;}
static int tamanho(void *h,conv_u64 *n) {
    FILE *f=(FILE *)h;
    if(pos64(f,0,SEEK_END))return 0;
    if(conta64(f)<0)return 0;
    *n=(conv_u64)conta64(f);return 1;
}
static int ler_arq(void *h,conv_u64 pos,void *b,unsigned n) {
    FILE *f=(FILE *)h;return !pos64(f,pos,SEEK_SET) && fread(b,1,n,f)==n;
}
static int gravar_arq(void *h,conv_u64 pos,const void *b,unsigned n) {
    FILE *f=(FILE *)h;return !pos64(f,pos,SEEK_SET) && fwrite(b,1,n,f)==n;
}
static int sincronizar(void *h) {
    FILE *f=(FILE *)h;return !fflush(f) && !sync_fd(numero_fd(f));
}
static int existe(void *ctx,const char *nome) {
    char b[2048];struct stat s;
    if(!caminho(ctx,nome,b))return 1;
    return !stat(b,&s) || errno!=ENOENT;
}
static int mover(void *ctx,const char *de,const char *para) {
    char a[2048],b[2048];
    if(!caminho(ctx,de,a) || !caminho(ctx,para,b))return 0;
#ifdef _WIN32
    return MoveFileA(a,b)!=0;
#else
    return !syscall(SYS_renameat2,AT_FDCWD,a,AT_FDCWD,b,1);
#endif
}
static int apagar(void *ctx,const char *nome) {
    char b[2048];return caminho(ctx,nome,b) && !remove(b);
}
static int io_tamanho(void *ctx,int qual,conv_u64 *n) {
    Pc *p=(Pc *)ctx;
    if(qual){*n=p->saida.partes.total;return 1;}
    return tamanho(p->origem,n);
}
static int io_ler(void *ctx,int qual,conv_u64 pos,void *b,unsigned n) {
    Pc *p=(Pc *)ctx;
    return qual==1?IsoConjunto_Ler(&p->saida,pos,b,n):ler_arq(p->origem,pos,b,n);
}
static int io_esperar(void *ctx) {(void)ctx;return 1;}
static int io_enviar(void *ctx,conv_u64 pos,const void *b,unsigned n) {
    Pc *p=(Pc *)ctx;IsoSha_Atualizar(&p->sha,b,n);
    return IsoConjunto_Gravar(&p->saida,pos,b,n);
}
static void io_hash(void *ctx,conv_u8 *h) {
    Pc *p=(Pc *)ctx;IsoSha_Final(&p->sha,h);memcpy(p->saida.partes.sha,h,32);
}
static void *alocar(unsigned n) {
    char *base=(char *)malloc(n+127+sizeof(void *));
    size_t pos;
    void *p;
    if(!base)return NULL;
    pos=(size_t)(base+sizeof(void *));pos=(pos+127)&~(size_t)127;p=(void *)pos;
    ((void **)p)[-1]=base;return p;
}
static void liberar(void *p) {if(p)free(((void **)p)[-1]);}
static conv_u32 relogio(void) {return (conv_u32)((double)clock()*1000.0/CLOCKS_PER_SEC);}
static int espaco(void *ctx) {
    Pc *p=(Pc *)ctx;
#ifdef _WIN32
    ULARGE_INTEGER livre;
    return GetDiskFreeSpaceExA(p->pasta,&livre,NULL,NULL) && livre.QuadPart>=p->total+1048576;
#else
    struct statvfs s;
    return !statvfs(p->pasta,&s) && (conv_u64)s.f_bavail*s.f_frsize>=p->total+1048576;
#endif
}
static int iniciar(void *ctx) {
    Pc *p=(Pc *)ctx;IsoSha_Iniciar(&p->sha);
    return IsoConjunto_Criar(&p->saida,&p->arquivos,p->total,p->limite,1);
}
static int dimensionar(void *ctx,conv_u64 n) {((Pc *)ctx)->total=n;return 1;}
static void aviso_hibrido(void *ctx,const char *msg) {(void)ctx;puts(msg);fflush(stdout);}
static int reabrir(void *ctx) {return IsoConjunto_Reabrir(&((Pc *)ctx)->saida);}
static int indices(void *ctx,conv_u64 *n) {(void)ctx;(void)n;return 1;}
static int publicar(void *ctx) {return IsoConjunto_Publicar(&((Pc *)ctx)->saida);}
static void descartar(void *ctx) {IsoConjunto_Descartar(&((Pc *)ctx)->saida);}
static void progresso(void *ctx,int fase,conv_u32 feito,conv_u32 total) {
    static const char *const etapas[5]={"Conferindo","Copiando","Convertendo","Verificando","Publicando"};
    Pc *p=(Pc *)ctx;int pc=(int)((double)feito*100/total);
    if(pc!=p->porcento){printf("%s: %d%%\n",etapas[fase],pc);fflush(stdout);p->porcento=pc;}
}
static int linha(const char *pergunta,char *b,unsigned n) {
    size_t tam;
    printf("%s",pergunta);fflush(stdout);
    if(!fgets(b,n,stdin))return 0;
    tam=strcspn(b,"\r\n");b[tam]=0;return tam!=0;
}
int main(int argc,char **argv) {
    Pc p;
    IsoConvIO io;
    int r;
    char erro[512],origem[1024];
    unsigned i;
    int forcado=0;
    if(argc==5 && !strcmp(argv[1],"--mods"))return Mod_Gerar(argv[2],argv[3],argv[4],MOD_LIMITE);
    /* Só para provas: o caminho híbrido também sobre a USA exata (cada entrada deve sair LEGADO_BE). */
    if(argc>3 && !strcmp(argv[argc-1],"--hibrido")) {forcado=1;argc--;}
    memset(&p,0,sizeof(p));memset(&io,0,sizeof(io));p.limite=IP_LIMITE;p.porcento=-1;
    if(argc==1) {
        if(!linha("Caminho da ISO: ",origem,sizeof(origem)) ||
           !linha("Pasta de destino existente: ",p.pasta,sizeof(p.pasta)))return 2;
    } else if((argc==3 || argc==5) && strlen(argv[1])<sizeof(origem) && strlen(argv[2])<sizeof(p.pasta)) {
        strcpy(origem,argv[1]);strcpy(p.pasta,argv[2]);
        if(argc==5) {
            unsigned mib=(unsigned)atoi(argv[4]);
            if(strcmp(argv[3],"--parte-mib") || mib<128 || mib>4095)return 2;
            p.limite=mib*1024U*1024U;
        }
    } else {fprintf(stderr,"Uso: conversor ISO PASTA [--parte-mib 128..4095] [--hibrido]\n");return 2;}
    p.origem=fopen(origem,"rb");
    if(!p.origem || !tamanho(p.origem,&p.total)) {perror("origem");if(p.origem)fclose(p.origem);return 1;}
    p.arquivos.ctx=&p;p.arquivos.abrir=abrir;p.arquivos.fechar=fechar;p.arquivos.tamanho=tamanho;
    p.arquivos.ler=ler_arq;p.arquivos.gravar=gravar_arq;p.arquivos.sincronizar=sincronizar;
    p.arquivos.existe=existe;p.arquivos.mover=mover;p.arquivos.apagar=apagar;
    io.ctx=&p;io.tamanho=io_tamanho;io.ler=io_ler;io.antecipar=io_ler;
    io.esperar_leitura=io.esperar_gravacao=io_esperar;io.enviar=io_enviar;io.hash_saida=io_hash;
    io.alocar=alocar;io.liberar=liberar;io.relogio=relogio;io.espaco=espaco;io.iniciar=iniciar;
    io.dimensionar=dimensionar;io.aviso_hibrido=aviso_hibrido;
    io.reabrir=reabrir;io.conferir_indices=indices;io.publicar=publicar;io.descartar=descartar;io.progresso=progresso;
    r=forcado?IsoConv_ExecutarHibrido(&io,erro,sizeof(erro)):IsoConv_Executar(&io,sIsoSelo,erro,sizeof(erro));
    fclose(p.origem);
    printf("resultado %d: %s; entradas iguais %u, modificadas %u, iguais a outra posição %u, "
           "modificadas com hash de outra posição e outro formato %u\n",r,erro,io.originais,io.modificadas,
           io.realocadas,io.realocadas_cruas);
    if(!r) {printf("SHA256 saída ");for(i=0;i<32;i++)printf("%02x",io.sha_saida[i]);puts("");}
    return r?1:0;
}
