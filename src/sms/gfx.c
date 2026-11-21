/*
 * gfx.c - per-frame tile lookups (bank 0). Tile generation is in tiles.c.
 */
#include "SMSlib.h"
#include "gfx.h"

/* Tile part for cell (cx, cy) of a brick (order in gfx.h). */
static uint8_t part_of(const Brick *b, uint8_t cx, uint8_t cy)
{
    uint8_t size = b->info & BI_SIZE_MASK;

    if (size == BRICK_LARGE) return (uint8_t)(cy * 2u + cx);
    if (size == BRICK_RECT) return (uint8_t)(4u + cx);
    return 6u;
}

uint16_t gfx_brick_tile(const Brick *b, uint8_t cx, uint8_t cy)
{
    uint8_t outline = (uint8_t)(((b->info & BI_POISONED) ? 1u : 0u) | ((b->info & BI_CASH) ? 2u : 0u));
    uint8_t state = BRICK_DAMAGE_STATE(b->hp);

    if (b->info & BI_DIAMOND)
        return (uint16_t)(TILE_DIAMOND_BASE + outline * GFX_STATES + state);
    return gfx_brick_index(part_of(b, cx, cy), state, outline);
}

uint16_t gfx_flash_tile(const Brick *b, uint8_t cx, uint8_t cy)
{
    return (uint16_t)(TILE_FLASH_BASE + part_of(b, cx, cy));
}

uint16_t gfx_debris_tile(const Brick *b, uint8_t cx, uint8_t cy, uint8_t frame)
{
    return (uint16_t)(TILE_DEBRIS_BASE + frame * GFX_PARTS + part_of(b, cx, cy));
}

uint16_t gfx_icon_tile(uint8_t type, bool selected)
{
    return (uint16_t)((TILE_ICON_BASE + type * 2u + (selected ? 1u : 0u)) | TILE_USE_SPRITE_PALETTE);
}

uint8_t gfx_ball_sprite(uint8_t type)
{
    return type;
}

void gfx_profile_colour(uint8_t sms_colour)
{
    SMS_setBGPaletteColor(0, sms_colour);
}
