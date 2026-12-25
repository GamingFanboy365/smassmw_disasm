/* Super Mario World: small things without a sprite slot: sparks, bubbles, splinters. */
#include "smw.h"

#define small_x(k)           V(0x0200 + (k))    /* the first half of the picture's sprite list */
#define small_y(k)           V(0x0201 + (k))
#define small_tile(k)        V(0x0202 + (k))
#define small_look(k)        V(0x0203 + (k))
#define small_size(i)        V(0x0420 + (i))

/* ---------------------------------------------------------------- twelve small effects */
#define minor_kind(n)        V(0x17F0 + (n))
#define minor_y(n)           V(0x17FC + (n))
#define minor_x(n)           (V(0x1808 + (n)) | (u32)V(0x18EA + (n)) << 8)
#define minor_y_speed(n)     V(0x1820 + (n))
#define minor_part(n)        V(0x1838 + (n))
#define minor_timer(n)       V(0x1850 + (n))
#define MINOR_PLACES         TABLE(MinorExtSpr_0B_Index)

/* Down by its speed; with n + 12 to the right.  Only the low byte of the place. */
static void move_minor(u32 n)
{
    u32 part = minor_part(n) + (minor_y_speed(n) << 4 & 0xff);
    minor_part(n) = (u8)part;
    minor_y(n) += (u8)(((s8)minor_y_speed(n) >> 4) + (int)(part >> 8));
}

/* A spark of fire that falls. */
static u32 run_spark(u32 n)
{
    u32 k, y;
    if (((minor_x(n) - camera_x) & 0xff00) || !minor_timer(n)) { minor_kind(n) = 0; return 250; }
    last_y = frozen;
    if (!frozen) {
        minor_timer(n)--;
        move_minor(n);
        minor_y_speed(n)++;
    }
    last_y = k = MINOR_PLACES[n];
    small_x(k) = (u8)(minor_x(n) - V(0x1A));
    y = minor_y(n);
    if (y >= 0xF0) { minor_kind(n) = 0; return 1100; }
    small_y(k) = (u8)(y - V(0x1C));
    small_tile(k) = TABLE(MinorExtSpr_04_OAMTable)[minor_timer(n) >> 3];
    small_look(k) = sprite_priority | 5;
    small_size(k >> 2) = 0;
    last_y = k >> 2;
    return frozen ? 944 : 1554;
}

/* Something that rises, sways and falls apart. */
static u32 run_puff(u32 n)
{
    u32 time = minor_timer(n), off = 0, k, at, pose;
    if (((minor_x(n) - camera_x) & 0xff00) || time == 0x20) { minor_kind(n) = 0; return 250; }
    if (time >= 0x10) {
        if (!((time & 1) | frozen)) minor_y(n)++;
        off = (time - 0x10) >> 2;
        scratch(2) = (u8)off;
        if (frame & 1) off = -off & 0xff;
    }
    scratch(0) = (u8)off;
    last_y = k = MINOR_PLACES[n];
    at = (minor_x(n) + off - V(0x1A)) & 0xff;
    if (at >= 0xF0) { minor_kind(n) = 0; return 600; }
    small_x(k) = (u8)at;
    at = (minor_y(n) - V(0x1C)) & 0xff;
    if (at >= 0xE8) { minor_kind(n) = 0; return 700; }
    small_y(k) = (u8)at;
    pose = minor_timer(n) >> 1;
    small_tile(k) = TABLE(MinorExtSpr_07_Table)[pose < 0x0C ? pose : 0x0C];
    small_look(k) = sprite_priority | 2;
    small_size(k >> 2) = 2;
    last_y = k >> 2;
    if (!frozen) minor_timer(n)++;
    return time >= 0x10 ? 1450 : 1150;
}

