/* Super Mario World: rooms whose floor turns or whose boss is part of the background (mode 7): Koopa's kids on the
 * tilting platform, Reznor's wheel, Bowser. */
#include "smw.h"

#define angle                word(0x36)         /* 0-$1FF */
#define middle_x             word(0x2A)         /* the room turns around this point */
#define middle_y             word(0x2C)

/* ---------------------------------------------------------------- circles */
/* Radius times sine and cosine of an angle ($00-$1FF) to $04 and $06, one byte each. */
void smw_on_a_circle(u32 at, u32 radius)
{
    const u8 *sine = TABLE(SineTable);
    u32 k, v;
    set_word(0, at);
    set_word(2, (at + 0x80) & 0x1FF);
    set_word(4, rom_word(sine, 2 * (at & 0xff)));
    set_word(6, rom_word(sine, 2 * (scratch(2))));
    for (k = 0; k < 4; k += 2) {
        v = word(4 + k);
        v = v >> 8 ? radius : (v * radius + 0x80) >> 8;
        scratch(4 + k) = (u8)(scratch(1 + k) & 1 ? -v : v);
        scratch(1 + k) >>= 1;                   /* the sign: the angle's ninth bit */
    }
}

/* ---------------------------------------------------------------- the background */
/* The room's scale (8 bits) times the sine: 16 bits, 5 of them of no use. */
static u32 scaled_sine(u32 at, u32 *time)
{
    const u8 *sine = cart_table(EUROPE ? 0x308BA8 : 0x308B3B) + at;
    u32 scale = scratch(0), whole = sine[1] ? scale : 0, product = sine[0] * scale;
    scratch(1) = (u8)whole;
    *time += whole ? 614 : 632;
    return ((product + (whole << 8)) & 0xffff) >> 5;
}

/* Two of the four numbers that turn the background ($2E-$35), from the angle and the scale in $00. */
static void turn_numbers(u32 *time)
{
    const u8 *flips = cart_table(EUROPE ? 0x308B05 : 0x308A98), *starts = flips + 8;
    u32 quarter = angle >> 7 & 3, at, v;
    at = (((angle << 1 & 0xfe) ^ rom_word(flips, 2 * quarter)) + rom_word(starts, 2 * quarter)) & 0xffff;
    v = scaled_sine(at, time);
    set_word(0x30, quarter < 2 ? v : -v);
    at = ((at ^ 0xfe) + 2) & 0x1ff;
    v = scaled_sine(at, time);
    set_word(0x2E, quarter == 1 || quarter == 2 ? -v : v);
    cpu.X = at & 255;
    last_y = (2 * quarter - 2) & 255;
    cpu.A = word(0x2E);
}

static u32 turn_background(void)
{
    u32 time = 1585;
    set_word(0, V(0x39));
    turn_numbers(&time);
    set_word(0, V(0x38));
    set_word(0x34, word(0x2E));
    set_word(0x32, -word(0x30));
    turn_numbers(&time);
    return time;
}

/* A boss is drawn with tiles of the background: where they are on the screen, and which ones, for
 * SMW_UploadMode7AnimTiles. */
