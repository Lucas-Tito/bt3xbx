/*
 * (BT3_COPIA_ANTES) O teste no host da cópia dos REF pequenos antes da primeira espera do Gfx_EndFrame
 * (port/x360/include/copia_antes.h e o gs_core.c, incluído aqui como está), contra a cópia na entrega (a chave em 0).
 *
 *   teste_copia_antes            o sorteio; sai com 0 só se tudo passou
 *
 * A gravação é falsa e o teste a move à mão, na ordem que mais aperta: a lista F-1 só acaba de ser gravada depois da
 * cópia antes da lista F (o jogo mais rápido que a gravação, o caso dos quadros lentos). O canal da GIF (o clear do
 * quadro) é atendido por uma thread que só faz isso. Cada quadro:
 *   1. a lógica reescreve as origens "voláteis" (como o pacote do CLUT, refeito com a lista anterior em gravação);
 *   2. a lista F é montada no buffer da vez como o dma.c monta: CNT, REF pequenos de origens voláteis, REF grandes, NEXT
 *      e CALL para cadeias de fora (com REF pequenos que não se copiam), o buffer com o lixo de listas velhas além do fim;
 *   3. o Gfx_EndFrame: Port_GsCopiaAntes, a gravação acaba a lista F-1, Port_GsEspera, o clear pelo canal da GIF,
 *      Port_GsEspera; e o Dma_Flush (o fecho e o Port_GsVif1Chain).
 * Alguns quadros fogem do padrão, como no jogo: um acréscimo à lista depois do Gfx_EndFrame (o port_language), uma espera
 * a mais e uma origem reescrita (o filme), uma transferência a mais pelo canal da GIF e uma origem reescrita, o
 * Dma_ResetBuffers com a lista refeita, dois Gfx_EndFrame seguidos, outra cadeia mandada antes do Dma_Flush.
 * O que se confere:
 *   - na soltura (o render_post), o que a gravação leria pelas etiquetas é a origem de agora (a semântica da cópia na
 *     entrega);
 *   - quando a gravação acaba a lista, as etiquetas e os dados que ela leria são os mesmos da soltura (nada mudou com a
 *     lista em gravação: nem a área da cópia, nem a lista);
 *   - a sequência do que a gravação leu, quadro a quadro, igual nas rodadas: A sem a chave, B com ela, C com a
 *     conferência (0 divergências), D com a conferência e o erro de propósito (divergências contadas, a imagem igual);
 *   - na B, toda lista do padrão vai com a cópia antes e cada fuga do padrão é recusada pelo seu motivo.
 * Montado pelo port/x360/tools/teste_copia_antes.sh, com os mutantes que têm de falhar.
 */
#include "gs_core.c"

#include <signal.h>

int gsSkipFrame, gPortResim, gGsMainFbp;
volatile uint32_t gPortDataStripped;
unsigned long long gPortSleptNs;
unsigned gGpuNewTex, gGpuNewTexPixels, gGpuNewPipes;
uint64_t gGpuTexNs, gGpuPipeNs, gGpuEndNs;
void GsVu1_StateKeep(int restore) { (void)restore; }

#define BUF_BYTES 0x100000u
static uint64_t sBufs64[2][BUF_BYTES / 8];
uint32_t gDmaBuf[2];
int32_t gDmaBufIdx;
uint32_t *gDmaCur;

#define QUADROS 400
#define N_VOL 48                                       /* origens voláteis (pequenas, reescritas pela lógica) */
static uint64_t sVol64[N_VOL][128 * 2];                 /* até 128 quadwords cada */
static uint32_t sVolQwc[N_VOL];
static uint64_t sGrande64[4][300 * 2];                  /* REF grandes (mais de 128 quadwords: não se copiam) */
static uint64_t sFora64[2][4][256 * 2]; /* cadeias de fora dos buffers (NEXT e CALL), uma por buffer: a do buffer em gravação não muda */
static uint64_t sForaDados64[4][32 * 2];                /* os dados dos REF de dentro delas */
static uint64_t sOutra64[64 * 2];                       /* outra cadeia, mandada sozinha */
static uint32_t sModelo[2][BUF_BYTES / 16];             /* a origem de cada REF montado no buffer, pela posição */
static uint32_t sSemente;
static int sFalhas;
static uint64_t sSeqA[QUADROS * 2];
static uint32_t sSeqN;

