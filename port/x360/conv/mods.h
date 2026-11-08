/* Pacote portátil de mods, sem structs serializadas nem conversão na abertura. */
#ifndef BT3_MODS_H
#define BT3_MODS_H
#include "iso_conjunto.h"
#include "hibrido.h"
#define MOD_CAB 160U
#define MOD_REG 288U
#define MOD_MAX 70000U
#define MOD_PARTES 32U
#define MOD_LIMITE 0xfff00000U
#define MOD_RECEITA 1U
#define MOD_INDICE "bt3-mods.idx"
#define MOD_SOLTO_AVISO "WARNING: unconverted mod files detected. This game is loading files that were not converted or verified for Xbox 360. Crashes, freezes and broken saves are likely. Do not report problems from this setup on the official bt3xbx repo. Press A to continue."
typedef struct ModPacote {
    IsoArquivos *io;
    conv_u8 *idx;
    conv_u8 *conferidas;
    void *h[MOD_PARTES];
    unsigned n, partes, limite, sem_receita;
    conv_u64 total;
} ModPacote;
typedef struct ModLista {
    conv_u8 *ids;
    unsigned n, capacidade;
} ModLista;
int Mod_Caminho(const char *s);
void Mod_HashEntrada(const conv_u8 *e,conv_u8 hash[32]);
void Mod_BaseUsa(conv_u8 hash[32]);
/* 0: ausente; -1: inválido; -2: outra base; 1: metadados conferidos, sem ler payload. */
int Mod_Abrir(ModPacote *p,IsoArquivos *io,const conv_u8 base[32]);
void Mod_Fechar(ModPacote *p);
const conv_u8 *Mod_Achar(const ModPacote *p,const char *rel);
int Mod_Ler(ModPacote *p,conv_u64 pos,void *b,unsigned n);
/* OPACO: antes do primeiro byte, uma vez por sessão. Falha fica memorizada.
   O chamador serializa com as leituras das partes. Conhecidos usam Hb_ConferirEntrada. */
int Mod_Conferir(ModPacote *p,const conv_u8 *e);
void Mod_Identidade(const char *rel,conv_u64 tam,conv_u8 id[32]);
int Mod_Adicionar(ModLista *l,const conv_u8 id[32]);
void Mod_Ordenar(ModLista *l);
int Mod_Contem(const ModLista *l,const conv_u8 id[32]);
void Mod_Limpar(ModLista *l);
/* Registro inválido equivale a vazio, sem publicar parte dele. */
int Mod_VistosLer(ModLista *l,IsoArquivos *io);
int Mod_VistosGravar(ModLista *l,IsoArquivos *io);
void Mod_Marca(char *s,unsigned pacote,unsigned sem_receita,unsigned soltos);
#endif
