/* (BT3_ENVIO_ORIGEM) O hash de página e o da paleta pela origem do envio (gs_core.c: transfer_data, Gs_PageHash; gs_draw.c:
   clut_hash), em vez de reler a VRAM a cada reenvio.

   O custo: no Tag Team em quatro vistas (console, 13/11, tag_q4) o jogo manda uns 1.300 pedaços de imagem por quadro (uns
   10,9 MB), e quase todo pedaço cai num destino que outro conteúdo reescreveu desde a vez anterior (o jogo reveza texturas
   no mesmo endereço a cada vista; por isso o BT3_ENVIO_IGUAL não rendeu). Cada envio sobe a geração das páginas
   (gGsPageGen), e o texture_get pede o Gs_PageHash de cada página da textura: 1.321 hashes de 8 KB por quadro, uns 6,2 ms,
   para achar no cache uma textura que ele já tinha (0 decodificadas). O mesmo para a paleta (clut_hash, 256 vram_rw).

   A identidade: cada bloco de 256 bytes da VRAM tem uma assinatura de 64 bits (0: desconhecida) que determina o conteúdo
   dele, montada pela origem dos envios que o escreveram:
   - o envio (TRXDIR) começa com a semente do destino: dbp, dbw, formato, retângulo;
   - cada pedaço IMAGE tem a identidade: a origem na memória do jogo (o ponteiro), os bytes, a posição no envio (gs.tpos) e a
     soma do pedaço inteiro (eo_soma: duas faixas de adições e deslocamentos, sem multiplicação; feita junto da cópia, a
     seção "A soma junto da cópia" abaixo). A assinatura corrente do envio, R, encadeia a semente e as identidades dos pedaços
     já escritos: R determina todos os bytes que o envio escreveu até ali (o retângulo é escrito em ordem de linha, do
     começo para o fim, e cada pedaço continua de onde o anterior parou);
   - um bloco cujos pixels (um retângulo alinhado de 8 x 8, 16 x 8, 16 x 16 ou 32 x 16, ei_dims) estão todos dentro do
     retângulo fica completo no pedaço que escreve o último deles (o de baixo à direita): a assinatura dele vira
     mistura(R, bloco). Todos os 256 bytes foram escritos pelo envio, então R os determina; o que a VRAM tinha antes não
     conta. Mesmo quando dois retângulos de pixels caem no mesmo bloco (largura maior que a do buffer, a volta dos 4 MB): o
     bloco completo foi todo escrito pelo envio e o resto do envio também é determinado por R;
   - o bloco de dentro ainda incompleto que o pedaço toca fica 0 (parte é o conteúdo velho);
   - o bloco da borda (o retângulo pega só parte dele) fica mistura(assinatura antiga, identidade do pedaço, bloco), se a
     antiga era conhecida, e 0 se não: o conteúdo novo é o antigo com a escrita do pedaço por cima;
   - toda outra escrita apaga: o vram_rw de escrita (o desenho no retângulo da memória de texturas, os formatos fora das
     tabelas do envio) zera o bloco dele e conta uma escrita externa; o envio em curso com uma escrita externa desde o começo
     deixa de completar blocos (o bloco completo podia ter um pixel escrito por fora entre dois pedaços); o Gs_StateBack zera
     todos.
   A assinatura da página é a mistura das 32 dos blocos dela (0 se alguma é 0). A memória sig -> hash (EO_MEMO vagas) guarda o
   Gs_PageHash de cada conteúdo já hasheado: quando a geração mudou e a assinatura da página está na memória, o hash volta
   sem ler os 8 KB. O hash é o mesmo número que o Gs_PageHash daria (a memória só guarda hashes calculados), então o gen do
   texture_get, o cache de texturas e as capturas ficam como sem a chave. A paleta do clut_hash: a assinatura dos blocos que
   ele lê (cbp a cbp + 3 com 256 cores de 32 bits, cbp e cbp + 1 com 16 bits, o bloco cbp com 16 cores) com cbp, o formato e
   o número de cores, na memória das paletas.

   Por que a soma inteira e não uma marca de três palavras: a identidade vale entre quadros (o mesmo conteúdo volta todo
   quadro), e uma origem reescrita pelo jogo com o mesmo ponteiro (um buffer de pacotes, um texto) mudaria só no meio. A
   soma acha qualquer palavra mudada (a primeira faixa) e trocas de lugar (a segunda soma as somas parciais com um
   deslocamento, que quebra a conta linear). Custa umas adições por 16 bytes já no cache, contra as multiplicações de 64
   bits do Gs_PageHash sobre 8 KB que talvez já tenham saído dele.

   A soma junto da cópia (desde 13/11/2026): no console a soma numa passada à parte, logo antes da cópia, custava uns 7,1 ms
   por quadro (os 10,9 MB do envio lidos duas vezes, a soma e a cópia). Agora o transfer_data soma a origem do pedaço em
   partes, enquanto copia: a cada EO_SOMA_LOTE bytes que a cópia leu (as faixas de 4 linhas do envio_faixa32 e as linhas
   dos outros caminhos), o eo_soma_ate soma o que ela acabou de ler, ainda no L1, e depois da cópia o eo_soma_fim soma o
   que ela não leu (o pedaço menor que um lote, o que passa do fim do retângulo, a cauda de menos de 16 bytes) e mistura.
   Cada quadword entra uma vez, na ordem e com as mesmas contas, em palavras de 64 bits: o resultado é o do eo_soma(p,
   bytes), bit a bit, como quer que a cópia reparta o pedaço (o teste no host confere pedaço a pedaço, em partições
   sorteadas e com as assinaturas da passada à parte). A soma não entra no laço de 8 pixels do envio_faixa32 porque ele
   lê a faixa por grupos de 8 colunas (as 4 linhas de cada grupo) e a soma encadeia as somas parciais na ordem da memória:
   somar ali daria outro número, e reordenar a cópia mexeria nas escritas que ela arruma por linha de cache. A identidade
   continua decidida antes da cópia (a recusa pela escrita externa olha o envio antes da cópia, como antes) e misturada
   depois dela. BT3_ENVIO_ORIGEM_SEPARADA=1 volta à passada à parte (para medir as duas na mesma build); com a
   conferência total (BT3_ENVIO_ORIGEM_CONFERE=1) cada soma junto da cópia é refeita pelo eo_soma e comparada.

   O que fica igual: a VRAM (a cópia acontece sempre: a chave só evita o hash), as gerações das páginas, os alvos.

   A cópia adiada (a ideia (b): não copiar o pedaço que outro envio cobre antes de alguém ler) não está aqui: a origem teria
   de valer até o fim da lista (o jogo espera o envio pelo canal da GIF e pode reusar o buffer logo depois), e todo leitor da
   VRAM (o vram_rw, o Gs_BlockPtr, a decodificação, o Gs_TexOrigem, o Gs_PageHash, o StateKeep, a escrita parcial de outro
   envio) teria de materializar antes. A linha do diário estima o ganho dela: os bytes de blocos completos que outro envio
   completou de novo no mesmo quadro sem nenhuma leitura no meio (o hash refeito, o vram_rw, uma escrita parcial).

   Ligado por padrão no 360 desde 13/11/2026 (aprovado no console: Tag Team em quatro vistas de 52,3 para 48,3 ms por
   quadro, 60 capturas idênticas, a conferência total com 0 divergências); BT3_ENVIO_ORIGEM=0 desliga.

   A conferência total (BT3_ENVIO_ORIGEM_CONFERE=1): todo hash que viria da memória é calculado também e comparado; o calculado
   vale, e a diferença é uma divergência contada. A imagem fica a da build sem a chave; a contagem tem de dar 0.

   Só inteiros e memória, sem XDK. Incluído no gs_core.c depois das tabelas dos blocos; o teste no host
   (port/x360/tools/teste_envio_origem.c) inclui o gs_core.c. Reusa o ei_bloco e o ei_dims do envio_igual.h (as contas do
   vram_rw). */