/* Glitter that stays where it is, big or small. */
static u32 run_glitter(u32 n)
{
    u32 k, at;
    if (!minor_timer(n)) { minor_kind(n) = 0; return 170; }
    if (!frozen) minor_timer(n)--;
    last_y = k = MINOR_PLACES[n];
    at = (V(0x1808 + n) - V(0x1A)) & 0xff;
    if (at >= 0xF0) { minor_kind(n) = 0; return 460; }
    small_x(k) = (u8)at;
    at = (minor_y(n) - V(0x1C)) & 0xff;
    if (at >= 0xF0) { minor_kind(n) = 0; return 610; }
    small_y(k) = (u8)at;
    small_tile(k) = TABLE(MinorExtSpr_02_OAMTable)[(minor_timer(n) >> 3) + (minor_kind(n) == 5 ? 3 : 0)];
    small_look(k) = sprite_priority | 6;
    small_size(k >> 2) = 0;
    last_y = k >> 2;
    return 1055;
}

/* A column that comes down in the room where the ceiling falls to pieces: nine tiles, only the lower ones on the screen. */
static u32 draw_falling_column(u32 n)
{
    u32 k = TABLE(DrawDroppingColumn_Index)[n], up, y, bottom = V(0x18AA + n) - V(0x1C) - V(0x1888);
    for (up = 0; up < 0x90; up += 0x10, k += 4) {
        small_y(k) = OFF_SCREEN_Y;
        y = (bottom - up) & 0xff;
        if (y < 0x20) break;
        if (y < 0xA4) small_y(k) = (u8)y;
        small_x(k) = scratch(0x0C + n);
        small_tile(k) = up ? 0x08 : 0xE6;
        small_look(k) = 0x0D;
        small_size(k >> 2) = 2;
    }
    scratch(0) = (u8)up;
    last_y = k;
    return 300 + up / 16 * 790;
}

/* ---------------------------------------------------------------- ten larger ones */
#define extended_kind(n)     V(0x170B + (n))
#define extended_y(n)        V(0x1715 + (n))
#define extended_x(n)        (V(0x171F + (n)) | (u32)V(0x1733 + (n)) << 8)
#define extended_y_speed(n)  V(0x173D + (n))
#define extended_timer(n)    V(0x176F + (n))
#define EXTENDED_PLACES      cart_table(0x32A153)

/* A drop of lava. */
static u32 run_lava_drop(u32 n)
{
    u32 k, x, y, time = 1000;
    if (!frozen) {
        smw_move_extended(n + 10);
        smw_move_extended(n);
        extended_y_speed(n) += 2;
        time += 1450;
        if (!((extended_y_speed(n) - 0x30) & 0x80)) { extended_kind(n) = 0; return 1130; }
    }
    last_y = k = EXTENDED_PLACES[n];
    x = extended_x(n) - camera_x;
    scratch(0) = (u8)x;
    if (x & 0xff00) { extended_kind(n) = 0; return time - 700; }
    small_x(k) = (u8)x;
    y = (extended_y(n) - V(0x1C)) & 0xff;
    if (y >= 0xF0) { extended_kind(n) = 0; return time - 600; }
    small_y(k) = (u8)y;
    small_tile(k) = TABLE(ExtSpr_07_OAMTable)[extended_timer(n) >> 3 & 3];
    small_look(k) = sprite_priority | 5;
    small_size(k >> 2) = 0;
    last_y = k >> 2;
    return time;
}

#define extended_y_high(n)   V(0x1729 + (n))
#define extended_x_speed(n)  V(0x1747 + (n))
#define extended_state(n)    V(0x1765 + (n))
#define extended_behind(n)   V(0x1779 + (n))    /* behind the climbing net */
enum { BUBBLE = 0x12 };

