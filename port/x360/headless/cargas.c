/* Pesquisa 05: contadores da x86 --cargas. Só testes, fora do produto.
   Arquivos/BPE contam volume; fila/bloqueante medem regiões, sem somá-las
   aos tempos internos, que podem estar contidos nelas. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

extern unsigned gPortVBlanks;
static FILE *sLog;
static int sIniciou;

static uint64_t agora(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000ull + t.tv_nsec;
}

static void anota(const char *tipo, const char *nome, long ofs, size_t n, uint64_t dt) {
    if (!sIniciou) {
        const char *p = getenv("BT3_CARGAS");
        sIniciou = 1;
        if (p != NULL) {
            sLog = fopen(p, "w");
            if (sLog == NULL) { perror(p); exit(1); }
            setvbuf(sLog, NULL, _IOLBF, 0);
        }
    }
    if (sLog != NULL)
        fprintf(sLog, "%s\t%u\t%s\t%ld\t%lu\t%llu\n", tipo, gPortVBlanks,
                nome, ofs, (unsigned long)n, (unsigned long long)dt);
}

extern size_t __real_Port_FileReadAt(const char *, long, void *, size_t);
size_t __wrap_Port_FileReadAt(const char *rel, long ofs, void *buf, size_t n) {
    uint64_t t = agora();
    size_t got = __real_Port_FileReadAt(rel, ofs, buf, n);
    anota("arquivo", rel, ofs, got, agora() - t);
    return got;
}

extern void *__real_Bpe_Decode(void *, void *, int32_t *);
void *__wrap_Bpe_Decode(void *src, void *dst, int32_t *n) {
    int32_t tam;
    void *out;
    uint64_t t = agora();
    if (n == NULL) n = &tam;
    out = __real_Bpe_Decode(src, dst, n);
    anota("bpe", "-", 0, out != NULL && *n > 0 ? (size_t)*n : 0, agora() - t);
    return out;
}

extern void __real_Load_RunBlocking(void);
void __wrap_Load_RunBlocking(void) {
    uint64_t t = agora();
    unsigned inicio = gPortVBlanks;
    __real_Load_RunBlocking();
    anota("bloqueante", "-", (long)inicio, 0, agora() - t);
}

extern void __real_Load_RunFileQueue(void);
void __wrap_Load_RunFileQueue(void) {
    uint64_t t = agora();
    unsigned inicio = gPortVBlanks;
    __real_Load_RunFileQueue();
    anota("fila", "-", (long)inicio, 0, agora() - t);
}