static u32 show_boss_in_background(u32 n)
{
    enum { TILES = 0xC680 };
    const u8 *middle = TABLE(CalcMode7Center_Mode7ScrollTable), *tiles = TABLE(SetMode7CenterFromSprite_Table);
    int bowser = V(0x0D9B) & 1, flipped = V(0x1BA2) >> 7, row = bowser ? 10 : 3, i;
    u32 pose = V(0x1BA2) & 0x7F, width = bowser ? 8 : 4, from = pose << 4, to = TILES, at = 0, time;
    set_word(0x3A, rom_word(middle, 0) + camera_x - sprite_x(n));
    set_word(0x3C, rom_word(middle, 2) + camera_y - sprite_y(n));
    time = bowser ? 2100 : 1644;
    if (bowser) {
        u32 k = 2 * (V(0x1428) & 3);
        set_word(TILES + 1, rom_word(TABLE(SetMode7CenterFromSprite_7EC681Table), k));
        set_word(TILES + 3, rom_word(TABLE(SetMode7CenterFromSprite_7EC683Table), k));
        set_word(TILES + 5, rom_word(TABLE(SetMode7CenterFromSprite_7EC685Table), k));
        to += 8;
        from = pose < 0x2C ? 0x380 : 0x388;
    }
    for (; row >= 0; row--) {
        if (row == 9) from = rom_word(TABLE(SetMode7CenterFromSprite_Table_2), 2 * (V(0x1427) & 3));
        else if (row == 7) from = 0x360;
        else if (row == 3) from = pose << 4;
        at = flipped ? from + width : from;
        for (i = (int)width; i--; ) V(to++) = flipped ? tiles[--at] ^ 1 : tiles[at++];
        from += width;
        time += 500 + width * (flipped ? 276 : 230);
    }
    last_y = (flipped ? at - 1 : at) & 255;
    set_word(0, width - 1);
    set_word(2, 0);
    scratch(4) = 0xFF;
    set_word(6, to - TILES);
    return time;
}

/* ---------------------------------------------------------------- the floor of Bowser's room */
static void draw_floor(void)
{
    u32 k, i, late = V(0x190D), y = ((EUROPE ? 0xD0 : 0xC0) - V(0x1C)) & 0xff, x = 0, look = 0x0D | sprite_priority;
    const u8 *at_x = TABLE(DrawFloorRowOAM_OAMTable), *at_y = TABLE(DrawFloorRowOAM_OAMTable_2);
    u32 list = late ? 0x0300 : 0x0200, sizes = late ? 0x0460 : 0x0420;
    scratch(0x0F) = (u8)late;
    for (k = late ? 0x90 : 0xBC, i = late ? 16 : 17; i--; k += 4) {
        oam_y(k) = (u8)y;
        oam_x(k) = (u8)(x - V(0x1A));
        x = (oam_x(k) + 0x10) & 0xff;
        oam_tile(k) = 8;
        oam_look(k) = (u8)look;
        oam_size(k >> 2) = 2;
    }
    scratch(1) = (u8)x;
    for (k = late ? 0x50 : 0x14, i = 16; i--; k += 4) {
        V(list + k) = at_x[i] - V(0x1A);
        V(list + 1 + k) = at_y[i] - V(0x1C);
        V(list + 2 + k) = i < 6 ? 3 : 8;
        V(list + 3 + k) = (u8)look;
        V(sizes + (k >> 2)) = 2;
    }
    last_y = k;
}

/* ---------------------------------------------------------------- the turning platform */
#define turned_x             word(0x14B0)       /* its middle */
#define turned_y             word(0x14B2)

static void find_sine(void)
{
    const u8 *sine = TABLE(SineTable);
    u32 cosine = angle + 0x80;
    V(0x1866) = V(0x37);
    set_word(0x14C2, rom_word(sine, 2 * (angle & 0xff)));
    set_word(0, cosine);
    set_word(0x14C5, rom_word(sine, 2 * (cosine & 0xff)));
    V(0x1867) = scratch(1);
}

static void distance_to_middle(void)
{
    set_word(0x14B0, middle_x);
    set_word(0x14B2, middle_y);
    set_word(0x14BC, word(0x14B4) - turned_x);
    set_word(0x14BF, word(0x14B6) - turned_y);
}

/* Is there floor at the point $14B4, $14B6 of the screen? */
static int floor_at_point(void)
{
    if (V(0x14B5) | V(0x14B7)) return 0;
    distance_to_middle();
    find_sine();
    smw_turn_point();
    scratch(0) = V(0x14BA) & 0xF0;
    last_y = scratch(0) | V(0x14B8) >> 4;
    set_a(&cpu, V(0x0AF6 + last_y));
    return V(0x0AF6 + last_y) >= 0x15;
}