/* The point it touches the level with is in something solid.  $0F: which layer. */
static int extended_in_block(u32 n)
{
    enum { SOLID = 0x11, SLOPES = 0x6E, SLOPES_END = 0xD8, TOP = 6 };
    for (;;) {
        u32 x = (extended_x(n) + 4) & 0xffff, y = (((u32)extended_y_high(n) << 8 | extended_y(n)) + 8) & 0xffff;
        u32 second = scratch(0x0F), at, high, tile, height;
        V(0x98) = (u8)y;
        scratch(0) = y & 0xF0;
        if ((second + 1) & layer_flags & 0xff) {                    /* a vertical level */
            if (y >> 8 >= level_screens) return 0;
            scratch(3) = V(0x99) = (u8)(y >> 8);
            scratch(1) = V(0x9A) = (u8)x;
            if (x >> 8 >= 2) return 0;
            scratch(2) = V(0x9B) = (u8)(x >> 8);
            at = second ? TABLE(Map16ScreenLoV2)[y >> 8] | TABLE(Map16ScreenHiV2)[y >> 8] << 8
                        : TABLE(Map16ScreenLoV)[y >> 8] | TABLE(Map16ScreenHiV)[y >> 8] << 8;
            at += x & 0xff00;
        } else {
            scratch(2) = V(0x99) = (u8)(y >> 8);
            if (((scratch(0) - V(0x1C)) & 0xff) >= 0xF0) return 0;
            scratch(1) = V(0x9A) = (u8)x;
            if (x >> 8 >= level_screens) return 0;
            scratch(3) = V(0x9B) = (u8)(x >> 8);
            at = second ? TABLE(Map16ScreenLoH2)[x >> 8] | TABLE(Map16ScreenHiH2)[x >> 8] << 8
                        : TABLE(Map16ScreenLoH)[x >> 8] | TABLE(Map16ScreenHiH)[x >> 8] << 8;
            at += y & 0xff00;
        }
        scratch(0) |= x >> 4 & 15;
        at = (at + scratch(0)) & 0xffff;
        set_word(0x05, at);
        scratch(7) = 0x7F;
        n = this_sprite;
        block_low = wram[at];
        high = smw_switch_block(wram[0x10000 | at]);
        if (!high) return 0;
        tile = block_low;
        if (tile < SOLID) return (y & 15) < TOP;
        if (tile < SLOPES) return 1;
        if (tile < SLOPES_END) {
            scratch(0x0A) = V(0x9A);
            scratch(0x0C) = V(0x98);
            height = smw_slope_height(tile);
            if (scratch(0) < 0x0C && scratch(0) < height) return 0;
            V(0x1694) = (u8)height;
            scratch(0x0B) = TABLE(SprCheckFloorCeiling_Table)[scratch(8)];
            return 1;
        }
        if ((y & 15) >= TOP) return 0;
        y = ((u32)extended_y_high(n) << 8 | extended_y(n)) - 2;     /* it was a bit too deep: look further up */
        extended_y(n) = (u8)y;
        extended_y_high(n) = (u8)(y >> 8);
    }
}

/* The same for one or two layers.  The blocks found go to $0C and $0D, the results to $0E.  Not in the boss rooms. */
static int extended_in_level(u32 n)
{
    scratch(0x0F) = scratch(0x0E) = scratch(0x0B) = V(0x1694) = 0;
    scratch(0x0E) = (u8)extended_in_block(n);
    n = this_sprite;
    scratch(0x0C) = block_low;
    if (layer_flags & 0x80) {
        u32 x = extended_x(n), y = (u32)extended_y_high(n) << 8 | extended_y(n), x2 = x + word(0x26), y2 = y + word(0x28);
        scratch(0x0F)++;
        V(0x171F + n) = (u8)x2;
        V(0x1733 + n) = (u8)(x2 >> 8);
        extended_y(n) = (u8)y2;
        extended_y_high(n) = (u8)(y2 >> 8);
        scratch(0x0E) = (u8)(scratch(0x0E) << 1 | extended_in_block(n));
        scratch(0x0D) = block_low;
        V(0x171F + n) = (u8)x;
        V(0x1733 + n) = (u8)(x >> 8);
        extended_y(n) = (u8)y;
        extended_y_high(n) = (u8)(y >> 8);
    }
    return scratch(0x0E) != 0;
}

