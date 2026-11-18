/* Transporte de uma imagem lógica em partes FATX. Incluído pelo iso360.c
   depois de le32(). Só usa a API de arquivos do XDK e números little-endian.
   O índice não identifica nem converte o jogo: identificar()/tem_marca()
   continuam obrigatórios depois de abrir o transporte.
   Um formato só, com versão (docs/x360/formatos/iso-partes.md, conv/iso_partes.c): v1 = 40 + 8 N bytes (o da 1.2.0,
   a imagem do BT4); v2 = o mesmo mais o SHA256 do arquivo lógico (o conjunto dos conversores). A versão decide o
   tamanho esperado; o SHA256 da v2 não se confere no boot (é do conversor, na gravação e na releitura). */
#define ISO_PARTES_MAX 16
#define ISO_PARTE_MAX 0xFFFFF800u
#define ISO_PARTES_CAB 40
#define ISO_PARTES_SHA 32

static HANDLE sPartes[2][ISO_PARTES_MAX];
static unsigned sNPartes, sParteTam;

static unsigned partes_crc(const unsigned char *p, unsigned n) {
    unsigned crc = 0xFFFFFFFFu, i, k;
    for (i = 0; i < n; i++) {
        unsigned b = i >= 36 && i < 40 ? 0 : p[i];
        crc ^= b;
        for (k = 0; k < 8; k++) crc = (crc >> 1) ^ ((0u - (crc & 1)) & 0xEDB88320u);
    }
    return ~crc;
}

static int partes_nome(const char *idx, unsigned i, char *nome, unsigned n) {
    size_t z = strlen(idx);
    if (z < 4 || strcmp(idx + z - 4, ".idx") || z + 1 > n) return 0;
    memcpy(nome, idx, z - 4);
    sprintf(nome + z - 4, ".%03u", i);
    return 1;
}

static void partes_fechar(unsigned via) {
    unsigned i;
    for (i = 0; i < sNPartes; i++) {
        if (sPartes[via][i] != INVALID_HANDLE_VALUE) {
            CloseHandle(sPartes[via][i]);
            sPartes[via][i] = INVALID_HANDLE_VALUE;
        }
    }
}

/* 0: todas abertas; motivo ISO_* na recusa. Nada é publicado antes de
   conferir o índice inteiro e o tamanho de todas as partes. */