/* a lista em gravação (a soltura e o que a gravação leria) */
static uint32_t sGravTadr;
static int sGravTem;
static uint64_t sGravDados, sGravEtiq;
static volatile int sFalsaFim;

static uint32_t sorteia(void) {
    sSemente = sSemente * 1103515245u + 12345u;
    return sSemente >> 8;
}

static void queda(int s) {
    (void)s;
    printf("FALHA: queda (SIGSEGV)\n");
    fflush(stdout);
    _exit(1);
}

static void falha(const char *o_que, uint32_t q) {
    if (sFalhas < 12) {
        printf("FALHA: %s (quadro %u)\n", o_que, (unsigned)q);
    }
    sFalhas++;
}

static uint64_t mistura(uint64_t h, uint32_t v) {
    return (h ^ v) * 1099511628211ull;
}

static uint32_t sQuadro;

/* o passeio da gravação: os dados de cada etiqueta (pelo tag[1] de agora, ou, com origem 1, pela origem montada) */
static void passeio(uint32_t tadr, int origem, uint64_t *dados, uint64_t *etiq) {
    uint32_t stack[2], sp = 0, g;
    uint64_t hd = 1469598103934665603ull, he = 1469598103934665603ull;
    for (g = 0; g < 100000; g++) {
        const uint32_t *tag = (const uint32_t *)(uintptr_t)tadr, *d;
        uint32_t qwc = tag[0] & 0xFFFF, id = (tag[0] >> 28) & 7, addr = tag[1], i;
        int fim = 0, b;
        he = mistura(mistura(mistura(mistura(he, tadr), tag[0]), tag[1]), tag[2]);
        hd = mistura(mistura(hd, tag[0]), tag[2]);
        switch (id) {
        case 3: case 4: case 0:
            if (origem) {
                for (b = 0; b < 2; b++) {
                    if (tadr >= gDmaBuf[b] && tadr < gDmaBuf[b] + BUF_BYTES) {
                        addr = sModelo[b][(tadr - gDmaBuf[b]) >> 4];
                    }
                }
            }
            d = (const uint32_t *)(uintptr_t)addr;
            if (id == 0) { fim = 1; } else { tadr += 16; }
            break;
        case 1: d = tag + 4; tadr += 16 + qwc * 16; break;
        case 2: d = tag + 4; tadr = addr; break;
        case 5: d = tag + 4; if (sp < 2) { stack[sp++] = tadr + 16 + qwc * 16; } tadr = addr; break;
        case 6: d = tag + 4; if (sp > 0) { tadr = stack[--sp]; } else { fim = 1; } break;
        default: d = tag + 4; fim = 1; break;
        }
        for (i = 0; i < qwc * 4; i++) {
            hd = mistura(hd, d[i]);
        }
        if (fim) {
            break;
        }
    }
    *dados = hd;
    *etiq = he;
}

/* (gs_core.c, render_post, sob o sLock) a soltura */
static void ca_teste_soltura(int job, uint32_t tadr) {
    uint64_t dOrig, e;
    if (job != 2) {
        return;
    }
    passeio(tadr, 0, &sGravDados, &sGravEtiq);
    passeio(tadr, 1, &dOrig, &e);
    if (dOrig != sGravDados) {
        falha("na soltura a grava\303\247\303\243o leria outra coisa que a origem de agora (c\303\263pia velha ou errada)", sQuadro);
    }
    sGravTadr = tadr;
    sGravTem = 1;
    sSeqA[sSeqN++ % (QUADROS * 2)] ^= sGravDados; /* (comparada entre as rodadas) */
}

