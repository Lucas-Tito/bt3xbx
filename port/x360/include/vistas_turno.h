/* (BT3_VISTAS_TURNO=1, padrão 0) As vistas por turno: no Tag Team com 3 ou 4 vistas, cada quadro do jogo desenha só metade
   delas, alternando (as duas primeiras visíveis num quadro, as outras no seguinte), e as que ficaram de fora mostram a
   imagem do último quadro em que foram desenhadas. A lógica do jogo (posições, golpes, som) segue a cada quadro; só o
   desenho reveza.

   Quem faz o quê:
   - o jogo (src/battle/battle.c, Battle_DrawSplit, pela port/x360/src/f2/vistas_turno360.c): no começo do desenho decide
     o quadro (vt_decide) e a TagTeam_ViewVisible passa a dizer 0 para as vistas fora da vez até o ponto P, então o
     cenário, os lutadores, os efeitos e as passadas por vista dessas vistas não são montados (nem a VU0 de cada uma, nem
     a lista, nem a gravação delas). P fica depois da última passada 3D (StgFx_DrawPost) e antes do HUD;
   - em P o jogo manda marcadores (Port_GsMarker, VT_MARCA): primeiro "repõe" para cada vista fora da vez, depois "guarda"
     para cada vista desenhada (no quadro cheio, todas). Cada marcador leva o retângulo da vista no código de 5 bits do
     TagView_HudMarker (include/battle/tag_view_layout.h), sem ler o estado do jogo na gravação;
   - o backend (port/x360/src/gs/gs_d3d.cpp, nativas 6 e 7): "guarda" é um Resolve do retângulo da EDRAM para uma textura
     do tamanho de um alvo; "repõe" é a cópia do retângulo dessa textura de volta para a EDRAM, por cima do que as passadas
     de tela cheia (névoa, contorno, água) deixaram ali sobre a tela limpa. Depois de P vêm o HUD, os textos, as tintas da
     frente e os escurecimentos, desenhados em todas as vistas a cada quadro e nunca guardados: nada é aplicado duas vezes,
     e o FXAA e a cópia para a tela pegam a imagem inteira como sempre.

   A imagem guardada é a das vistas antes do HUD, no último quadro em que cada uma foi desenhada: a vista fora da vez tem
   no máximo um quadro de idade. Ela só vale na mesma disposição (as mesmas vistas visíveis nos mesmos retângulos) e numa
   sequência de quadros sem salto; fora disso o quadro é cheio. Quadro cheio também: chave desligada, menos de 3 vistas
   visíveis, quadro instável (pausa, fora da luta, câmera de cena, vista prioritária, escurecimento, o cruzamento da tela; o
   jogo decide em battle.c) e o backend sem a textura. O quadro cheio estável guarda todas as vistas; o instável não guarda
   nenhuma (a imagem dele pode ter o escurecimento ou a câmera de cena), então o primeiro quadro estável depois dele é
   cheio de novo.

   Só inteiros, C89, sem XDK: o cl do 360 (-TC), o gcc do jogo e o teste no host (port/x360/tools/teste_turno.c) usam este
   arquivo como está. */
#ifndef VISTAS_TURNO_H
#define VISTAS_TURNO_H

#define VT_MARCA 0x400       /* o marcador: VT_MARCA | (VT_REPOE se repõe) | o código do retângulo (5 bits) */
#define VT_REPOE 0x20
#define VT_MARCA_FIM 0x440   /* (os marcadores vão de VT_MARCA a VT_MARCA_FIM - 1) */
/* (14/11/2026) o começo de um quadro dividido (a Battle_DrawSplit, pela Port_VistasTurnoComeca, com qualquer valor do
   BT3_VISTAS_TURNO): a gravação liga o BT3_VISTAS_UNICO no resto do quadro. O mesmo VV_MARCA_DIVIDIDO do vistas_unico.h. */
#define VT_DIVIDIDO 0x440
#define VT_VISTAS 4

/* por que o quadro foi cheio (VT_REVEZA: revezado) */
#define VT_REVEZA 0
#define VT_INSTAVEL 1  /* o jogo disse instável, ou a chave desligada, ou o backend sem a textura */
#define VT_POUCAS 2    /* menos de 3 vistas visíveis */
#define VT_MUDOU 3     /* o primeiro quadro, um salto de quadro ou outra disposição */
#define VT_SEM_IMAGEM 4 /* alguma vista fora da vez sem imagem guardada (depois de um quadro instável) */
#define VT_MOTIVOS 5

