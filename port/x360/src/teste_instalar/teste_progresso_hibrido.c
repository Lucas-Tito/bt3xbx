/* Ensaio da porcentagem do instalador híbrido sem nenhum byte do jogo: o núcleo real (iso_conv.c, hibrido_instalar.c,
   hibrido.c) roda sobre uma "origem" sintética de zeros, com E/S em memória e o inventário trocado por uma tabela de
   arquivos opacos (o resto do jogo não entra). Confere o que o mantenedor viu parado no console em 28/11:
   (a) a conferência da origem, a primeira terça parte, anda na porcentagem em vários passos;
   (b) a porcentagem crua do núcleo e a única da tela (IsoContas_Porcento) só sobem, de 0 a 100, e a fase só avança;
   (c) cada terça parte fecha onde a seguinte começa (33 e 66 por cento, pelos bytes). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "iso_conv.h"
#include "iso_imagem.h"
#include "hibrido.h"
#define MIB (1024U * 1024U)
#define ORIGEM (64U * MIB)
#define FALHA(...)                                                                                                     \
    do {                                                                                                               \
        fprintf(stderr, "FALHA: " __VA_ARGS__);                                                                        \
        fputc('\n', stderr);                                                                                           \
        exit(1);                                                                                                       \
    } while (0)
static conv_u8 *sOrigem, *sSaida;
static conv_u64 sTotal;
/* O inventário que o hibrido_instalar.c pede. O manifesto (Hb_Abrir) exige a sequência de índices da família:
   AFS 0 (ids 0 e 1), AFS 1 (0 a 3398) e AFS 2 (0 a 65203), quase todos vazios; os únicos com bytes são os três
   últimos do AFS 2, de um formato desconhecido (opacos), em posições que não tocam nas marcas. */