/* One small tile that turns around as time passes.  It is gone when it leaves the screen. */
static int draw_spinning(u32 n, u32 k)
{
    u32 x = (extended_x(n) - camera_x) & 0xffff, y, look, turn = V(0x14) >> 2 & 3;
    scratch(0) = (~extended_x_speed(n) & 0x80) >> 1;
    scratch(1) = (u8)x;
    if (x < 0x100) {
        y = (((u32)extended_y_high(n) << 8 | extended_y(n)) - camera_y) & 0xffff;
        scratch(2) = (u8)y;
    }
    if (x >= 0x100 || y >= 0xF0) { extended_kind(n) = 0; return 0; }
    small_y(k) = (u8)y;
    small_x(k) = (u8)x;
    scratch(1) = extended_behind(n);
    small_tile(k) = cart_table(0x32A15B)[turn];
    look = (cart_table(0x32A15F)[turn] ^ scratch(0)) | sprite_priority;
    if (scratch(1)) look = (look & 0xCF) | 0x10;
    small_look(k) = (u8)look;
    small_size(k >> 2) = 0;
    return 1;
}

/* A bubble of air from the player: it rises, sways, and bursts at the surface or at a block. */
static u32 run_bubble(u32 n)
{
    u32 k, time = 2950, y = (u32)extended_y_high(n) << 8 | extended_y(n);
    if (!frozen) {
        if (++extended_state(n) & 0x30) {
            y--;
            extended_y(n) = (u8)y;
            extended_y_high(n) = (u8)(y >> 8);
        }
        if (!((n ^ frame) & 1)) {
            time += layer_flags & 0x80 ? 4200 : 2100;
            if (extended_in_level(n) || (!water_level && scratch(0x0C) >= 6 && (!scratch(0x0F) || scratch(0x0D) >= 6))) {
                extended_kind(n) = 0;
                return time - 1500;
            }
            y = (u32)extended_y_high(n) << 8 | extended_y(n);
        }
    }
    if (((y - camera_y) & 0xffff) >> 8) { extended_kind(n) = 0; return time - 1500; }
    draw_spinning(n, k = EXTENDED_PLACES[n]);
    scratch(0) = cart_table(0x329EEA)[extended_state(n) >> 2 & 3];
    small_x(k) += scratch(0);
    small_y(k) += 5;
    small_tile(k) = 0x1C;
    last_y = k;
    return time;
}

/* A spinning thing of the size of a block: the small one, and then what else it needs. */
static void draw_fireball(u32 n)
{
    u32 k = EXTENDED_PLACES[n], turn = V(0x14) >> 2 & 3;
    last_y = draw_spinning(n, k) ? k >> 2 : k;
    if (!(arena & 0x80)) return;
    small_tile(k) = cart_table(0x32A163)[turn];
    small_look(k) = cart_table(0x32A167)[turn] ^ scratch(0);
    small_size(k >> 2) = 2;
    last_y = k;
}
static void draw_hammer(u32 n)
{
    u32 k = EXTENDED_PLACES[n], turn = extended_state(n) >> 3 & 7;
    draw_spinning(n, k);
    small_tile(k) = cart_table(0x32A2DF)[turn];
    small_look(k) = (cart_table(0x32A2E7)[turn] ^ scratch(0) ^ 0x40) | sprite_priority;
    small_size(k >> 2) = 2;
    last_y = k;
}

static void hit_player(Cpu *c, u32 n)
{
    u32 kind = extended_kind(n), x = extended_x(n) + cart_table(0x32A4E7)[kind];
    u32 y = ((u32)extended_y_high(n) << 8 | extended_y(n)) + TABLE(GetExtSprClippingB_Temp05Table)[kind];
    if (V(0x13F9) != extended_behind(n)) return;
    smw_player_box();
    scratch(4) = (u8)x;
    scratch(0x0A) = (u8)(x >> 8);
    scratch(5) = (u8)y;
    scratch(0x0B) = (u8)(y >> 8);
    scratch(6) = TABLE(GetExtSprClippingB_Temp06Table)[kind];
    scratch(7) = TABLE(GetExtSprClippingB_Temp07Table)[kind];
    last_y = kind;
    if (!smw_boxes_touch()) return;
    c->X = n;
    call_near(c, AT_SMW_ExtSprMarioContact);
}

