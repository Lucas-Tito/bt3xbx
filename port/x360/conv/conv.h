/*
 * Conversão dos dados do jogo para big-endian, por formato (decisão 8).
 *
 * Os arquivos do disco do PS2 são little-endian. Cada conversor conhece um formato pelas structs da decomp e
 * troca a ordem dos bytes de cada número dele, no lugar: nada muda de tamanho nem de posição, então
 * deslocamentos internos continuam valendo. A receita explícita bt4_cenario_rebase antecipa três offsets
 * que o port nativo já normaliza antes da relocação; bt4_pose_vistas duplica uma trilha que compartilha
 * eventos numa cauda nula do mesmo arquivo, ajustando só seus offsets. bt4_personagem_anim separa no PC
 * um volume de evento dentro da expansão LE e recomprime sem mover entradas (guia e plano F9/04).
 * O mesmo código roda no instalador
 * do 360 (C89, cl -TC) e na
 * ferramenta de PC (conv_tool.c).
 *
 * Disciplina:
 *   - todo acesso passa pelas funções daqui, que conferem o limite do buffer; um formato que não bate com o
 *     esperado (deslocamento fora, contagem absurda) vira erro com mensagem, nunca acesso fora;
 *   - um número se lê E se troca numa operação só (Conv_U32 devolve o valor já em ordem nativa); para olhar
 *     sem trocar, Conv_Ler32 (lê little-endian);
 *   - cada byte é marcado (largura trocada, ou "byte" para dado de 1 byte conhecido): trocar duas vezes é erro,
 *     e a marcação é o que a validação compara com o rastreio e com a cobertura.
 */
#ifndef CONV_H
#define CONV_H

typedef unsigned char conv_u8;
typedef unsigned short conv_u16;
typedef unsigned int conv_u32;
#ifdef _MSC_VER
typedef unsigned __int64 conv_u64;
#else
typedef unsigned long long conv_u64;
#endif
typedef unsigned long conv_ofs;

/* marcação por byte (ConvCtx.feito) */
#define CONV_LIVRE 0      /* não visto por conversor nenhum */
#define CONV_BYTE 1       /* dado de 1 byte (ou opaco sem número: imagem, texto) */
#define CONV_CONT 0x80    /* continuação de um número que começou antes */
/* 2, 4, 8: começo de um número trocado com essa largura */

typedef struct ConvMedidas { conv_u32 u16,u32,u64,opacos; } ConvMedidas;
/* Conversão tolerante (só a carga híbrida de ISO modificada, Conv_FormatoCarga): um defeito de forma conhecida
   deixa cru só o pedaço que a estrutura delimita, e o resto segue a receita. Um registro por tipo de defeito:
   quantos pedaços, o início do primeiro, os bytes do arquivo que ficaram sem conversão e os bytes declarados que
   caem depois do fim do arquivo (o leitor do jogo os lê no resto do buffer, como no PS2). */
typedef struct ConvCru { const char *tipo; conv_ofs primeiro, cru, fora; conv_u32 pedacos; } ConvCru;
#define CONV_CRUS 8
/* Recurso emprestado do vizinho (modo tolerante): um leitor do jogo lê, a partir do ponteiro que BtlScene_GetPackEntry
   devolve (o pacote em base, entrada idx), bytes que são de outro recurso, e o vizinho os converte com outra largura.
   O PS2 lê os mesmos bytes crus com a largura de cada leitor. O conversor guarda uma cópia crua do pedaço (tirada antes
   de o vizinho convertê-lo), converte a cópia com a largura do leitor emprestador e entrega ao jogo (hibrido_carga.c);
   o jogo lê a cópia em vez do vizinho (o gancho de BtlScene_GetPackEntry, só big-endian). dados: malloc, de quem recebe. */
typedef struct ConvAlias { conv_ofs base; conv_u32 idx; conv_ofs tam; conv_u8 *dados; } ConvAlias;
#define CONV_ALIASES 8
typedef struct ConvCtx {
    ConvMedidas *medidas; /* NULL na receita normal */
    conv_u8 *buf;
    conv_ofs tam;
    const char *nome;
    conv_u8 *feito; /* tam bytes, zerados pelo chamador; com bits, (tam + 7) / 8 bytes, um bit por byte */
    int bits;       /* 1: feito é um mapa de bits (Conv_FormatoBits): só "marcado" ou não, sem a largura */
    int erro;
    char msg[240];
    int tolerante;  /* 1 só em Conv_FormatoCarga: os defeitos que sabem se delimitar chamam Conv_Cru */
    unsigned ncrus;
    ConvCru crus[CONV_CRUS];
    int alias_ok;   /* 1 se quem chamou recebe os aliases (Conv_FormatoCarga): sem isso o recurso emprestado para o arquivo */
    int tex_modo;   /* arquivo de textura de personagem, para a tolerância do pacote de imagem incoerente (personagem.c):
                       0 = nenhuma (menus, cenário e o resto não mudam), 1 = modelo (olhos e rostos, que o jogo envia
                       sem guarda de tamanho), 2 = pacote de efeitos (EftVram_Upload pula imagem de tamanho 0) */
    unsigned nalias;
    ConvAlias alias[CONV_ALIASES];
} ConvCtx;