/* ---------------------------------------------------------------- Koopa's kids */
/* The same point with the room turned the other way: does the kid stand on the platform? */
static u32 kid_on_platform(u32 n)
{
    set_word(0x14B4, sprite_x(n) + 8);
    set_word(0x14B6, sprite_y(n) + 0x2F);
    set_word(0x36, (0x200 - angle) & 0x1FF);
    u32 time = V(0x14B5) | V(0x14B7) ? 1000 : 12574;
    cpu.CF = (u32)floor_at_point();
    set_word(0x36, (0x200 - angle) & 0x1FF);
    return time;
}

/* A kid on the tilting platform against the player and his fireballs, and does it fall off the end? */
static u32 kid_and_player(u32 n)
{
    u32 k, x, y;
    if (player_action || sprite_misc_160E(n)) return 150;
    if (sprite_x_low(n) < 0x20 || sprite_x_low(n) >= 0xD8) {
        sprite_x_low(n) = V(0x14B8);
        sprite_y_low(n) = V(0x14BA);
        sprite_misc_160E(n)++;
    }
    scratch(0) = V(0x14B8) - 8;
    scratch(1) = V(0x14BA) + 0x60;
    scratch(2) = 0x0F;
    scratch(3) = 0x0C;
    scratch(8) = scratch(9) = 0;
    scratch(4) = V(0x7E) + 2;
    scratch(5) = V(0x80) + 0x10;
    scratch(6) = 0x0C;
    scratch(7) = 0x0E;
    scratch(0x0A) = scratch(0x0B) = 0;
    if (smw_boxes_touch()) {
        if (sprite_timer_1558(n)) return 2100;
        sprite_timer_1558(n) = 8;
        if (!player_in_air) {
            far_sprite_code(AT_SMW_HurtPlayer, n);
            return 2200;
        }
        V(0x1DFC) = 0x28;
        smw_bounce_off();
        x = sprite_x_low(n);
        y = sprite_y_low(n);
        sprite_x_low(n) = V(0x14B8) - 8;
        sprite_y_low(n) = V(0x14BA) - 0x10;
        sprite_off_x(n) = 0;
        smw_hit_star_at_player(n);
        sprite_y_low(n) = (u8)y;
        sprite_x_low(n) = (u8)x;
        if (!sprite_untouchable(n)) sprite_untouchable(n) = 0x18;
        return 3500;
    }
    for (k = 10; k > 7; k--) {
        V(0x1695) = (u8)k;
        if (V(0x170B + k) != 5) continue;
        scratch(4) = V(0x171F + k) - V(0x1A);
        scratch(5) = V(0x1715 + k) - V(0x1C);
        scratch(0x0A) = scratch(0x0B) = 0;
        scratch(6) = scratch(7) = 8;
        if (!smw_boxes_touch()) continue;
        V(0x170B + k) = 1;
        V(0x176F + k) = 0x0F;
        V(0x1DF9) = 1;
        sprite_untouchable(n) = 0x10;
    }
    last_y = 7;
    return 2052;
}

