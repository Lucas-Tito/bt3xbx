/* O leitor do produto sobre POSIX nas provas sem janela. Sem BT3_ISO,
   as chamadas originais de stdio continuam na libc, salvo com BT3_ISO_BUSCA=1: aí o leitor faz a busca automática
   pelos nomes públicos (bt4-x360.idx, bt3-x360.iso, bt3-x360.iso.idx, nesta ordem: com as duas imagens boas, o BT4) na pasta de
   TESTE_GAME, como no console. O cookie exercita
   fread/fseek/fgets reais, inclusive os metadados abertos pelo perfil.
   BT3_ISO_REFERENCIA habilita a referência LE preparada no PC só na x86. */
#define _GNU_SOURCE
#include <stdarg.h>
#include <limits.h>
#include <xtl.h>
#include "../src/iso360.c"

long long gTesteLentaIni, gTesteLentaFim;
long gTesteLentaUs;
volatile int gTesteDentro;
int gX360Log = 1;

void Diario_Escrever(const char *formato, ...) {
    va_list ap;
    va_start(ap, formato);
    vfprintf(stderr, formato, ap);
    fputc('\n', stderr);
    va_end(ap);
}
void Port_Abortar(void) { abort(); }
int Filme360_BlocoKb(void) { return 0; }
Blocos *Blocos_Abrir(BlocosLer fn, void *ctx, long tam, long bloco, int hw) {
    (void)fn; (void)ctx; (void)tam; (void)bloco; (void)hw; return NULL;
}
long Blocos_Ler(Blocos *b, long pos, void *dst, long n) {
    (void)b; (void)pos; (void)dst; (void)n; return -1;
}
void Blocos_Conta(Blocos *b, BlocosConta *c) { (void)b; memset(c, 0, sizeof(*c)); }
void Blocos_Fechar(Blocos *b) { (void)b; }
/* As provas sem janela não instalam pacote de mods (f2/mods360.c é do console): o leitor segue para a pasta, como na
   1.2.0, que mandava todo mods/ ao arquivo de verdade. */
const conv_u8 *Mods360_Achar(const char *rel) { (void)rel; return NULL; }
int Mods360_Ler(conv_u64 pos, void *b, unsigned n) { (void)pos; (void)b; (void)n; return 0; }
int Mods360_Conferir(const conv_u8 *e) { (void)e; return 0; }
#ifndef PORT_BIG_ENDIAN
/* A referência LE não liga os conversores do jogo. O leitor nunca os
   chama nas entradas B14. Os arquivos soltos continuam na libc. */
const char *Conv_FormatoDe(const char *rel) { (void)rel; return NULL; }
int Conv_Arquivo(const char *rel, conv_u8 *buf, conv_ofs n, conv_u8 *feito, char *msg, int cap) {
    (void)rel; (void)buf; (void)n; (void)feito; (void)msg; (void)cap;
    return -1;
}
#include "../conv/iso_sha.c"
#endif

#include "iso_referencia.h"

/* Os arquivos da imagem abertos pelo fopen embrulhado. O 360 lê pelo shim (posix360.c): fread, fseek e ftell vão
   direto ao Iso_Ler, ao Iso_Posicionar e ao Iso_Posicao, com o pedido inteiro. O FILE do fopencookie passa as leituras
   pelo _IO_default_xsgetn da glibc, que chama o leitor em pedaços (o buffer, ou um byte por vez sem buffer); o Iso_Ler
   recusa carga parcial de arquivo da imagem híbrida, e a Latino pelo .idx parava no 00004 ("carga parcial fora do
   piloto"), o que o 360 não faz. Por isso fread, fseek, ftell e fclose são embrulhados (headless.py, --wrap) e, nos
   FILE desta tabela, fazem o que o shim do 360 faz; nos outros, a glibc. */
