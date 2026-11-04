/* ABI do kernel 360, distinta da NT desktop: atributos com três campos e
   NtOpenFile com cinco argumentos. Fontes e limites no plano F8/03. */
#include <xtl.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "diario.h"
#include "exfat_exame.h"
typedef struct ExString { unsigned short n, max; const char *p; } ExString;
typedef struct ExAttrs { HANDLE raiz; ExString *nome; unsigned flags; } ExAttrs;
typedef struct ExStatus { unsigned status, bytes; } ExStatus;
typedef LONG (WINAPI *ExAbrir)(HANDLE *, unsigned, ExAttrs *, ExStatus *, unsigned);
typedef LONG (WINAPI *ExLer)(HANDLE, HANDLE, void *, void *, ExStatus *, void *, unsigned, LARGE_INTEGER *);
typedef LONG (WINAPI *ExFechar)(HANDLE);
/* Resolver pelos ordinais evita oferecer ao compilador declarações NT desktop. */
extern LONG WINAPI XexGetModuleHandle(const char *, HANDLE *);
extern LONG WINAPI XexGetProcedureAddress(HANDLE, unsigned, void **);
static ExLer sLer;
static int leitura(void *ctx, ExU64 pos, void *dest, unsigned n) {
    __declspec(align(4096)) unsigned char b[4096];
    LARGE_INTEGER p;
    ExStatus io;
    LONG r;
    p.QuadPart=pos; memset(&io,0,sizeof(io));
    if (n>sizeof(b) || pos%512 || n%512) return 0;
    r=sLer(*(HANDLE *)ctx,0,NULL,NULL,&io,b,n,&p);
    Diario_Escrever("exfat: NtReadFile %u:%08X n=%u status=%08X io=%08X lidos=%u",(unsigned)(pos>>32),(unsigned)pos,n,(unsigned)r,io.status,io.bytes);
    if (r<0 || r==0x103 || io.status || io.bytes!=n) return 0;
    memcpy(dest,b,n); return 1;
}
void Exfat_Sonda(void) {
    const char *chave=getenv("BT3_SONDA_EXFAT");
    HANDLE modulo, h;
    ExAbrir abrir;
    ExFechar fechar;
    ExAttrs a;
    ExString nome;
    ExStatus io;
    ExExame e;
    char caminho[64];
    unsigned i;
    LONG r;
    if (!chave || strcmp(chave,"1")) return;
    Diario_Escrever("exfat: sonda somente leitura iniciada");
    if (XexGetModuleHandle("xboxkrnl.exe",&modulo)<0 ||
        XexGetProcedureAddress(modulo,0xdf,(void **)&abrir)<0 ||
        XexGetProcedureAddress(modulo,0xf0,(void **)&sLer)<0 ||
        XexGetProcedureAddress(modulo,0xcf,(void **)&fechar)<0) {
        Diario_Escrever("exfat: não foi possível resolver NtOpenFile/NtReadFile/NtClose"); return;
    }
    for (i=0;i<3;i++) {
        sprintf(caminho,"\\Device\\Mass%u",i);
        nome.n=(unsigned short)strlen(caminho); nome.max=nome.n+1; nome.p=caminho;
        a.raiz=0; a.nome=&nome; a.flags=0x40; memset(&io,0,sizeof(io));
        /* FILE_READ_DATA | SYNCHRONIZE; FILE_SYNCHRONOUS_IO_NONALERT.
           Nenhum acesso de escrita, criação, controle de dispositivo ou montagem. */
        r=abrir(&h,0x100001,&a,&io,0x20);
        Diario_Escrever("exfat: NtOpenFile %s status=%08X io=%08X",caminho,(unsigned)r,io.status);
        if (r<0 || r==0x103) continue;
        memset(&e,0,sizeof(e)); e.ctx=&h; e.ler=leitura; e.log=Diario_Escrever;
        Diario_Escrever("exfat: exame %s resultado=%d",caminho,Exfat_Examinar(&e));
        r=fechar(h); Diario_Escrever("exfat: NtClose status=%08X",(unsigned)r);
    }
    Diario_Escrever("exfat: sonda terminou");
    Diario_Descarregar();
}
