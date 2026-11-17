/* Referência e Shenlong: docs/x360/formatos/menus-ref.md. */
#include "conv.h"
#include "conv_menus.h"
#include "conv_pecas.h"

#define SEC(n) (base + ent[n]), (base + ent[(n) + 1])

/* Tabelas s32 com o número de entradas alcançado pelo leitor, seguidas de enchimento zero (sobra: em bytes). */
static void ref_tabela(ConvCtx *c, conv_ofs a, conv_ofs b, conv_u32 n, int sobra) {
    if (c->erro) {
        return;
    }
    if (n > (b - a) / 4) {
        Conv_Erro(c, "tabela: %lu bytes, o leitor usa %lu s32", (unsigned long)(b - a), (unsigned long)n);
        return;
    }
    Conv_U32s(c, a, n);
    if (sobra) {
        Conv_RestoBytes(c, a, b);
    } else {
        Conv_Zeros(c, a, b, "depois da tabela");
    }
}

/* B14: CharRef_Init grava total = 0xE3 (DBZP 0x35685C, addiu $10, $zero, 0xE3 no lugar de 0xA1): as tabelas
   17, 26 e 28 têm 227 entradas lidas por CharRef_BuildList. Os nomes e as formas (22, 23) têm uma linha por
   personagem do perfil, e o perfil (25) duas (MPACK_AT(text[3], chara * 2 + 2), CharRef_MeasureText).
   Legendas B14: a primeira fala do comentário (CharRef_StateDetails, 0x358270) virou a fala 9 fixa (addiu $6,
   $zero, 9 no lugar de voiceLine + commentBase + comment); só CharRef_StateComment (0x358720, também pelo salto de
   0x358624) toca commentBase + comment, com comment >= 1, o que pede commentNum >= 2. As falas fixas vão de 0 a 9.
   Os textos (21) continuam com 9 + poses linhas: MsgWin_Draw usa commentBase + comment.
   A tabela 28 do B14 tem 240 entradas; o total 227 é gravado só em CharRef_Init (0x3568DC) e lido só pelo laço de
   CharRef_BuildList (0x358BD4, 0x358D00), então as 13 que sobram ficam em bytes */
static void charref(ConvCtx *c, conv_ofs base, conv_ofs tam, int bt4) {
    static const conv_u8 minimo[29] = {0, 0, 1, 2, 2, 4, 0, 1, 2, 6, 1, 3, 9, 4, 1, 8, 6};
    conv_u32 ent[30], i, linha, num, poses = 0, total = bt4 ? 227 : 161, nomes = bt4 ? 250 : 161, falas = 10;
    if (!Conv_Secoes(c, base, tam, ent, 28, "Referência")) {
        return;
    }
    /* Lê as duas tabelas antes de trocá-las: a última fala e pose dependem dos personagens da lista. */
    if (ent[27] - ent[26] < total * 4 || ent[29] - ent[28] < total * 4) {
        if (bt4) {
            Conv_Erro(c, "Referência: tabelas de comentários menores que 227 s32");
        } else {
            Conv_Erro(c, "Referência: tabelas de comentários menores que 161 s32");
        }
        return;
    }
    for (i = 0; i < total && !c->erro; i++) {
        linha = Conv_Ler32(c, base + ent[26] + i * 4);
        num = Conv_Ler32(c, base + ent[28] + i * 4);
        if (linha > 0x7ffffff6 || num > 0x7fffffff - 9 - linha) {
            Conv_Erro(c, "Referência: intervalo de comentário inválido no personagem %lu", (unsigned long)i);
            return;
        }
        if (linha + num > poses) {
            poses = linha + num;
        }
        if (num >= 2 && 9 + linha + num > falas) {
            falas = 9 + linha + num;
        }
    }
    for (i = 1; i <= 28 && !c->erro; i++) {
        switch (i) {
        case 1: Conv_Flash(c, SEC(i)); break;
        case 6: Conv_RestoBytes(c, SEC(i)); break; /* sem leitor */
        case 17: case 26: case 28: ref_tabela(c, SEC(i), total, bt4 && i == 28); break;
        case 27: ref_tabela(c, SEC(i), poses, 0); break;
        case 18: Conv_JanelaMsg(c, SEC(i)); break;
        case 19: Conv_JanelaIcone(c, SEC(i)); break;
        case 20: Conv_LegendasMin(c, SEC(i), bt4 ? falas : 9 + poses); break;
        case 21: Conv_TextosMin(c, SEC(i), 9 + poses); break;
        case 22: case 23: Conv_TextosMin(c, SEC(i), nomes); break;
        case 24: Conv_TexFileMin(c, SEC(i), 1); break;
        case 25: Conv_TextosMin(c, SEC(i), 2 * nomes); break;
        default: Conv_TexFileMin(c, SEC(i), minimo[i]); break;
        }
        Conv_Onde(c, "seção %lu da Referência", (unsigned long)i);
    }
}

