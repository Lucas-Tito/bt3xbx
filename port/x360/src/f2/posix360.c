/*
 * F2: o pedaço de POSIX e de biblioteca C que o port usa e a CRT do Xbox 360 não tem, sobre a API do console. As
 * declarações que o código do jogo e do port vê estão em port/x360/shim (o c89.py pré-processa com elas).
 *   - ambiente: getenv lê uma tabela (padrões da build sem janela + game:\environment.txt, linhas NOME=VALOR, e
 *     -NOME para tirar uma variável, como BT3_DEMO para rodar os menus);
 *   - arquivos: caminhos com '/' viram '\' e caminho relativo vai para game:\ (a pasta do .xex);
 *   - saída de texto (stdout, stderr, printf): game:\output.txt, com buffer; o commit ("c") é da thread do diário (a cada
 *     50 ms, só com algo no buffer), não da thread do jogo (F5/08.md, "Os logs e os engasgos");
 *   - tempo, pastas, threads (pthread sobre threads e seções críticas) e os atômicos do GCC.
 */
#include <xtl.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <stdlib.h>
#include "diario.h"
#include "diagnostico360.h"
#include "mods360.h"

/* ------------------------------------------------------------------ ambiente */

#define MAX_VARS 128
#define CONFIG_PADRAO "game:\\saves\\bt3_settings.txt"
static char sNome[MAX_VARS][48], sValor[MAX_VARS][160];
static int sVars;

static void definir(const char *nome, const char *valor) {
    int i;
    for (i = 0; i < sVars; i++) {
        if (strcmp(sNome[i], nome) == 0) {
            break;
        }
    }
    if (valor == NULL) { /* tirar: a última entra no lugar */
        if (i < sVars) {
            sVars--;
            if (i != sVars) {
                memmove(sNome[i], sNome[sVars], sizeof(sNome[i]));
                memmove(sValor[i], sValor[sVars], sizeof(sValor[i]));
            }
        }
        return;
    }
    if (i == MAX_VARS) {
        return;
    }
    strncpy(sNome[i], nome, sizeof(sNome[i]) - 1);
    strncpy(sValor[i], valor, sizeof(sValor[i]) - 1);
    if (i == sVars) {
        sVars++;
    }
}

void Port_X360FecharSaida(void);
static void depois_do_ambiente(void);

/* As chaves do diário (diario.c, que não lê o ambiente): BT3_LOG_SINCRONO=1 (uma linha, um flush, como antes do anel) e
   BT3_LOG_FLUSH_MS=<ms> (a idade máxima de uma linha gravada sem flush). Também liga o game:\output.txt à thread do
   diário. Chamada nos dois fins de Ambiente_Carregar. */
const char *Port_Versao360(void);
const char *Port_Carimbo360(void);

static void diario_ambiente(void) {
    const char *l = getenv("BT3_LOG"), *s, *m;
    int i;
    gX360Log = l != NULL && strcmp(l, "1") == 0;
    if (!gX360Log) return;
    s = getenv("BT3_LOG_SINCRONO");
    m = getenv("BT3_LOG_FLUSH_MS");
    Diario_Abrir("game:\\bt3xbx.log");
    Diario_Gancho(Port_X360FecharSaida);
    Diario_Escrever("versão: %s (build %s)", Port_Versao360(), Port_Carimbo360());
    Diario_Configurar(s != NULL && atoi(s) != 0, m != NULL ? atoi(m) : 0);
    for (i = 0; i < sVars; i++) Diario_Escrever("ambiente: %s=%s", sNome[i], sValor[i]);
}

