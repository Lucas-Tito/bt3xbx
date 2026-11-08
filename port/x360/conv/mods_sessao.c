/* Inventário e decisão comuns à sonda e ao console. A publicação é só depois de A. */
#include "mods_pasta.h"
#include <string.h>
static int solto(void *ctx,const char *rel,conv_u64 tam) {
    ModSessao *s=(ModSessao *)ctx;conv_u8 id[32];
    Mod_Identidade(rel,tam,id);
    s->soltos++;
    if(!Mod_Contem(&s->vistos,id))s->avisos|=2;
    return s->soltos<=MOD_MAX && Mod_Adicionar(&s->atuais,id);
}
int Mod_Preparar(ModSessao *s,IsoArquivos *pacote,IsoArquivos *saves,const char *pasta,const conv_u8 base[32]) {
    unsigned i;int r;
    memset(s,0,sizeof(*s));
    Mod_VistosLer(&s->vistos,saves);
    r=Mod_Abrir(&s->pacote,pacote,base);
    if(r<0) {s->erro=r;return 0;}
    for(i=0;i<s->pacote.n;i++) {
        const conv_u8 *e=s->pacote.idx+MOD_CAB+i*MOD_REG;
        conv_u8 id[32];IsoSha sha;
        IsoSha_Iniciar(&sha);IsoSha_Atualizar(&sha,"pacote\0",7);
        IsoSha_Atualizar(&sha,e+240,32);IsoSha_Final(&sha,id);
        if(!Mod_Contem(&s->vistos,id))s->avisos|=1;
        if(!Mod_Adicionar(&s->atuais,id)) {s->erro=-1;return 0;}
    }
    if(!Mod_Varrer(pasta,solto,s)) {s->erro=-1;return 0;}
    Mod_Ordenar(&s->atuais);return 1;
}
int Mod_Confirmar(ModSessao *s,IsoArquivos *saves) {
    unsigned i;int ok;
    for(i=0;i<s->atuais.n;i++)if(!Mod_Adicionar(&s->vistos,s->atuais.ids+32*i))return 0;
    ok=Mod_VistosGravar(&s->vistos,saves);
    s->avisos=0;return ok;
}
void Mod_Encerrar(ModSessao *s) {
    Mod_Fechar(&s->pacote);Mod_Limpar(&s->vistos);Mod_Limpar(&s->atuais);memset(s,0,sizeof(*s));
}
