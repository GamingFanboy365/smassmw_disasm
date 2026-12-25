/* Super Mario World, sprites: movement, and what they touch in the level. */
#include "smw.h"

#if EUROPE                                      /* the same tables, named after another routine */
#define SLOPE_SHAPES         0x30E66F
#define CLIP_POINTS          TABLE(SprGetMap16AtClipPoint_Data)
#define RANGES               TABLE(SprEraseIfOffscreen_Temp01Table)
#else
#define SLOPE_SHAPES         0x30E632
#define CLIP_POINTS          TABLE(SprSetBlockedBit_SprBlockedTable)
#define RANGES               TABLE(SprEraseIfOffscreen_Table)
#endif

u32 smw_table_entry(u32 table, u32 index)
{
    u32 to = rom8(table + 2 * index) | (u32)rom8(table + 2 * index + 1) << 8;
    set_word(0x00, to);
    scratch(2) = (u8)(table >> 16);
    return (table & 0xff0000) | to;
}
/* The same, as the original's jumps by state do it. */
u32 smw_state_routine(u32 table, u32 state)
{
    scratch(3) = (u8)last_y;
    return smw_table_entry(table, state);
}

/* ---------------------------------------------------------------- blocks of the level */

/* The block at a point: its number's low byte goes to block_low, the high one is the result.  Points are numbered
 * by sprite shape and side (right, left, below, above); number $3C is the middle, for water. */
u32 smw_sprite_tile(u32 n, u32 point)
{
    enum { Y_OFFSETS = 0x3D };
    const u8 *points = CLIP_POINTS;
    u32 x = sprite_x(n) + points[point], y = sprite_y(n) + points[point + Y_OFFSETS];
    u32 at, high, second = looks_at_layer_2;

    V(0x0C) = (u8)y;
    scratch(0) = y & 0xF0;
    x &= 0xffff;
    y &= 0xffff;
    last_y = scratch(0x0F);
    if ((second + 1) & layer_flags & 0xff) {                    /* a vertical level */
        if (y >> 8 >= level_screens) goto outside;
        V(0x0D) = (u8)(y >> 8);
        V(0x0A) = scratch(1) = (u8)x;
        if (x >> 8 >= 2) goto outside;
        V(0x0B) = (u8)(x >> 8);
        at = second ? TABLE(Map16ScreenLoV2)[y >> 8] | TABLE(Map16ScreenHiV2)[y >> 8] << 8
                    : TABLE(Map16ScreenLoV)[y >> 8] | TABLE(Map16ScreenHiV)[y >> 8] << 8;
        at += x & 0xff00;
    } else {
        V(0x0D) = (u8)(y >> 8);
        if (y >= 0x1B0) goto outside;
        V(0x0A) = scratch(1) = (u8)x;
        V(0x0B) = (u8)(x >> 8);
        if (x >> 15 || x >> 8 >= level_screens) goto outside;
        at = second ? TABLE(Map16ScreenLoH2)[x >> 8] | TABLE(Map16ScreenHiH2)[x >> 8] << 8
                    : TABLE(Map16ScreenLoH)[x >> 8] | TABLE(Map16ScreenHiH)[x >> 8] << 8;
        at += y & 0xff00;
    }
    scratch(0) = (u8)((y & 0xF0) | (x >> 4 & 15));
    at = (at + scratch(0)) & 0xffff;
    set_word(0x05, at);
    scratch(7) = 0x7F;
    block_low = wram[at];
    high = smw_switch_block(wram[0x10000 | at]);
    last_y = scratch(0x0F);
    return high;
outside:
    block_low = 0;
    V(0x1694) = 0;
    return 0;
}

/* side: 0 right, 1 left, 2 below, 3 above */
static u32 tile_at_side(u32 n, u32 side)
{
    scratch(0x0F) = (u8)side;
    return smw_sprite_tile(n, (sprite_traits_1(n) & 15) * 4 + side);
}

void smw_save_hit_block(void)
{
    memcpy(&V(0x9A), &V(0x0A), 2);
    memcpy(&V(0x98), &V(0x0C), 2);
}

static void sink_in_lava(u32 n)
{
    sprite_status(n) = SINKS;
    sprite_timer_1558(n) = 0x40;
}

/* Block numbers from $100 on: up to $110 only the top is solid, $16E to $1D7 are slopes. */
enum { SOLID = 0x11, SLOPES = 0x6E, SLOPES_END = 0xD8 };

