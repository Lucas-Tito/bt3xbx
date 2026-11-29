/* ISO v4: converte o conteúdo dos menus antes da carga, mantendo cada entrada AFS.
   BPE usa blocos independentes, tabela de pares e tamanho do fluxo em big-endian.
   O cabeçalho do contêiner e a tabela externa já foram convertidos pelo formato. */
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "conv.h"

static conv_u32 be32(const conv_u8 *p) {
    return (conv_u32)p[0] << 24 | (conv_u32)p[1] << 16 | (conv_u32)p[2] << 8 | p[3];
}
static void gravar32(conv_u8 *p, conv_u32 v) {
    p[0] = (conv_u8)(v >> 24); p[1] = (conv_u8)(v >> 16);
    p[2] = (conv_u8)(v >> 8); p[3] = (conv_u8)v;
}

/* Limites de saída, fluxo, pilha e expansão cíclica conferidos mesmo em entrada ruim. */
static int bpe_abrir(const conv_u8 *p, conv_ofs n, conv_u8 *out, conv_ofs tam, conv_ofs *produzido) {
    conv_ofs in = 0, o = 0, passos = 0;
    conv_u8 esq[256], dir[256], pilha[256];
    while (in < n) {
        unsigned c = 0, cont, i, sp = 0, bloco;
        for (i = 0; i < 256; i++) esq[i] = (conv_u8)i;
        for (;;) {
            if (in == n) return 0;
            cont = p[in++];
            if (cont > 127) { c += cont - 127; cont = 0; }
            if (c > 256) return 0;
            if (c == 256) break;
            for (i = 0; i <= cont; i++, c++) {
                if (c >= 256 || in == n) return 0;
                esq[c] = p[in++];
                if (esq[c] != c) {
                    if (in == n) return 0;
                    dir[c] = p[in++];
                }
            }
            if (c == 256) break;
        }
        if (n - in < 2) return 0;
        bloco = (unsigned)p[in] << 8 | p[in + 1]; in += 2;
        if (bloco > 32767 || bloco > n - in) return 0;
        while (bloco || sp) {
            unsigned ch;
            if (++passos > tam * 2UL + n) return 0;
            if (sp) ch = pilha[--sp];
            else { ch = p[in++]; bloco--; }
            if (esq[ch] == ch) {
                if (o == tam) return 0;
                out[o++] = (conv_u8)ch;
            } else {
                if (sp > 254) return 0;
                pilha[sp++] = dir[ch]; pilha[sp++] = esq[ch];
            }
        }
    }
    *produzido = o;
    return o != 0;
}

int Conv_BpeAbrir(const conv_u8 *p, conv_ofs n, conv_u8 *out, conv_ofs tam) {
    conv_ofs produzido = 0;
    return bpe_abrir(p, n, out, tam, &produzido) && produzido == tam;
}

/* Substituição gulosa de pares por códigos ausentes do bloco. Empates escolhem o
   primeiro par do fluxo: resultado determinístico em x86, PPC e XDK C89. */
