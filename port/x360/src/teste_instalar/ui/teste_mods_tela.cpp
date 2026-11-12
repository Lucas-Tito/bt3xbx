/* Controle determinístico da tela real: pergunta própria do pacote e a dos soltos (OK/Cancel, a dos soltos com a frase
   principal em vermelho e só ela), A preso, B, outra porta e espera da auxiliar, e a recusa na janela nativa do sistema. */
#include <xtl.h>
#include <cstdio>
#include <cstdlib>
#include <cstdarg>
#include "mods360.h"
#include "f2/mods_tela.h"
#include "f2/iso_tela.h"
#include "iso_instalar.h"
#include "iso_conv.h"
#include "iso_avisos.h"
unsigned gApresentados,gCriadas,gConvertidas,gLimpas,gLidos,gPorta;
int gLimpar=1,gConverter,gThreadFalha;
const char *gRoteiro="";
static int ativo=1,resultado=2,confirmados;
static unsigned avisos=2;
void TesteExigir(bool ok,const char *s) {if(!ok){std::fprintf(stderr,"FALHA: %s\n",s);std::exit(1);}}
static char gDiario[2048];
extern "C" void Diario_Escrever(const char *s,...) {
    va_list a;char l[256];va_start(a,s);std::vsnprintf(l,sizeof(l),s,a);va_end(a);
    std::strncat(gDiario,l,sizeof(gDiario)-std::strlen(gDiario)-2);std::strcat(gDiario,"\n");
}
extern "C" int Mods360_Ativo(void) {return ativo;}
extern "C" int Mods360_Preparar(void) {return resultado;}
extern "C" unsigned Mods360_Avisos(void) {return avisos;}
extern "C" int Mods360_Confirmar(void) {confirmados++;return 1;}
/* A conversão não roda aqui: só a pergunta própria de iso_tela.cpp é usada. */
extern "C" int IsoInstalar_Hibrido(void) {return 0;}
extern "C" const char *IsoInstalar_Recusado(void) {return "";}
int IsoInstalar_Limpar(const char *) {TesteExigir(false,"conversão iniciada pela tela de mods");return 0;}
extern "C" int IsoInstalar_Executar(const char *) {TesteExigir(false,"conversão iniciada pela tela de mods");return 0;}
extern "C" void IsoInstalar_Progresso(int *fase,unsigned *pc) {*fase=0;*pc=0;}
extern "C" void IsoInstalar_Contas(IcContas *c) {std::memset(c,0,sizeof(*c));c->atual=-1;}
int main(int argc,char **argv) {
    TesteExigir(argc==2,"caso ausente");
    const char *c=argv[1];
    /* Roteiro de cada pergunta: Cancel é o selecionado; '.L.A' escolhe OK; '.A' é o A com Cancel selecionado. */
    const char *pergunta=".L.A";
    bool soltos=false,pacote=false,cancelaPacote=false,cancelaSoltos=false,recusa=false;
    gRoteiro=pergunta;
    if(!std::strcmp(c,"nenhum"))ativo=0;
    if(!std::strcmp(c,"visto")){resultado=1;avisos=0;gRoteiro="";}
    if(!std::strcmp(c,"soltos")){avisos=2;soltos=true;}
    if(!std::strcmp(c,"soltos-cancel")){avisos=2;soltos=true;cancelaSoltos=true;gRoteiro=".A";}
    if(!std::strcmp(c,"soltos-cancel-b")){avisos=2;soltos=true;cancelaSoltos=true;gRoteiro=".B";}
    if(!std::strcmp(c,"pacote")){avisos=1;pacote=true;}
    if(!std::strcmp(c,"pacote-ja-apertado")){avisos=1;pacote=true;gRoteiro="AAA.L.A";} /* o A da abertura não vale */
    if(!std::strcmp(c,"pacote-cancel")){avisos=1;pacote=true;cancelaPacote=true;gRoteiro=".A";}
    if(!std::strcmp(c,"pacote-cancel-b")){avisos=1;pacote=true;cancelaPacote=true;gRoteiro=".B";}
    if(!std::strcmp(c,"ambos")){avisos=3;pacote=true;soltos=true;gRoteiro=".L.A.L.A";}
    if(!std::strcmp(c,"ambos-cancel")){avisos=3;pacote=true;soltos=true;cancelaSoltos=true;gRoteiro=".L.A.A";}
    if(!std::strcmp(c,"outra-porta")){avisos=2;soltos=true;gPorta=3;}
    if(!std::strcmp(c,"pacote-outra-porta")){avisos=1;pacote=true;gPorta=3;}
    if(!std::strcmp(c,"outra-base")){resultado=-2;recusa=true;gRoteiro="";}
    if(!std::strcmp(c,"recusado")){resultado=0;recusa=true;gRoteiro="";}
    if(!std::strcmp(c,"sem-thread")){gThreadFalha=1;avisos=0;gRoteiro="";}
    TestePermiteCaixa()=recusa;
    D3DDevice dev;
    int r=ModsTela_Executar(&dev);
    TesteCaixaReg &cx=TesteCaixa();
    bool cancela=cancelaPacote || cancelaSoltos,sair=recusa || gThreadFalha || cancela;
    bool veSoltos=soltos && !cancelaPacote; /* a pergunta dos soltos só abre se o pacote não foi cancelado */
    TesteExigir(r==!sair,"retorno da tela");
    TesteExigir(confirmados==(ativo && !sair && avisos?1:0),"confirmação ausente ou antecipada");
    TesteExigir(gCriadas==(unsigned)(ativo && !gThreadFalha),"sem mods criou auxiliar");
    if(ativo && !gThreadFalha)TesteExigir(gApresentados>=3,"auxiliar bloqueou a apresentação");
    /* a janela do sistema: só nas recusas, uma vez, com o texto aprovado sem "Press A to exit." */
    TesteExigir(cx.chamadas==(unsigned)(recusa?1:0),"janela do sistema usada fora da recusa, ou ausente nela");
    if(recusa) {
        TesteExigir(!std::wcscmp(cx.titulo,MODS_RECUSA_TITULO),"título da recusa");
        TesteExigir(!std::wcscmp(cx.texto,resultado==-2?
            L"Mod package was made for a different base ISO.":
            L"Mod files could not be verified. Check the package and storage."),"texto da recusa");
        TesteExigir(!std::wcscmp(cx.botao0,L"OK") && cx.botoes==1 && cx.icone==XMB_ERRORICON,"botão ou ícone da recusa");
        TesteExigir(gLidos==0,"recusa desenhou a tela própria à espera de A");
    }
    /* as perguntas próprias, abertas com a escolha no diário; Cancel não confirma e deixa o aviso para depois */
    TesteExigir((std::strstr(gDiario,"pergunta 'mods-pacote' aberta")!=NULL)==pacote,"pergunta do pacote ausente ou fora de hora");
    TesteExigir((std::strstr(gDiario,"pergunta 'mods-soltos' aberta")!=NULL)==veSoltos,"pergunta dos soltos ausente ou fora de hora");
    TesteExigir((std::strstr(gDiario,"mods: tela soltos")!=NULL)==veSoltos,"diário da tela dos soltos");
    if(pacote || soltos) {
        TesteExigir((std::strstr(gDiario,"mods: aviso cancelado")!=NULL)==cancela,"diário do cancelamento");
        if(!cancela)TesteExigir(std::strstr(gDiario,"seleção OK (esquerda")!=NULL,"seleção do OK sem o rótulo OK no diário");
    }
    if(ativo && !recusa && !gThreadFalha && avisos)TesteExigir(gLidos==std::strlen(gRoteiro),"A preso, B confirmou, ou leu além/aquém da pergunta");
    /* as cores: o vermelho é só da frase principal dos soltos (linha 2: título da tela, branco, destaque; sem o "Load mods",
       pedido do mantenedor em 12/11/2026); a mensagem (linhas 3 a 5) e tudo o mais em TELA_TEXTO; nenhuma cor estranha.
       Fora dos soltos nada é vermelho. */
    TesteExigir(TesteVermelhasAcumulado()==(veSoltos?(1u<<2):0u),"vermelho fora do destaque dos soltos, ou destaque sem vermelho");
    if(veSoltos) {
        const TesteQuadro &q=TesteApresentado();
        TesteExigir(q.cor[2]==2,"destaque dos soltos não é só vermelho");
        TesteExigir(q.cor[3]==1 && q.cor[4]==1 && q.cor[5]==1,"mensagem dos soltos fora de TELA_TEXTO");
        for(int i=0;i<TESTE_LINHAS;i++)TesteExigir(!(q.cor[i]&4),"cor estranha na tela dos soltos");
    }
    std::puts("tela de mods: tudo certo");return 0;
}
