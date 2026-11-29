/* Instalação síncrona, chamada somente pela thread de hardware 2, antes do jogo. */
#ifndef ISO_INSTALAR_H
#define ISO_INSTALAR_H
#include "iso_contas.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Contagem por categoria e batidas, lidas por Interlocked (a tela só lê). */
void IsoInstalar_Contas(IcContas *c);
/* Só ler depois de a thread terminar. Vazio se não foi uma entrada com formato recusado. */
const char *IsoInstalar_Recusado(void);
int IsoInstalar_Hibrido(void);
int IsoInstalar_Limpar(const char *origem);
int IsoInstalar_Executar(const char *origem);
void IsoInstalar_Progresso(int *fase, unsigned *porcento);
#ifdef __cplusplus
}
#endif
#endif
