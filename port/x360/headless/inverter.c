/*
 * F1, build PowerPC: inverte a ordem dos bytes dos dados do disco conforme o mapa do rastreio
 * (port/x360/tools/rastreio.py mapa), na hora em que o jogo lê o arquivo e depois de cada descompressão.
 *
 * BT3_MAPA=<arquivo>: linhas "arquivo  deslocamento  largura  repetições". Arquivo virtual de
 * descompressão: "<arquivo>@0x<deslocamento>#bpe", o mesmo nome que o rastreio dá.
 *
 * Para a F1 é o jeito mais curto de saber se o mapa basta; no 360 a mesma informação vira conversão de
 * dados (no instalador ou na carga), com formatos de verdade em vez de posições soltas.
 *
 * BT3_CONVERTIDOS=<lista>: arquivos que já vêm convertidos por formato (port/x360/conv, conv_tool --saida);
 * neles o mapa não se aplica. Assim os conversores entram um formato por vez, e o mapa cobre o resto.
 *
 * Com a lista, um arquivo que tem conversor (Conv_FormatoDe) mas não está nela nem no mapa chegaria cru, little-endian,
 * e o jogo cairia mais adiante num lugar sem relação (a tela de carregamento 00960, fora da lista tirada do rastreio,
 * derrubou o Bpe_Decode milhares de quadros depois do ponto comparado). No 360 isso não acontece (iso360.c converte
 * todo arquivo que tem conversor ao abrir); aqui a leitura para na hora, com o nome do arquivo.
 */
#include <stdint.h>
#include "../src/hibrido_carga.h"
#include "../conv/hibrido.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *Conv_FormatoDe(const char *nome); /* port/x360/conv/conv.c */

typedef struct Trecho { uint32_t ofs, n; uint8_t w; } Trecho;
typedef struct Mapa { char *nome; Trecho *t; uint32_t n, cap; } Mapa;

static Mapa *sMapas;
static uint32_t sN, sCap;
static int sLido;
static char **sConv;
static uint32_t sConvN;

static int convertido(const char *nome) {
    uint32_t i;
    for (i = 0; i < sConvN; i++) {
        if (strcmp(sConv[i], nome) == 0) {
            return 1;
        }
    }
    return 0;
}

static Mapa *achar(const char *nome, int criar) {
    uint32_t i;
    for (i = 0; i < sN; i++) {
        if (strcmp(sMapas[i].nome, nome) == 0) {
            return &sMapas[i];
        }
    }
    if (!criar) {
        return NULL;
    }
    if (sN == sCap) {
        sCap = sCap ? sCap * 2 : 256;
        sMapas = realloc(sMapas, sCap * sizeof(Mapa));
    }
    memset(&sMapas[sN], 0, sizeof(Mapa));
    sMapas[sN].nome = strdup(nome);
    return &sMapas[sN++];
}

static void carregar(void) {
    const char *caminho = getenv("BT3_MAPA");
    char nome[512];
    unsigned long ofs, w, n;
    FILE *fp;
    uint32_t trechos = 0;

    sLido = 1;
    if (getenv("BT3_CONVERTIDOS") != NULL && (fp = fopen(getenv("BT3_CONVERTIDOS"), "r")) != NULL) {
        while (fscanf(fp, "%511s", nome) == 1) {
            sConv = realloc(sConv, (sConvN + 1) * sizeof(char *));
            sConv[sConvN++] = strdup(nome);
        }
        fclose(fp);
        fprintf(stderr, "inverter: %u arquivos convertidos por formato (sem mapa)\n", sConvN);
    }
    if (caminho == NULL || (fp = fopen(caminho, "r")) == NULL) {
        fprintf(stderr, "inverter: sem mapa (BT3_MAPA)\n");
        return;
    }
    while (fscanf(fp, "%511[^\t]\t%lu\t%lu\t%lu\n", nome, &ofs, &w, &n) == 4) {
        Mapa *m = achar(nome, 1);
        if (m->n == m->cap) {
            m->cap = m->cap ? m->cap * 2 : 64;
            m->t = realloc(m->t, m->cap * sizeof(Trecho));
        }
        m->t[m->n].ofs = (uint32_t)ofs;
        m->t[m->n].n = (uint32_t)n;
        m->t[m->n].w = (uint8_t)w;
        m->n++;
        trechos++;
    }
    fclose(fp);
    fprintf(stderr, "inverter: %u trechos de %u arquivos\n", trechos, sN);
}