/* Padrões da luta de demonstração sem janela (os do ciclo da F1, port/x360/tools/f1.sh), e por cima o arquivo. */
void Ambiente_Carregar(const char *caminho) {
    FILE *f;
    char linha[256];
    /* o jogo como ele roda (23/10/2026, pedido do mantenedor): sem a luta de demonstração, desenhando pela GPU com a VU1 em
       HLSL, a gravação e o desenho em threads próprias (F5, etapa 8), o som do jogo (F6) e o 16:9 (decisão 26); a 1,33,
       o afiado, o FXAA, os alvos residentes, o envio por linhas e a VU1 direto já são padrão no backend. Os testes que
       queriam o de antes dizem no environment.txt (BT3_DEMO=1, BT3_GS=none, -BT3_SOM, -BT3_WIDE...) */
    definir("BT3_GS", "gpu");
    definir("BT3_VU1", "1");
    definir("BT3_VU_VERTS", "98304");
    definir("BT3_MEM_PISO_MB", "32");
    definir("BT3_MEM_TEX_MB", "128");
    definir("BT3_GS_THREAD", "1");
    definir("BT3_GS_DESENHO", "1");
    definir("BT3_SOM", "1");
    definir("BT3_WIDE", "1");
    /* o estado dos players de som contado em vblanks (snd_adx.c, by_ticks): a boca de quem fala e as telas que esperam
       o fim da voz andam sem dispositivo de som. Padrão desde a F2; a F6, etapa 1 (docs/x360/plano/F6/00-escopo.md,
       seção 1.1 e a correção no fim) o supôs ausente, e a rodada da VU1 da F5 (F5/06.md) mostrou as bocas mexendo */
    definir("BT3_SOUND_TICKS", "1");
    /* (05/12/2026, decisão 54) as opções do Tag Team ficam salvas entre aberturas: o arquivo de opções do port
       (port/src/plat_settings.c), ao lado dos saves e fora do cartão; no 360 só o menu do Tag Team grava nele */
    definir("BT3_SETTINGS", CONFIG_PADRAO);
    definir("BT3_DATA", "game:\\gamedata");
    definir("BT3_SAVES", "game:\\saves");
    /* BT3_HASH (a linha por quadro do estado360.c) não tem padrão: o hash.txt do console não é critério (decisão 17, F5/08.md)
       e custa uma escrita que estende o arquivo no FATX a cada 4 KB; liga-se com BT3_HASH=game:\hash.txt no environment.txt */
    /* o item 4 do menu principal (Dragon Net Battle, src/menu/menu_a.c) fica escondido, como nos roteiros sem
       janela (menus.sh): o mesmo menu nas três builds, e os roteiros de controle não se desalinham (decisão 22) */
    definir("BT3_MENU_ITEM4", "0");
    f = fopen(caminho, "r");
    if (f == NULL) {
        Diario_Escrever("ambiente: sem %s, só os padrões", caminho);
        depois_do_ambiente();
        return;
    }
    while (fgets(linha, sizeof(linha), f) != NULL) {
        char *igual = strchr(linha, '=');
        size_t n = strlen(linha);
        while (n > 0 && (linha[n - 1] == '\n' || linha[n - 1] == '\r')) {
            linha[--n] = '\0';
        }
        if (linha[0] == '-' && linha[1] != '\0') {
            definir(linha + 1, NULL);
            Diario_Escrever("ambiente: sem %s", linha + 1);
        } else if (igual != NULL && linha[0] != '#') {
            *igual = '\0';
            definir(linha, igual + 1);
            Diario_Escrever("ambiente: %s=%s", linha, igual + 1);
        }
    }
    fclose(f);
    depois_do_ambiente();
}

char *getenv(const char *nome) {
    int i;
    if (!gX360Log && Diagnostico360_Chave(nome)) return NULL;
    for (i = 0; i < sVars; i++) {
        if (strcmp(sNome[i], nome) == 0) {
            return sValor[i];
        }
    }
    return NULL;
}

/* ------------------------------------------------------------------ arquivos */

static void caminho360(const char *de, char *para, size_t n) {
    size_t i, k = 0;
    if (strchr(de, ':') == NULL) {
        strncpy(para, "game:\\", n);
        k = strlen(para);
    }
    for (i = 0; de[i] != '\0' && k + 1 < n; i++) {
        para[k++] = de[i] == '/' ? '\\' : de[i];
    }
    para[k] = '\0';
}

/* iso360.c: os dados do jogo de dentro da ISO (decisão 18) */
void *Iso_Abrir(const char *rel);
void *Iso_DeArquivo(FILE *f, const char *rel);
const char *Conv_FormatoDe(const char *nome);
int Iso_Eh(const void *f);
size_t Iso_Ler(void *buf, size_t tam, size_t n, void *f);
int Iso_Posicionar(void *f, long desl, int origem);
long Iso_Posicao(void *f);
int Iso_Fechar(void *f);
int Iso_Caractere(void *f);