static conv_ofs comprimir(const conv_u8 *src, conv_ofs tam, conv_u8 *dst,
                         conv_ofs cap, unsigned limite, unsigned distintos) {
    conv_u8 bloco[32767], esq[256], dir[256], usado[256];
    /* A tabela de pares começa zerada e, depois de cada contagem, só os pares do bloco voltam a zero: o mesmo
       resultado de zerar os 256 KB a cada código novo, que no 360 (1 MB de cache) era o grosso da conversão. */
    unsigned *freq = (unsigned *)calloc(65536UL, sizeof(unsigned));
    conv_ofs in = 0, out = 0;
    if (!freq) return 0;
#define EMITIR(v) do { if (out == cap) goto cheio; dst[out++] = (conv_u8)(v); } while (0)
    while (in < tam) {
        unsigned n = 0, unicos = 0, i, j, codigo, par, melhor, maximo;
        memset(usado, 0, sizeof(usado));
        while (in < tam && n < limite) {
            unsigned ch = src[in];
            if (!usado[ch]) {
                if (unicos == distintos) break;
                usado[ch] = 1; unicos++;
            }
            bloco[n++] = src[in++];
        }
        for (i = 0; i < 256; i++) esq[i] = (conv_u8)i;
        for (;;) {
            for (codigo = 256; codigo && usado[codigo - 1]; codigo--) {}
            if (!codigo) break;
            codigo--;
            maximo = 2; melhor = 0;
            for (i = 1; i < n; i++) {
                par = (unsigned)bloco[i - 1] * 256 + bloco[i];
                freq[par]++;
                if (freq[par] > maximo) { melhor = par; maximo = freq[par]; }
            }
            for (i = 1; i < n; i++) freq[(unsigned)bloco[i - 1] * 256 + bloco[i]] = 0;
            if (maximo <= 2) break;
            usado[codigo] = 1;
            esq[codigo] = (conv_u8)(melhor >> 8); dir[codigo] = (conv_u8)melhor;
            for (i = 0, j = 0; i < n; i++) {
                if (i + 1 < n && bloco[i] == esq[codigo] && bloco[i + 1] == dir[codigo]) {
                    bloco[j++] = (conv_u8)codigo; i++;
                } else bloco[j++] = bloco[i];
            }
            n = j;
        }
        /* Tabela: salta até 128 literais; após salto não final vem uma entrada.
           Grupos de pares têm até 128 entradas. */
        for (i = 0; i < 256;) {
            unsigned inicio = i, cont;
            if (esq[i] == i) {
                while (i < 256 && esq[i] == i && i - inicio < 128) i++;
                EMITIR(127 + i - inicio);
                if (i == 256) break;
                EMITIR(esq[i]); if (esq[i] != i) EMITIR(dir[i]); i++;
            } else {
                while (i < 256 && esq[i] != i && i - inicio < 128) i++;
                cont = i - inicio;
                EMITIR(cont - 1);
                for (j = inicio; j < i; j++) { EMITIR(esq[j]); EMITIR(dir[j]); }
            }
        }
        EMITIR(n >> 8); EMITIR(n);
        for (i = 0; i < n; i++) EMITIR(bloco[i]);
    }
    free(freq);
    return out;
cheio:
    free(freq);
    return 0;
#undef EMITIR
}

/* Conserva blocos cujo conteúdo é só bytes. Nos demais, tenta a gramática
   original por programação dinâmica e uma nova gramática gulosa. Assim a arte
   não perde compressão por causa de poucos números do cabeçalho. */
static unsigned expandir(unsigned ch, const conv_u8 *esq, const conv_u8 *dir,
                         conv_u8 *out, unsigned cap, unsigned nivel) {
    unsigned a, b;
    if (!cap || nivel > 256) return 0;
    if (esq[ch] == ch) { *out = (conv_u8)ch; return 1; }
    a = expandir(esq[ch], esq, dir, out, cap, nivel + 1);
    if (!a || a == cap) return 0;
    b = expandir(dir[ch], esq, dir, out + a, cap - a, nivel + 1);
    return b ? a + b : 0;
}

