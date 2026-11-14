/*
 * (BT3_BRILHO_GPU) O teste no host da regra do caso 6 com volta (o caso6_memoria do port/src/gs/gs_core.c, incluído aqui
 * como está): o sprite de FBW 1 numa página com envio vai à memória de textura (o rasterizador de software) ou à GPU.
 *
 *   teste_brilho            sai com 0 só se tudo passou
 *
 * A tabela de vagas da GPU é a de um gs_draw.c de mentira com as mesmas regras do de verdade: o desenho da GPU cria a vaga
 * do quadro e grava nela a geração da página (GsGpu_Draw), o fim do quadro liga o cleared das vagas desenhadas. Cada
 * cenário roda pelo vertex (os registradores, o reg_write) e pelo gv_vertex (o decodificador do BT3_GIF_VERTICES), com a
 * chave em 0, em 0 com o BT3_PALETA_DIAG=1 (só conta) e em 1:
 *   1. o brilho sem envio nas páginas dele (o jogo normal, o BT3): tudo à GPU nas três, nada contado;
 *   2. o brilho com um envio que toca a 0x1F6 no quadro 3 (dentro do retângulo), noutra rodada com um envio que acaba
 *      no fim da 0x1F5 (o laço do transfer_data marca a 0x1F6 a mais) e noutra com o envio medido no console (o hp_diag
 *      do roteiro do Hit, quadro 9085: PSMCT32 de 256x128 em 0x3D40, DBW 4, as páginas 0x1EA a 0x1F9), este com a
 *      passada das paletas de um lutador em todo quadro (tem de seguir no software): com a chave em 0 a 0x1F6 vai à memória do envio em
 *      diante, para sempre, e o software lê a 0x170, que só está na GPU (contado: tem de acontecer, é o defeito); com 1,
 *      o primeiro sprite com textura da 0x170 volta à GPU (motivo textura), os seguintes da 0x1F6 vão pelo destino na GPU, e
 *      o software nunca lê o que só está na GPU;
 *   3. a passada das paletas: em todo quadro o envio da CLUT na página do modelo e quatro sprites sem textura (PRIM 0x46)
 *      com o TEX0 que sobrou apontando para a 0x170 (alvo da GPU), numa página que tem vaga velha da GPU (desenhada antes do
 *      primeiro envio): os quatro à memória com a chave em 0 e em 1, nada contado;
 *   4. a textura na VRAM: o destino com envio e a textura numa página que a GPU desenhou mas recebeu envio depois (o que
 *      vale nela está na VRAM), ou cuja vaga perdeu uma passada (stale), ou que a GPU acabou de desenhar e ainda não tem o
 *      cleared: à memória nas três;
 *   5. os contadores do diário (Gs_BrilhoResumo): os da regra nova por página e por motivo iguais aos esperados.
 * Montado pelo port/x360/tools/teste_brilho.sh, com os mutantes que têm de falhar.
 */
#include "gs_core.c"

void GsVu1_StateKeep(int restore) { (void)restore; }
void GsGpu_PagesMoved(uint32_t delta) { (void)delta; }
int GsDraw_AlvoNasPaginas(uint32_t first, uint32_t last) { (void)first; (void)last; return 0; }
int gsSkipFrame, gPortResim; /* (o quadro inteiro desenhado: o GS_NO_PICTURE em 0) */

/* ---- o gs_draw.c de mentira: as vagas da GPU */
typedef struct { uint32_t fbp, gen; int limpo, perdido; unsigned desenhos; } Vaga;
static Vaga sVaga[64];
static int sNVaga, sGpuChamado, sFalhas;
static const char *sCena;

static int vaga(uint32_t fbp, int cria) {
    int i;
    for (i = 0; i < sNVaga; i++) {
        if (sVaga[i].fbp == fbp) {
            return i;
        }
    }
    if (!cria) {
        return -1;
    }
    memset(&sVaga[sNVaga], 0, sizeof(Vaga));
    sVaga[sNVaga].fbp = fbp;
    return sNVaga++;
}

