/* Conversão sequencial: autentica a passagem única e relê a saída inteira antes de publicar. */
#include "iso_conv.h"
#include "iso_imagem.h"
#include "hibrido.h"
#include "icones360_arte.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define BLOCO (4U * 1024U * 1024U)
#define MAX_ENTRADAS 4096
#define MAX_ARQUIVO (8U * 1024U * 1024U)
/* Toda leitura em fluxo da original começa e termina num setor de 2048 bytes
   (o do USB; o do HD é 512) e cai no início de um buffer alinhado a 128: o
   ReadFile do 360 faz DMA direto no buffer do título, e a primeira passagem
   única no console (29/10) leu, entre lotes em posições quebradas e índices
   emendados por memcpy, bytes que não batem com a original. */
#define SETOR 2048U
typedef ImEntrada Entrada;
static void progresso(IsoConvIO *io,int fase,conv_u32 p,conv_u32 n) {
    if (io->progresso) io->progresso(io->ctx,fase,p,n);
}
static void categorias(IsoConvIO *io,const IcContas *c) {
    if (io->categorias) io->categorias(io->ctx,c);
}
static conv_u32 le32(const conv_u8 *p) {
    return (conv_u32)p[0] | (conv_u32)p[1]<<8 | (conv_u32)p[2]<<16 | (conv_u32)p[3]<<24;
}
static int ordem(const void *a, const void *b) {
    conv_u64 x=((const Entrada *)a)->pos,y=((const Entrada *)b)->pos;
    return x<y?-1:x>y;
}
/* Troca com a arte embutida deste arquivo (a mesma do conv_tool). Fica aqui porque iso_conv.c já inclui a arte e
   entra na build do 360 e na biblioteca do censo do BT4 (que a chama pela ctypes); outro arquivo duplicaria o vetor. */
int Conv_Icones360Padrao(conv_u8 *buf, conv_ofs tam, char *msg) {
    return Conv_Icones360(buf, tam, icones360, sizeof(icones360) / sizeof(icones360[0]), msg);
}
int IsoConv_Entrada(const Entrada *e, conv_u8 *buf, conv_u8 *feito, char *msg) {
    conv_u32 i;
    memset(feito, 0, e->tam + 1);
    if (Conv_Arquivo(e->nome, buf, e->tam, feito, msg, 240) != 1)
        return 0;
    for (i = 0; i < e->tam; i++)
        if (feito[i] == CONV_LIVRE)
            return 0;
    return strcmp(e->nome, "pzs3us1/00004.bin") ||
           Conv_Icones360(buf, e->tam, icones360, sizeof(icones360) / sizeof(icones360[0]), msg) >= 0;
}
/* Peças em ordem: entradas inteiras e lacunas de até 4 MiB. A conferência
   relê a ISO inteira, então nenhuma peça guarda amostra. */
typedef struct Peca {
    conv_u64 pos;
    conv_u32 tam;
    int entrada;
} Peca;
#define MAX_PECAS (MAX_ENTRADAS * 3)
static unsigned planejar(Entrada *e, unsigned n, Peca *v, conv_u64 tamanho, conv_u64 marca) {
    conv_u64 p = 0;
    unsigned i, k = 0;
    e[n].pos = marca;
    e[n].tam = IC_MARCA_TAM;
    e[n].nome[0] = 0;
    qsort(e, n + 1, sizeof(*e), ordem);
    for (i = 0; p < tamanho;) {
        Peca *a;
        conv_u64 fim = i <= n ? e[i].pos : tamanho;
        if (k == MAX_PECAS)
            return 0;
        a = v + k++;
        a->pos = p;
        a->entrada = -1;
        if (p == fim && i <= n) {
            a->entrada = (int)i;
            a->tam = e[i++].tam;
        } else {
            /* Depois de uma entrada de tamanho quebrado, a primeira peça da
               lacuna só completa o setor; as demais começam alinhadas. */
            conv_u32 lim = p % SETOR ? SETOR - p % SETOR : BLOCO;
            a->tam = fim - p > lim ? lim : (conv_u32)(fim - p);
        }
        if (!a->tam || p > tamanho || a->tam > tamanho-p)
            return 0;
        p += a->tam;
    }
    return k;
}
/* Agrupa peças consecutivas para evitar uma chamada FATX por arquivo pequeno.
   Nunca corta uma entrada nem passa de 8 MiB; normalmente envia de 4 a 8 MiB.
   Um lote só fecha num limite de setor; um lote fora do setor recusa o plano. */