static conv_ofs preservar(const conv_u8 *src, conv_ofs pack, const conv_u8 *antes,
                           const conv_u8 *raw, conv_ofs tam, conv_u8 *dst, conv_ofs cap) {
    conv_ofs in = 0, out = 0, o = 0;
    conv_u8 *dicionario = (conv_u8 *)malloc(256UL * 32768UL);
    conv_u8 *tentativa = (conv_u8 *)malloc(100000UL);
    conv_u8 *melhor = (conv_u8 *)malloc(100000UL);
    unsigned *custo = (unsigned *)malloc(32769UL * sizeof(unsigned));
    conv_u8 *escolha = (conv_u8 *)malloc(32768UL);
    /* Os códigos de cada primeiro byte, em ordem crescente: a programação dinâmica só testa os que podem casar,
       na mesma ordem de antes, então os empates continuam saindo iguais. */
    unsigned short *cands = (unsigned short *)malloc(256UL * 256UL * sizeof(unsigned short));
    unsigned ncand[256];
    if (!dicionario || !tentativa || !melhor || !custo || !escolha || !cands) goto erro;
    while (in < pack) {
        conv_u8 esq[256], dir[256];
        unsigned lens[256], c = 0, cont, k, j, nb, bruto = 0, tokens;
        conv_ofs inicio = in, tabela, fim, menor, novo;
        for (k = 0; k < 256; k++) esq[k] = (conv_u8)k;
        do {
            cont = src[in++];
            if (cont > 127) { c += cont - 127; cont = 0; }
            if (c == 256) break;
            for (k = 0; k <= cont; k++, c++) {
                esq[c] = src[in++];
                if (esq[c] != c) dir[c] = src[in++];
            }
        } while (c < 256);
        tabela = in - inicio;
        nb = (unsigned)src[in] << 8 | src[in + 1]; in += 2;
        fim = in + nb;
        for (k = 0; k < 256; k++)
            lens[k] = expandir(k, esq, dir, dicionario + k * 32768UL, 32768, 0);
        for (k = 0; k < nb; k++) {
            unsigned l = lens[src[in + k]];
            if (!l || l > 32768 - bruto) goto erro;
            bruto += l;
        }
        if (!bruto || bruto > tam - o) goto erro;
        if (!memcmp(antes + o, raw + o, bruto)) {
            menor = fim - inicio;
            if (menor > cap - out) goto erro;
            memcpy(dst + out, src + inicio, menor);
        } else {
            menor = 0;
            /* Custo mínimo em tokens com a tabela original, inclusive os
               literais que a tabela ainda permite representar diretamente. */
            memset(ncand, 0, sizeof(ncand));
            for (k = 0; k < 256; k++)
                if (lens[k]) {
                    unsigned b = dicionario[k * 32768UL];
                    cands[b * 256 + ncand[b]++] = (unsigned short)k;
                }
            custo[bruto] = 0;
            for (j = bruto; j-- > 0;) {
                unsigned b = raw[o + j], q;
                custo[j] = 1000000;
                for (q = 0; q < ncand[b]; q++) {
                    unsigned l;
                    const conv_u8 *palavra;
                    k = cands[b * 256 + q];
                    l = lens[k];
                    palavra = dicionario + k * 32768UL;
                    if (l <= bruto - j && custo[j + l] + 1 < custo[j] && !memcmp(palavra, raw + o + j, l)) {
                        custo[j] = custo[j + l] + 1; escolha[j] = (conv_u8)k;
                    }
                }
            }
            tokens = custo[0];
            if (tokens <= 32767) {
                memcpy(melhor, src + inicio, tabela);
                menor = tabela;
                melhor[menor++] = (conv_u8)(tokens >> 8); melhor[menor++] = (conv_u8)tokens;
                for (j = 0; j < bruto; j += lens[escolha[j]]) melhor[menor++] = escolha[j];
            }
            for (k = 0; k < 3; k++) {
                novo = comprimir(raw + o, bruto, tentativa, 100000, 32760, 128 + k * 40);
                if (novo && (!menor || novo < menor)) {
                    menor = novo; memcpy(melhor, tentativa, novo);
                }
            }
            if (!menor || menor > cap - out) goto erro;
            memcpy(dst + out, melhor, menor);
        }
        out += menor; in = fim; o += bruto;
    }
    if (o != tam) goto erro;
    free(dicionario); free(tentativa); free(melhor); free(custo); free(escolha); free(cands);
    return out;
erro:
    free(dicionario); free(tentativa); free(melhor); free(custo); free(escolha); free(cands);
    return 0;
}

/* Regrava no PC um fluxo BPE após normalizar vistas little-endian.
   Conserva a disposição anterior quando possível e verifica a expansão. */
conv_ofs Conv_BpeRegravar(const conv_u8 *anterior, conv_ofs pack,
                          const conv_u8 *origem, const conv_u8 *dados, conv_ofs tam,
                          conv_u8 *saida, conv_ofs cap) {
    static const unsigned limites[] = {10000, 8192, 16384, 4096, 32760};
    conv_ofs novo;
    unsigned i;
    conv_u8 *prova;
    if (!tam || tam > 0x10000 || !cap) return 0;
    novo = preservar(anterior, pack, origem, dados, tam, saida, cap);
    for (i = 0; i < sizeof(limites) / sizeof(limites[0]) && !novo; i++)
        novo = comprimir(dados, tam, saida, cap, limites[i], 200);
    if (!novo) return 0;
    prova = (conv_u8 *)malloc(tam);
    if (!prova) return 0;
    if (!Conv_BpeAbrir(saida, novo, prova, tam) || memcmp(dados, prova, tam)) novo = 0;
    free(prova);
    return novo;
}

