/* (BT3_COPIA_ANTES=1, padrão 0) A cópia dos REF pequenos da lista antes da primeira espera do Gfx_EndFrame (gs_core.c: o
   ref_copia, o Port_GsCopiaAntes, o Port_GsVif1Chain; src/sys/gfx.c chama o Port_GsCopiaAntes).

   O custo: no Tag Team em quatro vistas a gravação é o limite dos quadros lentos e o único trecho em série entre ela e o
   jogo é o fim do Port_GsVif1Chain: com a gravação já sem trabalho (o clear do quadro acabou), o jogo passeia pelas
   etiquetas da lista e copia os REF pequenos (o ref_copia, uns 0,77 ms de passeio e 0,16 de memcpy, amostrador do
   consolidado 6) e só depois solta a lista. Aqui o mesmo passeio, com as mesmas regras, vai para antes do primeiro
   sceGsSyncPath do Gfx_EndFrame, onde o jogo esperaria a gravação do quadro anterior de qualquer jeito.

   Por que vale (a ordem do Gfx_EndFrame, gfx.c): no ponto da cópia a lista está fechada (o PadWatch_Draw e o
   Vu0_CheckState vêm antes; o Dma_Flush só acrescenta um CNT do FINISH e um END, sem REF, onde o gDmaCur aponta). Entre a
   cópia e a soltura o jogo só espera (sceGsSyncPath, Vsync_Wait com o vblank do port e o Vsync_Handler, que conta e chama
   o ADXPS2_ExecVint vazio), manda o clear pelo canal da GIF (o sceGsSwapDBuff, de gGfx.db, fora da lista) e escreve os
   registradores do vídeo (Gfx_SetDisplayRegs): nada escreve na lista nem na memória que os REF dela citam. O passeio para
   na etiqueta do gDmaCur, a primeira que o fecho do Dma_Flush escreve; uma etiqueta do buffer além dela desiste da cópia.

   O portão na entrega (o que torna o resto do jogo indiferente à cópia antes): a lista só vai com a cópia antes se for a
   mesma (o começo dela), o gDmaCur não andou (nada acrescentado), houve exatamente as duas esperas e a uma transferência
   pelo canal da GIF do Gfx_EndFrame, e o Dma_ResetBuffers não a jogou fora. O filme (movie.c) espera duas vezes mais e
   manda a imagem pelo canal da GIF entre o Gfx_EndFrame e o Dma_Flush: o portão recusa. Recusada, a cópia antes é
   desfeita (cada etiqueta volta à origem, conferida antes pelo endereço que a cópia pôs) e a entrega copia como hoje.

   As duas áreas: a cópia antes acontece com a gravação ainda lendo a lista anterior, e a lista anterior lê a sCopia (a
   cópia adiada dos envios de textura materializa dela até o fim do trabalho, e o BT3_SOMA_MEMO lembra somas por ponteiro
   dentro do trabalho). Por isso a lista da vez usa a outra área: a área de uma lista só volta a ser escrita na cópia da
   lista seguinte à seguinte, depois de a entrega desta ter esperado o fim do trabalho que a lia (o render_wait da
   entrega). Com a chave em 0 a área é sempre a 0 e o ref_copia é o de sempre.

   A garantia da cópia adiada (tex_adiada.h) e do BT3_SOMA_MEMO muda só no nome do instante: a sCopia de uma lista não muda
   do instante da cópia (agora antes da espera) até o fim do trabalho dela, e a memória do jogo que ela cita não muda entre
   a cópia e a soltura (o portão).

   BT3_COPIA_ANTES_CONFERE=1 (com a chave): na entrega aceita pelo portão, a cópia antes é desfeita e refeita pelo caminho
   de hoje numa terceira área (1 MB); as duas são comparadas byte a byte (bytes diferentes e entregas com diferença
   contados) e a estrutura (o mesmo total e cada etiqueta apontando para o mesmo deslocamento). Com a estrutura igual a
   área da lista recebe os bytes de hoje e as etiquetas voltam para ela (a imagem é a do caminho de hoje); com a estrutura
   diferente a lista vai com a terceira área. BT3_COPIA_ANTES_ESTRAGA=1 (com a conferência): uma cópia em cada sete sai
   com o bit 0 do primeiro byte trocado, para ver a conferência acusar.

   Só inteiros e memória: o teste no host (port/x360/tools/teste_copia_antes.sh) inclui o gs_core.c. */
#ifndef COPIA_ANTES_H
#define COPIA_ANTES_H

#define CA_ENTRADAS 65536u /* a área de 1 MB em REF de uma quadword: a tabela nunca enche antes da área */

typedef struct CaEntrada {
    uint32_t tag; /* o endereço da etiqueta, na lista */
    uint32_t src; /* o tag[1] de antes da cópia: a origem na memória do jogo */
    uint32_t off; /* onde a cópia está na área */
} CaEntrada;

/* por que uma cópia antes não foi com a lista */
enum { CA_D_LISTA, CA_D_CURSOR, CA_D_ESPERAS, CA_D_GIF, CA_D_ZERADA, CA_D_REFEITA, CA_D_RUIM, CA_D_N };