typedef struct Lote {
    conv_u64 pos;
    conv_u32 tam;
    unsigned primeira, fim;
} Lote;
static unsigned agrupar(Peca *v, unsigned n, Lote *l) {
    unsigned i, k = 0;
    Lote *atual = NULL;
    for (i = 0; i < n; i++) {
        if (!atual || v[i].tam > MAX_ARQUIVO - atual->tam) {
            atual = l + k++;
            atual->pos = v[i].pos;
            atual->tam = 0;
            atual->primeira = i;
        }
        atual->tam += v[i].tam;
        atual->fim = i + 1;
        if (atual->tam >= BLOCO && (atual->pos + atual->tam) % SETOR == 0)
            atual = NULL;
    }
    for (i = 0; i < k; i++)
        if (l[i].pos % SETOR || l[i].tam % SETOR || l[i].tam > MAX_ARQUIVO)
            return 0;
    return k;
}
/* Estado do SHA256 da original a cada 64 MiB (múltiplo de 64 bytes, então o
   estado intermediário só depende do prefixo). Uma divergência para a passagem
   no primeiro marco errado e diz qual janela de 64 MiB leu bytes diferentes. */
#define MARCO (64U * 1024U * 1024U)
#define NMARCOS (IC_TAMANHO / MARCO)
static const conv_u32 marcos[NMARCOS][8] = {
#include "iso_marcos.h"
};
/* Alimenta o SHA da origem com os bytes do lote em pos; devolve 0 no primeiro
   marco divergente e põe em *janela o seu número (1 = primeiros 64 MiB). */
static int autenticar(IsoSha *s, const conv_u8 *b, conv_u32 pos, conv_u32 n, unsigned *janela) {
    while (n) {
        conv_u32 resto = MARCO - pos % MARCO, z = n < resto ? n : resto;
        IsoSha_Atualizar(s, b, z);
        b += z;
        pos += z;
        n -= z;
        if (pos % MARCO == 0 && pos / MARCO <= NMARCOS &&
            memcmp(s->h, marcos[pos / MARCO - 1], sizeof(marcos[0]))) {
            *janela = pos / MARCO;
            return 0;
        }
    }
    return 1;
}
/* A USA exata: a receita v4 da 1.2.0, numa passagem única que autentica a origem pelos marcos de 64 MiB, sem
   pré-conferência, manifesto ou estado híbrido. *outra = 1 quando uma origem do tamanho da USA não é a USA (uma
   modificada do mesmo tamanho): o temporário já foi descartado e o chamador segue pelo caminho híbrido. */
/* O selo gravado na USA é o da receita v4 da 1.2.0, fixo: a USA convertida no console e no PC sai byte a byte igual
   à da 1.2.0 enquanto a receita dos bytes não mudar. O selo da build (sIsoSelo) ainda é conferido, como antes. */