#ifndef ENVIO_ORIGEM_H
#define ENVIO_ORIGEM_H

#include "envio_igual.h"

#define EO_BLOCOS 16384u /* os blocos de 256 bytes dos 4 MB */
#define EO_MEMO 8192u    /* vagas da memória das páginas (uns 1.300 conteúdos de página por quadro no Tag Team) */
#define EO_CLUT 2048u    /* vagas da memória das paletas */
#define EO_SONDA 4u      /* vagas olhadas por procura */

#if defined(__GNUC__)
typedef uint64_t eo_u64 __attribute__((__may_alias__));
#else
typedef uint64_t eo_u64;
#endif

#if defined(PORT_X360)
void __dcbt(int offset, const void *base); /* (o intrínseco do cl, como no envio_faixa32) */
#define EO_PEDE(o, b) __dcbt((int)(o), (b))
#else
#define EO_PEDE(o, b) ((void)(o), (void)(b))
#endif

/* por que um pedaço não completa blocos */
#define EO_REC_FORMATO 1 /* formato fora das tabelas do envio (24 bits, 8H, 4HL, 4HH, profundidade): vai pelo vram_rw */
#define EO_REC_EXTERNA 2 /* uma escrita por outro caminho desde o começo do envio */

typedef struct EoMemo {
    uint64_t sig;  /* 0: vaga livre */
    uint32_t hash; /* o hash calculado daquele conteúdo */
    uint32_t idade;
} EoMemo;

