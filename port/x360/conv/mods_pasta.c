#define _POSIX_C_SOURCE 200809L
/* Enumeração comum ao PC e ao boot; não usa datas nem segue atalhos. */
#include "mods_pasta.h"
#include <stdio.h>
#include <string.h>
#if defined(_WIN32) || defined(_XBOX)
#ifdef _XBOX
#include <xtl.h>
#else
#include <windows.h>
#endif
#ifndef FILE_ATTRIBUTE_REPARSE_POINT
#define FILE_ATTRIBUTE_REPARSE_POINT 0x400
#endif
#else
#include <dirent.h>
#include <sys/stat.h>
#endif
static int reservado(const char *s) {
    unsigned i;
    if(!strcmp(s,MOD_INDICE))return 1;
    if(strlen(s)!=12 || strncmp(s,"bt3-mods.",9))return 0;
    for(i=9;i<12;i++)if(s[i]<'0' || s[i]>'9')return 0;
    return 1;
}
/* Último motivo de falha da varredura (caminho e causa); vazio se não falhou. O primeiro motivo vence: é o mais fundo. */
static char sErro[400];
static void erro(const char *caminho,const char *motivo,unsigned long n,int numero) {
    if(sErro[0])return;
    if(numero)sprintf(sErro,"%.250s: %.60s %lu",caminho,motivo,n);
    else sprintf(sErro,"%.250s: %.60s",caminho,motivo);
}
const char *Mod_VarreduraErro(void) {return sErro[0]?sErro:NULL;}
/* Raiz + rel com um separador só (raiz que já termina em / ou \\ não ganha outro) e, se pedido, o curinga. */
int Mod_CaminhoBusca(char *out,unsigned cap,const char *raiz,const char *rel,int curinga) {
    unsigned a=(unsigned)strlen(raiz),b=(unsigned)strlen(rel),n;
    int sep=!(a && (raiz[a-1]=='/' || raiz[a-1]=='\\'));
    n=a+(unsigned)sep+b+(unsigned)(curinga!=0);
    if(n+1>cap)return 0;
    memcpy(out,raiz,a);
    if(sep)out[a]='/';
    memcpy(out+a+sep,rel,b);
    if(curinga)out[a+sep+b]='*';
    out[n]=0;
    return 1;
}
static int varrer(const char *raiz,const char *rel,ModVisitar visitar,void *ctx,unsigned profundidade) {
    char caminho[1024],nome[256];
    int ok=1;
#if defined(_WIN32) || defined(_XBOX)
    WIN32_FIND_DATA d;HANDLE h;
    if(!Mod_CaminhoBusca(caminho,sizeof(caminho),raiz,rel,1)) {erro(rel,"nome longo",0,0);return 0;}
    {char *c;for(c=caminho;*c;c++)if(*c=='/')*c='\\';}
    h=FindFirstFile(caminho,&d);
    if(h==INVALID_HANDLE_VALUE) {
        DWORD e=GetLastError();
        if(e==ERROR_FILE_NOT_FOUND)return 1;
        erro(caminho,"FindFirstFile erro",(unsigned long)e,1);
        return 0;
    }
    do {
        conv_u64 tam=(conv_u64)d.nFileSizeHigh<<32|d.nFileSizeLow;
        int pasta=(d.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)!=0;
        if(!strcmp(d.cFileName,".") || !strcmp(d.cFileName,".."))continue;
        if(d.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT) {erro(d.cFileName,"ponto de reparse",0,0);ok=0;break;}
        if(strlen(rel)+strlen(d.cFileName)+2>=sizeof(nome)) {erro(d.cFileName,"nome longo",0,0);ok=0;break;}
        strcpy(nome,rel);strcat(nome,d.cFileName);
#else
    DIR *h;struct dirent *d;
    if(!Mod_CaminhoBusca(caminho,sizeof(caminho),raiz,rel,0)) {erro(rel,"nome longo",0,0);return 0;}
    h=opendir(caminho);if(!h) {erro(caminho,"opendir recusou",0,0);return 0;}
    while((d=readdir(h))!=NULL) {
        struct stat st;conv_u64 tam;int pasta;
        if(!strcmp(d->d_name,".") || !strcmp(d->d_name,".."))continue;
        if(strlen(rel)+strlen(d->d_name)+2>=sizeof(nome)) {erro(d->d_name,"nome longo",0,0);ok=0;break;}
        strcpy(nome,rel);strcat(nome,d->d_name);
        if(!Mod_CaminhoBusca(caminho,sizeof(caminho),raiz,nome,0)) {erro(nome,"nome longo",0,0);ok=0;break;}
        if(lstat(caminho,&st) || (!S_ISREG(st.st_mode) && !S_ISDIR(st.st_mode))) {erro(caminho,"ponto de reparse",0,0);ok=0;break;}
        tam=(conv_u64)st.st_size;pasta=S_ISDIR(st.st_mode);
#endif
        if(pasta) {
            if(profundidade>=8) {erro(nome,"profundidade",0,0);ok=0;break;}
            strcat(nome,"/");
            if(!varrer(raiz,nome,visitar,ctx,profundidade+1)) {ok=0;break;}
        } else if(!reservado(nome) && !visitar(ctx,nome,tam)) {erro(nome,"visitar recusou",0,0);ok=0;break;}
#if defined(_WIN32) || defined(_XBOX)
    } while(FindNextFile(h,&d));
    if(ok && GetLastError()!=ERROR_NO_MORE_FILES) {erro(caminho,"FindNextFile erro",(unsigned long)GetLastError(),1);ok=0;}
    FindClose(h);
#else
    }
    closedir(h);
#endif
    return ok;
}
int Mod_Varrer(const char *pasta,ModVisitar visitar,void *ctx) {sErro[0]=0;return varrer(pasta,"",visitar,ctx,0);}