int GsDraw_AlvoEstado(uint32_t fbp, uint32_t *gen, int *limpo, unsigned *desenhos, int *perdido) {
    int t = vaga(fbp, 0);
    if (t < 0) {
        return 0;
    }
    *gen = sVaga[t].gen;
    *limpo = sVaga[t].limpo;
    *desenhos = sVaga[t].desenhos;
    *perdido = sVaga[t].perdido;
    return 1;
}

void GsGpu_Draw(int type, int ctx, const GsVertex *v) {
    uint32_t fbp = (uint32_t)(gs.frame[ctx] & 0x1FF);
    int t = vaga(fbp, 1);
    (void)type;
    (void)v;
    sGpuChamado++;
    sVaga[t].desenhos++;
    sVaga[t].gen = gGsPageGen[fbp];
}

/* 1: o que vale na página está só na GPU (a vaga com a geração dela e desenhada): o oráculo do que o software não pode ler */
static int so_na_gpu(uint32_t p) {
    int t = vaga(p, 0);
    return t >= 0 && sVaga[t].gen == gGsPageGen[p] && (sVaga[t].limpo || sVaga[t].desenhos != 0);
}

static void falha(const char *o_que, int quadro) {
    if (sFalhas < 12) {
        printf("FALHA: %s: %s (quadro %d)\n", sCena, o_que, quadro);
    }
    sFalhas++;
}

/* ---- o GS pelos registradores */
static int sPeloGv; /* 1: os vértices pelo gv_vertex */
static uint32_t sLeuGpu; /* sprites à memória que leram (destino ou textura) o que só está na GPU */

static void fim_quadro(void) {
    int i;
    for (i = 0; i < sNVaga; i++) {
        if (sVaga[i].desenhos != 0) {
            sVaga[i].limpo = 1;
        }
        sVaga[i].desenhos = 0;
    }
    sFrame++;
}

static void envia(uint32_t dbp, uint32_t dbw, uint32_t tx, uint32_t ty, uint32_t tw, uint32_t th) {
    static uint8_t dados[256 * 128 * 4];
    uint32_t bytes = tw * th * 4, k;
    for (k = 0; k < bytes; k++) {
        dados[k] = (uint8_t)(k * 7 + dbp);
    }
    gs.bitbltbuf = (uint64_t)dbp << 32 | (uint64_t)dbw << 48;
    gs.trxpos = (uint64_t)tx << 32 | (uint64_t)ty << 48;
    gs.trxreg = (uint64_t)tw | (uint64_t)th << 32;
    gs.trxdir = 0;
    transfer_begin();
    transfer_data(dados, bytes);
}

static void xyz(uint32_t x, uint32_t y) {
    if (sPeloGv) {
        gv_vertex(x, y, 0, 1);
    } else {
        reg_write(0x05, (uint64_t)x | (uint64_t)y << 16);
    }
}

/* um sprite de 64x64 (ou w x h) no quadro fbp de largura fbw; devolve 1 se foi à GPU */
static int sprite(int ctx, uint32_t fbp, uint32_t fbw, uint32_t prim, uint64_t tex0, uint32_t w, uint32_t h) {
    int antes = sGpuChamado, gpu, tme = (prim >> 4) & 1;
    uint32_t tp = (uint32_t)((tex0 & 0x3FFF) / 32);
    int leu = so_na_gpu(fbp) || (tme && (tex0 & 0x1F) == 0 && tp != fbp && so_na_gpu(tp));
    reg_write(0x4C + ctx, fbp | (uint64_t)fbw << 16);
    reg_write(0x4E + ctx, (uint64_t)0x1F0 | (uint64_t)1 << 32); /* ZMSK */
    reg_write(0x18 + ctx, 0);
    reg_write(0x40 + ctx, (uint64_t)(w - 1) << 16 | (uint64_t)(h - 1) << 48);
    reg_write(0x47 + ctx, 0);
    reg_write(0x42 + ctx, 0x44);
    reg_write(0x08 + ctx, 0);
    reg_write(0x06 + ctx, tex0);
    reg_write(0x00, prim | (uint32_t)ctx << 9);
    reg_write(0x01, 0x80808080u | (uint64_t)0x3F800000u << 32);
    reg_write(0x03, 8 | 8 << 16);
    xyz(0, 0);
    reg_write(0x03, (w * 16 - 8) | (h * 16 - 8) << 16);
    xyz(w * 16, h * 16);
    gpu = sGpuChamado != antes;
    if (!gpu && leu) {
        sLeuGpu++;
    }
    return gpu;
}

