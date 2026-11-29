/*
 * Arquivos do slot de um lutador: file[0] (modelo, texturas, parâmetros, câmeras, Conv_Texto, lábio) e file[1]
 * (animações em BPE). Especificação: docs/x360/formatos/personagem.md (as seções citadas abaixo).
 */
#include "conv.h"
#include "conv_pecas.h"
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ peças comuns */

/* §2: tabela de deslocamentos. Devolve N; ent[n] = início da entrada n (n = 1..N+1, o último é o fim). */
static conv_u32 tabela(ConvCtx *c, conv_ofs base, conv_ofs tam, conv_u32 *ent, conv_u32 max, int compacta) {
    conv_u32 n = Conv_Ler32(c, base), i, ini, limite;
    if (c->erro) {
        return 0;
    }
    if (n == 0 || n > max) {
        Conv_Erro(c, "Conv_Tabela: %lu entradas (máximo %lu)", (unsigned long)n, (unsigned long)max);
        return 0;
    }
    ini = Conv_Ler32(c, base + 4);
    /* MPACK_AT consulta somente o índice pedido. A tabela compacta termina
       logo depois do índice n, sem sentinela: o limite final vem do contêiner.
       Não ler o primeiro número do recurso como se fosse outro deslocamento. */
    limite = compacta && ini == (n + 1) * 4 ? n : n + 1;
    for (i = 1; i <= limite; i++) {
        ent[i] = Conv_Ler32(c, base + i * 4);
        if (!c->erro && (ent[i] > tam || (i > 1 && ent[i] < ent[i - 1]))) {
            Conv_Erro(c, "Conv_Tabela: entrada %lu em 0x%lX fora de ordem ou do arquivo", (unsigned long)i, (unsigned long)ent[i]);
        }
    }
    if (limite == n) ent[n + 1] = (conv_u32)tam;
    /* O leitor PS2 usa os deslocamentos, não o tamanho externo do AFS. Alguns
       mods arredondam esse tamanho. Só zeros depois do fim declarado são seguros. */
    if (!c->erro && ent[n + 1] < tam)
        Conv_Zeros(c, base + ent[n + 1], base + tam, "cauda depois da tabela");
    if (!c->erro && ini < (limite + 1) * 4) {
        Conv_Erro(c, "Conv_Tabela: entrada 1 em 0x%lX, dentro da tabela", (unsigned long)ini);
    }
    if (!c->erro) {
        Conv_U32s(c, base, ini / 4); /* a contagem, os deslocamentos, o fim e o enchimento: tudo u32 */
    }
    return c->erro ? 0 : n;
}

conv_u32 Conv_Tabela(ConvCtx *c, conv_ofs base, conv_ofs tam, conv_u32 *ent, conv_u32 max) {
    return tabela(c, base, tam, ent, max, 0);
}

conv_u32 Conv_TabelaMpack(ConvCtx *c, conv_ofs base, conv_ofs tam, conv_u32 *ent, conv_u32 max) {
    return tabela(c, base, tam, ent, max, 1);
}

/* Modo tolerante: os textos da lista de golpes (entradas 44..52, u16, §5.13) com índices fora de ordem. Alguns mods
   reaproveitam o texto de uma língua noutra e deixam um índice antes do anterior (o tamanho de uma entrada fica
   negativo). BObjFile_GetEntry só entrega o início e o leitor do texto não usa o índice seguinte para delimitar.
   Se todos os inícios ficam dentro da área [44, 53) e no mesmo alinhamento de u16, a área inteira é texto u16 e
   se converte uma vez, para todas as línguas: nada fica cru. Devolve quantos índices estão fora de ordem (0 se
   nenhum), ou -1 se a forma não é essa. */
static int textos_fora_de_ordem(const conv_u32 *ent) {
    conv_u32 i;
    int fora = 0;
    for (i = 45; i <= 53; i++) {
        if (ent[i] < ent[i - 1]) fora++;
    }
    if (!fora) return 0;
    if (ent[44] < ent[43] || ent[53] < ent[44] || (ent[53] - ent[44]) % 2) return -1;
    for (i = 45; i <= 52; i++) {
        if (ent[i] < ent[44] || ent[i] > ent[53] || (ent[i] - ent[44]) % 2) return -1;
    }
    return fora;
}

/* Tabela externa dos arquivos de slot. BObjFile_GetEntry compara o par de
   índices, sem incluir os bytes AFS após o sentinela em nenhuma entrada.
   As tabelas internas continuam estritas: seus consumidores são diferentes. */
static conv_u32 tabela_slot(ConvCtx *c, conv_ofs base, conv_ofs tam, conv_u32 *ent, conv_u32 max) {
    conv_u32 n = Conv_Ler32(c, base), fim, i;
    if (c->erro || n == 0 || n > max || tam < (n + 2) * 4) {
        Conv_Erro(c, "slot: tabela curta ou contagem inválida");
        return 0;
    }
    if (max == 0xFC && n == 0xFB) {
        /* BtlObj_BindTables consulta os 252 índices fixos, sem ler buf[0].
           A forma de 251 conserva todos eles na tabela de 0x400 bytes,
           inclusive o par do último lábio. Só a quantidade local muda:
           a palavra original continua 251 e cada índice será validado. */
        if (tam < 0x400 || Conv_Ler32(c, base + 4) != 0x400) {
            Conv_Erro(c, "slot: modelo de 251 sem tabela de 0x400 bytes");
            return 0;
        }
        n = 0xFC;
    }
    fim = Conv_Ler32(c, base + (n + 1) * 4);
    /* No modelo completo, o sentinela só distingue o último lábio de NULL.
       No file[2], pode conservar o fim antigo das câmeras. Nenhum início
       pode sair do arquivo; todos os campos lidos serão conferidos. */
    if ((fim > tam && !((max == 0xFC && n == 0xFC) || (max == 6 && n == 6))) || fim < (n + 2) * 4) {
        Conv_Erro(c, "slot: fim fora do arquivo");
        return 0;
    }
    if (max == 0xFC && n == 0xFC) {
        /* Os lábios são escolhidos por BObjFile_GetEntry, que só compara
           o par de índices para reconhecer NULL. Um índice pode voltar
           a uma faixa já usada. Só os recursos anteriores precisam ficar
           em ordem; todos os lábios continuam dentro da própria área. */
        int textos = 0;
        /* Os textos fora de ordem não deixam nada cru (a área inteira é u16), então valem na receita estrita também:
           a USA e o BT4 normal não têm essa forma e saem como antes. */
        for (i = 1; i <= n + 1 && !c->erro; i++) ent[i] = Conv_Ler32(c, base + i * 4);
        textos = !c->erro && textos_fora_de_ordem(ent) > 0;
        for (i = 1; i <= n + 1 && !c->erro; i++) {
            ent[i] = Conv_Ler32(c, base + i * 4);
            if (ent[i] > fim || (i <= 53 && i > 1 && ent[i] < ent[i - 1] && !(textos && i >= 45)) ||
                (i > 53 && ent[i] < ent[53])) {
                Conv_Erro(c, "Conv_Tabela: entrada %lu em 0x%lX fora de ordem ou do arquivo",
                          (unsigned long)i, (unsigned long)ent[i]);
            }
        }
        if (!c->erro && ent[1] < (n + 2) * 4) {
            Conv_Erro(c, "Conv_Tabela: entrada 1 em 0x%lX, dentro da tabela", (unsigned long)ent[1]);
        }
        if (!c->erro) Conv_U32s(c, base, ent[1] / 4);
    } else {
        n = Conv_Tabela(c, base, fim, ent, max);
    }
    /* No modelo completo a entrada n é o último lábio: no modo tolerante, labios_modelo deixa cru cada lábio que
       começa fora do arquivo, como os outros cabeçalhos ausentes. */
    if (!c->erro && ent[n] > tam && !(c->tolerante && max == 0xFC && n == 0xFC)) {
        Conv_Erro(c, "slot: início fora do arquivo");
    }
    /* No file[2], o último limite pode ser antigo. Todos os inícios
       anteriores cabem; só o pacote final recebe o fim físico local.
       A palavra original já foi convertida e continua preservada. */
    if (!c->erro && max == 6 && fim > tam) ent[n + 1] = (conv_u32)tam;
    /* O file[2] pode ter a última câmera nos bytes após o fim declarado.
       Seu chamador marca a cauda depois de seguir os campos consumidos. */
    if (!c->erro && fim < tam && max != 6) Conv_Bytes(c, base + fim, tam - fim);
    return n;
}

/* §4.2.1: pacote DMA/VIF (etiqueta ret, fluxo, etiqueta end de 16 Conv_BytesEntrada): toda palavra u32. Devolve o fim. */
static conv_ofs pacote_vif(ConvCtx *c, conv_ofs ofs, conv_ofs fim, int malha) {
    conv_u32 tag = Conv_Ler32(c, ofs), qwc;
    conv_ofs fimpac;
    int end = 0;
    if (c->erro) {
        return ofs;
    }
    qwc = tag & 0xFFFF;
    if (((tag >> 28) & 7) != 6) {
        Conv_Erro(c, "pacote VIF em 0x%lX: etiqueta DMA 0x%08lX não é ret", (unsigned long)ofs, (unsigned long)tag);
        return ofs;
    }
    fimpac = ofs + 16 + (conv_ofs)qwc * 16;
    if (fimpac + 16 <= fim) {
        end = Conv_Ler32(c, fimpac) == 0x70000000u;
        /* Nas malhas, o rebase procura uma palavra end, sem exigir que
           seja a primeira do quadword após ret/QWC. NOP e MSCNT podem
           precedê-la; o fim do registro e o QWC continuam os mesmos. */
        if (!end && malha) {
            conv_u32 k, achou = 0;
            end = 1;
            for (k = 0; k < 4; k++) {
                conv_u32 v = Conv_Ler32(c, fimpac + k * 4);
                if (!achou && v == 0x70000000u) achou = 1;
                else if (v != 0 && (achou || v != 0x17000000u)) end = 0;
            }
            if (!achou) end = 0;
        }
    }
    if (!end && malha && c->tolerante && !c->erro) {
        /* Modo tolerante (carga híbrida): o fluxo continua depois do QWC da etiqueta ret e o END vem adiante, num
           quadword alinhado (END e três palavras nulas). MdlTex_RebaseChain lê palavra a palavra até a primeira palavra
           END, e o DMA devolve o controle no QWC: tudo até o rodapé é u32, como no PS2. Quem chama confere que o rodapé
           fecha com o próximo registro (a malha do modelo), então o desvio não aceita um END qualquer. */
        conv_ofs q;
        for (q = fimpac; q + 16 <= fim; q += 16) {
            if (Conv_Ler32(c, q) == 0x70000000u && Conv_Ler32(c, q + 4) == 0 && Conv_Ler32(c, q + 8) == 0 &&
                Conv_Ler32(c, q + 12) == 0) {
                if (Conv_Cru(c, "pacote VIF sem a etiqueta end", ofs, 0, 0, 1)) {
                    Conv_U32s(c, ofs, (q + 16 - ofs) / 4);
                    return c->erro ? ofs : q + 16;
                }
                break;
            }
        }
    }
    if (!end) {
        Conv_Erro(c, "pacote VIF em 0x%lX: sem a etiqueta end em 0x%lX", (unsigned long)ofs, (unsigned long)fimpac);
        return ofs;
    }
    Conv_U32s(c, ofs, (fimpac + 16 - ofs) / 4);
    return fimpac + 16;
}

conv_ofs Conv_PacoteVif(ConvCtx *c, conv_ofs ofs, conv_ofs fim) {
    return pacote_vif(c, ofs, fim, 0);
}

/* MdlTex_RebaseChain procura a palavra END, não uma etiqueta alinhada.
   O B14 guarda zeros ou MSCNT antes dela, no mesmo rodapé de 16.
   O fluxo da DMA continua limitado por qwc, sem aumentar seu tamanho.
   As malhas das dublagens BT3 seguem a mesma regra (o mesmo rebase). */
static conv_ofs pacote_vif_bt4(ConvCtx *c, conv_ofs ofs, conv_ofs fim) {
    return pacote_vif(c, ofs, fim, 1);
}

/* §4.4: pacote de pixels ou de paleta: cabeçalho de 0x60 e fim de 0x20 em palavras u32 (os valores de 64 bits
   ficam como duas palavras, a baixa primeiro, como no fluxo VIF: decisão 12), a imagem em bytes. */
void Conv_PacoteImagem(ConvCtx *c, conv_ofs ofs, conv_ofs tam) {
    if (Conv_Marca(c, ofs) != CONV_LIVRE) {
        return; /* outro registro aponta para o mesmo pacote */
    }
    if (tam < 0x80 || tam % 16 != 0 || !Conv_Cabe(c, ofs, tam, "pacote de imagem")) {
        Conv_Erro(c, "pacote de imagem em 0x%lX: tamanho 0x%lX", (unsigned long)ofs, (unsigned long)tam);
        return;
    }
    if ((Conv_Ler32(c, ofs + 12) & 0xFFFF) != tam / 16 - 1) {
        Conv_Erro(c, "pacote de imagem em 0x%lX: DIRECT não cobre o pacote", (unsigned long)ofs);
        return;
    }
    Conv_U32s(c, ofs, 0x60 / 4);
    Conv_Bytes(c, ofs + 0x60, tam - 0x80);
    Conv_U32s(c, ofs + tam - 0x20, 0x20 / 4);
}

/* Modo tolerante, só nos arquivos de textura de personagem (c->tex_modo): 1 se o pacote de imagem de `ofs` palavras
   (a partir de base) e `tam` bytes é o que Conv_PacoteImagem aceita (tamanho em quadwords, cabe no arquivo, DIRECT que
   cobre o pacote), olhando os bytes ainda little-endian; pacote já marcado por outro registro conta como bom. */
static int imagem_boa(ConvCtx *c, conv_ofs base, conv_u32 ofs, conv_u32 tam) {
    conv_ofs p;
    if (base > c->tam || ofs > (c->tam - base) / 4) return 0;
    p = base + (conv_ofs)ofs * 4;
    if (tam < 0x80 || tam % 16 != 0 || tam > c->tam - p) return 0;
    if (Conv_Marca(c, p) != CONV_LIVRE) return 1;
    return (Conv_Ler32(c, p + 12) & 0xFFFF) == tam / 16 - 1;
}

static void poe32(ConvCtx *c, conv_ofs o, conv_u32 v) {
    c->buf[o] = (conv_u8)v;
    c->buf[o + 1] = (conv_u8)(v >> 8);
    c->buf[o + 2] = (conv_u8)(v >> 16);
    c->buf[o + 3] = (conv_u8)(v >> 24);
}

/* Registro de textura cujo pacote de imagem (pixels ou paleta) não fecha: o arquivo de textura foi cortado e o ponteiro
   do registro cai em dados de outra entrada (os olhos do quadro 2 sobre o parâmetro e a lista de golpes; as imagens 1 e
   2 de um conjunto de efeitos sobre as entradas seguintes). O PS2 envia esses bytes à GS como se fossem o pacote: imagem
   estragada e nada mais, e o que for da outra entrada continua sendo lido pelo leitor dela. No 360 os mesmos bytes só
   podem ter a largura de um leitor, então o registro deixa de apontar para eles e o envio vira inofensivo:
   - modelo (tex_modo 1): o jogo envia o registro sem guarda de tamanho e grava o alfa na paleta dele
     (BtlObjMdl_CopyTexAlpha), então o ponteiro passa para o pacote de outro registro do mesmo arquivo com o mesmo
     tamanho, que fecha (os olhos do quadro 2 ficam como o quadro 1);
   - pacote de efeitos (tex_modo 2): EftVram_Upload pula a imagem de tamanho 0 ("0: sem imagem"), então deslocamento e
     tamanho viram 0 e nada é enviado.
   Sem doador (modelo) o registro segue a receita estrita e a conversão para, como antes. */
static void tex_tolerante(ConvCtx *c, conv_ofs base, conv_ofs e0, conv_u32 n) {
    conv_u32 i, j, k;
    if (!c->tolerante || c->tex_modo == 0 || c->erro) return;
    for (i = 0; i < n; i++) {
        conv_ofs e = e0 + (conv_ofs)i * 0x40;
        for (k = 0; k < 2; k++) {
            conv_u32 ofs = Conv_Ler32(c, e + k * 4), tam = Conv_Ler32(c, e + 8 + k * 4);
            conv_u32 m;
            int repetido = 0;
            if (c->erro) return;
            if (ofs == 0) continue;
            /* o laço da receita pula o pacote que um registro anterior já converteu, sem olhar o tamanho do seguinte */
            for (m = 0; m < i * 2 + k && !repetido; m++) {
                repetido = Conv_Ler32(c, e0 + (conv_ofs)(m / 2) * 0x40 + (m % 2) * 4) == ofs;
            }
            if (repetido || imagem_boa(c, base, ofs, tam)) continue;
            if (c->tex_modo == 2) {
                if (Conv_Cru(c, "pacote de imagem incoerente de efeito: tamanho 0, nada enviado", e, 0, 0, 1)) {
                    poe32(c, e + k * 4, 0);
                    poe32(c, e + 8 + k * 4, 0);
                }
                continue;
            }
            for (j = 0; j < n; j++) {
                conv_ofs ej = e0 + (conv_ofs)j * 0x40;
                conv_u32 oj, tj;
                if (j == i) continue;
                oj = Conv_Ler32(c, ej + k * 4);
                tj = Conv_Ler32(c, ej + 8 + k * 4);
                if (c->erro) return;
                if (oj != 0 && tj == tam && imagem_boa(c, base, oj, tj)) {
                    if (Conv_Cru(c, "pacote de imagem incoerente: o ponteiro passa para o de outro registro", e, 0, 0, 1)) {
                        poe32(c, e + k * 4, oj);
                    }
                    break;
                }
            }
        }
    }
}

/* §4.4: arquivo de textura (TexFile + TexEntry[count] + pacotes) em [a, b), com os deslocamentos (entOfs, pixOfs,
   clutOfs, em palavras) contados a partir de base. No personagem base = a; no cenário (cenario.md 4.11) a base é o
   início da entrada 1, que contém o TexFile. */
static void texfile_registros(ConvCtx *c, conv_ofs base, conv_ofs a, conv_ofs b, int hud, conv_u32 limite,
                              int cauda) {
    conv_u32 n = Conv_U32(c, a), ent = Conv_U32(c, a + 4), i;
    conv_ofs e0, fim;
    Conv_U32s(c, a + 8, 3); /* 0x08 não determinado (2 x u32 provável), 0x10 ponteiro gravado na carga */
    if (c->erro || n > 256 || ent > (b - base) / 4 || base + ent * 4 < a + 0x14 || base + ent * 4 + n * 0x40 > b) {
        Conv_Erro(c, "texturas em 0x%lX: %lu registros em +0x%lX", (unsigned long)a, (unsigned long)n,
                  (unsigned long)ent * 4);
        return;
    }
    e0 = base + ent * 4;
    fim = e0 + n * 0x40;
    if (limite && limite < n) n = limite;
    tex_tolerante(c, base, e0, n);
    for (i = 0; i < n && !c->erro; i++) {
        conv_ofs e = e0 + i * 0x40;
        conv_u32 pix = Conv_U32(c, e), clut = Conv_U32(c, e + 4);
        conv_u32 ptam = Conv_U32(c, e + 8), ctam = Conv_U32(c, e + 12);
        Conv_U32s(c, e + 0x10, 6);
        if (hud) {
            Conv_U32s(c, e + 0x28, 2); /* folhas do HUD (comuns.md 6.3): s32 mark e s32 */
        } else {
            Conv_Bytes(c, e + 0x28, 8);
        }
        Conv_U64(c, e + 0x30); /* tex0: campo u64 de struct */
        Conv_U32s(c, e + 0x38, 2);
        if (pix != 0) {
            Conv_PacoteImagem(c, base + pix * 4, ptam);
            if (base + pix * 4 + ptam > fim) fim = base + pix * 4 + ptam;
        }
        if (clut != 0) {
            Conv_PacoteImagem(c, base + clut * 4, ctam);
            if (base + clut * 4 + ctam > fim) fim = base + clut * 4 + ctam;
        }
    }
    /* Só file[0]: Res_RelocateOffsets e TexFile_UploadAll seguem count,
       entOfs e os pares ofs/size. Nenhum deles percorre a cauda após o
       último pacote. As lacunas anteriores continuam exigindo zeros. */
    if (cauda && !c->erro) {
        if (fim > b) Conv_Erro(c, "texturas: pacote fora da entrada");
        else Conv_Bytes(c, fim, b - fim);
    }
}