int IsoImagem_Inventariar(IsoImagem *im, char *erro, unsigned nmsg) {
    static const struct {
        conv_u32 pos, tam;
    } dados[] = {{8U * MIB, 1U * MIB}, {16U * MIB, 20U * MIB}, {40U * MIB, 3U * MIB}};
    unsigned p, j, ultimo[3] = {1, 3398, 65203};
    (void)erro; (void)nmsg;
    im->n = 0;
    for (p = 0; p < 3; p++)
        for (j = 0; j <= ultimo[p]; j++) {
            ImEntrada *e = im->entradas + im->n;
            if (!im->todos && !(p == 2 && j > 65200))
                continue; /* a primeira passagem (sem todos) só lista os arquivos com bytes, no limite de 4096 */
            memset(e, 0, sizeof(*e));
            if (p == 2 && j > 65200) {
                e->pos = dados[j - 65201].pos;
                e->tam = dados[j - 65201].tam;
            }
            e->semantica = im->n++;
            sprintf(e->nome, "pzs3us%u/%05u.bin", p, j);
        }
    return 1;
}
static int tamanho(void *c, int w, conv_u64 *t) { (void)c; *t = w == 1 ? sTotal : ORIGEM; return 1; }
static int ler(void *c, int w, conv_u64 pos, void *b, unsigned n) {
    (void)c;
    if (w == 1 ? pos + n > sTotal : pos + n > ORIGEM)
        return 0;
    memcpy(b, (w == 1 ? sSaida : sOrigem) + pos, n);
    return 1;
}
static int antecipar(void *c, int w, conv_u64 p, void *b, unsigned n) { return ler(c, w, p, b, n); }
static int esperar(void *c) { (void)c; return 1; }
static int enviar(void *c, conv_u64 pos, const void *b, unsigned n) {
    (void)c;
    if (pos + n > sTotal)
        return 0;
    memcpy(sSaida + pos, b, n);
    return 1;
}
static void hash_saida(void *c, conv_u8 *h) {
    IsoSha s;
    (void)c;
    IsoSha_Iniciar(&s);
    IsoSha_Atualizar(&s, sSaida, (unsigned)sTotal);
    IsoSha_Final(&s, h);
}
static void *alocar(unsigned n) { void *p = malloc(n + 128); return p; }
static void liberar(void *p) { free(p); }
static conv_u32 relogio(void) { return 0; }
static int sim(void *c) { (void)c; return 1; }
static int dimensionar(void *c, conv_u64 t) { (void)c; sTotal = t; sSaida = (conv_u8 *)calloc((size_t)t, 1); return sSaida != NULL; }
static int indices(void *c, conv_u64 *r) { (void)c; (void)r; return 1; }
static void nada(void *c) { (void)c; }
static void aviso(void *c, const char *s) { (void)c; (void)s; }
/* O registro de cada chamada de progresso. */
static struct {
    int fase;
    conv_u32 p, n;
    unsigned pc;
} sLog[4096];
static unsigned sNLog;
static conv_u32 sMaximo;
static void progresso(void *c, int fase, conv_u32 p, conv_u32 n) {
    (void)c;
    if (sNLog < 4096) {
        sLog[sNLog].fase = fase;
        sLog[sNLog].p = p;
        sLog[sNLog].n = n;
        sLog[sNLog].pc = IsoContas_Porcento(&sMaximo, p, n);
        sNLog++;
    }
}
int main(void) {
    IsoConvIO io;
    conv_u8 selo[IC_MARCA_TAM];
    char erro[256];
    unsigned i, distintos_conferencia = 0, ultimo = 101, pc_fim_conferencia = 0, pc_inicio_copia = 101;
    int r, fase_ant = -1, viu[5] = {0, 0, 0, 0, 0};
    double cru_ant = -1.0;
    sOrigem = (conv_u8 *)calloc(ORIGEM, 1);
    memset(selo, 0, sizeof(selo));
    memset(&io, 0, sizeof(io));
    io.tamanho = tamanho; io.ler = ler; io.antecipar = antecipar; io.esperar_leitura = esperar; io.enviar = enviar;
    io.esperar_gravacao = esperar; io.hash_saida = hash_saida; io.alocar = alocar; io.liberar = liberar;
    io.relogio = relogio; io.espaco = sim; io.iniciar = sim; io.dimensionar = dimensionar; io.aviso_hibrido = aviso;
    io.reabrir = sim; io.conferir_indices = indices; io.publicar = sim; io.descartar = nada; io.progresso = progresso;
    r = IsoConv_ExecutarHibrido(&io, erro, sizeof(erro));
    if (r != IC_OK)
        FALHA("a instalação híbrida sintética falhou (%d): %s", r, erro);
    if (!sNLog)
        FALHA("nenhum progresso informado");
    for (i = 0; i < sNLog; i++) {
        double cru = sLog[i].n ? (double)sLog[i].p / sLog[i].n : 0.0;
        if (sLog[i].fase < fase_ant)
            FALHA("a fase voltou (%d depois de %d) na chamada %u", sLog[i].fase, fase_ant, i);
        if (cru < cru_ant)
            FALHA("a porcentagem crua do núcleo voltou na chamada %u (%.3f depois de %.3f)", i, cru, cru_ant);
        if (sLog[i].pc > 100 || (ultimo != 101 && sLog[i].pc < ultimo))
            FALHA("a porcentagem da tela voltou ou passou de 100 na chamada %u", i);
        if (sLog[i].fase == IC_IDENTIFICAR) {
            if (sLog[i].pc != ultimo && sLog[i].pc != 0)
                distintos_conferencia++;
            pc_fim_conferencia = sLog[i].pc;
        } else if (pc_inicio_copia == 101) {
            pc_inicio_copia = sLog[i].pc;
        }
        fase_ant = sLog[i].fase;
        viu[sLog[i].fase] = 1;
        cru_ant = cru;
        ultimo = sLog[i].pc;
    }
    printf("progresso: %u chamadas, conferência com %u valores acima de 0 e fim em %u%%, a cópia começa em %u%%, fim %u%%\n",
           sNLog, distintos_conferencia, pc_fim_conferencia, pc_inicio_copia, ultimo);
    if (distintos_conferencia < 4)
        FALHA("a porcentagem não andou durante a conferência da origem (só %u valores acima de 0)", distintos_conferencia);
    if (pc_fim_conferencia < 30 || pc_fim_conferencia > 34)
        FALHA("a conferência não fecha em um terço da barra (fechou em %u)", pc_fim_conferencia);
    if (pc_inicio_copia < pc_fim_conferencia || pc_inicio_copia > 40)
        FALHA("a cópia não começa onde a conferência termina (%u depois de %u)", pc_inicio_copia, pc_fim_conferencia);
    if (!viu[IC_IDENTIFICAR] || !viu[IC_CONVERTER] || !viu[IC_VERIFICAR] || !viu[IC_PUBLICAR])
        FALHA("faltou alguma fase na tela (conferir, converter, verificar e publicar)");
    if (ultimo != 100)
        FALHA("a barra não chegou a 100 (%u)", ultimo);
    puts("teste_progresso_hibrido: tudo certo");
    return 0;
}
