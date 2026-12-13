/* savegame.c - stub until step 4 (single-slot Spark saves). */
#include "savegame.h"

uint8_t savegame_load(void)
{
    return SG_NONE; /* TODO(step 4): spark/save.h single payload */
}

void savegame_write(bool between)
{
    (void)between;
}

void savegame_reset(void)
{
}

void options_load(void)
{
}

void options_save(void)
{
}