static void texfile(ConvCtx *c, conv_ofs base, conv_ofs a, conv_ofs b, int hud, int cauda) {
    texfile_registros(c, base, a, b, hud, 0, cauda);
    Conv_Zeros(c, a, b, "texturas");
}

void Conv_TexFileRegistros(ConvCtx *c, conv_ofs base, conv_ofs a, conv_ofs b, int hud) {
    texfile_registros(c, base, a, b, hud, 0, 0);
}

void Conv_TexFileEm(ConvCtx *c, conv_ofs base, conv_ofs a, conv_ofs b, int hud) {
    texfile(c, base, a, b, hud, 0);
}

/* B14: Res_RelocateOffsets (SLUS 0x10A028..0x10A0A8) lê count, entOfs e os
   count registros; TexFile_Upload* (0x10A178..0x10A5A0), EftTexSet_Load*
   (0x1AE148..0x1AE4B8) e BtlObjMdl_CopyTexAlpha (0x24E910..0x24E9C8) param
   em count e seguem pix/clut com os tamanhos, palavra a palavra iguais ao
   BT3. ObjDraw_UploadTextures para em count (0x110944) e InitAlphaSlots só
   troca a origem da tabela (0x113214). Pacotes antigos que nenhum registro
   aponta ficam como bytes. */
void Conv_TexFileBT4(ConvCtx *c, conv_ofs a, conv_ofs b) {
    Conv_TexFileRegistros(c, a, a, b, 0);
    if (!c->erro) Conv_RestoBytes(c, a, b);
}

/* Alguns modelos B14 contam o primeiro pacote DMA como mais um registro.
   Res_RelocateOffsets (0x10A028..0x10A0A8) só lê pixOfs/clutOfs desse
   registro, ambos zero, sem escrever os ponteiros. InitAlphaSlots e
   ObjDraw_UploadTextures usam texFirst/texCount do modelo; o último
   registro não pertence a esse intervalo. UploadRange testa clutOfs=0
   antes de ler qualquer outro campo. Não ler o suposto tex0 como u64:
   essa posição é parte do cabeçalho DMA, de palavras u32. */
static void texturas_modelo_bt4(ConvCtx *c, conv_ofs a, conv_ofs b, conv_ofs modelo) {
    conv_u32 n = Conv_Ler32(c, a), ofs = Conv_Ler32(c, a + 4);
    conv_ofs ultimo;
    if (n > 1 && n <= 256 && ofs <= (b - a) / 4 &&
        (conv_ofs)n * 0x40 <= b - a - (conv_ofs)ofs * 4) {
        ultimo = a + (conv_ofs)ofs * 4 + (n - 1) * 0x40;
        if (Conv_Ler32(c, ultimo) == 0 && Conv_Ler32(c, ultimo + 4) == 0 &&
            Conv_Ler32(c, ultimo + 8) == 0 &&
            Conv_Ler32(c, a + (conv_ofs)ofs * 4) == (ultimo - a) / 4) {
            if (!Conv_Cabe(c, modelo, 0x55, "intervalo de texturas do modelo B14")) return;
            if ((conv_u32)c->buf[modelo + 0x4E] + c->buf[modelo + 0x4F] > n - 1 ||
                c->buf[modelo + 0x4C] >= n - 1) {
                Conv_Erro(c, "texturas B14: registro sobreposto pertence ao intervalo vivo do modelo");
                return;
            }
            texfile_registros(c, a, a, b, 0, n - 1, 0);
            if (!c->erro) Conv_RestoBytes(c, a, b);
            return;
        }
    }
    Conv_TexFileBT4(c, a, b);
}

/* §4.4: arquivo de textura com a base no próprio TexFile */
void Conv_TexFile(ConvCtx *c, conv_ofs a, conv_ofs b, int hud) {
    Conv_TexFileEm(c, a, a, b, hud);
}

/* o que sobrou sem marca em [a, b) fica como está (Conv_BytesEntrada), sem exigir zero: só para trechos que o código nunca lê */
void Conv_RestoBytes(ConvCtx *c, conv_ofs a, conv_ofs b) {
    conv_ofs p;
    for (p = a; p < b && !c->erro; p++) {
        if (Conv_Marca(c, p) == CONV_LIVRE) {
            Conv_Bytes(c, p, 1);
        }
    }
}

/* ------------------------------------------------------------------ file[0] */

/* §4.1, §4.2: o modelo (cabeçalho, malhas com pacotes VIF, costura) */
static void modelo_versao(ConvCtx *c, conv_ofs a, conv_ofs b, int bt4) {
    conv_ofs r, fimregs = b;
    conv_u32 malhas, costura;
    if (bt4 && b - a < 0x74) {
        Conv_Erro(c, "modelo B14: cabeçalho menor que 0x74");
        return;
    }
    Conv_Bytes(c, a, 0xC);
    Conv_U32s(c, a + 0x0C, 7);  /* flags, fadeNear, fadeFar, size[4] */
    Conv_U32(c, a + 0x28);      /* alphaRow */
    Conv_Bytes(c, a + 0x2C, 0x2C); /* alpha por material, 0x3C não determinado, índices de textura (u8) */
    Conv_U32s(c, a + 0x58, 5);  /* tbp, cbp, cbp2, tbp2, unk68 */
    malhas = Conv_U32(c, a + 0x6C);
    costura = Conv_U32(c, a + 0x70);
    if (bt4 && (malhas % 16 != 0 || malhas > b - a || b - a - malhas < 0x40 ||
        (costura && (costura % 16 != 0 || costura > b - a || b - a - costura < 16)))) {
        Conv_Erro(c, "modelo B14: malhas ou costura fora da seção ou desalinhadas");
        return;
    }
    if (c->erro || malhas < 0x74 || a + malhas >= b) {
        Conv_Erro(c, "modelo em 0x%lX: malhas em +0x%lX", (unsigned long)a, (unsigned long)malhas);
        return;
    }
    if (bt4 && malhas >= 0x78) {
        /* (13/11/2026) o B14 guarda em +0x74 a altura do esqueleto (f32), que o retarget do mod Tag Team lê
           (src/battle/bobj_a.c, retarget_height); o BT3 não lê nada nesta faixa */
        Conv_U32(c, a + 0x74);
        Conv_Bytes(c, a + 0x78, malhas - 0x78);
    } else {
        Conv_Bytes(c, a + 0x74, malhas - 0x74);
    }
    for (r = a + malhas; !c->erro;) {
        conv_u32 prox, ultimo, ligado;
        if (bt4 && (r > b || b - r < 0x40)) {
            Conv_Erro(c, "modelo B14: cabeçalho da malha fora da seção");
            break;
        }
        prox = Conv_U32(c, r);
        Conv_U16(c, r + 4);
        ultimo = Conv_U16(c, r + 6);
        ligado = Conv_U16(c, r + 8);
        Conv_U16s(c, r + 0x0A, 3);
        Conv_U32s(c, r + 0x10, 12);
        if (bt4 && !ultimo && (prox < 0x40 || prox % 16 != 0 || prox > b - r || b - r - prox < 0x40)) {
            Conv_Erro(c, "modelo B14: next da malha fora da seção ou sem avanço");
            break;
        }
        if (bt4 && ligado && (prox < 0x80 || prox % 16 != 0 || prox > b - r)) {
            Conv_Erro(c, "modelo B14: pacote da malha fora da seção");
            break;
        }
        if (ligado) {
            Conv_U32s(c, r + 0x40, 8);
            if (pacote_vif(c, r + 0x60, b, 1) != r + prox) {
                Conv_Erro(c, "malha em 0x%lX: next 0x%lX não fecha com o pacote", (unsigned long)r, (unsigned long)prox);
            }
        } else if (bt4 && !ultimo) {
            /* SLUS B14 0x1149A0..0x114A18: enabled=0 pula o fluxo e
               avança por next. O espaço após o cabeçalho não é lido. */
            Conv_Bytes(c, r + 0x40, prox - 0x40);
        } else if (prox != 0x40 && !ultimo) {
            Conv_Erro(c, "malha sem desenho em 0x%lX com next 0x%lX", (unsigned long)r, (unsigned long)prox);
        }
        if (ultimo) {
            fimregs = r + (bt4 && ligado ? prox : 0x40);
            break;
        }
        r += prox;
        if (r + 0x40 > b) {
            Conv_Erro(c, "malhas passam do fim do modelo em 0x%lX", (unsigned long)r);
        }
    }
    if (costura != 0 && !c->erro) {
        /* §4.2.2: ObjSeamSec, ObjSeamVtx[vtxCount] (0x70), ObjSeamTri[triCount] (0x20); deslocamentos a partir de a */
        conv_ofs s = a + costura;
        conv_u32 nv, nt, ov, ot, i;
        int fora;
        if (bt4) {
            if (s < fimregs) {
                Conv_Erro(c, "modelo B14: costura sobrepõe as malhas");
                return;
            }
            nv = Conv_U32(c, s);
            nt = Conv_U32(c, s + 4);
            ov = Conv_U32(c, s + 8);
            ot = Conv_U32(c, s + 12);
            if ((nv && (ov < costura + 16 || ov % 16 != 0 || ov > b - a || nv > (b - a - ov) / 0x70)) ||
                (nt && (ot < costura + 16 || ot % 16 != 0 || ot > b - a || nt > (b - a - ot) / 0x20))) {
                Conv_Erro(c, "modelo B14: vértices ou triângulos fora da costura");
                return;
            }
            fora = a + ov + nv * 0x70 > b || a + ot + nt * 0x20 > b;
        } else {
            /* ObjSeam_Transform/Draw somam seamOfs ao modelo, sem percorrer a lacuna.
               Ela pode existir, mas nunca sobrepor os registros nem sair da entrada. */
            if (costura > b - a || s < fimregs || costura % 16 || b - s < 16) {
                Conv_Erro(c, "costura com início inválido ou sobreposto às malhas");
                return;
            }
            nv = Conv_U32(c, s); nt = Conv_U32(c, s + 4);
            ov = Conv_U32(c, s + 8); ot = Conv_U32(c, s + 12);
            fora = ov > b - a || ot > b - a || nv > (b - a - ov) / 0x70 || nt > (b - a - ot) / 0x20;
        }
        if (!c->erro && fora) {
            Conv_Erro(c, "costura em 0x%lX fora do modelo", (unsigned long)s);
        }
        if (bt4 && nv && nt && ov < ot + nt * 0x20 && ot < ov + nv * 0x70) {
            Conv_Erro(c, "modelo B14: tabelas da costura sobrepostas");
            return;
        }
        for (i = 0; i < nv && !c->erro; i++) {
            Conv_U32s(c, a + ov + i * 0x70, 0x70 / 4); /* f32, s32 e quadwords de 4 x 32 bits */
        }
        for (i = 0; i < nt && !c->erro; i++) {
            conv_ofs t = a + ot + i * 0x20;
            if (bt4 && (Conv_Ler32(c, t) >= nv || Conv_Ler32(c, t + 4) >= nv || Conv_Ler32(c, t + 8) >= nv)) {
                Conv_Erro(c, "modelo B14: triângulo da costura aponta fora dos vértices");
                break;
            }
            Conv_U32s(c, t, 4);
            Conv_U64(c, t + 0x10); /* TEX0 lido como u64 inteiro aqui (gfxm_d_c.c) */
            Conv_U64(c, t + 0x18);
        }
        if (bt4 && !c->erro) {
            /* ObjSeam_Transform, SLUS B14 0x1101F4..0x11020C: a seção
               vem de seamOfs; nenhum leitor percorre o vão após last. */
            Conv_Bytes(c, fimregs, s - fimregs);
            /* SLUS B14 0x11022C..0x11027C e 0x110450..0x1105B4:
               percorre nv registros de 0x70 e nt triângulos de 0x20.
               Os índices acima limitam também as leituras indiretas.
               Só o complemento dessas tabelas fica como bytes. */
            Conv_RestoBytes(c, s + 16, b);
        } else if (!c->erro) {
            /* BT3: a costura começa onde o último registro de malha termina nos 73 modelos da USA; as dublagens
               deixam uma lacuna sem leitor antes dela. */
            Conv_Bytes(c, fimregs, s - fimregs);
            /* Costura vazia com os quatro campos zero: Draw ainda lê os TEX0
               em modelo+0x10/0x18, sobre os u32 do cabeçalho já convertidos.
               O leitor big-endian recompõe esses dois valores por palavras.
               Nenhum vértice, triângulo ou byte da cauda é percorrido. */
            if (nv == 0 && nt == 0 && ov == 0 && ot == 0) Conv_RestoBytes(c, fimregs, b);
        }
    } else {
        /* sem costura: os 0x40 bytes depois do último registro têm palavras não nulas que ninguém lê */
        Conv_RestoBytes(c, fimregs, b);
    }
    Conv_Zeros(c, a, b, "modelo");
}

static void modelo(ConvCtx *c, conv_ofs a, conv_ofs b) {
    modelo_versao(c, a, b, 0);
}

static void modelo_bt4(ConvCtx *c, conv_ofs a, conv_ofs b) {
    modelo_versao(c, a, b, 1);
}

/* §4.3: volumes do corpo */
static void corpo(ConvCtx *c, conv_ofs a, conv_ofs b) {
    conv_ofs p;
    Conv_U32s(c, a, 2);
    Conv_Bytes(c, a + 8, 8); /* não determinado */
    for (p = a + 0x10; !c->erro; p += 0x1D0) {
        conv_u32 fl;
        if (p + 0x1D0 > b) {
            Conv_Erro(c, "corpo em 0x%lX: parte em 0x%lX passa do fim", (unsigned long)a, (unsigned long)p);
            break;
        }
        fl = Conv_U32(c, p);
        Conv_U32s(c, p + 4, 12);          /* node, 2 ponteiros gravados, offset[4], center[4], raio */
        Conv_Bytes(c, p + 0x34, 12);      /* não determinado */
        Conv_U32s(c, p + 0x40, 0x190 / 4); /* caixa orientada: tudo f32 */
        if (fl & 1) {
            break;
        }
    }
    Conv_Zeros(c, a, b, "corpo");
}

/* §5.2 */
static void param(ConvCtx *c, conv_ofs a, conv_ofs b) {
    Conv_U16(c, a);
    Conv_Bytes(c, a + 2, 2);
    Conv_U32s(c, a + 0x04, 21);
    Conv_Bytes(c, a + 0x58, 4);
    Conv_U32s(c, a + 0x5C, 5);
    Conv_U16s(c, a + 0x70, 2);
    Conv_U32s(c, a + 0x74, 3);
    Conv_U16s(c, a + 0x80, 2);
    Conv_Bytes(c, a + 0x84, 0x44);
    Conv_U32(c, a + 0xC8);
    Conv_Zeros(c, a, b, "parâmetros");
}

/* §5.3: tamanho / 0x30 registros */
static void golpes(ConvCtx *c, conv_ofs a, conv_ofs b) {
    conv_ofs r;
    for (r = a; r + 0x30 <= b && !c->erro; r += 0x30) {
        Conv_U32(c, r);
        Conv_U16s(c, r + 4, 7);
        Conv_Bytes(c, r + 0x12, 0x1E);
    }
    Conv_Zeros(c, a, b, "golpes");
}

/* §5.4: 13 registros de 0x34 */
static void rajadas(ConvCtx *c, conv_ofs a, conv_ofs b) {
    conv_ofs r;
    if (a + 13 * 0x34 > b) {
        Conv_Erro(c, "rajadas em 0x%lX: entrada curta", (unsigned long)a);
        return;
    }
    for (r = a; r < a + 13 * 0x34 && !c->erro; r += 0x34) {
        Conv_U16(c, r);
        Conv_Bytes(c, r + 2, 2);
        Conv_U32s(c, r + 4, 8);
        Conv_Bytes(c, r + 0x24, 4);
        Conv_U32s(c, r + 0x28, 2);
        Conv_Bytes(c, r + 0x30, 4);
    }
    Conv_Zeros(c, a, b, "rajadas");
}

/* §5.7 */
static void cadeias(ConvCtx *c, conv_ofs a, conv_ofs b) {
    Conv_Bytes(c, a + 0x000, 0x10);
    Conv_U32s(c, a + 0x010, 48);
    Conv_Bytes(c, a + 0x0D0, 0x10);
    Conv_U16s(c, a + 0x0E0, 16);
    Conv_Bytes(c, a + 0x100, 0x10);
    Conv_U32s(c, a + 0x110, 32);
    Conv_Bytes(c, a + 0x190, 0x10);
    Conv_U16s(c, a + 0x1A0, 16);
    Conv_Bytes(c, a + 0x1C0, 0x10);
    Conv_U32s(c, a + 0x1D0, 32);
    Conv_Bytes(c, a + 0x250, 0x10);
    Conv_U32s(c, a + 0x260, 32);
    Conv_Bytes(c, a + 0x2E0, 0x20);
    Conv_U32s(c, a + 0x300, 16);
    Conv_Bytes(c, a + 0x340, 0x15);
    Conv_Zeros(c, a, b, "cadeias");
}

/* B14: BtlParam_GetType (SLUS_219.78, 0x20E5F0..0x20E5F4)
   lê s8[4] em 0x355, após os limites da cabeça. */
static void cadeias_bt4(ConvCtx *c, conv_ofs a, conv_ofs b) {
    if (b - a < 0x359) {
        Conv_Erro(c, "cadeias B14: entrada menor que 0x359");
        return;
    }
    cadeias(c, a, a + 0x355);
    Conv_Bytes(c, a + 0x355, 4);
    Conv_Zeros(c, a + 0x359, b, "cadeias B14");
}

/* §5.8 */
static void tecnicas_versao(ConvCtx *c, conv_ofs a, conv_ofs b, int bt4) {
    Conv_U32s(c, a + 0x000, 6);
    Conv_U16s(c, a + 0x018, 6);
    Conv_U32s(c, a + 0x024, 27);
    Conv_Bytes(c, a + 0x090, 0x44);
    Conv_U32s(c, a + 0x0D4, 24);
    Conv_Bytes(c, a + 0x134, 0x38);
    Conv_U32s(c, a + 0x16C, 39);
    if (bt4) {
        Conv_Bytes(c, a + 0x208, 12); /* trajes: u8[3][4] */
    } else {
        Conv_U16s(c, a + 0x208, 6);
    }
    Conv_U32s(c, a + 0x214, 3);
    Conv_Bytes(c, a + 0x220, 0x0C);
    Conv_U32s(c, a + 0x22C, 6);
    if (bt4) {
        Conv_U16s(c, a + 0x244, 12); /* parceiros: s16[4][3] */
    }
    Conv_Zeros(c, a, b, "técnicas");
}

