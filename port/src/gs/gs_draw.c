/*
 * Graphics Synthesizer, the capture side of the GPU back ends (gs_gpu.c: Vulkan, gs_gl.c: OpenGL).
 *
 * gs_core.c still decodes what the game sends and keeps GS memory; this file takes over at "a primitive with
 * the current GS registers": it records every primitive of the frame as a GsDraw (what to draw, where, with
 * which texture and which pipeline), decodes GS memory into ordinary RGBA textures and keeps them cached.
 * The back end replays the list at the end of the frame.
 *   render targets   one per GS frame-buffer address in use, GS_W x GS_H GS pixels at SCALE times the PS2's
 *                    resolution; the shared table holds the GS state, each back end its attachments
 *   textures         GS memory decoded to ordinary RGBA textures, cached by TEX0 / TEXA and the upload
 *                    generation of the pages they occupy; a frame buffer used as a texture is sampled directly
 *   blending         the GS equation ((A - B) * C >> 7) + D mapped onto blend factors, as a key of pure GS
 *                    state bits the back end turns into its own blend state
 *   alpha            1.0 = 0x80, so that "source alpha" blending needs no extra scaling
 * Not handled yet: a target sampled while it is being drawn to, region clamp / repeat, destination-alpha tests,
 * frame-buffer masks, 16-bit targets' precision.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <SDL3/SDL.h>   /* the one window both back ends share */
#include "gs_internal.h"
#include "gs_draw.h"
#include "../../../include/battle/tag_options.h"
#include "../../../include/battle/tag_view_layout.h"
#include "ui.h"         /* PortVideo and the window helpers */
#include "gs_texpack.h" /* texture packs (replacement textures) */
#include "menu_text.h"  /* editable labels in the original menu texture slots */
#include "menu_translation.h" /* optional language screen artwork */
#include "menu_labels.h"      /* the chosen language's menu art from the European disc */
#include <math.h>

/* Stage-name overlay: defined here (C) so both the renderer (gs_gpu.c) and the game's menu (menu_c_e.c) can
   reach them without C++ name mangling. Where they mean is in ui.h. */
volatile int gUiPresentX, gUiPresentY, gUiPresentW, gUiPresentH;
volatile int gUiNameX, gUiNameY, gUiNameW, gUiNameH;
volatile int gUiNameIdx = -1;
volatile int gUiNameReady;
volatile int gUiSongX, gUiSongY, gUiSongW, gUiSongH;
volatile int gUiSongIdx = -1;
volatile int gUiSongReady;
volatile int gUiSongLit; /* the added song's name is the one of the open music list (the game's second name style) */

extern int Port_Setting(const char *name, int def); /* plat_settings.c: the saved settings */
extern void Port_SettingSave(const char *name, int value);
extern int Port_IsWide(void);   /* plat_stub.c */
extern unsigned long long Port_BlankNs(void); /* plat_stub.c: 16.68 ms, less in an online session at 120% */
extern int Port_AspectMilli(void);
extern void Port_SetAspectMilli(int milli), Port_AudioRefresh(void), Port_SettingsWrite(void);
extern int gPortMenuMode;       /* headless.c: the menus are running */
extern int Port_PageAspectMilli(void); /* plat_stub.c: the shape of the page shown now (4:3 in the menus if asked for) */
extern int gPortMusicPercent, gPortSePercent, gPortVoicePercent, gPortStagePercent;

static GsBackend *sBackend;
#ifdef PORT_BIG_ENDIAN /* tratamento do desfoque */
#include "../../x360/include/desfoque_pc.h"
static DesfoquePc sDesfoque;
/* (decisão 42, 05/11/2026) No 360 os cinco tratamentos ficam ligados por padrão (=0 desliga cada um); nas builds de teste
   sem janela continuam desligados, como as provas do desfoque esperam. */
#ifdef PORT_X360
#define DESFOQUE_PC_PADRAO 1
#else
#define DESFOQUE_PC_PADRAO 0
#endif
static int desfoque_pc_chave(const char *nome) {
    const char *v = getenv(nome);
    return v != NULL ? atoi(v) != 0 : DESFOQUE_PC_PADRAO;
}
static void desfoque_pc_init(void) {
    sDesfoque.sharp = desfoque_pc_chave("BT3_SHARP_BLUR");
    sDesfoque.distancia = desfoque_pc_chave("BT3_DISTANCIA_NATIVA");
    sDesfoque.media = desfoque_pc_chave("BT3_DISTANCIA_MEDIA");
    sDesfoque.blocos = desfoque_pc_chave("BT3_GLOW_BLOCK");
    sDesfoque.brilho = desfoque_pc_chave("BT3_GLOW_NATIVE");
    sDesfoque.cadeia = 0;
    fprintf(stderr, "desfoque PC: sharp %d distancia %d media %d blocos %d brilho %d\n",
            sDesfoque.sharp, sDesfoque.distancia, sDesfoque.media, sDesfoque.blocos, sDesfoque.brilho);
}
#endif
#if defined(PORT_BIG_ENDIAN) || defined(BT3_GPU_FALSO)
#ifdef GS_LOTES
static void gs_lotes_passo(void);
#endif
#endif
#if defined(PORT_X360) && defined(BT3_PERFIL_CADEIA)
/* (F5, seção 38 do 08-gravacao.md) O relógio da gravação por desenho, só na build de perfil (BT3_PERFIL_CADEIA=1
   build_f2.sh): com BT3_RELOGIO_GRAV=Q1,Q2,... no ambiente, cada desenho anexado fecha o anterior com uma leitura do mftb
   (o desenho i está pronto quando o i+1 começa; o último, na entrega), e a entrega passa os carimbos do quadro ao
   gs_d3d.cpp (Relogio_Gravou), que escreve pelo desenho os dos quadros da lista. Com BT3_RELOGIO_MARCAS=0, sem os
   carimbos (sRelLiga 1: só J, G, P e U dos quadros, o controle da mesma build). Na build normal GS_RELOGIO() é vazio. */
void Relogio_Gravou(unsigned quadro, unsigned desenhos, unsigned marcados, const uint64_t *t, uint64_t primeiro);
int Relogio_Ligado(void);
static uint64_t sRelT[MAX_DRAWS], sRelPrimeiro;
static unsigned sRelN;
static int sRelLiga = -1;
static void gs_relogio(void) {
    uint64_t t = __mftb();
    if (sRelN >= gsDrawCount) { /* (a lista recomeçou fora da entrega: descarte, troca de tamanho) */
        sRelN = 0;
        sRelPrimeiro = 0;
    }
    if (sRelPrimeiro == 0) {
        sRelPrimeiro = t;
    }
    while (sRelN + 1 < gsDrawCount) {
        sRelT[sRelN++] = t;
    }
}
#define GS_RELOGIO() do { if (sRelLiga > 1) gs_relogio(); } while (0)
#else
#define GS_RELOGIO() ((void)0)
#endif
#ifdef BT3_GS_ESPERAS
#include <pthread.h>
/* (degrau 2, etapa 3) o pedido de soltar uma textura ou o alvo de uma vaga: direto ao backend sem a divisão, pela fila com
   ela (desenho_entrega, mais abaixo) */
static void solta_pede(GsTex tex, int alvo);
static void divisao_decide(void);
static void vu_direto_liga(void); /* (BT3_VU1_DIRETO) */
#ifdef PORT_X360
static int desenho_init(void);
static void vistas_liga(void); /* (BT3_VISTAS_UNICO) */
static void continua_liga(void); /* (BT3_CENARIO_CONTINUA) */
static void cenario_liga(void); /* (BT3_CENARIO_CADEIA) */
void GsVu1_CenarioResumo(unsigned quadros); /* gs_vu1.c */
static void lutador_liga(void); /* (BT3_LUTADOR_CADEIA) */
void GsVu1_LutadorResumo(unsigned quadros); /* gs_vu1.c */
#endif
static void backend_frame_end(void);
#define BACKEND_FRAME_END() backend_frame_end()
#define TEX_DESTROY(t) solta_pede((t), -1)
#else
#define TEX_DESTROY(t) sBackend->texDestroy(t)
#define BACKEND_FRAME_END() sBackend->frameEnd()
#endif

/* The last picture again, with the overlay on it (Port_UiBanner, ui.cpp), and the window's events taken: for the
   game's thread while it waits inside a blank (the start of an online match, gs/net.c), so that the window shows
   something and does not look hung. The frame being recorded is set aside and left as it was for the blank's own
   end. At most every 1/30 s. Nothing of the game's state is touched (the renderer's memory is not part of it). */
void Gs_HoldFrame(void) {
    static uint64_t last;
    uint64_t now = SDL_GetTicksNS();
    uint32_t draws = gsDrawCount, verts = gsVertCount, vuVerts = gsVuVertCount, vuIdx = gsVuIdxCount, vuUni = gsVuUniCount;

    if (sBackend == NULL || now - last < 33000000ull) {
        return;
    }
    last = now;
    gsDrawCount = gsVertCount = gsVuVertCount = gsVuIdxCount = gsVuUniCount = 0;
    sBackend->frameEnd();
    gsDrawCount = draws;
    gsVertCount = verts;
    gsVuVertCount = vuVerts;
    gsVuIdxCount = vuIdx;
    gsVuUniCount = vuUni;
}
/* The 360 (bt3xbx) keeps the setting off by default: its back end (gs_d3d.cpp, BT3_AFIADO) already samples the 2D art
   sharply at every output pixel and narrows it for 16:9 only on the per-GS-pixel path; with this on, every 2D piece took
   the replacement's path (misc[3] < 0) and came out skewed, purple and 4:3 (12/11/2026). BT3_2D_SMOOTH=1 still turns it on. */
#ifdef PORT_X360
#define SMOOTH_2D_DEFAULT 0
#else
#define SMOOTH_2D_DEFAULT 1
#endif
static int sSmooth2d = SMOOTH_2D_DEFAULT; /* the setting "2D filtering" (smooth_2d; BT3_2D_SMOOTH=0/1 wins): 1 smooth */
static int sWholeFrame; /* the draw being set up shows a frame the game read back (the cross-fade) */

/* The one window both back ends share: shape (aspect), full screen and display are the renderer's, not a
   back end's, so the settings window and F11 work the same whichever back end is running. */
static SDL_Window *sWindow;
/* Called once a frame by the back ends: when the check of the game data (plat_verify.c) has found it modified, the
   window's title says so from then on, so that a screenshot of the window carries it. */
void GsGpu_TitlePoll(void) {
    extern int Port_DataState(void);
    static int done;
    if (!done && sWindow != NULL && Port_DataState() == 2) {
        SDL_SetWindowTitle(sWindow, getenv("BT3_TAG_TEAM") != NULL ? "Native Tag Team prototype [modified game data]" : "Tenkaichi3Decomp [modified game data]");
        done = 1;
    }
}
static int sFullscreen;
static float sWantAspect;
static int sDisplaySetting;

int gsScale = 2;
int gsPendingScale;
GsTex gsWhite;
GsDraw *gsDraws;
uint32_t gsDrawCount;
Vtx *gsVerts;
uint32_t gsVertCount;
float *gsVuVerts;
uint32_t gsVuVertCount;
uint32_t *gsVuIdx;
uint32_t gsVuIdxCount;
Vu0Uniform *gsVuUni;
uint32_t gsVuUniCount;
GsTarget gsTargets[MAX_TARGETS];
int gsTargetCount;
int gsTexCount;
unsigned gsFxOff;
int gsGlowPercent = GLOW_DEFAULT;
static int sTexPackOn = 1; /* the setting: use the texture pack (if one was found) */
int gsAnchor;
static int tagHudViewport;
/* A fight's HUD in a picture wider than 4:3 (setting hud_layout, BT3_HUD=<n> for a test):
     0  the side panels at the screen's edges (as since widescreen)
     1  the same, with the health bars drawn longer, up to the timer (hud_b.c, pull request #28)
     2  everything about the middle of the screen: the 4:3 layout as it is, with the scene wider around it */
static int sHudLayout;
static unsigned sHudFrame;
static int sHudSeen;
/* 1 = the HUD's side panels were drawn within the last few frames (a few: frames left out by frame skipping). */
int GsDraw_HudShown(void) {
    return sHudSeen && gGsFrame - sHudFrame <= 6;
}
int Port_HudLayout(void) {
    return sHudLayout;
}
int gsDepthByteIsFog;
unsigned gsNative;
unsigned gsSkipped;
unsigned gGpuNewTex, gGpuNewTexPixels, gGpuNewPipes; /* created since the front end last cleared them (slow-frame report) */
unsigned gGpuTexReplaced; /* textures taken from a texture pack so far */
uint64_t gGpuTexNs, gGpuPipeNs, gGpuEndNs; /* time spent decoding textures, creating pipelines, in GsGpu_FrameEnd */
#ifdef BT3_GS_ESPERAS
/* (F5, etapa 8, BT3_VU1_DIRETO) as capacidades dos vértices e dos índices da VU1: as das listas, ou, com a gravação gravando
   direto nos buffers do backend, as deles, se menores (vu_direto_liga) */
static uint32_t sCapVuV = MAX_VU_VERTS, sCapVuI = MAX_VU_IDX;
#endif
#if defined(BT3_GS_ESPERAS) && defined(BT3_GPU_FALSO)
/* (F5, etapa 8, gravação) BT3_GS_CAP_DIV=N, só de teste nas builds --gpu: as capacidades das listas divididas por N, para ver o
   que não cabe se comportar igual com a divisão ligada e desligada */
static uint32_t sCapDiv = 1;
#define CAP_VERTS (MAX_VERTS / sCapDiv)
#define CAP_DRAWS (MAX_DRAWS / sCapDiv)
#define CAP_VU_VERTS (sCapVuV / sCapDiv)
#define CAP_VU_IDX (sCapVuI / sCapDiv)
#define CAP_VU_UNIFORMS (MAX_VU_UNIFORMS / sCapDiv)
#elif defined(BT3_GS_ESPERAS)
#define CAP_VERTS MAX_VERTS
#define CAP_DRAWS MAX_DRAWS
#define CAP_VU_VERTS sCapVuV
#define CAP_VU_IDX sCapVuI
#define CAP_VU_UNIFORMS MAX_VU_UNIFORMS
#else
#define CAP_VERTS MAX_VERTS
#define CAP_DRAWS MAX_DRAWS
#define CAP_VU_VERTS MAX_VU_VERTS
#define CAP_VU_IDX MAX_VU_IDX
#define CAP_VU_UNIFORMS MAX_VU_UNIFORMS
#endif
#ifdef PORT_X360
/* (pendência 39) Um desenho da VU1 que não cabe nas capacidades do quadro (os vértices e os índices dos buffers do backend
   com BT3_VU1_DIRETO, BT3_VU_VERTS; os desenhos; as constantes) é largado na gravação, antes do backend: o "pulados" do
   gs_d3d não o vê. No Tag Team com quatro vistas o quadro enchia os 98304 vértices e os lutadores das duas vistas de baixo,
   os últimos do quadro, sumiam calados. Contados por família (0 vu0, 1 vu4, 2 vu6) e o pedido do quadro (o que entrou mais
   o que não coube), no diário a cada trecho (GsDraw_DesenhoResumo). */
static unsigned sVuSemEspaco[3], sVuSemEspacoV[3];
static uint32_t sVuPedidoV, sVuPedidoI, sVuMaiorPedidoV, sVuMaiorPedidoI;
static void vu_sem_espaco(int familia, uint32_t count) {
    if (count < 3) {
        return;
    }
    sVuSemEspaco[familia]++;
    sVuSemEspacoV[familia] += count;
    sVuPedidoV += count;
    sVuPedidoI += (count - 2) * 3;
}
#define VU_SEM_ESPACO(f, n) vu_sem_espaco((f), (n))
#else
#define VU_SEM_ESPACO(f, n)
#endif
#ifdef BT3_GS_ESPERAS
/* (F5, etapa 8, gravação) Os dois jogos de listas: gsDraws, gsVerts e as três da VU apontam para o jogo em que a gravação
   grava; na entrega, com a divisão, o jogo vai para o desenho como está e a gravação passa para o outro (desenho_entrega).
   Sem a divisão só existe o primeiro. */
typedef struct GsJogo {
    GsDraw *draws;
    Vtx *verts;
    float *vuVerts;
    uint32_t *vuIdx;
    Vu0Uniform *vuUni;
    uint32_t *vuFaixa; /* (vu_faixa) o menor e o maior índice de cada desenho da VU1, dois por desenho */
} GsJogo;
static GsJogo sJogos[2];
static int sJogo; /* o jogo da gravação */
#ifdef GS_ALFA
/* (F5, seção 36) o alfa exato na origem, só na build com BT3_ALFA_ORIGEM (gs_draw.h): sem chave de execução no put */
#include "../../x360/include/gs_alfa.h"
static unsigned char sAlfa[2][MAX_DRAWS]; /* 32 KiB, sem cópia dos vértices */
static int sAlfaCpu, sAlfaVu;
const int gGsAlfaOrigem = 1; /* o backend o cita: uma build com a chave só de um lado não liga */
#endif
static uint32_t *sVuFaixa; /* a vuFaixa do jogo da gravação */
#define JOGO_BYTES ((unsigned)(MAX_DRAWS * sizeof(GsDraw) + MAX_VERTS * sizeof(Vtx) + MAX_VU_VERTS * 48u + MAX_VU_IDX * 4u + \
                               MAX_VU_UNIFORMS * sizeof(Vu0Uniform) + MAX_DRAWS * 8u))
static int jogo_aloca(GsJogo *j) {
    j->verts = (Vtx *)malloc(MAX_VERTS * sizeof(Vtx));
    j->vuVerts = (float *)malloc(MAX_VU_VERTS * 48u);
    j->vuIdx = (uint32_t *)malloc(MAX_VU_IDX * sizeof(uint32_t));
    j->vuUni = (Vu0Uniform *)malloc(MAX_VU_UNIFORMS * sizeof(Vu0Uniform));
    j->draws = (GsDraw *)malloc(MAX_DRAWS * sizeof(GsDraw));
    j->vuFaixa = (uint32_t *)malloc(MAX_DRAWS * 8u);
    if (j->verts == NULL || j->vuVerts == NULL || j->vuIdx == NULL || j->vuUni == NULL || j->draws == NULL || j->vuFaixa == NULL) {
        free(j->verts);
        free(j->vuVerts);
        free(j->vuIdx);
        free(j->vuUni);
        free(j->draws);
        free(j->vuFaixa);
        memset(j, 0, sizeof(*j));
        return 0;
    }
    return 1;
}
/* (F5, etapa 8, BT3_VU1_DIRETO) a gravação grava os vértices e os índices da VU1 direto nos buffers do backend (vu_direto_liga):
   gsVuVerts e gsVuIdx não são do jogo de listas, e as listas deles não existem (soltas) */
static int sVuDir;
static void jogo_usa(int k) {
    sJogo = k;
    gsDraws = sJogos[k].draws;
    gsVerts = sJogos[k].verts;
    if (!sVuDir) {
        gsVuVerts = sJogos[k].vuVerts;
        gsVuIdx = sJogos[k].vuIdx;
    }
    gsVuUni = sJogos[k].vuUni;
    sVuFaixa = sJogos[k].vuFaixa;
}
/* (F5, etapa 8, gravação) O menor e o maior índice de um desenho da VU1, guardados quando a gravação gera os índices, para o
   vu_plano do backend não reler todos eles (uns 129 mil por quadro de luta no 360). Os três GsGpu_DrawVu* geram os índices de
   um trecho em ordem crescente (base + i + k, com i e k crescendo), então o menor é o primeiro do trecho e o maior o último;
   quando o trecho se junta ao desenho anterior (same_state), a faixa é a união das duas. Um desenho sem índices fica com a
   faixa vazia (menor 0xFFFFFFFF, maior 0), que não muda a união. A tabela é do jogo (sJogos), como as listas: o desenho lê a
   do retrato entregue e a gravação escreve na do outro. (BT3_VU1_DIRETO) O primeiro e o último índice do trecho vêm de quem
   os gerou (lo e hi), não relidos da lista: com a chave, ela fica em memória de escrita combinada, que a CPU lê devagar; o
   mesmo valor (o BT3_VU_PLANO_CONFERE confere a faixa contra os índices relidos). */
static void vu_faixa(uint32_t n, uint32_t lo, uint32_t hi, int junta) {
    if (junta) {
        if (sVuFaixa[2 * n] < lo) lo = sVuFaixa[2 * n];
        if (sVuFaixa[2 * n + 1] > hi) hi = sVuFaixa[2 * n + 1];
    }
    sVuFaixa[2 * n] = lo;
    sVuFaixa[2 * n + 1] = hi;
}
/* o primeiro e o último índice de um trecho cujos triângulos com a marca no terceiro vértice não saem (o GsGpu_DrawVu6 e os
   destroços do GsGpu_DrawVu0): o primeiro triângulo sem marca começa em base + i, o último acaba em base + i + 2. Lê a marca
   dos vértices de entrada (a memória da VU), não os índices gravados. Só se chama com algum triângulo gravado. */
static void vu_faixa_marcas(const float *v, uint32_t passo, uint32_t count, uint32_t base, uint32_t *lo, uint32_t *hi) {
    uint32_t i, flag;
    *lo = 0xFFFFFFFFu;
    *hi = 0;
    for (i = 0; i + 2 < count; i++) {
        memcpy(&flag, &v[(i + 2) * passo + 3], 4);
        if (!(flag & 0xFFFF)) {
            *lo = base + i;
            break;
        }
    }
    for (i = count - 2; i-- > 0;) {
        memcpy(&flag, &v[(i + 2) * passo + 3], 4);
        if (!(flag & 0xFFFF)) {
            *hi = base + i + 2;
            break;
        }
    }
}
#endif

#if defined(PORT_X360) && defined(BT3_GS_ESPERAS)
/* (BT3_VISTAS_UNICO=1, padrão 0; só com o BT3_VU1_DIRETO) Um lote da VU1 cujos vértices de entrada vieram da mesma origem
   na memória do jogo que os de um lote já gravado neste quadro (outra vista da tela dividida, ou a outra camada do toon)
   aponta o desenho para os vértices e os índices daquele (port/x360/include/vistas_unico.h; a origem: vu_origem.h no
   gs_vu1.c) e grava só o desenho e o uniforme dele (a câmera, os ossos, a luz, o contexto, a camada). Os shaders das três
   famílias (gs_d3d.hlsl: vs_vu0, vs_vu4, vs_vu6) leem do vértice só o que veio da origem (a posição com o peso ou o
   sinalizador, a normal ou a cor, o s e t) e tudo o que depende da vista do uniforme; os índices dependem só dos bytes
   (os sinalizadores) e da base. BT3_VISTAS_CONFERE=1: a conferência total, uma soma de todas as palavras de cada bloco, na
   gravação e em cada reaproveitamento, com as divergências contadas no diário (custa uma passada pelos vértices de todo
   lote: é de medida). Sem a chave nada daqui roda. */
#include "../../x360/include/vistas_unico.h"
const void *GsVu1_Origem(const void *p, uint32_t nq); /* gs_vu1.c */
void GsVu1_OrigemLiga(void);
void GsVu1_OrigemAtiva(int ativa);
static int sVistasSempre; /* (BT3_VISTAS_SEMPRE=1) ligado em todo quadro, não só nos divididos (vistas_unico.h) */
#define VISTAS_TAM 8192u /* vagas da tabela (uns 2 mil lotes distintos por quadro no Tag Team de quatro vistas, estimado) */
static VuVistas sVistas;
static int sVistasLiga;
static int sCcLiga; /* (BT3_CENARIO_CADEIA: uma corrida repetida pode apontar para índices de antes no quadro) */
static uint32_t sCcQuadros; /* (BT3_CENARIO_CADEIA) os quadros do trecho, para o diário */
static int sLcLiga; /* (BT3_LUTADOR_CADEIA: um lote repetido aponta para os índices da primeira emissão dele no quadro) */
static uint32_t sLcQuadros; /* (BT3_LUTADOR_CADEIA) os quadros do trecho, para o diário */
/* (o maior quadro do trecho: o que gravou e o que gravaria sem a chave; os vértices poupados do quadro em andamento, só da
   gravação: o diário, na thread do desenho, só lê e zera o maior) */
static uint32_t sVistasPoupQuadro, sVistasMaiorV, sVistasMaiorSem;
/* a decisão para os count vértices de entrada em vertices (a vu.mem), do tipo dado: a vaga a reaproveitar, ou NULL (e o
   que o vistas_grava pede depois da cópia) */
static const VvEntrada *vistas_decide(const float *vertices, uint32_t count, int tipo, const void **src, VvEntrada **vaga,
                                      uint64_t *soma) {
    uint32_t nq = count * (tipo == VV_TIPO_VU6 ? 4u : 3u);
    const VvEntrada *e;
    *src = NULL;
    *vaga = NULL;
    *soma = 0;
    if (!sVistasLiga || !sVistas.ativo) { /* (parado no quadro de uma vista só) */
        return NULL;
    }
    *src = GsVu1_Origem(vertices, nq);
    e = vv_decide(&sVistas, *src, vv_chave(nq, tipo), (const uint32_t *)vertices, nq * 4u, count, gsVuVerts, gsVuIdx,
                  gsVuVertCount, gsVuIdxCount, vaga, soma);
    if (e != NULL) {
        sVistasPoupQuadro += count;
    }
    return e;
}
/* depois da cópia de um lote que não reaproveitou: onde ele ficou (base, os índices, a faixa) */
static void vistas_grava(const float *vertices, uint32_t count, int tipo, const void *src, VvEntrada *vaga, uint64_t soma,
                         uint32_t base, uint32_t first, uint32_t icount, uint32_t lo, uint32_t hi) {
    uint32_t nq = count * (tipo == VV_TIPO_VU6 ? 4u : 3u);
    if (!sVistasLiga || !sVistas.ativo) {
        return;
    }
    vv_grava(&sVistas, vaga, src, vv_chave(nq, tipo), (const uint32_t *)vertices, nq * 4u, soma, base, first, icount, lo, hi,
             gsVuVertCount, gsVuIdxCount);
}
/* o desenho d só se junta ao anterior (vu_fecho) se os índices dele continuam os do anterior: com a chave, um lote
   reaproveitado aponta para índices de antes */
#define VISTAS_JUNTA(ant, d) ((!sVistasLiga && !sCcLiga && !sLcLiga) || vv_contiguo((ant)->first, (ant)->count, (d)->first))

/* (BT3_CENARIO_CONTINUA=1, padrão 0; port/x360/include/vu4_continua.h) O lote do cenário que continua o anterior: com a
   mesma entrada do estado, as mesmas constantes e o último desenho ainda sendo o dele, o GsGpu_DrawVu4 grava os índices e
   os vértices e os soma ao último desenho, sem o draw_state_vu, o uniforme e a comparação do fecho. BT3_CENARIO_CONFERE=1:
   no lote que continuaria, o caminho normal roda e confere a junção (as divergências contadas no diário). */
#include "../../x360/include/vu4_continua.h"
static V4Cont sCont;
static int sContLiga, sContConfere;
#endif

#ifdef PORT_X360
extern int gX360Log;
#endif

static uint64_t gpu_now(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000u + (uint64_t)ts.tv_nsec;
}

/* GS memory -> an RGBA texture, cached by TEX0 / TEXA and the content of the pages it occupies. */
typedef struct Tex {
    uint64_t tex0, texa;
    uint32_t gen;
    GsTex tex;
    unsigned last; /* frame last used */
    int replaced;  /* 1: texture pack, 2: vector menu labels, 3: packed shared glyphs */
    int battleText; /* the source texture has Battle font artwork, even with Original selected */
    uint32_t ow, oh, rw, rh; /* then: the original's size and the replacement's */
    uint32_t amax;           /* and the largest alpha byte of the original */
#ifdef BT3_GS_ESPERAS
    uint16_t orig; /* (BT3_TEX_ORIGEM) índice + 1 da vaga do cache pela origem; 0: o recurso é só desta entrada */
#endif
} Tex;
static Tex sTex[MAX_TEX];
static uint16_t sTexBucket[TEX_BUCKETS]; /* index + 1 of a cache entry, 0 = empty (open addressing) */
static Tex *sLast; /* the entry the previous lookup returned */
#ifdef BT3_GS_ESPERAS
static int sTexRapida = -1; /* BT3_TEX_RAPIDA (texture_get), lida uma vez */

/* (F5, etapa 8, texturas: docs/x360/plano/F5/08-gravacao.md, seção 26) O cache pela origem, BT3_TEX_ORIGEM=1 (lida uma vez;
   desligado por padrão). Na luta, uns 81% dos pixels decodificados eram imagens que o cache já tinha com outra chave: a
   página mudou sem mudar a textura (o gen é das páginas inteiras) ou a mesma imagem veio a outro endereço (outro TEX0).
   Uma vaga por recurso decodificado, com a chave do que a decodificação lê (Gs_TexOrigem: os blocos da textura e o 1 KB
   da paleta; mais o formato, o tbw, o tamanho, o formato da paleta e o TEXA) e quantas entradas do sTex apontam para o
   recurso. No erro do texture_get, se a chave já tem vaga, a entrada nova aponta para o mesmo recurso, sem decodificar
   nem criar. O recurso só é solto quando a última entrada sai (tex_solta, nas duas varreduras); o descarte do 360 só
   conta os bytes de um recurso que sai de fato. Desligado, nenhuma entrada tem vaga (orig 0) e tudo é como antes. */
typedef struct TexOrig {
    uint64_t hash, texa;
    uint32_t forma; /* psm | tbw << 6 | cpsm << 12 | log2 da largura << 16 | log2 da altura << 20 */
    uint32_t refs;  /* entradas do sTex com esta vaga; 0: vaga livre */
    uint32_t sai;   /* (GsDraw_X360Abre) quantas delas o descarte já escolheu */
    GsTex tex;
#if defined(BT3_GPU_FALSO)
    uint32_t *copia; /* (BT3_TEX_CONTA) os pixels decodificados, para a conferência de cada reuso */
#endif
} TexOrig;
static TexOrig sOrig[MAX_TEX]; /* (cada vaga em uso tem uma entrada ou mais: nunca mais vagas que entradas) */
static uint16_t sOrigBucket[TEX_BUCKETS]; /* índice + 1 de uma vaga, 0 = vazio; refeito quando uma vaga se solta */
static uint32_t sOrigLivre;               /* onde a busca por vaga livre recomeça */
static int sOrigMudou;                    /* uma vaga se soltou: o balde é refeito no fim da varredura */
static int sTexOrigem = -1;

static uint32_t orig_balde(uint64_t hash, uint32_t forma, uint64_t texa) {
    uint64_t h = (hash ^ ((uint64_t)forma << 21) ^ (texa * 0x9E3779B97F4A7C15ull)) * 0xD6E8FEB86659FD93ull;
    return (uint32_t)(h >> 40) & (TEX_BUCKETS - 1);
}

static void orig_insere(uint32_t k) {
    uint32_t h = orig_balde(sOrig[k].hash, sOrig[k].forma, sOrig[k].texa);
    while (sOrigBucket[h] != 0) {
        h = (h + 1) & (TEX_BUCKETS - 1);
    }
    sOrigBucket[h] = (uint16_t)(k + 1);
}

/* o balde sem as vagas soltas (no fim das varreduras do cache) */
static void orig_refaz(void) {
    uint32_t k;
    if (!sOrigMudou) {
        return;
    }
    sOrigMudou = 0;
    memset(sOrigBucket, 0, sizeof(sOrigBucket));
    for (k = 0; k < MAX_TEX; k++) {
        if (sOrig[k].refs != 0) {
            orig_insere(k);
        }
    }
}

/* a entrada sai do cache: o recurso é solto só se nenhuma outra aponta para ele */
static void tex_solta(const Tex *t) {
    if (t->orig != 0) {
        TexOrig *o = &sOrig[t->orig - 1];
        o->sai = 0;
        if (--o->refs != 0) {
            return;
        }
#if defined(BT3_GPU_FALSO)
        free(o->copia);
        o->copia = NULL;
#endif
        sOrigMudou = 1;
    }
    TEX_DESTROY(t->tex);
}
#define TEX_SOLTA(t) tex_solta(t)
#define ORIG_REFAZ() orig_refaz()
#else
#define TEX_SOLTA(t) TEX_DESTROY((t)->tex)
#define ORIG_REFAZ() ((void)0)
#endif

/* The 256-colour tables as textures, by hash of the palette entries they use (64 slots). (F5, docs/x360/plano/F5/09.md,
   "A correção da colisão das tabelas") Cada vaga guarda também as 256 cores (cor): a busca confere o conteúdo e não só o
   hash, porque duas tabelas podem ter o mesmo hash, e a busca só pelo hash devolvia a tabela de outro quadro (o brilho do
   Shenlong, 271 quadros de uma cena). serie muda a cada textura criada numa vaga (a memória do clut_texture). */
static struct { uint32_t hash, last, serie; GsTex tex; uint32_t cor[256]; } sCluts[MAX_CLUTS];
static uint32_t sClutSerie;

/* (F5, 09.md, "A correção da colisão das tabelas") Um passo do hash das cores das paletas e das tabelas: o FNV-1a de
   palavras de 32 bits seguido de um deslocamento. O FNV sozinho só leva uma diferença para os bits de cima, e as tabelas
   que mudam só no alfa (o byte de cima de cada palavra) davam hashes diferentes só nos 8 bits de cima: um par em 256
   colidia. O deslocamento traz a diferença de volta para os bits de baixo a cada passo; cada passo segue uma bijeção (duas
   tabelas que diferem numa palavra só nunca colidem). */
#define COR_MISTURA(h, c) ((h) = ((h) ^ (c)) * 16777619u, (h) ^= (h) >> 15)

static uint32_t tex_bucket(uint64_t t0, uint64_t texa, uint32_t gen) {
    uint64_t h = (t0 ^ (texa * 0x9E3779B97F4A7C15ull) ^ ((uint64_t)gen << 17)) * 0xD6E8FEB86659FD93ull;
    return (uint32_t)(h >> 40) & (TEX_BUCKETS - 1);
}

/* A hash of the palette entries a texture uses (16 or 256 at `cbp`), remembered until one of the palette's pages is
   written again. The page hashes are too coarse here: a page holds up to 32 palettes, and the game rewrites some
   of them every frame (lit palettes, the fighters' palettes painted for the see-through pass), which made every
   texture with a palette in the same page count as new and be decoded again, hundreds per frame on some stages. */
static uint32_t clut_hash(uint32_t cbp, uint32_t cpsm, uint32_t count) {
    static struct { uint32_t key, gen0, gen1, hash; } memo[1024];
    uint32_t key = cbp << 5 | cpsm << 1 | (count == 256), slot = (key * 2654435761u) >> 22, h = 2166136261u, i;
    uint32_t g0 = gGsPageGen[(cbp / 32) & 511], g1 = gGsPageGen[(cbp / 32 + 1) & 511];

#ifdef PORT_X360
    /* (BT3_ENVIO_ORIGEM, gs_core.c) a paleta com um conteúdo já hasheado: o mesmo hash sem as leituras */
    extern int Gs_EoClut(uint32_t cbp, uint32_t cpsm, uint32_t count, uint64_t *sig, uint32_t *h);
    extern void Gs_EoClutFim(uint64_t sig, uint32_t h);
    uint64_t eoSig;
    /* (BT3_CLUT_DIRETO, gs_core.c) as cores lidas direto da VRAM, com os ganchos uma vez por bloco */
    extern int Gs_ClutLe(uint32_t cbp, uint32_t cpsm, uint32_t count, uint32_t *cor, int *confere);
    extern void Gs_ClutConfere(uint32_t hDireto, uint32_t hVram);
    uint32_t cor[256], hd = 2166136261u;
    int direto = 0, confere = 0;
#endif

    if (memo[slot].key == key + 1 && memo[slot].gen0 == g0 && memo[slot].gen1 == g1) {
        return memo[slot].hash;
    }
#ifdef PORT_X360
    if (Gs_EoClut(cbp, cpsm, count, &eoSig, &h)) {
        memo[slot].key = key + 1;
        memo[slot].gen0 = g0;
        memo[slot].gen1 = g1;
        memo[slot].hash = h;
        return h;
    }
#endif
#ifdef PORT_X360
    if (Gs_ClutLe(cbp, cpsm, count, cor, &confere)) {
        for (i = 0; i < count; i++) {
            COR_MISTURA(hd, cor[i]);
        }
        direto = 1;
        if (!confere) {
            h = hd;
        }
    }
    if (!direto || confere) {
#endif
    for (i = 0; i < count; i++) {
#if defined(PORT_BIG_ENDIAN) || defined(BT3_TESTE_VU1)
        /* CLUT16 em CSM1: duas linhas de oito cores, como na decodificação. */
        COR_MISTURA(h, Gs_VramRead(cbp, 1, cpsm, count == 16 ? i & 7 : i & 15, count == 16 ? i >> 3 : i >> 4));
#else
        COR_MISTURA(h, Gs_VramRead(cbp, 1, cpsm, i & 15, i >> 4));
#endif
    }
#ifdef PORT_X360
    }
    if (direto && confere) {
        Gs_ClutConfere(hd, h);
    }
    Gs_EoClutFim(eoSig, h);
#endif
    memo[slot].key = key + 1;
    memo[slot].gen0 = g0;
    memo[slot].gen1 = g1;
    memo[slot].hash = h;
    return h;
}

#ifdef PORT_X360
/* (F5, etapa 1) O descarte por uso do 360. O backend (port/x360/src/gs/gs_d3d.cpp) conta os bytes reais e diz quanto
   falta para um pedido caber (piso de memória livre, teto das texturas); este cache é o dono das texturas, então é ele
   que descarta: as entradas usadas há mais tempo, nunca as dos dois últimos quadros (a lista em gravação só aponta
   para texturas com last == gGsFrame, e gGsFrame só avança depois do frameEnd). O recurso solto espera a GPU na cova
   do backend. Contrato de posse: docs/x360/plano/F5/01.md. */
uint32_t GsD3d_Falta(uint32_t w, uint32_t h, int modo);
uint32_t GsD3d_TexBytes(GsTex tex);
int GsD3d_Descartou(uint32_t w, uint32_t h, int modo, unsigned n, uint32_t bytes, unsigned idade, unsigned emUso);
void GsD3d_Branca(int motivo, uint32_t w, uint32_t h);
int GsD3d_TexNiveis(uint32_t tbp, uint32_t cbp, uint32_t psm, uint32_t bits, uint32_t tw, uint32_t th, int ctx);
static uint16_t sX360Ordem[MAX_TEX];
static unsigned char sX360Sai[MAX_TEX];

static int x360_mais_antiga(const void *a, const void *b) {
    unsigned la = sTex[*(const uint16_t *)a].last, lb = sTex[*(const uint16_t *)b].last;
    return la < lb ? -1 : la > lb ? 1 : 0;
}

/* modo 0: textura w x h; 1: alvo; 2: textura que o D3D recusou com o piso cumprido. 1: o pedido cabe. */
int GsDraw_X360Abre(uint32_t w, uint32_t h, int modo) {
    uint32_t falta = GsD3d_Falta(w, h, modo), soma = 0, i, n = 0, k;
    unsigned idade = 0;
    int m;

    if (falta == 0) {
        return 1;
    }
    for (i = 0; i < (uint32_t)gsTexCount; i++) {
        sX360Sai[i] = 0;
        if (sTex[i].last + 2 <= gGsFrame) {
            sX360Ordem[n++] = (uint16_t)i;
        }
    }
    qsort(sX360Ordem, n, sizeof(sX360Ordem[0]), x360_mais_antiga);
    for (k = 0; k < n && soma < falta; k++) {
        const Tex *e = &sTex[sX360Ordem[k]];
        sX360Sai[sX360Ordem[k]] = 1;
#ifdef BT3_GS_ESPERAS
        if (e->orig != 0 && ++sOrig[e->orig - 1].sai < sOrig[e->orig - 1].refs) {
            continue; /* (BT3_TEX_ORIGEM: o recurso segue com outra entrada, sair esta não libera nada) */
        }
#endif
        soma += GsD3d_TexBytes(e->tex);
    }
    if (k > 0) {
        idade = gGsFrame - sTex[sX360Ordem[k - 1]].last;
        /* fora do cache e do balde antes de soltar: nada fica apontando para o recurso */
        for (m = 0, i = 0; i < (uint32_t)gsTexCount; i++) {
            if (sX360Sai[i]) {
                TEX_SOLTA(&sTex[i]);
            } else {
                sTex[m++] = sTex[i];
            }
        }
        gsTexCount = m;
        sLast = NULL;
        memset(sTexBucket, 0, sizeof(sTexBucket));
        for (i = 0; i < (uint32_t)gsTexCount; i++) {
            uint32_t h2 = tex_bucket(sTex[i].tex0, sTex[i].texa, sTex[i].gen);
            while (sTexBucket[h2] != 0) {
                h2 = (h2 + 1) & (TEX_BUCKETS - 1);
            }
            sTexBucket[h2] = (uint16_t)(i + 1);
        }
        ORIG_REFAZ();
    }
    return GsD3d_Descartou(w, h, modo, k, soma, idade, (unsigned)gsTexCount - (n - k));
}
#endif

#if defined(PORT_BIG_ENDIAN) || defined(BT3_TESTE_VU1)
/* (F5, etapa 8, degrau 1) Quantas páginas de 8 KB, a partir de tbp / 32, a decodificação de uma textura pode ler: as do
   canto de baixo e da direita (a página só cresce com x e com y), mais a página a que um bloco do fim da última página
   da grade vaza quando tbp não começa numa página. É a conta do vram_rw (as mesmas expressões, em páginas): o laço de antes,
   `i <= pages` sobre o tamanho linear, hasheava uma página a mais (e, nos formatos de 8 e 4 bits dentro de 32, a menos). O
   `gen` do texture_get só precisa do conteúdo do que a decodificação lê. */
static uint32_t tex_pages(uint32_t tbp, uint32_t bw, uint32_t psm, uint32_t tw, uint32_t th) {
    uint32_t x = tw - 1, y = th - 1, grid;

    if ((psm & 0x30) == 0x30) {
        psm &= 0x0F;
    }
    if (bw == 0) {
        bw = 1;
    }
    switch (psm) {
    case 0x02: case 0x0A: grid = (y >> 6) * bw + (x >> 6); break;        /* 16 bits: páginas de 64 x 64 */
    case 0x13: grid = (y >> 6) * (bw >> 1) + (x >> 7); break;            /* 8 bits: 128 x 64 */
    case 0x14: grid = (y >> 7) * (bw >> 1) + (x >> 7); break;            /* 4 bits: 128 x 128 */
    default: grid = (y >> 5) * bw + (x >> 6); break;                     /* 32 bits e os que moram num pixel de 32: 64 x 32 */
    }
    return grid + ((tbp & 31) != 0) + 1;
}
#endif

#if defined(BT3_GS_ESPERAS) && defined(BT3_GPU_FALSO)
/* (F5, etapa 8, texturas; só nas builds --gpu do WSL) o arquivo do BT3_TEX_CONTA, aberto na primeira linha */
static FILE *tex_conta_arq(void) {
    static FILE *cf;
    if (cf == NULL) {
        cf = fopen(getenv("BT3_TEX_CONTA"), "w");
    }
    return cf;
}

/* a decodificação pixel a pixel do texture_get (o laço), para a conferência de um formato que o Gs_TexDecode não faz */
static void tex_laco(uint32_t *px, uint32_t tbp, uint32_t tbw, uint32_t psm, uint32_t tw, uint32_t th, uint32_t cbp, uint32_t cpsm,
                     uint32_t bits) {
    uint32_t x, y, c;
    for (y = 0; y < th; y++) {
        for (x = 0; x < tw; x++) {
            c = Gs_VramRead(tbp, tbw, psm, x, y);
            if (bits > 8) {
                c = Gs_Expand(c, psm);
            } else if (bits == 8) {
                c = (c & 0xE7) | ((c & 8) << 1) | ((c & 0x10) >> 1);
                c = Gs_Expand(Gs_VramRead(cbp, 1, cpsm, c & 15, c >> 4), cpsm);
            } else {
                c = Gs_Expand(Gs_VramRead(cbp, 1, cpsm, c & 7, c >> 3), cpsm);
            }
            px[y * tw + x] = c;
        }
    }
}

/* (seção 26) BT3_TEX_CONTA com o cache pela origem: uma linha "R" por reuso (o quadro, o tamanho, os formatos, a chave nova
   do cache, o hash do conteúdo de agora e a conferência: a textura decodificada agora contra os pixels guardados da vaga,
   1 iguais, 0 diferentes, 3 sem a cópia) */
static void tex_conta_reuso(const TexOrig *o, uint64_t t0, uint64_t texa, uint32_t gen, uint32_t tbp, uint32_t tbw, uint32_t psm,
                            uint32_t tw, uint32_t th, uint32_t cbp, uint32_t cpsm, uint32_t bits) {
    FILE *cf;
    uint32_t *px2, k;
    uint64_t ch = 1469598103934665603ull;
    int igual = 3;
    if (getenv("BT3_TEX_CONTA") == NULL || (cf = tex_conta_arq()) == NULL) {
        return;
    }
    px2 = malloc((size_t)tw * th * 4);
    if (px2 == NULL) {
        return;
    }
    if (!Gs_TexDecode(px2, tbp, tbw, psm, tw, th, cbp, cpsm)) {
        tex_laco(px2, tbp, tbw, psm, tw, th, cbp, cpsm, bits);
    }
    for (k = 0; k < tw * th; k++) {
        ch = (ch ^ px2[k]) * 1099511628211ull;
    }
    if (o->copia != NULL) {
        igual = memcmp(o->copia, px2, (size_t)tw * th * 4) == 0;
    }
    free(px2);
    fprintf(cf, "R %u %u %u %x %x %llx %llx %x %llx %d\n", (unsigned)gGsFrame, (unsigned)tw, (unsigned)th, (unsigned)psm, (unsigned)cpsm,
            (unsigned long long)t0, (unsigned long long)texa, (unsigned)gen, (unsigned long long)ch, igual);
    fflush(cf);
}
#endif

#ifdef PORT_BIG_ENDIAN
#include "../../../include/menu/tbo_art.h"
static GsTex tbo_texture(uint32_t id) { (void)id; return gsWhite; }
#else
/* Tenkaichi Budokai Online: its pictures (include/menu/tbo_art.h). The game draws one as a sprite whose TEX0 has the
   reserved format TBO_PSM and the picture's number in CBP (src/menu/port_tbo.c); it is read from tbo/ui/<name>.png
   next to the program the first time and kept, at the PNG's own size, so it is drawn at full resolution and in the
   game's own order. */
#include "../../../include/menu/tbo_art.h"
#define TBO_NAME(id, name) name,
static const char *const kTboNames[TBO_ART_COUNT] = {TBO_ART_LIST(TBO_NAME)};
#undef TBO_NAME
static GsTex sTboTex[TBO_ART_COUNT];
static unsigned char sTboMissing[TBO_ART_COUNT]; /* not found or not readable: not looked for again */
static GsTex sLangTex[3];
static unsigned char sLangMissing[3];

/* Makes a texture of RGBA pixels (the GS's alpha) with its smaller copies, each half the one before, averaged by
   2 x 2: these pictures are mostly shown smaller than they are (letters, the crest), and one sample of the full
   picture per pixel shimmers. Takes `px`; 0 if no texture could be had. */
static GsTex tbo_upload(uint32_t *px, uint32_t w, uint32_t h) {
    uint32_t *lv[12];
    uint32_t lw[12], lh[12], x, y;
    int levels = 1, k;
    GsTex tex;

    lv[0] = px;
    lw[0] = w;
    lh[0] = h;
    while (px != NULL && levels < 12 && (lw[levels - 1] > 1 || lh[levels - 1] > 1)) {
        uint32_t pw = lw[levels - 1], ph = lh[levels - 1], nw = pw > 1 ? pw / 2 : 1, nh = ph > 1 ? ph / 2 : 1;
        uint32_t *src = lv[levels - 1], *dst = malloc((size_t)nw * nh * 4);
        if (dst == NULL) {
            break;
        }
        for (y = 0; y < nh; y++) {
            for (x = 0; x < nw; x++) {
                uint32_t x0 = x * 2 < pw ? x * 2 : pw - 1, x1 = x * 2 + 1 < pw ? x * 2 + 1 : pw - 1;
                uint32_t y0 = y * 2 < ph ? y * 2 : ph - 1, y1 = y * 2 + 1 < ph ? y * 2 + 1 : ph - 1;
                uint32_t c[4] = {src[y0 * pw + x0], src[y0 * pw + x1], src[y1 * pw + x0], src[y1 * pw + x1]}, out = 0, ch;
                uint32_t aw = 0;
                for (k = 0; k < 4; k++) {
                    aw += c[k] >> 24;
                }
                for (ch = 0; ch < 24; ch += 8) { /* colour weighted by alpha: no dark rims round what is cut out */
                    uint32_t sum = 0;
                    for (k = 0; k < 4; k++) {
                        sum += ((c[k] >> ch) & 0xFF) * ((c[k] >> 24) + (aw == 0 ? 1 : 0));
                    }
                    out |= (aw != 0 ? sum / aw : sum / 4) << ch;
                }
                dst[y * nw + x] = out | ((aw + 2) / 4) << 24;
            }
        }
        lv[levels] = dst;
        lw[levels] = nw;
        lh[levels] = nh;
        levels++;
    }
    if (px != NULL && sBackend->texSlotsLeft() < levels) {
        for (k = 1; k < levels; k++) {
            free(lv[k]);
        }
        levels = 1;
    }
    tex = px != NULL ? sBackend->texCreate(w, h, GS_TEXFMT_RGBA8, levels) : 0;
    if (tex == 0) {
        for (k = 0; k < levels; k++) {
            free(lv[k]);
        }
        return 0;
    }
    for (k = 0; k < levels; k++) {
        sBackend->texUpload(tex, k, lw[k], lh[k], GS_TEXFMT_RGBA8, lv[k], lw[k] * lh[k] * 4);
    }
    return tex;
}

/* The lines of letters (gs/tbo_text.c): each place's texture and what it shows; a texture drawn in this frame is
   kept until the next (the line changed under it: the old one is shown once more). */
extern uint32_t TboText_Version(uint32_t id);
extern uint32_t *TboText_Pixels(uint32_t id, uint32_t *version, uint32_t *w, uint32_t *h);
static struct {
    GsTex tex;
    uint32_t version, frame;
} sTboText[TBO_TEXT_SLOTS];

static GsTex tbo_text_texture(uint32_t id) {
    uint32_t slot = id - TBO_TEXT_BASE, version = TboText_Version(id), w, h, *px;
    GsTex tex;

    if (sTboText[slot].tex != 0 && (sTboText[slot].version == version || sTboText[slot].frame == gGsFrame)) {
        sTboText[slot].frame = gGsFrame;
        return sTboText[slot].tex;
    }
    if (sBackend->texSlotsLeft() <= 0) {
        return sTboText[slot].tex != 0 ? sTboText[slot].tex : gsWhite;
    }
    px = TboText_Pixels(id, &version, &w, &h);
    tex = px != NULL ? tbo_upload(px, w, h) : 0;
    if (tex == 0) {
        return sTboText[slot].tex != 0 ? sTboText[slot].tex : gsWhite;
    }
    if (sTboText[slot].tex != 0) {
        sBackend->texDestroy(sTboText[slot].tex);
    }
    sTboText[slot].tex = tex;
    sTboText[slot].version = version;
    sTboText[slot].frame = gGsFrame;
    return tex;
}

static GsTex tbo_texture(uint32_t id) {
    char path[1024] = {0};
    SDL_Surface *png, *rgba;
    uint32_t *px, w, h, x, y;
    GsTex tex;
    const char *base;
    GsTex *cached;
    unsigned char *missing;
    int languageArt = id >= TBO_LANG_BG && id <= TBO_LANG_ARROW_RIGHT;

    if (id >= TBO_TEXT_BASE && id < TBO_TEXT_BASE + TBO_TEXT_SLOTS) {
        return tbo_text_texture(id);
    }
    if (id >= TBO_ART_COUNT && !languageArt) {
        return gsWhite;
    }
    cached = languageArt ? &sLangTex[id - TBO_LANG_BG] : &sTboTex[id];
    missing = languageArt ? &sLangMissing[id - TBO_LANG_BG] : &sTboMissing[id];
    if (*missing) return gsWhite;
    if (*cached != 0) {
        return *cached;
    }
    if (sBackend->texSlotsLeft() <= 0) {
        return gsWhite; /* (no room this frame: the next one tries again) */
    }
    if (languageArt) {
        png = MenuTranslation_ArtPath((int)id, path, sizeof(path)) ? SDL_LoadPNG(path) : NULL;
    } else {
        base = SDL_GetBasePath();
        snprintf(path, sizeof(path), "%stbo/ui/%s.png", base != NULL ? base : "", kTboNames[id]);
        png = SDL_LoadPNG(path);
        if (png == NULL) {
            snprintf(path, sizeof(path), "tbo/ui/%s.png", kTboNames[id]);
            png = SDL_LoadPNG(path);
        }
        if (png == NULL) { /* a source checkout: the pictures where they are kept (port/tbo/ui) */
            snprintf(path, sizeof(path), "port/tbo/ui/%s.png", kTboNames[id]);
            png = SDL_LoadPNG(path);
        }
    }
    rgba = png != NULL ? SDL_ConvertSurface(png, SDL_PIXELFORMAT_RGBA32) : NULL;
    if (png != NULL) {
        SDL_DestroySurface(png);
    }
    if (rgba == NULL) {
        fprintf(stderr, "bt3: artwork: cannot read %s\n", path);
        *missing = 1;
        return gsWhite;
    }
    w = (uint32_t)rgba->w;
    h = (uint32_t)rgba->h;
    px = malloc((size_t)w * h * 4);
    for (y = 0; px != NULL && y < h; y++) {
        const uint8_t *row = (const uint8_t *)rgba->pixels + (size_t)y * rgba->pitch;
        for (x = 0; x < w; x++) {
            const uint8_t *c = row + x * 4;
            uint32_t imageAlpha = c[3];
            uint32_t a;
            /* These arrow PNGs use 127 for their solid pixels. Preserve the antialiased edge while
               bringing the chevron itself up to full opacity over the green selection bar. */
            if (languageArt && id != TBO_LANG_BG) {
                imageAlpha = imageAlpha * 2 > 255 ? 255 : imageAlpha * 2;
            }
            a = (imageAlpha * 128 + 127) / 255; /* the GS's alpha: 0x80 is opaque */
            px[y * w + x] = (uint32_t)c[0] | ((uint32_t)c[1] << 8) | ((uint32_t)c[2] << 16) | (a << 24);
            /* the window: its inside is bands of two teals, which fall anywhere under the lines at the sizes it is
               drawn (src/menu/port_tbo.c, Tb_Panel). Every teal pixel is the darker one; the frame (grey, nearly
               black) is not teal and stays, its round corners with it. */
            if (id == TBO_KIT_WINDOW && c[3] == 255 && c[0] < 60 && c[1] >= 60 && c[1] <= 125 && c[2] + 10 >= c[1] && c[2] <= c[1] + 15) {
                px[y * w + x] = 27u | (86u << 8) | (92u << 16) | (a << 24);
            }
        }
    }
    SDL_DestroySurface(rgba);
    tex = tbo_upload(px, w, h);
    if (tex == 0) {
        return gsWhite;
    }
    *cached = tex;
    fprintf(stderr, "bt3: artwork: %s (%ux%u)\n", path, (unsigned)w, (unsigned)h);
    return tex;
}

#endif
/* GS memory -> an RGBA texture for the current TEX0 (alpha as stored: 0x80 is opaque). The back end makes
   the texture and takes the decoded pixels (freed after it has uploaded them). */
static GsTex texture_get(int ctx) {
    uint64_t t0 = gGs.tex0[ctx] & 0x1FFFFFFFFFFFFFFFull, texa = gGs.texa;
    uint32_t tbp = t0 & 0x3FFF, tbw = (t0 >> 14) & 0x3F, psm = (t0 >> 20) & 0x3F, tw = 1u << ((t0 >> 26) & 15), th = 1u << ((t0 >> 30) & 15);
    uint32_t cbp = (t0 >> 37) & 0x3FFF, cpsm = (t0 >> 51) & 15;
    uint32_t bits = (uint32_t)Gs_PsmBits(psm), gen = 0, pages, i, x, y, *px;
    Tex *t;
    uint64_t tex_t0;
    TexPackImage pack;
    uint32_t packMaxAlpha = 255, rw = tw, rh = th;
    int packFormat = GS_TEXFMT_RGBA8, replaced = 0, menuText = 0, sharedText = 0, battleText = 0;
#ifdef BT3_GS_ESPERAS
    int feito, oCalc = 0;
    uint64_t oHash = 0, oTexa = 0;
    uint32_t oForma = 0;
#endif

    if (tw > 1024) { tw = 1024; }
    if (th > 1024) { th = 1024; }
    rw = tw; rh = th;
    pages = ((tbw ? tbw : 1) * 64 * th * (bits == 24 ? 32 : bits) / 8 + 8191) / 8192;
#if defined(PORT_BIG_ENDIAN) || defined(BT3_TESTE_VU1)
    /* (F5, etapa 8) `gen` depende só de t0 e do conteúdo da VRAM, e o conteúdo só muda quando uma gGsPageGen muda
       (todo lugar que a muda sobe gGsPageEpoch). Um desenho da VU1 pede a mesma textura que o anterior, ou uma das
       poucas da luta, centenas de vezes entre dois envios: o resultado do laço abaixo fica numa tabela por t0 e vale
       enquanto a época for a mesma. É o mesmo número que o laço dá, sem pedir o hash de cada página a cada desenho. */
    {
        static struct { uint64_t t0; uint32_t epoch, gen; } memo[16];
        uint32_t m = ((uint32_t)(t0 ^ (t0 >> 29) ^ (t0 >> 47)) * 2654435761u) >> 28;
        if (memo[m].epoch == gGsPageEpoch + 1 && memo[m].t0 == t0) {
            gen = memo[m].gen;
        } else {
            pages = tex_pages(tbp, tbw, psm, tw, th);
            for (i = 0; i < pages; i++) {
                gen = (gen ^ Gs_PageHash(tbp / 32 + i)) * 16777619u + i;
            }
            if (bits <= 8) {
                gen = (gen ^ clut_hash(cbp, cpsm, bits == 8 ? 256 : 16)) * 16777619u;
            }
            memo[m].t0 = t0;
            memo[m].epoch = gGsPageEpoch + 1;
            memo[m].gen = gen;
        }
    }
#else
    /* `gen` identifies the CONTENT: a hash over the pages the texture and its palette occupy */
    for (i = 0; i <= pages; i++) {
        gen = (gen ^ Gs_PageHash(tbp / 32 + i)) * 16777619u + i;
    }
    if (bits <= 8) {
        gen = (gen ^ clut_hash(cbp, cpsm, bits == 8 ? 256 : 16)) * 16777619u;
    }
#endif
#ifdef PORT_BIG_ENDIAN
#else
    /* Font replacements follow their settings and resolution. A new label catalog also refreshes cached Battle
       texture identities when the artwork is still on "Original". */
    gen ^= MenuText_TexKey((int)tw, (int)th, bits <= 8, (int)tbp, (int)cbp, MenuText_RasterScale(SCALE));
    gen ^= bits <= 8 ? MenuLabels_ArtKey() : 0; /* the chosen language's menu art ready: decoded again */
#endif
    if (sTexPackOn && TexPack_Count() != 0) {
        gen ^= 0x5BD1E995u; /* with the pack and without it are different textures: switching it takes effect at once */
    }
    if (sLast != NULL && sLast->tex0 == t0 && sLast->texa == texa && sLast->gen == gen) {
        sLast->last = gGsFrame;
        return sLast->tex; /* the common case: the same texture as the previous primitive */
    }
    {
        uint32_t h = tex_bucket(t0, texa, gen);
        while (sTexBucket[h] != 0) {
            Tex *c = &sTex[sTexBucket[h] - 1];
            if (c->tex0 == t0 && c->texa == texa && c->gen == gen) {
                c->last = gGsFrame;
                sLast = c;
                return c->tex;
            }
            h = (h + 1) & (TEX_BUCKETS - 1);
        }
    }
#ifdef PORT_X360
    if (!GsDraw_X360Abre(tw, th, 0)) {
        GsD3d_Branca(1, tw, th);
        return gsWhite;
    }
#else
    if (sBackend->texSlotsLeft() <= 0) {
        return gsWhite;
    }
#endif
#if defined(BT3_GS_ESPERAS) && defined(BT3_GPU_FALSO)
    /* (degrau 2, etapa 3, só nas builds --gpu do WSL) BT3_GS_TEX_MAX=N: o cache "cheio" com N texturas, para a varredura
       soltar texturas do quadro anterior, as que o desenho ainda pode estar desenhando (a prova da fila de liberação) */
    static int texMax;
    if (texMax == 0) {
        texMax = getenv("BT3_GS_TEX_MAX") != NULL ? atoi(getenv("BT3_GS_TEX_MAX")) : MAX_TEX;
        texMax = texMax < 64 ? 64 : texMax > MAX_TEX ? MAX_TEX : texMax;
    }
#define TEX_CHEIO (gsTexCount >= texMax)
#else
#define TEX_CHEIO (gsTexCount == MAX_TEX)
#endif
    if (TEX_CHEIO) {
        /* full: drop everything not used for two seconds (or, failing that, not used this frame) in one sweep */
        unsigned keep = gGsFrame > 120 ? gGsFrame - 120 : 0;
        int pass, n;
        for (pass = 0; pass < 2 && TEX_CHEIO; pass++, keep = gGsFrame) {
            for (n = 0, i = 0; i < (uint32_t)gsTexCount; i++) {
                if (sTex[i].last >= keep) {
                    sTex[n++] = sTex[i];
                } else {
                    TEX_SOLTA(&sTex[i]);
                }
            }
            gsTexCount = n;
        }
        sLast = NULL;
        memset(sTexBucket, 0, sizeof(sTexBucket));
        for (i = 0; i < (uint32_t)gsTexCount; i++) {
            uint32_t h = tex_bucket(sTex[i].tex0, sTex[i].texa, sTex[i].gen);
            while (sTexBucket[h] != 0) {
                h = (h + 1) & (TEX_BUCKETS - 1);
            }
            sTexBucket[h] = (uint16_t)(i + 1);
        }
        ORIG_REFAZ();
        if (gsTexCount == MAX_TEX) {
#ifdef PORT_X360
            GsD3d_Branca(2, tw, th);
#endif
            return gsWhite; /* this one frame uses more textures than the cache holds */
        }
    }
#ifdef PORT_X360
    tex_t0 = (gX360Log ? gpu_now() : 0);
#else
    tex_t0 = gpu_now();
#endif
#ifdef BT3_GS_ESPERAS
    /* (seção 26) o cache pela origem: a mesma imagem já decodificada com outra chave (outro gen ou outro TEX0) dá o mesmo
       recurso, sem decodificar nem criar (o tempo do hash conta como o da decodificação). Fora com um pacote de texturas. */
    if (sTexOrigem < 0) {
#ifdef PORT_X360
        sTexOrigem = getenv("BT3_TEX_ORIGEM") == NULL || atoi(getenv("BT3_TEX_ORIGEM")) != 0; /* (ligado no 360 desde 27/10) */
#else
        sTexOrigem = getenv("BT3_TEX_ORIGEM") != NULL && atoi(getenv("BT3_TEX_ORIGEM")) != 0;
#endif
    }
    if (sTexOrigem && !(sTexPackOn && TexPack_Count() != 0)) {
        uint32_t h;
        oHash = Gs_TexOrigem(tbp, tbw, psm, tw, th, cbp, cpsm, bits == 8 ? 256 : bits == 4 ? 16 : 0);
        oForma = psm | tbw << 6 | (bits <= 8 ? cpsm : 0) << 12 | (uint32_t)((t0 >> 26) & 15) << 16 | (uint32_t)((t0 >> 30) & 15) << 20;
        /* o TEXA só entra quando o Gs_Expand o lê: as cores que não são de 32 bits (o Blast 2 volta com outro TEXA e a
           paleta de 32 bits, a mesma decodificação) */
        oTexa = (bits <= 8 ? cpsm != 0 : (psm & 0x0F) != 0) ? texa : 0;
        oCalc = 1;
        h = orig_balde(oHash, oForma, oTexa);
        while (sOrigBucket[h] != 0) {
            TexOrig *o = &sOrig[sOrigBucket[h] - 1];
            if (o->refs != 0 && o->hash == oHash && o->forma == oForma && o->texa == oTexa) {
                t = &sTex[gsTexCount];
                t->tex = o->tex;
                t->orig = (uint16_t)(o - sOrig + 1);
                o->refs++;
                gsTexCount++;
                h = tex_bucket(t0, texa, gen);
                while (sTexBucket[h] != 0) {
                    h = (h + 1) & (TEX_BUCKETS - 1);
                }
                sTexBucket[h] = (uint16_t)gsTexCount;
                sLast = t;
                t->tex0 = t0;
                t->texa = texa;
                t->gen = gen;
                t->last = gGsFrame;
                t->replaced = 0;
                t->ow = t->rw = tw;
                t->oh = t->rh = th;
                t->amax = 255u;
#if defined(BT3_GPU_FALSO)
                tex_conta_reuso(o, t0, texa, gen, tbp, tbw, psm, tw, th, cbp, cpsm, bits);
#endif
                {
#ifdef PORT_X360
                    uint64_t d_ = (gX360Log ? gpu_now() - tex_t0 : 0);
#else
                    uint64_t d_ = gpu_now() - tex_t0;
#endif
                    gGpuTexNs += d_;
#ifdef PORT_X360
                    gPicosTexNs += d_;
#endif
                }
                return t->tex;
            }
            h = (h + 1) & (TEX_BUCKETS - 1);
        }
    }
#endif
    /* a texture pack's replacement for this texture, if there is one (gs_texpack.c) */
    if (sTexPackOn && TexPack_Count() != 0) {
        const char *path = TexPack_Lookup(tbp, tbw, psm, tw, th, (uint32_t)((t0 >> 34) & 1), cbp, cpsm, &packMaxAlpha);
        if (path != NULL && TexPack_Load(path, &pack)) {
            packFormat = pack.format & 3;
            if (sBackend->texSlotsLeft() >= pack.levels) {
                replaced = 1;
                gGpuTexReplaced++;
                rw = pack.w;
                rh = pack.h;
            } else {
                TexPack_Free(&pack);
            }
        }
    }
#ifdef PORT_BIG_ENDIAN
    px = replaced ? NULL : malloc((size_t)tw * th * 4);
#ifdef BT3_GS_ESPERAS
    /* (F5, etapa 8, texturas: 08-gravacao.md, seção 17) a decodificação por linha do gs_core.c (Gs_TexDecode), os
       mesmos pixels, ligada por padrão desde a rodada do console de 22/10; BT3_TEX_RAPIDA=0, ou num formato que ela
       não faz, o laço abaixo */
    if (sTexRapida < 0) {
        sTexRapida = getenv("BT3_TEX_RAPIDA") == NULL || atoi(getenv("BT3_TEX_RAPIDA")) != 0;
    }
    feito = replaced || (sTexRapida && px != NULL && Gs_TexDecode(px, tbp, tbw, psm, tw, th, cbp, cpsm));
#define TEX_LACO !feito
#else
#define TEX_LACO !replaced
#endif
    for (y = 0; TEX_LACO && y < th; y++) {
#else
    /* A texture pack still uses the game's source pixels to identify Battle text for widescreen geometry. */
    px = !replaced || MenuText_MayHaveBattleTexture((int)tw, (int)th, bits <= 8) ?
         malloc((size_t)tw * th * 4) : NULL;
    if (!replaced && px == NULL) { return gsWhite; }
    for (y = 0; px != NULL && y < th; y++) {
#endif
        for (x = 0; x < tw; x++) {
            uint32_t c = Gs_VramRead(tbp, tbw, psm, x, y), a;
            if (bits > 8) {
                c = Gs_Expand(c, psm);
            } else if (bits == 8) {
                c = (c & 0xE7) | ((c & 8) << 1) | ((c & 0x10) >> 1);
                c = Gs_Expand(Gs_VramRead(cbp, 1, cpsm, c & 15, c >> 4), cpsm);
            } else {
                c = Gs_Expand(Gs_VramRead(cbp, 1, cpsm, c & 7, c >> 3), cpsm);
            }
            (void)a; /* alpha is kept as the GS has it (0x80 = opaque, up to 0xFF): the shader rescales it. Values
                        above 0x80 matter: the see-through pass gives palettes alpha 0xF9 to write an id */
            px[y * tw + x] = c;
        }
    }
#ifdef PORT_BIG_ENDIAN
#else
    if (px != NULL && !replaced && bits <= 8) {
        MenuLabels_ArtSwap((unsigned char *)px, (int)tw, (int)th); /* the European picture, in the chosen language */
    }
    if (px != NULL) {
        battleText = MenuText_IsBattleTexture((const uint8_t *)px, (int)tw, (int)th, bits <= 8);
    }
    if (replaced) {
        free(px);
        px = NULL;
    }
    if (!replaced && px != NULL) {
        int mw, mh;
        uint64_t font_t0 = gpu_now();
        int textScale = MenuText_RasterScale(SCALE);
        uint8_t *text = MenuText_RenderGlyphs((uint8_t *)px, (int)tw, (int)th, (int)tbp, (int)cbp, textScale, &mw, &mh);
        sharedText = text != NULL;
        if (text == NULL) { text = MenuText_Render((uint8_t *)px, (int)tw, (int)th, bits <= 8, textScale, &mw, &mh); }
        if (text != NULL) {
            free(px);
            px = (uint32_t *)text;
            rw = (uint32_t)mw; rh = (uint32_t)mh;
            menuText = 1;
        }
        if (getenv("BT3_FONT_LOG") != NULL) { /* what a font setting costs: every decoded texture, and the time the text took */
            fprintf(stderr, "font: frame %u: %ux%u %s %.3f ms\n", gGsFrame, (unsigned)tw, (unsigned)th, text != NULL ? "drawn" : "left",
                    (double)(gpu_now() - font_t0) / 1e6);
        }
    }
#endif
#undef TEX_LACO
#if defined(BT3_GS_ESPERAS) && defined(BT3_GPU_FALSO)
    /* (F5, etapa 8, texturas; só nas builds --gpu do WSL) BT3_TEX_CONTA=arquivo: uma linha por textura decodificada, com
       o quadro, o tamanho, os formatos, a chave do cache (TEX0, TEXA, gen), um hash do conteúdo decodificado, o tempo da
       decodificação e a conferência da decodificação por linha (Gs_TexDecode refeita noutro buffer: 1 os mesmos pixels,
       0 diferentes, 2 formato que ela não faz). O tex_conta.py separa a primeira vez das redecodificações. */
    if (!replaced && px != NULL && getenv("BT3_TEX_CONTA") != NULL) {
        FILE *cf = tex_conta_arq();
#ifdef PORT_X360
        uint64_t ch = 1469598103934665603ull, ns = (gX360Log ? gpu_now() - tex_t0 : 0);
#else
        uint64_t ch = 1469598103934665603ull, ns = gpu_now() - tex_t0;
#endif
        uint32_t k, *px2 = malloc((size_t)tw * th * 4);
        int igual = 2;
        for (k = 0; k < tw * th; k++) {
            ch = (ch ^ px[k]) * 1099511628211ull;
        }
        if (px2 != NULL && Gs_TexDecode(px2, tbp, tbw, psm, tw, th, cbp, cpsm)) {
            igual = memcmp(px, px2, (size_t)tw * th * 4) == 0;
        }
        free(px2);
        if (cf != NULL) {
            fprintf(cf, "%u %u %u %x %x %llx %llx %x %llx %llu %d\n", (unsigned)gGsFrame, (unsigned)tw, (unsigned)th, (unsigned)psm,
                    (unsigned)cpsm, (unsigned long long)t0, (unsigned long long)texa, (unsigned)gen, (unsigned long long)ch,
                    (unsigned long long)ns, igual);
            fflush(cf);
        }
    }
#endif
#ifdef PORT_X360
    {   /* (picos: a decodificação do quadro, gs_internal.h) */
        uint64_t d_ = (gX360Log ? gpu_now() - tex_t0 : 0);
        gGpuTexNs += d_;
        gPicosTexNs += d_;
    }
#else
    gGpuTexNs += gpu_now() - tex_t0;
#endif
#ifdef PORT_X360
    {
        /* o D3D recusou com o piso cumprido: descarta mais e tenta uma vez de novo (o descarte muda sTex: só depois
           pega a vaga). (BT3_MIPMAP_LUTADOR, 06/11) O backend diz se a textura pode ganhar o mipmap gerado: 1 pode
           (pelo tamanho), 0 só o nível 0 (as dos lutadores, pelo bloco onde o jogo as põe). */
        int niveis = replaced ? 1 : GsD3d_TexNiveis(tbp, cbp, psm, bits, tw, th, ctx);
        GsTex nova = replaced ? sBackend->texCreate(rw, rh, packFormat, pack.levels) : sBackend->texCreate(tw, th, GS_TEXFMT_RGBA8, niveis);
        if (nova == 0 && !replaced && GsDraw_X360Abre(tw, th, 2)) {
            nova = sBackend->texCreate(tw, th, GS_TEXFMT_RGBA8, niveis);
        }
        if (nova == 0) {
            GsD3d_Branca(3, tw, th);
        }
        t = &sTex[gsTexCount];
        t->tex = nova;
    }
#else
    t = &sTex[gsTexCount];
    t->tex = replaced ? sBackend->texCreate(rw, rh, packFormat, pack.levels) : sBackend->texCreate(rw, rh, GS_TEXFMT_RGBA8, 1);
#endif
    if (t->tex == 0) {
        free(px);
        if (replaced) {
            TexPack_Free(&pack);
        }
        return gsWhite;
    }
#ifdef BT3_GS_ESPERAS
    t->orig = 0;
    if (oCalc && !replaced) { /* (seção 26) a vaga do recurso novo */
        uint32_t k = sOrigLivre;
        while (sOrig[k].refs != 0) {
            k = (k + 1) % MAX_TEX;
        }
        sOrigLivre = (k + 1) % MAX_TEX;
        sOrig[k].hash = oHash;
        sOrig[k].forma = oForma;
        sOrig[k].texa = oTexa;
        sOrig[k].refs = 1;
        sOrig[k].sai = 0;
        sOrig[k].tex = t->tex;
#if defined(BT3_GPU_FALSO)
        if (getenv("BT3_TEX_CONTA") != NULL && px != NULL) {
            sOrig[k].copia = malloc((size_t)tw * th * 4);
            if (sOrig[k].copia != NULL) {
                memcpy(sOrig[k].copia, px, (size_t)tw * th * 4);
            }
        }
#endif
        orig_insere(k);
        t->orig = (uint16_t)(k + 1);
    }
#endif
    if (replaced) {
        int level;
        for (level = 0; level < pack.levels; level++) {
            uint32_t lw = pack.w >> level ? pack.w >> level : 1, lh = pack.h >> level ? pack.h >> level : 1;
            void *buf = malloc(pack.bytes[level]);
            memcpy(buf, pack.data[level], pack.bytes[level]);
            sBackend->texUpload(t->tex, level, lw, lh, packFormat, buf, pack.bytes[level]);
        }
        TexPack_Free(&pack);
    } else {
        if (getenv("BT3_TEX_DUMP") != NULL) { /* every texture as it is decoded, raw RGBA with a small header (looking at the game's art) */
            static unsigned n;
            char name[600];
            FILE *df;
            snprintf(name, sizeof(name), "%s/tex_%05u_f%06u_%ux%u.rgba", getenv("BT3_TEX_DUMP"), n++, gGsFrame, (unsigned)rw, (unsigned)rh);
            df = fopen(name, "wb");
            if (df != NULL) {
                fwrite(px, 1, (size_t)rw * rh * 4, df);
                fclose(df);
            }
        }
        sBackend->texUpload(t->tex, 0, rw, rh, GS_TEXFMT_RGBA8, px, rw * rh * 4);
    }
    gsTexCount++;
    {
        uint32_t h = tex_bucket(t0, texa, gen);
        while (sTexBucket[h] != 0) {
            h = (h + 1) & (TEX_BUCKETS - 1);
        }
        sTexBucket[h] = (uint16_t)gsTexCount;
    }
    gGpuNewTex++;
    gGpuNewTexPixels += rw * rh;
#ifdef PORT_X360
    gPicosTexN++;
    gPicosTexPx += tw * th;
#endif
    sLast = t;
    t->tex0 = t0;
    t->texa = texa;
    t->gen = gen;
    t->last = gGsFrame;
    t->replaced = replaced ? 1 : sharedText ? 3 : menuText ? 2 : 0;
    t->battleText = battleText;
    t->ow = tw;
    t->oh = th;
    t->rw = rw;
    t->rh = rh;
    t->amax = replaced ? packMaxAlpha : 255u;
    return t->tex;
}

/* A 256-colour table at `cbp` (32-bit, the GS's index order undone) as a 256 x 1 texture; alpha as stored. */
static GsTex clut_texture(uint32_t cbp) {
    uint32_t px[256], hash = 2166136261u, i;
    GsTex tex;
    uint32_t *upload;
    int k, old = 0;
#ifdef BT3_GS_ESPERAS
    /* (F5, etapa 8, gravação) A vaga achada, lembrada por cbp e pela geração das duas páginas que a tabela ocupa (a mesma
       regra do clut_hash: 16 x 16 pixels de 32 bits com largura 1 são os blocos cbp a cbp + 3). As passadas de tabela
       pela névoa e pelos ids pedem a mesma tabela a cada primitiva: enquanto as páginas não mudam e a vaga guarda a mesma
       textura (a serie), as cores são as que foram conferidas com as da vaga quando a memória foi feita, e a textura
       volta sem ler a VRAM. As 256 cores só se leem quando a memória não vale. */
    static struct { uint32_t key, gen0, gen1, slot, serie; } memo[64];
    uint32_t m = (cbp * 2654435761u) >> 26, g0 = gGsPageGen[(cbp / 32) & 511], g1 = gGsPageGen[(cbp / 32 + 1) & 511];

    if (memo[m].key == cbp + 1 && memo[m].gen0 == g0 && memo[m].gen1 == g1 && sCluts[memo[m].slot].tex != 0 &&
        sCluts[memo[m].slot].serie == memo[m].serie) {
        sCluts[memo[m].slot].last = gGsFrame;
        return sCluts[memo[m].slot].tex;
    }
#define CLUT_LEMBRA(v) (memo[m].key = cbp + 1, memo[m].gen0 = g0, memo[m].gen1 = g1, memo[m].slot = (uint32_t)(v), \
                        memo[m].serie = sCluts[v].serie)
#else
#define CLUT_LEMBRA(v) ((void)0)
#endif
    for (i = 0; i < 256; i++) {
        uint32_t n = (i & 0xE7) | ((i & 8) << 1) | ((i & 0x10) >> 1);
        px[i] = Gs_VramRead(cbp, 1, 0, n & 15, n >> 4);
        COR_MISTURA(hash, px[i]);
    }
    for (k = 0; k < MAX_CLUTS; k++) {
        /* (F5, 09.md) o hash igual não basta: as cores também */
        if (sCluts[k].tex != 0 && sCluts[k].hash == hash && memcmp(sCluts[k].cor, px, sizeof(px)) == 0) {
            sCluts[k].last = gGsFrame;
            CLUT_LEMBRA(k);
            return sCluts[k].tex;
        }
        if (sCluts[k].tex == 0 || sCluts[k].last < sCluts[old].last) {
            old = sCluts[k].tex == 0 && sCluts[old].tex == 0 ? old : k;
        }
    }
    if (sBackend->texSlotsLeft() <= 0 || (sCluts[old].tex != 0 && sCluts[old].last == gGsFrame)) {
        return 0;
    }
    if (sCluts[old].tex != 0) {
        TEX_DESTROY(sCluts[old].tex);
        sCluts[old].tex = 0; /* (a vaga fica vazia se a criação abaixo falhar) */
    }
    upload = malloc(sizeof(px));
    memcpy(upload, px, sizeof(px));
    tex = sBackend->texCreate(256, 1, GS_TEXFMT_RGBA8, 1);
    if (tex == 0) {
        free(upload);
        return 0;
    }
    sBackend->texUpload(tex, 0, 256, 1, GS_TEXFMT_RGBA8, upload, sizeof(px));
    sCluts[old].tex = tex;
    sCluts[old].hash = hash;
    sCluts[old].last = gGsFrame;
    sCluts[old].serie = ++sClutSerie;
    memcpy(sCluts[old].cor, px, sizeof(px));
    CLUT_LEMBRA(old);
    return tex;
}
#undef CLUT_LEMBRA

/* ((A - B) * C >> 7) + D as the pipeline key's blend bits: ks * Cs + kd * Cd with ks, kd from
   {0, 1, C, -C, 1 - C, 1 + C}. Each of A, B, D is source, destination or zero, so bit i of A/B decides
   which side is scaled. Returns the key of pure GS state (bits 0..8); the back end turns it back into
   blend factors. k[i]: 0 nothing, 1 one, 2 C, 3 -C, 4 1 - C, 5 1 + C; i = 0 source, 1 destination.
   Bit 9: the source is scaled by its own alpha in the shader and blended with factor one. The GS takes a source
   alpha above 0x80 as a factor above one (up to 255 / 128), but a blend factor is clamped at one by an 8-bit
   target: an additive layer at alpha 0xFF (the blinding of a Solar Flare: grey 0x80 times 0xFF, white on the PS2)
   was drawn at half. Done where only the source is scaled by As (the destination by nothing or one). */
static uint32_t blend_key(uint64_t alpha, int abe) {
    int A = alpha & 3, B = (alpha >> 2) & 3, C = (alpha >> 4) & 3, D = (alpha >> 6) & 3, k[2], i;

    if (!abe) {
        return 0;
    }
    for (i = 0; i < 2; i++) {
        int c = (A == i) - (B == i), one = D == i;
        k[i] = c == 0 ? one : c > 0 ? (one ? 5 : 2) : (one ? 4 : 3);
    }
    return 1u | (uint32_t)k[0] << 1 | (uint32_t)k[1] << 4 | (uint32_t)C << 7 |
           (uint32_t)(C == 0 && (k[0] == 2 || k[0] == 3) && k[1] <= 1) << 9;
}

/* The pipeline a draw uses: everything a pipeline depends on is in the key (the back end makes and caches
   one pipeline per key, so this is pure GS state -> an index):
   bits 0..9 blend, 10..11 depth test, 12 depth write, 13..14 topology, 16..19 colour write mask,
   20..21 vertices: 0 GS vertices, 1 program 0, 2 program 4, 3 program 6, 22 full-screen table pass,
   23 the fragment shader without its own depth output, 24 flat-shadow stencil mask. */
static int pipeline_get(int ctx, int topo, int vu, int shadow) {
    uint64_t test = gGs.test[ctx], zb = gGs.zbuf[ctx];
    int zte = (test >> 16) & 1, ztst = (test >> 17) & 3, zwrite = !((zb >> 32) & 1);
    uint32_t bkey, key, wmask, m = (uint32_t)(gGs.frame[ctx] >> 32);

    bkey = blend_key(gGs.alpha[ctx], (int)((gGs.prim >> 6) & 1));
    if (!zte) {
        ztst = 1;
    }
    /* FRAME.FBMSK, in the whole-channel forms ordinary drawing uses (alpha only, everything but alpha, ...):
       a channel whose eight mask bits are all set is not written. Partial masks are not representable. */
    wmask = ((m & 0xFF) != 0xFF ? GS_CC_R : 0) | ((m & 0xFF00) != 0xFF00 ? GS_CC_G : 0) |
            ((m & 0xFF0000) != 0xFF0000 ? GS_CC_B : 0) | ((m & 0xFF000000u) != 0xFF000000u ? GS_CC_A : 0);
    key = bkey | (uint32_t)ztst << 10 | (uint32_t)zwrite << 12 | (uint32_t)topo << 13 | wmask << 16 | (uint32_t)vu << 20 |
          (uint32_t)shadow << 24;
    {   /* Bit 23: the fragment shader without its own depth output (gsnz.frag; see the end of gs.frag for why
           writing depth in the shader costs). Taken where it changes nothing: a draw that does not write depth
           and tests with "greater or equal" (or not at all). What is in the depth buffer was written through
           the other shader, so it is whole numbers; and z >= N is the same as floor(z) >= N for a whole N.
           ("Greater" is not the same: N + 0.5 > N but floor(N + 0.5) > N is not. Those keep the full shader, and
           so does everything that writes depth.) Measured on an integrated chip at 2x in a fight: 112 pictures a
           second before the depth output existed (0.1.24), 82 with it on every draw (0.1.25 to 0.1.30), and
           with this rule see docs/port/README.md. BT3_NZ=0: every draw with the full shader again (to compare). */
        static int nz = -1;
        if (nz < 0) { nz = getenv("BT3_NZ") != NULL ? atoi(getenv("BT3_NZ")) : 1; }
        if (nz && !zwrite && ztst != 3 && vu != 4) {
            key |= 1u << 23;
        }
    }
    if (vu == 4) { /* asked for by depth_clut: the table pass, which only depends on blending and the write mask */
        key = bkey | wmask << 16 | 1u << 22;
    }
    {
        /* The back end finds a pipeline by going through all it has made (some hundreds) and is asked once for
           every primitive: 6% of a fight frame's processor time in a profile. The answer is remembered here by
           key. A pipeline keeps its number for the whole run (they are only ever added), so nothing goes stale. */
        static struct { uint32_t key; int idx; } cache[4096]; /* idx + 1; 0 = empty */
        uint32_t h = (key * 2654435761u) >> 20;
        int i;
        if (cache[h].idx != 0 && cache[h].key == key) {
            return cache[h].idx - 1;
        }
        i = sBackend->pipeGet(key);
        if (i >= 0) {
            cache[h].key = key;
            cache[h].idx = i + 1;
        }
        return i;
    }
}

#ifdef BT3_GS_ESPERAS
/* (F5, etapa 8, gravação, seção 15 da nota) sobe quando uma vaga da tabela de alvos muda de dono (alvo novo, vaga tomada,
   escala nova): a memória do estado dos lotes da VU1 (draw_state_vu) só vale com a tabela que ela viu */
static uint32_t sAlvosMuda;
#endif
/* The shared target table's entry for a frame-buffer address. The attachments are the back end's: a new
   slot asks it to make them (GsBackend.targetEnsure), an evicted one to release them (targetDrop). */
#ifdef PORT_X360
/* (BT3_ENVIO_IGUAL, gs_core.c) Algum alvo com a primeira página entre first e last que ainda vale como textura (a geração
   dele é a da página)? O envio subiria a geração e o invalidaria; o pulo não sobe, então fica recusado. Um alvo já
   invalidado continua inválido sem a subida (as gerações só se comparam por igualdade). */
int GsDraw_AlvoNasPaginas(uint32_t first, uint32_t last) {
    int t;
    for (t = 0; t < gsTargetCount; t++) {
        uint32_t f = gsTargets[t].fbp & 511;
        if (((f - first) & 511) <= last - first && gsTargets[t].gen == gGsPageGen[f]) {
            return 1;
        }
    }
    return 0;
}

/* (BT3_BRILHO_GPU, gs_core.c: a regra do caso 6) O estado da vaga do quadro fbp, sem criar nem tocar no last (a busca do
   GsDraw_TargetGet mexe na ordem de despejo): 0 se não há vaga. */
int GsDraw_AlvoEstado(uint32_t fbp, uint32_t *gen, int *limpo, unsigned *desenhos, int *perdido) {
    int i;
    for (i = 0; i < gsTargetCount; i++) {
        if (gsTargets[i].fbp == fbp) {
            *gen = gsTargets[i].gen;
            *limpo = gsTargets[i].cleared;
            *desenhos = gsTargets[i].draws;
            *perdido = gsTargets[i].stale;
            return 1;
        }
    }
    return 0;
}
#endif

int GsDraw_TargetGet(uint32_t fbp, int create) {
    int i, slot;

    for (i = 0; i < gsTargetCount; i++) {
        if (gsTargets[i].fbp == fbp) {
            gsTargets[i].last = gGsFrame;
            return i;
        }
    }
    if (!create) {
        return -1;
    }
    slot = gsTargetCount;
    if (gsTargetCount == MAX_TARGETS) {
        /* Every buffer address the game has ever drawn to holds three large textures. The menus and each stage
           use their own set, so one that has not been touched for two seconds gives its slot to the new one. */
        slot = -1;
        for (i = 0; i < gsTargetCount; i++) {
            if (gsTargets[i].last + 120 < gGsFrame && (slot < 0 || gsTargets[i].last < gsTargets[slot].last)) {
                slot = i;
            }
        }
        if (slot < 0) {
            return -1;
        }
#ifdef BT3_GS_ESPERAS
        solta_pede(0, slot);
#else
        sBackend->targetDrop(slot);
#endif
    }
    sBackend->targetEnsure(slot);
#ifdef BT3_GS_ESPERAS
    sAlvosMuda++;
#endif
    gsTargets[slot].fbp = fbp;
    gsTargets[slot].cleared = 0;
    gsTargets[slot].draws = 0;
    gsTargets[slot].stale = 0;
    gsTargets[slot].gen = 0;
    gsTargets[slot].last = gGsFrame;
    if (slot == gsTargetCount) {
        gsTargetCount++;
    }
    return slot;
}

static int pipeline_get(int ctx, int topo, int vu, int shadow);

/* GfxPost_DrawDepthClut as one full-screen pass (the game sends 16 strips; they become one draw). */
static void depth_clut(int ctx) {
    uint64_t sc = gGs.scissor[ctx];
    uint32_t wm = (uint32_t)(gGs.frame[ctx] >> 32);
    GsDraw d, *last = gsDrawCount ? &gsDraws[gsDrawCount - 1] : NULL;

    if (gsDrawCount == CAP_DRAWS) {
        return;
    }
    memset(&d, 0, sizeof(d));
    d.native = 3;
    d.src = gsDepthByteIsFog ? 0 : 1;
    d.target = GsDraw_TargetGet((uint32_t)(gGs.frame[ctx] & 0x1FF), 0);
    /* switched off by the user: the passes that colour the picture (the ones that only write alpha feed the glow) */
    if (d.target < 0 || ((gsFxOff & 4) && d.src == 0 && wm != 0x00FFFFFFu)) {
        return;
    }
    {
        uint32_t cbp = (uint32_t)((gGs.tex0[ctx] >> 37) & 0x3FFF);
        if (cbp == 0x3E8C) {
            return; /* the outline's own passes: the outline is drawn natively at its marker (outline.frag) */
        }
        if (cbp == 0x3E94 && (gsFxOff & 2)) {
            return; /* the see-through tint, switched off */
        }
    }
    d.tex = clut_texture((uint32_t)((gGs.tex0[ctx] >> 37) & 0x3FFF));
    if (d.tex == 0) {
        return;
    }
    d.pipeline = pipeline_get(ctx, 0, 4, 0);
    d.blendc = (float)((gGs.alpha[ctx] >> 32) & 0xFF) / 128.0f;
    d.misc[0] = ((gGs.zbuf[ctx] >> 24) & 15) == 0 ? 4294967295.0f : ((gGs.zbuf[ctx] >> 24) & 15) == 1 ? 16777215.0f : 65535.0f;
    d.scissor[0] = (int)(sc & 0x7FF) * SCALE;
    d.scissor[1] = (int)((sc >> 32) & 0x7FF) * SCALE;
    d.scissor[2] = ((int)((sc >> 16) & 0x7FF) + 1) * SCALE - d.scissor[0];
    d.scissor[3] = ((int)((sc >> 48) & 0x7FF) + 1) * SCALE - d.scissor[1];
    if (last != NULL && last->native == 3 && last->tex == d.tex && last->target == d.target && last->pipeline == d.pipeline && last->src == d.src) {
        return; /* the next strip of the same pass */
    }
    gsDraws[gsDrawCount++] = d;
#if defined(PORT_BIG_ENDIAN) || defined(BT3_GPU_FALSO)
#ifdef GS_LOTES
    GS_RELOGIO();
    gs_lotes_passo();
#else
    GS_RELOGIO();
#endif
#else
    GS_RELOGIO();
#endif
}

static int draw_state(int ctx, int topo, int sprite, int vu, GsDraw *d, float *us, float *vs) {
    uint64_t prim = gGs.prim, t0 = gGs.tex0[ctx], test = gGs.test[ctx], cl = gGs.clamp[ctx], sc = gGs.scissor[ctx];
    int tme = (prim >> 4) & 1, src;
    float tw = (float)(1u << ((t0 >> 26) & 15)), th = (float)(1u << ((t0 >> 30) & 15));

    *us = *vs = 1.0f;
    /* Passes that only make sense on the PS2's memory layout are not drawn here: they belong to full-screen
       effects that get native versions (see docs/port/README.md). Dropped:
         - drawing through a 16-bit view of the frame buffer (the "channel shuffle" between halves of a pixel),
         - drawing INTO the depth buffer's memory as if it were a picture,
         - sampling the depth buffer's memory, or the top byte of a buffer as an 8-bit index (PSMT8H / T4HL / T4HH). */
    {
        uint32_t fpsm = (uint32_t)((gGs.frame[ctx] >> 24) & 0x3F), fbp = (uint32_t)(gGs.frame[ctx] & 0x1FF), zbp = (uint32_t)(gGs.zbuf[ctx] & 0x1FF);
        uint32_t tpsm = (uint32_t)((t0 >> 20) & 0x3F), tbp = (uint32_t)(t0 & 0x3FFF);
        sWholeFrame = tme && tpsm == 1 && sprite && tbp / 32 == zbp; /* the cross-fade's picture (below) */
        if (Gs_PsmBits(fpsm) != 16 && fbp == zbp && tme) {
            /* The two passes that fill the depth page's spare byte: from the frame's top byte through the fog
               ramp (GfxDepthFog_Draw), or a plain copy of the frame's alpha (GfxPost_CopyAlphaToDepth). */
            gsDepthByteIsFog = tpsm == 0x1B;
            if (tpsm != 0x1B) { /* the copy of the ids: taken now, read by the passes that follow */
                GsDraw c, *last = gsDrawCount ? &gsDraws[gsDrawCount - 1] : NULL;
                memset(&c, 0, sizeof(c));
                c.native = 4;
                c.target = GsDraw_TargetGet(tbp / 32, 0);
                if (c.target >= 0 && gsDrawCount < CAP_DRAWS && !(last != NULL && last->native == 4)) {
                    gsDraws[gsDrawCount++] = c;
                #if defined(PORT_BIG_ENDIAN) || defined(BT3_GPU_FALSO)
#ifdef GS_LOTES
    GS_RELOGIO();
    gs_lotes_passo();
#else
    GS_RELOGIO();
#endif
#else
    GS_RELOGIO();
#endif
                }
            }
        }
        if (Gs_PsmBits(fpsm) == 16 || fbp == zbp) {
            if (fbp != zbp && fbp != (uint32_t)GS_FBP_QUADRO) {
                /* A work buffer drawn through a 16-bit view (the outline's edge image): not drawable here, but
                   the game has now written the buffer, so whatever samples it next means this buffer and not the
                   stage textures that share its address. Without this the outline's later passes read those
                   textures as its mask whenever nothing else had drawn into the buffer since the last upload
                   (split screen: blocks of noise over the picture). */
                int t = GsDraw_TargetGet(fbp, 1);
                if (t >= 0) {
                    gsTargets[t].stale = 1;
                    gsTargets[t].cleared = 1;
                    gsTargets[t].gen = gGsPageGen[fbp & 511];
                }
            }
            gsSkipped++;
            return 0;
        }
        if (tme && sprite && tpsm == 0x1B && tbp / 32 == zbp) {
            depth_clut(ctx); /* that byte through a table over the screen: a native pass */
            gsSkipped++;
            return 0;
        }
        /* (Not the cross-fade of a fight's scenes: the frame the game read back is uploaded over the depth page as a
           24-bit picture and drawn from there over the new shot, stg_b.c ScrXfade_Draw. That is a picture like any
           other, taken from GS memory; the passes dropped here read the page as depth or as one of its bytes.) */
        if (tme && tpsm != TBO_PSM && !(tpsm == 1 && sprite && tbp / 32 == zbp) &&
            ((tpsm & 0x30) == 0x30 || tbp / 32 == zbp || tpsm == 0x1B || tpsm == 0x24 || tpsm == 0x2C)) {
            int t = GsDraw_TargetGet(fbp, 0);
            if (t >= 0 && fbp != (uint32_t)GS_FBP_QUADRO) {
                gsTargets[t].stale = 1; /* a work buffer missed a pass */
            }
            gsSkipped++;
            return 0;
        }
    }
    memset(d, 0, sizeof(*d));
    d->target = GsDraw_TargetGet((uint32_t)(gGs.frame[ctx] & 0x1FF), 1);
    if (d->target < 0) {
        return 0;
    }
#ifdef PORT_BIG_ENDIAN /* tratamento do desfoque */
    /* orig só guarda estes bits nos alvos e preenchimentos das cadeias. O D3D
       aplica a escala física na reprodução, sem mudar GsDraw ou os vértices. */
    if (!vu) d->orig[3] = (float)desfoque_pc_baixo(&sDesfoque, gsTargets[d->target].fbp);
#endif
    d->tex = gsWhite;
    if (!tme && sprite) {
        gsTargets[d->target].stale = 0; /* cleared by the game: what is drawn into it from here on is real */
    }
    if (tme && ((t0 >> 20) & 0x3F) == TBO_PSM) {
        d->tex = tbo_texture((uint32_t)((t0 >> 37) & 0x3FFF)); /* a Tenkaichi Budokai Online picture (above texture_get) */
    } else if (tme) {
        int kept = 0;
        src = GsDraw_TargetGet((uint32_t)((t0 & 0x3FFF) / 32), 0);
        if (sWholeFrame) { /* the cross-fade's picture: the frame kept on the card (GsGpu_Snapshot), if there is one */
            int sn = GsDraw_TargetGet(0x1FF, 0);
            if (sn >= 0 && gsTargets[sn].cleared && sn != d->target) {
                src = sn;
                kept = 1;
            }
        }
        /* a frame buffer used as a texture: only if nothing was uploaded over it since it was drawn */
        if (src >= 0 && (kept || ((t0 & 0x1F) == 0 && gsTargets[src].cleared && gsTargets[src].gen == gGsPageGen[gsTargets[src].fbp & 511]))) {
            uint32_t tp = (uint32_t)((t0 >> 20) & 0x3F);
            if (gsTargets[src].stale) {
                /* The buffer was meant to hold a copy or a step of an effect that was dropped; what it holds now
                   is whatever was drawn there before (seen as blocks of noise over the picture). */
                gsSkipped++;
                return 0;
            }
            /* One buffer drawn into another is how the game builds its screen effects: the glare and the object
               glow (the picture shrunk by its alpha into the 256 x 256 work buffer, down to 64 x 64, blurred
               between two buffers, added back), the blur by depth, the pan blur, the haze. They are ordinary
               textured sprites and strips and are drawn as such. Not drawable: a buffer sampled while it is the
               target, and a buffer read in another pixel format than it was drawn in (the 16-bit views). */
            /* The user's switches act on the pass that puts a work buffer back over the picture: added (the
               glare and the object glow, blend "source + destination") or mixed in by the destination's alpha
               (the blur of distant things). */
            if (sprite && (uint32_t)(gGs.frame[ctx] & 0x1FF) == (uint32_t)GS_FBP_QUADRO && ((prim >> 6) & 1) &&
                ((((gGs.alpha[ctx] & 0xFF) == 0x68) && (gsFxOff & 8)) || (((gGs.alpha[ctx] & 0xFF) == 0x54) && (gsFxOff & 16)))) {
                gsSkipped++;
                return 0;
            }
            if (src == d->target || tp > 1) {
                if (d->target != src && (uint32_t)(gGs.frame[ctx] & 0x1FF) != (uint32_t)GS_FBP_QUADRO) {
                    gsTargets[d->target].stale = 1; /* a work buffer missed a pass */
                }
                gsSkipped++;
                return 0;
            }
            d->tex = sBackend->targetColor(src);
            d->tex_is_target = 1;
#ifdef PORT_BIG_ENDIAN /* tratamento do desfoque */
            if (!vu) {
                d->orig[1] = (float)desfoque_pc_baixo(&sDesfoque, gsTargets[src].fbp);
                d->orig[0] = (float)desfoque_pc_bloco(&sDesfoque, (int)((gGs.tex1[ctx] >> 5) & 1),
                    gsTargets[src].fbp == (uint32_t)GS_FBP_QUADRO,
                    gsTargets[d->target].fbp == (uint32_t)GS_FBP_QUADRO,
                    d->orig[1] != 0.0f, d->orig[3] != 0.0f);
            }
#endif
            {
                /* The buffer is a corner of a larger texture here, so the GS's own edge handling has to be done
                   by hand: CLAMP gives the texel range per axis (0 repeat and 1 clamp: the texture's size; 2 and
                   3: the region MINU..MAXU). Sampling is held inside it, or the blur steps pull in whatever lies
                   next to the buffer (seen as a box with an edge in the glare). */
                int wms = (int)(cl & 3), wmt = (int)((cl >> 2) & 3);
                float u0 = 0.0f, u1 = tw - 1.0f, v0 = 0.0f, v1 = th - 1.0f;
                if (wms >= 2) { u0 = (float)((cl >> 4) & 0x3FF); u1 = (float)((cl >> 14) & 0x3FF); }
                if (wmt >= 2) { v0 = (float)((cl >> 24) & 0x3FF); v1 = (float)((cl >> 34) & 0x3FF); }
                d->rect[0] = (u0 + 0.5f) / (float)GS_W;
                d->rect[1] = (v0 + 0.5f) / (float)GS_H;
                d->rect[2] = (u1 + 0.5f) / (float)GS_W;
                d->rect[3] = (v1 + 0.5f) / (float)GS_H;
            }
            *us = tw / (float)GS_W;
            *vs = th / (float)GS_H;
        } else {
            d->tex = texture_get(ctx);
        }
    }
    d->sampler = (int)((gGs.tex1[ctx] >> 5) & 1) | ((cl & 3) ? 2 : 0) | (((cl >> 2) & 3) ? 4 : 0);
    /* A replacement is several times the original's size: with the nearest-texel sampling the game asks for on
       its text and 2D art (right for a texture drawn 1:1) it is shown smaller than it is, and its edges come out
       jagged. Replacements are always sampled with filtering. */
    if (d->tex != 0 && sLast != NULL && sLast->tex == d->tex && sLast->replaced) {
        d->sampler |= 1 | 8; /* (GsGpu_Draw takes the 8 off again for 2D art) */
    }
    d->pipeline = pipeline_get(ctx, topo, vu, 0);
    d->mode[0] = !tme ? 0 : d->tex_is_target ? 2 : 1; /* 2: a frame buffer as texture, its alpha is already rescaled */
    /* (BT3_TEX_ALPHA=0 switches the replacement's alpha treatment off, for telling which one a fault comes from) */
    if (d->mode[0] == 1 && sLast != NULL && sLast->tex == d->tex && sLast->replaced == 1 &&
        !(getenv("BT3_TEX_ALPHA") != NULL && atoi(getenv("BT3_TEX_ALPHA")) == 0)) {
        d->mode[0] = 3; /* a texture pack's replacement: the alpha test allows for its filtered, compressed alpha (gs.frag) */
        d->orig[2] = (float)sLast->amax / 128.0f; /* its alpha is kept at or below the original's largest (1.0 = 0x80) */
    }
    d->mode[1] = (int32_t)((t0 >> 35) & 3);
    d->mode[2] = (int32_t)((t0 >> 34) & 1);
    d->mode[3] = (test & 1) && ((test >> 12) & 3) == 0 ? (int32_t)((test >> 1) & 7) + 1 : 0;
    d->misc[0] = (float)((test >> 4) & 0xFF);
    d->misc[1] = ((test >> 14) & 1) ? (float)(1 + (int)((test >> 15) & 1)) : 0.0f; /* DATE, DATM */
    d->misc[2] = (float)(gGs.fba[ctx] & 1);
    d->blendc = (float)((gGs.alpha[ctx] >> 32) & 0xFF) / 128.0f;
    d->scissor[0] = (int)(sc & 0x7FF) * SCALE;
    d->scissor[1] = (int)((sc >> 32) & 0x7FF) * SCALE;
    d->scissor[2] = ((int)((sc >> 16) & 0x7FF) + 1) * SCALE - d->scissor[0];
    d->scissor[3] = ((int)((sc >> 48) & 0x7FF) + 1) * SCALE - d->scissor[1];
    return 1;
}

#define GS_Z_LEAD 2.0 /* depth steps: see put() */
/* BT3_DEPTH_FRAC=1: depth as before the whole-number rule (fractions kept, nothing rounded), to compare. */
static int depth_frac(void) {
    static int v = -1;
    if (v < 0) { v = getenv("BT3_DEPTH_FRAC") != NULL; }
    return v;
}

float gsZMax = 16777215.0f; /* the depth buffer's largest value, as the frame's draws had it (the fragment shader rounds with it) */

static void put(const GsVertex *v, float x, float y, float s, float t, float q, uint8_t r, uint8_t g, uint8_t b, uint8_t a, float zmax) {
    Vtx *o = &gsVerts[gsVertCount++];
    o->x = x;
    o->y = y;
    /* The whole number plus a half (see gs.frag; the vertex programs do the same), and GS_Z_LEAD steps towards the
       eye. What the game transforms itself and lays onto scenery of a vertex program (a waterfall on its rock) is
       in front of it by less than a step: on the console both come out as the same whole number, or the fall's
       one higher. Here the rock's number is computed by the GPU and can come out one higher than the console's,
       this pixel and not that one, differently every picture while the camera moves: found by the user as the
       fall blinking sideways in motion (the part it had been missing came and went). With the lead the fall
       wins wherever the two are within those steps. (Not past the nearest depth there is.) */
    o->z = (float)(((double)v->z + (depth_frac() ? 0.0 : 0.5 + ((double)v->z + GS_Z_LEAD < (double)zmax ? GS_Z_LEAD : 0.0))) / zmax);
    gsZMax = depth_frac() ? 0.0f : zmax;
    o->r = r; o->g = g; o->b = b; o->a = a;
#ifdef GS_ALFA
    sAlfaCpu |= a > 0x80;
#endif
    o->s = s; o->t = t; o->q = q;
}

/* ---- the wall at the edge of the map, as the game hands it over (see interp_wall) ---- */
typedef struct WallMesh {
    const void *key;      /* the game's mesh (one per fighter and kind) */
    int second, culled, nq;
    float S[16], cam[3];  /* the view's world-to-screen matrix and camera position of the tick */
    float v[24][16];      /* EftBoundVtx: position (4), -, s t (4), colour (4) */
    int idx[15][4];
} WallMesh;
#define WALL_MAX 8
/* The last patches handed over, oldest overwritten. Not "this tick's and the one before's": the game hands them
   over while it builds its list, a vertical blank before that list is shown, so a tick's patches come in before
   the previous tick's real picture is out. Which are a picture's is told by the view's matrix (interp_wall). */
#define WALL_RING 32
static WallMesh sWallRing[WALL_RING];
static uint32_t sWallSeq; /* patches handed over so far */
static uint64_t sWallTex0; /* TEX0 of the wall's texture: the triangles drawn with it are the wall's */
static float sWallUs = 1.0f, sWallVs = 1.0f;
extern int gsInterp;

/* From the game (src/battle/eft_g.c, EftBound_DrawMesh / EftBound_DrawMeshCulled), each time it draws a wall mesh:
   the 24 points before anything is cut off, the quads, the view's matrix. */
void Port_WallMesh(const void *key, int second, int culled, const float *screen, const float *cam, const float *vtx, int quadCount,
                   const void *quads, unsigned long long tex0) {
    WallMesh *m;
    int i;

    if (GS_NO_PICTURE || gsInterp <= 0 || quadCount <= 0 || quadCount > 15) {
        return;
    }
    if (getenv("BT3_INTERP_WALLLOG") != NULL && atoi(getenv("BT3_INTERP_WALLLOG")) > 2) {
        extern unsigned gPortVBlanks;
        fprintf(stderr, "wall: hook at frame %u blank %u: key %p second %d culled %d m0 %.4f (have %d)\n", gGsFrame, gPortVBlanks, key, second, culled, screen[0], (int)sWallSeq);
    }
    sWallTex0 = tex0;
    m = &sWallRing[sWallSeq++ % WALL_RING];
    m->key = key;
    m->second = second != 0;
    m->culled = culled;
    m->nq = quadCount;
    memcpy(m->S, screen, sizeof(m->S));
    memcpy(m->cam, cam, sizeof(m->cam));
    memcpy(m->v, vtx, sizeof(m->v));
    for (i = 0; i < quadCount; i++) {
        memcpy(m->idx[i], (const uint8_t *)quads + i * 0x20, sizeof(m->idx[i])); /* EftBoundQuad: four vertex numbers, a normal */
    }
}

/* Two draws can be merged into one call when everything they need is the same. `scissor` is compared as
   four ints (the scissor a draw has recorded). */
static int same_state(const GsDraw *a, const GsDraw *b) {
    return !a->native && a->vu == b->vu && a->wall == b->wall && a->target == b->target && a->tex == b->tex && a->sampler == b->sampler && a->pipeline == b->pipeline &&
           memcmp(a->mode, b->mode, sizeof(a->mode)) == 0 && a->misc[0] == b->misc[0] && a->misc[1] == b->misc[1] &&
           a->misc[2] == b->misc[2] && a->misc[3] == b->misc[3] && a->blendc == b->blendc &&
           memcmp(a->rect, b->rect, sizeof(a->rect)) == 0 && memcmp(a->orig, b->orig, sizeof(a->orig)) == 0 &&
           memcmp(a->scissor, b->scissor, sizeof(a->scissor)) == 0;
}

/* A draw that tests the alpha already in the frame buffer (TEST.DATE: the fill of a HUD bar cut to length by a
   mask, a word shown through a band, and also some of the stage's own layers): at the start of a run of such
   draws, a copy of the alpha bytes is taken for them to read. Called by every way a primitive can be recorded;
   left out of the vertex-program paths at first, the stage's layers tested against the copy the HUD had made the
   frame before, and showed a strip of different-looking scenery where an announcement's band had been. */
static void date_snapshot(const GsDraw *d) {
    GsDraw *prev = gsDrawCount ? &gsDraws[gsDrawCount - 1] : NULL;
    GsDraw c;

    if (d->misc[1] == 0.0f || (prev != NULL && !prev->native && prev->misc[1] != 0.0f && prev->target == d->target)) {
        return;
    }
    memset(&c, 0, sizeof(c));
    c.native = 5;
    c.target = d->target;
    if (gsDrawCount + 1 < CAP_DRAWS) {
        gsDraws[gsDrawCount++] = c;
    #if defined(PORT_BIG_ENDIAN) || defined(BT3_GPU_FALSO)
#ifdef GS_LOTES
    GS_RELOGIO();
    gs_lotes_passo();
#else
    GS_RELOGIO();
#endif
#else
    GS_RELOGIO();
#endif
    }
}

#ifdef BT3_GS_ESPERAS
/* (F5, etapa 8, gravação, seção 15 da nota) A memória do estado dos lotes da VU1. Os uns 4.500 lotes de um quadro de luta
   pedem o draw_state em seguida com a mesma entrada, e no 360 refazê-lo custava uns 4 ms por quadro fora do hash (a
   tabela de alvos andada duas vezes, o pipeGet com a sua busca linear, o memset e as conversões de inteiro para float).
   O resultado de um draw_state que deu certo fica aqui com a entrada que ele leu: os registradores do contexto, o PRIM
   e o TEXA, a tabela de alvos (sAlvosMuda), o quadro, a textura branca e a chave dos pacotes de textura. Com a mesma
   entrada o resultado é o mesmo, fora do que depende da memória do GS:
     - o alvo como textura (tex_is_target) nunca entra na memória; quando o alvo em tbp / 32 existe, a condição que
       escolheria esse caminho (cleared e gen da vaga contra a gGsPageGen) é refeita a cada acerto;
     - a textura: se a época das páginas é a mesma e a entrada do cache que o texture_get achou segue no lugar, com o
       mesmo TEX0, TEXA e gen, é ela que ele acharia de novo; senão o texture_get é chamado (o hash, quando as páginas
       mudaram, segue sendo feito) e, sendo uma entrada sem substituição de pacote ou a branca da falta de espaço, o
       resultado é o da memória com a textura nova (o draw_state só muda o sampler, o mode e o orig para a substituição).
   Os efeitos do draw_state que deu certo (o last do alvo, da vaga lida e da textura igual ao quadro, e o sLast) já valem
   num acerto, pois o quadro está na chave; o sLast é posto de novo. Um draw_state que recusou o desenho (gsSkipped, as
   vagas marcadas, o depth_clut) nunca entra na memória. */
typedef struct EstMem {
    uint64_t prim, t0, test, cl, sc, frame, zbuf, alpha, fba, tex1, texa;
    uint32_t quadro, alvos, epoch, gen;
    int valido, vu, pack, src;
    GsTex white;
    Tex *tex; /* a entrada do cache (com textura) ou NULL */
    float us, vs;
    GsDraw d;
} EstMem;
static EstMem sEst[2]; /* uma por contexto: as duas camadas dos programas 0 e 1 se alternam entre os dois */
/* (BT3_GIF_ESTADO, gif_estado abaixo) as vagas que o est_acerta e o est_guarda usam: as da VU1 (sEst) ou, durante o
   draw_state de uma primitiva direta da GIF, as dela (sEstGif) */
static EstMem *sEstBase = sEst;
#if defined(BT3_GPU_FALSO)
/* (F8, 16:9, etapa 1; só nas builds --gpu) os desenhos 2D do buffer da imagem que o bloco do 16:9 do GsGpu_Draw viu no
   quadro, por pivô: 0 tela inteira e 1 largura da tela (deixados), 2 a 5 pelas marcas do HUD (esquerda, direita, meio, pela
   posição), 6 o meio da tela sem marca. O gpu_falso.c escreve e zera a cada quadro (BT3_GPU_PIVOS; exato sem a divisão) */
uint32_t gGsPivos[7];
/* (só nas builds --gpu) BT3_VU_ESTADO_CONFERE=1: em todo acerto o draw_state completo também roda, e é o resultado dele que
   vale; as diferenças são contadas (uma linha a cada 1.000 quadros com o acumulado e as contagens dos lotes e do fecho, e
   uma por diferença, até 20) */
static int sEstConfere = -1;
static struct {
    uint64_t lotes, acertos, igualAnterior, mesmaTex, texChamada, texNova, diferentes, naoGuarda;
    uint64_t fecho, mesmoEstado, junta, novos, bytesIguais, bytesDiferentes, desenhoAnterior;
    uint64_t falhaChave, falhaSrc, falhaEntrada;
    uint64_t campo[20], vuLotes[4], vuAcertos[4], vuJunta[4], juntaAcerto;
} sEstN;
static int sEstAcertou;
static uint64_t sEstAntT0, sEstAntTexa;
static int sEstAntCtx = -1;
#endif

/* a vaga do alvo em fbp, sem efeito (o GsDraw_TargetGet(fbp, 0) põe o last, que num acerto já vale) */
static int alvo_acha(uint32_t fbp) {
    int i;
    for (i = 0; i < gsTargetCount; i++) {
        if (gsTargets[i].fbp == fbp) {
            return i;
        }
    }
    return -1;
}

#define EST_ENTRADA(e, ctx_, vu_) ((e)->valido && (e)->vu == (vu_) && (e)->quadro == gGsFrame && \
    (e)->alvos == sAlvosMuda && (e)->prim == gGs.prim && (e)->t0 == gGs.tex0[ctx_] && (e)->test == gGs.test[ctx_] && \
    (e)->cl == gGs.clamp[ctx_] && (e)->sc == gGs.scissor[ctx_] && (e)->frame == gGs.frame[ctx_] && \
    (e)->zbuf == gGs.zbuf[ctx_] && (e)->alpha == gGs.alpha[ctx_] && (e)->fba == gGs.fba[ctx_] && \
    (e)->tex1 == gGs.tex1[ctx_] && (e)->texa == gGs.texa && (e)->white == gsWhite && (e)->pack == sTexPackOn)

/* 1: o resultado da memória vale para este lote (o d já preenchido); 0: o draw_state completo tem de rodar */
static int est_acerta(int ctx, int vu, GsDraw *d) {
    EstMem *e = &sEstBase[ctx & 1];
    Tex *t;
    GsTex x;

    if (!EST_ENTRADA(e, ctx, vu)) {
#if defined(BT3_GPU_FALSO)
        sEstN.falhaChave++;
        if (sEstConfere) {
            int c = !e->valido ? 0 : e->vu != vu ? 2 : e->quadro != gGsFrame ? 3 : e->alvos != sAlvosMuda ? 4 :
                    e->prim != gGs.prim ? 5 : e->t0 != gGs.tex0[ctx] ? 6 : e->test != gGs.test[ctx] ? 7 : e->cl != gGs.clamp[ctx] ? 8 :
                    e->sc != gGs.scissor[ctx] ? 9 : e->frame != gGs.frame[ctx] ? 10 : e->zbuf != gGs.zbuf[ctx] ? 11 :
                    e->alpha != gGs.alpha[ctx] ? 12 : e->fba != gGs.fba[ctx] ? 13 : e->tex1 != gGs.tex1[ctx] ? 14 :
                    e->texa != gGs.texa ? 15 : 16;
            sEstN.campo[c]++;
            if (c == 5 && ((e->prim ^ gGs.prim) & 0x50) == 0) {
                sEstN.campo[17]++; /* (só bits do PRIM que o draw_state não lê) */
            }
        }
#endif
        return 0;
    }
    if (e->tex == NULL) {
        memcpy(d, &e->d, sizeof(*d));
        return 1;
    }
    if (e->src >= 0 && (e->t0 & 0x1F) == 0 && gsTargets[e->src].cleared &&
        gsTargets[e->src].gen == gGsPageGen[gsTargets[e->src].fbp & 511]) {
#if defined(BT3_GPU_FALSO)
        sEstN.falhaSrc++;
#endif
        return 0; /* o alvo em tbp / 32 viraria a textura */
    }
    t = e->tex;
    if (e->epoch == gGsPageEpoch && t < &sTex[gsTexCount] && t->tex == e->d.tex &&
        t->tex0 == (e->t0 & 0x1FFFFFFFFFFFFFFFull) && t->texa == e->texa && t->gen == e->gen) {
        sLast = t;
        memcpy(d, &e->d, sizeof(*d));
        return 1;
    }
#if defined(BT3_GPU_FALSO)
    sEstN.texChamada++;
#endif
    x = texture_get(ctx);
    if (x == gsWhite) { /* (sem espaço: o draw_state daria a branca; a próxima vez tenta de novo, pelo caminho completo) */
        memcpy(d, &e->d, sizeof(*d));
        d->tex = gsWhite;
        e->valido = 0;
        return 1;
    }
    if (sLast == NULL || sLast->tex != x || sLast->replaced) {
        /* (uma substituição de pacote: o draw_state completo, cujo texture_get acha a mesma entrada pelo sLast) */
#if defined(BT3_GPU_FALSO)
        sEstN.falhaEntrada++;
#endif
        return 0;
    }
#if defined(BT3_GPU_FALSO)
    if (x != e->d.tex) {
        sEstN.texNova++;
    }
#endif
    e->tex = sLast;
    e->gen = sLast->gen;
    e->epoch = gGsPageEpoch;
    e->d.tex = x;
    memcpy(d, &e->d, sizeof(*d));
    return 1;
}

/* guarda o resultado de um draw_state que deu certo, se ele pode ser lembrado */
static void est_guarda(int ctx, int vu, const GsDraw *d, float us, float vs) {
    EstMem *e = &sEstBase[ctx & 1];
    uint64_t t0 = gGs.tex0[ctx];
    int tme = (int)((gGs.prim >> 4) & 1);

    e->valido = 0;
    if (d->tex_is_target || (tme && (sLast == NULL || sLast->tex != d->tex || sLast->replaced || d->tex == gsWhite))) {
        return;
    }
    e->prim = gGs.prim;
    e->t0 = t0;
    e->test = gGs.test[ctx];
    e->cl = gGs.clamp[ctx];
    e->sc = gGs.scissor[ctx];
    e->frame = gGs.frame[ctx];
    e->zbuf = gGs.zbuf[ctx];
    e->alpha = gGs.alpha[ctx];
    e->fba = gGs.fba[ctx];
    e->tex1 = gGs.tex1[ctx];
    e->texa = gGs.texa;
    e->quadro = gGsFrame;
    e->alvos = sAlvosMuda;
    e->epoch = gGsPageEpoch;
    e->white = gsWhite;
    e->pack = sTexPackOn;
    e->vu = vu;
    e->tex = tme ? sLast : NULL;
    e->gen = tme ? sLast->gen : 0;
    e->src = tme ? alvo_acha((uint32_t)((t0 & 0x3FFF) / 32)) : -1;
    e->us = us;
    e->vs = vs;
    memcpy(&e->d, d, sizeof(*d));
    e->valido = 1;
}

/* o draw_state dos três GsGpu_DrawVu*, pela memória */
static int draw_state_vu(int ctx, int vu, GsDraw *d, float *us, float *vs) {
    EstMem *e = &sEst[ctx & 1];
    int r;
#if defined(BT3_GPU_FALSO)
    if (sEstConfere < 0) {
        sEstConfere = getenv("BT3_VU_ESTADO_CONFERE") != NULL && atoi(getenv("BT3_VU_ESTADO_CONFERE")) != 0;
    }
    if (sEstConfere) {
        sEstN.lotes++;
        if (sEstAntCtx == ctx && sEstAntT0 == gGs.tex0[ctx] && sEstAntTexa == gGs.texa) {
            sEstN.mesmaTex++;
        }
        sEstAntCtx = ctx;
        sEstAntT0 = gGs.tex0[ctx];
        sEstAntTexa = gGs.texa;
        if (EST_ENTRADA(e, ctx, vu)) {
            sEstN.igualAnterior++;
        }
    }
#endif
#if defined(BT3_GPU_FALSO)
    if (sEstConfere) {
        sEstN.vuLotes[vu & 3]++;
    }
    sEstAcertou = 0;
#endif
    if (est_acerta(ctx, vu, d)) {
#if defined(BT3_GPU_FALSO)
        sEstAcertou = 1;
        if (sEstConfere) {
            sEstN.vuAcertos[vu & 3]++;
        }
#endif
        *us = e->us;
        *vs = e->vs;
#if defined(BT3_GPU_FALSO)
        if (sEstConfere) {
            GsDraw c;
            float cu, cv;
            Tex *lembrado = sLast;
            sEstN.acertos++;
            r = draw_state(ctx, 0, 0, vu, &c, &cu, &cv);
            if (r != 1 || memcmp(&c, d, sizeof(c)) != 0 || cu != *us || cv != *vs || (e->tex != NULL && sLast != lembrado)) {
                if (sEstN.diferentes++ < 20) {
                    fprintf(stderr, "gs: BT3_VU_ESTADO_CONFERE: quadro %u, vu %d: completo %d tex %lx alvo %d pipeline %d sampler %d; "
                            "memória tex %lx alvo %d pipeline %d sampler %d\n", gGsFrame, vu, r, (unsigned long)c.tex, c.target,
                            c.pipeline, c.sampler, (unsigned long)d->tex, d->target, d->pipeline, d->sampler);
                }
            }
            if (r) {
                memcpy(d, &c, sizeof(c));
                *us = cu;
                *vs = cv;
            }
            if (r) {
                est_guarda(ctx, vu, d, *us, *vs);
            } else {
                e->valido = 0;
            }
            return r;
        }
#endif
        return 1;
    }
    r = draw_state(ctx, 0, 0, vu, d, us, vs);
    if (r) {
        est_guarda(ctx, vu, d, *us, *vs);
#if defined(BT3_GPU_FALSO)
        if (sEstConfere && !e->valido) {
            sEstN.naoGuarda++;
        }
#endif
    } else {
        e->valido = 0;
    }
    return r;
}
#define DRAW_STATE_VU(ctx, vu, d, us, vs) draw_state_vu(ctx, vu, d, us, vs)
#if defined(BT3_GPU_FALSO)
/* (BT3_VU_ESTADO_CONFERE) o que o fecho de cada desenho da VU1 faz: o mesmo estado que o desenho anterior (same_state), o
   bloco uniforme igual (junta) e quantos bytes o memcmp dele lê; e se o anterior é o desenho do lote anterior */
static uint32_t sFechoUlt = 0xFFFFFFFFu, sFechoQuadro;
static void est_conta_fecho(const GsDraw *last, const GsDraw *d, const Vu0Uniform *u) {
    int junta = 0;
    if (sEstConfere <= 0) {
        return;
    }
    sEstN.fecho++;
    if (last != NULL && sFechoQuadro == gGsFrame && sFechoUlt == gsDrawCount - 1) {
        sEstN.desenhoAnterior++;
    }
    if (last != NULL && same_state(last, d)) {
        const unsigned char *a = (const unsigned char *)&gsVuUni[last->uniform], *b = (const unsigned char *)u;
        size_t k;
        sEstN.mesmoEstado++;
        for (k = 0; k < sizeof(*u) && a[k] == b[k]; k++) {
        }
        if (k == sizeof(*u)) {
            junta = 1;
            sEstN.junta++;
            sEstN.vuJunta[d->vu & 3]++;
            sEstN.juntaAcerto += sEstAcertou;
            sEstN.bytesIguais += k;
        } else {
            sEstN.bytesDiferentes += k + 1;
        }
    }
    if (!junta) {
        sEstN.novos++;
    }
    sFechoQuadro = gGsFrame;
    sFechoUlt = junta ? gsDrawCount - 1 : gsDrawCount;
}
static void est_confere_linha(void) {
    static unsigned quadros;
    if (sEstConfere <= 0 || ++quadros % 1000 != 0) {
        return;
    }
    fprintf(stderr, "gs: BT3_VU_ESTADO_CONFERE: %u quadros, %llu lotes, %llu com a entrada do anterior, %llu acertos, %llu diferentes; "
            "mesma textura que o anterior %llu; texture_get no acerto %llu (textura nova %llu); falhas: chave %llu, alvo como textura "
            "%llu, substituição %llu; sem memória %llu; fecho %llu: o desenho do lote anterior %llu, mesmo estado %llu, junta %llu "
            "(%llu bytes), novos %llu (%llu bytes até a diferença)\n",
            quadros, (unsigned long long)sEstN.lotes, (unsigned long long)sEstN.igualAnterior, (unsigned long long)sEstN.acertos,
            (unsigned long long)sEstN.diferentes, (unsigned long long)sEstN.mesmaTex, (unsigned long long)sEstN.texChamada,
            (unsigned long long)sEstN.texNova, (unsigned long long)sEstN.falhaChave, (unsigned long long)sEstN.falhaSrc,
            (unsigned long long)sEstN.falhaEntrada, (unsigned long long)sEstN.naoGuarda, (unsigned long long)sEstN.fecho,
            (unsigned long long)sEstN.desenhoAnterior, (unsigned long long)sEstN.mesmoEstado, (unsigned long long)sEstN.junta,
            (unsigned long long)sEstN.bytesIguais, (unsigned long long)sEstN.novos, (unsigned long long)sEstN.bytesDiferentes);
    {
        int c;
        fprintf(stderr, "gs: BT3_VU_ESTADO_CONFERE: por vu (lotes acertos junta):");
        for (c = 1; c < 4; c++) {
            fprintf(stderr, " %d: %llu %llu %llu;", c, (unsigned long long)sEstN.vuLotes[c], (unsigned long long)sEstN.vuAcertos[c],
                    (unsigned long long)sEstN.vuJunta[c]);
        }
        fprintf(stderr, " junta com acerto %llu; a chave falhou por (vazia ctx vu quadro alvos prim tex0 test clamp scissor frame zbuf alpha fba tex1 texa outro prim-só-sem-uso):",
                (unsigned long long)sEstN.juntaAcerto);
        for (c = 0; c < 18; c++) {
            fprintf(stderr, " %llu", (unsigned long long)sEstN.campo[c]);
        }
        fprintf(stderr, "\n");
    }
}
#define EST_CONTA_FECHO(last, d, u) est_conta_fecho(last, d, u)
#else
#define EST_CONTA_FECHO(last, d, u) ((void)0)
#endif
#ifdef PORT_X360
/* (BT3_CENARIO_CONTINUA, vu4_continua.h) O acerto do est_acerta pelos dois caminhos que não chamam o texture_get, sem a
   cópia do desenho: 1 se a memória vale como está (o estado é o e->d, o do último desenho), com o efeito dele (o sLast). */
static int est_vale(int ctx, int vu) {
    EstMem *e = &sEst[ctx & 1];
    Tex *t;
    if (!EST_ENTRADA(e, ctx, vu)) {
        return 0;
    }
    if (e->tex == NULL) {
        return 1;
    }
    if (e->src >= 0 && (e->t0 & 0x1F) == 0 && gsTargets[e->src].cleared &&
        gsTargets[e->src].gen == gGsPageGen[gsTargets[e->src].fbp & 511]) {
        return 0;
    }
    t = e->tex;
    if (e->epoch == gGsPageEpoch && t < &sTex[gsTexCount] && t->tex == e->d.tex &&
        t->tex0 == (e->t0 & 0x1FFFFFFFFFFFFFFFull) && t->texa == e->texa && t->gen == e->gen) {
        sLast = t;
        return 1;
    }
    return 0;
}
/* a entrada do estado do lote do contexto ctx (as palavras da chave do est_acerta, o XYOFFSET e o contexto) */
static void cont_chave(int ctx, uint64_t *k) {
    k[0] = gGs.prim;
    k[1] = gGs.tex0[ctx];
    k[2] = gGs.test[ctx];
    k[3] = gGs.clamp[ctx];
    k[4] = gGs.scissor[ctx];
    k[5] = gGs.frame[ctx];
    k[6] = gGs.zbuf[ctx];
    k[7] = gGs.alpha[ctx];
    k[8] = gGs.fba[ctx];
    k[9] = gGs.tex1[ctx];
    k[10] = gGs.texa;
    k[11] = gGs.xyoffset[ctx];
    k[12] = sAlvosMuda;
    k[13] = (uint64_t)gsWhite;
    k[14] = (uint64_t)sTexPackOn;
    k[15] = (uint64_t)ctx;
}
#endif
#else
#define DRAW_STATE_VU(ctx, vu, d, us, vs) draw_state(ctx, 0, 0, vu, d, us, vs)
#endif

/* The part of the buffer the draws after snapshot `k` (a native 5) read the copied alpha in: the box around the run
   of alpha-testing draws that follows it, in the buffer's own pixels, a little wider. A back end copies only that.
   (The whole buffer was copied each time: nine times a frame for a fight's HUD, whose pieces are small. On an
   integrated graphics chip at 3x those copies were a quarter of the frame's time: 45 pictures a second with them,
   62 without. Measured 2026-10-12.) A run with a draw whose place is worked out by a vertex program is not known
   here: then the whole buffer, as before. Returns 0 when there is nothing to copy. */
int GsDraw_DateRegion(uint32_t k, int *rx, int *ry, int *rw, int *rh) {
    const GsDraw *c = &gsDraws[k];
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    int W = GS_W * SCALE, H = GS_H * SCALE, ix0, iy0, ix1, iy1, whole = 0, any = 0;
    uint32_t i, j;

    for (i = k + 1; i < gsDrawCount; i++) {
        const GsDraw *d = &gsDraws[i];
        if (d->native || d->misc[1] == 0.0f || d->target != c->target) {
            break;
        }
        any = 1;
        if (d->vu || d->wall) {
            whole = 1;
            break;
        }
        for (j = 0; j < d->count; j++) {
            const Vtx *v = &gsVerts[d->first + j];
            if (!(v->x == v->x) || !(v->y == v->y)) { /* not a number: do not trust the box */
                whole = 1;
                break;
            }
            if (v->x < x0) { x0 = v->x; }
            if (v->x > x1) { x1 = v->x; }
            if (v->y < y0) { y0 = v->y; }
            if (v->y > y1) { y1 = v->y; }
        }
    }
    if (!any) {
        return 0;
    }
    {
        static int all = -1; /* BT3_DATE_WHOLE=1: the whole buffer every time, as it was (to compare pictures) */
        if (all < 0) {
            all = getenv("BT3_DATE_WHOLE") != NULL;
        }
        whole = whole || all;
    }
    if (whole || x1 < x0 || y1 < y0) {
        *rx = 0, *ry = 0, *rw = W, *rh = H;
        return 1;
    }
    x0 = (x0 - 2.0f) * (float)SCALE, y0 = (y0 - 2.0f) * (float)SCALE;
    x1 = (x1 + 2.0f) * (float)SCALE, y1 = (y1 + 2.0f) * (float)SCALE;
    ix0 = x0 < 0.0f ? 0 : x0 > (float)W ? W : (int)x0;
    iy0 = y0 < 0.0f ? 0 : y0 > (float)H ? H : (int)y0;
    ix1 = x1 < 0.0f ? 0 : x1 > (float)W ? W : (int)x1 + 1;
    iy1 = y1 < 0.0f ? 0 : y1 > (float)H ? H : (int)y1 + 1;
    if (ix1 > W) { ix1 = W; }
    if (iy1 > H) { iy1 = H; }
    if (ix1 <= ix0 || iy1 <= iy0) {
        return 0; /* the run is off the buffer: nothing reads the copy */
    }
    *rx = ix0, *ry = iy0, *rw = ix1 - ix0, *rh = iy1 - iy0;
    return 1;
}

/* Gs_StateBack (gs_core.c) moved every page's upload generation on by `delta`, so that nothing decoded from the
   pages in between is taken for them. The buffers the game draws into keep their standing: one that was drawn
   since the last upload over it still is. */
void GsGpu_PagesMoved(uint32_t delta) {
    int i;
    for (i = 0; i < gsTargetCount; i++) {
        if (gsTargets[i].gen != 0) { /* (0: its page was never uploaded to, and stays 0) */
            gsTargets[i].gen += delta;
        }
    }
}

#if defined(BT3_GS_ESPERAS) && (defined(PORT_X360) || defined(BT3_TESTE_GIF_ESTADO))
/* (BT3_GIF_ESTADO=1; padrão 1 no 360 desde 14/11/2026) A memória do estado das primitivas diretas da GIF (o GsGpu_Draw: os efeitos que o jogo manda
   vértice a vértice, como as chamas da aura e as partículas). No Tag Team em quatro vistas são uns 6.000 vértices por
   quadro por esse caminho, cada primitiva com o draw_state completo (a tabela de alvos andada duas vezes, o pipeline, o
   texture_get, o memset e as conversões): uns 2 a 3 ms da gravação por quadro (perfil do console, 13/11). Primitivas
   seguidas de um mesmo efeito têm a mesma entrada, e é a mesma memória dos lotes da VU1 (EstMem, est_acerta, est_guarda),
   em vagas próprias (sEstGif: a alternância com os lotes da VU1 não apaga uma a outra), com o vu 0.
   A chave é a mesma do est_acerta. O topo e o sprite que o GsGpu_Draw passa ao draw_state vêm do tipo da primitiva, que
   vem do PRIM (o vertex do gs_core.c: o tipo é gs.prim & 7), e o PRIM está na chave. O que o draw_state faz fora do d
   num desenho que deu certo, e que um acerto tem de refazer:
     - o sWholeFrame (a imagem da transição, lida pelo bloco do 16:9 do GsGpu_Draw): só se guarda com ele 0, e com a mesma
       chave o draw_state o calcularia 0 de novo; o acerto o põe em 0 (outro desenho no meio pode ter deixado outro valor);
     - o sprite sem textura limpa o stale do alvo (o jogo limpou o alvo): o acerto limpa também.
   Os outros efeitos (o last dos alvos e da textura, o sLast) são os do est_acerta. Um draw_state que recusou a primitiva
   (os passes só do PS2: gsSkipped, as vagas marcadas, o depth_clut) nunca entra na memória e roda a cada primitiva.
   BT3_GIF_ESTADO_CONFERE=1 (com a chave): em todo acerto o draw_state completo roda também e é o resultado dele que vale; o
   desenho, a escala da textura, o sLast e o sWholeFrame diferentes contam divergências no diário (a imagem fica a de sem a
   chave, e a contagem tem de dar 0). O teste no host: port/x360/tools/teste_gif_estado.sh. */
#define GS_GIF_ESTADO 1
typedef struct GifEstado {
    int lido, liga, confere;
    uint32_t prims, acertos, recusas, naoGuarda, conferidos, divergencias, divDesenho, divEscala, divLast, divInteira;
    uint32_t quadros; /* os quadros do trecho */
} GifEstado;
static GifEstado sGif, sGifTotal;
static EstMem sEstGif[2];

static void gif_estado_le(void) {
    const char *e = getenv("BT3_GIF_ESTADO"), *c = getenv("BT3_GIF_ESTADO_CONFERE");
    sGif.lido = 1;
    sGif.liga = GS_CHAVE(e);
    sGif.confere = sGif.liga && c != NULL && atoi(c) != 0;
#ifdef PORT_X360
    if (sGif.liga) {
        extern void Diario_Escrever(const char *formato, ...);
        Diario_Escrever("gs: BT3_GIF_ESTADO=1 (%s): o estado das primitivas diretas da GIF pela mem\303\263ria do draw_state (a mesma dos "
                        "lotes da VU1, em vagas pr\303\263prias)%s", GS_CHAVE_ORIGEM(e), sGif.confere ? "; confer\303\252ncia total "
                        "(BT3_GIF_ESTADO_CONFERE=1): todo acerto refeito pelo draw_state completo e comparado" : "");
    }
#endif
}

/* o draw_state do GsGpu_Draw: pela memória com a chave, o completo sem ela */
static int draw_state_gif(int ctx, int type, GsDraw *d, float *us, float *vs) {
    int topo = type == 1 ? 1 : type == 0 ? 2 : 0, sprite = type == 6, r;
    EstMem *e = &sEstGif[ctx & 1];

    if (!sGif.lido) {
        gif_estado_le();
    }
    if (!sGif.liga) {
        return draw_state(ctx, topo, sprite, 0, d, us, vs);
    }
    sGif.prims++;
    sEstBase = sEstGif;
    if (est_acerta(ctx, 0, d)) {
        sGif.acertos++;
        *us = e->us;
        *vs = e->vs;
        sWholeFrame = 0;
        if (!((gGs.prim >> 4) & 1) && sprite) {
            gsTargets[d->target].stale = 0;
        }
        if (!sGif.confere) {
            sEstBase = sEst;
            return 1;
        }
        {
            GsDraw c;
            float cu, cv;
            Tex *lembrado = sLast;
            r = draw_state(ctx, topo, sprite, 0, &c, &cu, &cv);
            sGif.conferidos++;
            if (r != 1 || memcmp(&c, d, sizeof(c)) != 0 || cu != *us || cv != *vs || sLast != lembrado || sWholeFrame != 0) {
                sGif.divergencias++;
                sGif.divDesenho += r != 1 || memcmp(&c, d, sizeof(c)) != 0;
                sGif.divEscala += cu != *us || cv != *vs;
                sGif.divLast += sLast != lembrado;
                sGif.divInteira += sWholeFrame != 0;
            }
            if (r) {
                memcpy(d, &c, sizeof(c));
                *us = cu;
                *vs = cv;
            }
        }
    } else {
        r = draw_state(ctx, topo, sprite, 0, d, us, vs);
    }
    if (r && !sWholeFrame) {
        est_guarda(ctx, 0, d, *us, *vs);
        sGif.naoGuarda += !e->valido;
    } else {
        e->valido = 0;
        sGif.recusas += !r;
    }
    sEstBase = sEst;
    return r;
}
#define DRAW_STATE_GIF(ctx, type, d, us, vs) draw_state_gif(ctx, type, d, us, vs)

#ifdef PORT_X360
/* (BT3_GIF_ESTADO) o trecho no diário (GsDraw_DesenhoResumo) e, com final 1, o acumulado da rodada inteira (o Port_Sair: a
   janela do roteiro emudece os trechos, e é nela que fica a luta) */
void GsDraw_GifEstadoResumo(int final) {
    extern void Diario_Escrever(const char *formato, ...);
    static unsigned sQuadroAntes;
    GifEstado *g = &sGif;
    unsigned nq;
    double q;
    if (!sGif.liga) {
        return;
    }
    sGif.quadros = gGsFrame - sQuadroAntes; /* o trecho (no final, o que ainda não entrou num trecho) entra no acumulado */
    if (final) {
        g = &sGifTotal;
    }
    sQuadroAntes = gGsFrame;
    sGifTotal.quadros += sGif.quadros;
    sGifTotal.prims += sGif.prims;
    sGifTotal.acertos += sGif.acertos;
    sGifTotal.recusas += sGif.recusas;
    sGifTotal.naoGuarda += sGif.naoGuarda;
    sGifTotal.conferidos += sGif.conferidos;
    sGifTotal.divergencias += sGif.divergencias;
    sGifTotal.divDesenho += sGif.divDesenho;
    sGifTotal.divEscala += sGif.divEscala;
    sGifTotal.divLast += sGif.divLast;
    sGifTotal.divInteira += sGif.divInteira;
    nq = g->quadros;
    q = nq ? (double)nq : 1.0;
    Diario_Escrever("gs: estado da GIF (BT3_GIF_ESTADO)%s: %u quadros; por quadro %.1f primitivas diretas, %.1f pela mem\303\263ria "
                    "(%.1f%%), %.1f recusadas pelo draw_state (passes s\303\263 do PS2), %.1f que deram certo e n\303\243o "
                    "entraram na mem\303\263ria (alvo como textura, substitui\303\247\303\243o, branca)",
                    final ? ", a rodada inteira" : "", nq, g->prims / q, g->acertos / q,
                    g->prims ? 100.0 * g->acertos / g->prims : 0.0, g->recusas / q, g->naoGuarda / q);
    if (sGif.confere) {
        Diario_Escrever("gs: estado da GIF: confer\303\252ncia total (BT3_GIF_ESTADO_CONFERE)%s: %u acertos refeitos pelo "
                        "draw_state completo, %u diverg\303\252ncias (desenho %u, escala da textura %u, sLast %u, sWholeFrame %u)",
                        final ? ", a rodada inteira" : "", g->conferidos, g->divergencias, g->divDesenho, g->divEscala,
                        g->divLast, g->divInteira);
    }
    {
        int liga = sGif.liga, confere = sGif.confere, lido = sGif.lido;
        memset(&sGif, 0, sizeof(sGif));
        sGif.liga = liga;
        sGif.confere = confere;
        sGif.lido = lido;
    }
}
#endif
#else
#define DRAW_STATE_GIF(ctx, type, d, us, vs) draw_state(ctx, (type) == 1 ? 1 : (type) == 0 ? 2 : 0, (type) == 6, 0, d, us, vs)
#endif

#ifdef GS_GIF_VERT
/* (BT3_GIF_VERTICES=1, com o decodificador do gs_core.c) O desenho seguido com o mesmo estado. Um efeito manda uma
   primitiva depois da outra com os mesmos registradores (o PRIM e o TEX0 regravados iguais), e cada uma refazia o estado
   (o draw_state, ou a memória do BT3_GIF_ESTADO) e o corpo do GsGpu_Draw para no fim juntar os vértices ao desenho
   anterior (same_state). Aqui, depois de um triângulo (tipo 3, sem FST) que o GsGpu_Draw completo juntou ou abriu, o
   estado fica armado com a testemunha de que nada que ele lê mudou: os registradores da chave do est_acerta no contexto, o
   quadro, a tabela de alvos (sAlvosMuda), a época das páginas, a branca, o pacote, a entrada do cache da textura ainda no
   lugar com o mesmo TEX0, TEXA e gen, o alvo em tbp / 32 que não virou textura, a contagem de desenhos e de vértices da
   lista (nenhum desenho, de nenhum caminho, entrou no meio), os marcadores (GsGpu_Native: âncora do HUD, vista do Tag Team,
   cadeia do desfoque), o FX_OFF, o alvo principal e a textura da parede. Com a testemunha igual, o draw_state daria o mesmo
   desenho (o est_acerta já se apoia nisso, com menos), e o corpo, para um triângulo sem FST fora do HUD do Tag Team, do 16:9
   e da parede, só põe os três vértices (put, com a mesma escala da textura e o mesmo zmax), conta o desenho no alvo e junta
   ao último (same_state daria igual: o último é ele, ou um com os mesmos campos comparados; e o date_snapshot não faz nada
   com o último de mesmo alvo e DATE). Os efeitos fora do d que o draw_state deixaria: o sLast (a mesma entrada) e o
   sWholeFrame (0 num triângulo). Qualquer GsGpu_Draw pelo caminho completo desarma, e só um que chega ao fim arma.
   Na conferência (BT3_GIF_VERTICES_CONFERE=1) a continuação é calculada e desfeita, o GsGpu_Draw completo roda (a imagem é a
   dele), e os desenhos, os vértices e o estado diferentes contam divergências. */
typedef struct Segue {
    int armado, ctx, gouraud, src;
    uint64_t prim, t0, test, cl, sc, frame, zbuf, alpha, fba, tex1, texa;
    uint32_t quadro, alvos, epoch, gen, nativos, fx, hud, nDraws, nVerts;
    int anchor, mainFbp, target, pack;
    uint64_t wall;
    GsTex white, dtex;
    Tex *tex;
    GsDraw *draws;
    float us, vs, zmax;
} Segue;
static Segue sSeg;
static uint32_t sSegNativos; /* sobe a cada GsGpu_Native (os marcadores mudam a âncora, a vista, a cadeia do desfoque) */
typedef struct SegueN {
    uint32_t chamadas, seguidas, armados, conferidas, divergencias, divDesenhos, divVertices, divEstado, quadros;
} SegueN;
static SegueN sSegN, sSegTotal;
#ifdef BT3_TESTE_GIF_VERT
static int sSegEstraga; /* (o teste no host) 1: a continuação erra a cor do segundo vértice */
#endif

/* (BT3_GIF_VERTICES_DIAG) por que um GsGpu_Draw completo que chegou ao fim não armou (o índice do primeiro motivo), e por
   que um triângulo armado não seguiu (o primeiro campo da testemunha diferente) */
enum { SA_TIPO6, SA_TIPO1, SA_TIPO0, SA_FST, SA_TBO, SA_TEXTO, SA_ALVO_TEX, SA_PAREDE, SA_NATIVO, SA_ANCORA8, SA_HUD_TAG,
       SA_SEM_ENTRADA, SA_N };
static const char *const kSaNome[SA_N] = {"sprite", "linha", "ponto", "FST", "TBO", "texto da luta", "alvo como textura",
                                          "parede", "nativo", "\303\242ncora 8", "HUD do Tag Team", "textura fora da mem\303\263ria"};
enum { SV_CTX, SV_ESPACO, SV_LISTA, SV_DESENHOS, SV_VERTICES, SV_QUADRO, SV_ALVOS, SV_EPOCA, SV_BRANCA, SV_MARCADOR, SV_FX,
       SV_HUD, SV_ANCORA, SV_PRINCIPAL, SV_PAREDE, SV_PRIM, SV_TEX0, SV_TEST, SV_ALPHA, SV_OUTROS, SV_TEXTURA, SV_SRC, SV_N };
static const char *const kSvNome[SV_N] = {"contexto", "sem imagem ou sem espa\303\247o", "lista trocada", "desenho no meio",
                                          "v\303\251rtices no meio", "quadro", "alvos", "\303\251poca", "branca ou pacote",
                                          "marcador", "FX_OFF", "vista do Tag Team", "\303\242ncora", "alvo principal", "parede",
                                          "PRIM", "TEX0", "TEST", "ALPHA", "CLAMP, SCISSOR, FRAME, ZBUF, FBA, TEX1 ou TEXA",
                                          "entrada da textura", "alvo em tbp"};
static uint32_t sSaN[SA_N], sSvN[SV_N], sSegDesarmado, sSegTipo[8], sSegCompletos, sSegFim;

/* o fim do GsGpu_Draw completo: arma se a próxima primitiva igual pode seguir sem ele */
static void segue_arma(int type, int ctx, int fst, int tbo, int battleText, const GsDraw *d, float us, float vs, float zmax,
                       int gouraud) {
    uint64_t t0 = gGs.tex0[ctx];
    int tme = (int)((gGs.prim >> 4) & 1);
    Segue *a = &sSeg;

    if (gGsGifVertDiag) {
        int m = type == 6 ? SA_TIPO6 : type == 1 ? SA_TIPO1 : type == 0 ? SA_TIPO0 : fst ? SA_FST : tbo ? SA_TBO :
                battleText ? SA_TEXTO : d->tex_is_target ? SA_ALVO_TEX : d->wall ? SA_PAREDE : d->native ? SA_NATIVO :
                gsAnchor == 8 ? SA_ANCORA8 : (tagHudViewport && gsTargets[d->target].fbp == (uint32_t)gGsMainFbp) ? SA_HUD_TAG :
                (tme && (sLast == NULL || sLast->tex != d->tex || sLast->replaced || d->tex == gsWhite)) ? SA_SEM_ENTRADA : -1;
        sSegFim++;
        if (m >= 0) {
            sSaN[m]++;
        }
    }
    if (type != 3 || fst || tbo || battleText || d->tex_is_target || d->wall || d->native || gsAnchor == 8 ||
        (tagHudViewport && gsTargets[d->target].fbp == (uint32_t)gGsMainFbp) ||
        (tme && (sLast == NULL || sLast->tex != d->tex || sLast->replaced || d->tex == gsWhite))) {
        return;
    }
    a->ctx = ctx;
    a->gouraud = gouraud;
    a->prim = gGs.prim;
    a->t0 = t0;
    a->test = gGs.test[ctx];
    a->cl = gGs.clamp[ctx];
    a->sc = gGs.scissor[ctx];
    a->frame = gGs.frame[ctx];
    a->zbuf = gGs.zbuf[ctx];
    a->alpha = gGs.alpha[ctx];
    a->fba = gGs.fba[ctx];
    a->tex1 = gGs.tex1[ctx];
    a->texa = gGs.texa;
    a->quadro = gGsFrame;
    a->alvos = sAlvosMuda;
    a->epoch = gGsPageEpoch;
    a->white = gsWhite;
    a->pack = sTexPackOn;
    a->nativos = sSegNativos;
    a->fx = gsFxOff;
    a->hud = (uint32_t)tagHudViewport;
    a->anchor = gsAnchor;
    a->mainFbp = gGsMainFbp;
    a->wall = sWallTex0;
    a->draws = gsDraws;
    a->nDraws = gsDrawCount;
    a->nVerts = gsVertCount;
    a->target = d->target;
    a->dtex = d->tex;
    a->tex = tme ? sLast : NULL;
    a->gen = tme ? sLast->gen : 0;
    a->src = tme ? alvo_acha((uint32_t)((t0 & 0x3FFF) / 32)) : -1;
    a->us = us;
    a->vs = vs;
    a->zmax = zmax;
    a->armado = 1;
    sSegN.armados++;
}

/* 1: o triângulo pode seguir o desenho armado (a testemunha igual e espaço na lista, como o GsGpu_Draw pede) */
static int segue_valida(int ctx) {
    const Segue *a = &sSeg;
    const Tex *t;

    if (!a->armado || a->ctx != ctx || GS_NO_PICTURE || gsVertCount + 6 > CAP_VERTS || gsDrawCount == CAP_DRAWS ||
        a->draws != gsDraws || a->nDraws != gsDrawCount || a->nVerts != gsVertCount || a->quadro != gGsFrame ||
        a->alvos != sAlvosMuda || a->epoch != gGsPageEpoch || a->white != gsWhite || a->pack != sTexPackOn ||
        a->nativos != sSegNativos || a->fx != gsFxOff || a->hud != (uint32_t)tagHudViewport || a->anchor != gsAnchor ||
        a->mainFbp != gGsMainFbp || a->wall != sWallTex0) {
        return 0;
    }
    if (a->prim != gGs.prim || a->t0 != gGs.tex0[ctx] || a->test != gGs.test[ctx] || a->cl != gGs.clamp[ctx] ||
        a->sc != gGs.scissor[ctx] || a->frame != gGs.frame[ctx] || a->zbuf != gGs.zbuf[ctx] || a->alpha != gGs.alpha[ctx] ||
        a->fba != gGs.fba[ctx] || a->tex1 != gGs.tex1[ctx] || a->texa != gGs.texa) {
        return 0;
    }
    if (a->tex != NULL) {
        t = a->tex;
        if (!(t < &sTex[gsTexCount] && t->tex == a->dtex && t->tex0 == (a->t0 & 0x1FFFFFFFFFFFFFFFull) && t->texa == a->texa &&
              t->gen == a->gen)) {
            return 0;
        }
        if (a->src >= 0 && (a->t0 & 0x1F) == 0 && gsTargets[a->src].cleared &&
            gsTargets[a->src].gen == gGsPageGen[gsTargets[a->src].fbp & 511]) {
            return 0; /* (o alvo em tbp / 32 viraria a textura) */
        }
    }
    return 1;
}

/* (BT3_GIF_VERTICES_DIAG) o primeiro campo da testemunha que difere, na ordem do segue_valida */
static int segue_motivo(int ctx) {
    const Segue *a = &sSeg;
    const Tex *t = a->tex;
    if (a->ctx != ctx) return SV_CTX;
    if (GS_NO_PICTURE || gsVertCount + 6 > CAP_VERTS || gsDrawCount == CAP_DRAWS) return SV_ESPACO;
    if (a->draws != gsDraws) return SV_LISTA;
    if (a->nDraws != gsDrawCount) return SV_DESENHOS;
    if (a->nVerts != gsVertCount) return SV_VERTICES;
    if (a->quadro != gGsFrame) return SV_QUADRO;
    if (a->alvos != sAlvosMuda) return SV_ALVOS;
    if (a->epoch != gGsPageEpoch) return SV_EPOCA;
    if (a->white != gsWhite || a->pack != sTexPackOn) return SV_BRANCA;
    if (a->nativos != sSegNativos) return SV_MARCADOR;
    if (a->fx != gsFxOff) return SV_FX;
    if (a->hud != (uint32_t)tagHudViewport) return SV_HUD;
    if (a->anchor != gsAnchor) return SV_ANCORA;
    if (a->mainFbp != gGsMainFbp) return SV_PRINCIPAL;
    if (a->wall != sWallTex0) return SV_PAREDE;
    if (a->prim != gGs.prim) return SV_PRIM;
    if (a->t0 != gGs.tex0[ctx]) return SV_TEX0;
    if (a->test != gGs.test[ctx]) return SV_TEST;
    if (a->alpha != gGs.alpha[ctx]) return SV_ALPHA;
    if (a->cl != gGs.clamp[ctx] || a->sc != gGs.scissor[ctx] || a->frame != gGs.frame[ctx] || a->zbuf != gGs.zbuf[ctx] ||
        a->fba != gGs.fba[ctx] || a->tex1 != gGs.tex1[ctx] || a->texa != gGs.texa) return SV_OUTROS;
    if (t != NULL && !(t < &sTex[gsTexCount] && t->tex == a->dtex && t->tex0 == (a->t0 & 0x1FFFFFFFFFFFFFFFull) &&
                       t->texa == a->texa && t->gen == a->gen)) return SV_TEXTURA;
    return SV_SRC;
}

/* o que o GsGpu_Draw completo faz com um triângulo armado: os três vértices, o alvo e a junção ao último desenho */
static void segue_emite(const GsVertex *v, int junta_alfa) {
    const Segue *a = &sSeg;
    GsDraw *last = &gsDraws[gsDrawCount - 1];
    int i;

#ifdef GS_ALFA
    sAlfaCpu = 0;
#endif
    for (i = 0; i < 3; i++) {
        const GsVertex *c = a->gouraud ? &v[i] : &v[2];
        float s = v[i].s * a->us, t = v[i].t * a->vs, q = v[i].q != 0.0f ? v[i].q : 1.0f;
#ifdef BT3_TESTE_GIF_VERT
        if (sSegEstraga && i == 1) {
            put(&v[i], v[i].x, v[i].y, s, t, q, (uint8_t)(c->r ^ 1), c->g, c->b, c->a, a->zmax);
            continue;
        }
#endif
        put(&v[i], v[i].x, v[i].y, s, t, q, c->r, c->g, c->b, c->a, a->zmax);
    }
    gsTargets[a->target].draws++;
    gsTargets[a->target].gen = gGsPageGen[gsTargets[a->target].fbp & 511];
#ifdef GS_ALFA
    if (junta_alfa) {
        gs_alfa_junta(sAlfa[sJogo], gsDrawCount - 1, sAlfaCpu, 1);
    }
#endif
    (void)junta_alfa;
    last->count += 3;
    if (a->tex != NULL) {
        sLast = a->tex;
    }
    sWholeFrame = 0;
    sSeg.nVerts = gsVertCount;
}

void GsGpu_Draw_cortes_corpo(int type, int ctx, const GsVertex *v);
/* o GsGpu_Draw com a chave: a gravação da conferência do decodificador, a continuação ou o corpo completo */
static void segue_desenha(int type, int ctx, const GsVertex *v) {
    if (gGsGifVertGrava != NULL) {
        gGsGifVertGrava(type, ctx, v);
    }
    sSegN.chamadas++;
    if (gGsGifVertDiag) {
        sSegTipo[type & 7]++;
        if (type == 3 && !sSeg.armado) {
            sSegDesarmado++;
        } else if (type == 3 && !segue_valida(ctx)) {
            sSvN[segue_motivo(ctx)]++;
        }
    }
    if (type == 3 && segue_valida(ctx)) {
        if (!gGsGifVertConf) {
            segue_emite(v, 1);
            sSegN.seguidas++;
            return;
        }
        {
            GsDraw *last = &gsDraws[gsDrawCount - 1];
            uint32_t first = gsVertCount, nDraws = gsDrawCount, cnt0 = last->count, draws0, gen0, pDraws, pGen, pCount;
            int t = sSeg.target, wf0 = sWholeFrame, dd, dv, de;
            Tex *last0 = sLast, *pLast;
            float zm0 = gsZMax;
            Vtx pv[3];
            draws0 = gsTargets[t].draws;
            gen0 = gsTargets[t].gen;
            segue_emite(v, 0);
            memcpy(pv, &gsVerts[first], sizeof(pv));
            pCount = last->count;
            pLast = sLast;
            pDraws = gsTargets[t].draws;
            pGen = gsTargets[t].gen;
            gsVertCount = first; /* desfeita: o GsGpu_Draw completo vale */
            last->count = cnt0;
            gsTargets[t].draws = draws0;
            gsTargets[t].gen = gen0;
            sLast = last0;
            gsZMax = zm0;
            sWholeFrame = wf0;
            sSeg.armado = 0;
            GsGpu_Draw_cortes_corpo(type, ctx, v);
            sSegN.conferidas++;
            dd = gsDrawCount != nDraws || last->count != pCount;
            dv = gsVertCount != first + 3 || memcmp(&gsVerts[first], pv, sizeof(pv)) != 0;
            de = sLast != pLast || gsTargets[t].draws != pDraws || gsTargets[t].gen != pGen || sWholeFrame != 0;
            if (dd || dv || de) {
                sSegN.divergencias++;
                sSegN.divDesenhos += dd;
                sSegN.divVertices += dv;
                sSegN.divEstado += de;
            }
            return;
        }
    }
    sSeg.armado = 0;
    sSegCompletos++;
    GsGpu_Draw_cortes_corpo(type, ctx, v);
}

#ifdef BT3_TESTE_GIF_VERT
/* (o teste no host) liga o erro de propósito da continuação e devolve os contadores: chamadas, seguidas, armados,
   conferidas, divergências, desenhos, vértices, estado */
void GsDraw_SegueTeste(int estraga, uint32_t *n) {
    sSegEstraga = estraga;
    n[0] = sSegN.chamadas;
    n[1] = sSegN.seguidas;
    n[2] = sSegN.armados;
    n[3] = sSegN.conferidas;
    n[4] = sSegN.divergencias;
    n[5] = sSegN.divDesenhos;
    n[6] = sSegN.divVertices;
    n[7] = sSegN.divEstado;
}
/* (o teste no host) as contagens do diagnóstico: n[0] completos, n[1] chegaram ao fim, n[2] armaram, n[3] soma dos motivos
   de não armar, n[4] triângulos desarmados, n[5] soma dos motivos de não seguir, n[6] triângulos */
void GsDraw_SegueDiagTeste(uint32_t *n) {
    int k;
    n[0] = sSegCompletos;
    n[1] = sSegFim;
    n[2] = sSegN.armados;
    n[3] = 0;
    for (k = 0; k < SA_N; k++) {
        n[3] += sSaN[k];
    }
    n[4] = sSegDesarmado;
    n[5] = 0;
    for (k = 0; k < SV_N; k++) {
        n[5] += sSvN[k];
    }
    n[6] = sSegTipo[3];
}
#ifdef GS_ALFA
/* (o teste no host, com o BT3_ALFA_ORIGEM) o alfa exato de cada desenho da lista da gravação */
const unsigned char *GsDraw_AlfaTeste(void) {
    return sAlfa[sJogo];
}
#endif
#endif
#ifdef PORT_X360
/* (BT3_GIF_VERTICES) o trecho no diário e, com final 1, a rodada inteira (o Port_Sair) */
void GsDraw_GifSegueResumo(int final) {
    extern void Diario_Escrever(const char *formato, ...);
    static unsigned sQuadroAntes;
    SegueN *g = &sSegN;
    double q;
    if (gGsGifVert != 1) {
        return;
    }
    sSegN.quadros = gGsFrame - sQuadroAntes;
    sQuadroAntes = gGsFrame;
    sSegTotal.chamadas += sSegN.chamadas;
    sSegTotal.seguidas += sSegN.seguidas;
    sSegTotal.armados += sSegN.armados;
    sSegTotal.conferidas += sSegN.conferidas;
    sSegTotal.divergencias += sSegN.divergencias;
    sSegTotal.divDesenhos += sSegN.divDesenhos;
    sSegTotal.divVertices += sSegN.divVertices;
    sSegTotal.divEstado += sSegN.divEstado;
    sSegTotal.quadros += sSegN.quadros;
    if (final) {
        g = &sSegTotal;
    }
    q = g->quadros ? (double)g->quadros : 1.0;
    Diario_Escrever("gs: v\303\251rtices da GIF, desenho seguido (BT3_GIF_VERTICES)%s: %u quadros; por quadro %.1f primitivas "
                    "diretas, %.1f seguidas sem refazer o estado (%.1f%%), %.1f armadas pelo GsGpu_Draw completo",
                    final ? ", a rodada inteira" : "", g->quadros, g->chamadas / q, g->seguidas / q,
                    g->chamadas ? 100.0 * g->seguidas / g->chamadas : 0.0, g->armados / q);
    if (gGsGifVertConf) {
        Diario_Escrever("gs: v\303\251rtices da GIF: confer\303\252ncia do desenho seguido (BT3_GIF_VERTICES_CONFERE)%s: %u "
                        "continua\303\247\303\265es refeitas pelo GsGpu_Draw completo, %u diverg\303\252ncias (desenhos %u, "
                        "v\303\251rtices %u, estado %u)", final ? ", a rodada inteira" : "", g->conferidas, g->divergencias,
                        g->divDesenhos, g->divVertices, g->divEstado);
    }
    if (gGsGifVertDiag && final) { /* (BT3_GIF_VERTICES_DIAG) a rodada inteira */
        char l1[1024], l2[1024];
        int k, n1 = 0, n2 = 0;
        for (k = 0; k < SA_N && n1 < 900; k++) {
            n1 += sprintf(l1 + n1, "%s %.1f; ", kSaNome[k], sSaN[k] / q);
        }
        for (k = 0; k < SV_N && n2 < 900; k++) {
            if (sSvN[k] != 0) {
                n2 += sprintf(l2 + n2, "%s %.1f; ", kSvNome[k], sSvN[k] / q);
            }
        }
        l1[n1] = 0;
        l2[n2] = 0;
        Diario_Escrever("gs: v\303\251rtices da GIF: diagn\303\263stico do desenho seguido, a rodada inteira, por quadro: primitivas "
                        "por tipo ponto %.1f, linha %.1f, tri\303\242ngulo %.1f, sprite %.1f; %.1f pelo GsGpu_Draw completo, %.1f "
                        "chegaram ao fim; os que chegaram ao fim e n\303\243o armaram: %s",
                        sSegTipo[0] / q, sSegTipo[1] / q, sSegTipo[3] / q, sSegTipo[6] / q, sSegCompletos / q, sSegFim / q, l1);
        Diario_Escrever("gs: v\303\251rtices da GIF: diagn\303\263stico do desenho seguido: tri\303\242ngulos sem nada armado %.1f "
                        "por quadro; armados que n\303\243o seguiram, pelo primeiro campo diferente: %s", sSegDesarmado / q, l2);
    }
    memset(&sSegN, 0, sizeof(sSegN));
}
#endif
#endif

#if defined(PORT_BIG_ENDIAN) || defined(BT3_TESTE_VU1)
void GsGpu_Draw_cortes_corpo(int type, int ctx, const GsVertex *v);
void GsGpu_Draw(int type, int ctx, const GsVertex *v) {
    GS_CORTES_ENTRA(COR_CPU);
#ifdef GS_GIF_VERT
    if (gGsGifVert < 0) {
        Gs_GifVertLe();
    }
    if (gGsGifVert) { /* (BT3_GIF_VERTICES) */
        segue_desenha(type, ctx, v);
        GS_CORTES_SAI();
        return;
    }
#endif
    GsGpu_Draw_cortes_corpo(type, ctx, v);
    GS_CORTES_SAI();
}
void GsGpu_Draw_cortes_corpo(int type, int ctx, const GsVertex *v) {
#else
void GsGpu_Draw(int type, int ctx, const GsVertex *v) {
#endif
    if (GS_NO_PICTURE) { /* a frame that is only being re-run: nothing is drawn */
        return;
    }
    uint64_t prim = gGs.prim, t0 = gGs.tex0[ctx];
    int fst = (prim >> 8) & 1, gouraud = (prim >> 3) & 1, n = type == 6 ? 2 : type == 3 ? 3 : type == 1 ? 2 : 1;
    float tw = (float)(1u << ((t0 >> 26) & 15)), th = (float)(1u << ((t0 >> 30) & 15)), us, vs;
    float zmax = ((gGs.zbuf[ctx] >> 24) & 15) == 0 ? 4294967295.0f : ((gGs.zbuf[ctx] >> 24) & 15) == 1 ? 16777215.0f : 65535.0f;
    float s[3], t[3], q[3];
    const GsVertex *flat = &v[n - 1];
    GsDraw d, *last;
    int i, packed2d = 0;

    if (gsVertCount + 6 > CAP_VERTS || gsDrawCount == CAP_DRAWS) {
        return;
    }
    if (!DRAW_STATE_GIF(ctx, type, &d, &us, &vs)) { /* (BT3_GIF_ESTADO: pela memória) */
        return;
    }
    int battleText = !d.tex_is_target && sLast != NULL && sLast->tex == d.tex && sLast->battleText;
    int tbo = (prim >> 4) & 1 && ((t0 >> 20) & 0x3F) == TBO_PSM; /* a Tenkaichi Budokai Online picture */
    if (type == 6 || fst) {
        d.sampler &= 7; /* 2D art: never the smaller copies of a replacement */
    }
    if (tbo) {
        d.sampler |= 1 | 8; /* filtered, with its smaller copies, sampled per output pixel (not per GS pixel) */
    }
    if ((type == 6 || fst) && !d.tex_is_target && !tbo) {
        /* 2D art: sprites, and triangles with whole-texel coordinates (the logo, HUD pieces drawn as quads):
           texture coordinates per GS pixel (gs.frag). Not for a texture pack's replacement: that has several
           texels per GS pixel, and sampling it once per GS pixel would show it at the original's resolution. */
        /* The setting "2D filtering" (sSmooth2d): the game's own 2D art is sampled at every output pixel too, inside
           the piece's rectangle of its sheet (gs.frag has the rule for it, another than the replacement's). Off,
           a GS pixel of 2D art is one block of output pixels, as on the console. */
        if ((sSmooth2d && d.tex != gsWhite) ||
            (sLast != NULL && sLast->tex == d.tex && sLast->replaced && !(getenv("BT3_TEX_2D") != NULL && atoi(getenv("BT3_TEX_2D")) == 0))) {
            packed2d = 1; /* its rectangle is worked out below, from the vertices */
        } else {
            d.misc[3] = (float)SCALE;
        }
    }
    date_snapshot(&d);
    for (i = 0; i < n; i++) {
        if (fst) {
            s[i] = (float)v[i].u / 16.0f / tw * us;
            t[i] = (float)v[i].v / 16.0f / th * vs;
            q[i] = 1.0f;
        } else {
            s[i] = v[i].s * us;
            t[i] = v[i].t * vs;
            q[i] = v[i].q != 0.0f ? v[i].q : 1.0f;
        }
    }
    if (packed2d) {
        /* A texture pack's replacement as 2D art: sampled per output pixel (it has several texels per original
           texel), but only inside the rectangle of the sheet this piece shows on the console: the original texels
           from the one its first GS pixel takes to the one its last GS pixel takes. Without the limit the
           filtering reaches the neighbouring picture of the sheet (lines along HUD panels). */
        int lo[2] = {0, 0}, hi[2] = {0, 0}, k, axis;
        for (axis = 0; axis < 2; axis++) {
            float size = axis ? th : tw, pmin = 0, pmax = 0, cmin = 0, cmax = 0, cAtMin = 0, cAtMax = 0, step, first, lastc;
            for (k = 0; k < n; k++) {
                /* (a sprite's coordinates are both divided by the SECOND vertex's Q, as below) */
                float pos = axis ? v[k].y : v[k].x, c = (axis ? t[k] : s[k]) / (type == 6 ? q[1] : q[k]) * size;
                if (k == 0 || pos < pmin) { pmin = pos; cAtMin = c; }
                if (k == 0 || pos > pmax) { pmax = pos; cAtMax = c; }
                if (k == 0 || c < cmin) { cmin = c; }
                if (k == 0 || c > cmax) { cmax = c; }
            }
            step = pmax > pmin ? (cmax - cmin) / (pmax - pmin) : 0.0f; /* texels per GS pixel */
            first = cAtMax >= cAtMin ? cmin : cmin + step;             /* lowest coordinate a GS pixel takes */
            lastc = cAtMax >= cAtMin ? cmax - step : cmax;             /* highest */
            lo[axis] = (int)floorf(first + 1.0f / 64.0f);
            /* A mirrored piece (coordinates falling along the screen) starts exactly ON the boundary to the next
               picture of the sheet (16.0 down to 8.0): one GS pixel's worth on the console, but the filtered
               replacement blends that neighbour in over a visible stretch when the piece is drawn enlarged
               (a strip of the yellow layer at the end of the second player's health bar). The boundary itself
               does not count as inside. */
            hi[axis] = (int)floorf(lastc + (cAtMax >= cAtMin ? 1.0f / 64.0f : -1.0f / 64.0f)) + 1;
            if (hi[axis] <= lo[axis]) {
                hi[axis] = lo[axis] + 1;
            }
        }
        d.misc[3] = -(float)SCALE;
        d.rect[0] = (float)lo[0] / tw;
        d.rect[1] = (float)lo[1] / th;
        d.rect[2] = (float)hi[0] / tw;
        d.rect[3] = (float)hi[1] / th;
        d.orig[0] = tw;
        d.orig[1] = th;
        /* A replacement follows its piece smoothly whatever "2D filtering" says: sharp means the game's own art as
           blocks of a GS pixel, which a replacement of several texels per GS pixel is not; held to the GS's grid
           its letters stepped one after the other while a piece glided (BT3_TEX_GRID=1: the grid rule, to compare). */
        d.orig[3] = getenv("BT3_TEX_GRID") != NULL && atoi(getenv("BT3_TEX_GRID")) != 0 ? 0.0f : 1.0f;
    }
    if (type == 3 && sWallTex0 != 0 && t0 == sWallTex0) { /* the wall at the edge of the map (Port_WallMesh) */
        d.wall = 1;
        sWallUs = us;
        sWallVs = vs;
    }
#ifdef GS_ALFA
    sAlfaCpu = 0;
#endif
    d.first = gsVertCount;
    if (type == 6) { /* sprite: two corners, flat colour and depth of the second vertex */
        const GsVertex *a = &v[0], *b = &v[1];
        put(b, a->x, a->y, s[0], t[0], 1.0f, b->r, b->g, b->b, b->a, zmax);
        put(b, b->x, a->y, s[1], t[0], 1.0f, b->r, b->g, b->b, b->a, zmax);
        put(b, a->x, b->y, s[0], t[1], 1.0f, b->r, b->g, b->b, b->a, zmax);
        put(b, b->x, a->y, s[1], t[0], 1.0f, b->r, b->g, b->b, b->a, zmax);
        put(b, b->x, b->y, s[1], t[1], 1.0f, b->r, b->g, b->b, b->a, zmax);
        put(b, a->x, b->y, s[0], t[1], 1.0f, b->r, b->g, b->b, b->a, zmax);
        if (!fst) { /* a sprite's texture coordinates are not divided by Q per pixel: do it here */
            for (i = 0; i < 6; i++) {
                gsVerts[d.first + i].s /= q[1];
                gsVerts[d.first + i].t /= q[1];
            }
        }
        if (fst && !d.tex_is_target && sLast != NULL && sLast->tex == d.tex && sLast->replaced == 3) {
            float rect[8];
            int tbp = (int)(t0 & 0x3FFF), cbp = (int)((t0 >> 37) & 0x3FFF);
            if (MenuText_MapGlyph(tbp, cbp, (int)tw, (int)th,
                                  v[0].u/16.0f, v[0].v/16.0f, v[1].u/16.0f, v[1].v/16.0f, rect)) {
                float originalHeight = (v[1].v-v[0].v)/16.0f;
                float yScale = (v[1].y-v[0].y)/originalHeight;
                float y0 = v[0].y - rect[4]*yScale, y1 = v[1].y + rect[5]*yScale;
                int k;
                /* The extra space changes only the drawn quad. Font_DrawGlyph still returns the original
                   advance, so wrapping, alignment and the following character's position are unchanged. */
                for (k = 0; k < 6; k++) {
                    Vtx *o = &gsVerts[d.first+k];
                    int right = k == 1 || k == 3 || k == 4, bottom = k == 2 || k == 4 || k == 5;
                    o->y = bottom ? y1 : y0;
                    o->s = (rect[0]+0.5f+(right ? rect[2] : 0))/rect[6];
                    o->t = (rect[1]+0.5f+(bottom ? rect[3] : 0))/rect[7];
                }
                d.rect[0]=rect[0]/rect[6]; d.rect[1]=rect[1]/rect[7];
                d.rect[2]=(rect[0]+rect[2])/rect[6]; d.rect[3]=(rect[1]+rect[3])/rect[7];
                d.orig[0]=rect[6]; d.orig[1]=rect[7]; d.orig[3]=1.0f; d.misc[3]=-(float)SCALE;
            }
        }
    } else {
        for (i = 0; i < n; i++) {
            const GsVertex *c = gouraud ? &v[i] : flat;
            put(&v[i], v[i].x, v[i].y, s[i], t[i], q[i], c->r, c->g, c->b, c->a, zmax);
        }
    }
    if (d.tex_is_target && type == 6 && v[1].x != v[0].x && v[1].y != v[0].y) {
        /* The GS evaluates texture coordinates at whole pixel positions, a GPU at pixel centres, half a pixel
           later. For one buffer drawn into another that half pixel is not cosmetic: the blur steps of the glow
           chain sample one texel apart on purpose (each step should average two texels and move the picture
           back and forth by half a texel); evaluated at pixel centres they do not blur and move it a whole texel
           every round, which showed as a displaced copy of the scenery in the sky. The coordinates are taken
           half a pixel back instead. (Moving the sprite itself left its first row and column undrawn: a line
           of the wrong brightness along the top of the picture.) */
        float ds = 0.5f * (gsVerts[d.first + 1].s - gsVerts[d.first].s) / (v[1].x - v[0].x);
        float dt = 0.5f * (gsVerts[d.first + 2].t - gsVerts[d.first].t) / (v[1].y - v[0].y);
        uint32_t k;
        for (k = d.first; k < gsVertCount; k++) {
            gsVerts[k].s -= ds;
            gsVerts[k].t -= dt;
        }
        /* the user's strength for the glare and the glow: the pass that adds the blurred buffer to the picture */
        if (gsGlowPercent != 100 && (uint32_t)(gGs.frame[ctx] & 0x1FF) == (uint32_t)GS_FBP_QUADRO && ((gGs.prim >> 6) & 1) &&
            (gGs.alpha[ctx] & 0xFF) == 0x68) {
            for (k = d.first; k < gsVertCount; k++) {
                gsVerts[k].r = (uint8_t)(gsVerts[k].r * gsGlowPercent / 100 > 255 ? 255 : gsVerts[k].r * gsGlowPercent / 100);
                gsVerts[k].g = (uint8_t)(gsVerts[k].g * gsGlowPercent / 100 > 255 ? 255 : gsVerts[k].g * gsGlowPercent / 100);
                gsVerts[k].b = (uint8_t)(gsVerts[k].b * gsGlowPercent / 100 > 255 ? 255 : gsVerts[k].b * gsGlowPercent / 100);
            }
        }
    }
#ifdef PORT_BIG_ENDIAN
    /* A transição de câmeras cobre a vista inteira, mesmo em tiras estreitas. */
    if (Port_IsWide() && !gPortMenuMode && !sWholeFrame && !d.tex_is_target && (type == 6 || fst) && gsTargets[d.target].fbp == (uint32_t)GS_FBP_QUADRO) {
#else
    /* A piece of a side panel of the HUD (a health bar, a portrait) that can be seen was drawn: the frame it was
       in. What the overlay shows with the HUD (the players' names of an online fight, ui.cpp) asks through
       GsDraw_HudShown, and is not there in an intro or wherever else the game leaves the HUD out. */
    if ((gsAnchor == 1 || gsAnchor == 2 || gsAnchor == 5 || gsAnchor == 6) && (type == 6 || fst) && v[type == 6 ? 1 : 0].a != 0) {
        if (gGsFrame - sHudFrame > 6 || !sHudSeen) { /* BT3_HUD_LOG (testing): when the HUD comes back */
            static int log = -1;
            if (log < 0) { log = getenv("BT3_HUD_LOG") != NULL; }
            if (log) { fprintf(stderr, "hud: drawn from frame %u (last at %u)\n", gGsFrame, sHudSeen ? sHudFrame : 0); }
        }
        sHudFrame = gGsFrame;
        sHudSeen = 1;
    }
    /* (Not the cross-fade's picture: it is the whole frame as it was shown, wide view and all, drawn back over the
       whole frame in strips. Each strip is narrower than the screen, so the rule below took it for a piece of 2D
       art and the old shot was drawn at three quarters of the width over the new one: seen by the user.) */
    if (Port_IsWide() && (!gPortMenuMode || (gsAnchor == 7 && Port_PageAspectMilli() > 1340) ||
                          (battleText && Port_PageAspectMilli() > 1340)) &&
        !sWholeFrame && !d.tex_is_target && !tbo && (type == 6 || fst || battleText || gsAnchor == 8) &&
        gsTargets[d.target].fbp == (uint32_t)gGsMainFbp) {
#endif
        /* Widescreen. The 3D scene is projected for a 16:9 picture by the game itself; 2D art is laid out for
           4:3 and would come out a third too wide. Each 2D piece is narrowed to 3/4 about a fixed point:
             (not in the menus: their pages are shown whole, stretched to the width; see Port_WideFactor)
             - in a fight, the left edge, the right edge or the middle for the HUD's left panel, right panel and
               centre parts (markers from the HUD code), so the panels sit at the screen's edges;
             - any other 2D piece, the middle of the screen (see below).
           Only what is drawn into the picture itself: the work buffers of the effects and of the shadow are
           filled with 2D rectangles too, and narrowing those left unfilled bands and stripes in them.
           Left alone: full-screen fills and fades (untextured, full height), and in a fight sprites as wide as
           the screen (flashes, speed lines) and 2D triangles outside the HUD. Battle text is kept in proportion
           even when its atlas piece is almost as wide as the screen. The announcement's mask, streak and rotated
           pieces use the same scale as its word, so their alpha and additive passes remain aligned. */
        float x0 = gsVerts[d.first].x, x1 = x0, y0 = gsVerts[d.first].y, y1 = y0, pivot = -1.0f;
        uint32_t k;
        for (k = d.first; k < gsVertCount; k++) {
            if (gsVerts[k].x < x0) { x0 = gsVerts[k].x; }
            if (gsVerts[k].x > x1) { x1 = gsVerts[k].x; }
            if (gsVerts[k].y < y0) { y0 = gsVerts[k].y; }
            if (gsVerts[k].y > y1) { y1 = gsVerts[k].y; }
        }
        if (type == 6 && !d.mode[0] && y1 - y0 >= 400.0f && !battleText) {
            pivot = -1.0f;
        } else if (x1 - x0 >= 480.0f && gsAnchor != 5 && gsAnchor != 6 && gsAnchor != 8 && !battleText) {
            /* Other screen-wide flashes and speed lines still reach the edges. Announcement bands and streaks
               follow their word's width so the mask and additive layers stay together. */
            pivot = -1.0f;
        } else if (gsAnchor == 7) {
            /* Loading animations keep their left margin and sprite proportions, even in menu mode.
               Scattered items already have their positions spread over the wider page by loading.c. */
            pivot = 0.0f;
        } else if (gsAnchor != 0) {
            pivot = (gsAnchor == 1 || gsAnchor == 5) ? 0.0f : (gsAnchor == 2 || gsAnchor == 6) ? 512.0f : 256.0f;
            if (sHudLayout == 2) {
                pivot = 256.0f;
            } else
            if (gsAnchor == 4) { /* a part without a fixed side (captions: technique names): the side it is on */
                float cx = (x0 + x1) * 0.5f;
                pivot = x1 <= 300.0f || cx < 180.0f ? 0.0f : x0 >= 212.0f || cx > 332.0f ? 512.0f : 256.0f;
            }
        } else {
            /* 2D outside the HUD (the pause menu, messages): one page about the middle of the screen. (Narrowing
               each piece about its own middle pulled panels apart and spread the letters of the text.) A marker
               the game places over a fighter is pulled a little towards the middle by this: known, not handled.
               Sprites as wide as the screen (flashes, speed lines) are left alone. */
            pivot = 256.0f;
        }
#if defined(BT3_GPU_FALSO)
        gGsPivos[pivot < 0.0f ? (type == 6 && !d.mode[0] && y1 - y0 >= 400.0f ? 0 : 1) : gsAnchor >= 1 && gsAnchor <= 4 ? gsAnchor + 1 : 6]++;
#endif
        if (pivot >= 0.0f) {
            float narrow = 1333.333f / (float)Port_AspectMilli(); /* 3/4 at 16:9, 9/16 at 21:9 */
            for (k = d.first; k < gsVertCount; k++) {
                gsVerts[k].x = pivot + (gsVerts[k].x - pivot) * narrow;
            }
        }
    }
    if (tagHudViewport && !tbo && gsTargets[d.target].fbp == (uint32_t)gGsMainFbp) {
        int timer=tagHudViewport==0x54;
        int r[4],bottom=!timer && (tagHudViewport&0x20);
        TagView_HudRect(tagHudViewport,r);
        if(timer) {r[0]=r[1]=0;r[2]=512;r[3]=448;}
        float scale=r[2]==512 && r[3]==448?1.0f:0.5f;
        float x=r[0],y=r[1];
        if(timer) { scale=0.5f; x=128.0f; }
        float panelInset=0;
        if(!timer && r[1]==0 && r[2]==256 && r[0]==0 && (gsAnchor==2||gsAnchor==6)) panelInset=-12;
        if(!timer && r[1]==0 && r[2]==256 && r[0]==256 && (gsAnchor==1||gsAnchor==5)) panelInset=12;
        if(r[2]==512 && r[3]==224) panelInset=(gsAnchor==1||gsAnchor==5)?0:
            (gsAnchor==2||gsAnchor==6)?256:128;
        for(uint32_t k=d.first;k<gsVertCount;k++) {
            gsVerts[k].x=x+panelInset+gsVerts[k].x*scale;
            gsVerts[k].y=y+(bottom?r[3]-448*scale:0)+gsVerts[k].y*scale;
        }
        d.scissor[0]=timer?0:(int)x*SCALE; d.scissor[1]=(int)y*SCALE;
        d.scissor[2]=r[2]*SCALE; d.scissor[3]=r[3]*SCALE;
#ifdef PORT_X360
        /* (360, pendência 27) a arte 2D do jogo reduzida na vista: o backend prende as leituras aos texels da peça
           (reduzida_usa no gs_d3d.cpp). O orig[2] é o alfa do pacote de texturas, modo 3, que o 360 não tem; fica 0
           em todo desenho sem redução. */
        if(scale!=1.0f && d.mode[0]==1 && d.misc[3]>0.0f) d.orig[2]=scale;
#endif
    }
    d.count = gsVertCount - d.first;
    gsTargets[d.target].draws++;
    gsTargets[d.target].gen = gGsPageGen[gsTargets[d.target].fbp & 511];
    last = gsDrawCount ? &gsDraws[gsDrawCount - 1] : NULL;
    if (last != NULL && same_state(last, &d)) {
#ifdef GS_ALFA
        gs_alfa_junta(sAlfa[sJogo], gsDrawCount - 1, sAlfaCpu, 1);
#endif
        last->count += d.count; /* same state as the previous primitive: one draw call */
    } else {
#ifdef GS_ALFA
        gs_alfa_junta(sAlfa[sJogo], gsDrawCount, sAlfaCpu, 0);
#endif
        gsDraws[gsDrawCount++] = d;
    #if defined(PORT_BIG_ENDIAN) || defined(BT3_GPU_FALSO)
#ifdef GS_LOTES
    GS_RELOGIO();
    gs_lotes_passo();
#else
    GS_RELOGIO();
#endif
#else
    GS_RELOGIO();
#endif
    }
#ifdef GS_GIF_VERT
    if (gGsGifVert == 1) { /* (BT3_GIF_VERTICES) a próxima primitiva igual pode seguir este desenho */
        segue_arma(type, ctx, fst, tbo, battleText, &d, us, vs, zmax, gouraud);
    }
#endif
}

#ifdef BT3_GS_ESPERAS
/* (F5, etapa 8, gravação, seção 15 da nota) O fecho dos três GsGpu_DrawVu*: juntar ao desenho anterior ou abrir outro. É o
   mesmo de antes, com o bloco uniforme montado direto na vaga seguinte do gsVuUni (os 304 bytes não são mais copiados da
   pilha para a lista a cada desenho novo; num desenho que junta, a vaga fica para o próximo, e nada lê o gsVuUni além da
   contagem) e as comparações feitas palavra a palavra em linha no lugar das chamadas ao memcmp (o resultado é o mesmo:
   memcmp igual a 0 é todas as palavras iguais). Num quadro de luta metade dos desenhos junta, e cada junção compara o
   bloco inteiro. */
#define VU_U (*pu)
static int iguais32(const void *a, const void *b, unsigned n) {
    const uint32_t *x = (const uint32_t *)a, *y = (const uint32_t *)b;
    unsigned i;
    for (i = 0; i < n; i++) {
        if (x[i] != y[i]) {
            return 0;
        }
    }
    return 1;
}
/* O teste --vu1 entra pelo mesmo ramo da PPC; a x86 plana conserva o corpo original. */
#if defined(PORT_BIG_ENDIAN) || defined(BT3_TESTE_VU1)
#include "../../x360/include/vu_constantes.h"
static int vu_const_modo(void) {
    static int modo = -1;
    if (modo < 0) {
        const char *e = getenv("BT3_VU_CONSTANTES");
        modo = e != NULL ? atoi(e) : 0;
    }
    return modo;
}
static void vu_limpa_constantes(Vu0Uniform *u, int familia) {
    if (vu_const_modo() != 0) vu_limpa_parcial(u, familia);
    else memset(u, 0, sizeof(*u));
}
#include "../../x360/include/vu4_constantes.h"
#ifdef BT3_GPU_FALSO
static int sVu4Confere = -1;
static unsigned sVu4Identidades;
static void vu4_const_confere(const Vu0Uniform *u, const float *c, uint64_t xy, uint64_t z, int acerto) {
    static unsigned acertos, novos;
    if (sVu4Confere < 0) {
        const char *e = getenv("BT3_VU_CONST_CONFERE");
        sVu4Confere = e != NULL && atoi(e) != 0;
    }
    if (!sVu4Confere) return;
    if (!vu4_uniforme_confere(u, c, xy, z)) {
        fprintf(stderr, "FALHA: constantes do cenario diferentes no quadro %u\n", gGsFrame);
        abort();
    }
    acertos += acerto != 0;
    novos += acerto == 0;
    if (acertos + novos == 1 || (acertos + novos) % 100000 == 0) {
        fprintf(stderr, "constantes: cenario: %u acertos, %u novos, 0 diferentes\n", acertos, novos);
    }
}
#endif
#include "../../x360/include/vu_iguais.h"
static int vu_uniforme_igual(const void *a, const void *b) {
    static int ligado = -1;
    if (ligado < 0) {
        const char *e = getenv("BT3_VU_FECHO");
        ligado = e != NULL && atoi(e) != 0;
    }
    if (ligado) {
        if (vu4_uniforme_conhecido(a, b, gGsFrame)) {
#ifdef BT3_GPU_FALSO
            if (sVu4Confere > 0) {
                if (!iguais32(a, b, sizeof(Vu0Uniform) / 4)) {
                    fprintf(stderr, "FALHA: identidade do uniforme incorreta no quadro %u\n", gGsFrame);
                    abort();
                }
                if (++sVu4Identidades == 1 || sVu4Identidades % 100000 == 0) {
                    fprintf(stderr, "constantes: identidade: %u igualdades conferidas, 0 diferentes\n", sVu4Identidades);
                }
            }
#endif
            return 1;
        }
        return vu_iguais4(a, b, sizeof(Vu0Uniform) / 4);
    }
    return iguais32(a, b, sizeof(Vu0Uniform) / 4);
}
#endif
static int same_state_vu(const GsDraw *a, const GsDraw *b) {
    return !a->native && a->vu == b->vu && a->target == b->target && a->tex == b->tex && a->sampler == b->sampler &&
           a->pipeline == b->pipeline && iguais32(a->mode, b->mode, 4) && a->misc[0] == b->misc[0] && a->misc[1] == b->misc[1] &&
           a->misc[2] == b->misc[2] && a->misc[3] == b->misc[3] && a->blendc == b->blendc && iguais32(a->rect, b->rect, 4) &&
           iguais32(a->orig, b->orig, 4) && iguais32(a->scissor, b->scissor, 4);
}
#if defined(PORT_BIG_ENDIAN) || defined(BT3_TESTE_VU1)
static void vu_fecho_cortes_corpo(GsDraw *d, const Vu0Uniform *pu, uint32_t lo, uint32_t hi);
static void vu_fecho(GsDraw *d, const Vu0Uniform *pu, uint32_t lo, uint32_t hi) {
    GS_CORTES_ENTRA(COR_FECHO);
    vu_fecho_cortes_corpo(d, pu, lo, hi);
    GS_CORTES_SAI();
}
static void vu_fecho_cortes_corpo(GsDraw *d, const Vu0Uniform *pu, uint32_t lo, uint32_t hi) {
#else
static void vu_fecho(GsDraw *d, const Vu0Uniform *pu, uint32_t lo, uint32_t hi) {
#endif
    GsDraw *last;
    gsTargets[d->target].draws++;
    gsTargets[d->target].gen = gGsPageGen[gsTargets[d->target].fbp & 511];
    last = gsDrawCount ? &gsDraws[gsDrawCount - 1] : NULL;
#if defined(BT3_GPU_FALSO)
    EST_CONTA_FECHO(last, d, pu);
#endif
#if defined(PORT_BIG_ENDIAN) || defined(BT3_TESTE_VU1)
#ifdef PORT_X360
    if (last != NULL && same_state_vu(last, d) && VISTAS_JUNTA(last, d) && vu_uniforme_igual(&gsVuUni[last->uniform], pu)) {
#else
    if (last != NULL && same_state_vu(last, d) && vu_uniforme_igual(&gsVuUni[last->uniform], pu)) {
#endif
#else
#ifdef PORT_X360
    if (last != NULL && same_state_vu(last, d) && VISTAS_JUNTA(last, d) && iguais32(&gsVuUni[last->uniform], pu, sizeof(Vu0Uniform) / 4)) {
#else
    if (last != NULL && same_state_vu(last, d) && iguais32(&gsVuUni[last->uniform], pu, sizeof(Vu0Uniform) / 4)) {
#endif
#endif
#ifdef GS_ALFA
        gs_alfa_junta(sAlfa[sJogo], gsDrawCount - 1, gs_alfa_vu(pu, sAlfaVu, d->count), 1);
#endif
        vu_faixa(gsDrawCount - 1, lo, hi, 1);
        last->count += d->count;
#ifdef PORT_X360
        GS_VU_MARCA(GS_FAM_V_FECHO);
#endif
        return;
    }
#if defined(PORT_BIG_ENDIAN) || defined(BT3_TESTE_VU1)
    if (pu != &gsVuUni[gsVuUniCount]) {
        gsVuUni[gsVuUniCount] = *pu;
        if (pu == &sVu4Const.u) vu4_uniforme_gravou(&gsVuUni[gsVuUniCount], gGsFrame);
    }
#endif
    d->uniform = (int)gsVuUniCount++; /* (pu é a vaga gsVuUni[gsVuUniCount]) */
#ifdef GS_ALFA
    gs_alfa_junta(sAlfa[sJogo], gsDrawCount, gs_alfa_vu(pu, sAlfaVu, d->count), 0);
#endif
    vu_faixa(gsDrawCount, lo, hi, 0);
    gsDraws[gsDrawCount++] = *d;
#if defined(PORT_BIG_ENDIAN) || defined(BT3_GPU_FALSO)
#ifdef GS_LOTES
    GS_RELOGIO();
    gs_lotes_passo();
#else
    GS_RELOGIO();
#endif
#else
    GS_RELOGIO();
#endif
#ifdef PORT_X360
    GS_VU_MARCA(GS_FAM_V_FECHO);
#endif
}
#else
#define VU_U u
#endif

/* Vertex program 6 as a shader: one strip of the ground under a fighter, textured with the shadow page (see
   shaders/vu6.vert). Vertices: four quadwords each (position with an integer "no draw" flag in w, normal, colour
   as floats, a slot the original fills with s, t). A flagged vertex means: the triangle that ends here is not
   drawn (it only joins two real triangles of the strip). */
void GsGpu_DrawVu6(int ctx, const float *vertices, uint32_t count, const float *consts) {
    if (GS_NO_PICTURE) { /* a frame that is only being re-run, or one that is skipped: nothing is drawn */
        return;
    }
#ifdef BT3_GS_ESPERAS
    Vu0Uniform *pu; /* (seção 15 da nota da gravação) o bloco uniforme, montado na vaga seguinte do gsVuUni (vu_fecho) */
    GsDraw d;
#else
    Vu0Uniform u;
    GsDraw d, *last;
#endif
    float us, vs;
#ifdef BT3_GS_ESPERAS
    uint32_t i, flag, lo, hi; /* (sem o k: os índices saem três a três, seção 16 da nota da gravação) */
#else
    uint32_t i, k, flag;
#endif
#if defined(PORT_X360) && defined(BT3_GS_ESPERAS)
    const VvEntrada *ve; /* (BT3_VISTAS_UNICO) */
    VvEntrada *vvaga;
    const void *vsrc;
    uint64_t vsoma;
#endif

#ifdef PORT_X360
    GS_VU_MARCA(GS_FAM_V_PROG);
#endif
#if defined(PORT_X360) && defined(BT3_GS_ESPERAS)
    ve = count < 3 ? NULL : vistas_decide(vertices, count, VV_TIPO_VU6, &vsrc, &vvaga, &vsoma);
    if (ve != NULL && gsDrawCount != CAP_DRAWS && gsVuUniCount != CAP_VU_UNIFORMS) {
        /* (BT3_VISTAS_UNICO) os vértices e os índices já estão no quadro: só o desenho e o uniforme precisam caber */
    } else
#endif
    if (count < 3 || gsVuVertCount + count > CAP_VU_VERTS || gsVuIdxCount + (count - 2) * 3 > CAP_VU_IDX || gsDrawCount == CAP_DRAWS ||
        gsVuUniCount == CAP_VU_UNIFORMS) {
        VU_SEM_ESPACO(2, count);
        return;
    }
    if (!DRAW_STATE_VU(ctx, 3, &d, &us, &vs)) {
#ifdef PORT_X360
        GS_VU_MARCA(GS_FAM_V_ESTADO);
#endif
        return;
    }
    date_snapshot(&d);
#if defined(PORT_BIG_ENDIAN) || defined(BT3_TESTE_VU1)
#ifdef PORT_X360
    GS_VU_MARCA(GS_FAM_V_ESTADO);
#endif
#ifdef BT3_GS_ESPERAS
#if defined(PORT_BIG_ENDIAN) || defined(BT3_TESTE_VU1)
    GS_CORTES_ENTRA(COR_CONST);
#endif
    pu = &gsVuUni[gsVuUniCount];
#endif
#if defined(PORT_BIG_ENDIAN) || defined(BT3_TESTE_VU1)
    vu_limpa_constantes(&VU_U, 3);
#else
    memset(&VU_U, 0, sizeof(VU_U));
#endif
    memcpy(VU_U.boneA, &consts[0x0C * 4], 64);  /* world -> shadow camera */
    VU_U.pivotA[0] = consts[0x10 * 4];          /* texture scale */
    VU_U.pivotB[0] = us;
    VU_U.pivotB[1] = vs;
    memcpy(VU_U.screen, &consts[0], 64);
    VU_U.misc[0] = (float)(gGs.xyoffset[ctx] & 0xFFFF) / 16.0f;
    VU_U.misc[1] = (float)((gGs.xyoffset[ctx] >> 32) & 0xFFFF) / 16.0f;
    VU_U.misc[2] = ((gGs.zbuf[ctx] >> 24) & 15) == 0 ? 4294967295.0f : ((gGs.zbuf[ctx] >> 24) & 15) == 1 ? 16777215.0f : 65535.0f;
#if defined(PORT_BIG_ENDIAN) || defined(BT3_TESTE_VU1)
    GS_CORTES_SAI();
#endif
#ifdef PORT_X360
    GS_VU_MARCA(GS_FAM_V_CONST);
#endif
#else
    memset(&u, 0, sizeof(u));
    memcpy(u.boneA, &consts[0x0C * 4], 64);  /* world -> shadow camera */
    u.pivotA[0] = consts[0x10 * 4];          /* texture scale */
    u.pivotB[0] = us;
    u.pivotB[1] = vs;
    memcpy(u.screen, &consts[0], 64);
    u.misc[0] = (float)(gGs.xyoffset[ctx] & 0xFFFF) / 16.0f;
    u.misc[1] = (float)((gGs.xyoffset[ctx] >> 32) & 0xFFFF) / 16.0f;
    u.misc[2] = ((gGs.zbuf[ctx] >> 24) & 15) == 0 ? 4294967295.0f : ((gGs.zbuf[ctx] >> 24) & 15) == 1 ? 16777215.0f : 65535.0f;
    if (depth_frac()) { u.misc[2] = -u.misc[2]; }
#endif
    d.vu = 3;
#if defined(PORT_X360) && defined(BT3_GS_ESPERAS)
    if (ve != NULL) { /* (BT3_VISTAS_UNICO) os índices e a faixa do lote igual */
        d.first = ve->first;
        d.count = ve->icount;
        vu_fecho(&d, pu, ve->lo, ve->hi);
        return;
    }
#endif
    d.first = gsVuIdxCount;
#ifdef BT3_GS_ESPERAS
    /* (F5, etapa 8, gravação, seção 16 da nota) A posição e a base dos índices em locais, gravadas de volta uma vez: com o
       contador global (gsVuIdxCount) escrito por um uint32_t * do mesmo tipo, o cl o relia e regravava a cada índice. Os mesmos
       índices, na mesma ordem. */
    {
        uint32_t *const idx = gsVuIdx;
        const uint32_t base = gsVuVertCount;
        uint32_t n = gsVuIdxCount;
        for (i = 0; i + 2 < count; i++) { /* strip -> triangles, without the flagged ones */
            memcpy(&flag, &vertices[(i + 2) * 16 + 3], 4);
            if (flag & 0xFFFF) {
                continue;
            }
            idx[n] = base + i;
            idx[n + 1] = base + i + 1;
            idx[n + 2] = base + i + 2;
            n += 3;
        }
        gsVuIdxCount = n;
    }
#else
    for (i = 0; i + 2 < count; i++) { /* strip -> triangles, without the flagged ones */
        memcpy(&flag, &vertices[(i + 2) * 16 + 3], 4);
        if (flag & 0xFFFF) {
            continue;
        }
        for (k = 0; k < 3; k++) {
            gsVuIdx[gsVuIdxCount++] = gsVuVertCount + i + k;
        }
    }
#endif
    d.count = gsVuIdxCount - d.first;
#ifdef PORT_X360
    GS_VU_MARCA(GS_FAM_V_IDX);
#endif
    if (d.count == 0) {
        return;
    }
    for (i = 0; i < count; i++) {
        float *o = &gsVuVerts[gsVuVertCount++ * 12];
        memcpy(o, &vertices[i * 16], 16);          /* position */
        memcpy(o + 4, &vertices[i * 16 + 8], 16);  /* colour */
        memset(o + 8, 0, 16);
    }
#ifdef PORT_X360
    if (gGsVuMede) {
        int c_ = 0;
        GS_VU_MARCA(GS_FAM_V_COPIA + c_);
        gGsFamVezes[GS_FAM_V_COPIA + c_]++;
        gGsFamVuVet[c_] += count;
    }
#endif
#ifdef BT3_GS_ESPERAS
    vu_faixa_marcas(vertices, 16, count, gsVuVertCount - count, &lo, &hi); /* (d.count > 0: voltou acima sem triângulo) */
#ifdef PORT_X360
    vistas_grava(vertices, count, VV_TIPO_VU6, vsrc, vvaga, vsoma, gsVuVertCount - count, d.first, d.count, lo, hi);
#endif
    vu_fecho(&d, pu, lo, hi);
#else
    gsTargets[d.target].draws++;
    gsTargets[d.target].gen = gGsPageGen[gsTargets[d.target].fbp & 511];
    last = gsDrawCount ? &gsDraws[gsDrawCount - 1] : NULL;
    if (last != NULL && same_state(last, &d) && memcmp(&gsVuUni[last->uniform], &u, sizeof(u)) == 0) {
#ifdef BT3_GS_ESPERAS
        vu_faixa(gsDrawCount - 1, d.first, d.count, 1);
#endif
        last->count += d.count;
#ifdef PORT_X360
        GS_VU_MARCA(GS_FAM_V_FECHO);
#endif
        return;
    }
    d.uniform = (int)gsVuUniCount;
    gsVuUni[gsVuUniCount++] = u;
#ifdef BT3_GS_ESPERAS
    vu_faixa(gsDrawCount, d.first, d.count, 0);
#endif
    gsDraws[gsDrawCount++] = d;
#if defined(PORT_BIG_ENDIAN) || defined(BT3_GPU_FALSO)
#ifdef GS_LOTES
    GS_RELOGIO();
    gs_lotes_passo();
#else
    GS_RELOGIO();
#endif
#else
    GS_RELOGIO();
#endif
#ifdef PORT_X360
    GS_VU_MARCA(GS_FAM_V_FECHO);
#endif
#endif
}

/* Vertex program 4 as a shader: one strip of stage geometry (see shaders/vu4.vert). Vertices: position, colour
   (0..255 floats), texture coordinates, 48 bytes; the screen matrix is VU memory 0..3. */
void GsGpu_DrawVu4(int ctx, const float *vertices, uint32_t count, const float *consts) {
    if (GS_NO_PICTURE) { /* a frame that is only being re-run, or one that is skipped: nothing is drawn */
        return;
    }
#ifdef BT3_GS_ESPERAS
    Vu0Uniform *pu; /* (seção 15 da nota da gravação) o bloco uniforme, montado na vaga seguinte do gsVuUni (vu_fecho) */
    GsDraw d;
#else
    Vu0Uniform u;
    GsDraw d, *last;
#endif
    float us, vs;
#ifdef BT3_GS_ESPERAS
    uint32_t i, lo, hi; /* (sem o k: os índices saem três a três, seção 16 da nota da gravação) */
#else
    uint32_t i, k;
#endif
#if defined(PORT_X360) && defined(BT3_GS_ESPERAS)
    const VvEntrada *ve; /* (BT3_VISTAS_UNICO) */
    VvEntrada *vvaga;
    const void *vsrc;
    uint64_t vsoma;
    uint64_t cchave[V4_CHAVE_N]; /* (BT3_CENARIO_CONTINUA) */
    int cmotivo = -1, cconf = 0;
#endif

#ifdef PORT_X360
    GS_VU_MARCA(GS_FAM_V_PROG);
#endif
#if defined(PORT_X360) && defined(BT3_GS_ESPERAS)
    ve = count < 3 ? NULL : vistas_decide(vertices, count, VV_TIPO_48, &vsrc, &vvaga, &vsoma);
    if (ve != NULL && gsDrawCount != CAP_DRAWS && gsVuUniCount != CAP_VU_UNIFORMS) {
        /* (BT3_VISTAS_UNICO) os vértices e os índices já estão no quadro: só o desenho e o uniforme precisam caber */
    } else
#endif
    if (count < 3 || gsVuVertCount + count > CAP_VU_VERTS || gsVuIdxCount + (count - 2) * 3 > CAP_VU_IDX || gsDrawCount == CAP_DRAWS ||
        gsVuUniCount == CAP_VU_UNIFORMS) {
        VU_SEM_ESPACO(1, count);
        return;
    }
#if defined(PORT_X360) && defined(BT3_GS_ESPERAS)
    if (sContLiga) { /* (BT3_CENARIO_CONTINUA, vu4_continua.h) o lote que continua o anterior */
        uint64_t ct = gGsFam ? GS_FAM_TIQUE() : 0;
        cont_chave(ctx, cchave);
        if (ve != NULL) {
            cmotivo = V4_VISTAS; /* (os índices de um lote anterior: o caminho normal) */
        } else {
            const GsDraw *ul = gsDrawCount ? &gsDraws[gsDrawCount - 1] : NULL;
            cmotivo = v4_decide(&sCont, gGsFrame, gsDrawCount, ul != NULL ? ul->first + ul->count : 0, gsVuIdxCount, gsVuVerts,
                                gsVuIdx, cchave, (const uint32_t *)consts);
            if (cmotivo == V4_CONTINUA && !est_vale(ctx, 2)) {
                cmotivo = V4_MEMORIA;
            }
        }
        v4_conta(&sCont, cmotivo);
        if (gGsFam) {
            sCont.tiques += GS_FAM_TIQUE() - ct;
        }
        GS_VU_MARCA(GS_FAM_V_ESTADO);
        if (cmotivo == V4_CONTINUA && sContConfere) {
            cconf = 1; /* (o caminho normal roda e confere a junção abaixo) */
        } else if (cmotivo == V4_CONTINUA) {
            GsDraw *ul = &gsDraws[gsDrawCount - 1];
            uint32_t *const idx = gsVuIdx;
            const uint32_t base = gsVuVertCount;
            uint32_t n = gsVuIdxCount, first = n;
            for (i = 0; i + 2 < count; i++) { /* strip -> triangles, como abaixo */
                idx[n] = base + i;
                idx[n + 1] = base + i + 1;
                idx[n + 2] = base + i + 2;
                n += 3;
            }
            gsVuIdxCount = n;
            GS_VU_MARCA(GS_FAM_V_IDX);
            memcpy(&gsVuVerts[base * 12], vertices, count * 48);
            gsVuVertCount += count;
            GS_VU_MARCA(GS_FAM_V_COPIA);
            lo = base;
            hi = gsVuVertCount - 1;
            vistas_grava(vertices, count, VV_TIPO_48, vsrc, vvaga, vsoma, lo, first, n - first, lo, hi);
            /* (o que o vu_fecho faz ao juntar: o alvo, o alfa, a faixa e a contagem do último desenho) */
            gsTargets[ul->target].draws++;
            gsTargets[ul->target].gen = gGsPageGen[gsTargets[ul->target].fbp & 511];
#ifdef GS_ALFA
            gs_alfa_junta(sAlfa[sJogo], gsDrawCount - 1, gs_alfa_vu(&gsVuUni[ul->uniform], sAlfaVu, n - first), 1);
#endif
            vu_faixa(gsDrawCount - 1, lo, hi, 1);
            ul->count += n - first;
            v4_estende(&sCont, gsVuIdxCount);
            GS_VU_MARCA(GS_FAM_V_FECHO);
            return;
        } else {
            v4_esquece(&sCont);
        }
    }
#endif
    if (!DRAW_STATE_VU(ctx, 2, &d, &us, &vs)) {
#ifdef PORT_X360
        GS_VU_MARCA(GS_FAM_V_ESTADO);
#endif
        return;
    }
    date_snapshot(&d);
#if defined(PORT_BIG_ENDIAN) || defined(BT3_TESTE_VU1)
#ifdef PORT_X360
    GS_VU_MARCA(GS_FAM_V_ESTADO);
#endif
#ifdef BT3_GS_ESPERAS
#if defined(PORT_BIG_ENDIAN) || defined(BT3_TESTE_VU1)
    GS_CORTES_ENTRA(COR_CONST);
#endif
    pu = &gsVuUni[gsVuUniCount];
#endif
#if defined(PORT_BIG_ENDIAN) || defined(BT3_TESTE_VU1)
    if (vu_const_modo() == 2) {
        int acerto;
        pu = vu4_uniforme(consts, gGs.xyoffset[ctx], gGs.zbuf[ctx], &acerto);
#ifdef BT3_GPU_FALSO
        vu4_const_confere(pu, consts, gGs.xyoffset[ctx], gGs.zbuf[ctx], acerto);
#endif
    } else {
        vu_limpa_constantes(&VU_U, 2);
        memcpy(VU_U.screen, &consts[0], 64);
        VU_U.misc[0] = (float)(gGs.xyoffset[ctx] & 0xFFFF) / 16.0f;
        VU_U.misc[1] = (float)((gGs.xyoffset[ctx] >> 32) & 0xFFFF) / 16.0f;
        VU_U.misc[2] = ((gGs.zbuf[ctx] >> 24) & 15) == 0 ? 4294967295.0f : ((gGs.zbuf[ctx] >> 24) & 15) == 1 ? 16777215.0f : 65535.0f;
    }
#else
    memset(&VU_U, 0, sizeof(VU_U));
    memcpy(VU_U.screen, &consts[0], 64);
    VU_U.misc[0] = (float)(gGs.xyoffset[ctx] & 0xFFFF) / 16.0f;
    VU_U.misc[1] = (float)((gGs.xyoffset[ctx] >> 32) & 0xFFFF) / 16.0f;
    VU_U.misc[2] = ((gGs.zbuf[ctx] >> 24) & 15) == 0 ? 4294967295.0f : ((gGs.zbuf[ctx] >> 24) & 15) == 1 ? 16777215.0f : 65535.0f;
#endif
#if defined(PORT_BIG_ENDIAN) || defined(BT3_TESTE_VU1)
    GS_CORTES_SAI();
#endif
#ifdef PORT_X360
    GS_VU_MARCA(GS_FAM_V_CONST);
#endif
#else
    memset(&u, 0, sizeof(u));
    memcpy(u.screen, &consts[0], 64);
    u.misc[0] = (float)(gGs.xyoffset[ctx] & 0xFFFF) / 16.0f;
    u.misc[1] = (float)((gGs.xyoffset[ctx] >> 32) & 0xFFFF) / 16.0f;
    u.misc[2] = ((gGs.zbuf[ctx] >> 24) & 15) == 0 ? 4294967295.0f : ((gGs.zbuf[ctx] >> 24) & 15) == 1 ? 16777215.0f : 65535.0f;
    if (depth_frac()) { u.misc[2] = -u.misc[2]; }
#endif
    d.vu = 2;
#if defined(PORT_X360) && defined(BT3_GS_ESPERAS)
    if (cconf) { /* (BT3_CENARIO_CONFERE) o lote que continuaria: o caminho normal também juntaria ao último desenho? */
        const GsDraw *ul = gsDrawCount ? &gsDraws[gsDrawCount - 1] : NULL;
        sCont.conferidos++;
        if (ul == NULL || (uint32_t)gsDrawCount != sCont.desenho + 1u || !same_state_vu(ul, &d) ||
            !vv_contiguo(ul->first, ul->count, gsVuIdxCount) || !iguais32(&gsVuUni[ul->uniform], pu, sizeof(Vu0Uniform) / 4)) {
            sCont.divergencias++;
        }
        v4_esquece(&sCont);
    }
    if (ve != NULL) { /* (BT3_VISTAS_UNICO) os índices e a faixa do lote igual */
        d.first = ve->first;
        d.count = ve->icount;
        vu_fecho(&d, pu, ve->lo, ve->hi);
        return;
    }
#endif
    d.first = gsVuIdxCount;
#ifdef BT3_GS_ESPERAS
    /* (F5, etapa 8, gravação, seção 16 da nota) A posição e a base dos índices em locais, gravadas de volta uma vez: com o
       contador global (gsVuIdxCount) escrito por um uint32_t * do mesmo tipo, o cl o relia e regravava a cada índice. Os mesmos
       índices, na mesma ordem. */
    {
        uint32_t *const idx = gsVuIdx;
        const uint32_t base = gsVuVertCount;
        uint32_t n = gsVuIdxCount;
        for (i = 0; i + 2 < count; i++) { /* strip -> triangles */
            idx[n] = base + i;
            idx[n + 1] = base + i + 1;
            idx[n + 2] = base + i + 2;
            n += 3;
        }
        gsVuIdxCount = n;
    }
#else
    for (i = 0; i + 2 < count; i++) { /* strip -> triangles */
        for (k = 0; k < 3; k++) {
            gsVuIdx[gsVuIdxCount++] = gsVuVertCount + i + k;
        }
    }
#endif
    d.count = gsVuIdxCount - d.first;
#ifdef PORT_X360
    GS_VU_MARCA(GS_FAM_V_IDX);
#endif
    memcpy(&gsVuVerts[gsVuVertCount * 12], vertices, count * 48);
    gsVuVertCount += count;
#ifdef PORT_X360
    if (gGsVuMede) {
        int c_ = 0;
        GS_VU_MARCA(GS_FAM_V_COPIA + c_);
        gGsFamVezes[GS_FAM_V_COPIA + c_]++;
        gGsFamVuVet[c_] += count;
    }
#endif
#ifdef BT3_GS_ESPERAS
    lo = gsVuVertCount - count; /* (todos os triângulos da tira: do primeiro vértice ao último) */
    hi = gsVuVertCount - 1;
#ifdef PORT_X360
    vistas_grava(vertices, count, VV_TIPO_48, vsrc, vvaga, vsoma, lo, d.first, d.count, lo, hi);
#endif
    vu_fecho(&d, pu, lo, hi);
#ifdef PORT_X360
    if (sContLiga) { /* (BT3_CENARIO_CONTINUA) o desenho que este lote deixou por último, para o lote seguinte continuar */
        const GsDraw *ul = &gsDraws[gsDrawCount - 1];
        if (ul->vu == 2 && !ul->native && ul->first + ul->count == gsVuIdxCount && sEst[ctx & 1].valido) {
            v4_grava(&sCont, gGsFrame, gsDrawCount - 1, gsVuIdxCount, gsVuVerts, gsVuIdx, cchave, (const uint32_t *)consts);
        } else {
            v4_esquece(&sCont);
        }
    }
#endif
#else
    gsTargets[d.target].draws++;
    gsTargets[d.target].gen = gGsPageGen[gsTargets[d.target].fbp & 511];
    last = gsDrawCount ? &gsDraws[gsDrawCount - 1] : NULL;
    if (last != NULL && same_state(last, &d) && memcmp(&gsVuUni[last->uniform], &u, sizeof(u)) == 0) {
#ifdef BT3_GS_ESPERAS
        vu_faixa(gsDrawCount - 1, d.first, d.count, 1);
#endif
        last->count += d.count;
#ifdef PORT_X360
        GS_VU_MARCA(GS_FAM_V_FECHO);
#endif
        return;
    }
    d.uniform = (int)gsVuUniCount;
    gsVuUni[gsVuUniCount++] = u;
#ifdef BT3_GS_ESPERAS
    vu_faixa(gsDrawCount, d.first, d.count, 0);
#endif
    gsDraws[gsDrawCount++] = d;
#if defined(PORT_BIG_ENDIAN) || defined(BT3_GPU_FALSO)
#ifdef GS_LOTES
    GS_RELOGIO();
    gs_lotes_passo();
#else
    GS_RELOGIO();
#endif
#else
    GS_RELOGIO();
#endif
#ifdef PORT_X360
    GS_VU_MARCA(GS_FAM_V_FECHO);
#endif
#endif
}

#if defined(PORT_X360) && defined(BT3_GS_ESPERAS)
/* (port/x360, pendência 28, BT3_TOON_UNICO=1) A marca de geometria igual para o desenho único das duas camadas do programa 0
   (toon_par no port/x360/src/gs/gs_d3d.cpp): o hle_program0 chama a camada 0 e logo depois a 1 com os mesmos vértices e a
   mesma contagem, e o backend não tem como conferir isso (com o BT3_VU1_DIRETO os vértices ficam em memória de escrita
   combinada). A última chamada (sempre registrada na entrada, até a que não desenha) e o desenho que ela abriu; um desenho
   da camada 1 aberto quando a chamada anterior foi a camada 0 com os mesmos vértices e contagem e o desenho dela ainda é o
   último leva src 1 (que nos desenhos da VU1 ninguém lê nem compara). Sem a chave nada muda. */
static struct {
    const float *v;
    uint32_t n, desenho;
    int layer, ligado;
} sToonAnt = {NULL, 0, 0xFFFFFFFFu, -1, -1};
static uint32_t toon_entrada(int layer, const float *v, uint32_t n) {
    uint32_t a = 0xFFFFFFFFu;
    if (sToonAnt.ligado < 0) {
        const char *e = getenv("BT3_TOON_UNICO");
        sToonAnt.ligado = e == NULL || atoi(e) != 0; /* (13/11/2026) ligada por padrão; BT3_TOON_UNICO=0 desliga */
    }
    if (!sToonAnt.ligado) {
        return a;
    }
    if (layer == 1 && sToonAnt.layer == 0 && sToonAnt.v == v && sToonAnt.n == n) {
        a = sToonAnt.desenho;
    }
    sToonAnt.v = v;
    sToonAnt.n = n;
    sToonAnt.layer = layer;
    sToonAnt.desenho = 0xFFFFFFFFu;
    return a;
}
#endif

/* Vertex program 0 as a shader: one strip of the fighters' models (see shaders/vu0.vert and gs_vu1.c). The strip
   becomes a triangle list of the program's own 48-byte vertices; the constants go into a uniform block. */
void GsGpu_DrawVu0(int layer, int ctx, const float *vertices, uint32_t count, const float *consts) {
#if defined(PORT_X360) && defined(BT3_GS_ESPERAS)
    uint32_t toonA = toon_entrada(layer, vertices, count), toonAntes;
    const VvEntrada *ve; /* (BT3_VISTAS_UNICO) */
    VvEntrada *vvaga;
    const void *vsrc;
    uint64_t vsoma;
#endif
    if (GS_NO_PICTURE) { /* a frame that is only being re-run, or one that is skipped: nothing is drawn */
        return;
    }
#ifdef BT3_GS_ESPERAS
    Vu0Uniform *pu; /* (seção 15 da nota da gravação) o bloco uniforme, montado na vaga seguinte do gsVuUni (vu_fecho) */
    GsDraw d;
#else
    Vu0Uniform u;
    GsDraw d, *last;
#endif
    float us, vs;
#ifdef BT3_GS_ESPERAS
    uint32_t i, lo, hi; /* (sem o k: os índices saem três a três, seção 16 da nota da gravação) */
#else
    uint32_t i, k;
#endif

#ifdef PORT_X360
    GS_VU_MARCA(GS_FAM_V_PROG);
#endif
#if defined(PORT_X360) && defined(BT3_GS_ESPERAS)
    ve = count < 3 ? NULL : vistas_decide(vertices, count, layer == 4 ? VV_TIPO_48M : VV_TIPO_48, &vsrc, &vvaga, &vsoma);
    if (ve != NULL && gsDrawCount != CAP_DRAWS && gsVuUniCount != CAP_VU_UNIFORMS) {
        /* (BT3_VISTAS_UNICO) os vértices e os índices já estão no quadro: só o desenho e o uniforme precisam caber */
    } else
#endif
    if (count < 3 || gsVuVertCount + count > CAP_VU_VERTS || gsVuIdxCount + (count - 2) * 3 > CAP_VU_IDX || gsDrawCount == CAP_DRAWS ||
        gsVuUniCount == CAP_VU_UNIFORMS) {
        VU_SEM_ESPACO(0, count);
        if(getenv("BT3_TAG_RENDER_TRACE") && gGsFrame%150==0) {
            static unsigned reported;
            if(reported!=gGsFrame) { reported=gGsFrame;
                fprintf(stderr,"tagrender geometry limit frame=%u verts=%u idx=%u uniforms=%u draws=%u\n",gGsFrame,gsVuVertCount,gsVuIdxCount,gsVuUniCount,gsDrawCount);
            }
        }
        return;
    }
    if (!DRAW_STATE_VU(ctx, 1, &d, &us, &vs)) {
#ifdef PORT_X360
        GS_VU_MARCA(GS_FAM_V_ESTADO);
#endif
        return;
    }
    if (layer == 2 && d.misc[1] == 1.0f && d.misc[2] != 0.0f) {
        /* TEST.DATE rejects pixels marked by FBA. Stencil also rejects overlap within this
           draw run, which a single snapshot of the alpha buffer cannot see. */
        d.pipeline = pipeline_get(ctx, 0, 1, 1);
    }
    date_snapshot(&d);
#if defined(PORT_BIG_ENDIAN) || defined(BT3_TESTE_VU1)
#ifdef PORT_X360
    GS_VU_MARCA(GS_FAM_V_ESTADO);
#endif
#ifdef BT3_GS_ESPERAS
#if defined(PORT_BIG_ENDIAN) || defined(BT3_TESTE_VU1)
    GS_CORTES_ENTRA(COR_CONST);
#endif
    pu = &gsVuUni[gsVuUniCount];
#endif
    memcpy(VU_U.boneA, &consts[0], 64);
    memcpy(VU_U.boneB, &consts[16], 64);
    memcpy(VU_U.pivotA, &consts[32], 16);
    memcpy(VU_U.pivotB, &consts[36], 16);
    memcpy(VU_U.screen, &consts[56], 64);
    VU_U.light[0] = consts[40]; VU_U.light[1] = consts[44]; VU_U.light[2] = consts[48]; VU_U.light[3] = consts[52];
    memcpy(VU_U.color0, &consts[88], 16);
    memcpy(VU_U.color1, &consts[92], 16);
    VU_U.misc[0] = (float)(gGs.xyoffset[ctx] & 0xFFFF) / 16.0f;
    VU_U.misc[1] = (float)((gGs.xyoffset[ctx] >> 32) & 0xFFFF) / 16.0f;
    VU_U.misc[2] = ((gGs.zbuf[ctx] >> 24) & 15) == 0 ? 4294967295.0f : ((gGs.zbuf[ctx] >> 24) & 15) == 1 ? 16777215.0f : 65535.0f;
    VU_U.misc[3] = (float)layer;
    VU_U.light2[0] = consts[41]; VU_U.light2[1] = consts[45]; VU_U.light2[2] = consts[49]; VU_U.light2[3] = consts[53];
#if defined(PORT_BIG_ENDIAN) || defined(BT3_TESTE_VU1)
    GS_CORTES_SAI();
#endif
#ifdef PORT_X360
    GS_VU_MARCA(GS_FAM_V_CONST);
#endif
#ifdef GS_ALFA
    sAlfaVu = 0;
#endif
#else
    memcpy(u.boneA, &consts[0], 64);
    memcpy(u.boneB, &consts[16], 64);
    memcpy(u.pivotA, &consts[32], 16);
    memcpy(u.pivotB, &consts[36], 16);
    memcpy(u.screen, &consts[56], 64);
    u.light[0] = consts[40]; u.light[1] = consts[44]; u.light[2] = consts[48]; u.light[3] = consts[52];
    memcpy(u.color0, &consts[88], 16);
    memcpy(u.color1, &consts[92], 16);
    u.misc[0] = (float)(gGs.xyoffset[ctx] & 0xFFFF) / 16.0f;
    u.misc[1] = (float)((gGs.xyoffset[ctx] >> 32) & 0xFFFF) / 16.0f;
    u.misc[2] = ((gGs.zbuf[ctx] >> 24) & 15) == 0 ? 4294967295.0f : ((gGs.zbuf[ctx] >> 24) & 15) == 1 ? 16777215.0f : 65535.0f;
    if (depth_frac()) { u.misc[2] = -u.misc[2]; }
    u.misc[3] = (float)layer;
    u.light2[0] = consts[41]; u.light2[1] = consts[45]; u.light2[2] = consts[49]; u.light2[3] = consts[53];
#endif
    d.vu = 1;
#if defined(PORT_X360) && defined(BT3_GS_ESPERAS)
    if (ve != NULL) { /* (BT3_VISTAS_UNICO) os índices e a faixa do lote igual; o resto (a marca do toon, o fecho) é o mesmo */
        d.first = ve->first;
        d.count = ve->icount;
        lo = ve->lo;
        hi = ve->hi;
#ifdef GS_ALFA
        if (layer == 3) { /* (o alfa da camada 3 vem dos vértices, como no laço dos índices abaixo) */
            for (i = 0; i + 2 < count && !sAlfaVu; i++) {
                sAlfaVu = gs_alfa_triangulo(vertices, i);
            }
        }
#endif
        goto vistas_fecho;
    }
#endif
    d.first = gsVuIdxCount;
#ifdef BT3_GS_ESPERAS
    /* (F5, etapa 8, gravação, seção 16 da nota) A posição e a base dos índices em locais, gravadas de volta uma vez: com o
       contador global (gsVuIdxCount) escrito por um uint32_t * do mesmo tipo, o cl o relia e regravava a cada índice. Os mesmos
       índices, na mesma ordem. */
    {
        uint32_t *const idx = gsVuIdx;
        const uint32_t base = gsVuVertCount;
        uint32_t n = gsVuIdxCount;
        for (i = 0; i + 2 < count; i++) { /* strip -> triangles */
            if (layer == 4) { /* debris: a flagged vertex does not complete a triangle */
                uint32_t flag;
                memcpy(&flag, &vertices[(i + 2) * 12 + 3], 4);
                if (flag & 0xFFFF) {
                    continue;
                }
            }
#ifdef GS_ALFA
            if (layer == 3 && !sAlfaVu) {
                sAlfaVu = gs_alfa_triangulo(vertices, i);
            }
#endif
            idx[n] = base + i;
            idx[n + 1] = base + i + 1;
            idx[n + 2] = base + i + 2;
            n += 3;
        }
        gsVuIdxCount = n;
    }
#else
    for (i = 0; i + 2 < count; i++) { /* strip -> triangles */
        if (layer == 4) { /* debris: a flagged vertex does not complete a triangle */
            uint32_t flag;
            memcpy(&flag, &vertices[(i + 2) * 12 + 3], 4);
            if (flag & 0xFFFF) {
                continue;
            }
        }
        for (k = 0; k < 3; k++) {
            gsVuIdx[gsVuIdxCount++] = gsVuVertCount + i + k;
        }
    }
#endif
    d.count = gsVuIdxCount - d.first;
#ifdef PORT_X360
    GS_VU_MARCA(GS_FAM_V_IDX);
#endif
    memcpy(&gsVuVerts[gsVuVertCount * 12], vertices, count * 48);
    gsVuVertCount += count;
#ifdef PORT_X360
    if (gGsVuMede) {
        int c_ = layer == 1 || layer == 5;
        GS_VU_MARCA(GS_FAM_V_COPIA + c_);
        gGsFamVezes[GS_FAM_V_COPIA + c_]++;
        gGsFamVuVet[c_] += count;
    }
#endif
#ifdef BT3_GS_ESPERAS
    if (d.count == 0) { /* (os destroços todos marcados: a faixa vazia) */
        lo = 0xFFFFFFFFu;
        hi = 0;
    } else if (layer == 4) {
        vu_faixa_marcas(vertices, 12, count, gsVuVertCount - count, &lo, &hi);
    } else {
        lo = gsVuVertCount - count;
        hi = gsVuVertCount - 1;
    }
#ifdef PORT_X360
    vistas_grava(vertices, count, layer == 4 ? VV_TIPO_48M : VV_TIPO_48, vsrc, vvaga, vsoma, gsVuVertCount - count, d.first,
                 d.count, lo, hi);
vistas_fecho: /* (BT3_VISTAS_UNICO: o lote reaproveitado vem direto para cá) */
    toonAntes = gsDrawCount;
    if (toonA != 0xFFFFFFFFu && toonA + 1 == gsDrawCount) {
        d.src = 1; /* (BT3_TOON_UNICO) os mesmos vértices e a mesma contagem do desenho anterior */
    }
#endif
    vu_fecho(&d, pu, lo, hi);
#ifdef PORT_X360
    if (gsDrawCount == toonAntes + 1) {
        sToonAnt.desenho = toonAntes; /* (abriu um desenho; só é lido com a chave) */
    }
#endif
#else
    gsTargets[d.target].draws++;
    gsTargets[d.target].gen = gGsPageGen[gsTargets[d.target].fbp & 511];
    last = gsDrawCount ? &gsDraws[gsDrawCount - 1] : NULL;
    if (last != NULL && same_state(last, &d) && memcmp(&gsVuUni[last->uniform], &u, sizeof(u)) == 0) {
#ifdef BT3_GS_ESPERAS
        vu_faixa(gsDrawCount - 1, d.first, d.count, 1);
#endif
        last->count += d.count;
#ifdef PORT_X360
        GS_VU_MARCA(GS_FAM_V_FECHO);
#endif
        return;
    }
    d.uniform = (int)gsVuUniCount;
    gsVuUni[gsVuUniCount++] = u;
#ifdef BT3_GS_ESPERAS
    vu_faixa(gsDrawCount, d.first, d.count, 0);
#endif
    gsDraws[gsDrawCount++] = d;
#if defined(PORT_BIG_ENDIAN) || defined(BT3_GPU_FALSO)
#ifdef GS_LOTES
    GS_RELOGIO();
    gs_lotes_passo();
#else
    GS_RELOGIO();
#endif
#else
    GS_RELOGIO();
#endif
#ifdef PORT_X360
    GS_VU_MARCA(GS_FAM_V_FECHO);
#endif
#endif
}

/* The game uploaded pixels straight into a display buffer (a movie frame). Remembers the place in the frame's
   draw order; the pixels are taken from GS memory at the end of the frame (frame_end). */
/* The frame the game reads back for its cross-fade, kept on the card at the resolution it was drawn in: a target of
   its own (an address no frame buffer of the game has), which the cross-fade's draws then take as their texture
   (draw_state). Read back and uploaded again as the game does it, the old shot came out at the PS2's 512 x 448,
   blocky over the new one (seen by the user as pixelated outlines in an intro). 0 = not kept (the game's own
   way is used). */
#define SNAP_FBP 0x1FF
int GsGpu_Snapshot(uint32_t fbp) {
    int src = GsDraw_TargetGet(fbp, 0), dst;
    if (src < 0 || !gsTargets[src].cleared) {
        src = gGsMainFbp >= 0 ? GsDraw_TargetGet((uint32_t)gGsMainFbp, 0) : -1;
    }
    if (sBackend == NULL || sBackend->targetCopy == NULL || src < 0 || !gsTargets[src].cleared) {
        return 0;
    }
    dst = GsDraw_TargetGet(SNAP_FBP, 1);
    if (dst < 0 || dst == src) {
        return 0;
    }
    sBackend->targetCopy(src, dst);
    gsTargets[dst].cleared = 1;
    gsTargets[dst].stale = 0;
    gsTargets[dst].gen = gGsPageGen[SNAP_FBP & 511];
    return 1;
}

/* The picture of the frame buffer at `fbp` as the GS has it, 512 x 448 RGBA (the game reads the shown frame back
   for its cross-fade: Gs_StoreImage in gs_core.c). The buffer asked for, or else the frame's own. */
int GsGpu_ReadFrame(uint32_t fbp, uint8_t *rgba) {
    int t = GsDraw_TargetGet(fbp, 0);
    if (t < 0 || !gsTargets[t].cleared) {
        t = gGsMainFbp >= 0 ? GsDraw_TargetGet((uint32_t)gGsMainFbp, 0) : -1;
    }
    if (sBackend == NULL || sBackend->targetRead == NULL || t < 0 || !gsTargets[t].cleared) {
        return 0;
    }
    return sBackend->targetRead(t, rgba);
}

void GsGpu_FbUpload(int second) {
    if (GS_NO_PICTURE) { /* a frame that is only being re-run, or one that is skipped: nothing is drawn */
        return;
    }
    GsDraw d;

    if (gsDrawCount == CAP_DRAWS) {
        return;
    }
    memset(&d, 0, sizeof(d));
    d.native = 100 + (second != 0);
#ifdef PORT_X360
    d.first = gFilme360Imagem; /* (F6, etapa 6) the movie picture drawn from its texture (0: none, counted) */
#endif
    d.target = GsDraw_TargetGet(second ? 0x70 : 0, 1);
    if (d.target >= 0) {
        gsDraws[gsDrawCount++] = d;
    #if defined(PORT_BIG_ENDIAN) || defined(BT3_GPU_FALSO)
#ifdef GS_LOTES
    GS_RELOGIO();
    gs_lotes_passo();
#else
    GS_RELOGIO();
#endif
#else
    GS_RELOGIO();
#endif
    }
}

void GsGpu_Native(int effect) {
#ifdef GS_GIF_VERT
    sSegNativos++; /* (BT3_GIF_VERTICES: a testemunha do desenho seguido) */
#endif
    if (GS_NO_PICTURE) { /* a frame that is only being re-run, or one that is skipped: nothing is drawn */
        return;
    }
    uint64_t sc = gGs.scissor[0];
    GsDraw d;

    if(effect==0x54 || (effect>=0x80 && effect<=0xBF)) { tagHudViewport=effect; return; }
    if(effect==0x5F) { tagHudViewport=0; return; }
#if defined(PORT_X360) && defined(BT3_GS_ESPERAS)
    if (effect == VV_MARCA_DIVIDIDO) { /* (BT3_VISTAS_UNICO) o quadro dividido: o reaproveitamento no resto dele */
        if (sVistasLiga && vv_dividido(&sVistas)) {
            GsVu1_OrigemAtiva(1);
        }
        return;
    }
#endif
#ifdef PORT_X360
    if (effect >= 0x400 && effect < 0x440) {
        /* (BT3_VISTAS_TURNO, port/x360/include/vistas_turno.h) the picture of one view: 0x20 put back from the kept
           copy (native 7), else kept (native 6), in the frame's own buffer; the view's rectangle travels in the low five
           bits (TagView_HudMarker's code), src keeps the code for the back end */
        int r[4];
        if (gsDrawCount == CAP_DRAWS) {
            return;
        }
        memset(&d, 0, sizeof(d));
        d.native = (effect & 0x20) ? 7 : 6;
        d.src = effect & 0x1F;
        d.target = GsDraw_TargetGet((uint32_t)(gGs.frame[0] & 0x1FF), 0);
        if (d.target < 0) {
            return;
        }
        TagView_HudRect(0x80 | (effect & 0x1F), r);
        d.scissor[0] = r[0] * SCALE;
        d.scissor[1] = r[1] * SCALE;
        d.scissor[2] = r[2] * SCALE;
        d.scissor[3] = r[3] * SCALE;
        gsDraws[gsDrawCount++] = d;
#ifdef GS_LOTES
        GS_RELOGIO();
        gs_lotes_passo();
#else
        GS_RELOGIO();
#endif
        return;
    }
#endif

    /* 1 = outline. 2 (the see-through tint) is drawn by the generic table pass now (depth_clut), from the game's
       own table. */
    if (effect >= 0x15 && effect <= 0x18) {
        /* 5/6: extended life bar; 7: loading page; 8: an announcement and all its effect layers. */
        gsAnchor = effect - 0x10;
        return;
    }
    if (effect >= 0x10 && effect <= 0x14) {
        gsAnchor = effect == 0x13 ? 0 : effect == 0x14 ? 4 : effect - 0x0F; /* 1 left, 2 right, 3 centre, 4 by position */
        return;
    }
#ifdef PORT_BIG_ENDIAN /* tratamento do desfoque */
    if (effect == 0x20 || effect == 0x21 || effect == 0x22 || effect == 0x23) {
        sDesfoque.cadeia = effect == 0x20 ? 1 : effect == 0x22 ? 2 : 0;
        return;
    }
#endif
    if (effect != 1 || gsDrawCount == CAP_DRAWS || (gsFxOff & 1)) {
        return;
    }
    gsNative++;
    memset(&d, 0, sizeof(d));
    d.native = effect;
    d.target = GsDraw_TargetGet((uint32_t)(gGs.frame[0] & 0x1FF), 0);
    if (d.target < 0) {
        return;
    }
    d.scissor[0] = (int)(sc & 0x7FF) * SCALE;
    d.scissor[1] = (int)((sc >> 32) & 0x7FF) * SCALE;
    d.scissor[2] = ((int)((sc >> 16) & 0x7FF) + 1) * SCALE - d.scissor[0];
    d.scissor[3] = ((int)((sc >> 48) & 0x7FF) + 1) * SCALE - d.scissor[1];
    gsDraws[gsDrawCount++] = d;
#if defined(PORT_BIG_ENDIAN) || defined(BT3_GPU_FALSO)
#ifdef GS_LOTES
    GS_RELOGIO();
    gs_lotes_passo();
#else
    GS_RELOGIO();
#endif
#else
    GS_RELOGIO();
#endif
}

/* A new resolution multiplier: every render target is dropped and made again at the new size when the game next
   draws to it. Buffers that carry something over from the previous frame start empty for one frame. */
static void scale_apply(void) {
    if (gsPendingScale == 0 || gsPendingScale == gsScale) {
        gsPendingScale = 0;
        return;
    }
    gsScale = gsPendingScale; /* the back end's attachments and copies are rebuilt to this size */
    gsPendingScale = 0;
    sBackend->scaleChanged();
    gsTargetCount = 0;
#ifdef BT3_GS_ESPERAS
    sAlvosMuda++;
#endif
    fprintf(stderr, "bt3: internal resolution %dx (%d x %d)\n", gsScale, 512 * gsScale, 448 * gsScale);
}

/* The list of menu labels is made in a thread at start when it is not there (menu_labels.c, menu_text.c). What it
   made is taken into use here, between two frames: the settings window and the texture cache see the fonts for the
   menus appear at no other moment. Not under an online session: it waits until that is over. */
static void menu_labels_apply(void) {
    extern int Port_NetSession(void); /* net.c */
    if (!Port_NetSession()) {
        MenuText_Poll();
    }
}

/* ------------------------------------------------------------------------------------------- the one window */
/* Created (with SDL's video subsystem) before the device / the GL context: everything the user can choose
   about it (BT3_WINDOW, BT3_DISPLAY, BT3_FULLSCREEN, the saved settings, the aspect ratio) is decided here,
   so both back ends show the same window. `opengl` requests a window a GL context can be made current on. */
SDL_Window *GsDraw_WindowCreate(int opengl) {
    extern int Port_AspectMilli(void);
    float want = (float)Port_AspectMilli() / 1000.0f;
    int h = 896, w = (int)((float)h * want + 0.5f), count = 0, pick = 0;
    SDL_DisplayID *displays;
    SDL_PropertiesID props;

    if (!SDL_Init(SDL_INIT_VIDEO)) {
        fprintf(stderr, "bt3: SDL_Init: %s\n", SDL_GetError());
        return NULL;
    }
    displays = SDL_GetDisplays(&count);
    props = SDL_CreateProperties();
    /* The window has the picture's shape: 896 lines high, 4:3 or 16:9 wide (1195 x 896 or 1593 x 896), and
       keeps that shape when it is resized. BT3_WINDOW=WxH gives another start size. */
    if (getenv("BT3_WINDOW") != NULL) {
        sscanf(getenv("BT3_WINDOW"), "%dx%d", &w, &h);
    }
    /* BT3_DISPLAY=n: the n-th display (1 = first) for the window or the full screen; without it the desktop
       places the window. Some desktops (Wayland) ignore a window's position but honour the display of a
       full-screen window. BT3_FULLSCREEN=1 starts in borderless full screen; F11 switches. */
    for (pick = 0; pick < count; pick++) {
        SDL_Rect r;
        SDL_GetDisplayBounds(displays[pick], &r);
        fprintf(stderr, "bt3: display %d: %s, %d x %d\n", pick + 1, SDL_GetDisplayName(displays[pick]), r.w, r.h);
    }
    sDisplaySetting = Port_Setting("display", 0);
    pick = getenv("BT3_DISPLAY") != NULL ? atoi(getenv("BT3_DISPLAY")) : sDisplaySetting;
    sFullscreen = (getenv("BT3_FULLSCREEN") != NULL ? atoi(getenv("BT3_FULLSCREEN")) : Port_Setting("fullscreen", 0)) != 0;
    sWantAspect = want;
    SDL_SetStringProperty(props, SDL_PROP_WINDOW_CREATE_TITLE_STRING, getenv("BT3_TAG_TEAM") != NULL ? "Native Tag Team prototype" : "Tenkaichi3Decomp");
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, w);
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, h);
    SDL_SetBooleanProperty(props, SDL_PROP_WINDOW_CREATE_RESIZABLE_BOOLEAN, true);
    if (opengl) {
        SDL_SetBooleanProperty(props, SDL_PROP_WINDOW_CREATE_OPENGL_BOOLEAN, true);
    }
    if (pick >= 1 && pick <= count) {
        SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_X_NUMBER, SDL_WINDOWPOS_CENTERED_DISPLAY(displays[pick - 1]));
        SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_Y_NUMBER, SDL_WINDOWPOS_CENTERED_DISPLAY(displays[pick - 1]));
    } else if (pick != 0) {
        fprintf(stderr, "bt3: BT3_DISPLAY=%d: there are %d displays\n", pick, count);
    }
    SDL_SetBooleanProperty(props, SDL_PROP_WINDOW_CREATE_FULLSCREEN_BOOLEAN, sFullscreen);
    sWindow = SDL_CreateWindowWithProperties(props);
    SDL_DestroyProperties(props);
    SDL_free(displays);
    if (sWindow != NULL && !sFullscreen) {
        SDL_SetWindowSize(sWindow, (int)((float)h * want + 0.5f), h);
    }
    fprintf(stderr, "bt3: internal resolution %dx (%d x %d)\n", gsScale, 512 * gsScale, 448 * gsScale);
    return sWindow;
}

SDL_Window *GsDraw_Window(void) { return sWindow; }

void GsDraw_WindowShape(void) {
    float want = (float)Port_AspectMilli() / 1000.0f;
    int w, h;
    sWantAspect = want;
    if (!sFullscreen && sWindow != NULL) {
        SDL_GetWindowSize(sWindow, &w, &h);
        SDL_SetWindowSize(sWindow, (int)((float)h * want + 0.5f), h);
    }
}

void GsDraw_FullscreenSet(int on) {
    if (sWindow == NULL) {
        return;
    }
    if (SDL_SetWindowFullscreen(sWindow, on != 0)) {
        sFullscreen = on != 0;
    } else {
        fprintf(stderr, "bt3: could not change full screen: %s\n", SDL_GetError());
    }
}

void GsDraw_FullscreenToggle(void) {
    GsDraw_FullscreenSet(!sFullscreen);
    Port_SettingSave("fullscreen", sFullscreen);
    Port_SettingsWrite();
}

int GsDraw_FullscreenEvent(const SDL_Event *ev) {
#if defined(PORT_X360) || defined(PORT_TEST_X360)
    (void)ev;return 0;
#else

    static unsigned held;
    if (sWindow == NULL) return 0;
    if (ev->type == SDL_EVENT_KEY_DOWN || ev->type == SDL_EVENT_KEY_UP) {
        unsigned key = ev->key.scancode == SDL_SCANCODE_F11 ? 1 :
            ev->key.scancode == SDL_SCANCODE_RETURN ? 2 :
            ev->key.scancode == SDL_SCANCODE_KP_ENTER ? 4 : 0;
        if (ev->key.windowID != SDL_GetWindowID(sWindow) || !key) return 0;
        if (ev->type == SDL_EVENT_KEY_UP) {
            int used = (held & key) != 0;
            held &= ~key;
            return used;
        }
        if (key != 1 && !(ev->key.mod & SDL_KMOD_ALT) && !(held & key)) return 0;
        held |= key;
        if (!ev->key.repeat) GsDraw_FullscreenToggle();
        return 1;
    }
    if (ev->type == SDL_EVENT_WINDOW_FOCUS_LOST) held = 0;
    if (ev->type == SDL_EVENT_MOUSE_BUTTON_DOWN && ev->button.windowID == SDL_GetWindowID(sWindow) &&
        ev->button.button == SDL_BUTTON_LEFT && ev->button.clicks == 2) {
        GsDraw_FullscreenToggle();
        return 1;
    }
    return 0;
#endif
}

/* ------------------------------------------------------------------------------------------- the settings window
   F1 opens it (ui.cpp, Dear ImGui). What the user changes there reaches the renderer through these two: the
   scale, the effects switched off and the glow are shared state; the shape, the full screen and the display
   are the window's. */
/* For the game's code: whether an effect of the settings window is switched off (the bits of fx_off). Asked by the
   one effect that is left out where the game draws it and not here: the blur while the view turns (32,
   src/sys/gfxm_a.c StgPanBlur_Draw), which is several passes through work buffers. */
int Port_FxOff(int bit) {
    return (gsFxOff & (unsigned)bit) != 0;
}

void GsGpu_GetSettings(PortVideo *v) {
    v->scale = gsPendingScale ? gsPendingScale : gsScale;
    v->aspectMilli = Port_AspectMilli();
    v->fullscreen = sFullscreen;
    v->fxOff = (int)gsFxOff;
    v->glow = gsGlowPercent;
    v->music = gPortMusicPercent;
    v->effects = gPortSePercent;
    v->voices = gPortVoicePercent;
    v->stage = gPortStagePercent;
    v->display = sDisplaySetting;
    v->texPack = sTexPackOn;
    v->texPackCount = TexPack_Count();
    v->menuFont = MenuText_GetFont();
    v->battleFont = MenuText_GetBattleFont();
    v->textFont = MenuText_GetSharedFont();
    v->smooth2d = sSmooth2d;
    v->vsync = Port_Setting("vsync", 0) != 0;
    v->frameSkip = GsDraw_FrameSkip();
    v->hudLayout = sHudLayout;
}

/* Applies what differs from the current state, all of it at once, and keeps it for the next run. */
void GsGpu_SetSettings(const PortVideo *v) {
    PortVideo now;
    GsGpu_GetSettings(&now);
    if (v->scale != now.scale) {
        gsPendingScale = v->scale < 1 ? 1 : v->scale > 8 ? 8 : v->scale; /* applied between two frames */
    }
    if (v->aspectMilli != now.aspectMilli) {
        Port_SetAspectMilli(v->aspectMilli);
        GsDraw_WindowShape();
    }
    if (v->fullscreen != now.fullscreen) {
        GsDraw_FullscreenSet(v->fullscreen);
    }
#ifdef PORT_BIG_ENDIAN /* tratamento do desfoque */
    gsFxOff = (unsigned)v->fxOff & 255;
#else
    gsFxOff = (unsigned)v->fxOff & 63;
#endif
    gsGlowPercent = v->glow;
    if (v->music != now.music || v->effects != now.effects || v->voices != now.voices || v->stage != now.stage) { /* (the streams that are playing follow at once) */
        gPortMusicPercent = v->music;
        gPortSePercent = v->effects;
        gPortVoicePercent = v->voices;
        gPortStagePercent = v->stage;
        Port_AudioRefresh();
    }
    if (v->hudLayout != now.hudLayout) {
        sHudLayout = v->hudLayout < 0 || v->hudLayout > 2 ? 0 : v->hudLayout;
    }
    if (v->frameSkip != now.frameSkip) {
        GsDraw_FrameSkipSet(v->frameSkip);
    }
    if (v->vsync != now.vsync) { /* (whichever back end draws) */
        GsGpu_Vsync(v->vsync);
        GsGl_Vsync(v->vsync);
        Port_SettingSave("vsync", v->vsync);
    }
    sDisplaySetting = v->display;
    sTexPackOn = v->texPack != 0;
    MenuText_SetFont(v->menuFont);
    MenuText_SetBattleFont(v->battleFont);
    MenuText_SetSharedFont(v->textFont);
    Port_SettingSave("battle_font_id", MenuText_BattleFontIdToSave());
    Port_SettingSave("text_font_id", MenuText_FontId(MenuText_GetSharedFont()));
    Port_SettingSave("menu_font_id", MenuText_FontIdToSave());
    sSmooth2d = v->smooth2d != 0;
    Port_SettingSave("smooth_2d", sSmooth2d);
    Port_SettingSave("texture_pack", sTexPackOn);
    Port_SettingSave("scale", gsPendingScale ? gsPendingScale : gsScale);
    Port_SettingSave("aspect_milli", Port_AspectMilli());
    Port_SettingSave("fullscreen", sFullscreen);
    Port_SettingSave("fx_off", (int)gsFxOff);
    Port_SettingSave("glow", gsGlowPercent);
    Port_SettingSave("music", gPortMusicPercent);
    Port_SettingSave("effects", gPortSePercent);
    Port_SettingSave("voices", gPortVoicePercent);
    Port_SettingSave("hud_layout", sHudLayout);
    Port_SettingSave("stage_sounds", gPortStagePercent);
    Port_SettingSave("display", sDisplaySetting);
    Port_SettingsWrite();
}

int GsGpu_Init(void) {
    const char *api = getenv("BT3_GPU_API");
    GsBackend *sb;

    gsScale = getenv("BT3_SCALE") != NULL ? atoi(getenv("BT3_SCALE")) : Port_Setting("scale", 2);
    gsScale = gsScale < 1 ? 1 : gsScale > 8 ? 8 : gsScale;
    gsPendingScale = 0;
#ifdef BT3_GS_ESPERAS
#ifdef BT3_GPU_FALSO
    sCapDiv = getenv("BT3_GS_CAP_DIV") != NULL && atoi(getenv("BT3_GS_CAP_DIV")) > 1 ? (uint32_t)atoi(getenv("BT3_GS_CAP_DIV")) : 1u;
#endif
    jogo_aloca(&sJogos[0]); /* (o segundo, só com a divisão: divisao_decide) */
    jogo_usa(0);
#else
    gsVerts = malloc(MAX_VERTS * sizeof(Vtx));
    gsVuVerts = malloc(MAX_VU_VERTS * 48);
    gsVuIdx = malloc(MAX_VU_IDX * sizeof(uint32_t));
    gsVuUni = malloc(MAX_VU_UNIFORMS * sizeof(Vu0Uniform));
    gsDraws = malloc(MAX_DRAWS * sizeof(GsDraw));
#endif
#ifdef PORT_X360
    /* The Xbox 360 has one back end, Direct3D 9 on its own device (port/x360/src/gs/gs_d3d.cpp). */
    (void)api;
    {
        extern GsBackend sD3dBackend;
        sb = &sD3dBackend;
        sBackend = sb;
#ifdef BT3_GS_ESPERAS
        /* (degrau 2, etapa 4) a divisão antes do init: com ela, o init roda na thread de desenho, que fica dona do
           dispositivo; a gravação (esta thread) espera, e as alocações acima ficam com ela */
        divisao_decide();
        if (GsDraw_Dividido() ? !desenho_init() : !sb->init()) {
            if (gGsDesenhoParar != NULL) {
                gGsDesenhoParar();
                gGsDesenhoParar = NULL;
            }
            sBackend = NULL;
            return 0;
        }
#else
        if (!sb->init()) {
            sBackend = NULL;
            return 0;
        }
#endif
    }
#else
    /* BT3_GPU_API=vulkan|gl|auto picks the back end. Both are complete renderers of the same list, so a
       picture from either should be the same (see the frame-by-frame compare in the port's docs). */
    if (api == NULL || strcmp(api, "auto") == 0) {
        /* the settings window's choice (Renderer; Vulkan unless OpenGL was picked there) */
        sb = Port_Setting("gpu_api", 0) == 1 ? &sGlBackend : &sVulkanBackend;
        api = NULL;
    } else if (strcmp(api, "vk") == 0 || strcmp(api, "vulkan") == 0) {
        sb = &sVulkanBackend;
    } else if (strcmp(api, "gl") == 0 || strcmp(api, "opengl") == 0) {
        sb = &sGlBackend;
    } else {
        fprintf(stderr, "bt3: unknown BT3_GPU_API=%s (try vulkan, gl or auto)\n", api);
        return 0;
    }
    sBackend = sb;
    if (!sb->init()) {
        /* The chosen renderer cannot start (no Vulkan driver, an old graphics card): the other one is tried,
           unless one was asked for by name. */
        GsBackend *other = sb == &sVulkanBackend ? &sGlBackend : &sVulkanBackend;
        sBackend = NULL;
        if (api != NULL) {
            return 0;
        }
        fprintf(stderr, "bt3: the %s renderer could not start; trying %s\n", sb == &sVulkanBackend ? "Vulkan" : "OpenGL",
                other == &sVulkanBackend ? "Vulkan" : "OpenGL");
        sb = other;
        sBackend = sb;
        if (!sb->init()) {
            sBackend = NULL;
            return 0;
        }
    }
#endif
    gsWhite = sb->whiteTex();
#ifdef PORT_BIG_ENDIAN /* tratamento do desfoque */
    desfoque_pc_init();
#endif
#ifdef PORT_BIG_ENDIAN /* tratamento do desfoque */
    gsFxOff = (unsigned)(getenv("BT3_FX_OFF") != NULL ? atoi(getenv("BT3_FX_OFF")) : Port_Setting("fx_off", 0)) & 255;
#else
    gsFxOff = (unsigned)(getenv("BT3_FX_OFF") != NULL ? atoi(getenv("BT3_FX_OFF")) : Port_Setting("fx_off", 0)) & 63;
#endif
    gsGlowPercent = getenv("BT3_GLOW") != NULL ? atoi(getenv("BT3_GLOW")) : Port_Setting("glow", GLOW_DEFAULT);
    MenuText_SetFontId(Port_Setting("menu_font_id", 0));
    MenuText_SetBattleFontId(Port_Setting("battle_font_id", 0));
    MenuText_SetSharedFontId(Port_Setting("text_font_id", 0));
    sTexPackOn = Port_Setting("texture_pack", 1) != 0;
    sSmooth2d = getenv("BT3_2D_SMOOTH") != NULL ? atoi(getenv("BT3_2D_SMOOTH")) != 0 : Port_Setting("smooth_2d", SMOOTH_2D_DEFAULT) != 0;
    gPortMusicPercent = Port_Setting("music", 100);
    gPortSePercent = Port_Setting("effects", 100);

    sHudLayout = getenv("BT3_HUD") != NULL ? atoi(getenv("BT3_HUD")) : Port_Setting("hud_layout", 0);
    sHudLayout = sHudLayout < 0 || sHudLayout > 2 ? 0 : sHudLayout;
    gPortVoicePercent = Port_Setting("voices", gPortSePercent); /* (one slider before 0.1.30: what it was set to) */
    gPortStagePercent = Port_Setting("stage_sounds", gPortSePercent);
    TexPack_Init();
#if defined(BT3_GS_ESPERAS) && !defined(PORT_X360)
    divisao_decide();
#endif
#ifdef BT3_GS_ESPERAS
    vu_direto_liga(); /* (BT3_VU1_DIRETO: com a divisão e o backend pronto) */
#ifdef PORT_X360
    vistas_liga(); /* (BT3_VISTAS_UNICO: só com o BT3_VU1_DIRETO) */
    continua_liga(); /* (BT3_CENARIO_CONTINUA: só com o BT3_VU1_DIRETO) */
    cenario_liga(); /* (BT3_CENARIO_CADEIA: só com o BT3_VU1_DIRETO) */
    lutador_liga(); /* (BT3_LUTADOR_CADEIA: só com o BT3_VU1_DIRETO) */
#endif
#endif
    return 1;
}

/* ---------------------------------------------------------------------------------- in-between pictures
 * The game computes 30 pictures a second (every loop waits for two vertical blanks). With BT3_INTERP=1 (setting
 * "interp") the renderer shows one more between each two: when the game has finished picture n, the list of n is
 * first replayed with the vertex programs' matrices (bones, pivots, the screen matrix: Vu0Uniform) half way from
 * those of n - 1, and the real n follows one vertical blank later (GsGpu_InterpFlush, from Port_VBlank). The
 * game itself is untouched: same simulation, same inputs, same online play. The cost is that picture n is seen
 * one vertical blank (16.7 ms) later than without.
 *
 * PROTOTYPE. Blended: what the vertex programs draw (fighters, stage, shadows, debris). Not blended: what the
 * game transforms itself (effects, HUD, 2D), which stays that of picture n. A draw of n is paired with the draw
 * of n - 1 at the same place in the list if it is the same kind of draw (signature below); a pair whose model
 * would jump far on screen (a camera cut, a teleport) is not blended, and when most are like that no in-between
 * picture is shown at all. */
int gsInterp = -1;
static uint32_t sInterpBlkView[MAX_VU_UNIFORMS], sInterpPrevBlkView[MAX_VU_UNIFORMS]; /* the view each block is drawn in (a number made of its draws' scissor rectangle) */
static float sInterpPrevRep[MAX_VU_UNIFORMS][3];
static uint8_t sInterpFollow[MAX_VU_UNIFORMS]; /* the block is scenery that goes with the camera (the far backdrop) */
static double sInterpCamNow[3], sInterpCamWas[3]; /* where the camera stands, this picture and the previous one */
static double sInterpSceneWas[16];                /* the scenery's screen matrix of the previous picture */
static int sInterpHaveCam;
static uint16_t sInterpKind[MAX_VU_UNIFORMS], sInterpPrevKind[MAX_VU_UNIFORMS]; /* which vertex program and layer each block is drawn with */
static uint16_t sInterpBucket2[4096], sInterpChain2[MAX_VU_UNIFORMS];
static float sInterpCamMove; /* GS pixels the camera alone moved the scenery in view this tick (the middle value) */
static float sInterpRep[MAX_VU_UNIFORMS][3]; /* the first vertex of each block's mesh (model space) */
/* The camera's change of this picture (interp_build): previous clip position = sInterpD * this clip position, for
   anything that stands still in the world; and the numbers that turn GS pixels into that clip space. */
static float sInterpD[16], sInterpOffX, sInterpOffY, sInterpZMax;
static int sInterpHaveD;
static Vu0Uniform *sInterpPrev, *sInterpBlend;
static uint32_t *sInterpPrevSig, *sInterpSig;
static uint32_t sInterpPrevCount;
static int sInterpNext;  /* the tick's next picture still to be shown (2..sInterpSteps), 0 = none */
static int sInterpSteps = 2;
static unsigned sInterpLastBlank;
static uint64_t sInterpTickNs = 33366700ull; /* how long the tick being shown lasts */
static unsigned gInterpTicks;
static uint64_t sInterpBlendShown, sInterpBlendTook; /* when the in-between picture was handed to the screen; how long replaying its list took */
static struct { uint32_t verts, vuVerts, vuIdx, vuUni, draws; int anchor; unsigned skipped, native; unsigned tdraws[MAX_TARGETS]; } sInterpSaved;
unsigned gInterpShown, gInterpSkipped; /* in-between pictures shown / left out since the start */
static unsigned gInterpCuts, gInterpStatic, gInterpNotMutual;
static unsigned gInterpFollowed, gInterpThrough; /* ticks left without in-between pictures because the camera's way crossed the scenery */
static unsigned gInterpPaired, gInterpUnpaired, gInterpCamera; /* blocks blended / without a partner / of those, moved by the camera's change (BT3_INTERP_LOG) */

#define INTERP_SCISSOR_ID(d) ((((uint32_t)(d)->scissor[0] * 73856093u) ^ ((uint32_t)(d)->scissor[1] * 19349663u) ^ ((uint32_t)(d)->scissor[2] * 83492791u) ^ ((uint32_t)(d)->scissor[3] * 2971215073u)) | 1u)
/* What a uniform block draws, as a number that is the same in the next picture: the kind of each of its draws and
   the first vertices of each (they are in model space: the same mesh has the same numbers every frame, wherever it
   stands in the list; the stage's pieces come and go with what the camera sees, so the place in the list is no
   identity). */
static void interp_signatures(uint32_t *sig) {
    uint32_t n, k, j;

    memset(sig, 0, gsVuUniCount * sizeof(uint32_t));
    for (n = 0; n < gsDrawCount; n++) {
        const GsDraw *d = &gsDraws[n];
        if (d->vu != 0 && d->uniform >= 0 && (uint32_t)d->uniform < gsVuUniCount) {
            uint32_t h = d->count * 2654435761u ^ (uint32_t)d->vu << 28; /* (not its texture or pipeline: a layer's texture can change every frame) */
            if (sig[d->uniform] == 0 && d->count != 0 && gsVuIdx[d->first] < gsVuVertCount) {
                memcpy(sInterpRep[d->uniform], &gsVuVerts[gsVuIdx[d->first] * 12], 3 * sizeof(float)); /* a point of the mesh */
            }
            for (k = 0; k < 4 && k < d->count; k++) {
                uint32_t v = gsVuIdx[d->first + k];
                if (v < gsVuVertCount) {
                    const uint32_t *w = (const uint32_t *)&gsVuVerts[v * 12];
                    for (j = 0; j < 12; j++) {
                        h = (h ^ w[j]) * 16777619u;
                    }
                }
            }
            sig[d->uniform] = (sig[d->uniform] * 31u + h) | 1u;
            sInterpKind[d->uniform] = (uint16_t)(d->vu * 64 + ((int)gsVuUni[d->uniform].misc[3] & 63));
            sInterpBlkView[d->uniform] = INTERP_SCISSOR_ID(d);
            if (d->vu == 3) {
                /* The ground under a fighter that carries its shadow (vertex program 6): its vertices are the piece
                   of ground the fighter stands over, new numbers every picture, so the vertices are no identity.
                   All of them count as the same kind; which fighter's it is, the nearest matrices decide. */
                sig[d->uniform] = 0x53484457u;
            }
        }
    }
}

/* Where the model's pivot lands on the GS screen (pixels), 0 if behind the eye. */
static int interp_screen_pos(const Vu0Uniform *u, float *x, float *y) {
    float p[4], s[4];
    int i;

    for (i = 0; i < 4; i++) { /* boneA * (0 - pivotA, 1) */
        p[i] = -(u->boneA[i] * u->pivotA[0] + u->boneA[4 + i] * u->pivotA[1] + u->boneA[8 + i] * u->pivotA[2]) + u->boneA[12 + i];
    }
    for (i = 0; i < 4; i++) {
        s[i] = u->screen[i] * p[0] + u->screen[4 + i] * p[1] + u->screen[8 + i] * p[2] + u->screen[12 + i];
    }
    if (!(s[3] > 0.0001f) && !(s[3] < -0.0001f)) {
        return 0;
    }
    *x = s[0] / s[3];
    *y = s[1] / s[3];
    return s[3] > 0.0f ? 1 : -1;
}

/* The camera's change, the part for the picture being built, applied to a screen matrix: in double precision. */
static void interp_camera_screen(const float *screen, float *o);

/* 4x4 matrices as the uniform block has them (columns). */
static void interp_mul(const float *a, const float *b, float *o) {
    int c, r;

    for (c = 0; c < 4; c++) {
        for (r = 0; r < 4; r++) {
            o[c * 4 + r] = a[r] * b[c * 4] + a[4 + r] * b[c * 4 + 1] + a[8 + r] * b[c * 4 + 2] + a[12 + r] * b[c * 4 + 3];
        }
    }
}

static int interp_inverse(const float *m, float *o) {
    double a[4][8];
    int i, j, k;

    for (i = 0; i < 4; i++) {
        for (j = 0; j < 4; j++) {
            a[i][j] = m[j * 4 + i];
            a[i][4 + j] = i == j;
        }
    }
    for (i = 0; i < 4; i++) {
        int piv = i;
        double d;
        for (k = i + 1; k < 4; k++) {
            if (fabs(a[k][i]) > fabs(a[piv][i])) { piv = k; }
        }
        if (fabs(a[piv][i]) < 1e-12) {
            return 0;
        }
        if (piv != i) {
            for (j = 0; j < 8; j++) { double x = a[i][j]; a[i][j] = a[piv][j]; a[piv][j] = x; }
        }
        d = a[i][i];
        for (j = 0; j < 8; j++) { a[i][j] /= d; }
        for (k = 0; k < 4; k++) {
            if (k != i) {
                d = a[k][i];
                for (j = 0; j < 8; j++) { a[k][j] -= d * a[i][j]; }
            }
        }
    }
    for (i = 0; i < 4; i++) {
        for (j = 0; j < 4; j++) {
            o[j * 4 + i] = (float)a[i][4 + j];
        }
    }
    return 1;
}

/* Fills sInterpBlend for the frame just recorded; 0 = no in-between picture for this one.
   Each block of this picture is paired with the block of the previous picture that draws the same mesh; of several
   that do (a piece of scenery used more than once) the one whose matrices are nearest. */
static uint16_t sInterpBucket[4096];
static uint16_t sInterpChain[MAX_VU_UNIFORMS];
static uint8_t sInterpUsed[MAX_VU_UNIFORMS];
static int16_t sInterpPair[MAX_VU_UNIFORMS]; /* the previous picture's block each of this picture's was paired with, -1 none */

/* A point of the block's mesh (model space) in clip space: screen matrix * bone * (point - pivot). (A real point of
   the mesh, not the pivot or the origin: for scenery and for the sky's dome those can be beside or behind the eye,
   where a position on the screen means nothing.) */
static void interp_clip_pos(const Vu0Uniform *u, const float *v, float *s) {
    float p[4], m[3];
    int i;

    for (i = 0; i < 3; i++) {
        m[i] = v[i] - u->pivotA[i];
    }
    for (i = 0; i < 4; i++) {
        p[i] = u->boneA[i] * m[0] + u->boneA[4 + i] * m[1] + u->boneA[8 + i] * m[2] + u->boneA[12 + i];
    }
    for (i = 0; i < 4; i++) {
        s[i] = u->screen[i] * p[0] + u->screen[4 + i] * p[1] + u->screen[8 + i] * p[2] + u->screen[12 + i];
    }
}

/* The camera's change in parts: sInterpRoot[0] = its square root (half of the move), [1] = a quarter, [2] = an eighth.
   The picture a fraction of a tick before this one is then (the product of some of these) * this picture's screen
   matrix: the camera half way along its turn. (Half way between the two MATRICES is something else: a camera that
   turned by a good angle in one tick gives a picture that is too small half way, the average of two rotations
   being shorter than either. The scenery shrank in the in-between pictures of every fast turn; the sky came away
   from the edge of the screen and the cleared picture showed as a grey veil.) */
static double sInterpRoot[3][16];
static int sInterpRoots; /* they could be worked out */
static double sInterpDd[16], sInterpDtD[16]; /* the camera's change, and the part of it used for the picture being built, in double precision */
static float sInterpDt[16]; /* the camera's change over the part of the tick still to come at the picture being built */
static int sInterpHaveDt;

static int interp_inverse_d(const double *m, double *o) {
    double a[4][8];
    int i, j, k;

    for (i = 0; i < 4; i++) {
        for (j = 0; j < 4; j++) {
            a[i][j] = m[j * 4 + i];
            a[i][4 + j] = i == j;
        }
    }
    for (i = 0; i < 4; i++) {
        int piv = i;
        double d;
        for (k = i + 1; k < 4; k++) {
            if (fabs(a[k][i]) > fabs(a[piv][i])) { piv = k; }
        }
        if (fabs(a[piv][i]) < 1e-300) {
            return 0;
        }
        if (piv != i) {
            for (j = 0; j < 8; j++) { double x = a[i][j]; a[i][j] = a[piv][j]; a[piv][j] = x; }
        }
        d = a[i][i];
        for (j = 0; j < 8; j++) { a[i][j] /= d; }
        for (k = 0; k < 4; k++) {
            if (k != i) {
                d = a[k][i];
                for (j = 0; j < 8; j++) { a[k][j] -= d * a[i][j]; }
            }
        }
    }
    for (i = 0; i < 4; i++) {
        for (j = 0; j < 4; j++) {
            o[j * 4 + i] = a[i][4 + j];
        }
    }
    return 1;
}

static void interp_mul_d(const double *a, const double *b, double *o) {
    int c, r;

    for (c = 0; c < 4; c++) {
        for (r = 0; r < 4; r++) {
            o[c * 4 + r] = a[r] * b[c * 4] + a[4 + r] * b[c * 4 + 1] + a[8 + r] * b[c * 4 + 2] + a[12 + r] * b[c * 4 + 3];
        }
    }
}

/* The square root of a matrix (Denman and Beavers' iteration): the matrix that, applied twice, is `a`. For the
   camera's change that is half of the camera's move. 0 = it did not settle (a turn of half a circle has none). */
static int interp_sqrt_d(const double *a, double *out) {
    double y[16], z[16], yi[16], zi[16], chk[16], err = 0.0, mag = 0.0;
    int i, it;

    memcpy(y, a, sizeof(y));
    for (i = 0; i < 16; i++) {
        z[i] = i % 5 == 0;
    }
    for (it = 0; it < 24; it++) {
        if (!interp_inverse_d(y, yi) || !interp_inverse_d(z, zi)) {
            return 0;
        }
        for (i = 0; i < 16; i++) {
            y[i] = 0.5 * (y[i] + zi[i]);
            z[i] = 0.5 * (z[i] + yi[i]);
        }
    }
    interp_mul_d(y, y, chk);
    for (i = 0; i < 16; i++) {
        err += fabs(chk[i] - a[i]);
        mag += fabs(a[i]);
        if (!(y[i] == y[i])) {
            return 0;
        }
    }
    if (!(err <= mag * 1e-6)) {
        return 0;
    }
    memcpy(out, y, sizeof(y));
    return 1;
}

static void interp_camera_screen(const float *screen, float *o) {
    double sc[16], r[16];
    int k;

    for (k = 0; k < 16; k++) {
        sc[k] = screen[k];
    }
    interp_mul_d(sInterpDtD, sc, r);
    for (k = 0; k < 16; k++) {
        o[k] = (float)r[k];
    }
}

/* Where the camera of a screen matrix stands in the world: the one point that it sends to "at the eye" (no x, no y,
   no w). 0 = it cannot be said. */
static int interp_camera_centre(const double *screen, double *c) {
    double inv[16];

    if (!interp_inverse_d(screen, inv) || fabs(inv[11]) < 1e-300) {
        return 0;
    }
    c[0] = inv[8] / inv[11];
    c[1] = inv[9] / inv[11];
    c[2] = inv[10] / inv[11];
    return c[0] == c[0] && c[1] == c[1] && c[2] == c[2];
}

/* A bone half way: the average of the two matrices, with each axis given back its length (the average of two
   directions is shorter than either), and, for a bone that holds the place as seen from the camera, the place
   moved around the camera and not through the chord. */
static void interp_bone(const float *p, const float *c, float t, int around, float *o) {
    int col, k;

    for (k = 0; k < 16; k++) {
        o[k] = p[k] + (c[k] - p[k]) * t;
    }
    for (col = 0; col < (around ? 4 : 3); col++) {
        const float *a = &p[col * 4], *b = &c[col * 4];
        float *m = &o[col * 4];
        float la = sqrtf(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]), lb = sqrtf(b[0] * b[0] + b[1] * b[1] + b[2] * b[2]);
        float lm = sqrtf(m[0] * m[0] + m[1] * m[1] + m[2] * m[2]), want = la + (lb - la) * t;
        if (lm > 1e-12f && la > 1e-12f && lb > 1e-12f && lm > 0.3f * want) {
            float f = want / lm;
            m[0] *= f;
            m[1] *= f;
            m[2] *= f;
        }
    }
}

/* (of the view being worked on: interp_build_view) */
static uint32_t jumped, nscreens;
static float D[16];
static const float *screens[16];
static int agreed, bonesInView;
static uint32_t sInterpView; /* the view being worked on: the scissor id of its draws */
static int sInterpWasCut;
#define INTERP_CUT 300.0f /* GS pixels the scenery may move in a tick by the camera alone; more is a cut */

static int interp_build_view(float t, int first) {
    uint32_t i, paired = 0;
    float inv[16], chk[16];

    if (!first) {
        goto blend; /* (who goes with whom and how the camera moved was worked out for the tick's first picture) */
    }
    jumped = 0;
    agreed = 0;
    memset(sInterpBucket, 0xFF, sizeof(sInterpBucket));
    memset(sInterpUsed, 0, sInterpPrevCount);
    for (i = sInterpPrevCount; i-- > 0;) { /* (backwards: each chain lists its blocks in the order of the list) */
        uint32_t b = sInterpPrevSig[i] * 2654435761u >> 20;
        sInterpChain[i] = sInterpBucket[b];
        sInterpBucket[b] = (uint16_t)i;
    }
    /* 1. Each block's partner: the block of the previous picture that draws the same mesh. */
    for (i = 0; i < gsVuUniCount; i++) {
        if (sInterpBlkView[i] != sInterpView) { continue; } /* (one view at a time) */
        const Vu0Uniform *c = &gsVuUni[i];
        const float *cf = (const float *)c;
        float bestDist = 0.0f, bestDist2 = 0.0f;
        int k, best = -1;
        uint16_t j;

        sInterpBlend[i] = *c;
        sInterpPair[i] = -1;
        if (sInterpSig[i] == 0) {
            continue;
        }
        for (j = sInterpBucket[sInterpSig[i] * 2654435761u >> 20]; j != 0xFFFF; j = sInterpChain[j]) {
            /* (a shadow's strips are several blocks with one fighter's matrices, and their number changes with
               the ground: each takes the nearest of the previous picture, used before or not) */
            if (sInterpPrevSig[j] == sInterpSig[i] && sInterpPrevBlkView[j] == sInterpView && (!sInterpUsed[j] || sInterpSig[i] == 0x53484457u)) {
                /* Nearest first by where the mesh stands (bones and pivots), and only among equals by the screen
                   matrix. One sum over both let the camera decide: the sky is the same slice of a dome many times
                   over, and while the camera turned, the slice NEXT to a slice had the nearer screen matrix. */
                const float *pf = (const float *)&sInterpPrev[j];
                float dist = 0.0f, dist2 = 0.0f;
                for (k = 0; k < 40; k++) { /* bones, pivots */
                    dist += fabsf(pf[k] - cf[k]);
                }
                for (k = 40; k < 56; k++) { /* screen matrix */
                    dist2 += fabsf(pf[k] - cf[k]);
                }
                if (best < 0 || dist < bestDist || (dist == bestDist && dist2 < bestDist2)) {
                    best = j;
                    bestDist = dist;
                    bestDist2 = dist2;
                }
            }
        }
        if (best >= 0) {
            sInterpUsed[best] = 1;
            sInterpPair[i] = (int16_t)best;
        }
    }
    /* 1b. A second chance for a block without a partner. What a piece of scenery draws changes with what the camera
       sees of it (its strips are culled one by one), and then its vertices do not name it. Where it stands does: the
       block of the previous picture with the same program, layer and the very same bones is the same piece, or one
       that stands exactly like it, which blends to the same thing. For what stands nearly as before (the dome of
       the sky follows the camera) the nearest such block. (Left without partners, the backdrop was placed by the
       camera's change, which does not fit what follows the camera: it slid aside and the cleared picture showed
       through as a grey veil.) */
    {
        memset(sInterpBucket2, 0xFF, sizeof(sInterpBucket2));
        for (i = sInterpPrevCount; i-- > 0;) {
            const uint32_t *w = (const uint32_t *)sInterpPrev[i].boneA;
            uint32_t h = sInterpPrevKind[i], k2;
            for (k2 = 0; k2 < 40; k2++) {
                h = (h ^ w[k2]) * 16777619u;
            }
            h = h * 2654435761u >> 20;
            sInterpChain2[i] = sInterpBucket2[h];
            sInterpBucket2[h] = (uint16_t)i;
        }
        for (i = 0; i < gsVuUniCount; i++) {
        if (sInterpBlkView[i] != sInterpView) { continue; } /* (one view at a time) */
            const Vu0Uniform *c = &gsVuUni[i];
            const uint32_t *w = (const uint32_t *)c->boneA;
            const float *cf = (const float *)c;
            uint32_t h = sInterpKind[i], k2, j2;
            uint16_t j;
            float bestDist = 0.0f, mag = 0.0f;
            int best = -1;

            /* (not the scenery's program: it has no bones, so "stands the same" says nothing there; see 1c) */
            if (sInterpPair[i] >= 0 || sInterpSig[i] == 0 || sInterpSig[i] == 0x53484457u || (sInterpKind[i] >> 6) == 2) {
                continue;
            }
            for (k2 = 0; k2 < 40; k2++) {
                h = (h ^ w[k2]) * 16777619u;
            }
            for (j = sInterpBucket2[h * 2654435761u >> 20]; j != 0xFFFF; j = sInterpChain2[j]) {
                if (sInterpPrevKind[j] == sInterpKind[i] && sInterpPrevBlkView[j] == sInterpView && memcmp(sInterpPrev[j].boneA, c->boneA, 40 * sizeof(float)) == 0) {
                    best = j;
                    break;
                }
            }
            if (best < 0) {
                for (k2 = 0; k2 < 40; k2++) {
                    mag += fabsf(cf[k2]);
                }
                for (j2 = 0; j2 < sInterpPrevCount; j2++) {
                    const float *pf = (const float *)&sInterpPrev[j2];
                    float dist = 0.0f;
                    if (sInterpUsed[j2] || sInterpPrevKind[j2] != sInterpKind[i] || sInterpPrevBlkView[j2] != sInterpView) {
                        continue;
                    }
                    for (k2 = 0; k2 < 40 && dist <= mag * 0.05f; k2++) {
                        dist += fabsf(pf[k2] - cf[k2]);
                    }
                    if (dist <= mag * 0.05f && (best < 0 || dist < bestDist)) {
                        best = (int)j2;
                        bestDist = dist;
                    }
                }
            }
            if (first && best < 0 && i < 14 && getenv("BT3_INTERP_JUMPS") != NULL && (int)gGsFrame == atoi(getenv("BT3_INTERP_JUMPS"))) {
                float nd = 1e30f; int nj = -1, same = 0;
                for (j2 = 0; j2 < sInterpPrevCount; j2++) {
                    const float *pf = (const float *)&sInterpPrev[j2]; float dist = 0.0f;
                    if (sInterpPrevKind[j2] != sInterpKind[i]) { continue; }
                    same++;
                    for (k2 = 0; k2 < 40; k2++) { dist += fabsf(pf[k2] - cf[k2]); }
                    if (dist < nd) { nd = dist; nj = (int)j2; }
                }
                fprintf(stderr, "no partner for block %u: kind %u, %d of that kind before, nearest %d at distance %.3f (size %.3f), used %d; bone row3 %.2f %.2f %.2f; before %.2f %.2f %.2f\n", i, sInterpKind[i], same, nj, nd, mag,
                        nj >= 0 ? sInterpUsed[nj] : -1, c->boneA[12], c->boneA[13], c->boneA[14], nj >= 0 ? sInterpPrev[nj].boneA[12] : 0.0f, nj >= 0 ? sInterpPrev[nj].boneA[13] : 0.0f, nj >= 0 ? sInterpPrev[nj].boneA[14] : 0.0f);
            }
            if (best >= 0) {
                sInterpUsed[best] = 1;
                sInterpPair[i] = (int16_t)best;
            }
        }
    }
    /* 2. The camera's change. For an object standing still, screen matrix = camera * model, so (previous screen) =
       D * (this screen) with one D for all of them: D = previous * inverse(this) of any still object (a pair whose
       bones did not change). Taken from one such pair and accepted when another agrees; a few are tried. */
    {
        int tries = 0;
        uint32_t a, b;

        for (a = 0; a < gsVuUniCount && !agreed && tries < 8; a++) {
        if (sInterpBlkView[a] != sInterpView) { continue; } /* (one view at a time) */
            const Vu0Uniform *c = &gsVuUni[a], *q;
            if (sInterpPair[a] < 0) {
                continue;
            }
            q = &sInterpPrev[sInterpPair[a]];
            if (memcmp(c->boneA, q->boneA, 40 * sizeof(float)) != 0 || !interp_inverse(c->screen, inv)) {
                continue;
            }
            interp_mul(q->screen, inv, D);
            tries++;
            for (b = a + 1; b < gsVuUniCount; b++) {
        if (sInterpBlkView[b] != sInterpView) { continue; } /* (one view at a time) */
                const Vu0Uniform *c2 = &gsVuUni[b], *q2;
                float err = 0.0f, mag = 0.0f;
                int k;
                if (sInterpPair[b] < 0) {
                    continue;
                }
                q2 = &sInterpPrev[sInterpPair[b]];
                if (memcmp(c2->boneA, q2->boneA, 40 * sizeof(float)) != 0) {
                    continue;
                }
                interp_mul(D, c2->screen, chk);
                for (k = 0; k < 16; k++) {
                    err += fabsf(chk[k] - q2->screen[k]);
                    mag += fabsf(q2->screen[k]);
                }
                if (err <= mag * 0.002f) {
                    agreed = 1;
                    {
                        /* The same once more in double precision, and that is the one used. A screen matrix is badly
                           conditioned (a projection), and its inverse in single precision is good to a part in a
                           thousand at best: enough to tell that two pieces share a camera, not enough to draw with.
                           (Scenery placed with it had corners near the eye on the wrong side of it: sheets over the
                           whole screen, a grey veil.) */
                        double sc[16], sp[16], si[16], dd[16];
                        int k3;
                        for (k3 = 0; k3 < 16; k3++) {
                            sc[k3] = c->screen[k3];
                            sp[k3] = q->screen[k3];
                        }
                        memcpy(sInterpSceneWas, sp, sizeof(sp));
                        sInterpHaveCam = interp_camera_centre(sc, sInterpCamNow) && interp_camera_centre(sp, sInterpCamWas);
                        if (interp_inverse_d(sc, si)) {
                            interp_mul_d(sp, si, dd);
                            for (k3 = 0; k3 < 16; k3++) {
                                sInterpDd[k3] = dd[k3];
                                D[k3] = (float)dd[k3];
                            }
                        } else {
                            for (k3 = 0; k3 < 16; k3++) {
                                sInterpDd[k3] = D[k3];
                            }
                        }
                    }
                    memcpy(sInterpD, D, sizeof(D));
                    sInterpOffX = c->misc[0];
                    sInterpOffY = c->misc[1];
                    sInterpZMax = c->misc[2];
                }
                break; /* (one witness per candidate) */
            }
        }
        sInterpHaveD = agreed && sInterpZMax > 0.0f;
        sInterpRoots = 0;
        if (agreed) {
            sInterpRoots = interp_sqrt_d(sInterpDd, sInterpRoot[0]) && interp_sqrt_d(sInterpRoot[0], sInterpRoot[1]) && interp_sqrt_d(sInterpRoot[1], sInterpRoot[2]);
        }
    }
    /* 2b. Scenery that goes with the camera. The far backdrop is drawn with the scenery's own screen matrix, but its
       vertices are made anew in every picture, around where the camera stands: it has no partner by its vertices,
       and the camera's change, which is right for what stands still, moves it out from around the camera (the
       camera looked at it from outside: a dark sheet over the whole picture, seen whenever it was "placed by the
       camera"). It is known by this: the previous picture has a block of the same kind whose first vertex is this
       one's, less the way the camera went. */
    memset(sInterpFollow, 0, gsVuUniCount);
    if (agreed && sInterpHaveCam) {
        float d[3], dl;
        d[0] = (float)(sInterpCamNow[0] - sInterpCamWas[0]);
        d[1] = (float)(sInterpCamNow[1] - sInterpCamWas[1]);
        d[2] = (float)(sInterpCamNow[2] - sInterpCamWas[2]);
        dl = fabsf(d[0]) + fabsf(d[1]) + fabsf(d[2]);
        for (i = 0; i < gsVuUniCount && dl > 1e-4f; i++) {
        if (sInterpBlkView[i] != sInterpView) { continue; } /* (one view at a time) */
            uint32_t j2;
            const float *r = sInterpRep[i];
            if (sInterpPair[i] >= 0 || sInterpSig[i] == 0 || (sInterpKind[i] >> 6) != 2) {
                continue;
            }
            if (i < 30 && getenv("BT3_INTERP_JUMPS") != NULL && (int)gGsFrame == atoi(getenv("BT3_INTERP_JUMPS"))) {
                float be = 1e30f; int bj = -1, cand = 0;
                for (j2 = 0; j2 < sInterpPrevCount; j2++) {
                    const float *q = sInterpPrevRep[j2]; float e;
                    if (sInterpPrevKind[j2] != sInterpKind[i]) { continue; }
                    cand += !sInterpUsed[j2];
                    e = fabsf(r[0] - q[0] - d[0]) + fabsf(r[1] - q[1] - d[1]) + fabsf(r[2] - q[2] - d[2]);
                    if (e < be) { be = e; bj = (int)j2; }
                }
                fprintf(stderr, "follow? block %u first vertex %.3f %.3f %.3f; camera went %.4f %.4f %.4f; %d free blocks of the kind before; nearest (any) %d off by %.4f, its vertex %.3f %.3f %.3f, used %d\n", i, r[0], r[1], r[2], d[0], d[1], d[2], cand, bj, be,
                        bj >= 0 ? sInterpPrevRep[bj][0] : 0.0f, bj >= 0 ? sInterpPrevRep[bj][1] : 0.0f, bj >= 0 ? sInterpPrevRep[bj][2] : 0.0f, bj >= 0 ? sInterpUsed[bj] : -1);
            }
            for (j2 = 0; j2 < sInterpPrevCount; j2++) {
                const float *q = sInterpPrevRep[j2];
                float e;
                if (sInterpUsed[j2] || sInterpPrevKind[j2] != sInterpKind[i] || sInterpPrevBlkView[j2] != sInterpView) {
                    continue;
                }
                e = fabsf(r[0] - q[0] - d[0]) + fabsf(r[1] - q[1] - d[1]) + fabsf(r[2] - q[2] - d[2]);
                if (e < 0.02f * dl + 1e-3f * (fabsf(r[0]) + fabsf(r[1]) + fabsf(r[2])) && e < 0.5f * dl) {
                    sInterpFollow[i] = 1;
                    break;
                }
            }
        }
    }
    /* 3. What moved too far to be the same thing a tick later. With the camera's change known, "far" is measured
       after taking the camera out: where the block's pivot would have been if only the camera had moved, against
       where its partner really was. (Measured on the screen as it is, a fast turn of the camera made everything
       "jump": nothing was blended while spinning, which showed as hitches and as things out of step.) A camera that
       itself moved the scenery by most of the screen is a cut: no in-between pictures for this tick. */
    {
        uint32_t still = 0, far = 0, nmove = 0, movN = 0, movBig = 0;
        static float move[256];
        float cam = 0.0f;

        /* how far the camera alone moved the scenery on the screen, typically: the middle of what the still blocks
           in view moved */
        for (i = 0; agreed && i < gsVuUniCount && nmove < 256; i++) {
        if (sInterpBlkView[i] != sInterpView) { continue; } /* (one view at a time) */
            const Vu0Uniform *c = &gsVuUni[i], *q;
            float sc[4], sp[4];
            if (sInterpPair[i] < 0) {
                continue;
            }
            q = &sInterpPrev[sInterpPair[i]];
            if (memcmp(c->boneA, q->boneA, 40 * sizeof(float)) != 0) {
                continue;
            }
            interp_clip_pos(c, sInterpRep[i], sc);
            interp_clip_pos(q, sInterpRep[i], sp);
            if (sc[3] > 1.0f && sp[3] > 1.0f && fabsf(sc[0] / sc[3]) < 4096.0f && fabsf(sc[1] / sc[3]) < 4096.0f) {
                float dx = fabsf(sc[0] / sc[3] - sp[0] / sp[3]), dy = fabsf(sc[1] / sc[3] - sp[1] / sp[3]);
                move[nmove++] = dx > dy ? dx : dy;
            }
        }
        /* The same from the scenery's own vertices: a few hundred of them, those in view now, and where the camera's
           change says they were. (The first vertex of each piece, as above, is seldom in view: with nothing to go
           by, the fighters were asked whether a tick is a cut, and one that dashed past the camera said yes.) */
        if (agreed) {
            uint32_t n2, total = 0, stepV;
            for (n2 = 0; n2 < gsDrawCount; n2++) {
                total += gsDraws[n2].vu == 2 && gsDraws[n2].uniform >= 0 && (uint32_t)gsDraws[n2].uniform < gsVuUniCount && sInterpBlkView[gsDraws[n2].uniform] == sInterpView ? gsDraws[n2].count : 0;
            }
            stepV = total / 400 ? total / 400 : 1;
            nmove = 0;
            for (n2 = 0; n2 < gsDrawCount; n2++) {
                const GsDraw *d = &gsDraws[n2];
                const Vu0Uniform *c;
                uint32_t k2;
                if (d->vu != 2 || d->uniform < 0 || (uint32_t)d->uniform >= gsVuUniCount || sInterpBlkView[d->uniform] != sInterpView) {
                    continue;
                }
                c = &gsVuUni[d->uniform];
                for (k2 = (n2 * 7) % stepV; k2 < d->count; k2 += stepV) {
                    const float *v = &gsVuVerts[gsVuIdx[d->first + k2] * 12];
                    float sc[4], sp[4], x, y;
                    int k3;
                    for (k3 = 0; k3 < 4; k3++) {
                        sc[k3] = c->screen[k3] * v[0] + c->screen[4 + k3] * v[1] + c->screen[8 + k3] * v[2] + c->screen[12 + k3];
                    }
                    if (!(sc[3] > 1.0f)) {
                        continue;
                    }
                    x = sc[0] / sc[3] - c->misc[0];
                    y = sc[1] / sc[3] - c->misc[1];
                    if (x < 0.0f || x > 640.0f || y < 0.0f || y > 448.0f) {
                        continue;
                    }
                    for (k3 = 0; k3 < 4; k3++) {
                        sp[k3] = D[k3] * sc[0] + D[4 + k3] * sc[1] + D[8 + k3] * sc[2] + D[12 + k3] * sc[3];
                    }
                    still++;
                    if (!(sp[3] > 1.0f)) {
                        far++;
                    } else {
                        float dx = fabsf(sc[0] / sc[3] - sp[0] / sp[3]), dy = fabsf(sc[1] / sc[3] - sp[1] / sp[3]);
                        far += dx > INTERP_CUT || dy > INTERP_CUT;
                        if (nmove < 256) {
                            move[nmove++] = dx > dy ? dx : dy;
                        }
                    }
                }
            }
        }
        if (nmove != 0) {
            uint32_t a2, b2;
            for (a2 = 1; a2 < nmove; a2++) { /* (insertion sort: at most 256) */
                float v = move[a2];
                for (b2 = a2; b2 > 0 && move[b2 - 1] > v; b2--) { move[b2] = move[b2 - 1]; }
                move[b2] = v;
            }
            cam = move[nmove / 2];
        }
        sInterpCamMove = cam;

        for (i = 0; i < gsVuUniCount; i++) {
        if (sInterpBlkView[i] != sInterpView) { continue; } /* (one view at a time) */
            const Vu0Uniform *c = &gsVuUni[i], *q;
            float sc[4], sp[4], pr[4];
            int k, bad = 0;

            if (sInterpPair[i] < 0) {
                continue;
            }
            q = &sInterpPrev[sInterpPair[i]];
            interp_clip_pos(c, sInterpRep[i], sc);
            interp_clip_pos(q, sInterpRep[i], sp);
            /* (The camera's change D cannot be applied to a fighter's position: the fighters are drawn through
               another projection than the scenery, and D is in the scenery's. Tried: it put them far away.) What
               moves on its own is judged on the screen as it is, with room for what the camera does to the picture:
               a fighter the camera swings past moves as far as the scenery behind it. */
            memcpy(pr, sc, sizeof(pr));
            (void)k;
            if (memcmp(c->boneA, q->boneA, 40 * sizeof(float)) == 0) {
                /* It stands where it stood: it did not jump, whatever the numbers say (the origin of a piece of
                   scenery can be anywhere, also beside or behind the eye, where a position on the screen is a
                   quotient of two small numbers). Those in view now tell how far the camera moved the scenery: one
                   that was behind the eye a tick ago, or most of a screen away, speaks for a cut. */

            } else if (sInterpSig[i] != 0x53484457u && c->misc[3] <= 1.0f && sc[3] > 1.0f) {
                /* a part of a fighter: did it go far, or to quite another distance? */
                movN++;
                movBig += !(sp[3] > 1.0f) || fabsf(sc[0] / sc[3] - sp[0] / sp[3]) > 160.0f || fabsf(sc[1] / sc[3] - sp[1] / sp[3]) > 120.0f || sc[3] > sp[3] * 1.7f || sp[3] > sc[3] * 1.7f;
            }
            if (memcmp(c->boneA, q->boneA, 40 * sizeof(float)) == 0) {
            } else if (sp[3] > 1.0f && pr[3] > 1.0f && sc[3] > 1.0f && sInterpSig[i] != 0x53484457u) {
                /* (a point behind the eye in either picture is not judged: what is there is not seen) */
                /* Most of the screen in one tick. (It was a third of it: a fighter close to the camera that dashes
                   off moves further than that, was taken for a jump with all its parts, and, being half of all
                   blocks, made the whole tick go without in-between pictures: a hitch of everything at each such
                   moment. A short teleport is now blended, as one picture half way.) */
                bad = fabsf(sp[0] / sp[3] - pr[0] / pr[3]) > 350.0f + 1.5f * cam || fabsf(sp[1] / sp[3] - pr[1] / pr[3]) > 300.0f + 1.5f * cam;
            }
            if (bad && first && getenv("BT3_INTERP_JUMPS") != NULL && (int)gGsFrame == atoi(getenv("BT3_INTERP_JUMPS"))) {
                fprintf(stderr, "jump block %u layer %.0f now %.0f,%.0f w %.1f; was %.0f,%.0f w %.1f; by the camera alone %.0f,%.0f w %.1f; pivot %.1f %.1f %.1f point %.1f %.1f %.1f\n", i, c->misc[3],
                        sc[0] / sc[3], sc[1] / sc[3], sc[3], sp[0] / sp[3], sp[1] / sp[3], sp[3], pr[0] / pr[3], pr[1] / pr[3], pr[3], c->pivotA[0], c->pivotA[1], c->pivotA[2],
                        sInterpRep[i][0], sInterpRep[i][1], sInterpRep[i][2]);
            }
            if (bad) {
                sInterpPair[i] = -1;
                jumped++;
            }
        }
        /* A cut: the scenery in view says so; where there is none to ask (a transformation's or an ultimate's own
           scenes before a backdrop), the fighters do. (With scenery in view the fighters are not asked: one that
           dashes past the camera goes far and to another distance in one tick, and that is no cut.) */
        if (getenv("BT3_INTERP_CUTLOG") != NULL) {
            fprintf(stderr, "cut? frame %u: agreed %d, still in view %u, far %u, camera move %.0f; fighter parts %u, big %u; blocks %u, paired %u\n", gGsFrame, agreed, still, far, cam, movN, movBig, gsVuUniCount,
                    (unsigned)0);
        }
        /* (also: the scenery as a whole went by more than a third of the screen, which no turn of the camera does
           in a thirtieth of a second, the pieces in view or not; and nearly every part of the fighters went far
           while the scenery is no witness or moved a good deal too: the shots of a transformation or an ultimate
           with a little scenery in a corner) */
        if ((still >= 8 ? far * 2 > still || cam > 250.0f : movN >= 6 && movBig * 2 > movN) ||
            (movN >= 6 && movBig * 10 >= movN * 9 && cam > 120.0f)) {
            gInterpCuts++;
            sInterpWasCut = 1;
            return 0;
        }
    }
    /* Do the bones of what moves hold places as seen from the camera (the fighters' do: their screen matrix is the
       same in every picture, the camera is in their bones)? Then a place half way is taken around the camera. */
    bonesInView = 0;
    {
        uint32_t same = 0, other = 0;
        for (i = 0; agreed && i < gsVuUniCount; i++) {
        if (sInterpBlkView[i] != sInterpView) { continue; } /* (one view at a time) */
            const Vu0Uniform *c = &gsVuUni[i], *q;
            if (sInterpPair[i] < 0 || sInterpSig[i] == 0x53484457u || c->misc[3] > 1.0f) {
                continue;
            }
            q = &sInterpPrev[sInterpPair[i]];
            if (memcmp(c->boneA, q->boneA, 16 * sizeof(float)) != 0) {
                if (memcmp(c->screen, q->screen, 64) == 0) { same++; } else { other++; }
            }
        }
        bonesInView = same > 8 && same > other * 4 && sInterpCamMove > 0.5f;
    }
    /* The screen matrices the standing scenery is drawn with (a stage uses one or a few for all its pieces): what
       the camera's change may be applied to. */
    nscreens = 0;
    for (i = 0; agreed && i < gsVuUniCount && nscreens < 16; i++) {
        if (sInterpBlkView[i] != sInterpView) { continue; } /* (one view at a time) */
        const Vu0Uniform *c = &gsVuUni[i];
        uint32_t k2;
        if (sInterpPair[i] < 0 || memcmp(c->boneA, sInterpPrev[sInterpPair[i]].boneA, 40 * sizeof(float)) != 0) {
            continue;
        }
        for (k2 = 0; k2 < nscreens && memcmp(screens[k2], c->screen, 64) != 0; k2++) {
        }
        if (k2 == nscreens) {
            screens[nscreens++] = c->screen;
        }
    }
    /* 3b. Does the camera go THROUGH the scenery between the two pictures? Its two places are both good, but the
       straight way between them need not be: over a rise of the ground, or past the corner of a rock, the camera of
       an in-between picture stands inside the ground and looks at it from below, a dark sheet over the whole picture
       (seen in a low fly-by: the pictures a quarter and nine tenths of the way were right, those between were not).
       So: if the way from the previous place to this one crosses a triangle of the scenery, the tick gets no
       in-between pictures. */
    if (agreed && sInterpHaveCam && getenv("BT3_INTERP_THROUGH") == NULL) {
        float a0[3], d0[3], lo3[3], hi3[3], len;
        uint32_t n2;
        int k3, hit = 0;

        for (k3 = 0; k3 < 3; k3++) {
            a0[k3] = (float)sInterpCamWas[k3];
            d0[k3] = (float)(sInterpCamNow[k3] - sInterpCamWas[k3]);
            lo3[k3] = (a0[k3] < a0[k3] + d0[k3] ? a0[k3] : a0[k3] + d0[k3]) - 0.01f;
            hi3[k3] = (a0[k3] > a0[k3] + d0[k3] ? a0[k3] : a0[k3] + d0[k3]) + 0.01f;
        }
        len = fabsf(d0[0]) + fabsf(d0[1]) + fabsf(d0[2]);
        for (n2 = 0; len > 0.05f && n2 < gsDrawCount && !hit; n2++) {
            const GsDraw *d = &gsDraws[n2];
            uint32_t k2, tri;
            if (d->vu != 2 || d->uniform < 0 || (uint32_t)d->uniform >= gsVuUniCount || sInterpBlkView[d->uniform] != sInterpView) {
                continue;
            }
            for (k2 = 0; k2 < nscreens && memcmp(screens[k2], gsVuUni[d->uniform].screen, 64) != 0; k2++) {
            }
            if (k2 == nscreens) {
                continue;
            }
            for (tri = 0; tri + 3 <= d->count && !hit; tri += 3) {
                const float *v0 = &gsVuVerts[gsVuIdx[d->first + tri] * 12], *v1 = &gsVuVerts[gsVuIdx[d->first + tri + 1] * 12],
                            *v2 = &gsVuVerts[gsVuIdx[d->first + tri + 2] * 12];
                float e1[3], e2[3], pv[3], tv[3], qv[3], det, u, v, tt;
                int out = 0;
                for (k3 = 0; k3 < 3 && !out; k3++) { /* the triangle's box against the way's box */
                    out = (v0[k3] < lo3[k3] && v1[k3] < lo3[k3] && v2[k3] < lo3[k3]) || (v0[k3] > hi3[k3] && v1[k3] > hi3[k3] && v2[k3] > hi3[k3]);
                }
                if (out) {
                    continue;
                }
                for (k3 = 0; k3 < 3; k3++) {
                    e1[k3] = v1[k3] - v0[k3];
                    e2[k3] = v2[k3] - v0[k3];
                    tv[k3] = a0[k3] - v0[k3];
                }
                pv[0] = d0[1] * e2[2] - d0[2] * e2[1];
                pv[1] = d0[2] * e2[0] - d0[0] * e2[2];
                pv[2] = d0[0] * e2[1] - d0[1] * e2[0];
                det = e1[0] * pv[0] + e1[1] * pv[1] + e1[2] * pv[2];
                if (fabsf(det) < 1e-12f) {
                    continue;
                }
                u = (tv[0] * pv[0] + tv[1] * pv[1] + tv[2] * pv[2]) / det;
                if (u < 0.0f || u > 1.0f) {
                    continue;
                }
                qv[0] = tv[1] * e1[2] - tv[2] * e1[1];
                qv[1] = tv[2] * e1[0] - tv[0] * e1[2];
                qv[2] = tv[0] * e1[1] - tv[1] * e1[0];
                v = (d0[0] * qv[0] + d0[1] * qv[1] + d0[2] * qv[2]) / det;
                if (v < 0.0f || u + v > 1.0f) {
                    continue;
                }
                tt = (e2[0] * qv[0] + e2[1] * qv[1] + e2[2] * qv[2]) / det;
                hit = tt > 0.0f && tt < 1.0f;
            }
        }
        if (hit) {
            gInterpThrough++;
            sInterpWasCut = 1;
            return 0;
        }
    }
    /* 4. The blend. */
blend:
    sInterpHaveDt = 0;
    if (agreed && sInterpRoots && getenv("BT3_INTERP_LINEAR") == NULL) {
        /* the camera's change over the rest of the tick, 1 - t of it, from its halves, quarters and eighths */
        float left = (1.0f - t) * 8.0f;
        int m = (int)(left + 0.5f), bit;
        if (m >= 1 && m <= 7 && fabsf(left - (float)m) < 0.01f) {
            double acc[16], tmp[16];
            int k, have = 0;
            for (bit = 0; bit < 3; bit++) {
                if (m & (4 >> bit)) {
                    if (!have) {
                        memcpy(acc, sInterpRoot[bit], sizeof(acc));
                        have = 1;
                    } else {
                        interp_mul_d(acc, sInterpRoot[bit], tmp);
                        memcpy(acc, tmp, sizeof(acc));
                    }
                }
            }
            for (k = 0; k < 16; k++) {
                sInterpDt[k] = (float)acc[k];
                sInterpDtD[k] = acc[k];
            }
            sInterpHaveDt = 1;
        }
    }
    for (i = 0; i < gsVuUniCount; i++) {
        if (sInterpBlkView[i] != sInterpView) { continue; } /* (one view at a time) */
        const Vu0Uniform *c = &gsVuUni[i];
        Vu0Uniform *o = &sInterpBlend[i];
        int k, scenery = 0, part = 0;

        if (agreed) {
            uint32_t k2;
            for (k2 = 0; k2 < nscreens && memcmp(screens[k2], c->screen, 64) != 0; k2++) {
            }
            scenery = k2 < nscreens;
        }

        if (first && i >= 10 && i <= 42 && getenv("BT3_INTERP_JUMPS") != NULL && (int)gGsFrame == atoi(getenv("BT3_INTERP_JUMPS"))) {
            const Vu0Uniform *q = sInterpPair[i] >= 0 ? &sInterpPrev[sInterpPair[i]] : NULL;
            float sc[4], sp[4] = {0, 0, 0, 0};
            uint32_t n2, tris = 0; int pipe = -1, target = -1;
            for (n2 = 0; n2 < gsDrawCount; n2++) {
                if (gsDraws[n2].vu != 0 && (uint32_t)gsDraws[n2].uniform == i) { tris += gsDraws[n2].count / 3; pipe = gsDraws[n2].pipeline; target = gsDraws[n2].target; }
            }
            interp_clip_pos(c, sInterpRep[i], sc);
            if (q != NULL) { interp_clip_pos(q, sInterpRep[i], sp); }
            for (n2 = 0; n2 < gsDrawCount; n2++) {
                if (gsDraws[n2].vu != 0 && (uint32_t)gsDraws[n2].uniform == i) {
                    const float *v0 = &gsVuVerts[gsVuIdx[gsDraws[n2].first] * 12], *v1 = &gsVuVerts[gsVuIdx[gsDraws[n2].first + gsDraws[n2].count - 1] * 12];
                    fprintf(stderr, "  block %u draw %u: %u indices, tex %lx target-tex %d sampler %d mode %d %d %d %d misc %.1f %.1f %.1f %.1f blendc %.2f | v0 %.2f %.2f %.2f %.3f col %.0f %.0f %.0f %.0f | vlast %.2f %.2f %.2f %.3f\n", i, n2, gsDraws[n2].count,
                            (unsigned long)gsDraws[n2].tex, gsDraws[n2].tex_is_target, gsDraws[n2].sampler, gsDraws[n2].mode[0], gsDraws[n2].mode[1], gsDraws[n2].mode[2], gsDraws[n2].mode[3],
                            gsDraws[n2].misc[0], gsDraws[n2].misc[1], gsDraws[n2].misc[2], gsDraws[n2].misc[3], gsDraws[n2].blendc, v0[0], v0[1], v0[2], v0[3], v0[4], v0[5], v0[6], v0[7], v1[0], v1[1], v1[2], v1[3]);
                    break;
                }
            }
            fprintf(stderr, "block %u kind %u sig %08x pair %d scenery %d tris %u pipe %d target %d | now %.0f,%.0f w %.2f | was %.0f,%.0f w %.2f | colour %.0f %.0f %.0f %.0f\n", i, sInterpKind[i], sInterpSig[i], sInterpPair[i], scenery, tris, pipe, target,
                    sc[0] / sc[3], sc[1] / sc[3], sc[3], q ? sp[0] / sp[3] : 0.0f, q ? sp[1] / sp[3] : 0.0f, sp[3], c->color0[0], c->color0[1], c->color0[2], c->color0[3]);
        }
        if (getenv("BT3_INTERP_ONE") != NULL) { /* testing: leave the blocks from..to as picture n has them */
            int lo2 = 0, hi2 = -1;
            sscanf(getenv("BT3_INTERP_ONE"), "%d-%d", &lo2, &hi2);
            if ((int)i >= lo2 && (int)i <= hi2 && getenv("BT3_INTERP_PART") == NULL) {
                continue;
            }
            part = (int)i >= lo2 && (int)i <= hi2 ? atoi(getenv("BT3_INTERP_PART")) : 0;
        }
        if (getenv("BT3_INTERP_SKIP") != NULL) { /* testing: leave a kind of block as picture n has it */
            int what = atoi(getenv("BT3_INTERP_SKIP"));
            if ((what == 1 && sInterpSig[i] == 0x53484457u) || (what == 2 && c->misc[3] == 2.0f) || (what == 3 && c->misc[3] <= 1.0f && sInterpSig[i] != 0x53484457u) ||
                (what == 4 && c->misc[3] >= 3.0f)) {
                continue;
            }
            if ((what == 5 || what == 6) && sInterpPair[i] >= 0 && c->misc[3] <= 1.0f && sInterpSig[i] != 0x53484457u &&
                (what == 6) == (memcmp(c->boneA, sInterpPrev[sInterpPair[i]].boneA, 40 * sizeof(float)) == 0)) {
                continue;
            }
            if (what == 7 && sInterpPair[i] < 0) {
                continue;
            }
        }
        if (sInterpFollow[i]) {
            /* with the camera: the scenery's matrix of this in-between picture, and the piece moved to where that
               picture's camera stands */
            double m[16], ct[3], dd3[3], col[4];
            int ok;
            if (sInterpHaveDt) {
                double sc[16];
                for (k = 0; k < 16; k++) { sc[k] = c->screen[k]; }
                interp_mul_d(sInterpDtD, sc, m);
            } else {
                for (k = 0; k < 16; k++) { m[k] = sInterpSceneWas[k] + ((double)c->screen[k] - sInterpSceneWas[k]) * t; }
            }
            ok = interp_camera_centre(m, ct);
            if (ok) {
                dd3[0] = ct[0] - sInterpCamNow[0];
                dd3[1] = ct[1] - sInterpCamNow[1];
                dd3[2] = ct[2] - sInterpCamNow[2];
                for (k = 0; k < 4; k++) {
                    col[k] = m[k] * dd3[0] + m[4 + k] * dd3[1] + m[8 + k] * dd3[2] + m[12 + k];
                }
                for (k = 0; k < 12; k++) { o->screen[k] = (float)m[k]; }
                for (k = 0; k < 4; k++) { o->screen[12 + k] = (float)col[k]; }
                gInterpFollowed++;
            }
            continue;
        }
        if (sInterpPair[i] >= 0) {
            const Vu0Uniform *q = &sInterpPrev[sInterpPair[i]];
            const float *pf = (const float *)q, *cf = (const float *)c;
            float *of = (float *)o;
            /* boneA, boneB, pivotA, pivotB, screen: the first 56 floats; colours and misc stay picture n's. The four
               after them are a fighter's light direction, which turns with it, and for the scenery's program
               something else: how bright the piece is drawn. A piece of scenery paired with another one that stands
               like it (the second chance above) got the average of two brightnesses: the grey veil over a whole
               in-between picture, whenever the pieces on screen changed. */
            for (k = 0; k < ((sInterpKind[i] >> 6) == 1 && c->misc[3] <= 1.0f ? 60 : 56); k++) {
                of[k] = pf[k] + (cf[k] - pf[k]) * t;
            }
            if (memcmp(c->boneA, q->boneA, 40 * sizeof(float)) == 0) {
                /* it stands as it stood: its bones are this picture's to the last bit (pieces of scenery laid over
                   each other must come out at exactly the same depth) */
                memcpy(o->boneA, c->boneA, 40 * sizeof(float));
            } else if (sInterpSig[i] != 0x53484457u && (c->misc[3] <= 1.0f || c->misc[3] == 5.0f)) { /* (a model's two bones: not the shadow's and other programs' use of these slots) */
                /* Layer 5 is the reflection of a shiny model (program 1's second texture), drawn over the same
                   triangles as its layer 0. With the plain average of the matrices above, its triangles were a
                   little smaller and elsewhere than the layer's under it, in the in-between pictures only: the
                   two fought for the depth and the shine came and went with every picture (Perfect Cell's black
                   parts; seen by the user, reproduced from a recording). Both go the same way now. */
                int around = bonesInView && !scenery && memcmp(c->screen, q->screen, 64) == 0;
                interp_bone(q->boneA, c->boneA, t, around, o->boneA);
                interp_bone(q->boneB, c->boneB, t, around, o->boneB);
            }
            if (scenery && sInterpHaveDt) {
                interp_camera_screen(c->screen, o->screen); /* the camera part of the way, not the matrices' average */
            }
            paired++;
        } else if (agreed && sInterpSig[i] != 0) {
            /* No partner (a piece of scenery that came into view, a mesh whose strips changed, something that
               jumped): it would stand ahead of its blended neighbours, a seam. What moved for it is at least the
               camera. Only for what is drawn with the scenery's own screen matrix: the camera's change is in that
               projection, and a block in another one (a fighter's, an effect's) comes out anywhere. (Seen: a grey
               veil over a whole in-between picture as a fighter flew past the camera.) */
            if (!scenery) {
                continue;
            }
            if (first && getenv("BT3_INTERP_JUMPS") != NULL && (int)gGsFrame == atoi(getenv("BT3_INTERP_JUMPS"))) {
                uint32_t n2, tris = 0, draws = 0;
                int vu = 0, pipe = 0;
                for (n2 = 0; n2 < gsDrawCount; n2++) {
                    if (gsDraws[n2].vu != 0 && (uint32_t)gsDraws[n2].uniform == i) { tris += gsDraws[n2].count / 3; draws++; vu = gsDraws[n2].vu; pipe = gsDraws[n2].pipeline; }
                }
                fprintf(stderr, "camera-placed block %u: program kind %d, layer %.0f, %u draws, %u triangles, pipeline %d, colour %.0f %.0f %.0f %.0f, bone moves %d\n", i, vu, c->misc[3], draws, tris, pipe,
                        c->color0[0], c->color0[1], c->color0[2], c->color0[3], c->boneA[12] != 0.0f || c->boneA[13] != 0.0f);
            }
            if (getenv("BT3_INTERP_ONE") != NULL && (int)i == atoi(getenv("BT3_INTERP_ONE"))) {
                continue;
            }
            if (sInterpHaveDt) {
                interp_camera_screen(c->screen, o->screen);
            } else {
                interp_mul(D, c->screen, chk);
                for (k = 0; k < 16; k++) {
                    o->screen[k] = chk[k] + (c->screen[k] - chk[k]) * t;
                }
            }
            gInterpCamera++;
        }
        if (part == 1) { /* testing: only the screen matrix of these blocks is blended */
            memcpy(o->boneA, c->boneA, 40 * sizeof(float));
            memcpy(o->light, c->light, 16);
        } else if (part == 2) { /* only bones and pivots */
            memcpy(o->screen, c->screen, 64);
            memcpy(o->light, c->light, 16);
        } else if (part == 3) { /* only the four after the screen matrix */
            memcpy(o->boneA, c->boneA, 40 * sizeof(float));
            memcpy(o->screen, c->screen, 64);
        }
    }
    if (first && getenv("BT3_INTERP_FRAMES") != NULL) { /* testing: one line per picture */
        static FILE *fp;
        extern unsigned gPortVBlanks;
        if (fp == NULL) { fp = fopen(getenv("BT3_INTERP_FRAMES"), "w"); }
        if (fp != NULL) {
            fprintf(fp, "%u %u blocks %u paired %u jumped %u previous %u camera %d\n", gPortVBlanks, gGsFrame, gsVuUniCount, paired, jumped, sInterpPrevCount, agreed * 100 + (int)nscreens);
            { uint32_t f2 = 0, i2; for (i2 = 0; i2 < gsVuUniCount; i2++) { f2 += sInterpFollow[i2]; } fprintf(fp, "  follow %u\n", f2); }
        }
    }
    gInterpPaired += paired;
    gInterpUnpaired += gsVuUniCount - paired;
    /* (Whether the tick is a cut was decided from the still scenery above. Only where there is none, a fighter alone
       before a backdrop, do many jumps mean one.) */
    return paired != 0 && (agreed || jumped * 2 <= paired);
}

/* The views of the picture: split screen has two, each with its own camera, and the rendering of a fighter's shadow
   is one of its own. A view is told by the scissor rectangle its draws are made with. Everything above is done for
   one view at a time (sInterpView), with what it found about that view's camera kept from the tick's first picture
   to its later ones. (Done for the picture as a whole, the second view of a split screen was given the first
   view's camera: none of what depends on the camera worked in it.) */
#define INTERP_MAX_VIEWS 8
typedef struct InterpViewState {
    uint32_t id;
    int ok, cut, scenery;
    float D[16], offX, offY, zMax, Dt[16], camMove;
    double root[3][16], Dd[16], DtD[16], camNow[3], camWas[3], sceneWas[16];
    int haveD, roots, haveDt, haveCam, agreed, bonesInView;
    uint32_t jumped, nscreens;
    const float *screens[16];
} InterpViewState;
static InterpViewState sInterpViews[INTERP_MAX_VIEWS];
static int sInterpViewCount, sInterpViewLoaded = -1;

static void interp_view_save(InterpViewState *v) {
    memcpy(v->D, D, sizeof(D));
    v->offX = sInterpOffX; v->offY = sInterpOffY; v->zMax = sInterpZMax; v->camMove = sInterpCamMove;
    memcpy(v->Dt, sInterpDt, sizeof(v->Dt));
    memcpy(v->root, sInterpRoot, sizeof(v->root));
    memcpy(v->Dd, sInterpDd, sizeof(v->Dd));
    memcpy(v->DtD, sInterpDtD, sizeof(v->DtD));
    memcpy(v->camNow, sInterpCamNow, sizeof(v->camNow));
    memcpy(v->camWas, sInterpCamWas, sizeof(v->camWas));
    memcpy(v->sceneWas, sInterpSceneWas, sizeof(v->sceneWas));
    v->haveD = sInterpHaveD; v->roots = sInterpRoots; v->haveDt = sInterpHaveDt; v->haveCam = sInterpHaveCam;
    v->agreed = agreed; v->bonesInView = bonesInView; v->jumped = jumped; v->nscreens = nscreens;
    memcpy(v->screens, screens, sizeof(v->screens));
}

static void interp_view_load(const InterpViewState *v) {
    memcpy(D, v->D, sizeof(D));
    memcpy(sInterpD, v->D, sizeof(sInterpD));
    sInterpOffX = v->offX; sInterpOffY = v->offY; sInterpZMax = v->zMax; sInterpCamMove = v->camMove;
    memcpy(sInterpDt, v->Dt, sizeof(v->Dt));
    memcpy(sInterpRoot, v->root, sizeof(v->root));
    memcpy(sInterpDd, v->Dd, sizeof(v->Dd));
    memcpy(sInterpDtD, v->DtD, sizeof(v->DtD));
    memcpy(sInterpCamNow, v->camNow, sizeof(v->camNow));
    memcpy(sInterpCamWas, v->camWas, sizeof(v->camWas));
    memcpy(sInterpSceneWas, v->sceneWas, sizeof(v->sceneWas));
    sInterpHaveD = v->haveD; sInterpRoots = v->roots; sInterpHaveDt = v->haveDt; sInterpHaveCam = v->haveCam;
    agreed = v->agreed; bonesInView = v->bonesInView; jumped = v->jumped; nscreens = v->nscreens;
    memcpy(screens, v->screens, sizeof(v->screens));
}

/* For the pieces (interp_build_verts): what is known of the camera of view `id`. 0 = the view has no in-between
   picture this tick (a cut in it): its pieces stay this picture's. */
static int interp_view_select(uint32_t id) {
    int k;

    if (sInterpViewLoaded >= 0 && sInterpViews[sInterpViewLoaded].id == id) {
        return !sInterpViews[sInterpViewLoaded].cut;
    }
    for (k = 0; k < sInterpViewCount; k++) {
        if (sInterpViews[k].id == id) {
            interp_view_load(&sInterpViews[k]);
            sInterpViewLoaded = k;
            return !sInterpViews[k].cut;
        }
    }
    /* a view without any block of a vertex program (the HUD's rectangle): no camera */
    sInterpHaveD = sInterpHaveDt = sInterpRoots = sInterpHaveCam = 0;
    sInterpCamMove = 0.0f;
    sInterpViewLoaded = -1;
    return 1;
}

static int interp_build(float t, int first) {
    uint32_t i;
    int k, okAny = 0, cutAny = 0, okScenery = 0;

    if (gsVuUniCount == 0 || sInterpPrevCount == 0) {
        return 0;
    }
    memcpy(sInterpBlend, gsVuUni, gsVuUniCount * sizeof(Vu0Uniform));
    if (first) {
        sInterpViewCount = 0;
        for (i = 0; i < gsVuUniCount; i++) {
            if (sInterpSig[i] == 0) {
                continue;
            }
            for (k = 0; k < sInterpViewCount && sInterpViews[k].id != sInterpBlkView[i]; k++) {
            }
            if (k == sInterpViewCount) {
                if (sInterpViewCount == INTERP_MAX_VIEWS) {
                    sInterpBlkView[i] = sInterpViews[0].id; /* (more views than there is room for: with the first) */
                    k = 0;
                } else {
                    memset(&sInterpViews[k], 0, sizeof(sInterpViews[k]));
                    sInterpViews[k].id = sInterpBlkView[i];
                    sInterpViewCount++;
                }
            }
            sInterpViews[k].scenery |= (sInterpKind[i] >> 6) == 2;
        }
    }
    for (k = 0; k < sInterpViewCount; k++) {
        InterpViewState *v = &sInterpViews[k];
        sInterpView = v->id;
        if (first) {
            sInterpWasCut = 0;
            sInterpHaveD = sInterpHaveDt = sInterpRoots = sInterpHaveCam = 0;
            sInterpCamMove = 0.0f;
            v->ok = interp_build_view(t, 1);
            v->cut = sInterpWasCut;
            interp_view_save(v);
        } else if (v->ok) {
            interp_view_load(v);
            interp_build_view(t, 0);
            interp_view_save(v);
        }
        okAny |= v->ok;
        cutAny |= v->cut;
        okScenery |= v->ok && v->scenery;
    }
    sInterpViewLoaded = -1;
    /* a cut where no view with scenery goes on: no in-between picture at all (the shots of a transformation) */
    return okAny && !(cutAny && !okScenery);
}

/* ---- the primitives the game transformed itself (effects, beams, dust, the HUD): Vtx in GS pixels ----
 * They have no matrix to blend, so their vertices are: each triangle of this picture is paired with a triangle of
 * the previous picture that is drawn the same way (texture, pipeline, target) and lies nearest, looked for around
 * the same place in the run of such triangles (particles keep their order while others are born and die). A
 * triangle whose nearest partner is far away keeps this picture's position (a beam's tip, a new spark, a cut).
 * 2D art (sprites with whole-texel coordinates: HUD, text) must also show the same piece of its texture, or a
 * changing text would slide from the old letters' places. */
typedef struct InterpPrim {
    uint32_t sig, first; /* first: index of its first vertex */
    uint32_t kind;       /* sig without the number of triangles: how it is drawn */
    uint32_t base;       /* kind without the texture (interp_kinds_follow) */
    uint32_t view;       /* the view it is drawn in (INTERP_SCISSOR_ID) */
    uint8_t flat2d, tris; /* tris: how many triangles the piece has (a quad: 2) */
} InterpPrim;
#define INTERP_PIECE_MAX 16 /* triangles of one piece (a longer strip is cut into several) */
#define INTERP_MAX_PRIMS (MAX_VERTS / 3)
#define INTERP_WINDOW 48      /* triangles before and after the same place in the run */
#define INTERP_FAR 90.0f      /* GS pixels a vertex may move in a tick and still be blended */
#define INTERP_FAR_2D 5.0f    /* the same for 2D art (HUD, text) */
static Vtx *sInterpPrevVerts, *sInterpBlendVerts;
static InterpPrim *sInterpPrevPrims, *sInterpPrims;
static uint32_t sInterpPrevPrimCount, sInterpPrimCount, sInterpPrevVertCount;
static uint8_t *sInterpPrimUsed;
static unsigned gInterpTris, gInterpTrisBlended, gInterpTrisCamera;

/* Where a vertex the game transformed itself was one picture earlier if the thing it belongs to stood still: back to
   clip space (its q is 1 / w), through the camera's change, and to pixels again. 0 = it cannot be said. */
static int interp_reproject_with(const float *D, const Vtx *v, float *x, float *y, float *z) {
    float w, c[4], p[4], zs, zadd;
    int i;

    if (!(v->q > 1e-20f) || !(v->q < 1e20f)) {
        return 0;
    }
    /* The depth the game gave the corner: what put() stored is that plus a half and the lead (GS_Z_LEAD). Taken as
       it is, a far corner (depth about 1000 of 16 million, where one step is a long way) was put back in the world
       well in front of where it is, and the camera's sideways movement then moved it too far: a distant waterfall
       jumped sideways in every in-between picture (found by the user). */
    zadd = depth_frac() ? 0.0f : 0.5f;
    zs = v->z * sInterpZMax - zadd;
    if (getenv("BT3_INTERP_ZRAW") != NULL) { /* (testing: the stored depth as it is, the fault this corrects) */
        zs += zadd;
        zadd = 0.0f;
    } else if (!depth_frac() && zs < sInterpZMax - (float)GS_Z_LEAD) {
        zs -= (float)GS_Z_LEAD;
        zadd += (float)GS_Z_LEAD;
    }
    w = 1.0f / v->q;
    c[0] = (v->x + sInterpOffX) * w;
    c[1] = (v->y + sInterpOffY) * w;
    c[2] = zs * w;
    c[3] = w;
    for (i = 0; i < 4; i++) {
        p[i] = D[i] * c[0] + D[4 + i] * c[1] + D[8 + i] * c[2] + D[12 + i] * c[3];
    }
    if (!(p[3] > w * 0.05f)) { /* behind the eye then, or nearly */
        return 0;
    }
    *x = p[0] / p[3] - sInterpOffX;
    *y = p[1] / p[3] - sInterpOffY;
    *z = (p[2] / p[3] + zadd) / sInterpZMax; /* (stored the way put() stores it) */
    return 1;
}

static int interp_reproject(const Vtx *v, float *x, float *y, float *z) {
    return interp_reproject_with(sInterpD, v, x, y, z);
}

static int sInterpTrust; /* the piece is of a kind known to stand still in the world: no further questions */
/* Moves a piece by the camera's change. 0 = not possible (it keeps this picture's place). */
static int interp_piece_camera(const InterpPrim *c, float t) {
    const Vtx *cv = &gsVerts[c->first];
    Vtx *ov = &sInterpBlendVerts[c->first];
    float x[INTERP_PIECE_MAX * 3], y[INTERP_PIECE_MAX * 3], z[INTERP_PIECE_MAX * 3];
    int k, nv = c->tris * 3;

    if (!sInterpTrust) {   /* Not what faces the screen flat (every corner at the same depth: a banner, a flash, a sprite of the HUD
           drawn with perspective numbers): that is laid onto the screen, not standing in the world. (The "Fight!"
           banner slid down with the camera.) */
        float q0 = cv[0].q, q1 = q0;
        for (k = 1; k < nv; k++) {
            if (cv[k].q < q0) { q0 = cv[k].q; }
            if (cv[k].q > q1) { q1 = cv[k].q; }
        }
        if (!(q1 - q0 > q1 * 1e-4f)) {
            return 0;
        }
    }
    for (k = 0; k < nv; k++) {
        if (!interp_reproject(&cv[k], &x[k], &y[k], &z[k]) || fabsf(x[k] - cv[k].x) > 40.0f + 3.0f * sInterpCamMove || fabsf(y[k] - cv[k].y) > 40.0f + 3.0f * sInterpCamMove) {
            return 0;
        }
    }
    if (!sInterpTrust) {
        /* Is that where such a thing was? The camera's change is in the scenery's projection; a piece drawn through
           another one (what belongs to a fighter: its dust, its aura, the dark sheet of a close-up) comes out
           anywhere, also over the whole screen (seen: a grey veil over one in-between picture). So the previous
           picture must have had a piece drawn the same way roughly where this one is said to have been. (Roughly:
           the sky's panels are cut off at the screen's edge differently in every picture.) */
        float x0 = x[0], x1 = x0, y0 = y[0], y1 = y0, area;
        uint32_t j;
        int found = 0;

        for (k = 1; k < nv; k++) {
            if (x[k] < x0) { x0 = x[k]; } if (x[k] > x1) { x1 = x[k]; }
            if (y[k] < y0) { y0 = y[k]; } if (y[k] > y1) { y1 = y[k]; }
        }
        area = (x1 - x0) * (y1 - y0);
        for (j = 0; j < sInterpPrevPrimCount && !found; j++) {
            const InterpPrim *q = &sInterpPrevPrims[j];
            const Vtx *pv;
            float a0, a1, b0, b1, ix, iy, parea;
            int n2, m;
            if (q->kind != c->kind) {
                continue;
            }
            pv = &sInterpPrevVerts[q->first];
            n2 = q->tris * 3;
            a0 = a1 = pv[0].x;
            b0 = b1 = pv[0].y;
            for (m = 1; m < n2; m++) {
                if (pv[m].x < a0) { a0 = pv[m].x; } if (pv[m].x > a1) { a1 = pv[m].x; }
                if (pv[m].y < b0) { b0 = pv[m].y; } if (pv[m].y > b1) { b1 = pv[m].y; }
            }
            ix = (x1 < a1 ? x1 : a1) - (x0 > a0 ? x0 : a0);
            iy = (y1 < b1 ? y1 : b1) - (y0 > b0 ? y0 : b0);
            parea = (a1 - a0) * (b1 - b0);
            /* the two cover much the same part of the screen (a sheet of dust near the camera overlaps anything) */
            found = ix > 0.0f && iy > 0.0f && ix * iy > 0.35f * (area > parea ? area : parea);
        }
        if (!found) {
            return 0;
        }
    }
    for (k = 0; k < nv; k++) {
        float xt, yt, zt;
        if (sInterpHaveDt && interp_reproject_with(sInterpDt, &cv[k], &xt, &yt, &zt)) {
            ov[k].x = xt; /* where the camera, part of its way, sees the corner */
            ov[k].y = yt;
            ov[k].z = zt;
        } else {
            ov[k].x = x[k] + (cv[k].x - x[k]) * t;
            ov[k].y = y[k] + (cv[k].y - y[k]) * t;
            ov[k].z = z[k] + (cv[k].z - z[k]) * t;
        }
    }
    return 1;
}
static unsigned gInterpWhy[5]; /* no like-drawn triangle before; all too far; 2D with another piece of texture; standing still; (spare) */

static int interp_prim_cmp(const void *a, const void *b) {
    const InterpPrim *x = a, *y = b;
    return x->sig != y->sig ? (x->sig < y->sig ? -1 : 1) : x->first < y->first ? -1 : x->first > y->first;
}

/* The triangles of the recorded frame's own-transformed draws, sorted by how they are drawn and then by order. */
static uint32_t interp_prims(InterpPrim *out) {
    uint32_t n, k, count = 0;

    for (n = 0; n < gsDrawCount; n++) {
        const GsDraw *d = &gsDraws[n];
        uint32_t role;

        /* Not the passes that draw one buffer into another (the glow's and the explosions' smaller copies, the
           blur): their rectangles are in the coordinates of whichever buffer they fill, and a rectangle of one pass
           blended with that of another is a square of garbage. They stay this picture's. */
        if (d->vu != 0 || d->native != 0 || d->count % 3 != 0 || d->tex_is_target) {
            continue;
        }
        /* Which buffer it draws into, in a way that is the same next picture: the game shows its two frame buffers
           in turn, so "the picture's own buffer" is one role; any other buffer is itself. */
        role = d->target >= 0 && d->target < gsTargetCount && GS_FBP_QUADRO >= 0 && gsTargets[d->target].fbp == (uint32_t)GS_FBP_QUADRO
                   ? 0u : 1u + (d->target >= 0 && d->target < gsTargetCount ? gsTargets[d->target].fbp : 0x3FFu);
        /* The unit that is paired and moved is a PIECE: triangles that follow each other and share an edge (the two
           halves of a sprite or of a puff of smoke, a strip). Paired one triangle at a time, the halves of a quad
           found different partners and the quad came apart into wedges (seen in every explosion). */
        for (k = 0; k + 3 <= d->count && count < INTERP_MAX_PRIMS;) {
            uint32_t tris = 1;
            while (k + (tris + 1) * 3 <= d->count && tris < INTERP_PIECE_MAX) {
                const Vtx *a = &gsVerts[d->first + k + (tris - 1) * 3], *b = a + 3;
                int shared = 0, x, y;
                for (x = 0; x < 3; x++) {
                    for (y = 0; y < 3; y++) {
                        if (a[x].x == b[y].x && a[x].y == b[y].y) {
                            shared++;
                            break;
                        }
                    }
                }
                if (shared < 2) {
                    break;
                }
                tris++;
            }
            out[count].view = INTERP_SCISSOR_ID(d);
            out[count].sig = ((uint32_t)d->tex * 2654435761u) ^ ((uint32_t)d->pipeline * 40503u) ^ (role * 0x9E3779B1u) ^ (tris * 0x85EBCA6Bu) ^ (out[count].view * 0xC2B2AE35u);
            out[count].kind = ((uint32_t)d->tex * 2654435761u) ^ ((uint32_t)d->pipeline * 40503u) ^ (role * 0x9E3779B1u) ^ (out[count].view * 0xC2B2AE35u);
            out[count].base = ((uint32_t)d->pipeline * 40503u) ^ (role * 0x9E3779B1u) ^ (out[count].view * 0xC2B2AE35u);
            out[count].first = d->first + k;
            out[count].flat2d = d->misc[3] != 0.0f;
            out[count].tris = (uint8_t)tris;
            count++;
            k += tris * 3;
        }
    }
    qsort(out, count, sizeof(InterpPrim), interp_prim_cmp);
    return count;
}

/* Which kinds of piece stand still in the world, asked corner by corner and once a tick: a kind does if most of a
   sample of its corners, taken back by the camera's change, lie on corners of the same kind in the previous picture.
   (Asked piece by piece it missed what is cut into pieces differently in every picture: the sheets of a waterfall,
   long strips that are cut at the screen's edge. Their pieces were paired by nearness with other parts of the
   sheet and the fall was pinched or grew a wedge in the in-between pictures.) */
#define INTERP_MAX_KINDS 512
static struct { uint32_t kind, count, seen, tested, landed; uint8_t flat, isStatic; } sInterpKinds[INTERP_MAX_KINDS];
static uint32_t sInterpKindCount;
static uint32_t *sInterpPrevByKind;

static int interp_bykind_cmp(const void *a, const void *b) {
    uint32_t x = sInterpPrevPrims[*(const uint32_t *)a].kind, y = sInterpPrevPrims[*(const uint32_t *)b].kind;
    return x < y ? -1 : x > y;
}

static int interp_kind_find(uint32_t kind, int add) {
    uint32_t k;

    for (k = 0; k < sInterpKindCount; k++) {
        if (sInterpKinds[k].kind == kind) {
            return (int)k;
        }
    }
    if (!add || sInterpKindCount == INTERP_MAX_KINDS) {
        return -1;
    }
    memset(&sInterpKinds[sInterpKindCount], 0, sizeof(sInterpKinds[0]));
    sInterpKinds[sInterpKindCount].kind = kind;
    return (int)sInterpKindCount++;
}

/* A surface whose texture is another one this tick (a waterfall's water is a few pictures shown in turn; a texture
   put into GS memory again) is a kind that was not there a tick ago, and the kind it was is gone. Nothing of it was
   found in the previous picture then, so all of it stayed where this tick has it while the scenery around it was
   drawn part of the way: a distant waterfall a camera's step to the side for one in-between picture in about
   twenty-five (found by the user, on a video of his screen). The previous picture's pieces of the kind that is
   gone are given the new kind's name, where the two are drawn the same way but for the texture. */
static void interp_kinds_follow(void) {
    enum { MAXK = 512 };
    static uint32_t ck[MAXK], cb[MAXK], pk[MAXK], pb[MAXK];
    uint32_t nc = 0, np = 0, i, j, changed = 0;

    for (i = 0; i < sInterpPrimCount; i++) {
        for (j = 0; j < nc && ck[j] != sInterpPrims[i].kind; j++) {
        }
        if (j == nc && nc < MAXK) {
            ck[nc] = sInterpPrims[i].kind;
            cb[nc++] = sInterpPrims[i].base;
        }
    }
    for (i = 0; i < sInterpPrevPrimCount; i++) {
        for (j = 0; j < np && pk[j] != sInterpPrevPrims[i].kind; j++) {
        }
        if (j == np && np < MAXK) {
            pk[np] = sInterpPrevPrims[i].kind;
            pb[np++] = sInterpPrevPrims[i].base;
        }
    }
    for (i = 0; i < nc; i++) {
        uint32_t take = np, a;
        for (j = 0; j < np && pk[j] != ck[i]; j++) {
        }
        if (j < np) {
            continue; /* it was there */
        }
        for (j = 0; j < np; j++) { /* one that is gone, drawn the same way; only if there is exactly one such */
            if (pb[j] != cb[i]) {
                continue;
            }
            for (a = 0; a < nc && ck[a] != pk[j]; a++) {
            }
            if (a < nc) {
                continue; /* (still there) */
            }
            if (take != np) {
                take = np + 1;
                break;
            }
            take = j;
        }
        if (take < np) {
            for (a = 0; a < sInterpPrevPrimCount; a++) {
                if (sInterpPrevPrims[a].kind == pk[take]) {
                    sInterpPrevPrims[a].kind = ck[i];
                    sInterpPrevPrims[a].sig = ck[i] ^ ((uint32_t)sInterpPrevPrims[a].tris * 0x85EBCA6Bu);
                }
            }
            pk[take] = ck[i];
            changed = 1;
        }
    }
    if (changed) {
        qsort(sInterpPrevPrims, sInterpPrevPrimCount, sizeof(InterpPrim), interp_prim_cmp);
    }
}

static void interp_static_kinds(void) {
    uint32_t i, j;

    sInterpKindCount = 0;
    if (sInterpPrevPrimCount == 0) {
        return;
    }
    if (sInterpPrevByKind == NULL) {
        sInterpPrevByKind = malloc(INTERP_MAX_PRIMS * sizeof(uint32_t));
    }
    for (i = 0; i < sInterpPrevPrimCount; i++) {
        sInterpPrevByKind[i] = i;
    }
    qsort(sInterpPrevByKind, sInterpPrevPrimCount, sizeof(uint32_t), interp_bykind_cmp);
    for (i = 0; i < sInterpPrimCount; i++) {
        int e = interp_kind_find(sInterpPrims[i].kind, 1);
        if (e >= 0) {
            sInterpKinds[e].count++;
            sInterpKinds[e].flat |= sInterpPrims[i].flat2d;
        }
    }
    for (i = 0; i < sInterpPrimCount; i++) {
        const InterpPrim *c = &sInterpPrims[i];
        int e = interp_kind_find(c->kind, 0), k, nv = c->tris * 3;
        uint32_t stride, a, b;
        if (e < 0 || sInterpKinds[e].flat) {
            continue;
        }
        if (!interp_view_select(c->view) || !sInterpHaveD) { /* (its view's camera; none, or a cut there: not asked) */
            continue;
        }
        stride = sInterpKinds[e].count / 16 + 1;
        if (sInterpKinds[e].seen++ % stride != 0) {
            continue;
        }
        /* the previous picture's pieces of the kind: a range of the list sorted by kind */
        a = 0;
        b = sInterpPrevPrimCount;
        while (a < b) {
            uint32_t m = (a + b) / 2;
            if (sInterpPrevPrims[sInterpPrevByKind[m]].kind < c->kind) { a = m + 1; } else { b = m; }
        }
        for (k = 0; k < nv; k += 2) { /* (every other corner) */
            const Vtx *cv = &gsVerts[c->first + k];
            float px, py, pz;
            int found = 0;
            if (!interp_reproject(cv, &px, &py, &pz)) {
                continue;
            }
            sInterpKinds[e].tested++;
            for (j = a; j < sInterpPrevPrimCount && !found; j++) {
                const InterpPrim *q = &sInterpPrevPrims[sInterpPrevByKind[j]];
                const Vtx *pv = &sInterpPrevVerts[q->first];
                int m, n2 = q->tris * 3;
                if (q->kind != c->kind) {
                    break;
                }
                for (m = 0; m < n2; m++) {
                    if (fabsf(pv[m].x - px) <= 1.0f && fabsf(pv[m].y - py) <= 1.0f) {
                        found = 1;
                        break;
                    }
                }
            }
            sInterpKinds[e].landed += found;
        }
    }
    for (i = 0; i < sInterpKindCount; i++) {
        sInterpKinds[i].isStatic = sInterpKinds[i].tested >= 2 && sInterpKinds[i].landed * 10 >= sInterpKinds[i].tested * 6;
    }
}

/* ---- the wall at the edge of the map in an in-between picture ------------------------------------------------
 * The wall is not scenery: the game builds it anew every tick as a patch of 6 x 4 points on the map's cylinder,
 * centred on the fighter's bearing and height (EftBound_BuildWall), with a texture that is laid out in the world
 * and scrolls, and cuts its triangles off at the edges of the view before the GS gets them. As pieces moved by the
 * camera's change it tore: the patch travels with the fighter, and its cut pieces are different ones every tick
 * (two attempts on the pieces, "none moves if one cannot" and "all move if most can", both looked worse). So the
 * game hands over the patch itself (Port_WallMesh), and an in-between picture gets the patch part of the way
 * between the two ticks' (points, texture coordinates, colours), seen by the camera part of its way: the tick's
 * own wall triangles are taken out of that picture and these put in their place.
 * The points go through the tick's own world-to-screen matrix and then the camera's change for the part of the
 * way (sInterpDt), which is how every other piece of scenery gets there. Only the plane in front of the eye is
 * cut here; the screen's edges are the GPU's. */
static struct { uint32_t draw, first, count; } sWallPatch[WALL_MAX];
static int sWallPatches;

typedef struct WallPt { float p[4], s, t, col[4]; } WallPt;

static void wall_lerp_pt(WallPt *o, const WallPt *a, const WallPt *b, float k) {
    int i;
    for (i = 0; i < 4; i++) {
        o->p[i] = a->p[i] + (b->p[i] - a->p[i]) * k;
        o->col[i] = a->col[i] + (b->col[i] - a->col[i]) * k;
    }
    o->s = a->s + (b->s - a->s) * k;
    o->t = a->t + (b->t - a->t) * k;
}

/* One triangle of the patch (already at its part of the way, in the world): through the matrices, cut at the eye's
   plane, written as up to two triangles. Returns the vertices written. */
static uint32_t wall_tri(Vtx *out, uint32_t room, const WallMesh *m, const WallPt *w3, float wNear, const float *Dt, float zBias) {
    WallPt in[3], poly[9];
    int i, k, n = 0;
    uint32_t made = 0;
    float fs = (float)(int)w3[0].s, ft = (float)(int)w3[0].t; /* (the game takes the first corner's whole repeats off all three) */

    for (i = 0; i < 3; i++) {
        float c[4];
        in[i] = w3[i];
        in[i].s -= fs;
        in[i].t -= ft;
        for (k = 0; k < 4; k++) {
            c[k] = m->S[k] * w3[i].p[0] + m->S[4 + k] * w3[i].p[1] + m->S[8 + k] * w3[i].p[2] + m->S[12 + k];
        }
        for (k = 0; k < 4; k++) {
            in[i].p[k] = Dt[k] * c[0] + Dt[4 + k] * c[1] + Dt[8 + k] * c[2] + Dt[12 + k] * c[3];
        }
    }
    /* Cut as the game cuts it (EftGfx_DrawPolyScaledZ: five planes, before the division): at the eye's plane and
       at the edges of the view with its margin (seen in what reaches the GS: x from -29.69 to 541.69, y from -26
       to 474). Not only for the eye's plane: the GS shades a triangle straight across the screen, so where the
       corners are decides the colours in between. Left whole, with corners far outside, the wall came out a
       little brighter towards the top than the game's own (the test BT3_INTERP_WALLTEST showed it). */
    n = 3;
    memcpy(poly, in, sizeof(in));
    for (k = 0; k < 5 && n >= 3; k++) {
        WallPt next[9];
        float dist[9];
        int m2 = 0;
        for (i = 0; i < n; i++) {
            const float *q = poly[i].p;
            dist[i] = k == 0 ? q[3] - wNear :
                      k == 1 ? q[0] - (sInterpOffX - 29.69f) * q[3] :
                      k == 2 ? (sInterpOffX + 541.69f) * q[3] - q[0] :
                      k == 3 ? q[1] - (sInterpOffY - 26.0f) * q[3] : (sInterpOffY + 474.0f) * q[3] - q[1];
        }
        for (i = 0; i < n; i++) {
            int j = (i + 1) % n;
            if (dist[i] >= 0.0f) {
                next[m2++] = poly[i];
            }
            if ((dist[i] >= 0.0f) != (dist[j] >= 0.0f)) {
                wall_lerp_pt(&next[m2++], &poly[i], &poly[j], dist[i] / (dist[i] - dist[j]));
            }
        }
        n = m2;
        memcpy(poly, next, sizeof(WallPt) * (size_t)n);
    }
    for (i = 2; i < n && made + 3 <= room; i++) {
#ifdef PORT_BIG_ENDIAN
        const WallPt *tri[3];
        tri[0] = &poly[0]; tri[1] = &poly[i - 1]; tri[2] = &poly[i];
#else
        const WallPt *tri[3] = {&poly[0], &poly[i - 1], &poly[i]};
#endif
        for (k = 0; k < 3; k++) {
            const WallPt *v = tri[k];
            Vtx *o = &out[made++];
            float q = 1.0f / v->p[3], z = v->p[2] * q;
            int ch;
            uint8_t bytes[4];
            z += zBias + (float)GS_Z_LEAD; /* (the lead every piece the game transforms itself has: put()) */
            z = z < 0.0f ? 0.0f : z > sInterpZMax - 1.0f ? sInterpZMax - 1.0f : z;
            for (ch = 0; ch < 4; ch++) {
                float cc = v->col[ch] < 0.0f ? 0.0f : v->col[ch] > 255.0f ? 255.0f : v->col[ch];
                bytes[ch] = (uint8_t)cc;
            }
            o->x = v->p[0] * q - sInterpOffX;
            o->y = v->p[1] * q - sInterpOffY;
            o->z = (floorf(z) + 0.5f) / sInterpZMax;
            o->s = v->s * q * sWallUs;
            o->t = v->t * q * sWallVs;
            o->q = q;
            o->r = bytes[0]; o->g = bytes[1]; o->b = bytes[2]; o->a = bytes[3];
        }
    }
    return made;
}

static void interp_wall_restore(void) {
    while (sWallPatches > 0) {
        sWallPatches--;
        gsDraws[sWallPatch[sWallPatches].draw].first = sWallPatch[sWallPatches].first;
        gsDraws[sWallPatch[sWallPatches].draw].count = sWallPatch[sWallPatches].count;
    }
    /* (not the vertex count: the back end has emptied the lists, and the tick's own counts are put back for its
       real picture by interp_counts_restore; a count left here read as "the game has drawn already" and the tick's
       real picture and its being remembered were dropped) */
}

static void interp_wall_into(float t, Vtx *buf, int test);

static void interp_wall(float t) {
    interp_wall_into(t, sInterpBlendVerts, getenv("BT3_INTERP_WALLTEST") != NULL);
}

/* The tick's real picture, while in-between pictures are shown: its wall drawn the same way, at the tick itself. */
static void interp_wall_real(void) {
    if (getenv("BT3_INTERP_WALLGAME") == NULL) { /* (the switch: the game's own triangles in the real picture, to compare) */
        interp_wall_into(1.0f, gsVerts, 1);
    }
}

static void interp_wall_into(float t, Vtx *buf, int test) {
    static const float kSame[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    /* BT3_INTERP_WALLTEST=1 (with BT3_INTERP_ONLY): the patch as it is at the tick itself, seen by the tick's own
       camera. The picture must then be the game's own picture of the tick: the test that what is drawn here is
       what the game draws. */
    const float *Dt = test ? kSame : sInterpDt;
    uint32_t ids[4], n;
    int idx0[4], nids = 0, k, i;

    if (test) {
        t = 1.0f;
    }

    sWallPatches = 0;
    if (getenv("BT3_INTERP_WALLLOG") != NULL && sWallSeq != 0) {
        uint32_t wd = 0, wv = 0;
        for (n = 0; n < gsDrawCount; n++) {
            if (gsDraws[n].wall) { wd++; wv += gsDraws[n].count; }
        }
        fprintf(stderr, "wall: frame %u: %d patches handed over so far, %u draws with %u vertices are the wall's (tex0 %llx)\n", gGsFrame, (int)sWallSeq, wd, wv, (unsigned long long)sWallTex0);
    }
    if (sWallSeq == 0 || getenv("BT3_INTERP_NOWALL") != NULL) {
        return;
    }
    for (n = 0; n < gsDrawCount; n++) { /* the views the wall is drawn in, the left one first */
        const GsDraw *d = &gsDraws[n];
        uint32_t id;
        if (!d->wall || d->vu || d->native || d->count < 3) {
            continue;
        }
        id = INTERP_SCISSOR_ID(d);
        for (k = 0; k < nids && ids[k] != id; k++) {
        }
        if (k == nids && nids < 4) {
            for (i = nids; i > 0 && gsDraws[idx0[i - 1]].scissor[0] > d->scissor[0]; i--) {
                ids[i] = ids[i - 1];
                idx0[i] = idx0[i - 1];
            }
            ids[i] = id;
            idx0[i] = (int)n;
            nids++;
        }
    }
    for (k = 0; k < nids; k++) {
        Vtx *out = &buf[gsVertCount];
        uint32_t room = MAX_VERTS - gsVertCount, made = 0;
        float wNear = 0.0f;
        int mi, first = -1, used = 0;

        if (!interp_view_select(ids[k]) || (!sInterpHaveDt && !test)) {
            continue; /* a cut, or no camera known: the wall stays this tick's */
        }
        for (n = 0; n < gsDrawCount; n++) { /* how near the game lets it come to the eye: the nearest corner it drew */
            const GsDraw *d = &gsDraws[n];
            uint32_t j;
            if (d->wall && !d->vu && !d->native && INTERP_SCISSOR_ID(d) == ids[k]) {
                for (j = 0; j < d->count; j++) {
                    float w = gsVerts[d->first + j].q > 0.0f ? 1.0f / gsVerts[d->first + j].q : 0.0f;
                    if (w > 0.0f && (wNear == 0.0f || w < wNear)) {
                        wNear = w;
                    }
                }
            }
        }
        if (!(wNear > 0.0f)) {
            continue;
        }
        for (mi = 0; mi < WALL_RING && mi < (int)sWallSeq; mi++) { /* from the newest back */
            const WallMesh *m = &sWallRing[(sWallSeq - 1 - (uint32_t)mi) % WALL_RING], *p = m;
            float cam[3];
            int q, c, pi;
            /* The game hands the patch over once per camera it draws for (both, in a two-player battle, also when
               only one view is shown): this picture's are those with the matrix its scenery is drawn with. Each
               once (the newest). */
            for (pi = 0; pi < (int)nscreens && memcmp(screens[pi], m->S, sizeof(m->S)) != 0; pi++) {
            }
            if (pi == (int)nscreens) {
                continue;
            }
            for (pi = 0; pi < mi; pi++) {
                const WallMesh *o = &sWallRing[(sWallSeq - 1 - (uint32_t)pi) % WALL_RING];
                if (o->key == m->key && o->culled == m->culled && memcmp(o->S, m->S, sizeof(m->S)) == 0) {
                    break;
                }
            }
            if (pi < mi) {
                continue;
            }
            used++;
            /* the same patch a tick before: the one handed over last before this one for the same camera */
            for (pi = mi + 1; pi < WALL_RING && pi < (int)sWallSeq; pi++) {
                const WallMesh *o = &sWallRing[(sWallSeq - 1 - (uint32_t)pi) % WALL_RING];
                if (o->key == m->key && o->second == m->second && o->culled == m->culled) {
                    p = o;
                    break;
                }
            }
            for (c = 0; c < 3; c++) {
                cam[c] = p->cam[c] + (m->cam[c] - p->cam[c]) * t;
            }
            for (q = 0; q < m->nq; q++) {
                WallPt w[4];
                int j;
                for (j = 0; j < 4; j++) {
                    int vi = m->idx[q][j];
                    const float *a, *b;
                    float as, at;
                    if (vi < 0 || vi >= 24) {
                        break;
                    }
                    a = p->v[vi];
                    b = m->v[vi];
                    as = a[8];
                    at = a[9];
                    /* (the texture's scroll starts again at a whole repeat: the same place, one further) */
                    if (b[8] - as > 0.5f) { as += 1.0f; } else if (b[8] - as < -0.5f) { as -= 1.0f; }
                    if (b[9] - at > 0.5f) { at += 1.0f; } else if (b[9] - at < -0.5f) { at -= 1.0f; }
                    for (c = 0; c < 3; c++) {
                        w[j].p[c] = a[c] + (b[c] - a[c]) * t;
                    }
                    w[j].p[3] = 1.0f;
                    w[j].s = as + (b[8] - as) * t;
                    w[j].t = at + (b[9] - at) * t;
                    for (c = 0; c < 4; c++) {
                        w[j].col[c] = a[12 + c] + (b[12 + c] - a[12 + c]) * t;
                    }
                }
                if (j < 4) {
                    continue;
                }
                if (m->culled) { /* only the quads that face the camera, as the game decides it */
                    float e1[3], e2[3], nrm[3], dv[3];
                    for (c = 0; c < 3; c++) {
                        e1[c] = w[1].p[c] - w[0].p[c];
                        e2[c] = w[2].p[c] - w[1].p[c];
                        dv[c] = w[1].p[c] - cam[c];
                    }
                    nrm[0] = e2[1] * e1[2] - e2[2] * e1[1];
                    nrm[1] = e2[2] * e1[0] - e2[0] * e1[2];
                    nrm[2] = e2[0] * e1[1] - e2[1] * e1[0];
                    if (!(nrm[0] * dv[0] + nrm[1] * dv[1] + nrm[2] * dv[2] < 0.0f)) {
                        continue;
                    }
                }
                {
#ifdef PORT_BIG_ENDIAN
                    WallPt ta[3], tb[3];
#else
                    WallPt ta[3] = {w[0], w[1], w[2]}, tb[3] = {w[2], w[1], w[3]};
#endif
                    /* Two fighters at the same stretch of the wall: two patches in one surface. In the game, which
                       of them a pixel shows over the other falls to the last bit of its depth, triangle by triangle;
                       drawn here the bits fall differently and the wall changed its shade in triangles from the real
                       picture to the in-between one. So each patch is drawn a few depth steps in front of the one
                       before it (every later one is then drawn over the earlier, everywhere), and the tick's real
                       picture gets the wall drawn this way too (interp_wall_real), so that the pictures agree. */
#ifdef PORT_BIG_ENDIAN
                    /* O cl C89 exige constantes no inicializador de um vetor. */
                    ta[0] = w[0]; ta[1] = w[1]; ta[2] = w[2];
                    tb[0] = w[2]; tb[1] = w[1]; tb[2] = w[3];
#endif
                    made += wall_tri(out + made, room - made, m, ta, wNear, Dt, 4.0f * (float)(WALL_RING - mi));
                    made += wall_tri(out + made, room - made, m, tb, wNear, Dt, 4.0f * (float)(WALL_RING - mi));
                }
            }
        }
        if (getenv("BT3_INTERP_WALLLOG") != NULL) {
            fprintf(stderr, "wall: frame %u view %d of %d: %d patches are this view's, %u vertices made, nearest w %.2f\n", gGsFrame, k, nids, used, made, wNear);
        }
        if (used == 0) {
            continue; /* none of the patches is this view's: its wall stays this tick's */
        }
        /* the tick's own wall triangles of this view give way: the first of its draws takes the new ones, the
           others (and the first, if there is nothing to show) are drawn as nothing */
        for (n = 0; n < gsDrawCount; n++) {
            GsDraw *d = &gsDraws[n];
            uint32_t j;
            if (!d->wall || d->vu || d->native || d->count < 3 || INTERP_SCISSOR_ID(d) != ids[k]) {
                continue;
            }
            if (first < 0 && made > 0 && sWallPatches < WALL_MAX) {
                first = (int)n;
                sWallPatch[sWallPatches].draw = n;
                sWallPatch[sWallPatches].first = d->first;
                sWallPatch[sWallPatches].count = d->count;
                sWallPatches++;
                d->first = gsVertCount;
                d->count = made;
                gsVertCount += made;
                continue;
            }
            for (j = 1; j < d->count; j++) {
                buf[d->first + j] = buf[d->first];
            }
        }
    }
}

static void interp_build_verts(float t) {
    uint32_t i, lo = 0;
    int staticKind = 0;
    static unsigned forFrame = ~0u;

    if (forFrame != gGsFrame) {
        forFrame = gGsFrame;
        interp_kinds_follow();
        interp_static_kinds();
    }

    memcpy(sInterpBlendVerts, gsVerts, gsVertCount * sizeof(Vtx));
    memset(sInterpPrimUsed, 0, sInterpPrevPrimCount);
    for (i = 0; i < sInterpPrimCount;) {
        uint32_t sig = sInterpPrims[i].sig, end = i, pEnd, r;

        while (end < sInterpPrimCount && sInterpPrims[end].sig == sig) { end++; }
        while (lo < sInterpPrevPrimCount && sInterpPrevPrims[lo].sig < sig) { lo++; }
        pEnd = lo;
        while (pEnd < sInterpPrevPrimCount && sInterpPrevPrims[pEnd].sig == sig) { pEnd++; }
        if (!interp_view_select(sInterpPrims[i].view)) { /* a cut in this piece's view: it stays this picture's */
            i = end;
            lo = pEnd;
            continue;
        }
        gInterpTris += end - i;
        /* Is this kind of piece something that stands still in the world (the translucent wall at the edge of the
           map, drawn as a grid of like tiles; marks on the ground)? Then every piece of it goes by the camera's
           change, exactly. (Paired by nearness, a tile of the wall found its neighbour, and as the tiles shown
           change with where the fighters are, parts of the wall stood a tile off in the in-between pictures: a break
           across it that came and went.) It is known by this: taken back by the camera's change, the pieces land
           on pieces of the previous picture, corner for corner. Only asked while the camera moves: when it stands,
           everything would pass. */
        staticKind = 0;
        if (pEnd > lo && !sInterpPrims[i].flat2d && sInterpHaveD) { /* (also while the camera stands: what lands then did not move) */
            uint32_t stepS = (end - i) / 24 ? (end - i) / 24 : 1, tested = 0, okS = 0, rs, j;
            for (rs = 0; rs < end - i; rs += stepS) {
                const InterpPrim *c = &sInterpPrims[i + rs];
                const Vtx *cv = &gsVerts[c->first];
                float px[INTERP_PIECE_MAX * 3], py[INTERP_PIECE_MAX * 3], pz;
                int k, nv = c->tris * 3, can = 1, found = 0;
                for (k = 0; k < nv && can; k++) {
                    can = interp_reproject(&cv[k], &px[k], &py[k], &pz);
                }
                if (!can) {
                    continue;
                }
                tested++;
                for (j = lo; j < pEnd && !found; j++) {
                    const Vtx *pv = &sInterpPrevVerts[sInterpPrevPrims[j].first];
                    for (k = 0; k < nv; k++) {
                        if (fabsf(pv[k].x - px[k]) > 1.0f || fabsf(pv[k].y - py[k]) > 1.0f) {
                            break;
                        }
                    }
                    found = k == nv;
                }
                okS += found;
            }
            /* (half of them is enough: the tiles of the wall that are shown change from picture to picture, and
               the new ones have nothing to land on) */
            staticKind = okS >= 1 && okS * 2 >= tested;
            if (getenv("BT3_INTERP_DUMP") != NULL && (int)gGsFrame == atoi(getenv("BT3_INTERP_DUMP"))) {
                const InterpPrim *c = &sInterpPrims[i];
                const Vtx *cv = &gsVerts[c->first];
                float bx = 0.0f, by = 0.0f, bz = 0.0f, bd = 1e9f;
                int can = interp_reproject(&cv[0], &bx, &by, &bz);
                for (j = lo; j < pEnd; j++) {
                    const Vtx *pv = &sInterpPrevVerts[sInterpPrevPrims[j].first];
                    float dd = fabsf(pv[0].x - bx) + fabsf(pv[0].y - by);
                    if (dd < bd) { bd = dd; }
                }
                fprintf(stderr, "kind %08x tris %d: %u now, %u before; tested %u, landed %u; first corner %.1f,%.1f q %.5f -> by the camera %.1f,%.1f (%d), nearest first corner before %.1f away\n", c->kind, c->tris, end - i, pEnd - lo, tested, okS,
                        cv[0].x, cv[0].y, cv[0].q, bx, by, can, bd);
            }
        }
        {
            int e = interp_kind_find(sInterpPrims[i].kind, 0);
            int byCorners = e >= 0 && sInterpKinds[e].isStatic;
            if (getenv("BT3_INTERP_DUMP") != NULL && (int)gGsFrame == atoi(getenv("BT3_INTERP_DUMP")) && e >= 0) {
                fprintf(stderr, "  kind %08x by corners: %u pieces, %u corners tested, %u landed -> %d (by pieces %d)\n", sInterpPrims[i].kind, sInterpKinds[e].count, sInterpKinds[e].tested, sInterpKinds[e].landed, byCorners, staticKind);
            }
            if (byCorners && !staticKind) {
                /* all of them, also those with nothing like them before */
                uint32_t r3;
                sInterpTrust = 1;
                for (r3 = 0; r3 < end - i; r3++) {
                    if (interp_piece_camera(&sInterpPrims[i + r3], t)) {
                        gInterpTrisCamera++;
                        gInterpStatic++;
                    }
                }
                sInterpTrust = 0;
                i = end;
                lo = pEnd;
                continue;
            }
        }
        if (pEnd == lo) {
            gInterpWhy[0] += end - i;
            for (r = 0; sInterpHaveD && r < end - i; r++) {
                if (!sInterpPrims[i + r].flat2d && interp_piece_camera(&sInterpPrims[i + r], t)) {
                    gInterpTrisCamera++;
                }
            }
        }
        for (r = 0; pEnd > lo && r < end - i; r++) {
            const InterpPrim *c = &sInterpPrims[i + r];
            const Vtx *cv = &gsVerts[c->first];
            /* the same place in the previous run, counted from the nearer end (births and deaths happen at one) */
            uint32_t n = end - i, m = pEnd - lo;
            uint32_t at = r < n / 2 || n > m + r ? (r < m ? r : m - 1) : m - (n - r);
            uint32_t from = at > INTERP_WINDOW ? at - INTERP_WINDOW : 0, to = at + INTERP_WINDOW + 1 < m ? at + INTERP_WINDOW + 1 : m, j;
            int best = -1, k, sawFar = 0, sawUv = 0, nv = c->tris * 3, big = 0;
            float bestD = 0.0f, ex[INTERP_PIECE_MAX * 3], ey[INTERP_PIECE_MAX * 3];

            if (staticKind) {
                sInterpTrust = 1;
                if (interp_piece_camera(c, t)) {
                    gInterpTrisCamera++;
                    gInterpStatic++;
                }
                sInterpTrust = 0;
                continue;
            }

            /* Big pieces and pieces cut off at the edge of the screen are scenery the game transforms itself (the
               sky's panels): cut differently every picture, so "the nearest like piece" is another panel or another
               cut of it, and panels blended towards different partners leave streaks between them. They stand still
               in the world: the camera's change says exactly where each of their corners was. */
            if (!c->flat2d && sInterpHaveD) {
                float x0 = cv[0].x, x1 = x0, y0 = cv[0].y, y1 = y0;
                for (k = 1; k < nv; k++) {
                    if (cv[k].x < x0) { x0 = cv[k].x; } if (cv[k].x > x1) { x1 = cv[k].x; }
                    if (cv[k].y < y0) { y0 = cv[k].y; } if (cv[k].y > y1) { y1 = cv[k].y; }
                }
                if (x0 < -8.0f || y0 < -8.0f || x1 > 520.0f || y1 > 456.0f || (x1 - x0) * (y1 - y0) > 6000.0f) {
                    int okc = interp_piece_camera(c, t);
                    if (getenv("BT3_INTERP_DUMP") != NULL && (int)gGsFrame == atoi(getenv("BT3_INTERP_DUMP"))) {
                        fprintf(stderr, "big piece kind %08x tris %d at %.0f,%.0f..%.0f,%.0f q %.5f..%.5f: by the camera %d\n", c->kind, c->tris, x0, y0, x1, y1, cv[0].q, cv[nv - 1].q, okc);
                    }
                    if (okc) {
                        gInterpTrisCamera++;
                        continue;
                    }
                }
            }

            /* How far a partner may be: with room for what the camera does to the picture (while it turns fast,
               everything is far on the screen, and nothing was blended). Not by taking the camera's change out of
               each corner: effects that belong to a fighter are in the fighters' projection, which that change does
               not fit. */
            {
                float bx0 = cv[0].x, bx1 = bx0, by0 = cv[0].y, by1 = by0;
                for (k = 0; k < nv; k++) {
                    ex[k] = cv[k].x;
                    ey[k] = cv[k].y;
                    if (cv[k].x < bx0) { bx0 = cv[k].x; } if (cv[k].x > bx1) { bx1 = cv[k].x; }
                    if (cv[k].y < by0) { by0 = cv[k].y; } if (cv[k].y > by1) { by1 = cv[k].y; }
                }
                big = (bx1 - bx0) * (by1 - by0) > 25000.0f;
            }
            for (j = from; j < to; j++) {
                const Vtx *pv;
                float d = 0.0f, far = 0.0f;
                if (sInterpPrimUsed[lo + j]) {
                    continue;
                }
                pv = &sInterpPrevVerts[sInterpPrevPrims[lo + j].first];
                if (!big) { /* (or the partner is such a sheet) */
                    float bx0 = pv[0].x, bx1 = bx0, by0 = pv[0].y, by1 = by0;
                    for (k = 1; k < nv; k++) {
                        if (pv[k].x < bx0) { bx0 = pv[k].x; } if (pv[k].x > bx1) { bx1 = pv[k].x; }
                        if (pv[k].y < by0) { by0 = pv[k].y; } if (pv[k].y > by1) { by1 = pv[k].y; }
                    }
                    if ((bx1 - bx0) * (by1 - by0) > 25000.0f) {
                        continue;
                    }
                }
                for (k = 0; k < nv; k++) {
                    float dx = fabsf(pv[k].x - ex[k]), dy = fabsf(pv[k].y - ey[k]);
                    d += dx + dy;
                    if (dx > far) { far = dx; }
                    if (dy > far) { far = dy; }
                }
                /* 2D art moves only a little or not at all: the digits of a number that changes are the same few
                   glyphs in new places, and the nearest "same glyph" is a different digit of the old number (the
                   damage counter lost digits in the in-between pictures) */
                /* A piece that covers a large part of the screen (a sheet of dust or a flash near the camera) is
                   blended only if it hardly moved: half way between two such sheets is a veil over everything. */
                if (far > (c->flat2d ? INTERP_FAR_2D : big ? 12.0f : INTERP_FAR + 1.5f * sInterpCamMove)) {
                    sawFar = 1;
                    continue;
                }
                if (c->flat2d && (fabsf(pv[0].s - cv[0].s) > 0.01f || fabsf(pv[0].t - cv[0].t) > 0.01f || fabsf(pv[2].s - cv[2].s) > 0.01f ||
                                  fabsf(pv[2].t - cv[2].t) > 0.01f)) {
                    sawUv = 1;
                    continue;
                }
                if (best < 0 || d < bestD) {
                    best = (int)j;
                    bestD = d;

                }
            }
            if (best >= 0 && bestD > 4.0f * (float)nv) {
                /* The partner must want this piece too: if another piece of this picture lies clearly nearer to it,
                   it is that one's, and this piece has none (a tile of the sea that came into view, or one cut off
                   at the screen's edge into another number of triangles: paired with a tile some way off, it stood
                   half way to it for one picture, a blue square on the beach). */
                const Vtx *pv = &sInterpPrevVerts[sInterpPrevPrims[lo + best].first];
                uint32_t n = end - i, r0 = r > INTERP_WINDOW ? r - INTERP_WINDOW : 0, r1 = r + INTERP_WINDOW + 1 < n ? r + INTERP_WINDOW + 1 : n, r2;
                for (r2 = r0; r2 < r1; r2++) {
                    const Vtx *ov2 = &gsVerts[sInterpPrims[i + r2].first];
                    float d2 = 0.0f;
                    if (r2 == r) {
                        continue;
                    }
                    for (k = 0; k < nv && d2 < bestD * 0.6f; k++) {
                        d2 += fabsf(pv[k].x - ov2[k].x) + fabsf(pv[k].y - ov2[k].y);
                    }
                    if (d2 < bestD * 0.6f) {
                        best = -1;
                        gInterpNotMutual++;
                        break;
                    }
                }
            }
            if (best >= 0) {
                const Vtx *pv = &sInterpPrevVerts[sInterpPrevPrims[lo + best].first];
                Vtx *ov = &sInterpBlendVerts[c->first];
                sInterpPrimUsed[lo + best] = 1;
                if (bestD != 0.0f && getenv("BT3_INTERP_DUMP") != NULL && (int)gGsFrame == atoi(getenv("BT3_INTERP_DUMP"))) {
                    float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f, px0 = 1e9f, px1 = -1e9f, py0 = 1e9f, py1 = -1e9f;
                    for (k = 0; k < nv; k++) {
                        if (cv[k].x < x0) { x0 = cv[k].x; } if (cv[k].x > x1) { x1 = cv[k].x; }
                        if (cv[k].y < y0) { y0 = cv[k].y; } if (cv[k].y > y1) { y1 = cv[k].y; }
                        if (pv[k].x < px0) { px0 = pv[k].x; } if (pv[k].x > px1) { px1 = pv[k].x; }
                        if (pv[k].y < py0) { py0 = pv[k].y; } if (pv[k].y > py1) { py1 = pv[k].y; }
                    }
                    fprintf(stderr, "piece sig %08x tris %d flat %d rank %u/%u<-%u/%u now %.0f,%.0f..%.0f,%.0f before %.0f,%.0f..%.0f,%.0f d %.0f\n", c->sig, c->tris, c->flat2d,
                            r, end - i, (unsigned)best, pEnd - lo, x0, y0, x1, y1, px0, py0, px1, py1, bestD);
                }
                bestD = 0.0f;
                for (k = 0; k < nv; k++) {
                    bestD += fabsf(pv[k].x - cv[k].x) + fabsf(pv[k].y - cv[k].y);
                }
                if (bestD != 0.0f) {
                    for (k = 0; k < nv; k++) {
                        ov[k].x = pv[k].x + (cv[k].x - pv[k].x) * t;
                        ov[k].y = pv[k].y + (cv[k].y - pv[k].y) * t;
                        ov[k].z = pv[k].z + (cv[k].z - pv[k].z) * t;
                        /* (the texture coordinates stay this picture's: a puff of an explosion shows another cell of
                           its animated texture every picture, and half way between two cells is a square of both) */
                    }
                    gInterpTrisBlended++;
                } else {
                    gInterpWhy[3]++;
                }
            } else {
                gInterpWhy[sawUv ? 2 : sawFar ? 1 : 4]++;
                /* no partner (new, or too fast): at least the camera's change is known */
                if (!c->flat2d && sInterpHaveD && interp_piece_camera(c, t)) {
                    gInterpTrisCamera++;
                }
            }
        }
        i = end;
        lo = pEnd;
    }
}

static void interp_remember(void) {
    {
        InterpPrim *swap = sInterpPrevPrims;
        sInterpPrevPrims = sInterpPrims;
        sInterpPrims = swap;
        sInterpPrevPrimCount = sInterpPrimCount;
        memcpy(sInterpPrevVerts, gsVerts, gsVertCount * sizeof(Vtx));
        sInterpPrevVertCount = gsVertCount;
    }
    memcpy(sInterpPrev, gsVuUni, gsVuUniCount * sizeof(Vu0Uniform));
    memcpy(sInterpPrevSig, sInterpSig, gsVuUniCount * sizeof(uint32_t));
    memcpy(sInterpPrevKind, sInterpKind, gsVuUniCount * sizeof(uint16_t));
    memcpy(sInterpPrevBlkView, sInterpBlkView, gsVuUniCount * sizeof(uint32_t));
    memcpy(sInterpPrevRep, sInterpRep, gsVuUniCount * sizeof(sInterpRep[0]));
    sInterpPrevCount = gsVuUniCount;
}

/* BT3_PRESENT_LOG=<file>: one line per picture shown: time in microseconds, kind (B in-between, R the real one
   after it, S a picture shown alone), the vertical blank count. For measuring how evenly the pictures come. */
static void interp_present_log(char kind) {
    static FILE *fp;
    static int tried;
    extern unsigned gPortVBlanks;

    if (!tried) {
        tried = 1;
        fp = getenv("BT3_PRESENT_LOG") != NULL ? fopen(getenv("BT3_PRESENT_LOG"), "w") : NULL;
    }
    if (fp != NULL) {
        fprintf(fp, "%llu %c %u\n", (unsigned long long)(gpu_now() / 1000ull), kind, gPortVBlanks);
    }
}

/* How many pictures a tick is shown as: 1 = the game's own (30 a second), 2 = one in-between picture (60), 4 = three
   (120), 8 = seven (240). The setting "interp" is 0..3. */
static int interp_steps(void) {
    return gsInterp <= 0 ? 1 : gsInterp == 1 ? 2 : gsInterp == 2 ? 4 : 8;
}

static void interp_counts_restore(void) {
    int i;

    gsVertCount = sInterpSaved.verts;
    gsVuVertCount = sInterpSaved.vuVerts;
    gsVuIdxCount = sInterpSaved.vuIdx;
    gsVuUniCount = sInterpSaved.vuUni;
    gsDrawCount = sInterpSaved.draws;
    gsAnchor = sInterpSaved.anchor;
    gsSkipped = sInterpSaved.skipped;
    gsNative = sInterpSaved.native;
    for (i = 0; i < gsTargetCount && i < MAX_TARGETS; i++) {
        gsTargets[i].draws = sInterpSaved.tdraws[i];
    }
}

/* A machine that cannot show the asked number of pictures in the time of a tick gets fewer of them, or none: each
   in-between picture costs what a real one does, so asking for more than fit made the whole game run slowly (on
   an integrated GPU at 8x and "240": a picture every 186 ms, the fight at an eighth of its speed), and every
   in-between picture, its faults included, then stood for that long. sInterpCostNs: what showing one picture
   takes, smoothed; sInterpCap: the most pictures a 33 ms tick may have now (8, 4, 2 or 1). */
static uint64_t sInterpCostNs;
static int sInterpCap = 8;

static void interp_cost(uint64_t ns) {
    static int said;
    int was = sInterpCap;

    {   /* Not the first pictures of a run: they create the pipelines and load what the first screens need, and
           took long enough on any machine to switch the in-between pictures off for a moment and say so (seen in
           the user's log on a fast graphics card: "shows a picture in 12.0 ms" at the logos). */
        static unsigned seen;
        if (seen < 300) {
            seen++;
            return;
        }
    }
    if (ns > 100000000ull) { /* (one long pause, a load or a stall, does not count for more than this) */
        ns = 100000000ull;
    }
    sInterpCostNs = sInterpCostNs == 0 ? ns : (sInterpCostNs * 7 + ns) / 8;
    if (getenv("BT3_INTERP_NOCAP") != NULL) {
        return;
    }
    /* down when the pictures take more than 70% of the tick (the rest is the game's own work), up again when one
       step more would take less than half of it */
    while (sInterpCap > 1 && sInterpCostNs * (uint64_t)sInterpCap > 33366700ull * 7 / 10) {
        sInterpCap /= 2;
    }
    if (sInterpCap == was && sInterpCap < 8 && sInterpCostNs * (uint64_t)sInterpCap * 2 < 33366700ull / 2) {
        sInterpCap *= 2;
    }
    if (sInterpCap < was && sInterpCap < interp_steps() && !said) {
        said = 1;
        fprintf(stderr, "bt3: smooth motion: this machine shows a picture in %.1f ms; fewer in-between pictures are shown while that lasts\n",
                (double)sInterpCostNs / 1000000.0);
    }
}

/* Shows picture `step` of the tick's sInterpSteps: the list replayed `step / steps` of the way from the previous
   tick; the last one is the tick itself. The recorded list has to be in place (interp_counts_restore). */
static void interp_show(int step) {
    if (step < sInterpSteps) {
        Vu0Uniform *real = gsVuUni;
        Vtx *realVerts = gsVerts;
        float t = getenv("BT3_INTERP_T") != NULL ? (float)atof(getenv("BT3_INTERP_T")) : (float)step / (float)sInterpSteps;

        if (step > 1) {
            interp_build(t, 0); /* (the first was built to decide whether the tick can be blended at all) */
        }
        if (getenv("BT3_INTERP_STEPLOG") != NULL) {
            fprintf(stderr, "step %d of %d, t %.3f, frame %u\n", step, sInterpSteps, t, gGsFrame);
        }
        if (getenv("BT3_INTERP_3D") == NULL) { /* (BT3_INTERP_3D=1: the vertex programs' draws only, as the first prototype) */
            interp_build_verts(t);
            interp_wall(t);
            gsVerts = sInterpBlendVerts;
        }
        gsVuUni = sInterpBlend;
#ifdef PORT_X360
        BACKEND_FRAME_END();
#else
        if (getenv("BT3_INTERP_REALONLY") == NULL) { /* (testing: only the ticks' real pictures are shown, numbered as without in-between pictures) */
            uint64_t t0 = gpu_now();
            sBackend->frameEnd();
            interp_cost(gpu_now() - t0);
        } else {
            gsVertCount = gsVuVertCount = gsVuIdxCount = gsVuUniCount = gsDrawCount = 0; /* (as the back end leaves them) */
        }
        interp_wall_restore();
#endif
        gsVuUni = real;
        gsVerts = realVerts;
        interp_present_log('B');
        gInterpShown++;
    } else {
        interp_remember(); /* (only now: the in-between pictures were built from the previous tick's copy) */
#ifdef PORT_X360
        BACKEND_FRAME_END();
#else
        interp_wall_real();
        {
            uint64_t t0 = gpu_now();
            sBackend->frameEnd();
            interp_cost(gpu_now() - t0);
        }
        interp_wall_restore();
#endif
        interp_present_log('R');
        scale_apply();
        menu_labels_apply();
    }
}

/* The tick's pictures after the first. They are due at even distances over the tick (33.4 ms / steps), counted from
   when the first was shown: that is when the game had finished computing the tick, a millisecond or two after a
   vertical blank, so "at the next blank" came too early (measured with one in-between picture: 15 ms after it, then
   18 ms to the next). Called from Port_VBlank before it waits for the blank (`ahead` = what may be waited for here:
   the pictures that fall before the blank) and after (those at it).
   all = 1: the game is back with a new tick: what is left is dropped, except the tick's real picture. */
void GsGpu_InterpPump(int ahead_ms, int all) {
    if (sInterpNext == 0 || sBackend == NULL) {
        return;
    }
    if (gsDrawCount != 0 || gsVertCount != 0 || gsVuUniCount != 0) {
        /* the game drew before the tick's pictures were shown: its new draws would be mixed into the kept list */
        static int said;
        if (!said) {
            said = 1;
            fprintf(stderr, "bt3: interp: draws recorded before the tick's pictures were shown; they are dropped\n");
        }
        sInterpNext = 0;
        return;
    }
    while (sInterpNext != 0) {
        uint64_t due = sInterpBlendShown + (uint64_t)(sInterpNext - 1) * (sInterpTickNs / (uint64_t)sInterpSteps), now = gpu_now();

        due = due > sInterpBlendTook ? due - sInterpBlendTook : 0; /* (replaying the list takes that long again) */
        if (all) {
            sInterpNext = sInterpSteps;
        } else if (getenv("BT3_UNCAPPED") == NULL) {
            if (ahead_ms < 0) {
                /* before a vertical blank: only a picture that is shown and done with before the blank is due,
                   so that the blank (the game's clock: input, sound) is never made late */
                extern int Port_VBlankUsLeft(void);
                uint64_t left = (uint64_t)Port_VBlankUsLeft() * 1000ull, wait = now < due ? due - now : 0;
                if (wait + sInterpBlendTook + 700000ull > left) {
                    return;
                }
            } else if (now < due && due - now > (uint64_t)ahead_ms * 1000000ull) {
                return; /* not yet: at the next blank */
            }
            if (now < due) {
                SDL_DelayPrecise(due - now);
            }
        }
        if (sInterpNext == sInterpSteps && getenv("BT3_INTERP_ONLY") != NULL) {
            sInterpNext = 0; /* testing: only in-between pictures are shown (so a screenshot holds one) */
            interp_counts_restore();
            interp_remember();
            gsVertCount = gsVuVertCount = gsVuIdxCount = gsVuUniCount = gsDrawCount = 0;
            return;
        }
        interp_counts_restore();
        {
            int step = sInterpNext;
            sInterpNext = step == sInterpSteps ? 0 : step + 1;
            interp_show(step);
        }
    }
}

void GsGpu_InterpFlush(void) { /* (the name Port_VBlank knew it by) */
    GsGpu_InterpPump(6, 0);
}

#ifdef BT3_GS_ESPERAS
/* (os acentos das mensagens vão por escape octal: o c89.py conta as posições do AST em caracteres e o clang em bytes, e
   um literal com acento desloca toda reescrita que vem depois no mesmo fonte; guia, seção 6) */
/* ------------------------------------------------------------------ (F5, etapa 8, degrau 2, etapa 3) a divisão
   BT3_GS_DESENHO=1 (só com BT3_GS_THREAD=1; recusada com BT3_INTERP): o frameEnd do backend sai
   da thread de gravação para uma terceira thread. Na entrega (desenho_entrega, no lugar do frameEnd), a gravação espera o
   desenho largar o retrato anterior, passa ao desenho o jogo de listas em que gravou o quadro, sem cópia, copia os campos
   pequenos do quadro para o retrato, liga o seu cleared, zera os contadores e segue com o quadro seguinte no outro jogo
   (sJogos, mais acima). Um quadro em voo só: o jogo para onde a gravação passa é o do retrato anterior, que o desenho
   acabou de largar. Os pedidos de soltar (texturas, a vaga de um alvo) vão numa fila que viaja com o retrato
   do quadro em que foram feitos: o desenho solta depois de ter desenhado esse quadro (o risco 4 do inventário,
   08-degrau2.md). O sPipes do backend não se copia: só cresce, e a entrega é a barreira.
   No 360 (etapa 4) a thread de desenho é a dona do dispositivo: o init do backend roda nela (a gravação espera), ociosa ela
   atende o pedido de memória da gravação (GsD3d_Ocioso) e, sem retrato há 50 ms, repete o último quadro (GsD3d_Repete, a
   Guide), e ao sair solta o dispositivo (GsD3d_Soltar). Enquanto a gravação monta o retrato (sEntregando) o desenho não
   repete: a entrega mexe no estado do desenho do backend, com ele parado. */
#ifdef PORT_X360
extern double gGsVu1Ms; /* gs_vu1.c (só no 360) */
#define VU1_MS gGsVu1Ms
#else
static double sVu1MsZero; /* (fora do 360 o gs_vu1.c não mede) */
#define VU1_MS sVu1MsZero
#endif
static GsQuadro sQuadroVivo;
const GsQuadro *gsQuadro = &sQuadroVivo;
static int sDividido;
static GsQuadro sRetrato;
static GsTarget sRetAlvos[MAX_TARGETS];
static GsSolta *sSoltas[2]; /* uma lista enche na gravação, a outra viaja com o retrato */
static uint32_t sSoltaN[2], sSoltaCap[2];
static int sSoltaPend;
static pthread_t sDesenho;
static pthread_mutex_t sDesLock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t sDesAcorda = PTHREAD_COND_INITIALIZER, sDesFeito = PTHREAD_COND_INITIALIZER;
static int sDesTem, sDesPara; /* sDesTem: 1 um retrato; no 360 também 2 repetindo o último quadro, 3 o init do backend */
#ifdef PORT_X360
static int sEntregando, sDesInitRes;
static volatile int sDesParaJa, sDesParado; /* a parada sem esperar (uma queda); a thread de desenho já saiu */
volatile int gGsDesenhoEstado; /* (o vigia) 0 sem a thread de desenho, 1 ociosa, 2 desenhando, 3 repetindo o último quadro, 4 no init */
extern void Port_GsDesenhoPartida(void); /* main360.cpp: processador e identidade da thread */
extern int GsD3d_Repete(void);           /* gs_d3d.cpp */
extern void GsD3d_Ocioso(void);          /* gs_d3d.cpp: o pedido de memória da gravação */
extern void GsD3d_Soltar(void);          /* gs_d3d.cpp: o dispositivo volta para a main */
extern int Port_X360CondEsperaMs(pthread_cond_t *c, pthread_mutex_t *m, unsigned ms); /* posix360.c: 1 se o tempo acabou */
#endif
static unsigned sEntregas, sSoltasPedidas;
/* (F5, etapa 8, BT3_VU1_DIRETO=1) A gravação grava os vértices e os índices da VU1 direto nos buffers do backend, em vez das
   listas do jogo que o frame_end do 360 copiava para o par de buffers da GPU (a "cópia da VU1", uns 3 ms por quadro pesado na
   thread de desenho, no caminho da imagem). VU_JOGOS jogos de buffers em rodízio, um por quadro gravado: o quadro s (vuSeq) grava
   no jogo s % VU_JOGOS; o desenho desenha dali, e o backend diz pelo vuFeito o maior s que a GPU acabou de ler. Antes de regravar
   um jogo, a gravação espera a GPU largar o quadro que o usou. Com três, o jogo do quadro que a gravação começa é o de três
   quadros atrás, e o desenho já acabou o frame_end do de dois atrás (a entrega esperou): a GPU teve pelo menos esse frame_end
   inteiro para acabar o de três atrás (a cópia de antes, com dois pares no começo do frame_end, esperava pelo mesmo quadro no
   mesmo instante, e não esperou nenhuma vez na etapa 6). A espera é da gravação, nunca do desenho; passado VU_ESPERA_MS, grava
   assim mesmo (contada: o quadro pode sair com vértices errados, mas nada trava). As constantes (gsVuUni) ficam nas listas, em
   memória com cache, e o backend as põe nos registradores do shader sem cópia. Só com a divisão: sem ela quem copia já é a
   própria gravação. */
#define VU_JOGOS 3
#ifdef BT3_GPU_FALSO
#define VU_ESPERA_MS 2000 /* (o desenho falso sob o qemu pode levar dezenas de ms por quadro: o limite não decide a prova) */
#else
#define VU_ESPERA_MS 100
#endif
static float *sVdV[VU_JOGOS];
static uint32_t *sVdI[VU_JOGOS];
static uint32_t sVdSeq, sVdSeqDe[VU_JOGOS]; /* o número do quadro em gravação; o do último gravado em cada jogo (0: nenhum) */
static int sVdJogo = -1;                    /* o jogo do quadro em gravação */
static unsigned sVdEsperas, sVdForcadas;
static uint64_t sVdEsperaNs, sVdEsperaPior;
static uint32_t sMaior[5]; /* desenhos, vértices de CPU, da VU, índices, constantes: o maior quadro entregue */
static uint64_t sCopiaNs, sCopiaPior;
#ifdef BT3_GPU_FALSO
static int sDesAtrasoUs = -1; /* BT3_GS_DESENHO_ATRASO_US: o desenho demora de propósito (teste, só nas builds --gpu) */
#endif

static void divisao_log(const char *msg) {
#ifdef PORT_X360
    extern void Diario_Escrever(const char *formato, ...);
    Diario_Escrever("gs: %s", msg);
#else
    fprintf(stderr, "gs: %s\n", msg);
#endif
}

/* sem a divisão: o quadro que o frameEnd lê são as listas vivas, com as contagens de agora */
static void backend_frame_end(void) {
    GsQuadro *q = &sQuadroVivo;
    q->draws = gsDraws;
    q->drawCount = gsDrawCount;
    q->verts = gsVerts;
    q->vertCount = gsVertCount;
    q->vuVerts = gsVuVerts;
    q->vuVertCount = gsVuVertCount;
    q->vuIdx = gsVuIdx;
    q->vuIdxCount = gsVuIdxCount;
    q->vuFaixa = sVuFaixa;
#ifdef GS_ALFA
    q->alfa = sAlfa[sJogo];
#endif
    q->vuUni = gsVuUni;
    q->vuUniCount = gsVuUniCount;
    q->targets = gsTargets;
    q->targetCount = gsTargetCount;
    q->quadro = gGsFrame;
    q->frame[0] = gGs.frame[0];
    q->frame[1] = gGs.frame[1];
    q->fbp = GS_FBP_QUADRO;
    q->anchor = gsAnchor;
    q->texCount = gsTexCount;
    q->skipped = gsSkipped;
    q->native = gsNative;
    q->vu1Ms = VU1_MS;
    q->soltas = NULL;
    q->soltaCount = 0;
    q->vivo = 1;
    q->dividido = 0;
    q->vuJogo = -1; /* (BT3_VU1_DIRETO só com a divisão) */
    q->vuSeq = 0;
    gsQuadro = q;
    sBackend->frameEnd();
}

static void solta_pede(GsTex tex, int alvo) {
    GsSolta *s;
    if (!sDividido) {
        if (alvo < 0) {
            sBackend->texDestroy(tex);
        } else {
            sBackend->targetDrop(alvo);
        }
        return;
    }
    if (alvo >= 0) {
        tex = sBackend->targetColor(alvo);
    }
    sBackend->soltaPede(tex, alvo);
    sSoltasPedidas++;
    if (sSoltaN[sSoltaPend] == sSoltaCap[sSoltaPend]) {
        uint32_t cap = sSoltaCap[sSoltaPend] != 0 ? sSoltaCap[sSoltaPend] * 2 : 1024;
        GsSolta *n = (GsSolta *)realloc(sSoltas[sSoltaPend], cap * sizeof(GsSolta));
        if (n == NULL) { /* sem memória para a fila: o desenho acaba o retrato em andamento (o único que pode usar o que
                            se solta: o quadro em gravação nunca pede o que ele mesmo usa) e solta-se já */
            GsDraw_DesenhoEspera();
            sBackend->solta(tex, alvo);
            return;
        }
        sSoltas[sSoltaPend] = n;
        sSoltaCap[sSoltaPend] = cap;
    }
    s = &sSoltas[sSoltaPend][sSoltaN[sSoltaPend]++];
    s->tex = tex;
    s->alvo = alvo;
    s->quadro = gGsFrame;
}

#if defined(PORT_BIG_ENDIAN) || defined(BT3_GPU_FALSO)
#ifdef GS_LOTES
#define GS_LOTE_MIN 64u
#include "../../x360/include/gs_lotes_grav.h"
#endif
#endif

static void *desenho_thread(void *arg) {
    uint32_t i;
    (void)arg;
#ifdef PORT_X360
    Port_GsDesenhoPartida();
#endif
    pthread_mutex_lock(&sDesLock);
    for (;;) {
#ifdef PORT_X360
        while (!sDesTem && !sDesPara && !sDesParaJa) {
            int repete;
            gGsDesenhoEstado = 1;
            Port_X360CondEsperaMs(&sDesAcorda, &sDesLock, 50);
            if (sDesTem || sDesPara || sDesParaJa) {
                continue;
            }
            repete = !sEntregando; /* (a entrega mexe no estado do desenho; o pedido de memória não) */
            if (repete) {
                sDesTem = 2;
            }
            pthread_mutex_unlock(&sDesLock);
            GsD3d_Ocioso();
            if (repete) {
                gGsDesenhoEstado = 3;
                GsD3d_Repete(); /* (só se passou de 50 ms sem apresentar) */
            }
            pthread_mutex_lock(&sDesLock);
            if (repete) {
                sDesTem = 0;
                pthread_cond_broadcast(&sDesFeito);
            }
        }
        if (sDesParaJa) {
            break;
        }
#else
        while (!sDesTem && !sDesPara) {
            pthread_cond_wait(&sDesAcorda, &sDesLock);
        }
#endif
        if (!sDesTem) {
            break;
        }
#ifdef PORT_X360
        if (sDesTem == 3) {
            gGsDesenhoEstado = 4;
            pthread_mutex_unlock(&sDesLock);
            sDesInitRes = sBackend->init();
            pthread_mutex_lock(&sDesLock);
            sDesTem = 0;
            pthread_cond_broadcast(&sDesFeito);
            continue;
        }
        gGsDesenhoEstado = 2;
#endif
        pthread_mutex_unlock(&sDesLock);
#ifdef BT3_GPU_FALSO
        if (sDesAtrasoUs > 0) { /* antes de desenhar: a gravação do quadro seguinte corre junto */
            struct timespec ts;
            ts.tv_sec = sDesAtrasoUs / 1000000;
            ts.tv_nsec = (long)(sDesAtrasoUs % 1000000) * 1000L;
            nanosleep(&ts, NULL);
        }
#endif
        gsQuadro = &sRetrato;
#if defined(PORT_BIG_ENDIAN) || defined(BT3_GPU_FALSO)
#ifdef GS_LOTES
        if (sDesTem == 4) {
            sBackend->lotesDesenha(&sLote, sLoteAte);
            pthread_mutex_lock(&sDesLock);
            sDesTem = 0;
            pthread_cond_broadcast(&sDesFeito);
            continue;
        }
#endif
#endif
        sBackend->frameEnd();
        for (i = 0; i < sRetrato.soltaCount; i++) {
            sBackend->solta(sRetrato.soltas[i].tex, sRetrato.soltas[i].alvo);
        }
#ifdef PORT_X360
        GsD3d_Ocioso(); /* (o que a gravação espera pode ter saído com este quadro) */
#endif
        pthread_mutex_lock(&sDesLock);
        sDesTem = 0;
        pthread_cond_broadcast(&sDesFeito);
    }
#ifdef PORT_X360
    sDesTem = 0; /* (na parada sem esperar, o retrato pendente fica sem desenho) */
    sDesParado = 1;
    gGsDesenhoEstado = 0;
    pthread_cond_broadcast(&sDesFeito);
    pthread_mutex_unlock(&sDesLock);
    GsD3d_Soltar(); /* o dispositivo volta para quem for usá-lo (a main) */
    return NULL;
#else
    pthread_mutex_unlock(&sDesLock);
    return NULL;
#endif
}

void GsDraw_DesenhoEspera(void) {
    if (!sDividido) {
        return;
    }
    pthread_mutex_lock(&sDesLock);
#ifdef PORT_X360
    while (sDesTem && !sDesParado) {
#else
    while (sDesTem) {
#endif
        pthread_cond_wait(&sDesFeito, &sDesLock);
    }
    pthread_mutex_unlock(&sDesLock);
}

#ifdef PORT_X360
/* (degrau 2, etapa 4) para o gs_d3d.cpp e a main360.cpp */
int GsDraw_Dividido(void) {
    return sDividido;
}

/* acorda o desenho ocioso (o pedido de memória da gravação) */
void GsDraw_DesenhoAcorda(void) {
    pthread_cond_signal(&sDesAcorda);
}

/* Handle emprestado: um estado ocioso não prova que a thread já terminou. */
void *GsDraw_Thread360(void) {
    return sDividido ? (void *)sDesenho : NULL;
}

/* uma queda: o desenho sai sem esperar (sem desenhar o retrato pendente) e solta o dispositivo */
void GsDraw_DesenhoPararJa(void) {
    sDesParaJa = 1;
    pthread_cond_signal(&sDesAcorda);
}

/* a própria thread de desenho caiu (o AoMorrer dela): quem espera por ela segue, e o que vier depois se perde */
void GsDraw_DesenhoCaiu(void) {
    sDesParado = 1;
    sDesTem = 0;
    gGsDesenhoEstado = 0;
    pthread_cond_broadcast(&sDesFeito);
}

/* o init do backend na thread de desenho, a dona do dispositivo; a gravação espera */
static int desenho_init(void) {
    pthread_mutex_lock(&sDesLock);
    while (sDesTem && !sDesParado) { /* (o desenho ocioso pode estar no meio de uma volta: sDesTem 2) */
        pthread_cond_wait(&sDesFeito, &sDesLock);
    }
    sDesTem = 3;
    pthread_cond_signal(&sDesAcorda);
    while (sDesTem && !sDesParado) {
        pthread_cond_wait(&sDesFeito, &sDesLock);
    }
    pthread_mutex_unlock(&sDesLock);
    return sDesParado ? 0 : sDesInitRes;
}

/* a thread de desenho já saiu: o quadro se perde (a gravação não é dona do dispositivo) */
static void desenho_descarta(void) {
    int k;
    for (k = 0; k < gsTargetCount; k++) {
        gsTargets[k].draws = 0;
    }
    gsVertCount = 0;
    gsVuVertCount = 0;
    gsVuIdxCount = 0;
    gsVuUniCount = 0;
    gsDrawCount = 0;
    gsAnchor = 0;
    gsSkipped = 0;
    gsNative = 0;
#ifdef PORT_X360
    v4_esquece(&sCont); /* (BT3_CENARIO_CONTINUA: a lista recomeçou) */
#endif
}
#endif

/* (o falso o chama no resumo: o tamanho do maior quadro, quantos não couberam, o tempo da cópia) */
void GsDraw_DesenhoResumo(void) {
    if (!sDividido) {
        return;
    }
#ifdef PORT_X360
    {
        extern void Diario_Escrever(const char *formato, ...);
        int k;
        Diario_Escrever("gs: divis\303\243o: %u retratos (os dois jogos de listas, sem c\303\263pia), %u pedidos de soltar; maior quadro %u "
                        "desenhos, %u v\303\251rtices, %u da VU, %u \303\255ndices, %u constantes; entrega m\303\251dia %.3f ms, pior %.3f ms",
                        sEntregas, sSoltasPedidas, sMaior[0], sMaior[1], sMaior[2], sMaior[3], sMaior[4],
                        sEntregas ? (double)sCopiaNs / sEntregas / 1e6 : 0.0, (double)sCopiaPior / 1e6);
        sCopiaPior = 0; /* (o pior é do trecho) */
        if (sVuDir) {
            Diario_Escrever("gs: VU1 direto (BT3_VU1_DIRETO): %u quadros em %d jogos de buffers; a grava\303\247\303\243o esperou a GPU "
                            "largar o jogo %u vezes (%u passaram do limite de %u ms), m\303\251dia %.3f ms, pior %.3f ms",
                            sVdSeq, VU_JOGOS, sVdEsperas, sVdForcadas, VU_ESPERA_MS,
                            sVdEsperas ? (double)sVdEsperaNs / sVdEsperas / 1e6 : 0.0, (double)sVdEsperaPior / 1e6);
            sVdEsperaPior = 0;
        }
        /* (pendência 39) o que a VU1 não coube no trecho, antes calado, e o maior pedido de um quadro contra a capacidade */
        Diario_Escrever("gs: VU1 sem espa\303\247o na grava\303\247\303\243o (capacidade %u v\303\251rtices e %u \303\255ndices; "
                        "BT3_VU_VERTS): vu0 %u desenhos (%u v\303\251rtices), vu4 %u (%u), vu6 %u (%u); o maior quadro do trecho "
                        "pediu %u v\303\251rtices e %u \303\255ndices",
                        (unsigned)CAP_VU_VERTS, (unsigned)CAP_VU_IDX, sVuSemEspaco[0], sVuSemEspacoV[0], sVuSemEspaco[1],
                        sVuSemEspacoV[1], sVuSemEspaco[2], sVuSemEspacoV[2], (unsigned)sVuMaiorPedidoV,
                        (unsigned)sVuMaiorPedidoI);
        for (k = 0; k < 3; k++) {
            sVuSemEspaco[k] = 0;
            sVuSemEspacoV[k] = 0;
        }
        sVuMaiorPedidoV = 0;
        sVuMaiorPedidoI = 0;
        if (sVistasLiga) { /* (BT3_VISTAS_UNICO) o reaproveitamento no trecho, por quadro */
            const VuVistas *v = &sVistas;
            double q = v->quadros ? (double)v->quadros : 1.0;
            Diario_Escrever("gs: vistas (BT3_VISTAS_UNICO): %u quadros, %u com ele ligado (divididos ou BT3_VISTAS_SEMPRE); por quadro %.1f lotes da VU1, %.1f reaproveitados (%.0f "
                            "v\303\251rtices e %.0f \303\255ndices n\303\243o gravados), %.1f sem origem \303\272nica, %.1f "
                            "novos na tabela, %.2f sem vaga, %.2f recusados pela marca; o maior quadro gravou %u v\303\251rtices "
                            "(sem a chave seriam %u)", v->quadros, v->quadrosAtivos, v->lotes / q, v->reusos / q, v->vertsPoupados / q,
                            v->idxPoupados / q, v->semOrigem / q, v->novos / q, v->semVaga / q, v->marcaDif / q,
                            (unsigned)sVistasMaiorV, (unsigned)sVistasMaiorSem);
            if (v->soma != NULL) {
                Diario_Escrever("gs: vistas: confer\303\252ncia total (BT3_VISTAS_CONFERE): %u reaproveitamentos conferidos "
                                "pela soma de todas as palavras do bloco, %u diverg\303\252ncias (a identidade e a marca diriam igual), %u "
                                "pegos pela marca", v->conferidos, v->divergencias, v->pegasMarca);
            }
            vv_zera(&sVistas);
            sVistasMaiorV = 0;
            sVistasMaiorSem = 0;
        }
        if (sContLiga) { /* (BT3_CENARIO_CONTINUA) a continuação no trecho, por quadro */
            const V4Cont *c = &sCont;
            double q = c->quadros ? (double)c->quadros : 1.0;
            char dec[80];
            if (gGsFam) {
                snprintf(dec, sizeof(dec), "%.3f ms por quadro", Gs_FamMs(c->tiques) / q);
            } else {
                snprintf(dec, sizeof(dec), "sem medida (BT3_TEMPOS=1 mede)");
            }
            Diario_Escrever("gs: continua\303\247\303\243o do cen\303\241rio (BT3_CENARIO_CONTINUA): %u quadros; por quadro %.1f "
                            "lotes do programa 4, %.1f continuados (sem o estado, o uniforme e o fecho); recusas por quadro: sem "
                            "anterior %.1f, quadro %.1f, outro desenho %.1f, \303\255ndices %.1f, buffers %.1f, estado do GS %.1f, "
                            "constantes %.1f, mem\303\263ria do estado %.1f, reaproveitado pelas vistas %.1f; a decis\303\243o %s; "
                            "mem\303\263ria %u bytes", c->quadros, c->lotes / q, c->continuados / q, c->recusa[V4_SEM_ANTERIOR] / q,
                            c->recusa[V4_QUADRO] / q, c->recusa[V4_DESENHO] / q, c->recusa[V4_INDICES] / q,
                            c->recusa[V4_BUFFERS] / q, c->recusa[V4_ESTADO] / q, c->recusa[V4_CONSTANTES] / q,
                            c->recusa[V4_MEMORIA] / q, c->recusa[V4_VISTAS] / q, dec, (unsigned)sizeof(sCont));
            if (sContConfere) {
                Diario_Escrever("gs: continua\303\247\303\243o: confer\303\252ncia (BT3_CENARIO_CONFERE): %u lotes que continuariam "
                                "conferidos pelo caminho normal, %u diverg\303\252ncias (o caminho normal n\303\243o juntaria ao "
                                "\303\272ltimo desenho)", c->conferidos, c->divergencias);
            }
            v4_zera(&sCont);
        }
        if (sCcLiga) { /* (BT3_CENARIO_CADEIA) o trecho */
            extern void GsVu1_CenarioEnxutoResumo(int final); /* gs_vu1.c (BT3_CENARIO_ENXUTO, antes: o outro zera) */
            GsVu1_CenarioEnxutoResumo(0);
            GsVu1_CenarioResumo(sCcQuadros);
            sCcQuadros = 0;
        }
        if (sLcLiga) { /* (BT3_LUTADOR_CADEIA) o trecho */
            GsVu1_LutadorResumo(sLcQuadros);
            sLcQuadros = 0;
        }
        {
            extern void Gs_EnvioIgualResumo(void); /* gs_core.c: o trecho do BT3_ENVIO_IGUAL, se ligado */
            extern void Gs_EnvioOrigemResumo(void); /* gs_core.c: o do BT3_ENVIO_ORIGEM, se ligado */
            extern void Gs_EnvioPixelResumo(int final); /* gs_core.c: o do BT3_ENVIO_PIXEL, se ligado */
            Gs_EnvioIgualResumo();
            Gs_EnvioOrigemResumo();
            Gs_EnvioPixelResumo(0);
            {
                extern void Gs_PaletaResumo(int final); /* gs_core.c: o do BT3_PALETA_RAPIDA, se ligado */
                Gs_PaletaResumo(0);
            }
            {
                extern void Gs_BrilhoResumo(int final); /* gs_core.c: o do BT3_BRILHO_GPU (ou do BT3_PALETA_DIAG), se ligado */
                Gs_BrilhoResumo(0);
            }
            {
                extern void Gs_TexAdiadaResumo(int final); /* gs_core.c: o do BT3_TEX_ADIADA, se ligado */
                Gs_TexAdiadaResumo(0);
                {
                    extern void Gs_ClutDiretoResumo(int final); /* gs_core.c: o do BT3_CLUT_DIRETO, se ligado */
                    Gs_ClutDiretoResumo(0);
                }
            }
            {
                extern void Gs_CopiaAntesResumo(int final); /* gs_core.c: o do BT3_COPIA_ANTES, se ligado */
                Gs_CopiaAntesResumo(0);
            }
            GsDraw_GifEstadoResumo(0); /* (BT3_GIF_ESTADO) */
#ifdef GS_GIF_VERT
            {
                extern void Gs_GifVertResumo(int final); /* gs_core.c: o decodificador do BT3_GIF_VERTICES, se ligado */
                Gs_GifVertResumo(0);
                GsDraw_GifSegueResumo(0);
            }
#endif
        }
        return;
    }
#endif
    fprintf(stderr, "gs: divis\303\243o: %u retratos (os dois jogos de listas, sem c\303\263pia), %u pedidos de soltar; maior quadro %u desenhos, %u "
                    "v\303\251rtices, %u da VU, %u \303\255ndices, %u constantes; entrega m\303\251dia %.3f ms, pior %.3f ms\n",
            sEntregas, sSoltasPedidas, sMaior[0], sMaior[1], sMaior[2], sMaior[3], sMaior[4],
            sEntregas ? (double)sCopiaNs / sEntregas / 1e6 : 0.0, (double)sCopiaPior / 1e6);
    if (sVuDir) {
        fprintf(stderr, "gs: VU1 direto (BT3_VU1_DIRETO): %u quadros em %d jogos de buffers; a grava\303\247\303\243o esperou a GPU "
                        "largar o jogo %u vezes (%u passaram do limite de %u ms), m\303\251dia %.3f ms, pior %.3f ms\n",
                sVdSeq, VU_JOGOS, sVdEsperas, sVdForcadas, VU_ESPERA_MS,
                sVdEsperas ? (double)sVdEsperaNs / sVdEsperas / 1e6 : 0.0, (double)sVdEsperaPior / 1e6);
    }
}

static void desenho_parar(void) {
    GsDraw_DesenhoEspera();
    pthread_mutex_lock(&sDesLock);
    sDesPara = 1;
    pthread_cond_signal(&sDesAcorda);
    pthread_mutex_unlock(&sDesLock);
    pthread_join(sDesenho, NULL);
#ifdef PORT_X360
    sDesParado = 1; /* (a gravação não volta a ser dona do dispositivo: o que vier depois se perde) */
#else
    sDividido = 0;
#endif
}

static void divisao_decide(void) {
    const char *e = getenv("BT3_GS_DESENHO");
    int interp, r;
    if (e == NULL || strcmp(e, "0") == 0) {
        return;
    }
    if (!Port_GsComThread()) {
        divisao_log("BT3_GS_DESENHO=1 sem BT3_GS_THREAD=1: ignorado, tudo na thread de grava\303\247\303\243o");
        return;
    }
    interp = getenv("BT3_INTERP") != NULL ? atoi(getenv("BT3_INTERP")) : Port_Setting("interp", 0);
    if (interp > 0) {
        divisao_log("BT3_GS_DESENHO=1 recusado com BT3_INTERP (o frameEnd roda v\303\241rias vezes por quadro trocando as listas)");
        return;
    }
    if (sBackend->soltaPede == NULL || sBackend->solta == NULL) {
        divisao_log("BT3_GS_DESENHO=1 recusado: o backend n\303\243o tem a fila de libera\303\247\303\243o");
        return;
    }
    if (sJogos[0].draws == NULL || !jogo_aloca(&sJogos[1])) {
        divisao_log("BT3_GS_DESENHO=1 recusado: sem mem\303\263ria para o segundo jogo de listas");
        return;
    }
#ifdef BT3_GPU_FALSO
    sDesAtrasoUs = getenv("BT3_GS_DESENHO_ATRASO_US") != NULL ? atoi(getenv("BT3_GS_DESENHO_ATRASO_US")) : 0;
#endif
#ifdef PORT_X360
    {
        pthread_attr_t at;
        pthread_attr_init(&at);
        pthread_attr_setstacksize(&at, 4u * 1024u * 1024u); /* (o frame_end do 360 rodava na de gravação, com 4 MB) */
        r = pthread_create(&sDesenho, &at, desenho_thread, NULL);
    }
#else
    r = pthread_create(&sDesenho, NULL, desenho_thread, NULL);
#endif
    if (r != 0) {
        divisao_log("BT3_GS_DESENHO=1 recusado: a thread de desenho n\303\243o partiu");
        free(sJogos[1].verts);
        free(sJogos[1].vuVerts);
        free(sJogos[1].vuIdx);
        free(sJogos[1].vuUni);
        free(sJogos[1].draws);
        free(sJogos[1].vuFaixa);
        memset(&sJogos[1], 0, sizeof(sJogos[1]));
        return;
    }
    sDividido = 1;
    gsQuadro = &sRetrato;
    gGsDesenhoParar = desenho_parar;
#ifdef PORT_X360
    {
        char m[160];
        sprintf(m, "BT3_GS_DESENHO=1: o desenho numa terceira thread, dois jogos de listas de %u KB", JOGO_BYTES >> 10);
        divisao_log(m);
    }
#else
    fprintf(stderr, "gs: BT3_GS_DESENHO=1: o desenho numa terceira thread, dois jogos de listas de %u KB\n", JOGO_BYTES >> 10);
#endif
}

/* (F5, etapa 8, gravação) A cada 60 fins de quadro, na thread de gravação: o tempo por família desde o trecho anterior
   (gs_internal.h), em ms por quadro, e quantas vezes cada uma rodou. Sai também dentro da janela do passos (o log de 60
   quadros do gs_d3d fica mudo nela, e o diário do 360 grava fora da thread); "N na janela" diz quantos dos quadros do
   trecho a janela cobriu. A parede é o período da gravação; "fora delas" é a parede menos a soma (o hash de dentro da VU1 só uma vez):
   andar a cadeia e o VIF, o GIF, os desenhos de CPU e, sem a divisão, o desenho. Fora do 360, a CPU da própria thread. */
int Passos_Medindo(void); /* port/x360/headless/passos.c */
static void Gs_FamTrecho(void) {
    static uint64_t desde;
    static unsigned quadros, naJanela;
#ifndef PORT_X360
    static uint64_t cpuDesde;
#else
    static uint64_t tbDesde; /* o mftb no começo do trecho: a calibração do relógio das famílias */
#endif
    double ms[GS_FAM_N], soma, parede, cpu = -1.0;
    uint64_t agora;
    int k;
    char linha[700];

    if (quadros == 0 && desde == 0) { /* o primeiro fim de quadro: liga e começa o trecho */
        const char *e = getenv("BT3_TEMPOS");
#ifdef PORT_X360
        gGsFam = e != NULL && atoi(e) != 0;
#else
        gGsFam = e != NULL && atoi(e) != 0; /* (fora do 360 só com BT3_TEMPOS=1: gs_internal.h) */
#endif
        if (!gGsFam) {
            divisao_log("grava\303\247\303\243o por fam\303\255lia: desligada (BT3_TEMPOS)");
        }
        desde = gpu_now();
#ifdef PORT_X360
        tbDesde = GS_FAM_TIQUE();
#else
        {
            struct timespec ts;
            clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
            cpuDesde = (uint64_t)ts.tv_sec * 1000000000u + (uint64_t)ts.tv_nsec;
        }
#endif
        return;
    }
    if (!gGsFam) {
        return;
    }
    naJanela += Passos_Medindo() != 0;
    if (++quadros < 60) {
        return;
    }
    agora = gpu_now();
    parede = (double)(agora - desde) / 1e6 / quadros;
#ifdef PORT_X360
    {
        uint64_t tb = GS_FAM_TIQUE();
        if (agora > desde) {
            gGsFamTbMs = (double)(tb - tbDesde) / ((double)(agora - desde) / 1e6);
        }
        tbDesde = tb;
    }
#endif
    for (k = 0; k < GS_FAM_N; k++) {
        ms[k] = Gs_FamMs(gGsFamTiques[k]) / quadros;
    }
    soma = ms[GS_FAM_ENVIO] + ms[GS_FAM_HASH] - ms[GS_FAM_HASH_VU1] + ms[GS_FAM_VU1] + ms[GS_FAM_UNPACK] + ms[GS_FAM_ESPERA] +
           ms[GS_FAM_COPIA] + ms[GS_FAM_BACKEND];
#ifndef PORT_X360
    {
        struct timespec ts;
        uint64_t c;
        clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
        c = (uint64_t)ts.tv_sec * 1000000000u + (uint64_t)ts.tv_nsec;
        cpu = (double)(c - cpuDesde) / 1e6 / quadros;
        cpuDesde = c;
    }
#endif
    snprintf(linha, sizeof(linha),
             "grava\303\247\303\243o por fam\303\255lia, quadro %u (%u quadros, %u na janela): parede %.2f ms por quadro; envio %.2f "
             "(%.0f vezes, %.0f KB), hash %.2f (%.0f rec\303\241lculos; %.2f dentro da VU1), VU1 %.2f (%.0f lotes), Unpack %.2f (%.0f), "
             "entrega: espera %.2f, c\303\263pia %.2f, backend %.2f; soma %.2f, fora delas %.2f; CPU da thread %.2f",
             gGsFrame, quadros, naJanela, parede, ms[GS_FAM_ENVIO], (double)gGsFamVezes[GS_FAM_ENVIO] / quadros,
             (double)gGsFamBytes / 1024.0 / quadros, ms[GS_FAM_HASH], (double)gGsFamVezes[GS_FAM_HASH] / quadros,
             ms[GS_FAM_HASH_VU1], ms[GS_FAM_VU1], (double)gGsFamVezes[GS_FAM_VU1] / quadros, ms[GS_FAM_UNPACK],
             (double)gGsFamVezes[GS_FAM_UNPACK] / quadros, ms[GS_FAM_ESPERA], ms[GS_FAM_COPIA], ms[GS_FAM_BACKEND], soma,
             parede - soma, cpu);
    divisao_log(linha);
    /* a linha irmã: o gancho do backend por dentro (o resto é o gancho menos as três partes: o grav_junta, o last do alvo
       mostrado, o sincroniza_alvos e a fila das profundidades) e o Unpack por caminho, com as vezes e os vetores */
    snprintf(linha, sizeof(linha),
             "grava\303\247\303\243o por fam\303\255lia, por dentro, quadro %u: backend %.2f: plano da VU1 %.2f, alvos e "
             "profundidades %.2f, mem\303\263ria %.2f, o resto %.2f; Unpack %.2f: c\303\263pia V4-32 %.2f (%.0f vezes, %.0f "
             "vetores), r\303\241pido %.2f (%.0f vezes, %.0f vetores), geral %.2f (%.0f vezes, %.0f vetores)",
             gGsFrame, ms[GS_FAM_BACKEND], ms[GS_FAM_E_PLANO], ms[GS_FAM_E_ALVOS], ms[GS_FAM_E_MEM],
             ms[GS_FAM_BACKEND] - ms[GS_FAM_E_PLANO] - ms[GS_FAM_E_ALVOS] - ms[GS_FAM_E_MEM], ms[GS_FAM_UNPACK],
             ms[GS_FAM_UNP_COPIA], (double)gGsFamVezes[GS_FAM_UNP_COPIA] / quadros, (double)gGsFamUnpVet[0] / quadros,
             ms[GS_FAM_UNP_RAPIDO], (double)gGsFamVezes[GS_FAM_UNP_RAPIDO] / quadros, (double)gGsFamUnpVet[1] / quadros,
             ms[GS_FAM_UNP_GERAL], (double)gGsFamVezes[GS_FAM_UNP_GERAL] / quadros, (double)gGsFamUnpVet[2] / quadros);
    divisao_log(linha);
#ifdef PORT_X360
    /* (a VU1 por dentro, gs_internal.h, só no 360) as partes medidas nos lotes da amostra, levadas à VU1 inteira pela
       proporção (a soma das partes é o tempo dos lotes da amostra); as vezes e os vértices das cópias, também levados ao
       total de lotes; e quanto custou, em média, um lote da amostra */
    {
        double sv = 0.0, f, fl;
        for (k = GS_FAM_V_PROG; k <= GS_FAM_V_INTERP; k++) {
            sv += ms[k];
        }
        f = sv > 0.0 ? ms[GS_FAM_VU1] / sv : 0.0;
        fl = gGsFamVezes[GS_FAM_V_PROG] ? (double)gGsFamVezes[GS_FAM_VU1] / gGsFamVezes[GS_FAM_V_PROG] : 0.0;
        snprintf(linha, sizeof(linha),
                 "grava\303\247\303\243o por fam\303\255lia, VU1 por dentro, quadro %u: VU1 %.2f (%.0f lotes; amostra de %.0f, "
                 "%.2f us por lote): programa %.2f, estado %.2f, constantes %.2f, \303\255ndices %.2f, c\303\263pia %.2f (%.0f vezes, "
                 "%.0f v\303\251rtices), c\303\263pia da segunda camada %.2f (%.0f vezes, %.0f v\303\251rtices), fecho %.2f, "
                 "interpretador %.2f",
                 gGsFrame, ms[GS_FAM_VU1], (double)gGsFamVezes[GS_FAM_VU1] / quadros, (double)gGsFamVezes[GS_FAM_V_PROG] / quadros,
                 gGsFamVezes[GS_FAM_V_PROG] ? sv * 1000.0 * quadros / gGsFamVezes[GS_FAM_V_PROG] : 0.0, ms[GS_FAM_V_PROG] * f,
                 ms[GS_FAM_V_ESTADO] * f, ms[GS_FAM_V_CONST] * f, ms[GS_FAM_V_IDX] * f, ms[GS_FAM_V_COPIA] * f,
                 (double)gGsFamVezes[GS_FAM_V_COPIA] * fl / quadros, (double)gGsFamVuVet[0] * fl / quadros, ms[GS_FAM_V_COPIA2] * f,
                 (double)gGsFamVezes[GS_FAM_V_COPIA2] * fl / quadros, (double)gGsFamVuVet[1] * fl / quadros, ms[GS_FAM_V_FECHO] * f,
                 ms[GS_FAM_V_INTERP] * f);
        divisao_log(linha);
        memset(gGsFamVuVet, 0, sizeof(gGsFamVuVet));
    }
#endif
    memset(gGsFamTiques, 0, sizeof(gGsFamTiques));
    memset(gGsFamVezes, 0, sizeof(gGsFamVezes));
    memset(gGsFamUnpVet, 0, sizeof(gGsFamUnpVet));
    gGsFamBytes = 0;
    quadros = 0;
    naJanela = 0;
    desde = agora;
}

/* (BT3_VU1_DIRETO) o jogo de buffers do quadro que a gravação começa: o seguinte do rodízio, depois de a GPU largar o quadro que
   o usou por último (ver VU_JOGOS) */
static void vu_direto_proximo(void) {
    uint32_t de;
    int k;
    sVdSeq++;
    k = (int)(sVdSeq % VU_JOGOS);
    de = sVdSeqDe[k];
    if (de != 0 && (int32_t)(sBackend->vuFeito() - de) < 0) {
        uint64_t t0 = gpu_now(), dt;
#ifdef PORT_X360
        extern volatile const char *gGsD3dEtapaGrav; /* gs_d3d.cpp: para o vigia */
        volatile const char *antes = gGsD3dEtapaGrav;
        gGsD3dEtapaGrav = "esperando a GPU largar o jogo de buffers da VU1 (BT3_VU1_DIRETO)";
#endif
        sVdEsperas++;
        for (;;) {
            struct timespec ts;
            if ((int32_t)(sBackend->vuFeito() - de) >= 0) {
                break;
            }
            if (gpu_now() - t0 > (uint64_t)VU_ESPERA_MS * 1000000u) {
                sVdForcadas++;
                break;
            }
            ts.tv_sec = 0;
            ts.tv_nsec = 100000L;
            nanosleep(&ts, NULL);
        }
#ifdef PORT_X360
        gGsD3dEtapaGrav = antes;
#endif
        dt = gpu_now() - t0;
        sVdEsperaNs += dt;
        if (dt > sVdEsperaPior) {
            sVdEsperaPior = dt;
        }
    }
    sVdSeqDe[k] = sVdSeq;
    sVdJogo = k;
    gsVuVerts = sVdV[k];
    gsVuIdx = sVdI[k];
#ifdef PORT_X360
    if (sVistasLiga) {
        /* (BT3_VISTAS_UNICO: nada do quadro anterior vale; parado até o marcador do quadro dividido, a origem também) */
        GsVu1_OrigemAtiva(vv_quadro(&sVistas, sVistasSempre));
    }
    if (sContLiga) { /* (BT3_CENARIO_CONTINUA) nenhum lote continua de um quadro para o outro */
        v4_esquece(&sCont);
        sCont.quadros++;
    }
    sCcQuadros += sCcLiga; /* (BT3_CENARIO_CADEIA: os quadros do trecho, para o diário) */
    sLcQuadros += sLcLiga; /* (BT3_LUTADOR_CADEIA) */
#endif
}

/* (BT3_VU1_DIRETO=1) no fim do GsGpu_Init, com a divisão e o backend pronto: os jogos de buffers do backend, as capacidades da
   VU1 (as dos buffers, se menores que as das listas) e as listas da VU1 dos dois jogos soltas (não se usam mais) */
static void vu_direto_liga(void) {
    const char *e = getenv("BT3_VU1_DIRETO");
    uint32_t cv = 0, ci = 0, v, i;
    int k;
    char m[240];
#ifdef PORT_X360
    if (e != NULL && atoi(e) == 0) { /* (ligado no 360 desde 23/10: sem a chave, a VU1 direto) */
        return;
    }
#else
    if (e == NULL || atoi(e) == 0) {
        return;
    }
#endif
    if (!sDividido) {
        divisao_log("BT3_VU1_DIRETO=1 sem a divis\303\243o (BT3_GS_DESENHO=1): ignorado, a VU1 nas listas");
        return;
    }
    if (sBackend->vuJogo == NULL || sBackend->vuFeito == NULL) {
        divisao_log("BT3_VU1_DIRETO=1 recusado: o backend n\303\243o grava a VU1 direto; a VU1 nas listas");
        return;
    }
    for (k = 0; k < VU_JOGOS; k++) {
        if (!sBackend->vuJogo(k, &sVdV[k], &sVdI[k], &v, &i)) {
            divisao_log("BT3_VU1_DIRETO=1 recusado: o backend n\303\243o tem os jogos de buffers; a VU1 nas listas");
            return;
        }
        if (k == 0 || v < cv) {
            cv = v;
        }
        if (k == 0 || i < ci) {
            ci = i;
        }
    }
    sCapVuV = cv < MAX_VU_VERTS ? cv : MAX_VU_VERTS;
    sCapVuI = ci < MAX_VU_IDX ? ci : MAX_VU_IDX;
    for (k = 0; k < 2; k++) {
        free(sJogos[k].vuVerts);
        free(sJogos[k].vuIdx);
        sJogos[k].vuVerts = NULL;
        sJogos[k].vuIdx = NULL;
    }
    sVuDir = 1;
    vu_direto_proximo();
    sprintf(m, "BT3_VU1_DIRETO=1: a VU1 gravada direto em %d jogos de buffers do backend, %u v\303\251rtices e %u \303\255ndices "
               "(as listas da VU1 dos dois jogos soltas, %u KB)", VU_JOGOS, (unsigned)sCapVuV, (unsigned)sCapVuI,
            (unsigned)((2u * (MAX_VU_VERTS * 48u + MAX_VU_IDX * 4u)) >> 10));
    divisao_log(m);
}

#ifdef PORT_X360
/* (BT3_CENARIO_CONTINUA=1, padrão 0; vu4_continua.h) o lote do cenário que continua o anterior; só com o BT3_VU1_DIRETO (a
   contagem dos quadros é a do rodízio dos buffers). BT3_CENARIO_CONFERE=1: a conferência pelo caminho normal. */
static void continua_liga(void) {
    const char *e = getenv("BT3_CENARIO_CONTINUA"), *c = getenv("BT3_CENARIO_CONFERE");
    if (e == NULL || atoi(e) == 0) {
        return;
    }
    if (!sVuDir) {
        divisao_log("BT3_CENARIO_CONTINUA=1 recusado: s\303\263 com o BT3_VU1_DIRETO");
        return;
    }
    memset(&sCont, 0, sizeof(sCont));
    sContConfere = c != NULL && atoi(c) != 0;
    sContLiga = 1;
    divisao_log(sContConfere ? "BT3_CENARIO_CONTINUA=1: o lote do cen\303\241rio que continua o anterior soma os \303\255ndices ao "
                               "\303\272ltimo desenho sem o estado, o uniforme e o fecho; confer\303\252ncia pelo caminho normal "
                               "(BT3_CENARIO_CONFERE=1: o lote que continuaria segue o caminho normal)"
                             : "BT3_CENARIO_CONTINUA=1: o lote do cen\303\241rio que continua o anterior soma os \303\255ndices ao "
                               "\303\272ltimo desenho sem o estado, o uniforme e o fecho");
}

/* (BT3_VISTAS_UNICO, padrão 1 desde 13/11/2026; =0 desliga) a tabela do reaproveitamento (vistas_unico.h) e a origem dos vértices no gs_vu1.c; só
   com o BT3_VU1_DIRETO (os buffers do quadro inteiro na gravação; sem ele a cópia do backend pega cada desenho pela faixa
   dele). BT3_VISTAS_CONFERE=1: a conferência total, com as somas. Desde 14/11/2026 só nos quadros divididos (o marcador
   VV_MARCA_DIVIDIDO no GsGpu_Native; vistas_unico.h); BT3_VISTAS_SEMPRE=1: em todo quadro, como antes. */
static void vistas_liga(void) {
    const char *e = getenv("BT3_VISTAS_UNICO"), *c = getenv("BT3_VISTAS_CONFERE"), *sp = getenv("BT3_VISTAS_SEMPRE");
    int conf = c != NULL && atoi(c) != 0;
    VvEntrada *tab;
    uint64_t *soma = NULL;
    char m[400];
    if (e != NULL && atoi(e) == 0) { /* (13/11/2026) ligado por padrão; BT3_VISTAS_UNICO=0 desliga */
        return;
    }
    if (!sVuDir) {
        divisao_log("BT3_VISTAS_UNICO=1 recusado: s\303\263 com o BT3_VU1_DIRETO; cada lote da VU1 grava os v\303\251rtices como antes");
        return;
    }
    tab = (VvEntrada *)malloc(VISTAS_TAM * sizeof(VvEntrada));
    if (conf) {
        soma = (uint64_t *)malloc(VISTAS_TAM * sizeof(uint64_t));
    }
    if (tab == NULL || (conf && soma == NULL)) {
        free(tab);
        free(soma);
        divisao_log("BT3_VISTAS_UNICO=1: ERRO: sem mem\303\263ria para a tabela; cada lote da VU1 grava os v\303\251rtices como antes");
        return;
    }
    vv_inicia(&sVistas, tab, soma, VISTAS_TAM);
    GsVu1_OrigemLiga();
    sVistasSempre = sp != NULL && atoi(sp) != 0;
    sVistasLiga = 1;
    sprintf(m, "BT3_VISTAS_UNICO=1: o lote da VU1 com a mesma origem de um lote j\303\241 gravado no quadro reaproveita os "
               "v\303\251rtices e os \303\255ndices dele (tabela de %u vagas, %u KB)%s; %s", VISTAS_TAM,
            (unsigned)((VISTAS_TAM * (sizeof(VvEntrada) + (conf ? 8u : 0u))) >> 10),
            conf ? "; confer\303\252ncia total (BT3_VISTAS_CONFERE=1)" : "",
            sVistasSempre ? "em todo quadro (BT3_VISTAS_SEMPRE=1)" : "s\303\263 nos quadros divididos (BT3_VISTAS_SEMPRE=1: em todos)");
    divisao_log(m);
}

#ifdef PORT_X360
/* ---- (BT3_CENARIO_CADEIA=1; padrão 1 no 360 desde 14/11/2026; só com o BT3_VU1_DIRETO) a gravação das cadeias do cenário repetidas
   (port/x360/include/cenario_cadeia.h, gs_vu1.c GsVu1_CenarioCadeia). BT3_CENARIO_CADEIA_CONFERE=1: cada repetição
   conferida contra o caminho normal numa sombra das listas. BT3_CENARIO_CADEIA_REUSA=0: sem o reaproveitamento dentro do
   quadro (a mesma cadeia outra vez no quadro, na outra vista, aponta para os índices da primeira). ---- */
#define CC_PKT64(x) PS2_PKT64(x)
#include "../../x360/include/cenario_cadeia.h"
int GsVu1_CenarioLiga(int confere);         /* gs_vu1.c */
unsigned GsVu1_CenarioBytes(void);
const void *GsVu1_Constantes(void);         /* gs_vu1.c: a vu.mem (as constantes 0..3 do programa 4) */

/* tudo o que a cadeia desenha cabe no quadro: os vértices, os índices e, por corrida, um desenho do DATE e um da corrida
   e um uniforme (senão a cadeia vai pelo caminho normal, que decide lote a lote o que cabe; com isto o caminho normal
   aceitaria todos os lotes) */
int GsGpu_Vu4CadeiaCabe(uint32_t nv, uint32_t ni, uint32_t ncorr) {
    return gsVuVertCount + nv <= CAP_VU_VERTS && gsVuIdxCount + ni <= CAP_VU_IDX && gsDrawCount + 2 * ncorr + 1 < CAP_DRAWS &&
           gsVuUniCount + ncorr < CAP_VU_UNIFORMS;
}

/* (a conferência) a coleta da repetição e a sombra do caminho normal */
typedef struct CcItem {
    GsDraw d;
    Vu0Uniform u;
    uint32_t n;
} CcItem;
#define CC_SOMBRA_V 16384u
#define CC_SOMBRA_I 49152u
#define CC_SOMBRA_D 1024u
static struct {
    int coletando, sombra;
    CcItem *itR, *itS;
    uint32_t nR, nS, vertR;
    uint64_t somaR;
    uint32_t (*faixaR)[4]; /* first, icount, lo, hi de cada corrida da repetição */
    uint32_t nFaixa;
    /* a sombra */
    GsDraw *draws;
    Vu0Uniform *uni;
    float *verts;
    uint32_t *idx, *faixa;
    unsigned char alfa[CC_SOMBRA_D];
    /* o real, guardado durante a sombra */
    GsDraw *rDraws;
    Vu0Uniform *rUni;
    float *rVerts;
    uint32_t *rIdx, *rFaixa;
    uint32_t rDrawCount, rUniCount, rVertCount, rIdxCount, semente, sementeCount;
    int rVistas;
    /* o último desenho real de antes da repetição (a semente da sombra) */
    int temSem;
    GsDraw sem;
    Vu0Uniform semU;
    uint32_t semF[2];
} sCcS;
static uint64_t cc_soma(uint64_t h, const void *p, uint32_t bytes) {
    const uint32_t *w = (const uint32_t *)p;
    uint32_t k;
    for (k = 0; k < bytes / 4; k++) {
        h = (h ^ w[k]) * 1099511628211ull;
    }
    return h;
}
static void cc_item(CcItem *it, const GsDraw *d, const Vu0Uniform *u, uint32_t n) {
    memcpy(&it->d, d, sizeof(*d));
    it->d.first = 0;
    it->d.count = 0;
    it->d.uniform = 0;
    if (u != NULL) {
        memcpy(&it->u, u, sizeof(*u));
    } else {
        memset(&it->u, 0, sizeof(it->u));
    }
    it->n = n;
}
/* junta os itens seguidos de mesmo estado e uniforme (a forma canônica: o que desenha o mesmo) */
static uint32_t cc_canonica(CcItem *it, uint32_t n) {
    uint32_t i, m = 0;
    for (i = 0; i < n; i++) {
        if (m > 0 && it[i].d.native == 0 && it[m - 1].d.native == 0 && memcmp(&it[i].d, &it[m - 1].d, sizeof(GsDraw)) == 0 &&
            memcmp(&it[i].u, &it[m - 1].u, sizeof(Vu0Uniform)) == 0) {
            it[m - 1].n += it[i].n;
            continue;
        }
        if (m != i) {
            it[m] = it[i];
        }
        m++;
    }
    return m;
}

int GsGpu_CcColeta(int liga) {
    sCcS.coletando = liga;
    if (liga) {
        sCcS.temSem = gsDrawCount > 0;
        if (sCcS.temSem) {
            const GsDraw *ult = &gsDraws[gsDrawCount - 1];
            sCcS.sem = *ult;
            memset(&sCcS.semU, 0, sizeof(sCcS.semU));
            if (ult->vu != 0 && ult->native == 0 && ult->uniform >= 0 && (uint32_t)ult->uniform < gsVuUniCount) {
                sCcS.semU = gsVuUni[ult->uniform];
            }
            sCcS.semF[0] = sVuFaixa[2 * (gsDrawCount - 1)];
            sCcS.semF[1] = sVuFaixa[2 * (gsDrawCount - 1) + 1];
        }
        sCcS.nR = 0;
        sCcS.vertR = 0;
        sCcS.somaR = 1469598103934665603ull;
        sCcS.nFaixa = 0;
    }
    return 1;
}

/* liga -1: a sombra comporta a cadeia?; 1: as listas passam para a sombra (com o último desenho real de semente, para o
   fecho e o DATE decidirem como no real); 0: as listas voltam, e a sombra contra a coleta (bits: 1 os desenhos, 2 os
   vértices, 4 os índices da repetição) */
int GsGpu_CcSombra(int liga, uint32_t nv, uint32_t ni, uint32_t ncorr) {
    uint32_t i;
    int d = 0;
    if (liga < 0) {
        return sCcS.draws != NULL && nv <= CC_SOMBRA_V && ni <= CC_SOMBRA_I && 2 * ncorr + 2 <= CC_SOMBRA_D;
    }
    if (liga) {
        sCcS.rDraws = gsDraws;
        sCcS.rUni = gsVuUni;
        sCcS.rVerts = gsVuVerts;
        sCcS.rIdx = gsVuIdx;
        sCcS.rFaixa = sVuFaixa;
        sCcS.rDrawCount = gsDrawCount;
        sCcS.rUniCount = gsVuUniCount;
        sCcS.rVertCount = gsVuVertCount;
        sCcS.rIdxCount = gsVuIdxCount;
        sCcS.rVistas = sVistasLiga;
#ifdef GS_ALFA
        memcpy(sCcS.alfa, sAlfa[sJogo], CC_SOMBRA_D);
#endif
        sCcS.semente = 0;
        sCcS.sementeCount = 0;
        memset(sCcS.uni, 0, sizeof(Vu0Uniform));
        if (sCcS.temSem) { /* (o último desenho de antes da repetição: o fecho e o DATE da sombra decidem como os dela) */
            sCcS.draws[0] = sCcS.sem;
            sCcS.draws[0].uniform = 0;
            sCcS.uni[0] = sCcS.semU;
            sCcS.faixa[0] = sCcS.semF[0];
            sCcS.faixa[1] = sCcS.semF[1];
            sCcS.semente = 1;
            sCcS.sementeCount = sCcS.sem.count;
        }
        gsDraws = sCcS.draws;
        gsVuUni = sCcS.uni;
        gsVuVerts = sCcS.verts;
        gsVuIdx = sCcS.idx;
        sVuFaixa = sCcS.faixa;
        gsDrawCount = sCcS.semente;
        gsVuUniCount = sCcS.semente;
        gsVuVertCount = 0;
        gsVuIdxCount = 0;
        sVistasLiga = 0; /* (a sombra copia todo lote: a tabela do quadro não muda) */
        sCcS.sombra = 1;
        return 1;
    }
    /* a sombra em itens */
    sCcS.nS = 0;
    if (sCcS.semente && gsDraws[0].count != sCcS.sementeCount) {
        cc_item(&sCcS.itS[sCcS.nS++], &gsDraws[0], &gsVuUni[0], gsDraws[0].count - sCcS.sementeCount);
    }
    for (i = sCcS.semente; i < gsDrawCount && sCcS.nS < CC_SOMBRA_D; i++) {
        const GsDraw *x = &gsDraws[i];
        cc_item(&sCcS.itS[sCcS.nS++], x, x->native == 0 && x->vu != 0 ? &gsVuUni[x->uniform] : NULL, x->count);
    }
    sCcS.nS = cc_canonica(sCcS.itS, sCcS.nS);
    sCcS.nR = cc_canonica(sCcS.itR, sCcS.nR);
    if (sCcS.nS != sCcS.nR) {
        d |= 1;
    } else {
        for (i = 0; i < sCcS.nS; i++) {
            if (memcmp(&sCcS.itS[i], &sCcS.itR[i], sizeof(CcItem)) != 0) {
                d |= 1;
                break;
            }
        }
    }
    if (gsVuVertCount != sCcS.vertR ||
        cc_soma(1469598103934665603ull, gsVuVerts, gsVuVertCount * 48u) != sCcS.somaR) {
        d |= 2;
    }
    /* as listas de volta */
    gsDraws = sCcS.rDraws;
    gsVuUni = sCcS.rUni;
    gsVuVerts = sCcS.rVerts;
    gsVuIdx = sCcS.rIdx;
    sVuFaixa = sCcS.rFaixa;
    gsDrawCount = sCcS.rDrawCount;
    gsVuUniCount = sCcS.rUniCount;
    gsVuVertCount = sCcS.rVertCount;
    gsVuIdxCount = sCcS.rIdxCount;
    sVistasLiga = sCcS.rVistas;
#ifdef GS_ALFA
    memcpy(sAlfa[sJogo], sCcS.alfa, CC_SOMBRA_D);
#endif
    sCcS.sombra = 0;
    /* os índices que a repetição deixou no buffer real (escrita combinada: só o primeiro e o último de cada corrida) */
    for (i = 0; i < sCcS.nFaixa; i++) {
        const uint32_t *f = sCcS.faixaR[i];
        if (f[1] == 0 || gsVuIdx[f[0]] != f[2] || gsVuIdx[f[0] + f[1] - 1] != f[3]) {
            d |= 4;
            break;
        }
    }
    return d;
}

static int sCcReusa;
/* (BT3_CENARIO_ENXUTO=1, padrão 0; gs_vu1.c, antes do GsVu1_CenarioCadeia) o estado de cada corrida numa memória com vagas
   escolhidas pela chave, como a dos lutadores no BT3_LUTADOR_RAPIDO: a memória da VU1 (sEst) guarda um estado por contexto, e
   cada corrida do cenário de outro material a trocava, então quase toda corrida pedia o draw_state completo. A vaga é só
   onde procurar: o acerto é o do est_acerta, com a chave inteira (EST_ENTRADA), e o draw_state que deu certo entra pelo
   est_guarda, como na memória da VU1. A conferência (BT3_CENARIO_ENXUTO_CONFERE) refaz cada acerto pelo draw_state completo
   e conta os desenhos diferentes. */
#define CC_EST_VAGAS 128u
static EstMem sEstCc[CC_EST_VAGAS][2];
static int sCcEnx, sCcEnxConf, sCcEnxEstraga; /* (sCcEnxEstraga: o BT3_CENARIO_ENXUTO_ESTRAGA, o bit 2 é o do estado) */
static uint32_t sCcEst[6], sCcEstragos; /* pedidos, pela memória, completos, recusados, acertos refeitos, diferentes */
static int cc_estado(int ctx, GsDraw *d) {
    const uint64_t h = gGs.tex0[ctx] ^ (gGs.prim << 23) ^ (gGs.scissor[ctx] * 0x9E3779B97F4A7C15ull) ^ (gGs.frame[ctx] << 7);
    EstMem *const par = sEstCc[(uint32_t)(h ^ (h >> 29) ^ (h >> 47)) % CC_EST_VAGAS], *const antes = sEstBase;
    float us, vs;
    int r;
    sCcEst[0]++;
    sEstBase = par;
    if (est_acerta(ctx, 2, d)) {
        r = 1;
        sCcEst[1]++;
        if ((sCcEnxEstraga & 2) && ++sCcEstragos % 7 == 0) {
            d->blendc += 1.0f; /* (BT3_CENARIO_ENXUTO_ESTRAGA: o acerto errado de propósito, na cópia; a vaga fica certa) */
        }
        if (sCcEnxConf) {
            GsDraw c;
            sCcEst[4]++;
            if (draw_state(ctx, 0, 0, 2, &c, &us, &vs) != 1 || memcmp(&c, d, sizeof(c)) != 0) {
                sCcEst[5]++;
            }
        }
    } else {
        r = draw_state(ctx, 0, 0, 2, d, &us, &vs);
        if (r) {
            est_guarda(ctx, 2, d, us, vs);
        } else {
            par[ctx & 1].valido = 0;
            sCcEst[3]++;
        }
        sCcEst[2]++;
    }
    sEstBase = antes;
    return r;
}
/* (BT3_CENARIO_ENXUTO) o número do quadro em gravação (a verificação uma vez por quadro, gs_vu1.c) */
uint32_t GsGpu_CcQuadro(void) {
    return sVdSeq;
}
/* (BT3_CENARIO_ENXUTO) os contadores do estado, para o diário (gs_vu1.c); quem lê zera */
void GsGpu_CcEstConta(uint32_t *c) {
    memcpy(c, sCcEst, sizeof(sCcEst));
    memset(sCcEst, 0, sizeof(sCcEst));
}
/* Uma corrida de lotes de uma cadeia repetida: o GsGpu_DrawVu4 de cada lote, com o estado, o uniforme e o fecho uma vez
   (os lotes da corrida mandam o mesmo A+D e o mesmo PRIM, então o estado e o uniforme são os mesmos, e o caminho normal
   juntaria todos num desenho só: os índices seguem um ao outro). Os vértices vêm da cadeia (o UNPACK que pôs o +3 de cada
   lote), como o Unpack os poria na vu.mem. A mesma corrida já gravada inteira neste quadro (a outra vista) aponta para os índices dela. */
void GsGpu_DrawVu4Corrida(int ctx, const unsigned char *cadeia, const CcLote *lotes, CcCorrida *c) {
    Vu0Uniform *pu;
    GsDraw d;
    float us, vs;
    uint32_t j, lo, hi, n0, dc;

    if (sCcEnx) { /* (BT3_CENARIO_ENXUTO) o estado pela memória das vagas */
        if (!cc_estado(ctx, &d)) {
            for (j = 1; j < c->nlotes; j++) { /* (o caminho normal pediria o estado a cada lote: os mesmos efeitos) */
                cc_estado(ctx, &d);
            }
            return;
        }
    } else if (!DRAW_STATE_VU(ctx, 2, &d, &us, &vs)) {
        for (j = 1; j < c->nlotes; j++) { /* (o caminho normal pediria o estado a cada lote: os mesmos efeitos) */
            DRAW_STATE_VU(ctx, 2, &d, &us, &vs);
        }
        return;
    }
    dc = gsDrawCount;
    if (!sCcEnx || !(d.misc[1] == 0.0f || (dc != 0 && !gsDraws[dc - 1].native && gsDraws[dc - 1].misc[1] != 0.0f &&
                                           gsDraws[dc - 1].target == d.target))) {
        date_snapshot(&d); /* (BT3_CENARIO_ENXUTO: chamado só quando faria algo, a mesma condição da volta dele) */
    }
    if (sCcS.coletando && gsDrawCount != dc && sCcS.nR < CC_SOMBRA_D) {
        cc_item(&sCcS.itR[sCcS.nR++], &gsDraws[gsDrawCount - 1], NULL, 0);
    }
    pu = &gsVuUni[gsVuUniCount]; /* (o mesmo uniforme do GsGpu_DrawVu4) */
    if (vu_const_modo() == 2) {
        int acerto;
        pu = vu4_uniforme((const float *)GsVu1_Constantes(), gGs.xyoffset[ctx], gGs.zbuf[ctx], &acerto);
    } else {
        vu_limpa_constantes(pu, 2);
        memcpy(pu->screen, GsVu1_Constantes(), 64);
        pu->misc[0] = (float)(gGs.xyoffset[ctx] & 0xFFFF) / 16.0f;
        pu->misc[1] = (float)((gGs.xyoffset[ctx] >> 32) & 0xFFFF) / 16.0f;
        pu->misc[2] = ((gGs.zbuf[ctx] >> 24) & 15) == 0 ? 4294967295.0f : ((gGs.zbuf[ctx] >> 24) & 15) == 1 ? 16777215.0f : 65535.0f;
    }
    d.vu = 2;
    if (sCcReusa && !sCcS.sombra && c->quadro == sVdSeq && c->quadro != 0 && c->hi < gsVuVertCount &&
        c->first + c->icount <= gsVuIdxCount) {
        d.first = c->first;
        d.count = c->icount;
        lo = c->lo;
        hi = c->hi;
    } else {
        uint32_t *const idx = gsVuIdx;
        float *const vv = gsVuVerts;
        uint32_t n = gsVuIdxCount, v = gsVuVertCount, i;
        d.first = n;
        n0 = v;
        for (j = 0; j < c->nlotes; j++) {
            const uint32_t cont = lotes[j].count;
            for (i = 0; i + 2 < cont; i++) { /* strip -> triangles, como no GsGpu_DrawVu4 */
                idx[n] = v + i;
                idx[n + 1] = v + i + 1;
                idx[n + 2] = v + i + 2;
                n += 3;
            }
            memcpy(&vv[v * 12], cadeia + lotes[j].voff, cont * 48);
            v += cont;
        }
        gsVuIdxCount = n;
        gsVuVertCount = v;
        d.count = n - d.first;
        lo = n0;
        hi = v - 1;
        c->quadro = sVdSeq;
        c->first = d.first;
        c->icount = d.count;
        c->lo = lo;
        c->hi = hi;
    }
    if (sCcS.coletando) {
        if (sCcS.nR < CC_SOMBRA_D) {
            cc_item(&sCcS.itR[sCcS.nR++], &d, pu, d.count);
        }
        for (j = 0; j < c->nlotes; j++) {
            sCcS.somaR = cc_soma(sCcS.somaR, cadeia + lotes[j].voff, lotes[j].count * 48);
            sCcS.vertR += lotes[j].count;
        }
        if (sCcS.nFaixa < CC_SOMBRA_D) {
            sCcS.faixaR[sCcS.nFaixa][0] = d.first;
            sCcS.faixaR[sCcS.nFaixa][1] = d.count;
            sCcS.faixaR[sCcS.nFaixa][2] = lo;
            sCcS.faixaR[sCcS.nFaixa][3] = hi;
            sCcS.nFaixa++;
        }
    }
    vu_fecho(&d, pu, lo, hi);
}

/* as áreas da sombra e da coleta (a conferência do BT3_CENARIO_CADEIA e a do BT3_LUTADOR_CADEIA), uma vez; 0 sem memória */
static int cc_sombra_aloca(void) {
    if (sCcS.draws != NULL) {
        return 1;
    }
    sCcS.itR = (CcItem *)malloc(CC_SOMBRA_D * sizeof(CcItem));
    sCcS.itS = (CcItem *)malloc(CC_SOMBRA_D * sizeof(CcItem));
    sCcS.faixaR = (uint32_t(*)[4])malloc(CC_SOMBRA_D * 4 * sizeof(uint32_t));
    sCcS.uni = (Vu0Uniform *)malloc(CC_SOMBRA_D * sizeof(Vu0Uniform));
    sCcS.verts = (float *)malloc(CC_SOMBRA_V * 48u);
    sCcS.idx = (uint32_t *)malloc(CC_SOMBRA_I * sizeof(uint32_t));
    sCcS.faixa = (uint32_t *)malloc(CC_SOMBRA_D * 2 * sizeof(uint32_t));
    if (sCcS.itR == NULL || sCcS.itS == NULL || sCcS.faixaR == NULL || sCcS.uni == NULL || sCcS.verts == NULL ||
        sCcS.idx == NULL || sCcS.faixa == NULL) {
        return 0;
    }
    sCcS.draws = (GsDraw *)malloc(CC_SOMBRA_D * sizeof(GsDraw)); /* (por último: é ele que diz que a sombra existe) */
    return sCcS.draws != NULL;
}

static void cenario_liga(void) {
    const char *e = getenv("BT3_CENARIO_CADEIA"), *c = getenv("BT3_CENARIO_CADEIA_CONFERE"), *r = getenv("BT3_CENARIO_CADEIA_REUSA");
    const char *ex = getenv("BT3_CENARIO_ENXUTO"), *exc = getenv("BT3_CENARIO_ENXUTO_CONFERE"), *exe = getenv("BT3_CENARIO_ENXUTO_ESTRAGA");
    const int enx = GS_CHAVE(ex) /* padrão 1 no 360 desde 14/11/2026, consolidado 7 */, enxConf = enx && exc != NULL && atoi(exc) != 0;
    int conf = (c != NULL && atoi(c) != 0) || enxConf; /* (BT3_CENARIO_ENXUTO_CONFERE leva a conferência total junto) */
    char m[360];
    if (!GS_CHAVE(e)) {
        if (enx) {
            divisao_log("BT3_CENARIO_ENXUTO=1 recusado: s\303\263 com o BT3_CENARIO_CADEIA");
        }
        return;
    }
    if (!sVuDir) {
        divisao_log("BT3_CENARIO_CADEIA=1 recusado: s\303\263 com o BT3_VU1_DIRETO; o cen\303\241rio pelo caminho normal");
        return;
    }
    if (conf && !cc_sombra_aloca()) {
        divisao_log("BT3_CENARIO_CADEIA=1: ERRO: sem mem\303\263ria para a confer\303\252ncia; o cen\303\241rio pelo caminho normal");
        return;
    }
    if (!GsVu1_CenarioLiga(conf)) {
        divisao_log("BT3_CENARIO_CADEIA=1: ERRO: sem mem\303\263ria para as cadeias; o cen\303\241rio pelo caminho normal");
        return;
    }
    sCcLiga = 1;
    sCcReusa = r == NULL || atoi(r) != 0;
    { /* (BT3_CENARIO_ENXUTO, padrão 0) */
        extern void GsVu1_CenarioEnxuto(int liga, int confere, int estraga); /* gs_vu1.c */
        const int estraga = enx && exe != NULL ? atoi(exe) & 3 : 0;
        sCcEnx = enx;
        sCcEnxEstraga = estraga;
        sCcEnxConf = enxConf;
        GsVu1_CenarioEnxuto(enx, enxConf, estraga);
        if (enx) {
            divisao_log(enxConf ? "BT3_CENARIO_ENXUTO=1: a verifica\303\247\303\243o da cadeia uma vez por quadro, o A+D da "
                                  "compila\303\247\303\243o, o estado pela mem\303\263ria das vagas e o DATE s\303\263 quando faz "
                                  "algo; confer\303\252ncia (BT3_CENARIO_ENXUTO_CONFERE=1) com a total do BT3_CENARIO_CADEIA"
                                : "BT3_CENARIO_ENXUTO=1: a verifica\303\247\303\243o da cadeia uma vez por quadro, o A+D da "
                                  "compila\303\247\303\243o, o estado pela mem\303\263ria das vagas e o DATE s\303\263 quando faz "
                                  "algo");
            if (estraga) {
                divisao_log(estraga == 1 ? "BT3_CENARIO_ENXUTO_ESTRAGA=1: uma corrida em cada sete com o A+D com o bit 0 do dado "
                                           "trocado (a confer\303\252ncia tem de acusar; a imagem fica errada)"
                            : estraga == 2 ? "BT3_CENARIO_ENXUTO_ESTRAGA=2: um acerto em cada sete da mem\303\263ria do estado "
                                             "com o blendc mudado (a confer\303\252ncia tem de acusar; a imagem fica errada)"
                                           : "BT3_CENARIO_ENXUTO_ESTRAGA=3: o A+D com o bit 0 do dado trocado e o acerto do "
                                             "estado com o blendc mudado, cada um uma vez em cada sete (a confer\303\252ncia tem "
                                             "de acusar; a imagem fica errada)");
            }
        }
    }
    sprintf(m, "BT3_CENARIO_CADEIA=1 (%s): as cadeias do cen\303\241rio (programa 4) compiladas uma vez e repetidas sem o VIF, o Unpack e "
               "a VU1 de cada lote (%u KB); reaproveitamento dentro do quadro %s (BT3_CENARIO_CADEIA_REUSA)%s",
            GS_CHAVE_ORIGEM(e), GsVu1_CenarioBytes() >> 10, sCcReusa ? "sim" : "n\303\243o",
            conf ? "; confer\303\252ncia total contra o caminho normal (BT3_CENARIO_CADEIA_CONFERE=1)" : "");
    divisao_log(m);
}

/* ---- (BT3_LUTADOR_CADEIA=1; padrão 1 no 360 desde 14/11/2026; só com o BT3_VU1_DIRETO) a gravação das cadeias dos lutadores repetidas
   (port/x360/include/lutador_cadeia.h, gs_vu1.c GsVu1_LutadorCadeia). BT3_LUTADOR_CADEIA_CONFERE=1: cada repetição
   conferida contra o caminho normal na sombra das listas do BT3_CENARIO_CADEIA_CONFERE. BT3_LUTADOR_CADEIA_REUSA=0: sem o
   reaproveitamento dos índices e dos vértices de um lote dentro do quadro.

   Cada lote vira o que o GsGpu_DrawVu0 faria com ele, na mesma ordem (no programa 0 a camada 0 e a 1 alternadas), sem a busca
   das vistas, sem o uniforme refeito e sem o fecho completo:
     - o estado (draw_state_vu) é pedido no primeiro lote da corrida, com o GS como o caminho normal o deixa (quem chama
       manda o A+D e o PRIM antes); nos lotes seguintes o caminho normal acertaria a memória do estado (as camadas ficam
       em contextos diferentes e a cadeia só escreve o TEX0 e o PRIM delas), e GsGpu_LcReusa confere isso no fim do
       primeiro lote, com a mesma condição do est_acerta que não chama o texture_get; senão cada lote refaz tudo
       (quem chama manda o A+D e o PRIM de novo);
     - o uniforme depende só das constantes do CALL, do contexto e da camada: montado uma vez por CALL e camada, numa vaga
       só (os desenhos da camada apontam todos para ela; o backend troca as constantes só quando o índice muda);
     - os índices e os vértices do lote ficam onde a primeira emissão do quadro os pôs (o LcLote: a camada 1, as outras
       vistas e o programa 2 apontam para lá), como o BT3_VISTAS_UNICO faria;
     - o fecho junta ao desenho anterior pelas mesmas regras do vu_fecho (o mesmo estado, os índices contíguos, o mesmo
       uniforme); a marca do toon (BT3_TOON_UNICO) e o DATE como no GsGpu_DrawVu0. ---- */
#define LC_PKT64(x) PS2_PKT64(x)
#include "../../x360/include/lutador_cadeia.h"
int GsVu1_LutadorLiga(int confere); /* gs_vu1.c */
void GsVu1_LutadorRapido(int liga);
void GsVu1_LutadorEnxuto(int liga);
unsigned GsVu1_LutadorBytes(void);
void GsVu1_LutadorResumo(unsigned quadros);
static int sLcReusa;
/* a camada de uma corrida (0 e 1 do programa 0, 2 do programa 2) */
static struct {
    int ok, reusa, ctx, temU, uni;
    uint64_t prim;      /* o gGs.prim quando o estado foi pedido (o PRIM da camada) */
    GsDraw d, d0;       /* o estado (com o pipeline da sombra na camada 2) e o que o draw_state_vu devolveu */
    Tex *etex;          /* a textura que o acerto da memória do estado põe no sLast */
    Vu0Uniform u;
} sLcCam[3];
static struct {
    uint32_t desenhos, rapidos, estados, gravados, reaproveitados, juntados, estAcertos, estCompletos;
} sLcD;
/* (BT3_LUTADOR_RAPIDO=1; padrão 1 no 360 desde 14/11/2026; só com o BT3_LUTADOR_CADEIA) O que ainda sobrava da repetição, no Tag Team de quatro
   vistas (perfil do console, bt4-consolidado3): o estado pedido no primeiro lote de cada corrida (uns 1.140 por quadro, a
   maior parte falhas da memória do estado, que guarda um só por contexto e é trocada a cada corrida de outro material) e
   o desenho de cada lote (o GsGpu_LcDesenha com o fecho completo, uns 3.500 por quadro). Com a chave:
     - o estado das camadas dos lutadores vem de uma memória do estado com LC_EST_VAGAS pares de vagas (a mesma EstMem, o
       mesmo est_acerta e o mesmo est_guarda, pelo sEstBase como o BT3_GIF_ESTADO), escolhidos pelo TEX0, o PRIM, a tesoura
       e o FRAME do contexto: as corridas de cada material, de cada lutador e de cada vista, acertam a sua. A chave da vaga é a
       inteira do est_acerta (o quadro, os registradores do contexto, o PRIM, o TEXA, a tabela de alvos, a textura viva), então
       o acerto dá o que o draw_state daria; as vagas sEst da VU1 ficam para os outros programas;
     - os lotes seguintes da corrida que não refazem o estado (GsGpu_LcReusa) vão de uma vez (GsGpu_LcRapidos): o desenho
       escrito direto na lista a partir do da corrida, sem a cópia intermediária, e o fecho decidido pelo que se sabe (o
       anterior com o uniforme da outra camada não junta: os dois diferem no misc.w; com o mesmo uniforme e o mesmo estado,
       junta só com os índices contíguos), o resto (a marca do toon, o DATE, o alfa, a faixa, a coleta da conferência) como no
       GsGpu_LcDesenha. */
#define LC_EST_VAGAS 64u
static int sLcRapido, sLcEstraga, sLcEnxuto; /* (sLcEnxuto: BT3_LUTADOR_ENXUTO, mais abaixo) */
static EstMem sEstLc[LC_EST_VAGAS][2];
static EstMem *sLcEst[3]; /* a vaga do estado de cada camada na corrida */

/* tudo o que a cadeia desenha cabe no quadro, mesmo pelo caminho normal sem as vistas (os vértices e os índices duas vezes,
   por lote dois desenhos e dois do DATE, dois uniformes): o caminho normal aceitaria todos os lotes */
int GsGpu_LcCabe(uint32_t nv, uint32_t ni, uint32_t nlotes) {
    return gsInterp <= 0 && gsVuVertCount + 2 * nv <= CAP_VU_VERTS && gsVuIdxCount + 2 * ni <= CAP_VU_IDX &&
           gsDrawCount + 4 * nlotes + 1 < CAP_DRAWS && gsVuUniCount + 2 * nlotes < CAP_VU_UNIFORMS;
}

/* um CALL novo: nenhum uniforme montado */
void GsGpu_LcInicio(void) {
    sLcCam[0].temU = sLcCam[1].temU = sLcCam[2].temU = 0;
}

/* o bloco uniforme do GsGpu_DrawVu0 (as mesmas contas, na mesma ordem) */
static void lc_uniforme(Vu0Uniform *pu, const float *consts, int ctx, int layer) {
    memcpy(pu->boneA, &consts[0], 64);
    memcpy(pu->boneB, &consts[16], 64);
    memcpy(pu->pivotA, &consts[32], 16);
    memcpy(pu->pivotB, &consts[36], 16);
    memcpy(pu->screen, &consts[56], 64);
    pu->light[0] = consts[40]; pu->light[1] = consts[44]; pu->light[2] = consts[48]; pu->light[3] = consts[52];
    memcpy(pu->color0, &consts[88], 16);
    memcpy(pu->color1, &consts[92], 16);
    pu->misc[0] = (float)(gGs.xyoffset[ctx] & 0xFFFF) / 16.0f;
    pu->misc[1] = (float)((gGs.xyoffset[ctx] >> 32) & 0xFFFF) / 16.0f;
    pu->misc[2] = ((gGs.zbuf[ctx] >> 24) & 15) == 0 ? 4294967295.0f : ((gGs.zbuf[ctx] >> 24) & 15) == 1 ? 16777215.0f : 65535.0f;
    pu->misc[3] = (float)layer;
    pu->light2[0] = consts[41]; pu->light2[1] = consts[45]; pu->light2[2] = consts[49]; pu->light2[3] = consts[53];
}

/* o estado da camada no lote de agora (o GS como o hle_program0 / hle_program2 o deixam antes do GsGpu_DrawVu0) */
void GsGpu_LcEstado(int layer, int ctx, const float *consts) {
    float us, vs;
    if (!sLcCam[layer].temU || sLcCam[layer].ctx != ctx) {
        lc_uniforme(&sLcCam[layer].u, consts, ctx, layer);
        sLcCam[layer].temU = 1;
        sLcCam[layer].uni = -1;
    }
    sLcCam[layer].ctx = ctx;
    sLcCam[layer].prim = gGs.prim;
    sLcCam[layer].reusa = 0;
    sLcD.estados++;
    if (sLcRapido) { /* (BT3_LUTADOR_RAPIDO) o draw_state_vu numa vaga da memória escolhida pela chave */
        uint64_t h = gGs.tex0[ctx] ^ (gGs.prim << 23) ^ (gGs.scissor[ctx] * 0x9E3779B97F4A7C15ull) ^ (gGs.frame[ctx] << 7);
        EstMem *par = sEstLc[(uint32_t)(h ^ (h >> 29) ^ (h >> 47)) % LC_EST_VAGAS];
        sEstBase = par;
        if (est_acerta(ctx, 1, &sLcCam[layer].d)) {
            sLcCam[layer].ok = 1;
            sLcD.estAcertos++;
        } else {
            sLcCam[layer].ok = draw_state(ctx, 0, 0, 1, &sLcCam[layer].d, &us, &vs);
            if (sLcCam[layer].ok) {
                est_guarda(ctx, 1, &sLcCam[layer].d, us, vs);
            } else {
                par[ctx & 1].valido = 0;
            }
            sLcD.estCompletos++;
        }
        sEstBase = sEst;
        sLcEst[layer] = &par[ctx & 1];
    } else {
        sLcCam[layer].ok = DRAW_STATE_VU(ctx, 1, &sLcCam[layer].d, &us, &vs);
        sLcEst[layer] = &sEst[ctx & 1];
    }
    if (sLcCam[layer].ok) {
        if (!sLcEnxuto) { /* (BT3_LUTADOR_ENXUTO: o GsGpu_LcReusa não compara o desenho) */
            sLcCam[layer].d0 = sLcCam[layer].d;
        }
        if (layer == 2 && sLcCam[layer].d.misc[1] == 1.0f && sLcCam[layer].d.misc[2] != 0.0f) {
            sLcCam[layer].d.pipeline = pipeline_get(ctx, 0, 1, 1); /* (como no GsGpu_DrawVu0) */
        }
    }
}

/* 1 se o draw_state_vu desta camada nos lotes seguintes da corrida acertaria a memória do estado sem chamar o texture_get
   (as condições do est_acerta com o PRIM da camada), devolvendo o mesmo estado: então o estado vale como está, e o efeito
   do acerto (o sLast) é posto por desenho */
int GsGpu_LcReusa(int layer) {
    const int ctx = sLcCam[layer].ctx;
    EstMem *e = sLcEst[layer]; /* (a vaga que o GsGpu_LcEstado usou: a sEst da VU1, ou a do BT3_LUTADOR_RAPIDO) */
    Tex *t;
    sLcCam[layer].reusa = 0;
    if (!sLcCam[layer].ok || !e->valido || e->vu != 1 || e->quadro != gGsFrame || e->alvos != sAlvosMuda ||
        e->prim != sLcCam[layer].prim || e->t0 != gGs.tex0[ctx] || e->test != gGs.test[ctx] || e->cl != gGs.clamp[ctx] ||
        e->sc != gGs.scissor[ctx] || e->frame != gGs.frame[ctx] || e->zbuf != gGs.zbuf[ctx] || e->alpha != gGs.alpha[ctx] ||
        e->fba != gGs.fba[ctx] || e->tex1 != gGs.tex1[ctx] || e->texa != gGs.texa || e->white != gsWhite ||
        e->pack != sTexPackOn || (!sLcEnxuto && memcmp(&e->d, &sLcCam[layer].d0, sizeof(GsDraw)) != 0)) {
        return 0;
    }
    t = e->tex;
    if (t != NULL && (e->src >= 0 || e->epoch != gGsPageEpoch || !(t < &sTex[gsTexCount]) || t->tex != e->d.tex ||
                      t->tex0 != (e->t0 & 0x1FFFFFFFFFFFFFFFull) || t->texa != e->texa || t->gen != e->gen)) {
        return 0;
    }
    sLcCam[layer].etex = t;
    sLcCam[layer].reusa = 1;
    return 1;
}

/* o fecho do vu_fecho com o uniforme da camada numa vaga só */
static void lc_fecho(GsDraw *d, int layer, uint32_t lo, uint32_t hi) {
    GsDraw *last;
    const Vu0Uniform *pu = &sLcCam[layer].u;
    gsTargets[d->target].draws++;
    gsTargets[d->target].gen = gGsPageGen[gsTargets[d->target].fbp & 511];
    last = gsDrawCount ? &gsDraws[gsDrawCount - 1] : NULL;
    if (last != NULL && same_state_vu(last, d) && VISTAS_JUNTA(last, d) &&
        (last->uniform == sLcCam[layer].uni || vu_uniforme_igual(&gsVuUni[last->uniform], pu))) {
#ifdef GS_ALFA
        gs_alfa_junta(sAlfa[sJogo], gsDrawCount - 1, gs_alfa_vu(pu, 0, d->count), 1);
#endif
        vu_faixa(gsDrawCount - 1, lo, hi, 1);
        last->count += d->count;
        sLcD.juntados++;
        return;
    }
    if (sLcCam[layer].uni < 0) {
        gsVuUni[gsVuUniCount] = *pu;
        sLcCam[layer].uni = (int)gsVuUniCount++;
    }
    d->uniform = sLcCam[layer].uni;
#ifdef GS_ALFA
    gs_alfa_junta(sAlfa[sJogo], gsDrawCount, gs_alfa_vu(pu, 0, d->count), 0);
#endif
    vu_faixa(gsDrawCount, lo, hi, 0);
    gsDraws[gsDrawCount++] = *d;
#if defined(PORT_BIG_ENDIAN) || defined(BT3_GPU_FALSO)
#ifdef GS_LOTES
    GS_RELOGIO();
    gs_lotes_passo();
#else
    GS_RELOGIO();
#endif
#else
    GS_RELOGIO();
#endif
}

/* Um lote numa camada: o GsGpu_DrawVu0 dele. vdados são os vértices na cadeia (o +5 do lote, como o Unpack os poria na
   vu.mem); vident, o lugar deles na vu.mem do caminho normal (a identidade que a marca do toon compara); rapido: o estado da
   corrida vale (GsGpu_LcReusa), senão o GsGpu_LcEstado deste lote acabou de pedi-lo. */
void GsGpu_LcDesenha(int layer, int rapido, const unsigned char *vdados, const void *vident, uint32_t count, LcLote *m) {
    uint32_t toonA = toon_entrada(layer, (const float *)vident, count), toonAntes, lo, hi, dc;
    GsDraw d;

    if (rapido) {
        d = sLcCam[layer].d;
        if (sLcCam[layer].etex != NULL) {
            sLast = sLcCam[layer].etex; /* (o efeito do acerto do est_acerta) */
        }
        sLcD.rapidos++;
    } else if (!sLcCam[layer].ok) {
        return; /* (o draw_state recusou: o GsGpu_DrawVu0 volta aqui, depois da marca do toon) */
    } else {
        d = sLcCam[layer].d;
    }
    sLcD.desenhos++;
    dc = gsDrawCount;
    date_snapshot(&d);
    if (sCcS.coletando && gsDrawCount != dc && sCcS.nR < CC_SOMBRA_D) {
        cc_item(&sCcS.itR[sCcS.nR++], &gsDraws[gsDrawCount - 1], NULL, 0);
    }
#ifdef GS_ALFA
    sAlfaVu = 0;
#endif
    d.vu = 1;
    if (sLcReusa && !sCcS.sombra && m->quadro == sVdSeq && m->quadro != 0 && m->hi < gsVuVertCount &&
        m->first + m->icount <= gsVuIdxCount) {
        d.first = m->first;
        d.count = m->icount;
        lo = m->lo;
        hi = m->hi;
        sLcD.reaproveitados++;
    } else {
        uint32_t *const idx = gsVuIdx;
        const uint32_t base = gsVuVertCount;
        uint32_t n = gsVuIdxCount, i;
        d.first = n;
        for (i = 0; i + 2 < count; i++) { /* strip -> triangles, como no GsGpu_DrawVu0 */
            idx[n] = base + i;
            idx[n + 1] = base + i + 1;
            idx[n + 2] = base + i + 2;
            n += 3;
        }
        gsVuIdxCount = n;
        d.count = n - d.first;
        memcpy(&gsVuVerts[base * 12], vdados, count * 48);
        gsVuVertCount = base + count;
        lo = base;
        hi = base + count - 1;
        if (!sCcS.sombra) {
            m->quadro = sVdSeq;
            m->first = d.first;
            m->icount = d.count;
            m->lo = lo;
            m->hi = hi;
        }
        sLcD.gravados++;
    }
    toonAntes = gsDrawCount;
    if (toonA != 0xFFFFFFFFu && toonA + 1 == gsDrawCount) {
        d.src = 1; /* (BT3_TOON_UNICO) os mesmos vértices e a mesma contagem do desenho anterior */
    }
    if (sCcS.coletando) {
        if (sCcS.nR < CC_SOMBRA_D) {
            cc_item(&sCcS.itR[sCcS.nR++], &d, &sLcCam[layer].u, d.count);
        }
        sCcS.somaR = cc_soma(sCcS.somaR, vdados, count * 48);
        sCcS.vertR += count;
        if (sCcS.nFaixa < CC_SOMBRA_D) {
            sCcS.faixaR[sCcS.nFaixa][0] = d.first;
            sCcS.faixaR[sCcS.nFaixa][1] = d.count;
            sCcS.faixaR[sCcS.nFaixa][2] = lo;
            sCcS.faixaR[sCcS.nFaixa][3] = hi;
            sCcS.nFaixa++;
        }
    }
    lc_fecho(&d, layer, lo, hi);
    if (gsDrawCount == toonAntes + 1) {
        sToonAnt.desenho = toonAntes; /* (abriu um desenho; só é lido com a chave) */
    }
}

/* (BT3_LUTADOR_RAPIDO) Os lotes i0 .. i0 + n - 1 de uma corrida cujo estado vale (GsGpu_LcReusa deu 1 nas camadas), cada um
   com o que o GsGpu_LcDesenha rápido faria, na mesma ordem: prog2 0, as camadas 0 e 1 por lote; 1, a camada 2. b é a
   cadeia; vmem, a vu.mem (o lugar dos vértices do lote no caminho normal é a identidade da marca do toon: o TOP do lote,
   BASE nos pares e BASE + OFFSET nos ímpares, mais 5). */
void GsGpu_LcRapidos(int prog2, const unsigned char *b, LcLote *l, uint32_t i0, uint32_t n, const unsigned char *vmem, uint32_t base,
                     uint32_t ofst) {
    const int c0 = prog2 ? 2 : 0, c1 = prog2 ? 2 : 1;
    GsDraw *t;
    uint32_t j, toonA, toonAntes, lo, hi, first, icount, dc;
    int layer, junta, alto[3];

    for (layer = c0; layer <= c1; layer++) {
        sLcCam[layer].d.vu = 1;
#ifdef GS_ALFA
        alto[layer] = gs_alfa_vu(&sLcCam[layer].u, 0, 1); /* (o count só pesa quando é 0, e todo lote tem índices) */
#else
        alto[layer] = 0;
#endif
    }
#ifdef GS_ALFA
    sAlfaVu = 0;
#endif
    for (j = 0; j < n; j++) {
        LcLote *m = &l[i0 + j];
        const uint32_t count = m->count;
        const unsigned char *vd = b + m->voff;
        const void *vid = vmem + ((((base + (((i0 + j) & 1) ? ofst : 0)) & 0x3FF) + LC_CAB) * 16);
        for (layer = c0; layer <= c1; layer++) {
            t = &sLcCam[layer].d;
            toonA = toon_entrada(layer, (const float *)vid, count);
            if (sLcCam[layer].etex != NULL) {
                sLast = sLcCam[layer].etex; /* (o efeito do acerto do est_acerta) */
            }
            sLcD.rapidos++;
            sLcD.desenhos++;
            dc = gsDrawCount;
            date_snapshot(t);
            if (sCcS.coletando && gsDrawCount != dc && sCcS.nR < CC_SOMBRA_D) {
                cc_item(&sCcS.itR[sCcS.nR++], &gsDraws[gsDrawCount - 1], NULL, 0);
            }
            if (sLcReusa && !sCcS.sombra && m->quadro == sVdSeq && m->quadro != 0 && m->hi < gsVuVertCount &&
                m->first + m->icount <= gsVuIdxCount) {
                first = m->first;
                icount = m->icount;
                lo = m->lo;
                hi = m->hi;
                sLcD.reaproveitados++;
            } else {
                uint32_t *const idx = gsVuIdx;
                const uint32_t vb = gsVuVertCount;
                uint32_t q = gsVuIdxCount, i;
                first = q;
                for (i = 0; i + 2 < count; i++) { /* strip -> triangles, como no GsGpu_DrawVu0 */
                    idx[q] = vb + i;
                    idx[q + 1] = vb + i + 1;
                    idx[q + 2] = vb + i + 2;
                    q += 3;
                }
                gsVuIdxCount = q;
                icount = q - first;
                memcpy(&gsVuVerts[vb * 12], vd, count * 48);
                gsVuVertCount = vb + count;
                lo = vb;
                hi = vb + count - 1;
                if (!sCcS.sombra) {
                    m->quadro = sVdSeq;
                    m->first = first;
                    m->icount = icount;
                    m->lo = lo;
                    m->hi = hi;
                }
                sLcD.gravados++;
            }
            toonAntes = gsDrawCount;
            if (sCcS.coletando) {
                GsDraw d = *t;
                d.first = first;
                d.count = icount;
                if (toonA != 0xFFFFFFFFu && toonA + 1 == gsDrawCount && !sLcEstraga) {
                    d.src = 1; /* (BT3_LUTADOR_RAPIDO_ESTRAGA=1: o erro de propósito vai também para a coleta) */
                }
                if (sCcS.nR < CC_SOMBRA_D) {
                    cc_item(&sCcS.itR[sCcS.nR++], &d, &sLcCam[layer].u, icount);
                }
                sCcS.somaR = cc_soma(sCcS.somaR, vd, count * 48);
                sCcS.vertR += count;
                if (sCcS.nFaixa < CC_SOMBRA_D) {
                    sCcS.faixaR[sCcS.nFaixa][0] = first;
                    sCcS.faixaR[sCcS.nFaixa][1] = icount;
                    sCcS.faixaR[sCcS.nFaixa][2] = lo;
                    sCcS.faixaR[sCcS.nFaixa][3] = hi;
                    sCcS.nFaixa++;
                }
            }
            /* o fecho (lc_fecho), decidido pelo que se sabe do anterior */
            gsTargets[t->target].draws++;
            gsTargets[t->target].gen = gGsPageGen[gsTargets[t->target].fbp & 511];
            junta = 0;
            if (gsDrawCount != 0) {
                const GsDraw *last = &gsDraws[gsDrawCount - 1];
                const int outra = layer == 0 ? sLcCam[1].uni : layer == 1 ? sLcCam[0].uni : -1;
                if (last->native || (!prog2 && outra >= 0 && last->uniform == outra)) {
                    junta = 0; /* (um nativo não junta; o da outra camada tem outro misc.w no uniforme) */
                } else {
                    GsDraw d = *t;
                    d.first = first;
                    d.count = icount;
                    junta = same_state_vu(last, &d) && VISTAS_JUNTA(last, &d) &&
                            (last->uniform == sLcCam[layer].uni || vu_uniforme_igual(&gsVuUni[last->uniform], &sLcCam[layer].u));
                }
            }
            if (junta) {
#ifdef GS_ALFA
                gs_alfa_junta(sAlfa[sJogo], gsDrawCount - 1, alto[layer], 1);
#endif
                vu_faixa(gsDrawCount - 1, lo, hi, 1);
                gsDraws[gsDrawCount - 1].count += icount;
                sLcD.juntados++;
            } else {
                GsDraw *nd = &gsDraws[gsDrawCount];
                if (sLcCam[layer].uni < 0) {
                    gsVuUni[gsVuUniCount] = sLcCam[layer].u;
                    sLcCam[layer].uni = (int)gsVuUniCount++;
                }
                *nd = *t;
                nd->first = first;
                nd->count = icount;
                nd->uniform = sLcCam[layer].uni;
                if (toonA != 0xFFFFFFFFu && toonA + 1 == gsDrawCount && !sLcEstraga) {
                    nd->src = 1; /* (BT3_TOON_UNICO) os mesmos vértices e a mesma contagem do desenho anterior */
                }
#ifdef GS_ALFA
                gs_alfa_junta(sAlfa[sJogo], gsDrawCount, alto[layer], 0);
#endif
                vu_faixa(gsDrawCount, lo, hi, 0);
                gsDrawCount++;
#if defined(PORT_BIG_ENDIAN) || defined(BT3_GPU_FALSO)
#ifdef GS_LOTES
                GS_RELOGIO();
                gs_lotes_passo();
#else
                GS_RELOGIO();
#endif
#else
                GS_RELOGIO();
#endif
            }
            if (gsDrawCount == toonAntes + 1) {
                sToonAnt.desenho = toonAntes; /* (abriu um desenho; só é lido com a chave) */
            }
        }
    }
}

/* (BT3_LUTADOR_ENXUTO=1, padrão 0; só com o BT3_LUTADOR_RAPIDO) O custo por desenho dos lutadores (perfil do console com
   tudo ligado, bt4-consolidado5: uns 3.500 desenhos por quadro, o GsGpu_LcRapidos a 1,1 us e o GsGpu_LcDesenha a 1,6 us por
   desenho, e um Gs_Gif por camada de cada corrida). Os desenhos, a ordem e o fecho são os mesmos; sai o que é fixo:
     - o primeiro lote de cada corrida também vai pelo caminho do lote rápido (lc_enx_um), não pelo GsGpu_LcDesenha: o
       fecho completo só quando o anterior não é conhecido (nativo, ou o uniforme da outra camada, não juntam);
     - a pergunta do fecho e a do DATE sem cópia do desenho (o estado da corrida é lido no lugar; os campos que o
       same_state_vu compara são os mesmos), a chamada do date_snapshot só quando ele faria algo, e o desenho copiado para a
       lista palavra a palavra;
     - no gs_vu1.c, o A+D das duas camadas num Gs_Gif só, tirado da corrida compilada (lc_pacote_ad), com o PRIM e o
       contexto da corrida (lc_prim, lc_ctx);
     - o GsGpu_LcReusa sem a comparação do desenho inteiro com a memória do estado (com o BT3_LUTADOR_RAPIDO a vaga é a do
       GsGpu_LcEstado, que acabou de pôr ou de copiar o mesmo desenho), e o GsGpu_LcEstado sem guardar a cópia dele. */
/* (código frio do lc_enx_um, fora dele para o cl não salvar no prólogo do caminho de sempre os registradores que só a coleta
   da conferência usa; GS_FRIO em gs_internal.h) a sombra da coleta para o desenho que o date_snapshot acabou de pôr */
static GS_FRIO void lc_enx_coleta_date(uint32_t dc) {
    if (sCcS.coletando && gsDrawCount != dc && sCcS.nR < CC_SOMBRA_D) {
        cc_item(&sCcS.itR[sCcS.nR++], &gsDraws[gsDrawCount - 1], NULL, 0);
    }
}

/* a coleta do lote (sCcS.coletando): o desenho copiado com a faixa dele, a soma dos vértices e a faixa */
static GS_FRIO void lc_enx_coleta(int layer, const GsDraw *t, const unsigned char *vd, uint32_t count, uint32_t toonA, uint32_t first,
                                  uint32_t icount, uint32_t lo, uint32_t hi) {
    GsDraw d = *t;
    d.first = first;
    d.count = icount;
    if (toonA != 0xFFFFFFFFu && toonA + 1 == gsDrawCount && !sLcEstraga) {
        d.src = 1; /* (BT3_LUTADOR_RAPIDO_ESTRAGA=1: o erro de propósito vai também para a coleta) */
    }
    if (sCcS.nR < CC_SOMBRA_D) {
        cc_item(&sCcS.itR[sCcS.nR++], &d, &sLcCam[layer].u, icount);
    }
    sCcS.somaR = cc_soma(sCcS.somaR, vd, count * 48);
    sCcS.vertR += count;
    if (sCcS.nFaixa < CC_SOMBRA_D) {
        sCcS.faixaR[sCcS.nFaixa][0] = first;
        sCcS.faixaR[sCcS.nFaixa][1] = icount;
        sCcS.faixaR[sCcS.nFaixa][2] = lo;
        sCcS.faixaR[sCcS.nFaixa][3] = hi;
        sCcS.nFaixa++;
    }
}

/* um lote numa camada: o GsGpu_LcDesenha (rapido 0: o estado acabou de ser pedido) ou o lote do GsGpu_LcRapidos (1) */
static void lc_enx_um(int layer, int rapido, int prog2, LcLote *m, const unsigned char *vd, const void *vid) {
    GsDraw *t = &sLcCam[layer].d;
    const uint32_t count = m->count;
    uint32_t toonA = toon_entrada(layer, (const float *)vid, count), toonAntes, lo, hi, first, icount, k;
    int junta, alto;

    if (rapido) {
        if (sLcCam[layer].etex != NULL) {
            sLast = sLcCam[layer].etex; /* (o efeito do acerto do est_acerta) */
        }
        sLcD.rapidos++;
    } else if (!sLcCam[layer].ok) {
        return; /* (o draw_state recusou: o GsGpu_DrawVu0 volta aqui, depois da marca do toon) */
    }
    sLcD.desenhos++;
    t->vu = 1;
    { /* o date_snapshot, chamado só quando faria algo (a mesma condição da volta dele) */
        const GsDraw *prev = gsDrawCount ? &gsDraws[gsDrawCount - 1] : NULL;
        if (!(t->misc[1] == 0.0f || (prev != NULL && !prev->native && prev->misc[1] != 0.0f && prev->target == t->target))) {
            const uint32_t dc = gsDrawCount;
            date_snapshot(t);
            if (sCcS.coletando) {
                lc_enx_coleta_date(dc);
            }
        }
    }
#ifdef GS_ALFA
    sAlfaVu = 0;
#endif
    if (sLcReusa && !sCcS.sombra && m->quadro == sVdSeq && m->quadro != 0 && m->hi < gsVuVertCount &&
        m->first + m->icount <= gsVuIdxCount) {
        first = m->first;
        icount = m->icount;
        lo = m->lo;
        hi = m->hi;
        sLcD.reaproveitados++;
    } else {
        uint32_t *const idx = gsVuIdx;
        const uint32_t vb = gsVuVertCount;
        uint32_t q = gsVuIdxCount, i;
        first = q;
        for (i = 0; i + 2 < count; i++) { /* strip -> triangles, como no GsGpu_DrawVu0 */
            idx[q] = vb + i;
            idx[q + 1] = vb + i + 1;
            idx[q + 2] = vb + i + 2;
            q += 3;
        }
        gsVuIdxCount = q;
        icount = q - first;
        memcpy(&gsVuVerts[vb * 12], vd, count * 48);
        gsVuVertCount = vb + count;
        lo = vb;
        hi = vb + count - 1;
        if (!sCcS.sombra) {
            m->quadro = sVdSeq;
            m->first = first;
            m->icount = icount;
            m->lo = lo;
            m->hi = hi;
        }
        sLcD.gravados++;
    }
    toonAntes = gsDrawCount;
    if (sCcS.coletando) {
        lc_enx_coleta(layer, t, vd, count, toonA, first, icount, lo, hi);
    }
    /* o fecho (lc_fecho): o anterior nativo ou com o uniforme da outra camada não junta; senão as regras do vu_fecho, com o
       estado da corrida no lugar do desenho (o same_state_vu não lê o first, o count, o src nem o uniform) */
    gsTargets[t->target].draws++;
    gsTargets[t->target].gen = gGsPageGen[gsTargets[t->target].fbp & 511];
    junta = 0;
    if (gsDrawCount != 0) {
        const GsDraw *last = &gsDraws[gsDrawCount - 1];
        const int outra = layer == 0 ? sLcCam[1].uni : layer == 1 ? sLcCam[0].uni : -1;
        if (!last->native && !(!prog2 && outra >= 0 && last->uniform == outra)) {
            junta = same_state_vu(last, t) &&
                    ((!sVistasLiga && !sCcLiga && !sLcLiga) || vv_contiguo(last->first, last->count, first)) &&
                    (last->uniform == sLcCam[layer].uni || vu_uniforme_igual(&gsVuUni[last->uniform], &sLcCam[layer].u));
        }
    }
#ifdef GS_ALFA
    alto = gs_alfa_vu(&sLcCam[layer].u, 0, icount);
#else
    alto = 0;
#endif
    if (junta) {
#ifdef GS_ALFA
        gs_alfa_junta(sAlfa[sJogo], gsDrawCount - 1, alto, 1);
#endif
        vu_faixa(gsDrawCount - 1, lo, hi, 1);
        gsDraws[gsDrawCount - 1].count += icount;
        sLcD.juntados++;
    } else {
        uint32_t *nd = (uint32_t *)&gsDraws[gsDrawCount];
        const uint32_t *ts = (const uint32_t *)t;
        if (sLcCam[layer].uni < 0) {
            gsVuUni[gsVuUniCount] = sLcCam[layer].u;
            sLcCam[layer].uni = (int)gsVuUniCount++;
        }
        for (k = 0; k < sizeof(GsDraw) / 4; k++) { /* (palavra a palavra: o memcpy de 140 bytes era uma chamada por desenho) */
            nd[k] = ts[k];
        }
        gsDraws[gsDrawCount].first = first;
        gsDraws[gsDrawCount].count = icount;
        gsDraws[gsDrawCount].uniform = sLcCam[layer].uni;
        if (toonA != 0xFFFFFFFFu && toonA + 1 == gsDrawCount && !sLcEstraga) {
            gsDraws[gsDrawCount].src = 1; /* (BT3_TOON_UNICO) os mesmos vértices e a mesma contagem do desenho anterior */
        }
#ifdef GS_ALFA
        gs_alfa_junta(sAlfa[sJogo], gsDrawCount, alto, 0);
#endif
        vu_faixa(gsDrawCount, lo, hi, 0);
        gsDrawCount++;
#if defined(PORT_BIG_ENDIAN) || defined(BT3_GPU_FALSO)
#ifdef GS_LOTES
        GS_RELOGIO();
        gs_lotes_passo();
#else
        GS_RELOGIO();
#endif
#else
        GS_RELOGIO();
#endif
    }
    if (gsDrawCount == toonAntes + 1) {
        sToonAnt.desenho = toonAntes; /* (abriu um desenho; só é lido com a chave) */
    }
}

/* (BT3_LUTADOR_ENXUTO) o lote i da cadeia b na camada (o estado acabou de ser pedido); vmem, base e ofst como no
   GsGpu_LcRapidos */
void GsGpu_LcEnxLote(int prog2, int layer, const unsigned char *b, LcLote *l, uint32_t i, const unsigned char *vmem, uint32_t base,
                     uint32_t ofst) {
    lc_enx_um(layer, 0, prog2, &l[i], b + l[i].voff, vmem + (lc_topo(base, ofst, i) + LC_CAB) * 16);
}

/* (BT3_LUTADOR_ENXUTO) o GsGpu_LcRapidos */
void GsGpu_LcEnxRapidos(int prog2, const unsigned char *b, LcLote *l, uint32_t i0, uint32_t n, const unsigned char *vmem, uint32_t base,
                        uint32_t ofst) {
    uint32_t j;
    for (j = 0; j < n; j++) {
        LcLote *m = &l[i0 + j];
        const unsigned char *vd = b + m->voff;
        const void *vid = vmem + (lc_topo(base, ofst, i0 + j) + LC_CAB) * 16;
        if (prog2) {
            lc_enx_um(2, 1, 1, m, vd, vid);
        } else {
            lc_enx_um(0, 1, 0, m, vd, vid);
            lc_enx_um(1, 1, 0, m, vd, vid);
        }
    }
}

/* (a conferência) 0: guarda a memória do estado, o sLast e a marca do toon de antes da repetição; 1: guarda os da
   repetição e põe de volta os de antes (a sombra começa de onde o caminho normal começaria); 2: 1 se os do caminho normal
   (a sombra) diferem dos da repetição (a marca do toon sem o número do desenho, que na sombra é outro) */
static struct {
    EstMem est[2];
    Tex *last;
    const float *tv;
    uint32_t tn, tdes;
    int tlayer;
} sLcG[2];
int GsGpu_LcGuarda(int modo) {
    int k = modo == 0 ? 0 : 1;
    if (modo < 2) {
        memcpy(sLcG[k].est, sEst, sizeof(sEst));
        sLcG[k].last = sLast;
        sLcG[k].tv = sToonAnt.v;
        sLcG[k].tn = sToonAnt.n;
        sLcG[k].tdes = sToonAnt.desenho;
        sLcG[k].tlayer = sToonAnt.layer;
        if (modo == 1) {
            memcpy(sEst, sLcG[0].est, sizeof(sEst));
            sLast = sLcG[0].last;
            sToonAnt.v = sLcG[0].tv;
            sToonAnt.n = sLcG[0].tn;
            sToonAnt.desenho = sLcG[0].tdes;
            sToonAnt.layer = sLcG[0].tlayer;
        }
        return 0;
    }
    /* (com o BT3_LUTADOR_RAPIDO a repetição usa as próprias vagas da memória do estado e não toca a sEst, que a sombra muda: o
       resultado de cada estado é conferido nos desenhos) */
    return (!sLcRapido && memcmp(sEst, sLcG[1].est, sizeof(sEst)) != 0) || sLast != sLcG[1].last || sToonAnt.v != sLcG[1].tv ||
           sToonAnt.n != sLcG[1].tn || sToonAnt.layer != sLcG[1].tlayer ||
           (sToonAnt.desenho == 0xFFFFFFFFu) != (sLcG[1].tdes == 0xFFFFFFFFu);
}

/* os contadores do desenho, para o diário do gs_vu1.c (quem lê zera) */
void GsGpu_LcConta(uint32_t *c) {
    c[0] = sLcD.desenhos;
    c[1] = sLcD.rapidos;
    c[2] = sLcD.estados;
    c[3] = sLcD.gravados;
    c[4] = sLcD.reaproveitados;
    c[5] = sLcD.juntados;
    c[6] = sLcD.estAcertos;
    c[7] = sLcD.estCompletos;
    memset(&sLcD, 0, sizeof(sLcD));
}

/* (BT3_LUTADOR_RAPIDO) o número do quadro em gravação (o mesmo do reaproveitamento dos lotes; 0 antes do primeiro) */
uint32_t GsGpu_LcQuadro(void) {
    return sVdSeq;
}

static void lutador_liga(void) {
    const char *e = getenv("BT3_LUTADOR_CADEIA"), *c = getenv("BT3_LUTADOR_CADEIA_CONFERE"), *r = getenv("BT3_LUTADOR_CADEIA_REUSA");
    int conf = c != NULL && atoi(c) != 0;
    char m[360];
    if (!GS_CHAVE(e)) {
        return;
    }
    if (!sVuDir) {
        divisao_log("BT3_LUTADOR_CADEIA=1 recusado: s\303\263 com o BT3_VU1_DIRETO; os lutadores pelo caminho normal");
        return;
    }
    if (conf && !cc_sombra_aloca()) {
        divisao_log("BT3_LUTADOR_CADEIA=1: ERRO: sem mem\303\263ria para a confer\303\252ncia; os lutadores pelo caminho normal");
        return;
    }
    if (!GsVu1_LutadorLiga(conf)) {
        divisao_log("BT3_LUTADOR_CADEIA=1: ERRO: sem mem\303\263ria para as cadeias; os lutadores pelo caminho normal");
        return;
    }
    sLcLiga = 1;
    sLcReusa = r == NULL || atoi(r) != 0;
    {
        const char *rp = getenv("BT3_LUTADOR_RAPIDO"), *es = getenv("BT3_LUTADOR_RAPIDO_ESTRAGA");
        sLcRapido = GS_CHAVE(rp);
        sLcEstraga = sLcRapido && es != NULL && atoi(es) != 0;
        GsVu1_LutadorRapido(sLcRapido);
        if (sLcRapido) {
            sprintf(m, "BT3_LUTADOR_RAPIDO=1 (%s)", GS_CHAVE_ORIGEM(rp));
            divisao_log(m);
            divisao_log(sLcEstraga ? "BT3_LUTADOR_RAPIDO=1: a mem\303\263ria do estado dos lutadores por chave, os lotes seguintes da "
                                     "corrida de uma vez e a verifica\303\247\303\243o da cadeia uma vez por quadro; "
                                     "BT3_LUTADOR_RAPIDO_ESTRAGA=1: a marca do toon tirada de prop\303\263sito nos lotes "
                                     "r\303\241pidos (a confer\303\252ncia TEM de contar diverg\303\252ncias; s\303\263 para "
                                     "ver o verificador falhar)"
                                   : "BT3_LUTADOR_RAPIDO=1: a mem\303\263ria do estado dos lutadores por chave, os lotes seguintes da "
                                     "corrida de uma vez e a verifica\303\247\303\243o da cadeia uma vez por quadro");
        }
    }
    { /* (BT3_LUTADOR_ENXUTO; padrão 1 no 360 desde 14/11/2026, "0" desliga; só com o BT3_LUTADOR_RAPIDO) */
        const char *ex = getenv("BT3_LUTADOR_ENXUTO");
        sLcEnxuto = sLcRapido && GS_CHAVE(ex);
        GsVu1_LutadorEnxuto(sLcEnxuto);
        if (sLcEnxuto) {
            char me[320];
            sprintf(me, "BT3_LUTADOR_ENXUTO=1 (%s): o primeiro lote da corrida pelo caminho do lote r\303\241pido, o fecho e o DATE "
                        "sem c\303\263pia do desenho, o A+D das duas camadas num Gs_Gif s\303\263 tirado da compila\303\247\303\243o "
                        "e o GsGpu_LcReusa sem comparar o desenho inteiro", GS_CHAVE_ORIGEM(ex));
            divisao_log(me);
        } else if (GS_CHAVE(ex)) {
            divisao_log("BT3_LUTADOR_ENXUTO=1 recusado: s\303\263 com o BT3_LUTADOR_RAPIDO");
        }
    }
    sprintf(m, "BT3_LUTADOR_CADEIA=1 (%s): as cadeias dos lutadores (programas 0 e 2) compiladas uma vez e repetidas sem o VIF, o "
               "Unpack, a VU1, a busca das vistas e o uniforme de cada lote (%u KB); reaproveitamento dentro do quadro %s "
               "(BT3_LUTADOR_CADEIA_REUSA)%s",
            GS_CHAVE_ORIGEM(e), GsVu1_LutadorBytes() >> 10, sLcReusa ? "sim" : "n\303\243o",
            conf ? "; confer\303\252ncia total contra o caminho normal (BT3_LUTADOR_CADEIA_CONFERE=1)" : "");
    divisao_log(m);
}
#endif
#endif

/* A entrega, na thread de gravação, no lugar do frameEnd. */
static void desenho_entrega(void) {
    unsigned char limpa[MAX_TARGETS];
    uint32_t i, c[5], nLimpa;
    int k;
    uint64_t t0, dt, f0, f1;
#ifdef PORT_X360
    uint64_t pEsp; /* (picos: a espera pelo desenho, gs_internal.h) */
#endif

    GS_FAM_INI(f0); /* (F5, etapa 8, gravação: a espera pelo desenho, a cópia e o gancho do backend, gs_internal.h) */
#ifdef PORT_X360
    pEsp = gPicos != 0 ? __mftb() : 0;
    pthread_mutex_lock(&sDesLock); /* o desenho largou o retrato anterior e não repete o último quadro até a entrega acabar */
    while (sDesTem && !sDesParado) {
        pthread_cond_wait(&sDesFeito, &sDesLock);
    }
    sEntregando = 1;
    pthread_mutex_unlock(&sDesLock);
    if (pEsp != 0) {
        pEsp = __mftb() - pEsp;
    }
#else
    GsDraw_DesenhoEspera(); /* o desenho largou o retrato anterior e soltou o que viajava com ele */
#endif
    GS_FAM_FIM(GS_FAM_ESPERA, f0);
    GS_FAM_INI(f1);
#ifdef PORT_X360
    t0 = (gX360Log ? gpu_now() : 0);
#else
    t0 = gpu_now();
#endif
    c[0] = gsDrawCount;
    c[1] = gsVertCount;
    c[2] = gsVuVertCount;
    c[3] = gsVuIdxCount;
    c[4] = gsVuUniCount;
    for (k = 0; k < 5; k++) {
        if (c[k] > sMaior[k]) {
            sMaior[k] = c[k];
        }
    }
#ifdef PORT_X360
    /* (pendência 39) o pedido da VU1 neste quadro: o que entrou mais o que não coube */
    if (c[2] + sVuPedidoV > sVuMaiorPedidoV) {
        sVuMaiorPedidoV = c[2] + sVuPedidoV;
    }
    if (c[3] + sVuPedidoI > sVuMaiorPedidoI) {
        sVuMaiorPedidoI = c[3] + sVuPedidoI;
    }
    sVuPedidoV = 0;
    sVuPedidoI = 0;
    if (sVistasLiga) { /* (BT3_VISTAS_UNICO) o maior quadro: o que gravou e o que gravaria sem reaproveitar */
        if (c[2] > sVistasMaiorV) {
            sVistasMaiorV = c[2];
        }
        if (c[2] + sVistasPoupQuadro > sVistasMaiorSem) {
            sVistasMaiorSem = c[2] + sVistasPoupQuadro;
        }
        sVistasPoupQuadro = 0;
    }
#endif
    /* o jogo em que a gravação gravou vai como está; ela passa para o outro no fim desta função */
    sRetrato.draws = gsDraws;
    sRetrato.verts = gsVerts;
    sRetrato.vuVerts = gsVuVerts;
    sRetrato.vuIdx = gsVuIdx;
    sRetrato.vuFaixa = sVuFaixa;
#ifdef GS_ALFA
    sRetrato.alfa = sAlfa[sJogo];
#endif
    sRetrato.vuUni = gsVuUni;
    sRetrato.drawCount = c[0];
    sRetrato.vertCount = c[1];
    sRetrato.vuVertCount = c[2];
    sRetrato.vuIdxCount = c[3];
    sRetrato.vuUniCount = c[4];
    memcpy(sRetAlvos, gsTargets, sizeof(sRetAlvos));
    GS_FAM_FIM(GS_FAM_COPIA, f1);
    sRetrato.targets = sRetAlvos;
    sRetrato.targetCount = gsTargetCount;
    sRetrato.quadro = gGsFrame;
    sRetrato.frame[0] = gGs.frame[0];
    sRetrato.frame[1] = gGs.frame[1];
    sRetrato.fbp = GS_FBP_QUADRO;
    sRetrato.anchor = gsAnchor;
    sRetrato.texCount = gsTexCount;
    sRetrato.skipped = gsSkipped;
    sRetrato.native = gsNative;
    sRetrato.vu1Ms = VU1_MS;
    VU1_MS = 0.0;
    sRetrato.soltas = sSoltas[sSoltaPend];
    sRetrato.soltaCount = sSoltaN[sSoltaPend];
    sSoltaPend ^= 1;
    sSoltaN[sSoltaPend] = 0;
    sRetrato.vivo = 0;
    sRetrato.dividido = 1;
    sRetrato.vuJogo = sVuDir ? sVdJogo : -1;
    sRetrato.vuSeq = sVuDir ? sVdSeqDe[sVdJogo] : 0;
    /* o cleared da gravação (o risco 1): ligado aqui para todo alvo com desenho não nativo, mais o que a regra do backend
       pedir; o do desenho fica na cópia da tabela que vai no retrato */
    memset(limpa, 0, sizeof(limpa));
    nLimpa = c[0];
#ifdef PORT_X360
    {   /* (BT3_ENTREGA_UNICA) com a chave e a entrega do backend, a passada fica para ela: a entrega do gs_d3d.cpp apaga o
           limpa[] e o refaz do zero (na passada única com as outras), e esta passada pela lista inteira ia fora */
        static int eu = -1;
        if (eu < 0) {
            eu = GS_CHAVE(getenv("BT3_ENTREGA_UNICA")); /* padrão 1 no 360 desde 14/11/2026 */
        }
        if (eu && sBackend->entrega != NULL) {
            nLimpa = 0;
        }
    }
#endif
    for (i = 0; i < nLimpa; i++) {
        if (gsDraws[i].native == 0 && gsDraws[i].target >= 0 && gsDraws[i].target < MAX_TARGETS) {
            limpa[gsDraws[i].target] = 1;
        }
    }
    if (sBackend->entrega != NULL) {
        GS_FAM_INI(f1);
        sBackend->entrega(&sRetrato, limpa);
        GS_FAM_FIM(GS_FAM_BACKEND, f1);
    }
    for (k = 0; k < gsTargetCount; k++) {
        if (limpa[k]) {
            gsTargets[k].cleared = 1;
        }
        gsTargets[k].draws = 0;
    }
    gsVertCount = 0;
    gsVuVertCount = 0;
    gsVuIdxCount = 0;
    gsVuUniCount = 0;
    gsDrawCount = 0;
    gsAnchor = 0;
    gsSkipped = 0;
    gsNative = 0;
    jogo_usa(sJogo ^ 1); /* o do retrato anterior: o desenho já o largou (a espera do começo desta função) */
#ifdef PORT_X360
    dt = (gX360Log ? gpu_now() - t0 : 0);
#else
    dt = gpu_now() - t0;
#endif
    sCopiaNs += dt;
    if (dt > sCopiaPior) {
        sCopiaPior = dt;
    }
    sEntregas++;
#ifdef PORT_X360
    if (gPicos != 0) { /* (antes de acordar o desenho: ele escreve a linha do quadro de dois atrás) */
        Picos_Gravou(sRetrato.quadro, pEsp, c);
    }
#endif
#if defined(PORT_X360) && defined(BT3_PERFIL_CADEIA)
    if (sRelLiga < 0) {
        sRelLiga = Relogio_Ligado(); /* (o primeiro quadro entregue só liga; os carimbos começam no seguinte) */
    } else if (sRelLiga > 0) {
        Relogio_Gravou(sRetrato.quadro, c[0], sRelN, sRelT, sRelPrimeiro); /* (depois do picos: a gravação já está no anel) */
    }
    sRelN = 0;
    sRelPrimeiro = 0;
#endif
    pthread_mutex_lock(&sDesLock);
#ifdef PORT_X360
    sEntregando = 0;
#endif
#if defined(PORT_BIG_ENDIAN) || defined(BT3_GPU_FALSO)
#ifdef GS_LOTES
    sLoteAte = sLoteConsulta = 0; /* o fecho passou para o desenho; o próximo quadro usa outra lista */
#endif
#endif
    sDesTem = 1;
    pthread_cond_signal(&sDesAcorda);
    pthread_mutex_unlock(&sDesLock);
    if (sVuDir) { /* (BT3_VU1_DIRETO) o jogo de buffers do quadro seguinte, com o desenho já acordado: a espera, se houver, corre
                     junto com o desenho deste */
        GS_FAM_INI(f0);
        vu_direto_proximo();
        GS_FAM_FIM(GS_FAM_ESPERA, f0);
    }
    if (gsPendingScale) { /* (o backend muda de tamanho com o desenho parado) */
        GsDraw_DesenhoEspera();
        scale_apply();
    }
}
#endif

#if defined(BT3_GS_ESPERAS) && defined(BT3_GPU_FALSO)
/* (F5, etapa 8, gravação) BT3_VU_PLANO_CONFERE=1, só de teste nas builds --gpu: no fim de cada quadro, a faixa guardada de cada
   desenho da VU1 (vu_faixa) contra o menor e o maior índice relidos como o vu_plano do gs_d3d.cpp fazia. O vu_plano só depende
   dessa faixa, da contagem, do vuVertCount e da capacidade, então faixas iguais dão o mesmo plano. Uma linha a cada 1000
   quadros com o acumulado, e uma por desenho diferente (até 20). */
static void vu_faixa_confere(void) {
    static int liga = -1;
    static unsigned quadros, conferidos, diferentes;
    uint32_t n, k;
    if (liga < 0) {
        liga = getenv("BT3_VU_PLANO_CONFERE") != NULL && atoi(getenv("BT3_VU_PLANO_CONFERE")) != 0;
    }
    if (!liga) {
        return;
    }
    for (n = 0; n < gsDrawCount; n++) {
        const GsDraw *d = &gsDraws[n];
        uint32_t lo = 0xFFFFFFFFu, hi = 0;
        if (d->vu < 1 || d->vu > 3 || d->native != 0 || d->count == 0) {
            continue;
        }
        for (k = 0; k < d->count; k++) {
            uint32_t i = gsVuIdx[d->first + k];
            if (i < lo) lo = i;
            if (i > hi) hi = i;
        }
        conferidos++;
        if (lo != sVuFaixa[2 * n] || hi != sVuFaixa[2 * n + 1]) {
            if (diferentes++ < 20) {
                fprintf(stderr, "gs: BT3_VU_PLANO_CONFERE: quadro %u, desenho %u (vu %d, %u índices): relido %u a %u, guardado %u a %u\n",
                        gGsFrame, n, d->vu, d->count, lo, hi, sVuFaixa[2 * n], sVuFaixa[2 * n + 1]);
            }
        }
    }
    if (++quadros % 1000 == 0) {
        fprintf(stderr, "gs: BT3_VU_PLANO_CONFERE: %u quadros, %u desenhos da VU1 conferidos, %u diferentes\n", quadros, conferidos,
                diferentes);
    }
}
#endif

/* ---- frame skipping ------------------------------------------------------------------------------------------
 * The game advances one step per picture and knows no other clock, so a machine that needs longer than a tick
 * to show a picture ran the game itself slowly. When the game is more than a vertical blank behind its grid as a
 * picture is finished, the NEXT tick is computed without being drawn (its drawing is left out the way a re-run
 * frame's is: GS_NO_PICTURE) and nothing is shown for it; the grid (plat_stub.c: a blank that is already due is
 * not waited for) then catches up. At most kSkipMax ticks in a row, so that something is shown at least every
 * fifth tick; a machine too slow for that slows down as before. Setting "frame_skip" (F1, Video), on by default.
 * Only helps where the showing is what takes the time (a weak graphics chip), not the computing. */
int gsSkipFrame;
static int sSkipOn = -1, sSkipRun;
static unsigned sSkipped; /* (BT3_GS_VERBOSE) */

int GsDraw_FrameSkip(void) {
    if (sSkipOn < 0) {
        sSkipOn = getenv("BT3_FRAME_SKIP") != NULL ? atoi(getenv("BT3_FRAME_SKIP")) != 0 : Port_Setting("frame_skip", 1) != 0;
    }
    return sSkipOn;
}

void GsDraw_FrameSkipSet(int on) {
    sSkipOn = on != 0;
    Port_SettingSave("frame_skip", sSkipOn);
}

static void skip_decide(void) {
    extern int Port_PaceBehindUs(void);        /* plat_stub.c */
    extern volatile int gPortNetWindowClose;   /* (any picture the settings or online window waits for is shown) */
    extern int gPortOverlayOpen;
    int behind = Port_PaceBehindUs();
#ifdef PORT_X360
    int skip = 0;
#else
    int skip = GsDraw_FrameSkip() && getenv("BT3_UNCAPPED") == NULL && getenv("BT3_SHOT") == NULL && !gPortOverlayOpen &&
               behind > (int)(Port_BlankNs() / 1000ull) && sSkipRun < 4;
#endif

    if (getenv("BT3_SKIP_FORCE") != NULL) { /* testing: every other tick is left out, whatever the clock says */
        skip = sSkipRun == 0;
    }

    (void)gPortNetWindowClose;
    sSkipRun = skip ? sSkipRun + 1 : 0;
    sSkipped += (unsigned)skip;
    gsSkipFrame = skip;
    if (getenv("BT3_GS_VERBOSE") != NULL && gGsFrame % 120 == 0 && sSkipped != 0) {
        fprintf(stderr, "skip: %u ticks were not shown in the last 120 pictures (the game was %d.%d ms behind just now)\n", sSkipped, behind / 1000, behind / 100 % 10);
        sSkipped = 0;
    }
}

void GsGpu_FrameEnd(void) {
#ifdef PORT_BIG_ENDIAN /* tratamento do desfoque */
    sDesfoque.cadeia = 0;
#endif
    if (gPortResim) { /* a frame that is only being re-run: nothing was recorded, nothing is shown */
        return;
    }
    if (gsSkipFrame) {
        /* A skipped tick: nothing was recorded. The tick before's last pictures, if any are still waiting, are
           shown now (its real one); nothing can be blended over the gap, so the next tick has no in-between
           picture. */
        if (sInterpNext != 0) {
            GsGpu_InterpPump(0, 1);
        }
        sInterpPrevCount = 0;
        sInterpPrevPrimCount = 0;
        gsVertCount = gsVuVertCount = gsVuIdxCount = gsVuUniCount = gsDrawCount = 0;
        skip_decide();
        return;
    }
#ifdef BT3_GS_ESPERAS
    Gs_FamTrecho();
#endif
#if defined(BT3_GS_ESPERAS) && defined(BT3_GPU_FALSO)
    vu_faixa_confere();
    est_confere_linha();
#endif
#ifdef PORT_X360
    uint64_t t0 = (gX360Log ? gpu_now() : 0);
#else
    uint64_t t0 = gpu_now();
#endif
    if (sBackend != NULL) {
        int i;

        if (sInterpNext != 0) { /* (pictures still waiting: the game did not reach its vertical blanks in between) */
            uint32_t verts = gsVertCount, vuVerts = gsVuVertCount, vuIdx = gsVuIdxCount, vuUni = gsVuUniCount, draws = gsDrawCount;
            /* cannot happen in the order the game works in (the list of the new tick is complete here); if it does,
               the old tick's pictures are gone with its list */
            if (verts != 0 || vuVerts != 0 || vuIdx != 0 || vuUni != 0 || draws != 0) {
                sInterpNext = 0;
            }
        }
        if (gsInterp < 0) {
            gsInterp = getenv("BT3_INTERP") != NULL ? atoi(getenv("BT3_INTERP")) : Port_Setting("interp", 0);
            gsInterp = gsInterp < 0 ? 0 : gsInterp > 3 ? 3 : gsInterp;
            sInterpPrev = malloc(MAX_VU_UNIFORMS * sizeof(Vu0Uniform));
            sInterpBlend = malloc(MAX_VU_UNIFORMS * sizeof(Vu0Uniform));
            sInterpPrevSig = malloc(MAX_VU_UNIFORMS * sizeof(uint32_t));
            sInterpSig = malloc(MAX_VU_UNIFORMS * sizeof(uint32_t));
            sInterpPrevVerts = malloc(MAX_VERTS * sizeof(Vtx));
            sInterpBlendVerts = malloc(MAX_VERTS * sizeof(Vtx));
            sInterpPrevPrims = malloc(INTERP_MAX_PRIMS * sizeof(InterpPrim));
            sInterpPrims = malloc(INTERP_MAX_PRIMS * sizeof(InterpPrim));
            sInterpPrimUsed = malloc(INTERP_MAX_PRIMS);
        }
#ifdef BT3_GS_ESPERAS
        if (sDividido) { /* (degrau 2) o retrato vai para a thread de desenho; a gravação segue */
#ifdef PORT_X360
            if (sDesParado) {
                desenho_descarta();
                gGpuEndNs += (gX360Log ? gpu_now() - t0 : 0);
                return;
            }
#endif
            desenho_entrega();
#ifdef PORT_X360
            gGpuEndNs += (gX360Log ? gpu_now() - t0 : 0);
#else
            gGpuEndNs += gpu_now() - t0;
#endif
            return;
        }
#endif
        {
            /* A scene the game shows at 60 a second (one vertical blank per picture: menus, the character select) has
               half the time per tick and needs half the pictures: none at "60", one at "120". How many blanks this
               tick will last is taken from the last one. */
            extern unsigned gPortVBlanks;
            unsigned blanks = gPortVBlanks - sInterpLastBlank;
            sInterpLastBlank = gPortVBlanks;
            blanks = blanks < 1 ? 1 : blanks > 2 ? 2 : blanks;
            sInterpSteps = (interp_steps() < sInterpCap ? interp_steps() : sInterpCap) * (int)blanks / 2;
            sInterpTickNs = (uint64_t)blanks * Port_BlankNs();
        }
        if (gsInterp > 0) {
            interp_signatures(sInterpSig);
            sInterpPrimCount = interp_prims(sInterpPrims);
        }
        if (gsInterp > 0 && sInterpSteps > 1 && interp_build(getenv("BT3_INTERP_T") != NULL ? (float)atof(getenv("BT3_INTERP_T")) : 1.0f / (float)sInterpSteps, 1)) {
            uint64_t before;

            sInterpSaved.verts = gsVertCount;
            sInterpSaved.vuVerts = gsVuVertCount;
            sInterpSaved.vuIdx = gsVuIdxCount;
            sInterpSaved.vuUni = gsVuUniCount;
            sInterpSaved.draws = gsDrawCount;
            sInterpSaved.anchor = gsAnchor;
            sInterpSaved.skipped = gsSkipped;
            sInterpSaved.native = gsNative;
            for (i = 0; i < gsTargetCount && i < MAX_TARGETS; i++) {
                sInterpSaved.tdraws[i] = gsTargets[i].draws;
            }
            before = gpu_now();
            interp_show(1); /* the first in-between picture; the others and the real one follow (GsGpu_InterpPump) */
            sInterpBlendShown = gpu_now();
            sInterpBlendTook = sInterpBlendShown - before;
            if (sInterpBlendTook > 4000000ull) {
                sInterpBlendTook = 4000000ull;
            }
            sInterpNext = 2;
            if (getenv("BT3_INTERP_LOG") != NULL && (gInterpTicks++ % 300) == 299) {
                fprintf(stderr, "interp: %u in-between pictures shown, %u ticks without; blocks: %u blended, %u not\n", gInterpShown, gInterpSkipped, gInterpPaired, gInterpUnpaired);
                fprintf(stderr, "interp:   of those without a partner, %u moved with the camera\n", gInterpCamera);
                fprintf(stderr, "interp:   effects and 2D: %u triangles, %u moved, %u still; not paired: %u new kind, %u too far, %u other texture piece, %u none free\n",
                        gInterpTris, gInterpTrisBlended, gInterpWhy[3], gInterpWhy[0], gInterpWhy[1], gInterpWhy[2], gInterpWhy[4]);
                fprintf(stderr, "interp:   pieces moved by the camera's change: %u, of them of kinds that stand still: %u\n", gInterpTrisCamera, gInterpStatic);
                gInterpStatic = 0;
                fprintf(stderr, "interp:   ticks where the camera's way went through the scenery: %u; cuts: %u\n", gInterpThrough, gInterpCuts);
                gInterpTrisCamera = 0;
                memset(gInterpWhy, 0, sizeof(gInterpWhy));
                gInterpPaired = gInterpUnpaired = gInterpCamera = gInterpTris = gInterpTrisBlended = 0;
            }
        } else {
            uint64_t t1;
            if (gsInterp > 0) {
                interp_remember();
                gInterpSkipped++;
            }
#ifdef PORT_X360
#ifdef PORT_X360
            if (gPicos != 0) { /* (sem a divisão: a gravação e o desenho na mesma thread, sem espera entre eles) */
                uint32_t pc[5];
                pc[0] = gsDrawCount;
                pc[1] = gsVertCount;
                pc[2] = gsVuVertCount;
                pc[3] = gsVuIdxCount;
                pc[4] = gsVuUniCount;
                Picos_Gravou(gGsFrame, 0, pc);
            }
#endif
            BACKEND_FRAME_END();
#else
            t1 = gpu_now();
            sBackend->frameEnd();
            interp_cost(gpu_now() - t1);
#endif
            interp_present_log('S');
            scale_apply();
            menu_labels_apply();
        }
    }
#ifdef PORT_X360
    gGpuEndNs += (gX360Log ? gpu_now() - t0 : 0);
#else
    gGpuEndNs += gpu_now() - t0;
#endif
    skip_decide();
}
