/* Super Mario Bros. 3: the sprites of the objects. */
#include "smb3_objects.h"

/* What the original hands from one drawing routine to the next. */
#define draw_y               scratch(0)
#define draw_x               scratch(1)
#define draw_facing          scratch(2)         /* mirroring and priority */
#define draw_palette         scratch(3)
#define draw_hidden_rows     scratch(4)
#define draw_tiles           scratch(5)         /* place in the list of tiles */
#define draw_hidden_columns  scratch(7)

/* The colours of something that flashes. */
static u32 flashing_palette(Cpu *c, u32 n)
{
    call_far(c, kind(n) == 0x4B || kind(n) == 0x4C ? AT_SMB3_GetCyclingPalette8 : AT_SMB3_GetCyclingPalette4);
    return reg_a(c);
}

static void prepare(Cpu *c, u32 n)
{
    u32 trembles = wake_up_time(n), left = 0, group = tile_group * 3;

    screen_y(n) = draw_y = object_y(OBJECT(n)) - V(0x0543);
    if (trembles) left = !(trembles < 0x40 ? trembles & 1 : trembles & 4);
    screen_x(n) = draw_x = (u8)(object_x(OBJECT(n)) - scroll_x_low - left);

    draw_facing = object_facing(n);
    if ((draw_facing & 0x30) != 0x10) draw_facing |= 0x20;
    draw_facing |= ROM(ObjPrepDraw_Table)[kind(n)] & 1;
    c->Y = number_in_group;
    if (flash_time(n)) {
        flash_time(n)--;
        draw_palette = (u8)((kind(n) == 0x19 ? object_palette(n) : flashing_palette(c, n)) << 1);
    } else
        draw_palette = (u8)(object_palette(n) << 1);
    if (kind(n) == 0x55) draw_palette++;
    draw_hidden_rows = hidden_rows(n);
    draw_hidden_columns = hidden_columns(n);

    V(0xD8) = ROM(ObjPrepDraw_D8Table)[group];
    V(0xD9) = ROM(ObjPrepDraw_D9Table)[group];
    V(0xDA) = ROM(ObjPrepDraw_DATable)[group];
    draw_tiles = (u8)(in_rom(word(0xD8) | (u32)V(0xDA) << 16)[number_in_group] + (picture(n) << 1));
    c->X = draw_tiles;
    c->Y = scratch(6) = V(0x00C6 + this_slot);
    set_a(c, c->Y);
}

/* The list of tiles of the group that the object is in. */
static const u8 *tile_list(void)
{
    const u8 *t = ROM(ObjPrepDraw_DATable) + 0x0D + 3 * tile_group;
    V(0xD8) = t[0];
    V(0xD9) = t[1];
    V(0xDA) = t[2];
    return in_rom(word(0xD8) | (u32)V(0xDA) << 16);
}

static void swap(u8 *a, u8 *b) { u8 t = *a; *a = *b; *b = t; }

/* An object that is `columns` sprites wide and two high. */
static void draw_columns(Cpu *c, u32 columns)
{
    u32 at = first_sprite(this_slot), look, column;
    Sprite *top = sprite_at(at), *bottom = top + columns;
    const u8 *tiles;

    c->Y = at & 0xFF;
    if (draw_hidden_rows & 1) {
        c->A = (at & 0xFF00) | draw_hidden_rows >> 1;
        return;
    }
    look = draw_facing | draw_palette;
    tiles = tile_list() + c->X;
    for (column = 0; column < columns; column++) {
        u8 *bits = &V(SPRITE_SIZES + (at >> 2) + column);
        top[column].x = bottom[column].x = (u8)(draw_x + 8 * column);
        top[column].y = draw_y;
        bottom[column].y = (u8)(draw_y + 8);
        top[column].tile = tiles[column];
        bottom[column].tile = (u8)(tiles[column] + 1);
        top[column].look = bottom[column].look = (u8)look;
        bits[0] = bits[columns] = draw_hidden_columns >> (7 - column) & 1;
    }
    if (columns == 2) set_word(0xD8, tiles[0] | (u32)tiles[1] << 8);
    else { V(0xDB) = tiles[0]; V(0xDC) = tiles[1]; V(0xDD) = tiles[2]; V(0x09) = (u8)(draw_hidden_columns << 2 | draw_hidden_columns >> 7); }
    if (draw_facing & MIRRORED) {
        swap(&top[0].tile, &top[columns - 1].tile);
        swap(&bottom[0].tile, &bottom[columns - 1].tile);
    }
    if (draw_facing & UPSIDE_DOWN)
        for (column = 0; column < columns; column++) swap(&top[column].tile, &bottom[column].tile);
    c->A = (at >> 2 & 0xFF00) | V(SPRITE_SIZES + (at >> 2) + columns - 1);
}

/* ================================================================ glue */

ROUTINE(SMB3_ObjPrepDraw, RTL, 1554) { prepare(c, c->X); return DONE; }
ROUTINE(SMB3_WriteObjSprites16x16, RTL, 2375) { draw_columns(c, 2); return DONE; }
ROUTINE(SMB3_WriteObjSprites24x16, RTL, 2927) { draw_columns(c, 3); return DONE; }