static void trocar(uint8_t *p, int w) {
    int i;
    for (i = 0; i < w / 2; i++) {
        uint8_t t = p[i];
        p[i] = p[w - 1 - i];
        p[w - 1 - i] = t;
    }
}

/* Inverte, dentro de buf (que contém os bytes [ofs, ofs+size) do arquivo), cada número inteiro ali. */
static void aplicar(const char *nome, uint32_t ofs, uint8_t *buf, uint32_t size) {
    Mapa *m;
    uint32_t i, k;
    if (!sLido) {
        carregar();
    }
    m = achar(nome, 0);
    if (m == NULL || convertido(nome)) {
        return;
    }
    for (i = 0; i < m->n; i++) {
        const Trecho *t = &m->t[i];
        for (k = 0; k < t->n; k++) {
            uint32_t a = t->ofs + k * t->w;
            if (a >= ofs && a + t->w <= ofs + size) {
                trocar(buf + (a - ofs), t->w);
            }
        }
    }
}

/* De onde veio cada leitura recente (para achar a origem do que se descomprime). */
#define LEITURAS 64
static struct { uint8_t *buf; uint32_t size, ofs; char nome[128]; } sLeit[LEITURAS];
static int sLeitPos;

extern size_t __real_Port_FileReadAt(const char *rel, long offset, void *buf, size_t bytes);
size_t __wrap_Port_FileReadAt(const char *rel, long offset, void *buf, size_t bytes) {
    static int leu = -1;
    size_t got;
    /* BT3_LEU=1 (roteiros.sh, a PPC sem mapa): uma linha "LEU arquivo" por leitura, na saída padrão e na ordem, a
       mesma do dprintf do gdb em Port_FileReadAt na x86, para comparar a sequência de arquivos lidos */
    if (leu < 0) {
        leu = getenv("BT3_LEU") != NULL && strcmp(getenv("BT3_LEU"), "1") == 0;
    }
    if (leu) {
        printf("LEU %s\n", rel);
        fflush(stdout);
    }
    got = __real_Port_FileReadAt(rel, offset, buf, bytes);
    if (!sLido) {
        carregar();
    }
    if (getenv("BT3_INVERTER_LOG") != NULL) {
        fprintf(stderr, "inverter: leu %s +0x%lX -> %p (%u bytes)%s\n", rel, offset, buf, (unsigned)got,
                achar(rel, 0) == NULL ? " SEM MAPA" : "");
    }
    if (got > 0 && getenv("BT3_HIBRIDO_LISTA") != NULL) {
        extern int Port_HbTesteCarga(const char *,long,void *,unsigned);
        if(Port_HbTesteCarga(rel,offset,buf,(unsigned)got))return got;
    }
    if (got > 0 && sConvN > 0 && !convertido(rel) && achar(rel, 0) == NULL && Conv_FormatoDe(rel) != NULL) {
        fprintf(stderr, "inverter: %s tem conversor (%s) e não está em BT3_CONVERTIDOS nem no mapa: chegaria cru\n", rel,
                Conv_FormatoDe(rel));
        abort();
    }
    if (got > 0) {
        aplicar(rel, (uint32_t)offset, buf, (uint32_t)got);
        sLeit[sLeitPos].buf = buf;
        sLeit[sLeitPos].size = (uint32_t)got;
        sLeit[sLeitPos].ofs = (uint32_t)offset;
        snprintf(sLeit[sLeitPos].nome, sizeof(sLeit[0].nome), "%s", rel);
        sLeitPos = (sLeitPos + 1) % LEITURAS;
    }
    return got;
}