static void tecnicas(ConvCtx *c, conv_ofs a, conv_ofs b) {
    tecnicas_versao(c, a, b, 0);
}

/* §5.9 */
static void habilidades(ConvCtx *c, conv_ofs a, conv_ofs b) {
    Conv_U32s(c, a + 0x00, 4);
    Conv_U16s(c, a + 0x10, 4);
    Conv_U32s(c, a + 0x18, 8);
    Conv_Bytes(c, a + 0x38, 0x3C);
    Conv_U32s(c, a + 0x74, 8);
    Conv_Bytes(c, a + 0x94, 0x0C);
    Conv_U32s(c, a + 0xA0, 10);
    Conv_Zeros(c, a, b, "habilidades");
}

/* §5.11: tamanho / 0x24 registros */
void Conv_Cortes(ConvCtx *c, conv_ofs a, conv_ofs b) {
    conv_ofs r;
    for (r = a; r + 0x24 <= b && !c->erro; r += 0x24) {
        Conv_Bytes(c, r, 4);
        Conv_U32s(c, r + 4, 7);
        Conv_U16s(c, r + 0x20, 2);
    }
    Conv_Zeros(c, a, b, "cortes de câmera");
}

/* MODO TESTE (so a receita bt4_personagem_efeitos_teste liga): canal de camera cuja contagem declarada de chaves passa
   do fim do bloco converte apenas as chaves completas que cabem. Sem prova de equivalencia com o leitor do jogo:
   decisao pendente do Lucas. Fora do modo teste nada muda. */
static int sTesteCameraBT4 = 0;

/* Chaves de um canal de camera: converte so as palavras ainda livres. O array declarado de um canal pode invadir o do
   canal seguinte (a contagem declarada e o maximo, nao o numero de chaves reais: na 02209 do BT4 o canal 1 declara 158
   chaves e tem 156, e as 2 ultimas sao as 2 primeiras do canal 4). Pular o array inteiro quando o primeiro byte ja
   estava marcado deixava o resto do array sem trocar: o canal 2 inteiro da 02209 saia little-endian e a camera ia para
   -3e19, de onde o traçado de colisao caia no console (pendencia 33). Palavra ja marcada como u32 = convertida pelo
   canal vizinho; qualquer outra marca e conflito de verdade. */
static void camera_chaves(ConvCtx *c, conv_ofs ini, conv_ofs palavras) {
    conv_ofs w;
    if (!Conv_Cabe(c, ini, palavras * 4, "chaves de camera")) {
        return;
    }
    for (w = 0; w < palavras && !c->erro; w++) {
        conv_u8 m = Conv_Marca(c, ini + w * 4);
        if (m == CONV_LIVRE) {
            Conv_U32(c, ini + w * 4);
        } else if (!c->bits && m != 4) {
            Conv_Erro(c, "chave de camera em 0x%lX ja marcada como %u", (unsigned long)(ini + w * 4), (unsigned)m);
        }
    }
}

/* §5.12, §6.5: animação de câmera (deslocamentos a partir de a) */
void Conv_Camera(ConvCtx *c, conv_ofs a, conv_ofs b) {
    conv_u32 canais, n, pose, i;
    if (b < a || b - a < 0x24) {
        Conv_Erro(c, "câmera em 0x%lX: cabeçalho curto", (unsigned long)a);
        return;
    }
    Conv_Bytes(c, a, 4); /* assinatura */
    Conv_U32(c, a + 4);
    canais = Conv_U32(c, a + 8);
    n = Conv_U32(c, a + 12);
    Conv_U32s(c, a + 0x10, 2);
    pose = Conv_U32(c, a + 0x18);
    Conv_U32s(c, a + 0x1C, 2);
    if (c->erro || n > 64 || canais > b - a || n > (b - a - canais) / 0x10 ||
        pose > b - a || b - a - pose < 0x20) {
        Conv_Erro(c, "câmera em 0x%lX: %lu canais em +0x%lX", (unsigned long)a, (unsigned long)n, (unsigned long)canais);
        return;
    }
    Conv_U32s(c, a + pose, 8);
    for (i = 0; i < n && !c->erro; i++) {
        conv_ofs ch = a + canais + i * 0x10;
        conv_u32 chaves, k;
        Conv_U32(c, ch);
        chaves = Conv_U32(c, ch + 4);
        k = Conv_U32(c, ch + 8);
        Conv_U32(c, ch + 12);
        if (sTesteCameraBT4 && k <= 4096 && a + chaves <= b && a + chaves + k * 0x20 > b) {
            /* modo teste: so as chaves completas que cabem no bloco; a contagem declarada nao muda */
            conv_u32 kfis = (conv_u32)((b - (a + chaves)) / 0x20);
            camera_chaves(c, a + chaves, kfis * 8);
            continue;
        }
        /* DemoCam_EvalAnim lê flags/time/value, com passo 0x20. Os últimos
           0x14 bytes da última chave não têm leitor e podem faltar (a forma de um arquivo truncado). */
        if (k > 4096 || chaves > b - a || (k != 0 &&
            (b - a - chaves < 12 || k - 1 > (b - a - chaves - 12) / 0x20))) {
            Conv_Erro(c, "câmera em 0x%lX: canal %lu com %lu chaves", (unsigned long)a, (unsigned long)i, (unsigned long)k);
            break;
        }
        if (k != 0) {
            if (k <= (b - a - chaves) / 0x20) {
                camera_chaves(c, a + chaves, k * 8); /* flags, tempo, valor e 0x14 bytes de palavras não lidas */
            } else if (Conv_Marca(c, a + chaves) == CONV_LIVRE) {
                /* Última chave curta: só de ISO modificada; a mesma receita do conversor das dublagens. */
                conv_ofs fim = a + chaves + (k - 1) * 0x20 + 12;
                Conv_U32s(c, a + chaves, (k - 1) * 8 + 3);
                Conv_Bytes(c, fim, b - fim);
            }
        }
    }
    Conv_RestoBytes(c, a, b); /* o bloco unk1C (nunca lido; version 0) e o alinhamento ficam como estão */
}

/* §5.13: texto u16 */
void Conv_Texto(ConvCtx *c, conv_ofs a, conv_ofs b) {
    if ((b - a) % 2 != 0) {
        Conv_Erro(c, "texto em 0x%lX: tamanho ímpar", (unsigned long)a);
        return;
    }
    Conv_U16s(c, a, (b - a) / 2);
}

/* §6.6: faixa de lábio */
void Conv_Labio(ConvCtx *c, conv_ofs a, conv_ofs b) {
    conv_u32 n;
    if (b - a < 0x10) {
        Conv_Erro(c, "lábio em 0x%lX: cabeçalho curto", (unsigned long)a);
        return;
    }
    Conv_Bytes(c, a, 8);
    n = Conv_U16(c, a + 8);
    if (!c->erro && n > (b - a - 0x10) / 4) {
        Conv_Erro(c, "lábio em 0x%lX: %lu chaves", (unsigned long)a, (unsigned long)n);
        return;
    }
    /* BtlObj_SetSubState lê keys[count-1].frame inclusive com count zero:
       nesse caso a leitura u16 fica no cabeçalho, em +0x0C. StepLipData
       não percorre chaves e volta ao repouso. Não mover assinaturas de mods. */
    if (n == 0) {
        Conv_U16(c, a + 0x0C);
    }
    Conv_U16s(c, a + 0x10, n * 2);
    Conv_RestoBytes(c, a, b); /* só count e as chaves têm leitor; o resto pode não ser zero */
}

/* Modo tolerante (carga híbrida): um lábio cujo cabeçalho ou chaves passam do fim da área (o arquivo truncado, ou
   índices que não apontam para um LIPS e leem uma contagem absurda) fica parcial. Os únicos leitores são
   BtlObj_SetSubState (count e keys[count-1].frame) e BObjFace_StepLipData (as chaves), todos u16: cada campo u16
   que cabe inteiro na área é trocado como nos outros lábios, e o que falta o leitor lê depois do fim, no resto do
   buffer, como no PS2. No arquivo só ficam crus os bytes que o lábio declara depois do sentinela (a cauda que
   tabela_slot preserva), e só se forem nulos (iguais nas duas ordens); senão a receita estrita recusa. */
typedef struct LabiosCrus { conv_ofs primeiro, baixo, alto; conv_u32 n; int impar; } LabiosCrus;

static int labio_parcial(ConvCtx *c, LabiosCrus *r, conv_ofs a, conv_ofs e, conv_ofs fim, conv_ofs fimarq) {
    conv_ofs p, x = a > fim ? a : fim;
    if (!c->tolerante) return 0;
    for (p = x; p < e && p < fimarq; p++) {
        if (c->buf[p] != 0) return 0;
    }
    if (!r->n || a < r->primeiro) r->primeiro = a;
    if (!r->n || x < r->baixo) r->baixo = x;
    if (!r->n || e > r->alto) r->alto = e;
    if (fim > a + 8 && fim < e && (fim - a) % 2) r->impar = 1;
    r->n++;
    return 1;
}

static void labios_crus(ConvCtx *c, const char *tipo, const LabiosCrus *r, conv_ofs fimarq) {
    conv_ofs cru, fora;
    if (!r->n) return;
    cru = (r->alto < fimarq ? r->alto : fimarq) > r->baixo ? (r->alto < fimarq ? r->alto : fimarq) - r->baixo : 0;
    fora = r->alto > fimarq ? r->alto - (r->baixo > fimarq ? r->baixo : fimarq) : 0;
    if (!Conv_Cru(c, tipo, r->primeiro, cru + (conv_ofs)r->impar, fora, r->n)) {
        Conv_Erro(c, "%s: tipos de pedaço cru demais", tipo);
    }
}

/* BObjFile_GetEntry usa o índice seguinte só para reconhecer NULL. As chaves
   podem atravessar outro início de lábio no mesmo arquivo. Guardar todas as
   contagens cruas antes de trocar campos compartilhados, todos u16 alinhados.
   O leitor arredonda cada início para baixo a quatro bytes, sem mudar o índice.
   Nenhum campo pode sair da área de lábios delimitada pelo arquivo. */
static void labios_modelo(ConvCtx *c, conv_ofs base, conv_ofs tam, const conv_u32 *ent) {
    conv_u16 contagens[200];
    conv_u8 parcial[200]; /* modo tolerante: o lábio passa do fim da área (labio_parcial) */
    LabiosCrus semcab, chaves;
    conv_u32 i, j;
    conv_ofs inicio = base + ent[53], fim = base + ent[253], p;
    if (ent[253] > tam) fim = base + tam;
    for (p = inicio; p < fim && !c->erro; p++) {
        if (Conv_Marca(c, p) != CONV_LIVRE) {
            Conv_Erro(c, "lábios sobrepostos a outro recurso em 0x%lX", (unsigned long)p);
        }
    }
    memset(parcial, 0, sizeof(parcial));
    memset(&semcab, 0, sizeof(semcab));
    memset(&chaves, 0, sizeof(chaves));
    for (i = 53; i <= 252 && !c->erro; i++) {
        conv_ofs a = base + (ent[i] & ~3u);
        if (ent[i] == ent[i + 1]) continue;
        if (a > fim || fim - a < 16) {
            contagens[i - 53] = a <= fim && fim - a >= 10 ? Conv_Ler16(c, a + 8) : 0;
            if (labio_parcial(c, &semcab, a, a + 16 + (conv_ofs)contagens[i - 53] * 4, fim, base + tam)) {
                parcial[i - 53] = 1;
                continue;
            }
            Conv_Erro(c, "lábio em 0x%lX: cabeçalho curto", (unsigned long)a);
            break;
        }
        contagens[i - 53] = Conv_Ler16(c, a + 8);
        if (!c->erro && contagens[i - 53] > (fim - a - 16) / 4) {
            if (labio_parcial(c, &chaves, a, a + 16 + (conv_ofs)contagens[i - 53] * 4, fim, base + tam)) {
                parcial[i - 53] = 1;
            } else {
                Conv_Erro(c, "lábio em 0x%lX: %lu chaves fora da área de lábios", (unsigned long)a,
                          (unsigned long)contagens[i - 53]);
            }
        }
        Conv_Onde(c, "entrada %lu", (unsigned long)i);
    }
    if (!c->erro) labios_crus(c, "lábio sem o cabeçalho inteiro", &semcab, base + tam);
    if (!c->erro) labios_crus(c, "lábio com chaves fora da área", &chaves, base + tam);
    for (i = 53; i <= 252 && !c->erro; i++) {
        conv_ofs a = base + (ent[i] & ~3u);
        conv_u32 n;
        if (ent[i] == ent[i + 1]) continue;
        n = contagens[i - 53];
        if (parcial[i - 53]) {
            /* só os campos u16 inteiros dentro da área; o resto fica onde está */
            if (a > fim || fim - a < 10) continue;
            if (Conv_Marca(c, a + 8) == CONV_LIVRE) Conv_U16(c, a + 8);
            if (!n && fim - a >= 14 && Conv_Marca(c, a + 12) == CONV_LIVRE) Conv_U16(c, a + 12);
            for (j = 0; j < n * 2 && !c->erro && a + 16 + j * 2 + 2 <= fim; j++) {
                p = a + 16 + j * 2;
                if (Conv_Marca(c, p) == CONV_LIVRE) Conv_U16(c, p);
            }
            continue;
        }
        if (Conv_Marca(c, a + 8) == CONV_LIVRE) Conv_U16(c, a + 8);
        if (!n && Conv_Marca(c, a + 12) == CONV_LIVRE) Conv_U16(c, a + 12);
        for (j = 0; j < n * 2 && !c->erro; j++) {
            p = a + 16 + j * 2;
            if (Conv_Marca(c, p) == CONV_LIVRE) Conv_U16(c, p);
        }
    }
    if (!c->erro) Conv_RestoBytes(c, inicio, fim);
}

/* No B14 há chaves antigas sem referência entre trilhas e depois delas.
   Validar todos os intervalos antes de preservar só o complemento. Uma
   referência repetida pode compartilhar um volume ou uma trilha inteira. */
typedef struct AnimIntervalo {
    conv_ofs ini, fim;
    int tipo;
} AnimIntervalo;

static void anim_intervalo(ConvCtx *c, AnimIntervalo *v, conv_u32 *n,
                          conv_ofs a, conv_ofs b, conv_ofs ini, conv_ofs tam, int tipo) {
    conv_u32 j;
    if (c->erro) return;
    if (ini < a || ini > b || tam > b - ini) {
        Conv_Erro(c, "animação B14: intervalo fora da seção");
        return;
    }
    for (j = 0; j < *n; j++) {
        if (v[j].ini == ini && v[j].fim == ini + tam && v[j].tipo == tipo) return;
        if (ini < v[j].fim && v[j].ini < ini + tam) {
            Conv_Erro(c, "animação B14: intervalos vivos sobrepostos");
            return;
        }
    }
    /* Um cabeçalho, no máximo 255 volumes e 71 trilhas. */
    if (*n >= 327) {
        Conv_Erro(c, "animação B14: intervalos demais");
        return;
    }
    v[*n].ini = ini;
    v[*n].fim = ini + tam;
    v[*n].tipo = tipo;
    ++*n;
}

/* UpdateEvents, SLUS B14 0x24CD28..0x24CE18: shape só é seguido
   num HIT_END com tantas aberturas quanto fechamentos. Uma abertura
   sem fechamento conserva os campos do evento, mas não aponta volume. */
static void anim_volumes_bt4(ConvCtx *c, conv_ofs a, conv_ofs b, conv_u8 *usados) {
    conv_u32 i, abertos = 0, fechados = 0, ultimo = 0, eventos;
    for (i = 0; i < 256; i++) usados[i] = 0;
    if (b < a || b - a < 0x94 || !Conv_Cabe(c, a, b - a, "animação B14")) {
        Conv_Erro(c, "animação B14: menor que o cabeçalho");
        return;
    }
    eventos = c->buf[a + 1];
    if (eventos > (b - a - 0x94) / 16) {
        Conv_Erro(c, "animação B14: eventos fora da seção");
        return;
    }
    for (i = 0; i < eventos && !c->erro; i++) {
        conv_u32 attr = Conv_Ler32(c, a + 0x94 + i * 16);
        if (attr & 1) {
            ++abertos;
            ultimo = i;
        }
        if (attr & 2) {
            ++fechados;
            if (abertos && abertos == fechados) usados[ultimo] = 1;
        }
    }
}

static void anim_limites_bt4(ConvCtx *c, conv_ofs a, conv_ofs b, const conv_u8 *volumes) {
    AnimIntervalo v[327];
    conv_u32 n = 0, eventos, i;
    if (b < a || b - a < 0x94 || !Conv_Cabe(c, a, b - a, "animação B14")) {
        Conv_Erro(c, "animação B14: menor que o cabeçalho");
        return;
    }
    eventos = c->buf[a + 1];
    anim_intervalo(c, v, &n, a, b, a, 0x94 + eventos * 16, 0);
    for (i = 0; i < eventos && !c->erro; i++) {
        conv_ofs e = a + 0x94 + i * 16;
        if (volumes[i]) {
            conv_ofs volume = a + (conv_ofs)Conv_Ler16(c, e + 10) * 4;
            anim_intervalo(c, v, &n, a, b, volume, 0x20, 1);
        }
    }
    for (i = 0; i < 71 && !c->erro; i++) {
        conv_u32 ofs = Conv_Ler16(c, a + 6 + i * 2), fl, chaves;
        conv_ofs t;
        if (!ofs) continue;
        t = a + (conv_ofs)ofs * 4;
        if (t > b || b - t < 4) {
            Conv_Erro(c, "animação B14: cabeçalho de trilha fora da seção");
            return;
        }
        fl = Conv_Ler16(c, t);
        chaves = Conv_Ler16(c, t + 2);
        if (!chaves) {
            Conv_Erro(c, "animação B14: trilha sem chaves");
            return;
        }
        /* SampleRot, SLUS B14 0x24BFCC..0x24BFF4: count == 1
           devolve o quaternion antes de consultar a tabela de quadros. */
        anim_intervalo(c, v, &n, a, b, t,
                       4 + (conv_ofs)chaves * (fl & 1 ? 8 : 24) +
                       ((fl & 1) && chaves > 1 ? (conv_ofs)chaves * 2 : 0), 2);
    }
}