/* Where the ground of the slope block `tile` is.  Points $05 at the shape: 16 heights, one per column. */
u32 smw_slope_height(u32 tile)
{
    u32 kinds = V(0x82) | (u32)V(0x83) << 8 | (u32)V(0x84) << 16;
    u32 kind = rd8(kinds + ((tile - SLOPES) & 0xff)), at;
    scratch(8) = (u8)kind;
    scratch(5) = SLOPE_SHAPES & 0xff;
    scratch(6) = 0xE6 + (kind >> 4 & 1);
    scratch(7) = 0x30;
    scratch(1) = (u8)(kind << 4);
    scratch(0) = scratch(0x0C) & 15;
    at = (scratch(0x0A) & 15) | scratch(1);
    last_y = at;
    return rom8(SLOPE_SHAPES + ((kind >> 4 & 1) << 8) + at);
}

/* On steep slopes sprites slide down. */
static void slide_on_slope(u32 n)
{
    u32 left = sprite_slope(n) >> 7;
    set_sprite_x(n, sprite_x(n) + (TABLE(SprSlopeNudgeX_SprXTable)[left] | TABLE(SprSlopeNudgeX_SprXHighTable)[left] << 8));
    sprite_y_speed(n) = 0x18;
    last_y = left;
}

static int cannot_land(u32 n)
{
    u32 status = sprite_status(n);
    return status == FALLS_DEAD || status == SINKS || status == CARRIED;
}

static void set_blocked(u32 n)
{
    sprite_blocked(n) |= CLIP_POINTS[0x7A + scratch(0x0F)];
    last_y = scratch(0x0F);
}

/* The top of the block below stops the sprite. */
static void land(u32 n)
{
    u32 tile = block_low;
    if (!(sprite_traits_5(n) & 4)) {
        if (cannot_land(n)) return;
        last_y = tile;
        /* conveyor belts */
        if ((tile == 0x0C || tile == 0x0D) && !(frame & 3) && !(sprite_blocked(n) & WALLS) && (tileset == 2 || tileset == 8))
            set_sprite_x(n, sprite_x(n) + (TABLE(SprCheckFloorCeiling_SprXTable)[tile - 0x0C]
                                           | TABLE(SprCheckFloorCeiling_SprXHighTable)[tile - 0x0C] << 8));
        if (!sprite_on_tongue(n)) sprite_y_low(n) = (u8)((sprite_y_low(n) & 0xF0) + V(0x1694));
    }
    set_blocked(n);
    if (looks_at_layer_2) sprite_blocked(n) |= 0x80;
}

static void sprite_ceiling(u32 n)
{
    u32 tile = block_low;
    if (tile < SOLID || (tile >= SLOPES && (tile < V(0x1430) || tile >= V(0x1431)))) return;
    set_blocked(n);
    smw_save_hit_block();
    V(0x1868) = block_low;
    if (looks_at_layer_2) sprite_blocked(n) |= 0x20;
}

void smw_sprite_floor_or_ceiling(u32 n)
{
    u32 side = sprite_y_speed(n) & 0x80 ? 3 : 2, high = tile_at_side(n, side), tile = block_low, height;

    n = this_sprite;
    V(0x18D7) = (u8)high;
    V(0x185F) = (u8)tile;
    if (!high) return;
    if (side == 3) { sprite_ceiling(n); return; }
    if (tile >= 0x59 && tile < 0x5C) last_y = tileset;
    if (tile >= 0x59 && tile < 0x5C && (tileset == 0x0E || tileset == 3)) {     /* lava */
        if (sprite_id(n) == 0x35 || !(sprite_traits_4(n) & 2)) { sink_in_lava(n); return; }
        tile = 2;                                               /* walks on it as on a ledge */
    }
    if (tile < SOLID) {
        if ((scratch(0x0C) & 15) < 5) land(n);
        return;
    }
    if (tile < SLOPES) { land(n); return; }
    if (tile < SLOPES_END) {
        height = smw_slope_height(tile);
        if (height == 0x10 || (height < 0x10 && scratch(0) < 0x0C && scratch(0) < height)) return;
        if (height < 0x10) {
            u32 slope = TABLE(SprCheckFloorCeiling_Table)[scratch(8)];
            V(0x1694) = (u8)height;
            sprite_slope(n) = (u8)slope;
            if (slope == 4 || slope == 0xFC) {
                if ((slope ^ sprite_x_speed(n)) & 0x80 && sprite_x_speed(n)) smw_turn_sprite(n);
                slide_on_slope(n);
            }
            land(n);
            return;
        }
    }
    /* Under the surface: look one pixel further up. */
    if ((scratch(0x0C) & 15) >= 5 || cannot_land(n)) return;
    set_sprite_y(n, sprite_y(n) - 1);
    smw_sprite_floor_or_ceiling(n);
}