enum { FIREBALL = 2, HAMMER = 4, THROWN = 11 };
static u32 run_thrown(Cpu *c, u32 n, u32 kind)
{
    if (!frozen) {
        smw_move_extended(n + 10);
        smw_move_extended(n);
        if (kind != FIREBALL && (s8)extended_y_speed(n) < 0x40) extended_y_speed(n) += 2;
        hit_player(c, n);
        if (kind != FIREBALL) extended_state(n)++;
    }
    /* what hits him can turn into something else */
    if (kind == FIREBALL || extended_kind(n) == THROWN) draw_fireball(n);
    else draw_hammer(n);
    c->X = n;
    return frozen ? 1800 : 5100;
}

/* ================================================================ glue */
ROUTINE(SMW_ExtSprCheckMap16, RTS, 1600) { c->CF = (u8)extended_in_block(c->X); c->X = this_sprite; return DONE; }
ROUTINE(SMW_ExtSprObjectInteract, RTS, 0)
{
    if (!V(0x140F) && arena & 0x80 && arena != 0xC1) return GENERATED;
    spend_time(c, layer_flags & 0x80 ? 4200 : 2100);
    c->CF = (u8)extended_in_level(c->X);
    set_a(c, scratch(0x0E));
    set_nz(c, scratch(0x0E));
    c->X = this_sprite;
    return DONE;
}
ROUTINE(SMW_ExtSprDrawSpinning, RTS, 1330)
{
    if (draw_spinning(c->X, c->Y)) { c->Y >>= 2; c->X = this_sprite; }
    return DONE;
}
ROUTINE(SMW_MinorExtApplyYSpeed, RTS, 474) { move_minor(c->X); return DONE; }
ROUTINE(SMW_MinorExtApplyXSpeed, RTS, 700) { move_minor(c->X + 12); c->X = V(0x1698); return DONE; }

ROUTINE(SMW_RunMinorExtSprite, RTS, 0)
{
    u32 n = c->X, kind = minor_kind(n), to = smw_state_routine(AT_SMW_RunMinorExtSprite_Ptrs, reg_a(c));
    if (kind != 4 && kind != 7 && kind != 2 && kind != 5) {
        spend_time(c, 460);
        c->A = to & 0xffff;
        return to;
    }
    spend_time(c, 460 + (kind == 4 ? run_spark(n) : kind == 7 ? run_puff(n) : run_glitter(n)));
    return DONE;
}
ROUTINE(SMW_DrawDroppingColumn, RTS, 0) { spend_time(c, draw_falling_column(c->X)); return DONE; }
ROUTINE(SMW_RunExtendedSprite, RTS, 0)
{
    u32 n = c->X, kind = extended_kind(n), to;
    if (!kind) { spend_time(c, 96); return DONE; }
    last_y = frozen;
    if (!frozen && (last_y = extended_timer(n))) extended_timer(n)--;
    to = smw_state_routine(AT_SMW_RunExtendedSprite_Ptrs, kind);
    if (kind == BUBBLE && !(arena & 0x80)) { spend_time(c, 660 + run_bubble(n)); return DONE; }
    if (kind == FIREBALL || kind == HAMMER || kind == THROWN) { spend_time(c, 660 + run_thrown(c, n, kind)); return DONE; }
    if (kind != 7) {
        spend_time(c, 660);
        c->A = to & 0xffff;
        return to;
    }
    spend_time(c, 660 + run_lava_drop(n));
    return DONE;
}