/* §6.3: animação (no arquivo, entradas 29..36, ou descomprimida); deslocamentos em palavras a partir de a */
static void animacao_versao(ConvCtx *c, conv_ofs a, conv_ofs b, int bt4) {
    conv_u32 eventos, i;
    conv_u16 trilha[71];
    conv_u8 volumes[256];
    if (bt4) {
        anim_volumes_bt4(c, a, b, volumes);
        if (c->erro) return;
        anim_limites_bt4(c, a, b, volumes);
        if (c->erro) return;
    }
    if (b - a < 0x94) {
        Conv_Erro(c, "animação em 0x%lX: menor que o cabeçalho", (unsigned long)a);
        return;
    }
    Conv_Bytes(c, a, 2);
    eventos = c->buf[a + 1];
    Conv_U16s(c, a + 2, 2);
    for (i = 0; i < 71; i++) {
        trilha[i] = Conv_U16(c, a + 6 + i * 2);
    }
    if (a + 0x94 + eventos * 0x10 > b) {
        Conv_Erro(c, "animação em 0x%lX: %lu eventos", (unsigned long)a, (unsigned long)eventos);
        return;
    }
    for (i = 0; i < eventos && !c->erro; i++) {
        conv_ofs e = a + 0x94 + i * 0x10;
        conv_u32 attr = Conv_U32(c, e), volume;
        Conv_U32(c, e + 4); /* o atributo de 64 bits é montado de duas leituras u32 */
        Conv_U16(c, e + 8);
        volume = Conv_U16(c, e + 10);
        Conv_U32(c, e + 12);
        if ((attr & 1) && (!bt4 || volumes[i]) && Conv_Marca(c, a + volume * 4) == CONV_LIVRE) {
            if (a + volume * 4 + 0x20 > b) {
                Conv_Erro(c, "animação em 0x%lX: volume em +0x%lX", (unsigned long)a, (unsigned long)(volume * 4));
                return;
            }
            Conv_U32s(c, a + volume * 4, 8); /* f32; a última palavra não é lida */
        }
    }
    for (i = 0; i < 71 && !c->erro; i++) {
        conv_ofs t = a + (conv_ofs)trilha[i] * 4;
        conv_u32 fl, n;
        if (trilha[i] == 0 || Conv_Marca(c, t) != CONV_LIVRE) {
            continue;
        }
        fl = Conv_U16(c, t);
        n = Conv_U16(c, t + 2);
        if (fl & 1) {
            if (t + 4 + n * (bt4 && n == 1 ? 8 : 10) > b) {
                Conv_Erro(c, "animação em 0x%lX: trilha de rotação em +0x%lX passa do fim", (unsigned long)a,
                          (unsigned long)(t - a));
                return;
            }
            Conv_U32s(c, t + 4, n * 2);       /* quaternions empacotados: lo, hi */
            if (!bt4 || n != 1) {
                Conv_U16s(c, t + 4 + n * 8, n); /* quadros, ausentes na trilha B14 constante */
            }
        } else {
            if (t + 4 + n * 0x18 > b) {
                Conv_Erro(c, "animação em 0x%lX: trilha completa em +0x%lX passa do fim", (unsigned long)a,
                          (unsigned long)(t - a));
                return;
            }
            Conv_U32s(c, t + 4, n * 6);       /* x, y, z, frame, rot lo, rot hi */
        }
    }
    /* Vão entre os eventos e a primeira trilha, que nenhum campo aponta e que o jogo não lê (só lê eventos até
       eventCount e volumes apontados por eventos). Só uma animação do elenco tem vão não nulo: a 0x9A do personagem
       82, em pzs3us1/02251.bin@0x4E400 (eventCount 0, 1.860 bytes). Vira bytes, sem troca; o resto segue em Conv_Zeros. */
    if (!c->erro) {
        conv_ofs ini = a + 0x94 + eventos * 0x10, fim = b, o;
        for (i = 0; i < 71; i++) {
            if (trilha[i] != 0 && a + (conv_ofs)trilha[i] * 4 < fim) {
                fim = a + (conv_ofs)trilha[i] * 4;
            }
        }
        for (o = ini; o < fim; o++) {
            if (Conv_Marca(c, o) == CONV_LIVRE) {
                Conv_Bytes(c, o, 1);
            }
        }
    }
    /* BtlObjAnim_* só segue os eventos, volumes e as 71 trilhas delimitadas
       acima (B14: SLUS 0x24C998..0x24CC44 só track[id], id < 71; 0x24BF98..0x24C584 chaves até count;
       0x24CD28..0x24CFD0 eventos até eventCount e volumes apontados por shape). Lacunas e bytes posteriores
       não pertencem a outra trilha. */
    Conv_RestoBytes(c, a, b);
}

static void animacao(ConvCtx *c, conv_ofs a, conv_ofs b) {
    animacao_versao(c, a, b, 0);
}

static void animacao_bt4(ConvCtx *c, conv_ofs a, conv_ofs b) {
    animacao_versao(c, a, b, 1);
}

static void malha_boca(ConvCtx *c, conv_ofs a, conv_ofs b) {
    conv_ofs fim = Conv_PacoteVif(c, a, b);
    /* MdlTex_RebaseChain(1) para na etiqueta end, e o DMA ret devolve
       ao chamador sem percorrer a cauda da entrada. Ela pode conter
       outros dados, mas nenhum índice desta boca a seleciona. */
    if (!c->erro) Conv_Bytes(c, fim, b - fim);
}

/* Uma cadeia de boca tem um único RET. Depois do rodapé END nem a
   DMA nem MdlTex_RebaseChain alcançam os bytes antigos que o B14 guarda. */
static void malha_boca_bt4(ConvCtx *c, conv_ofs a, conv_ofs b) {
    pacote_vif_bt4(c, a, b);
    if (!c->erro) Conv_RestoBytes(c, a, b);
}

void Conv_BytesEntrada(ConvCtx *c, conv_ofs a, conv_ofs b) {
    Conv_Bytes(c, a, b - a);
}

void Conv_U32Entrada(ConvCtx *c, conv_ofs a, conv_ofs b) {
    if ((b - a) % 4 != 0) {
        Conv_Erro(c, "entrada em 0x%lX: tamanho não múltiplo de 4", (unsigned long)a);
        return;
    }
    Conv_U32s(c, a, (b - a) / 4);
}

static void texturas(ConvCtx *c, conv_ofs a, conv_ofs b) {
    texfile(c, a, a, b, 0, 1);
}

static void texturas_bt4(ConvCtx *c, conv_ofs a, conv_ofs b) {
    Conv_TexFileBT4(c, a, b);
}

/* §4.4, entrada 1: a folha do rosto do lutador, que a HUD desenha (HudGauge_DrawFace, src/battle/hud_b.c, pelo
   BtlObj.faceRes) com a vista HudCTex (include/battle/hud_c.h): TexEntry +0x28 é o s32 mark, que a HUD grava a cada
   quadro (HudRes_UploadTex), e +0x2C o s32 unk2C; a mesma regra das folhas da HUD (comuns.md 6.3). Achado na memória
   do fim da luta (F4, etapa 5b): o mark gravado pelo jogo caía em bytes */
static void texturas_rosto(ConvCtx *c, conv_ofs a, conv_ofs b) {
    Conv_TexFile(c, a, b, 1);
}

/* §3.1: o formato de cada entrada do file[0] */
static ConvFn formato_f0(conv_u32 n) {
    if (n == 1) {
        return texturas_rosto;
    }
    if (n == 12 || n == 13 || (n >= 14 && n <= 17)) {
        return texturas;
    }
    if (n == 2) {
        return corpo;
    }
    if (n == 3) {
        return modelo;
    }
    if (n >= 4 && n <= 11) {
        return malha_boca;
    }
    switch (n) {
    case 0x12: return param;
    case 0x13: return golpes;
    case 0x14: return rajadas;
    case 0x15: return Conv_U32Entrada;     /* §5.5: só números de 4 bytes */
    case 0x16: return Conv_BytesEntrada;    /* §5.6 */
    case 0x17: return cadeias;
    case 0x18: return tecnicas;
    case 0x19: return habilidades;
    case 0x1B: return Conv_BytesEntrada;    /* §5.10 */
    case 0x1C: return Conv_Cortes;
    default: break;
    }
    if (n >= 0x1D && n <= 0x24) {
        return animacao;
    }
    if (n >= 0x25 && n <= 0x2B) {
        return Conv_Camera;
    }
    if (n >= 0x2C && n <= 0x34) {
        return Conv_Texto;
    }
    if (n >= 0x35 && n <= 0xFC) {
        return Conv_Labio;
    }
    return 0; /* 0x1A: sem leitor (vazia nos arquivos conhecidos) */
}

/* Nove modelos B14 acabam no cabeçalho nulo de uma animação 29..36;
   depois dele só há offsets antigos para textos que o B14 busca nos
   metadados. Não preencher o que falta nem corrigir os offsets.
   BtlObj_BindTables (0x24FBBC..0x24FD48, saltos para o DBZP) instala
   nomes/falas/câmeras a partir desses metadados. A 52 só dispensa o
   TexFile quando a 26 está vazia. A animação nula tem zero eventos e
   zero trilhas nos 0x94 bytes que o leitor efetivamente consulta. */
static conv_u32 tabela_modelo_sem_cauda(ConvCtx *c, conv_ofs base, conv_ofs tam,
                                      conv_u32 *ent, conv_u32 *anim) {
    conv_u32 i, cruzada = 0;
    conv_ofs p;
    if (Conv_Ler32(c, base) != 52) return 0;
    for (i = 1; i <= 53; i++) {
        ent[i] = Conv_Ler32(c, base + i * 4);
        if ((ent[i] & 3) || (i > 1 && ent[i] < ent[i - 1])) return 0;
    }
    if (c->erro || ent[1] < 54 * 4 || ent[1] > tam || ent[26] != ent[27]) return 0;
    for (i = 1; i <= 52; i++) {
        if (ent[i] == ent[i + 1]) continue;
        if (ent[i + 1] > tam) {
            cruzada = i;
            break;
        }
    }
    if (cruzada < 29 || cruzada > 36 || ent[cruzada] > tam || tam - ent[cruzada] < 0x94) return 0;
    for (i = cruzada + 1; i <= 43; i++) {
        if (ent[i] != ent[i + 1]) return 0; /* nenhuma outra animação ou câmera fora do arquivo */
    }
    for (i = 44; i <= 52; i++) {
        if (ent[i] != ent[i + 1] && ent[i] < tam) return 0;
    }
    for (p = base + ent[cruzada]; p < base + tam; p++) {
        if (c->buf[p] != 0) return 0;
    }
    *anim = cruzada;
    Conv_U32s(c, base, ent[1] / 4);
    return c->erro ? 0 : 52;
}

static void personagem(ConvCtx *c, conv_ofs base, conv_ofs tam, int bt4) {
    conv_u32 ent[0x100 + 2], n, i, anim_nula = 0;
    conv_ofs limite = tam;
    int com26, textos = 0;
    if (bt4) {
        n = Conv_Ler32(c, base);
        if (n == 0 || n > 0xFC || tam < (n + 2) * 4) {
            Conv_Erro(c, "modelo B14: tabela ausente ou excessiva");
            return;
        }
        limite = Conv_Ler32(c, base + (n + 1) * 4);
        if (limite > tam) {
            n = tabela_modelo_sem_cauda(c, base, tam, ent, &anim_nula);
            if (!n) {
                Conv_Erro(c, "modelo B14: fim da tabela fora do arquivo");
                return;
            }
        } else if (limite < (n + 2) * 4) {
            Conv_Erro(c, "modelo B14: fim da tabela fora do arquivo");
            return;
        }
    }
    /* BT3: tabela_slot aceita a forma de 251 e os lábios que voltam (dublagens); a USA sai igual. */
    if (!anim_nula) n = bt4 ? Conv_Tabela(c, base, limite, ent, 0xFC) : tabela_slot(c, base, tam, ent, 0xFC);
    if (!c->erro && n == 1 && limite <= 0x40) {
        if (bt4 && ent[1] == ent[2]) Conv_Bytes(c, base + limite, tam - limite);
        return; /* traje que não existe: o disco tem uma tabela de uma entrada vazia no lugar */
    }
    if (!c->erro && (bt4 ? (n != 0x34 && n != 0xFC) : n != 0xFC)) {
        if (bt4) {
            Conv_Erro(c, "file[0] B14 com %lu entradas (esperado 52 ou 252)", (unsigned long)n);
        } else {
            Conv_Erro(c, "file[0] com %lu entradas (esperado 0xFC)", (unsigned long)n);
        }
    }
    /* BtlObj_BindTables B14 (SLUS 0x24FD48..0x24FD60): obj+0x20 = entrada
       26 e obj+0x24 = entrada 52. A 52 só é lida como olhos quando a 26
       existe: CopyTexAlpha em DBZP 0x3BEF90..0x3BEFA0 e a troca da tabela
       em 0x3BEEBC..0x3BEEFC e 0x3BF978..0x3BF98C testam obj+0x20 antes.
       Com a 26, GetFaceTexture (0x24F8F4, DBZP 0x3BF018..0x3BF034) lê o
       registro 1 da boca 14..17, mesmo além de count: por isso a boca só
       dispensa o zero fora dos registros quando a 26 falta. */
    com26 = bt4 && !c->erro && n >= 27 && ent[26] != ent[27];
    /* Textos fora de ordem (textos_fora_de_ordem, aceitos assim por tabela_slot); só a carga híbrida anota o tipo */
    if (!bt4 && !c->erro && n == 0xFC && (textos = textos_fora_de_ordem(ent)) > 0) {
        for (i = 45; i <= 53 && ent[i] >= ent[i - 1]; i++) {
        }
        if (c->tolerante && !Conv_Cru(c, "índice de texto fora de ordem", base + ent[i], 0, 0, (conv_u32)textos)) {
            Conv_Erro(c, "índice de texto fora de ordem: tipos de pedaço cru demais");
        }
    }
    /* BT3: os lábios (53 em diante) seguem labios_modelo, pelos índices reais. */
    for (i = 1; i <= n && (bt4 || i < 53) && !c->erro; i++) {
        ConvFn f;
        if (textos > 0 && i >= 44 && i <= 52) {
            if (i == 44 && ent[53] != ent[44]) Conv_Texto(c, base + ent[44], base + ent[53]);
            Conv_Onde(c, "textos %lu", (unsigned long)i);
            continue;
        }
        if (ent[i] == ent[i + 1]) {
            continue;
        }
        if (anim_nula && i >= 44) continue; /* intervalos virtuais sem leitor B14, fora do arquivo */
        if (i == anim_nula) {
            animacao_bt4(c, base + ent[i], base + tam);
            Conv_Onde(c, "animação nula %lu", (unsigned long)i);
            continue;
        }
        if (bt4 && i == 52 && com26 && Conv_Ler16(c, base + ent[i]) == 0xFEFF && ent[13] == ent[14]) {
            /* 02828/03684 não têm olhos na 13. CreateFace só instala
               EYES pela 13 (SLUS 0x24F4AC..0x24F4F8); UpdateFace só
               pisca com esse bit (0x24F448..0x24F45C). O salto B14 em
               0x3BEF90 para a cópia da 52 está na inicialização desses
               olhos. Sem eles, o BOM antigo da 52 nunca vira TexFile
               nem texto. Se a 13 existir, a 52 precisa ser TexFile. */
            Conv_BytesEntrada(c, base + ent[i], base + ent[i + 1]);
            continue;
        }
        if (bt4 && (i == 12 || i == 26) && ent[3] != ent[4]) {
            texturas_modelo_bt4(c, base + ent[i], base + ent[i + 1], base + ent[3]);
            Conv_Onde(c, "entrada %lu", (unsigned long)i);
            continue;
        }
        /* B14 separa rosto, parâmetros, câmeras e lábios nos metadados.
           A seção 26 contém TexFile. A 52 pode conservar TexFile ou texto. */
        f = bt4 && i == 3 ? modelo_bt4 :
            bt4 && i >= 4 && i <= 11 ? malha_boca_bt4 :
            bt4 && i >= 29 && i <= 36 ? animacao_bt4 :
            bt4 && i == 52 && (com26 || Conv_Ler16(c, base + ent[i]) != 0xFEFF) ?
                (com26 ? texturas_bt4 : Conv_BytesEntrada) :
            bt4 && (i == 12 || i == 13 || i == 26 || (i >= 14 && i <= 17 && !com26)) ? texturas_bt4 :
            bt4 && i == 23 ? cadeias_bt4 : formato_f0(i);
        if (f == 0) {
            Conv_Erro(c, "entrada %lu (0x%lX..0x%lX): formato não determinado", (unsigned long)i, (unsigned long)ent[i],
                      (unsigned long)ent[i + 1]);
            break;
        }
        f(c, base + ent[i], base + ent[i + 1]);
        Conv_Onde(c, "entrada %lu", (unsigned long)i);
    }
    /* BObjFile_GetEntry só entrega os intervalos da tabela. Preservar o
       complemento apenas depois das peças: qualquer referência indireta
       convertida ali causaria sobreposição, em vez de ser ignorada. */
    if (bt4 && !c->erro && limite < tam) Conv_Bytes(c, base + limite, tam - limite);
    if (!bt4 && !c->erro && n == 0xFC) labios_modelo(c, base, tam, ent);
}

void Conv_Personagem(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    int antes = c->tex_modo;
    c->tex_modo = 1;
    personagem(c, base, tam, 0);
    c->tex_modo = antes;
}

/* Antecipação no PC do PortGame_RepairModelBody (port/src/plat_game.c, Tag Team nativo, AGPL-3.0): o corpo do Majin
   Time Patroller no traje 2 (modelos 7205 e 7207) tem um prefixo relocado por engano no disco. O jogo o repara na
   carga só se o FNV-1a do corpo little-endian bater; no 360 o corpo chega big-endian e o reparo não rodava (banco B14,
   11/11/2026). Mesmo teste e mesma conta, antes da troca; depois dela o FNV do jogo não bate e a carga não repara de
   novo, nas duas builds. Prova: tools/teste_reparo_corpo_bt4.py. */
static void reparo_corpo_bt4(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    static const char *const nomes[] = {"pzs4us2/03805.bin", "pzs4us2/03807.bin"};
    conv_u32 a, b, h = 2166136261u, i, v;
    size_t n;
    unsigned k;
    int alvo = 0;
    if (c->nome == NULL || tam < 16) return;
    n = strlen(c->nome);
    for (k = 0; k < 2; k++) {
        if (n >= strlen(nomes[k]) && strcmp(c->nome + n - strlen(nomes[k]), nomes[k]) == 0) alvo = 1;
    }
    if (!alvo) return;
    a = Conv_Ler32(c, base + 8) & ~3u;
    b = Conv_Ler32(c, base + 12) & ~3u;
    if (c->erro || b < a || b - a != 9792 || b > tam) return;
    for (i = 0; i < 9792; i++) h = (h ^ c->buf[base + a + i]) * 16777619u;
    if (h != 0x855116AFu) return;
    for (i = 0; i < 0x314; i += 4) {
        v = Conv_Ler32(c, base + a + i) - 0x1E450u;
        c->buf[base + a + i] = (conv_u8)v;
        c->buf[base + a + i + 1] = (conv_u8)(v >> 8);
        c->buf[base + a + i + 2] = (conv_u8)(v >> 16);
        c->buf[base + a + i + 3] = (conv_u8)(v >> 24);
    }
    v = Conv_Ler32(c, base + a + 0x2B4) ^ 0x80000000u;
    c->buf[base + a + 0x314] = (conv_u8)v;
    c->buf[base + a + 0x315] = (conv_u8)(v >> 8);
    c->buf[base + a + 0x316] = (conv_u8)(v >> 16);
    c->buf[base + a + 0x317] = (conv_u8)(v >> 24);
}

void Conv_PersonagemBT4(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    /* B14 também conserva 252 posições em alguns modelos. Os dados das
       posições 26 e 52 continuam seguindo a receita B14. */
    reparo_corpo_bt4(c, base, tam);
    personagem(c, base, tam, 1);
}

/* ------------------------------------------------------------------ file[2]: pacote de efeitos (§7) */