/* a gravação acaba a lista que tem */
static void grava_fim(void) {
    uint64_t d, e;
    pthread_mutex_lock(&sLock);
    if (sGravTem) {
        if (sJob != 2) {
            falha("a lista n\303\243o estava em grava\303\247\303\243o", sQuadro);
        }
        passeio(sGravTadr, 0, &d, &e);
        if (e != sGravEtiq) {
            falha("a lista mudou depois da soltura (as etiquetas)", sQuadro);
        }
        if (d != sGravDados) {
            falha("o que a lista cita mudou com ela em grava\303\247\303\243o (a \303\241rea da c\303\263pia ou a origem)", sQuadro);
        }
        sGravTem = 0;
        sJob = 0;
        pthread_cond_broadcast(&sDone);
    }
    pthread_mutex_unlock(&sLock);
}

/* a thread que atende o canal da GIF (o clear): o trabalho 4 acaba na hora */
static void *falsa_gravacao(void *a) {
    (void)a;
    pthread_mutex_lock(&sLock);
    for (;;) {
        while (sJob != 4 && !sFalsaFim) {
            pthread_cond_wait(&sWake, &sLock);
        }
        if (sFalsaFim) {
            break;
        }
        sJob = 0;
        pthread_cond_broadcast(&sDone);
    }
    pthread_mutex_unlock(&sLock);
    return NULL;
}

/* ---- a montagem da lista, como o dma.c ---- */
static uint32_t *poe(uint32_t w0, uint32_t w1) {
    uint32_t *t = gDmaCur;
    t[0] = w0;
    t[1] = w1;
    t[2] = 0;
    t[3] = 0;
    gDmaCur += 4;
    return t;
}
static void poe_ref(const void *src, uint32_t qwc) {
    uint32_t *t = poe(0x30000000u | qwc, (uint32_t)(uintptr_t)src);
    sModelo[gDmaBufIdx][((uint32_t)(uintptr_t)t - gDmaBuf[gDmaBufIdx]) >> 4] = (uint32_t)(uintptr_t)src;
}
static void poe_cnt(uint32_t qwc) {
    uint32_t i;
    poe(0x10000000u | qwc, 0);
    for (i = 0; i < qwc * 4; i++) {
        gDmaCur[i] = sorteia();
    }
    gDmaCur += qwc * 4;
}
static void poe_vol(void) {
    uint32_t k = sorteia() % N_VOL;
    poe_ref(sVol64[k], sVolQwc[k]);
}

/* uma cadeia de fora: REF pequenos (a etiqueta fora dos buffers: não se copiam) e a volta (NEXT corrigido, ou RET) */
static uint32_t *fora_monta(int k, int call) {
    uint32_t *t = (uint32_t *)sFora64[gDmaBufIdx][k], j, n = 1 + sorteia() % 3;
    for (j = 0; j < n; j++) {
        t[0] = 0x30000000u | 2;
        t[1] = (uint32_t)(uintptr_t)&sForaDados64[k][j * 4];
        t[2] = t[3] = 0;
        t += 4;
    }
    t[0] = (call ? 0x60000000u : 0x20000000u);
    t[1] = 0;
    t[2] = t[3] = 0;
    return t; /* a etiqueta da volta */
}
static void poe_fora(void) {
    int k = sorteia() % 4, call = sorteia() & 1;
    uint32_t *volta = fora_monta(k, call);
    if (call) {
        poe(0x50000000u, (uint32_t)(uintptr_t)sFora64[gDmaBufIdx][k]);
    } else {
        poe(0x20000000u, (uint32_t)(uintptr_t)sFora64[gDmaBufIdx][k]); /* Dma_AddNext: a volta aponta para o que vem depois */
        volta[1] = (uint32_t)(uintptr_t)gDmaCur;
    }
}