typedef struct EnvioOrigem {
    uint64_t *sig;     /* EO_BLOCOS: a assinatura de cada bloco (0: desconhecida). NULL: a chave desligada */
    uint32_t *quadroBl; /* EO_BLOCOS: (a estimativa da cópia adiada) quadro + 1 em que o bloco ficou completo; 0: nunca */
    uint8_t *lido;      /* EO_BLOCOS: 1 se alguém leu o bloco (ou escreveu parte dele) desde que ficou completo */
    EoMemo *memo;       /* EO_MEMO: páginas */
    EoMemo *clut;       /* EO_CLUT: paletas */
    uint64_t envio;     /* R do envio corrente; 0: o envio não completa blocos */
    uint32_t envioExt;  /* as escritas externas no começo do envio */
    uint32_t externas;  /* escritas por outro caminho (o vram_rw, o StateBack) */
    uint32_t idade;
    int motivo; /* EO_REC_* do envio corrente quando envio é 0 */
    int confere;
    /* (a conferência da paleta: o que a memória daria, entre o Gs_EoClut e o Gs_EoClutFim) */
    int clutTinha;
    uint32_t clutHash;
    /* contadores do trecho (quem lê zera) */
    uint32_t quadros, pedacos, rastreados, recFormato, recExterna, fora;
    uint32_t blCompletos, blParciais, blBorda, blBordaSem;
    uint32_t pgPedidos, pgEvitados, pgSemSig, pgNovos, pgConferidos, pgDivergencias;
    uint32_t clPedidos, clEvitados, clSemSig, clConferidos, clDivergencias;
    uint64_t bytes, bytesRastreados, bytesSuperados;
    uint64_t tSoma, tBlocos, tMemo;
    /* (a soma junto da cópia) separada: 1 com a passada à parte de antes (BT3_ENVIO_ORIGEM_SEPARADA); os bytes somados
       em lotes dentro da cópia, no fim do pedaço (já lidos pela cópia) e os que a cópia não leu; a cópia inteira (com a
       soma dentro, ou sem ela na separada); as somas refeitas e comparadas (a conferência) */
    int separada;
    uint64_t bytesNaCopia, bytesDepois, bytesNaoLidos, tCopia;
    uint32_t somaConferidas, somaDivergentes;
} EnvioOrigem;

static uint64_t eo_mistura(uint64_t h, uint64_t v) {
    h = (h ^ v) * 0x9FB21C651E98DF25ull;
    return h ^ (h >> 29);
}

static uint64_t eo_nz(uint64_t h) {
    return h != 0 ? h : 0x2545F4914F6CDD1Dull; /* (0 é "desconhecida") */
}

/* A soma do pedaço inteiro: duas faixas (os 8 bytes de cima e os de baixo de cada quadword), cada uma com a soma das palavras
   (a acha uma palavra mudada) e a soma das somas parciais com um deslocamento (b acha trocas de lugar sem a estrutura
   linear de um Fletcher puro). Os bytes como palavras do host: o mesmo número no mesmo host. */