static int conteudo(const char *formato, conv_u8 *p, conv_ofs cap, char *msg, int nmsg, conv_ofs limite) {
    conv_ofs tam, pack, produzido = 0, novo = 0;
    conv_u8 *raw = NULL, *bits = NULL, *fluxo = NULL, *prova = NULL;
    int r = -1;
    static const unsigned limites[] = {10000, 8192, 16384, 4096, 32760};
    static const unsigned limites_extras[] = {10000, 8192, 16384, 12288, 15000};
    static const unsigned distintos_extras[] = {160, 192, 208, 232};
    unsigned i, j;
    if (nmsg) msg[0] = 0;
    if (cap < 8) goto fim;
    tam = be32(p); pack = be32(p + 4);
    if (!tam || tam > limite || pack > cap - 8) goto fim;
    raw = (conv_u8 *)malloc(tam); bits = (conv_u8 *)calloc((tam + 7) / 8, 1);
    fluxo = (conv_u8 *)malloc(cap - 8); prova = (conv_u8 *)malloc(tam);
    if (!raw || !bits || !fluxo || !prova) goto fim;
    /* Bpe_Decode usa rawSize para reservar e packSize para terminar o fluxo.
       Algumas tabelas compactas declaram uma reserva maior que o conteúdo.
       Converter só os bytes produzidos,
       exigindo que o formato caiba neles, e preservar o tamanho da reserva. */
    if (!bpe_abrir(p + 8, pack, raw, tam, &produzido)) goto fim;
    tam = produzido;
    memcpy(prova, raw, tam);
    if (Conv_FormatoBits(formato, formato, raw, tam, bits, msg, nmsg) != 1) goto fim;
    for (i = 0; i < tam; i++) if (!(bits[i >> 3] & (1u << (i & 7)))) goto fim;
    novo = preservar(p + 8, pack, prova, raw, tam, fluxo, cap - 8);
    for (i = 0; i < sizeof(limites) / sizeof(limites[0]) && !novo; i++)
        novo = comprimir(raw, tam, fluxo, cap - 8, limites[i], 200);
    /* Só depois das tentativas históricas: preservar literalmente a receita USA.
       Trocar a divisão dos blocos e a reserva de códigos pode fazer um fluxo
       válido caber, sem mover nenhuma entrada nem alterar o conteúdo expandido. */
    for (i = 0; i < sizeof(limites_extras) / sizeof(limites_extras[0]) && !novo; i++)
        for (j = 0; j < sizeof(distintos_extras) / sizeof(distintos_extras[0]) && !novo; j++)
            novo = comprimir(raw, tam, fluxo, cap - 8, limites_extras[i], distintos_extras[j]);
    if (!novo) {
        if (nmsg) { strncpy(msg, "menu recomprimido não cabe na entrada original", nmsg - 1); msg[nmsg - 1] = 0; }
        goto fim;
    }
    if (!Conv_BpeAbrir(fluxo, novo, prova, tam) || memcmp(raw, prova, tam)) goto fim;
    gravar32(p + 4, novo);
    memcpy(p + 8, fluxo, novo);
    r = 1;
fim:
    if (r < 0 && nmsg && !msg[0]) {
        strncpy(msg, "menu ISO: BPE, cobertura ou memória inválidos", nmsg - 1); msg[nmsg - 1] = 0;
    }
    free(raw); free(bits); free(fluxo); free(prova);
    return r;
}

