/* Arquivo lógico de 64 bits em partes FATX. O índice BT3X360-PARTES é um formato só, com versão (docs/x360/formatos/
   iso-partes.md): v1 = 40 + 8 N bytes (o da 1.2.0: dividir_imagem.py, a imagem do BT4); v2 = o mesmo mais o SHA256 do
   arquivo lógico no fim (o conjunto que os conversores gravam). O leitor decide pela versão, nunca pelo tamanho do
   .idx. O manifesto não ocupa nem altera o índice dos AFS. */
#ifndef ISO_PARTES_H
#define ISO_PARTES_H
#include "conv.h"
#define IP_LIMITE 0xfff00000U  /* o maior que os conversores gravam (o FTP da FreeStyle trunca acima disso) */
#define IP_PARTE_MAX 0xfffff800U /* o maior que o formato aceita */
#define IP_MAX 16
#define IP_CAB 40
#define IP_V1 1U
#define IP_V2 2U
#define IP_TAM_MAX (IP_CAB + IP_MAX * 8 + 32)
#define IP_MANIFESTO "bt3-x360.idx"
typedef struct IsoPartes {
    conv_u64 total;
    conv_u32 limite;
    unsigned n, versao;
    conv_u8 sha[32]; /* só na v2 */
} IsoPartes;
int IsoPartes_Planejar(IsoPartes *p,conv_u64 total,conv_u32 limite);
/* Tamanho exato do índice dessa versão e quantidade de partes; 0 se a versão é desconhecida. */
unsigned IsoPartes_Bytes(unsigned versao,unsigned n);
/* As duas versões; 1 ou 0 sem estado parcial. b tem n bytes. */
int IsoPartes_Abrir(IsoPartes *p,const conv_u8 *b,unsigned n);
/* Grava a v2 (com o SHA256 de p->sha); devolve o tamanho. */
unsigned IsoPartes_Marca(const IsoPartes *p,conv_u8 b[IP_TAM_MAX]);
conv_u32 IsoPartes_Tamanho(const IsoPartes *p,unsigned i);
int IsoPartes_Localizar(const IsoPartes *p,conv_u64 pos,unsigned *i,conv_u32 *ofs,unsigned *n);
void IsoPartes_Nome(char *s,unsigned i,int temporario);
#endif
