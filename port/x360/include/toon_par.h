/* (pendência 28, BT3_TOON_UNICO) O critério de estado para desenhar as duas camadas do programa 0 (gs_vu1.c, hle_program0)
   num desenho só. Uma parte do lutador sai em dois desenhos seguidos com a mesma geometria: A, a camada 0 (a textura do
   modelo, contexto 1), e B, a camada 1 (a rampa do toon endereçada pela luz, contexto 2). O desenho único (vs_vu0_toon e
   ps_gsz_toon no gs_d3d.hlsl) calcula as duas camadas por pixel e escreve, sem mistura, o que A e depois B deixariam no
   alvo. Ele só vale quando o estado dos dois prova a equivalência, e o que este arquivo decide é essa parte, pelos campos
   do pipeline do backend (a chave do pipeline_get do gs_draw.c: mistura, teste e escrita de profundidade, máscara de
   escrita) e pelo byte do BLENDFACTOR (o prepara do gs_d3d.cpp):
     - a mistura de A deixa no alvo a cor da fonte (A = Cs): sem mistura, ou ONE/ZERO, ou fator BLENDFACTOR 255 com o
       destino por zero ou por 1 - fator. É o ALPHA_1 0x64 de FIX 0x80 do jogo (ObjGs_AddFrame1);
     - a de B deixa o destino menos a fonte, preso em 0 (REVSUBTRACT, o destino por um e a fonte pelo fator 255): o
       ALPHA_2 0x62 de FIX 0x80 (ObjGs_AddFrame2Alpha). O 0x48 de um ramo (Cs * As + Cd) fica de fora: o produto pelo
       alfa da fonte na mistura não tem conta provada no shader;
     - A e B escrevem o RGB inteiro e B não escreve alfa (o alfa final é o de A, ou o de antes se A também não escreve);
     - a profundidade: A testa GEQUAL e escreve, B testa GEQUAL. Num pixel, B passa só onde o z do triângulo é o máximo que
       A deixou, ou seja, no último triângulo de A que passou nele, e o desenho único escreve ali a composição desse mesmo
       triângulo. A única diferença possível é um empate exato de profundidade entre dois triângulos da mesma parte no
       mesmo pixel (B subtrairia duas vezes); não há estado que o exclua (ver o teste, port/x360/tools/teste_toon.c).
   Fora disso, B que não deixa nada (sem cor, e sem profundidade ou com a mesma que A deixou) é só pulado: A sozinho é
   exatamente o par.
   O resto do critério (a mesma geometria, o mesmo uniforme fora da camada, o mesmo alvo e a mesma tesoura, o caminho do
   pixel shader) é do toon_par no gs_d3d.cpp, que tem a lista do quadro. C89, para o backend e para o teste no host. */
#ifndef TOON_PAR_H
#define TOON_PAR_H

/* o que o toon_par devolve: um par fundido, um par com B pulado, ou o motivo de não fundir */
enum {
    TOON_FUNDE,
    TOON_SO_A,
    TOON_R_ALVO,    /* alvo ou tesoura diferentes */
    TOON_R_MISTURA, /* a mistura de A não é a cópia da fonte ou a de B não é a subtração */
    TOON_R_MASCARA, /* A ou B sem o RGB inteiro, ou B escrevendo alfa */
    TOON_R_Z,       /* a profundidade fora de A GEQUAL com escrita e B GEQUAL */
    TOON_R_GEOM,    /* sem a marca da gravação (os mesmos vértices) ou com contagem diferente */
    TOON_R_UNI,     /* o uniforme difere fora da camada */
    TOON_R_FORA,    /* B não coube no buffer da VU1 do quadro (hoje ele não é desenhado) */
    TOON_R_SHADER,  /* um dos dois não iria pelo ps_gsz_tex (textura fora da memória do GS, DATE, teste de alfa, chaves) */
    TOON_MOTIVOS
};

/* um lado do par: os campos do Pipe do backend e o byte do BLENDFACTOR (0 a 255, como o prepara o calcula) */
typedef struct ToonLado {
    unsigned bkey; /* bits 0..8 da chave: 1 liga a mistura, 1..3 o fator da fonte, 4..6 o do destino, 7..8 o C */
    int fator, ztst, zwrite, wmask;
} ToonLado;

#define TOON_K0(b) (int)(((b) >> 1) & 7) /* (blend_key: 0 nada, 1 um, 2 C, 3 -C, 4 1 - C, 5 1 + C, que sai como um) */
#define TOON_K1(b) (int)(((b) >> 4) & 7)
#define TOON_C(b) (int)(((b) >> 7) & 3) /* 0 alfa da fonte, 1 do destino, 2 o FIX (BLENDFACTOR) */

/* a mistura do backend (aplica_blend) deixa no alvo exatamente a cor da fonte */
static int toon_copia(const ToonLado *l) {
    unsigned b = l->bkey;
    int k0 = TOON_K0(b), k1 = TOON_K1(b);
    if (!(b & 1)) {
        return 1;
    }
    if ((k0 == 1 || k0 == 5) && k1 == 0) {
        return 1; /* ONE, ZERO */
    }
    return TOON_C(b) == 2 && l->fator == 255 && k0 == 2 && (k1 == 0 || k1 == 4); /* BLENDFACTOR 1 e o destino por 0 */
}

/* a mistura deixa o destino menos a fonte, preso em 0: REVSUBTRACT, a fonte pelo BLENDFACTOR 1 e o destino por um */
static int toon_subtrai(const ToonLado *l) {
    unsigned b = l->bkey;
    return (b & 1) && TOON_K0(b) == 3 && TOON_K1(b) == 1 && TOON_C(b) == 2 && l->fator == 255;
}

/* a parte do critério que vem do estado: TOON_FUNDE, TOON_SO_A ou o motivo */
static int toon_estados(const ToonLado *a, const ToonLado *b) {
    if (b->wmask == 0 && (!b->zwrite || (b->ztst == 2 && a->ztst == 2 && a->zwrite))) {
        /* B não escreve cor, e não escreve profundidade, ou só a reescreve igual: com a mesma geometria, em GEQUAL depois de
           A em GEQUAL com escrita, B só passa onde o z é o que A deixou (o ramo 0x100000 do ObjDraw_SetLight) */
        return TOON_SO_A;
    }
    if (!toon_copia(a) || !toon_subtrai(b)) {
        return TOON_R_MISTURA;
    }
    if ((a->wmask & 7) != 7 || (b->wmask & 7) != 7 || (b->wmask & 8) != 0) {
        return TOON_R_MASCARA;
    }
    if (a->ztst != 2 || !a->zwrite || b->ztst != 2) {
        return TOON_R_Z;
    }
    return TOON_FUNDE;
}

#endif