void Conv_Iniciar(ConvCtx *c, const char *nome, conv_u8 *buf, conv_ofs tam, conv_u8 *feito);

/* 1 se [ofs, ofs+n) cabe no buffer; senão anota o erro (com o contexto) e devolve 0 */
int Conv_Cabe(ConvCtx *c, conv_ofs ofs, conv_ofs n, const char *oque);
void Conv_Erro(ConvCtx *c, const char *fmt, ...);
/* acrescenta onde o erro (se houve) aconteceu: "... [entrada 3]" */
void Conv_Onde(ConvCtx *c, const char *fmt, unsigned long n);
/* Defeito delimitado: no modo tolerante anota os pedaços (início, bytes do arquivo sem conversão, bytes declarados
   além do fim, quantos) e devolve 1, e quem chamou pula só aqueles pedaços; fora dele devolve 0 e quem chamou dá o
   erro da receita estrita, como sempre. */
int Conv_Cru(ConvCtx *c, const char *tipo, conv_ofs ofs, conv_ofs cru, conv_ofs fora, conv_u32 pedacos);
/* Recurso emprestado: copia [ofs, ofs+tam) (múltiplo de 4, dentro do arquivo, ainda sem marca de nenhum conversor, ou
   seja, o vizinho ainda não o converteu), troca cada palavra u32 da cópia e a registra para a entrada idx do pacote em
   base. Devolve 1; fora do modo tolerante ou sem lugar para o alias devolve 0 e quem chamou dá o erro da receita. */
int Conv_Alias(ConvCtx *c, conv_ofs base, conv_u32 idx, conv_ofs ofs, conv_ofs tam);

/* lê sem trocar (little-endian, como está no disco) */
conv_u32 Conv_Ler32(ConvCtx *c, conv_ofs ofs);
conv_u16 Conv_Ler16(ConvCtx *c, conv_ofs ofs);

/* troca e devolve o valor */
conv_u16 Conv_U16(ConvCtx *c, conv_ofs ofs);
conv_u32 Conv_U32(ConvCtx *c, conv_ofs ofs);
void Conv_U64(ConvCtx *c, conv_ofs ofs);

/* marca atual de um byte (CONV_LIVRE, CONV_BYTE, CONV_CONT ou a largura) */
conv_u8 Conv_Marca(ConvCtx *c, conv_ofs ofs);

/* o que sobrou sem marca em [ini, fim) tem de ser zero (enchimento): marca como bytes; senão é erro (dado que
   nenhum conversor reconhece) */
void Conv_Zeros(ConvCtx *c, conv_ofs ini, conv_ofs fim, const char *oque);

/* trechos */
void Conv_U16s(ConvCtx *c, conv_ofs ofs, conv_ofs n);
void Conv_U32s(ConvCtx *c, conv_ofs ofs, conv_ofs n);
void Conv_Bytes(ConvCtx *c, conv_ofs ofs, conv_ofs n);

/* Converte um arquivo pelo nome (caminho relativo como o jogo pede, "pzs3us1/01473.bin").
   1: convertido; 0: nenhum conversor conhece esse arquivo; -1: erro (msg). */
int Conv_Arquivo(const char *nome, conv_u8 *buf, conv_ofs tam, conv_u8 *feito, char *msg, int nmsg);

/* Quantidade efetiva de contêineres: 1 na forma "declara 3 a 31 seções, traz só a primeira e o resto da tabela zero"
   (CharRef_Init só lê a seção 1 do 00463); senão a contagem declarada. Por estrutura, não por nome de arquivo. */
conv_u32 Conv_MenuPacoteN(const char *nome, const conv_u8 *buf, conv_ofs tam, int big);

/* Converte com um formato pedido pelo nome do formato ("personagem"...); mesmos retornos. */
int Conv_Formato(const char *formato, const char *nome, conv_u8 *buf, conv_ofs tam, conv_u8 *feito, char *msg,
                 int nmsg);

/* O mesmo, com a marcação num mapa de bits (bits: (tam + 7) / 8 bytes zerados pelo chamador), 8 vezes menor: a
   conversão em tempo de jogo (conv_jogo.c), que só precisa de "já convertido" e não da largura. Converte igual ao
   Conv_Formato (o conv_tool --disco confere, conteúdo a conteúdo: os mesmos bytes, o mesmo erro, a mesma cobertura).
   Conv_Marca devolve CONV_BYTE para todo byte marcado. */
int Conv_FormatoBits(const char *formato, const char *nome, conv_u8 *buf, conv_ofs tam, conv_u8 *bits, char *msg,
                     int nmsg);

int Conv_FormatoMedido(const char *,const char *,conv_u8 *,conv_ofs,conv_u8 *,char *,int,ConvMedidas *);
/* O Conv_FormatoMedido no modo tolerante (a carga de um CRU_LE): mesmos retornos; com 1, *ncrus registros em crus
   (CONV_CRUS no máximo) dizem o que ficou cru. Sem defeito delimitado, os bytes saem iguais aos do
   Conv_FormatoMedido. */
