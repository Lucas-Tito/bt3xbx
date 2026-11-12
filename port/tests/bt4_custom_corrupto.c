/* O complemento de equipamentos do BT4 (native-bt4-custom.bin) corrompido: com PORT_TEST_X360 (ou PORT_X360) a leitura
 * chama o gancho do 360 (Port_X360ComplementoBT4Corrompido, a caixa de erro do sistema e a volta ao dashboard) em vez de
 * só sair com exit(2). Aqui o gancho imprime e sai com 42, para o roteiro ver que o defeito chegou nele. Sem a macro
 * (PC, x86 e PPC sem janela) o gancho nem existe e o jogo sai com exit(2), como no upstream.
 * Rodar com BT3_DATA (native-disc.json do BT4 e pzs4us1/00003.bin) e BT3_SAVES isolados; ver
 * port/x360/tools/teste_complemento_bt4.py.
 * cc -DPORT_TEST_X360 -Iport/include port/tests/bt4_custom_corrupto.c port/src/plat_game.c -o teste */
#include "plat_game.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
const char *Port_FileRoot(void) { return getenv("BT3_DATA"); }
void *Port_LowAlloc(size_t size) { return malloc(size); }
int MenuLabels_MusicIds(const char *root,int *ids,int max) { (void)root;(void)ids;(void)max; return 0; }
#if defined(PORT_X360) || defined(PORT_TEST_X360)
void Port_X360ComplementoBT4Corrompido(void) {
    puts("GANCHO: complemento corrompido");
    fflush(stdout);
    exit(42);
}
#endif
int main(void) {
    unsigned char original[97*56+32];
    unsigned char *slot;
    memset(original,0xa5,sizeof(original));
    if(!PortGame_IsBT4()) { puts("FALHA: o perfil da pasta nao e BT4"); return 3; }
    slot=PortGame_CustomSlot(original,100);
    if(!slot) { puts("FALHA: sem espaco do complemento"); return 3; }
    /* chegou aqui: o complemento estava ausente (save novo) ou integro */
    printf("LEU: byte 0 do espaco 100 = %d\n",(int)slot[0]);
    return 0;
}
