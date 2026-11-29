#ifndef COMMON_H
#define COMMON_H

#include "include_asm.h"
#include "types.h"

#define NULL 0

/* Resource IDs differ between discs; never remap arbitrary file IDs globally. */
#ifdef PORT
#define DISC_RESOURCE(bt3, bt4) (PortGame_IsBT4() ? (bt4) : (bt3))
#else
#define DISC_RESOURCE(bt3, bt4) (bt3)
#endif

/* Preserve the console save layout. Larger native rosters keep extra
   equipment slots in a separate file beside that profile's memory card. */
#ifdef PORT
#include "../port/include/tag_text.h"
#ifdef PORT_BIG_ENDIAN
/* O cl precisa do tipo explícito; menus com outra visão usam a variante tipada. */
#define SAVE_CUSTOM_TYPED(tipo, save, slot) (*(tipo *)PortGame_CustomSlot((save)->custom, (slot)))
#define SAVE_CUSTOM_AT(save, slot) SAVE_CUSTOM_TYPED(SaveCustom, save, slot)
#else
#define SAVE_CUSTOM_AT(save, slot) (*(__typeof__(&(save)->custom[0]))PortGame_CustomSlot((save)->custom, (slot)))
#endif
#else
#define SAVE_CUSTOM_AT(save, slot) ((save)->custom[(slot)])
#endif

#endif