static const conv_u8 receita_usa[IC_MARCA_TAM] = {
#include "iso_receita_usa.h"
};
static int usa(IsoConvIO *io, const conv_u8 selo[IC_MARCA_TAM], char *erro, unsigned nmsg, int *outra) {
    static const conv_u8 esperado[32] = {0x93, 0xf1, 0xf9, 0x11, 0xe9, 0xa2, 0xbb, 0xdf, 0x92, 0xe5, 0x79,
                                         0x4f, 0xc3, 0x07, 0x5d, 0xdf, 0x3f, 0x87, 0xdb, 0x3d, 0xf4, 0xb1,
                                         0xcb, 0x8c, 0xfb, 0xb0, 0x44, 0x87, 0x21, 0xc9, 0x11, 0x72};
    IsoImagem im;
    const conv_u64 tamanho = IC_TAMANHO;
    conv_u64 pos, tam_saida;
    conv_u8 *buf[3] = {NULL, NULL, NULL}, *feito = NULL, hash[32];
    Entrada *e = NULL;
    Peca *v = NULL;
    Lote *l = NULL;
    IsoSha origem, releitura;
    static char detalhe[512];
    char erro_conv[240];
    unsigned n = 0, i, j, k, quantos, nlotes, janela = 0;
    /* Unidades do progresso em KiB; IC_TAMANHO é múltiplo de 2048. */
    const conv_u32 iso = IC_TAMANHO >> 10;
    conv_u32 total = 3 * iso, inicio;
    IcContas contas;
    int r = IC_IO, criado = 0, leitura = 0, escrita = 0;
    const char *msg = "falha de leitura, escrita ou sincronização";
    *outra = 0;
    for (i = 0; i < 3; i++)
        buf[i] = (conv_u8 *)io->alocar(MAX_ARQUIVO + 1);
    feito = (conv_u8 *)malloc(MAX_ARQUIVO + 1);
    e = (Entrada *)malloc(MAX_ENTRADAS * sizeof(*e));
    v = (Peca *)malloc(MAX_PECAS * sizeof(*v));
    l = (Lote *)malloc(MAX_PECAS * sizeof(*l));
    if (!buf[0] || !buf[1] || !buf[2] || !feito || !e || !v || !l)
        goto fim;
    IsoContas_Iniciar(&contas);
    progresso(io, IC_IDENTIFICAR, 0, total);
    r = IC_ORIGEM;
    msg = "origem ou índices incompatíveis com a ISO USA";
    /* Ainda não autenticada: os limites do inventário são conferidos e a marca não pode cair numa entrada. Os
       metadados ficam em cache no adaptador e entram no SHA da passagem única. Outra estrutura com o tamanho da
       USA não é a USA: vai para o caminho híbrido, que dá o motivo de uma recusa. */
    memset(&im, 0, sizeof(im));
    im.ctx = io->ctx; im.ler = io->ler; im.tamanho = tamanho; im.entradas = e; im.original = 1;
    if (!IsoImagem_Inventariar(&im, detalhe, sizeof(detalhe))) {
        *outra = 1;
        goto fim;
    }
    n = im.n;
    io->originais=io->modificadas=0;
    /* Totais por categoria e o peso extra dos menus, antes de planejar (que acrescenta a marca). */
    for (i = 0; i < n; i++)
        IsoContas_Planejar(&contas, Conv_FormatoDe(e[i].nome), e[i].tam);
    total = IsoContas_Total(&contas, iso);
    contas.passe_total_mb = (conv_u32)(tamanho >> 20);
    progresso(io, IC_IDENTIFICAR, 0, total);
    categorias(io, &contas);
    r = IC_FORMATO;
    msg = "selo incompatível";
    if (memcmp(selo, "BT3X360-ISO\0\0\0\0\0", 16) || le32(selo + 16) != 4 || le32(selo + 20) != 512 ||
        le32(selo + 24) != IC_TAMANHO || le32(selo + 28) != 0 || !(quantos = planejar(e, n, v, tamanho, IC_MARCA_POS)))
        goto fim;
    msg = "lotes fora do limite de setor";
    if (!(nlotes = agrupar(v, quantos, l)))
        goto fim;
    io->lotes = nlotes;
    r = IC_ESPACO;
    msg = "espaço livre menor que a ISO mais a margem de 1 MiB";
    if (!io->espaco(io->ctx))
        goto fim;
    r = IC_DESTINO;
    msg = "saída existente ou temporário indisponível";
    if (!io->iniciar(io->ctx))
        goto fim;
    criado = 1;
    r = IC_IO;
    msg = "falha durante a gravação";
    IsoSha_Iniciar(&origem);
    leitura = 1;
    if (!io->antecipar(io->ctx, 0, l[0].pos, buf[0], l[0].tam))
        goto fim;
    for (k = 0; k < nlotes; k++) {
        Lote *atual = l + k;
        conv_u8 *b = buf[k % 3];
        if (!io->esperar_leitura(io->ctx))
            goto fim;
        leitura = 0;
        if (k + 1 < nlotes) {
            leitura = 1;
            if (!io->antecipar(io->ctx, 0, l[k + 1].pos, buf[(k + 1) % 3], l[k + 1].tam))
                goto fim;
        }
        /* Thread 2: identidade da origem antes de qualquer alteração e conversão.
           Thread 1: SHA256 de saída e gravação. Thread 3: próxima leitura. */
        inicio = io->relogio();
        if (!autenticar(&origem, b, (conv_u32)atual->pos, atual->tam, &janela)) {
            r = IC_ORIGEM;
            *outra = 1;
            sprintf(detalhe,
                    "identidade SHA256 da original não confere entre %u e %u MiB (lote %u de %u, em %u, %u bytes)",
                    (janela - 1) * 64, janela * 64, k + 1, nlotes, (unsigned)atual->pos, (unsigned)atual->tam);
            msg = detalhe;
            goto fim;
        }
        io->hash_origem_ms += io->relogio() - inicio;
        for (i = atual->primeira; i < atual->fim; i++) {
            Peca *a = v + i;
            conv_u8 *trecho = b + a->pos - atual->pos;
            inicio = io->relogio();
            if (a->entrada >= 0) {
                Entrada *entrada = e + a->entrada;
                if (entrada->nome[0]) {
                    const char *formato = Conv_FormatoDe(entrada->nome);
                    IsoContas_Comecar(&contas, formato);
                    categorias(io, &contas);
                    io->originais++; /* a passagem inteira autentica a USA: nenhum hash por entrada */
                    erro_conv[0]=0;
                    if (!IsoConv_Entrada(entrada, trecho, feito, erro_conv)) {
                        r = IC_FORMATO;
                        sprintf(detalhe,"%s: %s",entrada->nome,erro_conv[0]?erro_conv:"cobertura incompleta");
                        msg=detalhe;
                        goto fim;
                    }
                    IsoContas_Concluir(&contas, formato, entrada->tam);
                    categorias(io, &contas);
                } else {
                    for (j = 0; j < IC_MARCA_TAM; j++)
                        if (trecho[j]) {
                            r = IC_ORIGEM;
                            *outra = 1;
                            msg = "região da marca original não está livre";
                            goto fim;
                        }
                    memcpy(trecho, receita_usa, IC_MARCA_TAM);
                }
            }
            io->conversao_ms += io->relogio() - inicio;
            /* Entrada a entrada, para a barra andar também nos menus pesados; nunca passa do fim do lote. */
            progresso(io, IC_CONVERTER, IsoContas_Passagem(&contas, (conv_u32)((a->pos + a->tam) >> 10)), total);
        }
        if (escrita && !io->esperar_gravacao(io->ctx))
            goto fim;
        escrita = 1;
        if (!io->enviar(io->ctx, atual->pos, b, atual->tam))
            goto fim;
        /* Cópia e conversão são uma passagem: cada byte lido e gravado conta. */
        contas.passe_mb = (conv_u32)((atual->pos + atual->tam) >> 20);
        contas.passe_blocos++;
        categorias(io, &contas);
        progresso(io, IC_CONVERTER, IsoContas_Passagem(&contas, (conv_u32)((atual->pos + atual->tam) >> 10)), total);
    }
    if (escrita && !io->esperar_gravacao(io->ctx))
        goto fim;
    escrita = 0;
    IsoSha_Final(&origem, hash);
    r = IC_ORIGEM;
    msg = "identidade SHA256 da original não confere";
    if (memcmp(hash, esperado, 32)) {
        *outra = 1;
        goto fim;
    }
    io->hash_saida(io->ctx, io->sha_saida);
    contas.verif_total_mb = (conv_u32)(tamanho >> 20);
    categorias(io, &contas);
    progresso(io, IC_VERIFICAR, IsoContas_Verificacao(&contas, iso, 0), total);
    r = IC_IO;
    msg = "falha ao sincronizar, fechar ou reabrir";
    if (!io->reabrir(io->ctx))
        goto fim;
    r = IC_CONFERE;
    msg = "saída reaberta difere do SHA256 calculado na gravação";
    if (!io->tamanho(io->ctx, 1, &tam_saida) || tam_saida != tamanho)
        goto fim;
    io->relidos = 0;
    /* Releitura integral dos bytes gravados, depois de sincronizar e reabrir:
       thread 3 lê o próximo bloco do temporário enquanto esta calcula o SHA256
       do atual. Corrupção silenciosa em qualquer byte muda o digest. */
    IsoSha_Iniciar(&releitura);
    leitura = 1;
    if (!io->antecipar(io->ctx, 1, 0, buf[0], MAX_ARQUIVO))
        goto fim;
    for (pos = 0, k = 0; pos < tamanho; k++) {
        conv_u32 z = tamanho - pos > MAX_ARQUIVO ? MAX_ARQUIVO : (conv_u32)(tamanho - pos);
        conv_u8 *b = buf[k & 1];
        if (!io->esperar_leitura(io->ctx))
            goto fim;
        leitura = 0;
        if (z < tamanho - pos) {
            conv_u64 prox = pos + z;
            leitura = 1;
            if (!io->antecipar(io->ctx, 1, prox, buf[(k + 1) & 1],
                               tamanho - prox > MAX_ARQUIVO ? MAX_ARQUIVO : (unsigned)(tamanho - prox)))
                goto fim;
        }
        inicio = io->relogio();
        IsoSha_Atualizar(&releitura, b, z);
        io->hash_releitura_ms += io->relogio() - inicio;
        pos += z;
        io->relidos += z;
        contas.verif_mb = (conv_u32)(pos >> 20);
        contas.verif_blocos++;
        categorias(io, &contas);
        progresso(io, IC_VERIFICAR, IsoContas_Verificacao(&contas, iso, (conv_u32)(pos >> 10)), total);
    }
    IsoSha_Final(&releitura, hash);
    if (memcmp(hash, io->sha_saida, 32))
        goto fim;
    /* Índices e selo também têm comparação literal com o esperado. */
    msg = "índices da saída diferem da origem";
    if (!io->conferir_indices(io->ctx, &io->relidos))
        goto fim;
    msg = "selo gravado difere do esperado";
    if (!io->ler(io->ctx, 1, IC_MARCA_POS, buf[0], IC_MARCA_TAM) || memcmp(buf[0], receita_usa, IC_MARCA_TAM))
        goto fim;
    io->relidos += IC_MARCA_TAM;
    progresso(io, IC_PUBLICAR, total, total);
    r = IC_DESTINO;
    msg = "publicação recusada; destino preservado";
    if (!io->publicar(io->ctx))
        goto fim;
    criado = 0;
    r = IC_OK;
    msg = "tudo certo";
fim:
    /* Nenhum buffer pode ser solto nem arquivo fechado com E/S ainda em curso. */
    if (leitura)
        io->esperar_leitura(io->ctx);
    if (escrita)
        io->esperar_gravacao(io->ctx);
    if (criado)
        io->descartar(io->ctx);
    for (i = 0; i < 3; i++)
        if (buf[i])
            io->liberar(buf[i]);
    free(feito);
    free(e);
    free(v);
    free(l);
    if (nmsg) {
        strncpy(erro, msg, nmsg - 1);
        erro[nmsg - 1] = 0;
    }
    return r;
}

