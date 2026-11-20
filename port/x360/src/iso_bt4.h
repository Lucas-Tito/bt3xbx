/* B14 Rev2: rodapé e volumes de setores, prontos no PC. Incluído pelo
   iso360.c depois de ler()/achar(). Na imagem normal nenhuma receita roda na abertura.
   Imagem modificada (bit 2 das flags, conversor global etapa 2b; docs/x360/formatos/imagem-bt4.md): a cauda leva
   um quinto arquivo, o manifesto, conferido no boot (conferência curta: hash da cauda, estrutura, posições contra o
   DBZ4 e o catálogo do BT4 pelo hash canônico). Só as entradas CRU_LE mudam a abertura: lidas inteiras, conferidas
   pelo SHA256 e convertidas pela receita que o PC provou (bt4_cru_abrir). LEGADO_BE e OPACO seguem como na normal.
   Tamanhos de entrada diferentes (conversor global, frente D): o DBZ4 é só a tabela de tamanhos dos quatro volumes; na
   modificada ele vale pelo SHA256 com as quatro tabelas zeradas e o volume ISO pode ter outro tamanho. A tabela da
   imagem é a do DBZ4 dela, e o manifesto confere cada posição e tamanho contra ela. A normal segue como na 1.2.0. */
#include "iso_conv.h"

#define BT4_ARQ_MAX 5
#define BT4_FLAG_MODIFICADA 4u
#define BT4_HIB_CAB 128u
#define BT4_HIB_REG 112u
#define BT4_HIB_NOME 32u
#define BT4_SEM_BASE 0xFFFFFFFFu
static const char *sBT4Nomes[BT4_ARQ_MAX] = {
    "native-disc.json", "native-roster.tsv", "native-tables0.bin", "native-tables1.bin", "bt4-manifesto.bin"
};
/* Cat_Hash do catálogo do BT4 B14 Rev2 (imagem_bt4.CATALOGO_HASH): o manifesto tem de ter sido decidido por ele. */
static const unsigned char sBT4Catalogo[32] = {
    0x5c,0xa5,0x28,0x4a,0x02,0x0c,0xd7,0xa3,0xea,0x22,0x84,0x63,0xce,0xe4,0xfc,0x29,
    0x98,0xa0,0xba,0xfe,0xd5,0x6f,0x53,0xc0,0x10,0x6d,0x71,0x94,0xc3,0xa8,0x27,0x8d
};
static const unsigned sBT4Contagens[4] = {50503, 3400, 32775, 30000};
static const char *sBT4Programas[3] = {"SLUS_219.78", "BIN/DBZ4.BIN", "BIN/DBZP.BIN"};
static const char *sBT4Hashes[3] = {
    "6c38c69f17e852ce9146b0576afbcd45ebe13208921c06e088b712c01dd84d3a",
    "80471637383e6c6a00a222a5808b5ee241e286b60bcce5b47cdddb8ebf4e5bd6",
    "0562c337d27adbb141030ddd616326118b181cee381a512351bc4421b8a35707"
};
/* O DBZ4 da B14 Rev2: 234.512 bytes, as quatro estruturas de partição do ADXF nestes deslocamentos (cabeçalho de 282
   bytes e um u16 por entrada) e zeros entre elas. SHA256 do arquivo com as quatro tabelas de u16 zeradas
   (imagem_bt4.DBZ4_MASCARADO_SHA256): a identidade do DBZ4 na imagem modificada. */
#define BT4_DBZ4_TAM 234512u
#define BT4_SETORES 2888112
static const unsigned sBT4Dbz4Tabelas[4] = {0x0u, 0x18BB0u, 0x1A760u, 0x2A890u};
static const unsigned char sBT4Dbz4Mascarado[32] = {
    0xd4,0xf8,0x60,0x43,0x4d,0xb8,0x8a,0x65,0x01,0x24,0xf8,0xfc,0xe8,0x5e,0xf7,0x7f,
    0x06,0x4f,0xad,0x2f,0xd0,0xe4,0xa8,0xe9,0x21,0xfa,0x58,0xf1,0xa6,0x4e,0x50,0x26
};
static __int64 sBT4Cauda[BT4_ARQ_MAX];
static unsigned sBT4CaudaTam[BT4_ARQ_MAX];
static unsigned sBT4Flags;
static unsigned char sBT4RodapeContas[12]; /* convertidas, cruas e vazias do rodapé */
/* Imagem modificada: só os registros CRU_LE (BT4_HIB_REG bytes cada, na ordem das entradas) e a tabela das receitas
   ficam na memória depois do boot; NULL na normal. */
