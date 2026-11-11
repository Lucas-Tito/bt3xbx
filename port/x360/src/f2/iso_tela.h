#ifndef ISO_TELA_H
#define ISO_TELA_H
/* Retorna 1 quando deve reiniciar o título; 0 leva ao dashboard. */
int IsoTela_Converter(D3DDevice *dev, const char *origem);
/* Pergunta própria de dois botões (OK e Cancel, Cancel selecionado ao abrir): 0 = OK, 1 = Cancel. */
int IsoTela_Pergunta(D3DDevice *dev, const char *nome, const wchar_t *titulo, const wchar_t *msg);
/* A mesma pergunta, com a frase "destaque" em vermelho antes da mensagem (só ela fica vermelha). */
int IsoTela_PerguntaAviso(D3DDevice *dev, const char *nome, const wchar_t *titulo, const wchar_t *destaque,
                          const wchar_t *msg);
#endif