void smw_sprite_wall(u32 n, u32 side)
{
    u32 high = tile_at_side(n, side & 1);
    n = this_sprite;
    V(0x1862) = (u8)high;
    if (high && block_low >= SOLID && block_low < SLOPES) {
        set_blocked(n);
        smw_save_hit_block();
        V(0x18A7) = block_low;
        if (looks_at_layer_2) sprite_blocked(n) |= 0x40;
    }
    V(0x1860) = block_low;
}

/* Water at a sprite's middle, or lava. */
static void find_water(u32 n)
{
    u32 high, tile, wet, k;
    if (!V(0x190E)) return;                                     /* none in this level */
    wet = water_level;
    if (!wet) {
        high = smw_sprite_tile(n, 0x3C);
        tile = block_low;
        if (high) {
            if (tile < SLOPES) return;
            for (k = 0; k < 26 && TABLE(IsTileInTable_30EAC1_Limit)[k] != tile; k++) ;
            if (k == 26) return;
        } else if (tile >= 6)
            return;
        last_y = tile;
        wet = sprite_in_water(n) | 1;
        if (tile == 4) {
            if (sprite_id(n) == 0x35 || !(sprite_traits_4(n) & 2)) sink_in_lava(n);
            wet |= 0x80;
        }
    }
    sprite_in_water(n) = (u8)wet;
}

/* Returns about how long the original takes: each look at a block is long. */
static u32 touch_one_layer(u32 n)
{
    u32 time = V(0x190E) ? 1840 : 0;
    find_water(n);
    n = this_sprite;
    if (sprite_traits_5(n) & 0x80) return time;
    if (looks_at_layer_2 && ((V(0x190E) & 0x40) || (sprite_traits_3(n) & 0x80))) return time;
    smw_sprite_floor_or_ceiling(n);
    time += 2200 + (sprite_blocked(n) & ON_GROUND ? 1000 : 0) + (sprite_slope(n) ? 900 : 0);
    if (sprite_traits_6(n) & 0x80 && !(sprite_x_speed(n) | sprite_turning(n)))
        smw_sprite_wall(n, frame);                                  /* stands still: both sides in turn */
    else if (sprite_x_speed(n))
        smw_sprite_wall(n, sprite_x_speed(n) >> 7);
    else
        return time;
    return time + 2200;
}

/* What the sprite touches in the level: sets sprite_blocked, sprite_slope and sprite_in_water. */
u32 smw_sprite_touches_level(u32 n)
{
    u32 was_wet, side, change, time = 811;
    V(0x1694) = 0;
    sprite_blocked(n) = 0;
    sprite_slope(n) = 0;
    looks_at_layer_2 = 0;
    was_wet = V(0x1695) = sprite_in_water(n);
    sprite_in_water(n) = 0;
    time += touch_one_layer(n);
    if (layer_flags & 0x80) {                                   /* the same in the coordinates of layer 2 */
        looks_at_layer_2 = 1;
        set_sprite_x(n, sprite_x(n) + word(0x26));
        set_sprite_y(n, sprite_y(n) + word(0x28));
        time += touch_one_layer(n) + 600;
        set_sprite_x(n, sprite_x(n) - word(0x26));
        set_sprite_y(n, sprite_y(n) - word(0x28));
        if ((sprite_blocked(n) & (0x80 | WALLS)) == 0x80) {     /* stands on it: moves along */
            int along = (s8)-V(0x17BF);
            set_sprite_x(n, sprite_x(n) + (u32)along);
            last_y = along < 0 ? 0xFF : 0;
        }
    }
    side = sprite_blocked(n) & WALLS;
    if (sprite_traits_6(n) & 0x80 && side) last_y = side;
    if (sprite_traits_6(n) & 0x80 && side && !sprite_on_tongue(n)) {        /* pushed out of the wall */
        const u8 *push = TABLE(SprObjectInteract_SprXTable);
        set_sprite_x(n, sprite_x(n) + (push[side - 1] | push[side + 1] << 8));
        if (!sprite_x_speed(n)) sprite_blocked(n) &= (u8)~WALLS;
    }
    change = sprite_in_water(n) ^ was_wet;
    if (!change) return time;
#if EUROPE
    last_y = change;
#endif
    if ((sprite_traits_3(n) & 0x40) || sprite_timer_1FE2(n)) return time;
#if EUROPE
    if (((sprite_y_low(n) - V(0x1C)) & 0xff) >= 0xD2) return time;   /* no splash below the picture */
#endif
    far_sprite_code(change & 0x80 || arena & 0x80 ? AT_SMW_SprSpawnLavaSplash : AT_SMW_SprSplashOnWaterEntry, n);
    return time;
}

