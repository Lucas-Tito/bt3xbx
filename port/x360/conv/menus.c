/*
 * Arquivos de menu do caminho do boot até a tela de título: o pacote externo de 00449 e 00473 (tabela de contêineres
 * BPE), 00477 (um contêiner BPE inteiro) e, em tempo de jogo, os pacotes de tela que o jogo descomprime deles (cartão,
 * logos, recursos do cartão, título), com as peças de dentro: arquivo de diálogo, filme Flash ("FOD") e tabela de
 * textos. Especificação: docs/x360/formatos/menus.md (as seções citadas abaixo).
 */
#include <string.h>
#include "conv.h"
#include "conv_pecas.h"
#include "conv_menus.h"

/* entrada n de uma tabela já lida; b == a quando vazia */
#define ENT(n) (base + ent[n]), (base + ent[(n) + 1])

void Conv_Vazia(ConvCtx *c, const conv_u32 *ent, conv_u32 n) {
    if (!c->erro && ent[n] != ent[n + 1]) {
        Conv_Erro(c, "seção %lu: esperada vazia (sem leitor)", (unsigned long)n);
    }
}

/* tabela de seções com exatamente `n` entradas (§2.1, a de personagem.md 2) */
int Conv_Secoes(ConvCtx *c, conv_ofs base, conv_ofs tam, conv_u32 *ent, conv_u32 n, const char *oque) {
    conv_u32 lidas = Conv_TabelaMpack(c, base, tam, ent, n);
    if (!c->erro && lidas != n) {
        Conv_Erro(c, "%s com %lu seções (esperado %lu)", oque, (unsigned long)lidas, (unsigned long)n);
    }
    Conv_Onde(c, oque, 0); /* o nome do pacote vai junto com o erro (oque não tem formato) */
    return !c->erro;
}

/* DuelMenu_Init e TourMenu_Init usam somente 1..27 por MPACK_AT. Uma tabela pode declarar mais seções do que as 27
   (29 a 31 cabem na tabela de 32 palavras) e mesmo assim manter o fim em 28 e as palavras seguintes zero, sem novos
   recursos: a declaração maior não muda o que o jogo lê. É uma forma, não uma contagem: vale para qualquer
   declaração de 29 a 31 com essa estrutura (a de 30 foi a primeira vista). Conferir essa variante inteira,
   preservando inclusive a contagem original. */
int Conv_SecoesMenu27(ConvCtx *c, conv_ofs base, conv_ofs tam, conv_u32 *ent, const char *oque) {
    conv_u32 i, declaradas = Conv_Ler32(c, base);
    if (declaradas < 29 || declaradas > 31 || c->erro)
        return Conv_Secoes(c, base, tam, ent, 27, oque);
    for (i = 1; i <= 28 && !c->erro; i++) {
        ent[i] = Conv_Ler32(c, base + i * 4);
        if (ent[i] > tam || (i > 1 && ent[i] < ent[i - 1]))
            Conv_Erro(c, "menu de 27 seções: deslocamento %lu inválido", (unsigned long)i);
    }
    if (!c->erro && (ent[1] != 0x80 || ent[28] != tam))
        Conv_Erro(c, "menu de 27 seções: limites da variante com contagem %lu inválidos", (unsigned long)declaradas);
    for (i = 29; i <= 31 && !c->erro; i++)
        if (Conv_Ler32(c, base + i * 4) != 0)
            Conv_Erro(c, "menu de 27 seções: índice extra %lu não vazio", (unsigned long)i);
    if (!c->erro) Conv_U32s(c, base, 32);
    Conv_Onde(c, oque, 0);
    return !c->erro;
}

/* ------------------------------------------------------------------ no arquivo (§2, §3) */

/* §2.2: um contêiner BPE em [a, b): rawSize e packSize (s32), o fluxo e a cauda em bytes (a cauda tem bytes não nulos
   que o decodificador não lê, como em som-e-sprites.md 2.2) */
static void contem_bpe(ConvCtx *c, conv_ofs a, conv_ofs b) {
    conv_u32 bruto, pack;
    bruto = Conv_U32(c, a);
    pack = Conv_U32(c, a + 4);
    if (!c->erro && (bruto == 0 || 8 + (conv_ofs)pack > b - a)) {
        Conv_Erro(c, "BPE em 0x%lX: 0x%lX bytes em 0x%lX de fluxo, contêiner de 0x%lX", (unsigned long)a,
                  (unsigned long)bruto, (unsigned long)pack, (unsigned long)(b - a));
        return;
    }
    Conv_Bytes(c, a + 8, b - a - 8);
}

/* §2: arquivo de menu (00449, 00473): tabela de seções, cada uma um contêiner BPE (MPACK_AT) */
static conv_u32 pacote_ler32(const conv_u8 *p, int big) {
    if (big) return (conv_u32)p[0] << 24 | (conv_u32)p[1] << 16 | (conv_u32)p[2] << 8 | p[3];
    return (conv_u32)p[3] << 24 | (conv_u32)p[2] << 16 | (conv_u32)p[1] << 8 | p[0];
}

/* Arquivo de menu com a tabela de 32 palavras (início das seções em 128) que declara várias seções mas só traz a
   primeira: o fim dela em ent[2] e todas as palavras seguintes zero. Uma tabela de N seções de verdade não tem zero
   depois do fim da segunda (os inícios não decrescem), então a forma só atinge um arquivo que a receita normal
   recusaria. É a forma, não o arquivo nem a contagem: vale para qualquer declaração de 3 a 31 (a 28 foi a primeira
   vista, num arquivo de ISO modificada). Devolve 1 nessa forma; senão, a contagem declarada. */
conv_u32 Conv_MenuPacoteN(const char *nome, const conv_u8 *buf, conv_ofs tam, int big) {
    conv_u32 i, n;
    (void)nome;
    if (tam < 4) return 0;
    n = pacote_ler32(buf, big);
    if (n < 3 || n > 31 || tam < 128 ||
        pacote_ler32(buf + 4, big) != 128 || pacote_ler32(buf + 8, big) <= 128 ||
        pacote_ler32(buf + 8, big) > tam) return n;
    for (i = 3; i < 32; i++)
        if (pacote_ler32(buf + i * 4, big)) return n;
    return 1;
}

void Conv_MenuPacote(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    conv_u32 ent[0x40 + 2], n, i;
    n = Conv_MenuPacoteN(c->nome, c->buf + base, tam, 0);
    if (n == 1 && Conv_Ler32(c, base) > 1) {
        ent[1] = 128; ent[2] = Conv_Ler32(c, base + 8);
        Conv_U32s(c, base, 32);
        Conv_Zeros(c, base + ent[2], base + tam, "cauda depois da tabela");
    } else n = Conv_TabelaMpack(c, base, tam, ent, 0x40);
    for (i = 1; i <= n && !c->erro; i++) {
        if (ent[i] != ent[i + 1]) {
            contem_bpe(c, ENT(i));
            Conv_Onde(c, "seção %lu", (unsigned long)i);
        }
    }
}