/* (F6) A pasta mods/ sob a raiz, vista uma vez no boot (depois do ambiente, antes das threads): sem ela, o fopen de um
   caminho de mods/ (o primeiro de cada Port_FilePath, a cada ADXT_Start* na thread do jogo) volta NULL sem uma busca no
   FATX. Uma pasta mods/ criada com o jogo rodando só vale na abertura seguinte. */
static int sSemMods=1;

static void mods_no_boot(void) {
    const char *raiz;
    char m[512], c[512];
    DWORD at;
#pragma warning(suppress : 4996) /* (o getenv é o daqui, que lê o environment.txt) */
    raiz = getenv("BT3_DATA");
    if (raiz == NULL || raiz[0] == '\0') {
        return;
    }
    _snprintf(m, sizeof(m) - 1, "%s/mods", raiz);
    m[sizeof(m) - 1] = '\0';
    caminho360(m, c, sizeof(c));
    at = GetFileAttributes(c);
    sSemMods = at == (DWORD)-1 || (at & FILE_ATTRIBUTE_DIRECTORY) == 0;
    Diario_Escrever("arquivos: %s %s", c, sSemMods ? "não existe: os caminhos de mods/ não vão ao FATX" : "existe");
}

FILE *Port_X360Saida(void);

/* o que se faz uma vez com o ambiente lido, nos dois fins de Ambiente_Carregar */
/* Roteiro sem arquivo de opções escolhido não lê nem grava o do jogador: a prova não depende do que ele mudou e não
   muda o dele. */
static void configuracoes(void) {
    const char *s = getenv("BT3_SETTINGS");
    if (s != NULL && strcmp(s, CONFIG_PADRAO) == 0 && getenv("BT3_ROTEIRO") != NULL) {
        definir("BT3_SETTINGS", "");
        Diario_Escrever("ambiente: roteiro sem BT3_SETTINGS, opções sem arquivo");
    }
}

static void depois_do_ambiente(void) {
    diario_ambiente();
    configuracoes();
    mods_no_boot();
    Mods360_NoBoot(sSemMods);
    /* (F6) o game:\output.txt criado aqui, na main antes das threads: o primeiro fprintf(stderr) do jogo o criava na
       thread do jogo (o do dispositivo de som, snd_adx.c, dentro de um RPC; o suspeito do RPC de 54 ms da rodada do
       console, plano/F6/05.md) */
    Port_X360Saida();
}

/* Sem diagnóstico, nenhuma escrita auxiliar do código comum escapa para a pasta do título.
   Saves e configurações explicitamente escolhidas continuam funcionais. crash.txt usa a API direta. */
static int escrita_permitida(const char *caminho, const char *modo) {
    char c[512], raiz[512];
    const char *s;
    size_t n;
    if (gX360Log || (strchr(modo, 'w') == NULL && strchr(modo, 'a') == NULL && strchr(modo, '+') == NULL)) return 1;
    caminho360(caminho, c, sizeof(c));
    s = getenv("BT3_SAVES");
    caminho360(s != NULL ? s : "saves", raiz, sizeof(raiz));
    n = strlen(raiz);
    if (strncmp(c, raiz, n) == 0 && c[n] == '\\') return 1;
    s = getenv("BT3_SETTINGS");
    if (s != NULL && s[0] != '\0') {
        caminho360(s, raiz, sizeof(raiz));
        if (strcmp(c, raiz) == 0) return 1;
    }
    return 0;
}

/* (05/12/2026) A pasta do arquivo de opções (game:\saves) só nasce no primeiro save do jogo: a primeira gravação das
   opções do Tag Team a cria, em vez de o boot criar pasta sem ninguém ter mudado nada. 1: criou, vale tentar de novo. */
