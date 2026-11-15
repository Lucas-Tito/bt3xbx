/*
 * (BT3_SOMA_PEDE) O benchmark no host da distância do pedido adiante do eo_soma (port/x360/include/envio_origem.h, incluído
 * pelo gs_core.c como está): a soma de pedaços de memória fria (um anel de 256 MB, cada pedaço lido uma vez por volta), por
 * tamanho de pedaço e por distância, em ns por KB. Indicativo, não medida do console: o x86 tem linhas de 64 bytes (o 360,
 * 128: o pedido vai para as duas metades) e o prefetcher de hardware dele corre atrás de leitura sequencial; o que o host
 * mostra é a forma da curva (pouco pedido: a latência aparece; muito: nada a mais), e a distância final se escolhe no
 * console (BT3_SOMA_PEDE=N). Também confere que a soma é a mesma em todas as distâncias.
 *
 *   bench_soma_pede
 */
#define EO_PEDE(o, b) (__builtin_prefetch((const char *)(b) + (o)), __builtin_prefetch((const char *)(b) + (o) + 64))
#include "gs_core.c"
#include <time.h>

void GsVu1_StateKeep(int restore) { (void)restore; }
void GsGpu_PagesMoved(uint32_t delta) { (void)delta; }
int GsDraw_AlvoNasPaginas(uint32_t first, uint32_t last) { (void)first; (void)last; return 0; }

#define ANEL (256u << 20)

static double agora(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e9 + t.tv_nsec;
}

int main(void) {
    static const uint32_t tam[] = {1024, 2048, 4096, 8192, 32768, 131072};
    static const uint32_t dist[] = {0, 512, 1024, 2048, 3072, 4096, 6144, 8192};
    uint8_t *m = (uint8_t *)aligned_alloc(4096, ANEL);
    uint32_t i, t, d, rep;
    uint64_t soma0 = 0, v;
    volatile uint64_t sink = 0;
    if (m == NULL) {
        return 2;
    }
    for (i = 0; i < ANEL; i += 8) {
        uint64_t x = (uint64_t)i * 0x9E3779B97F4A7C15ull;
        memcpy(m + i, &x, 8);
    }
    printf("ns por KB somado (memoria fria); colunas: distancia do pedido em bytes\n%8s", "pedaco");
    for (d = 0; d < sizeof(dist) / sizeof(dist[0]); d++) {
        printf("%8u", dist[d]);
    }
    printf("\n");
    for (t = 0; t < sizeof(tam) / sizeof(tam[0]); t++) {
        printf("%8u", tam[t]);
        for (d = 0; d < sizeof(dist) / sizeof(dist[0]); d++) {
            double melhor = 1e30;
            sEoPede = dist[d];
            for (rep = 0; rep < 5; rep++) {
                uint32_t n = ANEL / tam[t], k;
                double t0, t1;
                /* esfria: lê outra metade do anel */
                t0 = agora();
                for (k = 0; k < n / 2; k++) {
                    v = eo_soma(m + (uint64_t)((k + (rep & 1) * (n / 2)) % n) * tam[t], tam[t]);
                    sink += v;
                }
                t1 = agora();
                if ((t1 - t0) / (n / 2) / (tam[t] / 1024.0) < melhor) {
                    melhor = (t1 - t0) / (n / 2) / (tam[t] / 1024.0);
                }
            }
            printf("%8.0f", melhor);
            v = eo_soma(m + 12345 * 16, tam[t]);
            if (d == 0) {
                soma0 = v;
            } else if (v != soma0) {
                printf("\nFALHA: a soma muda com a distancia\n");
                return 1;
            }
        }
        printf("\n");
    }
    (void)sink;
    return 0;
}
