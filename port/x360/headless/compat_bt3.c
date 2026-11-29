/* Referência x86 das correções BE, conservando os objetos do jogo originais.
   O ligador desvia estas chamadas apenas nas builds de teste. */
#include "sys/pad.h"
#include "battle/eft_z.h"
#include "battle/tag_team.h"

#undef gPad
extern Pad gPad[2];
extern void __real_Pad_Update(void);
#ifndef PORT_BIG_ENDIAN
extern void EftGndDustMgr_Init(EftZTask *task);
extern void *__real_BtlTask_CreateChildList(EftZTask *task, s32 count, s32 workSize);
#endif

void __wrap_Pad_Update(void) {
    s32 i;
    __real_Pad_Update();
    /* A x86 original ainda lê este campo na carga. A PPC espelha também o
       símbolo obsoleto para comparar a memória dos ensaios no mesmo estado. */
    for (i = 0; i < 2; i++) {
        gPad[i].gamePressed = gNativePad[i].gamePressed;
    }
}

#ifndef PORT_BIG_ENDIAN
void *__wrap_BtlTask_CreateChildList(EftZTask *task, s32 count, s32 workSize) {
    /* A classe, e não o tamanho, identifica a lista de poeira dos pés. */
    if (task != 0 && task->cls != 0 && task->cls[1] == (void *)EftGndDustMgr_Init &&
        !TagTeam_Active() && !PortGame_IsBT4()) {
        count = 16;
    }
    return __real_BtlTask_CreateChildList(task, count, workSize);
}
#endif