static int pasta_das_opcoes(const char *c) {
    char pasta[512], *barra;
    const char *s = getenv("BT3_SETTINGS");
    if (s == NULL || s[0] == '\0') return 0;
    caminho360(s, pasta, sizeof(pasta));
    if (strcmp(c, pasta) != 0) return 0;
    barra = strrchr(pasta, '\\');
    if (barra == NULL || barra == pasta || barra[-1] == ':') return 0;
    *barra = '\0';
    return CreateDirectory(pasta, NULL) != 0;
}

/* Leitura sob a raiz de dados (BT3_DATA): da ISO, se houver uma. O resto é arquivo de verdade; sob a raiz, os dados
   estão no formato do PS2 (mods/, ou soltos sem ISO), e o que tem conversor se converte ao abrir, como a ISO. */
FILE *Port_X360Fopen(const char *caminho, const char *modo) {
    char c[512], rel[256];
    const char *raiz = getenv("BT3_DATA");
    size_t n = raiz != NULL ? strlen(raiz) : 0;
    int dados = 0;
    FILE *f;
    if (!escrita_permitida(caminho, modo)) return NULL;
    if (n > 0 && strchr(modo, 'w') == NULL && strchr(modo, 'a') == NULL && strchr(modo, '+') == NULL &&
        strncmp(caminho, raiz, n) == 0 && (caminho[n] == '/' || caminho[n] == '\\')) {
        size_t i;
        void *v;
        for (i = 0; caminho[n + 1 + i] != '\0' && i + 1 < sizeof(rel); i++) {
            rel[i] = caminho[n + 1 + i] == '\\' ? '/' : caminho[n + 1 + i];
        }
        rel[i] = '\0';
        if (sSemMods && strncmp(rel, "mods/", 5) == 0) {
            return NULL; /* sem a pasta (vista no boot) */
        }
        v = Iso_Abrir(rel);
        if (v != (void *)-1) {
            return (FILE *)v;
        }
        dados = 1;
    }
    caminho360(caminho, c, sizeof(c));
    f = fopen(c, modo);
    if (f == NULL && strchr(modo, 'w') != NULL && pasta_das_opcoes(c)) {
        f = fopen(c, modo);
    }
    if (f != NULL && dados) {
        const char *nome = strncmp(rel, "mods/", 5) == 0 ? rel + 5 : rel;
        if (Conv_FormatoDe(nome) != NULL) {
            void *v = Iso_DeArquivo(f, nome);
            fclose(f);
            return (FILE *)v;
        }
    }
    return f;
}

/* as leituras do shim: arquivo da ISO ou da CRT */
size_t Port_X360Fread(void *buf, size_t tam, size_t n, FILE *f) {
    return Iso_Eh(f) ? Iso_Ler(buf, tam, n, f) : fread(buf, tam, n, f);
}

int Port_X360Fseek(FILE *f, long desl, int origem) {
    return Iso_Eh(f) ? Iso_Posicionar(f, desl, origem) : fseek(f, desl, origem);
}

long Port_X360Ftell(FILE *f) {
    return Iso_Eh(f) ? Iso_Posicao(f) : ftell(f);
}

void Port_X360Rewind(FILE *f) {
    if (Iso_Eh(f)) {
        Iso_Posicionar(f, 0, SEEK_SET);
    } else {
        rewind(f);
    }
}

int Port_X360Fclose(FILE *f) {
    return Iso_Eh(f) ? Iso_Fechar(f) : fclose(f);
}

int Port_X360Fgetc(FILE *f) {
    return Iso_Eh(f) ? Iso_Caractere(f) : fgetc(f);
}

char *Port_X360Fgets(char *s, int n, FILE *f) {
    int i = 0, c = 0;
    if (!Iso_Eh(f)) {
        return fgets(s, n, f);
    }
    while (i + 1 < n && (c = Iso_Caractere(f)) != EOF) {
        s[i++] = (char)c;
        if (c == '\n') {
            break;
        }
    }
    s[i] = '\0';
    return i > 0 ? s : NULL;
}

/* Para a gravação atômica do cartão (port/src/plat_mc.c, decisão 22): MoveFile não troca o nome por cima de um arquivo
   que existe (o FATX recusa), então quem chama apaga o destino antes. */
int Port_X360Remove(const char *caminho) {
    char c[512];
    caminho360(caminho, c, sizeof(c));
    return DeleteFile(c) ? 0 : -1;
}

