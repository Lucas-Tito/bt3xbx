/* Executa o reparo nativo real em uma cópia, sem iniciar o jogo.
   A implementação vem do stage_scale.cpp preparado para C++03. */
#include <stdio.h>
#include <stdlib.h>
extern int Port_TagStageRepair(void *file, int capacity);
int main(int argc, char **argv) {
    FILE *f;
    unsigned char *dados;
    long n;
    int r, ok;
    if (argc != 3) return 2;
    f = fopen(argv[1], "rb");
    if (f == NULL || fseek(f, 0, SEEK_END)) return 2;
    n = ftell(f);
    if (n < 128 || n > 128L * 1024 * 1024 || fseek(f, 0, SEEK_SET)) return 2;
    dados = (unsigned char *)malloc((size_t)n);
    if (dados == NULL) return 2;
    ok = fread(dados, 1, (size_t)n, f) == (size_t)n;
    if (fclose(f) || !ok) return 2;
    r = Port_TagStageRepair(dados, (int)n);
    if (r != 1) { free(dados); return 1; }
    f = fopen(argv[2], "wb");
    if (f == NULL) return 2;
    ok = fwrite(dados, 1, (size_t)n, f) == (size_t)n;
    if (fclose(f)) ok = 0;
    free(dados);
    return ok ? 0 : 2;
}