/* ---------------------------------------------------------------- lightning and fading colours */
#define colours_end          V(0x0681)          /* the list of colours to send at the next blank */
static void flash_background(void)
{
    u32 k = colours_end, step, lightning = V(0x1FFB);
    const u8 *from = TABLE(SprA0_UpdateBGFlash_0686Table) + TABLE(SprA0_UpdateBGFlash_Index)[V(0x1429)];
    V(0x0682 + k) = 0x10;
    V(0x0683 + k) = 0;
    set_word(0x0684 + k, 0);
    if (!lightning && V(0x190D))
        set_word(0x0684 + k, word(0x0701));
    else {
        if (!lightning && V(0x14) & 1 && !--V(0x1FFC)) {
            step = TABLE(ProcessOWSprites)[V(0x14) >> 1] & 7;   /* code as random numbers */
            V(0x1FFC) = TABLE(SprA0_UpdateBGFlash_1FFCTable)[step];
            V(0x1FFB) = lightning = TABLE(SprA0_UpdateBGFlash_1FFBTable)[step];
            V(0x1FFD) = 8;
            V(0x1DFC) = 0x18;
            step = 1;
        } else
            step = lightning;
        if (step) {
            if (--V(0x1FFD) & 0x80) {
                V(0x1FFB)--;
                V(0x1FFD) = 4;
            }
            set_word(0x0684 + k, rom_word(TABLE(SprA0_UpdateBGFlash_0684Table), 2 * (lightning & 0x7f)));
        }
    }
    for (step = 0; step < 14; step++) V(0x0686 + k + step) = from[step];
    scratch(0) = 0;
    last_y = (k + 14) & 0xff;
    V(0x0686 + last_y) = 0;
    colours_end = (u8)(last_y + 4);
}

/* The room darkens or lightens: 16 bytes of colours. */
static void fade_colours(void)
{
    u32 k = colours_end, step = V(0x190B);
    const u8 *from = TABLE(FadePalettes190B);
    V(0x40) = step >= 8 ? 0x24 : 0x34;
    if (step >= 8) step--;
    for (u32 i = 0; i < 16; i++) V(0x0684 + ((k + i) & 0xff)) = from[(step << 4 & 0xff) + i];
    scratch(0) = 0x10;
    V(0x0682 + k) = 0x10;
    V(0x0683 + k) = 0xF0;
    V(0x0694 + k) = 0;
    colours_end = (u8)(k + 0x12);
    last_y = (k + 0x10) & 0xff;
    cpu.X = this_sprite;
}

static void draw_koopa_kid(u32 n)
{
    const u8 *at_x = cart_table(0x31FDF3), *at_y = at_x + 0x60, *tiles = at_x + 0x90, *third_tiles = at_x + 0xC0;
    const u8 *sizes = at_x + 0xC3, *looks = at_x + 0xC4;
    u32 kind = sprite_state(n), flip = sprite_direction(n) & 1 ? 0 : 0x40, first = sprite_frame(n) << 2 & 0xff;
    u32 k = sprite_oam(n), i;
    scratch(0x0D) = looks[kind];
    scratch(5) = (u8)kind;
    scratch(2) = (u8)flip;
    scratch(3) = (u8)first;
    for (i = 4; i--; k = (k + 4) & 0xff) {
        u32 piece = (first + i) & 0xff, tile = tiles[piece];
        oam_x(k) = V(0x14B8) - 8 + at_x[flip ? (piece + 0x30) & 0xff : piece];
        oam_y(k) = V(0x14BA) + 0x60 + at_y[piece];
        if (kind == 3 && tile < 5) tile = third_tiles[tile >> 1];
        oam_tile(k) = (u8)tile;
        oam_look(k) = (tile < 0x4A ? looks[kind] : 0x35) | (u8)flip;
        oam_size(k >> 2) = sizes[piece & 3];
    }
    smw_finish_drawing(n, 0xFF, 3);
}

/* ---------------------------------------------------------------- Reznor */
/* Four of them on a wheel, slots 4 to 7.  The last one looks after the wheel and the bridge. */

/* Returns 1 when the fight is over. */
static int run_wheel(u32 n)
{
    u32 k;
    far_sprite_code(AT_SMW_ReznorBreakBridge, n);
    set_word(0x2A, 0x80);
    set_sprite_x(0, 0xC0);                      /* the wheel itself is part of the background */
    set_sprite_y(0, 0xB2);
    V(0x1BA2) = 0x2C;
    spend_time(&cpu, show_boss_in_background(0));
    set_word(0x36, (angle + 1) & 0x1FF);
    if (sprite_timer_163E(n) == 1) {
        V(0x13C6)--;
        V(0x1493) = 0xFF;
        V(0x1DFB) = 0x0B;
        return 1;
    }
    if (!sprite_timer_163E(n) && V(0x1520) + V(0x1521) + V(0x1522) + V(0x1523) == 4) {
        sprite_timer_163E(n) = 0x90;
        far_sprite_code(AT_SMW_PuffAllSpritesExceptBosses, n);
        for (k = 0; k < 8; k++) V(0x170B + k) = 0;
    }
    return 0;
}