int Conv_MenusISO(const char *nome, conv_u8 *buf, conv_ofs tam, char *msg, int nmsg) {
    const char *arquivo = Conv_FormatoDe(nome), *f;
    conv_u32 n, i;
    if (!arquivo) return 0;
    if (!strcmp(arquivo, "menu_bpe")) {
        f = Conv_FormatoSecao(nome, 0);
        return f ? conteudo(f, buf, tam, msg, nmsg, CONV_JOGO_MAX) : 0;
    }
    if (strcmp(arquivo, "menu_pacote")) return 0;
    if (tam < 8) return -1;
    n = Conv_MenuPacoteN(nome, buf, tam, 1);
    if (n > 64 || (n + 2) * 4 > tam) return -1;
    for (i = 1; i <= n; i++) {
        conv_ofs a = be32(buf + i * 4);
        conv_ofs b = i == n && be32(buf + 4) == (n + 1) * 4 ? tam : be32(buf + (i + 1) * 4);
        if (a > b || b > tam) return -1;
        if (a == b) continue;
        f = Conv_FormatoSecao(nome, (int)i);
        if (!f) {
            if (nmsg) { strncpy(msg, "menu ISO: seção sem formato", nmsg - 1); msg[nmsg - 1] = 0; }
            return -1;
        }
        if (conteudo(f, buf + a, b - a, msg, nmsg, CONV_JOGO_MAX) < 0) return -1;
    }
    return 1;
}

/* Receita explícita da sonda B14: a seleção automática de arquivos BT3 e
   o leitor do console continuam sem reconhecer os volumes pzs4. */
void Conv_MenuPacote(ConvCtx *c, conv_ofs base, conv_ofs tam);
void Conv_MenuBpe(ConvCtx *c, conv_ofs base, conv_ofs tam);

static void menu_bt4(ConvCtx *c, conv_ofs base, conv_ofs tam,
                     const char *const *formatos, unsigned n) {
    unsigned i;
    char msg[256];
    if (n) Conv_MenuPacote(c, base, tam);
    else Conv_MenuBpe(c, base, tam);
    if (c->erro) return;
    if (n && be32(c->buf + base) != n) {
        Conv_Erro(c, "menu BT4: contagem incompatível com os leitores");
        return;
    }
    for (i = 0; i < (n ? n : 1); i++) {
        conv_ofs a = n ? be32(c->buf + base + (i + 1) * 4) : 0;
        conv_ofs b = n ? be32(c->buf + base + (i + 2) * 4) : tam;
        if (a >= b || b > tam) {
            Conv_Erro(c, "menu BT4: seção ausente ou fora do arquivo");
            return;
        }
        if (conteudo(formatos[i], c->buf + base + a, b - a, msg, sizeof(msg), CONV_BT4_MENU_MAX) < 0) {
            Conv_Erro(c, "menu BT4 seção %u: %s", i + 1, msg);
            return;
        }
    }
}

void Conv_MenuBootBT4(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    static const char *const formatos[] = {"menu_inativo", "menu_cartao", "menu_logos"};
    menu_bt4(c, base, tam, formatos, 3);
}

void Conv_MenuInicioBT4(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    static const char *const formatos[] = {"menu_titulo", "bt4_menu_principal"};
    menu_bt4(c, base, tam, formatos, 2);
}

void Conv_MenuCartaoBT4(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    static const char *const formatos[] = {"bt4_menu_mcflow"};
    menu_bt4(c, base, tam, formatos, 0);
}

/* Páginas do Treino B14 (pzs4us1 1025..1422, ids 0x402..0x58F): Train_UpdateImage, DBZP.BIN 0x35CE88, é igual
   byte a byte ao do BT3 (File_Request(página + 0x402) em 0x35CEF8, depois Sprite_Unpack). Mesma receita da USA:
   o contêiner BPE inteiro com a imagem única dentro. */
void Conv_MenuTreinoBT4(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    static const char *const formatos[] = {"menu_texfile"};
    menu_bt4(c, base, tam, formatos, 0);
}

/* Imagens únicas B14 num contêiner BPE inteiro, como na USA: os retratos (pzs4us1 1819..2068) e as imagens dos
   episódios da História (973..1020). No DBZP.BIN do B14 os 26 leitores que somavam 0x2F9 ao personagem (0x342988,
   0x344364, ...) somam 0x71C, só com o imediato trocado (250 personagens); o 0x3CE da História (0x3388D8) é o mesmo. */
