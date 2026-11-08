#ifndef BT3_MODS_PASTA_H
#define BT3_MODS_PASTA_H
#include "mods.h"
typedef int (*ModVisitar)(void *,const char *,conv_u64);
typedef struct ModSessao {
    ModPacote pacote;
    ModLista vistos, atuais;
    unsigned soltos, avisos;
    int erro;
} ModSessao;
/* aux de boot: aviso 1=pacote, 2=soltos. Nenhuma gravação antes de confirmar. */
int Mod_Preparar(ModSessao *s,IsoArquivos *pacote,IsoArquivos *saves,const char *pasta,const conv_u8 base[32]);
int Mod_Confirmar(ModSessao *s,IsoArquivos *saves);
void Mod_Encerrar(ModSessao *s);
/* Não segue atalhos; metadados somente, sem abrir os 29 mil conteúdos. */
int Mod_Varrer(const char *pasta,ModVisitar visitar,void *ctx);
#ifndef _XBOX
/* Saída deve ser pasta nova. ISO e pasta de entrada nunca são alteradas. */
int Mod_Gerar(const char *iso,const char *mods,const char *destino,unsigned limite);
#endif
#endif
