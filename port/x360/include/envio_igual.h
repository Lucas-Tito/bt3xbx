/* (BT3_ENVIO_IGUAL) O pedaço de imagem que escreveria na memória do GS exatamente o que já está lá (gs_core.c, transfer_data).

   O jogo reenvia as texturas e as paletas a cada quadro, e na tela dividida (o Tag Team em quatro vistas) a cada vista: no
   console (13/11, tag_q4) eram uns 1.300 pedaços de imagem por quadro, uns 10 MB, e a gravação gastava uns 10,5 ms na cópia
   para a VRAM emulada (envio_faixa32, transfer_data) e 6,2 no Gs_PageHash das páginas que a cópia marcou como mudadas, pedido
   pelo texture_get. Quando o destino ainda guarda o que o mesmo pedaço escreveu antes, a cópia não muda nenhum byte e o hash
   refeito dá o mesmo valor: o pedaço pode ser pulado inteiro, sem a cópia e sem subir a geração das páginas (gGsPageGen).

   A identidade de um pedaço, sem ler a VRAM nem a origem inteira:
   - a chave: a origem dos dados na memória do jogo (o ponteiro do IMAGE), os bytes, o destino (dbp, dbw, formato), o retângulo
     (TRXPOS, TRXREG) e a posição do pedaço no envio (gs.tpos), no mesmo quadro da gravação. Dentro de um quadro o jogo não
     reescreve o que a cadeia de DMA lê (no PS2 a DMA lê enquanto o jogo já monta o quadro seguinte; o mesmo argumento do
     reaproveitamento dos vértices, vistas_unico.h), então a mesma origem traz os mesmos bytes;
   - a conferência leve: a primeira, a do meio e a última palavra do pedaço (pega uma escrita do jogo fora dessa regra);
   - o destino intacto: cada bloco de 256 bytes da VRAM guarda o selo do último envio que o escreveu (0: escrito por outro
     caminho, o vram_rw de escrita, a volta do estado, Gs_StateBack). O selo é do envio (de um TRXDIR ao seguinte), não do
     pedaço: os pedaços de um envio escrevem pixels distintos e dividem os blocos das linhas onde um acaba e o outro começa,
     e com um selo por pedaço o segundo apagaria o do primeiro e nenhum dos dois seria pulado na vez seguinte. Uma escrita
     por outro caminho entre dois pedaços do mesmo envio troca o selo dos pedaços seguintes (ei_externa), para o bloco
     dividido não voltar a dizer "o envio" por cima dela. O pedaço só é pulado se todos os blocos que ele escreveria ainda
     têm o selo da vez anterior dele: desde então só ele (ou os outros pedaços daquele envio, em outros pixels) escreveu
     neles, e eles têm os bytes que este pedaço escreveria. Os blocos de um pedaço são os das linhas inteiras que ele toca (a
     mais): uma escrita de outro envio num desses blocos recusa o pulo, nunca o contrário.
   O que fica com quem chama (gs_core.c): o formato (só os cinco do envio por tabelas: 32, 16, 16S, 8 e 4 bits), a imagem
   direto no quadro de exibição (fica de fora), a página nunca enviada (gGsPageGen 0: a do quadro, que o desenho no retângulo
   distingue assim) e o alvo do backend válido numa página do envio (a geração dele é a da página: sem a subida ele continuaria
   valendo como textura; um alvo já invalidado continua inválido com ou sem a subida).

   Por que pular a subida da geração é seguro: tudo o que guarda algo pela geração (o hash de página, a paleta, a memória do
   texture_get pela época) guarda algo calculado do conteúdo, e o conteúdo é o mesmo byte a byte; os alvos comparam a geração
   deles com a da página só por igualdade, e o alvo válido recusa o pulo.

   A conferência total (BT3_ENVIO_CONFERE=1): o pedaço que seria pulado é escrito como sempre, com o hash das páginas que o
   envio toca antes e depois; se a escrita mudou alguma coisa é uma divergência (a identidade, a marca e os selos diriam igual),
   contada, e a geração sobe como sem a chave. A imagem fica a mesma da build sem a chave; a contagem tem de dar 0.

   Só inteiros e memória, sem XDK. Incluído no gs_core.c depois das tabelas dos blocos (kBlock32, kBlock16, kBlock16S); o teste
   no host (port/x360/tools/teste_envio_igual.c) inclui o gs_core.c. */
