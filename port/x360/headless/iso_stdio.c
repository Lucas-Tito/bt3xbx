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
    /* Sem o buffer da glibc: no 360, o fread do shim (posix360.c, Port_X360Fread) chega ao Iso_Ler com o pedido
       inteiro do Port_FileReadAt (o arquivo tipado sai numa leitura só, do começo). Com o buffer de 4096, a glibc
       partia o pedido em blocos, e o Iso_Ler recusava a carga parcial de um arquivo da imagem híbrida ("carga
       parcial fora do piloto"), o que no 360 não acontece. */
    setvbuf(f, NULL, _IONBF, 0);
    return f;
}

/* _FILE_OFFSET_BITS=64 redireciona fopen para este símbolo na glibc. */
FILE *__wrap_fopen64(const char *caminho, const char *modo) {
    return __wrap_fopen(caminho, modo);
}
