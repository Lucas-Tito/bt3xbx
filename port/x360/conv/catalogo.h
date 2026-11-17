/* Catálogo de uma base suportada (BT3 USA SLUS-21678, BT4 B14 Rev2): a identidade (tamanho e SHA256) de cada entrada
   com receita, a posição e o formato. A instalação de uma ISO modificada decide cada arquivo por ele (conversor global,
   etapa 2a): o arquivo idêntico a uma entrada da base sai convertido como ela; o resto fica cru para a carga.
   Inteiros do blob serializados LE, sem structs no disco. */
#ifndef BT3_CATALOGO_H
#define BT3_CATALOGO_H
#include "conv.h"
#define CAT_PERFIL_BT3 1U
#define CAT_PERFIL_BT4 2U
/* Os estados do manifesto híbrido (hibrido.h repete os mesmos números). */
#define CAT_LEGADO_BE 1
#define CAT_CRU_LE 2
#define CAT_OPACO 3
typedef struct CatRegistro {
    conv_u32 parte, id, tam;
    const char *formato; /* o formato da posição na base (o papel da posição); nunca NULL num registro */
    const char *receita; /* a receita que a base usou nesses bytes (no BT3, o próprio formato; no BT4, a que o
                            imagem_bt4.py escolheu, inclusive as alternativas de rebase e de vistas) */
    conv_u8 sha[32];
} CatRegistro;
typedef struct Catalogo {
    unsigned perfil;
    CatRegistro *r;      /* ordenados por (parte, id), sem repetição */
    unsigned n;
    unsigned *por_hash;  /* índices de r ordenados por (tam, sha, parte, id) */
    char *formatos;      /* nomes dos formatos do blob (BT4); NULL no BT3, que usa a tabela do conv.c */
} Catalogo;
/* Monta o índice por hash e confere a ordem por posição. 1 ou 0 (memória, ordem ou repetição). */
int Cat_Preparar(Catalogo *c);
void Cat_Liberar(Catalogo *c);
/* O registro da posição (parte, id), ou NULL. */
const CatRegistro *Cat_Posicao(const Catalogo *c, conv_u32 parte, conv_u32 id);
/* A decisão de um arquivo da ISO modificada, de formato `formato` (a receita da posição; NULL: sem receita).
   CAT_LEGADO_BE: *ref é a entrada da base cuja conversão vale para os bytes do arquivo, a da mesma posição ou, se a
   da posição difere, a de outra posição com o mesmo tamanho, SHA256 e formato (a de menor parte e id). CAT_CRU_LE: o
   formato existe e nenhuma entrada serve. CAT_OPACO: sem formato. *outra (pode ser NULL) diz se o hash existe em
   outra posição da base, com qualquer formato, quando a mesma posição não bate. */
int Cat_Decidir(const Catalogo *c, conv_u32 parte, conv_u32 id, const char *formato, conv_u32 tam,
                const conv_u8 sha[32], const CatRegistro **ref, int *outra);
/* Blob do catálogo de PC (o do BT4): "BT3CAT\0\0", versão 1, perfil, n, nformatos, os nomes terminados em NUL, um
   enchimento até múltiplo de 4 e n registros de 52 bytes (parte, id, tam, índice do formato, índice da receita,
   SHA256), em ordem de (parte, id). O blob é copiado; 1 ou 0 sem estado parcial. */
int Cat_Carregar(Catalogo *c, const conv_u8 *b, unsigned n);
/* SHA256 canônico do catálogo inteiro (perfil, n e cada registro com os nomes do formato e da receita). O manifesto
   do BT3 guarda IsoImagem_HashCatalogo, o mesmo do piloto, para continuar comparável. */
void Cat_Hash(const Catalogo *c, conv_u8 h[32]);
#endif