/* um pacote F2.1 em [a, b): a Conv_Tabela; ent[i] relativos a a */
static conv_u32 pacote(ConvCtx *c, conv_ofs a, conv_ofs b, conv_u32 *ent, conv_u32 max) {
    return Conv_Tabela(c, a, b - a, ent, max);
}

/* BtlScene_GetPackEntry/Size, SLUS 0x12CD58..0x12CD88, usam somente
   os dois offsets vizinhos. No B14 o fim lógico pode anteceder bytes
   antigos. As referências das peças continuam limitadas pelo arquivo;
   o chamador só preserva a cauda depois de converter todas elas. */
static conv_u32 pacote_versao(ConvCtx *c, conv_ofs a, conv_ofs b,
                             conv_u32 *ent, conv_u32 max, int bt4) {
    conv_u32 n, fim;
    if (!bt4) return pacote(c, a, b, ent, max);
    if (b < a || b - a < 8) {
        Conv_Erro(c, "pacote B14: cabeçalho ausente");
        return 0;
    }
    n = Conv_Ler32(c, a);
    if (!n || n > max) return pacote(c, a, b, ent, max);
    if (n + 2 > (b - a) / 4) {
        Conv_Erro(c, "pacote B14: contagem fora da tabela");
        return 0;
    }
    fim = Conv_Ler32(c, a + (n + 1) * 4);
    if (fim > b - a || fim < (n + 2) * 4) {
        Conv_Erro(c, "pacote B14: fim lógico fora do bloco");
        return 0;
    }
    return Conv_Tabela(c, a, fim, ent, max);
}

/* §7.9: pacote de sprites "V000" */
static void sprites_versao(ConvCtx *c, conv_ofs a, conv_ofs b, int bt4) {
    conv_u32 camadas, chaves, total = 0, i;
    if (b - a < 0x20) {
        Conv_Erro(c, "sprites em 0x%lX: entrada curta", (unsigned long)a);
        return;
    }
    if (bt4 && Conv_Ler32(c, a) != 0x30303056u) {
        Conv_Erro(c, "sprites B14: assinatura V000 ausente");
        return;
    }
    Conv_Bytes(c, a, 8); /* "V000", layerCount, loop, 2 não determinados */
    camadas = c->buf[a + 4];
    chaves = Conv_U32(c, a + 8);
    Conv_Bytes(c, a + 0x0C, 0x14);
    if (bt4 && (camadas > 16 || chaves < 0x20 + camadas * 0x20 || chaves > b - a)) {
        Conv_Erro(c, "sprites B14: camadas ou chaves fora dos limites");
        return;
    }
    if (a + 0x20 + camadas * 0x20 > b) {
        Conv_Erro(c, "sprites em 0x%lX: %lu camadas", (unsigned long)a, (unsigned long)camadas);
        return;
    }
    for (i = 0; i < camadas && !c->erro; i++) {
        conv_ofs l = a + 0x20 + i * 0x20;
        total += c->buf[l + 4]; /* keyCount */
        Conv_Bytes(c, l, 8);
        Conv_U16s(c, l + 8, 2);
        Conv_Bytes(c, l + 0x0C, 4);
        Conv_U32s(c, l + 0x10, 3); /* flags, keys (ponteiro gravado na carga), fade */
        Conv_U16s(c, l + 0x1C, 2);
    }
    if (!c->erro && a + chaves + total * 0x40 > b) {
        Conv_Erro(c, "sprites em 0x%lX: %lu chaves em +0x%lX", (unsigned long)a, (unsigned long)total, (unsigned long)chaves);
        return;
    }
    for (i = 0; i < total && !c->erro; i++) {
        conv_ofs k = a + chaves + i * 0x40;
        Conv_U32s(c, k, 12);       /* pos, rot, escala */
        Conv_Bytes(c, k + 0x30, 4); /* cor */
        Conv_U32s(c, k + 0x34, 3);  /* frame, unk38[2] */
    }
    if (bt4) Conv_RestoBytes(c, a, b);
    else Conv_Zeros(c, a, b, "sprites");
}

/* §7.8: dados de uma Conv_ParteEfeito, entrada a (b = 0) ou b (b = 1), pelo tipo do grupo */
static void parte_efeito_versao(ConvCtx *c, conv_u32 tipo, int qual, conv_ofs a, conv_ofs b, int bt4) {
    conv_ofs i, minimo = 0;
    if (a == b) {
        return;
    }
    if (bt4) {
        if (qual == 0) {
            switch (tipo) {
            case 2: minimo = 0x4B8; break;
            case 5: minimo = 0x2B0; break;
            case 9: minimo = 0x243; break;
            case 10: minimo = 0x20E; break;
            case 12: minimo = 0xB8; break;
            case 15: minimo = 0x1A4; break;
            case 16: minimo = 0x90; break;
            case 17: minimo = 0x60; break;
            case 18: minimo = 0x1E8; break;
            default: break;
            }
        } else {
            minimo = tipo == 5 ? 0x114 : tipo == 9 || tipo == 10 || tipo == 12 || tipo == 15 ? 0x12C :
                     tipo == 16 ? 0x84 : tipo == 17 ? 0xB4 : tipo == 18 ? 0x114 : 0;
        }
        if (b < a || b - a < minimo) {
            Conv_Erro(c, "parte B14: estrutura menor que o leitor");
            return;
        }
    }
    if (qual == 0) {
        switch (tipo) {
        case 2: /* EftRaysDef: 10 raios de 0x78, count, flags */
            for (i = 0; i < 10 && !c->erro; i++) {
                conv_ofs r = a + i * 0x78, k;
                for (k = 0; k < 3; k++) {
                    Conv_U32s(c, r + k * 16, 3);
                    Conv_Bytes(c, r + k * 16 + 12, 4);
                }
                Conv_U32s(c, r + 0x30, 16);
                Conv_U16(c, r + 0x70);
                Conv_Bytes(c, r + 0x72, 6);
            }
            Conv_U32s(c, a + 0x4B0, 2);
            break;
        case 5: /* EftUPtclDef */
            Conv_U32(c, a);
            Conv_Bytes(c, a + 4, 12);
            Conv_U32s(c, a + 0x10, 3);
            Conv_U16s(c, a + 0x1C, 6);
            Conv_U32s(c, a + 0x28, (0x2B0 - 0x28) / 4);
            break;
        case 9: /* EftQuadDef / EftPart9Def */
            Conv_U32s(c, a, 0x234 / 4 + 1);
            Conv_Bytes(c, a + 0x238, 0x0B);
            Conv_RestoBytes(c, a + 0x243, b); /* no disco a entrada passa da struct (até 0x25B); ninguém lê */
            break;
        case 10: /* EftPart10Def, 0x20E */
            Conv_U32s(c, a, 0x1F8 / 4);
            Conv_Bytes(c, a + 0x1F8, 4);
            Conv_U32s(c, a + 0x1FC, 4);
            Conv_Bytes(c, a + 0x20C, 2);
            break;
        case 12: /* EftZapDef, 0xB8 (ausente do disco: layout só pelo código) */
            Conv_U32s(c, a, 0xA8 / 4);
            Conv_Bytes(c, a + 0xA8, 0x0C);
            Conv_U32(c, a + 0xB4);
            break;
        case 15: /* EftLinkDef / EftWLinkDef, 0x1A4 */
            Conv_U32s(c, a, 0x19C / 4);
            Conv_Bytes(c, a + 0x19C, 4);
            Conv_U32(c, a + 0x1A0);
            break;
        case 14:
            sprites_versao(c, a, b, bt4);
            return;
        case 16: /* EftBillDef / EftLineDef (0x08 não determinado; f32 provável) */
            Conv_U32(c, a);
            Conv_Bytes(c, a + 4, 4);
            Conv_U32s(c, a + 8, (0x90 - 8) / 4);
            break;
        case 17: /* EftRibbonPrm */
            Conv_U32(c, a);
            Conv_Bytes(c, a + 4, 4);
            Conv_U32s(c, a + 8, (0x60 - 8) / 4);
            break;
        case 18: /* EftArcParam */
            Conv_U32(c, a);
            Conv_Bytes(c, a + 4, 8);
            Conv_U32s(c, a + 0x0C, (0x1E8 - 0x0C) / 4);
            break;
        default:
            Conv_Erro(c, "parte em 0x%lX: tipo de grupo %lu não especificado", (unsigned long)a, (unsigned long)tipo);
            return;
        }
    } else {
        conv_u32 n = tipo == 5 ? 0x114 : tipo == 9 || tipo == 10 || tipo == 12 || tipo == 15 ? 0x12C : tipo == 16 ? 0x84 :
                     tipo == 17 ? 0xB4 : tipo == 18 ? 0x114 : 0;
        if (n == 0) {
            Conv_Erro(c, "parte b em 0x%lX: tipo de grupo %lu não especificado", (unsigned long)a, (unsigned long)tipo);
            return;
        }
        Conv_U32s(c, a, n / 4); /* só f32 */
    }
    /* As structs têm tamanho fixo nos leitores MIPS de efeitos.
       B14 conserva chaves antigas depois da segunda struct dos tipos
       5 (0x114) e 16 (0x84). Não pertencem ao parâmetro apontado. */
    if (bt4) Conv_RestoBytes(c, a, b);
    else Conv_Zeros(c, a, b, "parte de efeito");
}

void Conv_ParteEfeito(ConvCtx *c, conv_u32 tipo, int qual, conv_ofs a, conv_ofs b) {
    parte_efeito_versao(c, tipo, qual, a, b, 0);
}

/* §7.6: conjunto de emissores: cabeçalho na entrada idx do pacote, recursos nas seguintes, em ordem. Devolve a
   primeira entrada não consumida. */
static conv_u32 conjunto_versao(ConvCtx *c, conv_ofs base, const conv_u32 *ent, conv_u32 n, conv_u32 idx, int bt4) {
    conv_ofs h = base + ent[idx], fim = base + ent[idx + 1];
    conv_u32 grupos, partes, g, k = idx + 1, p = 0;
    if (h == fim) {
        return k;
    }
    if (fim - h < 0x40) {
        Conv_Erro(c, "emissores em 0x%lX: cabeçalho curto", (unsigned long)h);
        return k;
    }
    grupos = c->buf[h + 4];
    partes = c->buf[h + 5];
    if (h + 0x40 + grupos * 0x20 + partes * 0x40 > fim) {
        Conv_Erro(c, "emissores em 0x%lX: %lu grupos e %lu partes", (unsigned long)h, (unsigned long)grupos,
                  (unsigned long)partes);
        return k;
    }
    Conv_U32(c, h);
    Conv_Bytes(c, h + 4, 4);
    Conv_U32s(c, h + 8, 6);
    Conv_Bytes(c, h + 0x20, 8);
    Conv_U32s(c, h + 0x28, 6);
    Conv_Bytes(c, h + 0x40, grupos * 0x20);
    for (p = 0; p < partes && !c->erro; p++) {
        conv_ofs r = h + 0x40 + grupos * 0x20 + p * 0x40;
        Conv_Bytes(c, r, 0x0C);
        Conv_U32s(c, r + 0x0C, 10);
        Conv_Bytes(c, r + 0x34, 0x0C); /* 0x34..0x37 u8; 0x38..0x3F não determinado */
    }
    Conv_Zeros(c, h, fim, "cabeçalho de emissores");
    for (g = 0; g < grupos && !c->erro; g++) {
        conv_ofs gr = h + 0x40 + g * 0x20;
        conv_u32 tipo = c->buf[gr], np = c->buf[gr + 1], nres = c->buf[gr + 2], i;
        if (tipo == 0) {
            continue; /* luz: não consome entradas */
        }
        for (i = 0; i < nres && !c->erro; i++, k++) {
            if (k > n) {
                break;
            }
            if (ent[k] != ent[k + 1]) {
                Conv_TexFile(c, base + ent[k], base + ent[k + 1], 0);
            }
        }
        for (i = 0; i < np && !c->erro; i++) {
            if (k > n) {
                break;
            }
            parte_efeito_versao(c, tipo, 0, base + ent[k], base + ent[k + 1], bt4);
            k++;
            if (tipo != 2 && tipo != 14) {
                if (k > n) {
                    break;
                }
                parte_efeito_versao(c, tipo, 1, base + ent[k], base + ent[k + 1], bt4);
                k++;
            }
        }
    }
    if (!c->erro && k > n + 1) {
        Conv_Erro(c, "emissores em 0x%lX: os grupos pedem mais entradas que o pacote tem", (unsigned long)h);
    }
    return k;
}

conv_u32 Conv_Conjunto(ConvCtx *c, conv_ofs base, const conv_u32 *ent, conv_u32 n, conv_u32 idx) {
    return conjunto_versao(c, base, ent, n, idx, 0);
}

/* um pacote F2.1 cujo conteúdo é um conjunto de emissores com cabeçalho na entrada idx e nada mais */
static void pacote_conjunto(ConvCtx *c, conv_ofs a, conv_ofs b, conv_u32 idx, int bt4) {
    conv_u32 ent[0x100 + 2], n, k;
    if (bt4) {
        n = pacote_versao(c, a, b, ent, 0x100, 1);
    } else {
        conv_u32 fim, grupos, partes, g, total = 0, entradas = 1, ultimo = 0, mascara = 0, recursos = 0;
        int emprestado = 0;
        conv_ofs h;
        /* LoadSet usa GetPackEntry, sem consultar N. Na variante vazia, o
           índice 1 é zero: o próprio pacote é o cabeçalho, sem grupos ou
           partes. Os bytes restantes não são recursos selecionáveis. */
        n = Conv_Ler32(c, a);
        if (!c->erro && idx == 1 && n == 0 && b - a >= 0x40 && Conv_Ler32(c, a + 4) == 0) {
            Conv_U32(c, a);
            Conv_Bytes(c, a + 4, 4);
            Conv_U32s(c, a + 8, 6);
            Conv_Bytes(c, a + 0x20, 8);
            Conv_U32s(c, a + 0x28, 6);
            Conv_RestoBytes(c, a + 0x40, b);
            return;
        }
        /* Só o sentinela do último bloco de chaves tipo 18 pode incluir
           enchimento ausente. Preservar seu valor, mas conferir os 0x114
           bytes das chaves dentro do conjunto, sem invadir o recurso seguinte. */
        if (!c->erro && idx == 1 && n > 1 && n <= 0x100 && b - a >= (n + 2) * 4) {
            fim = Conv_Ler32(c, a + (n + 1) * 4);
            /* Modo tolerante: o último recurso (as chaves tipo 18) começa exatamente no fim do pacote e o sentinela
               passa do pacote por mais de 0x40 (o resto é de outro recurso, o vizinho): emprestado do vizinho. O leitor
               (EftEmit_LoadSet, BtlScene_GetPackEntry) só usa o início e lê os 0x114 bytes como f32 a partir do início da
               entrada; o PS2 lê, no lugar, os bytes do vizinho com essa largura. */
            if (c->tolerante && fim > b - a && fim - (b - a) >= 0x40 && Conv_Ler32(c, a + n * 4) == b - a) {
                emprestado = 1;
            }
            if (fim > b - a && (fim - (b - a) < 0x40 || emprestado)) {
                for (k = 1; k <= n + 1; k++) ent[k] = Conv_Ler32(c, a + k * 4);
                for (k = 1; k <= n; k++) {
                    if ((ent[k] & 3) || ent[k] < (n + (emprestado ? 1 : 2)) * 4 || ent[k] > b - a ||
                        (ent[k] == b - a && !(emprestado && k == n)) ||
                        (k > 1 && ent[k] < ent[k - 1])) {
                        Conv_Erro(c, "conjunto: início fora dos bytes presentes");
                        return;
                    }
                }
                h = a + ent[1];
                if (ent[2] - ent[1] < 0x40) {
                    Conv_Erro(c, "conjunto: cabeçalho curto");
                    return;
                }
                grupos = c->buf[h + 4]; partes = c->buf[h + 5];
                if (0x40 + grupos * 0x20 + partes * 0x40 > ent[2] - ent[1]) {
                    Conv_Erro(c, "conjunto: grupos ou partes fora do cabeçalho");
                    return;
                }
                for (g = 0; g < grupos; g++) {
                    conv_ofs gr = h + 0x40 + g * 0x20;
                    conv_u32 tipo = c->buf[gr], np = c->buf[gr + 1];
                    if (tipo >= 19 || (mascara & (1U << tipo))) {
                        Conv_Erro(c, "conjunto: grupos não determinados");
                        return;
                    }
                    mascara |= 1U << tipo;
                    total += np;
                    if (tipo) {
                        recursos += c->buf[gr + 2];
                        entradas += c->buf[gr + 2] + np * (tipo == 2 || tipo == 14 ? 1 : 2);
                    }
                    ultimo = tipo;
                }
                if (total != partes || total > 40 || recursos > 32 || mascara != Conv_Ler32(c, h) ||
                    entradas != n || ultimo != 18 ||
                    !grupos || !c->buf[h + 0x40 + (grupos - 1) * 0x20 + 1] ||
                    (emprestado ? fim - (b - a) < 0x114 : b - a - ent[n] < 0x114)) {
                    Conv_Erro(c, "conjunto: últimas chaves ausentes ou variante não determinada");
                    return;
                }
                if (emprestado && ent[1] == (n + 1) * 4) {
                    /* sem sentinela próprio: a palavra depois do último início é a primeira da entrada 1 (a máscara
                       dos grupos), u32 nos dois papéis; a entrada 1 a converte */
                    Conv_U32s(c, a, n + 1);
                    ent[n + 1] = (conv_u32)(b - a);
                } else {
                    n = Conv_Tabela(c, a, fim, ent, 0x100);
                    ent[n + 1] = (conv_u32)(b - a);
                }
                if (emprestado && !c->erro) {
                    /* a cópia crua do pedaço do vizinho, antes de ele ser convertido: o alias da entrada n */
                    if (!Conv_Alias(c, a, n, b, 0x114) ||
                        !Conv_Cru(c, "recurso que começa no fim do pacote", b, 0, 0, 1)) {
                        Conv_Erro(c, "conjunto: últimas chaves ausentes ou variante não determinada");
                        return;
                    }
                }
            } else n = pacote(c, a, b, ent, 0x100);
        } else n = pacote(c, a, b, ent, 0x100);
    }
    if (c->erro || n < idx) {
        if (!c->erro) {
            Conv_Erro(c, "pacote em 0x%lX: %lu entradas, cabeçalho em %lu", (unsigned long)a, (unsigned long)n, (unsigned long)idx);
        }
        return;
    }
    for (k = 1; k < idx && !c->erro; k++) {
        if (ent[k] != ent[k + 1]) {
            Conv_Erro(c, "pacote em 0x%lX: entrada %lu antes do cabeçalho não determinada", (unsigned long)a, (unsigned long)k);
        }
    }
    k = conjunto_versao(c, a, ent, n, idx, bt4);
    if (!c->erro && k != n + 1) {
        Conv_Erro(c, "pacote em 0x%lX: o conjunto consumiu %lu de %lu entradas", (unsigned long)a, (unsigned long)(k - 1),
                  (unsigned long)n);
    }
    if (bt4 && !c->erro) Conv_RestoBytes(c, a + ent[n + 1], b);
}