#ifndef ENVIO_IGUAL_H
#define ENVIO_IGUAL_H

#define EI_TAM 4096u     /* vagas da tabela (uns 1.300 pedaços por quadro no Tag Team de quatro vistas) */
#define EI_SONDA 8u      /* vagas olhadas por procura */
#define EI_BLOCOS 16384u /* os blocos de 256 bytes dos 4 MB */

/* o que a decisão diz */
#define EI_NOVO 0      /* sem vez anterior na tabela: escrever e gravar */
#define EI_PULA 1      /* o destino já tem estes bytes */
#define EI_MARCA 2     /* a mesma chave, a marca leve diferente: escrever e gravar */
#define EI_REESCRITO 3 /* a mesma chave e a mesma marca, o destino reescrito desde então: escrever e gravar */
#define EI_ANTERIOR 4  /* a mesma chave, a mesma marca e o destino intacto, mas a vez anterior é de outro quadro */

typedef struct EiEntrada {
    const void *src;                     /* a origem do pedaço na memória do jogo */
    uint32_t bytes, dst, pos, reg, tpos; /* o resto da chave */
    uint32_t selo, quadro;               /* o selo dos blocos que ele escreveu (0: vaga livre); o quadro da gravação */
    uint32_t marca[3];                   /* a conferência leve */
} EiEntrada;

typedef struct EnvioIgual {
    EiEntrada *tab;   /* EI_TAM vagas */
    uint32_t *blocos; /* EI_BLOCOS: o selo do último pedaço gravado que escreveu o bloco (0: outro caminho) */
    uint32_t selo, quadroVisto;
    uint32_t seloEnvio, externas, externasEnvio; /* o selo do envio corrente (0: nenhum ainda); as escritas por outro caminho */
    int confere;
    /* contadores do trecho (quem lê zera) */
    uint32_t quadros, pedacos, pulados, novos, marcaDif, reescritos, anteriores, recusaAlvo, recusaPagina, fora;
    uint32_t conferidos, divergencias;
    uint64_t bytes, bytesPulados, bytesReescritos, bytesAnteriores, tiques;
} EnvioIgual;

/* O bloco de 256 bytes onde o vram_rw põe o pixel (x, y): as contas dele, sem a coluna (a coluna nunca sai do bloco). */
static uint32_t ei_bloco(uint32_t bp, uint32_t bw, uint32_t psm, uint32_t x, uint32_t y) {
    uint32_t zx = 0, b;
    if (bw == 0) {
        bw = 1;
    }
    if ((psm & 0x30) == 0x30) {
        zx = 0x18;
        psm &= 0x0F;
    }
    switch (psm) {
    case 0x02: case 0x0A:
        b = bp + ((y >> 1) & ~0x1Fu) * bw + ((x >> 1) & ~0x1Fu) + ((psm == 0x0A ? kBlock16S : kBlock16)[(y >> 3) & 7][(x >> 4) & 3] ^ zx);
        break;
    case 0x13: b = bp + ((y >> 1) & ~0x1Fu) * (bw >> 1) + ((x >> 2) & ~0x1Fu) + kBlock32[(y >> 4) & 3][(x >> 4) & 7]; break;
    case 0x14: b = bp + ((y >> 2) & ~0x1Fu) * (bw >> 1) + ((x >> 2) & ~0x1Fu) + kBlock16[(y >> 4) & 7][(x >> 5) & 3]; break;
    default: b = bp + (y & ~0x1Fu) * bw + ((x >> 1) & ~0x1Fu) + (kBlock32[(y >> 3) & 3][(x >> 3) & 7] ^ zx); break;
    }
    return b & (EI_BLOCOS - 1);
}

