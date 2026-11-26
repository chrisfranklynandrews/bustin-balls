/* Struct offsets for tools/mesen/frame_timing.lua, as SDCC lays them out
   (timing.sh compiles this with sdcc -S and reads the .dw values). */
#include <stddef.h>
#include "world.h"
#include "economy.h"

const unsigned int off_stage  = offsetof(Run, stage);
const unsigned int off_owned  = offsetof(World, owned);
const unsigned int off_nballs = offsetof(World, nballs);
