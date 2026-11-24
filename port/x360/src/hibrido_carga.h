#ifndef BT3_HIBRIDO_CARGA_H
#define BT3_HIBRIDO_CARGA_H
#include "../conv/hibrido.h"
/* Todos os pontos abaixo ficam nas fronteiras de carga, BPE e relocação.
   O desenho e a avaliação das poses continuam usando os dados nativos. */
void Port_HbCarga(const char *nome, void *buf, unsigned n, unsigned estado);
void Port_HbInvalidar(void *buf, unsigned n);
int Port_HbBpeValidar(void *src);
int Port_HbBpe(void *src, void *dst, int *n, void **saida);
int Port_HbConteudo(void *buf, int n, const char *tipo);
void Port_HbRelocar(void *buf);
unsigned Port_HbGeracao(void *buf);
int Port_HbExigirGeracao(void *buf, unsigned geracao);
void Port_HbRegiao(const char *nome, int inicio);
/* A cópia que o jogo lê no lugar de um recurso emprestado do vizinho (conv.h, ConvAlias), ou NULL: o gancho de
   BtlScene_GetPackEntry, só big-endian. */
void *Port_HbAliasPacote(void *base, int idx);
#endif
