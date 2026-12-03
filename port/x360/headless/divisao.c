/*
 * As divisões de float do jogo que o 360 faz diferente do PS2 (decisão 52, issue #7), só na build de teste --divisao
 * (headless.py, pasta x86z). O código do jogo na x86 é compilado com -msoft-float: cada divisão de float vira uma
 * chamada a __divsf3 (port/src/softfloat_ps2.c, o modelo do PS2). Aqui ela entra por --wrap, sem mudar uma linha do
 * jogo nem do modelo, e cada ponto de divisão (o endereço de quem chamou; o addr2line da própria build dá o arquivo e
 * a linha) é contado, com os casos em que o FPU do 360 dá um resultado diferente do PS2:
 *
 *   zero      divisor zero ou subnormal (o PS2 não tem subnormal: lê como zero) e numerador não zero:
 *             o PS2 devolve o maior finito com o sinal (0x7F7FFFFF), o 360 devolve infinito (ou, com o divisor
 *             subnormal, um número enorme ou infinito);
 *   zero_zero 0/0 (os dois zero ou subnormais): o PS2 devolve o maior finito, o 360 devolve NaN (o caso da issue #7);
 *   estouro   divisor não zero e quociente acima do maior finito: o PS2 satura no maior finito, o 360 dá infinito.
 *
 * BT3_DIVISAO=arquivo liga. Cada caso novo (ponto e tipo) sai na hora ("novo TIPO RETORNO vblank V a=A b=B"), para a
 * anotação sobreviver a uma queda; na saída do programa, uma linha por ponto que rodou
 * ("ponto RETORNO total T zero Z zero_zero N estouro E primeiro_vblank V"), para separar as divisões que os roteiros
 * alcançam das que nenhum alcança. Sem a variável, a divisão segue direto, sem custo além do teste.
 * BT3_DIVISAO_TESTE=1 faz uma divisão 0/0 e uma 1/0 de propósito no começo, pelo caminho do registro, para provar que
 * ele enxerga os dois tipos (o controle negativo).
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

extern uint32_t __real___divsf3(uint32_t a, uint32_t b);
extern unsigned gPortVBlanks; /* plat_stub.c */

enum { ZERO, ZERO_ZERO, ESTOURO, TIPOS };
static const char *const sNome[TIPOS] = {"zero", "zero_zero", "estouro"};

#define VAGAS 32768 /* potência de 2; o jogo tem alguns milhares de pontos de divisão de float */
typedef struct {
    uint32_t ret;
    uint32_t total;
    uint32_t tipo[TIPOS];
    uint32_t vblank; /* do primeiro caso diferente; 0xFFFFFFFF sem caso */
} Ponto;
static Ponto sPontos[VAGAS];
static int sN, sCheio, sLigado = -1;
static FILE *sArq;

static void fecha(void) {
    int i;
    if (!sArq) return;
    for (i = 0; i < VAGAS; i++) {
        Ponto *p = &sPontos[i];
        if (!p->ret) continue;
        fprintf(sArq, "ponto 0x%08x total %u zero %u zero_zero %u estouro %u primeiro_vblank %d\n", p->ret, p->total,
                p->tipo[ZERO], p->tipo[ZERO_ZERO], p->tipo[ESTOURO], p->vblank == 0xFFFFFFFFu ? -1 : (int)p->vblank);
    }
    if (sCheio) fprintf(sArq, "tabela cheia: %d chamadas sem vaga\n", sCheio);
    fprintf(sArq, "fim %d pontos\n", sN);
    fclose(sArq);
    sArq = NULL;
}

static int ligado(void) {
    if (sLigado < 0) {
        const char *n = getenv("BT3_DIVISAO");
        sLigado = 0;
        if (n && *n) {
            sArq = fopen(n, "w");
            if (sArq) {
                setvbuf(sArq, NULL, _IOLBF, 0);
                atexit(fecha);
                sLigado = 1;
            }
        }
    }
    return sLigado;
}

static Ponto *ponto(uint32_t ret) {
    uint32_t h = (ret * 2654435761u) & (VAGAS - 1);
    int k;
    for (k = 0; k < VAGAS; k++, h = (h + 1) & (VAGAS - 1)) {
        Ponto *p = &sPontos[h];
        if (p->ret == ret) return p;
        if (!p->ret) {
            if (sN >= VAGAS / 2) break; /* metade cheia: para de abrir pontos, para a busca continuar curta */
            p->ret = ret;
            p->vblank = 0xFFFFFFFFu;
            sN++;
            return p;
        }
    }
    sCheio++;
    return NULL;
}

/* O caminho do jogo: só o quociente vem do modelo; a classificação olha os operandos e o resultado. */
static uint32_t divide(uint32_t a, uint32_t b, uint32_t ret) {
    uint32_t q = __real___divsf3(a, b);
    if (ligado()) {
        Ponto *p = ponto(ret);
        int tipo = -1;
        if ((b & 0x7F800000u) == 0)
            tipo = (a & 0x7F800000u) == 0 ? ZERO_ZERO : ZERO;
        else if ((q & 0x7FFFFFFFu) == 0x7F7FFFFFu)
            tipo = ESTOURO;
        if (p) {
            p->total++;
            if (tipo >= 0) {
                if (!p->tipo[tipo])
                    fprintf(sArq, "novo %s 0x%08x vblank %u a=%08x b=%08x\n", sNome[tipo], ret, gPortVBlanks, a, b);
                p->tipo[tipo]++;
                if (p->vblank == 0xFFFFFFFFu) p->vblank = gPortVBlanks;
            }
        }
    }
    return q;
}

uint32_t __wrap___divsf3(uint32_t a, uint32_t b) {
    static int testado;
    if (!testado) {
        const char *t = getenv("BT3_DIVISAO_TESTE");
        testado = 1;
        if (t && *t == '1') {
            divide(0, 0, 0xDEAD0000u);          /* 0/0 */
            divide(0x3F800000u, 0, 0xDEAD0001u); /* 1/0 */
        }
    }
    return divide(a, b, (uint32_t)(uintptr_t)__builtin_return_address(0));
}