static uint64_t eo_soma(const uint8_t *p, uint32_t bytes) {
    uint64_t a0 = 0x243F6A8885A308D3ull, a1 = 0x13198A2E03707344ull, b0 = 0xA4093822299F31D0ull, b1 = 0x082EFA98EC4E6C89ull;
    uint32_t n = bytes >> 4, i;
    uint64_t x, y;
    if (((uintptr_t)p & 7) == 0) {
        const eo_u64 *w = (const eo_u64 *)p;
        for (i = 0; i < n; i++, w += 2) {
            if ((i & 7) == 0) {
                EO_PEDE(512, w); /* quatro linhas de cache adiante */
            }
            a0 += w[0];
            a1 += w[1];
            b0 += a0 ^ (a0 >> 29);
            b1 += a1 ^ (a1 >> 29);
        }
    } else {
        for (i = 0; i < n; i++) {
            memcpy(&x, p + i * 16, 8);
            memcpy(&y, p + i * 16 + 8, 8);
            a0 += x;
            a1 += y;
            b0 += a0 ^ (a0 >> 29);
            b1 += a1 ^ (a1 >> 29);
        }
    }
    if (bytes & 15) { /* (os pedaços IMAGE são quadwords inteiros; por via das dúvidas) */
        uint8_t t[16];
        memset(t, 0, sizeof(t));
        memcpy(t, p + n * 16, bytes & 15);
        memcpy(&x, t, 8);
        memcpy(&y, t + 8, 8);
        a0 += x;
        a1 += y;
        b0 += a0 ^ (a0 >> 29);
        b1 += a1 ^ (a1 >> 29);
    }
    return eo_mistura(eo_mistura(eo_mistura(eo_mistura(bytes, a0), a1), b0), b1);
}

/* (a soma junto da cópia) A mesma soma do eo_soma, em partes: eo_soma_comeca, eo_soma_ate a cada lote que a cópia leu (os
   quadwords inteiros até ali, nunca além do pedaço) e eo_soma_fim (o resto, a cauda e a mistura). O resultado é o do
   eo_soma(p, bytes) para qualquer sequência de chamadas ao eo_soma_ate: cada quadword entra uma vez, na ordem. */
#define EO_SOMA_LOTE 4096u /* bytes lidos pela cópia entre duas somas (a origem deles ainda no L1 de 32 KB) */

typedef struct EoSoma {
    const uint8_t *p;
    uint32_t bytes;
    uint32_t feitos; /* os bytes já somados (múltiplo de 16) */
    uint64_t a0, a1, b0, b1;
} EoSoma;

static void eo_soma_comeca(EoSoma *s, const uint8_t *p, uint32_t bytes) {
    s->p = p;
    s->bytes = bytes;
    s->feitos = 0;
    s->a0 = 0x243F6A8885A308D3ull;
    s->a1 = 0x13198A2E03707344ull;
    s->b0 = 0xA4093822299F31D0ull;
    s->b1 = 0x082EFA98EC4E6C89ull;
}

/* soma os quadwords inteiros do começo do que falta até o byte ate (sem passar do pedaço) */
static void eo_soma_ate(EoSoma *s, uint32_t ate) {
    uint64_t a0 = s->a0, a1 = s->a1, b0 = s->b0, b1 = s->b1, x, y;
    const uint8_t *q = s->p + s->feitos;
    uint32_t n, i;
    if (ate > s->bytes) {
        ate = s->bytes;
    }
    if (ate < s->feitos + 16) {
        return;
    }
    n = (ate - s->feitos) >> 4;
    if (((uintptr_t)q & 7) == 0) {
        const eo_u64 *w = (const eo_u64 *)q;
        for (i = n; i != 0; i--, w += 2) { /* (sem dcbt: a cópia acabou de ler estes bytes) */
            a0 += w[0];
            a1 += w[1];
            b0 += a0 ^ (a0 >> 29);
            b1 += a1 ^ (a1 >> 29);
        }
    } else {
        for (i = 0; i < n; i++, q += 16) {
            memcpy(&x, q, 8);
            memcpy(&y, q + 8, 8);
            a0 += x;
            a1 += y;
            b0 += a0 ^ (a0 >> 29);
            b1 += a1 ^ (a1 >> 29);
        }
    }
    s->feitos += n << 4;
    s->a0 = a0;
    s->a1 = a1;
    s->b0 = b0;
    s->b1 = b1;
}