/* o fim de lista em que o passeio visita um REF pequeno duas vezes: um CALL cuja cadeia volta por NEXT (o endereço fica na
   pilha) e uma cadeia que acaba em RET (volta por ele); a segunda visita copia da própria cópia. Acaba a lista. */
static uint64_t sVolta64[2][2][4 * 2];
static void poe_volta(uint32_t k) {
    uint32_t *j = (uint32_t *)sVolta64[gDmaBufIdx][0], *r = (uint32_t *)sVolta64[gDmaBufIdx][1];
    poe(0x50000000u, (uint32_t)(uintptr_t)j);
    j[0] = 0x30000000u | 2;
    j[1] = (uint32_t)(uintptr_t)&sForaDados64[1][0];
    j[2] = j[3] = 0;
    j[4] = 0x20000000u;
    j[5] = (uint32_t)(uintptr_t)gDmaCur; /* (a volta da cadeia do CALL, por NEXT: a pilha guarda este mesmo lugar) */
    j[6] = j[7] = 0;
    poe_ref(sVol64[k], sVolQwc[k]);
    poe(0x20000000u, (uint32_t)(uintptr_t)r);
    r[0] = 0x30000000u | 1;
    r[1] = (uint32_t)(uintptr_t)&sForaDados64[2][0];
    r[2] = r[3] = 0;
    r[4] = 0x60000000u;
    r[5] = r[6] = r[7] = 0;
}

static void monta(uint32_t itens) {
    uint32_t i;
    for (i = 0; i < itens; i++) {
        uint32_t r = sorteia() % 10;
        if (r < 4) {
            poe_vol();
        } else if (r < 6) {
            poe_cnt(1 + sorteia() % 6);
        } else if (r < 7) {
            poe_ref(sGrande64[sorteia() % 4], 129 + sorteia() % 160);
        } else if (r < 8) {
            poe_fora();
        } else {
            poe_vol();
        }
    }
    if (sorteia() % 4 == 0) {
        poe_fora(); /* (às vezes a volta de um NEXT cai exatamente no fim da lista) */
    }
}

static void logica(void) {
    uint32_t k, i;
    for (k = 0; k < N_VOL; k++) {
        if (sorteia() % 3 != 0) {
            uint32_t *p = (uint32_t *)sVol64[k];
            for (i = 0; i < sVolQwc[k] * 4; i++) {
                p[i] = sorteia() ^ (sQuadro << 8);
            }
        }
    }
}

static void reescreve_vol(uint32_t k) {
    uint32_t *p = (uint32_t *)sVol64[k], i;
    for (i = 0; i < sVolQwc[k] * 4; i++) {
        p[i] ^= 0x5A5A0000u + i;
    }
}

static void dma_flush(void) {
    uint32_t *p = gDmaCur;
    p[0] = 0x10000000u | 2;
    p[1] = 0;
    p[2] = p[3] = 0;
    p[4] = 0x11; p[5] = 0x22; p[6] = 0x33; p[7] = 0x44;
    p[8] = 0x55; p[9] = 0x66; p[10] = 0x77; p[11] = 0x88;
    p[12] = 0x70000000u;
    p[13] = p[14] = p[15] = 0;
    Port_GsVif1Chain(gDmaBuf[gDmaBufIdx], 0);
    gDmaBufIdx ^= 1;
    gDmaCur = (uint32_t *)(uintptr_t)gDmaBuf[gDmaBufIdx];
}

static uint64_t sClear64[4];
static void gif(void) {
    Port_GsGifChannel((uint32_t)(uintptr_t)sClear64, 1, 0);
}

/* o Gfx_EndFrame, com a gravação acabando a lista anterior depois da cópia antes */
static void end_frame(void) {
    Port_GsCopiaAntes();
    grava_fim();
    Port_GsEspera();
    gif();
    Port_GsEspera();
}