/* §3: 00477, o arquivo inteiro num contêiner BPE */
void Conv_MenuBpe(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    if (tam < 8) {
        Conv_Erro(c, "BPE de 0x%lX bytes", (unsigned long)tam);
        return;
    }
    contem_bpe(c, base, base + tam);
}

/* ------------------------------------------------------------------ filme Flash (§7) */

/* um byte em o, dentro de [.., fim); -1 (com erro) se passa */
static int byte(ConvCtx *c, conv_ofs o, conv_ofs fim) {
    if (c->erro) {
        return -1;
    }
    if (o >= fim) {
        Conv_Erro(c, "Flash: leitura em 0x%lX passa do bloco (0x%lX)", (unsigned long)o, (unsigned long)fim);
        return -1;
    }
    Conv_Bytes(c, o, 1);
    return c->erro ? -1 : c->buf[o];
}

/* u16 sem alinhamento em o, dentro de [.., fim) (o jogo lê por memcpy) */
static conv_u32 u16(ConvCtx *c, conv_ofs o, conv_ofs fim) {
    if (!c->erro && o + 2 > fim) {
        Conv_Erro(c, "Flash: u16 em 0x%lX passa do bloco (0x%lX)", (unsigned long)o, (unsigned long)fim);
    }
    return c->erro ? 0 : Conv_U16(c, o);
}

/* §7.8: `n` bits a partir do bit `pos` de o, o mais alto primeiro (Flash_ReadBits); só para medir o campo */
static conv_u32 bits(ConvCtx *c, conv_ofs o, conv_u32 pos, conv_u32 n, conv_ofs fim) {
    conv_u32 v = 0, i;
    if (c->erro || o + ((pos + n + 7) >> 3) > fim) {
        Conv_Erro(c, "Flash: campo de bits em 0x%lX passa do bloco", (unsigned long)o);
        return 0;
    }
    for (i = 0; i < n; i++) {
        conv_u32 p = pos + i;
        v = v << 1 | ((c->buf[o + (p >> 3)] >> (7 - (p & 7))) & 1);
    }
    return v;
}

/* §7.8: matriz (Flash_ReadMtx): byte de flags e campos de bits, tudo byte; devolve o fim */
static conv_ofs matriz(ConvCtx *c, conv_ofs o, conv_ofs fim) {
    static const conv_u8 par[3][3] = {{0x11, 1, 0x10}, {0x0A, 2, 8}, {0x24, 4, 0x20}};
    int flags = byte(c, o, fim), k;
    conv_u32 pos = 0, n;
    for (k = 0; k < 3 && flags >= 0 && !c->erro; k++) {
        if (flags & par[k][0]) {
            n = bits(c, o + 1, pos, 5, fim);
            pos += 5;
            pos += (flags & par[k][1]) ? n : 0;
            pos += (flags & par[k][2]) ? n : 0;
        }
    }
    if (c->erro || o + 1 + ((pos + 7) >> 3) > fim) {
        Conv_Erro(c, "Flash: matriz em 0x%lX passa do bloco", (unsigned long)o);
        return o;
    }
    Conv_Bytes(c, o + 1, (pos + 7) >> 3);
    return o + 1 + ((pos + 7) >> 3);
}

/* §7.8: transformação de cor (Flash_ReadCxform): byte de flags, largura em 4 bits e os campos, tudo byte */
static conv_ofs cor(ConvCtx *c, conv_ofs o, conv_ofs fim) {
    int flags = byte(c, o, fim), i;
    conv_u32 pos = 0, n;
    if (flags > 0) {
        n = bits(c, o + 1, 0, 4, fim);
        pos = 4;
        for (i = 0; i < 8; i++) {
            pos += ((flags >> i) & 1) ? n : 0;
        }
    }
    if (c->erro || o + 1 + ((pos + 7) >> 3) > fim) {
        Conv_Erro(c, "Flash: cor em 0x%lX passa do bloco", (unsigned long)o);
        return o;
    }
    Conv_Bytes(c, o + 1, (pos + 7) >> 3);
    return o + 1 + ((pos + 7) >> 3);
}

/* cadeia terminada em zero (Flash_ReadString), bytes; devolve o fim */
static conv_ofs cadeia(ConvCtx *c, conv_ofs o, conv_ofs fim) {
    conv_ofs z;
    for (z = o; z < fim && !c->erro; z++) {
        if (c->buf[z] == 0) {
            Conv_Bytes(c, o, z + 1 - o);
            return z + 1;
        }
    }
    Conv_Erro(c, "Flash: cadeia em 0x%lX sem fim no bloco", (unsigned long)o);
    return o;
}

/* §7.7: lista de ações (FlashTl_TagActions / FlashTl_SkipActions), até a ação 0 */
static conv_ofs acoes(ConvCtx *c, conv_ofs o, conv_ofs fim) {
    int a;
    do {
        a = byte(c, o, fim);
        o++;
        switch (a) {
        case 0x81: /* GotoFrame: u16 quadro */
            u16(c, o, fim);
            o += 2;
            break;
        case 0x83: /* GetURL: duas cadeias */
            o = cadeia(c, o, fim);
            o = cadeia(c, o, fim);
            break;
        case 0x8A: /* WaitForFrame: 3 bytes que o jogo pula sem ler */
            if (!c->erro && o + 3 > fim) {
                Conv_Erro(c, "Flash: WaitForFrame em 0x%lX passa do bloco", (unsigned long)o);
            } else {
                Conv_Bytes(c, o, 3);
            }
            o += 3;
            break;
        case 0x8B: /* SetTarget */
        case 0x8C: /* GotoLabel */
            o = cadeia(c, o, fim);
            break;
        case 0: case 4: case 5: case 6: case 7: case -1:
            break;
        case 0x1C: case 0x96: case 0x9F:
            /* códigos que o jogo não trata: o switch de FlashTl_TagActions e FlashTl_SkipActions (gfxm_c.c) não tem
               default, então o código consome só o próprio byte e a leitura segue no byte seguinte. Vistos só no
               filme do evento do tabuleiro do Sim Dragon (00474, seção 18: duas vezes 0x96, 0x1C, 0x9F); o quadro
               fecha no tamanho do bloco lido assim. Um código fora desta lista continua erro (menus.md 7.6) */
            break;
        default:
            Conv_Erro(c, "Flash: ação 0x%X em 0x%lX sem leitor", (unsigned)a, (unsigned long)(o - 1));
            break;
        }
    } while (a > 0 && !c->erro);
    return o;
}