static uint64_t eo_soma_fim(EoSoma *s) {
    uint64_t x, y;
    eo_soma_ate(s, s->bytes); /* o que a cópia não leu */
    if (s->bytes & 15) {
        uint8_t t[16];
        memset(t, 0, sizeof(t));
        memcpy(t, s->p + s->feitos, s->bytes & 15);
        memcpy(&x, t, 8);
        memcpy(&y, t + 8, 8);
        s->a0 += x;
        s->a1 += y;
        s->b0 += s->a0 ^ (s->a0 >> 29);
        s->b1 += s->a1 ^ (s->a1 >> 29);
    }
    return eo_mistura(eo_mistura(eo_mistura(eo_mistura(s->bytes, s->a0), s->a1), s->b0), s->b1);
}

/* sig, quadroBl, lido, memo, clut: de quem chama (EO_BLOCOS, EO_BLOCOS, EO_BLOCOS, EO_MEMO e EO_CLUT posições) */
static void eo_inicia(EnvioOrigem *e, uint64_t *sig, uint32_t *quadroBl, uint8_t *lido, EoMemo *memo, EoMemo *clut, int confere) {
    memset(e, 0, sizeof(*e));
    memset(sig, 0, EO_BLOCOS * sizeof(uint64_t));
    memset(quadroBl, 0, EO_BLOCOS * sizeof(uint32_t));
    memset(lido, 0, EO_BLOCOS);
    memset(memo, 0, EO_MEMO * sizeof(EoMemo));
    memset(clut, 0, EO_CLUT * sizeof(EoMemo));
    e->sig = sig;
    e->quadroBl = quadroBl;
    e->lido = lido;
    e->memo = memo;
    e->clut = clut;
    e->confere = confere;
}

/* os contadores do trecho (o diário os lê e zera; as assinaturas e as memórias ficam) */
static void eo_zera(EnvioOrigem *e) {
    e->quadros = e->pedacos = e->rastreados = e->recFormato = e->recExterna = e->fora = 0;
    e->blCompletos = e->blParciais = e->blBorda = e->blBordaSem = 0;
    e->pgPedidos = e->pgEvitados = e->pgSemSig = e->pgNovos = e->pgConferidos = e->pgDivergencias = 0;
    e->clPedidos = e->clEvitados = e->clSemSig = e->clConferidos = e->clDivergencias = 0;
    e->bytes = e->bytesRastreados = e->bytesSuperados = 0;
    e->tSoma = e->tBlocos = e->tMemo = 0;
    e->bytesNaCopia = e->bytesDepois = e->bytesNaoLidos = e->tCopia = 0;
    e->somaConferidas = e->somaDivergentes = 0;
}

/* um bloco escrito por outro caminho */
static void eo_externa(EnvioOrigem *e, uint32_t bloco) {
    bloco &= EO_BLOCOS - 1;
    e->sig[bloco] = 0;
    e->lido[bloco] = 1; /* (a cópia adiada teria de materializar antes da escrita parcial) */
    e->externas++;
}

/* um bloco lido (a estimativa da cópia adiada) */
static void eo_lido(EnvioOrigem *e, uint32_t bloco) {
    e->lido[bloco & (EO_BLOCOS - 1)] = 1;
}

/* a VRAM voltou de outro lugar: nenhum bloco tem assinatura */
static void eo_tudo_fora(EnvioOrigem *e) {
    memset(e->sig, 0, EO_BLOCOS * sizeof(uint64_t));
    memset(e->lido, 1, EO_BLOCOS);
    e->externas++;
}

static int eo_formato_tabela(uint32_t psm) {
    return psm == 0x00 || psm == 0x02 || psm == 0x0A || psm == 0x13 || psm == 0x14;
}