enum { P_NORMAL, P_ACRESCIMO, P_ESPERA, P_GIF, P_ZERA, P_DUAS, P_OUTRA, P_N };
static uint32_t sPadrao[P_N];

static void quadro(void) {
    uint32_t p = sorteia() % 20;
    int padrao = p < 12 ? P_NORMAL : (int)(p - 12) % (P_N - 1) + 1;
    if (p >= 12 + P_N - 1) {
        padrao = P_NORMAL;
    }
    if (sQuadro < 3) {
        padrao = P_NORMAL;
    }
    sPadrao[padrao]++;
    logica();
    monta(20 + sorteia() % 60);
    switch (padrao) {
    case P_NORMAL:
        end_frame();
        break;
    case P_ACRESCIMO: /* algo acrescentado depois do Gfx_EndFrame: uma origem que a lógica do quadro seguinte reescreve */
        end_frame();
        poe_vol();
        break;
    case P_ESPERA: { /* o filme: uma espera a mais e uma origem citada reescrita depois dela */
        uint32_t kv = sorteia() % N_VOL;
        if (sorteia() & 1) {
            poe_volta(kv); /* (e às vezes a origem é a de um REF visitado duas vezes) */
        }
        end_frame();
        Port_GsEspera();
        reescreve_vol(kv);
        reescreve_vol(sorteia() % N_VOL);
        reescreve_vol(sorteia() % N_VOL);
        break;
    }
    case P_GIF: /* uma transferência a mais pelo canal da GIF e uma origem reescrita */
        end_frame();
        gif();
        reescreve_vol(sorteia() % N_VOL);
        reescreve_vol(sorteia() % N_VOL);
        break;
    case P_ZERA: { /* o Dma_ResetBuffers com a lista refeita do zero */
        end_frame();
        Port_GsEspera();
        Port_GsCopiaDescarta();
        ((uint32_t *)(uintptr_t)gDmaBuf[0])[0] = 0x70000000u;
        ((uint32_t *)(uintptr_t)gDmaBuf[1])[0] = 0x70000000u;
        gDmaCur = (uint32_t *)(uintptr_t)gDmaBuf[gDmaBufIdx];
        monta(20 + sorteia() % 60);
        break;
    }
    case P_DUAS: /* dois Gfx_EndFrame sem Dma_Flush no meio, com uma origem reescrita entre eles */
        end_frame();
        reescreve_vol(sorteia() % N_VOL);
        Port_GsCopiaAntes();
        Port_GsEspera();
        gif();
        Port_GsEspera();
        break;
    case P_OUTRA: { /* outra cadeia mandada pelo VIF1 antes do Dma_Flush */
        uint32_t *t = (uint32_t *)sOutra64;
        end_frame();
        t[0] = 0x30000000u | 2;
        t[1] = (uint32_t)(uintptr_t)&sForaDados64[0][0];
        t[2] = t[3] = 0;
        t[4] = 0x70000000u;
        t[5] = t[6] = t[7] = 0;
        Port_GsVif1Chain((uint32_t)(uintptr_t)sOutra64, 0);
        grava_fim();
        break;
    }
    }
    dma_flush();
    sQuadro++;
}