static void move_reznor(u32 n)
{
    const u8 *low = TABLE(SprMain_A9_Temp00Table), *high = TABLE(SprMain_A9_Temp01Table);
    u32 at = (angle + (low[n & 3] | (u32)high[n & 3] << 8)) & 0x1FF, x = sprite_x_low(n), y, carry;
    at = (at ^ 0x1FF) + 1;
    smw_on_a_circle(at, 56);
    scratch(0) = scratch(4) & 0x80 ? 0xFF : 0;
    set_sprite_x(n, middle_x + (u32)(s8)scratch(4) + 0x40);
    sprite_misc_1528(n) = (u8)(sprite_x_low(n) - x);
    scratch(1) = scratch(6) & 0x80 ? 0xFF : 0;
    carry = (V(0x2C) + scratch(6)) >> 8;        /* the original counts it twice */
    y = middle_y + (u32)(s8)scratch(6) + 0x20;
    sprite_y_low(n) = (u8)(y + carry);
    y = ((V(0x2C) + scratch(6)) & 0xff) + 0x20 + carry;
    sprite_y_high(n) = (u8)(V(0x2D) + (y >> 8) + scratch(1) + carry);
}

static void face_and_touch(u32 n)
{
    u32 above, side;
    if (!sprite_turning(n) && !++sprite_misc_1570(n)) sprite_timer_1558(n) = 0x40;
    if (!(((n << 4) + V(0x14)) & 0x3F) && !(sprite_timer_1558(n) | sprite_turning(n))) {
        smw_side_of_player(player_x - sprite_x(n), 0x0F);
        side = last_y;
        if (sprite_direction(n) != side) sprite_turning(n) = 0x0A;
        sprite_direction(n) = (u8)side;
    }
    if (sprite_untouchable(n) || !smw_touches_player(n)) return;
    sprite_untouchable(n) = 8;
    above = (V(0x96) - sprite_y_low(n)) & 0xff;
    if ((above - 0xED) & 0x80) far_sprite_code(AT_SMW_HurtPlayer, n);
    else if ((above - 0xF2) & 0x80 || !(player_y_speed & 0x80)) {
        smw_side_of_player(player_x - sprite_x(n), 0x0F);
        player_x_speed = TABLE(SprMain_A9_PlayerXSpeedTable)[last_y];
    } else {                                    /* hit from below: he falls off his platform */
        sprite_traits_2(n) = 0x29;
        sprite_no_sprites(n) = 0x0F;
        player_y_speed = 0x10;
        sound_1 = 1;
    }
}

/* From here on the platform is empty; a sprite of its own falls down. */
static void fall_off(u32 n)
{
    u32 other;
    sound_1 = 3;
    sprite_timer_1558(n) = 0;
    sprite_misc_151C(n)++;
    far_sprite_code(AT_SMW_FindFreeSpriteSlot, n);
    other = cpu.Y;
    if (cpu.N) return;
    sprite_status(other) = FALLS_DEAD;
    sprite_id(other) = 0xA9;
    set_sprite_x(other, sprite_x(n));
    set_sprite_y(other, sprite_y(n));
    far_sprite_code(AT_SMW_InitSpriteSlot, other);
    sprite_y_speed(other) = 0xC0;
}