#define TEX(pg, tbw, lw, lh) ((uint64_t)(pg) * 32 | (uint64_t)(tbw) << 14 | (uint64_t)(lw) << 26 | (uint64_t)(lh) << 30)

static void comeca(int chave, int diag) {
    memset(sVram, 0, sizeof(sVram));
    memset(gGsPageGen, 0, sizeof(gGsPageGen));
    memset(&gs, 0, sizeof(gs));
    memset(sVaga, 0, sizeof(sVaga));
    memset(sBgDest, 0, sizeof(sBgDest));
    memset(sBgTex, 0, sizeof(sBgTex));
    memset(sBgDestT, 0, sizeof(sBgDestT));
    memset(sBgTexT, 0, sizeof(sBgTexT));
    sNVaga = 0;
    sFrame = 0;
    sGpu = 1;
    sPrLido = 1;
    sPrLiga = 0;
    sPdLiga = diag;
    sBgLiga = chave;
    sLeuGpu = 0;
    sGvAlvoFbp = 0xFFFFFFFFu;
    reg_write(0x1A, 1); /* PRMODECONT: os atributos do PRIM */
}

/* o brilho de um quadro (GfxPost_DrawGlow): a 0x170 pela GPU (FBW 2), dois sprites dela para a 0x1F6, dez passadas
   entre a 0x1F6 e a 0x1F8; mem: quantos foram à memória entre os de FBW 1, por página */
static void brilho(uint32_t mem[2]) {
    int i;
    sprite(0, 0x170, 2, 0x156, TEX(0x150, 4, 8, 8), 128, 128);
    for (i = 0; i < 2; i++) {
        mem[0] += !sprite(0, 0x1F6, 1, 0x156, TEX(0x170, 2, 7, 7), 64, 64);
    }
    for (i = 0; i < 10; i++) {
        if (!(i & 1)) {
            mem[1] += !sprite(1, 0x1F8, 1, 0x156, TEX(0x1F6, 1, 6, 6), 64, 64);
        } else {
            mem[0] += !sprite(0, 0x1F6, 1, 0x156, TEX(0x1F8, 1, 6, 6), 64, 64);
        }
    }
    sprite(0, 0x170, 2, 0x156, TEX(0x1F8, 1, 6, 6), 128, 128);
}

static uint32_t soma(const uint32_t *v) {
    uint32_t p, s = 0;
    for (p = 0; p < 512; p++) {
        s += v[p];
    }
    return s;
}

/* 1. e 2.: o brilho em 8 quadros, com o envio no quadro 3 (envio 0: nenhum; 1: dentro da 0x1F6; 2: o que acaba na 0x1F5;
   3: o medido no console, 256x128 em 0x3D40, com a passada das paletas em todo quadro) */
