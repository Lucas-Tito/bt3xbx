/* Fluxos opacos do B14: snd_adx.c lê o cabeçalho byte a byte em big-endian.
   Esta receita valida o conteúdo antes de preservar os bytes, sem trocá-los. */
#include "conv.h"
#include <string.h>

static conv_u32 be32(const conv_u8 *p) {
    return (conv_u32)p[0] << 24 | (conv_u32)p[1] << 16 | (conv_u32)p[2] << 8 | p[3];
}

void Conv_AdxBT4(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    const conv_u8 *p;
    conv_ofs cab, blocos;
    conv_u32 amostras, canais, taxa;
    if (tam < 0x40 || !Conv_Cabe(c, base, tam, "ADX B14")) {
        Conv_Erro(c, "ADX B14: cabeçalho incompleto");
        return;
    }
    p = c->buf + base;
    cab = ((conv_ofs)p[2] << 8 | p[3]) + 4;
    canais = p[7];
    taxa = be32(p + 8);
    amostras = be32(p + 12);
    if (p[0] != 0x80 || p[1] != 0 || p[4] != 3 || p[5] != 18 || p[6] != 4 ||
        canais < 1 || canais > 2 || taxa == 0 || taxa > 192000 ||
        (p[0x12] != 3 && p[0x12] != 4) || p[0x13] != 0 ||
        cab < 0x20 || cab > tam || memcmp(p + cab - 6, "(c)CRI", 6) != 0) {
        Conv_Erro(c, "ADX B14: formato ou assinatura incompatível");
        return;
    }
    /* Divide antes de multiplicar, sem overflow de 32 bits. */
    blocos = amostras / 32 + (amostras % 32 != 0);
    if (blocos > (tam - cab) / (18 * canais)) {
        Conv_Erro(c, "ADX B14: amostras passam do fim do fluxo");
        return;
    }
    Conv_Bytes(c, base, tam);
}

void Conv_VazioBT4(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    Conv_Zeros(c, base, base + tam, "entrada vazia B14");
}