/* §7.6: as tags de um quadro (FlashTl_RunFrame), de o até a ShowFrame (1), que tem de fechar o bloco em fim */
static void tags_quadro(ConvCtx *c, conv_ofs o, conv_ofs fim) {
    conv_u32 cod;
    int flags, tipo;
    do {
        cod = u16(c, o, fim);
        o += 2;
        switch (cod) {
        case 4: /* PlaceObject: u16 profundidade, u8 tipo, u16 id, matriz e (sprite) cor */
            u16(c, o, fim);
            tipo = byte(c, o + 2, fim);
            u16(c, o + 3, fim);
            o += 5;
            if (tipo == 4) {
                o = matriz(c, o, fim);
            } else if (tipo == 6) {
                o = matriz(c, o, fim);
                o = cor(c, o, fim);
            }
            break;
        case 26: /* PlaceObject2 */
            flags = byte(c, o, fim);
            u16(c, o + 1, fim);
            o += 3;
            if (flags < 0) {
                break;
            }
            if (flags & 2) {
                byte(c, o, fim);
                u16(c, o + 1, fim);
                o += 3;
            }
            if (flags & 4) {
                o = matriz(c, o, fim);
            }
            if (flags & 8) {
                o = cor(c, o, fim);
            }
            if ((flags & 2) && (flags & 0x20)) { /* o nome só se lê num objeto novo */
                o = cadeia(c, o, fim);
            }
            break;
        case 5: /* RemoveObject: u16 profundidade, u8 tipo, u16 id */
            u16(c, o, fim);
            byte(c, o + 2, fim);
            u16(c, o + 3, fim);
            o += 5;
            break;
        case 28: /* RemoveObject2: u16 profundidade */
            u16(c, o, fim);
            o += 2;
            break;
        case 12: /* DoAction */
            o = acoes(c, o, fim);
            break;
        case 1: /* ShowFrame */
            break;
        default:
            if (!c->erro) {
                Conv_Erro(c, "Flash: tag de quadro %lu em 0x%lX sem leitor", (unsigned long)cod, (unsigned long)(o - 2));
            }
            break;
        }
    } while (cod != 1 && !c->erro);
    if (!c->erro && o != fim) {
        Conv_Erro(c, "Flash: quadro termina em 0x%lX, bloco em 0x%lX", (unsigned long)o, (unsigned long)fim);
    }
}

/* §7.5: blocos nomeados de quadros (nome, u16 tamanho, tags) em [a, b), até o bloco de tamanho 0; o resto é zero */
static void quadros(ConvCtx *c, conv_ofs a, conv_ofs b) {
    conv_ofs o = a, fim;
    conv_u32 tam;
    for (;;) {
        o = cadeia(c, o, b);
        tam = u16(c, o, b);
        o += 2;
        if (c->erro || tam == 0) {
            break;
        }
        fim = o + tam;
        if (fim > b) {
            Conv_Erro(c, "Flash: quadro em 0x%lX de 0x%lX bytes passa do registro", (unsigned long)o, (unsigned long)tam);
            break;
        }
        tags_quadro(c, o, fim);
        o = fim;
    }
    Conv_Zeros(c, a, b, "fim da linha do tempo");
}

/* §7.3: cabeçalho de 8 bytes de uma tag ou de um registro (FlashTag): u8 código, u8, u16 contagem, u32 tamanho */
static conv_u32 cabecalho(ConvCtx *c, conv_ofs o, conv_ofs fim, conv_u32 *cont) {
    if (!c->erro && o + 8 > fim) {
        Conv_Erro(c, "Flash: cabeçalho em 0x%lX passa do fim", (unsigned long)o);
        return 0;
    }
    Conv_Bytes(c, o, 2);
    *cont = Conv_U16(c, o + 2);
    return Conv_U32(c, o + 4);
}

/* §7: filme Flash ("FOD" 0x11 "LIT") em [a, b) */
static void flash_versao(ConvCtx *c, conv_ofs a, conv_ofs b, int bt4) {
    static const conv_u8 magia[8] = {'F', 'O', 'D', 0x11, 'L', 'I', 'T', 0};
    conv_ofs o, r, fimtag;
    conv_u32 cod, cont, tam, i, rcont, rtam, vistas = 0, ultima = 0;
    if (!Conv_Cabe(c, a, 8, "Flash") || b - a < 16) {
        Conv_Erro(c, "Flash em 0x%lX: seção curta", (unsigned long)a);
        return;
    }
    for (i = 0; i < 8; i++) {
        if (c->buf[a + i] != magia[i]) {
            Conv_Erro(c, "Flash em 0x%lX: sem o cabeçalho FOD", (unsigned long)a);
            return;
        }
    }
    Conv_Bytes(c, a, 8);
    for (o = a + 8; !c->erro; o = fimtag) {
        if (o + 8 > b) {
            /* Flash_FindTag só procura 2,3,4,6,7. A seleção B14 tem um
               filme que termina após a raiz, sem os oito bytes da tag 0.
               Exigir todas as listas, raiz por último e só zeros de sobra. */
            if (bt4 && vistas == 0xDCu && ultima == 7) {
                Conv_Zeros(c, o, b, "Flash B14 depois da raiz");
                break;
            }
            Conv_Erro(c, "Flash em 0x%lX: sem a tag de fim", (unsigned long)a);
            break;
        }
        cod = c->buf[o];
        tam = cabecalho(c, o, b, &cont);
        if (c->erro) {
            break;
        }
        if (cod == 0) { /* fim da lista (Flash_FindTag) */
            if (cont != 0 || tam != 0) {
                Conv_Erro(c, "Flash em 0x%lX: tag de fim com dados", (unsigned long)a);
            }
            Conv_Zeros(c, o + 8, b, "Flash depois da tag de fim");
            break;
        }
        fimtag = o + 8 + tam;
        if (fimtag > b || fimtag < o) {
            Conv_Erro(c, "Flash em 0x%lX: tag %lu de 0x%lX bytes passa do fim", (unsigned long)a, (unsigned long)cod,
                      (unsigned long)tam);
            break;
        }
        for (r = o + 8, i = 0; i < cont && !c->erro; i++) {
            conv_ofs d, z;
            rtam = cabecalho(c, r, fimtag, &rcont);
            d = r + 8;
            z = d + rtam;
            if (c->erro || z > fimtag || z < d) {
                Conv_Erro(c, "Flash em 0x%lX: registro %lu da tag %lu passa do fim", (unsigned long)a, (unsigned long)i,
                          (unsigned long)cod);
                break;
            }
            switch (cod) {
            case 2: /* §7.4: lista de sprites: u16 id do registro da tag 6 */
            case 3: /* imagem: u16 largura, u16 altura */
                if (rtam != (cod == 2 ? 2u : 4u)) {
                    Conv_Erro(c, "Flash em 0x%lX: registro da tag %lu com 0x%lX bytes", (unsigned long)a,
                              (unsigned long)cod, (unsigned long)rtam);
                    break;
                }
                Conv_U16s(c, d, rtam / 2);
                break;
            case 4: { /* forma: u16 n e n FlashShapeQuad (s16, u16, u32, 4 x s32), sem alinhamento */
                conv_u32 n = u16(c, d, z), k;
                if (!c->erro && rtam != 2 + n * 0x18) {
                    Conv_Erro(c, "Flash em 0x%lX: forma %lu com %lu quadriláteros em 0x%lX bytes", (unsigned long)a,
                              (unsigned long)i, (unsigned long)n, (unsigned long)rtam);
                    break;
                }
                for (k = 0; k < n && !c->erro; k++) {
                    conv_ofs q = d + 2 + k * 0x18;
                    Conv_U16s(c, q, 2);     /* image, unk02 (sem leitor; u16 pela struct) */
                    Conv_U32s(c, q + 4, 5); /* rgba, x0, x1, y0, y1 */
                }
                break;
            }
            case 6: /* §7.5: quadros de um sprite */
            case 7: /* quadros da raiz */
                quadros(c, d, z);
                break;
            default:
                Conv_Erro(c, "Flash em 0x%lX: tag %lu sem leitor", (unsigned long)a, (unsigned long)cod);
                break;
            }
            r = z;
        }
        if (!c->erro && r != fimtag) {
            Conv_Erro(c, "Flash em 0x%lX: registros da tag %lu terminam em 0x%lX, a tag em 0x%lX", (unsigned long)a,
                      (unsigned long)cod, (unsigned long)r, (unsigned long)fimtag);
        }
        if (!c->erro) {
            vistas |= 1u << cod;
            ultima = cod;
        }
    }
}

