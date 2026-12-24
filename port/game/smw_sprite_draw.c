/* Super Mario World, sprites: their tiles in the picture's sprite list. */
#include "smw.h"

#if EUROPE                                      /* the same tables, named after another routine */
#define TILES                TABLE(SprDrawFour8x8TilesAY_Data)
#define ROWS                 (AT_SMW_Spr2D_Draw_Data + 7)
#define WINGS                TABLE(SprDrawTallTwoTilesFlipped_Data)
#define PLATFORM_TILES       TABLE(SprDrawPlatformRow_Data)
#define SHELL_SPIN           TABLE(SprDrawSpinningShell_Data)
#else
#define TILES                TABLE(SprDrawFour8x8TilesAY_Temp02Table)
#define ROWS                 (AT_SMW_Spr2D_SwallowAnim_SprFrameTable + 7)
#define WINGS                TABLE(SprDrawWingAt02_Temp00Table)
#define PLATFORM_TILES       TABLE(SprDrawPlatformTwoRows_OAMTable)
#define SHELL_SPIN           TABLE(SprDrawSpinningShell_Table)
#endif
enum { FIRST_TILES = 0xFC };                    /* in TILES: where those of each sprite begin */

/* Screen position (scratch $00 and $01) and what of the sprite is off the screen.  Returns 0 if it is too far away to
 * draw anything. */
int smw_find_on_screen(u32 n)
{
    /* Heights of the two rows, then their bits.  When sprites turn into coins at the goal, the original comes here with
     * the wrong data bank and finds other numbers. */
    const u8 *rows = cart_table((cpu.DB & 0xff0000) | (ROWS & 0xffff));
    u32 x = sprite_x(n), y = sprite_y(n), left = camera_x, top = camera_y, off_y = 0;

    last_y = sprite_oam(n);
    scratch(0) = (u8)(x - left);
    scratch(1) = (u8)(y - top);
    sprite_off_x(n) = ((x - left) & 0xff00) != 0;
    if (((x - left + 0x40) & 0xffff) >= 0x180) {
        sprite_off_y(n) = 0;
        sprite_far_off(n) = 1;
        return 0;
    }
    sprite_far_off(n) = 0;
    if (sprite_status(n) != STUNNED && sprite_traits_6(n) & 0x20)               /* two tiles high */
        if ((y + rows[1] - top) & 0xff00) off_y = rows[3];
    if ((y + rows[0] - top) & 0xff00) off_y |= rows[2];
    sprite_off_y(n) = (u8)off_y;
    return 1;
}

/* Two tiles from number i on: takes out those above or below the screen. */
void smw_hide_sprite_tiles(u32 n, u32 i)
{
    u32 off = sprite_off_y(n);
    if (off & 1) { oam_size(i) = 1; oam_x(i * 4 & 0xff) = 0x80; }
    if (off & 2) { oam_size(i + 1) = 1; oam_x((i * 4 & 0xff) + 4) = 0x80; }
}

/* One tile of 16 x 16 pixels.  extra: more bits for its look. */
void smw_draw_one_tile(u32 n, u32 extra)
{
    const u8 *tiles = TILES;
    u32 k, look;
    scratch(4) = (u8)extra;
    if (!smw_find_on_screen(n)) return;
    k = sprite_oam(n);
    scratch(2) = sprite_direction(n);
    oam_tile(k) = tiles[(sprite_frame(n) + tiles[FIRST_TILES + sprite_id(n)]) & 0xff];
    oam_x(k) = scratch(0);
    oam_y(k) = scratch(1);
    look = sprite_look(n);
    if (!(sprite_direction(n) & 1)) look ^= 0x40;
    oam_look(k) = (u8)(look | extra | sprite_priority);
    oam_size(k >> 2) = 2 | sprite_off_x(n);
    smw_hide_sprite_tiles(n, k >> 2);
    last_y = k >> 2;
}

/* The same for sprites in banks $32 and $33: smw_find_on_screen looks at the data bank. */
void smw_draw_one_tile_from_afar(u32 n)
{
    u32 bank = cpu.DB;
    cpu.DB = 0x310000;
    smw_draw_one_tile(n, 0);
    cpu.DB = bank;
}

/* Code of bank $31 that is not rewritten looks at the data bank too, so sprites of other banks run with that one ... */
u32 smw_in_bank_31(u32 (*run)(u32), u32 n)
{
    u32 bank = cpu.DB, time;
    cpu.DB = 0x310000;
    time = run(n);
    cpu.DB = bank;
    cpu.X = n;
    return time;
}
/* ... and change it for their own code. */
void smw_own_code(u32 routine, u32 n)
{
    u32 bank = cpu.DB;
    cpu.DB = routine & 0xff0000;
    sprite_code(routine, n);
    cpu.DB = bank;
}