/* o tamanho do bloco em pixels: dentro de um retângulo destes, alinhado, todo pixel cai no mesmo bloco */
static void ei_dims(uint32_t psm, uint32_t *pw, uint32_t *ph) {
    switch ((psm & 0x30) == 0x30 ? psm & 0x0F : psm) {
    case 0x02: case 0x0A: *pw = 16; *ph = 8; break;
    case 0x13: *pw = 16; *ph = 16; break;
    case 0x14: *pw = 32; *ph = 16; break;
    default: *pw = 8; *ph = 8; break;
    }
}

/* Os blocos das linhas ya a yb, colunas x0 a x0 + w - 1. selo: marca 0 (o grava) ou confere 1 (todos com o selo?). */
static int ei_blocos(uint32_t *blocos, uint32_t bp, uint32_t bw, uint32_t psm, uint32_t x0, uint32_t w, uint32_t ya, uint32_t yb,
                     uint32_t selo, int confere) {
    uint32_t pw, ph, x, y, x1 = x0 + w - 1;
    ei_dims(psm, &pw, &ph);
    for (y = ya & ~(ph - 1); y <= yb; y += ph) {
        for (x = x0 & ~(pw - 1); x <= x1; x += pw) {
            uint32_t b = ei_bloco(bp, bw, psm, x, y);
            if (confere) {
                if (blocos[b] != selo) {
                    return 0;
                }
            } else {
                blocos[b] = selo;
            }
        }
    }
    return 1;
}

static void ei_marca(const void *src, uint32_t bytes, uint32_t m[3]) {
    const uint8_t *s = (const uint8_t *)src;
    uint32_t n = bytes / 4;
    memcpy(&m[0], s, 4);
    memcpy(&m[1], s + (n / 2) * 4, 4);
    memcpy(&m[2], s + (n - 1) * 4, 4);
}

static uint32_t ei_vaga_de(const void *src, uint32_t dst, uint32_t tpos) {
    uint32_t h = (uint32_t)((uintptr_t)src >> 4) * 2654435761u ^ tpos * 0x85EBCA77u ^ dst * 0xC2B2AE3Du;
    return (h ^ (h >> 15)) & (EI_TAM - 1);
}

static int ei_mesma_chave(const EiEntrada *e, const void *src, uint32_t bytes, uint32_t dst, uint32_t pos, uint32_t reg, uint32_t tpos) {
    return e->selo != 0 && e->src == src && e->bytes == bytes && e->dst == dst && e->pos == pos && e->reg == reg && e->tpos == tpos;
}

/* tab e blocos: de quem chama (EI_TAM e EI_BLOCOS posições) */
static void ei_inicia(EnvioIgual *e, EiEntrada *tab, uint32_t *blocos, int confere) {
    memset(e, 0, sizeof(*e));
    memset(tab, 0, EI_TAM * sizeof(EiEntrada));
    memset(blocos, 0, EI_BLOCOS * sizeof(uint32_t));
    e->tab = tab;
    e->blocos = blocos;
    e->confere = confere;
}

/* os contadores do trecho (o diário os lê e zera; a tabela e os selos ficam) */
static void ei_zera(EnvioIgual *e) {
    e->quadros = e->pedacos = e->pulados = e->novos = e->marcaDif = e->reescritos = e->anteriores = 0;
    e->recusaAlvo = e->recusaPagina = e->fora = e->conferidos = e->divergencias = 0;
    e->bytes = e->bytesPulados = e->bytesReescritos = e->bytesAnteriores = e->tiques = 0;
}

/* um bloco escrito por outro caminho */
static void ei_externa(EnvioIgual *e, uint32_t bloco) {
    e->blocos[bloco] = 0;
    e->externas++;
}