void Conv_Flash(ConvCtx *c, conv_ofs a, conv_ofs b) {
    flash_versao(c, a, b, 0);
}

void Conv_FlashBT4(ConvCtx *c, conv_ofs a, conv_ofs b) {
    flash_versao(c, a, b, 1);
}

/* ------------------------------------------------------------------ diálogo (§6) */

/* §6.4: tabela de textos (Dialog_GetTitleTable, DIALOG_TEXT): a tabela de §2.1 e um texto u16 por entrada */
void Conv_Textos(ConvCtx *c, conv_ofs a, conv_ofs b) {
    static conv_u32 ent[0x400 + 2]; /* os textos de item têm um por item (SAVE_ITEM_COUNT = 350; menus-pecas.md 5.1) */
    conv_u32 n, i;
    n = Conv_TabelaMpack(c, a, b - a, ent, 0x400);
    for (i = 1; i <= n && !c->erro; i++) {
        Conv_Texto(c, a + ent[i], a + ent[i + 1]);
        Conv_Onde(c, "texto %lu", (unsigned long)i);
    }
}

/* §6: arquivo do diálogo (Dialog_Init): seis partes */
void Conv_Dialogo(ConvCtx *c, conv_ofs a, conv_ofs b) {
    conv_u32 ent[8], i;
    conv_ofs base = a;
    if (!Conv_Secoes(c, a, b - a, ent, 6, "diálogo")) {
        return;
    }
    for (i = 1; i <= 4 && !c->erro; i++) {
        Conv_TexFile(c, ENT(i), 0);
        Conv_Onde(c, "parte %lu do diálogo", (unsigned long)i);
    }
    Conv_Flash(c, ENT(5));
    Conv_Textos(c, ENT(6));
}

/* ------------------------------------------------------------------ pacotes de tela, em tempo de jogo (§5) */

/* §5.1: tela do cartão (BootCard_Init, seção 2 de 00473): só o diálogo */
void Conv_MenuCartao(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    conv_u32 ent[4];
    if (Conv_Secoes(c, base, tam, ent, 1, "tela do cartão")) {
        Conv_Dialogo(c, ENT(1));
    }
}

/* §5.2: logos (FirstRun_Main, seção 3 de 00473): 3..8 lidas por Logo_Show, 2 sem leitor (TexFile pela forma) */
void Conv_MenuLogos(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    conv_u32 ent[12], i;
    if (!Conv_Secoes(c, base, tam, ent, 9, "logos")) {
        return;
    }
    Conv_Vazia(c, ent, 1);
    Conv_Vazia(c, ent, 9);
    for (i = 2; i <= 8 && !c->erro; i++) {
        Conv_TexFile(c, ENT(i), 0);
        Conv_Onde(c, "logo %lu", (unsigned long)i);
    }
}

/* §5.3: recursos do cartão (McFlow_Init, 00477): os dois ícones do cartão de memória, que vão ao cartão como bytes
   (sceMcWrite) com os tamanhos fixos do código; depois deles, zeros */
void Conv_MenuMcFlow(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    static const conv_ofs icone[2] = {0x9C9A, 0xBE8A}; /* McFlow_SetupRequest */
    conv_u32 ent[6], i;
    if (!Conv_Secoes(c, base, tam, ent, 3, "recursos do cartão")) {
        return;
    }
    for (i = 1; i <= 2 && !c->erro; i++) {
        if (ent[i + 1] - ent[i] < icone[i - 1]) {
            Conv_Erro(c, "ícone %lu de 0x%lX bytes (o cartão grava 0x%lX)", (unsigned long)i,
                      (unsigned long)(ent[i + 1] - ent[i]), (unsigned long)icone[i - 1]);
            break;
        }
        Conv_Bytes(c, base + ent[i], icone[i - 1]);
        Conv_Zeros(c, ENT(i), "ícone do cartão");
    }
    Conv_Vazia(c, ent, 3);
}

/* No port os ícones PS2 são bytes opacos. B14 substitui os dois arquivos;
   os tamanhos BT3 de McFlow_SetupRequest não descrevem estes recursos. */
void Conv_MenuMcFlowBT4(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    static const conv_ofs tamanhos[2] = {0x6640, 0x66B0};
    conv_u32 ent[6], i;
    if (!Conv_Secoes(c, base, tam, ent, 3, "recursos do cartão BT4")) return;
    for (i = 1; i <= 2 && !c->erro; i++) {
        if (ent[i + 1] - ent[i] != tamanhos[i - 1]) {
            Conv_Erro(c, "ícone BT4 %lu: tamanho diferente do B14 Rev2", (unsigned long)i);
            return;
        }
        Conv_Bytes(c, base + ent[i], tamanhos[i - 1]);
    }
    Conv_Vazia(c, ent, 3);
}

/* §5.4: título (Title_Init, seção 1 de 00449): 1..3, 5..10 e 14 relocadas por Title_Init, 4 sem leitor (TexFile pela
   forma), 11 o filme, 12 o diálogo */
void Conv_MenuTitulo(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    conv_u32 ent[16], i;
    if (!Conv_Secoes(c, base, tam, ent, 14, "título")) {
        return;
    }
    for (i = 1; i <= 14 && !c->erro; i++) {
        switch (i) {
        case 11: Conv_Flash(c, ENT(11)); break;
        case 12: Conv_Dialogo(c, ENT(12)); break;
        case 13: Conv_Vazia(c, ent, 13); break;
        default: Conv_TexFile(c, ENT(i), 0); break;
        }
        Conv_Onde(c, "seção %lu do título", (unsigned long)i);
    }
}

/* menus-pecas.md 6: menu principal (MainMenu_Init, src/menu/menu_a.c:45, seção 2 de 00449): 1..19 e 23..26 TexFile
   relocadas por MainMenu_Init (MM_RES; a 23 são os ícones da janela de ícone), 20 o filme, 21 a janela de mensagem,
   22 a de ícone, 27 as legendas com a boca, 28 os textos da janela de mensagem */
