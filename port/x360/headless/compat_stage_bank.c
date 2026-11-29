/* Referência x86 do banco válido da arena 34, sem alterar o objeto do jogo. */
#include "battle/battle_work.h"
#include "battle/battle_setup.h"
#include "sys/job.h"
#include "plat_game.h"

#ifndef PORT_BIG_ENDIAN
extern void *__real_File_Request(s32 id, void *buffer);

void *__wrap_File_Request(s32 id, void *buffer) {
    /* A cabeça da fila identifica o leitor real. Não remapear pedidos de
       outros menus, perfis ou trabalhos só por terem o mesmo número. */
    if (id == BTL_FILE_SND_STAGE && !PortGame_IsBT4() && gJobQueue != 0) {
        BtlJob *job = (BtlJob *)Queue_Peek(gJobQueue);
        s32 stage = -1;
        if (job != 0) {
            if (job->step == BtlLoad_StepInitial && job->state == 0) {
                stage = Battle_GetStartStage();
            } else if ((job->step == BtlLoad_StepStageReload && job->state == 1) ||
                       (job->step == BtlLoad_StepStageChange && job->state == 4)) {
                stage = Battle_GetStage();
            }
        }
        if (stage == 34) id += 34;
    }
    return __real_File_Request(id, buffer);
}
#endif
