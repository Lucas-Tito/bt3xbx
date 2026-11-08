/* Avisos antes das cargas; a enumeração nunca bloqueia a apresentação. */
#include <xtl.h>
#include <stdio.h>
#include <string.h>
#include "mods360.h"
#include "mods_tela.h"
#include "iso_tela_desenho.h"
#include "diario.h"
static DWORD WINAPI prepararMods(LPVOID p) {(void)p;return (DWORD)Mods360_Preparar();}
static void mensagem(D3DDevice *dev,const char *msg,unsigned cor) {
    char linhas[10][TELA_P_COLUNAS+1];
    int n=telaQuebrar(linhas,10,msg);
    dev->Clear(0,NULL,D3DCLEAR_TARGET,TELA_FUNDO,1,0);
    for(int i=0;i<n;i++)texto(dev,linhas[i],TELA_X,TELA_Y+i*TELA_PASSO,TELA_ESCALA,cor);
}
/* Só uma borda nova de A confirma, em qualquer porta. B nunca confirma. */
static void confirmar(D3DDevice *dev,const char *msg,unsigned cor) {
    unsigned anterior[4];
    for(unsigned p=0;p<4;p++) {
        XINPUT_STATE e;
        anterior[p]=XInputGetState(p,&e)==ERROR_SUCCESS?e.Gamepad.wButtons:0;
    }
    bool feito=false;
    while(!feito) {
        for(unsigned p=0;p<4;p++) {
            XINPUT_STATE e;
            unsigned agora=XInputGetState(p,&e)==ERROR_SUCCESS?e.Gamepad.wButtons:0;
            if((agora&XINPUT_GAMEPAD_A) && !(anterior[p]&XINPUT_GAMEPAD_A))feito=true;
            anterior[p]=agora;
        }
        mensagem(dev,msg,cor);dev->Present(NULL,NULL,NULL,NULL);
    }
}
int ModsTela_Executar(D3DDevice *dev) {
    DWORD r=0;
    if(!Mods360_Ativo())return 1;
    HANDLE h=CreateThread(NULL,256*1024,prepararMods,NULL,CREATE_SUSPENDED,NULL);
    if(!h)return 0;
    XSetThreadProcessor(h,2);ResumeThread(h);
    while(WaitForSingleObject(h,0)==WAIT_TIMEOUT) {
        dev->Clear(0,NULL,D3DCLEAR_TARGET,TELA_FUNDO,1,0);
        dev->Present(NULL,NULL,NULL,NULL);
    }
    GetExitCodeThread(h,&r);CloseHandle(h);
    if(r!=1 && r!=2) {
        /* Propostas de recusa para auditoria, sem alteração dos avisos aprovados. */
        confirmar(dev,r==(DWORD)-2?"Mod package was made for a different base ISO. Press A to exit.":
            "Mod files could not be verified. Check the package and storage. Press A to exit.",TELA_FALHA);
        return 0;
    }
    unsigned avisos=Mods360_Avisos();
    if(avisos&1) {
        char msg[512];
        /* Usa a constante pública aprovada, com a mesma fonte da conversão. */
        unsigned i=0;for(;ISO_CONV_HIBRIDO[i] && i+1<sizeof(msg);i++)msg[i]=(char)ISO_CONV_HIBRIDO[i];msg[i]=0;
        Diario_Escrever("mods: tela pacote");confirmar(dev,msg,TELA_TEXTO);
    }
    if(avisos&2) {
        Diario_Escrever("mods: tela soltos");confirmar(dev,MOD_SOLTO_AVISO,0xffff3030U);
    }
    if(avisos)Mods360_Confirmar();
    return 1;
}
