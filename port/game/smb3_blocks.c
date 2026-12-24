/* Super Mario Bros. 3: looking up the blocks of the level. */
#include "smb3.h"

/* The block at the place in $0C-$0F: Y (high, low), X (high, low).  In tile sets with slopes $B4 gets
 * the number of its shape. */
u32 level_block(void)
{
    u32 screen = (scratch(0x0E) & 15) * 2, at, block;

    V(0xB4) = V(0xB5) = V(0xB6) = 0;
    V(0xB2) = scratch(0x0F) >> 4;
    V(0x2E) = ROM(BuildScrollColumn_Temp0DTable)[screen];
    V(0x2F) = (u8)(ROM(GetTileAtObjOffset_Temp01Table)[screen] + (scratch(0x0C) != 0));
    V(0xD8) = ROM(GetLevelTileAt_D8Table)[screen];
    V(0xD9) = (u8)(ROM(GetLevelTileAt_D9Table)[screen] + (scratch(0x0C) != 0));
    V(0xDA) = 0x7E;
    at = scratch(0x0B) = (scratch(0x0D) & 0xF0) | V(0xB2);
    block = V(word(0x2E) + at);
    if (V(word(0xD8) + at)) {                   /* one of the second 256: what counts is a block of the first */
        V(0xDB) = ROM(GetLevelTileAt_DBTable)[(u8)(2 * tileset)];
        V(0xDC) = ROM(GetLevelTileVertical_DCTable)[(u8)(2 * tileset)];
        block = in_rom(0x210000 | word(0xDB))[block];
    }
    V(0xB3) = (u8)block;
    if (tileset == 3 || tileset == 14) {        /* with slopes */
        u32 quarter = block >> 6;
        scratch(0) = 0;
        scratch(1) = (u8)block;
        if (block >= first_floor(quarter)) {
            scratch(2) = ROM(GetLevelTileAt_Temp02Table)[2 * quarter];
            scratch(3) = ROM(GetLevelTileAt_Temp03Table)[2 * quarter];
            V(0xB4) = in_rom(0x210000 | word(0x02))[block - first_floor(quarter)];
        }
    }
    return block;
}

/* The same in a level that goes up: its screens are above each other. */
static u32 level_block_vertical(void)
{
    u32 page = scratch(0x0C), y = scratch(0x0D), at, block;
    if (page < 0x80) {                          /* a screen has only 15 rows */
        y += ROM(SubRowWrap_Table)[page];
        if (y >= 0xF0) { y += 16; page++; }
    }
    V(0x2E) = V(0xD8) = ROM(SetTilePtrFromColumn_2ETable)[page];
    V(0x2F) = ROM(SetTilePtrFromColumn_2FTable)[page];
    V(0xD9) = (u8)(V(0x2F) + 0x20);
    V(0xDA) = 0x7E;
    scratch(0x0E) = y & 0xF0;
    at = (y & 0xF0) | scratch(0x0F) >> 4;
    block = V(word(0x2E) + at);
    if (V(word(0xD8) + at)) {
        V(0xDB) = ROM(GetLevelTileAt_DBTable)[(u8)(2 * tileset)];
        V(0xDC) = ROM(GetLevelTileVertical_DCTable)[(u8)(2 * tileset)];
        block = in_rom(0x210000 | word(0xDB))[block];
    }
    V(0xB3) = (u8)block;
    return block;
}

/* What the blue switch makes of a block. */
u32 swap_coins_and_blocks(u32 block)
{
    if (switch_time)
        for (int n = 3; n >= 0; n--)
            if (block == ROM(ApplyPSwitchTileSwap_Limit)[n]) {
                V(0xB4) = ROM(ApplyPSwitchTileSwap_B4Table)[n];
                return ROM(ApplyPSwitchTileSwap_Table)[n];
            }
    return block;
}

/* The block `down` and `right` of the player's upper left corner.  In between, the original keeps
 * its X and Y registers in $09 and $0A. */
u32 block_at_player(Cpu *c, u32 down, u32 right)
{
    u32 block, y;
    scratch(0x09) = (u8)down;
    scratch(0x0A) = (u8)right;
    V(0x1CEF) = 0;
    y = player_y + down;
    if (vertical_level) {
        scratch(0x0C) = (u8)(object_y_page(0) + (y >> 8));
        scratch(0x0D) = (u8)y;
        if (scratch(0x0C) & 0x80) return 0;
        scratch(0x0F) = (u8)(player_x + right);
        scratch(0x09) = (u8)c->Y;
        block = level_block_vertical();
        if (!pipe_travel) block = swap_coins_and_blocks(block);
        scratch(0x0E) = 0;
        return block;
    }
    if (V(0x058B) && !V(0x0544) && (u8)(y - V(0x0543)) >= 0xA0) {    /* the lower part that does not scroll */
        scratch(0x0D) = (u8)(y - V(0x0543) - 0x10) & 0xF0;
        scratch(0x0C) = V(0x1CEF) = 1;
    } else {
        scratch(0x0D) = (u8)y;
        scratch(0x0C) = (u8)(object_y_page(0) + (y >> 8));
    }
    if (scratch(0x0C) > 1 || (scratch(0x0C) == 1 && scratch(0x0D) >= 0xB0)) {     /* above or below the level */
        V(0xB4) = 0;
        return 0;
    }
    set_split_word(0x0F, 0x0E, object_x_place(0) + (u32)(s8)right);
    scratch(0x09) = (u8)c->Y;
    scratch(0x0A) = (u8)c->X;
    block = level_block();
    return pipe_travel ? block : swap_coins_and_blocks(block);
}

/* ================================================================ glue */

ROUTINE(SMB3_GetLevelTileAt, RTL, 1170) { set_a(c, level_block()); return DONE; }

ROUTINE(SMB3_GetTileAtPlayerOffset, RTL, 2206)
{
    set_a(c, block_at_player(c, scratch(0x09), scratch(0x0A)));
    return DONE;
}