#define ISO_FILES 64
static struct { FILE *f; void *v; } sIsoFiles[ISO_FILES];
static void *iso_de(FILE *f) {
    unsigned i;
    for (i = 0; i < ISO_FILES; i++) {
        if (f != NULL && sIsoFiles[i].f == f) return sIsoFiles[i].v;
    }
    return NULL;
}
size_t __real_fread(void *buf, size_t tam, size_t n, FILE *f);
size_t __wrap_fread(void *buf, size_t tam, size_t n, FILE *f) {
    void *v = iso_de(f);
    return v != NULL ? Iso_Ler(buf, tam, n, v) : __real_fread(buf, tam, n, f);
}
int __real_fseek(FILE *f, long desl, int origem);
int __wrap_fseek(FILE *f, long desl, int origem) {
    void *v = iso_de(f);
    return v != NULL ? Iso_Posicionar(v, desl, origem) : __real_fseek(f, desl, origem);
}
long __real_ftell(FILE *f);
long __wrap_ftell(FILE *f) {
    void *v = iso_de(f);
    return v != NULL ? Iso_Posicao(v) : __real_ftell(f);
}
int __real_fclose(FILE *f);
int __wrap_fclose(FILE *f) {
    unsigned i;
    for (i = 0; i < ISO_FILES; i++) {
        if (f != NULL && sIsoFiles[i].f == f) sIsoFiles[i].f = NULL;
    }
    return __real_fclose(f); /* o close do cookie fecha o IsoArq */
}

static ssize_t iso_cookie_ler(void *ctx, char *buf, size_t n) {
    return (ssize_t)Iso_Ler(buf, 1, n, ctx);
}
static int iso_cookie_seek(void *ctx, off64_t *pos, int origem) {
    off64_t base = origem == SEEK_SET ? 0 : origem == SEEK_CUR ? Iso_Posicao(ctx) : ((IsoArq *)ctx)->tam;
    if (*pos < -base || *pos > LONG_MAX - base) return -1;
    if (Iso_Posicionar(ctx, (long)(base + *pos), SEEK_SET)) return -1;
    *pos = Iso_Posicao(ctx);
    return 0;
}
static int iso_cookie_fechar(void *ctx) { return Iso_Fechar(ctx); }

FILE *__real_fopen(const char *caminho, const char *modo);
FILE *__wrap_fopen(const char *caminho, const char *modo) {
    const char *imagem = getenv("BT3_ISO"), *raiz = getenv("BT3_DATA"), *busca = getenv("BT3_ISO_BUSCA");
    size_t n;
    void *v;
    FILE *f;
    cookie_io_functions_t funcoes;
    if (raiz == NULL) raiz = "gamedata";
    n = strlen(raiz);
    if (((imagem == NULL || !*imagem) && !(busca != NULL && busca[0] == '1')) || n == 0 || strncmp(caminho, raiz, n) || caminho[n] != '/' ||
        modo[0] != 'r' || strchr(modo, '+') != NULL) return __real_fopen(caminho, modo);
    Iso_Iniciar();
    if (Iso_Recusada()) {
        fprintf(stderr, "imagem: recusada (%d), %s\n", Iso_Recusada(), Iso_Pedida());
        exit(2);
    }
    v = Iso_Abrir(caminho + n + 1);
    if (v == (void *)-1) return __real_fopen(caminho, modo);
    if (v == NULL) return NULL;
    iso_referencia(v, caminho + n + 1);
    memset(&funcoes, 0, sizeof(funcoes));
    funcoes.read = iso_cookie_ler;
    funcoes.seek = iso_cookie_seek;
    funcoes.close = iso_cookie_fechar;
    f = fopencookie(v, "rb", funcoes);
    if (f == NULL) {
        Iso_Fechar(v);
        return NULL;
    }
    /* fread, fseek e ftell destes FILE vão direto ao leitor, como no shim do 360 (a tabela acima); sem buffer, o
       que ainda passar pela glibc (fgetc, fgets) não guarda bytes fora da posição do IsoArq */
    setvbuf(f, NULL, _IONBF, 0);
    {
        unsigned i;
        for (i = 0; i < ISO_FILES && sIsoFiles[i].f != NULL; i++) {}
        if (i == ISO_FILES) {
            fprintf(stderr, "iso_stdio: mais de %d arquivos da imagem abertos\n", ISO_FILES);
            exit(2);
        }
        sIsoFiles[i].f = f;
        sIsoFiles[i].v = v;
    }
    return f;
}

/* _FILE_OFFSET_BITS=64 redireciona fopen para este símbolo na glibc. */
FILE *__wrap_fopen64(const char *caminho, const char *modo) {
    return __wrap_fopen(caminho, modo);
}
