/* Índice lógico separado do cabeçalho AFS: posições de 64 bits para vários pacotes. */
#ifndef ISO_IMAGEM_H
#define ISO_IMAGEM_H
#include "conv.h"
#define IM_MAX_ENTRADAS 4096
#define IM_MARCA_MOD 80U
typedef int (*ImagemLer)(void *, int, conv_u64, void *, unsigned);
typedef struct ImEntrada {
    conv_u64 pos;
    conv_u32 tam;
    char nome[32];
} ImEntrada;
typedef struct IsoImagem {
    void *ctx;
    ImagemLer ler;
    conv_u64 tamanho, volume, marca;
    ImEntrada *entradas;
    unsigned n;
    int convertida; /* só o leitor: a área da marca já está ocupada pelo selo */
    int original; /* chamador autentica a USA exata antes de pedir a receita v4 */
} IsoImagem;
int IsoImagem_Inventariar(IsoImagem *im, char *erro, unsigned nmsg);
/* SHA256 e tamanho da entrada da USA; só números gerados da ISO fornecida. */
int IsoImagem_Igual(const char *nome, const conv_u8 *b, unsigned n);
#endif
