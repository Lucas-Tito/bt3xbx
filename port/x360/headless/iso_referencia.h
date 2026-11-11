/* Só teste x86: a mesma imagem BE, com larguras preparadas no PC. Não
   chama receita nem abre uma pasta de originais. Hashes antes e depois
   de desfazer a ordem vinculam cada entrada à referência preparada.
   Mapa V2: largura 2/4/8 troca a ordem dos números; largura 1 substitui
   `quantidade` bytes pelos que vêm inline logo depois do trecho (conteúdo
   BE recomprimido pela receita, que a troca de bytes não alcança). */
#ifndef PORT_BIG_ENDIAN
FILE *__real_fopen(const char *caminho, const char *modo);

static void ref_falha(const char *rel, const char *motivo) {
    fprintf(stderr, "referência ISO: %s: %s\n", rel, motivo);
    exit(2);
}

static void ref_sha(const void *p, size_t n, unsigned char *hash) {
    IsoSha s;
    IsoSha_Iniciar(&s); IsoSha_Atualizar(&s, p, n); IsoSha_Final(&s, hash);
}

static void iso_referencia(IsoArq *a, const char *rel) {
    const char *mapa = getenv("BT3_ISO_REFERENCIA");
    static const unsigned contagens[4] = {50503, 3400, 32775, 30000};
    unsigned char cab[64], reg[80], rodape[2048], hash[32], r[12];
    unsigned v, i, id, j, n, w, ini, fim = 0, k, c;
    unsigned long long off;
    unsigned char *buf;
    FILE *f;
    long tam, pos;
    char nome[32];
    if (mapa == NULL || !*mapa || strncmp(rel, "pzs4us", 6)) return;
    if (!sBT4 || sscanf(rel, "pzs4us%u/%u.bin", &v, &i) != 2 || v > 3 || i >= contagens[v])
        ref_falha(rel, "entrada fora do perfil");
    snprintf(nome, sizeof(nome), "pzs4us%u/%05u.bin", v, i);
    if (strcmp(nome, rel)) ref_falha(rel, "nome não canônico");
    id = i;
    for (j = 0; j < v; j++) id += contagens[j];
    f = __real_fopen(mapa, "rb");
    if (!f || fseek(f, 0, SEEK_END) || (tam = ftell(f)) < 64 || fseek(f, 0, SEEK_SET) ||
        fread(cab, 1, 64, f) != 64 || memcmp(cab, "BT4-REF-LE-V2\0\0\0", 16) ||
        le32(cab + 16) != 2 || le32(cab + 20) != 116678 ||
        le32(cab + 56) != (unsigned long)tam || le32(cab + 60) != 0)
        ref_falha(rel, "cabeçalho ou tamanho do mapa");
    if (!ler(sIsoTam - 2048, rodape, 2048)) ref_falha(rel, "rodapé ilegível");
    ref_sha(rodape, 2048, hash);
    if (memcmp(cab + 24, hash, 32)) ref_falha(rel, "mapa de outra imagem");
    if (fseek(f, 64 + 80L * id, SEEK_SET) || fread(reg, 1, 80, f) != 80)
        ref_falha(rel, "índice truncado");
    off = le32(reg) | ((unsigned long long)le32(reg + 4) << 32);
    n = le32(reg + 12);
    if (le32(reg + 8) != (unsigned long)a->tam || off < 64 + 80UL * 116678 ||
        off > (unsigned long)tam || fseek(f, (long)off, SEEK_SET))
        ref_falha(rel, "registro fora do mapa ou tamanho da entrada");
    buf = malloc((size_t)a->tam + 1);
    if (!buf || Iso_Ler(buf, 1, a->tam, a) != (size_t)a->tam)
        ref_falha(rel, "leitura da entrada");
    ref_sha(buf, a->tam, hash);
    if (memcmp(hash, reg + 16, 32)) ref_falha(rel, "SHA BE da entrada");
    for (j = 0; j < n; j++) {
        if (fread(r, 1, 12, f) != 12 || (pos = ftell(f)) < 0 || pos > tam) ref_falha(rel, "trecho truncado");
        ini = le32(r); c = le32(r + 4); w = le32(r + 8);
        if ((w != 1 && w != 2 && w != 4 && w != 8) || c == 0 || ini < fim || ini > (unsigned long)a->tam ||
            c > ((unsigned long)a->tam - ini) / w) ref_falha(rel, "largura ou intervalo do trecho");
        fim = ini + c * w;
        if (w == 1) {
            if (fread(buf + ini, 1, c, f) != c) ref_falha(rel, "substituição truncada");
            if ((pos = ftell(f)) < 0 || pos > tam) ref_falha(rel, "trecho fora do mapa");
            continue;
        }
        for (k = ini; k < fim; k += w) {
            unsigned x;
            for (x = 0; x < w / 2; x++) {
                unsigned char b = buf[k + x];
                buf[k + x] = buf[k + w - 1 - x]; buf[k + w - 1 - x] = b;
            }
        }
    }
    if (fclose(f)) ref_falha(rel, "fechamento do mapa");
    ref_sha(buf, a->tam, hash);
    if (memcmp(hash, reg + 48, 32)) ref_falha(rel, "SHA LE da referência");
    free(a->dados);
    a->dados = buf;
    a->pos = 0;
}
#else
static void iso_referencia(IsoArq *a, const char *rel) { (void)a; (void)rel; }
#endif