static void rodada(const char *nome, int liga, int confere, int estraga, uint32_t semente) {
    CopiaAntes c;
    uint32_t k, i;
    printf("== rodada %s\n", nome);
    /* o estado de quem o teste inclui, do zero (as áreas e a tabela ficam) */
    c = sCa;
    memset(&sCa, 0, sizeof(sCa));
    sCa.area[1] = c.area[1];
    sCa.e = c.e;
    sCa.conf = c.conf;
    copia_antes_inicia(liga, confere, estraga);
    if (sCa.liga != liga) {
        falha("a chave n\303\243o ligou", 0);
    }
    memset(sBufs64, 0xA7, sizeof(sBufs64));
    memset(sModelo, 0, sizeof(sModelo));
    memset(sCopia64, 0, sizeof(sCopia64));
    memset(sCaTesteArea, 0, sizeof(sCaTesteArea));
    gDmaBufIdx = 0;
    gDmaCur = (uint32_t *)(uintptr_t)gDmaBuf[0];
    sSemente = semente;
    for (k = 0; k < N_VOL; k++) {
        sVolQwc[k] = 1 + sorteia() % 128;
        for (i = 0; i < sVolQwc[k] * 4; i++) {
            ((uint32_t *)sVol64[k])[i] = sorteia();
        }
    }
    for (k = 0; k < sizeof(sGrande64) / 4; k++) {
        ((uint32_t *)sGrande64)[k] = sorteia();
    }
    for (k = 0; k < sizeof(sForaDados64) / 4; k++) {
        ((uint32_t *)sForaDados64)[k] = sorteia();
    }
    sQuadro = 0;
    sSeqN = 0;
    memset(sPadrao, 0, sizeof(sPadrao));
    for (k = 0; k < QUADROS; k++) {
        quadro();
    }
    grava_fim();
}

