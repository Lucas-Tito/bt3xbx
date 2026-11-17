/* B14 Rev2: rodapé e volumes de setores, prontos no PC. Incluído pelo
   iso360.c depois de ler()/achar(). Nenhuma receita roda na abertura. */
#include "iso_conv.h"

static const char *sBT4Nomes[4] = {
    "native-disc.json", "native-roster.tsv", "native-tables0.bin", "native-tables1.bin"
};
static const unsigned sBT4Contagens[4] = {50503, 3400, 32775, 30000};
static const char *sBT4Programas[3] = {"SLUS_219.78", "BIN/DBZ4.BIN", "BIN/DBZP.BIN"};
static const char *sBT4Hashes[3] = {
    "6c38c69f17e852ce9146b0576afbcd45ebe13208921c06e088b712c01dd84d3a",
    "80471637383e6c6a00a222a5808b5ee241e286b60bcce5b47cdddb8ebf4e5bd6",
    "0562c337d27adbb141030ddd616326118b181cee381a512351bc4421b8a35707"
};
static __int64 sBT4Cauda[4];
static unsigned sBT4CaudaTam[4];

static __int64 bt4_le64(const unsigned char *p) {
    /* Limite do transporte, inclusive quando a imagem veio de um arquivo só. */
    if (le32(p + 4) >= ISO_PARTES_MAX) return -1;
    return (__int64)le32(p) + (__int64)le32(p + 4) * ((__int64)4294967295u + 1);
}

static void bt4_limpar(void) {
    unsigned i;
    if (sBT4) {
        for (i = 0; i < 4; i++) {
            free(sAfs[i].tab);
            memset(&sAfs[i], 0, sizeof(sAfs[i]));
        }
    }
    sBT4 = 0;
    memset(sBT4CaudaTam, 0, sizeof(sBT4CaudaTam));
}

static int bt4_erro(const char *mensagem) {
    Diario_Escrever("iso: B14 Rev2 recusada: %s", mensagem);
    return ISO_ILEGIVEL;
}

static int bt4_hash(__int64 ini, unsigned n, unsigned char hash[32]) {
    unsigned char b[16384];
    IsoSha s;
    IsoSha_Iniciar(&s);
    while (n) {
        unsigned lote = n > sizeof(b) ? sizeof(b) : n;
        if (!ler(ini, b, lote)) return 0;
        IsoSha_Atualizar(&s, b, lote);
        ini += lote;
        n -= lote;
    }
    IsoSha_Final(&s, hash);
    return 1;
}

/* Perfil produzido por imagem_bt4.py: as chaves e sua ordem são parte do
   formato v1. Ignora só espaço JSON fora de strings. Não usa strstr para
   aceitar identidade escondida numa chave desconhecida ou repetida. */
static int bt4_perfil(unsigned flags) {
    char entrada[8192], compacto[8192], esperado[2048];
    unsigned n = sBT4CaudaTam[0], i, j = 0, aspas = 0;
    int len;
    if (!n || n >= sizeof(entrada) || !ler(sBT4Cauda[0], entrada, n)) return 0;
    for (i = 0; i < n; i++) {
        unsigned char c = (unsigned char)entrada[i];
        if (!c || c == '\\' || c >= 128) return 0;
        if (c == '"') aspas = !aspas;
        if (!aspas && (c == ' ' || c == '\t' || c == '\r' || c == '\n')) continue;
        compacto[j++] = (char)c;
    }
    compacto[j] = '\0';
    if (aspas) return 0;
    len = _snprintf(esperado, sizeof(esperado),
        "{\"schema\":1,\"game\":\"bt4\",\"revision\":\"b14-rev2\",\"language\":\"en\","
        "\"executable\":\"SLUS_219.78\",\"executable_sha256\":\"%s\","
        "\"menu_sha256\":\"%s\",\"addon_sha256\":\"%s\","
        "\"volumes\":[50503,3400,32775,30000],\"image\":{"
        "\"version\":1,\"converted\":true,\"partial\":false", sBT4Hashes[0], sBT4Hashes[2], sBT4Hashes[1]);
    if (len < 0 || (unsigned)len >= sizeof(esperado) || strncmp(compacto, esperado, (size_t)len)) return 0;
    if (!(flags & 2)) return strcmp(compacto + len, "}}") == 0;
    /* Testes preservam a lista explícita das receitas sem equivalência.
       O tamanho máximo do perfil também limita a quantidade de nomes. */
    i = (unsigned)len;
    if (strncmp(compacto + i, ",\"test\":true,\"test_entries\":[", 29)) return 0;
    i += 29;
    if (compacto[i] != ']') {
        for (;;) {
            unsigned k;
            if (j - i < 19 || compacto[i] != '"' || strncmp(compacto + i + 1, "pzs4us", 6) ||
                compacto[i + 7] < '0' || compacto[i + 7] > '3' || compacto[i + 8] != '/') return 0;
            for (k = 9; k < 14; k++) if (compacto[i + k] < '0' || compacto[i + k] > '9') return 0;
            if (strncmp(compacto + i + 14, ".bin\"", 5)) return 0;
            i += 19;
            if (compacto[i] != ',') break;
            i++;
        }
    }
    return strcmp(compacto + i, "]}}") == 0;
}

