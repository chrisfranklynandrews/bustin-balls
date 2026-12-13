/* sound.c - stub player (step 5 replaces this with spark/music.h). */
#include "sound.h"

bool sound_enabled = true;
uint8_t sound_volume = SOUND_HIGH;

void sound_play(uint8_t sfx)
{
    (void)sfx; /* TODO(step 5): spark/music.h effect streams */
}

void sound_set_volume(uint8_t level)
{
    sound_volume = level;
}