/* ---------------------------------------------------------------- movement */

/* Adds the speed, vertical for slot n and horizontal for n + 12. */
void smw_move_sprite(u32 n)
{
    s8 speed = (s8)sprite_y_speed(n);
    int step = 0;
    if (speed) {
        int part = speed * 16 + sprite_y_part(n);
        sprite_y_part(n) = (u8)part;
        step = part >> 8;
        last_y = speed < 0 ? 0xFF : 0;
        set_sprite_y(n, sprite_y(n) + (u32)step);
    }
    V(0x1491) = (u8)step;                                       /* carries along what stands on it */
}

void smw_move_sprite_x(u32 n) { smw_move_sprite(n + SPRITES); }

/* Falls, moves, and stops at the level's blocks.  Slower under water. */
u32 smw_move_and_fall(u32 n)
{
    const u8 *limits = TABLE(SprUpdatePosWithGravity_SprYSpeedTable);
    u32 wet = 0, speed, x_speed, time = 1250 + (sprite_x_speed(n) ? 590 : 0) + (sprite_y_speed(n) ? 520 : 0);

    smw_move_sprite(n);
    last_y = sprite_in_water(n);
    if (sprite_in_water(n)) {
        wet = 1;
        if (sprite_y_speed(n) & 0x80 && sprite_y_speed(n) < 0xE8) sprite_y_speed(n) = 0xE8;
    }
    speed = (sprite_y_speed(n) + limits[2 + wet]) & 0xff;
    if (speed < 0x80 && speed >= limits[wet]) speed = limits[wet];
    sprite_y_speed(n) = (u8)speed;

    x_speed = sprite_x_speed(n);
    if (wet) {                                                  /* three quarters */
        s8 half = (s8)x_speed >> 1;
        scratch(0) = (u8)(half >> 1);
        sprite_x_speed(n) = (u8)(half + (half >> 1));
    }
    smw_move_sprite_x(n);
    n = this_sprite;
    sprite_x_speed(n) = (u8)x_speed;
    if (!sprite_no_blocks(n)) return time + smw_sprite_touches_level(n);
    sprite_blocked(n) = 0;
    return time;
}

void smw_turn_sprite_now(u32 n)
{
    sprite_x_speed(n) = (u8)-sprite_x_speed(n);
    sprite_direction(n) ^= 1;
}

void smw_turn_sprite(u32 n)
{
    if (sprite_turning(n)) return;
    sprite_turning(n) = 8;
    smw_turn_sprite_now(n);
}

void smw_turn_if_blocked(u32 n)
{
    if ((sprite_direction(n) + 1) & sprite_blocked(n) & WALLS) smw_turn_sprite(n);
}

/* The speed with which a sprite is pressed to the ground, so that it follows slopes and layer 2. */
void smw_set_ground_speed(u32 n)
{
    if (!(sprite_blocked(n) & 0x80)) last_y = sprite_slope(n);
    sprite_y_speed(n) = sprite_blocked(n) & 0x80 || sprite_slope(n) ? 0x18 : 0;
}

/* ---------------------------------------------------------------- slots */

/* The level can bring the sprite back later. */
void smw_erase_sprite(u32 n)
{
    if (sprite_id(n) == 0x1F) { V(0x18C1) = 0x1F; V(0x18C0) = 0xFF; }
    if (sprite_status(n) >= NORMAL) {
        last_y = sprite_list_index(n);
        if (last_y != 0xFF) V(0x1938 + last_y) = 0;
    }
    sprite_status(n) = FREE;
}

/* Sprites too far from the screen go.  range: 0, 2, 4 or 6, how far they may be.  Left and right are looked
 * at in turn, one per frame. */