static unsigned char *sBT4Cru;
static unsigned sBT4NCru;
static char *sBT4Receitas;
static unsigned sBT4NReceitas;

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
    sBT4Flags = 0;
    memset(sBT4CaudaTam, 0, sizeof(sBT4CaudaTam));
    free(sBT4Cru);
    free(sBT4Receitas);
    sBT4Cru = NULL;
    sBT4Receitas = NULL;
    sBT4NCru = sBT4NReceitas = 0;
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
    unsigned i, k, crc = 0xFFFFFFFFu, flags, total = 0, narq;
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
    narq = flags & BT4_FLAG_MODIFICADA ? 5 : 4;
    if (le32(b + 16) != 1 || flags & ~7u || le32(b + 40) != narq)
        return bt4_erro("versão, flags ou contagem de arquivos do rodapé inválida");
    if (flags & 1) return bt4_erro("imagem parcial de diagnóstico, sempre proibida");
    if ((flags & 2) && (flags & BT4_FLAG_MODIFICADA)) return bt4_erro("imagem modificada com receitas de teste");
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
    for (i = 64 + 80 * narq; i < SETOR; i++) if (b[i]) return bt4_erro("reserva do rodapé não zerada");
    for (i = 0; i < narq; i++) {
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
    sBT4Flags = flags;
    /* As contagens do rodapé, para o manifesto conferir depois dos volumes. */
    memcpy(sBT4RodapeContas, b + 44, 12);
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

/* O manifesto da imagem modificada (imagem_bt4.montar_manifesto; as mesmas regras do ler_manifesto do PC). Depois
   dos volumes: cada registro tem de cair na posição e no tamanho do índice do DBZ4. Guarda só os CRU_LE. */
static int bt4_manifesto(void) {
    unsigned char *m;
    unsigned n = sBT4CaudaTam[4], k, i, v, j = 0, contas[4] = {0, 0, 0, 0}, sem = 0, vazias = 0, ncru = 0;
    unsigned char *cru;
    if (n < BT4_HIB_CAB || (m = (unsigned char *)malloc(n)) == NULL) return bt4_erro("manifesto curto ou sem memória");
    if (!ler(sBT4Cauda[4], m, n)) { free(m); return bt4_erro("manifesto ilegível"); }
    k = le32(m + 28);
    if (memcmp(m, "BT4X360-HIBRIDO\0", 16) || le32(m + 16) != 1 || le32(m + 20) != BT4_HIB_REG ||
        le32(m + 24) != 116678 || k >= 256 || le32(m + 120) || le32(m + 124) ||
        n != BT4_HIB_CAB + BT4_HIB_NOME * k + BT4_HIB_REG * 116678u || memcmp(m + 72, sBT4Catalogo, 32)) {
        free(m);
        return bt4_erro("manifesto com cabeçalho, tamanho ou catálogo inválido");
    }
    for (i = 0; i < k; i++) {
        const char *nome = (const char *)m + BT4_HIB_CAB + BT4_HIB_NOME * i;
        unsigned z = 0, x;
        while (z < BT4_HIB_NOME && nome[z]) z++;
        for (x = z; x < BT4_HIB_NOME; x++) if (nome[x]) break;
        if (!z || z == BT4_HIB_NOME || x != BT4_HIB_NOME || (i && strcmp(nome - BT4_HIB_NOME, nome) >= 0)) {
            free(m);
            return bt4_erro("manifesto com tabela de receitas inválida");
        }
    }
    cru = (unsigned char *)malloc((size_t)(le32(m + 108) ? le32(m + 108) : 1) * BT4_HIB_REG);
    if (cru == NULL) { free(m); return bt4_erro("manifesto sem memória"); }
    for (v = 0; v < 4; v++) {
        for (i = 0; i < sBT4Contagens[v]; i++, j++) {
            const unsigned char *e = m + BT4_HIB_CAB + BT4_HIB_NOME * k + BT4_HIB_REG * j;
            unsigned estado = le32(e + 20), receita = le32(e + 24), corpo = le32(e + 28), tam = le32(e + 16);
            unsigned bv = le32(e + 32), bi = le32(e + 36), extras = le32(e + 40), ok;
            __int64 pos = (__int64)le32(e + 8) + (__int64)le32(e + 12) * ((__int64)4294967295u + 1);
            int mesmo = !memcmp(e + 48, e + 80, 32);
            if (le32(e) != v || le32(e + 4) != i || le32(e + 44) || receita > k || extras & ~1u ||
                pos != sAfs[v].ini + sAfs[v].tab[i * 2] || tam != sAfs[v].tab[i * 2 + 1]) {
                ok = 0;
            } else if (estado == 1) {
                ok = receita && !corpo && bv < 4 && bi < sBT4Contagens[bv] && !extras;
            } else if (estado == 2) {
                ok = bv == BT4_SEM_BASE && bi == BT4_SEM_BASE && mesmo && !receita == !corpo && corpo <= tam &&
                     (!extras || (receita && v == 1 && i == 4));
                if (ok && ncru < le32(m + 108)) memcpy(cru + BT4_HIB_REG * ncru++, e, BT4_HIB_REG);
                else if (ok) ok = 0;
                sem += !receita;
            } else if (estado == 3) {
                ok = !receita && !corpo && bv == BT4_SEM_BASE && bi == BT4_SEM_BASE && mesmo && !extras;
                vazias += !tam;
            } else {
                ok = 0;
            }
            if (!ok) {
                Diario_Escrever("iso: B14 modificada: registro pzs4us%u/%05u do manifesto incoerente", v, i);
                free(cru);
                free(m);
                return bt4_erro("manifesto com registro incoerente");
            }
            contas[estado]++;
        }
    }
    if (contas[1] != le32(m + 104) || contas[2] != le32(m + 108) || contas[3] != le32(m + 112) ||
        sem != le32(m + 116) || ncru != contas[2] || le32(sBT4RodapeContas) != contas[1] ||
        le32(sBT4RodapeContas + 4) != contas[2] + contas[3] - vazias || le32(sBT4RodapeContas + 8) != vazias) {
        free(cru);
        free(m);
        return bt4_erro("contagens do manifesto diferentes das do cabeçalho ou do rodapé");
    }
    sBT4Receitas = (char *)malloc(BT4_HIB_NOME * (k ? k : 1));
    if (sBT4Receitas == NULL) { free(cru); free(m); return bt4_erro("manifesto sem memória"); }
    memcpy(sBT4Receitas, m + BT4_HIB_CAB, BT4_HIB_NOME * k);
    sBT4NReceitas = k;
    sBT4Cru = cru;
    sBT4NCru = ncru;
    free(m);
    Diario_Escrever("iso: B14 MODIFICADA: manifesto conferido, %u convertidas no PC, %u cruas convertidas na carga "
                    "(%u sem receita provada), %u sem formato", contas[1], contas[2], sem, contas[3]);
    return ISO_OK;
}

/* O registro CRU_LE da entrada, ou NULL (busca binária: os registros seguem a ordem das entradas). */
static const unsigned char *bt4_cru_achar(int part, int ent) {
    unsigned lo = 0, hi = sBT4NCru;
    while (lo < hi) {
        unsigned meio = lo + (hi - lo) / 2;
        const unsigned char *e = sBT4Cru + BT4_HIB_REG * meio;
        unsigned v = le32(e), i = le32(e + 4);
        if (v < (unsigned)part || (v == (unsigned)part && i < (unsigned)ent)) lo = meio + 1;
        else hi = meio;
    }
    if (lo < sBT4NCru && le32(sBT4Cru + BT4_HIB_REG * lo) == (unsigned)part &&
        le32(sBT4Cru + BT4_HIB_REG * lo + 4) == (unsigned)ent) return sBT4Cru + BT4_HIB_REG * lo;
    return NULL;
}

/* Uma entrada CRU_LE: lida inteira (da pré-carga, se veio), conferida pelo SHA256 e convertida pela receita do
   manifesto, só o corpo, como o PC provou (bt4_censo_formatos.Conversor.converter), mais os ícones do Xbox no 00004
   quando o PC os provou. Falha é fatal, como a conversão de um arquivo solto. Na x86 de prova (sem PORT_BIG_ENDIAN)
   não converte: a referência LE lê o cru (headless/iso_referencia.h). */
static void bt4_cru_abrir(IsoArq *r, const char *rel, const unsigned char *e, const unsigned char *pre) {
    unsigned tam = le32(e + 16), receita = le32(e + 24), corpo = le32(e + 28);
    unsigned char hash[32];
    IsoSha s;
    LARGE_INTEGER t0;
    QueryPerformanceCounter(&t0);
    r->dados = (unsigned char *)malloc((size_t)tam + 1);
    if (r->dados == NULL || (pre != NULL ? (memcpy(r->dados, pre, tam), 0) : !ler(r->ini, r->dados, tam))) {
        Diario_Escrever("iso: B14 modificada: %s (%u bytes) sem memória ou leitura falhou", rel, tam);
        Port_Abortar();
    }
    IsoSha_Iniciar(&s);
    IsoSha_Atualizar(&s, r->dados, tam);
    IsoSha_Final(&s, hash);
    if (memcmp(hash, e + 48, 32)) {
        Diario_Escrever("iso: B14 modificada: hash da entrada crua mudou: %s", rel);
        Port_Abortar();
    }
    if (!receita) {
        Diario_Escrever("iso: B14 modificada: %s foi modificada e nenhuma receita a converteu no PC; o jogo não "
                        "pode lê-la", rel);
        Port_Abortar();
    }
#ifdef PORT_BIG_ENDIAN
    {
        char msg[240];
        const char *nome = sBT4Receitas + BT4_HIB_NOME * (receita - 1);
        unsigned char *marcas = (unsigned char *)calloc((size_t)corpo + 1, 1);
        if (marcas == NULL || Conv_Formato(nome, rel, r->dados, (conv_ofs)corpo, marcas, msg, sizeof(msg)) != 1 ||
            memchr(marcas, 0, corpo) != NULL) {
            Diario_Escrever("iso: B14 modificada: conversão de %s pela receita %s falhou: %s", rel, nome,
                            marcas == NULL ? "sem memória" : msg);
            Port_Abortar();
        }
        free(marcas);
        if ((le32(e + 40) & 1) && Conv_Icones360Padrao(r->dados, (conv_ofs)tam, msg) != 1) {
            Diario_Escrever("iso: B14 modificada: ícones do Xbox em %s: %s", rel, msg);
            Port_Abortar();
        }
        Diario_Escrever("iso: %s, %u bytes: crua, convertida na carga pela receita %s em %.1f ms", rel, tam, nome,
                        ms_desde(t0));
    }
#else
    (void)corpo;
    Diario_Escrever("iso: %s, %u bytes: crua (x86 de prova: sem conversão) em %.1f ms", rel, tam, ms_desde(t0));
#endif
}

/* (frente D) O DBZ4 com as quatro tabelas de tamanhos zeradas tem o SHA256 da B14 Rev2. */
static int bt4_dbz4_mascarado(__int64 ini, unsigned tam) {
    unsigned char *b, hash[32];
    unsigned v;
    IsoSha s;
    if (tam != BT4_DBZ4_TAM || (b = (unsigned char *)malloc(BT4_DBZ4_TAM)) == NULL) return 0;
    if (!ler(ini, b, BT4_DBZ4_TAM)) { free(b); return 0; }
    for (v = 0; v < 4; v++) memset(b + sBT4Dbz4Tabelas[v] + 282, 0, 2 * sBT4Contagens[v]);
    IsoSha_Iniciar(&s);
    IsoSha_Atualizar(&s, b, BT4_DBZ4_TAM);
    IsoSha_Final(&s, hash);
    free(b);
    return !memcmp(hash, sBT4Dbz4Mascarado, 32);
}

static int bt4_identificar(void) {
    unsigned i;
    unsigned char hash[32];
    char hex[65];
    __int64 ini;
    unsigned tam;
    int r, outra;
    /* A imagem B14 é maior que 4 GiB. O tamanho do PVD é só o da ISO,
       enquanto o transporte inclui também a cauda e seu rodapé. Outro tamanho de volume só na imagem modificada
       (frente D: um mod que muda tamanhos refaz a ISO); sem rodapé de imagem, como antes, não suportada. */
    outra = sVolumeTam != ((__int64)BT4_SETORES * SETOR);
    if (outra) {
        unsigned char m[16];
        if (sIsoTam <= sVolumeTam || !ler(sIsoTam - SETOR, m, 16) || memcmp(m, "BT4X360-IMAGEM\0\0", 16))
            return ISO_NAO_SUPORTADA;
    }
    r = bt4_rodape();
    if (r != ISO_OK) return r;
    if (outra && !(sBT4Flags & BT4_FLAG_MODIFICADA)) {
        Diario_Escrever("iso: B14 com volume de %u setores (a Rev2 tem %u) numa imagem que não é a modificada",
                        (unsigned)(sVolumeTam / SETOR), (unsigned)BT4_SETORES);
        return ISO_NAO_SUPORTADA;
    }
    for (i = 0; i < 3; i++) {
        if (achar(sBT4Programas[i], &ini, &tam) <= 0 || tam == 0 || tam > 16 * 1024 * 1024 ||
            !bt4_hash(ini, (unsigned)tam, hash)) return bt4_erro("programa de identidade ausente ou ilegível");
        hexa(hash, 32, hex);
        if (strcmp(hex, sBT4Hashes[i]) && i == 1 && (sBT4Flags & BT4_FLAG_MODIFICADA) && bt4_dbz4_mascarado(ini, tam)) {
            Diario_Escrever("iso: B14 modificada: DBZ4 com outras tabelas de tamanhos (o resto igual ao da Rev2)");
        } else if (strcmp(hex, sBT4Hashes[i])) {
            Diario_Escrever("iso: revisão B14 não suportada: SHA-256 de %s diferente da inglesa Rev2", sBT4Programas[i]);
            return ISO_NAO_SUPORTADA;
        }
    }
    r = bt4_volumes();
    if (r == ISO_OK && (sBT4Flags & BT4_FLAG_MODIFICADA)) r = bt4_manifesto();
    return r;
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