/* Two of them, one above the other. */
void smw_draw_two_tiles(u32 n)
{
    const u8 *tiles = TILES;
    u32 k, tile, upper = 0, lower = 4, look;
    int upside_down = sprite_look(n) >> 7;

    if (!smw_find_on_screen(n)) return;
    k = sprite_oam(n);
    scratch(2) = sprite_direction(n);
    if (upside_down) { k += 8; upper = 4; lower = 0; }
    else if (sprite_id(n) < 0x0F) k += 4;       /* the first one is for a wing or a shell's rider */
    k &= 0xff;
    tile = (sprite_frame(n) * 2 + tiles[FIRST_TILES + sprite_id(n)]) & 0xff;
    oam_tile(k + upper) = tiles[tile];
    oam_tile(k + lower) = tiles[tile + 1];
    oam_y(k) = scratch(1);
    oam_y(k + 4) = (u8)(scratch(1) + 0x10);
    oam_x(k) = oam_x(k + 4) = scratch(0);
    look = sprite_look(n) | sprite_priority;
    if (!(sprite_direction(n) & 1)) look |= 0x40;
    oam_look(k) = oam_look(k + 4) = (u8)look;
    oam_size(k >> 2) = oam_size((k >> 2) + 1) = 2 | sprite_off_x(n);
    smw_hide_sprite_tiles(n, k >> 2);
    last_y = k >> 2;
}

/* The last step for sprites of several tiles: sets the ninth bit of X and hides tiles above or below the
 * screen.  size: 0 or 2 for all tiles, or negative if each has its own.  last: number of tiles - 1. */
void smw_finish_drawing(u32 n, u32 size, u32 last)
{
    u32 k = sprite_oam(n), x = sprite_x(n), y = sprite_y(n), left = camera_x, top = camera_y;
    u32 screen_x = (x - left) & 0xff, screen_y = (y - top) & 0xff, at_x, at_y, bits;
    int more = (s8)last;

    scratch(0x0B) = (u8)size;
    set_word(0x00, y);
    set_word(0x02, x);
    scratch(6) = (u8)screen_y;
    scratch(7) = (u8)screen_x;
    do {
        bits = size & 0x80 ? oam_size(k >> 2) & 2 : size;
        at_x = x + (u32)(s8)(oam_x(k) - screen_x);
        if (((at_x - left) & 0xffff) >= 0x100) bits |= 1;
        oam_size(k >> 2) = (u8)bits;
        at_y = y + (u32)(s8)(oam_y(k) - screen_y);
        if (((at_y + 0x10 - top) & 0xffff) >= 0x100) oam_y(k) = OFF_SCREEN_Y;
        k = (k + 4) & 0xff;
    } while (--more >= 0);
    scratch(8) = (u8)more;
    set_word(0x04, at_x);
    set_word(0x09, at_y);
    last_y = k;
}

/* A wing at the back.  Frame and direction choose the row of the tables. */
static void draw_wing_at(u32 n, u32 opened)
{
    const u8 *wings = WINGS;                    /* X low and high, Y, tile, look, size: four each */
    u32 k = sprite_oam(n), row = (sprite_direction(n) * 2 + opened) & 0xff, x, screen;
    if (sprite_off_y(n)) return;
    last_y = k;
    x = sprite_x(n) + (wings[row] | wings[4 + row] << 8);
    scratch(0) = (u8)x;
    scratch(4) = sprite_x_high(n);
    scratch(1) = sprite_y_low(n);
    screen = x - camera_x;
    oam_x(k) = (u8)screen;
    if (screen & 0xff00) return;
    oam_y(k) = (u8)(scratch(1) - V(0x1C) + wings[8 + row]);
    oam_tile(k) = wings[12 + row];
    oam_look(k) = sprite_priority | wings[16 + row];
    oam_size(k >> 2) = wings[20 + row];
    last_y = k >> 2;
}

void smw_draw_wing(u32 n)
{
    u32 opened = sprite_blocked(n) & ON_GROUND ? 0 : sprite_frame(n) & 1;
    scratch(2) = (u8)opened;
    last_y = opened;
    draw_wing_at(n, opened);
}

static void draw_both_wings(u32 n)
{
    u32 x = sprite_x(n), y = sprite_y(n), oam = sprite_oam(n), direction = sprite_direction(n);
    u32 opened = sprite_misc_1570(n) >> 3 & 1;
    scratch(2) = (u8)opened;
    set_sprite_y(n, y + 2);
    set_sprite_x(n, x - 2);
    sprite_oam(n) = (u8)(oam + 4);
    sprite_direction(n) = 0;
    draw_wing_at(n, opened);
    set_sprite_x(n, x + 2);
    sprite_oam(n) = (u8)(oam + 8);
    sprite_direction(n) = 1;
    draw_wing_at(n, opened);
    sprite_direction(n) = (u8)direction;
    sprite_oam(n) = (u8)oam;
    set_sprite_x(n, x);
    set_sprite_y(n, y);
}