static int bt4_rodape(void) {
    unsigned char b[SETOR], hash[32];
    unsigned i, k, crc = 0xFFFFFFFFu, flags, total = 0;
    __int64 pos = sVolumeTam, fim = sIsoTam - SETOR;
    const char *teste = getenv("BT3_IMAGEM_TESTE");
    if (sIsoTam <= sVolumeTam || !ler(fim, b, sizeof(b)) ||
        memcmp(b, "BT4X360-IMAGEM\0\0", 16)) return bt4_erro("rodapé ausente ou inválido");
    for (i = 0; i < SETOR; i++) {
        crc ^= i >= 60 && i < 64 ? 0 : b[i];
        for (k = 0; k < 8; k++) crc = (crc >> 1) ^ ((0u - (crc & 1)) & 0xEDB88320u);
    }
    if (~crc != le32(b + 60)) return bt4_erro("CRC32 do rodapé diferente");
    flags = le32(b + 20);
    if (le32(b + 16) != 1 || flags & ~3u || le32(b + 40) != 4)
        return bt4_erro("versão, flags ou contagem de arquivos do rodapé inválida");
    if (flags & 1) return bt4_erro("imagem parcial de diagnóstico, sempre proibida");
    if ((flags & 2) && (teste == NULL || strcmp(teste, "1")))
        return bt4_erro("imagem de teste exige BT3_IMAGEM_TESTE=1 no environment.txt");
    if (bt4_le64(b + 24) != sVolumeTam || bt4_le64(b + 32) != sIsoTam)
        return bt4_erro("tamanho da ISO ou total lógico diferente do rodapé");
    for (i = 44; i <= 56; i += 4) {
        unsigned c = le32(b + i);
        if (c > 116678) return bt4_erro("contagem de entradas inválida");
        total += c;
    }
    if (total != 116678 || le32(b + 56)) return bt4_erro("entradas pendentes ou total diferente de 116678");
    for (i = 384; i < SETOR; i++) if (b[i]) return bt4_erro("reserva do rodapé não zerada");
    for (i = 0; i < 4; i++) {
        const unsigned char *r = b + 64 + 80 * i;
        unsigned n = le32(r + 40), nome = (unsigned)strlen(sBT4Nomes[i]);
        unsigned limite = i == 0 ? 8191 : i == 1 ? 256 * 1024 : 16 * 1024 * 1024;
        if (memcmp(r, sBT4Nomes[i], nome) || bt4_le64(r + 32) != pos ||
            !n || n > limite || le32(r + 44) || pos > fim || (__int64)n > fim - pos)
            return bt4_erro("nome, deslocamento ou tamanho de arquivo da cauda inválido");
        for (k = nome; k < 32; k++) if (r[k]) return bt4_erro("nome da cauda sem zeros finais");
        if (!bt4_hash(pos, n, hash) || memcmp(hash, r + 48, 32)) return bt4_erro("SHA-256 da cauda diferente");
        sBT4Cauda[i] = pos;
        sBT4CaudaTam[i] = n;
        pos += (n + SETOR - 1) / SETOR * SETOR;
    }
    if (pos != fim || !bt4_perfil(flags)) return bt4_erro("fim da cauda ou perfil incoerente com o rodapé");
    if (flags & 2) Diario_Escrever("iso: IMAGEM DE TESTE B14, receitas sem equivalência; BT3_IMAGEM_TESTE=1, nunca release");
    return ISO_OK;
}

