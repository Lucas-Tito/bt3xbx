/* Controle determinístico da tela real, com A preso, B, outra porta e espera da auxiliar. */
#include <xtl.h>
#include <cstdio>
#include <cstdlib>
#include <cstdarg>
#include "mods360.h"
#include "f2/mods_tela.h"
unsigned gApresentados,gCriadas,gConvertidas,gLimpas,gLidos,gPorta;
int gLimpar=1,gConverter,gThreadFalha;
const char *gRoteiro="";
static int ativo=1,resultado=2,confirmados;
static unsigned avisos=2;
void TesteExigir(bool ok,const char *s) {if(!ok){std::fprintf(stderr,"FALHA: %s\n",s);std::exit(1);}}
extern "C" void Diario_Escrever(const char *s,...) {(void)s;}
extern "C" int Mods360_Ativo(void) {return ativo;}
extern "C" int Mods360_Preparar(void) {return resultado;}
extern "C" unsigned Mods360_Avisos(void) {return avisos;}
extern "C" int Mods360_Confirmar(void) {confirmados++;return 1;}
int main(int argc,char **argv) {
    TesteExigir(argc==2,"caso ausente");
    gRoteiro="AAA.B.A";
    if(!std::strcmp(argv[1],"nenhum"))ativo=0;
    if(!std::strcmp(argv[1],"visto")){resultado=1;avisos=0;gRoteiro="";}
    if(!std::strcmp(argv[1],"pacote"))avisos=1;
    if(!std::strcmp(argv[1],"ambos")){avisos=3;gRoteiro="AAA.B.A.A";}
    if(!std::strcmp(argv[1],"outra-porta"))gPorta=3;
    if(!std::strcmp(argv[1],"outra-base"))resultado=-2;
    if(!std::strcmp(argv[1],"recusado"))resultado=0;
    if(!std::strcmp(argv[1],"sem-thread"))gThreadFalha=1;
    D3DDevice dev;
    int r=ModsTela_Executar(&dev);
    bool recusa=resultado<=0 || gThreadFalha;
    TesteExigir(r==!recusa,"retorno da tela");
    TesteExigir(confirmados==(ativo && !recusa && avisos?1:0),"confirmação ausente ou antecipada");
    TesteExigir(gCriadas==(unsigned)(ativo && !gThreadFalha),"sem mods criou auxiliar");
    if(ativo && !gThreadFalha)TesteExigir(gApresentados>=3,"auxiliar bloqueou a apresentação");
    if(ativo && !recusa && avisos)TesteExigir(gLidos==std::strlen(gRoteiro),"A preso ou B confirmou");
    if(ativo && !recusa && (avisos&2))TesteExigir(TesteVermelhos()>100,"aviso solto sem letras vermelhas");
    if(ativo && !recusa && avisos==1)TesteExigir(!TesteVermelhos(),"aviso pacote mudou de cor");
    std::puts("tela de mods: tudo certo");return 0;
}
