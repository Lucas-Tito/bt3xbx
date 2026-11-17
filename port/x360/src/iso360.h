/* Motivos da recusa, compartilhados pela leitura da ISO e pela caixa do sistema. */
#ifndef X360_ISO360_H
#define X360_ISO360_H
#ifdef __cplusplus
extern "C" {
#endif

enum {
    ISO_OK = 0,
    ISO_ORIGINAL = 1,
    ISO_AUSENTE = 2,
    ISO_NAO_SUPORTADA = 3,
    ISO_ILEGIVEL = 4,
    ISO_COMPLEMENTO_BT4 = 5 /* não é da ISO: o complemento de equipamentos do BT4 corrompido, pela mesma caixa (decisão 40) */
};
#define ISO_NOME "bt3-x360.iso"
/* A imagem do BT4 em partes (decisão 40, 11/11/2026): bt4-x360.000, bt4-x360.001 e este índice. O leitor deriva os nomes das
   partes do índice (tira .idx, acrescenta .000), então o jogador do BT4 não precisa de arquivo com "bt3" no nome. */
#define ISO_NOME_BT4_IDX "bt4-x360.idx"
#define ISO_MARCA_VERSAO 4
#define ISO_MARCA_MOD_VERSAO 5
void Iso_Iniciar(void);
int Iso_Recusada(void);
const char *Iso_Pedida(void); /* caminho escolhido, inclusive nas recusas da busca automática */
int Iso_BT4Convertida(void); /* só depois da identidade, rodapé e quatro volumes conferidos */
/* (pendência 34) lê de uma vez para a memória as entradas primeiro..ultimo do AFS `parte` que o Iso_Abrir leria
   inteiras, e o Iso_Abrir passa a copiar dali; Iso_PrecargaLiberar devolve a memória */
void Iso_Precarregar(int parte, int primeiro, int ultimo);
void Iso_PrecargaLiberar(void);

#ifdef __cplusplus
}
#endif
#endif