int Port_X360Rename(const char *de, const char *para) {
    char a[512], b[512];
    caminho360(de, a, sizeof(a));
    caminho360(para, b, sizeof(b));
    return MoveFile(a, b) ? 0 : -1;
}

static FILE *sSaida;

FILE *Port_X360Saida(void) {
    if (!gX360Log) return NULL;
    if (sSaida == NULL) {
        /* nunca _IONBF: sem buffer, o _flsbuf da CRT do XDK faz _write(fh, &ch, 1) com ch int
           (Source/crt/_flsbuf.c:189), e no PowerPC sai o byte alto, 0, de cada caractere. "c": fflush e
           _flushall chamam FlushFileBuffers (_commit), como o diario.c */
        sSaida = fopen("game:\\output.txt", "wc");
    }
    return sSaida;
}

/* Na saída do jogo (Port_Sair), na queda, pela thread do diário a cada lote (Diario_Gancho) e, sem ela, a cada vblank
   (estado360.c): o buffer vai até o disco ("c"). Sem fclose, de propósito: uma escrita tardia de outra thread
   reabriria com "w" e apagaria o arquivo. O fflush trava o FILE: um fprintf do jogo que chegue durante o commit espera
   por ele, e isso só acontece quando o jogo imprime. */
void Port_X360FecharSaida(void) {
    /* só com algo no buffer: com "c" o fflush chama FlushFileBuffers mesmo vazio (Source/crt/fflush.c:114), e
       isto roda a cada lote do diário (ou a cada vblank, no jeito síncrono) */
    if (sSaida != NULL && sSaida->_ptr != sSaida->_base) {
        fflush(sSaida);
    }
}

int Port_Printf(const char *formato, ...) {
    va_list ap;
    int r;
    FILE *f = Port_X360Saida();
    if (f == NULL) {
        return 0;
    }
    va_start(ap, formato);
    r = vfprintf(f, formato, ap);
    va_end(ap);
    if (!Diario_Assincrono()) { /* (com a thread do diário, o commit é dela, a cada 50 ms: o fflush por printf era um flush) */
        fflush(f);
    }
    return r;
}

/* O shim passa NULL para stdout/stderr com o log desligado. Arquivos reais continuam na CRT. */
int Port_X360Fprintf(FILE *f, const char *formato, ...) {
    va_list ap;
    int n;
    if (f == NULL) return 0;
    va_start(ap, formato);
    n = vfprintf(f, formato, ap);
    va_end(ap);
    return n;
}
/* snprintf para o código que passa pelo c89.py (o cl em C89 só tem _vsnprintf, que não termina a cadeia quando
   corta): sempre termina, devolve o que _vsnprintf devolveu. */
int Port_X360Snprintf(char *out, unsigned size, const char *formato, ...) {
    va_list ap;
    int n;
    if (out == NULL || size < 1) return -1;
    va_start(ap, formato);
    n = _vsnprintf(out, size - 1, formato, ap);
    va_end(ap);
    out[size - 1] = 0;
    return n;
}
int Port_X360Fputs(const char *s, FILE *f) { return f == NULL ? 0 : fputs(s, f); }
int Port_X360Fputc(int c, FILE *f) { return f == NULL ? c : fputc(c, f); }
size_t Port_X360Fwrite(const void *p, size_t t, size_t n, FILE *f) {
    return f == NULL ? n : fwrite(p, t, n, f);
}
int Port_X360Fflush(FILE *f) { return f == NULL ? 0 : fflush(f); }

struct stat { long st_size; int st_mode; long st_mtime; };