static void menu_principal(ConvCtx *c, conv_ofs base, conv_ofs tam, int bt4) {
    conv_u32 ent[36], i, n = bt4 ? 34 : 28;
    if (!Conv_Secoes(c, base, tam, ent, n, "menu principal")) {
        return;
    }
    for (i = 1; i <= n && !c->erro; i++) {
        /* MainMenu_Init usa os bancos 29/31/33 e 30/32/34 no B14.
           As antigas imagens 14 e 26 ficam vazias nesse perfil. */
        if (bt4 && (i == 14 || i == 26)) {
            Conv_Vazia(c, ent, i);
            continue;
        }
        switch (i) {
        case 20: Conv_Flash(c, ENT(20)); break;
        case 21: Conv_JanelaMsg(c, ENT(21)); break;
        case 22: Conv_JanelaIcone(c, ENT(22)); break;
        case 27: Conv_LipPack(c, ENT(27)); break;
        case 28: Conv_Textos(c, ENT(28)); break;
        default: Conv_TexFile(c, ENT(i), 0); break;
        }
        Conv_Onde(c, "seção %lu do menu principal", (unsigned long)i);
    }
}

void Conv_MenuPrincipal(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    menu_principal(c, base, tam, 0);
}

void Conv_MenuPrincipalBT4(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    menu_principal(c, base, tam, 1);
}

/* ================================================================== as telas do resto do caminho essencial (F4, 5b)
   Especificação: docs/x360/formatos/menus-telas.md. Cada tela é a tabela de seções do pacote, seção a seção, com
   as peças de menus_pecas.c; um TexFile leva o mínimo de registros que o leitor usa (1 + o maior índice de MTEX,
   e 8 no fundo desenhado por Sprite_DrawPicture, que lê as texturas 0..7). */

/* §2 (menus-telas.md): o submenu do Duelo (DuelMenu_Init, src/menu/menu_g_c.c:186, seção 1 de 00448). 1..18 e 24
   TexFile (DM_RES; 1 o fundo, 24 os ícones da janela de ícone), 19 o filme, 20 vazia, 21 os textos da janela de
   mensagem, 22 a janela de mensagem, 23 a de ícone, 25 o diálogo (com os textos da 27), 26 as legendas com a boca */
void Conv_MenuDuelo(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    static const conv_u32 minimo[25] = {0, 8, 3, 4, 4, 6, 3, 3, 4, 1, 3, 2, 3, 2, 2, 2, 2, 6, 2, 0, 0, 0, 0, 0, 1};
    conv_u32 ent[29], i;
    if (!Conv_SecoesMenu27(c, base, tam, ent, "Duelo")) {
        return;
    }
    for (i = 1; i <= 27 && !c->erro; i++) {
        switch (i) {
        case 19: Conv_Flash(c, ENT(19)); break;
        case 20: Conv_Vazia(c, ent, 20); break; /* sem leitor, e vazia no disco */
        case 21: Conv_Textos(c, ENT(21)); break;
        case 22: Conv_JanelaMsg(c, ENT(22)); break;
        case 23: Conv_JanelaIcone(c, ENT(23)); break;
        case 25: Conv_Dialogo(c, ENT(25)); break;
        case 26: Conv_LipPack(c, ENT(26)); break;
        case 27: Conv_Textos(c, ENT(27)); break;
        default: Conv_TexFileMin(c, ENT(i), minimo[i]); break;
        }
        Conv_Onde(c, "seção %lu do Duelo", (unsigned long)i);
    }
}

/* §3: as seleções de personagem e de time (CharSel_Init, src/menu/menu_c_e.c; TeamSel_Init, src/menu/menu_e_b.c),
   seção 2 de 00448 e, no CharSel do Treino (modo 0x2D), seção 2 de 00461, com as mesmas peças nas mesmas seções.
   A união das duas telas: TexFile 1..14, 16..23, 26..31, 34..36, 47..50, 55; filmes 15, 24, 25, 32, 33, 37, 38; 39
   lista de estágios, 42 células, 43 e 44 textos de nomes, 45 fichas, 46 ícones de estágio, 51 ItemHelp, 53
   ItemPanel, 54 janela de ícone, 56 lista de músicas. 40, 41 e 52 sem leitor (menus-telas.md 3.3): a 41 tem a forma
   de células e se converte como tal; a 40 e a 52 não têm a forma de nenhuma peça e ficam em bytes */
/* MIPS B14 0x269778, pelo bloco de nomes instalado da seção 57:
   tabela por personagem, depois tabela de oito textos u16 por traje.
   O arquivo tem 249 entradas. Não inventar a ausente nem estender a tabela. */
static void nomes_trajes_bt4(ConvCtx *c, conv_ofs a, conv_ofs b) {
    conv_u32 ent[251], i;
    if (!Conv_Secoes(c, a, b - a, ent, 249, "nomes de traje B14")) return;
    for (i = 1; i <= 249 && !c->erro; i++) {
        conv_ofs x = a + ent[i], y = a + ent[i + 1];
        if (x == y || Conv_Ler32(c, x) != 8) {
            Conv_Erro(c, "nomes de traje B14: oito textos por personagem esperados");
            return;
        }
        Conv_Textos(c, x, y);
    }
}

/* A mesma peça nas outras telas B14 que a instalam pelo salto para 0x36C9A8: EntrySel (seção 40) e SoloSel e
   UbTeamSel (seção 35) */
void Conv_NomesTrajesBT4(ConvCtx *c, conv_ofs a, conv_ofs b) {
    nomes_trajes_bt4(c, a, b);
}

static void menu_selecao(ConvCtx *c, conv_ofs base, conv_ofs tam, int bt4) {
    static const conv_u8 minimo[57] = {
        0, 2, 2, 1, 1, 2, 1, 1, 5, 2, 1, 4, 2, 2, 2, 0, 3, 2, 2, 5, 5, 1, 1, 2, 0, 0, 2, 2, 2, 2, 2, 2, 0, 0,
        1, 3, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 2, 2, 1, 0, 0, 0, 0, 1, 0};
    conv_u32 ent[59], i, n = bt4 ? 57 : 56;
    if (!Conv_Secoes(c, base, tam, ent, n, "seleção")) {
        return;
    }
    for (i = 1; i <= n && !c->erro; i++) {
        switch (i) {
        case 15: case 24: case 25: case 32: case 33: case 37: case 38:
            if (bt4) Conv_FlashBT4(c, ENT(i));
            else Conv_Flash(c, ENT(i));
            break;
        case 39: if (bt4) Conv_ListaIdsFaixa(c, ENT(39), 36, 98);
                 else Conv_ListaEstagios(c, ENT(39));
            break;
        case 40: case 52: /* sem leitor e sem forma conhecida (menus-telas.md 3.3): ficam em bytes */
            Conv_RestoBytes(c, ENT(i));
            break;
        case 41: /* sem leitor, com a forma de células (menus-telas.md 3.3) */
        case 42: if (bt4) Conv_CelulasBT4(c, ENT(i));
                 else Conv_Celulas(c, ENT(i));
            break;
        case 43: case 44: Conv_Textos(c, ENT(i)); break;
        case 45: if (bt4) Conv_SubpacoteTexN(c, ENT(45), 250);
                 else Conv_FichasPersonagem(c, ENT(45));
            break;
        case 46: if (bt4) Conv_SubpacoteTexN(c, ENT(46), 99);
                 else Conv_IconesEstagio(c, ENT(46));
            break;
        case 51: Conv_ItemHelp(c, ENT(51)); break;
        case 53: Conv_ItemPanel(c, ENT(53)); break;
        case 54: Conv_JanelaIcone(c, ENT(54)); break;
        case 56: if (bt4) Conv_ListaIdsFaixa(c, ENT(56), 5, 255);
                 else Conv_ListaMusicas(c, ENT(56));
            break;
        case 57: nomes_trajes_bt4(c, ENT(57)); break;
        default: Conv_TexFileMin(c, ENT(i), minimo[i]); break;
        }
        Conv_Onde(c, "seção %lu da seleção", (unsigned long)i);
    }
}

