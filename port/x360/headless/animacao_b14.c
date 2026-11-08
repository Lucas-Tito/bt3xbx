/* Prova isolada da ponte real Port_ConvertAnim, sem iniciar o jogo.
   O perfil e a saída fatal são os únicos substitutos do ambiente. */
#include <stdio.h>
#include <stdlib.h>

static int sBT4;

int PortGame_IsBT4(void) {
    return sBT4;
}

void __wrap_abort(void) {
    exit(37);
}

extern void Port_ConvertAnim(void *buf, int size);

int main(int argc, char **argv) {
    FILE *f;
    unsigned char *dados;
    long n;
    int ok;
    if (argc != 4) return 2;
    sBT4 = atoi(argv[1]);
    f = fopen(argv[2], "rb");
    if (f == NULL) return 2;
    if (fseek(f, 0, SEEK_END) != 0) return 2;
    n = ftell(f);
    if (n <= 0 || n > 0x400000 || fseek(f, 0, SEEK_SET) != 0) return 2;
    dados = (unsigned char *)malloc((size_t)n);
    if (dados == NULL) return 2;
    ok = fread(dados, 1, (size_t)n, f) == (size_t)n;
    if (fclose(f) != 0 || !ok) return 2;
    Port_ConvertAnim(dados, (int)n);
    f = fopen(argv[3], "wb");
    if (f == NULL) return 2;
    ok = fwrite(dados, 1, (size_t)n, f) == (size_t)n;
    if (fclose(f) != 0) ok = 0;
    free(dados);
    return ok ? 0 : 2;
}