/* A platform of 5 or 9 overlapping tiles, up and down in turn. */
static void draw_platform(u32 n)
{
    enum { NARROW = 9 };                        /* where its tiles begin in the table */
    u32 id = sprite_id(n), k, x, y, i, last, look, first;
    const u8 *tiles;
    if (!smw_find_on_screen(n)) return;
    k = first = sprite_oam(n);
    last = id == 0x5E ? 8 : 4;
    tiles = PLATFORM_TILES + (id >= 0x5B ? 0 : NARROW);
    x = scratch(0);
    y = scratch(1);
    look = sprite_look(n);
    for (i = 0; i <= last; i++) {
        oam_x(k) = (u8)(x + 8 * i);
        oam_tile(k) = tiles[i];
        oam_look(k) = (u8)(look | sprite_priority | (i < 2 ? 0 : 0x40));
        k = (k + 4) & 0xff;
        oam_y(first + 4 * i) = (u8)(y + (i & 1) * 0x10);
    }
    if (last == 4) {
        oam_tile(first + 12) = id < 0x5B ? 0x88 : 0xE4;
        oam_tile(first + 16) = id < 0x5B ? 0x85 : 0xCB;
    }
    scratch(0) = id == 0x5E;
    scratch(1) = 0xFF;
    scratch(2) = (u8)(last - 1);
    scratch(3) = (u8)look;
    smw_finish_drawing(n, 2, last);
}

/* A shell with somebody's eyes when he is about to come out. */
void smw_draw_shell(u32 n, u32 shown)
{
    u32 k = sprite_oam(n), y_eyes;
    sprite_frame(n) = (u8)shown;
    if (k) sprite_oam(n) = (u8)(k + 8);
    smw_draw_one_tile(n, 0);
    sprite_oam(n) = (u8)k;
    if (V(0x1EEB) & 0x80 || sprite_frame(n) != 6) return;
    last_y = k;

    u32 time = sprite_timer_1558(n);
    if (!time) {
        time = sprite_timer(n);
        if (!time) return;
    }
    if (sprite_timer_1558(n) || time < 0x30) {                  /* shakes */
        u32 at = oam_x(k + 8) + (time & 1);
        if (at < 0x100) oam_x(k + 8) = (u8)at;
    }
    if (sprite_id(n) == 0x11 || sprite_off_x(n) | sprite_off_y(n)) return;
    y_eyes = sprite_look(n) & 0x80 ? 0 : 8;
    scratch(0) = (u8)y_eyes;
    oam_x(k) = (u8)(oam_x(k + 8) + 2);
    oam_x(k + 4) = (u8)(oam_x(k) + 4);
    oam_y(k) = oam_y(k + 4) = (u8)(oam_y(k + 8) + y_eyes);
    oam_tile(k) = oam_tile(k + 4) = V(0x14) & 0xF8 ? 0x64 : 0x4D;
    oam_look(k) = oam_look(k + 4) = sprite_priority;
    oam_size(k >> 2) = oam_size((k >> 2) + 1) = 0;
    last_y = k >> 2;
}

void smw_draw_spinning_shell(u32 n)
{
    const u8 *spin = SHELL_SPIN;                /* frames, then what to mirror */
    u32 step = V(0x14) >> 2 & 3;
    sprite_timer_1558(n) = sprite_state(n);
    smw_draw_shell(n, spin[step]);
    sprite_timer_1558(n) = 0;
    oam_look(sprite_oam(n) + 8) ^= spin[4 + step];
    last_y = sprite_oam(n);
}

/* ================================================================ glue */

/* The original does not come back to its caller, but to the caller's caller, if there is nothing to draw. */
ROUTINE(SMW_SprGetDrawInfo, RTS, 1410)
{
    if (!smw_find_on_screen(c->X)) c->S += 2;
    return DONE;
}

ROUTINE(SMW_SprHideOffscreenTiles, RTS, 96) { smw_hide_sprite_tiles(c->X, c->Y); return DONE; }

ROUTINE(SMW_SprDrawOneTile, RTS, 2340) { smw_draw_one_tile(c->X, 0); return DONE; }
ROUTINE(SMW_SprDrawOneTileExtraProps, RTS, 2590) { smw_draw_one_tile(c->X, reg_a(c)); return DONE; }
ROUTINE(SMW_SprDrawTallTwoTiles, RTS, 3100) { smw_draw_two_tiles(c->X); return DONE; }
ROUTINE(SMW_SprDrawWing, RTS, 1180) { smw_draw_wing(c->X); return DONE; }
ROUTINE(SMW_SprDrawWingsBothSides, RTS, 3940) { draw_both_wings(c->X); return DONE; }
ROUTINE(SMW_SprDrawPlatformTwoRows, RTS, 8000) { draw_platform(c->X); return DONE; }
ROUTINE(SMW_SprDrawStunnedShellFrameA, RTS, 3000) { smw_draw_shell(c->X, reg_a(c)); return DONE; }
ROUTINE(SMW_SprDrawSpinningShell, RTS, 3670) { smw_draw_spinning_shell(c->X); return DONE; }

ROUTINE(SMW_FinishOAMWrite, RTS, 0)
{
    spend_time(c, 500 + (c->Y & 0x80 ? 1520 : 1440) * (reg_a(c) < 0x80 ? reg_a(c) + 1 : 1));
    smw_finish_drawing(c->X, c->Y, reg_a(c));
    c->X = this_sprite;
    return DONE;
}