typedef struct VtEstado {
    unsigned quadro;      /* o quadro do jogo da última decisão */
    unsigned assinatura;  /* a disposição dela (vt_assinatura) */
    unsigned guardadas;   /* as vistas com imagem guardada nesta disposição */
    int vez;              /* 0: o próximo quadro revezado desenha o primeiro grupo; 1: o segundo */
} VtEstado;

typedef struct VtQuadro {
    unsigned visiveis;  /* as vistas visíveis (bits) */
    unsigned desenha;   /* as desenhadas neste quadro */
    unsigned repoe;     /* as repostas da imagem guardada (visíveis fora da vez) */
    unsigned guarda;    /* as guardadas em P */
    int motivo;         /* VT_REVEZA ou o motivo do quadro cheio */
} VtQuadro;

/* o código de 5 bits do retângulo de uma vista (x em 128, y em 224, largura 512, altura 448): o mesmo do TagView_HudMarker
   sem o 0x80 e o 0x20, que o TagView_HudRect desfaz na gravação (gs_draw.c, GsGpu_Native) */
static unsigned vt_codigo(const int *r) {
    return (unsigned)(r[0] / 128) | (unsigned)(r[1] / 224) << 2 | (unsigned)(r[2] == 512) << 3 | (unsigned)(r[3] == 448) << 4;
}

/* a disposição: as vistas visíveis e o retângulo de cada uma (5 bits por vista) */
static unsigned vt_assinatura(unsigned visiveis, const unsigned *codigos) {
    unsigned a = visiveis & 15u;
    int i;
    for (i = 0; i < VT_VISTAS; i++) {
        if ((visiveis >> i) & 1u) {
            a |= (codigos[i] & 31u) << (4 + 5 * i);
        }
    }
    return a;
}

static int vt_conta(unsigned m) {
    int n = 0;
    while (m != 0) {
        n += (int)(m & 1u);
        m >>= 1;
    }
    return n;
}

/* o primeiro grupo: as duas primeiras vistas visíveis (com 4: 0 e 1; com 3: as duas primeiras, e a terceira no outro) */
static unsigned vt_primeiro(unsigned visiveis) {
    unsigned g = 0;
    int i, n = 0;
    for (i = 0; i < VT_VISTAS && n < 2; i++) {
        if ((visiveis >> i) & 1u) {
            g |= 1u << i;
            n++;
        }
    }
    return g;
}

/* O quadro `quadro` do jogo (o gGfx.frame: +1 por quadro), com as vistas `visiveis` na disposição `assinatura`; estavel: o
   jogo e o backend permitem revezar. Escreve o quadro em o e avança o estado. */
static void vt_decide(VtEstado *e, unsigned quadro, unsigned visiveis, unsigned assinatura, int estavel, VtQuadro *o) {
    unsigned a = vt_primeiro(visiveis), d;
    int motivo = VT_REVEZA;
    visiveis &= 15u;
    o->visiveis = visiveis;
    d = e->vez ? visiveis & ~a : a;
    if (!estavel) {
        motivo = VT_INSTAVEL;
    } else if (vt_conta(visiveis) < 3) {
        motivo = VT_POUCAS;
    } else if (quadro != e->quadro + 1u || assinatura != e->assinatura) { /* (o estado zerado: a assinatura 0 não tem vista) */
        motivo = VT_MUDOU;
    } else if ((visiveis & ~d & ~e->guardadas) != 0) {
        motivo = VT_SEM_IMAGEM;
    }
    o->motivo = motivo;
    if (motivo == VT_REVEZA) {
        o->desenha = d;
        o->repoe = visiveis & ~d;
        o->guarda = d;
        e->guardadas |= d;
        e->vez ^= 1;
    } else {
        o->desenha = visiveis;
        o->repoe = 0;
        /* o quadro cheio estável com vistas para revezar guarda todas; o resto não guarda */
        o->guarda = motivo == VT_INSTAVEL || motivo == VT_POUCAS ? 0 : visiveis;
        e->guardadas = o->guarda;
        e->vez = 0;
    }
    e->quadro = quadro;
    e->assinatura = assinatura;
}

#endif
