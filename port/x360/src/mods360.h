#ifndef BT3_MODS360_H
#define BT3_MODS360_H
#include "../conv/mods_pasta.h"
#ifdef __cplusplus
extern "C" {
#endif
void Mods360_NoBoot(int sem_mods);
int Mods360_Preparar(void);
int Mods360_Ativo(void);
unsigned Mods360_Avisos(void);
int Mods360_Confirmar(void);
const char *Mods360_Marca(void);
const conv_u8 *Mods360_Achar(const char *rel);
int Mods360_Ler(conv_u64 pos,void *b,unsigned n);
int Mods360_Conferir(const conv_u8 *e);
int Iso_BaseMods(conv_u8 base[32]);
#ifdef __cplusplus
}
#endif
#endif