int Conv_FormatoCarga(const char *formato, const char *nome, conv_u8 *buf, conv_ofs tam, conv_u8 *bits, char *msg,
                      int nmsg, ConvMedidas *medidas, ConvCru *crus, unsigned *ncrus, ConvAlias *alias,
                      unsigned *nalias);
/* O mesmo no mapa de bytes (as larguras): o conv_tool --tolerante dos verificadores das rodadas híbridas */
int Conv_FormatoTolerante(const char *formato, const char *nome, conv_u8 *buf, conv_ofs tam, conv_u8 *feito,
                          char *msg, int nmsg, ConvCru *crus, unsigned *ncrus, ConvAlias *alias, unsigned *nalias);

/* O maior conteúdo descomprimido que o jogo converte em tempo de jogo (as seções dos menus, as folhas, os retratos,
   estágios e páginas do Treino): o mapa de bits da conversão em jogo se reserva uma vez com este tamanho
   (conv_jogo.c). O maior do disco USA tem 0x81C580 bytes (o tabuleiro do Sim Dragon, 00474 inteiro; antes dele, a
   seleção, 448 s2 e 461 s2, com 0x6BF440); o conv_tool --disco falha se algum passar daqui. 9 MB de conteúdo, 1,125 MB
   de mapa */
#define CONV_JOGO_MAX 0x900000UL
/* Somente preparo de menus B14 no PC; não amplia o mapa do gancho do jogo. */
#define CONV_BT4_MENU_MAX 0x1000000UL

/* Uma animação de personagem descomprimida (BobjAnim), em tempo de jogo: chamada por BtlObjAnim_Load logo depois
   de Bpe_Decode, só em host big-endian. Aloca a marcação. 1: convertida; -1: erro (msg). */
int Conv_Animacao(conv_u8 *buf, conv_ofs tam, char *msg, int nmsg);
/* cenario.c: bytes do maior pico da tabela de aliases do modo de bits (a medida de memória da carga híbrida) */
unsigned long Conv_CenarioAliasesPico(void);
/* Mesmos leitores de BobjAnim, com limites e complemento próprios do B14. */
int Conv_AnimacaoBT4(conv_u8 *buf, conv_ofs tam, char *msg, int nmsg);

/* Os blocos de um contêiner BPE (src/sys/bpe.c, Bpe_Decode; o mesmo percurso da descompressão da conv_tool), sem
   descomprimir: dados = o que vem depois do cabeçalho de 8 bytes, comp = o packSize dele. 1 se o último bloco termina
   exatamente em comp. Só os bytes dos blocos, que não têm ordem: vale nos dois hosts. */
int Conv_BpeFecha(const conv_u8 *dados, conv_ofs comp);

/* o formato de um arquivo do disco pelo nome, ou NULL se nenhum conversor o conhece */
const char *Conv_FormatoDe(const char *nome);

/* A tabela única de formatos (conv.c): faixa de arquivos da partição 1 (índice = id - 1) e seção para formato.
   secao: CONV_ARQ = o arquivo como está no disco; 0 = o conteúdo do contêiner BPE no começo do arquivo; n >= 1 = o
   conteúdo da seção n da tabela do arquivo (menus.md 2.1). */
#define CONV_ARQ (-1)
typedef struct ConvFaixa { int ini, fim, secao; const char *formato; } ConvFaixa;
const ConvFaixa *Conv_Faixas(int *n);

/* o formato do conteúdo descomprimido da seção `secao` (0: o contêiner no começo) do arquivo `nome`, como o
   chamador do jogo o converte depois do Sprite_Unpack; NULL se o jogo ainda não o converte */
const char *Conv_FormatoSecao(const char *nome, int secao);

/* um conversor de formato: converte [base, base+tam) de c */
typedef void (*ConvFn)(ConvCtx *c, conv_ofs base, conv_ofs tam);

/* Pacote de arte fornecido pelo instalador; pixels PSMT4 e CLUT CT32 de 16 cores.
   Conv_Icones360 recebe o boot já big-endian, exige 18 entradas, 10 a 27.
   msg deve ter pelo menos 128 bytes. Retorna 1 ou -1, sem escrita parcial. */
typedef struct ConvIcone360 {
    unsigned indice, tamanho;
    const conv_u8 *pixels, *paleta;
} ConvIcone360;
int Conv_Icones360(conv_u8 *buf, conv_ofs tam, const ConvIcone360 *arte, unsigned n, char *msg);


/* ISO v4: conteúdo dos menus convertido e recomprimido antes da carga. */
int Conv_MenusISO(const char *nome, conv_u8 *buf, conv_ofs tam, char *msg, int nmsg);
conv_ofs Conv_BpeRegravar(const conv_u8 *anterior, conv_ofs pack,
                          const conv_u8 *origem, const conv_u8 *dados, conv_ofs tam,
                          conv_u8 *saida, conv_ofs cap);
int Conv_BpeAbrir(const conv_u8 *p, conv_ofs n, conv_u8 *out, conv_ofs tam);

#endif