void Conv_MenuImagemBT4(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    static const char *const formatos[] = {"menu_texfile"};
    menu_bt4(c, base, tam, formatos, 0);
}

/* Imagens de estágio B14 (pzs4us1 1720..1818): os quatro leitores do DBZP.BIN que somavam 0x39D ao estágio
   (0x342C34, 0x344404, 0x349E74, 0x34BC18) somam 0x6B9 no B14, até os retratos em 0x71C: 99 posições, 66 com
   imagem e 33 marcadores ADX. Mesma receita da USA (contêiner BPE inteiro com um fundo). */
void Conv_MenuFundoBT4(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    static const char *const formatos[] = {"menu_fundo"};
    menu_bt4(c, base, tam, formatos, 0);
}

/* Fundos do torneio B14 (pzs4us1 968..972, ids 0x3C9..0x3CD): os leitores somam 0x3C9 como no BT3 (DBZP 0x35E860,
   0x368474). Mesma receita da USA (contêiner BPE inteiro com menu_tourbg). */
/* Sagas da História B14 (pzs4us1 464..471): baseFile 0x1C1 é gravado pelos mesmos pontos do BT3 (SLUS 0x25DE9C,
   DBZP 0x399A14) e as três cargas baseFile + subMenu + 0x10 (ModeMenu_Init 0x338380, HistOutro_Init 0x33AED8,
   HistResult_Init 0x340E08) são iguais byte a byte. Mesma receita da USA (contêiner BPE inteiro com menu_saga). */
void Conv_MenuSagaBT4(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    static const char *const formatos[] = {"menu_saga"};
    menu_bt4(c, base, tam, formatos, 0);
}

void Conv_MenuTourBgBT4(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    static const char *const formatos[] = {"menu_tourbg"};
    menu_bt4(c, base, tam, formatos, 0);
}

/* DuelMenu e CharSel/TeamSel usam as mesmas seções do pacote 0x1C1.
   A seleção B14 acrescenta a seção 57, amplia fichas/ícones e listas.
   O limite de 16 MiB vale só para o preparo B14 no PC, nunca para o
   conversor global nem para a reserva do gancho de carga da USA. */
void Conv_MenuDueloBT4(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    static const char *const formatos[] = {"menu_duelo", "bt4_selecao"};
    menu_bt4(c, base, tam, formatos, 2);
}

void Conv_MenuOpcoesArquivoBT4(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    static const char *const formatos[] = {"bt4_opcoes"};
    menu_bt4(c, base, tam, formatos, 1);
}

void Conv_MenuTreinoTelasBT4(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    static const char *const formatos[] = {"menu_treino", "bt4_selecao"};
    menu_bt4(c, base, tam, formatos, 2);
}

/* HistResult, DBZP B14 0x340E98: base 0x3FE virou 8. O novo helper
   0x3BE8A4 lê a tabela de oito sagas em 0x3BE7D8, valores 0,1,0,0,4,2,0,0;
   a derrota usa 3. Assim são cinco fundos, arquivos 00007..00011. */
void Conv_MenuFundoHistoriaArquivoBT4(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    static const char *const formatos[] = {"bt4_fundo_historia_tela"};
    menu_bt4(c, base, tam, formatos, 0);
}

/* B14: mesmas estruturas das seções, fichas ampliadas para 250 e células
   com ids do perfil. Nenhum nome automático da USA muda de receita. */
void Conv_MenuEvolutionArquivoBT4(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    static const char *const formatos[] = {"menu_evo_topo", "menu_loja", "bt4_evoz"};
    menu_bt4(c, base, tam, formatos, 3);
}

void Conv_MenuBracketArquivoBT4(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    static const char *const formatos[] = {"bt4_bracket"};
    menu_bt4(c, base, tam, formatos, 0);
}

void Conv_MenuDcArquivoBT4(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    static const char *const formatos[] = {"menu_dc_topo", "menu_dc_lista", "bt4_dc_senha", "bt4_replay"};
    menu_bt4(c, base, tam, formatos, 4);
}


