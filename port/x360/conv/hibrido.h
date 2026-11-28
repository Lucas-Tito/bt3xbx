/* Contrato semântico do piloto. Inteiros serializados LE, sem structs no disco.
   O rodapé vem depois do manifesto, fora do volume ISO9660. */
#ifndef BT3_HIBRIDO_H
#define BT3_HIBRIDO_H
#include "iso_conv.h"
#include "iso_imagem.h"
/* 2: a decisão por hash (etapa 2a do conversor global); a 1 decidia pela posição e não abre mais. */
#define HB_VERSAO 2U
#define HB_CAB 160U
#define HB_REG 112U
#define HB_RODAPE 512U
#define HB_MAX 70000U
#define HB_LEGADO_BE 1U
#define HB_CRU_LE 2U
#define HB_OPACO 3U
#define HB_AVISO "Unsupported ISO detected. This ISO contains modified files that are not part of a verified profile. They will be loaded through the experimental compatibility path."
typedef struct HbManifesto {
    conv_u8 *b;
    unsigned n;
    conv_u64 origem, total;
} HbManifesto;
conv_u32 Hb_Ler32(const conv_u8 *b);
conv_u64 Hb_Ler64(const conv_u8 *b);
void Hb_Gravar32(conv_u8 *b, conv_u32 n);
void Hb_Gravar64(conv_u8 *b, conv_u64 n);
void Hb_Hash(const void *b, unsigned n, conv_u8 h[32]);
void Hb_Catalogo(conv_u8 h[32]);
/* Retorno 0: recusa, sem publicar um descritor parcial. b pertence ao chamador. */
int Hb_Abrir(HbManifesto *m, conv_u8 *b, unsigned n, const conv_u8 rodape[HB_RODAPE], conv_u64 total);
const conv_u8 *Hb_Entrada(const HbManifesto *m, unsigned part, unsigned id);
int Hb_ConferirEntrada(const conv_u8 *e, const void *b, unsigned n);
/* O estado de um arquivo do BT3 pelo catálogo da USA (catalogo.h): HB_LEGADO_BE com `base` = o nome da entrada da USA
   cuja receita converte esses bytes (a mesma posição, ou outra de mesmo formato), HB_CRU_LE ou HB_OPACO; 0 sem
   catálogo (memória). *outra (pode ser NULL): o hash existe em outra posição da USA. */
int Hb_Decidir(unsigned part, unsigned id, const char *tipo, conv_u32 tam, const conv_u8 h[32], char base[32],
               int *outra);
/* 0: sem rodapé; -1: corrompido/incompatível; 1: autenticado integralmente.
   No sucesso, liberar m->b depois de fechar todos os arquivos. */
int Hb_Carregar(void *ctx, ImagemLer ler, conv_u64 total, HbManifesto *m);
/* O progresso do caminho híbrido, um só para o núcleo e o instalador: três partes iguais ao tamanho da origem (conferir
   a origem, copiar e converter, reler a saída), em KiB. parte 0, 1 ou 2; pos é o quanto da parte já passou (acima do
   tamanho da origem, como o rodapé da saída, vale o tamanho). Sempre chamado com a fase da etapa em andamento. */
void Hb_Progresso(IsoConvIO *io, int fase, unsigned parte, conv_u64 pos, conv_u64 tamanho);
int Hb_Instalar(IsoConvIO *io, const conv_u8 origem[32], conv_u64 tamanho, char *erro, unsigned nmsg);
#endif