/* Toda origem que não é a USA exata: a família e os índices autenticados (iso_imagem.c), uma leitura integral que
   fixa o SHA256 da origem e a instalação híbrida (hibrido_instalar.c), que relê tudo antes de publicar. */
static int hibrido(IsoConvIO *io, conv_u64 tamanho, char *erro, unsigned nmsg) {
    IsoImagem im;
    IsoSha origem;
    conv_u8 *buf = NULL, hash[32];
    conv_u64 pos;
    static char detalhe[512];
    int r = IC_IO;
    const char *msg = "falha de leitura, escrita ou sincronização";
    memset(&im, 0, sizeof(im));
    buf = (conv_u8 *)io->alocar(MAX_ARQUIVO + 1);
    im.entradas = (Entrada *)malloc(MAX_ENTRADAS * sizeof(Entrada));
    if (!buf || !im.entradas)
        goto fim;
    progresso(io, IC_IDENTIFICAR, 0, 1);
    r = IC_ORIGEM;
    msg = "origem ou índices incompatíveis com o BT3 USA";
    if (tamanho % SETOR || tamanho < 18 * SETOR || tamanho > ((conv_u64)32 << 30))
        goto fim;
    /* Uma imagem já convertida (selo v4 da USA, selo v5 antigo ou rodapé híbrido) nunca volta a ser origem: os
       arquivos convertidos sairiam CRU_LE e seriam convertidos de novo na carga. */
    msg = "ISO já convertida";
    if (!io->ler(io->ctx, 2, IC_MARCA_POS, buf, IC_MARCA_TAM) || !memcmp(buf, "BT3X360-ISO\0\0\0\0\0", 16) ||
        !io->ler(io->ctx, 2, IM_MARCA_MOD, buf, IC_MARCA_TAM) || !memcmp(buf, "BT3X360-ISO\0\0\0\0\0", 16) ||
        !io->ler(io->ctx, 2, tamanho - HB_RODAPE, buf, HB_RODAPE) || !memcmp(buf, "BT3HIB-PILOTO\0\0\0", 16))
        goto fim;
    msg = "origem ou índices incompatíveis com o BT3 USA";
    IsoSha_Iniciar(&origem);
    for (pos = 0; pos < tamanho;) {
        unsigned z = tamanho - pos > MAX_ARQUIVO ? MAX_ARQUIVO : (unsigned)(tamanho - pos);
        if (!io->ler(io->ctx, 2, pos, buf, z))
            goto fim;
        IsoSha_Atualizar(&origem, buf, z);
        pos += z;
    }
    IsoSha_Final(&origem, hash);
    im.ctx = io->ctx; im.ler = io->ler; im.tamanho = tamanho;
    if (!IsoImagem_Inventariar(&im, detalhe, sizeof(detalhe))) {
        msg = detalhe;
        goto fim;
    }
    io->liberar(buf);
    free(im.entradas);
    /* A família e os índices já foram autenticados. */
    if (io->aviso_hibrido)
        io->aviso_hibrido(io->ctx, HB_AVISO);
    return Hb_Instalar(io, hash, tamanho, erro, nmsg);
fim:
    if (buf)
        io->liberar(buf);
    free(im.entradas);
    if (nmsg) {
        strncpy(erro, msg, nmsg - 1);
        erro[nmsg - 1] = 0;
    }
    return r;
}

