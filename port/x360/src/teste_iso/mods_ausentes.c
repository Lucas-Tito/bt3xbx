#include <stddef.h>
/* As provas históricas da ISO não instalam mods. */
#include "mods360.h"
const conv_u8 *Mods360_Achar(const char *rel) {(void)rel;return NULL;}
int Mods360_Ler(conv_u64 pos,void *b,unsigned n) {(void)pos;(void)b;(void)n;return 0;}
int Mods360_Conferir(const conv_u8 *e) {(void)e;return 0;}
