/*
 * F3, etapa 7: o backend D3D9 do Xbox 360 (GsBackend, port/src/gs/gs_draw.h), no lugar do gs_gl.c e do gs_gpu.c do
 * PC. A gravação do quadro é a do port (gs_draw.c: a lista de desenhos, os vértices, as texturas decodificadas da
 * memória do GS); este arquivo é dono dos objetos do D3D, refaz a lista no fim do quadro e apresenta.
 *
 * O que muda em relação ao PC, por causa do Xenos:
 *   - Os alvos de desenho moram na EDRAM (10 MB), não em texturas. Há UM par de superfícies na EDRAM, 1024 x 1024
 *     (o tamanho de um alvo do GS com SCALE = 1; com BT3_ALVO_AREA, a área dada, e BT3_ESCALA, vezes 1,25 a 2, ver sAlvoW,
 *     sAreaW e escala.h): cor em
 *     A8R8G8B8 na base 0 e profundidade D24S8 logo depois, cerca de 8 MB. Cada alvo do GS tem uma textura (tiled, A8R8G8B8) com o conteúdo dele. Desenhar num alvo: o que está
 *     na EDRAM volta para a textura do dono (Resolve, só o retângulo sujo), a EDRAM é limpa e recebe a textura do
 *     novo alvo (um retângulo desenhado). A profundidade (F5, etapa 7) faz o mesmo caminho: o que os desenhos com
 *     escrita de z tocaram volta para uma textura D24S8 do alvo, e a volta para a EDRAM a restaura (como cor na mesma
 *     base, ou pelo oDepth; o autoteste do boot escolhe). Ver prof_* abaixo e docs/x360/plano/F5/07.md.
 *   - Ler a cor de um alvo como textura (o jogo faz isso nos efeitos) é ler a textura do alvo, sempre em dia: um
 *     alvo nunca é lido enquanto é o desenhado (gs_draw.c recusa), então ele já saiu da EDRAM.
 *   - Sem o segundo alvo com o byte de alfa (outAux do gs.frag): o teste de alfa do destino (DATE) lê o alfa da
 *     própria cor, que guarda min(A / 0x80, 1) e chega a 1 exatamente com o bit 7 ligado. Os efeitos nativos (F5,
 *     etapa 7, segunda parte; nat_* abaixo e docs/x360/formatos/gs-nativos.md) leem os ids do mesmo alfa, exatos de 0
 *     a 0x80: a cópia dos ids é um Resolve da cor, a passada de tabela lê os ids ou a profundidade do alvo, o contorno
 *     lê os ids. As imagens copiadas direto para a memória de vídeo (filmes) são contadas, não desenhadas; com BT3_FILME=1
 *     (F6, etapa 6; filme_* abaixo e port/x360/src/f2/filme360.c) o filme vem pronto numa textura e é desenhado no lugar.
 *   - Os programas de vértice (VU1, F5, etapa 6): as três famílias, vu0 (os lutadores), vu4 (o estágio) e vu6 (a
 *     sombra no chão) (vs_vu0, vs_vu4 e vs_vu6 em gs_d3d.hlsl), são desenhadas com os vértices e os índices do quadro
 *     copiados para um par de buffers da GPU (dois pares, alternados por quadro). BT3_VU_VERTS=65536 vértices por par
 *     (os índices são o triplo), para as três juntas; o que não couber é contado no log, nunca some.
 *   - Sem janela, painel de configurações nem pacote de texturas.
 *
 * O dispositivo é criado pela main (port/x360/src/f2/main360.cpp) e passa a ser desta thread (a do jogo) no init;
 * GsD3d_Soltar o devolve quando o jogo termina. O desenho e o present são na thread do jogo, um por quadro do GS. Com
 * BT3_GS_THREAD=1 (F5, etapa 8, degrau 1) a gravação do quadro e este desenho são de uma thread só, a de gravação do
 * gs_core.c (que roda o init, é dona do dispositivo e o solta ao parar); o jogo só entrega a lista e espera nos pontos do
 * PS2. GsD3d_Repete mostra de novo o último quadro quando o jogo passa de 50 ms sem entregar um (a Guide).
 * Com BT3_GS_DESENHO=1 também (degrau 2, etapa 4; docs/x360/plano/F5/08-degrau2.md) o desenho é de uma terceira thread, a
 * dona do dispositivo (init, frame_end, Present, Repete, Soltar), e lê o quadro pelo retrato que a gravação entrega
 * (gsQuadro). Do lado da gravação ficam as entradas que criam (texturas, alvos e profundidades pelo XG), o cache e o
 * descarte; a cova, o conteúdo dos alvos e a EDRAM são do desenho. A entrega (entrega, mais abaixo) roda na gravação com o
 * desenho parado: é ali que um lado passa ao outro o que mudou (as texturas das vagas, os contadores do trecho).
 *
 * Saídas para conferência (port/x360/tools/compara_quadros.py, no WSL):
 *   BT3_SHOT=N        a imagem mostrada a cada N quadros do GS em game:\shots\gpu_NNNNN.ppm, no formato do
 *                     rasterizador de software (640 x 448, as colunas além da largura do quadro em preto), com o
 *                     número do quadro do GS dele; BT3_SHOT_FROM / BT3_SHOT_TO limitam a faixa;
 *   BT3_SHOT_LISTA=G,G...  só esses quadros do GS (até 32), com ou sem o BT3_SHOT: os das imagens da etapa 6 da F4
 *                     (a linha "imagem: ... gs G" da build sem janela), para medir os menus contra elas;
 *   BT3_SHOT_PASTA=shots  pasta em game:\, nome simples de até 30 caracteres; aceita também game:\nome;
 *   BT3_SHOT_CHEIA=1  (720p, etapa 3) com BT3_ESCALA maior que 1, as capturas na resolução interna; sem ela, reduzidas a
 *                     640 x 448 (a média dos pixels de saída de cada pixel do GS), comparáveis às da escala 1;
 *   o log (bt3xbx.log) a cada 60 quadros: tempo por quadro, desenhos, texturas novas, o que não foi desenhado, e a
 *                     memória por classe (F5, etapa 1);
 *   BT3_AUTOTESTES=1  (diagnóstico, desligado por padrão; só vale com BT3_LOG=1) liga os três autotestes de boot (a profundidade, nas
 *                     superfícies de 1 e de 2 amostras; as amostras do MSAA; as nativas), que decidem sModoZ, sMsModoZ, sMsMasc e
 *                     sNativos pela medição. Sem ela, os valores que eles sempre deram no console (profundidade como cor nos dois,
 *                     máscaras 0x1111 e 0x2222, nativas 7), sem criar as texturas e as superfícies que só eles usam; uma linha
 *                     "autotestes pulados" por teste no diário. BT3_MSAA_SABOTA e BT3_EDRAM_SABOTA exigem BT3_AUTOTESTES=1, e a volta
 *                     exata do MSAA (BT3_MSAA_VOLTA=1) também, pois sem o autoteste não há prova dela (fica desligada, com uma linha).
 *                     Os carimbos "carimbo do init" (começo e fim de d3d_init, com o log ligado) medem o que o boot ganha.
 *   BT3_TEMPOS=1      (desligado por padrão) o tempo de GPU e de CPU de cada passada do fim do quadro no mesmo log
 *                     (F5, etapa 8; tempo_* abaixo), e o tempo da thread de gravação por família, uma linha "gs: gravação
 *                     por família" a cada 60 quadros, também dentro da janela do passos (gs_draw.c, Gs_FamTrecho).
 *
 * Memória (F5, etapa 1; o contrato de posse está em docs/x360/plano/F5/01.md): os bytes reais de cada classe
 * (texturas decodificadas, alvos, buffers fixos, o que espera a GPU na cova), um piso de memória física livre e um
 * teto para as texturas. Quando uma textura ou um alvo novo não cabe, o backend diz quanto falta e o frontend
 * (gs_draw.c, GsDraw_X360Abre) descarta as texturas do cache usadas há mais tempo. Ajustes no environment.txt:
 *   BT3_MEM_PISO_MB=32   memória física que fica sempre livre (o piso; abaixo dele, descarte e, sem o que
 *                        descartar, recusa com diagnóstico);
 *   BT3_MEM_TEX_MB=128   teto das texturas decodificadas, vivas e pendentes (acima dele, descarte; sem o que
 *                        descartar, passa do teto em vez de sair branca, enquanto o piso deixar);
 *   BT3_COR_FUNDO=0xFF010101  a cor da limpeza da tela fora da imagem 4:3 (as barras laterais). Quase preto de
 *                        propósito: com o preto exato (0xFF000000) a limpeza não acontece no console e as barras
 *                        ficam com o azul da fase da main360 (rodada da F5, etapa 1; 01.md).
 */
#include <xtl.h>
#include <xgraphics.h>
#include <vectorintrinsics.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stddef.h>
#include "diario.h"
#include "f2/memoria360.h"
extern "C" {
#include "gs_internal.h"
#include "gs_draw.h"
#include "gs_texpack.h"
extern D3DDevice *gX360Dev; /* main360.cpp */
int GsDraw_X360Abre(uint32_t w, uint32_t h, int modo); /* gs_draw.c: descarta texturas do cache até caber */
void GsDraw_DesenhoResumo(void);                         /* gs_draw.c: a entrega do degrau 2 no log */
extern volatile unsigned gX360Luta; /* estado360.c: o vblank em que a luta começou (0: fora da luta) */
/* Para o vigia da main (main360.cpp): onde o fim do quadro está e quantos quadros já foram apresentados. */
volatile const char *gGsD3dEtapa = "antes do primeiro quadro";
/* (degrau 2, etapa 4) onde a parte do backend que roda na gravação está (alvos, profundidades, memória, a entrega); sem a
   divisão as duas etapas são da mesma thread */
volatile const char *gGsD3dEtapaGrav = "antes do primeiro quadro";
volatile unsigned gGsD3dQuadros;
int Port_AspectMilli(void);  /* plat_stub.c */
}
#include "gs_vs.h" /* gerados pelo fxc no build (gs_d3d.hlsl): kGsVs, kGsPs, kCopiaVs, kCopiaPs */
#include "gs_bloco_ps.h"
#include "gs_baixo_vs.h"
#include "gs_ps.h"
#include "copia_vs.h"
#include "copia_ps.h"
#include "zcor_ps.h"
#include "zprof_ps.h"
#include "gsz_ps.h"     /* (F5, etapa 7, segunda parte) ps_gsz, ps_tabela, ps_contorno */
#include "tabela_ps.h"
#include "contorno_ps.h"
#include "filme_ps.h"   /* (F6, etapa 6) ps_filme */
#include "vu0_vs.h"
#include "vu4_vs.h"
#include "vu6_vs.h"
#include "gs_triv_ps.h"  /* (720p, retomada: ps_gs_triv, ps_gsz_triv; ver otim_init) */
#include "gsz_triv_ps.h"
#include "gs_tex_ps.h"   /* (720p, retomada, BT3_OTIM_PS: ps_gs_tex, ps_gs_sem, ps_gsz_tex, ps_gsz_sem) */
#include "gs_sem_ps.h"
#include "gsz_tex_ps.h"
#include "gsz_sem_ps.h"
#include "gs_semt_ps.h"  /* (F8, BT3_OTIM_SEMTEX: ps_gs_semt, ps_gsz_semt; ver otim_init) */
#include "gsz_semt_ps.h"
#include "tabela_z_ps.h" /* (720p, retomada, BT3_OTIM_NEVOA: ps_tabela_z, ps_tabela_ids) */
#include "tabela_ids_ps.h"
#include "gs_af_ps.h"     /* (720p, BT3_AFIADO: ps_gs_af, vs_gs_af e ps_copia_af; ver afiado_init) */
#include "gs_af_vs.h"
#include "copia_af_ps.h"
#include "gs_red_ps.h"    /* (pendência 27: ps_gs_red e ps_gs_red_af, a arte 2D reduzida da vista; ver reduzida_init) */
#include "gs_red_af_ps.h"
#include "fxaa_ps.h"       /* (720p, BT3_FXAA: ps_fxaa; ver fxaa_init) */
#include "vu0_toon_vs.h"   /* (pendência 28, BT3_TOON_UNICO: vs_vu0_toon, ps_gsz_toon e os do autoteste; ver toon_init) */
#include "gsz_toon_ps.h"
#include "toon_a_ps.h"
#include "toon_b_ps.h"
#include "toon_q_ps.h"
#include "toon_f_ps.h"
#include "../../include/toon_par.h"

#include "../som/som360.h"
#include "escala.h"
#include "captura_pasta.h" /* BT3_SHOT_PASTA, também para as capturas do filme */
#include "vblank_alvo.h" /* (F5, etapa 8, seção 20: a conta da espera pelo vblank de hardware) */
/* (F5, etapa 8, 720p, etapa 2) O tamanho dos alvos, das profundidades e do par da EDRAM, em pixels de saída: a área de
   BT3_ALVO_AREA vezes a escala (escala.h, area_init; docs/x360/plano/F5/08-720p.md). Sem a chave, 1024 x 1024 (o alvo
   lógico do GS com SCALE = 1), o de antes. Lidos no começo do init, antes de qualquer alvo.
   sAlvoWZ (F5, etapa 7): a largura da profundidade vista como cor, arredondada aos tiles de 80 pixels que o alvo ocupa na
   EDRAM. O restauro como cor troca as metades de 40 colunas de cada tile, então com 1024 a profundidade das colunas 984 a
   999 mora nas colunas 1024 a 1039 da cor, que uma superfície de 1024 não alcança (com 640, múltiplo de 80, nada sobra). */
static int sAlvoW = GS_W, sAlvoH = GS_H, sAlvoWZ = (GS_W + 79) / 80 * 80;
/* (720p, etapa 3) A área em pixels do GS e a escala, sEscN / sEscD (BT3_ESCALA; 720p, retomada: antes em meios), e a mesma
   em float (sEscF, as constantes dos shaders): sAlvoW é esc_px(sAreaW).
   O gs_draw.c continua gravando em pixels do GS (o gsScale do 360 fica 1) e o backend leva à escala: a posição no recorte
   (c14, recorte_poe), as tesouras e os retângulos das nativas (esc_px, prepara e nat_ret), o uv de um alvo lido como
   textura (c6), a arte 2D (misc.w), a cópia dos ids e o passo do contorno, a cópia para a tela e as capturas. Os
   retângulos guardados (sSujo, sSujoZ, conteudo) e os Resolves já são em pixels de saída. */
static int sAreaW = GS_W, sAreaH = GS_H, sEscN = 1, sEscD = 1;
static float sEscF = 1.0f;
static unsigned sTamAlvo; /* bytes de uma textura de alvo (tam_alvo) */
#define TELA_W 1280
#define TELA_H 720
#define EDRAM_TILES 2048    /* 10 MB em tiles de 5.120 bytes */
/* Vértices por DrawPrimitiveUP. Ele copia para o ring buffer secundário, e um bloco tem de caber em um quarto dele
   (documentação do BeginVertices: 512 KB com o padrão de 2 MB), além de ter menos de 65.535 vértices. A primeira
   versão usava 65.532 (1,8 MB com 28 bytes por vértice): os menus nunca passaram de 512 KB num desenho, e o console
   congelou no começo da luta. 16.380 vértices são 448 KB, múltiplo de 2, 3 e 6. */
#define MAX_UP 16380
#define MAX_COVA 4096
#define MB (1u << 20)

static D3DDevice *sDev;
static D3DVertexShader *sVsGsBaixo;
static D3DPixelShader *sPsGsBloco;
static D3DVertexShader *sVsGs, *sVsCopia;
static D3DPixelShader *sPsGs, *sPsCopia, *sPsFilme;
static D3DVertexDeclaration *sDeclGs, *sDeclCopia;
/* F5, etapa 6: as três famílias da VU1 (GsDraw.vu 1 vu0, os lutadores; 2 vu4, o estágio; 3 vu6, a sombra no chão): os
   shaders, a declaração comum (três FLOAT4, 48 bytes) e os pares de buffers da GPU com os vértices e os índices de um
   quadro, alternados (o do quadro anterior ainda pode estar em uso) */
#define VU_PARES 2
#define VU_C0 16 /* o primeiro registrador das constantes dos vs_vu* (Vu0Uniform, 19 float4, o mesmo nas três) */
static D3DVertexShader *sVsVu[3]; /* vs_vu0, vs_vu4, vs_vu6 (GsDraw.vu - 1) */
static D3DVertexDeclaration *sDeclVu;
static D3DVertexBuffer *sVuVb[VU_PARES];
static D3DIndexBuffer *sVuIb[VU_PARES];
static unsigned sVuCapV, sVuCapI; /* vértices e índices de cada par */
static int sVuPar;
/* (F5, etapa 8, BT3_VU1_DIRETO=1, com a divisão; gs_draw.c, VU_JOGOS) Os jogos de buffers em que a gravação grava os vértices e
   os índices da VU1 direto, no lugar dos pares que o vu_copia enchia: cabeçalhos do XG sobre XPhysicalAlloc de escrita combinada
   (como as texturas, xg_cria), sem Lock. A gravação nunca os lê (a faixa de cada desenho vem de quem gerou os índices); o
   desenho os põe no fluxo 0 e nos índices do quadro (sVuVbQ, sVuIbQ) e, no fim do quadro, uma marca da GPU (vu_cb) diz o vuSeq
   que ela acabou de ler (sVdFeito), que a gravação espera antes de regravar o jogo. */
#define VU_DIR_JOGOS 3
typedef struct VuDir {
    D3DVertexBuffer vb;
    D3DIndexBuffer ib;
    void *v, *i;
} VuDir;
static VuDir sVd[VU_DIR_JOGOS];
static int sVdN;                    /* jogos criados (0: sem a chave, os pares do vu_copia) */
static volatile uint32_t sVdFeito;  /* o maior vuSeq que a GPU acabou de ler (vu_cb, numa DPC da thread de hardware 1) */
static D3DVertexBuffer *sVuVbQ;     /* o que o quadro desenha: o par do vu_copia ou o jogo da gravação */
static D3DIndexBuffer *sVuIbQ;
static uint32_t sVuIni[MAX_DRAWS]; /* o primeiro índice de cada desenho da VU1 no buffer do quadro (~0: fora) */
static int sCurUni = -1;            /* o Vu0Uniform posto nas constantes dos vs_vu* */
static D3DSurface *sEdramCor, *sEdramProf, *sTela;
static D3DSurface *sEdramProfCor; /* (F5, etapa 7) a profundidade da EDRAM vista como cor: mesma base, mesmos tiles */
/* (720p, BT3_EDRAM_RESIDENTE) a superfície de cor posta para desenhar e o tamanho dela: sem a chave, sempre sEdramCor e o
   alvo inteiro (postos no init); com ela, a vaga do alvo posto (ed_poe) */
static D3DSurface *sCorPosta;
static int sPostaW = GS_W, sPostaH = GS_H;
/* (F8, BT3_MSAA) a profundidade posta com a cor e a vista dela como cor (o restauro do modo 1): sem a chave, sempre
   sEdramProf e sEdramProfCor (postas no init); com ela, as de 2 amostras quando o alvo posto é o com MSAA */
static D3DSurface *sProfPosta, *sProfCorPosta;
static DWORD sZFrag; /* (BT3_MSAA, só o autoteste) o fragmento dos Resolves da profundidade: 0, ou D3DRESOLVE_FRAGMENT1 */
static UINT sProfBase; /* a base da profundidade de 1 amostra na EDRAM: os tiles da cor; com BT3_MSAA, os da cor de 2 amostras */
/* ---- (F8, BT3_MSAA=2; docs/x360/plano/F8/10-msaa.md) o MSAA 2x da EDRAM, ligado por padrão desde 30/10 -----------------
   Só o alvo que o quadro apresenta (o do fbp) desenha com 2 amostras, numa superfície de cor de 2 amostras na base 0 da
   EDRAM (sMsCor, o dobro dos tiles do alvo) com a profundidade de 2 amostras logo depois (sMsProf, na mesma base da
   profundidade de 1 amostra, que com a chave muda para depois dela); os outros alvos, como antes. O Resolve de saída faz a
   média das amostras (D3DRESOLVE_ALLFRAGMENTS, o padrão); a cópia dos ids e o DATE leem só o fragmento 0 (o alfa exato); a
   profundidade sai pelo fragmento 0 (o único jeito do Xenos) e volta pelo modo que o autoteste de 2 amostras escolher.
   Com os alvos residentes (BT3_EDRAM_RESIDENTE), a vaga M (a cor de 2 amostras) cobre os tiles de A e de B: entrar em M
   despeja A e B, entrar em A ou B despeja M; as pequenas ficam depois da profundidade de 2 amostras e não se tocam. Sem a
   chave nada muda: nenhum objeto criado, sMsAlvo fica -1 e todo teste novo cai no caminho de antes. */
static int sMsaa;                         /* 2: pedido e cabe (msaa_base); 1: as superfícies e o autoteste ok (msaa_init) */
static D3DSurface *sMsCor, *sMsProf, *sMsProfCor;
static UINT sMsTilesCor, sMsTilesProf;
static int sMsModoZ;                      /* o restauro da profundidade de 2 amostras (0 zerada, 1 como cor, 2 oDepth) */
static int sMsAlvo = -1;                  /* o alvo com MSAA no quadro (o do fbp); -1: nenhum (sempre, sem a chave) */
static int sMsVolta;                      /* o conteúdo do alvo com MSAA na EDRAM veio de uma volta no quadro */
static int sMsVoltaMedia;                 /* ... e alguma delas foi pela média das amostras (a do protótipo: o alfa médio) */
/* ---- (F8, BT3_MSAA=2, o MSAA completo; 10-msaa.md, seção 9) as subchaves, lidas só com o MSAA ligado, cada uma desligável
   para a rodada separar o custo (todas em 0: o protótipo de a5f5bc51):
     BT3_MSAA_VOLTA=0    1: a volta exata. Desligada: custou 0,5 ms na luta da 1,4 e as capturas da it14 e da ix14 deram iguais
                         (30/10, seção 9.9). O alvo com MSAA que perde a EDRAM (despejado no quadro, ou no fim dele) guarda as duas
                         amostras cruas num parque (a cor de 2 amostras vista como uma de 1 amostra com o dobro das linhas,
                         sMsCru: o pixel (x, y) com as amostras nas linhas 2y e 2y + 1, a "1x2" da documentação do
                         D3DRS_MULTISAMPLEMASK) e volta por ele: as duas amostras como estavam, o alfa do fragmento 0 também;
                         o marcador de DATE do alvo com MSAA fora da EDRAM espera a entrada nele e lê o fragmento 0 de lá
     BT3_MSAA_VAGAS=1    com os alvos residentes, as pequenas sobre a profundidade de 2 amostras (do fim da cor de 2 amostras ao
                         fim da EDRAM) e A só para quem precisa da vaga grande: o alvo com MSAA não sai da EDRAM pela cadeia do
                         brilho; quem sai é a profundidade (uma pequena que entra a entrega; a profundidade que volta despeja
                         as pequenas que estão em cima dela)
     BT3_MSAA_CONTORNO=1 o contorno por amostra: a cópia dos ids do fragmento 1 (sIds1) ao lado da do 0 e a passada do
                         contorno uma vez por amostra, cada uma com a máscara da sua (D3DRS_MULTISAMPLEMASK) e os ids dela
     BT3_MSAA_2D=0       1: a arte 2D (misc.w) sem MSAA (D3DRS_MULTISAMPLEANTIALIAS falso: as duas amostras pelo centro do
                         pixel, como sem o MSAA). Desligada: o mantenedor preferiu o HUD com o MSAA nas rodadas de 30/10
     BT3_MSAA_A2C=0      alfa para cobertura (D3DRS_ALPHATOMASKENABLE) nos desenhos 3D com teste de alfa que só passam com o
                         alfa a 1/8 ou mais (GEQUAL com AREF de 17 ou mais, GREATER de 16), sem mistura e sem FBA; desligada por
                         padrão: o alfa de 1/8 a 5/8 cobre uma amostra só também fora da borda (10-msaa.md, seção 9)
   O autoteste das amostras (ms_amostras_autoteste) prova a máscara de cada fragmento e a volta crua; sem elas, a subchave que
   depende delas sai com ERRO (a da volta leva o MSAA junto: sem ela o alfa depois de uma volta seria o médio). Com
   BT3_MSAA_SABOTA=1 (a volta crua uma linha fora) ou 2 (as duas máscaras iguais), o autoteste é estragado de propósito e tem
   de acusar. */
static int sMsVoltaX, sMsVagas, sMsContorno, sMs2d, sMsA2c;
static DWORD sMsMasc[2] = {0x1111u, 0x2222u}; /* a máscara de escrita de cada fragmento (o autoteste confirma ou troca) */
static int sMsMascOk;                     /* o autoteste achou a máscara de cada fragmento */
static D3DSurface *sMsCru;                /* a cor de 2 amostras vista como 1 amostra, sAlvoW x 2 sAlvoH, na base 0 */
static int sMsMudou;                      /* o alvo com MSAA mudou na EDRAM desde o último parque (ou voltou pela média) */
static int sMsConteudoMedia;              /* o que a EDRAM tem do alvo com MSAA veio, em parte, de uma textura com a média */
static unsigned char sMsTexMedia[MAX_TARGETS]; /* a textura do alvo tem a média de um Resolve do alvo com MSAA */
static int sMsUltMedia;                   /* (ms_volta) o parque da última volta exata tinha a média */
static void ms_resolveu(int t);           /* (um Resolve de cor para a textura do alvo t: o parque dele, se for de outro) */
static void ms_parque(int t);             /* (o alvo com MSAA t vai perder a EDRAM: as amostras cruas para o parque) */
static int sMsDatePend = -1;              /* o marcador de DATE do alvo com MSAA que espera a entrada nele (-1: nenhum) */
static int sMsVagasQ;                     /* (BT3_MSAA_VAGAS) as pequenas do quadro estão sobre a profundidade */
static UINT sMsZFim;                      /* o fim da profundidade de 2 amostras na EDRAM (a das pequenas que a tocam) */
static D3DTexture *sIds1;                 /* (BT3_MSAA_CONTORNO) a cópia dos ids do fragmento 1 */
static int sMsIds1;                       /* a sIds1 é da mesma cópia que a sIds (a do alvo com MSAA) */
static double sMsParqueMs, sMsCruMs;      /* autoteste: GPU do parque e da volta crua de um alvo inteiro */
static struct {
    unsigned quadros, semAlvo, entradas, voltas, despejaM, despejaAB, date, dateVolta, dateTex, ids, idsVolta, zRest, zTroca;
    unsigned voltaExata, parques, dateMedia, idsMedia, dateAdia, zSai, pequenaSai, ids1, contorno2, des2d, a2c;
    double parquePx;
} sMsC; /* (no trecho) */
static D3DPixelShader *sPsZCor, *sPsZProf;
static D3DTexture *sBranco, *sDate;
static D3DTexture *sDateFonte; /* o que os desenhos com DATE leem: sDate, ou a textura de um alvo fora da EDRAM */

/* F5, etapa 7, segunda parte: as passadas nativas (nat_*, docs/x360/formatos/gs-nativos.md), o FBA e o recorte da
   VU1 pelo w. Ajustes no environment.txt, cada um desligável para comparar:
     BT3_NATIVOS=7  bits: 1 o contorno (native 1), 2 as passadas de tabela pelos ids (a chave, o brilho de objeto),
                    4 as de tabela pela profundidade (a tinta, o brilho do céu, a névoa); a cópia dos ids (native 4)
                    acontece se 1 ou 2 estiver ligado. Desligado: contado e pulado, como antes.
     BT3_FBA=1      0: o FBA de antes (o alfa da mistura vira 1); 1: duas passadas nos desenhos com FBA que misturam
                    pelo alfa da fonte (a cor com o alfa calculado, depois só o alfa com o bit 7).
     BT3_CORTE=1    0: o z da VU1 preso em 0..w por vértice (o de antes); 1: o recorte pelo w com a profundidade por
                    pixel (vu_pos e ps_gsz em gs_d3d.hlsl).
   O BT3_FX_OFF do gs_draw.c continua valendo (1 o contorno, 2 a chave, 4 as tabelas que colorem pela névoa, 8 o brilho
   aditivo, 16 o borrão pelo alfa do destino): o que ele pula nem chega à lista. */
#define IDS_W 640 /* a cópia dos ids: a imagem do jogo (FBW 10, 448 linhas); fora dali a leitura fica presa na borda */
#define IDS_H 448
static D3DPixelShader *sPsGsZ, *sPsTabela, *sPsContorno;
static D3DTexture *sIds;       /* a cópia do alfa do alvo (os ids), tiled A8R8G8B8, sIdsW x sIdsH */
static int sIdsW = IDS_W, sIdsH = IDS_H; /* (720p, etapa 3) IDS_W x IDS_H na escala, em pixels de saída (area_init) */
static unsigned sIdsQuadro;    /* o quadro da última cópia (+1; 0: nenhuma) */
static unsigned sNativos = 7, sFba = 1, sCorte = 1;

typedef struct Ret { int x0, y0, x1, y1; } Ret; /* vazio quando x1 <= x0 */
typedef struct Alvo {
    D3DTexture *tex;
    Ret conteudo; /* onde ele já foi desenhado (fora dali, zero); só o do desenho vale */
    unsigned ver; /* (degrau 2, etapa 4) a gravação o muda a cada troca da textura da vaga */
} Alvo;
/* (degrau 2, etapa 4) Dois lados: sAlvos é da gravação (a textura de cada vaga: target_ensure, target_color, a fila de
   liberação, alvos_sem_textura); sAlvoD é do desenho (a textura e o conteúdo), posto em dia no começo do quadro certo por
   sincroniza_alvos (o risco 6 do inventário): a vaga cuja textura mudou na gravação do quadro esquece o conteúdo, o dela e o
   da profundidade. O mesmo para sProf e sProfD. Sem a divisão, os dois lados são da mesma thread e a sincronização é no
   começo do frame_end (antes, o target_ensure zerava o conteúdo na hora; ninguém o lê entre um e outro). */
static Alvo sAlvos[MAX_TARGETS];
static Alvo sAlvoD[MAX_TARGETS];
static int sResidente = -1; /* o alvo que está na EDRAM */
static Ret sSujo;           /* o que foi desenhado nele desde que entrou */

/* F5, etapa 7: a profundidade de cada alvo fora da EDRAM. A textura só existe para os alvos em que algum desenho
   escreve z (criada no começo do fim do quadro, antes de refazer a lista); `conteudo` tem x em múltiplos de 80 (a
   largura de um tile da EDRAM, por causa da troca de metades do restauro como cor). */
typedef struct Prof {
    D3DTexture *tex; /* D24S8 tiled, o destino do Resolve da profundidade (NULL: sem) */
    D3DTexture *cor; /* cabeçalho: a mesma memória lida como A8B8G8R8 (o restauro como cor); mora com a textura (ProfXg) */
    Ret conteudo;    /* onde ela vale (fora dali, zero, o valor da limpeza); só o do desenho vale */
    unsigned falhou; /* o quadro em que a criação falhou (tenta de novo 60 quadros depois); só o da gravação */
    unsigned ver;    /* (degrau 2, etapa 4) a gravação o muda ao criar e ao soltar */
} Prof;
static Prof sProf[MAX_TARGETS];  /* a gravação (prof_garante, prof_cria, prof_solta) */
static Prof sProfD[MAX_TARGETS]; /* o desenho */
static int sAutotestes;  /* BT3_AUTOTESTES=1: os três autotestes de boot rodam e decidem; 0 (padrão): os valores fixos que eles sempre deram */
static int sModoZ;       /* 0 a profundidade volta zerada (o de antes), 1 restauro como cor, 2 pelo oDepth */
static int sZDono = -1;  /* o alvo cuja profundidade está na EDRAM (-1: nenhum; ver prof_entrega) */
static Ret sSujoZ;       /* o que os desenhos com escrita de z do sZDono tocaram desde que ela entrou na EDRAM */
static double sMsZRes, sMsZRest, sMsCorRes, sMsCorRest; /* autoteste: GPU por alvo inteiro (1024 x 1024), ms */

typedef struct Pipe { uint32_t key, bkey, wmask; int ztst, zwrite, topo, vu, fx; } Pipe;
static Pipe sPipes[1024];
static int sPipeCount;

/* recursos soltos que a GPU ainda pode estar lendo: xg_libera só quando IsBusy diz que não (senão BlockUntilNotBusy) */
static D3DTexture *sCova[MAX_COVA]; /* (só recursos do XG, TexXg: ver xg_cria) */
static unsigned sCovaBytes[MAX_COVA];
static unsigned char sCovaClasse[MAX_COVA];
static int sCovaN;

/* (degrau 2, etapa 4) a divisão (BT3_GS_DESENHO=1; gs_draw.c decide antes do init, que roda na thread de desenho) */
static int sDiv;                     /* 1: o frame_end numa thread (a dona do dispositivo) e a gravação noutra */
static DWORD sDono;                  /* a thread dona do dispositivo (a do init; 0 depois de soltar) */
static HANDLE sCovaEv;               /* o desenho atendeu o pedido de memória da gravação (GsD3d_Ocioso) */
static volatile unsigned sPedeLivre; /* bytes livres que a gravação espera (0: nada pedido) */
static unsigned sPendGrav;           /* bytes que a gravação pediu para soltar desde a última entrega (ainda não entregues) */
/* as profundidades das vagas que a gravação reaproveitou (a cor vai pela fila do gs_draw.c): uma lista enche na gravação,
   a outra viaja com o retrato e o desenho as põe na cova depois de desenhá-lo */
#define PROF_FILA (2 * MAX_TARGETS)
static D3DTexture *sProfFila[2][PROF_FILA];
static int sProfFilaN[2], sProfFilaG, sProfFilaD = -1;
static D3DTexture *sMostradoTex;     /* a textura do alvo da última imagem apresentada (GsD3d_Repete); NULL: nenhuma */
static DWORD sUltimoPresent;         /* GetTickCount do último Present */
static uint32_t sVuLo[MAX_DRAWS], sVuNv[MAX_DRAWS]; /* (vu_plano) o primeiro vértice e quantos, por desenho da VU1 que coube */
static const GsQuadro *sQ;           /* o quadro que o frame_end desenha */

/* (F5, etapa 8, picos) os contadores do registro dos quadros lentos (gs_internal.h; o registro em si mais abaixo, depois do
   grav_junta). Os de fora deste arquivo (o jogo, a gravação no gs_core.c e no gs_draw.c, o iso360.c, o diario.c) andam
   sempre; os relógios, só com o limiar. Os daqui: as criações pelo XG por classe (0 textura, 1 alvo, 2 profundidade), o
   KB e o tempo delas (o XPhysicalAlloc), as solturas (o XPhysicalFree), o tempo esperando a GPU soltar um recurso da
   cova (BlockUntilNotBusy), o da gravação esperando o desenho soltar memória (espera_desenho), as medidas da memória
   (GlobalMemoryStatus) e as apresentações repetidas (GsD3d_Repete). Os da gravação se zeram na entrega dela; os que
   mais de uma thread toca, lidos por diferença. */
extern "C" {
unsigned gPicos;
unsigned gPicosTexN, gPicosTexPx, gPicosEnvios, gPicosHash, gPicosJEsperas, gPicosQJogo;
uint64_t gPicosTexNs, gPicosEnvioBytes, gPicosJEspera, gPicosGOcioso;
}
static volatile unsigned sPicoXgN[3], sPicoXgKb, sPicoSoltas, sPicoMemMede, sPicoRepete;
static volatile unsigned __int64 sPicoXgTiques, sPicoCovaTiques, sPicoEspMemTiques;

static void esquece_estado(void);
static int sCurPipe = -1, sCurSamp = -1, sEstadoGs;
static GsTex sCurTex = (GsTex)-1;
static D3DTexture *sCurDate;

/* ---- memória (F5, etapa 1) ----------------------------------------------------------------------------------- */

enum { CL_TEX, CL_ALVO, CL_PROF, CL_N }; /* CL_PROF: as profundidades dos alvos (F5, etapa 7) */
enum { MODO_TEX, MODO_ALVO, MODO_FALHOU }; /* o pedido: textura nova, alvo novo, textura depois de o D3D recusar */
enum { BR_ESPACO = 1, BR_CACHE, BR_D3D, BR_FORMATO, BR_ALVO, BR_N }; /* por que uma textura saiu branca */
static const char *const kBranca[BR_N] = {"", "sem espaço e nada a descartar", "cache de 8.192 cheio no quadro",
                                          "a criação falhou mesmo depois do descarte", "formato", "alvo sem textura"};
static struct {
    unsigned pisoMb, texTetoMb, folga; /* os ajustes (um só lugar: mem_init) */
    unsigned vivos[CL_N], nVivos[CL_N], pend[CL_N], nPend[CL_N]; /* bytes reais (alinhados) e quantos */
    unsigned buffers;                  /* os vetores fixos do gs_draw.c */
    unsigned livres, livresMin, criadoDesde, total; /* dwAvailPhys medido, o menor visto, criado desde a medida */
    unsigned pressoes, descN, descBytes, esperas, branca[BR_N];          /* no trecho de 60 quadros */
    unsigned esperasDes;               /* no trecho: as esperas da gravação pelo desenho (com a divisão) */
    unsigned acimaTeto;                /* no trecho: texturas criadas acima do teto (nada descartável) */
    unsigned pressoesTot, descNTot, esperasTot, brancaTot[BR_N], falasBranca[BR_N], falasPressao;
    double descBytesTot;
    unsigned maxVerts, maxVu, maxIdx, maxUni, maxDraws;                  /* buffers: o máximo de um quadro no trecho */
    unsigned emUso;                    /* entradas protegidas na última pressão (usadas nos dois últimos quadros) */
    int seguro;                        /* 0: BT3_INTERP ligado, sem descarte */
    unsigned semAlvo;                  /* alvos sem textura agora */
} sMem;

/* bytes reais de uma textura de 1 nível: o que o XG calcula com o alinhamento do formato, em páginas de 4 KB */
static unsigned tam_real(UINT w, UINT h, D3DFORMAT f) {
    D3DTexture cab;
    UINT t = XGSetTextureHeader(w, h, 1, 0, f, (D3DPOOL)0, 0, 0, 0, &cab, NULL, NULL);
    return (t + 4095u) & ~4095u;
}
/* (720p, retomada: BT3_TEX_TILED=1, diagnóstico; ver otim_init) as texturas do jogo de 32 x 32 ou mais tiled no lugar de
   lineares; as menores (as paletas, 256 x 1) seguem lineares (tiled, uma paleta ocuparia 32 linhas) */
static int sTexTiled;
static D3DFORMAT tex_fmt(UINT w, UINT h) { return sTexTiled && w >= 32 && h >= 32 ? D3DFMT_A8B8G8R8 : D3DFMT_LIN_A8B8G8R8; }
static unsigned tam_tex(UINT w, UINT h) { return tam_real(w, h, tex_fmt(w, h)); }
static unsigned tam_alvo(void) {
    if (sTamAlvo == 0) {
        sTamAlvo = tam_real(sAlvoW, sAlvoH, D3DFMT_A8R8G8B8);
    }
    return sTamAlvo;
}

/* (F5, etapa 8, degrau 2, etapa 2) As texturas do jogo, os alvos e as profundidades são feitos sem o dispositivo, para a
   gravação poder criá-los fora da thread que desenha: o cabeçalho pelo XG em memória comum e os dados em XPhysicalAlloc
   (alinhamento de página, 4 KB, o que o XG pede para textura; escrita combinada, a que o XDK exige para recurso feito à
   mão e a mesma do D3D sem D3DUSAGE_CPU_CACHED_MEMORY). O D3D não conta esse recurso: nunca Release. xg_libera solta os
   dados e o cabeçalho e só se chama com a GPU sem ele (IsBusy falso ou depois do BlockUntilNotBusy, que valem para o
   cabeçalho do XG). O cabeçalho é o primeiro campo: o ponteiro serve de D3DTexture * e de GsTex. Os bytes são os do
   tam_real (o XPhysicalAlloc arredonda para a página), então a conta da memória e o dwAvailPhys andam juntos. */
typedef struct TexXg {
    D3DTexture cab;
    void *dados;    /* o endereço virtual dos dados (XPhysicalAlloc) */
    unsigned bytes; /* os bytes reservados, os mesmos do tam_real */
    unsigned pitch; /* bytes por linha do nível 0, o do XG */
    int prof;       /* 1: é um ProfXg (o cabeçalho que lê a profundidade como cor vem junto, com a cerca dele) */
    unsigned base;  /* (BT3_MIPMAP) os bytes do nível 0: os outros níveis começam em dados + base */
    unsigned niveis; /* (BT3_MIPMAP) os níveis da textura; 0 ou 1: só o nível 0 */
} TexXg;
typedef struct ProfXg {
    TexXg x;
    D3DTexture cor;
} ProfXg;

static TexXg *xg_cria_n(UINT w, UINT h, D3DFORMAT f, size_t tam) {
    TexXg *x = (TexXg *)calloc(1, tam);
    XGTEXTURE_DESC d;
    UINT t;
    if (x == NULL) {
        return NULL;
    }
    t = XGSetTextureHeader(w, h, 1, 0, f, (D3DPOOL)0, 0, 0, 0, &x->cab, NULL, NULL);
    x->bytes = (t + 4095u) & ~4095u;
    {
        unsigned __int64 t0 = __mftb();
        x->dados = XPhysicalAlloc(x->bytes, MAXULONG_PTR, 0, PAGE_READWRITE | PAGE_WRITECOMBINE);
        sPicoXgTiques += __mftb() - t0;
    }
    if (x->dados == NULL) {
        free(x);
        return NULL;
    }
    sPicoXgN[f == D3DFMT_D24S8 ? 2 : f == D3DFMT_LIN_A8B8G8R8 || f == D3DFMT_A8B8G8R8 ? 0 : 1]++;
    sPicoXgKb += x->bytes >> 10;
    XGOffsetResourceAddress(&x->cab, x->dados);
    XGGetTextureDesc(&x->cab, 0, &d);
    x->pitch = d.RowPitch;
    return x;
}
static TexXg *xg_cria(UINT w, UINT h, D3DFORMAT f) { return xg_cria_n(w, h, f, sizeof(TexXg)); }

/* (BT3_MIPMAP=1, diagnóstico do cintilado do cenário, 05/11/2026) uma textura do jogo tiled com a cadeia inteira de níveis,
   não compactados (XGHEADEREX_NONPACKED: cada nível no seu lugar, sem a cauda compartilhada), contígua depois do nível 0.
   O jogo nunca pede mipmap (MXL 0 em toda a luta do f5_duelo): os níveis são gerados aqui, pela média de 2 x 2. */
static int sMipmap;
static TexXg *xg_cria_mip(UINT w, UINT h, UINT niveis) {
    TexXg *x = (TexXg *)calloc(1, sizeof(TexXg));
    XGTEXTURE_DESC d;
    UINT base = 0, mip = 0, t;
    if (x == NULL) {
        return NULL;
    }
    t = XGSetTextureHeaderEx(w, h, niveis, 0, D3DFMT_A8B8G8R8, 0, XGHEADEREX_NONPACKED, 0, XGHEADER_CONTIGUOUS_MIP_OFFSET, 0,
                             &x->cab, &base, &mip);
    x->bytes = (t + 4095u) & ~4095u;
    x->dados = XPhysicalAlloc(x->bytes, MAXULONG_PTR, 0, PAGE_READWRITE | PAGE_WRITECOMBINE);
    if (x->dados == NULL) {
        free(x);
        return NULL;
    }
    sPicoXgN[0]++;
    sPicoXgKb += x->bytes >> 10;
    XGOffsetResourceAddress(&x->cab, x->dados);
    XGGetTextureDesc(&x->cab, 0, &d);
    x->pitch = d.RowPitch;
    x->base = base;
    x->niveis = niveis;
    return x;
}
/* os níveis de uma textura de w x h até 1 x 1 */
/* (05/11) A cadeia para em 32 x 32: na forma não compactada cada nível menor ocupa um bloco de 32 x 32 (4 KB) e os níveis
   pequenos custavam mais que a textura (51% a mais de memória na luta). Além de 32 x 32 a GPU fica no último nível. */
static UINT mip_niveis(UINT w, UINT h) {
    UINT n = 1;
    while (w / 2 >= 32 && h / 2 >= 32) {
        w /= 2;
        h /= 2;
        n++;
    }
    return n;
}
/* (BT3_MIPMAP_LUTADOR, 06/11/2026) As texturas dos lutadores, reconhecidas pelo bloco onde o jogo as põe na memória do GS
   (BtlObjMdl_BindFiles, src/sys/gfxm_e_b.c): os materiais em 0x3480, com as paletas em 0x3C00; a segunda TEX0 (a rampa do
   sombreado do programa 0 da VU1) e a textura do fade (programa 1) em 0x3D40, com as paletas em 0x3D00 e 0x3E40.
   A rampa é uma tabela, não uma imagem: o programa 0 a lê em (0,5 + 0,5 N.L, 0), presa (CLAMP_2 5), e a subtrai da cor
   (ALPHA_2 0x62, Cd - Cs). O nível que a GPU escolhe sai da variação de N.L na tela, não da distância, e muda de um triângulo
   para outro: faixas na sombra do lutador que mudam com o ângulo. A do fade é lida pela direção da normal, do mesmo jeito.
   Os materiais dos lutadores aparecem ampliados (o cintilado nunca foi neles, decisão 42), e a paleta deles muda na luta
   (golpe, escurecer, fade pela distância, olhos e boca): cada paleta nova é uma textura nova e a geração dos níveis de novo.
   Os objetos animados do cenário também usam 0x3480, mas com a paleta em 0x3700: ficam com os níveis.
   0: nenhuma textura dos lutadores com níveis, como no PS2; 1 (padrão, decisão 42 item 6): só as tabelas (rampa e fade)
   sem níveis, os materiais com eles (de longe guardam o detalhe); 2: como antes. */
static int sMipLutador;
static volatile unsigned sMipLutSem; /* texturas de lutador de 64 x 64 ou mais que ficaram sem níveis, no trecho */
#define MIPLUT_FALAS 48
static uint32_t sMipLutVistas[MIPLUT_FALAS]; /* as texturas de objeto já ditas no log (bloco, formato, tamanho, contexto) */
static unsigned sMipLutNVistas;
static UINT mip_niveis(UINT w, UINT h);
extern "C" int GsD3d_TexNiveis(uint32_t tbp, uint32_t cbp, uint32_t psm, uint32_t bits, uint32_t tw, uint32_t th, int ctx) {
    int tabela = tbp >= 0x3D40 && tbp < 0x3E80;
    int material = tbp >= 0x3480 && tbp < 0x3C00 && bits <= 8 && cbp >= 0x3C00 && cbp < 0x3D00;
    int pode = !(tabela && sMipLutador < 2) && !(material && sMipLutador == 0);
    int grande = mip_niveis(tw, th) > 1;
    if (!pode && grande) {
        sMipLutSem++;
    }
    if (tbp >= 0x3480 && tbp < 0x3E80 && sMipLutNVistas < MIPLUT_FALAS) {
        /* (diagnóstico) a primeira vez de cada textura da área dos objetos: o tamanho que o TEX0 dá e o que ela recebeu */
        uint32_t lw = 0, lh = 0, chave, i;
        while ((1u << lw) < tw) lw++;
        while ((1u << lh) < th) lh++;
        chave = tbp | (psm & 0x3F) << 14 | lw << 20 | lh << 24 | (uint32_t)(ctx & 1) << 28 | (cbp >= 0x3C00) << 29;
        for (i = 0; i < sMipLutNVistas && sMipLutVistas[i] != chave; i++) {
        }
        if (i == sMipLutNVistas) {
            sMipLutVistas[sMipLutNVistas++] = chave;
            Diario_Escrever("gs_d3d: mipmap, textura de objeto no quadro %u: bloco 0x%04X, formato 0x%02X, %u x %u, paleta 0x%04X, "
                            "contexto %d: %s; %s", gGsFrame, tbp, psm, tw, th, cbp, ctx + 1,
                            tabela ? "tabela (rampa ou fade)" : material ? "material de lutador" : "outro objeto",
                            !grande ? "um nível só (menor que 64 x 64)" : pode && sMipmap ? "COM níveis" : "sem níveis");
        }
    }
    return pode ? 1 : 0;
}

/* um nível da média de 2 x 2 do anterior (RGBA8, cada canal arredondado); de lado 1, a média de 2 */
static void mip_reduz(const uint32_t *a, UINT lw, UINT lh, uint32_t *b, UINT nw, UINT nh) {
    UINT x, y;
    for (y = 0; y < nh; y++) {
        UINT y0 = lh > 1 ? y * 2 : 0, y1 = lh > 1 ? y * 2 + 1 : 0;
        for (x = 0; x < nw; x++) {
            UINT x0 = lw > 1 ? x * 2 : 0, x1 = lw > 1 ? x * 2 + 1 : 0;
            uint32_t p0 = a[y0 * lw + x0], p1 = a[y0 * lw + x1], p2 = a[y1 * lw + x0], p3 = a[y1 * lw + x1], r = 0;
            int c;
            for (c = 0; c < 32; c += 8) {
                uint32_t s = ((p0 >> c) & 0xFF) + ((p1 >> c) & 0xFF) + ((p2 >> c) & 0xFF) + ((p3 >> c) & 0xFF) + 2;
                r |= ((s >> 2) & 0xFF) << c;
            }
            b[y * nw + x] = r;
        }
    }
}
/* (05/11) a média de 2 x 2 pelo VMX128: oito texels de cada uma das duas linhas por vez; __vavgub faz a média das duas
   linhas e depois a dos pares (os pares e os ímpares separados por __vperm), quatro texels de saída por volta. Cada média
   arredonda para cima (até meio degrau a mais que a da mip_reduz). Só com as linhas alinhadas em 16 bytes e a largura de
   saída múltipla de 4; senão, a mip_reduz. */
static __declspec(align(16)) const unsigned char kMipPares[16] = {0, 1, 2, 3, 8, 9, 10, 11, 16, 17, 18, 19, 24, 25, 26, 27};
static __declspec(align(16)) const unsigned char kMipImpares[16] = {4, 5, 6, 7, 12, 13, 14, 15, 20, 21, 22, 23, 28, 29, 30, 31};
static void mip_reduz_vmx(const uint32_t *a, UINT lw, UINT lh, uint32_t *b, UINT nw, UINT nh) {
    UINT x, y;
    __vector4 pares, impares;
    if (lw < 8 || lh < 2 || (nw & 3) != 0 || nw * 2 != lw || nh * 2 != lh || ((UINT_PTR)a & 15) != 0 || ((UINT_PTR)b & 15) != 0) {
        mip_reduz(a, lw, lh, b, nw, nh);
        return;
    }
    pares = __lvx(kMipPares, 0);
    impares = __lvx(kMipImpares, 0);
    for (y = 0; y < nh; y++) {
        const uint32_t *l0 = a + (y * 2) * lw, *l1 = l0 + lw;
        uint32_t *s = b + y * nw;
        for (x = 0; x < nw; x += 4) {
            __vector4 v0 = __vavgub(__lvx(l0 + x * 2, 0), __lvx(l1 + x * 2, 0));
            __vector4 v1 = __vavgub(__lvx(l0 + x * 2 + 4, 0), __lvx(l1 + x * 2 + 4, 0));
            __stvx(__vavgub(__vperm(v0, v1, pares), __vperm(v0, v1, impares)), s + x, 0);
        }
    }
}
/* (05/11) o custo da geração dos níveis, para o relatório de cada trecho */
static volatile unsigned __int64 sMipTiques, sMipPiorTiques;
static volatile unsigned sMipTex;

/* (BT3_MIPMAP_REF, 05/11) A folhagem recortada pelo teste de alfa sumia de perto: a média de 2 x 2 mistura folha e buraco e
   o alfa cai abaixo do limite. Nas texturas recortadas (parte dos texels passa do limite e parte não), cada nível escala o
   alfa para que a fração de texels com alfa >= ref seja a do nível 0 (a cobertura do recorte se conserva). O alfa é o byte
   alto (o do GS: 0x80 opaco). ref 0 desliga. */
static unsigned sMipRef = 0x40;
static float sMipVies; /* (BT3_MIPMAP_VIES) o viés do nível no sampler */
static float sMipAlfa; /* (BT3_MIPMAP_ALFA) a fração dos gradientes da cor no alfa da folhagem (c12.x) */
static unsigned mip_cobertura(const uint32_t *p, UINT n, unsigned ref, float esc) {
    UINT i, c = 0;
    for (i = 0; i < n; i++) {
        c += (float)(p[i] >> 24) * esc + 0.5f >= (float)ref;
    }
    return c;
}
static void mip_conserva_alfa(uint32_t *p, UINT n, float alvo, unsigned ref) {
    float lo = 0.25f, hi = 8.0f, esc = 1.0f, melhor = 1e9f;
    int k;
    UINT i;
    for (k = 0; k < 16; k++) {
        float m = 0.5f * (lo + hi), c = (float)mip_cobertura(p, n, ref, m) / (float)n;
        if (fabsf(c - alvo) < melhor) {
            melhor = fabsf(c - alvo);
            esc = m;
        }
        if (c < alvo) {
            lo = m;
        } else {
            hi = m;
        }
    }
    if (esc == 1.0f) {
        return;
    }
    for (i = 0; i < n; i++) {
        float a = (float)(p[i] >> 24) * esc + 0.5f;
        p[i] = (p[i] & 0x00FFFFFFu) | ((uint32_t)(a > 255.0f ? 255.0f : a) << 24);
    }
}

/* (F8, BT3_MSAA_VOLTA) os parques das amostras cruas do alvo com MSAA (ms_parque, ms_volta) */
#define MS_PARQUES 2 /* o alvo do quadro e o do anterior (o jogo alterna dois) */
typedef struct MsParque {
    TexXg *tex;   /* sAlvoW x 2 sAlvoH, A8R8G8B8 tiled: as amostras cruas */
    int alvo;     /* -1: vazio */
    unsigned ver; /* a textura do alvo (sAlvoD[].ver) quando ele foi guardado */
    Ret r;        /* o que vale, em pixels do alvo (x em tiles inteiros de 80, y em múltiplos de 8) */
    unsigned uso;
    int media;    /* o que ele guardou veio de uma volta pela média (pixels com as duas amostras iguais à média) */
} MsParque;
static MsParque sMsParque[MS_PARQUES];
static unsigned sMsUso;

/* a GPU ainda usa o recurso (os dois cabeçalhos de uma profundidade) */
static int xg_ocupado(D3DTexture *t) {
    TexXg *x = (TexXg *)t;
    return x->cab.IsBusy() || (x->prof && ((ProfXg *)x)->cor.IsBusy());
}
static void xg_espera(D3DTexture *t) {
    TexXg *x = (TexXg *)t;
    x->cab.BlockUntilNotBusy();
    if (x->prof) {
        ((ProfXg *)x)->cor.BlockUntilNotBusy();
    }
}

static void xg_libera(D3DTexture *t) {
    TexXg *x = (TexXg *)t;
    if (x != NULL) {
        sPicoSoltas++;
        XPhysicalFree(x->dados);
        free(x);
    }
}

/* a memória física livre agora, em bytes (e o menor valor visto) */
static unsigned mem_mede(void) {
    MEMORYSTATUS m;
    sPicoMemMede++;
    GlobalMemoryStatus(&m);
    sMem.livres = (unsigned)m.dwAvailPhys;
    sMem.total = (unsigned)m.dwTotalPhys;
    sMem.criadoDesde = 0;
    if (sMem.livresMin == 0 || sMem.livres < sMem.livresMin) {
        sMem.livresMin = sMem.livres;
    }
    return sMem.livres;
}

/* memória física livre agora, sem mexer na medida da gravação (o desenho e os logs) */
static unsigned livres_agora(void) {
    MEMORYSTATUS m;
    sPicoMemMede++;
    GlobalMemoryStatus(&m);
    return (unsigned)m.dwAvailPhys;
}

/* memória física livre, em MB */
static unsigned mb_livres(void) { return livres_agora() >> 20; }

/* a estimativa sem chamar o sistema (o que foi criado desde a última medida sai dela); perto do piso, medida */
static unsigned mem_livres(unsigned pedido) {
    unsigned est = sMem.livres > sMem.criadoDesde ? sMem.livres - sMem.criadoDesde : 0;
    if (est < sMem.pisoMb * MB + pedido + 32u * MB) {
        est = mem_mede();
    }
    return est;
}

static void mem_cria(int cl, unsigned bytes) {
    sMem.vivos[cl] += bytes;
    sMem.nVivos[cl]++;
    sMem.criadoDesde += bytes;
}

/* o que o quadro teve e o que ficou de fora, para o log */
static struct {
    unsigned quadros, desenhos, vertices, texNovas, trocas, restauros, semVu, semNativo[8], semFb, semTextura;
    /* F5, etapa 6, por família da VU1 (0 vu0, 1 vu4, 2 vu6): desenhos da lista feitos pela GPU, pulados (e deles os
       por falta de espaço nos buffers), triângulos feitos, o maior quadro em vértices e índices; o maior quadro das
       três juntas (vuMaxT: vértices, índices), o que o par tem de comportar; as esperas pelo par;
       o tempo da VU1 na gravação (gs_vu1.c) e o do desenho dela aqui (cópia e chamadas), por quadro */
    unsigned vuFeitos[3], vuPulados[3], vuSemEspaco[3], vuTri[3], vuMaxV[3], vuMaxI[3], vuMaxT[2], vuEsperas;
    double msVuGrav, msVuGravPior, msVuDes, msVuDesPior;
    double msVuCopia, msVuCopiaPior; /* (F5, etapa 8) só a cópia (vu_copia; sem a divisão, também o vu_plano) */
    double msFim, msFimPior, msQuadro, msQuadroPior, msPresent, msPresentPior;
    unsigned acima16, acima33, capturas, maiorDesenho;
    double msCaptura;
    /* F5, etapa 7: profundidade: resolves e restauros (e os pixels de cada), visitas que usaram z, visitas que
       precisavam e não tinham textura; restauros e resolves de cor (pixels), para a estimativa da GPU; o tempo de CPU
       das chamadas da profundidade (o da GPU sai do autoteste) */
    unsigned zRes, zRest, zVisitas, zMantida, zSemTex;
    double corResPx, corRestPx, zResPx, zRestPx, msZ, msZPior, msZQuadro;
    /* F5, etapa 7, segunda parte: as nativas feitas (contorno, tabela, cópia dos ids), as de tabela puladas por motivo
       (0 desligada no BT3_NATIVOS, 1 sem tabela, 2 sem profundidade, 3 alvo não limpo, 4 sem a cópia dos ids), as
       sincronizações da profundidade; o DATE (marcadores, resolves, lidas da textura do alvo, desenhos), o FBA
       (desenhos, os de duas passadas), o alfa alto (desenhos que escrevem alfa com alfa de vértice acima de 0x80, no
       quadro de amostra do trecho) e os pixels das passadas de tela */
    unsigned natCont, natTab, natIds, natTabSem[5], natContSem, natIdsSem, natZSinc, natIdsVelhos;
    unsigned dateMarc, dateRes, dateTex, dateDes, fbaDes, fbaDuas, fbaSemA, alfaAlto, alfaAltoDes;
    double natPx;
    /* (720p, etapa 2) desenhos cortados por a tesoura passar da área dos alvos (primitivas e nativas), e alvos lidos
       como textura além dela (desenhos cujo uv passa da área) */
    unsigned cortados, cortadosNat, lidosAlem;
} sConta;
/* as passadas de tabela por tipo (fonte, mistura e máscara da chave do pipeline), no trecho */
static struct { uint32_t chave; int src; unsigned n; } sTabTipo[8];
static int sTabTipoN;
static LARGE_INTEGER sFreq, sUltimoFim;
#include "cadeia_cpu.h"
static unsigned sAvisado; /* bits: o que já foi dito uma vez no log */
/* (degrau 2, etapa 4) os contadores do trecho que a gravação escreve (o descarte, as brancas, as texturas novas e as
   recusadas); somados aos do log por grav_junta, na entrega (o desenho parado) ou, sem a divisão, no começo do frame_end.
   Os contadores da VU1 do gs_vu1.c (gravação) vão para as cópias do log no mesmo ponto. */
static struct {
    unsigned pressoes, descN, descBytes, esperas, acimaTeto, branca[BR_N], texNovas, semTextura;
} sG;
static unsigned sVuLotes[4][3], sVuDesc[8][2], sVuInstrDesc;

/* (F5, etapa 3) o tempo por passo e os descartes da janela medida (port/x360/headless/passos.c): cada Present vai para
   lá com o quadro do GS mostrado e o tempo dentro dele, e os descartes acumulados desde o começo saem de
   Passos_Descartes (VU1, os nativos 1 a 4, direto no quadro, texturas recusadas, primitivas só do PS2). Com uma janela
   aberta, o resumo de 60 quadros (log_quadros) não se escreve: a medida não paga a escrita do log */
extern "C" void Passos_Apresentou(unsigned quadroGs, unsigned presentUs);
extern "C" int Passos_Medindo(void);
static unsigned sDescAntes[8]; /* o que os sConta já zerados tinham */
static unsigned sPs2Total;     /* gsSkipped somado de cada quadro */
extern "C" int Passos_Descartes(unsigned *v, int n) {
    unsigned agora[8];
    int i;
    agora[0] = sConta.semVu;
    for (i = 1; i <= 4; i++) {
        agora[i] = sConta.semNativo[i];
    }
    agora[5] = sConta.semFb;
    agora[6] = sConta.semTextura;
    agora[7] = sPs2Total + gsSkipped;
    for (i = 0; i < n && i < 8; i++) {
        v[i] = sDescAntes[i] + agora[i];
    }
    return 8;
}

/* ---- o vblank de hardware (F5, etapa 8; docs/x360/plano/F5/08-gravacao.md, seção 18) ------------------------------ */
/* A tela troca de imagem no vblank da saída de vídeo (D3DPRESENT_INTERVAL_ONE, main360.cpp); o relógio do port não sabia
   quando ele vem. A callback de vblank do D3D (SetVerticalBlankCallback, instalada no init pela dona do dispositivo) roda
   numa DPC a cada vblank: guarda o mftb, conta quantos vblanks cada imagem ficou na tela (pelo Swap mostrado, que muda
   quando uma imagem nova entra) e sinaliza um evento. Na DPC só isso: sem float, sem espera, sem o dispositivo (o XDK: só
   Interlocked*, SetEvent e afins, com um handle válido; o evento nasce uma vez e nunca se fecha, então segue válido na
   saída e na queda). Os contadores só crescem; quem lê (o passos, por diferença) está noutra thread e lê palavras
   inteiras. Sai no GsD3d_Soltar (o jogo devolve o dispositivo) e a main a tira de novo antes de soltar o dispositivo. */
static HANDLE sVbEv;                        /* auto-reset: um vblank */
static volatile DWORD sVbN;                 /* vblanks vistos desde a instalação */
static volatile unsigned __int64 sVbTb;     /* o mftb do último */
static volatile DWORD sVbTela[4];           /* imagens que ficaram 1, 2, 3 e 4 ou mais vblanks na tela */
static volatile DWORD sVbPerdidas;          /* vblanks com D3DVBLANK_SWAPMISSED (uma troca pedida que não entrou) */
static volatile DWORD sVbPuladas;           /* imagens que nunca ficaram na tela (duas trocas entre dois vblanks) */
static DWORD sVbSwap, sVbSwapN;             /* (só a DPC) o Swap mostrado e o vblank em que entrou */
static int sVbTemSwap;
static volatile int sVbLigada;              /* a callback instalada (entre o init e o Soltar) */
static unsigned __int64 sVbTb0;             /* o mftb e o QueryPerformanceCounter da instalação (a conversão do mftb) */
static LARGE_INTEGER sVbQ0;
static int sVbHw;                           /* BT3_VBLANK_HW: 1 (o padrão) a espera é pelo vblank de hardware; 0, o Sleep */

/* (BT3_PICOS_TELA, 08-gravacao.md, seção 25) a imagem ligada ao quadro: a DPC guarda, por troca (o Swap mostrado), o vblank
   em que ela entrou e o mftb dele; o desenho guarda, por troca (o QuerySwapStatus logo depois do Present), o quadro do GS, se
   foi uma repetição (GsD3d_Repete) e o mftb do Present. Um escritor por anel; o desenho lê os dois (tela_processa). */
#define TELA_N 64
struct TelaEnt {
    volatile DWORD swap, n;
    volatile unsigned __int64 tb;
};
struct TelaPres {
    DWORD swap;
    unsigned q;
    int repete;
    unsigned __int64 tb;
};
/* Etapa 7: o número local do filme acompanha a troca até o vblank que a mostrou. */
static int sFilmeLog;
struct FilmePres { DWORD swap; unsigned global, local, tipo, quadro; };
static FilmePres sFilmePres[TELA_N], sFilmeAtual, sFilmeVisto;
static int sFilmeAlvoAtual;
static DWORD sFilmeFeito;
static int sFilmeTem;
static void filme_apresentou(void);
static int sTelaLiga;                 /* a chave */
static TelaEnt sTelaEnt[TELA_N];     /* (só a DPC escreve) */
static volatile DWORD sTelaUlt;      /* a última troca guardada pela DPC */
static volatile int sTelaTem;
static TelaPres sTelaPres[TELA_N];   /* (só o desenho) */

static void WINAPI vblank_cb(D3DVBLANKDATA *d) {
    DWORD n = sVbN + 1, k;
    sVbTb = __mftb();
    if (d != NULL) {
        if (!sVbTemSwap) {
            sVbTemSwap = 1;
            sVbSwap = d->Swap;
            sVbSwapN = n;
        } else if (d->Swap != sVbSwap) {
            k = n - sVbSwapN; /* os vblanks em que a imagem anterior ficou na tela */
            sVbTela[k >= 4 ? 3 : k == 0 ? 0 : k - 1]++;
            sVbPuladas += d->Swap - sVbSwap - 1;
            sVbSwap = d->Swap;
            sVbSwapN = n;
            if (sTelaLiga || sFilmeLog) { /* (só inteiros: a DPC) */
                TelaEnt *e = &sTelaEnt[d->Swap % TELA_N];
                e->swap = d->Swap;
                e->n = n;
                e->tb = sVbTb;
                __lwsync();
                sTelaUlt = d->Swap;
                sTelaTem = 1;
            }
        }
        if (d->Flags & D3DVBLANK_SWAPMISSED) {
            sVbPerdidas++;
        }
    }
    __lwsync();
    sVbN = n;
    SetEvent(sVbEv);
}

static void vblank_init(void) {
    if (sVbEv == NULL) {
        sVbEv = CreateEvent(NULL, FALSE, FALSE, NULL);
    }
    if (sVbEv == NULL) {
        Diario_Escrever("gs_d3d: vblank: ERRO no evento; sem a medida da tela");
        return;
    }
    sVbTb0 = __mftb();
    QueryPerformanceCounter(&sVbQ0);
    sDev->SetVerticalBlankCallback(vblank_cb); /* (por último: o primeiro vblank pode vir já) */
    sVbLigada = 1;
    Diario_Escrever("gs_d3d: vblank: a callback do vblank de hardware instalada (a medida da tela no passos); a espera de "
                    "vblank %s (BT3_VBLANK_HW=%d)", sVbHw ? "pelo vblank de hardware, o Sleep de reserva" : "pelo Sleep", sVbHw);
}

/* (a dona do dispositivo, antes de soltá-lo) */
static void vblank_tira(void) {
    if (sDev != NULL && sVbEv != NULL) {
        sVbLigada = 0; /* (a espera volta ao Sleep já, sem esperar os 50 ms sem vblank) */
        sDev->SetVerticalBlankCallback(NULL);
    }
}

/* (b) A espera pelo vblank de hardware: o vblank_wait do plat_stub.c (a thread do jogo) espera o evento da callback em vez do
   Sleep. A mesma conta do vblank_wait: um alvo (o vblank que acaba a próxima espera) que anda um por chamada; o vblank que já
   passou não se espera (o passo da luta que passou de um vblank não perde a vez: a segunda espera dele acaba no tempo); mais
   de seis vblanks atrás (100 ms), um alvo novo a partir de agora, sem esperar (a primeira chamada também). Nenhuma espera a
   mais que no Sleep: o número de esperas por passo é o mesmo, e cada uma acaba no vblank de hardware em vez de num momento
   da grade do Sleep, sem fase com o vídeo. O Sleep fica de reserva: sem a callback (antes do init, depois do Soltar), com
   BT3_VBLANK_HW=0, sem vblank há 50 ms ou um evento que não veio em 50 ms (a Guide, o dispositivo parado). Devolve 2 se
   esperou, 1 se o vblank já tinha passado (sem espera), 0 para o Sleep; *desdeNs: de o último vblank até agora.
   (seção 20) A conta do alvo mora no vblank_alvo.h, com o recomeço pela dívida parada: a fila da gravação segurava o passo
   em dois vblanks com o alvo atrasado, e a espera sumia (a janela 1 da rodada da seção 19). Só a thread do jogo a mexe. */
static VbAlvo sVbConta;
static int sVbNaReserva;
static unsigned sVbReservas, sVbDitas;

/* os ns de um tique do mftb (contra o QueryPerformanceCounter desde a instalação; no primeiro segundo, o do contador) */
static double vblank_ns_por_tique(void) {
    LARGE_INTEGER q;
    unsigned __int64 tb = __mftb();
    QueryPerformanceCounter(&q);
    if (tb - sVbTb0 > 50000000ull && q.QuadPart > sVbQ0.QuadPart && sFreq.QuadPart != 0) {
        return (double)(q.QuadPart - sVbQ0.QuadPart) * 1e9 / (double)sFreq.QuadPart / (double)(tb - sVbTb0);
    }
    return sFreq.QuadPart != 0 ? 1e9 / (double)sFreq.QuadPart : 20.0;
}

static int vblank_reserva(const char *motivo) {
    vb_solta(&sVbConta);
    sVbReservas++;
    if (!sVbNaReserva && sVbDitas < 20) { /* (a passagem, não cada espera; poucas vezes: a Guide pode ir e vir) */
        sVbDitas++;
        Diario_Escrever("gs_d3d: vblank: a espera no Sleep (%s; %u esperas no Sleep até aqui)", motivo, sVbReservas);
    }
    sVbNaReserva = 1;
    return 0;
}

extern "C" int GsD3d_VblankEspera(unsigned long long *desdeNs) {
    DWORD n;
    unsigned __int64 tb, t;
    double f;
    int r = 1;
    *desdeNs = 0;
    if (sVbEv == NULL || !sVbHw || !sVbLigada) {
        return 0;
    }
    f = vblank_ns_por_tique();
    n = sVbN;
    __lwsync();
    tb = sVbTb;
    t = __mftb();
    if (n == 0) {
        return 0; /* (instalada há menos de um vblank) */
    }
    if ((double)(t - tb) * f > 50e6) {
        return vblank_reserva("sem vblank de hardware há 50 ms");
    }
    if (sVbNaReserva) {
        sVbNaReserva = 0;
        if (sVbDitas < 20) {
            sVbDitas++;
            Diario_Escrever("gs_d3d: vblank: a espera de volta ao vblank de hardware");
        }
    }
    /* (a primeira, ou 100 ms atrás, ou o vblank já passou: sem esperar; a dívida parada: espera o próximo; vblank_alvo.h) */
    if (vb_decide(&sVbConta, (unsigned)n) == 0) {
        do {
            if (WaitForSingleObject(sVbEv, 50) != WAIT_OBJECT_0) {
                return vblank_reserva("o evento do vblank não veio em 50 ms");
            }
            n = sVbN; /* (o evento pode ser de um vblank já contado: confere pelo número) */
        } while ((int)((unsigned)n - sVbConta.alvo) < 0);
        __lwsync();
        tb = sVbTb;
        t = __mftb();
        vb_esperou(&sVbConta);
        r = 2;
    }
    *desdeNs = (unsigned long long)((double)(t - tb) * f);
    return r;
}

/* para o passos.c: as imagens por vblanks na tela (1, 2, 3, 4 ou mais), as trocas perdidas, as imagens puladas e os
   vblanks vistos, acumulados desde a instalação, e (seção 20) da espera pelo vblank de hardware as chamadas com o vblank já
   passado, os alvos recomeçados pela dívida parada e os novos por estar 100 ms atrás; 0 sem a callback (antes do init) */
extern "C" int Passos_Tela(unsigned *v, int n) {
    unsigned agora[10];
    int i;
    if (sVbEv == NULL) {
        return 0;
    }
    for (i = 0; i < 4; i++) {
        agora[i] = sVbTela[i];
    }
    agora[4] = sVbPerdidas;
    agora[5] = sVbPuladas;
    agora[6] = sVbN;
    agora[7] = sVbConta.passadas; /* (só a thread do jogo os escreve, e é ela que lê, pelo passos) */
    agora[8] = sVbConta.recomecos;
    agora[9] = sVbConta.longes;
    for (i = 0; i < n && i < 10; i++) {
        v[i] = agora[i];
    }
    return 10;
}

/* o relógio para o gs_vu1.c (C, sem o xtl.h): o tempo da VU1 na gravação do quadro */
extern "C" uint64_t GsD3d_Tique(void) {
    LARGE_INTEGER t;
    if (!gX360Log) return 0;
    QueryPerformanceCounter(&t);
    return (uint64_t)t.QuadPart;
}
extern "C" double GsD3d_Ms(uint64_t tiques) {
    return (double)tiques * 1000.0 / (double)sFreq.QuadPart;
}
extern "C" {
extern unsigned gGsVu1Lotes[4][3], gGsVu1Desconhecido[8][2], gGsVu1InstrDesc; /* gs_vu1.c */
extern double gGsVu1Ms;
}

static double ms_desde(const LARGE_INTEGER *a) {
    LARGE_INTEGER b;
    QueryPerformanceCounter(&b);
    return (double)(b.QuadPart - a->QuadPart) * 1000.0 / (double)sFreq.QuadPart;
}

static void diagnostico_inicio(LARGE_INTEGER *t) {
    t->QuadPart = 0;
    if (gX360Log) QueryPerformanceCounter(t);
}
static double diagnostico_ms(const LARGE_INTEGER *t) {
    return gX360Log ? ms_desde(t) : 0.0;
}

static unsigned sPicoPress, sPicoDescN, sPicoEsperas, sPicoLotes; /* (picos) da gravação, desde a última entrega */

/* o que a gravação contou desde a última vez passa para os contadores do log (os dois lados parados um para o outro) */
static void grav_junta(void) {
    int i, j, k;
    sMem.pressoes += sG.pressoes;
    sMem.descN += sG.descN;
    sMem.descBytes += sG.descBytes;
    sMem.esperasDes += sG.esperas;
    sMem.acimaTeto += sG.acimaTeto;
    for (i = 0; i < BR_N; i++) {
        sMem.branca[i] += sG.branca[i];
    }
    sConta.texNovas += sG.texNovas;
    sConta.semTextura += sG.semTextura;
    sPicoPress += sG.pressoes; /* (picos: o quadro que a gravação entrega) */
    sPicoDescN += sG.descN;
    sPicoEsperas += sG.esperas;
    memset(&sG, 0, sizeof(sG));
    for (i = 0; i < 4; i++) {
        for (j = 0; j < 3; j++) {
            sVuLotes[i][j] += gGsVu1Lotes[i][j];
            sPicoLotes += gGsVu1Lotes[i][j];
        }
    }
    for (i = 0; i < 8 && gGsVu1Desconhecido[i][1] != 0; i++) {
        for (k = 0; k < 8 && sVuDesc[k][1] != 0 && sVuDesc[k][0] != gGsVu1Desconhecido[i][0]; k++) {
        }
        if (k < 8) {
            sVuDesc[k][0] = gGsVu1Desconhecido[i][0];
            sVuDesc[k][1] += gGsVu1Desconhecido[i][1];
        }
    }
    sVuInstrDesc += gGsVu1InstrDesc;
    memset(gGsVu1Lotes, 0, sizeof(gGsVu1Lotes));
    memset(gGsVu1Desconhecido, 0, sizeof(gGsVu1Desconhecido));
    gGsVu1InstrDesc = 0;
}

/* ---- o registro dos quadros lentos (F5, etapa 8, picos; BT3_PICOS=L) ------------------------------------------- */
/* (gs_internal.h; a leitura em docs/x360/plano/F5/08-gravacao.md, seção 11) Três lados por quadro, cada um escrito pela
   própria thread na fronteira dela, numa vaga do anel pelo número do quadro do GS: o jogo (Picos_Jogo, na entrega da
   lista), a gravação (Picos_Gravou, na entrega do retrato) e o desenho (picos_apresentou e picos_desenho, no frame_end,
   que também põe a marca da GPU antes do Present). O desenho do quadro N escreve a linha do N - 2: os três lados dele já
   passaram e a GPU já chegou à marca dele (se não chegou, a linha diz -1). Por quadro: duas leituras do mftb no jogo
   (mais duas por espera de fato), quatro na gravação, duas no desenho, uma marca na GPU (D3DCALLBACK_IDLE: a GPU esvazia
   o pipeline uma vez por quadro, antes do Present). As linhas vão pelo diário (um anel; a escritora grava noutra thread),
   também dentro da janela do passos. */
extern "C" {
extern unsigned gPicosIsoN, gPicosDiario, gPicosDiarioDiscoUs; /* iso360.c, diario.c */
extern unsigned __int64 gPicosIsoBytes, gPicosIsoTiques;
extern unsigned gPortVBlanks; /* plat_stub.c */
}
#define PICOS_N 16
struct PicoJ {
    unsigned q, esperas, vblanks, vblank, isoN, isoKb, diario;
    float per, espera, vb, isoMs, discoMs;
    unsigned __int64 tb; /* o mftb da entrega (BT3_PICOS_TELA) */
};
struct PicoG {
    unsigned q, qJogo, texN, texKpx, envios, envioKb, hash, lotes, desenhos, verts, vuVerts, vuIdx, press, descN, esperasMem;
    unsigned xg[3], xgKb, soltas, memMede;
    float per, ocupada, espDes, ocioso, espMem, texMs, xgMs;
    unsigned __int64 tb; /* o mftb da entrega (BT3_PICOS_TELA) */
};
struct PicoD {
    unsigned q, captura, repete;
    float per, fim, present, cova, copiaVu; /* (copiaVu: a cópia da VU1 dentro do frame_end; 0 com BT3_VU1_DIRETO) */
    unsigned __int64 marca; /* o mftb quando a CPU pôs a marca da GPU */
};
static PicoJ sPJ[PICOS_N];
static PicoG sPG[PICOS_N];
static PicoD sPD[PICOS_N];
static volatile unsigned __int64 sPicoGpu[PICOS_N]; /* o mftb quando a GPU terminou o quadro (picos_cb) */
static double sPicoTbMs = 49875.0;                    /* tiques do mftb por ms (calibrado a cada resumo) */
static unsigned __int64 sPicoPresAnt, sPicoPres;      /* o mftb logo depois do Present: o anterior e o deste quadro */

static float picos_ms(unsigned __int64 tiques) {
    return (float)((double)tiques / sPicoTbMs);
}

/* o jogo entregou a lista do quadro (gs_core.c, Port_GsVif1Chain): o período desde a entrega anterior, a espera pela
   gravação nele (render_wait), a espera de vblank, os vblanks; o disco e o diário desde a entrega anterior */
extern "C" void Picos_Jogo(unsigned quadro, uint64_t vblankNs) {
    static unsigned __int64 ant, isoB, isoT;
    static unsigned vbAnt, isoN, diario, discoUs;
    unsigned __int64 t = __mftb(), b, tt;
    PicoJ *p = &sPJ[quadro % PICOS_N];
    unsigned vb = gPortVBlanks, n;
    p->q = ~0u; /* (a vaga em escrita) */
    __lwsync();
    p->per = ant != 0 ? picos_ms(t - ant) : 0.0f;
    ant = t;
    p->espera = picos_ms(gPicosJEspera);
    p->esperas = gPicosJEsperas;
    gPicosJEspera = 0;
    gPicosJEsperas = 0;
    p->vb = (float)((double)vblankNs / 1e6);
    p->vblanks = vb - vbAnt;
    vbAnt = vb;
    p->vblank = vb;
    n = gPicosIsoN;
    p->isoN = n - isoN;
    isoN = n;
    b = gPicosIsoBytes;
    p->isoKb = (unsigned)((b - isoB) >> 10);
    isoB = b;
    tt = gPicosIsoTiques;
    p->isoMs = sFreq.QuadPart != 0 ? (float)((double)(tt - isoT) * 1000.0 / (double)sFreq.QuadPart) : 0.0f;
    isoT = tt;
    n = gPicosDiario;
    p->diario = n - diario;
    diario = n;
    n = gPicosDiarioDiscoUs;
    p->discoMs = (float)(n - discoUs) / 1000.0f;
    discoUs = n;
    p->tb = t;
    __lwsync();
    p->q = quadro;
}

/* a gravação entregou o retrato do quadro (gs_draw.c, desenho_entrega; sem a divisão, antes do frameEnd): o período
   desde a entrega anterior e, dele, a espera pelo desenho, o tempo sem trabalho (esperando a lista do jogo) e o resto,
   ocupada; e o que ela fez no quadro. c: desenhos, vértices de CPU, da VU, índices, constantes. */
extern "C" void Picos_Gravou(unsigned quadro, uint64_t esperaTiques, const uint32_t *c) {
    static unsigned __int64 ant, xgT;
    static unsigned xg[3], xgKb, soltas, memMede;
    unsigned __int64 t = __mftb(), x;
    PicoG *p = &sPG[quadro % PICOS_N];
    unsigned i, n;
    p->q = ~0u;
    __lwsync();
    p->per = ant != 0 ? picos_ms(t - ant) : 0.0f;
    ant = t;
    p->ocioso = picos_ms(gPicosGOcioso);
    gPicosGOcioso = 0;
    p->espDes = picos_ms(esperaTiques);
    p->espMem = picos_ms(sPicoEspMemTiques);
    sPicoEspMemTiques = 0;
    p->ocupada = p->per - p->ocioso - p->espDes;
    p->qJogo = gPicosQJogo;
    p->texN = gPicosTexN;
    p->texKpx = (gPicosTexPx + 500) / 1000;
    p->texMs = (float)((double)gPicosTexNs / 1e6);
    p->envios = gPicosEnvios;
    p->envioKb = (unsigned)(gPicosEnvioBytes >> 10);
    p->hash = gPicosHash;
    gPicosTexN = gPicosTexPx = gPicosEnvios = gPicosHash = 0;
    gPicosTexNs = gPicosEnvioBytes = 0;
    p->lotes = sPicoLotes;
    p->press = sPicoPress;
    p->descN = sPicoDescN;
    p->esperasMem = sPicoEsperas;
    sPicoLotes = sPicoPress = sPicoDescN = sPicoEsperas = 0;
    p->desenhos = c[0];
    p->verts = c[1];
    p->vuVerts = c[2];
    p->vuIdx = c[3];
    for (i = 0; i < 3; i++) { /* (os que outra thread também toca: por diferença) */
        n = sPicoXgN[i];
        p->xg[i] = n - xg[i];
        xg[i] = n;
    }
    n = sPicoXgKb;
    p->xgKb = n - xgKb;
    xgKb = n;
    x = sPicoXgTiques;
    p->xgMs = picos_ms(x - xgT);
    xgT = x;
    n = sPicoSoltas;
    p->soltas = n - soltas;
    soltas = n;
    n = sPicoMemMede;
    p->memMede = n - memMede;
    memMede = n;
    p->tb = t;
    __lwsync();
    p->q = quadro;
}

#ifdef BT3_PERFIL_CADEIA
/* ---- o relógio da gravação por desenho (F5, seção 38; só na build de perfil) ---------------------------------------- */
/* BT3_RELOGIO_GRAV=Q1,Q2,... (até 16 quadros; 0 ou ausente, desligado): o gs_draw.c carimba com o mftb o instante em que
   cada desenho ficou pronto (o seguinte começou; o último, na entrega) e, na entrega dos quadros da lista, a gravação copia
   os carimbos para uma vaga (Relogio_Gravou, depois do Picos_Gravou, que já pôs J e G no anel). O desenho escreve a vaga
   pelo diário a partir do quadro seguinte, até quatro linhas por quadro, depois do cadeia_fim: os carimbos em us desde a
   entrega do jogo (J; sem BT3_PICOS, desde o primeiro desenho) e a curva de dezesseis avos de J a G no formato do falso,
   para o prefixos_teto.py. É o progresso real da gravação no Xenon, que a seção 36 modelava (U, W, X). Por último, a
   linha "relogio: fim" com G, P (a marca da GPU posta antes do Present) e U (a GPU chegou a ela) desde J, esperando a
   GPU até seis quadros. BT3_RELOGIO_MARCAS=0 tira os carimbos e deixa a linha do fim: o controle da mesma build, que
   diz quanto os carimbos custam em G, P e U sem depender do limiar do picos. */
#define REL_VAGAS 4
#define REL_MAX 4096
#define REL_LINHA 100
struct RelVaga {
    volatile unsigned estado; /* 0 livre, 1 cheia (a gravação escreveu), o desenho a esvazia */
    unsigned quadro, desenhos, marcados, escritos, temJ, cab;
    unsigned __int64 j, primeiro, g, t[REL_MAX];
};
static RelVaga sRel[REL_VAGAS];
static unsigned sRelQ[16], sRelQN, sRelPerdidas;

extern "C" int Relogio_Ligado(void) {
    const char *e = getenv("BT3_RELOGIO_GRAV");
    char *f;
    int marcas;
    if (e == NULL || strcmp(e, "0") == 0) {
        return 0;
    }
    while (*e != 0 && sRelQN < 16) {
        unsigned long v = strtoul(e, &f, 10);
        if (f == e || (*f != ',' && *f != 0)) {
            Diario_Escrever("relogio: BT3_RELOGIO_GRAV inválida (use Q1,Q2,...); desligado");
            sRelQN = 0;
            return 0;
        }
        sRelQ[sRelQN++] = (unsigned)v;
        e = *f == ',' ? f + 1 : f;
    }
    e = getenv("BT3_RELOGIO_MARCAS");
    marcas = e == NULL || strcmp(e, "0") != 0;
    Diario_Escrever("relogio: o relógio da gravação ligado em %u quadros (build de perfil), o primeiro %u, %s", sRelQN,
                    sRelQN ? sRelQ[0] : 0u, marcas ? "com os carimbos por desenho" : "sem os carimbos (BT3_RELOGIO_MARCAS=0)");
    return sRelQN == 0 ? 0 : marcas ? 2 : 1;
}

extern "C" void Relogio_Gravou(unsigned quadro, unsigned desenhos, unsigned marcados, const uint64_t *t, uint64_t primeiro) {
    unsigned i;
    RelVaga *v = NULL;
    const PicoG *g = &sPG[quadro % PICOS_N];
    for (i = 0; i < sRelQN && sRelQ[i] != quadro; i++) {
    }
    if (i == sRelQN) {
        return;
    }
    for (i = 0; i < REL_VAGAS && v == NULL; i++) {
        if (sRel[i].estado == 0) {
            v = &sRel[i];
        }
    }
    if (v == NULL) {
        sRelPerdidas++;
        return;
    }
    v->quadro = quadro;
    v->desenhos = desenhos;
    v->marcados = marcados < REL_MAX ? marcados : REL_MAX;
    memcpy(v->t, t, v->marcados * sizeof(v->t[0]));
    v->primeiro = primeiro;
    v->temJ = 0;
    v->g = __mftb();
    if (gPicos != 0 && g->q == quadro) { /* (o Picos_Gravou acabou de escrever a vaga, nesta thread) */
        const PicoJ *j = &sPJ[g->qJogo % PICOS_N];
        v->g = g->tb;
        if (j->q == g->qJogo && j->tb != 0) {
            v->j = j->tb;
            v->temJ = 1;
        }
    }
    if (!v->temJ) {
        v->j = primeiro;
    }
    v->escritos = 0;
    v->cab = 0;
    __lwsync();
    v->estado = 1;
}

static int rel_us(unsigned __int64 t, unsigned __int64 j) {
    double us = (double)(__int64)(t - j) * 1000.0 / sPicoTbMs;
    return us < -9999999.0 ? -9999999 : us > 99999999.0 ? 99999999 : (int)(us + (us < 0 ? -0.5 : 0.5));
}

/* (o desenho, no fim do frame_end, fora do tempo do quadro) até quatro linhas de uma vaga cheia de quadro anterior */
static void relogio_escreve(unsigned quadro) {
    RelVaga *v = NULL;
    unsigned i, k, linhas = 0;
    char buf[REL_LINHA * 12 + 16]; /* (os valores limitados a 8 dígitos com sinal) */
    for (i = 0; i < REL_VAGAS; i++) { /* (a mais velha: o anel do picos guarda P e U por 16 quadros) */
        if (sRel[i].estado == 1 && sRel[i].quadro < quadro && (v == NULL || sRel[i].quadro < v->quadro)) {
            v = &sRel[i];
        }
    }
    if (v == NULL) {
        return;
    }
    __lwsync();
    if (!v->cab) {
        v->cab = 1;
        Diario_Escrever("relogio: quadro %u desenhos %u marcados %u; %s, ms: primeiro desenho %.3f, entrega da gravação (G) "
                        "%.3f; carimbos em us, o desenho i pronto quando o i+1 começou (o último em G); %u vagas perdidas",
                        v->quadro, v->desenhos, v->marcados, v->temJ ? "desde a entrega do jogo (J)" :
                        "sem J (BT3_PICOS desligado): desde o primeiro desenho",
                        v->primeiro != 0 ? (double)(__int64)(v->primeiro - v->j) / sPicoTbMs : -1.0,
                        (double)(__int64)(v->g - v->j) / sPicoTbMs, sRelPerdidas);
    }
    while (v->escritos < v->marcados && linhas < 4) {
        unsigned fim = v->escritos + REL_LINHA < v->marcados ? v->escritos + REL_LINHA : v->marcados, p = 0;
        for (k = v->escritos; k < fim; k++) {
            p += sprintf(buf + p, " %d", rel_us(v->t[k], v->j));
        }
        Diario_Escrever("relogio: quadro %u de %u a %u us%s", v->quadro, v->escritos, fim - 1, buf);
        v->escritos = fim;
        linhas++;
    }
    if (v->escritos >= v->marcados) {
        unsigned kq = v->quadro % PICOS_N;
        int temP = sPD[kq].q == v->quadro, temU = temP && sPicoGpu[kq] != 0;
        if (!temU && quadro < v->quadro + 6) {
            return; /* (a GPU ainda não chegou à marca do quadro) */
        }
        if (v->marcados > 0 && v->desenhos > 16 && v->g > v->j) { /* (a curva de dezesseis avos de J a G, no formato do falso) */
            unsigned p = 0;
            double tot = (double)(v->g - v->j);
            for (k = 0; k <= 16; k++) {
                unsigned d = k * v->desenhos / 16;
                unsigned __int64 tk = d < v->marcados ? v->t[d] : v->g;
                double m = (double)(__int64)(tk - v->j) / tot * 1000.0;
                p += sprintf(buf + p, " %d", m < -9999.0 ? -9999 : m > 99999.0 ? 99999 : (int)(m + (m < 0 ? -0.5 : 0.5)));
            }
            Diario_Escrever("relogio: curva quadro %u desenhos %u ms %.3f milesimos%s", v->quadro, v->desenhos,
                            tot / sPicoTbMs, buf);
        }
        Diario_Escrever("relogio: fim quadro %u desenhos %u marcados %u; ms desde J: G %.3f, marca da GPU posta (P) %.3f, GPU "
                        "acabou (U) %.3f", v->quadro, v->desenhos, v->marcados, (double)(__int64)(v->g - v->j) / sPicoTbMs,
                        temP ? (double)(__int64)(sPD[kq].marca - v->j) / sPicoTbMs : -1.0,
                        temU ? (double)(__int64)(sPicoGpu[kq] - v->j) / sPicoTbMs : -1.0);
        __lwsync();
        v->estado = 0;
    }
}
#define RELOGIO_ESCREVE(q) relogio_escreve(q)
#else
#define RELOGIO_ESCREVE(q) ((void)0)
#endif

static void WINAPI picos_cb(DWORD k) {
    sPicoGpu[k] = __mftb();
    __lwsync();
}

/* antes do Present: a marca da GPU (o callback roda quando a GPU acabou tudo o que veio antes, numa DPC da thread de
   hardware 1, como as marcas do BT3_TEMPOS) */
static void picos_marca(unsigned quadro) {
    unsigned k = quadro % PICOS_N;
    sPicoGpu[k] = 0;
    sPD[k].marca = __mftb();
    sDev->InsertCallback(D3DCALLBACK_IDLE | D3DCALLBACK_CPU1, picos_cb, k);
}

static unsigned sPicoHist[5], sPicoQuadros, sPicoJanela, sPicoAcima, sPicoAcimaJogo, sPicoAcimaCap, sPicoPiorQ;
static unsigned sPicoGpuPend;
static float sPicoPior;
static unsigned __int64 sPicoCalTb;
static LARGE_INTEGER sPicoCalQ;

/* a linha do quadro n (dois atrás do que o desenho acabou de apresentar) e, a cada 60, o resumo */
static void picos_escreve(unsigned n) {
    static const PicoJ semJ = {0, 0, 0, 0, 0, 0, 0, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f};
    static PicoG semG;
    unsigned k = n % PICOS_N, b;
    const PicoD *d = &sPD[k];
    const PicoJ *j;
    const PicoG *g;
    unsigned __int64 gf = sPicoGpu[k], ga = sPicoGpu[(n - 1) % PICOS_N];
    float per = d->per, gpuFim, gpuPer;
    if (d->q != n) {
        return;
    }
    if (semG.per == 0.0f) {
        semG.per = semG.ocupada = semG.espDes = semG.ocioso = semG.espMem = -1.0f;
    }
    g = sPG[k].q == n ? &sPG[k] : &semG;
    /* o lado do jogo pelo quadro do jogo que a gravação recebeu com a lista (os dois contadores andam juntos na luta; sem a
       gravação, pelo mesmo número) */
    b = g != &semG ? g->qJogo : n;
    j = sPJ[b % PICOS_N].q == b ? &sPJ[b % PICOS_N] : &semJ;
    b = per <= 36.7f ? 0 : per <= 45.0f ? 1 : per <= 58.0f ? 2 : per <= 83.0f ? 3 : 4;
    sPicoHist[b]++;
    sPicoQuadros++;
    sPicoJanela += Passos_Medindo() != 0;
    if (per > sPicoPior) {
        sPicoPior = per;
        sPicoPiorQ = n;
    }
    sPicoGpuPend += gf == 0;
    if (per > (float)gPicos || j->per > (float)gPicos) {
        sPicoAcima++;
        sPicoAcimaJogo += j->per > (float)gPicos;
        sPicoAcimaCap += d->captura != 0;
        gpuFim = gf != 0 ? picos_ms(gf - d->marca) : -1.0f;
        gpuPer = gf != 0 && ga != 0 && gf > ga ? picos_ms(gf - ga) : -1.0f;
        Diario_Escrever("picos: quadro %u (vblank %u)%s%s: apresentação %.1f ms; jogo %.1f (espera da gravação %.1f em %u, "
                        "vblank %.1f, %u vblanks); gravação %.1f (ocupada %.1f, dela memória %.1f; esperando o desenho %.1f, "
                        "sem trabalho %.1f); desenho: frame_end %.1f (cópia da VU1 %.1f), Present %.1f, cova %.1f, %u repetidas; GPU: fim %.1f "
                        "depois da CPU, período %.1f",
                        n, j->vblank, d->captura ? ", CAPTURA" : "", Passos_Medindo() ? ", na janela" : "", per, j->per,
                        j->espera, j->esperas, j->vb, j->vblanks, g->per, g->ocupada, g->espMem, g->espDes, g->ocioso, d->fim,
                        d->copiaVu, d->present, d->cova, d->repete, gpuFim, gpuPer);
        Diario_Escrever("picos:   quadro %u, o que teve: texturas %u (%u mil pixels, %.1f ms), envios %u (%u KB), hash %u, "
                        "VU1 %u lotes, desenhos %u, vértices %u de CPU e %u da VU (%u índices); descarte: %u pressões, %u "
                        "texturas, %u esperas; memória medida %u vezes; XG: %u texturas, %u alvos, %u profundidades (%u KB, "
                        "%.1f ms), %u soltas; disco %u leituras (%u KB, %.1f ms); diário %u linhas, escritora %.1f ms",
                        n, g->texN, g->texKpx, g->texMs, g->envios, g->envioKb, g->hash, g->lotes, g->desenhos, g->verts,
                        g->vuVerts, g->vuIdx, g->press, g->descN, g->esperasMem, g->memMede, g->xg[0], g->xg[1], g->xg[2],
                        g->xgKb, g->xgMs, g->soltas, j->isoN, j->isoKb, j->isoMs, j->diario, j->discoMs);
    }
    if (sPicoQuadros < 60) {
        return;
    }
    {   /* a calibração do mftb contra o QueryPerformanceCounter, no trecho */
        LARGE_INTEGER qn;
        unsigned __int64 tb = __mftb();
        QueryPerformanceCounter(&qn);
        if (sPicoCalTb != 0 && qn.QuadPart > sPicoCalQ.QuadPart && sFreq.QuadPart != 0) {
            sPicoTbMs = (double)(tb - sPicoCalTb) / ((double)(qn.QuadPart - sPicoCalQ.QuadPart) * 1000.0 / (double)sFreq.QuadPart);
        }
        sPicoCalTb = tb;
        sPicoCalQ = qn;
    }
    Diario_Escrever("picos: resumo, quadro %u: %u quadros (%u na janela), %u acima de %u ms (%u pelo jogo, %u com captura); "
                    "apresentação até 36,7 ms %u, até 45 %u, até 58 %u, até 83 %u, acima %u; pior %.1f ms no quadro %u; GPU "
                    "sem chegar à marca em dois quadros %u",
                    n, sPicoQuadros, sPicoJanela, sPicoAcima, gPicos, sPicoAcimaJogo, sPicoAcimaCap, sPicoHist[0], sPicoHist[1],
                    sPicoHist[2], sPicoHist[3], sPicoHist[4], sPicoPior, sPicoPiorQ, sPicoGpuPend);
    memset(sPicoHist, 0, sizeof(sPicoHist));
    sPicoQuadros = sPicoJanela = sPicoAcima = sPicoAcimaJogo = sPicoAcimaCap = sPicoGpuPend = 0;
    sPicoPior = 0.0f;
}

/* logo depois do Present: o período entre duas apresentações de quadro novo */
static void picos_apresentou(void) {
    sPicoPresAnt = sPicoPres;
    sPicoPres = __mftb();
}

/* no fim do frame_end: o lado do desenho do quadro e a linha do de dois atrás */
static void picos_desenho(const GsQuadro *q, double msFim, double msPresent, int captura, double msCopiaVu) {
    static unsigned __int64 covaAnt;
    static unsigned repAnt;
    PicoD *p = &sPD[q->quadro % PICOS_N];
    unsigned __int64 c = sPicoCovaTiques;
    unsigned r = sPicoRepete;
    p->per = sPicoPresAnt != 0 ? picos_ms(sPicoPres - sPicoPresAnt) : 0.0f;
    p->fim = (float)msFim;
    p->copiaVu = (float)msCopiaVu;
    p->present = (float)msPresent;
    p->captura = (unsigned)captura;
    p->cova = picos_ms(c - covaAnt);
    covaAnt = c;
    p->repete = r - repAnt;
    repAnt = r;
    p->q = q->quadro;
    picos_escreve(q->quadro - 2);
}

/* ---- a tela por imagem (F5, etapa 8; BT3_PICOS_TELA=1; 08-gravacao.md, seção 25) ---------------------------------- */
/* O passos conta as imagens por vblanks na tela pela callback de vblank, sem saber de que quadro cada uma é nem se é uma
   repetição (o GsD3d_Repete apresenta de novo a mesma imagem depois de 50 ms sem quadro, e a contagem a vê como imagem
   nova: um engasgo de 4 vblanks vira duas imagens de 2). Com a chave, o desenho liga cada troca ao quadro (o
   QuerySwapStatus logo depois do Present; a DPC guarda o vblank em que a troca entrou) e, na janela do passos, escreve uma
   linha para cada imagem de fato (as repetições somadas à imagem que repetem) que não ficou 2 vblanks, com os momentos do
   quadro da troca seguinte contados até o prazo dela, o vblank 2 depois de a imagem anterior entrar: a entrega do jogo, a
   da gravação, o Present e a GPU acabando (o InsertCallback do picos). No fim da janela, o resumo de todas as trocas. Só o
   desenho (a dona do dispositivo) mexe nisto; os carimbos dos três lados são os do picos (o BT3_PICOS, ou um limiar alto). */
#define TELA_FOLGAS 4096
#define TELA_LINHAS 200
static DWORD sTelaFeito;               /* a última troca vista pelo desenho */
static int sTelaComeco, sTelaJanela;   /* já viu uma troca; a janela do passos aberta na última passada */
static unsigned sTelaUltQ;             /* o quadro da última apresentação (o que o GsD3d_Repete repete) */
static unsigned sTelaAcum;             /* os vblanks da imagem de fato até aqui (as repetições somam) */
static unsigned sTelaHist[4], sTelaTrocas, sTelaRepet, sTelaSemQ, sTelaPuladas, sTelaLinhas, sTelaSemG;
static float sTelaFolgaG[TELA_FOLGAS], sTelaFolgaP[TELA_FOLGAS];
static unsigned sTelaNG, sTelaNP;
static float sTelaAntG = -999.0f, sTelaAntP = -999.0f; /* as folgas da troca anterior */

/* de tb até o prazo, em ms: positivo antes do prazo, negativo depois */
static float tela_ms(unsigned __int64 prazo, unsigned __int64 tb) {
    return (float)((double)(__int64)(prazo - tb) / sPicoTbMs);
}

static int tela_cmp(const void *a, const void *b) {
    float x = *(const float *)a, y = *(const float *)b;
    return x < y ? -1 : x > y ? 1 : 0;
}

/* o mínimo, o p1, o p10 e a mediana (ordena o vetor) */
static void tela_pct(float *v, unsigned n, float *o) {
    if (n == 0) {
        o[0] = o[1] = o[2] = o[3] = -999.0f;
        return;
    }
    qsort(v, n, sizeof(float), tela_cmp);
    o[0] = v[0];
    o[1] = v[n / 100];
    o[2] = v[n / 10];
    o[3] = v[n / 2];
}

static void tela_zera(void) {
    memset(sTelaHist, 0, sizeof(sTelaHist));
    sTelaTrocas = sTelaRepet = sTelaSemQ = sTelaPuladas = sTelaLinhas = sTelaSemG = sTelaNG = sTelaNP = 0;
    sTelaAcum = 0;
}

static void tela_fecha(void) {
    float g[4], p[4];
    tela_pct(sTelaFolgaG, sTelaNG, g);
    tela_pct(sTelaFolgaP, sTelaNP, p);
    Diario_Escrever("picos: tela, janela: %u trocas, %u repetições (GsD3d_Repete), %u sem o quadro, %u puladas; imagens de "
                    "fato por vblanks na tela 1 %u, 2 %u, 3 %u, 4 ou mais %u; folga até o prazo (o segundo vblank depois de "
                    "a imagem anterior entrar), da GPU acabando o quadro: mínimo %.1f, p1 %.1f, p10 %.1f, mediana %.1f ms "
                    "(%u trocas, %u sem a marca); do Present: mínimo %.1f, p1 %.1f, p10 %.1f, mediana %.1f ms (%u); %u linhas",
                    sTelaTrocas, sTelaRepet, sTelaSemQ, sTelaPuladas, sTelaHist[0], sTelaHist[1], sTelaHist[2], sTelaHist[3],
                    g[0], g[1], g[2], g[3], sTelaNG, sTelaSemG, p[0], p[1], p[2], p[3], sTelaNP, sTelaLinhas);
}

/* a troca s entrou na tela (a DPC a guardou): a imagem anterior acabou */
static void tela_troca(DWORD s) {
    const TelaEnt *e = &sTelaEnt[s % TELA_N], *a = &sTelaEnt[(s - 1) % TELA_N];
    const TelaPres *p = &sTelaPres[s % TELA_N], *pa = &sTelaPres[(s - 1) % TELA_N];
    DWORD en, an;
    unsigned __int64 etb, atb, prazo, gtb = 0;
    unsigned k, q = 0, img;
    int temP, temPa, rep;
    const PicoD *d = NULL;
    const PicoG *g = NULL;
    const PicoJ *j = NULL;
    float fG = -999.0f, fP = -999.0f;
    if (e->swap != s) {
        sTelaPuladas++;
        sTelaAcum = 0;
        return;
    }
    en = e->n;
    etb = e->tb;
    an = a->n;
    atb = a->tb;
    if (a->swap != s - 1 || en <= an) {
        sTelaAcum = 0;
        return;
    }
    k = en - an;
    prazo = atb + 2 * ((etb - atb) / k);
    temP = p->swap == s;
    temPa = pa->swap == s - 1;
    rep = temP && p->repete;
    sTelaTrocas++;
    sTelaRepet += rep;
    sTelaSemQ += !temP;
    sTelaAcum += k;
    if (temP && !rep) {
        q = p->q;
        if (sPD[q % PICOS_N].q == q) {
            d = &sPD[q % PICOS_N];
            gtb = sPicoGpu[q % PICOS_N];
        }
        if (sPG[q % PICOS_N].q == q) {
            g = &sPG[q % PICOS_N];
            if (sPJ[g->qJogo % PICOS_N].q == g->qJogo) {
                j = &sPJ[g->qJogo % PICOS_N];
            }
        }
        fP = tela_ms(prazo, p->tb);
        if (sTelaNP < TELA_FOLGAS) {
            sTelaFolgaP[sTelaNP++] = fP;
        }
        if (d != NULL && gtb != 0) {
            fG = tela_ms(prazo, gtb);
            if (sTelaNG < TELA_FOLGAS) {
                sTelaFolgaG[sTelaNG++] = fG;
            }
        } else {
            sTelaSemG++;
        }
    }
    if (rep) {
        return; /* (a mesma imagem segue; a linha sai quando a próxima imagem de fato entrar) */
    }
    img = sTelaAcum;
    sTelaHist[img >= 4 ? 3 : img == 0 ? 0 : img - 1]++;
    sTelaAcum = 0;
    if ((img != 2 || k != 2) && sTelaLinhas < TELA_LINHAS) {
        sTelaLinhas++;
        Diario_Escrever("picos: tela: a imagem do quadro %u%s ficou %u vblanks na tela (%u na última troca); a seguinte, do "
                        "quadro %u (troca %u), entrou no vblank %u; até o prazo (+ antes, - depois): a entrega do jogo %.1f, a "
                        "da gravação %.1f, o Present %.1f, a GPU acabou %.1f ms; o quadro: jogo %.1f (espera da gravação %.1f, "
                        "vblank %.1f), gravação ocupada %.1f (sem trabalho %.1f; texturas %u, %.1f ms), frame_end %.1f; a troca "
                        "anterior: Present %.1f, GPU %.1f ms antes do prazo dela",
                        temPa ? pa->q : 0u, temPa ? (pa->repete ? " (repetição)" : "") : " (sem o quadro)", img, k, q, s, en,
                        j != NULL ? tela_ms(prazo, j->tb) : -999.0f, g != NULL ? tela_ms(prazo, g->tb) : -999.0f, fP, fG,
                        j != NULL ? j->per : -1.0f, j != NULL ? j->espera : -1.0f, j != NULL ? j->vb : -1.0f,
                        g != NULL ? g->ocupada : -1.0f, g != NULL ? g->ocioso : -1.0f, g != NULL ? g->texN : 0u,
                        g != NULL ? g->texMs : -1.0f, d != NULL ? d->fim : -1.0f, sTelaAntP, sTelaAntG);
    }
    sTelaAntP = fP;
    sTelaAntG = fG;
}

/* (o desenho, logo depois de cada Present) o quadro da troca e as trocas que entraram desde a última vez */
static void tela_apresentou(unsigned quadro, int repete) {
    D3DSWAP_STATUS st;
    TelaPres *p;
    DWORD ult;
    int janela;
    sDev->QuerySwapStatus(&st);
    p = &sTelaPres[st.Swap % TELA_N];
    p->swap = st.Swap;
    p->q = quadro;
    p->repete = repete;
    p->tb = __mftb();
    if (!sTelaTem) {
        return;
    }
    ult = sTelaUlt;
    __lwsync();
    janela = Passos_Medindo() != 0;
    if (janela && !sTelaJanela) {
        tela_zera();
    }
    if (!sTelaComeco || ult - sTelaFeito > TELA_N / 2) {
        sTelaComeco = 1;
        sTelaFeito = ult; /* (a primeira vez, ou atrás demais: recomeça daqui) */
        sTelaAcum = 0;
    }
    while (sTelaFeito != ult) {
        sTelaFeito++;
        if (janela) {
            tela_troca(sTelaFeito);
        }
    }
    if (!janela && sTelaJanela) {
        tela_fecha();
    }
    sTelaJanela = janela;
}

/* ---- tempos por passada (F5, etapa 8; BT3_TEMPOS, desligado por padrão) ----------------------------------------- */

/* O tempo de GPU de cada classe de trabalho do fim do quadro, pelo método do autoteste da profundidade (a GPU parada
   antes e depois), mas sem parar a CPU: a cada troca de classe uma marca, InsertCallback(D3DCALLBACK_IDLE), que a GPU
   só executa depois de terminar tudo o que veio antes (esvazia o pipeline) e que chama tempo_cb numa DPC da thread de
   hardware 1 (longe do áudio, 4 e 5, e do jogo, 2); a GPU espera a DPC voltar. A DPC guarda o relógio (mftb). O
   trecho entre duas marcas é o tempo da classe da primeira, mais o custo de uma marca: o quadro começa com duas
   marcas seguidas (o trecho vazio, a classe medição), e o log desconta esse custo de cada trecho. As marcas de um
   quadro são lidas dois quadros depois (dois buffers, com uma cerca depois da última marca). A CPU do fim do quadro é
   dividida nas mesmas classes (mais a cópia da VU1 e o Present) pelo mesmo relógio, a cada troca. Sem efeito na
   imagem: só callbacks e cercas. Ver docs/x360/plano/F5/08.md, "Tempo por passada no log". Desde a etapa 2 do 720p as
   "entradas na EDRAM" são a troca e a limpeza, e a "volta da cor" o desenho do conteúdo do alvo de volta por cima. */
enum {
    T_OUTROS, T_COMUM, T_VU0, T_VU4, T_VU6, T_PROF, T_CONTORNO, T_TAB_IDS, T_TAB_PROF, T_IDS, T_FBA, T_DATE, T_COR_RES,
    T_COR_ENTRA, T_COR_VOLTA, T_TELA, T_FILME, T_FXAA, T_MED,
    T_C_SEM, T_C_VRAM, T_C_ALVO, T_C_PACOTE, T_C_AF, T_C_RAP_SEM, T_C_RAP_TEX, T_C_TRIV, T_GPU_N, /* da GPU (e da CPU); as de baixo, só da CPU */
    T_VU_COPIA = T_GPU_N, T_PRESENT, T_PREPARO, T_PLANO, T_LIMPEZA, T_N
};
static const char *const kTempoNome[T_N] = {"outros", "comum", "vu0", "vu4", "vu6", "profundidade", "contorno",
                                            "tabela pelos ids", "tabela pela profundidade", "cópia dos ids", "FBA",
                                            "DATE", "resolves de cor", "entradas na EDRAM", "volta da cor", "tela",
                                            "filme", "FXAA", "medição",
                                            "comum sem", "comum VRAM", "comum alvo", "comum pacote", "comum afiado",
                                            "comum rapido sem", "comum rapido textura", "comum trivial",
                                            "cópia da VU1", "Present", "preparo", "plano", "limpeza"};
#define T_MARCAS 4096 /* por quadro; um quadro com mais é descartado (contado); 136 KB nos dois buffers */
static volatile unsigned __int64 sMarcaGpu[2 * T_MARCAS]; /* o relógio quando a GPU chegou à marca (tempo_cb) */
static unsigned __int64 sMarcaCpu[2 * T_MARCAS];          /* o relógio quando a CPU terminou de pô-la */
static unsigned char sMarcaCl[2 * T_MARCAS];              /* a classe do trecho que começa na marca */
static struct {
    int ligado, quadro, aberta, gpu, cpu, buf, transbordou;
    unsigned n[2];
    DWORD cerca[2];
    int estado[2];                   /* 0 nada a ler, 1 a ler, 2 a descartar (captura ou transbordo) */
    unsigned __int64 desde, cq[T_N]; /* a CPU: a última troca e o quadro por classe */
    double freq;                     /* tiques do relógio por ms */
    /* no trecho */
    unsigned __int64 gSoma[T_GPU_N], gEsp[T_GPU_N], quadroSoma, cSoma[T_N], esperaTiques;
    unsigned gTrechos[T_GPU_N], lidos, descartados, perdidos, esperas, cQuadros;
    double gPior[T_GPU_N], quadroPior, medPior, cPior[T_N], cFim;
} sTempo;

static void WINAPI tempo_cb(DWORD k) {
    sMarcaGpu[k] = __mftb();
    __lwsync();
}

/* uma marca: o trecho da GPU que começa nela é da classe c (fim: a última do quadro, que sempre cabe) */
static void tempo_marca(int c, int fim) {
    unsigned k = sTempo.n[sTempo.buf], i = sTempo.buf * T_MARCAS + k;
    unsigned __int64 t0 = __mftb(), t1;
    sTempo.cq[sTempo.cpu] += t0 - sTempo.desde;
    if (k >= (unsigned)T_MARCAS - (fim ? 0 : 1)) {
        sTempo.transbordou = 1;
        sTempo.desde = t0;
        return;
    }
    sMarcaGpu[i] = 0;
    sMarcaCl[i] = (unsigned char)c;
    sDev->InsertCallback(D3DCALLBACK_IDLE | D3DCALLBACK_CPU1, tempo_cb, i);
    t1 = __mftb();
    sMarcaCpu[i] = t1;
    sTempo.n[sTempo.buf] = k + 1;
    sTempo.gpu = c;
    sTempo.cq[T_MED] += t1 - t0;
    sTempo.desde = t1;
}

/* o fim do quadro passa para a classe c: na CPU sempre, na GPU (uma marca) só se a classe mudou */
static void tempo_poe(int c) {
    unsigned __int64 t;
    if (!sTempo.quadro || c == sTempo.cpu) {
        return;
    }
    t = __mftb();
    sTempo.cq[sTempo.cpu] += t - sTempo.desde;
    sTempo.desde = t;
    sTempo.cpu = c;
    if (sTempo.aberta && c < T_GPU_N && c != sTempo.gpu) {
        tempo_marca(c, 0);
    }
}

/* as n primeiras marcas do buffer b estão escritas e em ordem */
static int tempo_valida(int b, unsigned n) {
    const volatile unsigned __int64 *g = &sMarcaGpu[b * T_MARCAS];
    unsigned k;
    for (k = 0; k < n; k++) {
        if (g[k] == 0 || (k > 0 && g[k] < g[k - 1])) {
            return 0;
        }
    }
    return 1;
}

/* O quadro marcado no buffer b (dois quadros atrás): os trechos por classe, o custo de uma marca (o trecho vazio) e
   o limite da espera da GPU pela CPU (o trecho começou na GPU antes de a CPU terminar de pô-lo). */
/* Diagnóstico pontual na janela da luta, independente de BT3_TEMPOS. Desligado por padrão.
   O quadro guardado é o emitido, nunca o que lê as marcas dois quadros depois. */
static int sCortesGpu, sComumGpu;
/* Metadados de cada trecho comum (96 KB adicionais). Sem leitura do dispositivo nem escrita na DPC.
   As faixas são índices absolutos de desenho em blocos de 128, não marcas por desenho. */
static int sComumAlvo[2 * T_MARCAS];
static unsigned sComumIni[2 * T_MARCAS], sComumFim[2 * T_MARCAS];
static unsigned sComumDesenho;
enum { C_RESOLVE, C_LIMPA, C_PS, C_ALVO, C_TEX, C_TESOURA, C_UP, C_INDICES, C_API_N };
static unsigned sComumApi[C_API_N];
static unsigned sCortesGpuA, sCortesGpuB, sCortesGpuQ[2];
static void tempo_le(int b) {
    const volatile unsigned __int64 *g = &sMarcaGpu[b * T_MARCAS];
    const unsigned __int64 *cp = &sMarcaCpu[b * T_MARCAS];
    const unsigned char *cl = &sMarcaCl[b * T_MARCAS];
    unsigned __int64 raw[T_GPU_N], esp[T_GPU_N], vazio, total;
    unsigned seg[T_GPU_N], n = sTempo.n[b], k;
    double f = sTempo.freq, v;
    int c, e = sTempo.estado[b];
    sTempo.estado[b] = 0;
    if (e == 0) {
        return;
    }
    if (sDev->IsFencePending(sTempo.cerca[b])) {
        unsigned __int64 t = __mftb();
        sDev->BlockOnFence(sTempo.cerca[b]);
        sTempo.esperas++;
        sTempo.esperaTiques += __mftb() - t;
    }
    __lwsync();
    if (e == 2 || n < 3) {
        sTempo.descartados++;
        if (sCortesGpu) Diario_Escrever("cortes: gpu quadro %u indisponivel: captura, marcas cheias ou menos de tres marcas (%u)", sCortesGpuQ[b], n);
        return;
    }
    if (!tempo_valida(b, n)) {
        sTempo.perdidos++;
        if (sCortesGpu) Diario_Escrever("cortes: gpu quadro %u indisponivel: marcas ausentes ou fora de ordem", sCortesGpuQ[b]);
        return;
    }
    memset(raw, 0, sizeof(raw));
    memset(esp, 0, sizeof(esp));
    memset(seg, 0, sizeof(seg));
    for (k = 0; k + 1 < n; k++) {
        unsigned __int64 s = g[k + 1] - g[k];
        c = cl[k];
        raw[c] += s;
        seg[c]++;
        if (cp[k + 1] > g[k]) {
            unsigned __int64 w = cp[k + 1] - g[k];
            esp[c] += w < s ? w : s;
        }
    }
    vazio = raw[T_MED]; /* (só a marca 0 é da medição) */
    if (sCortesGpu) {
        Diario_Escrever("cortes: gpu quadro %u total %.6f marcas %u custo %.6f ms",
                        sCortesGpuQ[b], (double)(g[n - 1] - g[0]) / f, n, (double)vazio * (n - 1) / f);
        for (c = 0; c < T_GPU_N; c++) {
            Diario_Escrever("cortes: gpu quadro %u classe %s bruto %.6f liquido %.6f espera %.6f marcas %u",
                            sCortesGpuQ[b], kTempoNome[c], (double)raw[c] / f,
                            ((double)raw[c] - (double)seg[c] * vazio) / f, (double)esp[c] / f, seg[c]);
        }
    }
    if (sComumGpu) {
        for (k = 0; k + 1 < n; k++) {
            unsigned i = b * T_MARCAS + k;
            c = cl[k];
            if (c >= T_C_SEM && c <= T_C_TRIV) {
                unsigned __int64 t = g[k + 1] - g[k];
                Diario_Escrever("cortes: comum quadro %u classe %s alvo %d desenhos %u:%u bruto %.6f liquido %.6f espera %.6f marcas 1",
                                sCortesGpuQ[b], kTempoNome[c], sComumAlvo[i], sComumIni[i], sComumFim[i],
                                (double)t / f, ((double)t - vazio) / f,
                                cp[k + 1] > g[k] ? (double)(cp[k + 1] - g[k] < t ? cp[k + 1] - g[k] : t) / f : 0.0);
            }
        }
    }
    total = g[n - 1] - g[0];
    for (c = 0; c < T_GPU_N; c++) {
        sTempo.gSoma[c] += raw[c];
        sTempo.gTrechos[c] += seg[c];
        sTempo.gEsp[c] += esp[c];
        if (c == T_MED) {
            v = (double)vazio * (n - 1) / f;
            if (v > sTempo.medPior) sTempo.medPior = v;
        } else {
            v = ((double)raw[c] - (double)seg[c] * (double)vazio) / f;
            if (v > sTempo.gPior[c]) sTempo.gPior[c] = v;
        }
    }
    sTempo.quadroSoma += total;
    if ((double)total / f > sTempo.quadroPior) sTempo.quadroPior = (double)total / f;
    sTempo.lidos++;
}

/* o começo do fim do quadro: lê o quadro de dois atrás, no buffer que este vai usar */
static void tempo_comeca(void) {
    if (!sTempo.ligado || (!sCortesGpu && Passos_Medindo())) { sTempo.quadro = 0; return; }
    /* Drena também fora da faixa: o último quadro selecionado precisa ser lido. */
    sTempo.buf ^= 1;
    tempo_le(sTempo.buf);
    sTempo.n[sTempo.buf] = 0;
    sTempo.quadro = sCortesGpu ? sQ->quadro >= sCortesGpuA && sQ->quadro <= sCortesGpuB : !Passos_Medindo();
    if (!sTempo.quadro) return;
    sCortesGpuQ[sTempo.buf] = sQ->quadro;
    if (sComumGpu) {
        memset(sComumIni + sTempo.buf * T_MARCAS, 0xFF, sizeof(unsigned) * T_MARCAS);
        memset(sComumApi, 0, sizeof(sComumApi));
    }
    memset(sTempo.cq, 0, sizeof(sTempo.cq));
    sTempo.desde = __mftb();
    sTempo.cpu = T_MED;
    sTempo.aberta = 0;
    sTempo.transbordou = 0;
    tempo_poe(T_OUTROS);
}

/* a GPU do quadro começa: duas marcas seguidas (o trecho vazio: o custo de uma marca neste quadro) */
static void tempo_abre(void) {
    if (!sTempo.quadro) {
        return;
    }
    sTempo.aberta = 1;
    tempo_marca(T_MED, 0);
    tempo_marca(T_OUTROS, 0);
}

/* a GPU do quadro termina (antes do Present): a última marca e a cerca para a leitura */
static void tempo_fecha_gpu(int captura) {
    if (!sTempo.quadro || !sTempo.aberta) {
        return;
    }
    tempo_marca(T_OUTROS, 1);
    sTempo.aberta = 0;
    sTempo.cerca[sTempo.buf] = sDev->InsertFence();
    sTempo.estado[sTempo.buf] = captura || sTempo.transbordou ? 2 : 1;
}

/* o fim do quadro terminou (msFim, pelo QueryPerformanceCounter): a CPU por classe, se o quadro vale */
static void tempo_fecha_cpu(double msFim, int vale) {
    int c;
    if (!sTempo.quadro) {
        return;
    }
    tempo_poe(T_OUTROS);
    sTempo.quadro = 0;
    if (!vale) {
        return;
    }
    for (c = 0; c < T_N; c++) {
        double v = (double)sTempo.cq[c] / sTempo.freq;
        sTempo.cSoma[c] += sTempo.cq[c];
        if (v > sTempo.cPior[c]) sTempo.cPior[c] = v;
    }
    if (sCortesGpu) {
        Diario_Escrever("cortes: cpu quadro %u frame_end %.6f ms", sCortesGpuQ[sTempo.buf], msFim);
        for (c = 0; c < T_N; c++) {
            const char *nome = kTempoNome[c];
            Diario_Escrever("cortes: cpu quadro %u classe %s %.6f ms", sCortesGpuQ[sTempo.buf], nome, (double)sTempo.cq[c] / sTempo.freq);
        }
    }
    if (sComumGpu) {
        Diario_Escrever("cortes: comum quadro %u API Resolves %u Clear %u pixelshader %u alvo %u textura %u tesoura %u UP %u indices %u",
                        sCortesGpuQ[sTempo.buf], sComumApi[C_RESOLVE], sComumApi[C_LIMPA], sComumApi[C_PS], sComumApi[C_ALVO],
                        sComumApi[C_TEX], sComumApi[C_TESOURA], sComumApi[C_UP], sComumApi[C_INDICES]);
    }
    sTempo.cFim += msFim;
    sTempo.cQuadros++;
}

static void ret_une(Ret *r, int x0, int y0, int x1, int y1) {
    if (x1 <= x0 || y1 <= y0) {
        return;
    }
    if (r->x1 <= r->x0) {
        r->x0 = x0; r->y0 = y0; r->x1 = x1; r->y1 = y1;
        return;
    }
    if (x0 < r->x0) r->x0 = x0;
    if (y0 < r->y0) r->y0 = y0;
    if (x1 > r->x1) r->x1 = x1;
    if (y1 > r->y1) r->y1 = y1;
}

/* (degrau 2, etapa 4) os pendentes mudam dos dois lados com a divisão (a gravação pede, o desenho solta): atômicos */
static void pend_soma(int cl, int bytes, int n) {
    InterlockedExchangeAdd((LONG volatile *)&sMem.pend[cl], (LONG)bytes);
    InterlockedExchangeAdd((LONG volatile *)&sMem.nPend[cl], (LONG)n);
}

static void cova_solta(int i) {
    xg_libera(sCova[i]);
    pend_soma(sCovaClasse[i], -(int)sCovaBytes[i], -1);
}

/* a mais antiga da cova, esperando a GPU (nada do quadro fica preso no dispositivo fora do frame_end; mesmo assim os
   estágios são soltos antes, porque uma textura presa fica ocupada para sempre) */
static void cova_espera_primeira(void) {
    const char *antes = (const char *)gGsD3dEtapa;
    gGsD3dEtapa = "esperando a GPU soltar um recurso descartado";
    if (sComumGpu && sTempo.quadro) sComumApi[C_TEX]++;
    sDev->SetTexture(0, NULL);
    if (sComumGpu && sTempo.quadro) sComumApi[C_TEX]++;
    sDev->SetTexture(1, NULL);
    esquece_estado();
    {
        unsigned __int64 t0 = __mftb();
        xg_espera(sCova[0]);
        sPicoCovaTiques += __mftb() - t0;
    }
    cova_solta(0);
    memmove(sCova, sCova + 1, (sCovaN - 1) * sizeof(sCova[0]));
    memmove(sCovaBytes, sCovaBytes + 1, (sCovaN - 1) * sizeof(sCovaBytes[0]));
    memmove(sCovaClasse, sCovaClasse + 1, (sCovaN - 1) * sizeof(sCovaClasse[0]));
    sCovaN--;
    sMem.esperas++;
    gGsD3dEtapa = antes;
}

/* os bytes de um recurso solto saem dos vivos e passam a pendentes (na gravação, no pedido) */
static void cova_conta(int cl, unsigned bytes) {
    sMem.vivos[cl] -= sMem.vivos[cl] >= bytes ? bytes : sMem.vivos[cl];
    sMem.nVivos[cl]--;
    pend_soma(cl, (int)bytes, 1);
    if (sDiv) {
        sPendGrav += bytes;
    }
}

/* o recurso na cova, até a GPU o soltar (no desenho; os bytes já contados como pendentes) */
static void cova_poe(D3DTexture *r, int cl, unsigned bytes) {
    if (r == NULL) {
        return;
    }
    if (r == sMostradoTex) {
        sMostradoTex = NULL; /* (o GsD3d_Repete não a usa mais) */
    }
    if (sCovaN == MAX_COVA) {
        cova_espera_primeira();
    }
    sCova[sCovaN] = r;
    sCovaBytes[sCovaN] = bytes;
    sCovaClasse[sCovaN] = (unsigned char)cl;
    sCovaN++;
}

/* um recurso solto, com os bytes dele, que saem dos vivos e passam a pendentes (sem a divisão: os dois de uma vez) */
static void cova(D3DTexture *r, int cl, unsigned bytes) {
    if (r == NULL) {
        return;
    }
    cova_conta(cl, bytes);
    cova_poe(r, cl, bytes);
}

/* o que a GPU já soltou sai (no fim do quadro, depois de soltar as texturas do dispositivo e do InsertFence, e a cada
   pressão de memória) */
static void cova_varre(void) {
    CadeiaEscopo ca(CA_QUADRO, CA_LIMPEZA);
    int i, n = 0;
    for (i = 0; i < sCovaN; i++) {
        if (xg_ocupado(sCova[i])) {
            sCova[n] = sCova[i];
            sCovaBytes[n] = sCovaBytes[i];
            sCovaClasse[n] = sCovaClasse[i];
            n++;
        } else {
            cova_solta(i);
        }
    }
    sCovaN = n;
}

/* ---- a pressão de memória, pedida pelo frontend (gs_draw.c, GsDraw_X360Abre) ---------------------------------- */

static unsigned pedido_bytes(uint32_t w, uint32_t h, int modo) {
    return modo == MODO_ALVO ? tam_alvo() : tam_tex(w, h);
}

/* Quantos bytes o frontend deve descartar antes de criar o pedido (0: cabe). Textura: o piso de memória livre e o
   teto da classe (vivas + pendentes); alvo: só o piso; depois de o D3D recusar: pelo menos o dobro do pedido. Com
   falta, pede também a folga, para a próxima pressão não vir na textura seguinte. */
extern "C" uint32_t GsD3d_Falta(uint32_t w, uint32_t h, int modo) {
    unsigned pedido = pedido_bytes(w, h, modo), livres, falta = 0, piso = sMem.pisoMb * MB;
    if (!sMem.seguro) {
        return 0;
    }
    if (!sDiv) {
        cova_varre(); /* (com a divisão a cova é do desenho) */
    }
    livres = mem_livres(pedido);
    if (livres < piso + pedido) {
        falta = piso + pedido - livres;
    }
    if (modo != MODO_ALVO) {
        unsigned tex = sMem.vivos[CL_TEX] + sMem.pend[CL_TEX] + pedido, teto = sMem.texTetoMb * MB;
        if (tex > teto && tex - teto > falta) {
            falta = tex - teto;
        }
    }
    if (modo == MODO_FALHOU && falta < 2 * pedido) {
        falta = 2 * pedido;
    }
    return falta == 0 ? 0 : falta + sMem.folga;
}

/* os bytes reais de uma textura do cache */
extern "C" uint32_t GsD3d_TexBytes(GsTex tex) {
    return tex == 0 ? 0 : ((const TexXg *)tex)->bytes;
}

/* (degrau 2, etapa 4) A gravação sem memória, com a divisão: a cova é do desenho. Pede a ele (sPedeLivre, e acorda o
   ocioso; o que está desenhando atende no fim do quadro, GsD3d_Ocioso) e espera o sinal, com limite de 100 ms: o que falta
   pode estar na fila de um retrato que só se entrega depois desta espera (o risco 8 do inventário). Sem pendentes além dos
   pedidos desde a última entrega, ou atendido e com a cova vazia, não há o que esperar. Devolve quantas vezes esperou;
   *livres sai medido. */
static unsigned espera_desenho(unsigned precisa, unsigned *livres) {
    const char *antes = (const char *)gGsD3dEtapaGrav;
    DWORD t0 = GetTickCount();
    unsigned n = 0;
    unsigned __int64 pt0 = __mftb();
    gGsD3dEtapaGrav = "esperando o desenho soltar memória";
    while (*livres < precisa && GetTickCount() - t0 < 100) {
        DWORD r;
        if (sMem.pend[CL_TEX] + sMem.pend[CL_ALVO] + sMem.pend[CL_PROF] <= sPendGrav) {
            break; /* (o que está pendente ainda viaja com o quadro em gravação) */
        }
        ResetEvent(sCovaEv);
        sPedeLivre = precisa;
        GsDraw_DesenhoAcorda();
        r = WaitForSingleObject(sCovaEv, 25);
        n++;
        *livres = mem_mede();
        if (r == WAIT_OBJECT_0 && *(volatile int *)&sCovaN == 0) {
            break;
        }
    }
    sPedeLivre = 0;
    sPicoEspMemTiques += __mftb() - pt0;
    gGsD3dEtapaGrav = antes;
    return n;
}

/* O frontend descartou `n` texturas (`bytes`, a mais recente sem uso há `idade` quadros; `emUso` protegidas). O que a
   GPU já soltou sai da cova; se o piso ainda não deixa, espera a GPU soltar o mais antigo da cova, um por vez (com a
   divisão, pede ao desenho: espera_desenho). 1: o pedido cabe no piso (o teto das texturas é macio: passar dele é melhor
   que a branca). */
extern "C" int GsD3d_Descartou(uint32_t w, uint32_t h, int modo, unsigned n, uint32_t bytes, unsigned idade, unsigned emUso) {
    unsigned pedido = pedido_bytes(w, h, modo), piso = sMem.pisoMb * MB, livres, esperas;
    int cabe;
    sG.pressoes++;
    sMem.pressoesTot++;
    sG.descN += n;
    sMem.descNTot += n;
    sG.descBytes += bytes;
    sMem.descBytesTot += bytes;
    sMem.emUso = emUso;
    if (!sDiv) {
        unsigned antes = sMem.esperas;
        cova_varre();
        livres = mem_mede();
        while (livres < piso + pedido && sCovaN > 0) {
            cova_espera_primeira();
            livres = mem_mede();
        }
        esperas = sMem.esperas - antes;
    } else {
        livres = mem_mede();
        esperas = livres < piso + pedido ? espera_desenho(piso + pedido, &livres) : 0;
        sG.esperas += esperas;
    }
    sMem.esperasTot += esperas;
    cabe = livres >= piso + pedido;
    if (n == 0 && cabe) {
        sG.acimaTeto++; /* (só o teto das texturas, sem nada a descartar: passa dele, sem linha) */
        return 1;
    }
    if (sMem.falasPressao < 300 || sMem.pressoesTot % 50 == 0 || !cabe) {
        sMem.falasPressao++;
        Diario_Escrever("gs_d3d: pressão %u, quadro %u: pedido %u KB (%s %ux%u); descartadas %u texturas (%u KB), a mais "
                        "recente sem uso há %u quadros, %u protegidas; %u esperas pela GPU; agora texturas %u KB + %u KB "
                        "pendentes, alvos e profundidades %u KB, livres %u MB (piso %u): %s",
                        sMem.pressoesTot, gGsFrame, pedido >> 10, modo == MODO_ALVO ? "alvo" : "textura", w, h, n, bytes >> 10,
                        idade, emUso, esperas, sMem.vivos[CL_TEX] >> 10, sMem.pend[CL_TEX] >> 10,
                        (sMem.vivos[CL_ALVO] + sMem.pend[CL_ALVO] + sMem.vivos[CL_PROF] + sMem.pend[CL_PROF]) >> 10, livres >> 20, sMem.pisoMb,
                        cabe ? "cabe" : "NÃO CABE");
    }
    return cabe;
}

/* uma textura que saiu branca, e por quê (as primeiras de cada motivo com o retrato da memória) */
static void branca(int motivo, uint32_t w, uint32_t h) {
    sG.branca[motivo]++;
    sMem.brancaTot[motivo]++;
    if (sMem.falasBranca[motivo] < 20) {
        sMem.falasBranca[motivo]++;
        Diario_Escrever("gs_d3d: BRANCA (%s): %ux%u no quadro %u; livres %u MB (piso %u), texturas %u KB + %u KB "
                        "pendentes (teto %u MB), alvos %u, %d no cache, %u protegidas na última pressão",
                        kBranca[motivo], w, h, gGsFrame, mb_livres(), sMem.pisoMb, sMem.vivos[CL_TEX] >> 10,
                        sMem.pend[CL_TEX] >> 10, sMem.texTetoMb, sMem.nVivos[CL_ALVO], gsTexCount, sMem.emUso);
    }
}
extern "C" void GsD3d_Branca(int motivo, uint32_t w, uint32_t h) {
    branca(motivo > 0 && motivo < BR_N ? motivo : BR_ESPACO, w, h);
}

/* ---- a retomada do 720p (F5, etapa 8; docs/x360/plano/F5/08-720p.md, seção 9) ------------------------------------

   As chaves da investigação da GPU na escala maior, todas desligadas por padrão (sem elas, o .xex faz o de antes). Lidas
   no init (otim_init), antes do autoteste das nativas.
   Diagnóstico (só para medir; a imagem pode mudar):
     BT3_PS_TRIVIAL=bits  o pixel shader trivial (a cor do vértice: ps_gs_triv, ps_gsz_triv) nos desenhos, 1 nos comuns, 2 nos
                          da VU1: o teto do ganho de um shader mais curto, pela GPU por classe
     BT3_TEX_TILED=1      as texturas do jogo de 32 x 32 ou mais tiled (tex_fmt; XGTileTextureLevel no envio, na gravação) no
                          lugar de lineares: a A/B da busca de textura
   Otimizações que não mudam a imagem, cada uma com a sua chave (BT3_OTIM=1 liga todas; a de cada uma em 0 a desliga):
     BT3_OTIM_PS=1        o pixel shader especializado (ps_gs_tex e ps_gs_sem, ps_gsz_tex e ps_gsz_sem; gs_rapido no
                          gs_d3d.hlsl) nos desenhos sem DATE, sem arte 2D, sem teste de alfa e sem alvo como textura
     BT3_OTIM_LIMPA=1     ao entrar na EDRAM, a cor limpa só fora do conteúdo que a volta do alvo vai cobrir (limpa_fora)
     BT3_OTIM_DATE=1      o Resolve da cópia do DATE só na área que os desenhos com DATE seguintes leem (date_area)
     BT3_OTIM_NEVOA=1     a passada de tabela com um shader por fonte (ps_tabela_z, ps_tabela_ids; nat_tabela_passa)
   (F8, docs/x360/plano/F8/09-escala.md) Fora do BT3_OTIM e desligada por padrão (0: o .xex faz o de antes):
     BT3_OTIM_SEMTEX=1    os desenhos sem textura (modo 0) que iam ao ps_gs geral, que lia a branca e jogava a leitura fora:
                          sem DATE e sem teste de alfa, com ou sem arte 2D (o misc.w só mexe no uv), o especializado
                          ps_gs_sem (com o BT3_OTIM_PS); os outros, o ps_gs_semt (o gs_pixel sem a leitura da textura,
                          com o DATE, o teste de alfa e o FBA do mesmo texto). O ps_gsz_* o mesmo na VU1. */
enum { OT_PS = 1, OT_LIMPA = 2, OT_DATE = 4, OT_NEVOA = 8 };
static unsigned sOtim, sPsTrivial, sSemTex;
static D3DPixelShader *sPsTriv[2];    /* [0] ps_gs_triv, [1] ps_gsz_triv */
static D3DPixelShader *sPsRap[2][2];  /* [z][com textura]: ps_gs_sem, ps_gs_tex, ps_gsz_sem, ps_gsz_tex */
static D3DPixelShader *sPsSemT[2];    /* (BT3_OTIM_SEMTEX) [z]: ps_gs_semt, ps_gsz_semt */
static D3DPixelShader *sPsTabFonte[2]; /* [0] ps_tabela_z (a névoa pela profundidade), [1] ps_tabela_ids */
static unsigned env_num(const char *nome, unsigned padrao);
/* (pendência 28, BT3_TOON_UNICO=1; padrão 0) as duas camadas do programa 0 (a textura do modelo e a rampa do toon) de uma
   parte do lutador num desenho só, quando o estado do par prova a equivalência (toon_par; o critério de estado em
   port/x360/include/toon_par.h). Sem a chave nada daqui roda: sToon é 0, o prepara nunca recebe o E_TOON e os caches do
   estágio 5 nunca saem do "nada posto". */
#define E_TOON 6            /* o estado do prepara do desenho único (1 primitivas do GS, 2 a 4 a VU1, 5 a chave da arte afiada) */
#define TOON_PIPE 0x10000   /* o sCurPipe do desenho único: o índice do pipeline de A mais isto (nunca um índice de verdade) */
static int sToon;
static D3DVertexShader *sVsToon;
static D3DPixelShader *sPsToon;
static GsTex sToonTex = (GsTex)-1; /* a textura de B posta no estágio 5 */
static int sToonSamp = -1;         /* o sampler de B posto no estágio 5 */
static float sToonC[8];            /* o c10 e o c11 postos (o modo e o misc de B) */
static int sToonTemC;
/* (no trecho de 60 quadros, do desenho) o que as otimizações fizeram (otim_log) */
static struct {
    unsigned psRap, psSem, psGs, limpaN, limpaRets, dateN, dateVazio, dateFora;
    unsigned semtArte, semtGeral, semtDate, semtAtst; /* (BT3_OTIM_SEMTEX) ver ps_escolhe e otim_log */
    double limpaPx, datePx, datePxAntes;
} sOt;
#ifdef BT3_GS_LOTES
/* ---- BT3_GS_LOTES, primeira parte (F5, decisão 32; 08-gravacao.md, seção 38) ----------------------------------------
   Para o desenho mandar à GPU os desenhos fechados enquanto a gravação ainda grava, as duas consultas que leem a lista
   inteira mudam de lugar (o envio ainda espera a entrega nesta parte; a imagem tem de sair igual antes de qualquer ganho):
     o plano da EDRAM (ed_plano) usa as contas do quadro anterior (quantas entradas, quem pede a vaga grande, até onde
     desenha), guardadas no fim do frame_end dele (lotes_guarda_plano); um desenho que não cabe na pequena prevista (z,
     nativa, filme, tesoura além da vaga, conteúdo que a volta não cabe) passa o alvo para a B: o sujo da pequena vai para
     a textura e a entrada pela B o traz de volta, o caminho de sempre dos alvos da B (lotes_vaga);
     o DATE (date_area) só procura até LOTES_DATE_CURTO desenhos à frente; com o próximo marcador mais longe, copia a área
     inteira que o Resolve copiaria sem o BT3_OTIM_DATE (cada pixel que um leitor lê sai igual; o dateFora da build normal
     diz se algum leitor lê fora dela).
   BT3_LOTES=0 desliga na build com a chave (o controle da mesma build). A build normal não tem nada disto. */
#define LOTES_DATE_CURTO 64
static int sLotes, sLotesEnvio;
static struct {
    int valido, alvos;
    int ent[MAX_TARGETS];
    unsigned char grande[MAX_TARGETS];
    Ret ext[MAX_TARGETS];
} sLtPlano;
static struct {
    unsigned previstos, integrais, rebaixados, rebaixadosNativa, dateLongos, dateCurtos;
} sLt;
#endif

static void otim_init(void) {
    /* ligadas por padrão desde a rodada do console de 23/10 (08-720p.md): a mesma imagem e 1,3 a 2,6 ms a menos de GPU */
    unsigned todas = env_num("BT3_OTIM", 1) != 0;
    sOtim = (env_num("BT3_OTIM_PS", todas) != 0 ? OT_PS : 0) | (env_num("BT3_OTIM_LIMPA", todas) != 0 ? OT_LIMPA : 0) |
            (env_num("BT3_OTIM_DATE", todas) != 0 ? OT_DATE : 0) | (env_num("BT3_OTIM_NEVOA", todas) != 0 ? OT_NEVOA : 0);
    if ((sOtim & OT_PS) && (FAILED(sDev->CreatePixelShader((const DWORD *)kGsSemPs, &sPsRap[0][0])) ||
                            FAILED(sDev->CreatePixelShader((const DWORD *)kGsTexPs, &sPsRap[0][1])) ||
                            FAILED(sDev->CreatePixelShader((const DWORD *)kGsZSemPs, &sPsRap[1][0])) ||
                            FAILED(sDev->CreatePixelShader((const DWORD *)kGsZTexPs, &sPsRap[1][1])))) {
        Diario_Escrever("gs_d3d: ERRO: os shaders especializados não foram criados; BT3_OTIM_PS desligada");
        sOtim &= ~OT_PS;
    }
    if ((sOtim & OT_NEVOA) && (FAILED(sDev->CreatePixelShader((const DWORD *)kTabelaZPs, &sPsTabFonte[0])) ||
                               FAILED(sDev->CreatePixelShader((const DWORD *)kTabelaIdsPs, &sPsTabFonte[1])))) {
        Diario_Escrever("gs_d3d: ERRO: os shaders da tabela por fonte não foram criados; BT3_OTIM_NEVOA desligada");
        sOtim &= ~OT_NEVOA;
    }
    if (sOtim != 0) {
        Diario_Escrever("gs_d3d: retomada do 720p, otimizações (BT3_OTIM=%u): shader especializado %s (BT3_OTIM_PS), limpeza "
                        "só fora da volta %s (BT3_OTIM_LIMPA), DATE só na área dos desenhos %s (BT3_OTIM_DATE), tabela com "
                        "um shader por fonte %s (BT3_OTIM_NEVOA; o autoteste das nativas passa por eles)", todas,
                        (sOtim & OT_PS) ? "sim" : "não", (sOtim & OT_LIMPA) ? "sim" : "não", (sOtim & OT_DATE) ? "sim" : "não",
                        (sOtim & OT_NEVOA) ? "sim" : "não");
    }
    /* (F8) fora do BT3_OTIM; ligada por padrão desde 30/10 (uns 2,6 ms na luta da 1,4, capturas iguais: 09-escala.md) */
    sSemTex = env_num("BT3_OTIM_SEMTEX", 1) != 0;
    if (sSemTex && (FAILED(sDev->CreatePixelShader((const DWORD *)kGsSemTPs, &sPsSemT[0])) ||
                    FAILED(sDev->CreatePixelShader((const DWORD *)kGsZSemTPs, &sPsSemT[1])))) {
        Diario_Escrever("gs_d3d: ERRO: os shaders sem textura não foram criados; BT3_OTIM_SEMTEX desligada");
        sSemTex = 0;
    }
    if (sSemTex) {
        Diario_Escrever("gs_d3d: F8, desenhos sem textura sem a leitura da branca (BT3_OTIM_SEMTEX=1): sem DATE e sem teste de "
                        "alfa pelo especializado %s, os outros pelo ps_gs_semt", (sOtim & OT_PS) ? "sim" : "não (sem o "
                        "BT3_OTIM_PS: todos pelo ps_gs_semt)");
    }
#ifdef BT3_GS_LOTES
    sLotes = env_num("BT3_LOTES", 1) != 0;
    sLotesEnvio = sLotes && env_num("BT3_LOTES_ENVIO", 1) != 0;
    Diario_Escrever("gs_d3d: lotes (BT3_GS_LOTES), primeira parte %s: o plano da EDRAM do quadro anterior e o DATE só até %d "
                    "desenhos à frente; envio durante a gravacao, uma vaga CPU", sLotes ? "ligada" : "desligada (BT3_LOTES=0)",
                    LOTES_DATE_CURTO);
    Diario_Escrever("lotes: envio %s (BT3_LOTES_ENVIO), exige VU1 direto, EDRAM residente e imagem anterior no FXAA",
                    sLotesEnvio ? "ligado" : "desligado");
#endif
    sPsTrivial = env_num("BT3_PS_TRIVIAL", 0) & 3;
    sTexTiled = env_num("BT3_TEX_TILED", 0) != 0;
    sMipmap = env_num("BT3_MIPMAP", 1) != 0; /* (decisão 42) ligado por padrão: o cintilado do cenário em movimento */
    sMipRef = env_num("BT3_MIPMAP_REF", 0) & 0xFF; /* (desligada: com o limite errado a folhagem sumia mais) */
    sMipAlfa = (float)env_num("BT3_MIPMAP_ALFA", 0) / 100.0f; /* (decisão 42, item 6) 0: no cenário do Duelo o 50 rareava as árvores */
    sMipLutador = env_num("BT3_MIPMAP_LUTADOR", 1); /* (decisão 42, item 6) */
    sMipLutador = sMipLutador < 0 ? 0 : sMipLutador > 2 ? 2 : sMipLutador;
    Diario_Escrever("gs_d3d: mipmap nos lutadores (BT3_MIPMAP_LUTADOR=%d): %s", sMipLutador,
                    sMipLutador == 0 ? "nenhum (materiais, rampa e fade só com o nível 0)" :
                    sMipLutador == 1 ? "só nos materiais (a rampa do sombreado e o fade só com o nível 0)" :
                    "em tudo, como antes (materiais, rampa e fade)");
    if (sMipAlfa > 1.0f) sMipAlfa = 1.0f;
    Diario_Escrever("gs_d3d: mipmap: o alfa da folhagem com os gradientes a %.0f%% dos da cor (BT3_MIPMAP_ALFA; 0 o nível 0, 50 um "
                    "nível mais nítido que a cor, 100 o nível da cor)", (double)(sMipAlfa * 100.0f));
    {
        /* (BT3_MIPMAP_VIES, em décimos de nível) negativo empurra a troca de nível para mais longe */
        const char *v = getenv("BT3_MIPMAP_VIES");
        sMipVies = v != NULL ? (float)atoi(v) / 10.0f : 0.0f;
    }
    Diario_Escrever("gs_d3d: mipmap: cobertura do recorte conservada com o limite 0x%02X (BT3_MIPMAP_REF, 0 desliga), viés %.1f "
                    "nível (BT3_MIPMAP_VIES, em décimos)", sMipRef, (double)sMipVies);
    Diario_Escrever("gs_d3d: mipmap gerado nas texturas do jogo de 64 x 64 ou mais (até 32 x 32), filtro linear entre níveis %s (BT3_MIPMAP)",
                    sMipmap ? "ligado" : "desligado");
    if (sPsTrivial != 0 && (FAILED(sDev->CreatePixelShader((const DWORD *)kGsTrivPs, &sPsTriv[0])) ||
                            FAILED(sDev->CreatePixelShader((const DWORD *)kGsZTrivPs, &sPsTriv[1])))) {
        Diario_Escrever("gs_d3d: ERRO: os shaders triviais não foram criados; BT3_PS_TRIVIAL desligada");
        sPsTrivial = 0;
    }
    if (sPsTrivial != 0 || sTexTiled) {
        Diario_Escrever("gs_d3d: retomada do 720p, diagnóstico: BT3_PS_TRIVIAL=%u (o shader trivial nos desenhos %s%s%s; a imagem "
                        "fica errada), BT3_TEX_TILED=%d (texturas de 32 x 32 ou mais %s)", sPsTrivial,
                        (sPsTrivial & 1) ? "comuns" : "", sPsTrivial == 3 ? " e " : "", (sPsTrivial & 2) ? "da VU1" : "",
                        sTexTiled, sTexTiled ? "tiled" : "lineares");
    }
}

/* (F5, etapa 8, 720p; docs/x360/plano/F5/08-720p.md, seção 10) BT3_AFIADO, desligada por padrão (0: o .xex faz o de antes):
     bit 1  a arte 2D (os sprites e os triângulos com coordenadas inteiras de texel que o gs_draw.c marca no misc.w: texto,
            HUD, menus) com textura da memória do GS, no buffer do quadro, lida por pixel de saída com o bilinear afiado
            (ps_gs_af; afiado_le no gs_d3d.hlsl), no lugar da leitura por pixel do GS; o sampler desses desenhos fica no
            ponto e a mistura é do shader (o filtro do jogo vai no c8). Só nas escalas maiores que 1: na 1 a arte já sai
            como antes, nada muda;
     bit 2  a cópia para a tela (tela_copia) com o bilinear afiado (ps_copia_af) no lugar do bilinear comum, em qualquer
            escala. As capturas do BT3_SHOT são do alvo, antes da cópia: este bit não as muda.
   Lida no init, depois da escala (area_init). */
enum { AF_ARTE = 1, AF_TELA = 2 };
static unsigned sAfiado, sAfDes; /* sAfDes: os desenhos pelo ps_gs_af no trecho (afiado_log) */
/* (720p, BT3_FXAA; fxaa_init, mais abaixo) a chave lida no init: 0 o de antes, e a classe FXAA fica fora do log dos tempos */
static unsigned sFxaa;
static D3DPixelShader *sPsGsAf, *sPsCopiaAf;
/* (bit 1) os vértices da arte 2D afiada levam a caixa da peça: o Vtx e mais o menor e o maior uv dos vértices da
   primitiva (TEXCOORD1 do vs_gs_af), montados por chamadas_af num vetor daqui */
typedef struct VtxAf {
    Vtx v;
    float caixa[4]; /* u mínimo, v mínimo, u máximo, v máximo */
} VtxAf;
#define AF_UP 3072 /* (múltiplo de 2 e de 3: as primitivas inteiras) */
static VtxAf sVtxAf[AF_UP];
static D3DVertexShader *sVsGsAf;
static D3DVertexDeclaration *sDeclGsAf;
static float sCurAfJogo = -1.0f; /* o c8 posto (só o ps_gs_af o lê) */

static const D3DVERTEXELEMENT9 kElemGsAf[] = { /* o elemGs do d3d_init e a caixa */
    {0, 0, D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0},
    {0, 12, D3DDECLTYPE_UBYTE4N, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_COLOR, 0},
    {0, 16, D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0},
    {0, 28, D3DDECLTYPE_FLOAT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 1},
    D3DDECL_END()};

static void afiado_init(void) {
    /* o bit 1 (a arte 2D) ligado por padrão desde a rodada do console de 23/10 (08-720p.md, seção 10): na escala 1 não
       muda nada (as capturas iguais) e na 1,33 o mantenedor aprovou; o bit 2 (a cópia para a tela) ele recusou */
    sAfiado = env_num("BT3_AFIADO", 1) & 3;
    if (sAfiado == 0) {
        return;
    }
    if ((sAfiado & AF_ARTE) && sEscN == sEscD) {
        Diario_Escrever("gs_d3d: BT3_AFIADO: na escala 1 a arte 2D fica como antes (o bit 1 só vale nas escalas maiores)");
        sAfiado &= ~AF_ARTE;
    }
    if ((sAfiado & AF_ARTE) && (FAILED(sDev->CreatePixelShader((const DWORD *)kGsAfPs, &sPsGsAf)) ||
                                FAILED(sDev->CreateVertexShader((const DWORD *)kGsAfVs, &sVsGsAf)) ||
                                FAILED(sDev->CreateVertexDeclaration(kElemGsAf, &sDeclGsAf)))) {
        Diario_Escrever("gs_d3d: ERRO: o ps_gs_af, o vs_gs_af ou a declaração deles não foi criado; a arte 2D fica como antes");
        sAfiado &= ~AF_ARTE;
    }
    if ((sAfiado & AF_TELA) && FAILED(sDev->CreatePixelShader((const DWORD *)kCopiaAfPs, &sPsCopiaAf))) {
        Diario_Escrever("gs_d3d: ERRO: o ps_copia_af não foi criado; a cópia para a tela fica como antes");
        sAfiado &= ~AF_TELA;
    }
    Diario_Escrever("gs_d3d: BT3_AFIADO=%u: a arte 2D por pixel de saída com o bilinear afiado %s, a cópia para a tela com o "
                    "bilinear afiado %s", sAfiado, (sAfiado & AF_ARTE) ? "sim" : "não", (sAfiado & AF_TELA) ? "sim" : "não");
}

/* (BT3_AFIADO, bit 1) um desenho de primitivas de arte 2D com textura da memória do GS no buffer do quadro (o que se vê:
   a mesma condição do estreitamento do 16:9 no gs_draw.c). Os buffers de trabalho dos efeitos e da sombra, também cheios
   de retângulos 2D, ficam como antes. */
static int afiado_usa(const GsDraw *d, int estado) {
    return (sAfiado & AF_ARTE) && estado == 1 && d->misc[3] != 0.0f && d->mode[0] == 1 && d->target >= 0 &&
           d->target < sQ->targetCount && sQ->targets[d->target].fbp == (uint32_t)sQ->fbp;
}

/* (Pendência 27, 13/11/2026; o gs_d3d.hlsl, reduzida_le) A arte 2D reduzida da vista do Tag Team com a tela dividida: o
   HUD de cada vista é o do jogo levado a 0,5 pelo gs_draw.c (tagHudViewport), que sob PORT_X360 põe a escala da vista no
   orig[2] desses desenhos (o orig[2] só serve ao pacote de texturas, modo 3, que o 360 não tem; a arte do jogo é o modo 1
   e fica com 0 em todo desenho sem redução: a lista de desenhos sem redução é a de antes, byte a byte). O bilinear do jogo
   no pixel da borda da peça lia a linha da folha de fora dela (a linha embaixo da barra de vida e do retrato, com o afiado
   ligado ou não). Esses desenhos vão pelo ps_gs_red (sem o afiado: o canto do pixel do GS) ou pelo ps_gs_red_af (com o
   bit 1 do afiado: o centro do pixel de saída), com a caixa da peça nos vértices (chamadas_af, o vs_gs_af e a declaração
   dele), o sampler no ponto e o filtro do jogo no c8, como o ps_gs_af. BT3_VISTA_PECA=0 volta ao de antes (para
   comparar). Os desenhos sem a marca não passam por aqui. */
static unsigned sRedPeca, sRedDes; /* sRedDes: os desenhos pelo ps_gs_red no trecho (afiado_log) */
static D3DPixelShader *sPsGsRed[2];

static void reduzida_init(void) {
    sRedPeca = env_num("BT3_VISTA_PECA", 1) != 0;
    if (!sRedPeca) {
        Diario_Escrever("gs_d3d: BT3_VISTA_PECA=0: a arte 2D reduzida da vista do Tag Team lida como antes (sem a caixa da peça)");
        return;
    }
    if (FAILED(sDev->CreatePixelShader((const DWORD *)kGsRedPs, &sPsGsRed[0])) ||
        FAILED(sDev->CreatePixelShader((const DWORD *)kGsRedAfPs, &sPsGsRed[1])) ||
        (sVsGsAf == NULL && FAILED(sDev->CreateVertexShader((const DWORD *)kGsAfVs, &sVsGsAf))) ||
        (sDeclGsAf == NULL && FAILED(sDev->CreateVertexDeclaration(kElemGsAf, &sDeclGsAf)))) {
        Diario_Escrever("gs_d3d: ERRO: o ps_gs_red, o ps_gs_red_af, o vs_gs_af ou a declaração deles não foi criado; a arte 2D "
                        "reduzida da vista fica como antes");
        sRedPeca = 0;
        return;
    }
    Diario_Escrever("gs_d3d: a arte 2D reduzida da vista do Tag Team presa à peça (BT3_VISTA_PECA=1), pelo %s",
                    (sAfiado & AF_ARTE) ? "ps_gs_red_af (o centro do pixel de saída)" : "ps_gs_red (o canto do pixel do GS)");
}

/* um desenho de arte 2D do jogo (modo 1, o misc.w da arte 2D) reduzido na vista e marcado pelo gs_draw.c, no buffer do quadro */
static int reduzida_usa(const GsDraw *d, int estado) {
    return sRedPeca && estado == 1 && !d->vu && d->orig[2] != 0.0f && d->orig[3] == 0.0f && d->misc[3] > 0.0f &&
           d->mode[0] == 1 && d->target >= 0 && d->target < sQ->targetCount && sQ->targets[d->target].fbp == (uint32_t)sQ->fbp;
}

static void afiado_log(unsigned t) {
    if (sAfiado & AF_ARTE) {
        Diario_Escrever("gs_d3d:   afiado, por quadro: %.1f desenhos de arte 2D pelo ps_gs_af", (double)sAfDes / t);
    }
    if (sRedPeca && sRedDes != 0) {
        Diario_Escrever("gs_d3d:   vista, por quadro: %.1f desenhos de arte 2D reduzida pelo ps_gs_red", (double)sRedDes / t);
    }
    sAfDes = 0;
    sRedDes = 0;
}

/* O pixel shader de um desenho de primitivas (estado 1) ou da VU1 (2 a 4): o ps_gs, ou o ps_gsz com o recorte pelo w; com as
   chaves, uma variante */
static D3DPixelShader *ps_escolhe(const GsDraw *d, int estado) {
    int z = estado >= 2 && sCorte;
    if (estado == E_TOON) {
        return sPsToon; /* (BT3_TOON_UNICO: o toon_par só funde quando os dois iriam pelo ps_gsz_tex) */
    }
    if (sPsTrivial & (estado >= 2 ? 2u : 1u)) {
        return sPsTriv[z];
    }
    if (!d->vu && d->mode[0] == 2 && d->orig[0] != 0.0f && sEscF > 1.0f) {
        return sPsGsBloco;
    }
    if (reduzida_usa(d, estado)) { /* (pendência 27; antes do afiado, que também pegaria o desenho) */
        sRedDes++;
        return sPsGsRed[(sAfiado & AF_ARTE) ? 1 : 0];
    }
    if (afiado_usa(d, estado)) {
        sAfDes++;
        return sPsGsAf;
    }
    /* (F8, BT3_OTIM_SEMTEX) sem textura (modo 0): o resultado da leitura da textura não entra na cor nem no alfa, e o misc.w
       só mexe no uv dela. Sem DATE e sem teste de alfa, o especializado (que só faz a cor, a função do alfa do vértice e o
       FBA); senão o ps_gs_semt, o gs_pixel sem a leitura */
    if (sSemTex && d->mode[0] == 0) {
        if ((sOtim & OT_PS) && d->misc[1] == 0.0f && d->mode[3] == 0) {
            sOt.psRap++;
            sOt.psSem++;
            sOt.semtArte += d->misc[3] != 0.0f;
            return sPsRap[z][0];
        }
        sOt.semtGeral++;
        sOt.semtDate += d->misc[1] != 0.0f;
        sOt.semtAtst += d->mode[3] != 0;
        return sPsSemT[z];
    }
    /* (BT3_OTIM_PS) sem DATE (misc.y), sem arte 2D (misc.w), sem teste de alfa (modo.w) e sem alvo como textura (modo.x 2:
       o rect e o c6); o FBA (misc.z) e a função da textura (modo.y, modo.z) o especializado ainda lê das constantes */
    if ((sOtim & OT_PS) && d->misc[1] == 0.0f && d->misc[3] == 0.0f && d->mode[3] == 0 && d->mode[0] != 2) {
        sOt.psRap++;
        sOt.psSem += d->mode[0] == 0;
        return sPsRap[z][d->mode[0] != 0];
    }
    sOt.psGs++;
    return z ? sPsGsZ : sPsGs;
}

/* (BT3_OTIM_LIMPA) A limpeza da EDRAM ao entrar o alvo `a` (entra_na_edram), com o alvo posto: limpa recebe os bits do Clear
   (a cor e, se for o caso, a profundidade). Quando o conteúdo do alvo volta por cima (o alvo já desenhado e com textura), a
   cópia escreve cada pixel do conteúdo sem mistura nem teste: limpar a cor ali é trabalho jogado fora. A profundidade, se
   pedida, limpa inteira; a cor, só nos até quatro retângulos em volta do conteúdo (nenhum quando ele cobre o alvo). O
   resultado na EDRAM é o mesmo. 0: o alvo não tem volta (quem chamou limpa tudo, como antes). W x H: a superfície posta (o
   alvo inteiro; com BT3_EDRAM_RESIDENTE, a vaga dele). */
static int limpa_fora(const Alvo *a, int volta, DWORD limpa, int W, int H) {
    D3DRECT r[4];
    const Ret *c = &a->conteudo;
    DWORD n = 0;
    if (!volta || c->x1 <= c->x0 || c->y1 <= c->y0 || a->tex == NULL) {
        return 0;
    }
    if (limpa & ~(DWORD)D3DCLEAR_TARGET) {
        if (sComumGpu && sTempo.quadro) sComumApi[C_LIMPA]++;
        sDev->Clear(0, NULL, limpa & ~(DWORD)D3DCLEAR_TARGET, 0x00000000, 0.0f, 0);
    }
    if (c->y0 > 0) {
        r[n].x1 = 0; r[n].y1 = 0; r[n].x2 = W; r[n].y2 = c->y0; n++;
    }
    if (c->y1 < H) {
        r[n].x1 = 0; r[n].y1 = c->y1; r[n].x2 = W; r[n].y2 = H; n++;
    }
    if (c->x0 > 0) {
        r[n].x1 = 0; r[n].y1 = c->y0; r[n].x2 = c->x0; r[n].y2 = c->y1; n++;
    }
    if (c->x1 < W) {
        r[n].x1 = c->x1; r[n].y1 = c->y0; r[n].x2 = W; r[n].y2 = c->y1; n++;
    }
    if (n > 0) {
        if (sComumGpu && sTempo.quadro) sComumApi[C_LIMPA]++;
        sDev->Clear(n, r, D3DCLEAR_TARGET, 0x00000000, 0.0f, 0);
    }
    sOt.limpaN++;
    sOt.limpaRets += n;
    sOt.limpaPx += (double)(c->x1 - c->x0) * (c->y1 - c->y0);
    return 1;
}

/* (BT3_OTIM_DATE) O marcador de DATE n (native 5) com o alvo na EDRAM: r chega com o que o Resolve copiaria para o sDate (o
   desenhado e o conteúdo; a imagem inteira na luta) e sai com a parte que algum desenho com DATE até o próximo marcador lê.
   Um desenho com DATE lê o sDate no próprio pixel (gs_pixel, f * alvo.xy), então só dentro da tesoura dele e, nas
   primitivas do GS, do retângulo dos vértices (com um pixel de folga, para pontos e linhas); os da VU1, pela tesoura. Os dois
   em múltiplos de 8 e a interseção: cada pixel que um desenho lê e o Resolve inteiro copiaria é copiado igual. 0: nada a
   copiar. Os desenhos que leem fora do r de antes são contados (dateFora): ali o sDate guarda o que um Resolve anterior
   deixou, com ou sem a chave, e só ali a imagem pode mudar. */
static int date_area(uint32_t n, Ret *r) {
    Ret u = {0, 0, 0, 0}, ra = *r, ua;
    float s = sEscF;
    uint32_t k, v;
#ifdef BT3_GS_LOTES
    if (sLotes) { /* (o próximo marcador longe: a área inteira, como sem o BT3_OTIM_DATE) */
        for (k = n + 1; k < sQ->drawCount && k - n <= LOTES_DATE_CURTO && sQ->draws[k].native != 5; k++) {
        }
        if (k - n > LOTES_DATE_CURTO) {
            sLt.dateLongos++;
            return 1;
        }
        sLt.dateCurtos++;
    }
#endif
    esc_alinha8(&ra.x0, &ra.y0, &ra.x1, &ra.y1, sAlvoW, sAlvoH);
    sOt.dateN++;
    sOt.datePxAntes += (double)(ra.x1 - ra.x0) * (ra.y1 - ra.y0);
    for (k = n + 1; k < sQ->drawCount; k++) {
        const GsDraw *e = &sQ->draws[k];
        int x0 = e->scissor[0], y0 = e->scissor[1], x1 = e->scissor[0] + e->scissor[2], y1 = e->scissor[1] + e->scissor[3];
        if (e->native == 5) {
            break;
        }
        if (e->native != 0 || e->count == 0 || e->misc[1] == 0.0f || (e->vu && sVuIni[k] == ~0u)) {
            continue;
        }
        esc_prende(&x0, &y0, &x1, &y1, sAreaW, sAreaH);
        if (x1 <= x0 || y1 <= y0) {
            continue;
        }
        x0 = esc_px(x0, sEscN, sEscD);
        y0 = esc_px(y0, sEscN, sEscD);
        x1 = esc_px(x1, sEscN, sEscD);
        y1 = esc_px(y1, sEscN, sEscD);
        if (!e->vu) {
            float mx = 4096.0f, my = 4096.0f, Mx = -4096.0f, My = -4096.0f;
            for (v = 0; v < e->count; v++) {
                const Vtx *p = &sQ->verts[e->first + v];
                mx = p->x < mx ? p->x : mx;
                Mx = p->x > Mx ? p->x : Mx;
                my = p->y < my ? p->y : my;
                My = p->y > My ? p->y : My;
            }
            mx = mx < -4096.0f ? -4096.0f : mx; /* (pixels do GS; o retângulo é preso na tesoura logo abaixo) */
            my = my < -4096.0f ? -4096.0f : my;
            Mx = Mx > 4096.0f ? 4096.0f : Mx;
            My = My > 4096.0f ? 4096.0f : My;
            if ((int)floorf(mx * s) - 1 > x0) x0 = (int)floorf(mx * s) - 1;
            if ((int)floorf(my * s) - 1 > y0) y0 = (int)floorf(my * s) - 1;
            if ((int)ceilf(Mx * s) + 1 < x1) x1 = (int)ceilf(Mx * s) + 1;
            if ((int)ceilf(My * s) + 1 < y1) y1 = (int)ceilf(My * s) + 1;
        }
        ret_une(&u, x0, y0, x1, y1);
    }
    if (u.x1 <= u.x0) {
        sOt.dateVazio++; /* (nenhum desenho com DATE até o próximo marcador) */
        return 0;
    }
    ua = u;
    esc_alinha8(&ua.x0, &ua.y0, &ua.x1, &ua.y1, sAlvoW, sAlvoH);
    sOt.dateFora += u.x0 < ra.x0 || u.y0 < ra.y0 || u.x1 > ra.x1 || u.y1 > ra.y1;
    r->x0 = ra.x0 > ua.x0 ? ra.x0 : ua.x0;
    r->y0 = ra.y0 > ua.y0 ? ra.y0 : ua.y0;
    r->x1 = ra.x1 < ua.x1 ? ra.x1 : ua.x1;
    r->y1 = ra.y1 < ua.y1 ? ra.y1 : ua.y1;
    if (r->x1 <= r->x0 || r->y1 <= r->y0) {
        return 0;
    }
    sOt.datePx += (double)(r->x1 - r->x0) * (r->y1 - r->y0);
    return 1;
}

/* (no log do trecho) o que as otimizações fizeram, por quadro */
static void otim_log(unsigned t) {
    if (sOtim != 0) {
        Diario_Escrever("gs_d3d:   retomada do 720p, por quadro: desenhos pelo shader especializado %.1f (%.1f sem textura), pelo "
                        "geral %.1f; entradas com a cor limpa só fora da volta %.1f (%.1f retângulos, %.0f mil pixels poupados); "
                        "DATE: %.1f marcadores na EDRAM, copiados %.0f mil pixels de %.0f mil, %u sem desenho com DATE depois, "
                        "%u com desenho lendo fora do que o alvo tinha (no trecho)",
                        (double)sOt.psRap / t, (double)sOt.psSem / t, (double)sOt.psGs / t, (double)sOt.limpaN / t,
                        (double)sOt.limpaRets / t, sOt.limpaPx / t / 1000.0, (double)sOt.dateN / t, sOt.datePx / t / 1000.0,
                        sOt.datePxAntes / t / 1000.0, sOt.dateVazio, sOt.dateFora);
    }
    if (sSemTex) {
        Diario_Escrever("gs_d3d:   F8, sem textura, por quadro: %.1f pelo ps_gs_semt (%.1f com DATE, %.1f com teste de alfa), %.1f "
                        "com arte 2D pelo especializado", (double)sOt.semtGeral / t, (double)sOt.semtDate / t,
                        (double)sOt.semtAtst / t, (double)sOt.semtArte / t);
    }
    memset(&sOt, 0, sizeof(sOt));
}

/* ---- texturas -------------------------------------------------------------------------------------------- */

/* As texturas decodificadas: D3DFMT_LIN_A8B8G8R8, que recebe o u32 nativo R | G<<8 | B<<16 | A<<24 do gs_draw.c
   sem troca (medido na etapa 6). Só RGBA8: o 360 não tem pacote de texturas.
   O espaço já foi aberto pelo frontend (GsDraw_X360Abre); aqui só o piso é conferido de novo (as paletas vêm sem
   passar por lá, 1 KB cada). */
static GsTex tex_create(uint32_t w, uint32_t h, int format, int levels) {
    TexXg *t;
    unsigned bytes = tam_tex(w, h);
    int mip;
    if (format != GS_TEXFMT_RGBA8) {
        sG.semTextura++;
        branca(BR_FORMATO, w, h);
        return 0;
    }
    /* (BT3_MIPMAP_LUTADOR) levels 0: só o nível 0 (GsD3d_TexNiveis); 1: os níveis pelo tamanho */
    mip = sMipmap && levels != 0 && mip_niveis(w, h) > 1;
    if (mip) {
        bytes = bytes + bytes / 3 + 4096; /* (a cadeia até 32 x 32: um terço a mais) */
    }
    if (mem_livres(bytes) < sMem.pisoMb * MB + bytes) {
        sG.semTextura++;
        return 0; /* (quem chamou conta o motivo) */
    }
    t = mip ? xg_cria_mip(w, h, mip_niveis(w, h)) : xg_cria(w, h, tex_fmt(w, h));
    if (t == NULL) {
        sG.semTextura++;
        return 0;
    }
    mem_cria(CL_TEX, t->bytes);
    sG.texNovas++;
    return (GsTex)t;
}

static int tex_upload(GsTex handle, int level, uint32_t w, uint32_t h, int format, const void *px, uint32_t bytes) {
    TexXg *t = (TexXg *)handle;
    uint32_t y;
    (void)format;
    (void)bytes;
    /* (a textura acabou de ser criada: a GPU nunca a viu, o envio é direto no endereço, sem LockRect) */
    if (t == NULL || level != 0) {
        free((void *)px);
        return 0;
    }
    /* Triagem da etapa 6 (docs/x360/plano/F5/06.md): uma textura com todos os texels de RGB zero é contada e as 32
       primeiras vão para o log, com o tamanho (256 x 1 é paleta) e o quadro. Só diagnóstico: o cenário saía com texturas
       pretas e nada diz se o jogo as mandou assim ou se a decodificação (paleta, formato) falhou. Para na primeira cor
       não preta, então quase não custa. */
    {
        static unsigned sPretas;
        const uint32_t *p32 = (const uint32_t *)px;
        uint32_t n = w * h, i = 0;
        while (i < n && (p32[i] & 0x00FFFFFFu) == 0) {
            i++;
        }
        if (n > 1 && i == n) {
            sPretas++;
            if (sPretas <= 32) {
                Diario_Escrever("gs_d3d: textura preta (RGB zero em todos os texels) %ux%u no quadro %u, a %u.a", (unsigned)w,
                                (unsigned)h, gGsFrame, sPretas);
            }
        }
    }
    if (t->niveis > 1) {
        /* (BT3_MIPMAP) o nível 0 tiled e os outros pela média de 2 x 2, cada um no seu lugar depois do nível 0 */
        DWORD fmt = XGGetGpuFormat(D3DFMT_A8B8G8R8);
        UINT lw = w, lh = h, nivel;
        uint32_t *a = NULL, *b = (uint32_t *)malloc((size_t)((w + 1) / 2) * ((h + 1) / 2) * 4 * 2);
        const uint32_t *fonte = (const uint32_t *)px;
        float cob0 = 1.0f;
        unsigned __int64 tm0 = __mftb();
        XGTileTextureLevel(w, h, 0, fmt, XGTILE_NONPACKED, t->dados, NULL, px, w * 4, NULL);
        if (sMipRef != 0) {
            cob0 = (float)mip_cobertura(fonte, w * h, sMipRef, 1.0f) / (float)(w * h);
        }
        if (b != NULL) {
            a = b + ((w + 1) / 2) * ((h + 1) / 2);
            for (nivel = 1; nivel < t->niveis; nivel++) {
                UINT nw = lw > 1 ? lw / 2 : 1, nh = lh > 1 ? lh / 2 : 1;
                uint32_t *destino = fonte == b ? a : b;
                mip_reduz_vmx(fonte, lw, lh, destino, nw, nh);
                if (cob0 > 0.01f && cob0 < 0.99f) {
                    /* (BT3_MIPMAP_REF) textura recortada: o nível conserva a cobertura do nível 0 */
                    mip_conserva_alfa(destino, nw * nh, cob0, sMipRef);
                }
                XGTileTextureLevel(w, h, nivel, fmt, XGTILE_NONPACKED,
                                   (BYTE *)t->dados + t->base + XGGetMipLevelOffset(&t->cab, 0, nivel), NULL, destino, nw * 4, NULL);
                fonte = destino;
                lw = nw;
                lh = nh;
            }
            free(b);
            {
                unsigned __int64 d = __mftb() - tm0;
                sMipTiques += d;
                if (d > sMipPiorTiques) sMipPiorTiques = d;
                sMipTex++;
            }
        } else {
            /* sem memória para as médias: cada nível recebe um recorte do nível 0 (errado, mas texels de verdade, não lixo) */
            for (nivel = 1; nivel < t->niveis; nivel++) {
                RECT r;
                lw = lw > 1 ? lw / 2 : 1;
                lh = lh > 1 ? lh / 2 : 1;
                r.left = 0; r.top = 0; r.right = (LONG)lw; r.bottom = (LONG)lh;
                XGTileTextureLevel(w, h, nivel, fmt, XGTILE_NONPACKED,
                                   (BYTE *)t->dados + t->base + XGGetMipLevelOffset(&t->cab, 0, nivel), NULL, px, w * 4, &r);
            }
        }
    } else if (tex_fmt(w, h) != D3DFMT_LIN_A8B8G8R8) {
        /* (BT3_TEX_TILED) os mesmos texels, na ordem dos tiles: o formato tiled é o mesmo A8B8G8R8, sem troca de bytes */
        XGTileTextureLevel(w, h, 0, XGGetGpuFormat(D3DFMT_A8B8G8R8), 0, t->dados, NULL, px, w * 4, NULL);
    } else {
        for (y = 0; y < h; y++) {
            memcpy((BYTE *)t->dados + y * t->pitch, (const uint32_t *)px + y * w, w * 4);
        }
    }
    free((void *)px);
    return 1;
}

static void tex_destroy(GsTex tex) {
    TexXg *t = (TexXg *)tex;
    if (t == NULL) {
        return;
    }
    cova(&t->cab, CL_TEX, t->bytes);
}

/* só as paletas (clut_texture) perguntam: o texture_get do 360 abre espaço por GsDraw_X360Abre */
static int tex_slots_left(void) { return mem_livres(4096) >= sMem.pisoMb * MB + 4096 ? 1 << 20 : 0; }
static GsTex white_tex(void) { return (GsTex)sBranco; }

/* textura tiled (destino de Resolve), zerada: o conteúdo de um alvo novo é o da limpeza */
static D3DTexture *textura_alvo(void) {
    TexXg *t = NULL;
    if (mem_livres(tam_alvo()) < sMem.pisoMb * MB + tam_alvo() || (t = xg_cria(sAlvoW, sAlvoH, D3DFMT_A8R8G8B8)) == NULL) {
        return NULL;
    }
    mem_cria(CL_ALVO, tam_alvo());
    memset(t->dados, 0, t->bytes); /* (nova: a GPU nunca a viu) */
    return &t->cab;
}

/* ---- alvos --------------------------------------------------------------------------------------------------- */

/* A textura de um alvo, abrindo espaço no cache de texturas se o piso não deixa; se o D3D recusa, descarta mais e
   tenta de novo. Sem textura, o alvo ainda desenha na EDRAM, mas perde o conteúdo ao sair e quem o lê recebe a
   branca: o log diz, e o fim do quadro tenta de novo. */
static D3DTexture *alvo_com_espaco(void) {
    D3DTexture *t;
    const char *antes = (const char *)gGsD3dEtapaGrav;
    gGsD3dEtapaGrav = "criando a textura de um alvo";
    GsDraw_X360Abre(sAlvoW, sAlvoH, MODO_ALVO);
    t = textura_alvo();
    if (t == NULL && GsDraw_X360Abre(sAlvoW, sAlvoH, MODO_FALHOU)) {
        t = textura_alvo();
    }
    gGsD3dEtapaGrav = antes;
    return t;
}

static int sAlvoSemTex[MAX_TARGETS]; /* 1: a vaga está sem textura (o fim do quadro tenta de novo) */

static void prof_solta(int i);
/* (na gravação) a textura nova da vaga; o desenho esquece o conteúdo da vaga, o da cor e o da profundidade (que, se houver,
   fica para o novo dono), no começo do quadro desta gravação (sincroniza_alvos). O sResidente e o sZDono não precisam: entre
   dois quadros eles são sempre -1 (o frame_end acaba com sai_da_edram e prof_entrega). */
static void target_ensure(int i) {
    sAlvos[i].tex = alvo_com_espaco();
    sAlvos[i].ver++;
    sAlvoSemTex[i] = sAlvos[i].tex == NULL;
    if (sAlvos[i].tex == NULL) {
        Diario_Escrever("gs_d3d: ERRO: o alvo %d (de %d) ficou sem textura no quadro %u: livres %u MB (piso %u), texturas "
                        "%u KB + %u KB pendentes; o fim do quadro tenta de novo", i, gsTargetCount, gGsFrame, mb_livres(),
                        sMem.pisoMb, sMem.vivos[CL_TEX] >> 10, sMem.pend[CL_TEX] >> 10);
    }
}

/* no fim do quadro (com a divisão, na entrega; sempre na gravação): as vagas que ficaram sem textura tentam de novo (o
   conteúdo delas já se perdeu; volta a valer a partir do próximo desenho). limpa: a marca da entrega, desligada junto */
static void alvos_sem_textura(unsigned char *limpa) {
    int i;
    sMem.semAlvo = 0;
    for (i = 0; i < gsTargetCount; i++) {
        if (sAlvos[i].tex != NULL || !sAlvoSemTex[i]) {
            continue;
        }
        sAlvos[i].tex = alvo_com_espaco();
        if (sAlvos[i].tex != NULL) {
            sAlvos[i].ver++;
            sAlvoSemTex[i] = 0;
            gsTargets[i].cleared = 0;
            if (limpa != NULL) {
                limpa[i] = 0;
            }
            Diario_Escrever("gs_d3d: o alvo %d ganhou a textura no quadro %u", i, gGsFrame);
        } else {
            sMem.semAlvo++;
        }
    }
}

/* (sem a divisão) a vaga reaproveitada: as texturas dela para a cova (o sResidente é -1 e o sDateFonte se refaz no começo
   do quadro) */
static void target_drop(int i) {
    if (sAlvos[i].tex != NULL) {
        cova(sAlvos[i].tex, CL_ALVO, tam_alvo());
    }
    sAlvos[i].tex = NULL;
    sAlvos[i].ver++;
    sAlvoSemTex[i] = 0;
    prof_solta(i);
}

/* (degrau 2, etapa 4, com a divisão) O pedido de soltar, na gravação (no lugar do texDestroy e do targetDrop): os bytes passam
   a pendentes já, e o recurso vai para a cova no desenho (solta) depois de ele desenhar o quadro do pedido. A vaga de alvo
   reaproveitada fica sem as texturas (o targetEnsure seguinte cria as novas); a cor viaja na fila do gs_draw.c (o tex que
   ele guardou é o target_color desta vaga) e a profundidade na sProfFila (prof_solta). */
static void solta_pede(GsTex tex, int alvo) {
    if (alvo < 0) {
        if (tex != 0) {
            cova_conta(CL_TEX, ((const TexXg *)tex)->bytes);
        }
        return;
    }
    if (sAlvos[alvo].tex != NULL) {
        cova_conta(CL_ALVO, tam_alvo());
    }
    sAlvos[alvo].tex = NULL;
    sAlvos[alvo].ver++;
    sAlvoSemTex[alvo] = 0;
    prof_solta(alvo);
}

/* no desenho, depois de desenhar o quadro do pedido: para a cova, que solta quando a GPU largar */
static void solta(GsTex tex, int alvo) {
    if (tex != 0) {
        cova_poe((D3DTexture *)tex, alvo < 0 ? CL_TEX : CL_ALVO, alvo < 0 ? ((const TexXg *)tex)->bytes : tam_alvo());
    }
}

static GsTex target_color(int i) {
    if (sAlvos[i].tex == NULL) {
        branca(BR_ALVO, sAlvoW, sAlvoH);
    }
    return (GsTex)sAlvos[i].tex;
}
static GsTex target_none(int i) { (void)i; return 0; }

static void scale_changed(void) {
    gsScale = 1; /* a EDRAM só comporta SCALE = 1 sem tiling predicado */
}

/* ---- pipelines (a chave do gs_draw.c, como no gs_gl.c) ------------------------------------------------------- */

static int pipe_get(uint32_t key) {
    int i;
    Pipe *p;
    for (i = 0; i < sPipeCount; i++) {
        if (sPipes[i].key == key) {
            return i;
        }
    }
    if (sPipeCount == 1024) {
        return 0;
    }
    p = &sPipes[sPipeCount];
    p->key = key;
    p->bkey = key & 0x1FF;
    p->ztst = (int)((key >> 10) & 3);
    p->zwrite = (int)((key >> 12) & 1);
    p->topo = (int)((key >> 13) & 3);
    p->vu = (int)((key >> 20) & 3);
    p->fx = (int)((key >> 22) & 1);
    p->wmask = (key >> 16) & 15;
    return sPipeCount++;
}

/* o estado do dispositivo que já foi posto, para não repetir (sCurPipe, sCurSamp, sEstadoGs, sCurTex e sCurDate estão
   antes da memória) */
static float sCurC[16];
static int sTemC, sTemScissor, sScissor[4];
static float sCurBlendc = -1.0f;
static float sCurTexW = 1.0f, sCurTexH = 1.0f;
static float sCurEsc[2]; /* o c6 do gs_pixel posto (0: nenhum ainda) */
static unsigned sLutaVista, sPassoAPasso;

/* (pendência 28) os campos do sampler que cada estágio já tem no D3D: sampler_campo, aplica_sampler */
enum { SA_MIN, SA_MAG, SA_MIP, SA_VIES, SA_U, SA_V, SA_BORDA, SA_CAMPOS };
static DWORD sSampVal[4][SA_CAMPOS];
static int sSampTem[4];

static void esquece_estado(void) {
    memset(sSampTem, 0, sizeof(sSampTem)); /* (os campos do sampler: sampler_campo) */
    sCurPipe = -1;
    sCurSamp = -1;
    sCurTex = (GsTex)-1;
    sCurDate = NULL;
    sTemC = 0;
    sTemScissor = 0;
    sCurBlendc = -1.0f;
    sEstadoGs = 0;
    sCurUni = -1;
    sToonTex = (GsTex)-1; /* (BT3_TOON_UNICO: o estágio 5 e o c10/c11) */
    sToonSamp = -1;
    sToonTemC = 0;
}

/* ((A - B) * C >> 7) + D: k 0 nada, 1 um, 2 C, 3 -C, 4 1 - C, 5 1 + C (o 1 + C sai como um, como no gs_gl.c) */
static void aplica_blend(uint32_t bkey) {
    int k[2] = {(int)((bkey >> 1) & 7), (int)((bkey >> 4) & 7)}, C = (int)((bkey >> 7) & 3), i;
    DWORD fc = C == 0 ? D3DBLEND_SRCALPHA : C == 1 ? D3DBLEND_DESTALPHA : D3DBLEND_BLENDFACTOR;
    DWORD fi = C == 0 ? D3DBLEND_INVSRCALPHA : C == 1 ? D3DBLEND_INVDESTALPHA : D3DBLEND_INVBLENDFACTOR;
    DWORD f[2];
    if (!(bkey & 1)) {
        sDev->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
        return;
    }
    for (i = 0; i < 2; i++) {
        f[i] = k[i] == 0 ? D3DBLEND_ZERO : k[i] == 1 || k[i] == 5 ? D3DBLEND_ONE : k[i] == 4 ? fi : fc;
    }
    sDev->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
    sDev->SetRenderState(D3DRS_SRCBLEND, f[0]);
    sDev->SetRenderState(D3DRS_DESTBLEND, f[1]);
    sDev->SetRenderState(D3DRS_BLENDOP, k[0] == 3 ? D3DBLENDOP_REVSUBTRACT : k[1] == 3 ? D3DBLENDOP_SUBTRACT : D3DBLENDOP_ADD);
    /* o GS não mistura o alfa: o gravado é o da fonte */
    sDev->SetRenderState(D3DRS_SEPARATEALPHABLENDENABLE, TRUE);
    sDev->SetRenderState(D3DRS_SRCBLENDALPHA, D3DBLEND_ONE);
    sDev->SetRenderState(D3DRS_DESTBLENDALPHA, D3DBLEND_ZERO);
    sDev->SetRenderState(D3DRS_BLENDOPALPHA, D3DBLENDOP_ADD);
}

static void aplica_pipe(int pipe) {
    CadeiaEscopo ca(-1, CA_PIPE);
    Pipe *p = &sPipes[pipe];
    if (pipe == sCurPipe) {
        return;
    }
    sCurPipe = pipe;
    aplica_blend(p->bkey);
    CADEIA_CHAMADA(CA_ESTADO, sDev->SetRenderState(D3DRS_COLORWRITEENABLE, ((p->wmask & GS_CC_R) ? D3DCOLORWRITEENABLE_RED : 0) |
                                                     ((p->wmask & GS_CC_G) ? D3DCOLORWRITEENABLE_GREEN : 0) |
                                                     ((p->wmask & GS_CC_B) ? D3DCOLORWRITEENABLE_BLUE : 0) |
                                                     ((p->wmask & GS_CC_A) ? D3DCOLORWRITEENABLE_ALPHA : 0)));
    /* (a chave de uma passada de tabela, bit 22, tem o teste NEVER: ela não usa a profundidade) */
    CADEIA_CHAMADA(CA_ESTADO, sDev->SetRenderState(D3DRS_ZENABLE, p->fx ? FALSE : TRUE));
    CADEIA_CHAMADA(CA_ESTADO, sDev->SetRenderState(D3DRS_ZWRITEENABLE, p->zwrite && !p->fx ? TRUE : FALSE));
    CADEIA_CHAMADA(CA_ESTADO, sDev->SetRenderState(D3DRS_ZFUNC, p->ztst == 0 ? D3DCMP_NEVER : p->ztst == 1 ? D3DCMP_ALWAYS :
                                      p->ztst == 2 ? D3DCMP_GREATEREQUAL : D3DCMP_GREATER));
}

/* (BT3_TOON_UNICO) o pipeline do desenho único: o de A (a máscara e a profundidade, que o toon_par exige iguais às do par)
   sem mistura, pois o ps_gsz_toon já devolve o que A e B deixariam. Só o desenho único o põe; ele não está na tabela de
   pipelines (que é da gravação), e o sCurPipe dele nunca é um índice de verdade. */
static void aplica_pipe_toon(int pipe) {
    CadeiaEscopo ca(-1, CA_PIPE);
    Pipe *p = &sPipes[pipe];
    if (TOON_PIPE + pipe == sCurPipe) {
        return;
    }
    sCurPipe = TOON_PIPE + pipe;
    aplica_blend(0);
    CADEIA_CHAMADA(CA_ESTADO, sDev->SetRenderState(D3DRS_COLORWRITEENABLE, ((p->wmask & GS_CC_R) ? D3DCOLORWRITEENABLE_RED : 0) |
                                                     ((p->wmask & GS_CC_G) ? D3DCOLORWRITEENABLE_GREEN : 0) |
                                                     ((p->wmask & GS_CC_B) ? D3DCOLORWRITEENABLE_BLUE : 0) |
                                                     ((p->wmask & GS_CC_A) ? D3DCOLORWRITEENABLE_ALPHA : 0)));
    CADEIA_CHAMADA(CA_ESTADO, sDev->SetRenderState(D3DRS_ZENABLE, TRUE));
    CADEIA_CHAMADA(CA_ESTADO, sDev->SetRenderState(D3DRS_ZWRITEENABLE, p->zwrite ? TRUE : FALSE));
    CADEIA_CHAMADA(CA_ESTADO, sDev->SetRenderState(D3DRS_ZFUNC, p->ztst == 0 ? D3DCMP_NEVER : p->ztst == 1 ? D3DCMP_ALWAYS :
                                      p->ztst == 2 ? D3DCMP_GREATEREQUAL : D3DCMP_GREATER));
}

/* (pendência 28, 12/11/2026) os valores que cada estágio já tem no D3D, campo por campo: o sampler muda em ~95% dos
   desenhos dos lutadores, mas quase sempre num campo só, e os cinco eram regravados (~10 mil chamadas por quadro). Só o
   aplica_sampler escreve nos samplers (o gs_d3d.cpp inteiro e o resto do port/x360/src); o esquece_estado zera tudo. */

static void sampler_campo(DWORD estagio, int campo, D3DSAMPLERSTATETYPE tipo, DWORD v) {
    if (estagio < 4 && (sSampTem[estagio] & (1 << campo)) && sSampVal[estagio][campo] == v) {
        return;
    }
    CADEIA_CHAMADA(CA_ESTADO, sDev->SetSamplerState(estagio, tipo, v));
    if (estagio < 4) {
        sSampVal[estagio][campo] = v;
        sSampTem[estagio] |= 1 << campo;
    }
}

/* bit 0 linear, bit 1 U preso na borda, bit 2 V (bit 3, os níveis menores de um pacote, não existe aqui) */
static void aplica_sampler(DWORD estagio, int s) {
    CadeiaEscopo ca(-1, CA_SAMPLER);
    sampler_campo(estagio, SA_MIN, D3DSAMP_MINFILTER, (s & 1) ? D3DTEXF_LINEAR : D3DTEXF_POINT);
    sampler_campo(estagio, SA_MAG, D3DSAMP_MAGFILTER, (s & 1) ? D3DTEXF_LINEAR : D3DTEXF_POINT);
    /* (BT3_MIPMAP) entre os níveis, linear; nas texturas de um nível só (as pequenas, os alvos) não muda nada */
    sampler_campo(estagio, SA_MIP, D3DSAMP_MIPFILTER, sMipmap ? D3DTEXF_LINEAR : D3DTEXF_NONE);
    if (sMipmap && sMipVies != 0.0f) {
        DWORD d;
        memcpy(&d, &sMipVies, 4);
        sampler_campo(estagio, SA_VIES, D3DSAMP_MIPMAPLODBIAS, d);
    }
    sampler_campo(estagio, SA_U, D3DSAMP_ADDRESSU, (s & 0x100) ? D3DTADDRESS_BORDER : (s & 2) ? D3DTADDRESS_CLAMP : D3DTADDRESS_WRAP);
    sampler_campo(estagio, SA_V, D3DSAMP_ADDRESSV, (s & 0x100) ? D3DTADDRESS_BORDER : (s & 4) ? D3DTADDRESS_CLAMP : D3DTADDRESS_WRAP);
    if (s & 0x100) {
        /* (720p, etapa 2) um alvo como textura além da área: preto transparente, o que a parte limpa do alvo de 1024 dava */
        sampler_campo(estagio, SA_BORDA, D3DSAMP_BORDERCOLOR, 0);
    }
}

/* Um retângulo do alvo atual (W x H) com a textura t pelo pixel shader ps (vs_copia); os estados de mistura,
   profundidade e escrita são do chamador. */
static void quad(D3DTexture *t, D3DPixelShader *ps, int W, int H, float x0, float y0, float x1, float y1, float u0,
                 float v0, float u1, float v1, int linear) {
    struct { float x, y, u, v; } q[4];
    float cx0 = x0 / W * 2.0f - 1.0f, cx1 = x1 / W * 2.0f - 1.0f, cy0 = 1.0f - y0 / H * 2.0f, cy1 = 1.0f - y1 / H * 2.0f;
    q[0].x = cx0; q[0].y = cy0; q[0].u = u0; q[0].v = v0;
    q[1].x = cx1; q[1].y = cy0; q[1].u = u1; q[1].v = v0;
    q[2].x = cx0; q[2].y = cy1; q[2].u = u0; q[2].v = v1;
    q[3].x = cx1; q[3].y = cy1; q[3].u = u1; q[3].v = v1;
    sDev->SetVertexDeclaration(sDeclCopia);
    sDev->SetVertexShader(sVsCopia);
    if (sComumGpu && sTempo.quadro) sComumApi[C_PS]++;
    sDev->SetPixelShader(ps);
    if (sComumGpu && sTempo.quadro) sComumApi[C_TEX]++;
    sDev->SetTexture(0, t);
    aplica_sampler(0, (linear ? 1 : 0) | 2 | 4);
    sDev->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
    sDev->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
    if (sComumGpu && sTempo.quadro) sComumApi[C_UP]++;
    sDev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, q, sizeof(q[0]));
    esquece_estado();
}

/* Uma textura copiada para um retângulo do alvo atual (W x H): sem mistura, sem profundidade, sem tesoura. */
static void copia(D3DTexture *t, int W, int H, float x0, float y0, float x1, float y1, float u0, float v0, float u1,
                  float v1, int linear) {
    sDev->SetRenderState(D3DRS_ZENABLE, FALSE);
    sDev->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
    sDev->SetRenderState(D3DRS_COLORWRITEENABLE, D3DCOLORWRITEENABLE_ALL);
    quad(t, sPsCopia, W, H, x0, y0, x1, y1, u0, v0, u1, v1, linear);
}

/* o retângulo em múltiplos de 8 (exigência do Resolve), dentro do alvo */
static void alinha8(Ret *r) { esc_alinha8(&r->x0, &r->y0, &r->x1, &r->y1, sAlvoW, sAlvoH); }

/* (profundidade) x em múltiplos de 80, a largura de um tile da EDRAM com 32 bits por pixel: o restauro como cor lê o
   pixel x + 40 ou x - 40 do mesmo tile, que assim fica sempre dentro do que foi resolvido */
static void alinha80(Ret *r) { esc_alinha80(&r->x0, &r->y0, &r->x1, &r->y1, sAlvoW, sAlvoH); }

/* ---- (F5, etapa 8, 720p; docs/x360/plano/F5/08-720p.md, seção 12) BT3_FXAA, desligada por padrão ----------------------
   Com BT3_FXAA=1, o FXAA de console (ps_fxaa) na imagem mostrada, na resolução interna, no quadro inteiro (a interface também:
   a máscara é o passo seguinte): no fim do quadro, depois da captura e antes da cópia para a tela, a parte usada da textura do
   quadro (512 x 448 do GS, mais a coluna e a linha que o bilinear da cópia alcança, em múltiplos de 8) é desenhada pelo
   ps_fxaa na base 0 da EDRAM (o sEdramCor; nesse ponto tudo já saiu dela, como para a cópia, que escreve o back buffer ali) e
   resolvida numa textura própria (sFxaaTex, a mesma conta das texturas de alvo), que a cópia e o GsD3d_Repete mostram. O alvo
   do jogo fica intacto: os efeitos que o leem no quadro seguinte e as capturas do BT3_SHOT veem o de antes. O tempo de GPU na
   classe FXAA. Sem a chave nada muda: nenhum objeto criado, a classe fora do log. */
static D3DPixelShader *sPsFxaa;
static D3DTexture *sFxaaTex;
static unsigned sFxaaN;  /* as passadas no trecho (fxaa_log) */
static Ret sFxaaRet;     /* a parte usada, em pixels de saída (fxaa_init) */

static void fxaa_init(void) {
    sFxaa = env_num("BT3_FXAA", 0) & 1; /* (de 23/10 a 30/10 ligado por padrão; desde 30/10 o MSAA 2x no lugar dele: o mantenedor
                                           preferiu só o MSAA, 10-msaa.md seção 8) */
    if (sFxaa == 0) {
        return;
    }
    sFxaaRet.x0 = sFxaaRet.y0 = 0;
    /* o que a tela_copia lê: o uv até 512 / sAreaW da textura de sAlvoW, e o texel seguinte que o bilinear mistura */
    sFxaaRet.x1 = (512 * sAlvoW + sAreaW - 1) / sAreaW + 1;
    sFxaaRet.y1 = (448 * sAlvoH + sAreaH - 1) / sAreaH + 1;
    alinha8(&sFxaaRet);
    if (FAILED(sDev->CreatePixelShader((const DWORD *)kFxaaPs, &sPsFxaa)) || (sFxaaTex = textura_alvo()) == NULL) {
        Diario_Escrever("gs_d3d: ERRO: BT3_FXAA: o ps_fxaa ou a textura (%u KB) não foi criado (%u MB livres); fica sem o FXAA",
                        tam_alvo() >> 10, mb_livres());
        sFxaa = 0;
        return;
    }
    Diario_Escrever("gs_d3d: BT3_FXAA=1: o FXAA de console na imagem mostrada, no quadro inteiro (sem a máscara da interface), "
                    "%dx%d pixels de saída do alvo de %dx%d, numa textura própria de %u KB (contada com os alvos); as capturas "
                    "seguem sendo do alvo, antes do FXAA", sFxaaRet.x1, sFxaaRet.y1, sAlvoW, sAlvoH, tam_alvo() >> 10);
}

/* a passada: devolve a textura que a cópia mostra (a do FXAA; t sem a chave ou sem imagem) */
static D3DTexture *fxaa_passa(D3DTexture *t) {
    CadeiaEscopo ca(CA_QUADRO, CA_FXAA);
    D3DVIEWPORT9 vp = {0, 0, (DWORD)sAlvoW, (DWORD)sAlvoH, 0.0f, 1.0f};
    float c9[4] = {(float)sAlvoW, (float)sAlvoH, 1.0f / sAlvoW, 1.0f / sAlvoH};
    float W = (float)sAlvoW, H = (float)sAlvoH;
    D3DRECT fonte;
    D3DPOINT destino;
    if (!sFxaa || t == NULL) {
        return t;
    }
    tempo_poe(T_FXAA);
    if (sComumGpu && sTempo.quadro) sComumApi[C_ALVO]++;
    sDev->SetRenderTarget(0, sEdramCor);
    sDev->SetDepthStencilSurface(NULL);
    sDev->SetViewport(&vp);
    sDev->SetRenderState(D3DRS_ZENABLE, FALSE);
    sDev->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
    sDev->SetRenderState(D3DRS_COLORWRITEENABLE, D3DCOLORWRITEENABLE_ALL);
    sDev->SetPixelShaderConstantF(9, c9, 1); /* (o copiaTam do ps_fxaa: zw um texel em uv) */
    quad(t, sPsFxaa, sAlvoW, sAlvoH, 0.0f, 0.0f, (float)sFxaaRet.x1, (float)sFxaaRet.y1, 0.0f, 0.0f, sFxaaRet.x1 / W,
         sFxaaRet.y1 / H, 1);
    if (sComumGpu && sTempo.quadro) sComumApi[C_TEX]++;
    sDev->SetTexture(0, NULL); /* (a textura do FXAA, destino do Resolve, pode estar no estágio desde a cópia anterior) */
    sCurTex = (GsTex)-1;
    fonte.x1 = sFxaaRet.x0; fonte.y1 = sFxaaRet.y0; fonte.x2 = sFxaaRet.x1; fonte.y2 = sFxaaRet.y1;
    destino.x = 0; destino.y = 0;
    if (sComumGpu && sTempo.quadro) sComumApi[C_RESOLVE]++;
    sDev->Resolve(D3DRESOLVE_RENDERTARGET0, &fonte, sFxaaTex, &destino, 0, 0, NULL, 0.0f, 0, NULL);
    sFxaaN++;
    return sFxaaTex;
}

static void fxaa_log(unsigned t) {
    if (sFxaa) {
        Diario_Escrever("gs_d3d:   FXAA, por quadro: %.2f passadas de %dx%d pixels", (double)sFxaaN / t, sFxaaRet.x1,
                        sFxaaRet.y1);
    }
    sFxaaN = 0;
}

/* ---- profundidade por alvo (F5, etapa 7) --------------------------------------------------------------------- */

/* A profundidade de r (alinhado) da textura z volta para a EDRAM, que já tem o alvo posto (sEdramCor e sEdramProf).
   Modo 1: escrita como cor na superfície que tem a mesma base da profundidade (o exemplo FastDepthRestore do XDK).
   Modo 2: pelo oDepth, com a cor desligada. */
static void prof_poe(Prof *z, const Ret *r, int modo) {
    D3DVIEWPORT9 vp = {0, 0, sAlvoW, sAlvoH, 0.0f, 1.0f}, vpz = {0, 0, sAlvoWZ, sAlvoH, 0.0f, 1.0f};
    float x0 = (float)r->x0, y0 = (float)r->y0, x1 = (float)r->x1, y1 = (float)r->y1, W = (float)sAlvoW, H = (float)sAlvoH;
    if (modo == 1) {
        float zc[4] = {W, 1.0f / W, 0.0f, 0.0f}; /* (a largura da textura, para o ps_zcor) */
        if (r->x1 == sAlvoW) {
            x1 = (float)sAlvoWZ; /* (o último tile inteiro: ver sAlvoWZ) */
        }
        sDev->SetPixelShaderConstantF(7, zc, 1);
        sDev->SetDepthStencilSurface(NULL);
        if (sComumGpu && sTempo.quadro) sComumApi[C_ALVO]++;
        sDev->SetRenderTarget(0, sProfCorPosta); /* (sEdramProfCor; com BT3_MSAA, a de 2 amostras no alvo com MSAA) */
        sDev->SetViewport(&vpz);
        sDev->SetRenderState(D3DRS_ZENABLE, FALSE);
        sDev->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
        sDev->SetRenderState(D3DRS_COLORWRITEENABLE, D3DCOLORWRITEENABLE_ALL);
        quad(z->cor, sPsZCor, sAlvoWZ, sAlvoH, x0, y0, x1, y1, x0 / W, y0 / H, x1 / W, y1 / H, 0);
        if (sComumGpu && sTempo.quadro) sComumApi[C_ALVO]++;
        sDev->SetRenderTarget(0, sCorPosta); /* (sEdramCor; com BT3_EDRAM_RESIDENTE, a vaga A ou B, do mesmo tamanho) */
        sDev->SetDepthStencilSurface(sProfPosta); /* (sEdramProf; com BT3_MSAA, a de 2 amostras no alvo com MSAA) */
        sDev->SetViewport(&vp);
    } else {
        sDev->SetRenderState(D3DRS_ZENABLE, TRUE);
        sDev->SetRenderState(D3DRS_ZFUNC, D3DCMP_ALWAYS);
        sDev->SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
        sDev->SetRenderState(D3DRS_COLORWRITEENABLE, 0);
        quad(z->tex, sPsZProf, sAlvoW, sAlvoH, x0, y0, x1, y1, x0 / W, y0 / H, x1 / W, y1 / H, 0);
    }
    /* (a textura não fica presa no estágio: ela é destino do próximo Resolve deste alvo) */
    if (sComumGpu && sTempo.quadro) sComumApi[C_TEX]++;
    sDev->SetTexture(0, NULL);
    sCurTex = (GsTex)-1;
}

/* A profundidade de r da EDRAM para a textura z (o depth-stencil posto é o sEdramProf). */
static void prof_tira(Prof *z, const Ret *r) {
    D3DRECT fonte;
    D3DPOINT destino;
    fonte.x1 = r->x0; fonte.y1 = r->y0; fonte.x2 = r->x1; fonte.y2 = r->y1;
    destino.x = r->x0; destino.y = r->y0;
    if (sComumGpu && sTempo.quadro) sComumApi[C_RESOLVE]++;
    sDev->Resolve(D3DRESOLVE_DEPTHSTENCIL | sZFrag, &fonte, z->tex, &destino, 0, 0, NULL, 0.0f, 0, NULL);
}

/* a textura de profundidade de um alvo e o cabeçalho que a lê como cor (na gravação: o XG, sem o dispositivo); 0: não coube */
static int prof_cria(int i, int abre) {
    Prof *z = &sProf[i];
    ProfXg *p = NULL;
    UINT base = 0;
    if (abre) {
        const char *antes = (const char *)gGsD3dEtapaGrav;
        gGsD3dEtapaGrav = "criando a textura de profundidade de um alvo";
        GsDraw_X360Abre(sAlvoW, sAlvoH, MODO_ALVO); /* (mesmo tamanho de um alvo: 4 MB com 1024 x 1024) */
        gGsD3dEtapaGrav = antes;
    }
    if (mem_livres(tam_alvo()) < sMem.pisoMb * MB + tam_alvo() ||
        (p = (ProfXg *)xg_cria_n(sAlvoW, sAlvoH, D3DFMT_D24S8, sizeof(ProfXg))) == NULL) {
        return 0;
    }
    p->x.prof = 1;
    mem_cria(CL_PROF, tam_alvo());
    /* (nova, como a do CreateTexture: o conteúdo só vale depois do primeiro Resolve; `conteudo` vazio até lá) */
    XGGetTextureLayout(&p->x.cab, &base, NULL, NULL, NULL, 0, NULL, NULL, NULL, NULL, 0);
    XGSetTextureHeader(sAlvoW, sAlvoH, 1, 0, D3DFMT_A8B8G8R8, (D3DPOOL)0, base, 0, p->x.pitch, &p->cor, NULL, NULL);
    z->tex = &p->x.cab;
    z->cor = &p->cor;
    z->conteudo.x0 = z->conteudo.x1 = 0;
    z->ver++;
    return 1;
}

/* (na gravação) a profundidade da vaga sai: sem a divisão, para a cova já (que espera os dois cabeçalhos, xg_ocupado); com
   ela, os bytes passam a pendentes e a textura vai na sProfFila do quadro em gravação. O desenho a esquece no começo do
   quadro desta gravação (sincroniza_alvos; o sZDono é -1 entre dois quadros). */
static void prof_solta(int i) {
    Prof *z = &sProf[i];
    if (z->tex != NULL) {
        if (!sDiv) {
            cova(z->tex, CL_PROF, tam_alvo());
        } else if (sProfFilaN[sProfFilaG] < PROF_FILA) {
            cova_conta(CL_PROF, tam_alvo());
            sProfFila[sProfFilaG][sProfFilaN[sProfFilaG]++] = z->tex;
        } else {
            Diario_Escrever("gs_d3d: ERRO: a fila das profundidades soltas encheu no quadro %u; uma fica sem soltar", gGsFrame);
        }
    }
    z->tex = NULL;
    z->cor = NULL;
    z->conteudo.x0 = z->conteudo.x1 = 0;
    z->falhou = 0;
    z->ver++;
}

/* Antes de refazer a lista (nada dela está na GPU ainda e as texturas do quadro estão protegidas do descarte): a textura
   de profundidade de cada alvo em que algum desenho escreve z. Na gravação: na entrega com a divisão, no começo do
   frame_end sem ela. */
static unsigned char sProfQuer[MAX_TARGETS]; /* (prof_garante; a conferência do BT3_ENTREGA_UNICA o lê) */
static void prof_cria_quer(const GsQuadro *q, const unsigned char *quer);
static void prof_garante(const GsQuadro *q) {
    unsigned char *quer = sProfQuer;
    uint32_t n;
    if (sModoZ == 0) {
        return;
    }
    memset(quer, 0, MAX_TARGETS);
    for (n = 0; n < q->drawCount; n++) {
        const GsDraw *d = &q->draws[n];
        if (d->native == 0 && d->count != 0 && d->target >= 0 && d->target < q->targetCount &&
            sPipes[d->pipeline].zwrite && sPipes[d->pipeline].ztst != 0) {
            quer[d->target] = 1;
        }
    }
    prof_cria_quer(q, quer);
}

/* (prof_garante e o BT3_ENTREGA_UNICA) a textura de profundidade de cada alvo em quer[] que ainda não tem */
static void prof_cria_quer(const GsQuadro *q, const unsigned char *quer) {
    static unsigned falas;
    int i;
    for (i = 0; i < q->targetCount; i++) {
        if (!quer[i] || sProf[i].tex != NULL || (sProf[i].falhou != 0 && gGsFrame < sProf[i].falhou + 60)) {
            continue;
        }
        if (prof_cria(i, 1)) {
            sProf[i].falhou = 0;
            Diario_Escrever("gs_d3d: profundidade: o alvo %d ganhou a textura de profundidade no quadro %u (%u ao todo, %u KB)",
                            i, gGsFrame, sMem.nVivos[CL_PROF], sMem.vivos[CL_PROF] >> 10);
        } else {
            sProf[i].falhou = gGsFrame | 1;
            if (falas++ < 20) {
                Diario_Escrever("gs_d3d: ERRO: profundidade: o alvo %d ficou sem textura de profundidade no quadro %u: livres %u MB "
                                "(piso %u); a profundidade dele volta zerada, tenta de novo em 60 quadros", i, gGsFrame,
                                mb_livres(), sMem.pisoMb);
            }
        }
    }
}

/* A profundidade que está na EDRAM (a do alvo sZDono) volta para a textura dele: só o que os desenhos com escrita de z
   tocaram desde que ela entrou. Chamada quando outro alvo que usa z vai entrar, no fim do quadro e quando o dono
   some. Entre uma coisa e outra, as visitas de alvos que não usam z não limpam a profundidade da EDRAM: quando o
   dono volta, ela ainda está lá, sem resolve nem restauro (o caso das passadas de tela no meio do cenário). */
static void prof_entrega(void) {
    if (sZDono >= 0 && sSujoZ.x1 > sSujoZ.x0 && sProfD[sZDono].tex != NULL) {
        Prof *z = &sProfD[sZDono];
        LARGE_INTEGER t;
        Ret rz = sSujoZ;
        diagnostico_inicio(&t);
        tempo_poe(T_PROF);
        if (sComumGpu && sTempo.quadro) sComumApi[C_TEX]++;
        sDev->SetTexture(0, NULL);
        if (sComumGpu && sTempo.quadro) sComumApi[C_TEX]++;
        sDev->SetTexture(1, NULL);
        sCurTex = (GsTex)-1;
        sCurDate = NULL;
        alinha80(&rz);
        if (sMsaa && (sZDono == sMsAlvo) != (sProfPosta == sMsProf)) {
            /* (BT3_MSAA) a profundidade na EDRAM é do outro tipo (1 ou 2 amostras) que a posta: o Resolve lê a do dono */
            if (sComumGpu && sTempo.quadro) sComumApi[C_ALVO]++;
            sDev->SetRenderTarget(0, sZDono == sMsAlvo ? sMsCor : sEdramCor);
            sDev->SetDepthStencilSurface(sZDono == sMsAlvo ? sMsProf : sEdramProf);
            prof_tira(z, &rz);
            if (sComumGpu && sTempo.quadro) sComumApi[C_ALVO]++;
            sDev->SetRenderTarget(0, sCorPosta);
            sDev->SetDepthStencilSurface(sProfPosta);
            sMsC.zTroca++;
        } else {
            prof_tira(z, &rz);
        }
        ret_une(&z->conteudo, rz.x0, rz.y0, rz.x1, rz.y1);
        sConta.zRes++;
        sConta.zResPx += (double)(rz.x1 - rz.x0) * (rz.y1 - rz.y0);
        sConta.msZQuadro += diagnostico_ms(&t);
    }
    sZDono = -1;
    sSujoZ.x0 = sSujoZ.x1 = 0;
}

/* (F5, etapa 7, segunda parte) A profundidade do dono, que está na EDRAM, em dia na textura dele sem entregar a posse:
   o corpo de prof_entrega sem o sZDono = -1. Antes de uma passada de tabela pela névoa, que lê a textura. */
static void prof_sincroniza(void) {
    int dono = sZDono;
    Ret r = sSujoZ;
    if (dono < 0 || r.x1 <= r.x0) {
        return;
    }
    prof_entrega();
    sZDono = dono;
    sConta.natZSinc++;
}

/* O alvo da EDRAM volta para a textura dele (só o que foi desenhado desde que entrou). A profundidade não: ela fica
   na EDRAM até outro alvo que usa z entrar (prof_entrega). */
static void sai_da_edram(void) {
    Ret r = sSujo;
    D3DRECT fonte;
    D3DPOINT destino;
    if (sResidente < 0) {
        return;
    }
    if (r.x1 > r.x0 && sAlvoD[sResidente].tex != NULL) {
        tempo_poe(T_COR_RES);
        /* o destino do Resolve não fica preso como textura (a cópia de volta deixou a dele no estágio 0) */
        if (sComumGpu && sTempo.quadro) sComumApi[C_TEX]++;
        sDev->SetTexture(0, NULL);
        if (sComumGpu && sTempo.quadro) sComumApi[C_TEX]++;
        sDev->SetTexture(1, NULL);
        sCurTex = (GsTex)-1;
        sCurDate = NULL;
        alinha8(&r);
        fonte.x1 = r.x0; fonte.y1 = r.y0; fonte.x2 = r.x1; fonte.y2 = r.y1;
        destino.x = r.x0; destino.y = r.y0;
        if (sComumGpu && sTempo.quadro) sComumApi[C_RESOLVE]++;
        sDev->Resolve(D3DRESOLVE_RENDERTARGET0, &fonte, sAlvoD[sResidente].tex, &destino, 0, 0, NULL, 0.0f, 0, NULL);
        ret_une(&sAlvoD[sResidente].conteudo, r.x0, r.y0, r.x1, r.y1);
        sConta.corResPx += (double)(r.x1 - r.x0) * (r.y1 - r.y0);
        if (sMsaa) {
            ms_resolveu(sResidente); /* (BT3_MSAA) */
        }
    }
    if (sResidente == sMsAlvo && sMsAlvo >= 0) {
        ms_parque(sResidente); /* (BT3_MSAA_VOLTA: sem os alvos residentes, toda saída do alvo com MSAA perde a EDRAM) */
    }
    sResidente = -1;
    sSujo.x0 = sSujo.x1 = 0;
}

/* ---- os alvos residentes na EDRAM (720p, BT3_EDRAM_RESIDENTE=1; docs/x360/plano/F5/08-720p.md, seção 10) ----------

   Sem a chave, um par só na EDRAM: cada troca de alvo resolve o que saiu e limpa e redesenha (a volta) o que entra. Com
   ela, os 2.048 tiles em faixas fixas: A (base 0, o alvo inteiro, sEdramCor) para o alvo que mais entra no quadro, a
   profundidade de todos logo depois (base T, sEdramProf, como antes), B (base 2T, o alvo inteiro) para os outros alvos
   grandes, um de cada vez, e o resto para uma superfície por alvo pequeno (do tamanho do que ele desenha no quadro). O plano
   é de cada quadro (ed_plano, antes de desenhar). Sair de um alvo não resolve: o sujo fica com a vaga dele. Entrar num alvo
   que já está na vaga dele só põe a superfície; senão, a entrada de antes (a limpeza e a volta), na vaga. O Resolve
   (ed_descarrega) só quando a textura vai ser lida: um desenho com o alvo como textura, o marcador de DATE num alvo que não
   é o posto (e, enquanto a textura dele for a fonte do DATE, a cada saída dele, o de antes), o despejo da B e o fim do
   quadro (o back buffer mora na base 0). A e B têm a largura da profundidade e a põem; as pequenas, não (a cor e a
   profundidade do Xenos têm um pitch só), por isso só alvos sem z e sem nativas vão para elas. */
#define VAGAS_MAX 8 /* A, B e até seis pequenas */
enum { VG_A = 0, VG_B = 1, VG_P0 = 2 };
#define VG_M VAGAS_MAX /* (BT3_MSAA) a vaga do alvo com MSAA, fora da faixa das do quadro (ed_prox a inclui) */
enum { ED_LEITURA, ED_DATE, ED_FONTE, ED_DESPEJO, ED_FIM, ED_MSAA, ED_N };
typedef struct Vaga {
    D3DSurface *cor; /* a superfície (A: sEdramCor) */
    int w, h;        /* em pixels de saída */
    UINT base, tiles;
    int dono;        /* o alvo que ela tem no quadro (-1: nenhum) */
    Ret sujo;        /* o desenhado nele que ainda não foi para a textura (o do alvo posto está no sSujo) */
} Vaga;
static int sEdRes;                       /* 1: a chave ligada e as faixas cabem */
static int sEdSabota;                    /* BT3_EDRAM_SABOTA=1: o erro da rodada de 23/10 de volta, para ver o contador acusar */
static Vaga sVaga[VAGAS_MAX + 1];
static int sVagaN = 2;                   /* A, B e as pequenas do quadro */
static UINT sEdPool;                     /* 3T: a base da primeira pequena */
static signed char sVagaDe[MAX_TARGETS]; /* a vaga de cada alvo no quadro */
static int sVagaPosta = -1;              /* a vaga da superfície posta (-1: nenhuma deste quadro ainda) */
static unsigned sEdMarca;                /* desenhos e passadas até a entrada no alvo posto (a saída diz se ele desenhou) */
static const char kEdMotivo[ED_N] = {'l', 'd', 's', 'b', 'f', 'm'};
/* a vaga seguinte nos laços pelas vagas do quadro: as de 0 a sVagaN - 1 e, com o alvo com MSAA no plano, a VG_M */
static int ed_prox(int v) {
    v++;
    if (v >= sVagaN && v <= VG_M) {
        v = sMsAlvo >= 0 ? VG_M : VG_M + 1;
    }
    return v;
}
/* (no trecho) */
static struct {
    unsigned entradas, primeiras, reentradas, naB, despejos, saidas, saidasDesenho, pequenaZ, lePosta, foraVaga, semResolve;
    unsigned desc[ED_N], quadros, tilesMax, pequenasMax;
    double descPx;
} sEd;
static char sEdPlano[256];   /* o plano do último quadro, para o log */
static char sEdTrilha[960];  /* a sequência das entradas e dos Resolves de um quadro por trecho */
static int sEdTrilhaN = -1;  /* -1: não gravando */
static int sEdTrilhaOk;      /* 1: a de um quadro pronta para o log */
static unsigned sEdTrilhaQ;

static void ed_trilha(const char *s) {
    size_t n = strlen(s);
    if (sEdTrilhaN >= 0 && (size_t)sEdTrilhaN + n + 1 < sizeof(sEdTrilha)) {
        memcpy(sEdTrilha + sEdTrilhaN, s, n + 1);
        sEdTrilhaN += (int)n;
    }
}

/* põe a superfície da vaga v: a profundidade (A e B), a viewport e a posição no recorte (c14) pelo tamanho dela: o mesmo pixel
   de saída para o mesmo pixel do GS (A e B com a conta de sempre, recorte_poe) */
static void ed_poe(int v) {
    Vaga *g = &sVaga[v];
    D3DVIEWPORT9 vp = {0, 0, (DWORD)g->w, (DWORD)g->h, 0.0f, 1.0f};
    float c[4] = {2.0f / sAreaW, 2.0f / sAreaH, 0.0f, 0.0f};
    if (v >= VG_P0 && v != VG_M) {
        c[0] = 2.0f * (float)sEscN / ((float)g->w * (float)sEscD); /* (2 / a largura da vaga em pixels do GS) */
        c[1] = 2.0f * (float)sEscN / ((float)g->h * (float)sEscD);
    }
    if (sComumGpu && sTempo.quadro) sComumApi[C_ALVO]++;
    sDev->SetRenderTarget(0, g->cor);
    if (v == VG_M) {
        sDev->SetDepthStencilSurface(sMsProf); /* (BT3_MSAA: a de 2 amostras, o mesmo tipo da cor) */
        sProfPosta = sMsProf;
        sProfCorPosta = sMsProfCor;
    } else {
        sDev->SetDepthStencilSurface(v < VG_P0 ? sEdramProf : NULL);
        if (sMsaa) {
            sProfPosta = v < VG_P0 ? sEdramProf : NULL;
            sProfCorPosta = sEdramProfCor;
        }
    }
    sDev->SetViewport(&vp);
    sDev->SetVertexShaderConstantF(14, c, 1);
    sVagaPosta = v;
    sCorPosta = g->cor;
    sPostaW = g->w;
    sPostaH = g->h;
}

/* O sujo do alvo t (na vaga dele) vai para a textura: põe a vaga se não for a posta e volta para a posta. motivo: ED_* */
static void ed_descarrega(int t, int motivo) {
    int v = t >= 0 ? sVagaDe[t] : -1, posta = sVagaPosta;
    Vaga *g;
    Ret r;
    D3DRECT fonte;
    D3DPOINT destino;
    if (v < 0 || sVaga[v].dono != t) {
        return; /* (fora da EDRAM: a textura já tem tudo) */
    }
    g = &sVaga[v];
    r = t == sResidente ? sSujo : g->sujo;
    g->sujo.x0 = g->sujo.x1 = 0;
    if (t == sResidente) {
        sSujo.x0 = sSujo.x1 = 0;
    }
    if (r.x1 <= r.x0 || sAlvoD[t].tex == NULL) {
        return;
    }
    tempo_poe(T_COR_RES);
    if (sComumGpu && sTempo.quadro) sComumApi[C_TEX]++;
    sDev->SetTexture(0, NULL); /* (o destino do Resolve não fica preso como textura) */
    if (sComumGpu && sTempo.quadro) sComumApi[C_TEX]++;
    sDev->SetTexture(1, NULL);
    sCurTex = (GsTex)-1;
    sCurDate = NULL;
    if (v != posta) {
        if (sComumGpu && sTempo.quadro) sComumApi[C_ALVO]++;
        sDev->SetRenderTarget(0, g->cor);
        sDev->SetDepthStencilSurface(NULL);
    }
    alinha8(&r);
    if (r.x1 > g->w || r.y1 > g->h) {
        sEd.foraVaga++;
    }
    fonte.x1 = r.x0; fonte.y1 = r.y0; fonte.x2 = r.x1; fonte.y2 = r.y1;
    destino.x = r.x0; destino.y = r.y0;
    if (sComumGpu && sTempo.quadro) sComumApi[C_RESOLVE]++;
    sDev->Resolve(D3DRESOLVE_RENDERTARGET0, &fonte, sAlvoD[t].tex, &destino, 0, 0, NULL, 0.0f, 0, NULL);
    ret_une(&sAlvoD[t].conteudo, r.x0, r.y0, r.x1, r.y1);
    sConta.corResPx += (double)(r.x1 - r.x0) * (r.y1 - r.y0);
    if (sMsaa) {
        ms_resolveu(t); /* (BT3_MSAA) */
    }
    sEd.desc[motivo]++;
    sEd.descPx += (double)(r.x1 - r.x0) * (r.y1 - r.y0);
    if (sEdTrilhaN >= 0) {
        char b[16];
        _snprintf(b, sizeof(b) - 1, "^%d%c ", t, kEdMotivo[motivo]);
        b[sizeof(b) - 1] = '\0';
        ed_trilha(b);
    }
    if (v != posta && posta >= 0) {
        ed_poe(posta);
        esquece_estado();
    }
}

/* o alvo posto deixa de ser o posto: o sujo fica com a vaga; se a textura dele é a fonte do DATE, vai já (o de antes) */
static void ed_sai(void) {
    int t = sResidente;
    if (t < 0) {
        return;
    }
    sEd.saidas++;
    sEd.saidasDesenho += sConta.desenhos + sConta.natCont + sConta.natTab != sEdMarca;
    if (sAlvoD[t].tex != NULL && sAlvoD[t].tex == sDateFonte) {
        ed_descarrega(t, ED_FONTE);
    }
    sVaga[sVagaDe[t]].sujo = sSujo;
    sResidente = -1;
    sSujo.x0 = sSujo.x1 = 0;
}

/* (no frame loop, antes da troca de alvo) um desenho no alvo `alvo` vai ler a textura tex: se ela é de um alvo com sujo
   guardado numa vaga, descarrega. O alvo posto também: a troca para o alvo do desenho vem depois desta chamada, então o
   posto que é lido é o que está saindo (a cópia de um alvo para o seguinte, a cadeia do brilho, a página da sombra); sem
   a chave, a saída dele resolvia antes do desenho. Só o próprio alvo do desenho não (o gs_draw.c recusa; contado). */
static void ed_leitura(GsTex tex, int alvo) {
    CadeiaEscopo ca(-1, CA_EDRAM);
    int v;
    for (v = 0; v <= VG_M; v = ed_prox(v)) {
        int t = sVaga[v].dono;
        if (t >= 0 && (GsTex)sAlvoD[t].tex == tex) {
            if (t == alvo || (sEdSabota && t == sResidente)) {
                sEd.lePosta++; /* (lendo a si mesmo: o gs_draw.c recusa; com a sabotagem, também o posto que sai) */
            } else {
                ed_descarrega(t, ED_LEITURA); /* (o posto: sem trocar de superfície, como a saída de antes) */
            }
            return;
        }
    }
}

/* (no frame loop, depois da troca, antes do desenho) a conferência: o alvo que o desenho lê como textura, ou a fonte do DATE,
   não pode ter sujo guardado numa vaga (a textura não teria o que a EDRAM tem). Só conta: tem de dar 0. */
static void ed_confere(const GsDraw *d) {
    int v;
    for (v = 0; v <= VG_M; v = ed_prox(v)) {
        int t = sVaga[v].dono;
        if (t < 0 || t == d->target || t == sResidente || sVaga[v].sujo.x1 <= sVaga[v].sujo.x0 || sAlvoD[t].tex == NULL) {
            continue; /* (o alvo do desenho: o sujo dele está no sSujo, e a leitura de si mesmo o gs_draw.c recusa) */
        }
        if ((d->mode[0] == 2 && (GsTex)sAlvoD[t].tex == d->tex) || (d->misc[1] != 0.0f && sAlvoD[t].tex == sDateFonte)) {
            sEd.semResolve++;
        }
    }
}

/* ---- (F8, BT3_MSAA, o MSAA completo; docs/x360/plano/F8/10-msaa.md, seção 9) a volta exata, o DATE adiado e as pequenas
   sobre a profundidade. Sem a chave nada daqui roda: sMsAlvo é -1, sMsVoltaX e sMsVagasQ são 0. */

/* a superfície posta de volta depois de uma troca daqui: a vaga posta (alvos residentes) ou o par posto */
static void ms_repoe(void) {
    D3DVIEWPORT9 vp = {0, 0, (DWORD)sAlvoW, (DWORD)sAlvoH, 0.0f, 1.0f};
    if (sEdRes && sVagaPosta >= 0) {
        ed_poe(sVagaPosta);
    } else {
        if (sComumGpu && sTempo.quadro) sComumApi[C_ALVO]++;
        sDev->SetRenderTarget(0, sCorPosta);
        sDev->SetDepthStencilSurface(sProfPosta);
        sDev->SetViewport(&vp);
    }
    esquece_estado();
}

/* um Resolve de cor foi para a textura do alvo t: o do alvo com MSAA marca que a EDRAM dele mudou desde o parque; o de
   outro alvo (o mesmo alvo num quadro sem MSAA nele) tira a validade do parque dele */
static void ms_resolveu(int t) {
    int k;
    if (t == sMsAlvo) {
        sMsMudou = 1;
        sMsTexMedia[t] = 1; /* (a textura passa a ter a média das amostras) */
        return;
    }
    for (k = 0; k < MS_PARQUES; k++) {
        if (sMsParque[k].alvo == t) {
            sMsParque[k].alvo = -1;
        }
    }
}

/* o parque do alvo t que vale para r (NULL: nenhum; r NULL: qualquer um dele) */
static MsParque *ms_parque_de(int t, const Ret *r) {
    int k;
    for (k = 0; k < MS_PARQUES; k++) {
        MsParque *p = &sMsParque[k];
        if (p->alvo == t && p->tex != NULL && p->ver == sAlvoD[t].ver &&
            (r == NULL || (r->x0 >= p->r.x0 && r->y0 >= p->r.y0 && r->x1 <= p->r.x1 && r->y1 <= p->r.y1))) {
            return p;
        }
    }
    return NULL;
}

/* (BT3_MSAA_VOLTA) O alvo com MSAA t vai perder a EDRAM (despejado no quadro, ou no fim dele; a média dele já está na
   textura): o conteúdo dele com as duas amostras cruas vai para um parque, pela vista de 1 amostra com o dobro das linhas
   (a amostra de cima e a de baixo de cada pixel, as linhas 2y e 2y + 1). Sem mudança desde o último parque (a volta exata e
   nada desenhado), nada a fazer. */
static void ms_parque(int t) {
    Alvo *a;
    MsParque *p = NULL;
    Ret r;
    D3DRECT fonte;
    D3DPOINT destino;
    int k;
    if (!sMsVoltaX || t < 0 || t != sMsAlvo) {
        return;
    }
    a = &sAlvoD[t];
    r = a->conteudo;
    if (a->tex == NULL || r.x1 <= r.x0 || r.y1 <= r.y0) {
        return;
    }
    alinha80(&r); /* (tiles inteiros: a ida e a volta pela vista crua nunca cortam um tile, como no autoteste) */
    if (!sMsMudou && ms_parque_de(t, &r) != NULL) {
        return; /* (a EDRAM tem o que o parque já tem) */
    }
    for (k = 0; k < MS_PARQUES; k++) { /* (o do alvo; senão um vazio ou vencido; senão o menos usado) */
        MsParque *q = &sMsParque[k];
        int vago;
        if (q->tex == NULL) {
            continue;
        }
        if (q->alvo == t) {
            p = q;
            break;
        }
        vago = q->alvo < 0 || q->ver != sAlvoD[q->alvo].ver;
        if (p == NULL || (vago && !(p->alvo < 0 || p->ver != sAlvoD[p->alvo].ver)) || (vago == (p->alvo < 0 || p->ver !=
            sAlvoD[p->alvo].ver) && q->uso < p->uso)) {
            p = q;
        }
    }
    if (p == NULL) {
        return;
    }
    tempo_poe(T_COR_RES);
    if (sComumGpu && sTempo.quadro) sComumApi[C_TEX]++;
    sDev->SetTexture(0, NULL); /* (o parque, destino do Resolve, pode estar no estágio desde a volta) */
    if (sComumGpu && sTempo.quadro) sComumApi[C_TEX]++;
    sDev->SetTexture(1, NULL);
    sCurTex = (GsTex)-1;
    sCurDate = NULL;
    if (sComumGpu && sTempo.quadro) sComumApi[C_ALVO]++;
    sDev->SetRenderTarget(0, sMsCru);
    sDev->SetDepthStencilSurface(NULL);
    fonte.x1 = r.x0; fonte.y1 = 2 * r.y0; fonte.x2 = r.x1; fonte.y2 = 2 * r.y1;
    destino.x = r.x0; destino.y = 2 * r.y0;
    if (sComumGpu && sTempo.quadro) sComumApi[C_RESOLVE]++;
    sDev->Resolve(D3DRESOLVE_RENDERTARGET0, &fonte, &p->tex->cab, &destino, 0, 0, NULL, 0.0f, 0, NULL);
    p->alvo = t;
    p->ver = a->ver;
    p->r = r;
    p->uso = ++sMsUso;
    p->media = sMsConteudoMedia;
    sMsMudou = 0;
    sMsC.parques++;
    sMsC.parquePx += 2.0 * (double)(r.x1 - r.x0) * (r.y1 - r.y0);
    if (sEdTrilhaN >= 0) {
        char b[16];
        _snprintf(b, sizeof(b) - 1, "^%dk ", t);
        b[sizeof(b) - 1] = '\0';
        ed_trilha(b);
    }
    ms_repoe();
}

/* (BT3_MSAA_VOLTA) A volta exata de r do alvo com MSAA t, já posto e limpo: as amostras cruas do parque, pela vista de 1
   amostra, no retângulo inteiro que o parque guardou (tiles inteiros, como o autoteste prova; fora de r ele tem o que a
   limpeza da entrada dava). 0: sem parque que valha para r (a volta fica pela média, a de antes, contada). */
static int ms_volta(int t, const Ret *r) {
    D3DVIEWPORT9 vp = {0, 0, (DWORD)sAlvoW, (DWORD)(2 * sAlvoH), 0.0f, 1.0f};
    float W = (float)sAlvoW, H = (float)sAlvoH;
    MsParque *p;
    if (!sMsVoltaX || (p = ms_parque_de(t, r)) == NULL) {
        return 0;
    }
    if (sComumGpu && sTempo.quadro) sComumApi[C_ALVO]++;
    sDev->SetRenderTarget(0, sMsCru);
    sDev->SetDepthStencilSurface(NULL);
    sDev->SetViewport(&vp);
    copia(&p->tex->cab, sAlvoW, 2 * sAlvoH, (float)p->r.x0, 2.0f * p->r.y0, (float)p->r.x1, 2.0f * p->r.y1, p->r.x0 / W,
          p->r.y0 / H, p->r.x1 / W, p->r.y1 / H, 0);
    if (sComumGpu && sTempo.quadro) sComumApi[C_TEX]++;
    sDev->SetTexture(0, NULL); /* (o parque é destino do próximo Resolve dele) */
    sCurTex = (GsTex)-1;
    p->uso = ++sMsUso;
    sMsUltMedia = p->media;
    ms_repoe();
    return 1;
}

/* (BT3_MSAA_VOLTA) O marcador de DATE n do alvo com MSAA chegou com ele fora da EDRAM posta: a cópia do alfa espera a
   entrada nele (nada desenha nele antes dela) e sai do fragmento 0 da EDRAM, como a do alvo posto, no lugar da textura com a
   média. Chamada no fim da entrada. */
static void ms_date_adiado(int i) {
    int n = sMsDatePend;
    Ret r = sSujo;
    if (n < 0 || i != sMsAlvo) {
        return;
    }
    sMsDatePend = -1;
    ret_une(&r, sAlvoD[i].conteudo.x0, sAlvoD[i].conteudo.y0, sAlvoD[i].conteudo.x1, sAlvoD[i].conteudo.y1);
    if (r.x1 > r.x0 && sDate != NULL && (!(sOtim & OT_DATE) || date_area((uint32_t)n, &r))) {
        D3DRECT fonte;
        D3DPOINT destino;
        tempo_poe(T_DATE);
        alinha8(&r);
        fonte.x1 = r.x0; fonte.y1 = r.y0; fonte.x2 = r.x1; fonte.y2 = r.y1;
        destino.x = r.x0; destino.y = r.y0;
        if (sComumGpu && sTempo.quadro) sComumApi[C_TEX]++;
        sDev->SetTexture(1, NULL); /* (o destino do Resolve não pode estar em uso) */
        sCurDate = NULL;
        if (sComumGpu && sTempo.quadro) sComumApi[C_RESOLVE]++;
        sDev->Resolve(D3DRESOLVE_RENDERTARGET0 | D3DRESOLVE_FRAGMENT0, &fonte, sDate, &destino, 0, 0, NULL, 0.0f, 0, NULL);
        sConta.dateRes++;
        sMsC.date++;
        sMsC.dateVolta += sMsVolta;
        sMsC.dateMedia += sMsVoltaMedia;
        sMsC.dateAdia++;
    }
    sDateFonte = sDate;
}

/* (BT3_MSAA_VAGAS) Uma pequena vai entrar em cima da profundidade que está na EDRAM: ela vai para a textura do dono
   (prof_entrega, com as superfícies dele postas) e a posse acaba; quem a usar de novo a restaura. */
static void ms_z_sai(void) {
    int dono = sZDono;
    if (dono < 0) {
        return;
    }
    if (sComumGpu && sTempo.quadro) sComumApi[C_ALVO]++;
    sCorPosta = dono == sMsAlvo ? sMsCor : sEdramCor;
    sProfPosta = dono == sMsAlvo ? sMsProf : sEdramProf;
    sProfCorPosta = dono == sMsAlvo ? sMsProfCor : sEdramProfCor;
    sDev->SetRenderTarget(0, sCorPosta);
    sDev->SetDepthStencilSurface(sProfPosta);
    prof_entrega();
    sMsC.zSai++;
    if (sEdTrilhaN >= 0) {
        char b[16];
        _snprintf(b, sizeof(b) - 1, "^%dz ", dono);
        b[sizeof(b) - 1] = '\0';
        ed_trilha(b);
    }
}

/* (BT3_MSAA_VAGAS) A profundidade vai ser limpa ou restaurada por cima das pequenas que moram nela: o sujo delas vai para
   as texturas e elas saem das vagas (a próxima entrada de cada uma é com a volta). */
static void ms_pequenas_sai(void) {
    int v;
    for (v = VG_P0; v < sVagaN; v++) {
        if (sVaga[v].dono >= 0 && sVaga[v].base < sMsZFim) {
            ed_descarrega(sVaga[v].dono, ED_MSAA);
            sVaga[v].dono = -1;
            sMsC.pequenaSai++;
        }
    }
}

/* A entrada do alvo i pela vaga dele (entra_na_edram com a chave) */
static void entra_res(int i, int usaZ) {
    Alvo *a = &sAlvoD[i];
    int v = sVagaDe[i], poeZ = 0, nova, exata = 0;
    DWORD limpa = D3DCLEAR_TARGET;
    Vaga *g = &sVaga[v];
    ed_sai();
    if (!sQ->targets[i].cleared && sZDono == i) {
        sZDono = -1; /* (novo para o jogo: o que a EDRAM tem dele não vale) */
        sSujoZ.x0 = sSujoZ.x1 = 0;
    }
    if (g->dono >= 0 && g->dono != i) {
        ed_descarrega(g->dono, ED_DESPEJO); /* (a B com outro alvo) */
        g->dono = -1;
        sEd.despejos++;
    }
    if (sMsAlvo >= 0) {
        /* (BT3_MSAA) a cor de 2 amostras (M) cobre os tiles de A e de B: quem entra numa despeja o que a outra tem */
        int k;
        if (v == VG_M) {
            for (k = VG_A; k <= VG_B; k++) {
                if (sVaga[k].dono >= 0) {
                    ed_descarrega(sVaga[k].dono, ED_MSAA);
                    sVaga[k].dono = -1;
                    sMsC.despejaAB++;
                }
            }
        } else if (v < VG_P0 && sVaga[VG_M].dono >= 0) {
            ed_descarrega(sVaga[VG_M].dono, ED_MSAA);
            ms_parque(sVaga[VG_M].dono); /* (BT3_MSAA_VOLTA) */
            sVaga[VG_M].dono = -1;
            sMsC.despejaM++;
        }
        if (sMsVagasQ && v >= VG_P0 && v != VG_M && sVaga[v].base < sMsZFim && sZDono >= 0) {
            ms_z_sai(); /* (BT3_MSAA_VAGAS) a pequena mora em cima da profundidade: ela sai antes */
        }
    }
    nova = g->dono != i;
    tempo_poe(T_COR_ENTRA);
    ed_poe(v);
    if (usaZ && v >= VG_P0 && v != VG_M) {
        sEd.pequenaZ++; /* (o plano não deixa; contado) */
        usaZ = 0;
    }
    if (usaZ) {
        sConta.zVisitas++;
        sConta.zSemTex += sProfD[i].tex == NULL;
        if (sZDono == i) {
            sConta.zMantida++;
        } else {
            if (sMsVagasQ) {
                ms_pequenas_sai(); /* (BT3_MSAA_VAGAS) a profundidade vai ser limpa e restaurada por cima delas */
            }
            prof_entrega();
            limpa |= D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL;
            poeZ = 1;
        }
        tempo_poe(T_COR_ENTRA);
    }
    sDev->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
    sDev->SetRenderState(D3DRS_COLORWRITEENABLE, D3DCOLORWRITEENABLE_ALL);
    sDev->SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
    if (nova) {
        if (!(sOtim & OT_LIMPA) || !limpa_fora(a, sQ->targets[i].cleared, limpa, g->w, g->h)) {
            if (sComumGpu && sTempo.quadro) sComumApi[C_LIMPA]++;
            sDev->Clear(0, NULL, limpa, 0x00000000, 0.0f, 0);
        }
    } else if (poeZ) {
        if (sComumGpu && sTempo.quadro) sComumApi[C_LIMPA]++;
        sDev->Clear(0, NULL, limpa & ~(DWORD)D3DCLEAR_TARGET, 0x00000000, 0.0f, 0); /* (só a profundidade) */
    }
    if (!sQ->targets[i].cleared) {
        a->conteudo.x0 = a->conteudo.x1 = 0; /* novo para o jogo: começa limpo */
        sProfD[i].conteudo.x0 = sProfD[i].conteudo.x1 = 0;
    } else {
        if (nova && a->conteudo.x1 > a->conteudo.x0 && a->tex != NULL) {
            Ret r = a->conteudo;
            tempo_poe(T_COR_VOLTA);
            if (v == VG_M) {
                exata = ms_volta(i, &r); /* (BT3_MSAA_VOLTA: as amostras cruas do parque; sem ele, a média, como antes) */
            }
            if (!exata) {
                copia(a->tex, g->w, g->h, (float)r.x0, (float)r.y0, (float)r.x1, (float)r.y1, (float)r.x0 / sAlvoW,
                      (float)r.y0 / sAlvoH, (float)r.x1 / sAlvoW, (float)r.y1 / sAlvoH, 0);
            }
            sConta.restauros++;
            sConta.corRestPx += (double)(r.x1 - r.x0) * (r.y1 - r.y0);
            if (r.x1 > g->w || r.y1 > g->h) {
                sEd.foraVaga++;
            }
        }
        if (poeZ && sProfD[i].tex != NULL && sProfD[i].conteudo.x1 > sProfD[i].conteudo.x0) {
            LARGE_INTEGER t;
            Ret r = sProfD[i].conteudo;
            diagnostico_inicio(&t);
            tempo_poe(T_PROF);
            prof_poe(&sProfD[i], &r, v == VG_M ? sMsModoZ : sModoZ);
            sConta.zRest++;
            sConta.zRestPx += (double)(r.x1 - r.x0) * (r.y1 - r.y0);
            sConta.msZQuadro += diagnostico_ms(&t);
            sMsC.zRest += v == VG_M;
        }
    }
    if (poeZ) {
        sZDono = i;
    }
    if (v == VG_M) {
        sMsC.entradas++;
        if (nova && sQ->targets[i].cleared && a->conteudo.x1 > a->conteudo.x0 && a->tex != NULL) {
            sMsVolta = 1; /* (o que a EDRAM tem dele agora veio da saída anterior: o parque, ou a média dela) */
            sMsC.voltas++;
            sMsC.voltaExata += exata;
            sMsConteudoMedia = exata ? sMsUltMedia : sMsTexMedia[i]; /* (pela textura: a média, se ela a tiver) */
            sMsVoltaMedia |= sMsConteudoMedia;
            sMsMudou = !exata; /* (pela textura: a EDRAM não é o que o parque tem) */
        } else if (nova) {
            sMsMudou = 0; /* (sem conteúdo: o que for desenhado passa por um Resolve, que marca) */
            sMsConteudoMedia = 0;
            sMsTexMedia[i] = 0;
        }
    }
    esquece_estado();
    if (nova) {
        g->dono = i;
        g->sujo.x0 = g->sujo.x1 = 0;
    }
    sResidente = i;
    sSujo = g->sujo;
    sEdMarca = sConta.desenhos + sConta.natCont + sConta.natTab;
    sConta.trocas++;
    sEd.entradas++;
    sEd.primeiras += nova;
    sEd.reentradas += !nova;
    sEd.naB += v == VG_B;
    if (sEdTrilhaN >= 0) {
        char b[16];
        _snprintf(b, sizeof(b) - 1, "%d%c%s%s%s ", i, v == VG_A ? 'A' : v == VG_B ? 'B' : v == VG_M ? 'M' : 'p', nova ? "+" : "",
                  exata ? "x" : "", !usaZ ? "" : poeZ ? "z" : "Z");
        b[sizeof(b) - 1] = '\0';
        ed_trilha(b);
    }
    if (sMsDatePend >= 0) {
        ms_date_adiado(i); /* (BT3_MSAA_VOLTA) */
    }
}

/* O plano do quadro (no começo do frame_end, com a lista inteira e o plano da VU1 feitos): quantas vezes cada alvo entra, a
   união das tesouras dos desenhos dele (pixels de saída, presas na área) com o conteúdo que ele já tem, e se ele precisa da
   vaga grande (algum desenho com z: teste além do ALWAYS ou escrita; uma nativa; o filme). A: o que mais entra. Uma pequena,
   na ordem das entradas, para cada um dos outros que não precisa da grande e cabe no que sobra; o resto pela B. */
static void ed_plano(const GsQuadro *q) {
    CadeiaEscopo ca(CA_QUADRO, CA_PLANO);
    static int ent[MAX_TARGETS];
    static unsigned char grande[MAX_TARGETS];
    static Ret ext[MAX_TARGETS];
    static int cacheW[VAGAS_MAX], cacheH[VAGAS_MAX];
    static UINT cacheBase[VAGAS_MAX];
    int cur = -1, t, i, A = -1, m = 0, nTilesP = 0, nP = 0, msv;
    UINT base = sEdPool, base0;
    uint32_t n;
    memset(ent, 0, sizeof(ent));
    memset(grande, 0, sizeof(grande));
    memset(ext, 0, sizeof(ext));
#ifdef BT3_GS_LOTES
    if (sLotes && sLtPlano.valido) { /* (o plano previsto: as contas do quadro anterior, os alvos que ele tinha) */
        for (t = 0; t < sLtPlano.alvos && t < q->targetCount; t++) {
            ent[t] = sLtPlano.ent[t];
            grande[t] = sLtPlano.grande[t];
            ext[t] = sLtPlano.ext[t];
        }
        sLt.previstos++;
    } else if (sLotes) {
        sLt.integrais++; /* (o primeiro quadro, ou depois de um sem a EDRAM residente) */
    }
    if (!sLotes || !sLtPlano.valido)
#endif
    for (n = 0; n < q->drawCount; n++) {
        const GsDraw *d = &q->draws[n];
        int x0, y0, x1, y1;
        t = d->target;
        if (t < 0 || t >= q->targetCount || t >= MAX_TARGETS) {
            continue;
        }
        if (d->native != 0) {
            if (d->native == 1 || d->native == 3 || d->native == 4 || d->native == 6 || d->native == 7 || d->native >= 100) {
                grande[t] = 1; /* (as nativas e o filme entram no alvo e pedem a vaga grande) */
                ent[t] += t != cur;
                cur = t;
            }
            continue;
        }
        if (d->vu && sVuIni[n] == ~0u) {
            continue;
        }
        ent[t] += t != cur;
        cur = t;
        if (!sPipes[d->pipeline].fx && (sPipes[d->pipeline].zwrite || sPipes[d->pipeline].ztst != 1)) {
            grande[t] = 1;
        }
        x0 = d->scissor[0];
        y0 = d->scissor[1];
        x1 = d->scissor[0] + d->scissor[2];
        y1 = d->scissor[1] + d->scissor[3];
        esc_prende(&x0, &y0, &x1, &y1, sAreaW, sAreaH);
        if (x1 > x0 && y1 > y0) {
            ret_une(&ext[t], 0, 0, esc_px(x1, sEscN, sEscD), esc_px(y1, sEscN, sEscD));
        }
    }
    /* (BT3_MSAA_VAGAS) com o alvo com MSAA no quadro: A só para quem precisa da vaga grande e as pequenas sobre a
       profundidade, do fim da cor de 2 amostras em diante */
    msv = sMsVagas && sMsAlvo >= 0 && sMsAlvo < q->targetCount && sMsAlvo < MAX_TARGETS && ent[sMsAlvo] > 0;
#ifdef BT3_GS_LOTES
    if (sLotes) for (t = 0; t < MAX_TARGETS; t++) sVagaDe[t] = VG_B;
#endif
    for (t = 0; t < q->targetCount && t < MAX_TARGETS; t++) {
        const Ret *c = &sAlvoD[t].conteudo;
        sVagaDe[t] = VG_B;
        if (q->targets[t].cleared && c->x1 > c->x0) {
            ret_une(&ext[t], 0, 0, c->x1, c->y1);
        }
        if (ent[t] > 0 && t != sMsAlvo && (!msv || grande[t]) && (A < 0 || ent[t] > ent[A])) {
            A = t;
        }
    }
    sMsVagasQ = msv;
    if (msv) {
        base = sMsTilesCor;
    }
    base0 = base;
    if (A >= 0) {
        sVagaDe[A] = VG_A;
    }
    if (sMsAlvo >= 0) {
        /* (BT3_MSAA) o alvo com MSAA na vaga M; sem entrada neste quadro, nenhum (contado) */
        if (sMsAlvo < q->targetCount && sMsAlvo < MAX_TARGETS && ent[sMsAlvo] > 0) {
            sVagaDe[sMsAlvo] = VG_M;
        } else {
            sMsC.semAlvo++;
            sMsAlvo = -1;
        }
    }
    sVagaN = VG_P0;
    for (;;) { /* (as pequenas, o que mais entra primeiro) */
        int melhor = -1, w, h;
        UINT tl;
        for (t = 0; t < q->targetCount && t < MAX_TARGETS; t++) {
            if (t != A && ent[t] > 0 && !grande[t] && sVagaDe[t] == VG_B && ext[t].x1 > 0 && ext[t].y1 > 0 &&
                (melhor < 0 || ent[t] > ent[melhor])) {
                melhor = t;
            }
        }
        if (melhor < 0 || sVagaN >= VAGAS_MAX) {
            break;
        }
        t = melhor;
        w = (ext[t].x1 + 7) & ~7;
        h = (ext[t].y1 + 7) & ~7;
        tl = esc_tiles(w, h);
        if (w > sAlvoW || h > sAlvoH || base + tl > EDRAM_TILES) {
            grande[t] = 1; /* (não cabe: fica na B) */
            continue;
        }
        i = sVagaN;
        if (sVaga[i].cor == NULL || cacheW[i] != w || cacheH[i] != h || cacheBase[i] != base) {
            D3DSURFACE_PARAMETERS sp;
            if (sVaga[i].cor != NULL) {
                sVaga[i].cor->Release();
                sVaga[i].cor = NULL;
            }
            memset(&sp, 0, sizeof(sp));
            sp.Base = base;
            if (FAILED(sDev->CreateRenderTarget(w, h, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &sVaga[i].cor, &sp))) {
                sVaga[i].cor = NULL;
                grande[t] = 1;
                continue;
            }
            cacheW[i] = w;
            cacheH[i] = h;
            cacheBase[i] = base;
        }
        sVaga[i].w = w;
        sVaga[i].h = h;
        sVaga[i].base = base;
        sVaga[i].tiles = tl;
        sVaga[i].dono = -1;
        sVaga[i].sujo.x0 = sVaga[i].sujo.x1 = 0;
        sVagaDe[t] = (signed char)i;
        base += tl;
        nTilesP += (int)tl;
        nP++;
        sVagaN++;
    }
    for (i = 0; i < VG_P0; i++) {
        sVaga[i].dono = -1;
        sVaga[i].sujo.x0 = sVaga[i].sujo.x1 = 0;
    }
    sVaga[VG_M].dono = -1;
    sVaga[VG_M].sujo.x0 = sVaga[VG_M].sujo.x1 = 0;
    sVagaPosta = -1;
    if ((unsigned)(base0 + nTilesP) > sEd.tilesMax) { /* (sem BT3_MSAA, base0 é sEdPool, 3T: a conta de antes) */
        sEd.tilesMax = base0 + nTilesP;
    }
    if ((unsigned)nP > sEd.pequenasMax) {
        sEd.pequenasMax = (unsigned)nP;
    }
    /* o plano para o log: A, as pequenas (alvo: largura x altura em pixels de saída) e os da B */
    m = _snprintf(sEdPlano, sizeof(sEdPlano) - 1, "A alvo %d (%d entradas)", A, A >= 0 ? ent[A] : 0);
    for (t = 0; m > 0 && t < q->targetCount && t < MAX_TARGETS; t++) {
        int k = 0;
        if (ent[t] == 0 || t == A) {
            continue;
        }
        if (sVagaDe[t] == VG_M) {
            k = _snprintf(sEdPlano + m, sizeof(sEdPlano) - m - 1, "; M alvo %d (%d entradas, 2 amostras)", t, ent[t]);
        } else if (sVagaDe[t] >= VG_P0) {
            k = _snprintf(sEdPlano + m, sizeof(sEdPlano) - m - 1, "; pequena alvo %d %dx%d (%u tiles, %d entradas)", t,
                          sVaga[sVagaDe[t]].w, sVaga[sVagaDe[t]].h, sVaga[sVagaDe[t]].tiles, ent[t]);
        } else {
            k = _snprintf(sEdPlano + m, sizeof(sEdPlano) - m - 1, "; B alvo %d (%d entradas%s)", t, ent[t],
                          grande[t] ? "" : ", sem lugar");
        }
        m = k > 0 ? m + k : -1;
    }
    sEdPlano[sizeof(sEdPlano) - 1] = '\0';
    sEd.quadros++;
    sEdTrilhaN = -1;
    if (sConta.quadros == 20) { /* (a sequência de um quadro por trecho) */
        sEdTrilha[0] = '\0';
        sEdTrilhaN = 0;
        sEdTrilhaOk = 0;
        sEdTrilhaQ = q->quadro;
    }
}

/* o fim do quadro com a chave: todos os alvos das vagas para as texturas (a captura, a cópia para a tela e o back buffer na
   base 0 vêm depois) e a vaga A posta, com a profundidade, para o prof_entrega */
static void ed_fim(void) {
    int v;
    ed_sai();
    for (v = 0; v <= VG_M; v = ed_prox(v)) {
        if (sVaga[v].dono >= 0) {
            ed_descarrega(sVaga[v].dono, ED_FIM);
            if (v == VG_M) {
                ms_parque(sVaga[v].dono); /* (BT3_MSAA_VOLTA: para a próxima volta dele, num quadro seguinte) */
            }
            sVaga[v].dono = -1;
        }
    }
    if (sVagaPosta != VG_A) {
        ed_poe(VG_A);
    }
    esquece_estado();
    if (sEdTrilhaN >= 0) {
        sEdTrilhaOk = 1; /* (a sequência pronta para o log) */
        sEdTrilhaN = -1;
    }
}

#ifdef BT3_GS_LOTES
/* (no fim do frame_end, com a lista do quadro ainda viva) as contas do plano para o quadro seguinte: o mesmo laço do
   ed_plano, letra por letra (o teste_lotes_fonte.py confere), escrevendo no sLtPlano */
static void lotes_guarda_plano(const GsQuadro *q) {
    int *ent = sLtPlano.ent, cur = -1, t;
    unsigned char *grande = sLtPlano.grande;
    Ret *ext = sLtPlano.ext;
    uint32_t n;
    if (!sLotes || !sEdRes) {
        sLtPlano.valido = 0;
        return;
    }
    memset(sLtPlano.ent, 0, sizeof(sLtPlano.ent));
    memset(sLtPlano.grande, 0, sizeof(sLtPlano.grande));
    memset(sLtPlano.ext, 0, sizeof(sLtPlano.ext));
    for (n = 0; n < q->drawCount; n++) {
        const GsDraw *d = &q->draws[n];
        int x0, y0, x1, y1;
        t = d->target;
        if (t < 0 || t >= q->targetCount || t >= MAX_TARGETS) {
            continue;
        }
        if (d->native != 0) {
            if (d->native == 1 || d->native == 3 || d->native == 4 || d->native == 6 || d->native == 7 || d->native >= 100) {
                grande[t] = 1; /* (as nativas e o filme entram no alvo e pedem a vaga grande) */
                ent[t] += t != cur;
                cur = t;
            }
            continue;
        }
        if (d->vu && sVuIni[n] == ~0u) {
            continue;
        }
        ent[t] += t != cur;
        cur = t;
        if (!sPipes[d->pipeline].fx && (sPipes[d->pipeline].zwrite || sPipes[d->pipeline].ztst != 1)) {
            grande[t] = 1;
        }
        x0 = d->scissor[0];
        y0 = d->scissor[1];
        x1 = d->scissor[0] + d->scissor[2];
        y1 = d->scissor[1] + d->scissor[3];
        esc_prende(&x0, &y0, &x1, &y1, sAreaW, sAreaH);
        if (x1 > x0 && y1 > y0) {
            ret_une(&ext[t], 0, 0, esc_px(x1, sEscN, sEscD), esc_px(y1, sEscN, sEscD));
        }
    }
    sLtPlano.alvos = q->targetCount < MAX_TARGETS ? q->targetCount : MAX_TARGETS;
    sLtPlano.valido = 1;
}

/* o alvo t sai da pequena prevista para a B: o que ela tem vai para a textura, e a próxima entrada (pela B, com a volta)
   o traz; *cur = -1 força essa entrada */
static void lotes_rebaixa(int t, int *cur) {
    int v = sVagaDe[t];
    if (sResidente == t) {
        ed_sai();
    }
    if (sVaga[v].dono == t) {
        ed_descarrega(t, ED_DESPEJO);
        sVaga[v].dono = -1;
    }
    sVagaDe[t] = VG_B;
    *cur = -1;
    sLt.rebaixados++;
}

/* (no laço, antes da entrada de um desenho comum) o desenho cabe na pequena prevista do alvo? A regra do ed_plano: vaga
   grande para z (não efeito) e a tesoura presa na área até a largura e a altura da vaga; e, se a volta vai trazer o
   conteúdo, ele também */
static void lotes_vaga(const GsDraw *d, int *cur) {
    int t = d->target, v, x0, y0, x1, y1;
    const Vaga *g;
    if (!sLotes || !sEdRes || t < 0 || t >= MAX_TARGETS || sVagaDe[t] < VG_P0) {
        return;
    }
    v = sVagaDe[t];
    g = &sVaga[v];
    if (!sPipes[d->pipeline].fx && (sPipes[d->pipeline].zwrite || sPipes[d->pipeline].ztst != 1)) {
        lotes_rebaixa(t, cur);
        return;
    }
    x0 = d->scissor[0];
    y0 = d->scissor[1];
    x1 = d->scissor[0] + d->scissor[2];
    y1 = d->scissor[1] + d->scissor[3];
    esc_prende(&x0, &y0, &x1, &y1, sAreaW, sAreaH);
    if (x1 > x0 && y1 > y0 && (esc_px(x1, sEscN, sEscD) > g->w || esc_px(y1, sEscN, sEscD) > g->h)) {
        lotes_rebaixa(t, cur);
        return;
    }
    if (g->dono != t && sQ->targets[t].cleared && sAlvoD[t].conteudo.x1 > sAlvoD[t].conteudo.x0 &&
        (sAlvoD[t].conteudo.x1 > g->w || sAlvoD[t].conteudo.y1 > g->h)) {
        lotes_rebaixa(t, cur);
    }
}

/* (no nat_entra) as nativas e o filme pedem a vaga grande */
static void lotes_grande(int t, int *cur) {
    if (sLotes && sEdRes && t >= 0 && t < MAX_TARGETS && sVagaDe[t] >= VG_P0) {
        lotes_rebaixa(t, cur);
        sLt.rebaixadosNativa++;
    }
}
#define LOTES_VAGA(d, cur) lotes_vaga(d, cur)
#define LOTES_GRANDE(t, cur) lotes_grande(t, cur)
#define LOTES_GUARDA(q) lotes_guarda_plano(q)
#else
#define LOTES_VAGA(d, cur) ((void)0)
#define LOTES_GRANDE(t, cur) ((void)0)
#define LOTES_GUARDA(q) ((void)0)
#endif

/* (no init, depois do autoteste da profundidade) a chave: a B na base 2T; recusada sem a profundidade por alvo (BT3_Z=0,
   em que cada entrada zera a profundidade) ou quando A, a profundidade e B não cabem (a escala 2) */
static void ed_init(UINT tilesCor) {
    D3DSURFACE_PARAMETERS sp;
    UINT baseB = 2 * tilesCor;
    if (env_num("BT3_EDRAM_RESIDENTE", 1) == 0) { /* ligada por padrão desde a rodada de 23/10 (a imagem igual, 3,35 ms) */
        return;
    }
    if (sProfBase != tilesCor) {
        baseB = tilesCor; /* (BT3_MSAA pedida e recusada no msaa_init: a profundidade ficou em 2T, B vai para T) */
    }
    if (sMsaa == 1) {
        /* (BT3_MSAA) A na base 0 e B logo depois, as duas dentro dos tiles da cor de 2 amostras (M); a profundidade de 1 e
           de 2 amostras depois de M; as pequenas depois da de 2 amostras */
        if (2 * tilesCor > sMsTilesCor || sMsTilesCor + sMsTilesProf > EDRAM_TILES) {
            Diario_Escrever("gs_d3d: BT3_EDRAM_RESIDENTE=1 recusada com BT3_MSAA=2: A e B (%u tiles cada) não cabem na cor de 2 "
                            "amostras (%u) ou ela e a profundidade passam dos %u; fica o caminho de antes", tilesCor,
                            sMsTilesCor, (unsigned)EDRAM_TILES);
            return;
        }
        baseB = tilesCor;
    }
    if (sModoZ == 0) {
        Diario_Escrever("gs_d3d: BT3_EDRAM_RESIDENTE=1 recusada: a profundidade por alvo está desligada (BT3_Z=0 ou o autoteste); "
                        "fica o caminho de antes");
        return;
    }
    if (3 * tilesCor > EDRAM_TILES) {
        Diario_Escrever("gs_d3d: BT3_EDRAM_RESIDENTE=1 recusada: A, a profundidade e B de %u tiles cada passam dos %u (alvo "
                        "%dx%d); fica o caminho de antes", tilesCor, (unsigned)EDRAM_TILES, sAlvoW, sAlvoH);
        return;
    }
    memset(&sp, 0, sizeof(sp));
    sp.Base = baseB;
    if (FAILED(sDev->CreateRenderTarget(sAlvoW, sAlvoH, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &sVaga[VG_B].cor, &sp))) {
        Diario_Escrever("gs_d3d: ERRO: BT3_EDRAM_RESIDENTE=1: a vaga B não foi criada; fica o caminho de antes");
        sVaga[VG_B].cor = NULL;
        return;
    }
    sVaga[VG_A].cor = sEdramCor;
    sVaga[VG_A].base = 0;
    sVaga[VG_B].base = baseB;
    sVaga[VG_A].w = sVaga[VG_B].w = sAlvoW;
    sVaga[VG_A].h = sVaga[VG_B].h = sAlvoH;
    sVaga[VG_A].tiles = sVaga[VG_B].tiles = tilesCor;
    sVaga[VG_A].dono = sVaga[VG_B].dono = -1;
    sEdPool = 3 * tilesCor;
    if (sMsaa == 1) {
        sVaga[VG_M].cor = sMsCor;
        sVaga[VG_M].base = 0;
        sVaga[VG_M].w = sAlvoW;
        sVaga[VG_M].h = sAlvoH;
        sVaga[VG_M].tiles = sMsTilesCor;
        sVaga[VG_M].dono = -1;
        sEdPool = sMsTilesCor + sMsTilesProf;
        sMsZFim = sMsTilesCor + sMsTilesProf;
        Diario_Escrever("gs_d3d: EDRAM residente com BT3_MSAA=2: M (a cor de 2 amostras) na base 0 com %u tiles, A na base 0 e B "
                        "na base %u dentro dela (quem entra numa despeja a outra), a profundidade de 1 e de 2 amostras na base "
                        "%u, as pequenas de %u a %u (%u tiles)", sMsTilesCor, baseB, sMsTilesCor,
                        sMsVagas ? sMsTilesCor : sEdPool, (unsigned)EDRAM_TILES,
                        (unsigned)EDRAM_TILES - (sMsVagas ? sMsTilesCor : sEdPool));
        if (sMsVagas) {
            Diario_Escrever("gs_d3d: BT3_MSAA_VAGAS=1: nos quadros com o alvo com MSAA, as pequenas moram sobre a profundidade "
                            "(de %u a %u) e A fica só para quem precisa da vaga grande; a pequena que entra com a profundidade na "
                            "EDRAM a manda para a textura do dono, e a profundidade que volta despeja as pequenas de cima dela",
                            sMsTilesCor, sMsZFim);
        }
    }
    sEdRes = 1;
    sEdSabota = sAutotestes && env_num("BT3_EDRAM_SABOTA", 0) != 0;
    if (sEdSabota) {
        Diario_Escrever("gs_d3d: BT3_EDRAM_SABOTA=1: o alvo posto lido pelo desenho seguinte fica sem Resolve (o erro de 23/10), "
                        "para o contador \"alvo lido sem Resolve\" acusar; a imagem sai errada");
    }
    Diario_Escrever("gs_d3d: EDRAM residente (BT3_EDRAM_RESIDENTE=1): A na base 0, a profundidade na base %u e B na base %u, "
                    "%dx%d e %u tiles cada; as pequenas de %u a %u (%u tiles), até %d por quadro",
                    sProfBase, baseB, sAlvoW, sAlvoH, tilesCor, sEdPool, (unsigned)EDRAM_TILES,
                    (unsigned)EDRAM_TILES - sEdPool, VAGAS_MAX - VG_P0);
}

/* (no log do trecho) */
static void ed_log(unsigned t) {
    unsigned tot = 0;
    int k;
    if (!sEdRes) {
        return;
    }
    t = t != 0 ? t : 1;
    for (k = 0; k < ED_N; k++) {
        tot += sEd.desc[k];
    }
    Diario_Escrever("gs_d3d:   EDRAM residente, por quadro: %.1f entradas (%.1f sem limpeza nem volta, %.1f com, %.1f pela B, %.1f "
                    "despejos da B); %.1f saídas sem Resolve (de %.1f, %.1f com desenho, as que antes resolveriam); Resolves "
                    "%.1f (leitura %.1f, DATE %.1f, fonte do DATE %.1f, despejo %.1f, fim %.1f; %.0f mil pixels), evitados "
                    "%.1f; tiles em uso até %u de %u (%u pequenas); no trecho, pequena com z %u, leituras do próprio alvo %u, fora "
                    "da vaga %u, alvo lido sem Resolve %u (esperados 0)",
                    (double)sEd.entradas / t, (double)sEd.reentradas / t, (double)sEd.primeiras / t, (double)sEd.naB / t,
                    (double)sEd.despejos / t, (double)(sEd.saidas - sEd.desc[ED_FONTE]) / t, (double)sEd.saidas / t,
                    (double)sEd.saidasDesenho / t, (double)tot / t, (double)sEd.desc[ED_LEITURA] / t,
                    (double)sEd.desc[ED_DATE] / t, (double)sEd.desc[ED_FONTE] / t, (double)sEd.desc[ED_DESPEJO] / t,
                    (double)sEd.desc[ED_FIM] / t, sEd.descPx / t / 1000.0, ((double)sEd.saidasDesenho - (double)tot) / t,
                    sEd.tilesMax, (unsigned)EDRAM_TILES, sEd.pequenasMax, sEd.pequenaZ, sEd.lePosta, sEd.foraVaga,
                    sEd.semResolve);
    Diario_Escrever("gs_d3d:   EDRAM residente, plano do último quadro: %s", sEdPlano);
#ifdef BT3_GS_LOTES
    Diario_Escrever("gs_d3d:   lotes, no trecho: %u planos previstos pelo quadro anterior, %u integrais; %u alvos passados da "
                    "pequena prevista para a B (%u por nativa ou filme); DATE: %u marcadores com o próximo perto, %u copiando a "
                    "área inteira", sLt.previstos, sLt.integrais, sLt.rebaixados, sLt.rebaixadosNativa, sLt.dateCurtos,
                    sLt.dateLongos);
    memset(&sLt, 0, sizeof(sLt));
#endif
    if (sEdTrilhaOk) {
        Diario_Escrever("gs_d3d:   EDRAM residente, sequência do quadro %u (alvo e vaga A, B ou p; + com limpeza e volta; z com a "
                        "profundidade restaurada, Z mantida; ^alvo e motivo: os Resolves, l leitura, d DATE, s saída da fonte do "
                        "DATE, b despejo da B, f fim%s): %s", sEdTrilhaQ,
                        sMsaa ? "; com o MSAA, M a vaga dele, m despejo por ela, k o parque das amostras, z a profundidade que "
                        "sai para uma pequena, x a volta exata" : "", sEdTrilha);
    }
    memset(&sEd, 0, sizeof(sEd));
    sEdTrilhaOk = 0;
}

/* (BT3_MSAA, no log do trecho) os contadores do protótipo, por quadro */
static void ms_log(void) {
    double q = sMsC.quadros != 0 ? (double)sMsC.quadros : 1.0;
    if (sMsaa != 1) {
        return;
    }
    Diario_Escrever("gs_d3d:   MSAA 2x, por quadro: %.2f entradas no alvo com MSAA (%.2f com a volta, que traz a saída anterior: "
                    "%.2f exatas, pelo parque, e as outras pela média); com os alvos residentes, %.2f despejos de A ou B ao "
                    "entrar nele e %.2f dele ao entrar em A ou B; DATE nele %.2f pelo fragmento 0 (%.2f depois de uma volta, "
                    "%.2f depois de uma pela média; %.2f esperaram a entrada nele) e %.2f pela textura (com a média); cópias dos "
                    "ids %.2f pelo fragmento 0 (%.2f depois de uma volta, %.2f depois de uma pela média); a profundidade dele "
                    "restaurada %.2f (modo %d), Resolves da profundidade com a superfície trocada %.2f; no trecho, %u de %u "
                    "quadros sem o alvo com MSAA (sem o fbp ou sem entrada nele: o quadro todo sem MSAA); o do último quadro, "
                    "alvo %d",
                    sMsC.entradas / q, sMsC.voltas / q, sMsC.voltaExata / q, sMsC.despejaAB / q, sMsC.despejaM / q,
                    sMsC.date / q, sMsC.dateVolta / q, sMsC.dateMedia / q, sMsC.dateAdia / q, sMsC.dateTex / q, sMsC.ids / q,
                    sMsC.idsVolta / q, sMsC.idsMedia / q, sMsC.zRest / q, sMsModoZ, sMsC.zTroca / q, sMsC.semAlvo,
                    sMsC.quadros, sMsAlvo);
    Diario_Escrever("gs_d3d:   MSAA 2x, o completo, por quadro: a volta exata (BT3_MSAA_VOLTA=%d) com %.2f parques (%.0f mil "
                    "amostras); as vagas (BT3_MSAA_VAGAS=%d): a profundidade saiu %.2f vezes para uma pequena entrar e %.2f "
                    "pequenas saíram para ela voltar; o contorno (BT3_MSAA_CONTORNO=%d): %.2f cópias dos ids do fragmento 1, "
                    "%.2f contornos por amostra; %.1f desenhos de arte 2D sem MSAA (BT3_MSAA_2D=%d); %.1f desenhos com o alfa "
                    "para cobertura (BT3_MSAA_A2C=%d)",
                    sMsVoltaX, sMsC.parques / q, sMsC.parquePx / q / 1000.0, sMsVagas, sMsC.zSai / q, sMsC.pequenaSai / q,
                    sMsContorno, sMsC.ids1 / q, sMsC.contorno2 / q, sMsC.des2d / q, sMs2d, sMsC.a2c / q, sMsA2c);
    memset(&sMsC, 0, sizeof(sMsC));
}

/* Põe o alvo i na EDRAM: limpa a cor (0) e, se ele já tinha conteúdo, desenha a textura dele de volta por cima.
   A profundidade (usaZ: algum desenho desta visita testa ou escreve z): se a da EDRAM já é a dele, fica; senão a do
   dono anterior volta para a textura dele, a EDRAM é limpa (0, como o gs_gl.c limpa um alvo novo) e a dele volta da
   textura. Uma visita sem z não toca na profundidade. Com BT3_Z=0 (sModoZ 0), o de antes: tudo limpo a cada entrada. */
static void entra_na_edram(int i, int usaZ) {
    CadeiaEscopo ca(-1, CA_EDRAM);
    Alvo *a = &sAlvoD[i];
    D3DVIEWPORT9 vp = {0, 0, sAlvoW, sAlvoH, 0.0f, 1.0f};
    DWORD limpa = D3DCLEAR_TARGET;
    int poeZ = 0, ms = i == sMsAlvo, exata = 0; /* (BT3_MSAA: sem a chave, sMsAlvo é sempre -1) */
    if (sEdRes) {
        entra_res(i, usaZ); /* (720p, BT3_EDRAM_RESIDENTE) */
        return;
    }
    sai_da_edram();
    if (!sQ->targets[i].cleared && sZDono == i) {
        sZDono = -1; /* (novo para o jogo: o que a EDRAM tem dele não vale) */
        sSujoZ.x0 = sSujoZ.x1 = 0;
    }
    if (sModoZ == 0) {
        limpa |= D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL;
    } else if (usaZ) {
        sConta.zVisitas++;
        sConta.zSemTex += sProfD[i].tex == NULL;
        if (sZDono == i) {
            sConta.zMantida++;
        } else {
            prof_entrega();
            limpa |= D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL;
            poeZ = 1;
        }
    }
    tempo_poe(T_COR_ENTRA);
    if (sComumGpu && sTempo.quadro) sComumApi[C_ALVO]++;
    sDev->SetRenderTarget(0, ms ? sMsCor : sEdramCor); /* (BT3_MSAA: o alvo com MSAA nas de 2 amostras) */
    sDev->SetDepthStencilSurface(ms ? sMsProf : sEdramProf);
    if (sMsaa) {
        sCorPosta = ms ? sMsCor : sEdramCor;
        sProfPosta = ms ? sMsProf : sEdramProf;
        sProfCorPosta = ms ? sMsProfCor : sEdramProfCor;
        sMsC.entradas += ms;
        if (ms && sQ->targets[i].cleared && a->conteudo.x1 > a->conteudo.x0 && a->tex != NULL) {
            sMsVolta = 1;
            sMsC.voltas++;
        }
    }
    sDev->SetViewport(&vp);
    sDev->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
    sDev->SetRenderState(D3DRS_COLORWRITEENABLE, D3DCOLORWRITEENABLE_ALL);
    sDev->SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
    if (!(sOtim & OT_LIMPA) || !limpa_fora(a, sQ->targets[i].cleared, limpa, sAlvoW, sAlvoH)) { /* (720p, retomada) */
        if (sComumGpu && sTempo.quadro) sComumApi[C_LIMPA]++;
        sDev->Clear(0, NULL, limpa, 0x00000000, 0.0f, 0);
    }
    if (!sQ->targets[i].cleared) {
        a->conteudo.x0 = a->conteudo.x1 = 0; /* novo para o jogo: começa limpo */
        sProfD[i].conteudo.x0 = sProfD[i].conteudo.x1 = 0;
    } else {
        if (a->conteudo.x1 > a->conteudo.x0 && a->tex != NULL) {
            Ret r = a->conteudo;
            tempo_poe(T_COR_VOLTA); /* (720p, etapa 2: a volta da cor separada da limpeza na medição) */
            if (ms) {
                exata = ms_volta(i, &r); /* (BT3_MSAA_VOLTA: as amostras cruas do parque; sem ele, a média, como antes) */
            }
            if (!exata) {
                copia(a->tex, sAlvoW, sAlvoH, (float)r.x0, (float)r.y0, (float)r.x1, (float)r.y1, (float)r.x0 / sAlvoW,
                      (float)r.y0 / sAlvoH, (float)r.x1 / sAlvoW, (float)r.y1 / sAlvoH, 0);
            }
            sConta.restauros++;
            sConta.corRestPx += (double)(r.x1 - r.x0) * (r.y1 - r.y0);
        }
        if (poeZ && sProfD[i].tex != NULL && sProfD[i].conteudo.x1 > sProfD[i].conteudo.x0) {
            LARGE_INTEGER t;
            Ret r = sProfD[i].conteudo;
            diagnostico_inicio(&t);
            tempo_poe(T_PROF);
            prof_poe(&sProfD[i], &r, ms ? sMsModoZ : sModoZ);
            sConta.zRest++;
            sMsC.zRest += ms;
            sConta.zRestPx += (double)(r.x1 - r.x0) * (r.y1 - r.y0);
            sConta.msZQuadro += diagnostico_ms(&t);
        }
    }
    if (poeZ) {
        sZDono = i;
    }
    if (ms) {
        /* (BT3_MSAA) a volta deste alvo: pelo parque (exata) ou pela média; sem conteúdo, nada a guardar ainda */
        int volta = sQ->targets[i].cleared && a->conteudo.x1 > a->conteudo.x0 && a->tex != NULL;
        sMsC.voltaExata += exata;
        sMsConteudoMedia = !volta ? 0 : exata ? sMsUltMedia : sMsTexMedia[i];
        sMsVoltaMedia |= sMsConteudoMedia;
        sMsMudou = volta && !exata;
        if (!volta) {
            sMsTexMedia[i] = 0;
        }
    }
    esquece_estado();
    sResidente = i;
    sSujo.x0 = sSujo.x1 = 0;
    sConta.trocas++;
    if (sMsDatePend >= 0) {
        ms_date_adiado(i); /* (BT3_MSAA_VOLTA) */
    }
}

/* ---- profundidade: o autoteste do boot (F5, etapa 7) -------------------------------------------------------- */

/* Quantas palavras de a e b são iguais: inteiras, sem o byte baixo e sem o alto (qual dos dois é o stencil na memória
   não importa aqui: o modo 2 não restaura o stencil); nz: quantas de a não são zero (o padrão foi mesmo escrito). */
static void prof_compara(D3DTexture *a, D3DTexture *b, unsigned c[5]) {
    const TexXg *xa = (const TexXg *)a, *xb = (const TexXg *)b; /* (do prof_cria, pelo XG; quem chama parou a GPU) */
    unsigned n, k;
    c[0] = c[1] = c[2] = c[3] = c[4] = 0;
    n = xa->pitch / 4 * sAlvoH;
    c[4] = n;
    for (k = 0; k < n; k++) {
        unsigned x = ((const unsigned *)xa->dados)[k], y = ((const unsigned *)xb->dados)[k];
        c[0] += x == y;
        c[1] += (x & 0xFFFFFF00u) == (y & 0xFFFFFF00u);
        c[2] += (x & 0x00FFFFFFu) == (y & 0x00FFFFFFu);
        c[3] += x != 0;
    }
}

/* o tempo da GPU de `vezes` chamadas de f (com a GPU parada antes e depois), em ms por chamada */
static double prof_cronometra(void (*f)(void *), void *ctx, int vezes) {
    if (!gX360Log) return 0.0;
    LARGE_INTEGER t;
    int k;
    sDev->BlockUntilIdle();
    QueryPerformanceCounter(&t);
    for (k = 0; k < vezes; k++) {
        f(ctx);
    }
    sDev->BlockUntilIdle();
    return ms_desde(&t) / vezes;
}
static Ret sInteiro = {0, 0, GS_W, GS_H}; /* um alvo inteiro (area_init) */
static void cr_zres(void *z) { prof_tira((Prof *)z, &sInteiro); }
static void cr_zcor(void *z) { prof_poe((Prof *)z, &sInteiro, 1); }
static void cr_zprof(void *z) { prof_poe((Prof *)z, &sInteiro, 2); }
static void cr_corres(void *t) {
    D3DRECT fonte = {0, 0, sAlvoW, sAlvoH};
    D3DPOINT destino = {0, 0};
    if (sComumGpu && sTempo.quadro) sComumApi[C_RESOLVE]++;
    sDev->Resolve(D3DRESOLVE_RENDERTARGET0, &fonte, (D3DTexture *)t, &destino, 0, 0, NULL, 0.0f, 0, NULL);
}
static void cr_correst(void *t) {
    copia((D3DTexture *)t, sAlvoW, sAlvoH, 0.0f, 0.0f, (float)sAlvoW, (float)sAlvoH, 0.0f, 0.0f, 1.0f, 1.0f, 0);
}

/* Antes do primeiro quadro: um padrão de bits qualquer (pseudoaleatório, sem período de 40 nem de 80 colunas) é
   escrito como cor na profundidade da EDRAM e resolvido (A); a EDRAM é limpa, A volta por um modo e é resolvida de
   novo (B); A e B têm de ser iguais. O controle (B sem restauro, tudo zero) tem de dar diferente: prova que a
   comparação acusa. Mede também a GPU do restauro e do resolve de um alvo inteiro, de cor e de profundidade. Escolhe
   o modo: BT3_Z=0 desliga (a profundidade volta zerada, como antes), 1 ou 2 força; sem ele, o 1 se for exato em todos
   os bits, senão o 2 se for exato na profundidade, senão desligado com ERRO. */
static void prof_autoteste(void) {
    D3DVIEWPORT9 vp = {0, 0, sAlvoW, sAlvoH, 0.0f, 1.0f}, vpz = {0, 0, sAlvoWZ, sAlvoH, 0.0f, 1.0f};
    const char *pedido = getenv("BT3_Z");
    int forcado = pedido != NULL && *pedido != '\0' ? atoi(pedido) : -1, modo, exato[3] = {0, 0, 0};
    unsigned c[3][5], ctl[5], total, x = 12345u, k;
    D3DTexture *pad = NULL;
    D3DLOCKED_RECT r;
    Prof za, zb;
    double ms[3] = {0, 0, 0};

    memset(&za, 0, sizeof(za));
    memset(&zb, 0, sizeof(zb));
    memset(c, 0, sizeof(c));
    sModoZ = 0;
    if (forcado == 0) {
        Diario_Escrever("gs_d3d: profundidade: desligada (BT3_Z=0): cada alvo volta para a EDRAM com a profundidade zerada");
        return;
    }
    if (sEdramProfCor == NULL || sPsZCor == NULL || sPsZProf == NULL) {
        Diario_Escrever("gs_d3d: ERRO: profundidade: sem a superfície ou os shaders do restauro; desligada");
        return;
    }
    if (!sAutotestes) {
        /* o que o autoteste sempre deu no console: o restauro como cor é exato em todos os bits */
        sModoZ = forcado == 2 ? 2 : 1;
        Diario_Escrever("gs_d3d: autotestes pulados (BT3_AUTOTESTES=0): profundidade modo %d (%s)%s", sModoZ,
                        sModoZ == 1 ? "restauro como cor" : "restauro pelo oDepth", forcado > 0 ? ", forçado por BT3_Z" : "");
        sDev->SetRenderTarget(0, sTela);
        sDev->SetDepthStencilSurface(NULL);
        esquece_estado();
        return;
    }
    gGsD3dEtapa = "autoteste da profundidade";
    Diario_Escrever("gs_d3d: profundidade: autoteste (2 texturas D24S8 de %u KB e o padrão de 256 KB, soltas no fim)",
                    tam_alvo() >> 10);
    if (FAILED(sDev->CreateTexture(256, 256, 1, 0, D3DFMT_LIN_A8B8G8R8, D3DPOOL_DEFAULT, &pad, NULL)) || pad == NULL ||
        !prof_cria(MAX_TARGETS - 1, 0)) {
        Diario_Escrever("gs_d3d: ERRO: profundidade: as texturas do autoteste não foram criadas; desligada");
        if (pad != NULL) pad->Release();
        return;
    }
    za = sProf[MAX_TARGETS - 1];
    sProf[MAX_TARGETS - 1].tex = NULL;
    if (!prof_cria(MAX_TARGETS - 1, 0)) {
        Diario_Escrever("gs_d3d: ERRO: profundidade: as texturas do autoteste não foram criadas; desligada");
        pad->Release();
        xg_libera(za.tex); /* (nunca usada pela GPU) */
        sMem.vivos[CL_PROF] -= tam_alvo();
        sMem.nVivos[CL_PROF]--;
        return;
    }
    zb = sProf[MAX_TARGETS - 1];
    memset(&sProf[MAX_TARGETS - 1], 0, sizeof(Prof));
    if (SUCCEEDED(pad->LockRect(0, &r, NULL, 0))) {
        for (k = 0; k < 256u * (unsigned)r.Pitch / 4; k++) {
            x = x * 1664525u + 1013904223u;
            ((unsigned *)r.pBits)[k] = x ^ (x >> 16);
        }
        pad->UnlockRect(0);
    }
    for (modo = 0; modo <= 2; modo++) { /* (o 0 é o controle: sem restauro) */
        /* o padrão como cor na profundidade da EDRAM (uns 4 x 4 pixels por texel, os 13 tiles) e resolvido em A */
        sDev->SetDepthStencilSurface(NULL);
        if (sComumGpu && sTempo.quadro) sComumApi[C_ALVO]++;
        sDev->SetRenderTarget(0, sEdramProfCor);
        sDev->SetViewport(&vpz);
        copia(pad, sAlvoWZ, sAlvoH, 0.0f, 0.0f, (float)sAlvoWZ, (float)sAlvoH, 0.0f, 0.0f, 1.0f, 1.0f, 0);
        if (sComumGpu && sTempo.quadro) sComumApi[C_TEX]++;
        sDev->SetTexture(0, NULL);
        if (sComumGpu && sTempo.quadro) sComumApi[C_ALVO]++;
        sDev->SetRenderTarget(0, sEdramCor);
        sDev->SetDepthStencilSurface(sEdramProf);
        sDev->SetViewport(&vp);
        prof_tira(&za, &sInteiro);
        sDev->SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
        if (sComumGpu && sTempo.quadro) sComumApi[C_LIMPA]++;
        sDev->Clear(0, NULL, D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL, 0, 0.0f, 0);
        if (modo != 0) {
            prof_poe(&za, &sInteiro, modo);
        }
        prof_tira(&zb, &sInteiro);
        sDev->BlockUntilIdle();
        prof_compara(za.tex, zb.tex, modo == 0 ? ctl : c[modo]);
    }
    total = (unsigned)sAlvoW * (unsigned)sAlvoH;
    exato[1] = c[1][0] == total && c[1][4] == total;
    exato[2] = c[2][1] == total || c[2][2] == total;
    Diario_Escrever("gs_d3d: profundidade: autoteste com %u pixels, %u do padrão não nulos; controle sem restauro: %u iguais "
                    "(tem de ser perto de 0); modo 1 (como cor): %u iguais, %u sem o byte baixo, %u sem o alto; modo 2 "
                    "(oDepth): %u iguais, %u sem o byte baixo, %u sem o alto",
                    total, ctl[3], ctl[0], c[1][0], c[1][1], c[1][2], c[2][0], c[2][1], c[2][2]);
    /* o tempo da GPU, um alvo inteiro (sAlvoW x sAlvoH) por chamada, 8 vezes */
    sMsZRes = prof_cronometra(cr_zres, &za, 8);
    ms[1] = prof_cronometra(cr_zcor, &za, 8);
    ms[2] = prof_cronometra(cr_zprof, &za, 8);
    /* a cor, com a EDRAM e o sDate zerados (o sDate continua zerado, como foi criado) */
    if (sComumGpu && sTempo.quadro) sComumApi[C_TEX]++;
    sDev->SetTexture(0, NULL);
    sDev->SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
    sDev->SetRenderState(D3DRS_COLORWRITEENABLE, D3DCOLORWRITEENABLE_ALL);
    if (sComumGpu && sTempo.quadro) sComumApi[C_LIMPA]++;
    sDev->Clear(0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL, 0, 0.0f, 0);
    sMsCorRes = prof_cronometra(cr_corres, sDate, 8);
    sMsCorRest = prof_cronometra(cr_correst, sDate, 8);
    if (sComumGpu && sTempo.quadro) sComumApi[C_TEX]++;
    sDev->SetTexture(0, NULL);
    sDev->BlockUntilIdle();
    if (forcado == 1 || forcado == 2) {
        modo = forcado;
    } else {
        modo = exato[1] && ctl[0] < total / 2 ? 1 : exato[2] && ctl[0] < total / 2 ? 2 : 0;
    }
    sModoZ = modo;
    sMsZRest = modo != 0 ? ms[modo] : 0.0;
    Diario_Escrever("gs_d3d: profundidade: GPU por alvo inteiro (%d x %d): resolve %.3f ms, restauro como cor %.3f ms, "
                    "pelo oDepth %.3f ms; a cor: resolve %.3f ms, restauro %.3f ms", sAlvoW, sAlvoH, sMsZRes, ms[1], ms[2],
                    sMsCorRes, sMsCorRest);
    Diario_Escrever("gs_d3d: profundidade: %s modo %d (%s)%s; EDRAM sem tile a mais (a cor vista na base da profundidade); "
                    "RAM: %u KB por alvo que escreve z, criada só para esses", forcado > 0 ? "forçado o" : "escolhido o", modo,
                    modo == 1 ? "restauro como cor" : modo == 2 ? "restauro pelo oDepth" : "desligada",
                    modo == 0 && forcado != 0 ? ": ERRO: nenhum modo exato, a profundidade volta zerada como antes" : "",
                    tam_alvo() >> 10);
    za.cor->BlockUntilNotBusy();
    zb.cor->BlockUntilNotBusy();
    za.tex->BlockUntilNotBusy(); /* (o Release do D3D esperava a GPU; o recurso do XG espera aqui) */
    zb.tex->BlockUntilNotBusy();
    xg_libera(za.tex);
    xg_libera(zb.tex);
    pad->Release();
    sMem.vivos[CL_PROF] -= 2 * tam_alvo();
    sMem.nVivos[CL_PROF] -= 2;
    if (sComumGpu && sTempo.quadro) sComumApi[C_ALVO]++;
    sDev->SetRenderTarget(0, sTela);
    sDev->SetDepthStencilSurface(NULL);
    esquece_estado();
    gGsD3dEtapa = "antes do primeiro quadro";
}

/* ---- init ---------------------------------------------------------------------------------------------------- */

static DWORD sCorFundo = 0xFF010101; /* BT3_COR_FUNDO: a limpeza da tela fora da imagem (as barras do 4:3) */

static unsigned env_num(const char *nome, unsigned padrao) {
    const char *v = getenv(nome);
    return v != NULL && *v != '\0' ? (unsigned)strtoul(v, NULL, 0) : padrao;
}

/* (F5, etapa 8, 720p, etapas 2 e 3) A área dos alvos (BT3_ALVO_AREA=LxA, pixels do GS) e a escala (BT3_ESCALA: 1, 1.5 ou
   2; na retomada também 1.25, 1.33 e 1.6, com a área em que a escala dá inteiro: 640x512, 648x456 e 640x460; na F8 a 1.4,
   com 640x480, docs/x360/plano/F8/09-escala.md), pelas regras do escala.h. Sem as chaves, 1024 x 1024 na escala 1, o de antes, sem linha no log; uma chave recusada
   diz o motivo e fica no padrão (a escala em 1: uma área que não cabe na EDRAM na escala pedida, e a de 1024 x 1024 com
   qualquer escala maior que 1). Um desenho além da área é cortado e contado (corte_conta), nunca desenhado num alvo
   maior: o par da EDRAM e as texturas têm um tamanho só. No começo do init, antes de qualquer alvo. */
static void area_init(void) {
    const char *a = getenv("BT3_ALVO_AREA"), *e = getenv("BT3_ESCALA"), *erroA = NULL, *erroE = NULL;
    int w = GS_W, h = GS_H, num = 1, den = 1;
    EscArea ar;
    /* o padrão desde 30/10 (09-escala.md e 10-msaa.md, decisão do mantenedor): a 1,4 na área de 640 x 480 (896 x 672 na EDRAM),
       com o MSAA 2x, que cabe junto com a profundidade de 2 amostras (1.008 + 1.008 tiles); de 23/10 a 30/10 foi a 1,33 em
       648 x 456. BT3_ESCALA=1 e BT3_ALVO_AREA=1024x1024 voltam ao de antes da F5 */
    if (a == NULL) {
        a = "640x480";
    }
    if (e == NULL) {
        e = "1.4";
    }
    if (e != NULL && *e != '\0' && !esc_le_escala(e, &num, &den)) {
        Diario_Escrever("gs_d3d: BT3_ESCALA=%s recusada (1, 1.25, 1.33, 1.4, 1.5, 1.6 ou 2); fica 1", e);
        num = den = 1;
    }
    if (a != NULL && *a != '\0') {
        if (!esc_le_area(a, &w, &h)) {
            erroA = "não é LxA";
        } else if ((erroA = esc_monta(&ar, w, h, num, den)) != NULL && num != den && esc_monta(&ar, w, h, 1, 1) == NULL) {
            erroE = erroA; /* (a área vale na escala 1: quem não cabe é a escala) */
            erroA = NULL;
        }
        if (erroA != NULL) {
            Diario_Escrever("gs_d3d: BT3_ALVO_AREA=%s recusada: %s; fica %dx%d", a, erroA, GS_W, GS_H);
            w = GS_W;
            h = GS_H;
        }
    }
    if (erroE == NULL && num != den) {
        erroE = esc_monta(&ar, w, h, num, den); /* (sem a área, ou com ela recusada: 1024 x 1024, que nenhuma escala maior cabe) */
    }
    if (erroE != NULL) {
        Diario_Escrever("gs_d3d: BT3_ESCALA=%s recusada com a área de %dx%d: %s; fica 1", e, w, h, erroE);
        num = den = 1;
    }
    if (esc_monta(&ar, w, h, num, den) != NULL) { /* (o padrão sempre passa: o teste_escala.c prova) */
        ar.w = ar.sw = GS_W;
        ar.h = ar.sh = GS_H;
        ar.num = ar.den = 1;
        ar.swz = (GS_W + 79) / 80 * 80;
    }
    sAreaW = ar.w;
    sAreaH = ar.h;
    sEscN = ar.num;
    sEscD = ar.den;
    sEscF = (float)sEscN / (float)sEscD; /* (1, 1,5 e 2 exatos, como o meios * 0,5 de antes) */
    sAlvoW = ar.sw;
    sAlvoH = ar.sh;
    sAlvoWZ = ar.swz;
    /* (retomada) a cópia dos ids em múltiplos de 8, a exigência do Resolve: 640 x 448 na escala 1,6 é 1024 x 717 (720), na
       1,33 853 x 597 (856 x 600); nas escalas 1, 1,5 e 2 já são múltiplos de 8 (os tamanhos de antes) */
    sIdsW = (esc_px(IDS_W, sEscN, sEscD) + 7) & ~7;
    sIdsH = (esc_px(IDS_H, sEscN, sEscD) + 7) & ~7;
    sTamAlvo = 0;
    sInteiro.x0 = sInteiro.y0 = 0;
    sInteiro.x1 = sAlvoW;
    sInteiro.y1 = sAlvoH;
    if (a != NULL && *a != '\0' && erroA == NULL) {
        Diario_Escrever("gs_d3d: área dos alvos %dx%d do GS (BT3_ALVO_AREA), escala %s: alvos e profundidades de %dx%d, a "
                        "profundidade vista como cor com %d de largura, a cópia dos ids de %dx%d; o que passar da área é "
                        "cortado e contado", sAreaW, sAreaH, esc_nome(sEscN, sEscD), sAlvoW, sAlvoH, sAlvoWZ, sIdsW, sIdsH);
    }
}

/* (720p, etapa 2) a posição no recorte dos vs_gs e vs_vu* (o c14 de gs_d3d.hlsl): 2 / largura e 2 / altura do alvo em pixels
   do GS. Só ela escreve o c14 dos vertex shaders; posta no init e no começo de cada quadro. (etapa 3) A área em pixels do
   GS, não o alvo em pixels de saída: a viewport (o alvo inteiro, sAlvoW x sAlvoH) leva a posição à escala. */
static void recorte_poe(void) {
    float c[4] = {2.0f / sAreaW, 2.0f / sAreaH, 0.0f, 0.0f};
    sDev->SetVertexShaderConstantF(14, c, 1);
}

/* Os ajustes da memória (o único lugar com os valores), os buffers fixos do gs_draw.c e uma calibração: o que o
   dwAvailPhys mede ao criar texturas pequenas e médias contra o que tam_tex conta (o alinhamento real); desde a etapa 2 do
   degrau 2, pelo mesmo caminho das texturas do jogo (xg_cria). */
static void mem_init(void) {
    static const UINT lado[2] = {8, 256};
    static const int quantas[2] = {64, 16};
    static TexXg *teste[64];
    int k, i;
    sMem.pisoMb = env_num("BT3_MEM_PISO_MB", 32);
    sMem.texTetoMb = env_num("BT3_MEM_TEX_MB", 128);
    sMem.folga = sMem.pisoMb * MB / 2;
    /* o BT3_GS_THREAD do degrau 1 grava e desenha na mesma thread: o descarte vale (o do PC, com a gravação num lado e o
       desenho no outro, é que não valia) */
    sMem.seguro = getenv("BT3_INTERP") == NULL || atoi(getenv("BT3_INTERP")) == 0;
    /* (com a divisão, os dois jogos de listas do gs_draw.c; sem ela, um) */
    sMem.buffers = (GsDraw_Dividido() ? 2u : 1u) *
                   (MAX_VERTS * (unsigned)sizeof(Vtx) + MAX_VU_VERTS * 48u + MAX_VU_IDX * 4u +
                    MAX_VU_UNIFORMS * (unsigned)sizeof(Vu0Uniform) + MAX_DRAWS * (unsigned)sizeof(GsDraw) +
                    MAX_DRAWS * 8u); /* (a faixa de índices de cada desenho da VU1, gs_draw.c) */
    sCorFundo = (DWORD)env_num("BT3_COR_FUNDO", 0xFF010101u);
    mem_mede();
    Diario_Escrever("gs_d3d: memória: piso %u MB livres (BT3_MEM_PISO_MB), teto das texturas %u MB (BT3_MEM_TEX_MB), "
                    "folga do descarte %u MB, descarte %s; buffers do gs_draw.c %u KB; alvo %u KB; %u MB livres de %u; "
                    "cor de fundo 0x%08X (BT3_COR_FUNDO)", sMem.pisoMb, sMem.texTetoMb, sMem.folga >> 20,
                    sMem.seguro ? "ligado" : "DESLIGADO (BT3_INTERP)", sMem.buffers >> 10,
                    tam_alvo() >> 10, sMem.livres >> 20, sMem.total >> 20, (unsigned)sCorFundo);
    for (k = 0; k < 2; k++) {
        unsigned antes = mem_mede(), depois, feitas = 0;
        for (i = 0; i < quantas[k]; i++) {
            teste[i] = xg_cria(lado[k], lado[k], D3DFMT_LIN_A8B8G8R8);
            feitas += teste[i] != NULL;
        }
        depois = mem_mede();
        for (i = 0; i < quantas[k]; i++) {
            xg_libera((D3DTexture *)teste[i]); /* (nunca usadas pela GPU; NULL não faz nada) */
        }
        Diario_Escrever("gs_d3d: calibração: %u texturas de %ux%u: contadas %u KB, medidas %d KB pelo dwAvailPhys",
                        feitas, lado[k], lado[k], feitas * (tam_tex(lado[k], lado[k]) >> 10), ((int)antes - (int)depois) / 1024);
    }
    sMem.livresMin = 0;
    mem_mede();
}

/* (BT3_VU1_DIRETO) os jogos de buffers da gravação, v vértices e 3v índices cada; 0 sem memória (nada fica) */
static int vu_dir_cria(unsigned v) {
    int k;
    for (k = 0; k < VU_DIR_JOGOS; k++) {
        VuDir *d = &sVd[k];
        d->v = XPhysicalAlloc(v * 48u, MAXULONG_PTR, 0, PAGE_READWRITE | PAGE_WRITECOMBINE);
        d->i = XPhysicalAlloc(v * 3u * 4u, MAXULONG_PTR, 0, PAGE_READWRITE | PAGE_WRITECOMBINE);
        if (d->v == NULL || d->i == NULL) {
            for (; k >= 0; k--) {
                if (sVd[k].v != NULL) XPhysicalFree(sVd[k].v);
                if (sVd[k].i != NULL) XPhysicalFree(sVd[k].i);
                sVd[k].v = sVd[k].i = NULL;
            }
            return 0;
        }
        XGSetVertexBufferHeader(v * 48u, 0, (D3DPOOL)0, 0, &d->vb);
        XGOffsetResourceAddress(&d->vb, d->v);
        XGSetIndexBufferHeader(v * 3u * 4u, 0, D3DFMT_INDEX32, (D3DPOOL)0, 0, &d->ib);
        XGOffsetResourceAddress(&d->ib, d->i);
    }
    sVdN = VU_DIR_JOGOS;
    return 1;
}

/* (BT3_VU1_DIRETO) os ganchos da gravação (gs_draw.c, vu_direto_liga e vu_direto_proximo) e a marca da GPU */
static int vu_jogo(int k, float **verts, uint32_t **idx, uint32_t *capV, uint32_t *capI) {
    if (k < 0 || k >= sVdN) {
        return 0;
    }
    *verts = (float *)sVd[k].v;
    *idx = (uint32_t *)sVd[k].i;
    *capV = sVuCapV;
    *capI = sVuCapI;
    return 1;
}
static uint32_t vu_feito(void) {
    return sVdFeito;
}
static void WINAPI vu_cb(DWORD seq) {
    sVdFeito = (uint32_t)seq;
    __lwsync();
}

/* F5, etapa 6: os pares de buffers da VU1. Sem eles, os desenhos dela são contados como sem espaço. (F5, etapa 8) Com
   BT3_VU1_DIRETO=1 e a divisão, no lugar deles os jogos de buffers em que a gravação grava direto (sem memória, os pares). */
static void vu_init(void) {
    unsigned v = (unsigned)env_num("BT3_VU_VERTS", 65536);
    int i, ok = 1;
    v = v < 1024 ? 1024 : v > (1u << 20) ? (1u << 20) : v;
    if (env_num("BT3_VU1_DIRETO", 1) != 0 && GsDraw_Dividido()) { /* (ligado por padrão desde 23/10, como no gs_draw.c) */
        if (vu_dir_cria(v)) {
            sVuCapV = v;
            sVuCapI = v * 3;
            /* (as listas da VU1 dos dois jogos do gs_draw.c saem: vu_direto_liga) */
            sMem.buffers += VU_DIR_JOGOS * (sVuCapV * 48u + sVuCapI * 4u);
            sMem.buffers -= 2u * (MAX_VU_VERTS * 48u + MAX_VU_IDX * 4u);
            Diario_Escrever("gs_d3d: VU1: %d jogos de buffers em que a gravação grava direto (BT3_VU1_DIRETO=1), %u vértices e "
                            "%u índices cada (%u KB ao todo; BT3_VU_VERTS), sem os pares da cópia", VU_DIR_JOGOS, sVuCapV,
                            sVuCapI, VU_DIR_JOGOS * (sVuCapV * 48u + sVuCapI * 4u) >> 10);
            return;
        }
        Diario_Escrever("gs_d3d: VU1: ERRO: sem memória para os %d jogos de buffers do BT3_VU1_DIRETO (%u vértices); a cópia "
                        "de antes", VU_DIR_JOGOS, v);
    }
    for (i = 0; i < VU_PARES && ok; i++) {
        ok = SUCCEEDED(sDev->CreateVertexBuffer(v * 48, 0, 0, D3DPOOL_DEFAULT, &sVuVb[i], NULL)) &&
             SUCCEEDED(sDev->CreateIndexBuffer(v * 3 * 4, 0, D3DFMT_INDEX32, D3DPOOL_DEFAULT, &sVuIb[i], NULL));
    }
    if (!ok) {
        for (i = 0; i < VU_PARES; i++) {
            if (sVuVb[i] != NULL) sVuVb[i]->Release();
            if (sVuIb[i] != NULL) sVuIb[i]->Release();
            sVuVb[i] = NULL;
            sVuIb[i] = NULL;
        }
        Diario_Escrever("gs_d3d: ERRO: os buffers da VU1 (%u vértices) não foram criados; a VU1 fica de fora", v);
        return;
    }
    sVuCapV = v;
    sVuCapI = v * 3;
    sMem.buffers += VU_PARES * (sVuCapV * 48u + sVuCapI * 4u);
    Diario_Escrever("gs_d3d: VU1: %d pares de buffers das famílias vu0, vu4 e vu6, %u vértices e %u índices cada (%u KB "
                    "ao todo; BT3_VU_VERTS)", VU_PARES, sVuCapV, sVuCapI,
                    VU_PARES * (sVuCapV * 48u + sVuCapI * 4u) >> 10);
}

static void nat_init(void);
static void toon_init(void); /* (pendência 28, BT3_TOON_UNICO) */

/* (F5, etapa 8) Os tempos por passada (BT3_TEMPOS=0 desliga): o relógio (o mftb contra o QueryPerformanceCounter), o
   verificador das marcas (64 marcas seguidas têm de voltar escritas e em ordem; o controle, uma marca a mais que não
   foi posta, tem de ser recusado), o custo de uma marca na GPU e na CPU, e uma tarefa conhecida medida dos dois jeitos:
   a cópia de um alvo inteiro, 8 vezes, entre duas marcas e com a GPU parada antes e depois (prof_cronometra). */
static void tempo_init(void) {
    D3DVIEWPORT9 vp = {0, 0, sAlvoW, sAlvoH, 0.0f, 1.0f};
    LARGE_INTEGER q0, q1;
    unsigned __int64 m0, m1;
    double usGpu, usCpu, msMarcas, msParada;
    int ok, controle;
    unsigned k;
    {
        const char *fino = getenv("BT3_COMUM_GPU");
        const char *e = fino != NULL && atoi(fino) > 0 ? fino : getenv("BT3_CORTES_GPU");
        sComumGpu = fino != NULL && atoi(fino) > 0;
        sCortesGpu = e != NULL && atoi(e) > 0;
        sCortesGpuA = sCortesGpuB = 6960;
        if (e != NULL && atoi(e) != 1) sscanf(e, "%u,%u", &sCortesGpuA, &sCortesGpuB);
    }
    sTempo.ligado = sCortesGpu || env_num("BT3_TEMPOS", 0) != 0;
    if (!sTempo.ligado) {
        Diario_Escrever("gs_d3d: tempos: desligados (BT3_TEMPOS=0)");
        return;
    }
    gGsD3dEtapa = "autoteste dos tempos";
    QueryPerformanceCounter(&q0);
    m0 = __mftb();
    Sleep(20);
    QueryPerformanceCounter(&q1);
    m1 = __mftb();
    sTempo.freq = (double)(m1 - m0) / ((double)(q1.QuadPart - q0.QuadPart) * 1000.0 / (double)sFreq.QuadPart);
    /* 64 marcas seguidas, sem nada entre elas */
    sDev->BlockUntilIdle();
    sTempo.buf = 0;
    sTempo.n[0] = 0;
    sTempo.quadro = 1;
    sTempo.cpu = T_OUTROS;
    sTempo.desde = __mftb();
    m0 = __mftb();
    for (k = 0; k < 64; k++) {
        tempo_marca(T_OUTROS, 0);
    }
    m1 = __mftb();
    sDev->BlockUntilIdle();
    __lwsync();
    sMarcaGpu[64] = 0; /* (o controle: a marca 64 não foi posta) */
    ok = sTempo.n[0] == 64 && tempo_valida(0, 64);
    controle = tempo_valida(0, 65);
    usGpu = ok ? (double)(sMarcaGpu[63] - sMarcaGpu[0]) / 63.0 / sTempo.freq * 1000.0 : 0.0;
    usCpu = (double)(m1 - m0) / 64.0 / sTempo.freq * 1000.0;
    /* a cópia de um alvo inteiro, 8 vezes, entre duas marcas e com a GPU parada (o autoteste da profundidade) */
    if (sComumGpu && sTempo.quadro) sComumApi[C_ALVO]++;
    sDev->SetRenderTarget(0, sEdramCor);
    sDev->SetDepthStencilSurface(sEdramProf);
    sDev->SetViewport(&vp);
    sTempo.n[0] = 0;
    tempo_marca(T_TELA, 0);
    for (k = 0; k < 8; k++) {
        cr_correst(sDate);
    }
    tempo_marca(T_OUTROS, 0);
    sDev->BlockUntilIdle();
    __lwsync();
    msMarcas = tempo_valida(0, 2) ? ((double)(sMarcaGpu[1] - sMarcaGpu[0]) / sTempo.freq - usGpu / 1000.0) / 8.0 : -1.0;
    msParada = prof_cronometra(cr_correst, sDate, 8);
    if (sComumGpu && sTempo.quadro) sComumApi[C_TEX]++;
    sDev->SetTexture(0, NULL);
    if (sComumGpu && sTempo.quadro) sComumApi[C_ALVO]++;
    sDev->SetRenderTarget(0, sTela);
    sDev->SetDepthStencilSurface(NULL);
    esquece_estado();
    sTempo.n[0] = sTempo.n[1] = 0;
    sTempo.estado[0] = sTempo.estado[1] = 0;
    sTempo.quadro = 0;
    sTempo.gpu = -1;
    memset(sTempo.cq, 0, sizeof(sTempo.cq));
    Diario_Escrever("gs_d3d: tempos: BT3_TEMPOS=1; relógio %.3f MHz (mftb contra o QueryPerformanceCounter de %.3f MHz); 64 "
                    "marcas seguidas %s, controle (uma marca a mais, não posta) %s; uma marca custa %.1f us de GPU e %.2f us "
                    "de CPU; a cópia de um alvo inteiro: %.3f ms pelas marcas, %.3f ms com a GPU parada",
                    sTempo.freq / 1000.0, (double)sFreq.QuadPart / 1e6, ok ? "escritas e em ordem" : "ERRADAS",
                    controle ? "ACEITO" : "recusado", usGpu, usCpu, msMarcas, msParada);
    if (!ok || controle || sTempo.freq <= 0.0) {
        Diario_Escrever("gs_d3d: ERRO: tempos: o autoteste das marcas não bateu; os tempos por passada ficam desligados");
        sTempo.ligado = 0;
    }
    gGsD3dEtapa = "antes do primeiro quadro";
}

/* (F8, BT3_MSAA=2) a conta da EDRAM, antes de criar a profundidade de 1 amostra: a cor de 2 amostras na base 0 e a
   profundidade de 2 amostras logo depois têm de caber nos 2.048 tiles; cabendo, a de 1 amostra muda para a mesma base da
   de 2 (as duas nunca valem ao mesmo tempo: a posse é uma só, sZDono). Devolve a base da profundidade de 1 amostra.
   Ligado por padrão desde 30/10 (decisão do mantenedor, 10-msaa.md seções 8 e 9.9); BT3_MSAA=0 desliga. */
static UINT msaa_base(UINT tilesCor) {
    unsigned pedido = env_num("BT3_MSAA", 2);
    if (pedido == 0) {
        return tilesCor;
    }
    if (pedido != 2) {
        Diario_Escrever("gs_d3d: BT3_MSAA=%u recusada (só 2); fica sem MSAA", pedido);
        return tilesCor;
    }
    sMsTilesCor = XGSurfaceSize(sAlvoW, sAlvoH, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_2_SAMPLES);
    sMsTilesProf = XGSurfaceSize(sAlvoW, sAlvoH, D3DFMT_D24S8, D3DMULTISAMPLE_2_SAMPLES);
    if (sMsTilesCor + sMsTilesProf > EDRAM_TILES) {
        Diario_Escrever("gs_d3d: BT3_MSAA=2 recusada: a cor e a profundidade de 2 amostras de %dx%d são %u + %u tiles, mais que "
                        "os %u da EDRAM; fica sem MSAA", sAlvoW, sAlvoH, sMsTilesCor, sMsTilesProf, (unsigned)EDRAM_TILES);
        return tilesCor;
    }
    sMsaa = 2;
    return sMsTilesCor;
}

/* o autoteste da profundidade (prof_autoteste) nas superfícies de 2 amostras, com os Resolves da profundidade pelo
   fragmento frag (0 ou D3DRESOLVE_FRAGMENT1): devolve o modo que ele escolheria, sem mexer no de 1 amostra */
static int ms_autoteste(DWORD frag) {
    D3DSurface *c = sEdramCor, *p = sEdramProf, *pc = sEdramProfCor, *cp = sCorPosta, *pp = sProfPosta, *pcp = sProfCorPosta;
    double zr = sMsZRes, zt = sMsZRest, cr = sMsCorRes, ct = sMsCorRest;
    int modo = sModoZ, m;
    Diario_Escrever("gs_d3d: MSAA 2x: o autoteste da profundidade de novo, nas superfícies de 2 amostras, com os Resolves da "
                    "profundidade pelo fragmento %d (as linhas seguintes; os tempos são da cor e da profundidade de 2 "
                    "amostras):", frag != 0 ? 1 : 0);
    sEdramCor = sCorPosta = sMsCor;
    sEdramProf = sProfPosta = sMsProf;
    sEdramProfCor = sProfCorPosta = sMsProfCor;
    sZFrag = frag;
    prof_autoteste();
    m = sModoZ;
    sZFrag = 0;
    sEdramCor = c;
    sEdramProf = p;
    sEdramProfCor = pc;
    sCorPosta = cp;
    sProfPosta = pp;
    sProfCorPosta = pcp;
    sModoZ = modo;
    sMsZRes = zr;
    sMsZRest = zt;
    sMsCorRes = cr;
    sMsCorRest = ct;
    return m;
}

/* ---- (F8, BT3_MSAA, o MSAA completo) o autoteste das amostras --------------------------------------------------- */

/* quantas palavras de duas texturas do XG do tamanho do alvo são iguais (quem chama parou a GPU) */
static unsigned ms_iguais(const TexXg *a, const TexXg *b, unsigned *total) {
    unsigned n = a->pitch / 4 * (unsigned)sAlvoH, k, c = 0;
    for (k = 0; k < n; k++) {
        c += ((const unsigned *)a->dados)[k] == ((const unsigned *)b->dados)[k];
    }
    *total = n;
    return c;
}
static void ms_poe(D3DSurface *c, int h) {
    D3DVIEWPORT9 vp = {0, 0, (DWORD)sAlvoW, (DWORD)h, 0.0f, 1.0f};
    sDev->SetRenderTarget(0, c);
    sDev->SetDepthStencilSurface(NULL);
    sDev->SetViewport(&vp);
}
static void ms_resolve(DWORD frag, TexXg *t, int h) {
    D3DRECT fonte = {0, 0, sAlvoW, h};
    D3DPOINT destino = {0, 0};
    sDev->SetTexture(0, NULL);
    sDev->Resolve(D3DRESOLVE_RENDERTARGET0 | frag, &fonte, &t->cab, &destino, 0, 0, NULL, 0.0f, 0, NULL);
}
static void cr_parque(void *t) { ms_resolve(0, (TexXg *)t, 2 * sAlvoH); }
static void cr_cru(void *t) {
    copia(&((TexXg *)t)->cab, sAlvoW, 2 * sAlvoH, 0.0f, 0.0f, (float)sAlvoW, (float)(2 * sAlvoH), 0.0f, 0.0f, 1.0f, 1.0f, 0);
    sDev->SetTexture(0, NULL);
}

/* Antes do primeiro quadro, com a EDRAM livre: dois padrões de bits (pseudoaleatórios, um por amostra) vão para a cor de 2
   amostras, cada um pela máscara de um bit de escrita (D3DRS_MULTISAMPLEMASK 0x1111 e 0x2222: o bit 0 e o 1 de cada pixel da
   quadra de 2 x 2); os Resolves pelo fragmento 0 e pelo 1 têm de dar os mesmos bits de cada padrão desenhado com 1 amostra
   (a referência): isso diz a máscara de cada fragmento. Depois a volta crua: o parque pela vista de 1 amostra com o dobro das
   linhas (sMsCru), a cor limpa (o controle: os fragmentos têm de sair diferentes), a volta pela mesma vista e os dois
   fragmentos de novo, que têm de ser os de antes, bit a bit. Mede também a GPU do parque e da volta crua de um alvo inteiro.
   Devolve 1 com a volta crua exata (e sMsMascOk com a máscara achada). */
static int ms_amostras_autoteste(void) {
    TexXg *ref[2] = {NULL, NULL}, *fr[2] = {NULL, NULL}, *g[2] = {NULL, NULL}, *park = sMsParque[0].tex;
    D3DTexture *pad[2] = {NULL, NULL};
    D3DLOCKED_RECT lr;
    unsigned x = 777u, k, j, total = 0, tc = 0, e[2][2] = {{0, 0}, {0, 0}}, ctlRef = 0, ctlFr = 0, ctlVolta = 0, cru[2] = {0, 0};
    unsigned sabota = env_num("BT3_MSAA_SABOTA", 0); /* (1 a volta crua uma linha fora; 2 as duas máscaras iguais) */
    int ok = 1, mapa = -1, cruOk = 0;
    gGsD3dEtapa = "autoteste das amostras do MSAA";
    for (k = 0; k < 2; k++) {
        if (FAILED(sDev->CreateTexture(256, 256, 1, 0, D3DFMT_LIN_A8B8G8R8, D3DPOOL_DEFAULT, &pad[k], NULL)) || pad[k] == NULL) {
            pad[k] = NULL;
            ok = 0;
        }
        ref[k] = xg_cria(sAlvoW, sAlvoH, D3DFMT_A8R8G8B8);
        fr[k] = xg_cria(sAlvoW, sAlvoH, D3DFMT_A8R8G8B8);
        g[k] = xg_cria(sAlvoW, sAlvoH, D3DFMT_A8R8G8B8);
        ok = ok && ref[k] != NULL && fr[k] != NULL && g[k] != NULL;
    }
    if (!ok) {
        Diario_Escrever("gs_d3d: ERRO: MSAA 2x: as texturas do autoteste das amostras não foram criadas");
        goto fim;
    }
    for (k = 0; k < 2; k++) {
        if (SUCCEEDED(pad[k]->LockRect(0, &lr, NULL, 0))) {
            for (j = 0; j < 256u * (unsigned)lr.Pitch / 4; j++) {
                x = x * 1664525u + 1013904223u;
                ((unsigned *)lr.pBits)[j] = x ^ (x >> 16);
            }
            pad[k]->UnlockRect(0);
        }
    }
    sDev->SetRenderState(D3DRS_MULTISAMPLEMASK, 0xFFFFFFFFu);
    /* 1. as referências: cada padrão com 1 amostra (a cor de 1 amostra na mesma base 0) */
    for (k = 0; k < 2; k++) {
        ms_poe(sEdramCor, sAlvoH);
        copia(pad[k], sAlvoW, sAlvoH, 0.0f, 0.0f, (float)sAlvoW, (float)sAlvoH, 0.0f, 0.0f, 1.0f, 1.0f, 0);
        ms_resolve(0, ref[k], sAlvoH);
    }
    /* 2. a cor de 2 amostras com o padrão k pela máscara do bit k, e os dois fragmentos */
    ms_poe(sMsCor, sAlvoH);
    sDev->SetRenderState(D3DRS_COLORWRITEENABLE, D3DCOLORWRITEENABLE_ALL);
    sDev->Clear(0, NULL, D3DCLEAR_TARGET, 0, 0.0f, 0);
    for (k = 0; k < 2; k++) {
        sDev->SetRenderState(D3DRS_MULTISAMPLEMASK, k == 0 || (sabota & 2) ? 0x1111u : 0x2222u);
        copia(pad[k], sAlvoW, sAlvoH, 0.0f, 0.0f, (float)sAlvoW, (float)sAlvoH, 0.0f, 0.0f, 1.0f, 1.0f, 0);
    }
    sDev->SetRenderState(D3DRS_MULTISAMPLEMASK, 0xFFFFFFFFu);
    ms_resolve(D3DRESOLVE_FRAGMENT0, fr[0], sAlvoH);
    ms_resolve(D3DRESOLVE_FRAGMENT1, fr[1], sAlvoH);
    /* 3. a volta crua, com o controle (a cor limpa, sem a volta) */
    if (park != NULL && sMsCru != NULL) {
        ms_poe(sMsCru, 2 * sAlvoH);
        ms_resolve(0, park, 2 * sAlvoH);
        ms_poe(sMsCor, sAlvoH);
        sDev->Clear(0, NULL, D3DCLEAR_TARGET, 0, 0.0f, 0);
        ms_resolve(D3DRESOLVE_FRAGMENT0, g[0], sAlvoH);
        sDev->BlockUntilIdle();
        ctlVolta = ms_iguais(g[0], fr[0], &tc);
        ms_poe(sMsCru, 2 * sAlvoH);
        if (sabota & 1) {
            /* (a sabotagem: a volta lida uma linha da vista crua abaixo, a amostra de baixo no lugar da de cima) */
            copia(&park->cab, sAlvoW, 2 * sAlvoH, 0.0f, 0.0f, (float)sAlvoW, (float)(2 * sAlvoH), 0.0f, 1.0f / (2 * sAlvoH),
                  1.0f, 1.0f + 1.0f / (2 * sAlvoH), 0);
            sDev->SetTexture(0, NULL);
        } else {
            cr_cru(park);
        }
        ms_poe(sMsCor, sAlvoH);
        ms_resolve(D3DRESOLVE_FRAGMENT0, g[0], sAlvoH);
        ms_resolve(D3DRESOLVE_FRAGMENT1, g[1], sAlvoH);
    }
    sDev->BlockUntilIdle();
    for (j = 0; j < 2; j++) {
        for (k = 0; k < 2; k++) {
            e[j][k] = ms_iguais(fr[j], ref[k], &total); /* (o fragmento j contra o padrão do bit k) */
        }
    }
    ctlRef = ms_iguais(ref[0], ref[1], &tc);
    ctlFr = ms_iguais(fr[0], fr[1], &tc);
    if (park != NULL && sMsCru != NULL) {
        cru[0] = ms_iguais(g[0], fr[0], &tc);
        cru[1] = ms_iguais(g[1], fr[1], &tc);
    }
    mapa = e[0][0] == total && e[1][1] == total ? 0 : e[0][1] == total && e[1][0] == total ? 1 : -1;
    sMsMascOk = mapa >= 0 && ctlRef < total / 2;
    if (mapa == 1) {
        sMsMasc[0] = 0x2222u; /* (o bit 1 escreve o fragmento 0) */
        sMsMasc[1] = 0x1111u;
    }
    cruOk = park != NULL && sMsCru != NULL && cru[0] == total && cru[1] == total && ctlVolta < total / 2 && ctlFr < total / 2;
    if (park != NULL && sMsCru != NULL) {
        ms_poe(sMsCru, 2 * sAlvoH);
        sMsParqueMs = prof_cronometra(cr_parque, park, 8);
        sMsCruMs = prof_cronometra(cr_cru, park, 8);
    }
    if (sabota != 0) {
        Diario_Escrever("gs_d3d: BT3_MSAA_SABOTA=%u: o autoteste das amostras estragado de propósito (%s%s); tem de acusar ERRO",
                        sabota, (sabota & 1) ? "a volta crua uma linha fora" : "", (sabota & 2) ? " as duas máscaras iguais" : "");
    }
    Diario_Escrever("gs_d3d: MSAA 2x: autoteste das amostras com %u pixels: o fragmento 0 igual ao padrão do bit 0 da máscara "
                    "em %u e ao do bit 1 em %u, o fragmento 1 em %u e %u (as duas referências iguais entre si em %u, tem de ser "
                    "perto de 0): %s; a volta crua (a cor de 2 amostras vista como 1 amostra de %dx%d): controle sem a volta %u "
                    "iguais (perto de 0; os dois fragmentos iguais entre si em %u, perto de 0), depois dela o fragmento 0 %u e o "
                    "1 %u iguais (%s); GPU por alvo inteiro: o parque %.3f ms, a volta crua %.3f ms",
                    total, e[0][0], e[0][1], e[1][0], e[1][1], ctlRef,
                    !sMsMascOk ? "ERRO: nenhuma máscara escreve um fragmento só" : mapa == 0 ? "a máscara 0x1111 escreve o fragmento 0 e a 0x2222 o 1" :
                    "a máscara 0x2222 escreve o fragmento 0 e a 0x1111 o 1", sAlvoW, 2 * sAlvoH, ctlVolta, ctlFr, cru[0], cru[1],
                    cruOk ? "exata" : park == NULL || sMsCru == NULL ? "sem a vista crua ou o parque, não testada" : "ERRO: não exata",
                    sMsParqueMs, sMsCruMs);
fim:
    sDev->SetRenderState(D3DRS_MULTISAMPLEMASK, 0xFFFFFFFFu);
    sDev->SetTexture(0, NULL);
    sDev->SetRenderTarget(0, sTela);
    sDev->SetDepthStencilSurface(NULL);
    sDev->BlockUntilIdle();
    for (k = 0; k < 2; k++) {
        if (pad[k] != NULL) pad[k]->Release();
        xg_libera(ref[k] != NULL ? &ref[k]->cab : NULL); /* (a GPU parada: BlockUntilIdle) */
        xg_libera(fr[k] != NULL ? &fr[k]->cab : NULL);
        xg_libera(g[k] != NULL ? &g[k]->cab : NULL);
    }
    if (park != NULL) {
        sMsParque[0].alvo = -1;
    }
    esquece_estado();
    gGsD3dEtapa = "antes do primeiro quadro";
    return cruOk;
}

/* (o msaa_init recusando o MSAA depois das subchaves) a vista crua e os parques soltos, as subchaves zeradas */
static void ms_desiste(void) {
    unsigned k;
    sDev->BlockUntilIdle();
    if (sMsCru != NULL) {
        sMsCru->Release();
        sMsCru = NULL;
    }
    for (k = 0; k < MS_PARQUES; k++) {
        if (sMsParque[k].tex != NULL) {
            sMem.vivos[CL_ALVO] -= sMsParque[k].tex->bytes;
            sMem.nVivos[CL_ALVO]--;
            xg_libera(&sMsParque[k].tex->cab);
            sMsParque[k].tex = NULL;
        }
        sMsParque[k].alvo = -1;
    }
    sMsVoltaX = sMsVagas = sMsContorno = sMs2d = sMsA2c = 0;
}

/* (F8, BT3_MSAA=2; depois do autoteste da profundidade, antes do ed_init) as superfícies de 2 amostras e o modo do
   restauro da profundidade delas: o autoteste duas vezes, pelo fragmento 0 e pelo 1 (as duas amostras têm de voltar
   certas). Sem modo exato nas duas, sem MSAA (com o motivo). */
static void msaa_init(void) {
    D3DSURFACE_PARAMETERS sp;
    int m0 = 0, m1 = 0;
    if (sMsaa != 2) {
        sMsaa = 0;
        return;
    }
    sMsaa = 0;
    memset(&sp, 0, sizeof(sp));
    sp.Base = 0;
    if (FAILED(sDev->CreateRenderTarget(sAlvoW, sAlvoH, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_2_SAMPLES, 0, FALSE, &sMsCor, &sp))) {
        Diario_Escrever("gs_d3d: ERRO: BT3_MSAA=2: a cor de 2 amostras não foi criada; fica sem MSAA");
        sMsCor = NULL;
        return;
    }
    sp.Base = sMsTilesCor;
    sp.HierarchicalZBase = 0;
    if (FAILED(sDev->CreateDepthStencilSurface(sAlvoW, sAlvoH, D3DFMT_D24S8, D3DMULTISAMPLE_2_SAMPLES, 0, FALSE, &sMsProf, &sp))) {
        Diario_Escrever("gs_d3d: ERRO: BT3_MSAA=2: a profundidade de 2 amostras não foi criada; fica sem MSAA");
        sMsProf = NULL;
        return;
    }
    if (XGSurfaceSize(sAlvoWZ, sAlvoH, D3DFMT_A8B8G8R8, D3DMULTISAMPLE_2_SAMPLES) != sMsTilesProf ||
        FAILED(sDev->CreateRenderTarget(sAlvoWZ, sAlvoH, D3DFMT_A8B8G8R8, D3DMULTISAMPLE_2_SAMPLES, 0, FALSE, &sMsProfCor, &sp))) {
        Diario_Escrever("gs_d3d: ERRO: BT3_MSAA=2: a profundidade de 2 amostras vista como cor (%dx%d, %u tiles contra %u) não "
                        "foi criada; fica sem MSAA", sAlvoWZ, sAlvoH,
                        XGSurfaceSize(sAlvoWZ, sAlvoH, D3DFMT_A8B8G8R8, D3DMULTISAMPLE_2_SAMPLES), sMsTilesProf);
        sMsProfCor = NULL;
        return;
    }
    sMsModoZ = 0;
    if (sModoZ != 0 && !sAutotestes) {
        /* o que os dois autotestes sempre deram no console: o mesmo modo da profundidade de 1 amostra (o 1, como cor) */
        sMsModoZ = sModoZ;
        m0 = m1 = sModoZ;
        Diario_Escrever("gs_d3d: autotestes pulados (BT3_AUTOTESTES=0): profundidade de 2 amostras modo %d (%s), os dois fragmentos",
                        sMsModoZ, sMsModoZ == 1 ? "restauro como cor" : "restauro pelo oDepth");
    } else if (sModoZ != 0) {
        m0 = ms_autoteste(0);
        m1 = ms_autoteste(D3DRESOLVE_FRAGMENT1);
        sMsModoZ = m0 == 1 && m1 == 1 ? 1 : m0 != 0 && m1 != 0 ? 2 : 0;
        if (sMsModoZ == 0) {
            Diario_Escrever("gs_d3d: ERRO: BT3_MSAA=2: nenhum restauro da profundidade de 2 amostras exato nos dois fragmentos "
                            "(o autoteste escolheu %d pelo fragmento 0 e %d pelo 1); fica sem MSAA", m0, m1);
            return;
        }
    }
    /* (o MSAA completo, 10-msaa.md, seção 9) as subchaves, a vista crua, os parques e o autoteste das amostras */
    sMsVoltaX = env_num("BT3_MSAA_VOLTA", 0) != 0;
    sMsVagas = env_num("BT3_MSAA_VAGAS", 1) != 0;
    sMsContorno = env_num("BT3_MSAA_CONTORNO", 1) != 0;
    sMs2d = env_num("BT3_MSAA_2D", 0) != 0;
    sMsA2c = env_num("BT3_MSAA_A2C", 0) != 0;
    if (sMsVoltaX && !sAutotestes) {
        Diario_Escrever("gs_d3d: BT3_MSAA_VOLTA=1 sem a prova: a volta exata exige BT3_AUTOTESTES=1; fica desligada (a volta pela média)");
        sMsVoltaX = 0;
    }
    if (sMsVoltaX) {
        unsigned k;
        sp.Base = 0;
        if (XGSurfaceSize(sAlvoW, 2 * sAlvoH, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE) != sMsTilesCor ||
            FAILED(sDev->CreateRenderTarget(sAlvoW, 2 * sAlvoH, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &sMsCru, &sp))) {
            Diario_Escrever("gs_d3d: ERRO: BT3_MSAA_VOLTA=1: a cor de 2 amostras vista como 1 amostra (%dx%d, %u tiles contra %u) "
                            "não foi criada; fica sem MSAA", sAlvoW, 2 * sAlvoH,
                            XGSurfaceSize(sAlvoW, 2 * sAlvoH, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE), sMsTilesCor);
            sMsCru = NULL;
            ms_desiste();
            return;
        }
        for (k = 0; k < MS_PARQUES; k++) {
            unsigned bytes = tam_real(sAlvoW, 2 * sAlvoH, D3DFMT_A8R8G8B8);
            sMsParque[k].alvo = -1;
            if (mem_livres(bytes) < sMem.pisoMb * MB + bytes ||
                (sMsParque[k].tex = xg_cria(sAlvoW, 2 * sAlvoH, D3DFMT_A8R8G8B8)) == NULL) {
                Diario_Escrever("gs_d3d: ERRO: BT3_MSAA_VOLTA=1: o parque %u (%u KB) não foi criado (%u MB livres); fica sem MSAA",
                                k, bytes >> 10, mb_livres());
                sMsParque[k].tex = NULL;
                ms_desiste();
                return;
            }
            mem_cria(CL_ALVO, sMsParque[k].tex->bytes);
        }
    }
    if (!sAutotestes) {
        /* o que o autoteste das amostras sempre deu no console: 0x1111 escreve o fragmento 0 e 0x2222 o 1 */
        sMsMasc[0] = 0x1111u;
        sMsMasc[1] = 0x2222u;
        sMsMascOk = 1;
        Diario_Escrever("gs_d3d: autotestes pulados (BT3_AUTOTESTES=0): máscaras das amostras 0x1111 (fragmento 0) e 0x2222 "
                        "(fragmento 1), sem a prova da volta crua");
    } else if (!ms_amostras_autoteste() && sMsVoltaX) {
        Diario_Escrever("gs_d3d: ERRO: BT3_MSAA_VOLTA=1: a volta crua não passou no autoteste das amostras; fica sem MSAA (o "
                        "alfa depois de uma volta seria o médio)");
        ms_desiste();
        return;
    }
    if (sMsContorno && !sMsMascOk) {
        Diario_Escrever("gs_d3d: ERRO: BT3_MSAA_CONTORNO=1: o autoteste não achou a máscara de cada fragmento; o contorno fica "
                        "por pixel, pelo fragmento 0 (o do protótipo)");
        sMsContorno = 0;
    }
    if (sMsContorno) {
        unsigned bytes = tam_real(sIdsW, sIdsH, D3DFMT_A8R8G8B8);
        if (mem_livres(bytes) < sMem.pisoMb * MB + bytes ||
            FAILED(sDev->CreateTexture(sIdsW, sIdsH, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &sIds1, NULL)) || sIds1 == NULL) {
            Diario_Escrever("gs_d3d: ERRO: BT3_MSAA_CONTORNO=1: a cópia dos ids do fragmento 1 não foi criada (%u MB livres); o "
                            "contorno fica por pixel, pelo fragmento 0 (o do protótipo)", mb_livres());
            sIds1 = NULL;
            sMsContorno = 0;
        } else {
            mem_cria(CL_ALVO, bytes);
        }
    }
    sMsaa = 1;
    Diario_Escrever("gs_d3d: BT3_MSAA=2: o MSAA 2x no alvo que o quadro apresenta (o do fbp), os outros com 1 amostra; a cor de 2 "
                    "amostras na base 0 com %u tiles e a profundidade de 2 amostras na base %u com %u (a de 1 amostra na mesma "
                    "base); a saída do alvo com a média das amostras, a cópia dos ids e o DATE pelo fragmento 0; a profundidade "
                    "volta pelo modo %d (%s; %s %d pelo fragmento 0 e %d pelo 1)",
                    sMsTilesCor, sMsTilesCor, sMsTilesProf, sMsModoZ,
                    sMsModoZ == 1 ? "como cor" : sMsModoZ == 2 ? "pelo oDepth" : "zerada, como a de 1 amostra",
                    sAutotestes ? "o autoteste escolheu" : "valor fixo, sem autoteste:", m0, m1);
    Diario_Escrever("gs_d3d: BT3_MSAA=2, o completo: BT3_MSAA_VOLTA=%d (%s); BT3_MSAA_VAGAS=%d (%s); BT3_MSAA_CONTORNO=%d (%s)",
                    sMsVoltaX,
                    sMsVoltaX ? "a volta exata pelas amostras cruas, dois parques de 2 x a textura do alvo, contados com os alvos; "
                    "o DATE do alvo fora da EDRAM espera a entrada nele" : "a volta pela média, a do protótipo", sMsVagas,
                    sMsVagas ? "as pequenas sobre a profundidade de 2 amostras, com os alvos residentes" :
                    "as pequenas depois da profundidade de 2 amostras, as do protótipo", sMsContorno,
                    sMsContorno ? "o contorno por amostra, com a cópia dos ids do fragmento 1, contada com os alvos" :
                    "o contorno por pixel, pelo fragmento 0");
    Diario_Escrever("gs_d3d: BT3_MSAA=2, o completo: BT3_MSAA_2D=%d (%s); BT3_MSAA_A2C=%d (%s)", sMs2d,
                    sMs2d ? "a arte 2D sem MSAA, as amostras pelo centro do pixel" : "a arte 2D com MSAA, a do protótipo", sMsA2c,
                    sMsA2c ? "o alfa para cobertura nos desenhos 3D com teste de alfa de 1/8 em diante, sem mistura e sem FBA" :
                    "desligado");
}

/* (com o log ligado) o carimbo de tempo do init, em ms do contador de desempenho: o começo e o fim dele, para a rodada
   medir quanto o boot ganhou sem os autotestes; sem log não custa nada */
static double sCarimboIni;
static void carimbo_init(const char *quando) {
    LARGE_INTEGER t;
    double ms;
    if (!gX360Log) return;
    QueryPerformanceCounter(&t);
    ms = (double)t.QuadPart * 1000.0 / (double)sFreq.QuadPart;
    if (sCarimboIni == 0.0) sCarimboIni = ms;
    Diario_Escrever("gs_d3d: carimbo do init: %s em %.1f ms (+%.1f ms desde o começo)", quando, ms, ms - sCarimboIni);
}

static int d3d_init(void) {
    static const D3DVERTEXELEMENT9 elemGs[] = {
        {0, 0, D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0},
        {0, 12, D3DDECLTYPE_UBYTE4N, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_COLOR, 0},
        {0, 16, D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0},
        D3DDECL_END()};
    static const D3DVERTEXELEMENT9 elemCopia[] = {
        {0, 0, D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0},
        {0, 8, D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0},
        D3DDECL_END()};
    static const D3DVERTEXELEMENT9 elemVu[] = { /* os 48 bytes de um vértice dos programas (gsVuVerts) */
        {0, 0, D3DDECLTYPE_FLOAT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0},
        {0, 16, D3DDECLTYPE_FLOAT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_NORMAL, 0},
        {0, 32, D3DDECLTYPE_FLOAT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0},
        D3DDECL_END()};
    D3DSURFACE_PARAMETERS sp;
    UINT tilesCor, tilesProf;
    D3DLOCKED_RECT r;

    QueryPerformanceFrequency(&sFreq);
    sCarimboIni = 0.0;
    carimbo_init("começo");
    sAutotestes = env_num("BT3_AUTOTESTES", 0) != 0; /* (diagnóstico: só vale com BT3_LOG=1, ver diagnostico360.h) */
    if (!sAutotestes && (env_num("BT3_MSAA_SABOTA", 0) != 0 || env_num("BT3_EDRAM_SABOTA", 0) != 0)) {
        Diario_Escrever("gs_d3d: a sabotagem pedida (BT3_MSAA_SABOTA ou BT3_EDRAM_SABOTA) exige BT3_AUTOTESTES=1; ignorada");
    }
    if (gX360Dev == NULL) {
        Diario_Escrever("gs_d3d: sem dispositivo (a main não o criou)");
        return 0;
    }
    sDev = gX360Dev;
    sDev->AcquireThreadOwnership(); /* a main o soltou antes de criar a thread do jogo */
    sDono = GetCurrentThreadId();
    /* (degrau 2, etapa 4) com BT3_GS_DESENHO=1 este init roda na thread de desenho (gs_draw.c decide antes) */
    sDiv = GsDraw_Dividido();
    sCovaEv = CreateEvent(NULL, FALSE, FALSE, NULL);
    Diario_Escrever("gs_d3d: o dispositivo é da thread %u (%s)", (unsigned)sDono,
                    sDiv ? "a de desenho, BT3_GS_DESENHO=1" : "a de gravação ou a do jogo");
    if (gsScale != 1) {
        Diario_Escrever("gs_d3d: SCALE %d pedido; o 360 usa 1 (a EDRAM)", gsScale);
    }
    gsScale = 1;
    area_init(); /* (720p, etapa 2) */
    /* o mesmo layout dos dois lados (cl/stdint.h). GsDraw: 132 desde a v0.1.37 (c39c5c25 acrescentou `wall`).
       BT3_TESTE_VIDEO=1 força a recusa, para provar a falha de vídeo (decisão 43). */
    if ((getenv("BT3_TESTE_VIDEO") && atoi(getenv("BT3_TESTE_VIDEO"))) || sizeof(Vtx) != 28 || sizeof(GsDraw) != 132) {
        Diario_Escrever("gs_d3d: ERRO: Vtx %u bytes, GsDraw %u bytes", (unsigned)sizeof(Vtx), (unsigned)sizeof(GsDraw));
        return 0;
    }
    if (FAILED(sDev->CreateVertexShader((const DWORD *)kGsBaixoVs, &sVsGsBaixo)) ||
        FAILED(sDev->CreatePixelShader((const DWORD *)kGsBlocoPs, &sPsGsBloco)) ||
        FAILED(sDev->CreateVertexShader((const DWORD *)kGsVs, &sVsGs)) || FAILED(sDev->CreatePixelShader((const DWORD *)kGsPs, &sPsGs)) ||
        FAILED(sDev->CreateVertexShader((const DWORD *)kCopiaVs, &sVsCopia)) ||
        FAILED(sDev->CreatePixelShader((const DWORD *)kCopiaPs, &sPsCopia)) || FAILED(sDev->CreateVertexDeclaration(elemGs, &sDeclGs)) ||
        FAILED(sDev->CreatePixelShader((const DWORD *)kZCorPs, &sPsZCor)) ||
        FAILED(sDev->CreatePixelShader((const DWORD *)kZProfPs, &sPsZProf)) ||
        FAILED(sDev->CreatePixelShader((const DWORD *)kGsZPs, &sPsGsZ)) ||
        FAILED(sDev->CreatePixelShader((const DWORD *)kTabelaPs, &sPsTabela)) ||
        FAILED(sDev->CreatePixelShader((const DWORD *)kContornoPs, &sPsContorno)) ||
        FAILED(sDev->CreatePixelShader((const DWORD *)kFilmePs, &sPsFilme)) ||
        FAILED(sDev->CreateVertexDeclaration(elemCopia, &sDeclCopia)) ||
        FAILED(sDev->CreateVertexShader((const DWORD *)kVu0Vs, &sVsVu[0])) ||
        FAILED(sDev->CreateVertexShader((const DWORD *)kVu4Vs, &sVsVu[1])) ||
        FAILED(sDev->CreateVertexShader((const DWORD *)kVu6Vs, &sVsVu[2])) || FAILED(sDev->CreateVertexDeclaration(elemVu, &sDeclVu))) {
        Diario_Escrever("gs_d3d: ERRO nos shaders ou nas declarações");
        return 0;
    }
    sDev->GetRenderTarget(0, &sTela); /* o back buffer do dispositivo (1280 x 720) */
    /* a EDRAM: cor na base 0, profundidade logo depois; o back buffer também está na base 0, e os dois nunca são
       usados ao mesmo tempo (o alvo sai da EDRAM antes do present) */
    tilesCor = XGSurfaceSize(sAlvoW, sAlvoH, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE);
    tilesProf = XGSurfaceSize(sAlvoW, sAlvoH, D3DFMT_D24S8, D3DMULTISAMPLE_NONE);
    if (tilesCor != esc_tiles(sAlvoW, sAlvoH) || tilesProf != esc_tiles(sAlvoW, sAlvoH)) {
        Diario_Escrever("gs_d3d: ERRO: o XG dá %u + %u tiles para %dx%d e a conta do escala.h %u", tilesCor, tilesProf, sAlvoW,
                        sAlvoH, esc_tiles(sAlvoW, sAlvoH));
    }
    memset(&sp, 0, sizeof(sp));
    sp.Base = 0;
    if (FAILED(sDev->CreateRenderTarget(sAlvoW, sAlvoH, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &sEdramCor, &sp))) {
        Diario_Escrever("gs_d3d: ERRO na cor da EDRAM");
        return 0;
    }
    sCorPosta = sEdramCor;
    sPostaW = sAlvoW;
    sPostaH = sAlvoH;
    sProfBase = msaa_base(tilesCor); /* (F8, BT3_MSAA: com a chave, depois da cor de 2 amostras) */
    sp.Base = sProfBase;
    sp.HierarchicalZBase = 0;
    if (FAILED(sDev->CreateDepthStencilSurface(sAlvoW, sAlvoH, D3DFMT_D24S8, D3DMULTISAMPLE_NONE, 0, FALSE, &sEdramProf, &sp))) {
        Diario_Escrever("gs_d3d: ERRO na profundidade da EDRAM");
        return 0;
    }
    /* (F5, etapa 7) a mesma EDRAM da profundidade vista como cor, para o restauro como cor (exemplo FastDepthRestore) */
    if (XGSurfaceSize(sAlvoWZ, sAlvoH, D3DFMT_A8B8G8R8, D3DMULTISAMPLE_NONE) != tilesProf ||
        FAILED(sDev->CreateRenderTarget(sAlvoWZ, sAlvoH, D3DFMT_A8B8G8R8, D3DMULTISAMPLE_NONE, 0, FALSE, &sEdramProfCor, &sp))) {
        Diario_Escrever("gs_d3d: ERRO na profundidade da EDRAM vista como cor (%ux%u, %u tiles contra %u)", sAlvoWZ, sAlvoH,
                        XGSurfaceSize(sAlvoWZ, sAlvoH, D3DFMT_A8B8G8R8, D3DMULTISAMPLE_NONE), tilesProf);
        sEdramProfCor = NULL;
    }
    sProfPosta = sEdramProf;
    sProfCorPosta = sEdramProfCor;
    if (FAILED(sDev->CreateTexture(1, 1, 1, 0, D3DFMT_LIN_A8B8G8R8, D3DPOOL_DEFAULT, &sBranco, NULL)) ||
        FAILED(sBranco->LockRect(0, &r, NULL, 0))) {
        Diario_Escrever("gs_d3d: ERRO na textura branca");
        return 0;
    }
    *(DWORD *)r.pBits = 0xFFFFFFFFu;
    sBranco->UnlockRect(0);
    mem_init();
    vu_init();
    sDate = textura_alvo();
    if (sDate == NULL) {
        Diario_Escrever("gs_d3d: ERRO na textura do DATE (%u MB livres)", mb_livres());
        return 0;
    }
    /* fixos para todos os desenhos */
    sDev->SetRenderState(D3DRS_HALFPIXELOFFSET, TRUE); /* centros em .5, como GL e Vulkan (etapa 6) */
    sDev->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    sDev->SetRenderState(D3DRS_HIZENABLE, D3DHIZ_DISABLE); /* testes GEQUAL/GREATER e profundidade que volta limpa */
    sDev->SetRenderState(D3DRS_HIZWRITEENABLE, D3DHIZ_DISABLE);
    aplica_sampler(1, 2 | 4);
    recorte_poe();
    esquece_estado();
    if (tam_real(sAlvoW, sAlvoH, D3DFMT_D24S8) != tam_alvo()) {
        Diario_Escrever("gs_d3d: ERRO: a textura D24S8 tem %u KB e a contagem usa %u KB", tam_real(sAlvoW, sAlvoH, D3DFMT_D24S8) >> 10,
                        tam_alvo() >> 10);
    }
    prof_autoteste();
    otim_init(); /* (720p, retomada: antes do autoteste das nativas, que passa pelos shaders da névoa) */
    afiado_init(); /* (720p, BT3_AFIADO) */
    reduzida_init(); /* (pendência 27: depois do afiado, que diz qual dos dois shaders e pode já ter criado o vs_gs_af) */
    fxaa_init();   /* (720p, BT3_FXAA) */
    msaa_init();   /* (F8, BT3_MSAA: depois do autoteste da profundidade, que ele repete nas de 2 amostras; antes do ed_init) */
    ed_init(tilesCor); /* (720p, BT3_EDRAM_RESIDENTE: depois do autoteste da profundidade, que escolhe o sModoZ) */
    nat_init(); /* (F5, etapa 7, segunda parte) */
    toon_init(); /* (pendência 28, BT3_TOON_UNICO: depois do nat_init, que lê o BT3_CORTE) */
    tempo_init(); /* (F5, etapa 8) */
    gPicos = env_num("BT3_PICOS", 0); /* (F5, etapa 8, picos) */
    sFilmeLog = env_num("BT3_FILME_LOG", 0) == 1;
    sTelaLiga = env_num("BT3_PICOS_TELA", 0) != 0; /* (seção 25: a tela por imagem, com os carimbos do picos) */
    if (sTelaLiga && gPicos == 0) {
        gPicos = 100000; /* (os carimbos dos três lados sem as linhas por quadro) */
    }
    if (gPicos != 0) {
        Diario_Escrever("gs_d3d: picos: o registro dos quadros lentos ligado, limiar %u ms (BT3_PICOS): uma linha por quadro "
                        "acima dele, dois quadros depois, e um resumo a cada 60", gPicos);
    }
    if (sTelaLiga) {
        Diario_Escrever("gs_d3d: picos: a tela por imagem ligada (BT3_PICOS_TELA=1): na janela do passos, uma linha por imagem "
                        "de fato (as repetições somadas) que não ficou 2 vblanks na tela, com o quadro seguinte e os momentos "
                        "dele até o prazo, e um resumo no fim de cada janela");
    }
#ifdef GS_ALFA
    Diario_Escrever("gs_d3d: alfa exato na origem (build com BT3_ALFA_ORIGEM)");
#endif
    Diario_Escrever("gs_d3d: pronto; alvo %dx%d, EDRAM: cor %u + profundidade %u de %u tiles; %u MB livres", sAlvoW, sAlvoH,
                    tilesCor, tilesProf, (unsigned)EDRAM_TILES, mb_livres());
    if (tilesCor + tilesProf > EDRAM_TILES) {
        Diario_Escrever("gs_d3d: ERRO: o alvo não cabe na EDRAM");
        return 0;
    }
    QueryPerformanceCounter(&sUltimoFim);
    sVbHw = env_num("BT3_VBLANK_HW", 1) != 0; /* (F5, etapa 8, seção 18: a espera pelo vblank de hardware) */
    vblank_init(); /* (F5, etapa 8: a medida da tela e o vblank de hardware) */
    carimbo_init("fim");
    return 1;
}

/* ---- captura (BT3_SHOT) -------------------------------------------------------------------------------------- */

/* BT3_SHOT_LISTA: os quadros do GS a capturar, lidos uma vez (-1 enquanto não lidos) */
static int sListaN = -1;
static unsigned sLista[32];

static int na_lista(unsigned quadro) {
    int i;

    if (sListaN < 0) {
        const char *p = getenv("BT3_SHOT_LISTA");

        sListaN = 0;
        while (p != NULL && *p != '\0' && sListaN < 32) {
            if (*p >= '0' && *p <= '9') {
                sLista[sListaN++] = (unsigned)strtoul(p, (char **)&p, 10);
            } else {
                p++;
            }
        }
        if (sListaN > 0) {
            Diario_Escrever("gs_d3d: BT3_SHOT_LISTA com %d quadros do GS", sListaN);
        }
    }
    for (i = 0; i < sListaN; i++) {
        if (sLista[i] == quadro) {
            return 1;
        }
    }
    return 0;
}

/* A cor do alvo mostrado, já resolvida na textura dele, no formato do rasterizador de software (gs_core.c,
   screenshot): P6 640 x 448, as colunas além da largura do quadro (FRAME.FBW * 64) em preto. A textura sai do tiling
   de uma vez (XGUntileSurface) e o arquivo vai num WriteFile só: pixel a pixel, com uma escrita por linha, cada
   captura levava 260 ms (a primeira rodada no console).
   (720p, etapa 3) Na escala maior que 1, a captura sai reduzida a 640 x 448 (cada pixel do GS a média dos pixels de
   saída dele, esc_reduz), para o compara_quadros.py seguir comparando com a escala 1; BT3_SHOT_CHEIA=1 grava a imagem na
   resolução interna (960 x 672 ou 1280 x 896). Os buffers maiores são pedidos na primeira captura, só nessas escalas. */
static void captura(int alvo, D3DTexture *tex, const char *arquivo = NULL) {
    static int criou, cheia = -1, sw, sh;
    static char pasta[40];
    static unsigned linear1[640 * 448], *linear, *red;
    static unsigned char ppm1[16 + 640 * 448 * 3], *ppm;
    char cab[32], nome[96];
    HANDLE h;
    DWORD n;
    RECT ret;
    uint64_t fr = (sQ->frame[0] & 0x1FF) == sQ->targets[alvo].fbp ? sQ->frame[0] :
                  (sQ->frame[1] & 0x1FF) == sQ->targets[alvo].fbp ? sQ->frame[1] : (8ull << 16);
    int fbw = (int)((fr >> 16) & 0x3F), x, y, iw, ih, ifbw, k;
    const unsigned *fonte;
    unsigned char *o;
    LARGE_INTEGER t0;

    QueryPerformanceCounter(&t0);
    if (!criou) {
        criou = captura_pasta(getenv("BT3_SHOT_PASTA"), pasta) ? 1 : -1;
        if (criou < 0) {
            Diario_Escrever("gs_d3d: ERRO: BT3_SHOT_PASTA inválida: use 1 a 30 letras, números ou _, prefixo game:\\ opcional; nenhuma captura");
        } else if (!CreateDirectory(pasta, NULL) && GetLastError() != ERROR_ALREADY_EXISTS) {
            Diario_Escrever("gs_d3d: ERRO: não criou a pasta das capturas %s", pasta);
            criou = -1;
        } else {
            Diario_Escrever("gs_d3d: capturas em %s", pasta);
        }
    }
    if (criou < 0) return;
    if (cheia < 0) {
        cheia = sEscN != sEscD && env_num("BT3_SHOT_CHEIA", 0) != 0;
        sw = esc_px(640, sEscN, sEscD);
        sh = esc_px(448, sEscN, sEscD);
        linear = linear1;
        ppm = ppm1;
        if (sEscN != sEscD) {
            linear = (unsigned *)malloc((size_t)sw * sh * 4);
            ppm = cheia ? (unsigned char *)malloc(16 + (size_t)sw * sh * 3) : ppm1;
            red = cheia ? linear : (unsigned *)malloc(640 * 448 * 4);
            if (linear == NULL || ppm == NULL || red == NULL) {
                linear = NULL;
                Diario_Escrever("gs_d3d: ERRO: sem memória para as capturas na escala (%dx%d); nenhuma captura", sw, sh);
            }
        }
    }
    if (linear == NULL || ppm == NULL) {
        return;
    }
    fbw = arquivo != NULL ? 512 : (fbw ? fbw : 10) * 64;
    if (fbw > 640) fbw = 640;
    /* textura presa no dispositivo fica ocupada para sempre (IsBusy): o LockRect esperaria sem fim */
    if (sComumGpu && sTempo.quadro) sComumApi[C_TEX]++;
    sDev->SetTexture(0, NULL);
    if (sComumGpu && sTempo.quadro) sComumApi[C_TEX]++;
    sDev->SetTexture(1, NULL);
    esquece_estado();
    sDev->BlockUntilIdle();
    /* (a textura do alvo é do XG: lida direto no endereço, com a GPU parada) */
    ret.left = 0; ret.top = 0; ret.right = esc_px(fbw, sEscN, sEscD); ret.bottom = sh;
    XGUntileSurface(linear, sw * 4, NULL, ((const TexXg *)tex)->dados, sAlvoW, sAlvoH, &ret, 4);
    if (cheia) {
        fonte = linear;
        iw = sw;
        ih = sh;
        ifbw = esc_px(fbw, sEscN, sEscD);
    } else {
        if (sEscN != sEscD) {
            esc_reduz(linear, sw, fbw, 448, sEscN, sEscD, red, 640);
        }
        fonte = sEscN != sEscD ? red : linear;
        iw = 640;
        ih = 448;
        ifbw = fbw;
    }
    k = _snprintf(cab, sizeof(cab), "P6\n%d %d\n255\n", iw, ih);
    memcpy(ppm, cab, k);
    o = ppm + k;
    for (y = 0; y < ih; y++) {
        for (x = 0; x < iw; x++, o += 3) {
            unsigned c = x < ifbw ? fonte[y * iw + x] : 0; /* A8R8G8B8 como u32 nativo */
            o[0] = (unsigned char)(c >> 16);
            o[1] = (unsigned char)(c >> 8);
            o[2] = (unsigned char)c;
        }
    }
    if (arquivo != NULL) _snprintf(nome, sizeof(nome), "%s\\%s", pasta, arquivo);
    else _snprintf(nome, sizeof(nome), "%s\\gpu_%05u.ppm", pasta, sQ->quadro);
    h = CreateFile(nome, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        if (!WriteFile(h, ppm, (DWORD)(o - ppm), &n, NULL) || n != (DWORD)(o - ppm))
            Diario_Escrever("gs_d3d: ERRO: captura incompleta %s", nome);
        CloseHandle(h);
    } else { Diario_Escrever("gs_d3d: ERRO: não abriu a captura %s", nome); }
    {   /* (720p, retomada) o FNV-1a do arquivo no log: duas aberturas com as mesmas imagens se conferem pelo log, sem trazer
           as imagens (são do jogo: o compara_quadros.py roda no WSL) */
        unsigned fnv = 2166136261u;
        const unsigned char *b;
        for (b = ppm; b < o; b++) {
            fnv = (fnv ^ *b) * 16777619u;
        }
        if (arquivo != NULL) Diario_Escrever("gs_d3d: captura %s: quadro %u, fnv %08x", arquivo, sQ->quadro, fnv);
        else Diario_Escrever("gs_d3d: captura gpu_%05u.ppm: fnv %08x", sQ->quadro, fnv);
    }
    sConta.capturas++;
    sConta.msCaptura += ms_desde(&t0);
}

/* ---- o quadro ------------------------------------------------------------------------------------------------ */

/* O estado comum a um desenho de primitivas do GS (estado 1: vs_gs, vértices pelo DrawPrimitiveUP) e a um da VU1
   (estado 1 + GsDraw.vu: 2 vs_vu0, 3 vs_vu4, 4 vs_vu6, o par de buffers do quadro): shaders, pipeline, textura,
   amostragem, constantes do pixel shader, cor da mistura e tesoura. 0: nada a desenhar (tesoura vazia). */
/* (720p, etapa 2) um desenho cortado pela área dos alvos (nat: uma nativa): contado, e o primeiro dito no log */
static void corte_conta(const GsDraw *d, int nat) {
    if (nat) {
        sConta.cortadosNat++;
    } else {
        sConta.cortados++;
    }
    if (!(sAvisado & 1)) {
        sAvisado |= 1;
        Diario_Escrever("gs_d3d: um desenho passa da área dos alvos (%dx%d) e foi cortado: alvo %d, tesoura %dx%d+%d+%d%s (os "
                        "seguintes só contados)", sAreaW, sAreaH, d->target, d->scissor[2], d->scissor[3], d->scissor[0],
                        d->scissor[1], nat ? ", uma nativa" : "");
    }
}

/* (720p, etapa 2) um alvo lido como textura além da área: o maior uv dos vértices (normalizado pelo alvo lógico de 1024),
   preso no rect, contra a área. Só com a área menor que 1024 x 1024 (o desenho em pixels da VU1 não lê alvos). */
static void alvo_le_alem(const GsDraw *d) {
    float mu = 0.0f, mv = 0.0f;
    uint32_t k;
    if (d->vu) {
        return;
    }
    for (k = 0; k < d->count; k++) {
        const Vtx *v = &sQ->verts[d->first + k];
        float q = v->q != 0.0f ? v->q : 1.0f, u = v->s / q, w = v->t / q;
        mu = u > mu ? u : mu;
        mv = w > mv ? w : mv;
    }
    mu = mu < d->rect[2] ? mu : d->rect[2]; /* (o gs_pixel prende o uv no rect antes de ler) */
    mv = mv < d->rect[3] ? mv : d->rect[3];
    if (mu * GS_W > sAreaW + 0.5f || mv * GS_H > sAreaH + 0.5f) {
        sConta.lidosAlem++;
    }
}

static int prepara(const GsDraw *d, int estado, Ret *area) {
    CadeiaEscopo ca(-1, CA_PREPARA);
    static D3DPixelShader *sCurPs; /* (720p, retomada) o posto, que só vale com sEstadoGs == estado */
    float c[16];
    int x0 = d->scissor[0], y0 = d->scissor[1], x1 = d->scissor[0] + d->scissor[2], y1 = d->scissor[1] + d->scissor[3];
    int borda = 0, af = afiado_usa(d, estado) || reduzida_usa(d, estado), samp; /* (e a reduzida da vista: a mesma entrada) */
    int baixo = !d->vu && d->orig[3] != 0.0f;
    int chave = baixo ? 6 : af ? 5 : estado; /* (BT3_AFIADO) a arte 2D afiada: o vs_gs_af e a declaração com a caixa */

    if (esc_prende(&x0, &y0, &x1, &y1, sAreaW, sAreaH) && d->count != 0) {
        corte_conta(d, 0);
    }
    if (x1 <= x0 || y1 <= y0 || d->count == 0) {
        return 0;
    }
    /* (720p, etapa 3) a tesoura em pixels de saída: a mesma regra nas duas bordas (esc_px) */
    if (!baixo) {
        x0 = esc_px(x0, sEscN, sEscD);
        y0 = esc_px(y0, sEscN, sEscD);
        x1 = esc_px(x1, sEscN, sEscD);
        y1 = esc_px(y1, sEscN, sEscD);
    }
    /* (720p, etapa 2) um alvo lido como textura com a área menor que o alvo lógico: o que passar da área sai preto (a
       borda, o que antes era a parte limpa) e é contado */
    if (d->mode[0] == 2 && (sAreaW < GS_W || sAreaH < GS_H)) {
        borda = 0x100;
        alvo_le_alem(d);
    }
    if (sEstadoGs != chave) {
        CADEIA_CHAMADA(CA_ESTADO, sDev->SetVertexDeclaration(estado >= 2 ? sDeclVu : af ? sDeclGsAf : sDeclGs));
        CADEIA_CHAMADA(CA_ESTADO, sDev->SetVertexShader(estado == E_TOON ? sVsToon : estado >= 2 ? sVsVu[estado - 2] : baixo ? sVsGsBaixo : af ? sVsGsAf : sVsGs));
        /* (F5, etapa 7, segunda parte) a VU1 com o recorte pelo w: a profundidade por pixel (ps_gsz, vu_pos); (720p,
           retomada) com as chaves, a variante do desenho (ps_escolhe) */
        if (sComumGpu && sTempo.quadro) sComumApi[C_PS]++;
        CADEIA_CHAMADA(CA_ESTADO, sDev->SetPixelShader(sCurPs = ps_escolhe(d, estado)));
        if (estado >= 2) {
            float c15[4] = {sCorte ? 1.0f : 0.0f, 0.0f, 0.0f, 0.0f};
            CADEIA_CHAMADA(CA_UNIFORME, sDev->SetVertexShaderConstantF(15, c15, 1));
        }
        CADEIA_CHAMADA(CA_ESTADO, sDev->SetRenderState(D3DRS_SCISSORTESTENABLE, TRUE));
        if (estado >= 2) {
            /* (o DrawPrimitiveUP desfaz o fluxo 0: posto de novo a cada volta para cá) */
            CADEIA_CHAMADA(CA_ESTADO, sDev->SetStreamSource(0, sVuVbQ, 0, 48));
            CADEIA_CHAMADA(CA_ESTADO, sDev->SetIndices(sVuIbQ));
        }
        sEstadoGs = chave;
    } else { /* a variante de blocos pode mudar entre dois desenhos do mesmo estado */
        D3DPixelShader *ps = ps_escolhe(d, estado);
        if (ps != sCurPs) {
            if (sComumGpu && sTempo.quadro) sComumApi[C_PS]++;
            CADEIA_CHAMADA(CA_ESTADO, sDev->SetPixelShader(ps));
            sCurPs = ps;
        }
    }
    if (baixo) {
        float vd[4] = {(float)sAreaW / sAlvoW, (float)sAreaH / sAlvoH, 0.0f, 0.0f};
        CADEIA_CHAMADA(CA_UNIFORME, sDev->SetVertexShaderConstantF(13, vd, 1));
    }
    if (!d->vu && d->orig[0] != 0.0f && sEscF > 1.0f) {
        float bc[4] = {sEscF, 0.0f, 0.0f, 0.0f};
        CADEIA_CHAMADA(CA_UNIFORME, sDev->SetPixelShaderConstantF(10, bc, 1));
    }
    if (estado == E_TOON) {
        aplica_pipe_toon(d->pipeline);
    } else {
        aplica_pipe(d->pipeline);
    }
    if (d->tex != sCurTex) {
        D3DTexture *t = (D3DTexture *)(d->tex != 0 ? d->tex : (GsTex)sBranco);
        D3DSURFACE_DESC desc;
        if (sComumGpu && sTempo.quadro) sComumApi[C_TEX]++;
        CADEIA_CHAMADA(CA_TEXTURA, sDev->SetTexture(0, t));
        sCurTex = d->tex;
        /* o tamanho, para a arte 2D lida no ponto (gs_d3d.hlsl) */
        if (SUCCEEDED(t->GetLevelDesc(0, &desc))) {
            sCurTexW = (float)desc.Width;
            sCurTexH = (float)desc.Height;
        }
    }
    /* (BT3_AFIADO) a arte 2D afiada lê no ponto, nos centros dos texels: a mistura é do shader, e o filtro do jogo vai no c8 */
    samp = (af ? d->sampler & ~1 : d->sampler) | borda;
    if (samp != sCurSamp) {
        aplica_sampler(0, samp);
        sCurSamp = samp;
    }
    if (af && (float)(d->sampler & 1) != sCurAfJogo) {
        float c8[4] = {(float)(d->sampler & 1), 0.0f, 0.0f, 0.0f};
        CADEIA_CHAMADA(CA_UNIFORME, sDev->SetPixelShaderConstantF(8, c8, 1)); /* (só o ps_gs_af lê o c8; ninguém mais o escreve) */
        sCurAfJogo = c8[0];
    }
    if (d->misc[1] != 0.0f) {
        /* a cópia para o DATE: a do marcador nativo 5, ou a própria textura de um alvo fora da EDRAM */
        D3DTexture *f = sDateFonte != NULL ? sDateFonte : sDate;
        if (sCurDate != f) {
            if (sComumGpu && sTempo.quadro) sComumApi[C_TEX]++;
            CADEIA_CHAMADA(CA_TEXTURA, sDev->SetTexture(1, f));
            sCurDate = f;
        }
    }
    c[0] = (float)d->mode[0]; c[1] = (float)d->mode[1]; c[2] = (float)d->mode[2]; c[3] = (float)d->mode[3];
    memcpy(c + 4, d->misc, sizeof(d->misc));
    memcpy(c + 8, d->rect, sizeof(d->rect));
    c[7] *= sEscF; /* (720p, etapa 3) misc.w da arte 2D: pixels de saída por pixel do GS (0 fica 0) */
    c[12] = 1.0f / sAlvoW; c[13] = 1.0f / sAlvoH; c[14] = sCurTexW; c[15] = sCurTexH;
    if (d->mode[0] == 2) {
        /* (720p, etapa 2) um alvo como textura: o uv do gs_draw.c é normalizado pelo alvo lógico (1024 x 1024), então
           a arte 2D conta os texels nele, e o c6 leva o uv à textura de verdade (1 com a área de 1024 x 1024) */
        c[14] = (float)GS_W;
        c[15] = (float)GS_H;
    }
    if (!af && c[7] == 0.0f) {
        /* (pendência 28) o tamanho da textura (alvo.zw) só é lido pelo afiado e pela arte 2D (misc.w != 0, gs_pixel no
           gs_d3d.hlsl): nos outros desenhos (os lutadores) ele mudava a cada textura e reenviava as quatro constantes */
        c[14] = 0.0f;
        c[15] = 0.0f;
    }
    if (!sTemC || memcmp(c, sCurC, sizeof(c)) != 0) {
        CADEIA_CHAMADA(CA_UNIFORME, sDev->SetPixelShaderConstantF(0, c, 4));
        memcpy(sCurC, c, sizeof(c));
        sTemC = 1;
    }
    {
        float e[4] = {1.0f, 1.0f, 0.0f, 0.0f};
        if (d->mode[0] == 2) {
            e[0] = (float)GS_W / sAreaW; /* (etapa 3: a textura cobre a área do GS, em qualquer escala) */
            e[1] = (float)GS_H / sAreaH;
            if (!d->vu && d->orig[1] != 0.0f) {
                /* A fonte nativa ocupa o canto, inclusive no retorno ao quadro.
                   O Resolve e o DATE mantêm o tamanho físico e os retângulos reais. */
                e[0] = (float)GS_W / sAlvoW;
                e[1] = (float)GS_H / sAlvoH;
            }
        }
        if (e[0] != sCurEsc[0] || e[1] != sCurEsc[1]) {
            CADEIA_CHAMADA(CA_UNIFORME, sDev->SetPixelShaderConstantF(6, e, 1)); /* (só o gs_pixel lê o c6; ninguém mais o escreve) */
            sCurEsc[0] = e[0];
            sCurEsc[1] = e[1];
        }
    }
    if (d->blendc != sCurBlendc) {
        int b = (int)(d->blendc * 255.0f + 0.5f);
        b = b < 0 ? 0 : b > 255 ? 255 : b;
        CADEIA_CHAMADA(CA_ESTADO, sDev->SetRenderState(D3DRS_BLENDFACTOR, D3DCOLOR_ARGB(b, b, b, b)));
        sCurBlendc = d->blendc;
    }
    if (!sTemScissor || sScissor[0] != x0 || sScissor[1] != y0 || sScissor[2] != x1 || sScissor[3] != y1) {
        RECT sc;
        sc.left = x0; sc.top = y0; sc.right = x1; sc.bottom = y1;
        if (sComumGpu && sTempo.quadro) sComumApi[C_TESOURA]++;
        CADEIA_CHAMADA(CA_ESTADO, sDev->SetScissorRect(&sc));
        sScissor[0] = x0; sScissor[1] = y0; sScissor[2] = x1; sScissor[3] = y1;
        sTemScissor = 1;
    }
    area->x0 = x0; area->y0 = y0; area->x1 = x1; area->y1 = y1;
    return 1;
}

static int fba_duas(const GsDraw *d);
static void chamadas(const GsDraw *d, uint32_t ini);
static void desenha_fba(const GsDraw *d, uint32_t ini);

/* um desenho preparado: as chamadas (duas passadas no FBA com mistura pelo alfa da fonte) e o que ele sujou */
/* A classe é a mesma escolha do ps_escolhe, sem chamá-lo de novo (ele tem contadores).
   Mantém a fronteira antiga: o preparo do desenho seguinte ainda pertence ao trecho anterior.
   Assim as subclasses substituem apenas T_COMUM; a soma deve conservar essa família. */
static int comum_classe(const GsDraw *d, int af, int rapido, int trivial) {
    if (trivial) return T_C_TRIV;
    if (af) return T_C_AF;
    /* (F8, BT3_OTIM_SEMTEX) o sem textura pelo ps_gs_semt fica na classe sem; o que vai ao especializado, na rapido sem */
    if (sSemTex && d->mode[0] == 0) return rapido && d->misc[1] == 0.0f && d->mode[3] == 0 ? T_C_RAP_SEM : T_C_SEM;
    if (rapido && d->misc[1] == 0.0f && d->misc[3] == 0.0f && d->mode[3] == 0 && d->mode[0] != 2)
        return d->mode[0] ? T_C_RAP_TEX : T_C_RAP_SEM;
    return d->mode[0] == 0 ? T_C_SEM : d->mode[0] == 1 ? T_C_VRAM : d->mode[0] == 2 ? T_C_ALVO : T_C_PACOTE;
}

static void comum_poe(const GsDraw *d) {
    int c;
    unsigned i, k;
    if (!sComumGpu || !sTempo.quadro || d->vu) {
        tempo_poe(d->vu >= 1 && d->vu <= 3 ? T_VU0 + d->vu - 1 : T_COMUM);
        return;
    }
    c = comum_classe(d, afiado_usa(d, 1), (sOtim & OT_PS) != 0, (sPsTrivial & 1) != 0);
    k = sTempo.n[sTempo.buf];
    i = sTempo.buf * T_MARCAS + (k ? k - 1 : 0);
    /* Trocar alvo ou faixa também fecha o trecho, mesmo com o mesmo shader. */
    if (sTempo.cpu == c && k && (sComumAlvo[i] != d->target || sComumIni[i] / 128 != sComumDesenho / 128))
        tempo_marca(c, 0);
    else
        tempo_poe(c);
    k = sTempo.n[sTempo.buf];
    if (!k || sTempo.transbordou) return;
    i = sTempo.buf * T_MARCAS + k - 1;
    if (sComumIni[i] == ~0u) sComumIni[i] = sComumDesenho;
    sComumFim[i] = sComumDesenho;
    sComumAlvo[i] = d->target;
}

static void desenha_comum(const GsDraw *d, uint32_t ini, const Ret *a) {
    comum_poe(d);
    if (fba_duas(d)) {
        desenha_fba(d, ini);
    } else {
        chamadas(d, ini);
    }
    ret_une(&sSujo, a->x0, a->y0, a->x1, a->y1);
    if (sPipes[d->pipeline].zwrite && sPipes[d->pipeline].ztst != 0) {
        ret_une(&sSujoZ, a->x0, a->y0, a->x1, a->y1);
    }
    sConta.desenhos++;
    sConta.vertices += d->count;
    sConta.dateDes += d->misc[1] != 0.0f;
    sConta.fbaDes += d->misc[2] != 0.0f;
}

static void desenha(const GsDraw *d) {
    CadeiaEscopo ca(CA_COMUM, CA_RESTO);
    Ret a;

    if (!prepara(d, 1, &a)) {
        return;
    }
    desenha_comum(d, ~0u, &a);
    if (d->count > sConta.maiorDesenho) sConta.maiorDesenho = d->count;
}

/* F5, etapa 6: um desenho da VU1 (d->vu 1 a 3; d->first e d->count são índices de gsVuIdx), já copiado para o par
   de buffers do quadro a partir do índice ini (vu_copia). As três famílias usam o mesmo Vu0Uniform (gs_draw.c). */
static void desenha_vu(const GsDraw *d, uint32_t ini) {
    CadeiaEscopo ca(d->vu >= 1 && d->vu <= 3 ? CA_VU0 + d->vu - 1 : CA_QUADRO, CA_RESTO);
    Ret a;

    if (!prepara(d, 1 + d->vu, &a)) {
        return;
    }
    if (d->vu == 1) {
        cadeia_tex_vu(d->tex); /* (só na build de perfil) a alternância das texturas dos lutadores */
    }
    if (d->uniform != sCurUni) {
        CADEIA_CHAMADA(CA_UNIFORME, sDev->SetVertexShaderConstantF(VU_C0, (const float *)&sQ->vuUni[d->uniform], sizeof(Vu0Uniform) / 16));
        sCurUni = d->uniform;
    }
    desenha_comum(d, ini, &a);
    sConta.vuFeitos[d->vu - 1]++;
    sConta.vuTri[d->vu - 1] += d->count / 3;
}

/* (pendência 28, BT3_TOON_UNICO) o par do desenho n: TOON_FUNDE (n e n + 1 num desenho só, desenha_vu_toon), TOON_SO_A (B
   não deixa nada: só A), o motivo de não fundir (toon_par.h), ou -1 quando n e n + 1 não são as duas camadas do programa 0.
   O n já passou pelo laço do quadro (desenhável, no alvo posto). A mesma geometria vem da gravação (gs_draw.c,
   GsGpu_DrawVu0): com a chave, o desenho da camada 1 aberto logo depois da chamada da camada 0 com os mesmos vértices e a
   mesma contagem, que abriu o desenho anterior, leva src 1; daí, com a mesma contagem aqui (nada se juntou a B depois), os
   índices e os vértices dos dois são os mesmos. Os vértices não se leem aqui: com o BT3_VU1_DIRETO eles estão em memória
   de escrita combinada, que a CPU lê devagar. */
static int toon_par(const GsQuadro *q, uint32_t n, uint32_t fim) {
    const GsDraw *a = &q->draws[n], *b = a + 1;
    const Vu0Uniform *ua, *ub;
    const Pipe *pa, *pb;
    ToonLado la, lb;
    int e;
    if (n + 1 >= fim || a->vu != 1 || b->vu != 1 || a->native != 0 || b->native != 0) {
        return -1;
    }
    ua = &q->vuUni[a->uniform];
    ub = &q->vuUni[b->uniform];
    if (ua->misc[3] != 0.0f || ub->misc[3] != 1.0f) {
        return -1;
    }
    if (a->target != b->target || memcmp(a->scissor, b->scissor, sizeof(a->scissor)) != 0) {
        return TOON_R_ALVO;
    }
    pa = &sPipes[a->pipeline];
    pb = &sPipes[b->pipeline];
    la.bkey = pa->bkey; la.ztst = pa->ztst; la.zwrite = pa->zwrite; la.wmask = (int)pa->wmask;
    lb.bkey = pb->bkey; lb.ztst = pb->ztst; lb.zwrite = pb->zwrite; lb.wmask = (int)pb->wmask;
    /* (o byte do BLENDFACTOR como o prepara o põe) */
    la.fator = (int)(a->blendc * 255.0f + 0.5f);
    la.fator = la.fator < 0 ? 0 : la.fator > 255 ? 255 : la.fator;
    lb.fator = (int)(b->blendc * 255.0f + 0.5f);
    lb.fator = lb.fator < 0 ? 0 : lb.fator > 255 ? 255 : lb.fator;
    e = toon_estados(&la, &lb);
    if (e != TOON_FUNDE && (e != TOON_SO_A || lb.zwrite)) {
        return e; /* (TOON_SO_A: B sem cor e sem profundidade não precisa de mais nada) */
    }
    if (b->src != 1 || a->count != b->count || pa->topo != 0 || pb->topo != 0) {
        return TOON_R_GEOM;
    }
    /* o uniforme inteiro fora da camada (misc.w): da gravação vêm as mesmas constantes, e o misc.xyz é do contexto */
    if (memcmp(ua, ub, offsetof(Vu0Uniform, misc) + 3 * sizeof(float)) != 0 || memcmp(ua->light2, ub->light2, sizeof(ua->light2)) != 0) {
        return TOON_R_UNI;
    }
    if (e == TOON_SO_A) {
        return e; /* (B que reescreve a profundidade de A: a mesma geometria basta; o shader e o buffer dele não importam) */
    }
    if (sVuIni[n + 1] == ~0u) {
        return TOON_R_FORA;
    }
    /* os dois iriam pelo ps_gsz_tex (ps_escolhe): textura da memória do GS, sem DATE, sem arte 2D, sem teste de alfa, com o
       BT3_OTIM_PS e o recorte pelo w, sem o trivial */
    if (!(sOtim & OT_PS) || !sCorte || sPsTrivial != 0 || a->mode[0] != 1 || b->mode[0] != 1 || a->misc[1] != 0.0f ||
        b->misc[1] != 0.0f || a->misc[3] != 0.0f || b->misc[3] != 0.0f || a->mode[3] != 0 || b->mode[3] != 0) {
        return TOON_R_SHADER;
    }
    return TOON_FUNDE;
}

/* (BT3_TOON_UNICO) o par a (camada 0) e b (camada 1) num desenho só, nos índices de a (ini): o estado de a no prepara (a
   textura no estágio 0, o c0 a c3, a tesoura, o uniforme; o pipeline de a sem mistura), a textura e o sampler de b no
   estágio 5 e o modo e o misc de b no c10 e no c11 (o ps_gsz_toon) */
static void desenha_vu_toon(const GsDraw *a, const GsDraw *b, uint32_t ini) {
    CadeiaEscopo ca(CA_VU0, CA_RESTO);
    Ret r;
    float c[8];

    if (!prepara(a, E_TOON, &r)) {
        return;
    }
    cadeia_tex_vu(a->tex); /* (só na build de perfil: a textura do estágio 0) */
    if (b->tex != sToonTex) {
        if (sComumGpu && sTempo.quadro) sComumApi[C_TEX]++;
        CADEIA_CHAMADA(CA_TEXTURA, sDev->SetTexture(5, (D3DTexture *)(b->tex != 0 ? b->tex : (GsTex)sBranco)));
        sToonTex = b->tex;
    }
    if (b->sampler != sToonSamp) {
        aplica_sampler(5, b->sampler);
        sToonSamp = b->sampler;
    }
    c[0] = (float)b->mode[0]; c[1] = (float)b->mode[1]; c[2] = (float)b->mode[2]; c[3] = (float)b->mode[3];
    memcpy(c + 4, b->misc, sizeof(b->misc));
    if (!sToonTemC || memcmp(c, sToonC, sizeof(c)) != 0) {
        CADEIA_CHAMADA(CA_UNIFORME, sDev->SetPixelShaderConstantF(10, c, 2));
        memcpy(sToonC, c, sizeof(c));
        sToonTemC = 1;
    }
    if (a->uniform != sCurUni) {
        CADEIA_CHAMADA(CA_UNIFORME, sDev->SetVertexShaderConstantF(VU_C0, (const float *)&sQ->vuUni[a->uniform], sizeof(Vu0Uniform) / 16));
        sCurUni = a->uniform;
    }
    desenha_comum(a, ini, &r);
    sConta.vuFeitos[0]++;
    sConta.vuTri[0] += a->count / 3;
}

/* F5, etapa 6: os vértices e os índices dos desenhos da VU1 do quadro (as três famílias) vão para um par de buffers da GPU, o
   que não foi usado no quadro anterior. Cada desenho leva só a faixa de vértices que os índices dele tocam, e os
   índices saem já com a posição nova (o desenho começa no índice sVuIni[n]); o que não cabe fica com ~0 e é contado.
   (degrau 2, etapa 4) A conta do que cabe (vu_plano) só depende da lista e da capacidade fixa do par: com a divisão ela é
   feita na entrega, na gravação (o desenho parado), e decide também para que alvos a gravação liga o seu cleared (um alvo
   cujos desenhos são todos da VU1 que não couberam não é desenhado); sem ela, no frame_end. A cópia (vu_copia) é do
   desenho. */
static uint32_t sVuCabem; /* (vu_plano) desenhos da VU1 que couberam */
static void vu_plano_pedido(const uint32_t *pedV, const uint32_t *pedI);
static void vu_plano(const GsQuadro *q) {
    uint32_t n, f, lo, hi, nv = 0, ni = 0, pedV[3] = {0, 0, 0}, pedI[3] = {0, 0, 0};

    sVuCabem = 0;
    if (sVuCapV == 0 || (q->vuJogo < 0 && sVuVb[0] == NULL)) { /* (sem buffers: os da VU1 de fora, contados) */
        for (n = 0; n < q->drawCount; n++) {
            sVuIni[n] = ~0u;
        }
        return;
    }
    /* (F5, etapa 8, gravação) o menor e o maior índice de cada desenho vêm da faixa que a gravação guardou ao gerar os índices
       (gs_draw.c, vu_faixa): uma passada só pelos desenhos, sem reler os índices (eram uns 129 mil por quadro de luta) */
    for (n = 0; n < q->drawCount; n++) {
        const GsDraw *d = &q->draws[n];
        sVuIni[n] = ~0u;
        if (d->vu < 1 || d->vu > 3 || d->native != 0 || d->count == 0) {
            continue;
        }
        f = (uint32_t)d->vu - 1;
        lo = q->vuFaixa[2 * n];
        hi = q->vuFaixa[2 * n + 1];
        pedV[f] += hi >= lo ? hi - lo + 1 : 0;
        pedI[f] += d->count;
        if (q->vuJogo >= 0) { /* (BT3_VU1_DIRETO) já no jogo de buffers, na posição da lista: tudo cabe (a capacidade é a
                                 da gravação), nada se copia */
            sVuIni[n] = d->first;
            sVuCabem++;
            continue;
        }
        if (hi >= q->vuVertCount || hi - lo + 1 > sVuCapV - nv || d->count > sVuCapI - ni) {
            continue; /* sem espaço (ou índice fora do quadro): pulado e contado no frame_end */
        }
        sVuIni[n] = ni;
        sVuLo[n] = lo;
        sVuNv[n] = hi - lo + 1;
        nv += hi - lo + 1;
        ni += d->count;
        sVuCabem++;
    }
    vu_plano_pedido(pedV, pedI);
}

/* (vu_plano e o BT3_ENTREGA_UNICA) o pedido, mesmo o que não coube; guardado para a conferência */
static uint32_t sVuPedV[3], sVuPedI[3];
static void vu_plano_pedido(const uint32_t *pedV, const uint32_t *pedI) {
    uint32_t f;
    for (f = 0; f < 3; f++) {
        sVuPedV[f] = pedV[f];
        sVuPedI[f] = pedI[f];
        if (pedV[f] > sConta.vuMaxV[f]) sConta.vuMaxV[f] = pedV[f];
        if (pedI[f] > sConta.vuMaxI[f]) sConta.vuMaxI[f] = pedI[f];
    }
    if (pedV[0] + pedV[1] + pedV[2] > sConta.vuMaxT[0]) sConta.vuMaxT[0] = pedV[0] + pedV[1] + pedV[2];
    if (pedI[0] + pedI[1] + pedI[2] > sConta.vuMaxT[1]) sConta.vuMaxT[1] = pedI[0] + pedI[1] + pedI[2];
}

static void vu_copia(const GsQuadro *q) {
    CadeiaEscopo ca(CA_QUADRO, CA_BUFFERS);
    uint32_t n, k, nv = 0;
    float *vb = NULL;
    uint32_t *ib = NULL;

    if (sVuCabem == 0) {
        return;
    }
    sVuPar = (sVuPar + 1) % VU_PARES;
    if (sVuVb[sVuPar]->IsBusy() || sVuIb[sVuPar]->IsBusy()) {
        const char *antes = (const char *)gGsD3dEtapa;
        gGsD3dEtapa = "esperando a GPU soltar o par de buffers da VU1";
        sVuVb[sVuPar]->BlockUntilNotBusy();
        sVuIb[sVuPar]->BlockUntilNotBusy();
        gGsD3dEtapa = antes;
        sConta.vuEsperas++;
    }
    if (FAILED(sVuVb[sVuPar]->Lock(0, 0, (void **)&vb, 0)) || FAILED(sVuIb[sVuPar]->Lock(0, 0, (void **)&ib, 0))) {
        if (vb != NULL) {
            sVuVb[sVuPar]->Unlock();
        }
        for (n = 0; n < q->drawCount; n++) {
            sVuIni[n] = ~0u; /* (nada copiado: os da VU1 ficam de fora, contados) */
        }
        return;
    }
    for (n = 0; n < q->drawCount; n++) {
        const GsDraw *d = &q->draws[n];
        uint32_t ini = sVuIni[n], lo = sVuLo[n];
        if (ini == ~0u) {
            continue;
        }
        memcpy(vb + nv * 12, q->vuVerts + lo * 12, sVuNv[n] * 48);
        for (k = 0; k < d->count; k++) {
            ib[ini + k] = q->vuIdx[d->first + k] - lo + nv;
        }
        nv += sVuNv[n];
    }
    sVuIb[sVuPar]->Unlock();
    sVuVb[sVuPar]->Unlock();
}

/* o máximo de um quadro em cada buffer fixo do gs_draw.c (no começo do frame_end, com a lista completa) */
static void mem_buffers(const GsQuadro *q) {
    CadeiaEscopo ca(CA_QUADRO, CA_BUFFERS);
    if (q->vertCount > sMem.maxVerts) sMem.maxVerts = q->vertCount;
    if (q->vuVertCount > sMem.maxVu) sMem.maxVu = q->vuVertCount;
    if (q->vuIdxCount > sMem.maxIdx) sMem.maxIdx = q->vuIdxCount;
    if (q->vuUniCount > sMem.maxUni) sMem.maxUni = q->vuUniCount;
    if (q->drawCount > sMem.maxDraws) sMem.maxDraws = q->drawCount;
    if (gX360Log) { /* (pendência 37) o pico da execução inteira e da luta, no diário "memoria: pico" */
        static int config = 0;
        if (!config) {
            const unsigned cap[5] = {MAX_VERTS, MAX_VU_VERTS, MAX_VU_IDX, MAX_VU_UNIFORMS, MAX_DRAWS};
            const unsigned tam[5] = {sizeof(Vtx), 12 * sizeof(float), sizeof(uint32_t), sizeof(Vu0Uniform), sizeof(GsDraw)};
            Mem360_QuadroConfig(cap, tam);
            config = 1;
        }
        Mem360_Quadro(q->vertCount, q->vuVertCount, q->vuIdxCount, q->vuUniCount, q->drawCount);
    }
}

static void log_memoria_zera(void) {
    sMem.pressoes = sMem.descN = sMem.descBytes = sMem.esperas = sMem.acimaTeto = sMem.esperasDes = 0;
    memset(sMem.branca, 0, sizeof(sMem.branca));
    sMem.maxVerts = sMem.maxVu = sMem.maxIdx = sMem.maxUni = sMem.maxDraws = 0;
}

/* A memória no trecho de 60 quadros: bytes vivos e pendentes por classe, o resto do sistema, o mínimo livre visto,
   os descartes, as esperas pela GPU, as brancas por motivo e o máximo de cada buffer (CHEIO quando chegou ao fim). */
static void log_memoria(void) {
    unsigned nosso = sMem.vivos[CL_TEX] + sMem.vivos[CL_ALVO] + sMem.pend[CL_TEX] + sMem.pend[CL_ALVO] + sMem.buffers +
                     sMem.vivos[CL_PROF] + sMem.pend[CL_PROF];
    unsigned usado = sMem.total > sMem.livres ? sMem.total - sMem.livres : 0;
    unsigned brancas = 0;
    /* (BT3_VU1_DIRETO) a capacidade da VU1 na gravação é a dos jogos de buffers, se menor (gs_draw.c, vu_direto_liga) */
    unsigned capV = sVdN && sVuCapV < MAX_VU_VERTS ? sVuCapV : MAX_VU_VERTS;
    unsigned capI = sVdN && sVuCapI < MAX_VU_IDX ? sVuCapI : MAX_VU_IDX;
    int i;
    for (i = 1; i < BR_N; i++) {
        brancas += sMem.branca[i];
    }
    Diario_Escrever("gs_d3d:   memória: texturas %u (%u KB, teto %u MB), alvos %u (%u KB), profundidades %u (%u KB), pendentes "
                    "%u + %u + %u (%u KB + %u KB + %u KB), buffers %u KB; resto do jogo e do sistema %d MB; livres %u MB, mínimo "
                    "visto %u MB (piso %u)",
                    sMem.nVivos[CL_TEX], sMem.vivos[CL_TEX] >> 10, sMem.texTetoMb, sMem.nVivos[CL_ALVO],
                    sMem.vivos[CL_ALVO] >> 10, sMem.nVivos[CL_PROF], sMem.vivos[CL_PROF] >> 10, sMem.nPend[CL_TEX],
                    sMem.nPend[CL_ALVO], sMem.nPend[CL_PROF], sMem.pend[CL_TEX] >> 10, sMem.pend[CL_ALVO] >> 10,
                    sMem.pend[CL_PROF] >> 10, sMem.buffers >> 10, ((int)usado - (int)nosso) / (int)MB, sMem.livres >> 20,
                    sMem.livresMin >> 20, sMem.pisoMb);
    Diario_Escrever("gs_d3d:   descarte: %u pressões, %u texturas (%u KB), %u esperas pela GPU, %u da gravação pelo desenho, %u acima "
                    "do teto no trecho; desde o "
                    "começo %u pressões, %u texturas (%.0f MB), %u esperas; brancas no trecho %u (sem espaço %u, cache cheio %u, criação "
                    "%u, formato %u, alvo sem textura %u), alvos sem textura agora %u",
                    sMem.pressoes, sMem.descN, sMem.descBytes >> 10, sMem.esperas, sMem.esperasDes, sMem.acimaTeto, sMem.pressoesTot, sMem.descNTot,
                    sMem.descBytesTot / MB, sMem.esperasTot, brancas, sMem.branca[BR_ESPACO], sMem.branca[BR_CACHE],
                    sMem.branca[BR_D3D], sMem.branca[BR_FORMATO], sMem.branca[BR_ALVO], sMem.semAlvo);
    Diario_Escrever("gs_d3d:   buffers, o maior quadro do trecho: vértices %u de %u%s, VU %u de %u%s, índices %u de %u%s, "
                    "constantes %u de %u%s, desenhos %u de %u%s",
                    sMem.maxVerts, (unsigned)MAX_VERTS, sMem.maxVerts >= MAX_VERTS ? " CHEIO" : "", sMem.maxVu,
                    capV, sMem.maxVu >= capV ? " CHEIO" : "", sMem.maxIdx, capI,
                    sMem.maxIdx >= capI ? " CHEIO" : "", sMem.maxUni, (unsigned)MAX_VU_UNIFORMS,
                    sMem.maxUni >= MAX_VU_UNIFORMS ? " CHEIO" : "", sMem.maxDraws, (unsigned)MAX_DRAWS,
                    sMem.maxDraws >= MAX_DRAWS ? " CHEIO" : "");
    log_memoria_zera();
}

/* F5, etapa 6: a VU1 no trecho de 60 quadros, por família de shader: desenhos da lista feitos pela GPU e pulados
   (e deles os sem espaço), triângulos, o maior quadro de cada uma e das três juntas, os lotes de cada uma pelo
   caminho que tomaram em gs_vu1.c (shader, interpretador, não executados), os programas não reconhecidos com o tamanho, as instruções desconhecidas e os tempos por quadro. */
static void log_vu1(unsigned t) {
    char desc[160];
    int k, n = 0;

    desc[0] = '\0';
    for (k = 0; k < 8 && sVuDesc[k][1] != 0; k++) {
        n += _snprintf(desc + n, sizeof(desc) - n - 1, "%s%u instruções x%u", k ? ", " : "", sVuDesc[k][0],
                       sVuDesc[k][1]);
        if (n < 0 || n >= (int)sizeof(desc) - 1) {
            desc[sizeof(desc) - 1] = '\0';
            break;
        }
    }
    static const char *const nome[3] = {"vu0 (lutadores)", "vu4 (estágio)", "vu6 (sombra no chão)"};
    for (k = 0; k < 3; k++) {
        Diario_Escrever("gs_d3d:   VU1, desenhos: %s %u pela GPU (%u triângulos), %u pulados (%u sem espaço); no maior "
                        "quadro %u vértices e %u índices", nome[k], sConta.vuFeitos[k], sConta.vuTri[k], sConta.vuPulados[k],
                        sConta.vuSemEspaco[k], sConta.vuMaxV[k], sConta.vuMaxI[k]);
    }
    Diario_Escrever("gs_d3d:   VU1, buffers: as três no maior quadro %u de %u vértices e %u de %u índices, %u esperas pelo par; "
                    "%s, cópia %.2f ms por quadro (pior %.2f)",
                    sConta.vuMaxT[0], sVuCapV, sConta.vuMaxT[1], sVuCapI, sConta.vuEsperas,
                    sVdN ? "gravados direto em 3 jogos de buffers (BT3_VU1_DIRETO)" : "copiados para 2 pares",
                    sConta.msVuCopia / t, sConta.msVuCopiaPior);
    Diario_Escrever("gs_d3d:   VU1, lotes (shader/interpretador/não executados): vu0 %u/%u/%u, vu4 %u/%u/%u, vu6 %u/%u/%u; "
                    "não reconhecidos %u/%u (%s); instruções desconhecidas %u; tempo por quadro: gravação %.2f ms (pior "
                    "%.2f), desenho %.2f ms (pior %.2f)", sVuLotes[0][0], sVuLotes[0][1], sVuLotes[0][2],
                    sVuLotes[1][0], sVuLotes[1][1], sVuLotes[1][2], sVuLotes[2][0], sVuLotes[2][1],
                    sVuLotes[2][2], sVuLotes[3][1], sVuLotes[3][2], desc[0] ? desc : "nenhum", sVuInstrDesc,
                    sConta.msVuGrav / t, sConta.msVuGravPior, sConta.msVuDes / t, sConta.msVuDesPior);
}

static void log_vu1_zera(void) {
    memset(sVuLotes, 0, sizeof(sVuLotes));
    memset(sVuDesc, 0, sizeof(sVuDesc));
    sVuInstrDesc = 0;
}

/* F5, etapa 7: a profundidade no trecho, por quadro: resolves e restauros com os pixels, as visitas que usaram z,
   a CPU das chamadas e a GPU estimada pelo autoteste (ms por pixel de um alvo inteiro), com a da cor ao lado */
static void log_prof(unsigned t) {
    double px = (double)sAlvoW * sAlvoH, gz = (sConta.zResPx * sMsZRes + sConta.zRestPx * sMsZRest) / px / t,
           gc = (sConta.corResPx * sMsCorRes + sConta.corRestPx * sMsCorRest) / px / t;
    if (sModoZ == 0) {
        return;
    }
    Diario_Escrever("gs_d3d:   profundidade (modo %d), por quadro: %.1f resolves (%.0f mil pixels), %.1f restauros (%.0f mil "
                    "pixels), %.1f visitas com z de %.1f trocas (%.1f com a profundidade ainda na EDRAM), %u sem textura no trecho; CPU %.3f ms (pior %.3f); GPU "
                    "estimada %.2f ms (a cor: %.2f ms); %u alvos com profundidade (%u KB)",
                    sModoZ, (double)sConta.zRes / t, sConta.zResPx / t / 1000.0, (double)sConta.zRest / t,
                    sConta.zRestPx / t / 1000.0, (double)sConta.zVisitas / t, (double)sConta.trocas / t, (double)sConta.zMantida / t,
                    sConta.zSemTex,
                    sConta.msZ / t, sConta.msZPior, gz, gc, sMem.nVivos[CL_PROF], sMem.vivos[CL_PROF] >> 10);
}

/* F5, etapa 7, segunda parte: as nativas feitas e puladas por motivo, as tabelas por tipo, o DATE, o FBA, o alfa alto
   e a extensão do que cada alvo tem desenhado (a sonda da seção 5 da especificação) */
static void log_nativas(unsigned t) {
    char tipos[256], ext[512];
    int i, n = 0, m = 0;
    tipos[0] = ext[0] = '\0';
    for (i = 0; i < sTabTipoN; i++) {
        int k = _snprintf(tipos + n, sizeof(tipos) - n - 1, "%s%s mistura 0x%03X máscara %X: %u", i ? "; " : "",
                          sTabTipo[i].src ? "ids" : "névoa", sTabTipo[i].chave & 0x1FF, (sTabTipo[i].chave >> 16) & 15,
                          sTabTipo[i].n);
        if (k < 0) {
            tipos[sizeof(tipos) - 1] = '\0';
            break;
        }
        n += k;
    }
    for (i = 0; i < sQ->targetCount; i++) {
        const Ret *c = &sAlvoD[i].conteudo;
        int k;
        if (c->x1 <= c->x0) {
            continue;
        }
        /* (720p, etapa 3) em pixels do GS, para comparar as escalas */
        k = _snprintf(ext + m, sizeof(ext) - m - 1, "%s%d: %dx%d+%d+%d", m ? ", " : "", i, esc_gs(c->x1 - c->x0, sEscN, sEscD),
                      esc_gs(c->y1 - c->y0, sEscN, sEscD), c->x0 * sEscD / sEscN, c->y0 * sEscD / sEscN);
        if (k < 0) {
            ext[sizeof(ext) - 1] = '\0';
            break;
        }
        m += k;
    }
    Diario_Escrever("gs_d3d:   nativas feitas: contorno %u, tabela %u, cópia dos ids %u (%.0f mil pixels de passada por quadro); "
                    "puladas: contorno %u, tabela %u (desligada %u, sem tabela %u, sem profundidade %u, alvo não limpo %u, sem "
                    "a cópia dos ids %u), cópia %u; tabelas com a cópia de outro quadro %u; sincronizações da profundidade %u; "
                    "BT3_NATIVOS=%u, BT3_FX_OFF=%u",
                    sConta.natCont, sConta.natTab, sConta.natIds, sConta.natPx / t / 1000.0, sConta.natContSem,
                    sConta.semNativo[3], sConta.natTabSem[0], sConta.natTabSem[1], sConta.natTabSem[2], sConta.natTabSem[3],
                    sConta.natTabSem[4], sConta.natIdsSem + sConta.semNativo[4], sConta.natIdsVelhos, sConta.natZSinc, sNativos,
                    gsFxOff);
    Diario_Escrever("gs_d3d:   tabelas por tipo: %s", tipos[0] ? tipos : "nenhuma");
    Diario_Escrever("gs_d3d:   DATE: %u marcadores (%u resolvidos, %u lidos da textura do alvo), %u desenhos; FBA: %u desenhos, %u "
                    "em duas passadas (%u sem escrita de alfa); alfa de vértice acima de 0x80 em %u de %u desenhos que "
                    "escrevem alfa (um quadro)", sConta.dateMarc, sConta.dateRes, sConta.dateTex, sConta.dateDes, sConta.fbaDes,
                    sConta.fbaDuas, sConta.fbaSemA, sConta.alfaAlto, sConta.alfaAltoDes);
    Diario_Escrever("gs_d3d:   extensão desenhada por alvo (largura x altura + x + y): %s; além da área de %dx%d: %u desenhos "
                    "e %u nativas cortados, %u leituras de alvo", ext[0] ? ext : "nenhum", sAreaW, sAreaH, sConta.cortados,
                    sConta.cortadosNat, sConta.lidosAlem);
    sTabTipoN = 0;
}

/* (F5, etapa 8) Os tempos por passada no trecho, por quadro (média e pior), em ms: a GPU por classe, sem o custo das
   marcas (o trecho vazio de cada quadro vezes os trechos da classe), a medição (esse custo somado) e o que não bateu
   entre a soma e o quadro da GPU (da primeira à última marca); o limite da espera da GPU pela CPU dentro das classes; a
   CPU do fim do quadro pelas mesmas classes, contra o fim do quadro medido pelo QueryPerformanceCounter. */
static void tempo_zera(void) {
    memset(sTempo.gSoma, 0, sizeof(sTempo.gSoma));
    memset(sTempo.gEsp, 0, sizeof(sTempo.gEsp));
    memset(sTempo.cSoma, 0, sizeof(sTempo.cSoma));
    memset(sTempo.gTrechos, 0, sizeof(sTempo.gTrechos));
    memset(sTempo.gPior, 0, sizeof(sTempo.gPior));
    memset(sTempo.cPior, 0, sizeof(sTempo.cPior));
    sTempo.quadroSoma = sTempo.esperaTiques = 0;
    sTempo.lidos = sTempo.descartados = sTempo.perdidos = sTempo.esperas = sTempo.cQuadros = 0;
    sTempo.quadroPior = sTempo.medPior = sTempo.cFim = 0.0;
}

static int tempo_junta(char *s, int n, int tam, const char *nome, double a, double b) {
    int k;
    if (n >= tam - 1) {
        return n;
    }
    k = _snprintf(s + n, tam - n - 1, "%s%s %.2f (%.2f)", n ? "; " : "", nome, a, b);
    if (k < 0) {
        s[tam - 1] = '\0';
        return tam - 1;
    }
    return n + k;
}

static void log_tempos(double msQuadro) {
    char lg[768], le[768], lc[768];
    int ng = 0, ne = 0, nc = 0, c;
    double q = (double)sTempo.lidos, f = sTempo.freq, vazio, soma = 0.0, esp = 0.0, med, tot, marcas = 0.0, cs = 0.0;
    if (!sTempo.ligado) {
        return;
    }
    lg[0] = le[0] = lc[0] = '\0';
    if (sTempo.lidos > 0) {
        vazio = (double)sTempo.gSoma[T_MED] / q; /* tiques: o custo de uma marca (um trecho vazio por quadro) */
        for (c = 0; c < T_GPU_N; c++) {
            double v = ((double)sTempo.gSoma[c] - (double)sTempo.gTrechos[c] * vazio) / q / f,
                   e = (double)sTempo.gEsp[c] / q / f;
            marcas += (double)sTempo.gTrechos[c] / q;
            if (c == T_MED || (c == T_FXAA && !sFxaa)) { /* (sem o BT3_FXAA, a linha de antes) */
                continue;
            }
            soma += v;
            esp += e;
            ng = tempo_junta(lg, ng, sizeof(lg), kTempoNome[c], v, sTempo.gPior[c]);
            if (e >= 0.005 && ne < (int)sizeof(le) - 1) {
                int k = _snprintf(le + ne, sizeof(le) - ne - 1, "; %s %.2f", kTempoNome[c], e);
                ne = k < 0 ? (int)sizeof(le) - 1 : ne + k;
                le[sizeof(le) - 1] = '\0';
            }
        }
        med = vazio * marcas / f;
        tot = (double)sTempo.quadroSoma / q / f;
        Diario_Escrever("gs_d3d:   tempos, GPU por quadro (ms, média e pior): quadro %.2f (pior %.2f) de %.2f do quadro "
                        "inteiro, em %u quadros lidos (%u descartados por captura ou mais de %u marcas, %u com marca "
                        "perdida, %u esperas pela cerca, %.3f ms); medição %.2f (pior %.2f): %.1f marcas por quadro, %.1f "
                        "us cada; soma das classes %.2f; não bateu %.3f",
                        tot, sTempo.quadroPior, msQuadro, sTempo.lidos, sTempo.descartados, (unsigned)T_MARCAS,
                        sTempo.perdidos, sTempo.esperas, (double)sTempo.esperaTiques / f, med, sTempo.medPior, marcas + 1.0,
                        vazio / f * 1000.0, soma, tot - soma - med);
        Diario_Escrever("gs_d3d:   tempos, GPU por classe: %s", lg);
        Diario_Escrever("gs_d3d:   tempos, a GPU pode ter esperado pela CPU (limite, ms por quadro): %.2f%s", esp, le);
    } else {
        Diario_Escrever("gs_d3d:   tempos, GPU: nenhum quadro lido no trecho (%u descartados, %u com marca perdida)",
                        sTempo.descartados, sTempo.perdidos);
    }
    if (sTempo.cQuadros > 0) {
        double qc = (double)sTempo.cQuadros;
        for (c = 0; c < T_N; c++) {
            double v = (double)sTempo.cSoma[c] / qc / f;
            cs += v;
            if (c == T_FXAA && !sFxaa) {
                continue; /* (sem o BT3_FXAA, a linha de antes) */
            }
            nc = tempo_junta(lc, nc, sizeof(lc), kTempoNome[c], v, sTempo.cPior[c]);
        }
        Diario_Escrever("gs_d3d:   tempos, CPU do fim do quadro (ms, média e pior; %u quadros): fim do quadro %.2f, soma das "
                        "classes %.2f, não bateu %.3f; %s", sTempo.cQuadros, sTempo.cFim / qc, cs, sTempo.cFim / qc - cs, lc);
    }
    tempo_zera();
}

static void turno_log(unsigned t); /* (BT3_VISTAS_TURNO, com as nativas 6 e 7) */
static void eu_log(int final);     /* (BT3_ENTREGA_UNICA) */
static void log_quadros(void) {
    if (!gX360Log) return;
    /* os tempos sem os quadros que tiveram captura (cada uma pesa centenas de ms e encobria o resto) */
    unsigned q = sConta.quadros, t = sConta.quadros + sConta.capturas;
    int i;
    /* (os descartes acumulados, antes de zerar os do trecho) */
    sDescAntes[0] += sConta.semVu;
    for (i = 1; i <= 4; i++) {
        sDescAntes[i] += sConta.semNativo[i];
    }
    sDescAntes[5] += sConta.semFb;
    sDescAntes[6] += sConta.semTextura;
    if (Passos_Medindo()) {
        memset(&sConta, 0, sizeof(sConta));
        log_memoria_zera();
        log_vu1_zera();
        sTabTipoN = 0;
        tempo_zera();
        memset(&sOt, 0, sizeof(sOt)); /* (720p, retomada) */
        sAfDes = 0; /* (720p, BT3_AFIADO) */
        sFxaaN = 0; /* (720p, BT3_FXAA) */
        memset(&sEd, 0, sizeof(sEd)); /* (720p, BT3_EDRAM_RESIDENTE) */
        turno_log(0); /* (BT3_VISTAS_TURNO: só zera) */
        return;
    }
    if (q == 0) {
        q = 1;
    }
    Diario_Escrever("gs_d3d: quadro %u: %u quadros sem captura: quadro inteiro %.2f ms (pior %.2f), dos quais fim do quadro "
                    "%.2f (pior %.2f) e nele o Present %.2f (pior %.2f); jogo e gravação %.2f; %u acima de 16,7 e %u acima "
                    "de 33,4 ms; %u capturas, %.1f ms cada", sQ->quadro, sConta.quadros, sConta.msQuadro / q, sConta.msQuadroPior,
                    sConta.msFim / q, sConta.msFimPior, sConta.msPresent / q, sConta.msPresentPior,
                    (sConta.msQuadro - sConta.msFim) / q, sConta.acima16, sConta.acima33, sConta.capturas,
                    sConta.capturas ? sConta.msCaptura / sConta.capturas : 0.0);
    Diario_Escrever("gs_d3d:   por quadro: %.1f desenhos, %.0f vértices, %.1f trocas de alvo; maior desenho %u vértices",
                    (double)sConta.desenhos / t, (double)sConta.vertices / t, (double)sConta.trocas / t, sConta.maiorDesenho);
    Diario_Escrever("gs_d3d:   %u texturas novas (%u KB de textura viva, %d no cache), %d alvos, %d pipelines; fora: %u VU1, "
                    "nativos %u/%u/%u/%u (contorno, chave, tabela, ids), %u imagens direto no quadro, %u texturas recusadas; "
                    "%u MB livres", sConta.texNovas, sMem.vivos[CL_TEX] >> 10, sQ->texCount, sQ->targetCount, sPipeCount, sConta.semVu,
                    sConta.semNativo[1], sConta.semNativo[2], sConta.semNativo[3], sConta.semNativo[4], sConta.semFb,
                    sConta.semTextura, mb_livres());
    if (sMipmap) {
        Diario_Escrever("gs_d3d:   mipmap: %u texturas com níveis no trecho, %.2f ms ao todo, a pior %.2f ms (o nível 0 e os outros, "
                        "tiled, na thread que envia); %u de lutador sem níveis (BT3_MIPMAP_LUTADOR)", sMipTex, picos_ms(sMipTiques),
                        picos_ms(sMipPiorTiques), sMipLutSem);
        sMipLutSem = 0;
        sMipTex = 0;
        sMipTiques = 0;
        sMipPiorTiques = 0;
    }
    log_vu1(t);
    log_vu1_zera();
    log_prof(t);
    log_nativas(t);
    otim_log(t); /* (720p, retomada) */
    afiado_log(t); /* (720p, BT3_AFIADO) */
    fxaa_log(t);   /* (720p, BT3_FXAA) */
    ed_log(t);   /* (720p, BT3_EDRAM_RESIDENTE) */
    ms_log();    /* (F8, BT3_MSAA) */
    turno_log(t); /* (BT3_VISTAS_TURNO) */
    eu_log(0);    /* (BT3_ENTREGA_UNICA) */
    log_tempos(sConta.msQuadro / q);
    log_memoria();
    if (sDiv) {
        GsDraw_DesenhoResumo(); /* gs_draw.c: a entrega (retratos, os que não couberam, o tempo) */
    }
    memset(&sConta, 0, sizeof(sConta));
}

/* (profundidade) se algum desenho da visita que começa em n, no alvo t, testa ou escreve z: só então a profundidade
   do alvo volta para a EDRAM (as trocas de alvo das passadas de tela, que não usam z, não pagam o restauro) */
static int usa_z(uint32_t n, int t) {
    if (sModoZ == 0) {
        return 0;
    }
    for (; n < sQ->drawCount; n++) {
        const GsDraw *d = &sQ->draws[n];
        if (d->native != 0 || (d->vu && sVuIni[n] == ~0u)) {
            continue; /* (os pulados não mudam de alvo) */
        }
        if (d->target != t) {
            return 0;
        }
        if (sPipes[d->pipeline].zwrite || sPipes[d->pipeline].ztst >= 2) {
            return 1;
        }
    }
    return 0;
}

/* ---- as passadas nativas (F5, etapa 7, segunda parte; docs/x360/formatos/gs-nativos.md) ------------------------ */

/* a máscara de escrita do D3D a partir da do GS (GS_CC_*) */
static DWORD mascara(uint32_t wmask) {
    return ((wmask & GS_CC_R) ? D3DCOLORWRITEENABLE_RED : 0) | ((wmask & GS_CC_G) ? D3DCOLORWRITEENABLE_GREEN : 0) |
           ((wmask & GS_CC_B) ? D3DCOLORWRITEENABLE_BLUE : 0) | ((wmask & GS_CC_A) ? D3DCOLORWRITEENABLE_ALPHA : 0);
}

/* a tesoura de uma nativa, dentro do alvo; 0: vazia */
static int nat_ret(const GsDraw *d, Ret *r) {
    r->x0 = d->scissor[0];
    r->y0 = d->scissor[1];
    r->x1 = d->scissor[0] + d->scissor[2];
    r->y1 = d->scissor[1] + d->scissor[3];
    if (esc_prende(&r->x0, &r->y0, &r->x1, &r->y1, sAreaW, sAreaH)) {
        corte_conta(d, 1);
    }
    r->x0 = esc_px(r->x0, sEscN, sEscD); /* (720p, etapa 3: em pixels de saída, a regra do prepara) */
    r->y0 = esc_px(r->y0, sEscN, sEscD);
    r->x1 = esc_px(r->x1, sEscN, sEscD);
    r->y1 = esc_px(r->y1, sEscN, sEscD);
    return r->x1 > r->x0 && r->y1 > r->y0;
}

static void nat_textura(DWORD estagio, D3DTexture *t) {
    if (sComumGpu && sTempo.quadro) sComumApi[C_TEX]++;
    sDev->SetTexture(estagio, t);
    aplica_sampler(estagio, 2 | 4); /* no ponto, presa na borda */
}

/* Um retângulo do alvo na EDRAM pelo pixel shader ps (vs_copia; o shader lê pelo VPOS). A mistura e a escrita são do
   chamador; sem profundidade nem tesoura. Os estágios 2 a 4 saem presos a nada depois (as texturas deles são destino
   de Resolve). */
static void passada(D3DPixelShader *ps, const Ret *r) {
    struct { float x, y, u, v; } q[4];
    float cx0 = (float)r->x0 / sPostaW * 2.0f - 1.0f, cx1 = (float)r->x1 / sPostaW * 2.0f - 1.0f; /* (sAlvoW sem a chave) */
    float cy0 = 1.0f - (float)r->y0 / sPostaH * 2.0f, cy1 = 1.0f - (float)r->y1 / sPostaH * 2.0f;
    DWORD k;
    q[0].x = cx0; q[0].y = cy0; q[1].x = cx1; q[1].y = cy0; q[2].x = cx0; q[2].y = cy1; q[3].x = cx1; q[3].y = cy1;
    for (k = 0; k < 4; k++) {
        q[k].u = q[k].v = 0.0f;
    }
    sDev->SetVertexDeclaration(sDeclCopia);
    sDev->SetVertexShader(sVsCopia);
    if (sComumGpu && sTempo.quadro) sComumApi[C_PS]++;
    sDev->SetPixelShader(ps);
    sDev->SetRenderState(D3DRS_ZENABLE, FALSE);
    sDev->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
    sDev->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
    if (sComumGpu && sTempo.quadro) sComumApi[C_UP]++;
    sDev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, q, sizeof(q[0]));
    for (k = 2; k <= 4; k++) {
        if (sComumGpu && sTempo.quadro) sComumApi[C_TEX]++;
        sDev->SetTexture(k, NULL);
    }
    ret_une(&sSujo, r->x0, r->y0, r->x1, r->y1);
    sConta.natPx += (double)(r->x1 - r->x0) * (r->y1 - r->y0);
    esquece_estado();
}

/* a passada de tabela em si: estágio 2 a profundidade (src 0), 3 a cópia dos ids, 4 a tabela */
static void nat_tabela_passa(int src, float zmax, D3DTexture *z, D3DTexture *clut, const Ret *r) {
    float c[8] = {(float)src, zmax, 0.0f, 0.0f, 1.0f / sIdsW, 1.0f / sIdsH, 1.0f / sAlvoW, 1.0f / sAlvoH};
    nat_textura(2, z != NULL ? z : sBranco);
    nat_textura(3, sIds);
    nat_textura(4, clut);
    sDev->SetPixelShaderConstantF(4, c, 2);
    passada((sOtim & OT_NEVOA) ? sPsTabFonte[src != 0] : sPsTabela, r); /* (720p, retomada) */
}

/* o contorno em si: tira 0x64 da cor (REVSUBTRACT, ONE, ONE) nas arestas dos ids, o alfa intocado. (720p, etapa 3) passo:
   o vizinho em texels da cópia dos ids, um pixel do GS (a escala; o outline.frag do PC anda em pixels do PS2, e a linha
   fica com a grossura do PS2); o autoteste passa 1, o pixel ao lado do padrão dele */
static void nat_contorno_passa(const Ret *r, float passo) {
    float c[8] = {0.0f, 0.0f, 100.0f / 255.0f, passo, 1.0f / sIdsW, 1.0f / sIdsH, 1.0f / sAlvoW, 1.0f / sAlvoH};
    sDev->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
    sDev->SetRenderState(D3DRS_SEPARATEALPHABLENDENABLE, FALSE);
    sDev->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_ONE);
    sDev->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_ONE);
    sDev->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_REVSUBTRACT);
    sDev->SetRenderState(D3DRS_COLORWRITEENABLE, D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN | D3DCOLORWRITEENABLE_BLUE);
    nat_textura(3, sIds);
    sDev->SetPixelShaderConstantF(4, c, 2);
    passada(sPsContorno, r);
}

/* o alvo de uma nativa na EDRAM (com a profundidade se os desenhos seguintes da visita a usam) */
static void nat_entra(int t, uint32_t n, int *cur) {
    LOTES_GRANDE(t, cur); /* (BT3_GS_LOTES: a pequena prevista não serve a uma nativa) */
    if (*cur != t || sResidente != t) {
        entra_na_edram(t, usa_z(n, t));
        *cur = t;
    }
}

/* ---- o filme direto (F6, etapa 6, BT3_FILME=1; port/x360/src/f2/filme360.c, docs/x360/plano/F6/06.md, seção 5) ------

   Quatro vagas, cada uma uma textura D3DFMT_LIN_L8 de 512 x 672 pelo XG (Y nas linhas 0 a 447; Cb nas colunas 0 a 255 e
   Cr nas 256 a 511 das linhas 448 a 671), 336 KB, criadas na primeira imagem de um filme e soltas depois do fim dele.
   A imagem n vai para a vaga n % 4. A thread do jogo (GsD3d_FilmeVaga) espera a vaga ficar livre, escreve o número, a
   marca ocupada e copia os planos; a gravação leva o número no desenho do quadro (GsGpu_FbUpload, `first`); esta
   thread (a dona do dispositivo) desenha a vaga no alvo pelo ps_filme e, no fim do quadro, guarda a cerca dela. A vaga
   fica livre quando a cerca passou (a GPU leu), ou quando uma imagem mais nova já foi desenhada e ela não (uma imagem
   pulada nunca vai ser desenhada: a lista anda em ordem). O jogo nunca pergunta à GPU (IsBusy é da dona). Quatro vagas
   são quatro imagens de folga, oito campos: o desenho anda no máximo dois quadros atrás do jogo. Uma vaga ainda ocupada
   depois de 100 ms é escrita assim mesmo (contada: a imagem pode sair trocada, nunca trava). */
#define FILME_VAGAS 4
#define FILME_W 512
#define FILME_H 448
static TexXg *sFilmeTex[FILME_VAGAS];
static unsigned sFilmeLocal[FILME_VAGAS], sFilmeTipo[FILME_VAGAS];
static volatile unsigned sFilmeImagemDa[FILME_VAGAS]; /* (jogo) o número da imagem na vaga */
static volatile LONG sFilmeOcupada[FILME_VAGAS];      /* (jogo põe 1, desenho põe 0) escrita e a GPU ainda não a leu */
static unsigned sFilmeDesenhadaDa[FILME_VAGAS];       /* (desenho) o número que ele desenhou dela */
static DWORD sFilmeCerca[FILME_VAGAS];                /* (desenho) a cerca do quadro que a desenhou */
static int sFilmeNoQuadro[FILME_VAGAS];               /* (desenho) desenhada no quadro atual: recebe a cerca do fim */
static unsigned sFilmeUltima;                         /* (desenho) o maior número desenhado */
/* 0 sem vagas; 1 vivas; 2 o filme fechou (o jogo pediu para soltar); 3 o desenho está soltando */
static volatile LONG sFilmeEstado;
static unsigned sFilmeSoltarQuadros, sFilmeDes, sFilmeTrocadas, sFilmePuladas; /* (desenho) */
static unsigned sFilmeEsperas, sFilmeForcadas, sFilmeFalhou;                    /* (jogo) */
static unsigned sFilmeCapturaPedida; /* só o jogo escreve; o índice global, que não reinicia */
static volatile unsigned sFilmeCapturaFeita; /* só o desenho escreve, depois do arquivo */

/* Só no diagnóstico de capturas: impedir que o próximo número global ou o fechamento esconda a imagem pedida
   antes de a gravação consumir sua cadeia. Espera limitada, fora do mixer e da DPC. O arquivo ausente segue falha. */
extern "C" void GsD3d_FilmeEsperaCaptura(void) {
    if (sFilmeCapturaPedida != 0) {
        LARGE_INTEGER t;
        QueryPerformanceCounter(&t);
        while (sFilmeCapturaFeita < sFilmeCapturaPedida && ms_desde(&t) < 2000.0) Sleep(1);
        if (sFilmeCapturaFeita < sFilmeCapturaPedida)
            Diario_Escrever("gs_d3d: ERRO: captura do filme %u não chegou em 2 s", sFilmeCapturaPedida);
        sFilmeCapturaPedida = 0;
    }
}


/* (thread do jogo) a vaga da imagem `imagem`, livre, para os planos; 0 sem memória (a imagem não aparece) */
extern "C" int GsD3d_FilmeVaga(unsigned imagem, unsigned local, unsigned tipo, unsigned char **dados, unsigned *pitch, double *msEspera) {
    int k;
    static int shots = -1;
    GsD3d_FilmeEsperaCaptura();
    if (shots < 0) shots = env_num("BT3_FILME_SHOTS", 0) == 1;
    *msEspera = 0.0;
    if (sDev == NULL) {
        return 0; /* (sem o backend da GPU ninguém desenharia nem soltaria as vagas) */
    }
    for (;;) {
        LONG e = sFilmeEstado;
        if (e == 1) {
            break;
        }
        if (e == 2) {
            if (InterlockedCompareExchange(&sFilmeEstado, 1, 2) == 2) {
                break; /* (outro filme antes de o desenho soltar: as vagas ficam) */
            }
            continue;
        }
        if (e == 3) {
            Sleep(1); /* (o desenho está soltando as do filme anterior) */
            continue;
        }
        if (sFilmeFalhou) {
            return 0;
        }
        for (k = 0; k < FILME_VAGAS; k++) {
            sFilmeTex[k] = xg_cria(FILME_W, FILME_H * 3 / 2, D3DFMT_LIN_L8);
            if (sFilmeTex[k] == NULL) {
                while (k-- > 0) {
                    xg_libera(&sFilmeTex[k]->cab);
                    sFilmeTex[k] = NULL;
                }
                sFilmeFalhou = 1;
                Diario_Escrever("gs_d3d: filme: SEM MEMÓRIA para as %d vagas: o filme segue sem imagem", FILME_VAGAS);
                return 0;
            }
            sFilmeImagemDa[k] = 0;
            sFilmeOcupada[k] = 0;
            sFilmeDesenhadaDa[k] = 0;
            sFilmeNoQuadro[k] = 0;
        }
        {
            MEMORYSTATUS m;
            GlobalMemoryStatus(&m);
            Diario_Escrever("gs_d3d: filme: %d vagas L8 de %u x %u (pitch %u, %u KB cada); %u KB livres", FILME_VAGAS, FILME_W,
                            FILME_H * 3 / 2, sFilmeTex[0]->pitch, sFilmeTex[0]->bytes >> 10, (unsigned)(m.dwAvailPhys >> 10));
        }
        sFilmeEsperas = sFilmeForcadas = 0;
        InterlockedExchange(&sFilmeEstado, 1);
        break;
    }
    k = (int)(imagem % FILME_VAGAS);
    if (sFilmeOcupada[k]) {
        LARGE_INTEGER t0;
        QueryPerformanceCounter(&t0);
        sFilmeEsperas++;
        while (sFilmeOcupada[k]) {
            if (ms_desde(&t0) > 100.0) {
                sFilmeForcadas++;
                break;
            }
            Sleep(1);
        }
        *msEspera = ms_desde(&t0);
    }
    sFilmeLocal[k] = local;
    sFilmeTipo[k] = tipo;
    sFilmeImagemDa[k] = imagem;
    __lwsync(); /* (o número antes da marca: quem vê a vaga ocupada vê o número novo) */
    sFilmeOcupada[k] = 1;
    *dados = (unsigned char *)sFilmeTex[k]->dados;
    *pitch = sFilmeTex[k]->pitch;
    if (shots && (local == 0 || local == 1000 || local == 2000 || local == (tipo == 2 ? 4199u : 2809u)))
        sFilmeCapturaPedida = imagem;
    return 1;
}

/* (thread do jogo) o filme fechou: o desenho solta as vagas quando a GPU terminar com elas */
extern "C" void GsD3d_FilmeFim(void) {
    sFilmeFalhou = 0;
    sFilmeSoltarQuadros = 0;
    InterlockedCompareExchange(&sFilmeEstado, 2, 1);
}

/* native 100/101 com o número de uma imagem do filme: a vaga no alvo, de (0, 0) a (512, 448) do GS, no lugar em que o PC
   copia a memória de vídeo (depois da limpeza, antes do fade). Sem mistura, sem profundidade, alfa 1 (0x80 ou mais). */
static void filme_desenha(const GsDraw *d, uint32_t n, int *cur) {
    unsigned im = d->first;
    int k = (int)(im % FILME_VAGAS), w = esc_px(FILME_W, sEscN, sEscD), h = esc_px(FILME_H, sEscN, sEscD);
    TexXg *x = sFilmeTex[k];
    if (x == NULL) {
        sConta.semFb++;
        return;
    }
    if (sFilmeImagemDa[k] != im) {
        sFilmeTrocadas++; /* (o jogo já pôs outra: a vaga voltou cedo demais; desenhada assim mesmo) */
    }
    nat_entra(d->target, n, cur);
    sQ->targets[d->target].cleared = 1;
    tempo_poe(T_FILME);
    sDev->SetRenderState(D3DRS_ZENABLE, FALSE);
    sDev->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
    sDev->SetRenderState(D3DRS_COLORWRITEENABLE, D3DCOLORWRITEENABLE_ALL);
    quad(&x->cab, sPsFilme, sPostaW, sPostaH, 0.0f, 0.0f, (float)w, (float)h, 0.0f, 0.0f, 1.0f, 1.0f, 0);
    if (sComumGpu && sTempo.quadro) sComumApi[C_TEX]++;
    sDev->SetTexture(0, NULL);
    sCurTex = (GsTex)-1;
    ret_une(&sSujo, 0, 0, w, h);
    sFilmeDesenhadaDa[k] = im;
    sFilmeNoQuadro[k] = 1;
    if (im > sFilmeUltima) {
        sFilmeUltima = im;
    }
    sFilmeDes++;
    sFilmeAlvoAtual = d->target;
    sFilmeAtual.global = im;
    sFilmeAtual.local = sFilmeLocal[k];
    sFilmeAtual.tipo = sFilmeTipo[k];
    sFilmeAtual.quadro = sQ->quadro;
    /* A captura é do resultado do ps_filme, antes do fade. Assim a imagem 0 também é conferível.
       Resolve o alvo pela mesma regra do fim do quadro; a próxima primitiva restaura seus estados. */
    {
        static int shots = -1;
        unsigned local = sFilmeLocal[k], ultima = sFilmeTipo[k] == 2 ? 4199 : 2809;
        if (shots < 0) shots = env_num("BT3_FILME_SHOTS", 0) == 1;
        if (shots && (local == 0 || local == 1000 || local == 2000 || local == ultima)) {
            char arquivo[40];
            if (sEdRes) ed_descarrega(d->target, ED_LEITURA);
            else sai_da_edram();
            _snprintf(arquivo, sizeof(arquivo), "filme_%s_%05u.ppm", sFilmeTipo[k] == 2 ? "ed" : "op", local);
            captura(d->target, sAlvoD[d->target].tex, arquivo);
            __lwsync();
            sFilmeCapturaFeita = im;
            esquece_estado();
            *cur = -1;
        }
    }
}

/* SamplesPlayed volta ao vblank por tempo de parede, e procura o bloco PCM correspondente no histórico.
   O tempo do mftb é calibrado contra QPC desde a instalação da callback. Não zera a posição na primeira amostra. */
static void filme_apresentou(void) {
    D3DSWAP_STATUS st;
    DWORD ult;
    sDev->QuerySwapStatus(&st);
    sFilmeAtual.swap = st.Swap;
    sFilmePres[st.Swap % TELA_N] = sFilmeAtual;
    if (!sTelaTem) return;
    ult = sTelaUlt;
    __lwsync();
    if (!sFilmeTem) { sFilmeFeito = ult - 1; sFilmeTem = 1; }
    if (ult - sFilmeFeito > TELA_N / 2) {
        Diario_Escrever("filme_av: LACUNA nas trocas de vídeo");
        sFilmeFeito = ult - 1;
    }
    while (sFilmeFeito != ult) {
        DWORD troca = ++sFilmeFeito;
        const FilmePres *p = &sFilmePres[troca % TELA_N];
        const TelaEnt *e = &sTelaEnt[troca % TELA_N];
        if (p->swap == troca && p->global == 0 && e->swap == troca && sFilmeVisto.global != 0) {
            LARGE_INTEGER agora;
            unsigned __int64 tbAgora = __mftb();
            double tbPorMs;
            QueryPerformanceCounter(&agora);
            tbPorMs = (double)(tbAgora - sVbTb0) * (double)sFreq.QuadPart /
                       ((double)(agora.QuadPart - sVbQ0.QuadPart) * 1000.0);
            Diario_Escrever("filme_av_fim: tipo=%u global=%u imagem=%u tb=%I64u tb_ms=%.3f",
                            sFilmeVisto.tipo, sFilmeVisto.global, sFilmeVisto.local, e->tb, tbPorMs);
            memset(&sFilmeVisto, 0, sizeof(sFilmeVisto));
        }
        if (p->swap == troca && p->global != 0 && e->swap == troca) {
            LARGE_INTEGER agora;
            MEMORYSTATUS mem;
            SomFilmeAmostra a;
            unsigned __int64 tb = e->tb, tbAgora = __mftb();
            double tbPorMs;
            sFilmeVisto = *p;
            QueryPerformanceCounter(&agora);
            tbPorMs = (double)(tbAgora - sVbTb0) * (double)sFreq.QuadPart /
                       ((double)(agora.QuadPart - sVbQ0.QuadPart) * 1000.0);
            Som360_FilmeAmostra(tb, tbPorMs, &a);
            GlobalMemoryStatus(&mem);
            Diario_Escrever("filme_av: tipo=%u global=%u imagem=%u quadro=%u swap=%u vb=%u tb=%I64u tb_ms=%.3f "
                            "valido=%u geracao=%u audio=%u janela_us=%u faltas=%u travas=%u silencios=%u erro=%u livre_kb=%u",
                            p->tipo, p->global, p->local, p->quadro, troca, (unsigned)e->n, tb, tbPorMs,
                            a.valido, a.geracao, a.posicao, a.janelaUs, a.faltas, a.travas, a.silencios, a.erro,
                            (unsigned)(mem.dwAvailPhys >> 10));
        }
    }
}

/* (desenho, no fim do quadro, com a cerca dele) as vagas desenhadas recebem a cerca; as que a GPU já leu e as puladas
   ficam livres; depois do fim do filme, todas soltas quando livres (ou oito quadros depois, esperando a GPU) */
static void filme_varre(DWORD cerca) {
    int k, livres = 0;
    LONG e = sFilmeEstado;
    if (e != 1 && e != 2) {
        return;
    }
    for (k = 0; k < FILME_VAGAS; k++) {
        if (sFilmeNoQuadro[k]) {
            sFilmeCerca[k] = cerca;
            sFilmeNoQuadro[k] = 0;
        }
        if (sFilmeOcupada[k]) {
            unsigned im;
            __lwsync(); /* (a marca antes do número: ver GsD3d_FilmeVaga) */
            im = sFilmeImagemDa[k];
            if (sFilmeDesenhadaDa[k] == im) {
                if (!sDev->IsFencePending(sFilmeCerca[k])) {
                    sFilmeOcupada[k] = 0;
                }
            } else if (im < sFilmeUltima) {
                sFilmePuladas++;
                sFilmeOcupada[k] = 0;
            }
        }
        livres += !sFilmeOcupada[k];
    }
    if (e == 2 && (livres == FILME_VAGAS || ++sFilmeSoltarQuadros >= 8) &&
        InterlockedCompareExchange(&sFilmeEstado, 3, 2) == 2) {
        if (sComumGpu && sTempo.quadro) sComumApi[C_TEX]++;
        sDev->SetTexture(0, NULL);
        esquece_estado();
        for (k = 0; k < FILME_VAGAS; k++) {
            if (sFilmeTex[k] != NULL) {
                xg_espera(&sFilmeTex[k]->cab);
                xg_libera(&sFilmeTex[k]->cab);
                sFilmeTex[k] = NULL;
            }
        }
        Diario_Escrever("gs_d3d: filme: %u imagens desenhadas, %u trocadas, %u puladas; o jogo esperou a vaga %u vezes (%u "
                        "forçadas); as vagas soltas (%s)", sFilmeDes, sFilmeTrocadas, sFilmePuladas, sFilmeEsperas,
                        sFilmeForcadas, livres == FILME_VAGAS ? "todas livres" : "oito quadros depois do fim");
        sFilmeDes = sFilmeTrocadas = sFilmePuladas = 0;
        InterlockedExchange(&sFilmeEstado, 0);
    }
}

/* native 4 (GfxPost_CopyAlphaToDepth): o alfa do alvo agora, para o contorno e as tabelas pelos ids. A imagem do jogo
   inteira (fora do que já foi desenhado, a EDRAM está limpa: zero, como no PC) */
static void nat_ids(const GsDraw *d, uint32_t n, int *cur) {
    CadeiaEscopo ca(CA_NATIVA, CA_RESTO);
    D3DRECT fonte = {0, 0, sIdsW, sIdsH};
    D3DPOINT destino = {0, 0};
    if (!(sNativos & 3) || sIds == NULL) {
        sConta.semNativo[4]++;
        return;
    }
    if (!sQ->targets[d->target].cleared) {
        sConta.natIdsSem++; /* (o PC pula igual) */
        return;
    }
    nat_entra(d->target, n, cur);
    tempo_poe(T_IDS);
    if (sComumGpu && sTempo.quadro) sComumApi[C_TEX]++;
    sDev->SetTexture(3, NULL);
    if (sComumGpu && sTempo.quadro) sComumApi[C_RESOLVE]++;
    if (d->target == sMsAlvo) {
        /* (BT3_MSAA) os ids do fragmento 0, exatos: a média de dois ids vizinhos seria um terceiro id */
        sDev->Resolve(D3DRESOLVE_RENDERTARGET0 | D3DRESOLVE_FRAGMENT0, &fonte, sIds, &destino, 0, 0, NULL, 0.0f, 0, NULL);
        sMsC.ids++;
        sMsC.idsVolta += sMsVolta;
        sMsC.idsMedia += sMsVoltaMedia;
        sMsIds1 = sIds1 != NULL;
        if (sMsIds1) {
            /* (BT3_MSAA_CONTORNO) e os do fragmento 1, para o contorno da outra amostra */
            if (sComumGpu && sTempo.quadro) sComumApi[C_RESOLVE]++;
            sDev->Resolve(D3DRESOLVE_RENDERTARGET0 | D3DRESOLVE_FRAGMENT1, &fonte, sIds1, &destino, 0, 0, NULL, 0.0f, 0, NULL);
            sMsC.ids1++;
        }
    } else {
        sDev->Resolve(D3DRESOLVE_RENDERTARGET0, &fonte, sIds, &destino, 0, 0, NULL, 0.0f, 0, NULL);
        sMsIds1 = 0;
    }
    sIdsQuadro = sQ->quadro + 1;
    sConta.natIds++;
}

/* native 3: o byte (névoa pela profundidade, ou os ids) pela tabela do jogo, com a mistura e a máscara da chave */
static void nat_tabela(const GsDraw *d, uint32_t n, int *cur) {
    CadeiaEscopo ca(CA_NATIVA, CA_RESTO);
    int t = d->target, motivo, i;
    Ret r;
    uint32_t chave = sPipes[d->pipeline].key & (0x1FFu | (15u << 16));
    motivo = !(sNativos & (d->src ? 2 : 4)) ? 0 : d->tex == 0 ? 1 : d->src == 0 && (sModoZ == 0 || sProfD[t].tex == NULL) ? 2 :
             !sQ->targets[t].cleared ? 3 : d->src != 0 && sIdsQuadro == 0 ? 4 : -1;
    if (motivo >= 0) {
        sConta.semNativo[3]++;
        sConta.natTabSem[motivo]++;
        return;
    }
    if (!nat_ret(d, &r)) {
        return;
    }
    sConta.natIdsVelhos += d->src != 0 && sIdsQuadro != sQ->quadro + 1;
    nat_entra(t, n, cur);
    if (d->src == 0 && sZDono == t) {
        prof_sincroniza(); /* (a textura de profundidade em dia, a posse fica) */
    }
    tempo_poe(d->src ? T_TAB_IDS : T_TAB_PROF);
    aplica_pipe(d->pipeline); /* a mistura e a máscara do jogo; a chave de tabela desliga a profundidade */
    {
        int b = (int)(d->blendc * 255.0f + 0.5f);
        b = b < 0 ? 0 : b > 255 ? 255 : b;
        sDev->SetRenderState(D3DRS_BLENDFACTOR, D3DCOLOR_ARGB(b, b, b, b));
    }
    nat_tabela_passa(d->src, d->misc[0], d->src == 0 ? sProfD[t].tex : NULL, (D3DTexture *)d->tex, &r);
    sConta.natTab++;
    for (i = 0; i < sTabTipoN && (sTabTipo[i].chave != chave || sTabTipo[i].src != d->src); i++) {
    }
    if (i < sTabTipoN) {
        sTabTipo[i].n++;
    } else if (sTabTipoN < 8) {
        sTabTipo[sTabTipoN].chave = chave;
        sTabTipo[sTabTipoN].src = d->src;
        sTabTipo[sTabTipoN].n = 1;
        sTabTipoN++;
    }
}

/* native 1 (ObjOutline_Draw): o contorno, lendo a cópia dos ids */
static void nat_contorno(const GsDraw *d, uint32_t n, int *cur) {
    CadeiaEscopo ca(CA_NATIVA, CA_RESTO);
    Ret r;
    if (!(sNativos & 1) || !sQ->targets[d->target].cleared || sIdsQuadro == 0) {
        sConta.semNativo[1]++;
        sConta.natContSem++;
        return;
    }
    if (!nat_ret(d, &r)) {
        return;
    }
    nat_entra(d->target, n, cur);
    tempo_poe(T_CONTORNO);
    if (d->target == sMsAlvo && sMsIds1) {
        /* (BT3_MSAA_CONTORNO) uma passada por amostra, cada uma com a máscara e os ids do seu fragmento: a linha preta segue
           as amostras, e a média do fim a suaviza como as bordas de geometria */
        D3DTexture *ids0 = sIds;
        sDev->SetRenderState(D3DRS_MULTISAMPLEMASK, sMsMasc[0]);
        nat_contorno_passa(&r, sEscF);
        sDev->SetRenderState(D3DRS_MULTISAMPLEMASK, sMsMasc[1]);
        sIds = sIds1;
        nat_contorno_passa(&r, sEscF);
        sIds = ids0;
        sDev->SetRenderState(D3DRS_MULTISAMPLEMASK, 0xFFFFFFFFu);
        sMsC.contorno2++;
    } else {
        nat_contorno_passa(&r, sEscF);
    }
    sConta.natCont++;
}

/* ---- (BT3_VISTAS_TURNO=1, padrão 0) as vistas por turno: as nativas 6 e 7 (port/x360/include/vistas_turno.h) -------------

   No Tag Team com 3 ou 4 vistas o jogo desenha metade delas por quadro; no ponto P (depois da última passada 3D, antes do
   HUD) ele manda, no buffer do quadro, "repõe" (native 7) para cada vista fora da vez e depois "guarda" (native 6) para cada
   desenhada, com o retângulo da vista (src: o código de 5 bits; a tesoura: o retângulo do GS). A imagem guardada é uma
   textura do tamanho de um alvo (sTurnoTex, a mesma forma das texturas de alvo), criada na gravação no primeiro quadro com
   as nativas e nunca solta (o tamanho de um alvo a mais, só com a chave). Guardar é um Resolve do retângulo da EDRAM para o
   mesmo lugar dela (alinhado a 8 para fora: o que passa da vista é da vizinha já reposta, ou da borda entre as vistas, que
   ninguém repõe); repor é a cópia do retângulo exato de volta para a EDRAM, sem mistura nem profundidade, por cima do que
   as passadas de tela cheia deixaram ali sobre a tela limpa. A profundidade da vista reposta fica a da limpeza: depois de
   P só vem o 2D. Com o MSAA o Resolve faz a média das amostras e a cópia escreve as duas iguais: a vista reposta tem a
   mesma imagem que a tela mostrou dela. sTurnoValido diz que códigos já foram guardados nesta textura: repor um que não
   foi é contado (semImagem, tem de dar 0) e deixa a vista como está. Sem a textura o backend liga gVistasTurnoSem e o
   jogo volta a desenhar todas as vistas. */
extern "C" volatile int gVistasTurnoLigado; /* (vistas_turno360.c, na primeira decisão) a chave: sem ela nada se procura */
extern "C" volatile int gVistasTurnoSem;    /* 1: a textura não coube; o jogo para de revezar */
volatile int gVistasTurnoLigado, gVistasTurnoSem;
static D3DTexture *sTurnoTex;    /* (gravação) */
static unsigned sTurnoVer;       /* (gravação) +1 a cada textura nova */
static int sTurnoW, sTurnoH;     /* (gravação) o tamanho dela */
static D3DTexture *sTurnoTexD;   /* (desenho, sincroniza_alvos) */
static unsigned sTurnoVerD;
static unsigned sTurnoValido;    /* (desenho) bits por código de retângulo guardado nesta textura */
static struct {
    unsigned guardas, repostas, semImagem, semTex;
    double guardaPx, repostaPx;
} sTurnoC;

/* (na gravação, com a profundidade: prof_garante) a textura da imagem guardada, no primeiro quadro que tem as nativas */
static int sTurnoAchou = -1; /* (a conferência do BT3_ENTREGA_UNICA) a procura do último turno_garante: -1 não procurou */
static void turno_cria(void);
/* 1: a lista tem de ser procurada (a chave ligada e a textura ainda não criada); com a textura, confere o tamanho dela */
static int turno_procura(void) {
    if (!gVistasTurnoLigado || gVistasTurnoSem) {
        return 0;
    }
    if (sTurnoTex != NULL) {
        if (sTurnoW != sAlvoW || sTurnoH != sAlvoH) {
            gVistasTurnoSem = 1;
            Diario_Escrever("gs_d3d: ERRO: vistas por turno: os alvos mudaram de tamanho (%dx%d para %dx%d) no quadro %u; o jogo "
                            "volta a desenhar todas as vistas", sTurnoW, sTurnoH, sAlvoW, sAlvoH, gGsFrame);
        }
        return 0;
    }
    return 1;
}
static void turno_garante(const GsQuadro *q) {
    uint32_t n;
    sTurnoAchou = -1;
    if (!turno_procura()) {
        return;
    }
    for (n = 0; n < q->drawCount && q->draws[n].native != 6 && q->draws[n].native != 7; n++) {
    }
    sTurnoAchou = n != q->drawCount;
    if (n == q->drawCount) {
        return;
    }
    turno_cria();
}
/* (turno_garante e o BT3_ENTREGA_UNICA) a textura da imagem guardada, no primeiro quadro com as nativas */
static void turno_cria(void) {
    {
        const char *antes = (const char *)gGsD3dEtapaGrav;
        gGsD3dEtapaGrav = "criando a textura das vistas por turno";
        sTurnoTex = alvo_com_espaco();
        gGsD3dEtapaGrav = antes;
    }
    if (sTurnoTex == NULL) {
        gVistasTurnoSem = 1;
        Diario_Escrever("gs_d3d: ERRO: vistas por turno: a textura da imagem guardada (%u KB) não coube no quadro %u (%u MB "
                        "livres, piso %u); o jogo volta a desenhar todas as vistas", tam_alvo() >> 10, gGsFrame, mb_livres(),
                        sMem.pisoMb);
        return;
    }
    sTurnoW = sAlvoW;
    sTurnoH = sAlvoH;
    sTurnoVer++;
    Diario_Escrever("gs_d3d: vistas por turno: a textura da imagem guardada (%dx%d, %u KB) no quadro %u; %u MB livres", sAlvoW,
                    sAlvoH, tam_alvo() >> 10, gGsFrame, mb_livres());
}

/* native 6: o retângulo da vista, da EDRAM para a imagem guardada */
static void turno_guarda(const GsDraw *d, uint32_t n, int *cur) {
    CadeiaEscopo ca(CA_NATIVA, CA_RESTO);
    Ret r;
    D3DRECT fonte;
    D3DPOINT destino;
    if (sTurnoTexD == NULL || !sQ->targets[d->target].cleared) {
        sTurnoC.semTex++;
        return;
    }
    if (!nat_ret(d, &r)) {
        return;
    }
    nat_entra(d->target, n, cur);
    tempo_poe(T_COR_RES);
    alinha8(&r);
    if (sComumGpu && sTempo.quadro) sComumApi[C_TEX]++;
    sDev->SetTexture(0, NULL); /* (o destino do Resolve não fica preso como textura) */
    sCurTex = (GsTex)-1;
    fonte.x1 = r.x0; fonte.y1 = r.y0; fonte.x2 = r.x1; fonte.y2 = r.y1;
    destino.x = r.x0; destino.y = r.y0;
    if (sComumGpu && sTempo.quadro) sComumApi[C_RESOLVE]++;
    sDev->Resolve(D3DRESOLVE_RENDERTARGET0, &fonte, sTurnoTexD, &destino, 0, 0, NULL, 0.0f, 0, NULL);
    sTurnoValido |= 1u << (d->src & 31);
    sTurnoC.guardas++;
    sTurnoC.guardaPx += (double)(r.x1 - r.x0) * (r.y1 - r.y0);
}

/* native 7: o retângulo exato da vista, da imagem guardada para a EDRAM */
static void turno_repoe(const GsDraw *d, uint32_t n, int *cur) {
    CadeiaEscopo ca(CA_NATIVA, CA_RESTO);
    Ret r;
    if (sTurnoTexD == NULL || !((sTurnoValido >> (d->src & 31)) & 1u) || !sQ->targets[d->target].cleared) {
        sTurnoC.semImagem++;
        return;
    }
    if (!nat_ret(d, &r)) {
        return;
    }
    nat_entra(d->target, n, cur);
    tempo_poe(T_COR_VOLTA);
    copia(sTurnoTexD, sPostaW, sPostaH, (float)r.x0, (float)r.y0, (float)r.x1, (float)r.y1, (float)r.x0 / sAlvoW,
          (float)r.y0 / sAlvoH, (float)r.x1 / sAlvoW, (float)r.y1 / sAlvoH, 0);
    if (sComumGpu && sTempo.quadro) sComumApi[C_TEX]++;
    sDev->SetTexture(0, NULL); /* (ela é destino do próximo Resolve) */
    sCurTex = (GsTex)-1;
    ret_une(&sSujo, r.x0, r.y0, r.x1, r.y1);
    sTurnoC.repostas++;
    sTurnoC.repostaPx += (double)(r.x1 - r.x0) * (r.y1 - r.y0);
}

/* (log_quadros) a linha do trecho; t: os quadros dele */
static void turno_log(unsigned t) {
    if (t != 0 && sTurnoC.guardas + sTurnoC.repostas + sTurnoC.semImagem + sTurnoC.semTex != 0) {
        Diario_Escrever("gs_d3d:   vistas por turno, por quadro: %.2f guardadas (%.0f mil pixels) e %.2f repostas (%.0f mil "
                        "pixels); %u repostas sem imagem guardada e %u guardas sem a textura (esperado 0)",
                        (double)sTurnoC.guardas / t, sTurnoC.guardaPx / t / 1000.0, (double)sTurnoC.repostas / t,
                        sTurnoC.repostaPx / t / 1000.0, sTurnoC.semImagem, sTurnoC.semTex);
    }
    memset(&sTurnoC, 0, sizeof(sTurnoC));
}

/* (F5, etapa 7, segunda parte) FBA num desenho que mistura pelo alfa da fonte. No PC o FBA liga o bit 7 só no byte à
   parte e o fator da mistura é o alfa calculado; aqui o alfa gravado é o mesmo da mistura, e o FBA a deixava opaca
   (os grupos transparentes do estágio). 1: duas passadas (desenha_fba). */
static int fba_duas(const GsDraw *d) {
    const Pipe *p = &sPipes[d->pipeline];
    int k0 = (int)((p->bkey >> 1) & 7), k1 = (int)((p->bkey >> 4) & 7);
    return sFba && d->misc[2] != 0.0f && (p->bkey & 1) && ((p->bkey >> 7) & 3) == 0 &&
           ((k0 >= 2 && k0 <= 4) || (k1 >= 2 && k1 <= 4));
}

/* (BT3_AFIADO, bit 1) as chamadas da arte 2D afiada: os vértices com a caixa da peça, o menor e o maior uv dos vértices
   de cada primitiva (um sprite são dois triângulos, e cada um tem três cantos do retângulo: a caixa é a do sprite; uma
   peça do HUD, a faixa de dois triângulos, o mesmo). O ps_gs_af não lê fora dela. */
static void chamadas_af(const GsDraw *d, D3DPRIMITIVETYPE tipo, uint32_t porPrim) {
    uint32_t feitos = 0;
    while (feitos + porPrim <= d->count) {
        uint32_t n = d->count - feitos > AF_UP ? AF_UP : d->count - feitos, k, j;
        n -= n % porPrim;
        for (k = 0; k < n; k += porPrim) {
            float c[4] = {0.0f, 0.0f, 0.0f, 0.0f};
            for (j = 0; j < porPrim; j++) {
                const Vtx *v = &sQ->verts[d->first + feitos + k + j];
                float q = v->q != 0.0f ? v->q : 1.0f, u = v->s / q, w = v->t / q;
                if (j == 0 || u < c[0]) {
                    c[0] = u;
                }
                if (j == 0 || w < c[1]) {
                    c[1] = w;
                }
                if (j == 0 || u > c[2]) {
                    c[2] = u;
                }
                if (j == 0 || w > c[3]) {
                    c[3] = w;
                }
                sVtxAf[k + j].v = *v;
            }
            for (j = 0; j < porPrim; j++) {
                memcpy(sVtxAf[k + j].caixa, c, sizeof(c));
            }
        }
        if (sComumGpu && sTempo.quadro) sComumApi[C_UP]++;
        CADEIA_CHAMADA(CA_UP, sDev->DrawPrimitiveUP(tipo, n / porPrim, sVtxAf, sizeof(VtxAf)));
        feitos += n;
    }
}

/* as chamadas de um desenho já preparado: da VU1 (ini, no par do quadro) ou primitivas do GS (ini ~0) */
static void chamadas(const GsDraw *d, uint32_t ini) {
    const Pipe *p = &sPipes[d->pipeline];
    D3DPRIMITIVETYPE tipo = p->topo == 0 ? D3DPT_TRIANGLELIST : p->topo == 1 ? D3DPT_LINELIST : D3DPT_POINTLIST;
    uint32_t porPrim = p->topo == 0 ? 3 : p->topo == 1 ? 2 : 1, feitos = 0;
    if (d->vu) {
        if (sComumGpu && sTempo.quadro) sComumApi[C_INDICES]++;
        CADEIA_CHAMADA(CA_INDICES, sDev->DrawIndexedVertices(D3DPT_TRIANGLELIST, 0, ini, d->count));
        return;
    }
    if (afiado_usa(d, 1) || reduzida_usa(d, 1)) { /* (o prepara pôs o vs_gs_af e a declaração com a caixa) */
        chamadas_af(d, tipo, porPrim);
        return;
    }
    while (feitos + porPrim <= d->count) {
        uint32_t n = d->count - feitos > MAX_UP ? MAX_UP : d->count - feitos;
        n -= n % porPrim;
        if (sComumGpu && sTempo.quadro) sComumApi[C_UP]++;
        CADEIA_CHAMADA(CA_UP, sDev->DrawPrimitiveUP(tipo, n / porPrim, &sQ->verts[d->first + feitos], sizeof(Vtx)));
        feitos += n;
    }
}

/* As duas passadas do FBA com mistura pelo alfa da fonte: a cor (só RGB) com o FBA desligado no shader e a mistura do
   jogo; depois só o alfa, sem mistura, com o FBA (alfa 1, o bit 7) e os mesmos testes de alfa, de DATE e de
   profundidade (sem escrever z; GREATER com escrita de z vira GEQUAL, para a segunda achar o z que a primeira gravou). */
static void desenha_fba(const GsDraw *d, uint32_t ini) {
    const Pipe *p = &sPipes[d->pipeline];
    float m[4];
    memcpy(m, d->misc, sizeof(m));
    m[2] = 0.0f;
    m[3] *= sEscF; /* (720p, retomada) a arte 2D em pixels de saída, como o c[7] do prepara (faltava aqui nas escalas maiores) */
    sDev->SetPixelShaderConstantF(1, m, 1);
    sDev->SetRenderState(D3DRS_COLORWRITEENABLE, mascara(p->wmask & ~GS_CC_A));
    chamadas(d, ini);
    if (p->wmask & GS_CC_A) {
        tempo_poe(T_FBA);
        m[2] = 1.0f;
        sDev->SetPixelShaderConstantF(1, m, 1);
        sDev->SetRenderState(D3DRS_COLORWRITEENABLE, D3DCOLORWRITEENABLE_ALPHA);
        sDev->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
        sDev->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
        if (p->ztst == 3 && p->zwrite) {
            sDev->SetRenderState(D3DRS_ZFUNC, D3DCMP_GREATEREQUAL);
        }
        chamadas(d, ini);
    } else {
        sConta.fbaSemA++;
    }
    sCurPipe = -1; /* (o estado do pipeline e as constantes voltam no próximo prepara) */
    sTemC = 0;
    sConta.fbaDuas++;
}

/* Num quadro por trecho: os desenhos que escrevem alfa e quantos deles têm alfa de vértice acima de 0x80 (o que o alfa
   saturado da cor perde; o tamanho do byte exato, seção 4 da especificação). Primitivas do GS: o alfa de cada
   vértice; VU1: o color0 do bloco, ou o alfa de cada vértice nas camadas 3 e 4 (programas 8 e 7). */
#ifndef GS_ALFA
static void alfa_alto(void) {
    CadeiaEscopo ca(CA_QUADRO, CA_ALFA);
    const GsQuadro *q = sQ;
    uint32_t n, k;
    for (n = 0; n < q->drawCount; n++) {
        const GsDraw *d = &q->draws[n];
        int alto = 0;
        if (d->native != 0 || d->count == 0 || !(sPipes[d->pipeline].wmask & GS_CC_A)) {
            continue;
        }
        if (d->vu) {
            const Vu0Uniform *u = &q->vuUni[d->uniform];
            alto = u->color0[3] > 128.0f;
            if (u->misc[3] == 3.0f) {
                for (k = 0; k < d->count && !alto; k++) {
                    uint32_t v = q->vuIdx[d->first + k];
                    alto = v < q->vuVertCount && q->vuVerts[v * 12 + 7] > 128.0f;
                }
            }
        } else {
            for (k = 0; k < d->count && !alto; k++) {
                alto = q->verts[d->first + k].a > 0x80;
            }
        }
        sConta.alfaAltoDes++;
        sConta.alfaAlto += alto;
    }
}
#else
/* (F5, seção 36, BT3_ALFA_ORIGEM) os mesmos dois contadores pelo alfa que a gravação calculou ao escrever os vértices e os
   índices, sem reler os buffers combinados; BT3_ALFA_CONFERE=1 confere cada desenho com a varredura de antes */
#include "../../include/gs_alfa.h"
extern "C" const int gGsAlfaOrigem;
static void alfa_alto(void) {
    CadeiaEscopo ca(CA_QUADRO, CA_ALFA);
    const GsQuadro *q = sQ;
    uint32_t n, k;
    static int confere = -1;
    unsigned diferentes = 0, desenhos = 0, altos = 0;
    if (confere < 0) confere = env_num("BT3_ALFA_CONFERE", 0) != 0;
    for (n = 0; n < q->drawCount; n++) {
        const GsDraw *d = &q->draws[n];
        int alto = 0;
        if (d->native != 0 || d->count == 0 || !(sPipes[d->pipeline].wmask & GS_CC_A)) {
            continue;
        }
        if (q->alfa != NULL && gGsAlfaOrigem) {
            alto = gs_alfa_metadado(q, n, sPipes[d->pipeline].wmask);
        } else if (d->vu) {
            const Vu0Uniform *u = &q->vuUni[d->uniform];
            alto = u->color0[3] > 128.0f;
            if (u->misc[3] == 3.0f) {
                for (k = 0; k < d->count && !alto; k++) {
                    uint32_t v = q->vuIdx[d->first + k];
                    alto = v < q->vuVertCount && q->vuVerts[v * 12 + 7] > 128.0f;
                }
            }
        } else {
            for (k = 0; k < d->count && !alto; k++) {
                alto = q->verts[d->first + k].a > 0x80;
            }
        }
        if (confere && q->alfa != NULL && alto != gs_alfa_referencia(q, d, sPipes[d->pipeline].wmask)) diferentes++;
        desenhos++;
        altos += alto;
        sConta.alfaAltoDes++;
        sConta.alfaAlto += alto;
    }
    if (confere) Diario_Escrever("alfa: quadro %u desenhos %u altos %u, %u diferentes%s", q->quadro,
                               desenhos, altos, diferentes, diferentes ? " FALHA" : "");
}
#endif

/* ---- as nativas: o autoteste do boot e os ajustes (F5, etapa 7, segunda parte) ------------------------------- */

/* as contas do lado da CPU, iguais às do gs_d3d.hlsl (nat_id, nat_contorno_tab) e às do PC (outline.frag, dclut.frag) */
static unsigned at_id(unsigned a8) { return a8 == 255 ? 255 : (a8 * 256 + 255) / 510; }
static unsigned at_cont(unsigned id) {
    unsigned c = (id << 3) & 0xFF;
    return id == 255 ? 0 : c == 0 ? 0x80 : c;
}
static unsigned at_alfa(unsigned a) { return a >= 128 ? 255 : (a * 510 + 128) / 256; } /* round(min(A / 128, 1) * 255) */
static int at_perto(unsigned a, unsigned b) { return a == b || a + 1 == b || b + 1 == a; }

/* textura linear com os texels dados (u32 R | G<<8 | B<<16 | A<<24, como as do jogo) */
static D3DTexture *at_lin(UINT w, UINT h, const unsigned *px) {
    D3DTexture *t = NULL;
    D3DLOCKED_RECT r;
    UINT y;
    if (FAILED(sDev->CreateTexture(w, h, 1, 0, D3DFMT_LIN_A8B8G8R8, D3DPOOL_DEFAULT, &t, NULL)) || t == NULL) {
        return NULL;
    }
    if (SUCCEEDED(t->LockRect(0, &r, NULL, 0))) {
        for (y = 0; y < h; y++) {
            memcpy((BYTE *)r.pBits + y * r.Pitch, px + y * w, w * 4);
        }
        t->UnlockRect(0);
    }
    return t;
}

/* os 256 x 256 do canto de uma textura tiled de lado `lado` (32 bits por texel), em ordem linear */
static int at_le(D3DTexture *t, UINT w, UINT h, unsigned *lin) {
    D3DLOCKED_RECT r;
    RECT ret = {0, 0, 256, 256};
    sDev->BlockUntilIdle();
    if (FAILED(t->LockRect(0, &r, NULL, D3DLOCK_READONLY))) {
        return 0;
    }
    XGUntileSurface(lin, 256 * 4, NULL, r.pBits, w, h, &ret, 4);
    t->UnlockRect(0);
    return 1;
}

/* o retângulo 256 x 256 do canto da EDRAM para a textura t */
static void at_resolve(D3DTexture *t) {
    D3DRECT fonte = {0, 0, 256, 256};
    D3DPOINT destino = {0, 0};
    if (sComumGpu && sTempo.quadro) sComumApi[C_RESOLVE]++;
    sDev->Resolve(D3DRESOLVE_RENDERTARGET0, &fonte, t, &destino, 0, 0, NULL, 0.0f, 0, NULL);
}

/* Antes do primeiro quadro, como o da profundidade: um padrão de ids conhecido (blocos de 8 x 8 com todos os 256
   valores de alfa) entra na EDRAM e vai para a cópia dos ids pelo mesmo Resolve do native 4; as passadas rodam sobre
   ele e o resultado é comparado pixel a pixel com as contas da CPU. Cada uma tem um controle que TEM de dar diferente:
   a tabela trocada (cada índice com a cor do seguinte), o contorno sem a passada (só os pixels sem aresta batem), e
   para a profundidade quatro leituras da palavra da D24S8 (só a de cima, depth nos 24 bits altos, é a certa). Uma
   passada que não bate (menos de 99%) é desligada com ERRO, a não ser que o BT3_NATIVOS a force. */
static void nat_autoteste(int forcado) {
    static unsigned pad[256 * 256], c1[256], c2[256], lin[256 * 256], zl[256 * 256];
    D3DVIEWPORT9 vp = {0, 0, sAlvoW, sAlvoH, 0.0f, 1.0f}, vpz = {0, 0, sAlvoWZ, sAlvoH, 0.0f, 1.0f};
    D3DTexture *tp, *t1, *t2, *res = NULL, *zt = NULL;
    Ret r = {0, 0, 256, 256};
    unsigned x = 54321u, i, k, h, tab[2][2], cont[3] = {0, 0, 0}, zc[4][2], total = 256 * 256, inter = 254 * 254;
    int okTab, okCont, okZ = -1;

    memset(tab, 0, sizeof(tab));
    memset(zc, 0, sizeof(zc));
    for (i = 0; i < 256; i++) {
        c1[i] = i | (((i * 7 + 3) & 255) << 8) | ((255 - i) << 16) | (((i * 5 + 1) & 255) << 24);
    }
    for (i = 0; i < 256; i++) {
        c2[i] = c1[(i + 1) & 255];
    }
    for (i = 0; i < total; i++) {
        unsigned b = (i / 256 / 8) * 32 + (i % 256) / 8;
        x = x * 1664525u + 1013904223u;
        pad[i] = ((x >> 8) & 0x00FFFFFFu) | (((b * 37) & 255) << 24);
    }
    tp = at_lin(256, 256, pad);
    t1 = at_lin(256, 1, c1);
    t2 = at_lin(256, 1, c2);
    if (tp == NULL || t1 == NULL || t2 == NULL ||
        FAILED(sDev->CreateTexture(256, 256, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &res, NULL)) || res == NULL) {
        Diario_Escrever("gs_d3d: ERRO: nativas: as texturas do autoteste não foram criadas; as nativas ficam desligadas");
        sNativos = 0;
        if (tp) tp->Release();
        if (t1) t1->Release();
        if (t2) t2->Release();
        return;
    }
    gGsD3dEtapa = "autoteste das nativas";
    if (sComumGpu && sTempo.quadro) sComumApi[C_ALVO]++;
    sDev->SetRenderTarget(0, sEdramCor);
    sDev->SetDepthStencilSurface(sEdramProf);
    sDev->SetViewport(&vp);
    sDev->SetRenderState(D3DRS_COLORWRITEENABLE, D3DCOLORWRITEENABLE_ALL);
    if (sComumGpu && sTempo.quadro) sComumApi[C_LIMPA]++;
    sDev->Clear(0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL, 0, 0.0f, 0);
    copia(tp, sAlvoW, sAlvoH, 0.0f, 0.0f, 256.0f, 256.0f, 0.0f, 0.0f, 1.0f, 1.0f, 0);
    if (sComumGpu && sTempo.quadro) sComumApi[C_TEX]++;
    sDev->SetTexture(0, NULL);
    {
        D3DRECT fonte = {0, 0, sIdsW, sIdsH};
        D3DPOINT destino = {0, 0};
        if (sComumGpu && sTempo.quadro) sComumApi[C_TEX]++;
        sDev->SetTexture(3, NULL);
        if (sComumGpu && sTempo.quadro) sComumApi[C_RESOLVE]++;
        sDev->Resolve(D3DRESOLVE_RENDERTARGET0, &fonte, sIds, &destino, 0, 0, NULL, 0.0f, 0, NULL);
    }
    /* a tabela pelos ids, e o controle com a tabela trocada */
    for (k = 0; k < 2; k++) {
        sDev->SetRenderState(D3DRS_COLORWRITEENABLE, D3DCOLORWRITEENABLE_ALL);
        if (sComumGpu && sTempo.quadro) sComumApi[C_LIMPA]++;
        sDev->Clear(0, NULL, D3DCLEAR_TARGET, 0, 0.0f, 0);
        sDev->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
        nat_tabela_passa(1, 0.0f, NULL, k ? t2 : t1, &r);
        at_resolve(res);
        if (!at_le(res, 256, 256, lin)) {
            continue;
        }
        for (i = 0; i < total; i++) {
            unsigned c = c1[at_id(pad[i] >> 24)], g = lin[i], ea = at_alfa(c >> 24);
            int rgb = ((g >> 16) & 255) == (c & 255) && ((g >> 8) & 255) == ((c >> 8) & 255) && (g & 255) == ((c >> 16) & 255);
            tab[k][0] += rgb && (g >> 24) == ea;
            tab[k][1] += rgb && at_perto(g >> 24, ea);
        }
    }
    /* o contorno sobre um cinza 0x80; o controle é a imagem sem a passada (bate só onde não há aresta) */
    sDev->SetRenderState(D3DRS_COLORWRITEENABLE, D3DCOLORWRITEENABLE_ALL);
    if (sComumGpu && sTempo.quadro) sComumApi[C_LIMPA]++;
    sDev->Clear(0, NULL, D3DCLEAR_TARGET, 0xFF808080, 0.0f, 0);
    nat_contorno_passa(&r, 1.0f);
    at_resolve(res);
    if (at_le(res, 256, 256, lin)) {
        unsigned y, xx;
        for (y = 1; y < 255; y++) {
            for (xx = 1; xx < 255; xx++) {
                unsigned q = at_cont(at_id(pad[y * 256 + xx] >> 24)), e, g = lin[y * 256 + xx];
                int aresta = q > at_cont(at_id(pad[y * 256 + xx + 1] >> 24)) || q > at_cont(at_id(pad[y * 256 + xx - 1] >> 24)) ||
                             q > at_cont(at_id(pad[(y + 1) * 256 + xx] >> 24)) || q > at_cont(at_id(pad[(y - 1) * 256 + xx] >> 24));
                e = aresta ? 0x1C : 0x80; /* 0x80 - 0x64 */
                cont[0] += (g >> 24) == 0xFF && at_perto((g >> 16) & 255, e) && at_perto((g >> 8) & 255, e) && at_perto(g & 255, e);
                cont[1] += aresta;
                cont[2] += !aresta; /* sem a passada, o cinza bateria só aqui */
            }
        }
    }
    /* a tabela pela profundidade: o padrão como cor na profundidade da EDRAM, resolvido numa D24S8, lido pela passada
       com o máximo de 16 bits (65535) e uma tabela com o índice no vermelho */
    if (sModoZ != 0 && sEdramProfCor != NULL &&
        SUCCEEDED(sDev->CreateTexture(sAlvoW, sAlvoH, 1, 0, D3DFMT_D24S8, D3DPOOL_DEFAULT, &zt, NULL)) && zt != NULL) {
        D3DRECT fonte = {0, 0, sAlvoW, sAlvoH};
        D3DPOINT destino = {0, 0};
        sDev->SetDepthStencilSurface(NULL);
        if (sComumGpu && sTempo.quadro) sComumApi[C_ALVO]++;
        sDev->SetRenderTarget(0, sEdramProfCor);
        sDev->SetViewport(&vpz);
        copia(tp, sAlvoWZ, sAlvoH, 0.0f, 0.0f, (float)sAlvoWZ, (float)sAlvoH, 0.0f, 0.0f, 1.0f, 1.0f, 0);
        if (sComumGpu && sTempo.quadro) sComumApi[C_TEX]++;
        sDev->SetTexture(0, NULL);
        if (sComumGpu && sTempo.quadro) sComumApi[C_ALVO]++;
        sDev->SetRenderTarget(0, sEdramCor);
        sDev->SetDepthStencilSurface(sEdramProf);
        sDev->SetViewport(&vp);
        if (sComumGpu && sTempo.quadro) sComumApi[C_RESOLVE]++;
        sDev->Resolve(D3DRESOLVE_DEPTHSTENCIL, &fonte, zt, &destino, 0, 0, NULL, 0.0f, 0, NULL);
        sDev->SetRenderState(D3DRS_COLORWRITEENABLE, D3DCOLORWRITEENABLE_ALL);
        if (sComumGpu && sTempo.quadro) sComumApi[C_LIMPA]++;
        sDev->Clear(0, NULL, D3DCLEAR_TARGET, 0, 0.0f, 0);
        sDev->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
        nat_tabela_passa(0, 65535.0f, zt, t1, &r);
        at_resolve(res);
        if (at_le(res, 256, 256, lin) && at_le(zt, sAlvoW, sAlvoH, zl)) {
            for (i = 0; i < total; i++) {
                for (h = 0; h < 4; h++) {
                    unsigned w = zl[i], d24;
                    double z;
                    unsigned idx;
                    if (h >= 2) {
                        w = (w >> 24) | ((w >> 8) & 0xFF00u) | ((w << 8) & 0xFF0000u) | (w << 24);
                    }
                    d24 = (h & 1) ? w & 0xFFFFFFu : w >> 8;
                    z = (double)d24 / 16777215.0 * 65535.0;
                    idx = z >= 65448.0 ? 0 : (unsigned)(255.0 - (double)(unsigned)(z / 256.0));
                    zc[h][0] += ((lin[i] >> 16) & 255) == idx;
                    zc[h][1] += at_perto((lin[i] >> 16) & 255, idx);
                }
            }
        }
        /* (a palavra como a CPU a vê: depth nos 24 bits de cima, o que o modo 2 do autoteste da profundidade mostrou;
           com os bytes trocados também vale, se a memória da D24S8 estiver na ordem da GPU) */
        okZ = zc[0][1] >= total * 99u / 100u || zc[2][1] >= total * 99u / 100u;
    }
    okTab = tab[0][1] >= total * 99u / 100u && tab[1][1] < total / 10u;
    okCont = cont[0] >= inter * 99u / 100u && cont[1] > 0 && cont[2] > 0;
    Diario_Escrever("gs_d3d: nativas: autoteste: tabela pelos ids %u de %u iguais (%u com o alfa exato), controle com a tabela "
                    "trocada %u (tem de ser perto de 0); contorno %u de %u iguais, %u arestas (sem a passada bateriam %u)",
                    tab[0][1], total, tab[0][0], tab[1][1], cont[0], inter, cont[1], cont[2]);
    if (okZ >= 0) {
        Diario_Escrever("gs_d3d: nativas: autoteste: tabela pela profundidade (máximo 65535), a palavra da D24S8 lida como "
                        "depth nos 24 bits altos %u de %u iguais (%u a 1 de distância); controles: nos 24 baixos %u (%u), "
                        "com os bytes trocados %u (%u) e %u (%u)", zc[0][0], total, zc[0][1], zc[1][0], zc[1][1], zc[2][0],
                        zc[2][1], zc[3][0], zc[3][1]);
    }
    if (!okTab || !okCont || okZ == 0) {
        unsigned tira = (okCont ? 0 : 1) | (okTab ? 0 : 2) | (okZ == 0 ? 4 : 0);
        Diario_Escrever("gs_d3d: ERRO: nativas: o autoteste não bateu em%s%s%s; %s", okCont ? "" : " contorno",
                        okTab ? "" : " tabela pelos ids", okZ == 0 ? " tabela pela profundidade" : "",
                        forcado ? "mantidas (BT3_NATIVOS forçado)" : "essas ficam desligadas (contadas e puladas)");
        if (!forcado) {
            sNativos &= ~tira;
        }
    }
    sDev->BlockUntilIdle();
    tp->Release();
    t1->Release();
    t2->Release();
    res->Release();
    if (zt != NULL) {
        zt->Release();
    }
    if (sComumGpu && sTempo.quadro) sComumApi[C_ALVO]++;
    sDev->SetRenderTarget(0, sTela);
    sDev->SetDepthStencilSurface(NULL);
    esquece_estado();
    sIdsQuadro = 0;
    gGsD3dEtapa = "antes do primeiro quadro";
}

/* ---- (pendência 28, BT3_TOON_UNICO) o desenho único das duas camadas do programa 0: os shaders e o autoteste ---------- */

/* um quadrado de 256 x 256 no canto do alvo (W x H) com o pixel shader ps; a mistura e as máscaras são do chamador */
static void toon_quadrado(D3DPixelShader *ps) {
    struct { float x, y, u, v; } q[4];
    float x1 = 256.0f / sAlvoW * 2.0f - 1.0f, y1 = 1.0f - 256.0f / sAlvoH * 2.0f;
    q[0].x = -1.0f; q[0].y = 1.0f; q[1].x = x1; q[1].y = 1.0f; q[2].x = -1.0f; q[2].y = y1; q[3].x = x1; q[3].y = y1;
    q[0].u = q[0].v = q[1].u = q[1].v = q[2].u = q[2].v = q[3].u = q[3].v = 0.0f;
    sDev->SetVertexDeclaration(sDeclCopia);
    sDev->SetVertexShader(sVsCopia);
    sDev->SetPixelShader(ps);
    sDev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, q, sizeof(q[0]));
}

/* os bytes diferentes entre as duas leituras: d[0..3] fora do meio de um byte por canal (R, G, B, A), d[4] no meio exato
   (a coluna ou a linha 128, onde o valor do azul cai bem no meio entre dois bytes); *x e *y: o primeiro fora do meio */
static void toon_compara(const unsigned *l0, const unsigned *l1, unsigned d[5], int *px, int *py, unsigned *v0, unsigned *v1) {
    unsigned i, c;
    memset(d, 0, 5 * sizeof(unsigned));
    *px = *py = -1;
    for (i = 0; i < 256u * 256u; i++) {
        unsigned x = i % 256u, y = i / 256u, dif = l0[i] ^ l1[i];
        if (dif == 0) {
            continue;
        }
        if (x == 128 || y == 128) {
            d[4]++;
            continue;
        }
        for (c = 0; c < 4; c++) {
            d[c] += ((dif >> (c == 0 ? 16 : c == 1 ? 8 : c == 2 ? 0 : 24)) & 255) != 0;
        }
        if (*px < 0) {
            *px = (int)x; *py = (int)y; *v0 = l0[i]; *v1 = l1[i];
        }
    }
}

/* Antes do primeiro quadro: as duas hipóteses de que a conta do ps_gsz_toon depende, no Xenos, sobre 256 x 256 pares de
   valores (o ps_toon_*: a varredura do intervalo no vermelho e no verde, e no azul a 1/4096 de byte do meio de um byte):
     1. o alvo de 8 bits guarda a cor da fonte arredondada como o shader a arredonda (floor(x * 255 + 0,5)): A pelo
        ps_toon_a contra o mesmo valor já arredondado pelo ps_toon_q, sem mistura;
     2. a sequência de verdade (fundo 0x80402010; A com a mistura de A, 0x64 com FIX 0x80: a fonte pelo BLENDFACTOR 255 e o
        destino pelo inverso; B com a de B, 0x62 com FIX 0x80: REVSUBTRACT, só RGB) deixa o mesmo que a composição do
        ps_toon_f escrita sem mistura.
   Qualquer diferença fora do meio exato de um byte (que os dados reais não alcançam com as cores 0x80 do jogo, e que é
   contado à parte) desliga o desenho único. 1: passou. */
static int toon_autoteste(void) {
    static unsigned l0[256 * 256], l1[256 * 256];
    D3DVIEWPORT9 vp = {0, 0, (DWORD)sAlvoW, (DWORD)sAlvoH, 0.0f, 1.0f};
    D3DPixelShader *ps[4] = {NULL, NULL, NULL, NULL};
    D3DTexture *res[2] = {NULL, NULL};
    unsigned dq[5], dc[5], va = 0, vb = 0, wa = 0, wb = 0, k;
    int qx, qy, cx, cy, ok = 0;
    const DWORD rgb = D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN | D3DCOLORWRITEENABLE_BLUE;
    /* as chaves de mistura do gs_draw.c (blend_key) para 0x64 e 0x62: k0, k1 e C = 2 (o FIX) */
    const uint32_t bkA = 1u | 2u << 1 | 4u << 4 | 2u << 7, bkB = 1u | 3u << 1 | 1u << 4 | 2u << 7;

    if (FAILED(sDev->CreatePixelShader((const DWORD *)kToonAPs, &ps[0])) || FAILED(sDev->CreatePixelShader((const DWORD *)kToonBPs, &ps[1])) ||
        FAILED(sDev->CreatePixelShader((const DWORD *)kToonQPs, &ps[2])) || FAILED(sDev->CreatePixelShader((const DWORD *)kToonFPs, &ps[3])) ||
        FAILED(sDev->CreateTexture(256, 256, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &res[0], NULL)) || res[0] == NULL ||
        FAILED(sDev->CreateTexture(256, 256, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &res[1], NULL)) || res[1] == NULL) {
        Diario_Escrever("gs_d3d: ERRO: BT3_TOON_UNICO: os shaders ou as texturas do autoteste não foram criados");
    } else {
        gGsD3dEtapa = "autoteste do desenho único das camadas do toon";
        if (sComumGpu && sTempo.quadro) sComumApi[C_ALVO]++;
        sDev->SetRenderTarget(0, sEdramCor);
        sDev->SetDepthStencilSurface(NULL);
        sDev->SetViewport(&vp);
        sDev->SetRenderState(D3DRS_ZENABLE, FALSE);
        sDev->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
        sDev->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
        sDev->SetRenderState(D3DRS_BLENDFACTOR, 0xFFFFFFFFu);
        /* 1. o arredondamento */
        for (k = 0; k < 2; k++) {
            sDev->SetRenderState(D3DRS_COLORWRITEENABLE, D3DCOLORWRITEENABLE_ALL);
            if (sComumGpu && sTempo.quadro) sComumApi[C_LIMPA]++;
            sDev->Clear(0, NULL, D3DCLEAR_TARGET, 0, 0.0f, 0);
            aplica_blend(0);
            toon_quadrado(ps[k == 0 ? 0 : 2]);
            at_resolve(res[k]);
        }
        ok = at_le(res[0], 256, 256, l0) && at_le(res[1], 256, 256, l1);
        toon_compara(l0, l1, dq, &qx, &qy, &va, &vb);
        /* 2. a composição */
        for (k = 0; k < 2; k++) {
            sDev->SetRenderState(D3DRS_COLORWRITEENABLE, D3DCOLORWRITEENABLE_ALL);
            if (sComumGpu && sTempo.quadro) sComumApi[C_LIMPA]++;
            sDev->Clear(0, NULL, D3DCLEAR_TARGET, 0x80402010u, 0.0f, 0);
            if (k == 0) {
                aplica_blend(bkA);
                toon_quadrado(ps[0]);
                sDev->SetRenderState(D3DRS_COLORWRITEENABLE, rgb);
                aplica_blend(bkB);
                toon_quadrado(ps[1]);
            } else {
                aplica_blend(0);
                toon_quadrado(ps[3]);
            }
            at_resolve(res[k]);
        }
        ok = ok && at_le(res[0], 256, 256, l0) && at_le(res[1], 256, 256, l1);
        toon_compara(l0, l1, dc, &cx, &cy, &wa, &wb);
        Diario_Escrever("gs_d3d: BT3_TOON_UNICO: autoteste em 65536 pixels: arredondamento do alvo contra o do shader, bytes "
                        "diferentes R %u G %u B %u A %u (no meio exato de um byte, à parte: %u); a sequência A e B com as "
                        "misturas do jogo contra a composição do ps_gsz_toon, R %u G %u B %u A %u (no meio exato: %u)",
                        dq[0], dq[1], dq[2], dq[3], dq[4], dc[0], dc[1], dc[2], dc[3], dc[4]);
        if (qx >= 0) {
            Diario_Escrever("gs_d3d: BT3_TOON_UNICO: autoteste, o primeiro do arredondamento: pixel %d,%d, alvo %08x, shader %08x",
                            qx, qy, va, vb);
        }
        if (cx >= 0) {
            Diario_Escrever("gs_d3d: BT3_TOON_UNICO: autoteste, o primeiro da composição: pixel %d,%d, sequência %08x, "
                            "composição %08x", cx, cy, wa, wb);
        }
        ok = ok && dq[0] + dq[1] + dq[2] + dq[3] == 0 && dc[0] + dc[1] + dc[2] + dc[3] == 0;
        sDev->BlockUntilIdle();
    }
    for (k = 0; k < 4; k++) {
        if (ps[k] != NULL) ps[k]->Release();
    }
    for (k = 0; k < 2; k++) {
        if (res[k] != NULL) res[k]->Release();
    }
    if (sComumGpu && sTempo.quadro) sComumApi[C_ALVO]++;
    sDev->SetRenderTarget(0, sTela);
    sDev->SetDepthStencilSurface(NULL);
    esquece_estado();
    gGsD3dEtapa = "antes do primeiro quadro";
    return ok;
}

/* BT3_TOON_UNICO (padrão 1 desde 13/11/2026; =0 desliga): os shaders do desenho único e o autoteste; desligado se algo faltar ou não bater */
static void toon_init(void) {
    sToon = env_num("BT3_TOON_UNICO", 1) != 0; /* (13/11/2026) ligada por padrão */
    if (!sToon) {
        return;
    }
    if (!(sOtim & OT_PS) || !sCorte || sPsTrivial != 0) {
        Diario_Escrever("gs_d3d: BT3_TOON_UNICO=1 recusada: o desenho único só reproduz o ps_gsz_tex (exige o BT3_OTIM_PS, o "
                        "BT3_CORTE e nenhum BT3_PS_TRIVIAL); as camadas ficam em dois desenhos");
        sToon = 0;
        return;
    }
    if (FAILED(sDev->CreateVertexShader((const DWORD *)kVu0ToonVs, &sVsToon)) ||
        FAILED(sDev->CreatePixelShader((const DWORD *)kGsZToonPs, &sPsToon))) {
        Diario_Escrever("gs_d3d: ERRO: BT3_TOON_UNICO: o vs_vu0_toon ou o ps_gsz_toon não foi criado; as camadas ficam em dois desenhos");
        sToon = 0;
        return;
    }
    if (!toon_autoteste()) {
        Diario_Escrever("gs_d3d: ERRO: BT3_TOON_UNICO: o autoteste não bateu; as camadas ficam em dois desenhos");
        sToon = 0;
        return;
    }
    Diario_Escrever("gs_d3d: BT3_TOON_UNICO=1: as duas camadas do programa 0 (a textura do modelo e a rampa do toon) de uma "
                    "parte num desenho só quando o estado do par prova a equivalência (port/x360/include/toon_par.h); B que "
                    "não escreve nada é pulado");
}

/* os ajustes (BT3_NATIVOS, BT3_FBA, BT3_CORTE), a cópia dos ids e o autoteste */
static void nat_init(void) {
    const char *e = getenv("BT3_NATIVOS");
    int forcado = e != NULL && *e != '\0';
    unsigned bytes = tam_real(sIdsW, sIdsH, D3DFMT_A8R8G8B8);
    sNativos = env_num("BT3_NATIVOS", 7) & 7;
    sFba = env_num("BT3_FBA", 1) != 0;
    sCorte = env_num("BT3_CORTE", 1) != 0;
    if (sNativos != 0) {
        if (mem_livres(bytes) < sMem.pisoMb * MB + bytes ||
            FAILED(sDev->CreateTexture(sIdsW, sIdsH, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &sIds, NULL)) || sIds == NULL) {
            Diario_Escrever("gs_d3d: ERRO: nativas: a cópia dos ids não foi criada (%u MB livres); as nativas ficam desligadas", mb_livres());
            sIds = NULL;
            sNativos = 0;
        } else {
            mem_cria(CL_ALVO, bytes);
            if (sAutotestes) {
                nat_autoteste(forcado);
            } else {
                Diario_Escrever("gs_d3d: autotestes pulados (BT3_AUTOTESTES=0): nativas %u (as que o autoteste sempre deixou, sem a prova)",
                                sNativos);
            }
        }
    }
    Diario_Escrever("gs_d3d: nativas: BT3_NATIVOS=%u (contorno %s, tabelas pelos ids %s, tabelas pela profundidade %s%s); "
                    "cópia dos ids %ux%u (%u KB, contada com os alvos); BT3_FBA=%u (%s); BT3_CORTE=%u (%s)",
                    sNativos, (sNativos & 1) ? "sim" : "não", (sNativos & 2) ? "sim" : "não", (sNativos & 4) ? "sim" : "não",
                    (sNativos & 4) && sModoZ == 0 ? ", mas sem a profundidade persistente: puladas" : "", sIdsW, sIdsH,
                    sIds != NULL ? bytes >> 10 : 0, sFba, sFba ? "duas passadas com mistura pelo alfa da fonte" : "o alfa da mistura vira 1",
                    sCorte, sCorte ? "a VU1 recortada pelo w, profundidade por pixel" : "z da VU1 preso em 0..w por vértice");
}

/* Diagnóstico da F8: a imagem de 1280x720 depois da cópia, antes do Present e da saída de vídeo.
   Só reserva memória durante a captura; o Resolve lê a EDRAM que tela_copia acabou de preencher. */
static void captura_tela(void) {
    TexXg *t;
    unsigned *linear;
    unsigned char *ppm;
    char pasta[40], nome[96], cab[32];
    D3DRECT ret = {0, 0, TELA_W, TELA_H};
    D3DPOINT destino = {0, 0};
    RECT leitura = {0, 0, TELA_W, TELA_H};
    HANDLE h;
    DWORD n;
    unsigned i, fnv = 2166136261u;
    int k;
    LARGE_INTEGER t0;
    QueryPerformanceCounter(&t0);
    if (!captura_pasta(getenv("BT3_SHOT_PASTA"), pasta)) return;
    t = xg_cria(TELA_W, TELA_H, D3DFMT_A8R8G8B8);
    linear = (unsigned *)malloc(TELA_W * TELA_H * 4);
    ppm = (unsigned char *)malloc(32 + TELA_W * TELA_H * 3);
    if (t == NULL || linear == NULL || ppm == NULL) {
        Diario_Escrever("gs_d3d: ERRO: sem memória para captura da tela");
    } else if (FAILED(sDev->Resolve(D3DRESOLVE_RENDERTARGET0, &ret, &t->cab, &destino, 0, 0, NULL, 0.0f, 0, NULL))) {
        Diario_Escrever("gs_d3d: ERRO: Resolve da captura da tela");
    } else {
        sDev->BlockUntilIdle();
        XGUntileSurface(linear, TELA_W * 4, NULL, t->dados, TELA_W, TELA_H, &leitura, 4);
        k = _snprintf(cab, sizeof(cab), "P6\n%d %d\n255\n", TELA_W, TELA_H);
        memcpy(ppm, cab, k);
        for (i = 0; i < TELA_W * TELA_H; i++) {
            ppm[k + i * 3] = (unsigned char)(linear[i] >> 16);
            ppm[k + i * 3 + 1] = (unsigned char)(linear[i] >> 8);
            ppm[k + i * 3 + 2] = (unsigned char)linear[i];
        }
        k += TELA_W * TELA_H * 3;
        for (i = 0; i < (unsigned)k; i++) fnv = (fnv ^ ppm[i]) * 16777619u;
        _snprintf(nome, sizeof(nome), "%s\\tela_%05u.ppm", pasta, sQ->quadro);
        h = CreateFile(nome, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (h == INVALID_HANDLE_VALUE) {
            Diario_Escrever("gs_d3d: ERRO: não abriu %s", nome);
        } else {
            if (!WriteFile(h, ppm, k, &n, NULL) || n != (DWORD)k)
                Diario_Escrever("gs_d3d: ERRO: captura incompleta %s", nome);
            else Diario_Escrever("gs_d3d: captura %s: quadro %u, fnv %08x", nome, sQ->quadro, fnv);
            CloseHandle(h);
        }
    }
    if (t != NULL) {
        sDev->BlockUntilIdle();
        xg_libera(&t->cab);
    }
    free(linear);
    free(ppm);
    sConta.capturas++;
    sConta.msCaptura += ms_desde(&t0);
}

/* A imagem mostrada na tela de 1280 x 720: o alvo `mostrado` (o buffer de vídeo do GS) no meio, em 4:3, e as barras da cor de
   fundo. Do fim do quadro e de GsD3d_Repete. */
static void tela_copia(D3DTexture *t) {
    CadeiaEscopo ca(CA_QUADRO, CA_TELA);
    D3DVIEWPORT9 vp = {0, 0, TELA_W, TELA_H, 0.0f, 1.0f};
    if (sComumGpu && sTempo.quadro) sComumApi[C_ALVO]++;
    sDev->SetRenderTarget(0, sTela);
    sDev->SetDepthStencilSurface(NULL);
    sDev->SetViewport(&vp);
    {
        /* (BT3_MIPMAP_ALFA) c12 do gs_pixel; uma vez por quadro: ninguém mais usa o c12 */
        float c12[4] = {sMipAlfa, 0.0f, 0.0f, 0.0f};
        sDev->SetPixelShaderConstantF(12, c12, 1);
    }
    sDev->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
    sDev->SetRenderState(D3DRS_COLORWRITEENABLE, D3DCOLORWRITEENABLE_ALL);
    if (sComumGpu && sTempo.quadro) sComumApi[C_LIMPA]++;
    sDev->Clear(0, NULL, D3DCLEAR_TARGET, sCorFundo, 1.0f, 0);
    if (t != NULL) {
        /* 512 x 448 do GS na forma da imagem (4:3: 960 x 720 no meio da tela de 1280 x 720); (720p, etapa 3) a textura cobre
           a área do GS em qualquer escala: na 2, 1024 x 896 reduzidos a 960 x 720 */
        int w = (int)((float)TELA_H * (float)Port_AspectMilli() / 1000.0f + 0.5f), x;
        w = w > TELA_W ? TELA_W : w;
        x = (TELA_W - w) / 2;
        if (env_num("BT3_COPIA_PONTO", 0) != 0) {
            copia(t, TELA_W, TELA_H, (float)x, 0.0f, (float)(x + w), (float)TELA_H, 0.0f, 0.0f, 512.0f / sAreaW, 448.0f / sAreaH, 0);
        } else if (sAfiado & AF_TELA) {
            /* (BT3_AFIADO, bit 2) pelo ps_copia_af, que quer o tamanho da textura (c9); os estados do copia */
            D3DSURFACE_DESC desc;
            float c9[4] = {(float)sAlvoW, (float)sAlvoH, 1.0f / sAlvoW, 1.0f / sAlvoH};
            static int sFiltroPs2 = -1;
            float c11[4] = {0.0f, 1.0f / sAreaH, 0.0f, 0.0f};
            if (SUCCEEDED(t->GetLevelDesc(0, &desc))) {
                c9[0] = (float)desc.Width; c9[1] = (float)desc.Height; c9[2] = 1.0f / desc.Width; c9[3] = 1.0f / desc.Height;
            }
            sDev->SetPixelShaderConstantF(9, c9, 1);
            /* (BT3_FILTRO_PS2=1) o filtro antitremulação do PS2 na cópia para a tela: a média de cada linha do GS com a de
               cima (ps_copia_af, c11). Uma leitura a mais por pixel da tela, só nesta passada. */
            if (sFiltroPs2 < 0) {
                sFiltroPs2 = env_num("BT3_FILTRO_PS2", 0) != 0;
                Diario_Escrever("gs_d3d: filtro antitremulação do PS2 na cópia para a tela %s (BT3_FILTRO_PS2)",
                                sFiltroPs2 ? "ligado" : "desligado");
            }
            c11[0] = (float)sFiltroPs2;
            sDev->SetPixelShaderConstantF(11, c11, 1);
            sDev->SetRenderState(D3DRS_ZENABLE, FALSE);
            sDev->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
            quad(t, sPsCopiaAf, TELA_W, TELA_H, (float)x, 0.0f, (float)(x + w), (float)TELA_H, 0.0f, 0.0f, 512.0f / sAreaW,
                 448.0f / sAreaH, 1);
        } else {
            copia(t, TELA_W, TELA_H, (float)x, 0.0f, (float)(x + w), (float)TELA_H, 0.0f, 0.0f, 512.0f / sAreaW, 448.0f / sAreaH, 1);
        }
    }
}

/* (degrau 2, etapa 4) as texturas das vagas e o conteúdo do lado do desenho, em dia com a gravação: a vaga cuja cor mudou
   esquece o conteúdo dela e o da profundidade; a cuja profundidade mudou, o da profundidade. No começo do quadro certo:
   na entrega (o desenho parado, e o próximo quadro que ele desenha é o entregue) ou no começo do frame_end sem a
   divisão. O sResidente e o sZDono são -1 aqui (o frame_end acaba com sai_da_edram e prof_entrega). */
static void sincroniza_alvos(void) {
    int i;
    if (sTurnoVerD != sTurnoVer) { /* (BT3_VISTAS_TURNO) a textura nova: nada guardado nela ainda */
        sTurnoVerD = sTurnoVer;
        sTurnoTexD = sTurnoTex;
        sTurnoValido = 0;
    }
    for (i = 0; i < MAX_TARGETS; i++) {
        if (sAlvoD[i].ver != sAlvos[i].ver) {
            sAlvoD[i].ver = sAlvos[i].ver;
            sAlvoD[i].tex = sAlvos[i].tex;
            sAlvoD[i].conteudo.x0 = sAlvoD[i].conteudo.x1 = 0;
            sProfD[i].conteudo.x0 = sProfD[i].conteudo.x1 = 0; /* (a textura de profundidade, se houver, fica para o novo dono) */
        }
        if (sProfD[i].ver != sProf[i].ver) {
            sProfD[i].ver = sProf[i].ver;
            sProfD[i].tex = sProf[i].tex;
            sProfD[i].cor = sProf[i].cor;
            sProfD[i].conteudo.x0 = sProfD[i].conteudo.x1 = 0;
        }
    }
}

/* (F8, BT3_MSAA_2D e BT3_MSAA_A2C) os estados de amostra de um desenho no alvo com MSAA, postos antes dele e tirados
   depois (ms_desenho_tira): o bit 1, a arte 2D sem MSAA; o bit 2, o alfa para cobertura. Os desvios do alfa para cobertura
   são iguais nos quatro pixels da quadra (3/8 cada, 0xFF: sem pontilhado): com 2 amostras, o alfa de 5/8 em diante cobre as
   duas e o de 1/8 a 5/8 uma; o teste de alfa do desenho garante 1/8 ou mais (nenhum pixel que passa some). */
static int ms_desenho_poe(const GsDraw *d) {
    int k = 0;
    if (sMs2d && d->misc[3] != 0.0f) {
        sDev->SetRenderState(D3DRS_MULTISAMPLEANTIALIAS, FALSE);
        sMsC.des2d++;
        k |= 1;
    }
    if (sMsA2c && d->misc[3] == 0.0f && d->misc[2] == 0.0f && !(sPipes[d->pipeline].bkey & 1) &&
        ((d->mode[3] == 6 && d->misc[0] >= 17.0f) || (d->mode[3] == 7 && d->misc[0] >= 16.0f))) {
        sDev->SetRenderState(D3DRS_ALPHATOMASKENABLE, TRUE);
        sDev->SetRenderState(D3DRS_ALPHATOMASKOFFSETS, 0xFFu);
        sMsC.a2c++;
        k |= 2;
    }
    return k;
}
static void ms_desenho_tira(int k) {
    if (k & 1) {
        sDev->SetRenderState(D3DRS_MULTISAMPLEANTIALIAS, TRUE);
    }
    if (k & 2) {
        sDev->SetRenderState(D3DRS_ALPHATOMASKENABLE, FALSE);
    }
}

/* o alvo de um fbp na tabela do quadro (a cópia da entrega com a divisão): o GsDraw_TargetGet sem escrever o last */
static int alvo_do_fbp(const GsQuadro *q, int fbp) {
    int i;
    for (i = 0; fbp >= 0 && i < q->targetCount; i++) {
        if (q->targets[i].fbp == (uint32_t)fbp) {
            return i;
        }
    }
    return -1;
}

#ifdef BT3_GS_LOTES
#include "../../include/gs_lotes.h"
static struct {
    uint32_t n;
    LARGE_INTEGER t0;
    double msVu, msCopiaVu;
    int cleared[MAX_TARGETS];
    unsigned ver[MAX_TARGETS];
    unsigned faixas, desenhos;
} sLtExec;
static void frame_parte(const GsQuadro *q, uint32_t ate, int final) {
#else
extern "C" void Port_QuedaTeste360(int desenho, int luta, unsigned quadro);

static void frame_end(void) {
    const GsQuadro *q = gsQuadro;
#endif
    LARGE_INTEGER t0, tp, tv;
    double msVu, msCopiaVu;
    double msFim, msPresent;
    unsigned capturas = sConta.capturas;
    int cur = -1, mostrado, i, msEst, pediuCaptura = 0;
    uint32_t n;
    double ms;
    D3DTexture *mtex;
    static int every = -1;

#ifdef BT3_GS_LOTES
    uint32_t de = sLtExec.n;
    if (de) {
        for (i = 0; i < q->targetCount; i++) {
            if (sLtExec.ver[i] == sAlvoD[i].ver) q->targets[i].cleared |= sLtExec.cleared[i];
        }
    }
    if (!de) {
#endif
    Port_QuedaTeste360(1, gX360Luta != 0, q->quadro);
    cadeia_inicio(q->quadro);
    diagnostico_inicio(&t0);
    sQ = q;
    memset(&sFilmeAtual, 0, sizeof(sFilmeAtual));
    sFilmeAlvoAtual = -1;
    tempo_comeca(); /* (F5, etapa 8: lê o quadro de dois atrás) */
    tempo_poe(T_PREPARO);
    if (!q->dividido) {
        grav_junta(); /* (com a divisão, na entrega) */
    }
    mem_buffers(q);
    gGsD3dEtapa = "fim do quadro: refazendo a lista";
    if (gX360Luta != sLutaVista) { /* os primeiros quadros da luta, passo a passo (a primeira rodada travou ali) */
        sLutaVista = gX360Luta;
        sPassoAPasso = gX360Luta != 0 ? 8 : 0;
    }
    if (sPassoAPasso > 0) {
        Diario_Escrever("gs_d3d: quadro %u (luta): %u desenhos, %u vértices, %u da VU1, %d alvos, %d texturas", q->quadro,
                        q->drawCount, q->vertCount, q->vuVertCount, q->targetCount, q->texCount);
    }
    sDateFonte = NULL;
    if (!q->dividido) { /* (com a divisão, a gravação fez na entrega) */
        gGsD3dEtapa = "fim do quadro: texturas de profundidade";
        prof_garante(q);
        turno_garante(q); /* (BT3_VISTAS_TURNO) */
        sincroniza_alvos();
    }
    tempo_poe(T_OUTROS);
    gGsD3dEtapa = "fim do quadro: refazendo a lista";
    sConta.msZQuadro = 0.0;
#ifdef BT3_GS_LOTES
    if (final && sConta.quadros == 30 && sConta.alfaAltoDes == 0) {
        alfa_alto(); /* a mesma lista inteira, nunca só o primeiro prefixo */
    }
#else
    if (sConta.quadros == 30 && sConta.alfaAltoDes == 0) {
        alfa_alto(); /* (um quadro por trecho) */
    }
#endif
    {
        /* F5, etapa 6: o tempo da VU1 na gravação do quadro (gs_vu1.c) e a cópia das três famílias para a GPU */
        double g = q->vu1Ms;
        if (!q->dividido) {
            gGsVu1Ms = 0.0; /* (com a divisão, a entrega zerou) */
        }
        sConta.msVuGrav += g;
        if (g > sConta.msVuGravPior) sConta.msVuGravPior = g;
        diagnostico_inicio(&tv);
        gGsD3dEtapa = "fim do quadro: cópia da VU1";
        tempo_poe(T_VU_COPIA);
        if (!q->dividido) {
            vu_plano(q); /* (com a divisão, a entrega fez a conta) */
        }
        if (q->vuJogo >= 0 && q->vuJogo < sVdN) {
            /* (BT3_VU1_DIRETO) a gravação gravou no jogo de buffers: nada a copiar */
            sVuVbQ = &sVd[q->vuJogo].vb;
            sVuIbQ = &sVd[q->vuJogo].ib;
        } else {
            vu_copia(q);
            sVuVbQ = sVuVb[sVuPar];
            sVuIbQ = sVuIb[sVuPar];
        }
        tempo_poe(T_OUTROS);
        msVu = diagnostico_ms(&tv);
        msCopiaVu = msVu;
        sConta.msVuCopia += msVu;
        if (msVu > sConta.msVuCopiaPior) sConta.msVuCopiaPior = msVu;
        gGsD3dEtapa = "fim do quadro: refazendo a lista";
    }
    tempo_poe(T_PLANO);
    if (sMsaa) {
        /* (BT3_MSAA) o alvo com MSAA: o que o quadro apresenta (o do fbp; sem ele, nenhum, contado) */
        sMsAlvo = alvo_do_fbp(q, q->fbp);
        sMsVolta = 0;
        sMsVoltaMedia = 0;
        sMsDatePend = -1;
        sMsC.quadros++;
        sMsC.semAlvo += sMsAlvo < 0;
    }
    if (sEdRes) {
        ed_plano(q); /* (720p, BT3_EDRAM_RESIDENTE: as vagas do quadro) */
    }
    tempo_abre(); /* (a GPU do quadro começa aqui) */
    recorte_poe();
#ifdef BT3_GS_LOTES
        sLtExec.t0 = t0;
        sLtExec.msCopiaVu = msCopiaVu;
    } else {
        t0 = sLtExec.t0;
        msVu = sLtExec.msVu;
        msCopiaVu = sLtExec.msCopiaVu;
        sQ = q;
        if (final) {
            if (sConta.quadros == 30 && sConta.alfaAltoDes == 0) alfa_alto();
            sConta.msVuGrav += q->vu1Ms;
            if (q->vu1Ms > sConta.msVuGravPior) sConta.msVuGravPior = q->vu1Ms;
            mem_buffers(q);
        }
        recorte_poe();
    }
    for (n = de; n < ate; n++) {
#else
    for (n = 0; n < q->drawCount; n++) {
#endif
        const GsDraw *d = &q->draws[n];
        if (sComumGpu) sComumDesenho = n;
        if (d->native >= 100) {
            /* (F6, etapa 6) a imagem do filme: com BT3_FILME=1, a vaga com o número dela; senão contada, como antes */
            if (d->first != 0 && (sFilmeEstado == 1 || sFilmeEstado == 2)) {
                gGsD3dEtapa = "fim do quadro: filme";
                filme_desenha(d, n, &cur);
                gGsD3dEtapa = "fim do quadro: refazendo a lista";
            } else {
                sConta.semFb++;
            }
            continue;
        }
        if (d->native == 5) {
            /* o começo de uma sequência de desenhos com DATE: a cópia da cor do alvo agora */
            sConta.dateMarc++;
            sMsDatePend = -1; /* (BT3_MSAA_VOLTA: um marcador novo vence o que esperava) */
            if (!q->targets[d->target].cleared) {
                continue;
            }
            sDateFonte = sAlvoD[d->target].tex; /* fora da EDRAM, a textura do alvo já é a imagem dele agora */
            if (d->target == sResidente) {
                Ret r = sSujo;
                ret_une(&r, sAlvoD[d->target].conteudo.x0, sAlvoD[d->target].conteudo.y0, sAlvoD[d->target].conteudo.x1,
                        sAlvoD[d->target].conteudo.y1);
                if (r.x1 > r.x0 && sDate != NULL && (!(sOtim & OT_DATE) || date_area(n, &r))) { /* (720p, retomada) */
                    D3DRECT fonte;
                    D3DPOINT destino;
                    tempo_poe(T_DATE);
                    alinha8(&r);
                    fonte.x1 = r.x0; fonte.y1 = r.y0; fonte.x2 = r.x1; fonte.y2 = r.y1;
                    destino.x = r.x0; destino.y = r.y0;
                    if (sComumGpu && sTempo.quadro) sComumApi[C_TEX]++;
                    sDev->SetTexture(1, NULL); /* (o destino do Resolve não pode estar em uso) */
                    sCurDate = NULL;
                    if (sComumGpu && sTempo.quadro) sComumApi[C_RESOLVE]++;
                    if (d->target == sMsAlvo) {
                        /* (BT3_MSAA) o alfa do fragmento 0, exato: o bit 7 que o DATE testa sem a média da borda */
                        sDev->Resolve(D3DRESOLVE_RENDERTARGET0 | D3DRESOLVE_FRAGMENT0, &fonte, sDate, &destino, 0, 0, NULL,
                                      0.0f, 0, NULL);
                        sMsC.date++;
                        sMsC.dateVolta += sMsVolta;
                        sMsC.dateMedia += sMsVoltaMedia;
                    } else {
                        sDev->Resolve(D3DRESOLVE_RENDERTARGET0, &fonte, sDate, &destino, 0, 0, NULL, 0.0f, 0, NULL);
                    }
                    sConta.dateRes++;
                }
                sDateFonte = sDate;
            } else if (sMsVoltaX && d->target == sMsAlvo) {
                /* (BT3_MSAA_VOLTA) o alvo com MSAA fora da EDRAM posta: a textura dele tem a média das amostras; a cópia
                   do alfa pelo fragmento 0 espera a entrada nele (ms_date_adiado), antes do primeiro desenho com DATE */
                sMsDatePend = (int)n;
                sDateFonte = sDate;
            } else {
                if (sEdRes) {
                    ed_descarrega(d->target, ED_DATE); /* (com sujo guardado numa vaga: a textura em dia, como antes) */
                }
                sConta.dateTex++;
                sMsC.dateTex += d->target == sMsAlvo; /* (BT3_MSAA: o DATE lê o alfa com a média da borda) */
            }
            continue;
        }
        /* (F5, etapa 7, segunda parte) as nativas: a cópia dos ids, as passadas de tabela e o contorno */
        if (d->native == 4) {
            gGsD3dEtapa = "fim do quadro: nativa, cópia dos ids";
            nat_ids(d, n, &cur);
            gGsD3dEtapa = "fim do quadro: refazendo a lista";
            continue;
        }
        if (d->native == 3) {
            gGsD3dEtapa = "fim do quadro: nativa, passada de tabela";
            nat_tabela(d, n, &cur);
            gGsD3dEtapa = "fim do quadro: refazendo a lista";
            continue;
        }
        if (d->native == 1) {
            gGsD3dEtapa = "fim do quadro: nativa, contorno";
            nat_contorno(d, n, &cur);
            gGsD3dEtapa = "fim do quadro: refazendo a lista";
            continue;
        }
        if (d->native == 6 || d->native == 7) {
            gGsD3dEtapa = "fim do quadro: nativa, vistas por turno";
            if (d->native == 6) {
                turno_guarda(d, n, &cur);
            } else {
                turno_repoe(d, n, &cur);
            }
            gGsD3dEtapa = "fim do quadro: refazendo a lista";
            continue;
        }
        if (d->native != 0) {
            sConta.semNativo[d->native & 7]++;
            continue;
        }
        if (d->vu) {
            /* F5, etapa 6: as três famílias (1 vu0, 2 vu4, 3 vu6); o que vu_plano não pôs no par é contado */
            if (sVuIni[n] == ~0u) {
                int f = d->vu >= 1 && d->vu <= 3 ? d->vu - 1 : 0;
                sConta.semVu++;
                sConta.vuPulados[f]++;
                sConta.vuSemEspaco[f] += d->vu >= 1 && d->vu <= 3;
                continue;
            }
        }
        if (sEdRes && d->mode[0] == 2) {
            ed_leitura(d->tex, d->target); /* (o alvo lido como textura com sujo guardado numa vaga: o Resolve agora) */
        }
        LOTES_VAGA(d, &cur); /* (BT3_GS_LOTES: o desenho cabe na pequena prevista?) */
        if (cur != d->target || sResidente != d->target) {
            entra_na_edram(d->target, usa_z(n, d->target));
            q->targets[d->target].cleared = 1; /* (com a divisão, na cópia do retrato: o cleared do desenho) */
            cur = d->target;
        }
        if (sEdRes) {
            ed_confere(d); /* (o contador "alvo lido sem Resolve", esperado 0) */
        }
        msEst = d->target == sMsAlvo ? ms_desenho_poe(d) : 0; /* (BT3_MSAA_2D, BT3_MSAA_A2C; sem a chave, sMsAlvo é -1) */
        if (d->vu) {
            diagnostico_inicio(&tv);
            if (sToon && d->vu == 1) {
                /* (pendência 28, BT3_TOON_UNICO) as duas camadas do programa 0 num desenho só, ou B pulado quando não deixa
                   nada; o resto do laço para B (o alvo posto, o MSAA do desenho) é o mesmo de A, que o toon_par exige */
#ifdef BT3_GS_LOTES
                int tp = toon_par(q, n, ate);
#else
                int tp = toon_par(q, n, q->drawCount);
#endif
                cadeia_toon(tp);
                if (tp == TOON_FUNDE) {
                    desenha_vu_toon(d, d + 1, sVuIni[n]);
                    n++;
                } else {
                    desenha_vu(d, sVuIni[n]);
                    if (tp == TOON_SO_A) {
                        n++;
                    }
                }
            } else {
                desenha_vu(d, sVuIni[n]);
            }
            msVu += diagnostico_ms(&tv);
        } else {
            desenha(d);
        }
        if (msEst != 0) {
            ms_desenho_tira(msEst);
        }
    }
#ifdef BT3_GS_LOTES
    if (!final) {
        /* A dona D3D fica livre para a Guide. A fronteira não corta DATE: resolver
           seu alvo fonte no meio dos leitores mudaria o alfa por alias. */
        if (sEdRes) ed_fim(); else sai_da_edram();
        prof_entrega();
        for (i = 0; i < q->targetCount; i++) {
            sLtExec.cleared[i] = q->targets[i].cleared;
            sLtExec.ver[i] = sAlvoD[i].ver;
        }
        sLtExec.n = ate;
        sLtExec.msVu = msVu;
        sLtExec.faixas++;
        sLtExec.desenhos += ate - de;
        /* Sem despacho, os comandos podem continuar só na CPU. O D3DDevice do XDK 2.0.21256 não tem KickOff
           (só o D3DXps); o InsertFence manda à GPU o que está na fila, sem esperar, desta thread dona. */
        sDev->InsertFence();
        return;
    }
    if (de && (q->quadro == 6900 || q->quadro == 6929 || q->quadro == 6930 ||
               q->quadro == 6960 || q->quadro == 7000 || q->quadro == 7170)) {
        Diario_Escrever("lotes: quadro %u faixas %u desenhos antes de G %u cauda %u", q->quadro,
                        sLtExec.faixas, sLtExec.desenhos, ate - de);
    }
    sLtExec.n = sLtExec.faixas = sLtExec.desenhos = 0;
#endif
    sConta.msVuDes += msVu;
    if (msVu > sConta.msVuDesPior) sConta.msVuDesPior = msVu;
    gGsD3dEtapa = "fim do quadro: o último alvo volta para a textura";
    if (sEdRes) {
        ed_fim(); /* (720p, BT3_EDRAM_RESIDENTE: todas as vagas) */
    } else {
        sai_da_edram();
    }
    LOTES_GUARDA(q); /* (BT3_GS_LOTES: as contas do plano para o quadro seguinte) */
    prof_entrega(); /* (nada fica na EDRAM entre quadros: a Guide e o present podem usá-la) */
    sConta.msZ += sConta.msZQuadro;
    if (sConta.msZQuadro > sConta.msZPior) sConta.msZPior = sConta.msZQuadro;
    if (sPassoAPasso > 0) {
        Diario_Escrever("gs_d3d: quadro %u (luta): lista refeita (maior desenho até aqui %u vértices)", q->quadro,
                        sConta.maiorDesenho);
    }

    /* a imagem mostrada: a que o sceGsSwapDBuff montou para este quadro, senão o primeiro alvo (como o gs_gl.c). O alvo
       se busca na tabela do quadro, sem o GsDraw_TargetGet (que escreve o last, da gravação: com a divisão, a entrega o
       chama no lugar deste) */
    if (!q->dividido && q->fbp >= 0) {
        GsDraw_TargetGet((uint32_t)q->fbp, 0); /* (o last, como antes) */
    }
    mostrado = alvo_do_fbp(q, q->fbp);
    for (i = 0; mostrado < 0 && i < q->targetCount; i++) {
        mostrado = i;
    }
    mtex = mostrado >= 0 && q->targets[mostrado].cleared ? sAlvoD[mostrado].tex : NULL;
    if (mostrado != sFilmeAlvoAtual) memset(&sFilmeAtual, 0, sizeof(sFilmeAtual));
    if (every < 0) {
        every = getenv("BT3_SHOT") != NULL ? atoi(getenv("BT3_SHOT")) : 0;
    }
    if (((every > 0 && q->quadro % (unsigned)every == 0 &&
          (getenv("BT3_SHOT_FROM") == NULL || (int)q->quadro >= atoi(getenv("BT3_SHOT_FROM"))) &&
          (getenv("BT3_SHOT_TO") == NULL || (int)q->quadro <= atoi(getenv("BT3_SHOT_TO")))) ||
         na_lista(q->quadro)) &&
        mtex != NULL) {
        gGsD3dEtapa = "fim do quadro: captura";
        captura(mostrado, mtex);
        pediuCaptura = env_num("BT3_SHOT_FINAL", 0) != 0;
    }
    if (sFxaa) {
        gGsD3dEtapa = "fim do quadro: FXAA";
        mtex = fxaa_passa(mtex); /* (720p, BT3_FXAA: depois da captura, que segue sendo do alvo) */
    }
    if (pediuCaptura && mtex != NULL) {
        char nome[40];
        _snprintf(nome, sizeof(nome), "filtro_%05u.ppm", q->quadro);
        captura(mostrado, mtex, nome);
    }
    gGsD3dEtapa = "fim do quadro: cópia para a tela";
    tempo_poe(T_TELA);
    tela_copia(mtex);
    if (pediuCaptura) captura_tela();
    sMostradoTex = mtex;
    tempo_fecha_gpu(capturas != sConta.capturas);
    tempo_poe(T_PRESENT);
    if (q->vuJogo >= 0) {
        /* (BT3_VU1_DIRETO) quando a GPU acabar tudo o que veio antes (os desenhos da VU1 do quadro), o jogo de buffers dele
           está livre: a gravação o regrava depois disso (gs_draw.c, vu_direto_proximo) */
        sDev->InsertCallback(D3DCALLBACK_IDLE | D3DCALLBACK_CPU1, vu_cb, q->vuSeq);
    }
    if (gPicos != 0) {
        picos_marca(q->quadro); /* (picos: a GPU terminou o quadro) */
    }
    diagnostico_inicio(&tp);
    gGsD3dEtapa = "fim do quadro: Present";
    CADEIA_CHAMADA(CA_PRESENT, sDev->Present(NULL, NULL, NULL, NULL));
    sUltimoPresent = GetTickCount();
    msPresent = diagnostico_ms(&tp);
    if (gPicos != 0) {
        picos_apresentou();
    }
    if (sTelaLiga) {
        sTelaUltQ = q->quadro;
        tela_apresentou(q->quadro, 0); /* (BT3_PICOS_TELA) */
    }
    tempo_poe(T_OUTROS);
    if (gX360Log) Passos_Apresentou(q->quadro, (unsigned)(msPresent * 1000.0));
    tempo_poe(T_LIMPEZA);
    if (sFilmeLog) filme_apresentou();
    gGsD3dEtapa = "fim do quadro: texturas soltas";
    /* nada do quadro fica preso no dispositivo: as texturas soltas podem ir quando a GPU terminar com elas */
    if (sComumGpu && sTempo.quadro) sComumApi[C_TEX]++;
    sDev->SetTexture(0, NULL);
    if (sComumGpu && sTempo.quadro) sComumApi[C_TEX]++;
    sDev->SetTexture(1, NULL);
    /* (F5, etapa 6) o par de buffers da VU1 também: preso no dispositivo, ficaria ocupado para sempre (IsBusy) */
    sDev->SetStreamSource(0, NULL, 0, 0);
    sDev->SetIndices(NULL);
    esquece_estado();
    filme_varre(sDev->InsertFence()); /* (F6, etapa 6) as vagas do filme que a GPU já soltou */
    if (q->dividido && sProfFilaD >= 0) {
        /* (degrau 2, etapa 4) as profundidades das vagas que a gravação deste quadro reaproveitou (a cor e as texturas vêm
           pelo solta, do gs_draw.c, logo depois deste frame_end) */
        int k;
        for (k = 0; k < sProfFilaN[sProfFilaD]; k++) {
            cova_poe(sProfFila[sProfFilaD][k], CL_PROF, tam_alvo());
        }
        sProfFilaN[sProfFilaD] = 0;
        sProfFilaD = -1;
    }
    cova_varre();
    gGsD3dEtapa = "fim do quadro: memória";
    if (!q->dividido) { /* (com a divisão, a gravação mede e tenta de novo na entrega) */
        mem_mede(); /* (uma medida por quadro: o mínimo livre visto e a base da estimativa) */
        alvos_sem_textura(NULL);
    }

    msFim = diagnostico_ms(&t0);
    tempo_fecha_cpu(msFim, capturas == sConta.capturas);
    cadeia_fim(capturas != sConta.capturas);
    RELOGIO_ESCREVE(q->quadro); /* (F5, seção 38: só na build de perfil) */
    ms = diagnostico_ms(&sUltimoFim);
    diagnostico_inicio(&sUltimoFim);
    if (capturas == sConta.capturas) {
        sConta.msFim += msFim;
        if (msFim > sConta.msFimPior) sConta.msFimPior = msFim;
        sConta.msPresent += msPresent;
        if (msPresent > sConta.msPresentPior) sConta.msPresentPior = msPresent;
        sConta.msQuadro += ms;
        if (ms > sConta.msQuadroPior) sConta.msQuadroPior = ms;
        sConta.acima16 += ms > 16.7;
        sConta.acima33 += ms > 33.4;
        sConta.quadros++;
    }
    if (sConta.quadros + sConta.capturas >= 60) {
        log_quadros();
    }
    if (sPassoAPasso > 0) {
        Diario_Escrever("gs_d3d: quadro %u (luta): apresentado em %.2f ms (Present %.2f)", q->quadro, msFim, msPresent);
        sPassoAPasso--;
    }
    if (gPicos != 0) {
        picos_desenho(q, msFim, msPresent, capturas != sConta.capturas, msCopiaVu);
    }
    gGsD3dQuadros++;
    gGsD3dEtapa = q->dividido ? "esperando o retrato seguinte" : "jogo e gravação do quadro";

    if (q->dividido) {
        sPs2Total += q->skipped; /* (os contadores da gravação, a entrega zerou) */
        return;
    }
    for (i = 0; i < gsTargetCount; i++) {
        gsTargets[i].draws = 0;
    }
    gsVertCount = 0;
    gsVuVertCount = 0;
    gsVuIdxCount = 0;
    gsVuUniCount = 0;
    gsDrawCount = 0;
    gsAnchor = 0;
    sPs2Total += gsSkipped;
    gsSkipped = 0;
    gsNative = 0;
}

#ifdef BT3_GS_LOTES
static void frame_end(void) { frame_parte(gsQuadro, gsQuadro->drawCount, 1); }
static int lotes_usa_z(const GsDraw *d) {
    return sModoZ && (sPipes[d->pipeline].zwrite || sPipes[d->pipeline].ztst >= 2);
}
static uint32_t lotes_prontos(const GsQuadro *q, uint32_t de) {
    if (!sLotesEnvio || !sEdRes || !sModoZ || !sLtPlano.valido || q->vuJogo < 0) return de;
    /* Sem textura de z, um corte no meio de uma visita perderia o z já escrito.
       A entrega final pode criar a textura; até lá, conservar a lista integral. */
    for (uint32_t n = de; n < q->drawCount; n++) {
        const GsDraw *d = &q->draws[n];
        if (d->target >= 0 && d->target < q->targetCount && !sAlvos[d->target].tex) return de;
        if (!d->native && sPipes[d->pipeline].zwrite && sPipes[d->pipeline].ztst != 0 &&
            (d->target < 0 || d->target >= q->targetCount || !sProf[d->target].tex)) return de;
    }
    /* A Guide só repete a imagem completa anterior. Sem a textura própria do
       FXAA, sMostradoTex poderia ser um alvo já alterado pelo quadro parcial. */
    if (!sFxaa || !sFxaaTex || sMostradoTex != sFxaaTex) return de;
    return gs_lotes_limite(q, de, lotes_usa_z);
}
static void lotes_prepara(const GsQuadro *q) {
    /* O produtor esperou a faixa CPU anterior. Fila de profundidades e pendências
       só trocam na entrega final; não zerar sPendGrav nem o cleared da gravação. */
    vu_plano(q);
    prof_garante(q);
    turno_garante(q); /* (BT3_VISTAS_TURNO) */
    sincroniza_alvos();
}
static void lotes_desenha(const GsQuadro *q, uint32_t ate) { frame_parte(q, ate, 0); }
#endif

/* A thread dona do dispositivo, sem quadro há 50 ms (o jogo carrega, não entrega quadro): apresenta de novo a última
   imagem, para a Guide e o sistema terem um present a cada tanto. No degrau 1, a de gravação ociosa; com a divisão (degrau
   2, etapa 4), a de desenho ociosa, com a entrega parada (gs_draw.c, desenho_thread). Usa a textura que o próprio desenho
   guardou (sMostradoTex; a cova a esquece quando ela é solta), nunca a tabela da gravação. Devolve 1 se apresentou. Não
   conta como quadro (gGsD3dQuadros, o que o vigia olha, não anda). */
extern "C" int GsD3d_Repete(void) {
    if (sDev == NULL || sDono == 0 || GetCurrentThreadId() != sDono || sMostradoTex == NULL ||
        GetTickCount() - sUltimoPresent < 50) {
        return 0;
    }
    sPicoRepete++;
    gGsD3dEtapa = "repetindo o último quadro (o jogo não entrega)";
    tela_copia(sMostradoTex);
    sDev->Present(NULL, NULL, NULL, NULL);
    sUltimoPresent = GetTickCount();
    if (sTelaLiga) {
        tela_apresentou(sTelaUltQ, 1); /* (BT3_PICOS_TELA: a mesma imagem de novo) */
    }
    if (sComumGpu && sTempo.quadro) sComumApi[C_TEX]++;
    sDev->SetTexture(0, NULL);
    esquece_estado();
    gGsD3dEtapa = sDiv ? "esperando o retrato seguinte" : "jogo e gravação do quadro";
    return 1;
}

/* (degrau 2, etapa 4) O desenho ocioso, ou no fim de um quadro: se a gravação espera memória (espera_desenho), o que a GPU
   já soltou sai da cova e, se ainda não basta, espera a GPU soltar o mais antigo, um por vez; depois o sinal. */
extern "C" void GsD3d_Ocioso(void) {
    unsigned precisa = sPedeLivre;
    const char *antes;
    if (precisa == 0 || sDev == NULL || sDono == 0 || GetCurrentThreadId() != sDono) {
        return;
    }
    antes = (const char *)gGsD3dEtapa;
    gGsD3dEtapa = "soltando memória para a gravação";
    cova_varre();
    while (livres_agora() < precisa && sCovaN > 0) {
        cova_espera_primeira();
    }
    SetEvent(sCovaEv);
    gGsD3dEtapa = antes;
}

/* O jogo terminou nesta thread (Port_Sair ou queda): o dispositivo volta para quem for usá-lo (a main). */
extern "C" void GsD3d_Soltar(void) {
    if (sDev != NULL && sDev->QueryThreadOwnership() == GetCurrentThreadId()) {
        vblank_tira();
        sDev->ReleaseThreadOwnership();
        sDono = 0;
    }
}

/* (BT3_ENTREGA_UNICA=1, padrão 0) as quatro passadas da entrega pelos desenhos numa só, com a linha seguinte pedida antes
   (port/x360/include/entrega_unica.h). BT3_ENTREGA_UNICA_CONFERE=1 (com a chave): a passada única roda à parte, as quatro
   de antes rodam e valem, e o que a única deu (o plano da VU1, o pedido, o cleared, as profundidades, a procura do turno)
   é comparado com elas; as diferenças contam divergências no diário. */
#define EU_PIPE_Z(p) (sPipes[(p)].zwrite && sPipes[(p)].ztst != 0)
#include "../../include/entrega_unica.h"
static struct {
    int lido, modo; /* modo: 0 desligada, 1 a passada única, 2 a conferência */
    uint32_t *ini, *lo, *nv; /* (a conferência) a saída da única à parte */
    EuSaida s;
    int semBuffers, procuraTurno;
    unsigned quadros, conferidos, divergentes, divIni, divCabem, divPedido, divLimpa, divQuer, divTurno;
    unsigned tQuadros, tConferidos, tDivergentes, tDivIni, tDivCabem, tDivPedido, tDivLimpa, tDivQuer, tDivTurno;
} sEu;

static int eu_liga(void) {
    if (!sEu.lido) {
        const char *e = getenv("BT3_ENTREGA_UNICA"), *c = getenv("BT3_ENTREGA_UNICA_CONFERE");
        sEu.lido = 1;
        sEu.modo = GS_CHAVE(e) ? 1 : 0; /* padrão 1 no 360 desde 14/11/2026, "0" desliga */
        if (sEu.modo && c != NULL && atoi(c) != 0) {
            sEu.ini = (uint32_t *)malloc(MAX_DRAWS * sizeof(uint32_t));
            sEu.lo = (uint32_t *)malloc(MAX_DRAWS * sizeof(uint32_t));
            sEu.nv = (uint32_t *)malloc(MAX_DRAWS * sizeof(uint32_t));
            sEu.modo = sEu.ini != NULL && sEu.lo != NULL && sEu.nv != NULL ? 2 : 1;
        }
        if (sEu.modo) {
            Diario_Escrever("gs_d3d: BT3_ENTREGA_UNICA=1 (%s): a entrega numa passada s\303\263 pelos desenhos (o plano da VU1, o "
                            "cleared, as profundidades e a procura das vistas por turno)%s", GS_CHAVE_ORIGEM(e), sEu.modo == 2 ?
                            "; confer\303\252ncia total (BT3_ENTREGA_UNICA_CONFERE=1): a passada \303\272nica roda \303\240 parte "
                            "e as quatro de antes valem e s\303\243o comparadas" : "");
        }
    }
    return sEu.modo;
}

static void eu_entrada(const GsQuadro *q, EuEntrada *e) {
    e->draws = q->draws;
    e->drawCount = q->drawCount;
    e->vuFaixa = q->vuFaixa;
    e->vuJogo = q->vuJogo;
    e->vuVertCount = q->vuVertCount;
    e->capV = sVuCapV;
    e->capI = sVuCapI;
    e->semBuffers = sVuCapV == 0 || (q->vuJogo < 0 && sVuVb[0] == NULL); /* (o começo do vu_plano) */
    e->targetCount = q->targetCount;
    e->modoZ = sModoZ;
    e->procuraTurno = turno_procura();
}

/* a passada única no lugar do vu_plano, do cleared, do prof_garante e do turno_garante */
static void entrega_unica(const GsQuadro *q, unsigned char *limpa) {
    EuEntrada e;
    eu_entrada(q, &e);
    sEu.s.vuIni = sVuIni;
    sEu.s.vuLo = sVuLo;
    sEu.s.vuNv = sVuNv;
    eu_passada(&e, &sEu.s);
    sVuCabem = sEu.s.cabem;
    if (!e.semBuffers) {
        vu_plano_pedido(sEu.s.pedV, sEu.s.pedI);
    }
    memcpy(limpa, sEu.s.limpa, MAX_TARGETS);
    if (sModoZ != 0) {
        prof_cria_quer(q, sEu.s.quer);
    }
    sTurnoAchou = -1;
    if (sEu.s.achouTurno) {
        turno_cria();
    }
    sEu.quadros++;
}

/* (a conferência) a passada única à parte, antes das quatro de antes */
static void eu_confere_antes(const GsQuadro *q) {
    EuEntrada e;
    eu_entrada(q, &e);
    sEu.semBuffers = e.semBuffers;
    sEu.procuraTurno = e.procuraTurno;
    sEu.s.vuIni = sEu.ini;
    sEu.s.vuLo = sEu.lo;
    sEu.s.vuNv = sEu.nv;
    eu_passada(&e, &sEu.s);
}

/* (a conferência) depois das quatro: o que a única deu tem de ser o que elas deram */
static void eu_confere_depois(const GsQuadro *q, const unsigned char *limpa) {
    uint32_t n, f;
    int d = 0, di = 0, dp = 0;
    for (n = 0; n < q->drawCount; n++) {
        if (sEu.ini[n] != sVuIni[n] || (sVuIni[n] != ~0u && q->vuJogo < 0 && (sEu.lo[n] != sVuLo[n] || sEu.nv[n] != sVuNv[n]))) {
            di = 1;
        }
    }
    if (!sEu.semBuffers) {
        for (f = 0; f < 3; f++) {
            dp |= sEu.s.pedV[f] != sVuPedV[f] || sEu.s.pedI[f] != sVuPedI[f];
        }
    }
    sEu.divIni += di;
    sEu.divPedido += dp;
    sEu.divCabem += sEu.s.cabem != sVuCabem;
    sEu.divLimpa += memcmp(sEu.s.limpa, limpa, MAX_TARGETS) != 0;
    sEu.divQuer += sModoZ != 0 && memcmp(sEu.s.quer, sProfQuer, MAX_TARGETS) != 0;
    sEu.divTurno += sTurnoAchou != -1 && sTurnoAchou != sEu.s.achouTurno;
    d = di || dp || sEu.s.cabem != sVuCabem || memcmp(sEu.s.limpa, limpa, MAX_TARGETS) != 0 ||
        (sModoZ != 0 && memcmp(sEu.s.quer, sProfQuer, MAX_TARGETS) != 0) ||
        (sTurnoAchou != -1 && sTurnoAchou != sEu.s.achouTurno) || (sTurnoAchou == -1 && sEu.procuraTurno);
    sEu.conferidos++;
    sEu.divergentes += d;
    sEu.quadros++;
}

/* o trecho (com os logs do gs_d3d) e, com final 1, a rodada inteira (o Port_Sair: a janela do roteiro emudece os trechos) */
static void eu_log(int final) {
    unsigned q, c, dv, di, dc, dp, dl, dq, dt;
    if (sEu.modo == 0) {
        return;
    }
    sEu.tQuadros += sEu.quadros; sEu.tConferidos += sEu.conferidos; sEu.tDivergentes += sEu.divergentes;
    sEu.tDivIni += sEu.divIni; sEu.tDivCabem += sEu.divCabem; sEu.tDivPedido += sEu.divPedido;
    sEu.tDivLimpa += sEu.divLimpa; sEu.tDivQuer += sEu.divQuer; sEu.tDivTurno += sEu.divTurno;
    if (final) {
        q = sEu.tQuadros; c = sEu.tConferidos; dv = sEu.tDivergentes; di = sEu.tDivIni; dc = sEu.tDivCabem;
        dp = sEu.tDivPedido; dl = sEu.tDivLimpa; dq = sEu.tDivQuer; dt = sEu.tDivTurno;
    } else {
        q = sEu.quadros; c = sEu.conferidos; dv = sEu.divergentes; di = sEu.divIni; dc = sEu.divCabem;
        dp = sEu.divPedido; dl = sEu.divLimpa; dq = sEu.divQuer; dt = sEu.divTurno;
    }
    if (sEu.modo == 1) {
        Diario_Escrever("gs_d3d: entrega numa passada (BT3_ENTREGA_UNICA)%s: %u entregas pela passada \303\272nica",
                        final ? ", a rodada inteira" : "", q);
    } else {
        Diario_Escrever("gs_d3d: entrega numa passada: confer\303\252ncia total (BT3_ENTREGA_UNICA_CONFERE)%s: %u entregas "
                        "conferidas, %u com diverg\303\252ncia (plano da VU1 %u, cabem %u, pedido %u, cleared %u, "
                        "profundidades %u, turno %u)", final ? ", a rodada inteira" : "", c, dv, di, dc, dp, dl, dq, dt);
    }
    sEu.quadros = sEu.conferidos = sEu.divergentes = sEu.divIni = sEu.divCabem = sEu.divPedido = 0;
    sEu.divLimpa = sEu.divQuer = sEu.divTurno = 0;
}

extern "C" void GsD3d_EntregaResumo(int final) {
    eu_log(final);
}

/* (degrau 2, etapa 4) A entrega, na gravação, com o retrato pronto e o desenho parado (gs_draw.c, desenho_entrega): o que o
   frame_end fazia do lado da gravação e o que passa de um lado ao outro.
     - o last do alvo mostrado (o GsDraw_TargetGet que o frame_end chamava);
     - a conta da VU1 (vu_plano, o que cabe no par) e, com ela, a regra do cleared da gravação: só o alvo com algum desenho
       não nativo que o desenho vai fazer (o da VU1 que não coube não conta, o sVuIni ~0); limpa[] chega com 1 para todo
       alvo com desenho não nativo e sai com a regra deste backend;
     - as profundidades novas (prof_garante) e as vagas sem textura (alvos_sem_textura), que abrem espaço no cache (só da
       gravação: o desenho não chama mais o GsDraw_X360Abre);
     - a medida da memória do quadro;
     - as texturas das vagas para o lado do desenho (sincroniza_alvos: o começo do quadro entregue), a fila das
       profundidades soltas e os contadores do trecho. */
static void entrega(const GsQuadro *q, unsigned char *limpa) {
    const char *antes = (const char *)gGsD3dEtapaGrav;
    uint32_t n;
#ifdef BT3_GS_ESPERAS
    uint64_t ft; /* (F5, etapa 8, gravação) as partes do gancho por família, fora da soma (gs_internal.h) */
#endif
    gGsD3dEtapaGrav = "entrega do retrato";
    if (q->vuJogo >= 0) {
        __sync(); /* (BT3_VU1_DIRETO) a escrita combinada da gravação no jogo de buffers sai deste núcleo antes de o desenho
                     poder mandar a GPU lê-la (o lwsync da trava da entrega não ordena essa memória) */
    }
    grav_junta();
    sPendGrav = 0; /* (o que foi pedido até aqui viaja com este retrato) */
    if (q->fbp >= 0) {
        GsDraw_TargetGet((uint32_t)q->fbp, 0);
    }
#ifdef BT3_GS_ESPERAS
    GS_FAM_INI(ft);
#endif
    if (eu_liga() == 1) { /* (BT3_ENTREGA_UNICA) as quatro passadas numa só */
        entrega_unica(q, limpa);
#ifdef BT3_GS_ESPERAS
        GS_FAM_PASSO(GS_FAM_E_PLANO, ft);
#endif
    } else {
        int confere = eu_liga() == 2;
        if (confere) {
            eu_confere_antes(q);
        }
        vu_plano(q);
        memset(limpa, 0, MAX_TARGETS);
        for (n = 0; n < q->drawCount; n++) {
            const GsDraw *d = &q->draws[n];
            if (d->native == 0 && d->target >= 0 && d->target < MAX_TARGETS && !(d->vu && sVuIni[n] == ~0u)) {
                limpa[d->target] = 1;
            }
        }
#ifdef BT3_GS_ESPERAS
        GS_FAM_PASSO(GS_FAM_E_PLANO, ft);
#endif
        prof_garante(q);
        turno_garante(q); /* (BT3_VISTAS_TURNO) */
        if (confere) {
            eu_confere_depois(q, limpa);
        }
    }
    alvos_sem_textura(limpa);
#ifdef BT3_GS_ESPERAS
    GS_FAM_PASSO(GS_FAM_E_ALVOS, ft);
#endif
    mem_mede();
#ifdef BT3_GS_ESPERAS
    GS_FAM_PASSO(GS_FAM_E_MEM, ft);
#endif
    sincroniza_alvos();
    sProfFilaD = sProfFilaG;
    sProfFilaG ^= 1;
    sProfFilaN[sProfFilaG] = 0;
    gGsD3dEtapaGrav = antes;
}

extern "C" {
GsBackend sD3dBackend = {
    "d3d9",
    d3d_init,
    frame_end,
    scale_changed,
    white_tex,
    tex_create,
    tex_upload,
    tex_destroy,
    tex_slots_left,
    target_ensure,
    target_drop,
    target_color,
    target_none,
    target_none,
    pipe_get,
    entrega,
    solta_pede,
    solta,
    vu_jogo,
    vu_feito,
#ifdef BT3_GS_LOTES
    lotes_prontos,
    lotes_prepara,
    lotes_desenha,
#endif
};
}

/* gs_texpack.c: o 360 não tem pacote de texturas (o leitor do PC é feito sobre a SDL) */
extern "C" {
void TexPack_Init(void) {}
int TexPack_Count(void) { return 0; }
const char *TexPack_Lookup(uint32_t tbp, uint32_t tbw, uint32_t psm, uint32_t tw, uint32_t th, uint32_t tcc, uint32_t cbp,
                           uint32_t cpsm, uint32_t *maxAlpha) {
    (void)tbp; (void)tbw; (void)psm; (void)tw; (void)th; (void)tcc; (void)cbp; (void)cpsm; (void)maxAlpha;
    return NULL;
}
int TexPack_Load(const char *path, TexPackImage *img) { (void)path; (void)img; return 0; }
void TexPack_Free(TexPackImage *img) { (void)img; }
}
