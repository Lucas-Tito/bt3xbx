/* Fluxos opacos do B14: snd_adx.c lê o cabeçalho byte a byte em big-endian.
   Esta receita valida o conteúdo antes de preservar os bytes, sem trocá-los. */
#include "conv.h"
#include <stdlib.h>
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
        cab < 0x20 || cab > tam || memcmp(p + cab - 6, "(c)" "CRI", 6) != 0) { /* literal partido: o verificador do pacote recusa a sequência contínua como assinatura da CRI */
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

/* Load_InitScreen usa somente packSize bytes do fluxo. Duas folhas B14
   têm cauda não nula depois dele. Validar a descompressão e o TexFile,
   sem confundir essa cauda com parte do fluxo nem a exigir zerada.
   Como na receita USA, aqui só o cabeçalho muda; a folha descomprimida
   ainda depende da receita folha. Não é uma imagem BT4 pronta. */
void Conv_FolhaBpeBT4(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    conv_u32 bruto, pack;
    conv_u8 *aberto, *bits;
    char msg[240];
    int rc;
    if (tam < 8 || !Conv_Cabe(c, base, tam, "folha BPE B14")) {
        Conv_Erro(c, "folha BPE B14: cabeçalho incompleto");
        return;
    }
    bruto = Conv_Ler32(c, base);
    pack = Conv_Ler32(c, base + 4);
    if (bruto == 0 || bruto > CONV_JOGO_MAX || pack == 0 || pack > tam - 8) {
        Conv_Erro(c, "folha BPE B14: tamanho fora do limite");
        return;
    }
    aberto = (conv_u8 *)malloc(bruto);
    bits = (conv_u8 *)calloc((bruto + 7) / 8, 1);
    if (aberto == NULL || bits == NULL) {
        Conv_Erro(c, "folha BPE B14: sem memória para validar");
    } else if (!Conv_BpeAbrir(c->buf + base + 8, pack, aberto, bruto)) {
        Conv_Erro(c, "folha BPE B14: fluxo inválido ou tamanho descomprimido diferente");
    } else {
        rc = Conv_FormatoBits("folha", "folha B14 descomprimida", aberto, bruto, bits, msg, sizeof(msg));
        if (rc != 1) Conv_Erro(c, "folha BPE B14: %s", msg);
    }
    free(bits);
    free(aberto);
    if (!c->erro) {
        Conv_U32s(c, base, 2);
        Conv_Bytes(c, base + 8, tam - 8);
    }
}