void Conv_MenuCharRef(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    charref(c, base, tam, 0);
}

void Conv_MenuCharRefBT4(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    charref(c, base, tam, 1);
}

/* Shen_BuildList: 4 + 7 + 4 registros de oito bytes. Os leitores usam id s32 e kind u32. */
static void shen_desejos(ConvCtx *c, conv_ofs a, conv_ofs b) {
    conv_u32 i, id, kind;
    if (c->erro) {
        return;
    }
    if (b - a < 0x78) {
        Conv_Erro(c, "desejos: menos de quinze registros de oito bytes");
        return;
    }
    for (i = 0; i < 15 && !c->erro; i++) {
        id = Conv_Ler32(c, a + i * 8);
        kind = Conv_Ler32(c, a + i * 8 + 4);
        if (kind > 3 || id == 0 || id > (kind == 0 ? 350 : kind == 1 ? 35 : kind == 2 ? 161 : 0x7fffffff)) {
            Conv_Erro(c, "desejo %lu: id ou tipo fora da faixa do leitor", (unsigned long)i);
            return;
        }
    }
    Conv_U32s(c, a, 30);
    Conv_Zeros(c, a, b, "depois dos desejos");
}

static void shen_confirmacao(ConvCtx *c, conv_ofs base, conv_ofs fim) {
    conv_u32 ent[6];
    if (!Conv_Secoes(c, base, fim - base, ent, 4, "confirmação do Shenlong")) {
        return;
    }
    Conv_Flash(c, SEC(1));
    Conv_TexFileMin(c, SEC(2), 4);
    Conv_TexFileMin(c, SEC(3), 2);
    Conv_ItemHelp(c, SEC(4));
}

void Conv_MenuShenlong(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    conv_u32 ent[15], i;
    if (!Conv_Secoes(c, base, tam, ent, 13, "Shenlong")) {
        return;
    }
    for (i = 1; i <= 13 && !c->erro; i++) {
        switch (i) {
        case 1: Conv_TextosMin(c, SEC(i), 16); break;
        case 2: shen_desejos(c, SEC(i)); break;
        case 3: Conv_Flash(c, SEC(i)); break;
        case 4: Conv_TexFileMin(c, SEC(i), 7); break;
        case 5: Conv_TexFileMin(c, SEC(i), 2); break;
        case 6: shen_confirmacao(c, SEC(i)); break;
        case 7: /* Shen_DrawList só lê ShenItem.type, um byte por registro; o resto não tem leitor. */
            if (ent[8] - ent[7] < 350 * 0x28) {
                Conv_Erro(c, "tabela de itens menor que 350 registros");
            }
            Conv_RestoBytes(c, SEC(i)); break;
        case 8: Conv_JanelaIcone(c, SEC(i)); break;
        case 9: Conv_JanelaMsg(c, SEC(i)); break;
        case 10: Conv_Dialogo(c, SEC(i)); break;
        case 11: Conv_GetWin(c, SEC(i)); break;
        case 12: Conv_RestoBytes(c, SEC(i)); break; /* sem leitor */
        case 13: Conv_TextosMin(c, SEC(i), 15); break;
        }
        Conv_Onde(c, "seção %lu do Shenlong", (unsigned long)i);
    }
}

/* Conteúdos sem chamada no inventário: não se infere tipo pela aparência. Só a extensão é conhecida no disco. */
void Conv_MenuInativo(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    if (tam != 551808 && tam != 555776 && tam != 99584) {
        Conv_Erro(c, "conteúdo inativo: extensão desconhecida (%lu bytes)", (unsigned long)tam);
        return;
    }
    Conv_Bytes(c, base, tam);
}