int stat(const char *caminho, struct stat *st) {
    char c[512];
    WIN32_FILE_ATTRIBUTE_DATA d;
    caminho360(caminho, c, sizeof(c));
    if (!GetFileAttributesEx(c, GetFileExInfoStandard, &d)) {
        return -1;
    }
    st->st_size = (long)d.nFileSizeLow;
    st->st_mode = (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ? 0x4000 : 0x8000;
    st->st_mtime = 0;
    return 0;
}

int mkdir(const char *caminho, int modo) {
    char c[512];
    (void)modo;
    caminho360(caminho, c, sizeof(c));
    return CreateDirectory(c, NULL) ? 0 : -1;
}

int chdir(const char *caminho) {
    (void)caminho;
    return 0; /* tudo é relativo a game:\ (caminho360) */
}

struct dirent { char d_name[256]; };
typedef struct x360_dir { HANDLE h; WIN32_FIND_DATA d; int primeiro; struct dirent e; } DIR;

DIR *opendir(const char *caminho) {
    char c[512];
    DIR *d = (DIR *)calloc(1, sizeof(DIR));
    caminho360(caminho, c, sizeof(c) - 3);
    strcat(c, "\\*");
    if (d == NULL) {
        return NULL;
    }
    d->h = FindFirstFile(c, &d->d);
    if (d->h == INVALID_HANDLE_VALUE) {
        free(d);
        return NULL;
    }
    d->primeiro = 1;
    return d;
}

struct dirent *readdir(DIR *d) {
    if (!d->primeiro && !FindNextFile(d->h, &d->d)) {
        return NULL;
    }
    d->primeiro = 0;
    strncpy(d->e.d_name, d->d.cFileName, sizeof(d->e.d_name) - 1);
    return &d->e;
}

int closedir(DIR *d) {
    FindClose(d->h);
    free(d);
    return 0;
}

/* ------------------------------------------------------------------ tempo */

struct timespec { long tv_sec; long tv_nsec; };

int clock_gettime(int relogio, struct timespec *ts) {
    LARGE_INTEGER c, f;
    unsigned __int64 n, hz;
    (void)relogio;
    QueryPerformanceCounter(&c);
    QueryPerformanceFrequency(&f);
    n = (unsigned __int64)c.QuadPart;
    hz = (unsigned __int64)f.QuadPart;
    /* segundos e resto separados: contador * 1e9 passaria de 64 bits uns 6 minutos depois do boot (50 MHz) */
    ts->tv_sec = (long)(n / hz);
    ts->tv_nsec = (long)((n % hz) * 1000000000ull / hz);
    return 0;
}

int nanosleep(const struct timespec *req, struct timespec *rem) {
    (void)rem;
    Sleep((DWORD)(req->tv_sec * 1000 + req->tv_nsec / 1000000));
    return 0;
}

int usleep(unsigned int us) {
    Sleep(us / 1000);
    return 0;
}

/* ------------------------------------------------------------------ threads */

typedef struct { size_t stack; } pthread_attr_t;
typedef struct { void *cs; } pthread_mutex_t;
typedef struct { void *ev; } pthread_cond_t;
typedef struct { volatile long feito; } pthread_once_t;
typedef struct { void *(*fn)(void *); void *arg; } Partida;

static DWORD WINAPI partida(LPVOID p) {
    Partida s = *(Partida *)p;
    free(p);
    _controlfp(_RC_CHOP, _MCW_RC); /* toda thread do port com o mesmo modelo de float */
    s.fn(s.arg);
    return 0;
}

int pthread_create(void **t, const pthread_attr_t *attr, void *(*fn)(void *), void *arg) {
    Partida *p = (Partida *)malloc(sizeof(Partida));
    p->fn = fn;
    p->arg = arg;
    *t = CreateThread(NULL, attr != NULL && attr->stack ? (DWORD)attr->stack : 1024 * 1024, partida, p, 0, NULL);
    return *t != NULL ? 0 : -1;
}

int pthread_join(void *t, void **r) {
    (void)r;
    WaitForSingleObject((HANDLE)t, INFINITE);
    CloseHandle((HANDLE)t);
    return 0;
}

int pthread_detach(void *t) {
    CloseHandle((HANDLE)t);
    return 0;
}

int pthread_attr_init(pthread_attr_t *a) {
    a->stack = 0;
    return 0;
}

int pthread_attr_setstacksize(pthread_attr_t *a, size_t n) {
    a->stack = n;
    return 0;
}

static CRITICAL_SECTION *secao(pthread_mutex_t *m) {
    if (m->cs == NULL) {
        CRITICAL_SECTION *c = (CRITICAL_SECTION *)malloc(sizeof(CRITICAL_SECTION));
        InitializeCriticalSection(c);
        __lwsync(); /* a seção inicializada antes de o ponteiro aparecer para outro núcleo */
        if (InterlockedCompareExchangePointer(&m->cs, c, NULL) != NULL) {
            DeleteCriticalSection(c); /* outra thread criou primeiro */
            free(c);
        }
    }
    return (CRITICAL_SECTION *)m->cs;
}

int pthread_mutex_init(pthread_mutex_t *m, const void *a) {
    (void)a;
    m->cs = NULL;
    secao(m);
    return 0;
}

int pthread_mutex_lock(pthread_mutex_t *m) {
    EnterCriticalSection(secao(m));
    return 0;
}

int pthread_mutex_unlock(pthread_mutex_t *m) {
    LeaveCriticalSection(secao(m));
    return 0;
}

/* condição simples: um evento de reinício automático (quem espera solta a trava, espera, pega de novo) */
static HANDLE evento(pthread_cond_t *c) {
    if (c->ev == NULL) {
        HANDLE e = CreateEvent(NULL, FALSE, FALSE, NULL);
        __lwsync();
        if (InterlockedCompareExchangePointer(&c->ev, e, NULL) != NULL) {
            CloseHandle(e);
        }
    }
    return (HANDLE)c->ev;
}

int pthread_cond_init(pthread_cond_t *c, const void *a) {
    (void)a;
    c->ev = NULL;
    evento(c);
    return 0;
}

int pthread_cond_wait(pthread_cond_t *c, pthread_mutex_t *m) {
    HANDLE e = evento(c);
    LeaveCriticalSection(secao(m));
    WaitForSingleObject(e, INFINITE);
    EnterCriticalSection(secao(m));
    return 0;
}

/* (F5, etapa 8, degrau 1) como o pthread_cond_wait, com tempo: devolve 1 se os `ms` passaram sem sinal. É o que deixa a
   thread de gravação do gs_core.c acordar a cada tanto no intervalo entre quadros (GsD3d_Repete, a Guide). */
int Port_X360CondEsperaMs(pthread_cond_t *c, pthread_mutex_t *m, unsigned ms) {
    HANDLE e = evento(c);
    DWORD r;
    LeaveCriticalSection(secao(m));
    r = WaitForSingleObject(e, ms);
    EnterCriticalSection(secao(m));
    return r == WAIT_TIMEOUT;
}

/* a barreira de publicação do Port_GetEnv (gs_core.c): o que a thread gravou antes dela aparece antes do que grava depois */
void Port_X360Barreira(void) {
    __lwsync();
}

int pthread_cond_signal(pthread_cond_t *c) {
    SetEvent(evento(c));
    return 0;
}

int pthread_cond_broadcast(pthread_cond_t *c) {
    SetEvent(evento(c));
    return 0;
}

int pthread_once(pthread_once_t *o, void (*fn)(void)) {
    if (InterlockedCompareExchangeAcquire(&o->feito, 1, 0) == 0) {
        fn();
        __lwsync(); /* o que fn() gravou antes da marca */
        o->feito = 2;
    }
    while (o->feito != 2) {
        Sleep(0);
    }
    __lwsync();
    return 0;
}

/* ------------------------------------------------------------------ atômicos do GCC
   No 360 as Interlocked* sem Acquire/Release não têm barreira (winbase.h do XDK) e MemoryBarrier é só lwsync: a
   barreira completa que o GCC promete é __sync(). */

int __sync_lock_test_and_set(volatile int *p, int v) {
    int r = (int)InterlockedExchange((volatile LONG *)p, v);
    __lwsync(); /* acquire: nada da seção crítica sobe para antes da trava (lwsync ordena leitura->tudo) */
    return r;
}

void __sync_lock_release(volatile int *p) {
    __lwsync(); /* release */
    *p = 0;
}

int __sync_bool_compare_and_swap(volatile int *p, int velho, int novo) {
    int r;
    __sync();
    r = InterlockedCompareExchange((volatile LONG *)p, novo, velho) == velho;
    __lwsync();
    return r;
}

void __sync_synchronize(void) {
    __sync();
}