static int bt4_volumes(void) {
    unsigned char *dbz4;
    unsigned v, i;
    __int64 ini;
    unsigned tam;
    if (achar("BIN/DBZ4.BIN", &ini, &tam) <= 0 || tam == 0 || tam > 1024 * 1024)
        return bt4_erro("DBZ4 ausente ou inválido");
    dbz4 = (unsigned char *)malloc((size_t)tam);
    if (dbz4 == NULL || !ler(ini, dbz4, (unsigned long)tam)) {
        free(dbz4);
        return bt4_erro("DBZ4 ilegível ou sem memória");
    }
    /* A marca só publica os dados depois dos quatro volumes válidos; serve
       também para a limpeza de tabelas se qualquer volume for recusado. */
    sBT4 = 1;
    for (v = 0; v < 4; v++) {
        char nome[32], indice[16];
        unsigned hit = 0, achados = 0, cont = sBT4Contagens[v], ofs = 0;
        unsigned *tab;
        unsigned volume;
        sprintf(nome, "DATA/PZS4US%u.AFS", v);
        sprintf(indice, "pzs4us%u.afs", v);
        for (i = 16; i + 11 <= (unsigned)tam; i++) {
            if (!memcmp(dbz4 + i, indice, 11)) { hit = i - 16; achados++; }
        }
        if (achados != 1 || hit + 282 + 2 * cont > (unsigned)tam ||
            le32(dbz4 + hit + 4) != 282 + 2 * cont || le32(dbz4 + hit + 8) != cont ||
            le32(dbz4 + hit + 12) != cont || achar(nome, &ini, &volume) <= 0) break;
        tab = (unsigned *)malloc((size_t)cont * 8);
        if (tab == NULL) break;
        for (i = 0; i < cont; i++) {
            unsigned n = (dbz4[hit + 282 + 2 * i] | (unsigned)dbz4[hit + 283 + 2 * i] << 8) * SETOR;
            if (ofs > (unsigned)volume || n > (unsigned)volume - ofs) break;
            tab[i * 2] = ofs;
            tab[i * 2 + 1] = n;
            ofs += n;
        }
        if (i != cont) { free(tab); break; }
        sAfs[v].ini = ini;
        sAfs[v].n = cont;
        sAfs[v].tab = tab;
        sAfs[v].lido = 1;
        Diario_Escrever("iso: B14 %s, %u entradas, %u bytes indexados", nome, cont, ofs);
    }
    free(dbz4);
    if (v != 4) return bt4_erro("volume truncado, ausente ou índice DBZ4 inválido");
    return ISO_OK;
}

static int bt4_identificar(void) {
    unsigned i;
    unsigned char hash[32];
    char hex[65];
    __int64 ini;
    unsigned tam;
    int r;
    /* A imagem B14 é maior que 4 GiB. O tamanho do PVD é só o da ISO,
       enquanto o transporte inclui também a cauda e seu rodapé. */
    if (sVolumeTam != ((__int64)2888112 * SETOR)) return ISO_NAO_SUPORTADA;
    r = bt4_rodape();
    if (r != ISO_OK) return r;
    for (i = 0; i < 3; i++) {
        if (achar(sBT4Programas[i], &ini, &tam) <= 0 || tam == 0 || tam > 16 * 1024 * 1024 ||
            !bt4_hash(ini, (unsigned)tam, hash)) return bt4_erro("programa de identidade ausente ou ilegível");
        hexa(hash, 32, hex);
        if (strcmp(hex, sBT4Hashes[i])) {
            Diario_Escrever("iso: revisão B14 não suportada: SHA-256 de %s diferente da inglesa Rev2", sBT4Programas[i]);
            return ISO_NAO_SUPORTADA;
        }
    }
    return bt4_volumes();
}

static int bt4_cauda_achar(const char *rel, __int64 *ini, unsigned *tam) {
    unsigned i;
    for (i = 0; i < 4; i++) {
        if (!strcmp(rel, sBT4Nomes[i])) {
            *ini = sBT4Cauda[i];
            *tam = (unsigned)sBT4CaudaTam[i];
            return 1;
        }
    }
    return 0;
}