static void draw_reznor(u32 n)
{
    u32 side = sprite_direction(n);
    sprite_frame(n) = 0;
    last_y = sprite_turning(n);
    if (sprite_turning(n)) {
        if (sprite_turning(n) >= 5) sprite_direction(n) = (u8)side ^ 1;
        sprite_frame(n) = 2;
    }
    if (sprite_timer_1558(n)) {
        if (sprite_timer_1558(n) == 0x20) sprite_code(AT_SMW_SprA9_ShootExtSpr02, n);
        sprite_frame(n) = 1;
    }
    smw_draw_wheel_rider(n);
    sprite_direction(n) = (u8)side;
    if (!(frozen | sprite_misc_151C(n)) && sprite_no_sprites(n) == 0x0C) fall_off(n);
}

static void reznor(u32 n)
{
    V(0x140F)++;
    if (!frozen) {
        if (n == 7 && run_wheel(n)) return;
        if (sprite_status(n) == NORMAL) {
            move_reznor(n);
            if (sprite_misc_151C(n)) far_sprite_code(AT_SMW_SprSolidTopInteract_Long, n);
            else face_and_touch(n);
        }
    }
    draw_reznor(n);
}

/* ================================================================ glue */
ROUTINE(SMW_CalcMode7Matrix, RTS, 0) { spend_time(c, turn_background()); return DONE; }
ROUTINE(SMW_SetMode7CenterFromSprite, RTL, 0) { spend_time(c, show_boss_in_background(c->X)); return DONE; }
ROUTINE(SMW_DrawFloorRowOAM, RTS, 21302) { draw_floor(); return DONE; }
ROUTINE(SMW_GetSinCosFromAngle36, RTS, 662) { find_sine(); return DONE; }
ROUTINE(SMW_OffsetFromMode7Centre, RTS, 498) { distance_to_middle(); return DONE; }
ROUTINE(SMW_CheckTileAt14B4, RTL, 0)
{
    if (!(V(0x14B5) | V(0x14B7))) spend_time(c, 11824);
    c->CF = (u32)floor_at_point();
    return DONE;
}
ROUTINE(SMW_KoopaKidSetPlatformCenter, RTS, 0) { spend_time(c, kid_on_platform(c->X)); return DONE; }
ROUTINE(SMW_KoopaKidCheckPlatformEdge, RTS, 0) { spend_time(c, kid_and_player(c->X)); return DONE; }
ROUTINE(SMW_SprA0_UpdateBGFlash, RTL, 3079) { flash_background(); return DONE; }
ROUTINE(SMW_QueuePalette190B, RTL, 3918) { fade_colours(); return DONE; }
ROUTINE(SMW_DrawKoopaKid, RTS, 11677) { draw_koopa_kid(c->X); return DONE; }
ROUTINE(SMW_SprMain_A9, RTS, 0)
{
    u32 n = c->X, time = sprite_misc_151C(n) ? 6674 : 18158;
    if (!frozen) time += n == 7 ? 6463 : sprite_misc_151C(n) ? 2726 : 3955;
    spend_time(c, time);
    reznor(n);
    return DONE;
}

/* Jumps through the table of addresses behind the call, with the number in A. */
ROUTINE(SMW_JumpEngine, RTL, 414)
{
    u32 table = (word(c->S + 1) | (u32)V(c->S + 3) << 16) + 1, to;
    scratch(3) = (u8)c->Y;
    to = smw_table_entry(table, reg_a(c));
    c->A = to & 0xffff;
    c->S += 3;
    return to;
}
/* The same with addresses of three bytes. */
ROUTINE(SMW_JumpEngineLong, RTL, 580)
{
    u32 table = word(c->S + 1) | (u32)V(c->S + 3) << 16, at = table + 1 + 3 * reg_a(c);
    set_word(0, rom8(at) | (u32)rom8(at + 1) << 8);
    scratch(2) = rom8(at + 2);
    scratch(3) = (u8)(table >> 8);
    scratch(4) = (u8)(table >> 16);
    scratch(5) = (u8)c->Y;
    c->A = word(1);
    c->S += 3;
    return word(0) | (u32)scratch(2) << 16;
}