/* Um envio novo (o TRXDIR de host para o GS): a semente do destino. Os formatos fora das tabelas vão pelo vram_rw, que zera
   os blocos que escreve: o envio não completa nada. */
static void eo_envio_novo(EnvioOrigem *e, uint32_t dbp, uint32_t dbw, uint32_t psm, uint32_t tx, uint32_t ty, uint32_t tw,
                          uint32_t th) {
    e->envioExt = e->externas;
    if (!eo_formato_tabela(psm)) {
        e->envio = 0;
        e->motivo = EO_REC_FORMATO;
        return;
    }
    e->motivo = 0;
    e->envio = eo_nz(eo_mistura(eo_mistura(0x6A09E667F3BCC908ull, (uint64_t)dbp | (uint64_t)dbw << 14 | (uint64_t)psm << 20),
                                (uint64_t)tx | (uint64_t)ty << 11 | (uint64_t)tw << 22 | (uint64_t)th << 34));
}

/* Antes da cópia: 1 se o pedaço entra na cadeia do envio (a recusa pela escrita externa desde o começo do envio olha o
   estado de antes da cópia); 0 conta a recusa. */
static int eo_pedaco_vale(EnvioOrigem *e) {
    if (e->envio != 0 && e->externas != e->envioExt) {
        e->envio = 0;
        e->motivo = EO_REC_EXTERNA;
    }
    if (e->envio == 0) {
        if (e->motivo == EO_REC_FORMATO) {
            e->recFormato++;
        } else {
            e->recExterna++;
        }
        return 0;
    }
    return 1;
}

/* A identidade do pedaço que vale (eo_pedaco_vale 1): a origem, os bytes, a posição no envio e a soma. Encadeia no R do
   envio e o devolve. */
static uint64_t eo_pedaco_soma(EnvioOrigem *e, const uint8_t *p, uint32_t bytes, uint32_t tpos, uint64_t soma) {
    uint64_t id;
    id = eo_mistura(eo_mistura(eo_mistura(e->envio, (uint64_t)(uintptr_t)p), (uint64_t)bytes << 32 | tpos), soma);
    e->envio = eo_nz(id);
    e->rastreados++;
    e->bytesRastreados += bytes;
    return e->envio;
}

/* A identidade com a soma à parte, antes da cópia (BT3_ENVIO_ORIGEM_SEPARADA e as recusas); 0 se o envio não completa
   blocos. */
static uint64_t eo_pedaco(EnvioOrigem *e, const uint8_t *p, uint32_t bytes, uint32_t tpos) {
    if (!eo_pedaco_vale(e)) {
        return 0;
    }
    return eo_pedaco_soma(e, p, bytes, tpos, eo_soma(p, bytes));
}

/* Depois da cópia de um pedaço de formato das tabelas: os pixels t0 a t1 - 1 do retângulo (tx, ty, tw, th) foram escritos.
   r: o R do envio depois deste pedaço (0: o envio não completa blocos, só apaga). quadro: o da gravação (a estimativa). */