void Conv_MenuSelecao(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    menu_selecao(c, base, tam, 0);
}

void Conv_MenuSelecaoBT4(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    menu_selecao(c, base, tam, 1);
}

/* §6: uma imagem única (o arquivo inteiro é um contêiner BPE, e o conteúdo, um TexFile): retratos (0x2F9 +
   personagem) e páginas do Treino (0x402 + página), lidos pelo registro 0 (MTEX(res, 0)) */
void Conv_MenuTexFile(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    Conv_TexFileMin(c, base, base + tam, 1);
}

/* §6: uma imagem de fundo (o mesmo, desenhada por Sprite_DrawPicture, que lê as texturas 0..7): as imagens de
   estágio (0x39D + estágio) do CharSel e do TeamSel */
void Conv_MenuFundo(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    Conv_TexFileMin(c, base, base + tam, 8);
}

/* §4.2: as aulas do Treino (TrainLesson, include/menu/menu_i.h:62; seção 22 de 461 s1): 13, 11 e 14 registros de
   0x10 seguidos, um por classe, o último de cada classe com TRAIN_LESSON_LAST (Train_BuildLists anda até ele);
   depois, zeros. Por registro: u16 id, u8 pageNum, u8 flags, s32 firstPage, s32 voice, u8 stage, u8 bgm, u8 chara[2]
   (Train_BuildLists, Train_FindLesson, Train_Leave). As páginas são os arquivos 0x402 + página, antes dos slots de
   lutador (0x590): firstPage + pageNum <= 0x18E; e cabem nas listas (TRAIN_PAGE_MAX = 30) */
void Conv_LicoesTreino(ConvCtx *c, conv_ofs a, conv_ofs b) {
    static const conv_u32 fimClasse[3] = {13, 13 + 11, 13 + 11 + 14};
    conv_u32 i, k = 0, primeira, n, flags;
    if (!Conv_Cabe(c, a, 38 * 0x10, "aulas do Treino") || b - a < 38 * 0x10) {
        Conv_Erro(c, "aulas do Treino em 0x%lX: 0x%lX bytes (38 registros de 0x10)", (unsigned long)a,
                  (unsigned long)(b - a));
        return;
    }
    if (a % 4 != 0) {
        Conv_Erro(c, "aulas do Treino em 0x%lX: início fora de múltiplo de 4", (unsigned long)a);
        return;
    }
    for (i = 0; i < 38 && !c->erro; i++) {
        conv_ofs r = a + (conv_ofs)i * 0x10;
        Conv_U16(c, r);
        Conv_Bytes(c, r + 2, 2);
        n = c->buf[r + 2];
        flags = c->buf[r + 3];
        primeira = Conv_U32(c, r + 4);
        Conv_U32(c, r + 8);
        Conv_Bytes(c, r + 0xC, 4);
        if (!c->erro && ((flags & 4) != 0) != (i + 1 == fimClasse[k])) {
            Conv_Erro(c, "aula %lu: TRAIN_LESSON_LAST %s", (unsigned long)i, (flags & 4) ? "fora do fim da classe" :
                      "faltando no fim da classe");
        }
        if (!c->erro && (n > 30 || primeira > 0x18E || primeira + n > 0x18E)) {
            Conv_Erro(c, "aula %lu: páginas %lu + %lu fora dos arquivos de página", (unsigned long)i,
                      (unsigned long)primeira, (unsigned long)n);
        }
        if (i + 1 == fimClasse[k]) {
            k++;
        }
    }
    Conv_Zeros(c, a, b, "depois das aulas do Treino");
}

/* §4: o Treino (Train_Init, src/menu/menu_h_d.c, seção 1 de 00461). 1 o filme, 2..9 TexFile (2 o fundo, 5 os ícones
   da janela de ícone), 10 a janela de ícone, 11 a de mensagem, 12 e 13 as legendas com a boca (duas falas), 14..17
   textos (14 e 15 da janela de mensagem, 16 da caixa de texto, 17 das páginas), 22 as aulas, 24 e 26 listas de ids
   (páginas fora das listas, falas sem figura); 18..20 vazias; 21, 23 e 25 sem leitor (menus-telas.md 4.3), com a
   forma de uma tabela de aulas (21) e de listas de ids (23, 25): convertidas pela forma */
void Conv_MenuTreino(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    static const conv_u8 minimo[10] = {0, 0, 8, 9, 5, 1, 4, 16, 1, 5};
    conv_u32 ent[28], i;
    if (!Conv_Secoes(c, base, tam, ent, 26, "Treino")) {
        return;
    }
    for (i = 1; i <= 26 && !c->erro; i++) {
        switch (i) {
        case 1: Conv_Flash(c, ENT(1)); break;
        case 10: Conv_JanelaIcone(c, ENT(10)); break;
        case 11: Conv_JanelaMsg(c, ENT(11)); break;
        case 12: case 13: Conv_LipPack(c, ENT(i)); break;
        case 14: case 15: case 16: case 17: Conv_Textos(c, ENT(i)); break;
        case 18: case 19: case 20: Conv_Vazia(c, ent, i); break;
        case 21: /* sem leitor, com a forma das aulas */
        case 22: Conv_LicoesTreino(c, ENT(i)); break;
        case 23: case 25: /* sem leitor, com a forma de lista de ids */
        case 26: Conv_ListaIds(c, ENT(i)); break;
        case 24: Conv_ListaIdsFaixa(c, ENT(24), 0, 397); break; /* páginas: a última é a 397 (as aulas, 0x18E) */
        default: Conv_TexFileMin(c, ENT(i), minimo[i]); break;
        }
        Conv_Onde(c, "seção %lu do Treino", (unsigned long)i);
    }
}

