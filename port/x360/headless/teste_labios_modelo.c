/* Sonda dos leitores reais dos lábios, sem criar uma luta ou relocar modelos. */
#include "battle/bobj_b.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <sys/mman.h>
#include <unistd.h>

/* A queda diz onde foi, relativa ao começo do arquivo: a x86 nos dados crus e a PPC na conversão tolerante
   (teste_hibrido_tolerante.py) têm de cair no mesmo endereço. As linhas anteriores saem antes (fflush por lábio). */
static unsigned char *sOrigem;
/* BObjFile_GetEntry consulta o jogo desde a junção do BT4: a sonda é do BT3 */
int PortGame_IsBT4(void) { return 0; }
static void falha(int sinal, siginfo_t *info, void *contexto) {
    char msg[] = "falha relativo 00000000\n";
    const char digitos[] = "0123456789abcdef";
    unsigned long endereco = (unsigned long)info->si_addr - (unsigned long)sOrigem;
    int i;
    (void)sinal; (void)contexto;
    for (i = 0; i < 8; i++)
        msg[sizeof("falha relativo ") - 1 + i] = digitos[(endereco >> (28 - i * 4)) & 15];
    write(1, msg, sizeof(msg) - 1);
    _exit(139);
}

/* As tabelas de conversa não são alcançadas: só iniciamos o lábio e,
   quando count é zero, avançamos até o repouso. O modelo não tem mandíbula. */
unsigned char D_002C6C20[256], D_002C6C40[256];
unsigned char D_002C6C58[256], D_002C6C98[256], D_002C6CD8[256], D_002C6D18[256];
unsigned char D_002C6D58[256], D_002C6D98[256], D_002C6DD8[256], D_002C6E18[256];
void Vec4_Set(Vec4 *v, f32 x, f32 y, f32 z, f32 w) {
    /* Único auxiliar vetorial do reset da face; sem VU0 ou desenho. */
    v->x = x; v->y = y; v->z = z; v->w = w;
}

int main(int argc, char **argv) {
    FILE *f;
    long tamanho;
    unsigned char *b, *p;
    unsigned int i, j;
    BObjFile file;
    BObjModel model;
    BObjFace face;
    BObj *obj;
    BObjLipData *lip;
    unsigned char *area = NULL;
    struct sigaction acao;
    long pagina = sysconf(_SC_PAGESIZE), reserva = 0, arredondado, cauda = 0;
    int guarda = argc == 3 && !strcmp(argv[2], "--guarda");
    if ((argc != 2 && !guarda) || !(f = fopen(argv[1], "rb"))) return 2;
    if (fseek(f, 0, SEEK_END) || (tamanho = ftell(f)) < 1024 || fseek(f, 0, SEEK_SET)) return 2;
    if (guarda) {
        /* A base fica alinhada; no máximo três bytes não pertencentes ao
           arquivo ficam legíveis antes da guarda, com veneno. A última
           chave pode saltar 65535 registros de quatro bytes: uma única
           página deixaria essa leitura alcançar outro mapeamento. */
        arredondado = (tamanho + 3) / 4 * 4;
        reserva = (arredondado + pagina - 1) / pagina * pagina;
        cauda = (65536 * 4 + pagina - 1) / pagina * pagina;
        area = mmap(NULL, reserva + cauda, PROT_READ | PROT_WRITE,
                    MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (area == MAP_FAILED || mprotect(area + reserva, cauda, PROT_NONE)) return 2;
        b = area + reserva - arredondado;
        memset(b, 0xA5, arredondado);
    } else {
        b = malloc(tamanho);
    }
    obj = calloc(1, sizeof(*obj));
    if (!b || !obj || fread(b, 1, tamanho, f) != (size_t)tamanho || fclose(f)) return 2;
    memset(&file, 0, sizeof(file));
    memset(&model, 0, sizeof(model));
    sOrigem = b;
    memset(&acao, 0, sizeof(acao));
    acao.sa_sigaction = falha; acao.sa_flags = SA_SIGINFO;
    if (sigemptyset(&acao.sa_mask) || sigaction(SIGSEGV, &acao, NULL)) return 2;
    file.buf = (u32 *)b;
    obj->mdl.model = &model;
    obj->face = &face;
    for (i = 53; i <= 252; i++) {
        p = BObjFile_GetEntry(&file, i);
        if (!p) { printf("%u nula\n", i); fflush(stdout); continue; }
        if (!guarda && (p < b + 1024 || p > b + tamanho - 16)) return 3;
        lip = (BObjLipData *)p;
        if (!guarda && lip->count > (b + tamanho - p - 16) / 4) return 3;
        memset(&face, 0, sizeof(face));
        face.flags = BOBJ_FACE_MOUTH;
        obj->mdl.lip[0] = lip;
        BtlObj_SetSubState(obj, BOBJ_MOUTH_LIP, 0);
        if (face.lip != lip->keys || face.lipCount != lip->count) return 4;
        printf("%u %lu %u %.0f %d", i, (unsigned long)(p - b), face.lipCount, face.lipEnd, face.mode);
        for (j = 0; j < face.lipCount; j++) printf(" %u:%u", face.lip[j].frame, face.lip[j].code);
        if (!face.lipCount) {
            BObjFace_StepLipData(obj, &face);
            if (face.mode != BOBJ_MOUTH_REST || face.lip != NULL) return 5;
            printf(" repouso");
        }
        printf("\n");
        fflush(stdout);
    }
    free(obj);
    if (guarda) {
        if (munmap(area, reserva + cauda)) return 2;
    } else {
        free(b);
    }
    return 0;
}