typedef struct CopiaAntes {
    uint8_t *area[2]; /* as duas áreas: a 0 é a sCopia de sempre */
    uint8_t *dest;    /* onde o ref_copia escreve: a área da próxima lista (ou a da conferência); NULL: a sCopia */
    uint8_t *conf;    /* (a conferência) a área do caminho de hoje */
    int prox;         /* a área da próxima lista */
    int liga, confere, estraga;
    /* a cópia antes, à espera da sua lista */
    int tem;
    uint32_t inicio, cur, usado, n, estouros, esperas, gif, ultimoUsado;
    CaEntrada *e;
    /* contadores acumulados (o resumo tira a diferença: a gravação lê, o jogo conta) */
    uint32_t antecipadas, usadas, semAntes, desc[CA_D_N], restauradas, naoRestauradas, estragadas;
    uint32_t conferidas, divergentes, estruturais;
    uint64_t bytes, bytesDiferentes, tAntes, tEntrega;
} CopiaAntes;

/* desfaz a cópia antes: cada etiqueta que ainda aponta para onde a cópia a pôs volta à origem. De trás para a frente: uma
   etiqueta que o passeio visita duas vezes (um RET que volta por um CALL antigo) foi copiada da própria cópia na segunda, e
   só desfeita na ordem inversa ela volta à origem de verdade. */
static void ca_restaura(CopiaAntes *c) {
    uint8_t *area = c->area[c->prox];
    uint32_t k;
    for (k = c->n; k-- > 0;) {
        uint32_t *tag = (uint32_t *)(uintptr_t)c->e[k].tag;
        if (tag[1] == (uint32_t)(uintptr_t)(area + c->e[k].off)) {
            tag[1] = c->e[k].src;
            c->restauradas++;
        } else {
            c->naoRestauradas++;
        }
    }
    c->n = 0;
}

/* O passeio do ref_copia (gs_core.c, as mesmas regras) da lista em `inicio`, parado na etiqueta `cur` (onde o Dma_Flush
   vai escrever o fecho, sem REF): cada REF pequeno com a etiqueta num dos dois buffers de lista vai para a área da próxima
   lista, a etiqueta passa a apontar para a cópia e a origem fica na tabela. Devolve 1 se a cópia está feita; 0 se o passeio
   chegou a uma etiqueta do buffer além do fim, ou não acabou (a cópia é desfeita e a entrega copia como hoje). */
static int ca_antecipa(CopiaAntes *c, uint32_t inicio, uint32_t cur, const uint32_t *buf, uint32_t bufBytes, uint32_t qwcMax,
                       uint32_t areaBytes) {
    uint8_t *area = c->area[c->prox];
    uint32_t stack[2], sp = 0, usado = 0, tadr = inicio, fimBuf;
    int guard, ok = 0;

    c->n = 0;
    c->estouros = 0;
    fimBuf = cur >= buf[0] && cur < buf[0] + bufBytes ? buf[0] + bufBytes : buf[1] + bufBytes;
    for (guard = 0; guard < 100000; guard++) {
        uint32_t *tag, qwc, id, addr, at;
        int end = 0;

        if (tadr == cur) { /* o fecho do Dma_Flush: um CNT e o END */
            ok = 1;
            break;
        }
        if (tadr > cur && tadr < fimBuf) { /* além do fim: só o fecho estaria ali */
            break;
        }
        tag = (uint32_t *)(uintptr_t)tadr;
        qwc = tag[0] & 0xFFFF;
        id = (tag[0] >> 28) & 7;
        addr = tag[1];
        at = tadr;
        switch (id) {
        case 0: case 3: case 4:
            if (qwc != 0 && qwc <= qwcMax && ((at >= buf[0] && at < buf[0] + bufBytes) || (at >= buf[1] && at < buf[1] + bufBytes))) {
                if (usado + qwc * 16 <= areaBytes) {
                    memcpy(area + usado, (const void *)(uintptr_t)addr, qwc * 16);
                    tag[1] = (uint32_t)(uintptr_t)(area + usado);
                    c->e[c->n].tag = at;
                    c->e[c->n].src = addr;
                    c->e[c->n].off = usado;
                    if (c->estraga && c->n % 7 == 3) { /* (BT3_COPIA_ANTES_ESTRAGA: o erro de propósito) */
                        area[usado] ^= 1;
                        c->estragadas++;
                    }
                    c->n++;
                    usado += qwc * 16;
                } else {
                    c->estouros++;
                }
            }
            if (id == 0) { end = 1; } else { tadr += 16; }
            break;
        case 1: tadr += 16 + qwc * 16; break;
        case 2: tadr = addr; break;
        case 5: if (sp < 2) { stack[sp++] = tadr + 16 + qwc * 16; } tadr = addr; break;
        case 6: if (sp > 0) { tadr = stack[--sp]; } else { end = 1; } break;
        default: end = 1; break;
        }
        if (end) { /* a lista acaba antes do fecho: a entrega pararia no mesmo lugar */
            ok = 1;
            break;
        }
    }
    c->usado = usado;
    if (!ok) {
        ca_restaura(c);
        c->desc[CA_D_RUIM]++;
        return 0;
    }
    c->bytes += usado;
    return 1;
}

#endif