/* §5: as Opções (Option_Init, src/menu/menu_x_c.c, seção 1 de 00453). TexFile 1..6, 9..30 e 34 (OPT_RES; 30 o fundo,
   18 os ícones da janela de ícone), 8 o filme, 31 a janela de mensagem, 32 a de ícone, 33 os textos dela, 35 o
   diálogo do cartão (McFlow), 36 as legendas com a boca, 37 a lista de músicas do teste de som, 38 os textos do
   diálogo; 7 sem leitor e sem forma conhecida (menus-telas.md 5.3) */
static void menu_opcoes(ConvCtx *c, conv_ofs base, conv_ofs tam, int bt4) {
    static const conv_u8 minimo[35] = {0, 2, 1, 2, 1, 1, 3, 0, 0, 1, 3, 2, 1, 2, 3, 3, 3, 3, 1, 10, 1, 4, 1, 4, 1, 1, 1,
                                       2, 1, 1, 8, 0, 0, 0, 2};
    conv_u32 ent[40], i;
    if (!Conv_Secoes(c, base, tam, ent, 38, "Opções")) {
        return;
    }
    for (i = 1; i <= 38 && !c->erro; i++) {
        switch (i) {
        case 7: Conv_RestoBytes(c, ENT(7)); break; /* sem leitor: fica em bytes */
        case 8: Conv_Flash(c, ENT(8)); break;
        case 31: Conv_JanelaMsg(c, ENT(31)); break;
        case 32: Conv_JanelaIcone(c, ENT(32)); break;
        case 33: case 38: Conv_Textos(c, ENT(i)); break;
        case 35: Conv_Dialogo(c, ENT(35)); break;
        case 36: Conv_LipPack(c, ENT(36)); break;
        case 37:
            if (bt4) Conv_ListaIdsFaixa(c, ENT(37), 11, 255);
            else Conv_ListaMusicasOpcoes(c, ENT(37));
            break;
        default: Conv_TexFileMin(c, ENT(i), minimo[i]); break;
        }
        Conv_Onde(c, "seção %lu das Opções", (unsigned long)i);
    }
}

void Conv_MenuOpcoes(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    menu_opcoes(c, base, tam, 0);
}

void Conv_MenuOpcoesBT4(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    menu_opcoes(c, base, tam, 1);
}

void Conv_MenuFundoHistoriaBT4(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    Conv_TexFileMin(c, base, base + tam, 2);
}

/* ================================================================== a História (F4, etapa 9a)
   Especificação: docs/x360/formatos/menus-historia.md. O arquivo 0x1CD (baseFile + 0xC, gMenuArc2) tem quatro telas:
   a seleção de saga (s1), a lista de episódios e o fim da saga (s2), o resultado (s3) e o save (s4); cada saga tem o
   próprio arquivo (0x1D1 + saga, um contêiner BPE inteiro), lido pela lista, pelo fim e pelo resultado. */

/* §2: a seleção de saga (HistSel_Init, src/menu/menu_b_d.c:137, seção 1 de 0x1CD), N = 40. 1 o fundo
   (Sprite_DrawPicture, 8 registros), 2..9 e 12 TexFile (SEL_RES/SEL_TEX; a 5 lê os registros 7..22, MTEX(res, i) +
   7 * 0x40), 10 o filme, 11 os ícones da janela de ícone, 13 a janela de ícone, 14 a de mensagem, 15..23 os textos da
   janela de mensagem (um por fala do guia), 24..32 as legendas com a boca (uma por fala), 33..40 os ícones de cada
   saga (registros 0, 1 e 3) */
/* B14: HistSel_Init (DBZP 0x33D9E4) virou addu $3, $zero, $6 no lugar de addu $3, $16, $6: o laço das oito sagas
   lê sempre res[33] (lw 0x84), nunca 34..40. O B14 grava essas sete seções vazias; exige-se que continuem vazias */
static void hist_sagas(ConvCtx *c, conv_ofs base, conv_ofs tam, int bt4) {
    static const conv_u8 minimo[13] = {0, 8, 4, 4, 6, 23, 4, 1, 9, 9, 0, 1, 2};
    conv_u32 ent[42], i;
    if (!Conv_Secoes(c, base, tam, ent, 40, "seleção de saga")) {
        return;
    }
    for (i = 1; i <= 40 && !c->erro; i++) {
        if (i == 10) {
            Conv_Flash(c, ENT(10));
        } else if (i == 13) {
            Conv_JanelaIcone(c, ENT(13));
        } else if (i == 14) {
            Conv_JanelaMsg(c, ENT(14));
        } else if (i >= 15 && i <= 23) {
            Conv_Textos(c, ENT(i));
        } else if (i >= 24 && i <= 32) {
            Conv_LipPack(c, ENT(i));
        } else if (bt4 && i >= 34) {
            Conv_Vazia(c, ent, i);
        } else if (i >= 33) {
            Conv_TexFileMin(c, ENT(i), 4);
        } else {
            Conv_TexFileMin(c, ENT(i), minimo[i]);
        }
        Conv_Onde(c, "seção %lu da seleção de saga", (unsigned long)i);
    }
}

void Conv_MenuHistSagas(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    hist_sagas(c, base, tam, 0);
}

void Conv_MenuHistSagasBT4(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    hist_sagas(c, base, tam, 1);
}

/* §3: a lista de episódios e o fim da saga (ModeMenu_Init, src/menu/menu_a_d.c:119; HistOutro_Init,
   src/menu/menu_b_c.c:71; seção 2 de 0x1CD), N = 8. 1 TexFile (ModeMenu: registros 0..2, 4..8; HistOutro: 7), 2
   TexFile (0), 3 o filme da lista, 4 TexFile (HistOutro: 0), 5 o filme do fim, 6 os textos da descrição
   (TextBox_Init, linha = ModeMenuDescr.line + i), 7 TexFile (1), 8 a janela de mensagem */
void Conv_MenuHistLista(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    static const conv_u8 minimo[9] = {0, 9, 1, 0, 1, 0, 0, 2, 0};
    conv_u32 ent[10], i;
    if (!Conv_Secoes(c, base, tam, ent, 8, "lista de episódios")) {
        return;
    }
    for (i = 1; i <= 8 && !c->erro; i++) {
        switch (i) {
        case 3: case 5: Conv_Flash(c, ENT(i)); break;
        case 6: Conv_Textos(c, ENT(6)); break;
        case 8: Conv_JanelaMsg(c, ENT(8)); break;
        default: Conv_TexFileMin(c, ENT(i), minimo[i]); break;
        }
        Conv_Onde(c, "seção %lu da lista de episódios", (unsigned long)i);
    }
}

/* §4: o resultado (HistResult_Init, src/menu/menu_c_c.c:171, seção 3 de 0x1CD), N = 5. 1 o fundo
   (HistResult_Draw: Sprite_DrawPicture, 8 registros), 2 TexFile (0..5), 3 TexFile (0, 1), 4 o filme, 5 a janela de
   recompensa (GetWin_Init(pack, 1), menus-historia.md 6) */