void smw_leave_if_off_screen(u32 n, u32 range)
{
    const u8 *limits = RANGES;
    u32 which, distance;

    scratch(3) = (u8)range;
    if (!(sprite_off_x(n) | sprite_off_y(n))) return;
    if (!(layer_flags & 1)) {
        if ((s8)(((sprite_y(n) + 0x50) >> 8 & 0xff) - 2) >= 0) { smw_erase_sprite(n); return; }
        if (sprite_traits_4(n) & 4) return;
        which = (frame & 1) | range;
        scratch(1) = (u8)(which >> 1);
        last_y = which;
        distance = camera_x + (limits[4 + which] | limits[12 + which] << 8) - sprite_x(n);
    } else {
        if (sprite_traits_4(n) & 4 || frame & 1) return;
        if (sprite_x_high(n) >= 2) { smw_erase_sprite(n); return; }
        which = frame >> 1 & 1;
        scratch(1) = (u8)which;
        last_y = which;
        if (which && (sprite_id(n) == 0x22 || sprite_id(n) == 0x24)) return;
        distance = camera_y + (limits[which] | limits[2 + which] << 8) - sprite_y(n);
    }
    distance = (distance >> 8 & 0xff) ^ (which & 1) << 7;
    scratch(0) = (u8)distance;
    if (distance & 0x80) smw_erase_sprite(n);
}

/* Where the slot's tiles go, and its timers. */
u32 smw_run_sprite_timers(u32 n)
{
    u32 time = 750;
    static const u16 timers[] = {0x1540, 0x154C, 0x1558, 0x1564, 0x1FE2, 0x15AC, 0x163E};
    u32 base = TABLE(SprMemorySlotBase)[V(0x1692)];
    sprite_oam(n) = TABLE(SprSlotOAMIndex)[(base + n) & 0xff];
    if (sprite_status(n) == FREE) return 338;
    if (frozen) return 378;
    for (u32 k = 0; k < sizeof timers / sizeof *timers; k++) {
        u8 *t = &V(timers[k] + n);
        if (*t) { --*t; time += 46; }
    }
    return time;
}

/* ---------------------------------------------------------------- numbers */

/* Scratch $00 times $02, two bytes each, to $04.  One carry is lost, as in the original. */
void smw_multiply(void)
{
    u32 a = scratch(0), b = scratch(1), c = scratch(2), d = scratch(3), low = a * c, high = low >> 8;
    scratch(4) = (u8)low;
    high = a * d + high;
    high = (b * c + high) & 0xffff;
    scratch(5) = (u8)high;
    high = b * d + (high >> 8);
    scratch(6) = (u8)high;
    scratch(7) = (u8)(high >> 8);
}

static void random_step(u32 k)
{
    u32 a = V(0x148B), b = V(0x148C);
    V(0x148B) = (u8)(a * 5 + 1);
    V(0x148C) = (u8)(b * 2 + !((b >> 7 ^ b >> 4) & 1));
    V(0x148D + k) = V(0x148C) ^ V(0x148B);
    cpu.CF = b >> 7;                                            /* some callers add it */
}

u32 smw_random_number(void)
{
    random_step(1);
    random_step(0);
    return V(0x148D);
}

/* ---------------------------------------------------------------- all sprites, every frame */

/* Finds the code for a sprite's status, or for its kind if that is the normal one, and adds the time that takes.
 * 0: the slot is free. */
static u32 code_for_sprite(u32 n, u32 *time)
{
    u32 to;
    if (sprite_status(n) == FREE) { sprite_list_index(n) = 0xFF; *time += 150; return 0; }
    if (sprite_status(n) == NORMAL) {
        *time += 642;
        V(0x1491) = 0;
        to = smw_table_entry(AT_SMW_RunSpriteMain_Ptrs, sprite_id(n));
    } else {
        *time += 562;
        to = smw_table_entry(AT_SMW_RunSpriteByStatus_Ptrs, sprite_status(n));
    }
    scratch(3) = (u8)last_y;
    return to;
}

/* What is done here happens at once, and its time passes afterwards.  That is too coarse for sprites that load their
 * pictures (a Koopa kid, Bowser and Reznor), or that change colours (Magikoopa and Big Boo) or the window ($C6) while
 * the picture is drawn: from the first of these on, the original's loop goes on. */
static int needs_its_time(u32 n)
{
    u32 id = sprite_id(n);
    if (id == 0x29 || id == 0xA9) return sprite_status(n) == FIRST_FRAME;
    return sprite_status(n) != FREE && (id == 0x1F || id == 0xA0 || id == 0xC5 || id == 0xC6);
}

