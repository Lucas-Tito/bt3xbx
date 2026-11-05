/* Relocação e avaliação reais da câmera, com página inacessível após o arquivo. */
#include "battle/btl_demo_cam.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

static DemoCam camera;
DemoCam *gDemoCam = &camera;

static void avaliar(f32 tempo) {
    DemoCamPose pose;
    unsigned int i, bits;
    DemoCam_EvalAnim(&pose, tempo);
    for (i = 0; i < 8; i++) {
        memcpy(&bits, &pose.v[i], 4);
        printf(" %08x", bits);
    }
    printf("\n");
}

int main(int argc, char **argv) {
    FILE *f;
    long tam, pagina = sysconf(_SC_PAGESIZE), reserva;
    unsigned char *area, *b;
    DemoCamAnim *anim;
    s32 i, j;
    if (argc != 2 || !(f = fopen(argv[1], "rb"))) return 2;
    if (fseek(f, 0, SEEK_END) || (tam = ftell(f)) < 0x24 || tam % 4 || fseek(f, 0, SEEK_SET)) return 2;
    reserva = (tam + pagina - 1) / pagina * pagina;
    area = mmap(NULL, reserva + pagina, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (area == MAP_FAILED || mprotect(area + reserva, pagina, PROT_NONE)) return 2;
    b = area + reserva - tam;
    if (fread(b, 1, tam, f) != (size_t)tam || fclose(f)) return 2;
    anim = (DemoCamAnim *)b;
    DemoCam_FixupAnim(anim);
    camera.anim = anim;
    printf("canais %d\n", anim->channelCount);
    avaliar(-1.0f);
    for (i = 0; i < anim->channelCount; i++) {
        DemoCamChannel *ch = &anim->channels[i];
        printf("canal %d chaves %d\n", ch->index, ch->keyCount);
        for (j = 0; j < ch->keyCount; j++) {
            avaliar(ch->keys[j].time);
            if (j) avaliar((ch->keys[j-1].time + ch->keys[j].time) * 0.5f);
        }
    }
    avaliar(anim->length + 1.0f);
    if (munmap(area, reserva + pagina)) return 2;
    return 0;
}
