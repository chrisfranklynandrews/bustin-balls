/*
 * gfx_tiles.h - pure brick-tile lookups for the Spark front-end.
 *
 * The tile indices, parts, states and outlines are the SMS ones
 * (src/sms/gfx.h, src/sms/gfx.c): the packed tile data uses SMS's order
 * and palette indices, so these pure functions port across. They live in
 * a header with no Spark includes so the host test suite
 * (tests/test_sim.c, test_spark_tile_lookups) can assert Spark == SMS
 * for every size/state/outline/cell without a Spark toolchain.
 */
#ifndef BB_SPARK_GFX_TILES_H
#define BB_SPARK_GFX_TILES_H

#include <stdint.h>

#include "field.h"

#define GFX_PARTS         7u
#define GFX_STATES        4u
#define GFX_OUTLINES      4u
#define GFX_DEBRIS_FRAMES 2u

#define TILE_BRICK_BASE   96u
#define TILE_FLASH_BASE   208u
#define TILE_DEBRIS_BASE  215u
#define TILE_DIAMOND_BASE 229u
#define spark_gfx_brick_index(part, state, outline) \
    ((uint16_t)(TILE_BRICK_BASE + (uint16_t)((uint16_t)(outline) * GFX_STATES + (uint16_t)(state)) * GFX_PARTS + (uint16_t)(part)))

/* Tile part for cell (cx, cy) of a brick. Parts: large TL, TR, BL, BR;
 * rect L, R; small. */
static inline uint8_t spark_brick_part(const Brick *b, uint8_t cx, uint8_t cy)
{
    uint8_t size = (uint8_t)(b->info & BI_SIZE_MASK);

    if (size == BRICK_LARGE) return (uint8_t)(cy * 2u + cx);
    if (size == BRICK_RECT) return (uint8_t)(4u + cx);
    return 6u;
}

/* Background tile for cell (cx, cy) of a live brick.
 * States: 3 fresh ... 0 nearly destroyed. Outlines: 0 plain, 1 poisoned,
 * 2 cash, 3 both. */
static inline uint16_t spark_gfx_brick_tile(const Brick *b, uint8_t cx, uint8_t cy)
{
    uint8_t outline = (uint8_t)(((b->info & BI_POISONED) ? 1u : 0u) | ((b->info & BI_CASH) ? 2u : 0u));
    uint8_t state = BRICK_DAMAGE_STATE(b->hp);

    if (b->info & BI_DIAMOND)
        return (uint16_t)(TILE_DIAMOND_BASE + (uint16_t)outline * GFX_STATES + state);
    return spark_gfx_brick_index(spark_brick_part(b, cx, cy), state, outline);
}

/* Hit-flash tile for cell (cx, cy) of a brick. */
static inline uint16_t spark_gfx_flash_tile(const Brick *b, uint8_t cx, uint8_t cy)
{
    return (uint16_t)(TILE_FLASH_BASE + spark_brick_part(b, cx, cy));
}

/* Debris tile (frame 0 or 1) for cell (cx, cy) of a destroyed brick. */
static inline uint16_t spark_gfx_debris_tile(const Brick *b, uint8_t cx, uint8_t cy, uint8_t frame)
{
    return (uint16_t)(TILE_DEBRIS_BASE + (uint16_t)frame * GFX_PARTS + spark_brick_part(b, cx, cy));
}

#endif
