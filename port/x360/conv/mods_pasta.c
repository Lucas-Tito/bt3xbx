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
static int varrer(const char *raiz,const char *rel,ModVisitar visitar,void *ctx,unsigned profundidade) {
    char caminho[1024],nome[256];
    int ok=1;
#if defined(_WIN32) || defined(_XBOX)
    WIN32_FIND_DATA d;HANDLE h;
    if(strlen(raiz)+strlen(rel)+5>=sizeof(caminho))return 0;
    sprintf(caminho,"%s/%s*",raiz,rel);
    {char *c;for(c=caminho;*c;c++)if(*c=='/')*c='\\';}
    h=FindFirstFile(caminho,&d);
    if(h==INVALID_HANDLE_VALUE)return GetLastError()==ERROR_FILE_NOT_FOUND;
    do {
        conv_u64 tam=(conv_u64)d.nFileSizeHigh<<32|d.nFileSizeLow;
        int pasta=(d.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)!=0;
        if(!strcmp(d.cFileName,".") || !strcmp(d.cFileName,".."))continue;
        if((d.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT) || strlen(rel)+strlen(d.cFileName)+2>=sizeof(nome)) {ok=0;break;}
        strcpy(nome,rel);strcat(nome,d.cFileName);
#else
    DIR *h;struct dirent *d;
    if(strlen(raiz)+strlen(rel)+2>=sizeof(caminho))return 0;
    strcpy(caminho,raiz);strcat(caminho,"/");strcat(caminho,rel);h=opendir(caminho);if(!h)return 0;
    while((d=readdir(h))!=NULL) {
        struct stat st;conv_u64 tam;int pasta;
        if(!strcmp(d->d_name,".") || !strcmp(d->d_name,".."))continue;
        if(strlen(rel)+strlen(d->d_name)+2>=sizeof(nome)) {ok=0;break;}
        strcpy(nome,rel);strcat(nome,d->d_name);
        if(strlen(raiz)+strlen(nome)+2>=sizeof(caminho)) {ok=0;break;}
        strcpy(caminho,raiz);strcat(caminho,"/");strcat(caminho,nome);
        if(lstat(caminho,&st) || (!S_ISREG(st.st_mode) && !S_ISDIR(st.st_mode))) {ok=0;break;}
        tam=(conv_u64)st.st_size;pasta=S_ISDIR(st.st_mode);
#endif
        if(pasta) {
            if(profundidade>=8) {ok=0;break;}
            strcat(nome,"/");
            if(!varrer(raiz,nome,visitar,ctx,profundidade+1)) {ok=0;break;}
        } else if(!reservado(nome) && !visitar(ctx,nome,tam)) {ok=0;break;}
#if defined(_WIN32) || defined(_XBOX)
    } while(FindNextFile(h,&d));
    if(ok && GetLastError()!=ERROR_NO_MORE_FILES)ok=0;
    FindClose(h);
#else
    }
    closedir(h);
#endif
    return ok;
}
int Mod_Varrer(const char *pasta,ModVisitar visitar,void *ctx) {return varrer(pasta,"",visitar,ctx,0);}
