/* Super Mario World: the player's picture. */
#include "smw.h"

#define pose                 V(0x13E0)
#define hidden_tiles         V(0x78)            /* bits: tiles not shown, one after the other */
#define screen_x             word(0x7E)
#define screen_y             word(0x80)
enum { CAPE = 2 };                              /* power_up */

#if EUROPE
#define PALETTES             TABLE(DrawPlayer_0D82Table)
enum { STAR_ENDS = 0x18 };
#else
#define PALETTES             TABLE(UploadPlayerGfx_Ptrs)
enum { STAR_ENDS = 0x1E };
#endif

/* The next tile of him, at number k * 4 in the sprite list.  Scratch: $04 sizes, $05 where its position is in
 * the tables, $06 its number.  Adds the time that it takes. */
static u32 draw_tile(u32 k, u32 *time)
{
    u32 tile = TABLE(DrawPlayerTile_Table_3)[scratch(6)], x, y, off = hidden_tiles & 1;
    hidden_tiles >>= 1;
    *time += off ? 544 : 616;
    if (!off && !(tile & 0x80)) {
        off = 1;
        *time += 952 - 616;
        oam_tile(k) = (u8)tile;
        y = screen_y + rom_word(TABLE(DrawPlayerTile_Table_2), scratch(5));
        if (((y + 0x10) & 0xffff) < 0x100) {
            oam_y(k) = (u8)y;
            *time += 1264 - 952;
            x = screen_x + rom_word(TABLE(DrawPlayerTile_Table), scratch(5));
            if (((x + 0x80) & 0xffff) < 0x200) {
                oam_x(k) = (u8)x;
                off = x >> 8 & 1;
                *time += 1330 - 1264;
            }
        }
    }
    oam_size(k >> 2) = (u8)((scratch(4) >> 7 << 1 | off) & 3);
    scratch(4) = (u8)(scratch(4) << 1);
    scratch(5) = (u8)(scratch(5) + 2);
    scratch(6)++;
    return (k + 4) & 0xff;
}

/* Where the parts of his picture are for SMW_UploadPlayerGfx, from $7E2000 on: number in rows of 8 tiles
 * of 16 x 16, and bit 3 for the second half. */
static void find_picture(void)
{
    static const u16 upper[] = {0x0D85, 0x0D87, 0x0D89}, lower[] = {0x0D8F, 0x0D91, 0x0D93};
    for (u32 k = 0; k < 3; k++) {
        u32 number = scratch(0x0A + k), at = 0x2000;
        at += k < 2 ? (number & 0xF7) << 6 | (number & 8) << 11 : number << 5;
        set_word(upper[k], at);
        set_word(lower[k], at + 0x200);
    }
    set_word(0x0D99, 0x2000 + (scratch(0x0D) << 5));
    V(0x0D84) = 10;
}

/* Flashes with a star or a flower. */
static u32 choose_palette(void)
{
    u32 star = star_time, colour = frame >> 2;
    if (!V(0x149B)) {
        if (!star) return (power_up * 2 & 0xff) | V(0x0DB3);
        if (hidden_tiles != 0xFF && !(V(0x14) & 3)) star_time--;
        if (star > STAR_ENDS) colour = frame;
        if (star == STAR_ENDS && V(0x0DDA) != 0xFF) {           /* back to the level's music */
            V(0x0DDA) &= 0x7F;
            V(0x1DFB) = coin_switch_time | silver_switch_time | V(0x190C) ? 0x0E : V(0x0DDA);
        }
    }
    return 4 + (colour & 3);
}