static int partes_abrir(const char *idx) {
    unsigned char cab[ISO_PARTES_CAB + ISO_PARTES_MAX * 8 + ISO_PARTES_SHA];
    unsigned n, i, bytes, crc, versao;
    __int64 total;
    LARGE_INTEGER tam;
    HANDLE h;
    DWORD lidos = 0;
    char nome[512];
    h = CreateFile(idx, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        DWORD erro = GetLastError();
        Diario_Escrever("iso: índice %s ausente ou ilegível (erro %u)", idx, (unsigned)erro);
        return erro == ERROR_FILE_NOT_FOUND || erro == ERROR_PATH_NOT_FOUND ? ISO_AUSENTE : ISO_ILEGIVEL;
    }
    if (!GetFileSizeEx(h, &tam) || tam.QuadPart < ISO_PARTES_CAB || tam.QuadPart > (int)sizeof(cab)) {
        CloseHandle(h);
        Diario_Escrever("iso: índice %s com tamanho inválido", idx);
        return ISO_ILEGIVEL;
    }
    bytes = (unsigned)tam.QuadPart;
    if (!ReadFile(h, cab, bytes, &lidos, NULL) || lidos != bytes) {
        CloseHandle(h);
        Diario_Escrever("iso: índice %s truncado na leitura", idx);
        return ISO_ILEGIVEL;
    }
    CloseHandle(h);
    n = le32(cab + 20);
    versao = le32(cab + 16);
    if (memcmp(cab, "BT3X360-PARTES\0\0\0", 16) || (versao != 1 && versao != 2) ||
        !n || n > ISO_PARTES_MAX || bytes != ISO_PARTES_CAB + n * 8 + (versao == 2 ? ISO_PARTES_SHA : 0)) {
        Diario_Escrever("iso: índice %s com assinatura, versão ou contagem inválida", idx);
        return ISO_ILEGIVEL;
    }
    crc = partes_crc(cab, bytes);
    if (crc != le32(cab + 36)) {
        Diario_Escrever("iso: índice %s adulterado (CRC32 diferente)", idx);
        return ISO_ILEGIVEL;
    }
    if (le32(cab + 28) >= ISO_PARTES_MAX) {
        Diario_Escrever("iso: índice %s com tamanho lógico excessivo", idx);
        return ISO_ILEGIVEL;
    }
    total = (__int64)le32(cab + 24) + (__int64)le32(cab + 28) * ((__int64)4294967295u + 1);
    sParteTam = le32(cab + 32);
    if (!sParteTam || sParteTam > ISO_PARTE_MAX || sParteTam % SETOR || total <= 0 ||
        total > (__int64)n * sParteTam || total <= (__int64)(n - 1) * sParteTam) {
        Diario_Escrever("iso: índice %s com limites de partes inválidos", idx);
        return ISO_ILEGIVEL;
    }
    for (i = 0; i < n; i++) {
        __int64 esperado = i + 1 == n ? total - (__int64)i * sParteTam : sParteTam;
        if (le32(cab + ISO_PARTES_CAB + i * 8) != esperado || le32(cab + ISO_PARTES_CAB + i * 8 + 4)) {
            Diario_Escrever("iso: índice %s com tamanho ou reserva inválida na parte %u", idx, i);
            return ISO_ILEGIVEL;
        }
    }
    sNPartes = n;
    for (i = 0; i < n; i++) sPartes[0][i] = sPartes[1][i] = INVALID_HANDLE_VALUE;
    for (i = 0; i < n; i++) {
        if (!partes_nome(idx, i, nome, sizeof(nome))) break;
        h = CreateFile(nome, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        sPartes[0][i] = h;
        if (h == INVALID_HANDLE_VALUE) {
            Diario_Escrever("iso: parte %s faltando ou ilegível", nome);
            break;
        }
        if (!GetFileSizeEx(h, &tam) || tam.QuadPart != le32(cab + ISO_PARTES_CAB + i * 8)) {
            Diario_Escrever("iso: parte %s truncada ou com tamanho diferente do índice", nome);
            break;
        }
    }
    if (i != n) {
        partes_fechar(0);
        sNPartes = 0;
        return ISO_ILEGIVEL;
    }
    sIsoTam = total;
    sIso = sPartes[0][0];
    Diario_Escrever("iso: índice %s, versão %u, %u partes, %.0f bytes lógicos", idx, versao, n, (double)total);
    return ISO_OK;
}

static int partes_leitora(const char *idx) {
    unsigned i;
    char nome[512];
    for (i = 0; i < sNPartes; i++) {
        if (!partes_nome(idx, i, nome, sizeof(nome))) break;
        sPartes[1][i] = CreateFile(nome, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (sPartes[1][i] == INVALID_HANDLE_VALUE) break;
    }
    if (i != sNPartes) {
        partes_fechar(1);
        return 0;
    }
    sIsoLeitora = sPartes[1][0];
    return 1;
}

/* A trava da via já está tomada pelo chamador. Uma leitura pode cruzar
   qualquer quantidade de partes, inclusive a marca e as tabelas AFS. */
static int partes_ler(unsigned via, __int64 pos, void *buf, unsigned long n) {
    unsigned char *p = (unsigned char *)buf;
    if (pos < 0 || pos > sIsoTam || (__int64)n > sIsoTam - pos) return 0;
    while (n) {
        unsigned parte = (unsigned)(pos / sParteTam);
        unsigned off = (unsigned)(pos % sParteTam);
        unsigned long lote = sParteTam - off;
        DWORD lidos = 0;
        LARGE_INTEGER desl;
        if (lote > n) lote = n;
        desl.QuadPart = off;
        if (parte >= sNPartes || !SetFilePointerEx(sPartes[via][parte], desl, NULL, FILE_BEGIN) ||
            !ReadFile(sPartes[via][parte], p, lote, &lidos, NULL) || lidos != lote) return 0;
        p += lote;
        pos += lote;
        n -= lote;
    }
    return 1;
}