/* §7.14: malha de efeito (EftMeshData): grupos, triângulos e vértices, tudo palavra de 4 bytes */
void Conv_MalhaEfeito(ConvCtx *c, conv_ofs a, conv_ofs b) {
    conv_u32 ng, tris, vtx, g, nt = 0, nv = 0, i;
    Conv_Bytes(c, a, 4); /* assinatura */
    ng = Conv_U32(c, a + 4);
    tris = Conv_U32(c, a + 8);
    vtx = Conv_U32(c, a + 12);
    if (c->erro || ng > 64 || tris != 0x10 + ng * 0x10 || vtx < tris || a + vtx > b) {
        Conv_Erro(c, "malha de efeito em 0x%lX: %lu grupos, triângulos em +0x%lX, vértices em +0x%lX", (unsigned long)a,
                  (unsigned long)ng, (unsigned long)tris, (unsigned long)vtx);
        return;
    }
    for (g = 0; g < ng; g++) {
        conv_u32 k = Conv_U32(c, a + 0x10 + g * 16), primeiro;
        Conv_U32(c, a + 0x14 + g * 16);
        primeiro = Conv_U32(c, a + 0x18 + g * 16);
        Conv_U32(c, a + 0x1C + g * 16);
        if (primeiro + k > nt) {
            nt = primeiro + k; /* o arquivo não diz quantos: o maior firstTri + numTris */
        }
    }
    if (tris + nt * 16 > vtx) {
        Conv_Erro(c, "malha de efeito em 0x%lX: %lu triângulos não cabem", (unsigned long)a, (unsigned long)nt);
        return;
    }
    for (i = 0; i < nt && !c->erro; i++) {
        conv_u32 k;
        for (k = 0; k < 3; k++) {
            conv_u32 v = Conv_U32(c, a + tris + i * 16 + k * 4);
            if (v + 1 > nv) {
                nv = v + 1; /* nem quantos vértices: o maior índice + 1 */
            }
        }
        Conv_U32(c, a + tris + i * 16 + 12);
    }
    if (!c->erro && a + vtx + nv * 0x30 > b) {
        Conv_Erro(c, "malha de efeito em 0x%lX: %lu vértices não cabem", (unsigned long)a, (unsigned long)nv);
        return;
    }
    Conv_U32s(c, a + vtx, nv * 12);
    Conv_Zeros(c, a, b, "malha de efeito");
}

/* 1 se [x, y) começa como um arquivo no formato do file[0] (contagem 0xFC, entrada 1 em 0x400) */
static int parece_modelo(ConvCtx *c, conv_ofs x, conv_ofs y) {
    return y - x >= 8 && Conv_Ler32(c, x) == 0xFC && Conv_Ler32(c, x + 4) == 0x400;
}

/* §7.4.1: subentrada 1 do pacote de técnica. O formato depende do tipo de efeito da técnica, que está no
   file[0]; o arquivo sozinho também o diz pela forma, e esse critério bate com o do código nos 805 pacotes de
   técnica do disco: modelo (file[0]), conjunto de texturas (entOfs 8), pacote de modelos por traje, ou anel
   (malha + texturas). */
static void sub1_tecnica(ConvCtx *c, conv_ofs x, conv_ofs y) {
    conv_u32 sub[8], m, j;
    if (parece_modelo(c, x, y)) {
        Conv_Personagem(c, x, y - x);
        return;
    }
    if (Conv_Ler32(c, x + 4) == 8) {
        Conv_TexFile(c, x, y, 0);
        return;
    }
    m = pacote(c, x, y, sub, 6);
    if (c->erro) {
        return;
    }
    if (parece_modelo(c, x + sub[1], x + sub[2])) {
        for (j = 1; j <= m && !c->erro; j++) {
            if (sub[j] != sub[j + 1]) {
                Conv_Personagem(c, x + sub[j], sub[j + 1] - sub[j]);
            }
        }
        return;
    }
    if (m != 2) {
        Conv_Erro(c, "subentrada 1 em 0x%lX: pacote de %lu entradas não reconhecido", (unsigned long)x, (unsigned long)m);
        return;
    }
    Conv_MalhaEfeito(c, x + sub[1], x + sub[2]);
    Conv_TexFile(c, x + sub[2], x + sub[3], 0);
}

/* O fim da tabela de uma técnica B14 também pode ocupar a palavra 0
   do modelo da entrada 1. BtlScene_GetPackEntry usa os offsets vizinhos
   (0x12CD58); BObjFile_GetEntry (0x24FA20) não lê essa contagem. A tabela
   fixa de 252 offsets e todas as peças são validadas numa cópia privada.
   A palavra compartilhada continua sendo o fim original do pacote,
   trocada uma vez pelo pai. Não corrigir a contagem no arquivo. */
static conv_u32 tabela_tecnica_compartilhada_bt4(ConvCtx *c, conv_ofs a, conv_ofs b,
                                                conv_u32 *ent, conv_u32 n) {
    conv_u32 i;
    for (i = 1; i <= n + 1 && !c->erro; i++) {
        ent[i] = Conv_Ler32(c, a + i * 4);
        if ((ent[i] & 3) || ent[i] > b - a || (i > 1 && ent[i] < ent[i - 1])) {
            Conv_Erro(c, "técnica B14: tabela compartilhada fora de ordem ou do pacote");
        }
    }
    if (c->erro) return 0;
    if (ent[2] - ent[1] < 0x400 || Conv_Ler32(c, a + ent[1] + 4) != 0x400) {
        Conv_Erro(c, "técnica B14: tabela compartilhada sem modelo de 252 posições");
        return 0;
    }
    Conv_U32s(c, a, n + 2); /* inclui o fim que o modelo conserva como palavra 0 */
    return c->erro ? 0 : n;
}

/* Aplica no original as larguras validadas em uma cópia privada,
   conservando todos os valores originais, inclusive offsets do pai. */
static void aplicar_larguras_privadas_bt4(ConvCtx *c, conv_ofs a, conv_ofs tam,
                                         const conv_u8 *marcas, conv_ofs p) {
    while (p < tam && !c->erro) {
        conv_u8 w = marcas[p];
        if (w == 1) {
            conv_ofs inicio = p++;
            while (p < tam && marcas[p] == 1) ++p;
            Conv_Bytes(c, a + inicio, p - inicio);
        } else if (w == 2 || w == 4 || w == 8) {
            if (w == 2) Conv_U16(c, a + p);
            else if (w == 4) Conv_U32(c, a + p);
            else Conv_U64(c, a + p);
            p += w;
        } else {
            Conv_Erro(c, "prova privada B14: cobertura inválida");
        }
    }
}

static void modelo_compartilhado_bt4(ConvCtx *c, conv_ofs a, conv_ofs b) {
    ConvCtx copia;
    conv_u8 *dados, *marcas;
    conv_ofs tam = b - a;
    dados = (conv_u8 *)malloc(tam);
    marcas = (conv_u8 *)calloc(tam, 1);
    if (dados == NULL || marcas == NULL) {
        free(dados);
        free(marcas);
        Conv_Erro(c, "técnica B14: sem memória para validar o modelo compartilhado");
        return;
    }
    memcpy(dados, c->buf + a, tam);
    dados[0] = 0xFC;
    dados[1] = dados[2] = dados[3] = 0;
    Conv_Iniciar(&copia, c->nome, dados, tam, marcas);
    personagem(&copia, 0, tam, 1);
    if (copia.erro) Conv_Erro(c, "modelo compartilhado B14: %s", copia.msg);
    /* A prova por byte da cópia guia só as operações de troca originais.
       Nenhum dado nem offset da cópia privada é publicado no arquivo. */
    aplicar_larguras_privadas_bt4(c, a, tam, marcas, 4);
    free(dados);
    free(marcas);
}

/* §7.4: pacote de técnica (entradas 1..5 do topo) */
/* Pacote de técnica do BT3 com o sentinela compartilhado (nada fica cru, vale na receita estrita também; só a carga
   híbrida anota o tipo; a USA e o BT4 normal não têm essa forma): as subentradas 1 e 2 vazias e a 3
   (posicionamento, palavras u32, §7.10) começando na última palavra da tabela, o fim do pacote. BtlScene_GetPackEntry
   só lê os inícios vizinhos; a palavra é u32 nos dois papéis: a tabela converte a contagem e os inícios, e a
   subentrada 3 converte a palavra junto com as dela. Nada fica cru. Devolve 1 com ent e n preenchidos, ou 0 se o
   pacote não tem essa forma (a receita estrita decide). */
static int tecnica_tolerante(ConvCtx *c, conv_ofs a, conv_ofs b, conv_u32 *ent, conv_u32 *n) {
    conv_u32 i, m;
    if (b < a || b - a < 8) return 0;
    m = Conv_Ler32(c, a);
    if (c->erro || m < 3 || m > 0x100 || b - a < (m + 2) * 4) return 0;
    for (i = 1; i <= m + 1; i++) {
        ent[i] = Conv_Ler32(c, a + i * 4);
        if (ent[i] > b - a || (i > 1 && ent[i] < ent[i - 1])) return 0;
    }
    if (c->erro || ent[1] != (m + 1) * 4 || ent[2] != ent[1] || ent[3] != ent[1] || ent[4] <= ent[3] ||
        ent[m + 1] != b - a ||
        (c->tolerante && !Conv_Cru(c, "sentinela da tabela na subentrada 3", a + ent[1], 0, 0, 1))) return 0;
    Conv_U32s(c, a, m + 1); /* a contagem e os inícios; o sentinela vai com a subentrada 3 */
    *n = m;
    return 1;
}

static void pacote_tecnica_versao(ConvCtx *c, conv_ofs a, conv_ofs b, int bt4) {
    conv_u32 ent[0x100 + 2], n, k;
    int compartilha = 0, tolerante = bt4 ? 0 : tecnica_tolerante(c, a, b, ent, &n);
    if (!tolerante) n = Conv_Ler32(c, a);
    if (tolerante) {
        /* ent e n já vêm de tecnica_tolerante */
    } else if (bt4 && b >= a && b - a >= 8 && n >= 4 && n <= 0x100 &&
        Conv_Ler32(c, a + 4) == (n + 1) * 4) {
        n = tabela_tecnica_compartilhada_bt4(c, a, b, ent, n);
        compartilha = 1;
    } else {
        n = pacote_versao(c, a, b, ent, 0x100, bt4);
    }
    if (c->erro) {
        return;
    }
    if (n >= 1 && ent[1] != ent[2]) {
        if (compartilha) modelo_compartilhado_bt4(c, a + ent[1], a + ent[2]);
        else sub1_tecnica(c, a + ent[1], a + ent[2]);
        Conv_Onde(c, "sub %lu", 1);
        if (c->erro) {
            return;
        }
    }
    if (n >= 2 && ent[2] != ent[3]) {
        Conv_Erro(c, "técnica em 0x%lX: subentrada 2 não determinada", (unsigned long)a);
        return;
    }
    if (n >= 3 && ent[3] != ent[4]) {
        Conv_U32Entrada(c, a + ent[3], a + ent[4]); /* §7.10: posicionamento, f32 */
    }
    if (n < 4) {
        if (bt4) Conv_RestoBytes(c, a + ent[n + 1], b);
        return;
    }
    k = conjunto_versao(c, a, ent, n, 4, bt4);
    if (!c->erro && k != n + 1) {
        Conv_Erro(c, "técnica em 0x%lX: o conjunto consumiu %lu de %lu entradas", (unsigned long)a, (unsigned long)(k - 1),
                  (unsigned long)n);
    }
    if (bt4 && !c->erro) Conv_RestoBytes(c, a + ent[n + 1], b);
}

/* Última palavra do parâmetro 16b alcança o cabeçalho nulo da
   habilidade seguinte. EftLine_SetKey lê scroll[2], 0x195130..0x195220.
   A cópia privada estende só o limite, não os offsets publicados. */
static void tecnica_palavra_seguinte_bt4(ConvCtx *c, conv_ofs a, conv_ofs b) {
    ConvCtx copia;
    conv_u8 *dados, *marcas;
    conv_u32 n = Conv_Ler32(c, a), i;
    conv_ofs tam = b - a + 4;
    if (b < a || b > c->tam || c->tam - b < 4 || !n || n > 256 ||
        b - a < (n + 2) * 4 || Conv_Ler32(c, a + (n + 1) * 4) != b - a ||
        Conv_Ler32(c, a + n * 4) > b - a || b - a - Conv_Ler32(c, a + n * 4) != 0x80 ||
        Conv_Ler32(c, b) != 0) {
        Conv_Erro(c, "habilidade B14: palavra compartilhada fora da forma reconhecida");
        return;
    }
    dados = (conv_u8 *)malloc(tam);
    marcas = (conv_u8 *)calloc(tam, 1);
    if (!dados || !marcas) {
        free(dados);
        free(marcas);
        Conv_Erro(c, "habilidade B14: memória para a prova privada");
        return;
    }
    memcpy(dados, c->buf + a, tam);
    for (i = 0; i < 4; i++) dados[(n + 1) * 4 + i] = (conv_u8)(tam >> (i * 8));
    Conv_Iniciar(&copia, c->nome, dados, tam, marcas);
    pacote_tecnica_versao(&copia, 0, tam, 1);
    if (copia.erro) Conv_Erro(c, "habilidade B14: %s", copia.msg);
    if (!c->erro && (marcas[tam - 4] != 4 || marcas[tam - 3] != CONV_CONT ||
                     marcas[tam - 2] != CONV_CONT || marcas[tam - 1] != CONV_CONT)) {
        Conv_Erro(c, "habilidade B14: a extensão não é uma palavra u32 viva");
    }
    if (!c->erro) aplicar_larguras_privadas_bt4(c, a, tam, marcas, 0);
    free(dados);
    free(marcas);
}

static void pacote_tecnica(ConvCtx *c, conv_ofs a, conv_ofs b) {
    pacote_tecnica_versao(c, a, b, 0);
}

static void pacote_tecnica_bt4(ConvCtx *c, conv_ofs a, conv_ofs b) {
    pacote_tecnica_versao(c, a, b, 1);
}

/* Um contexto explícito dos parâmetros pode excluir câmeras que nenhum
   tipo de técnica usa. O censo confere os metadados antes de escolhê-lo. */
static void cameras_pacote_bt4(ConvCtx *c, conv_ofs a, conv_ofs b, conv_ofs fim,
                              conv_u32 maximo, conv_u32 esperado, conv_u32 mascara);

/* §7.5: pacote do personagem (entrada 6 do topo) */
static conv_u32 tabela_efeitos_personagem(ConvCtx *c, conv_ofs a, conv_ofs b, conv_ofs fim, conv_u32 *ent) {
    conv_u32 n = Conv_Ler32(c, a), ini = Conv_Ler32(c, a + 4), i, bits, sentinela;
    /* GetCharPackEntry/GetPackEntry usam somente o início. Em alguns mods,
       9..11 estão desativadas pelos bits do próprio pacote e não há sentinela.
       Aceitar só essa variante delimitada: oito recursos em ordem, índices
       restantes zerados ou iguais ao fim, bits 7..9 desligados. O bloco
       de bits precisa apontar para si mesmo, como TestCharPackBit o lê. */
    if (!c->erro && n == 11 && (ini == 0x30 || ini == 0x40) && b - a >= ini) {
        for (i = 1; i <= 11; i++) ent[i] = Conv_Ler32(c, a + i * 4);
        sentinela = ini == 0x40 ? Conv_Ler32(c, a + 48) : 0;
        if (!c->erro && ent[1] + 8 <= ent[2] && ent[2] <= b - a) {
            bits = Conv_Ler32(c, a + ent[1]);
            if (Conv_Ler32(c, a + ent[1] + 4) == 0 && !(bits & 0x380) && ent[8] <= fim - a &&
                ((ent[10] == 0 && ent[11] == 0 && ini == 0x30) ||
                 (ent[10] == ent[9] && ent[11] == ent[9] && ini == 0x40 &&
                  sentinela >= ent[8] && sentinela <= ent[9] && !(sentinela & 3)))) {
                /* A palavra 12 pode conservar um fim antigo dentro da
                   câmera. Com 9..11 desativadas, nenhum consumidor a
                   consulta; o limite usado nunca ultrapassa o arquivo. */
                for (i = 2; i <= 9; i++) {
                    if (ent[i] < ent[i - 1]) {
                        Conv_Erro(c, "efeitos do personagem: início fora de ordem");
                        return 0;
                    }
                }
                Conv_U32s(c, a, ini / 4);
                /* Só as três câmeras são lidas no último recurso. Um fim
                   antigo além da origem não fornece bytes adicionais. */
                if (ent[9] > fim - a) ent[9] = (conv_u32)(fim - a);
                return c->erro ? 0 : 8;
            }
        }
    }
    return pacote(c, a, b, ent, 11);
}

/* Escolher o limite antes de converter. Uma cauda física maior não torna
   completos os bytes opacos de uma chave cujo último campo já cabe no
   limite original. Conv_Camera conserva a receita anterior nesse caso. */
static int camera_cabe(ConvCtx *c, conv_ofs a, conv_ofs b) {
    conv_u32 canais, n, pose, i;
    conv_ofs tam;
    if (b < a || b - a < 0x24) return 0;
    tam = b - a;
    canais = Conv_Ler32(c, a + 8);
    n = Conv_Ler32(c, a + 12);
    pose = Conv_Ler32(c, a + 24);
    if (c->erro || n > 64 || canais > tam || n > (tam - canais) / 16 ||
        pose > tam || tam - pose < 32) return 0;
    for (i = 0; i < n; i++) {
        conv_ofs ch = a + canais + i * 16;
        conv_u32 inicio = Conv_Ler32(c, ch + 4), k = Conv_Ler32(c, ch + 8);
        if (c->erro || k > 4096 || inicio > tam || (k &&
            (tam - inicio < 12 || k - 1 > (tam - inicio - 12) / 32))) return 0;
    }
    return 1;
}

/* EftShotTechMgr_Init/EftRushShotMgr_Init comparam somente os pares 1..4.
   Na variante com 9..11 desativadas, a câmera é o último recurso. Alguns
   mods deixam os limites seguintes antigos, mas conservam os campos lidos
   dentro do pacote externo. Não usar esses limites como inícios ativos. */