static void cena_brilho(int chave, int diag, int envio) {
    uint32_t q, mem[2];
    char nome[96];
    snprintf(nome, sizeof(nome), "brilho (envio %d, chave %d, diag %d, %s)", envio, chave, diag, sPeloGv ? "gv_vertex" : "vertex");
    sCena = nome;
    comeca(chave, diag);
    for (q = 0; q < 8; q++) {
        if (q == 3 && envio == 1) {
            envia(0x1F6 * 32 + 8, 1, 0, 0, 16, 16); /* (16x16 de 32 bits no meio da página 0x1F6) */
        } else if (q == 3 && envio == 2) {
            envia(0x1F5 * 32, 1, 0, 0, 64, 32); /* (a página 0x1F5 inteira: o laço marca também a 0x1F6) */
        } else if (q == 3 && envio == 3) {
            /* o caso medido no console (hp_diag, quadro 9085 do roteiro do Hit): uma textura PSMCT32 de 256x128 em 0x3D40
               com DBW 4, que cobre as páginas 0x1EA a 0x1F9, as do brilho entre elas */
            envia(0x3D40, 4, 0, 0, 256, 128);
            if (gGsPageGen[0x1F8] == 0 || !pd_dentro(0x1EA, gs.bitbltbuf, gs.trxpos, gs.trxreg) ||
                !pd_dentro(0x1F6, gs.bitbltbuf, gs.trxpos, gs.trxreg) || !pd_dentro(0x1F9, gs.bitbltbuf, gs.trxpos, gs.trxreg) ||
                pd_dentro(0x1FA, gs.bitbltbuf, gs.trxpos, gs.trxreg) || pd_dentro(0x1E9, gs.bitbltbuf, gs.trxpos, gs.trxreg)) {
                falha("o envio de 0x3D40 n\303\243o cobre exatamente a 0x1EA a 0x1F9 (as do brilho dentro do ret\303\242ngulo)", (int)q);
            }
        }
        if (envio == 3) {
            /* e a passada das paletas de um lutador no mesmo quadro, antes do brilho: tem de seguir no software */
            uint32_t k;
            envia(0x100 * 32, 1, 0, 0, 16, 16);
            for (k = 0; k < 4; k++) {
                if (sprite(0, 0x100, 1, 0x046, TEX(0x170, 2, 7, 7), 64, 64)) {
                    falha("um sprite da passada das paletas foi \303\240 GPU", (int)q);
                }
            }
        }
        mem[0] = mem[1] = 0;
        brilho(mem);
        if (envio == 0 || q < 3 || chave) {
            if (mem[0] != 0 || mem[1] != 0) {
                falha("a 0x1F6 ou a 0x1F8 foi \303\240 mem\303\263ria (tinha de ir \303\240 GPU)", (int)q);
            }
        } else if (mem[0] != 7 || mem[1] != (envio == 3 ? 5u : 0u)) {
            falha("com a chave em 0 as p\303\241ginas com envio tinham de ir \303\240 mem\303\263ria em todo sprite do envio em diante "
                  "(e a 0x1F8 sem envio \303\240 GPU)", (int)q);
        }
        if (gGsPageGen[0x1F6] == 0 && envio != 0 && q >= 3) {
            falha("o envio n\303\243o marcou a 0x1F6 (o cen\303\241rio n\303\243o exercita a regra)", (int)q);
        }
        fim_quadro();
    }
    if (chave && sLeuGpu != 0) {
        falha("com a chave o software leu o que s\303\263 estava na GPU", 8);
    }
    if (!chave && envio != 0 && sLeuGpu == 0) {
        falha("sem a chave o software devia ler a 0x170 da VRAM (o defeito que a chave corrige)", 8);
    }
    /* 5. os contadores, do quadro 3 ao 7 (5 quadros): 7 sprites por quadro na 0x1F6 e 5 na 0x1F8 */
    if (chave || diag) {
        uint32_t d = soma(sBgDest), t = soma(sBgTex), espD6 = 0, espT6 = 0, espD8 = 0, espT8 = 0;
        if (envio != 0 && chave) {
            espT6 = 1;         /* (o primeiro sprite da 0x170 depois do envio; daí em diante a vaga da 0x1F6 vale) */
            espD6 = 5 * 7 - 1;
            if (envio == 3) {  /* (a 0x1F8 também: a primeira passada lê a 0x1F6 já da GPU, as seguintes pelo destino) */
                espT8 = 1;
                espD8 = 5 * 5 - 1;
            }
        } else if (envio == 3) {
            espT6 = 5 * 2;     /* (sem a chave nada vira da GPU: só os dois sprites que leem a 0x170 contam, pela textura) */
        } else if (envio != 0) {
            espT6 = 5 * 7;     /* (sem a chave a 0x1F6 nunca vira da GPU; a 0x170 e a 0x1F8 são da GPU: todos pela textura) */
        }
        if (d != espD6 + espD8 || t != espT6 + espT8 || sBgDest[0x1F6] != espD6 || sBgTex[0x1F6] != espT6 ||
            sBgDest[0x1F8] != espD8 || sBgTex[0x1F8] != espT8) {
            char m[200];
            snprintf(m, sizeof(m), "contadores %u+%u (0x1F6 %u+%u, 0x1F8 %u+%u), esperados 0x1F6 %u+%u, 0x1F8 %u+%u", d, t,
                     sBgDest[0x1F6], sBgTex[0x1F6], sBgDest[0x1F8], sBgTex[0x1F8], espD6, espT6, espD8, espT8);
            falha(m, 8);
        }
        {
            uint32_t d0 = d, t0 = t;
            Gs_BrilhoResumo(0); /* (zera o trecho e soma à rodada) */
            if (soma(sBgDest) != 0 || soma(sBgTex) != 0 || soma(sBgDestT) != d0 || soma(sBgTexT) != t0) {
                falha("o resumo n\303\243o passou o trecho \303\240 rodada", 8);
            }
        }
    } else if (soma(sBgDest) + soma(sBgTex) != 0) {
        falha("contou sem a chave e sem o diagn\303\263stico", 8);
    }
}

