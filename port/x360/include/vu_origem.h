/* (BT3_VISTAS_UNICO) A origem de cada quadword da memória da VU1 (gs_vu1.c): de onde, na memória do jogo, veio o que está
   em cada uma das 1024 quadwords, para a gravação (gs_draw.c, vistas_unico.h) saber se os vértices de um lote são os
   mesmos de um lote anterior do quadro sem comparar os bytes.

   Os GsGpu_DrawVu* recebem um ponteiro para dentro da vu.mem, que todo lote reaproveita (o TOP do double buffer): o
   ponteiro e a contagem iguais não dizem nada do conteúdo. O que diz é a cópia que encheu aquela região: um Unpack V4-32
   sem máscara, modo 0 e CL = WL (o caminho da cópia direta do vu1_unpack, o de todos os modelos do jogo) põe nas quadwords
   addr .. addr + n - 1 os bytes de src .. src + 16 n - 1, sem conta nenhuma. Cada um desses Unpack recebe um número
   (crescente) e cada quadword guarda o número do último que a escreveu; o anel guarda, por número, o src e o addr. Uma
   região cujas quadwords têm todas o mesmo número válido veio inteira, contígua, de src + 16 * (q0 - addr).

   Tudo o mais que escreve na vu.mem apaga a origem do que escreveu: os outros caminhos do Unpack (as quadwords que eles
   tocam, uma a uma), o Unpack cujos dados o VIF juntou no seu buffer de passagem (o ponteiro é do buffer, reaproveitado; o
   gs_core.c avisa), e, sem saber onde, o interpretador e a volta do estado (GsVu1_StateKeep): esses invalidam todos os
   números já dados (vo_invalida). Um número que saiu do anel também não vale.

   (Desde 14/11/2026) A origem pode ficar parada num trecho (vo_ativa(o, 0): no quadro de uma vista só a gravação não a
   consulta, e quem chama deixa de anotar o Unpack, que é o que custa). Parada, toda consulta dá NULL; ao voltar, os números
   já dados não valem (vo_invalida), pois as quadwords escritas no trecho parado ficaram com o número antigo.

   Só leitura de inteiros, sem XDK: o teste no host (port/x360/tools/teste_vistas.c) usa este arquivo como está. */
#ifndef VU_ORIGEM_H
#define VU_ORIGEM_H

#define VO_QW 1024u  /* quadwords da memória da VU1 */
#define VO_ANEL 64u  /* os últimos Unpack lembrados (o lote lê os que vieram logo antes do MSCAL/MSCNT dele) */

typedef struct VoUnpack {
    uint32_t id, addr;
    const unsigned char *src;
} VoUnpack;

typedef struct VuOrigem {
    uint32_t id[VO_QW];       /* o número do último Unpack de cópia direta que escreveu a quadword; 0: outra coisa */
    VoUnpack anel[VO_ANEL];   /* por número (id % VO_ANEL) */
    uint32_t prox, min;       /* o próximo número; os menores que min não valem (vo_invalida) */
    uint32_t mudancas;        /* toda escrita conta: a última consulta (vo_consulta_lembra) só vale sem nenhuma depois */
    uint32_t mq0, mnq, mmud;
    const void *mres;
    int mtem;
    int ativa;                /* 0: parada (vo_ativa); quem chama não anota o Unpack e a consulta dá NULL */
} VuOrigem;

static void vo_inicia(VuOrigem *o) {
    memset(o, 0, sizeof(*o));
    o->prox = 1;
    o->min = 1;
    o->ativa = 1;
}

/* o interpretador ou a volta do estado escreveram em lugar não sabido: nenhuma origem anterior vale */
static void vo_invalida(VuOrigem *o) {
    o->min = o->prox;
    o->mudancas++;
}

/* para (0) ou volta (1) a anotar: ao voltar, nada do que foi anotado antes vale */
static void vo_ativa(VuOrigem *o, int ativa) {
    if (ativa && !o->ativa) {
        vo_invalida(o);
    } else if (!ativa && o->ativa) {
        o->mudancas++; /* (a consulta lembrada também deixa de valer) */
    }
    o->ativa = ativa;
}

/* um Unpack que escreveu n quadwords a partir de addr (com a volta em 1024). direta: a cópia V4-32 de bytes de src, com
   src estável (não o buffer de passagem do VIF); senão as quadwords perdem a origem. (O caminho geral do Unpack, que pode
   pular quadwords com CL > WL, chama vo_apaga por quadword escrita.) */
static void vo_unpack(VuOrigem *o, uint32_t addr, uint32_t n, const void *src, int direta) {
    uint32_t k, id = 0;
    o->mudancas++;
    if (direta) {
        if (o->prox >= 0xFFFFFF00u) { /* (a volta dos números, depois de bilhões de Unpack: tudo recomeça) */
            vo_inicia(o);
        }
        id = o->prox++;
        o->anel[id % VO_ANEL].id = id;
        o->anel[id % VO_ANEL].addr = addr & (VO_QW - 1);
        o->anel[id % VO_ANEL].src = (const unsigned char *)src;
    }
    for (k = 0; k < n; k++) {
        o->id[(addr + k) & (VO_QW - 1)] = id;
    }
}

static void vo_apaga(VuOrigem *o, uint32_t q) {
    o->id[q & (VO_QW - 1)] = 0;
    o->mudancas++;
}

/* a origem das nq quadwords a partir de q0 (q0 + nq <= 1024, sem volta: o que os hle_program* garantem), ou NULL quando
   elas não vieram todas do mesmo Unpack de cópia direta ainda válido */
static const void *vo_consulta(const VuOrigem *o, uint32_t q0, uint32_t nq) {
    uint32_t id, k;
    const VoUnpack *u;
    if (!o->ativa || nq == 0 || q0 >= VO_QW || nq > VO_QW - q0) {
        return NULL;
    }
    id = o->id[q0];
    if (id == 0 || id < o->min) {
        return NULL;
    }
    u = &o->anel[id % VO_ANEL];
    if (u->id != id) {
        return NULL;
    }
    for (k = 1; k < nq; k++) {
        if (o->id[q0 + k] != id) {
            return NULL;
        }
    }
    return u->src + 16u * ((q0 - u->addr) & (VO_QW - 1));
}

/* a mesma consulta, lembrando a última: as duas camadas do toon (hle_program0, hle_program1) consultam a mesma região
   sem Unpack no meio, e a segunda não refaz a varredura */
static const void *vo_consulta_lembra(VuOrigem *o, uint32_t q0, uint32_t nq) {
    if (o->mtem && q0 == o->mq0 && nq == o->mnq && o->mudancas == o->mmud) {
        return o->mres;
    }
    o->mres = vo_consulta(o, q0, nq);
    o->mq0 = q0;
    o->mnq = nq;
    o->mmud = o->mudancas;
    o->mtem = 1;
    return o->mres;
}

#endif
