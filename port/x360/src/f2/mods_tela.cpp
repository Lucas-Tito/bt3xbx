/* Avisos antes das cargas; a enumeração nunca bloqueia a apresentação. */
#include <xtl.h>
#include <stdio.h>
#include <string.h>
#include "mods360.h"
#include "mods_tela.h"
#include "iso_tela_desenho.h"
#include "iso_tela.h"
#include "iso_avisos.h"
#include "caixa_sistema.h"
#include "diario.h"
static DWORD WINAPI prepararMods(LPVOID p) {(void)p;return (DWORD)Mods360_Preparar();}
static void mensagem(D3DDevice *dev,const char *msg,unsigned cor) {
    char linhas[10][TELA_P_COLUNAS+1];
    int n=telaQuebrar(linhas,10,msg);
    dev->Clear(0,NULL,D3DCLEAR_TARGET,TELA_FUNDO,1,0);
    for(int i=0;i<n;i++)texto(dev,linhas[i],TELA_X,TELA_Y+i*TELA_PASSO,TELA_ESCALA,cor);
}
/* Só para os arquivos soltos: só uma borda nova de A confirma, em qualquer porta. B nunca confirma. */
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
        /* Recusa na janela nativa do sistema (um OK); depois a main volta ao dashboard sem iniciar o jogo. */
        CaixaSistema_Recusa(dev,MODS_RECUSA_TITULO,r==(DWORD)-2?MODS_RECUSA_BASE:MODS_RECUSA_VERIFICACAO,TELA_FUNDO,
            "mods recusa",(int)r);
        return 0;
    }
    unsigned avisos=Mods360_Avisos();
    if(avisos&1) {
        /* A pergunta da conversão da ISO (OK e Cancel). Cancel sai ao dashboard sem confirmar, para o aviso voltar. */
        Diario_Escrever("mods: tela pacote");
        if(IsoTela_Pergunta(dev,"mods-pacote",MODS_T_TITULO,ISO_CONV_HIBRIDO)!=0) {
            Diario_Escrever("mods: aviso cancelado");
            return 0;
        }
    }
    if(avisos&2) {
        Diario_Escrever("mods: tela soltos");confirmar(dev,MOD_SOLTO_AVISO,0xffff3030U);
    }
    if(avisos)Mods360_Confirmar();
    return 1;
}