/* Returns the slot to go on with in generated code, or -1 if all are done. */
static int run_sprites(u32 *time)
{
    carries_something = V(0x148F);
    V(0x148F) = 0;
    V(0x1471) = 0;
    V(0x18C2) = 0;
    V(0x18E2) = V(0x18DF);                                      /* Yoshi's slot + 1 */
    V(0x18DF) = 0;
    *time = 344;
    for (int n = SPRITES - 1; n >= 0; n--) {
        u32 code;
        if (needs_its_time((u32)n) || (!n && V(0x18B8))) return n;
        this_sprite = (u8)n;
        *time += smw_run_sprite_timers((u32)n) + 160;
        code = code_for_sprite((u32)n, time);
        if (code == AT_SMW_RunSpriteMainBank33 && smw_run_bank_33((u32)n, time)) *time += 96;
        else if (code) sprite_code(code, (u32)n);
    }
    if (!V(0x18DF)) riding_yoshi = V(0x188B) = 0;
    *time += 232;
    return -1;
}

/* ================================================================ glue */
ROUTINE(SMW_RunSprites, RTL, 0)
{
    u32 time;
    u32 bank = c->DB;
    int rest;
    c->DB = 0x310000;
    rest = run_sprites(&time);
    spend_time(c, time);
    if (rest >= 0) {                            /* goes on in the original's loop */
        wram[c->S--] = (u8)(bank >> 16);
        c->X = (u32)rest;
        return AT_SMW_RunSprites_Loop;
    }
    c->DB = bank;
    return DONE;
}
ROUTINE(SMW_RunSpriteByStatus, RTS, 0)
{
    u32 time = 0, to = code_for_sprite(c->X, &time);
    spend_time(c, time);
    return to ? to : DONE;
}
ROUTINE(SMW_SprSetOAMIndexAndTimers, RTS, 0)
{
    spend_time(c, smw_run_sprite_timers(c->X));
    return DONE;
}

ROUTINE(SMW_SprUpdatePosWithGravity, RTS, 0)
{
    spend_time(c, smw_move_and_fall(c->X));
    c->X = this_sprite;
    return DONE;
}

ROUTINE(SMW_SprObjectInteract, RTS, 0)
{
    spend_time(c, smw_sprite_touches_level(c->X));
    return DONE;
}

ROUTINE(SMW_SprApplyYSpeed, RTS, 0)
{
    spend_time(c, sprite_y_speed(c->X) ? 700 : 178);
    smw_move_sprite(c->X);
    set_a(c, V(0x1491));
    return DONE;
}

ROUTINE(SMW_SprApplyXSpeed, RTS, 0)
{
    spend_time(c, sprite_x_speed(c->X) ? 890 : 304);
    smw_move_sprite_x(c->X);
    c->X = this_sprite;
    set_a(c, V(0x1491));
    return DONE;
}

ROUTINE(SMW_SprGetMap16AtPoint, RTS, 1750)
{
    set_a(c, smw_sprite_tile(c->X, c->Y));
    set_nz(c, reg_a(c));
    c->X = this_sprite;
    c->Y = scratch(0x0F);
    return DONE;
}

ROUTINE(SMW_SprEraseIfOffscreen, RTS, 400) { smw_leave_if_off_screen(c->X, 0); return DONE; }
ROUTINE(SMW_SprEraseIfOffscreenRange2, RTS, 781) { smw_leave_if_off_screen(c->X, 2); return DONE; }
ROUTINE(SMW_SprEraseIfOffscreenRange4, RTS, 300) { smw_leave_if_off_screen(c->X, 4); return DONE; }
ROUTINE(SMW_SprEraseIfOffscreenRange6, RTS, 300) { smw_leave_if_off_screen(c->X, 6); return DONE; }
ROUTINE(SMW_EraseSprite, RTS, 285) { smw_erase_sprite(c->X); return DONE; }
ROUTINE(SMW_SprTurnAround, RTS, 200) { smw_turn_sprite(c->X); return DONE; }
ROUTINE(SMW_SprTurnIfBlockedAhead, RTS, 158) { smw_turn_if_blocked(c->X); return DONE; }
ROUTINE(SMW_SprSetGroundYSpeed, RTS, 200) { smw_set_ground_speed(c->X); return DONE; }
ROUTINE(SMW_GetRandom, RTL, 1140) { set_a(c, smw_random_number()); return DONE; }
ROUTINE(SMW_Multiply16x16, RTS, 1500) { smw_multiply(); return DONE; }
