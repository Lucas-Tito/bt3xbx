/* Antes do jogo: a auxiliar inventaria, a main continua apresentando. */
#include <xtl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "mods360.h"
#include "iso_arquivos360.h"
#include "diario.h"
static ModSessao sMods;
static IsoArquivos sPacote,sSaves;
static CRITICAL_SECTION sTravaMods;
static int sSemMods=1;
static char sPasta[512],sPastaSaves[512];
static char sMarca[128]="mods: nenhum";
static void normalizar(char *s) {for(;*s;s++)if(*s=='/')*s='\\';}
void Mods360_NoBoot(int sem_mods) {sSemMods=sem_mods;if(sem_mods)Diario_Escrever("%s",sMarca);}
int Mods360_Ativo(void) {return !sSemMods;}
const char *Mods360_Marca(void) {return sMarca;}
int Mods360_Preparar(void) {
    const char *raiz,*saves;conv_u8 base[32];
    int ok;
    if(sSemMods) {Diario_Escrever("%s",sMarca);return 1;}
#pragma warning(suppress : 4996) /* (o getenv é o de posix360.c, que lê o environment.txt) */
    raiz=getenv("BT3_DATA");
#pragma warning(suppress : 4996)
    saves=getenv("BT3_SAVES");
    if(!raiz || strlen(raiz)>480 || (saves && strlen(saves)>480))return 0;
    sprintf(sPasta,"%s\\mods\\",raiz);strcpy(sPastaSaves,saves?saves:"game:\\saves");
    normalizar(sPasta);normalizar(sPastaSaves);CreateDirectory(sPastaSaves,NULL);strcat(sPastaSaves,"\\");
    ia_iniciar(&sPacote,sPasta);ia_iniciar(&sSaves,sPastaSaves);
    InitializeCriticalSection(&sTravaMods);
    /* Sem pacote, uma ISO legada desconhecida não impede o caminho solto. */
    if(!Iso_BaseMods(base))memset(base,0,32);
    ok=Mod_Preparar(&sMods,&sPacote,&sSaves,sPasta,base);
    Mod_Marca(sMarca,sMods.pacote.n,sMods.pacote.sem_receita,sMods.soltos);
    Diario_Escrever("%s",sMarca);
    if(!ok) {
        Diario_Escrever("mods: preparação recusada (%d)",sMods.erro);
        if(sMods.erro==-1 && Mod_VarreduraErro())Diario_Escrever("mods: varredura: %s",Mod_VarreduraErro());
    }
    if(ok && !sMods.avisos) {Mod_Limpar(&sMods.vistos);Mod_Limpar(&sMods.atuais);}
    return ok?(sMods.avisos?2:1):(sMods.erro==-2?-2:0);
}
unsigned Mods360_Avisos(void) {return sMods.avisos;}
int Mods360_Confirmar(void) {
    int r=Mod_Confirmar(&sMods,&sSaves);
    Mod_Limpar(&sMods.vistos);Mod_Limpar(&sMods.atuais);
    if(!r)Diario_Escrever("mods: confirmação não pôde ser persistida; próximo boot avisa de novo");
    return r;
}
const conv_u8 *Mods360_Achar(const char *rel) {return Mod_Achar(&sMods.pacote,rel);}
int Mods360_Ler(conv_u64 pos,void *b,unsigned n) {
    int ok;
    EnterCriticalSection(&sTravaMods);ok=Mod_Ler(&sMods.pacote,pos,b,n);LeaveCriticalSection(&sTravaMods);
    return ok;
}
int Mods360_Conferir(const conv_u8 *e) {
    int ok;
    EnterCriticalSection(&sTravaMods);ok=Mod_Conferir(&sMods.pacote,e);LeaveCriticalSection(&sTravaMods);
    return ok;
}