const char *Conv_FormatoSecao(const char *nome, int secao); /* port/x360/conv/conv.c */

/* BT3_GUARDA=anota (F4, etapa 4: os roteiros de controle na PPC com o mapa, port/x360/tools/roteiros.sh): o conteúdo
   descomprimido de um arquivo convertido por formato que nenhum gancho vai converter (a seção dele não tem formato na
   tabela única, Conv_FormatoSecao; é a mesma escolha do conv_tool) recebe o mapa aqui, na saída da descompressão.
   Sem isso o jogo leria a tabela dele crua antes de qualquer conferência: o MPACK_AT do MainMenu_Init calcula o
   ponteiro que passa ao Res_RelocateOffsets, e a guarda, que só anota, acusa lá dentro, tarde demais. */
static int sem_gancho(const char *arq, const uint8_t *buf, uint32_t bufOfs, uint32_t ofs) {
    static int anota = -1;
    int secao = -2;
    if (anota < 0) {
        anota = getenv("BT3_GUARDA") != NULL && strcmp(getenv("BT3_GUARDA"), "anota") == 0;
    }
    if (!anota) {
        return 0;
    }
    if (ofs == 0) {
        secao = 0;
    } else if (bufOfs == 0) { /* um menu_pacote lido inteiro: a tabela já está convertida (números nativos) */
        uint32_t n = ((const uint32_t *)buf)[0], k;
        for (k = 1; k <= n && k < 256; k++) {
            if (((const uint32_t *)buf)[k] == ofs) {
                secao = (int)k;
            }
        }
    }
    return Conv_FormatoSecao(arq, secao) == NULL;
}

extern void *__real_Bpe_Decode(void *src, void *dst, int32_t *rawSize);
void *__wrap_Bpe_Decode(void *src, void *dst, int32_t *rawSize) {
    void *out;
    int32_t tam;
    int k;
    if(getenv("BT3_HIBRIDO_LISTA") != NULL)return __real_Bpe_Decode(src,dst,rawSize);
    if (rawSize == NULL) {
        rawSize = &tam; /* quem chama nem sempre pede o tamanho; aqui ele é preciso */
    }
    if (getenv("BT3_INVERTER_LOG") != NULL) {
        fprintf(stderr, "inverter: bpe de %p: %08X %08X\n", src, ((uint32_t *)src)[0], ((uint32_t *)src)[1]);
    }
    out = __real_Bpe_Decode(src, dst, rawSize);
    if (out == NULL || *rawSize <= 0) {
        return out;
    }
    for (k = 1; k <= LEITURAS; k++) {
        int i = (sLeitPos - k + LEITURAS) % LEITURAS;
        uint8_t *s = src;
        if (sLeit[i].buf != NULL && s >= sLeit[i].buf && s < sLeit[i].buf + sLeit[i].size) {
            char nome[256];
            snprintf(nome, sizeof(nome), "%s@0x%X#bpe", sLeit[i].nome, (unsigned)(sLeit[i].ofs + (uint32_t)(s - sLeit[i].buf)));
            /* de um arquivo convertido por formato, quem converte o descomprimido é o jogo (Port_ConvertAnim) */
            if (!convertido(sLeit[i].nome) ||
                sem_gancho(sLeit[i].nome, sLeit[i].buf, sLeit[i].ofs, sLeit[i].ofs + (uint32_t)(s - sLeit[i].buf))) {
                aplicar(nome, 0, out, (uint32_t)*rawSize);
            }
            if (getenv("BT3_INVERTER_LOG") != NULL) {
                fprintf(stderr, "inverter: bpe %s -> %p (%d bytes)\n", nome, out, (int)*rawSize);
            }
            return out;
        }
    }
    fprintf(stderr, "inverter: descompressão de origem desconhecida (%p)\n", src);
    return out;
}