/* The cape's tiles and one that depends on it. */
static void draw_cape(u32 k, u32 *time)
{
    u32 cape, at;
    scratch(6) = 0x2C;
    cape = TABLE(DrawPlayer_Index_3)[pose];
    scratch(0x0D) = TABLE(DrawPlayer_Temp0DTable)[cape];
    scratch(0x0E) = TABLE(DrawPlayer_Temp0ETable)[cape];
    at = scratch(0x0C) = TABLE(DrawPlayer_Temp0CTable)[cape];
    if (at < 4) {
        at |= V(0x13DF) * 4 & 0xff;
        scratch(0x0C) = TABLE(DrawPlayer_Temp0CTable_2)[at];
        at = TABLE(DrawPlayer_Table_2)[at];
    } else
        at = TABLE(DrawPlayer_Index_4)[cape];
    scratch(5) = TABLE(DrawPlayer_Temp05Table_2)[at | player_direction];
    hidden_tiles |= TABLE(DrawPlayer_Table)[cape];
    if (!(TABLE(DrawPlayer_Table)[cape] & 0x80)) k = draw_tile(k, time);
    k = draw_tile(TABLE(DrawPlayer_Index_6)[V(0x13F9)], time);
    scratch(6) = scratch(0x0E);
    last_y = draw_tile(k, time);
}

/* Returns the time. */
u32 smw_draw_player(void)
{
    u32 time = 3500;
    u32 shown = pose, x, y, borrow = 0, number, look, k, kind = power_up;

    if (hidden_tiles != 0xFF) call_far(&cpu, AT_SMW_RunRiddenYoshi);
    set_word(0x0D82, rom_word(PALETTES, choose_palette() * 2));

    /* Pixels up or down with his steps. */
    if (V(0x13E3) >= 6) borrow = V(0x13E3) & 1 ? (!kind || shown == 0x13) : !(!kind || shown == 0x13);
    x = player_x - camera_x - borrow;
    y = player_y + V(0x188B) - camera_y;
    if (!kind) y--;
    if (shown < 10 && (kind ? 1u : 0u) < V(0x13DB)) y--;
    if (shown == 0x1C) y += 2;
    set_word(0x7E, x);
    set_word(0x80, y);

    if (protected_time) {                                       /* blinks */
        u32 on = TABLE(DrawPlayer_Table_3)[protected_time >> 3] & protected_time;
        last_y = protected_time >> 3;
        if (!(on | frozen | V(0x13FB))) return 1400;
    }

    scratch(4) = shown == 0x43 ? 0xE8 : 0xC8;                   /* sizes, one bit for each tile */
    if (shown == 0x29 && !kind) shown = 0x20;
    scratch(5) = TABLE(DrawPlayer_Temp05Table)[TABLE(DrawPlayer_Index)[shown] | player_direction];
    number = pose;
    if (number < 0x3D) number += TABLE(DrawPlayer_Index_2)[kind];
    number &= 0xff;
    scratch(6) = TABLE(DrawPlayer_Temp06Table)[number];
    scratch(0x0A) = TABLE(DrawPlayer_Temp0ATable)[number];
    scratch(0x0B) = TABLE(DrawPlayer_Temp0BTable)[number];

    look = V(0x13F9) ? TABLE(DrawPlayer_Table_4)[V(0x13F9)] : sprite_priority;
    k = TABLE(DrawPlayer_Index_5)[V(0x13F9)];
    look |= TABLE(DrawPlayer_OAMTable)[player_direction];
    oam_look(k) = oam_look(k + 4) = oam_look(k + 0x0C) = oam_look(k + 0x10) = (u8)look;
    oam_look(k - 8) = oam_look(k - 4) = (u8)look;
    oam_look(k + 8) = (u8)(scratch(4) == 0xE8 ? look ^ 0x40 : look);
    for (u32 n = 0; n < 4; n++) k = draw_tile(k, &time);
    last_y = k;
    if (kind == CAPE) draw_cape(k, &time);
    find_picture();
    return time + (kind == CAPE ? 950 : 0);
}

/* ================================================================ glue */
ROUTINE(SMW_DrawPlayer, RTL, 0) { spend_time(c, smw_draw_player()); return DONE; }