static void cameras_personagem(ConvCtx *c, conv_ofs x, conv_ofs y, conv_ofs fim, int ultima) {
    conv_u32 sub[10], inicio[4], n, j, k, ini;
    int estrita = 1;
    if (ultima && y - x >= 0x40 && Conv_Ler32(c, x) == 4 && Conv_Ler32(c, x + 4) == 0x40) {
        for (j = 1; j <= 5; j++) sub[j] = Conv_Ler32(c, x + j * 4);
        /* Uma única câmera, no segundo espaço, pode continuar na cauda
           física do file[2]. Os outros pares precisam estar vazios e os
           três limites finais precisam coincidir com o fim interno. */
        if (fim > y && sub[1] == 0x40 && sub[2] == 0x40 &&
            sub[3] == y - x && sub[4] == sub[3] && sub[5] == sub[3]) estrita = 0;
        for (j = 1; j <= 5; j++) {
            if (sub[j] > y - x || (j > 1 && sub[j] < sub[j - 1])) estrita = 0;
        }
        for (j = 1; j <= 3 && estrita; j++) {
            if (sub[j] != sub[j + 1] &&
                !camera_cabe(c, x + sub[j], x + sub[j + 1])) estrita = 0;
        }
        if (!c->erro && !estrita) {
            /* Conferir todos os inícios antes de trocar a tabela. O quarto
               índice só distingue a terceira câmera de NULL; o quinto não
               é consultado. Nenhum campo da câmera pode sair da origem. */
            /* Modo tolerante: a câmera ativa cujo início passa do fim do pacote (depois
               do fim do arquivo, ou numa soma de 32 bits que volta para antes do
               pacote) não tem bytes próprios no pacote. Um início fora de ordem dentro
               do pacote continua recusado: os bytes dele ficariam crus. Fica sem conversão: o leitor
               do jogo segue o mesmo ponteiro que no PS2 e lê o que estiver lá (os
               bytes de outro recurso, convertidos pela receita dele, ou o resto do
               buffer). As outras câmeras seguem a receita, com o limite na próxima
               câmera que ficou. */
            conv_u8 fora[4] = {0, 0, 0, 0}, sobre[4] = {0, 0, 0, 0};
            ini = 0x40;
            for (j = 1; j <= 3; j++) {
                if (sub[j] == sub[j + 1]) continue;
                inicio[j] = sub[j] & ~3U;
                if (inicio[j] < ini || inicio[j] >= fim - x) {
                    /* o ponteiro do jogo é de 32 bits: a soma pode voltar para antes do pacote */
                    conv_u32 alvo = (conv_u32)(x + inicio[j]);
                    if (inicio[j] >= fim - x &&
                        Conv_Cru(c, "câmera com início fora do pacote", alvo, 0, alvo >= fim ? 0x24 : 0, 1)) {
                        fora[j] = 1;
                        continue;
                    }
                    Conv_Erro(c, "câmeras do personagem: início ativo fora do pacote");
                    return;
                }
                ini = inicio[j] + 1;
            }
            Conv_U32s(c, x, 0x40 / 4);
            for (j = 1; j <= 3 && !c->erro; j++) {
                conv_ofs limite = fim;
                /* A igualdade usa os índices originais, inclusive seus bits
                   baixos. O arredondamento é só do ponteiro devolvido. */
                if (sub[j] == sub[j + 1] || fora[j] || sobre[j]) continue;
                for (k = j + 1; k <= 3; k++) {
                    if (sub[k] != sub[k + 1] && !fora[k]) {
                        limite = x + inicio[k];
                        break;
                    }
                }
                if (c->tolerante && limite > x + inicio[j] && limite - (x + inicio[j]) < 0x24) {
                    /* Modo tolerante: o início da câmera seguinte cai dentro do cabeçalho (0x24) desta (câmeras
                       sobrepostas). O leitor segue o ponteiro desta câmera e lê o cabeçalho, os canais e a pose pelos
                       deslocamentos dela, por cima dos bytes que a tabela dá à seguinte; as câmeras que começam dentro
                       do cabeçalho são o mesmo trecho, lido por outro ponteiro (as mesmas palavras u32). Esta câmera
                       cobre até a próxima que começa depois do cabeçalho (ou até o fim) e só vale se cabe inteira nele. */
                    conv_ofs lim2 = fim;
                    conv_u8 marca[4];
                    memcpy(marca, sobre, sizeof(marca));
                    for (k = j + 1; k <= 3; k++) {
                        if (sub[k] == sub[k + 1] || fora[k]) continue;
                        if (inicio[k] >= inicio[j] + 0x24) {
                            lim2 = x + inicio[k];
                            break;
                        }
                        sobre[k] = 1;
                    }
                    if (camera_cabe(c, x + inicio[j], lim2) &&
                        Conv_Cru(c, "câmera sobreposta à seguinte", x + inicio[j], 0, 0, 1)) {
                        limite = lim2;
                    } else {
                        memcpy(sobre, marca, sizeof(marca));
                    }
                }
                /* O limite original tem precedência quando já contém os
                   campos lidos. Evita ampliar chaves curtas antigas só
                   porque há mais bytes físicos depois delas. */
                if (sub[j + 1] > inicio[j] && sub[j + 1] <= limite - x &&
                    camera_cabe(c, x + inicio[j], x + sub[j + 1])) limite = x + sub[j + 1];
                Conv_Camera(c, x + inicio[j], limite);
            }
            if (!c->erro) Conv_RestoBytes(c, x + 0x40, fim);
            return;
        }
    }
    n = pacote(c, x, y, sub, 8);
    for (j = 1; j <= n && !c->erro; j++) {
        if (sub[j] == sub[j + 1]) continue;
        if (c->tolerante && sub[j + 1] > sub[j] && sub[j + 1] - sub[j] < 0x24) {
            /* Modo tolerante: o espaço da câmera j é menor que o cabeçalho (0x24), porque o início da seguinte cai dentro
               dele (câmeras sobrepostas). O leitor segue o ponteiro da j e lê o cabeçalho, os canais e a pose pelos
               deslocamentos dela, por cima dos bytes que a tabela dá à seguinte: a câmera j é a que cobre até a próxima
               câmera que começa depois do cabeçalho (ou o fim do pacote), e as que começam dentro dele são o mesmo trecho,
               lido com outro ponteiro (as mesmas palavras u32). Só vale se a câmera cabe inteira nesse limite. */
            conv_u32 lim = sub[n + 1], k, k2, cab = sub[j] + 0x24;
            for (k = j + 1; k <= n; k++) {
                if (sub[k] != sub[k + 1] && sub[k] >= cab) {
                    lim = sub[k];
                    break;
                }
            }
            if (lim <= y - x && camera_cabe(c, x + sub[j], x + lim) &&
                Conv_Cru(c, "câmera sobreposta à seguinte", x + sub[j], 0, 0, 1)) {
                Conv_Camera(c, x + sub[j], x + lim);
                for (k2 = j + 1; k2 <= n && sub[k2] < cab; k2++) {
                    j = k2; /* as que começam dentro do cabeçalho já foram lidas com ele */
                }
                continue;
            }
        }
        Conv_Camera(c, x + sub[j], x + sub[j + 1]);
    }
}

static void pacote_personagem_versao(ConvCtx *c, conv_ofs a, conv_ofs b, conv_ofs fim, int bt4, int so_camera2) {
    conv_u32 ent[16], sub[16], n, i, m, j;
    n = bt4 ? pacote_versao(c, a, b, ent, 11, 1) : tabela_efeitos_personagem(c, a, b, fim, ent);
    for (i = 1; i <= n && !c->erro; i++) {
        conv_ofs x = a + ent[i], y = a + ent[i + 1];
        if (x == y) {
            continue;
        }
        switch (i) {
        case 1: /* §7.11: bits, deslocamento, resto nunca lido */
            Conv_U32s(c, x, 2);
            Conv_RestoBytes(c, x, y);
            break;
        case 3: case 4:
            /* §7.5.1: um modelo (e texturas) quando alguma rajada do file[0] tem tipo 2 ou 3; senão emissores.
               No arquivo: a entrada 1 começa como um file[0] (nenhuma máscara de emissores do disco é 0xFC) */
            if (Conv_Ler32(c, x) >= 1 && y - x >= 12 && parece_modelo(c, x + Conv_Ler32(c, x + 4), y)) {
                m = pacote(c, x, y, sub, 2);
                if (!c->erro) {
                    Conv_Personagem(c, x + sub[1], sub[2] - sub[1]);
                }
                if (!c->erro && m >= 2 && sub[2] != sub[3]) {
                    Conv_TexFile(c, x + sub[2], x + sub[3], 0);
                }
                break;
            }
            pacote_conjunto(c, x, y, 1, bt4);
            break;
        case 2: case 7: case 9: case 11:
            pacote_conjunto(c, x, y, 1, bt4);
            break;
        case 6: /* onda de choque: sprites e texturas */
            m = pacote(c, x, y, sub, 2);
            for (j = 1; j <= m && !c->erro; j++) {
                if (sub[j] != sub[j + 1]) {
                    if (j == 1) {
                        sprites_versao(c, x + sub[j], x + sub[j + 1], bt4);
                    } else {
                        Conv_TexFile(c, x + sub[j], x + sub[j + 1], 0);
                    }
                }
            }
            break;
        case 8: { /* câmeras das técnicas */
            conv_ofs fimcam = y;
            if (so_camera2) {
                /* Só a câmera da técnica 3: tipos 2/9 são os consumidores
                   de pack 8, EftShotTech e EftRushShot, no MIPS B14. */
                cameras_pacote_bt4(c, x, y, y, 8, 0, 2);
                break;
            }
            if (!bt4) {
                cameras_personagem(c, x, y, n == 8 ? fim : b, n == 8);
                break;
            }
            {
                conv_u32 nc = Conv_Ler32(c, x), fimc, k;
                if (nc && nc <= 8 && y - x >= (nc + 2) * 4) {
                    fimc = Conv_Ler32(c, x + (nc + 1) * 4);
                    if (fimc > y - x) {
                        /* 02204: a câmera alcança a cauda física do pacote
                           pessoal. GetPackEntry não limita pelo pai, e
                           FixupAnim/EvalAnim usam a base da própria câmera
                           (0x23D1E8..0x23D3F0). Nada posterior pode ocupar
                           a região que a câmera passa a consumir. */
                        if (fimc > b - x) {
                            Conv_Erro(c, "câmeras dos efeitos B14: fim fora do pacote físico");
                            break;
                        }
                        for (k = i + 1; k <= n; k++) {
                            if (ent[k] != ent[k + 1]) {
                                Conv_Erro(c, "câmeras dos efeitos B14: extensão sobre outra subentrada");
                                break;
                            }
                        }
                        fimcam = x + fimc;
                    }
                }
            }
            m = pacote(c, x, fimcam, sub, 8);
            for (j = 1; j <= m && !c->erro; j++) {
                if (sub[j] != sub[j + 1]) {
                    if (bt4 && Conv_Ler32(c, x + sub[j]) != 0x6E414D43u) {
                        Conv_Erro(c, "câmeras dos efeitos B14: assinatura CMAn ausente");
                        break;
                    }
                    Conv_Camera(c, x + sub[j], x + sub[j + 1]);
                }
            }
            break;
        }
        case 10:
            if (bt4) {
                /* EftBlade_FindDef, SLUS B14 0x19D230..0x19D258,
                   busca a subentrada 10 em obj+0x58. EftBlade_Update
                   lê base/tip em 0x19C8E4..0x19C910; o desenho usa
                   color e layer como na USA. EftBladeDef tem 0x40. */
                if (y - x != 0x40 || Conv_Ler32(c, x + 0x30) > 3 ||
                    Conv_Ler32(c, x + 0x34) >= 250) {
                    Conv_Erro(c, "rastro B14: tamanho, camada ou personagem inválido");
                    break;
                }
                Conv_U32s(c, x, 14); /* três Vec4, camada e personagem */
                Conv_Bytes(c, x + 0x38, 8); /* sem leitor */
                break;
            }
            /* A USA não tem esta subentrada determinada. */
            Conv_Erro(c, "pacote do personagem: subentrada 10 não determinada");
            break;
        default:
            Conv_Erro(c, "pacote do personagem: subentrada %lu não determinada", (unsigned long)i);
            break;
        }
        Conv_Onde(c, "sub %lu", (unsigned long)i);
    }
    if (bt4 && !c->erro) Conv_RestoBytes(c, a + ent[n + 1], b);
    if (!bt4 && !c->erro && n == 8) Conv_RestoBytes(c, a + ent[9], b);
}

static void pacote_personagem(ConvCtx *c, conv_ofs a, conv_ofs b, conv_ofs fim) {
    pacote_personagem_versao(c, a, b, fim, 0, 0);
}

static void pacote_personagem_bt4(ConvCtx *c, conv_ofs a, conv_ofs b) {
    pacote_personagem_versao(c, a, b, b, 1, 0);
}

/* Modo tolerante: um pacote de técnica todo de zeros (contagem 0, nenhuma entrada; 16 bytes na BR 02652). A receita
   estrita recusa a contagem 0. Zeros valem o mesmo em qualquer largura, e o leitor (BtlScene_GetPackEntry) só lê palavras
   do pacote, as dele (zero) e as primeiras do seguinte, que o vizinho converte como u32 (a tabela dele). Nada fica
   diferente do que o PS2 lê. */
static int pacote_nulo(ConvCtx *c, conv_ofs a, conv_ofs b) {
    conv_ofs p;
    if (!c->tolerante || c->erro || b < a || b - a < 4) return 0;
    for (p = a; p < b; p++) {
        if (c->buf[p] != 0) return 0;
    }
    if (!Conv_Cru(c, "pacote de técnica nulo", a, 0, 0, 1)) return 0;
    Conv_Bytes(c, a, b - a);
    return 1;
}

void Conv_PersonagemEfeitos(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    conv_u32 ent[8], n, i;
    int antes = c->tex_modo;
    c->tex_modo = 2;
    n = tabela_slot(c, base, tam, ent, 6);
    if (!c->erro && n != 6) {
        Conv_Erro(c, "file[2] com %lu entradas (esperado 6)", (unsigned long)n);
    }
    for (i = 1; i <= n && !c->erro; i++) {
        if (ent[i] != ent[i + 1]) {
            if (i == 6) pacote_personagem(c, base + ent[i], base + ent[i + 1], base + tam);
            else if (!pacote_nulo(c, base + ent[i], base + ent[i + 1])) pacote_tecnica(c, base + ent[i], base + ent[i + 1]);
            Conv_Onde(c, "entrada %lu", (unsigned long)i);
        }
    }
    if (!c->erro) Conv_RestoBytes(c, base + ent[n + 1], base + tam);
    c->tex_modo = antes;
}

/* B14 conserva as seis entradas lidas por BtlObj_BindTables e acrescenta
   uma sétima vazia ou com dezesseis bytes nulos (02051). O MIPS
   0x24FC7C..0x24FCB4 só instala as cinco técnicas e o pacote 6. */
static void personagem_efeitos_bt4(ConvCtx *c, conv_ofs base, conv_ofs tam, int contexto) {
    conv_u32 ent[9], n, i;
    if (Conv_Ler32(c, base) == 6) {
        n = Conv_Tabela(c, base, tam, ent, 6);
    } else {
        n = Conv_Tabela(c, base, tam, ent, 7);
        if (!c->erro && (n != 7 || (ent[8] - ent[7] != 0 && ent[8] - ent[7] != 16))) {
            Conv_Erro(c, "efeitos B14: última entrada deve ser vazia ou dezesseis bytes nulos");
        }
        if (!c->erro) Conv_Zeros(c, base + ent[7], base + ent[8], "reserva dos efeitos B14");
    }
    if (!c->erro && (contexto & 2) && ent[1] == ent[2]) {
        Conv_Erro(c, "habilidade B14: primeira habilidade vazia não compartilha palavra");
    }
    for (i = 1; i <= 6 && !c->erro; i++) {
        if (ent[i] != ent[i + 1]) {
            if ((contexto & 2) && i == 1) {
                conv_ofs x = base + ent[2];
                if (ent[3] - ent[2] != 16 || Conv_Ler32(c, x) != 0 ||
                    Conv_Ler32(c, x + 4) != 16 || Conv_Ler32(c, x + 8) || Conv_Ler32(c, x + 12)) {
                    Conv_Erro(c, "habilidade B14: segunda habilidade não é o pacote nulo");
                } else {
                    tecnica_palavra_seguinte_bt4(c, base + ent[1], x);
                }
            } else if ((contexto & 2) && i == 2) {
                Conv_Bytes(c, base + ent[2] + 4, 12); /* a palavra 0 pertence também a scroll[2] */
            } else if (i == 6 && (contexto & 1)) {
                pacote_personagem_versao(c, base + ent[i], base + ent[i + 1], base + ent[i + 1], 1, 1);
            } else {
                (i == 6 ? pacote_personagem_bt4 : pacote_tecnica_bt4)(c, base + ent[i], base + ent[i + 1]);
            }
            Conv_Onde(c, "entrada %lu", (unsigned long)i);
        }
    }
}

void Conv_PersonagemEfeitosBT4(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    personagem_efeitos_bt4(c, base, tam, 0);
}

/* Receita de TESTE (nunca release): liga o modo teste, roda a receita de sempre e desliga, mesmo com erro. */
void Conv_PersonagemEfeitosTesteBT4(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    sTesteCameraBT4 = 1;
    personagem_efeitos_bt4(c, base, tam, 0);
    sTesteCameraBT4 = 0;
}

/* Contrato adicional: os tipos das técnicas 2..4, nos metadados, só
   permitem consultar a câmera 2. Não usar só por uma CMAn ser inválida. */
void Conv_EfeitosCamera2BT4(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    personagem_efeitos_bt4(c, base, tam, 1);
}

/* Contrato adicional: a segunda habilidade (slot 1) tem tipo -1 nos metadados e
   não interpreta seu pacote. O censo valida essa condição primeiro. */
void Conv_EfeitosHabilidade2VaziaBT4(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    personagem_efeitos_bt4(c, base, tam, 2);
}

/* ------------------------------------------------------------------ file[1] */

/* §6.1, §6.2: só a tabela e o cabeçalho de cada contêiner BPE; o fluxo comprimido é todo byte, e a animação
   se converte depois de descomprimida (Conv_Animacao, chamada por BtlObjAnim_Load). */
void Conv_PersonagemAnim(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    static conv_u32 ent[0x200 + 2];
    conv_u32 n, i, fim;
    n = Conv_Ler32(c, base);
    if (c->erro || n == 0 || n > 0x200 || tam < (n + 2) * 4) {
        Conv_Erro(c, "animações: tabela curta ou contagem inválida");
        return;
    }
    fim = Conv_Ler32(c, base + (n + 1) * 4);
    if (fim > tam || fim < (n + 2) * 4) {
        Conv_Erro(c, "animações: fim fora do arquivo");
        return;
    }
    /* BObjFile_GetEntry usa os pares de índices. BtlObjAnim_Load passa só
       o início a Bpe_Decode, que termina em packSize; não lê a cauda AFS. */
    n = Conv_Tabela(c, base, fim, ent, 0x200);
    for (i = 1; i <= n && !c->erro; i++) {
        conv_ofs a = base + ent[i], b = base + ent[i + 1];
        conv_u32 pack;
        if (a == b) {
            continue;
        }
        if (b - a < 8) {
            Conv_Erro(c, "BPE da entrada %lu: cabeçalho curto", (unsigned long)i);
            break;
        }
        Conv_U32(c, a);
        pack = Conv_U32(c, a + 4);
        if (!c->erro && pack > b - a - 8) {
            Conv_Erro(c, "BPE da entrada %lu: fluxo de 0x%lX passa do fim", (unsigned long)i, (unsigned long)pack);
            break;
        }
        /* o fluxo e o resto da entrada: Conv_BytesEntrada (há bytes não nulos depois do fluxo, que o decodificador não lê) */
        Conv_Bytes(c, a + 8, b - a - 8);
    }
    if (!c->erro) Conv_Bytes(c, base + fim, tam - fim);
}

/* 01896, animação 261: o volume vivo começa no último evento. Separar
   as duas vistas antes de recomprimir mantém eventos, volumes e trilhas;
   não exige conversão nem reparo adicional na abertura pelo console. */
