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

/* ================================================================ glue */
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
    if (kind != 7) {
        spend_time(c, 660);
        c->A = to & 0xffff;
        return to;
    }
    spend_time(c, 660 + run_lava_drop(n));
    return DONE;
}