static void eo_blocos(EnvioOrigem *e, uint32_t dbp, uint32_t dbw, uint32_t psm, uint32_t tx, uint32_t ty, uint32_t tw, uint32_t th,
                      uint32_t t0, uint32_t t1, uint64_t r, uint32_t quadro) {
    uint32_t pw, ph, x, y, ya, yb, x1, b, fim;
    if (t1 <= t0 || tw == 0) {
        return;
    }
    ei_dims(psm, &pw, &ph);
    ya = ty + t0 / tw;
    yb = ty + (t1 - 1) / tw;
    x1 = tx + tw - 1;
    for (y = ya & ~(ph - 1); y <= yb; y += ph) {
        for (x = tx & ~(pw - 1); x <= x1; x += pw) {
            b = ei_bloco(dbp, dbw, psm, x, y);
            if (x >= tx && x + pw <= tx + tw && y >= ty && y + ph <= ty + th) { /* todo dentro do retângulo */
                fim = (y + ph - 1 - ty) * tw + (x + pw - 1 - tx) + 1; /* o pixel de baixo à direita, mais 1 */
                if (fim <= t0) {
                    continue; /* completo num pedaço anterior: este não o toca */
                }
                if (fim <= t1 && r != 0) { /* completo agora */
                    if (e->quadroBl[b] == quadro + 1 && !e->lido[b]) {
                        e->bytesSuperados += 256; /* completo de novo no quadro sem leitura: a cópia adiada o pularia */
                    }
                    e->quadroBl[b] = quadro + 1;
                    e->lido[b] = 0;
                    e->sig[b] = eo_nz(eo_mistura(r, b));
                    e->blCompletos++;
                } else {
                    e->sig[b] = 0; /* parte velha, parte nova (ou o envio não completa) */
                    e->blParciais++;
                }
            } else { /* a borda: o conteúdo antigo com a escrita do pedaço por cima */
                e->lido[b] = 1;
                if (e->sig[b] != 0 && r != 0) {
                    e->sig[b] = eo_nz(eo_mistura(eo_mistura(e->sig[b], r), b));
                    e->blBorda++;
                } else {
                    e->sig[b] = 0;
                    e->blBordaSem++;
                }
            }
        }
    }
}

/* a assinatura do conteúdo de uma página de 8 KB (os blocos 32 * página a 32 * página + 31); 0: algum desconhecido */
static uint64_t eo_pagina(const EnvioOrigem *e, uint32_t page) {
    const uint64_t *s = &e->sig[(page & 511) * 32];
    uint64_t h = 0xBB67AE8584CAA73Bull ^ (page & 511);
    uint32_t i;
    for (i = 0; i < 32; i++) {
        if (s[i] == 0) {
            return 0;
        }
        h = eo_mistura(h, s[i]);
    }
    return eo_nz(h);
}

/* a assinatura do que o clut_hash lê da paleta: count cores (256: 16 x 16 pixels; 16: 8 x 2) em cbp, largura 1, formato cpsm */
static uint64_t eo_paleta(const EnvioOrigem *e, uint32_t cbp, uint32_t cpsm, uint32_t count) {
    uint32_t w = count == 16 ? 8 : 16, h = count == 16 ? 2 : 16, pw, ph, x, y;
    uint64_t s = eo_mistura(0x3C6EF372FE94F82Bull, (uint64_t)cbp | (uint64_t)cpsm << 14 | (uint64_t)count << 20);
    ei_dims(cpsm, &pw, &ph);
    for (y = 0; y < h; y += ph) {
        for (x = 0; x < w; x += pw) {
            uint64_t v = e->sig[ei_bloco(cbp, 1, cpsm, x, y)];
            if (v == 0) {
                return 0;
            }
            s = eo_mistura(s, v);
        }
    }
    return eo_nz(s);
}

static uint32_t eo_vaga_de(uint64_t sig, uint32_t n) {
    return (uint32_t)(sig >> 24) & (n - 1);
}

/* 1: a memória tem o hash daquele conteúdo */
static int eo_acha(const EoMemo *m, uint32_t n, uint64_t sig, uint32_t *h) {
    uint32_t i = eo_vaga_de(sig, n), s;
    for (s = 0; s < EO_SONDA; s++, i = (i + 1) & (n - 1)) {
        if (m[i].sig == sig) {
            *h = m[i].hash;
            return 1;
        }
    }
    return 0;
}

/* guarda (ou corrige) o hash de um conteúdo: a vaga da mesma assinatura, uma livre ou a mais antiga das olhadas */
static void eo_poe(EnvioOrigem *e, EoMemo *m, uint32_t n, uint64_t sig, uint32_t h) {
    uint32_t i = eo_vaga_de(sig, n), s;
    EoMemo *v = NULL;
    for (s = 0; s < EO_SONDA; s++, i = (i + 1) & (n - 1)) {
        EoMemo *c = &m[i];
        if (c->sig == sig || c->sig == 0) {
            v = c;
            break;
        }
        if (v == NULL || c->idade < v->idade) {
            v = c;
        }
    }
    v->sig = sig;
    v->hash = h;
    v->idade = ++e->idade;
}

#endif