void Conv_MenuHistResultado(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    static const conv_u8 minimo[4] = {0, 8, 6, 2};
    conv_u32 ent[7], i;
    if (!Conv_Secoes(c, base, tam, ent, 5, "resultado da História")) {
        return;
    }
    for (i = 1; i <= 5 && !c->erro; i++) {
        switch (i) {
        case 4: Conv_Flash(c, ENT(4)); break;
        case 5: Conv_GetWin(c, ENT(5)); break;
        default: Conv_TexFileMin(c, ENT(i), minimo[i]); break;
        }
        Conv_Onde(c, "seção %lu do resultado da História", (unsigned long)i);
    }
}

/* §5: o save da História (HistSave_Init, src/menu/menu_c_d.c:21, seção 4 de 0x1CD): só o diálogo do cartão
   (Dialog_Init), N = 1, a forma da tela do cartão (menus.md 5.1) */
void Conv_MenuHistSave(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    conv_u32 ent[4];
    if (Conv_Secoes(c, base, tam, ent, 1, "save da História")) {
        Conv_Dialogo(c, ENT(1));
    }
}

/* o índice na partição 1 de um nome de arquivo do disco ("pzs3us1/00464.bin@0x0#bpe": 464), ou -1. No jogo o nome é o
   do formato (Port_ConvertMenuPack) e dá -1: o que depende do arquivo (os mínimos de cada saga, o fundo 0 do
   resultado) só se confere na conv_tool, que tem o nome do arquivo e valida o disco inteiro */
static int indice_do_nome(const char *nome) {
    int k, d, v;
    for (k = 0; nome != 0 && nome[k] != '\0'; k++) {
        if (nome[k] == '/') {
            for (d = 1, v = 0; d <= 5 && nome[k + d] >= '0' && nome[k + d] <= '9'; d++) {
                v = v * 10 + (nome[k + d] - '0');
            }
            if (d == 6 && nome[k + 6] == '.') {
                return v;
            }
        }
    }
    return -1;
}

/* a saga (0..7) de um nome do arquivo de saga (índices 464..471), ou -1 */
static int saga_do_nome(const char *nome) {
    int i = indice_do_nome(nome);
    return i >= 464 && i <= 471 ? i - 464 : -1;
}

/* §7.2: as descrições dos episódios (ModeMenuDescr, include/menu/menu_b.h:21; seção 6 da saga): registros de 0x20
   com oito s32 (count, line, delay[6]). A lista lê o registro de cada episódio (0..itemMax - 1), o fim lê o de
   itemMax: itemMax + 1 registros (itemMax = 3, 4, 7, 5, 16, 5, 4, 4 por saga). count vai a 3 (as três caixas de
   texto) e delay até count - 1. O jogo grava descr[0].count = 2 na saga 7 (ModeMenu_Init, menu_a_d.c:222), depois da
   conversão, em ordem nativa */
static void descricoes(ConvCtx *c, conv_ofs a, conv_ofs b, int saga) {
    static const conv_u32 itens[8] = {3, 4, 7, 5, 16, 5, 4, 4};
    conv_u32 n, minimo, i, cont;
    if (!c->erro && a % 4 != 0) {
        Conv_Erro(c, "descrições em 0x%lX: início fora de múltiplo de 4", (unsigned long)a);
        return;
    }
    n = (conv_u32)((b - a) / 0x20);
    minimo = saga >= 0 ? itens[saga] + 1 : 4;
    if (!c->erro && n < minimo) {
        Conv_Erro(c, "descrições: %lu registros, o leitor usa %lu", (unsigned long)n, (unsigned long)minimo);
        return;
    }
    for (i = 0; i < n && !c->erro; i++) {
        cont = Conv_U32(c, a + i * 0x20);
        Conv_U32s(c, a + i * 0x20 + 4, 7);
        if (!c->erro && cont > 3) {
            Conv_Erro(c, "descrição %lu com %lu linhas (as caixas são três)", (unsigned long)i, (unsigned long)cont);
        }
    }
    Conv_Zeros(c, a, b, "depois das descrições");
}

/* §7: o arquivo de uma saga (0x1D1 + saga, o contêiner inteiro; ModeMenu_Init, HistOutro_Init, HistResult_Init e
   ModeBg_Init, src/menu/menu_b_b.c:14), N = 10. 1 o fundo (ModeBg_Draw: Sprite_DrawPicture, 8 registros), 2 TexFile
   (0, 1), 3 TexFile (0, 1), 4 os textos da janela de mensagem, 5 as legendas com a boca, 6 as descrições, 7 os ícones
   da saga e 8 os do parceiro no fim (0, 1, 3), 9 o filme do fundo, 10 as texturas dele (ModeBg_Init: o maior registro
   lido vai de 2 a 12 conforme a saga; a saga 3 não lê nem a 9 nem a 10, vazias no disco) */
void Conv_MenuSaga(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    static const conv_u8 minimo[11] = {0, 8, 2, 2, 0, 0, 0, 4, 4, 0, 3};
    static const conv_u8 fundo[8] = {6, 6, 3, 0, 6, 3, 13, 4}; /* seção 10 por saga (a saga 3 não a lê) */
    conv_u32 ent[12], i;
    int saga = saga_do_nome(c->nome);
    if (!Conv_Secoes(c, base, tam, ent, 10, "saga")) {
        return;
    }
    for (i = 1; i <= 10 && !c->erro; i++) {
        switch (i) {
        case 4: Conv_Textos(c, ENT(4)); break;
        case 5: Conv_LipPack(c, ENT(5)); break;
        case 6: descricoes(c, ENT(6), saga); break;
        case 9: case 10:
            /* a saga 3 (00467) não tem fundo animado: as duas vazias no disco, e ModeBg_Init não as lê. Nas outras
               o leitor as usa: a conv_tool, que sabe a saga pelo nome, exige as duas cheias */
            if (ent[i] == ent[i + 1]) {
                if (saga >= 0 && saga != 3) {
                    Conv_Erro(c, "saga %d sem a seção %lu (ModeBg_Init a lê)", saga, (unsigned long)i);
                }
            } else if (i == 9) {
                Conv_Flash(c, ENT(9));
            } else {
                Conv_TexFileMin(c, ENT(10), saga >= 0 ? fundo[saga] : minimo[10]);
            }
            break;
        default: Conv_TexFileMin(c, ENT(i), minimo[i]); break;
        }
        Conv_Onde(c, "seção %lu da saga", (unsigned long)i);
    }
}

/* §8: um fundo do resultado (0x3FE + fundo, HistResult_Init, menu_c_c.c:190): o fundo 0 (01021) lê os registros 0 e
   1, os outros (01022..01024, um registro cada no disco) só o 0. A chamada é uma só para os quatro, com um formato: no
   jogo o mínimo é 1; a conv_tool, que tem o nome do arquivo, exige 2 no 01021 */
void Conv_MenuHistFundo(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    Conv_TexFileMin(c, base, base + tam, indice_do_nome(c->nome) == 1021 ? 2 : 1);
}