/* 3. a passada das paletas: a página 0x100 com vaga velha da GPU; em cada quadro o envio da CLUT e quatro sprites sem
   textura, com o TEX0 apontando para a 0x170 (alvo da GPU) */
static void cena_paletas(int chave, int diag) {
    uint32_t q, k;
    char nome[96];
    snprintf(nome, sizeof(nome), "paletas (chave %d, diag %d, %s)", chave, diag, sPeloGv ? "gv_vertex" : "vertex");
    sCena = nome;
    comeca(chave, diag);
    sprite(0, 0x170, 2, 0x146, 0, 128, 128); /* (a 0x170 da GPU) */
    if (!sprite(0, 0x100, 1, 0x046, 0, 64, 64)) { /* (antes de qualquer envio: vai à GPU e deixa a vaga) */
        falha("o sprite na p\303\241gina sem envio n\303\243o foi \303\240 GPU", 0);
    }
    fim_quadro();
    for (q = 1; q < 6; q++) {
        sprite(0, 0x170, 2, 0x146, 0, 128, 128);
        envia(0x100 * 32, 1, 0, 0, 16, 16);
        for (k = 0; k < 4; k++) {
            if (sprite(0, 0x100, 1, 0x046, TEX(0x170, 2, 7, 7), 64, 64)) {
                falha("um sprite da passada das paletas foi \303\240 GPU", (int)q);
            }
        }
        fim_quadro();
    }
    if (soma(sBgDest) + soma(sBgTex) != 0) {
        falha("a passada das paletas foi contada como da GPU", 6);
    }
}

/* 4. a textura na VRAM: destino 0x190 com envio, textura 0x180 (modo 0: a GPU a desenhou e ela recebeu envio depois;
   1: a vaga perdeu uma passada; 2: a GPU acabou de desenhá-la, ainda sem cleared) */
static void cena_textura_vram(int chave, int modo) {
    char nome[96];
    snprintf(nome, sizeof(nome), "textura na VRAM (modo %d, chave %d, %s)", modo, chave, sPeloGv ? "gv_vertex" : "vertex");
    sCena = nome;
    comeca(chave, 0);
    if (modo != 2) {
        sprite(0, 0x180, 1, 0x146, 0, 64, 64);
        fim_quadro();
    }
    if (modo == 0) {
        envia(0x180 * 32, 1, 0, 0, 16, 16);
    } else if (modo == 1) {
        sVaga[vaga(0x180, 0)].perdido = 1;
    } else {
        sprite(0, 0x180, 1, 0x146, 0, 64, 64);
    }
    envia(0x190 * 32, 1, 0, 0, 16, 16);
    if (sprite(0, 0x190, 1, 0x156, TEX(0x180, 1, 6, 6), 64, 64)) {
        falha("o sprite com a textura na VRAM foi \303\240 GPU", 1);
    }
}

int main(void) {
    int chave, diag, envio, modo;
    for (sPeloGv = 0; sPeloGv < 2; sPeloGv++) {
        for (chave = 0; chave < 2; chave++) {
            for (diag = 0; diag < 2; diag++) {
                if (chave && diag) {
                    continue;
                }
                for (envio = 0; envio < 4; envio++) {
                    cena_brilho(chave, diag, envio);
                }
                cena_paletas(chave, diag);
            }
            for (modo = 0; modo < 3; modo++) {
                cena_textura_vram(chave, modo);
            }
        }
    }
    if (sFalhas == 0) {
        printf("tudo certo\n");
        return 0;
    }
    printf("%d falhas\n", sFalhas);
    return 1;
}
