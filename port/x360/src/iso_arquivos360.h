/* Adaptador comum do instalador e do leitor. Chamador serializa cada conjunto. */
#ifndef ISO_ARQUIVOS360_H
#define ISO_ARQUIVOS360_H
#include <xtl.h>
#include <stdio.h>
#include <string.h>
#include "iso_conjunto.h"
static int ia_caminho(void *ctx,const char *nome,char *s) {
    const char *p=(const char *)ctx;
    if(strlen(nome)+(p?strlen(p):0)>=512)return 0;
    if(strchr(nome,':') || nome[0]=='/')strcpy(s,nome);
    else sprintf(s,"%s%s",p?p:"",nome);
    return 1;
}
static void *ia_abrir(void *ctx,const char *nome,int modo) {
    char s[512];HANDLE h;
    if(!ia_caminho(ctx,nome,s))return NULL;
#ifdef ISO_ARQUIVOS_SOMENTE_LEITURA
    if(modo)return NULL;
    h=CreateFile(s,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
#else
    h=CreateFile(s,modo?GENERIC_READ|GENERIC_WRITE:GENERIC_READ,modo?0:FILE_SHARE_READ,NULL,
                 modo?CREATE_NEW:OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
#endif
    return h==INVALID_HANDLE_VALUE?NULL:(void *)h;
}
static int ia_fechar(void *h) {return CloseHandle((HANDLE)h)!=0;}
static int ia_tamanho(void *h,conv_u64 *n) {
    LARGE_INTEGER t;
    if(!GetFileSizeEx((HANDLE)h,&t) || t.QuadPart<0)return 0;
    *n=(conv_u64)t.QuadPart;return 1;
}
static int ia_ler(void *h,conv_u64 pos,void *b,unsigned n) {
    LARGE_INTEGER p;DWORD l=0;p.QuadPart=pos;
    return SetFilePointerEx((HANDLE)h,p,NULL,FILE_BEGIN) && ReadFile((HANDLE)h,b,n,&l,NULL) && l==n;
}
#ifndef ISO_ARQUIVOS_SOMENTE_LEITURA
static int ia_gravar(void *h,conv_u64 pos,const void *b,unsigned n) {
    LARGE_INTEGER p;DWORD l=0;p.QuadPart=pos;
    return SetFilePointerEx((HANDLE)h,p,NULL,FILE_BEGIN) && WriteFile((HANDLE)h,b,n,&l,NULL) && l==n;
}
static int ia_sync(void *h) {return FlushFileBuffers((HANDLE)h)!=0;}
static int ia_existe(void *ctx,const char *nome) {
    char s[512];return !ia_caminho(ctx,nome,s) || GetFileAttributes(s)!=(DWORD)-1;
}
static int ia_mover(void *ctx,const char *de,const char *para) {
    char a[512],b[512];return ia_caminho(ctx,de,a) && ia_caminho(ctx,para,b) && MoveFile(a,b);
}
static int ia_apagar(void *ctx,const char *nome) {
    char s[512];return ia_caminho(ctx,nome,s) && DeleteFile(s);
}
#endif
static void ia_iniciar(IsoArquivos *a,void *pasta) {
    memset(a,0,sizeof(*a));a->ctx=pasta;a->abrir=ia_abrir;a->fechar=ia_fechar;
    a->tamanho=ia_tamanho;a->ler=ia_ler;
#ifndef ISO_ARQUIVOS_SOMENTE_LEITURA
    a->gravar=ia_gravar;a->sincronizar=ia_sync;
    a->existe=ia_existe;a->mover=ia_mover;a->apagar=ia_apagar;
#endif
}
#endif