conv_u32 Conv_Tabela(ConvCtx *c, conv_ofs base, conv_ofs tam, conv_u32 *ent, conv_u32 max);
/* Torneio B14 (00450, baseFile + 2): TourMenu como na USA e EntrySel com 40 seções */
void Conv_MenuTorneioArquivoBT4(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    static const char *const formatos[] = {"menu_tourmenu", "bt4_entrysel"};
    menu_bt4(c, base, tam, formatos, 2);
}

/* Ultimate Battle B14 (00451, baseFile + 3): o menu, os resultados e o Disc Fusion como na USA */
void Conv_MenuUbArquivoBT4(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    static const char *const formatos[] = {"menu_ub_menu", "bt4_ub_selecao", "menu_ub_resultado", "bt4_ubsel",
                                           "bt4_sim_inicio", "menu_discfusion"};
    menu_bt4(c, base, tam, formatos, 6);
}

/* História B14 (00460, baseFile + 0xC): só a seleção de saga muda */
void Conv_MenuHistoriaArquivoBT4(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    static const char *const formatos[] = {"bt4_hist_sagas", "menu_hist_lista", "menu_hist_resultado",
                                           "menu_hist_save"};
    menu_bt4(c, base, tam, formatos, 4);
}

/* Referência B14 (00463, baseFile + 0xF): pacote de uma seção */
void Conv_MenuRefArquivoBT4(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    static const char *const formatos[] = {"bt4_charref"};
    menu_bt4(c, base, tam, formatos, 1);
}

/* Shenlong B14 (00472, baseFile + 0x18). Shen_Main (SLUS 0x2BD230) é igual ao BT3 fora da música: carrega o
   arquivo em gMenuArc12 (0x2BD280) e só chama Shen_Run(2) (0x2BD2DC) e ShenSave_Run(2) (0x2BD30C), os únicos
   chamadores de Shen_Init e ShenSave_Init, os únicos leitores de gMenuArc12 além dele. A seção 1, que a USA guarda
   como menu_inativo, no B14 são 32 bytes zerados sem contêiner BPE: ficam em bytes, exigidos zero */
void Conv_MenuDesejoArquivoBT4(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    conv_u32 ent[0x40 + 2];
    conv_ofs a, b;
    char msg[256];
    if (Conv_Tabela(c, base, tam, ent, 0x40) != 2) {
        if (!c->erro) Conv_Erro(c, "menu BT4: contagem incompatível com os leitores");
        return;
    }
    Conv_Zeros(c, base + ent[1], base + ent[2], "seção 1 sem leitor do Shenlong B14");
    if (c->erro) return;
    a = ent[2]; b = ent[3];
    if (b - a < 8) {
        Conv_Erro(c, "menu BT4: seção 2 do Shenlong sem contêiner BPE");
        return;
    }
    if (!Conv_U32(c, base + a) || 8 + (conv_ofs)Conv_U32(c, base + a + 4) > b - a) {
        if (!c->erro) Conv_Erro(c, "menu BT4: BPE da seção 2 do Shenlong fora da seção");
        return;
    }
    Conv_Bytes(c, base + a + 8, b - a - 8);
    if (c->erro) return;
    if (conteudo("menu_shenlong", c->buf + base + a, b - a, msg, sizeof(msg), CONV_BT4_MENU_MAX) < 0) {
        Conv_Erro(c, "menu BT4 seção 2: %s", msg);
    }
}

/* Tabuleiro do Sim Dragon, ranking e cursos B14 (00474..00476): contêiner BPE inteiro, como na USA */
void Conv_MenuSimDiaArquivoBT4(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    static const char *const formatos[] = {"bt4_sim_dia"};
    menu_bt4(c, base, tam, formatos, 0);
}

void Conv_MenuRankingArquivoBT4(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    static const char *const formatos[] = {"bt4_ub_ranking"};
    menu_bt4(c, base, tam, formatos, 0);
}

void Conv_MenuCursosArquivoBT4(ConvCtx *c, conv_ofs base, conv_ofs tam) {
    static const char *const formatos[] = {"bt4_ub_cursos"};
    menu_bt4(c, base, tam, formatos, 0);
}
