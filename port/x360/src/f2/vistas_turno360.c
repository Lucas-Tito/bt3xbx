/*
 * (BT3_VISTAS_TURNO=1, padrão 0) As vistas por turno do lado do jogo: a decisão de cada quadro (vistas_turno.h), a máscara
 * que a TagTeam_ViewVisible honra no desenho e os marcadores do ponto P para o backend. Chamada só pela Battle_DrawSplit
 * (src/battle/battle.c, sob PORT_X360). Com a chave em 0 nada muda: nenhuma máscara, nenhum marcador do turno (o do
 * quadro dividido, VT_DIVIDIDO, vai sempre: é o do BT3_VISTAS_UNICO). C89 (cl -TC).
 */
#include <stdlib.h>
#include <string.h>
#include "../diario.h"
#include "../../include/vistas_turno.h"

/* (gs_d3d.cpp) o backend: a chave publicada para ele e a falta da textura da imagem guardada */
extern volatile int gVistasTurnoLigado;
extern volatile int gVistasTurnoSem;

/* do jogo */
extern int TagTeam_Active(void);
extern int TagTeam_ViewCount(void);
extern int TagTeam_ViewVisible(int view);
extern void TagTeam_ViewRect(int view, int *r);
extern void Port_GsMarker(int effect);
extern void Dma_AddFrame(int fbp, int fbw, int fbmsk);

/* As vistas que o desenho deste trecho do quadro monta (bits); 0: todas. Lida pela TagTeam_ViewVisible (tag_team.c) e pelo
   desfoque da câmera (gfxm_a.c); diferente de 0 só entre o começo da Battle_DrawSplit e o ponto P de um quadro revezado. */
int gTagVistasDesenho;

static int sChave = -1;
static VtEstado sEst;
static VtQuadro sAgora;
static unsigned sCodigo[VT_VISTAS];
static int sUltimaVisivel = -1, sUltimaDesenhada = -1;
static struct {
    unsigned quadros, visiveis, desenhadas, repostas, guardadas, motivo[VT_MOTIVOS];
} sConta;

static void le_chave(void) {
    const char *e = getenv("BT3_VISTAS_TURNO");
    sChave = e == NULL || atoi(e) != 0; /* (13/11/2026) ligadas por padrão; BT3_VISTAS_TURNO=0 desliga */
    gVistasTurnoLigado = sChave;
    if (sChave) {
        Diario_Escrever("vistas por turno: ligadas (BT3_VISTAS_TURNO=1): com 3 ou 4 vistas, metade desenhada por quadro, a "
                        "outra metade pela imagem guardada no quadro anterior");
    }
}

/* O começo do desenho de um quadro dividido. quadro: o gGfx.frame; estavel: o jogo permite revezar (battle.c). */
void Port_VistasTurnoComeca(int quadro, int estavel) {
    unsigned visiveis = 0;
    int i, n, r[4];
    /* (BT3_VISTAS_UNICO, vistas_unico.h) o quadro dividido para a gravação, antes de qualquer lote dele e com qualquer valor
       desta chave: o reaproveitamento dos vértices entre as vistas só liga nele */
    Port_GsMarker(VT_DIVIDIDO);
    if (sChave < 0) {
        le_chave();
    }
    gTagVistasDesenho = 0;
    if (!sChave) {
        return;
    }
    sUltimaVisivel = sUltimaDesenhada = -1;
    n = TagTeam_Active() ? TagTeam_ViewCount() : 0;
    for (i = 0; i < n && i < VT_VISTAS; i++) {
        sCodigo[i] = 0;
        if (TagTeam_ViewVisible(i)) {
            visiveis |= 1u << i;
            TagTeam_ViewRect(i, r);
            sCodigo[i] = vt_codigo(r);
            sUltimaVisivel = i;
        }
    }
    vt_decide(&sEst, (unsigned)quadro, visiveis, vt_assinatura(visiveis, sCodigo), estavel && !gVistasTurnoSem, &sAgora);
    for (i = 0; i < VT_VISTAS; i++) {
        if ((sAgora.desenha >> i) & 1u) {
            sUltimaDesenhada = i;
        }
    }
    if (sAgora.motivo == VT_REVEZA) {
        gTagVistasDesenho = (int)sAgora.desenha;
    }
    sConta.quadros++;
    sConta.visiveis += (unsigned)vt_conta(sAgora.visiveis);
    sConta.desenhadas += (unsigned)vt_conta(sAgora.desenha);
    sConta.repostas += (unsigned)vt_conta(sAgora.repoe);
    sConta.guardadas += (unsigned)vt_conta(sAgora.guarda);
    sConta.motivo[sAgora.motivo]++;
}

/* A última vista visível quando ela ficou fora da vez neste quadro (-1: não ficou, ou chave desligada): a Battle_DrawSplit
   deixa a câmera dela como a corrente depois dos laços por vista, como no quadro com todas desenhadas. */
int Port_VistasTurnoUltima(void) {
    return sChave > 0 && gTagVistasDesenho != 0 && sUltimaVisivel != sUltimaDesenhada ? sUltimaVisivel : -1;
}

/* O ponto P (depois da última passada 3D, antes do HUD): a máscara sai, as vistas fora da vez voltam da imagem guardada e
   as desenhadas são guardadas. fbp: o buffer do quadro (GFX_FRAME_FBP), que o marcador toma como alvo. */
void Port_VistasTurnoPonto(int fbp) {
    int i;
    if (sChave <= 0) {
        return;
    }
    gTagVistasDesenho = 0;
    if ((sAgora.repoe | sAgora.guarda) != 0) {
        Dma_AddFrame(fbp, 8, 0); /* (o FRAME do quadro, como o Gfx_AddDefaultEnv o deixa: o alvo dos marcadores) */
        for (i = 0; i < VT_VISTAS; i++) {
            if ((sAgora.repoe >> i) & 1u) {
                Port_GsMarker(VT_MARCA | VT_REPOE | (int)sCodigo[i]);
            }
        }
        for (i = 0; i < VT_VISTAS; i++) {
            if ((sAgora.guarda >> i) & 1u) {
                Port_GsMarker(VT_MARCA | (int)sCodigo[i]);
            }
        }
    }
    if (gX360Log && sConta.quadros >= 60) {
        unsigned q = sConta.quadros;
        Diario_Escrever("vistas por turno: %u quadros divididos: %.2f vistas visíveis e %.2f desenhadas por quadro (%.2f repostas, "
                        "%.2f guardadas); %u revezados; cheios: %u instáveis, %u com menos de 3 vistas, %u na troca de "
                        "disposição, %u sem imagem guardada%s", q, (double)sConta.visiveis / q, (double)sConta.desenhadas / q,
                        (double)sConta.repostas / q, (double)sConta.guardadas / q, sConta.motivo[VT_REVEZA],
                        sConta.motivo[VT_INSTAVEL], sConta.motivo[VT_POUCAS], sConta.motivo[VT_MUDOU],
                        sConta.motivo[VT_SEM_IMAGEM], gVistasTurnoSem ? "; o backend ficou sem a textura: tudo cheio" : "");
        memset(&sConta, 0, sizeof(sConta));
    }
}