static int volume_animacao_separar_bt4(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    conv_u8 volumes[256], *dados, *marcas;
    conv_u32 eventos, i, mudar = 0;
    conv_ofs cab, origem, destino;
    ConvCtx copia;
    anim_volumes_bt4(c, base, base + tam, volumes);
    if (c->erro) return -1;
    eventos = c->buf[base + 1];
    cab = 0x94 + eventos * 16;
    origem = cab - 16;
    destino = cab;
    for (i = 0; i < eventos; i++) if (volumes[i]) {
        conv_ofs v = (conv_ofs)Conv_Ler16(c, base + 0x94 + i * 16 + 10) * 4;
        if (v < cab) {
            if (v != origem) {
                Conv_Erro(c, "animação B14: outra sobreposição de volume com eventos");
                return -1;
            }
            mudar = 1;
        }
    }
    if (!mudar) return 0;
    if (tam > 0x10000 || destino > tam || 32 > tam - destino) {
        Conv_Erro(c, "animação B14: sem espaço para separar volume e evento");
        return -1;
    }
    /* A validação privada abaixo exige que nenhum outro leitor ocupe
       o destino e confere o grafo inteiro já com suas vistas separadas. */
    dados = (conv_u8 *)malloc(tam);
    marcas = (conv_u8 *)calloc(tam, 1);
    if (!dados || !marcas) {
        free(dados); free(marcas);
        Conv_Erro(c, "animação B14: memória para separar o volume");
        return -1;
    }
    memcpy(dados, c->buf + base, tam);
    memmove(dados + destino, dados + origem, 32);
    for (i = 0; i < eventos; i++) if (volumes[i] &&
            (conv_ofs)Conv_Ler16(c, base + 0x94 + i * 16 + 10) * 4 == origem) {
        dados[0x94 + i * 16 + 10] = (conv_u8)(destino / 4);
        dados[0x94 + i * 16 + 11] = (conv_u8)(destino / 1024);
    }
    Conv_Iniciar(&copia, c->nome, dados, tam, marcas);
    animacao_bt4(&copia, 0, tam);
    if (copia.erro) Conv_Erro(c, "animação B14: volume separado: %s", copia.msg);
    if (!c->erro) {
        memmove(c->buf + base + destino, c->buf + base + origem, 32);
        for (i = 0; i < eventos; i++) if (volumes[i] &&
                (conv_ofs)Conv_Ler16(c, base + 0x94 + i * 16 + 10) * 4 == origem) {
            c->buf[base + 0x94 + i * 16 + 10] = (conv_u8)(destino / 4);
            c->buf[base + 0x94 + i * 16 + 11] = (conv_u8)(destino / 1024);
        }
    }
    free(dados); free(marcas);
    return c->erro ? -1 : 1;
}

/* Mantém o formato do banco e todos os offsets externos. Só o fluxo que
   precisa separar um volume de evento é preparado e recomprimido no PC. */
void Conv_AnimacoesBancoBT4(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    conv_u32 ent[514], n, i;
    n = Conv_Tabela(c, base, tam, ent, 512);
    for (i = 1; i <= n && !c->erro; i++) {
        conv_ofs a = base + ent[i], b = base + ent[i + 1], novo;
        conv_u32 raw, pack;
        conv_u8 *origem, *dados, *fluxo;
        ConvCtx copia;
        int mudou;
        if (a == b) continue;
        if (b - a < 8) {
            Conv_Erro(c, "banco B14: cabeçalho BPE curto");
            break;
        }
        raw = Conv_U32(c, a);
        pack = Conv_U32(c, a + 4);
        if (c->erro || pack > b - a - 8 || (raw && (raw < 148 || raw > 0x10000))) {
            Conv_Erro(c, "banco B14: limites do BPE da animação %lu", (unsigned long)i);
            break;
        }
        if (!raw) { Conv_Bytes(c, a + 8, b - a - 8); continue; }
        origem = (conv_u8 *)malloc(raw);
        dados = (conv_u8 *)malloc(raw);
        fluxo = (conv_u8 *)malloc(b - a - 8);
        if (!origem || !dados || !fluxo) {
            free(origem); free(dados); free(fluxo);
            Conv_Erro(c, "banco B14: memória para conferir animação");
            break;
        }
        if (!Conv_BpeAbrir(c->buf + a + 8, pack, origem, raw)) {
            Conv_Erro(c, "banco B14: fluxo BPE inválido na animação %lu", (unsigned long)i);
        } else {
            memcpy(dados, origem, raw);
            Conv_Iniciar(&copia, c->nome, dados, raw, NULL);
            mudou = volume_animacao_separar_bt4(&copia, 0, raw);
            if (mudou < 0) Conv_Erro(c, "banco B14: %s", copia.msg);
            if (mudou > 0 && !c->erro) {
                novo = Conv_BpeRegravar(c->buf + a + 8, pack, origem, dados, raw, fluxo, b - a - 8);
                if (!novo) Conv_Erro(c, "banco B14: animação normalizada não cabe no BPE original");
                else {
                    c->buf[a + 4] = (conv_u8)(novo >> 24);
                    c->buf[a + 5] = (conv_u8)(novo >> 16);
                    c->buf[a + 6] = (conv_u8)(novo >> 8);
                    c->buf[a + 7] = (conv_u8)novo;
                    memcpy(c->buf + a + 8, fluxo, novo);
                }
            }
        }
        free(origem); free(dados); free(fluxo);
        if (!c->erro) Conv_Bytes(c, a + 8, b - a - 8);
    }
}

/* uma animação descomprimida inteira */
void Conv_BobjAnim(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    animacao(c, base, base + tam);
}

/* A pose do visor é carregada sem BPE por SLUS B14 0x26BF0C:
   arquivo 0xF3C + personagem, instalado em obj+0x754 antes de PlayModel.
   Os números têm o formato das animações B14 já descrito pelos leitores. */
void Conv_PoseBT4(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    animacao_bt4(c, base, base + tam);
}

/* Uma pose sem BPE pode ter a primeira trilha sobre os eventos (00738).
   Os dois leitores usam larguras diferentes: separar a trilha numa cauda
   nula conserva todos os campos, sem apagar evento nem perder o osso.
   Só esta receita explícita muda o offset da trilha; o tamanho é fixo. */
void Conv_PoseVistasBT4(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    conv_ofs origem = 0x94, fim, trilha, destino, i;
    conv_u32 eventos, flags, chaves;
    conv_u8 volumes[256], *dados, *marcas;
    ConvCtx copia;
    if (tam < 0xA4 || tam > 0x10000 || !Conv_Cabe(c, base, tam, "pose com duas vistas")) {
        Conv_Erro(c, "pose B14: limites para separar as vistas");
        return;
    }
    eventos = c->buf[base + 1];
    if (!eventos || eventos > (tam - 0x94) / 16 || Conv_Ler16(c, base + 6) * 4 != origem) {
        Conv_Erro(c, "pose B14: primeira trilha sobre os eventos esperada");
        return;
    }
    flags = Conv_Ler16(c, base + origem);
    chaves = Conv_Ler16(c, base + origem + 2);
    trilha = 4 + (conv_ofs)chaves * (flags & 1 ? 8 : 24) +
             ((flags & 1) && chaves > 1 ? (conv_ofs)chaves * 2 : 0);
    if (!chaves || trilha > tam - origem) {
        Conv_Erro(c, "pose B14: trilha compartilhada fora do arquivo");
        return;
    }
    fim = origem + eventos * 16;
    if (fim < origem + trilha) fim = origem + trilha;
    anim_volumes_bt4(c, base, base + tam, volumes);
    for (i = 0; i < eventos && !c->erro; i++) if (volumes[i]) {
        conv_ofs v = (conv_ofs)Conv_Ler16(c, base + origem + i * 16 + 10) * 4;
        if (v > tam || 32 > tam - v) Conv_Erro(c, "pose B14: volume fora do arquivo");
        else if (fim < v + 32) fim = v + 32;
    }
    for (i = 0; i < 71 && !c->erro; i++) {
        conv_ofs t = (conv_ofs)Conv_Ler16(c, base + 6 + i * 2) * 4, bytes;
        conv_u32 fl, n;
        if (!t || t == origem) continue;
        if (t < origem + eventos * 16 || t > tam || 4 > tam - t) {
            Conv_Erro(c, "pose B14: outra trilha sobre os eventos ou fora do arquivo");
            break;
        }
        fl = Conv_Ler16(c, base + t);
        n = Conv_Ler16(c, base + t + 2);
        bytes = 4 + (conv_ofs)n * (fl & 1 ? 8 : 24) + ((fl & 1) && n > 1 ? (conv_ofs)n * 2 : 0);
        if (!n || bytes > tam - t) Conv_Erro(c, "pose B14: outra trilha fora do arquivo");
        else if (fim < t + bytes) fim = t + bytes;
    }
    destino = (fim + 3) & ~(conv_ofs)3;
    if (!c->erro && (destino > tam || trilha > tam - destino)) {
        Conv_Erro(c, "pose B14: sem cauda para separar as vistas");
    }
    for (i = destino; i < tam && !c->erro; i++) if (c->buf[base + i]) {
        Conv_Erro(c, "pose B14: cauda para as vistas não é nula");
    }
    if (c->erro) return;
    dados = (conv_u8 *)malloc(tam);
    marcas = (conv_u8 *)calloc(tam, 1);
    if (!dados || !marcas) {
        free(dados); free(marcas);
        Conv_Erro(c, "pose B14: memória para separar as vistas");
        return;
    }
    memcpy(dados, c->buf + base, tam);
    memcpy(dados + destino, dados + origem, trilha);
    for (i = 0; i < 71; i++) if (Conv_Ler16(c, base + 6 + i * 2) * 4 == origem) {
        dados[6 + i * 2] = (conv_u8)(destino / 4);
        dados[7 + i * 2] = (conv_u8)(destino / 1024);
    }
    Conv_Iniciar(&copia, c->nome, dados, tam, marcas);
    animacao_bt4(&copia, 0, tam);
    if (copia.erro) Conv_Erro(c, "pose B14: vistas separadas: %s", copia.msg);
    if (!c->erro) {
        /* Refazer a separação little-endian, depois aplicar a receita comum
           no contexto original para produzir também o mapa de bits. */
        memcpy(c->buf + base + destino, c->buf + base + origem, trilha);
        for (i = 0; i < 71; i++) if (Conv_Ler16(c, base + 6 + i * 2) * 4 == origem) {
            c->buf[base + 6 + i * 2] = (conv_u8)(destino / 4);
            c->buf[base + 7 + i * 2] = (conv_u8)(destino / 1024);
        }
        animacao_bt4(c, base, base + tam);
    }
    free(dados); free(marcas);
}

/* Metadados separados do B14: BtlObj_BindTables usa estes deslocamentos
   na segunda seção. Nenhuma tabela BT3 passa por esta receita. */
typedef struct CameraIntervaloBT4 {
    conv_ofs ini, fim;
} CameraIntervaloBT4;

static void camera_intervalo_bt4(ConvCtx *c, CameraIntervaloBT4 *v, conv_u32 *n,
                                conv_ofs a, conv_ofs b, conv_ofs ini, conv_ofs tam) {
    if (c->erro) return;
    if (ini < a || ini > b || tam > b - ini || (ini | tam) & 3 || *n == 201) {
        Conv_Erro(c, "câmeras B14: referência fora do arquivo, desalinhada ou excessiva");
        return;
    }
    v[*n].ini = ini;
    v[*n].fim = ini + tam;
    ++*n;
}

/* FixupAnim/EvalAnim, SLUS 0x23D1E8..0x23D3F0, são iguais à USA.
   Os ponteiros partem de cada CMAn, sem consultar o fim da subentrada.
   Em 00962, chaves da segunda câmera incluem a terceira e a cauda física.
   Planejar todas antes de trocar evita reler ponteiros já convertidos.
   Sobreposições de palavras são unificadas; a assinatura não tem leitor,
   mas vira u32 quando também ocupa uma chave de outra câmera. */
static void cameras_pacote_bt4(ConvCtx *c, conv_ofs a, conv_ofs b, conv_ofs fim,
                              conv_u32 maximo, conv_u32 esperado, conv_u32 mascara) {
    CameraIntervaloBT4 v[201];
    conv_u32 sub[10], n, total = 0, i, j;
    conv_ofs p;
    n = Conv_Tabela(c, a, b - a, sub, maximo);
    if (!c->erro && esperado && n != esperado) Conv_Erro(c, "metadados B14: três câmeras esperadas");
    for (i = 1; i <= n && !c->erro; i++) {
        conv_ofs x = a + sub[i], ch, pose;
        conv_u32 canais;
        if (sub[i] == sub[i + 1] || !(mascara & (1u << (i - 1)))) continue;
        if (sub[i + 1] - sub[i] < 0x24 || Conv_Ler32(c, x) != 0x6E414D43u ||
            !Conv_Ler32(c, x + 4)) {
            Conv_Erro(c, "câmeras B14: cabeçalho CMAn com rebase esperado");
            return;
        }
        ch = Conv_Ler32(c, x + 8);
        canais = Conv_Ler32(c, x + 12);
        pose = Conv_Ler32(c, x + 0x18);
        if (canais > 64 || ch > fim - x || pose > fim - x) {
            Conv_Erro(c, "câmeras B14: canais ou pose fora do arquivo");
            return;
        }
        camera_intervalo_bt4(c, v, &total, a, fim, x + 4, 0x20);
        camera_intervalo_bt4(c, v, &total, a, fim, x + pose, 0x20);
        camera_intervalo_bt4(c, v, &total, a, fim, x + ch, (conv_ofs)canais * 16);
        for (j = 0; j < canais && !c->erro; j++) {
            conv_ofs r = x + ch + j * 16;
            conv_u32 ofs = Conv_Ler32(c, r + 4), k = Conv_Ler32(c, r + 8);
            if (Conv_Ler32(c, r) >= 8 || ofs > fim - x || k > 4096) {
                Conv_Erro(c, "câmeras B14: índice, deslocamento ou contagem de chaves inválidos");
                return;
            }
            camera_intervalo_bt4(c, v, &total, a, fim, x + ofs, (conv_ofs)k * 32);
        }
    }
    /* Nenhuma referência pode atingir a tabela ou outro dado já convertido. */
    for (i = 0; i < total && !c->erro; i++) {
        for (p = v[i].ini; p < v[i].fim; p++) {
            if (Conv_Marca(c, p) != CONV_LIVRE) {
                Conv_Erro(c, "câmeras B14: referência atinge outra seção ou a tabela");
                return;
            }
        }
    }
    for (i = 0; i < total && !c->erro; i++) {
        for (p = v[i].ini; p < v[i].fim; p += 4) {
            if (Conv_Marca(c, p) == CONV_LIVRE) Conv_U32(c, p);
        }
    }
    Conv_RestoBytes(c, a, fim);
}

void Conv_MetadataBT4(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    conv_u32 ent[5], n;
    conv_ofs a, b, logico = Conv_Ler32(c, base + 16);
    if (tam < 20 || logico > tam || logico < 20) {
        Conv_Erro(c, "metadados B14: fim lógico fora do arquivo");
        return;
    }
    n = Conv_Tabela(c, base, logico, ent, 3);
    if (!c->erro && (n != 3 || ent[3] - ent[2] != 0x30D0)) {
        Conv_Erro(c, "metadados B14: três seções e parâmetros de 0x30D0 esperados");
    }
    if (c->erro) return;
    texturas_rosto(c, base + ent[1], base + ent[2]);
    a = base + ent[2];
    param(c, a, a + 0xCC);
    Conv_U16s(c, a + 0xCC, 4); /* BtlParam_GetSlotA8: s16[4] */
    Conv_Bytes(c, a + 0xD4, 16); /* trajes por transformação: u8[4][4] */
    Conv_Zeros(c, a + 0xE4, a + 0x100, "parâmetros B14");
    golpes(c, a + 0x100, a + 0x2240);
    rajadas(c, a + 0x2240, a + 0x2500);
    Conv_U32Entrada(c, a + 0x2500, a + 0x25C0);
    Conv_BytesEntrada(c, a + 0x25C0, a + 0x29D0);
    tecnicas_versao(c, a + 0x29D0, a + 0x2C50, 1);
    habilidades(c, a + 0x2C50, a + 0x2D50);
    Conv_BytesEntrada(c, a + 0x2D50, a + 0x2F50);
    Conv_Cortes(c, a + 0x2F50, a + 0x30D0);
    a = base + ent[3];
    b = base + ent[4];
    cameras_pacote_bt4(c, a, b, base + tam, 3, 3, 7);
}

/* BObjFace_SetMouth lê count em +8 e apenas count pares u16 em +0x10.
   O B14 conserva chaves antigas fora dessa faixa, inclusive entre falas;
   elas não pertencem à trilha viva. A receita USA continua exigindo zeros. */
void Conv_LabioBT4(ConvCtx *c, conv_ofs a, conv_ofs b) {
    conv_u32 n;
    if (b - a < 16 || Conv_Ler32(c, a) != 0x5350494Cu) {
        Conv_Erro(c, "lábio B14: cabeçalho LIPS ausente ou incompleto");
        return;
    }
    n = Conv_Ler16(c, a + 8);
    if (n == 0 || n > (b - a - 16) / 4) {
        Conv_Erro(c, "lábio B14: chaves fora da fala ou contagem zero");
        return;
    }
    Conv_Bytes(c, a, 8);
    Conv_U16(c, a + 8);
    Conv_Bytes(c, a + 10, 6);
    Conv_U16s(c, a + 16, n * 2);
    Conv_Bytes(c, a + 16 + n * 4, b - a - 16 - n * 4);
}

/* BtlObj_BindTables só usa a igualdade entre vizinhos para a ausência de
   uma fala. O banco de voz japonês tem o último delimitador menor que o início;
   preservamos essa palavra, sem a usar como limite do payload LIPS. */
void Conv_LabiosBT4(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    conv_u32 ent[102], n, i;
    conv_ofs fim;
    n = Conv_Ler32(c, base);
    if (n != 100 || tam < 408) {
        Conv_Erro(c, "lábios B14: cem falas esperadas");
        return;
    }
    for (i = 1; i <= 101 && !c->erro; i++) {
        ent[i] = Conv_Ler32(c, base + i * 4);
        if (i <= 100 && (ent[i] % 4 != 0 || ent[i] < 408 || ent[i] > tam ||
            (i > 1 && ent[i] < ent[i - 1]))) {
            Conv_Erro(c, "lábios B14: início fora do arquivo ou da ordem");
        }
    }
    if (c->erro) return;
    Conv_U32s(c, base, ent[1] / 4);
    for (i = 1; i <= 100 && !c->erro; i++) {
        fim = i < 100 ? ent[i + 1] :
              ent[101] >= ent[100] && ent[101] <= tam ? ent[101] : tam;
        if (ent[i] != fim) Conv_LabioBT4(c, base + ent[i], base + fim);
    }
    if (!c->erro && fim < tam) Conv_Bytes(c, base + fim, tam - fim);
}

void Conv_TextoBT4(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    if (Conv_Ler16(c, base) != 0xFEFF) {
        Conv_Erro(c, "texto B14: BOM UTF-16 ausente");
        return;
    }
    Conv_Texto(c, base, base + tam);
}

/* Nove posições sem lutador no perfil B14 guardam uma tabela de três
   seções: ADX de reserva, parâmetros vazios e câmeras vazias. Não é rosto
   nem metadado de um lutador. A receita tem seleção explícita no censo. */
void Conv_ReservaMetadataBT4(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    conv_u32 ent[5], n;
    n = Conv_Tabela(c, base, tam, ent, 3);
    if (!c->erro && (n != 3 || ent[1] == ent[2] || ent[2] != ent[3] || ent[3] != ent[4])) {
        Conv_Erro(c, "reserva B14: ADX, parâmetros vazios e câmeras vazias esperados");
    }
    if (!c->erro) Conv_AdxBT4(c, base + ent[1], ent[2] - ent[1]);
}