/* nenhum bloco tem mais o conteúdo de um pedaço gravado (a VRAM voltou de outro lugar) */
static void ei_tudo_fora(EnvioIgual *e) {
    memset(e->blocos, 0, EI_BLOCOS * sizeof(uint32_t));
    e->externas++;
}

/* um envio novo (o TRXDIR): os pedaços dele vão ter um selo novo */
static void ei_envio_novo(EnvioIgual *e) {
    e->seloEnvio = 0;
}

/* A decisão de um pedaço. dst: dbp | dbw << 14 | formato << 20; pos: tx | ty << 11; reg: tw | th << 12; tpos: a posição do
   pedaço no envio; ya e yb: as linhas que ele escreve. Não mexe em nada; os contadores são de quem chama (ei_conta). */
static int ei_decide(const EnvioIgual *e, const void *src, uint32_t bytes, uint32_t dst, uint32_t pos, uint32_t reg, uint32_t tpos,
                     uint32_t quadro, uint32_t ya, uint32_t yb) {
    const EiEntrada *a = NULL;
    uint32_t i = ei_vaga_de(src, dst, tpos), s, m[3];
    for (s = 0; s < EI_SONDA; s++, i = (i + 1) & (EI_TAM - 1)) {
        if (ei_mesma_chave(&e->tab[i], src, bytes, dst, pos, reg, tpos)) {
            a = &e->tab[i];
            break;
        }
    }
    if (a == NULL) {
        return EI_NOVO;
    }
    ei_marca(src, bytes, m);
    if (m[0] != a->marca[0] || m[1] != a->marca[1] || m[2] != a->marca[2]) {
        return EI_MARCA;
    }
    if (!ei_blocos(e->blocos, dst & 0x3FFF, (dst >> 14) & 0x3F, (dst >> 20) & 0x3F, pos & 0x7FF, reg & 0xFFF, ya, yb, a->selo, 1)) {
        return EI_REESCRITO;
    }
    return a->quadro == quadro ? EI_PULA : EI_ANTERIOR;
}

/* O pedaço foi escrito: o selo do envio nos blocos dele e a vaga (a da mesma chave, uma livre ou a mais antiga das olhadas). */
static void ei_grava(EnvioIgual *e, const void *src, uint32_t bytes, uint32_t dst, uint32_t pos, uint32_t reg, uint32_t tpos,
                     uint32_t quadro, uint32_t ya, uint32_t yb) {
    EiEntrada *v = NULL;
    uint32_t i = ei_vaga_de(src, dst, tpos), s;
    if (e->seloEnvio == 0 || e->externasEnvio != e->externas) { /* o primeiro pedaço escrito do envio, ou outro caminho
                                                                      escreveu desde o pedaço anterior */
        if (++e->selo == 0) { /* (a volta do selo: tudo recomeça vazio) */
            memset(e->tab, 0, EI_TAM * sizeof(EiEntrada));
            ei_tudo_fora(e);
            e->selo = 1;
        }
        e->seloEnvio = e->selo;
        e->externasEnvio = e->externas;
    }
    for (s = 0; s < EI_SONDA; s++, i = (i + 1) & (EI_TAM - 1)) {
        EiEntrada *c = &e->tab[i];
        if (ei_mesma_chave(c, src, bytes, dst, pos, reg, tpos) || c->selo == 0) {
            v = c;
            break;
        }
        if (v == NULL || c->selo < v->selo) {
            v = c;
        }
    }
    v->src = src;
    v->bytes = bytes;
    v->dst = dst;
    v->pos = pos;
    v->reg = reg;
    v->tpos = tpos;
    v->selo = e->seloEnvio;
    v->quadro = quadro;
    ei_marca(src, bytes, v->marca);
    ei_blocos(e->blocos, dst & 0x3FFF, (dst >> 14) & 0x3F, (dst >> 20) & 0x3F, pos & 0x7FF, reg & 0xFFF, ya, yb, e->seloEnvio, 0);
}

#endif