int main(void) {
    pthread_t th;
    uint64_t seqA[QUADROS * 2];
    uint32_t nA, k;
    static const char *motivo[CA_D_N] = {"outra lista", "fim mudado", "esperas", "canal da GIF", "lista zerada", "refeita",
                                         "passeio al\303\251m do fim"};

    signal(SIGSEGV, queda); /* (um mutante que anda pelo lixo cai: é acusado como falha) */
    if ((uintptr_t)sBufs64 > 0xFFF00000u || (uintptr_t)sCopia64 > 0xFFF00000u || (uintptr_t)sCaTesteArea > 0xFFF00000u) {
        printf("FALHA: a mem\303\263ria est\303\241tica acima dos 32 bits (compile com -no-pie)\n");
        return 1;
    }
    gDmaBuf[0] = (uint32_t)(uintptr_t)sBufs64[0];
    gDmaBuf[1] = (uint32_t)(uintptr_t)sBufs64[1];
    setenv("BT3_GS", "1", 1); /* (o gs_on liga sem janela; a thread e a GPU o teste liga à mão) */
    if (!gs_on()) {
        printf("FALHA: o gs_on n\303\243o ligou\n");
        return 1;
    }
    sThreaded = 1;
    sGpu = 1;
    pthread_create(&th, NULL, falsa_gravacao, NULL);

    rodada("A (sem a chave: a c\303\263pia na entrega)", 0, 0, 0, 12345);
    memcpy(seqA, sSeqA, sizeof(seqA));
    nA = sSeqN;
    printf("   quadros por padr\303\243o: normal %u, acr\303\251scimo %u, espera %u, canal da GIF %u, zerada %u, duas %u, outra %u\n",
           sPadrao[P_NORMAL], sPadrao[P_ACRESCIMO], sPadrao[P_ESPERA], sPadrao[P_GIF], sPadrao[P_ZERA], sPadrao[P_DUAS],
           sPadrao[P_OUTRA]);

    memset(sSeqA, 0, sizeof(sSeqA));
    rodada("B (com a chave)", 1, 0, 0, 12345);
    if (sSeqN != nA || memcmp(seqA, sSeqA, sizeof(seqA)) != 0) {
        falha("B: o que a grava\303\247\303\243o leu difere da rodada sem a chave", sQuadro);
    }
    printf("   c\303\263pias antes %u, listas com elas %u, sem c\303\263pia antes %u; recusadas:", sCa.antecipadas, sCa.usadas,
           sCa.semAntes);
    for (k = 0; k < CA_D_N; k++) {
        printf(" %s %u%s", motivo[k], sCa.desc[k], k + 1 < CA_D_N ? "," : "\n");
    }
    printf("   etiquetas desfeitas %u (%u n\303\243o apontavam para a c\303\263pia), %.0f KB copiados antes\n", sCa.restauradas,
           sCa.naoRestauradas, (double)sCa.bytes / 1024.0);
    if (sCa.usadas != sPadrao[P_NORMAL] + sPadrao[P_DUAS]) { /* (os dois Gfx_EndFrame: a segunda cópia vale) */
        falha("B: nem toda lista do padr\303\243o foi com a c\303\263pia antes (ou foi uma fora do padr\303\243o)", sQuadro);
    }
    if (sCa.desc[CA_D_CURSOR] != sPadrao[P_ACRESCIMO] || sCa.desc[CA_D_ESPERAS] != sPadrao[P_ESPERA] ||
        sCa.desc[CA_D_GIF] != sPadrao[P_GIF] || sCa.desc[CA_D_ZERADA] != sPadrao[P_ZERA] ||
        sCa.desc[CA_D_REFEITA] != sPadrao[P_DUAS] || sCa.desc[CA_D_LISTA] != sPadrao[P_OUTRA] || sCa.desc[CA_D_RUIM] != 0) {
        falha("B: as recusas n\303\243o batem com as fugas do padr\303\243o", sQuadro);
    }
    if (sPadrao[P_ACRESCIMO] == 0 || sPadrao[P_ESPERA] == 0 || sPadrao[P_GIF] == 0 || sPadrao[P_ZERA] == 0 ||
        sPadrao[P_DUAS] == 0 || sPadrao[P_OUTRA] == 0) {
        falha("o sorteio n\303\243o passou por todas as fugas do padr\303\243o", sQuadro);
    }

    memset(sSeqA, 0, sizeof(sSeqA));
    rodada("C (com a confer\303\252ncia)", 1, 1, 0, 12345);
    if (sSeqN != nA || memcmp(seqA, sSeqA, sizeof(seqA)) != 0) {
        falha("C: o que a grava\303\247\303\243o leu difere da rodada sem a chave", sQuadro);
    }
    printf("   conferidas %u, com diferen\303\247a %u (%llu bytes), estrutura diferente %u\n", sCa.conferidas, sCa.divergentes,
           (unsigned long long)sCa.bytesDiferentes, sCa.estruturais);
    if (sCa.conferidas != sCa.usadas || sCa.conferidas == 0 || sCa.divergentes != 0 || sCa.estruturais != 0) {
        falha("C: a confer\303\252ncia n\303\243o conferiu toda lista com a c\303\263pia antes, ou achou diferen\303\247a", sQuadro);
    }

    memset(sSeqA, 0, sizeof(sSeqA));
    rodada("D (com a confer\303\252ncia e o erro de prop\303\263sito)", 1, 1, 1, 12345);
    if (sSeqN != nA || memcmp(seqA, sSeqA, sizeof(seqA)) != 0) {
        falha("D: o que a grava\303\247\303\243o leu difere da rodada sem a chave (a confer\303\252ncia n\303\243o corrigiu)", sQuadro);
    }
    printf("   conferidas %u, com diferen\303\247a %u (%llu bytes), estragadas %u\n", sCa.conferidas, sCa.divergentes,
           (unsigned long long)sCa.bytesDiferentes, sCa.estragadas);
    if (sCa.estragadas == 0 || sCa.divergentes == 0 || sCa.bytesDiferentes == 0) {
        falha("D: o erro de prop\303\263sito n\303\243o foi contado pela confer\303\252ncia", sQuadro);
    }

    pthread_mutex_lock(&sLock);
    sFalsaFim = 1;
    pthread_cond_broadcast(&sWake);
    pthread_mutex_unlock(&sLock);
    pthread_join(th, NULL);
    if (sFalhas == 0) {
        printf("tudo certo\n");
        return 0;
    }
    printf("%d falhas\n", sFalhas);
    return 1;
}