/* A decisão sem custo para a USA: só o tamanho escolhe o caminho da 1.2.0, que se autentica na própria passagem.
   Uma origem do tamanho da USA que não confere (inventário, marcos ou hash final) recomeça pelo caminho híbrido. */
int IsoConv_Executar(IsoConvIO *io, const conv_u8 selo[IC_MARCA_TAM], char *erro, unsigned nmsg) {
    conv_u64 tamanho;
    int r, outra = 0;
    if (!io->tamanho(io->ctx, 0, &tamanho)) {
        if (nmsg) {
            strncpy(erro, "origem ilegível", nmsg - 1);
            erro[nmsg - 1] = 0;
        }
        return IC_ORIGEM;
    }
    if (tamanho == IC_TAMANHO) {
        r = usa(io, selo, erro, nmsg, &outra);
        if (!outra)
            return r;
    }
    return hibrido(io, tamanho, erro, nmsg);
}

int IsoConv_ExecutarHibrido(IsoConvIO *io, char *erro, unsigned nmsg) {
    conv_u64 tamanho;
    if (!io->tamanho(io->ctx, 0, &tamanho)) {
        if (nmsg) {
            strncpy(erro, "origem ilegível", nmsg - 1);
            erro[nmsg - 1] = 0;
        }
        return IC_ORIGEM;
    }
    return hibrido(io, tamanho, erro, nmsg);
}
