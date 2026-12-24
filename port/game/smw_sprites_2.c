/* Super Mario World: sprites in banks $32 and $33.  Each bank has its own copies of the helpers that smw_sprites.c and
 * smw_sprite_draw.c have for bank $31, with small differences. */
#include "smw_player.h"

/* ---------------------------------------------------------------- helpers */

/* Like smw_find_on_screen: position on the screen into $00 and $01, 0 if the sprite is too far away.
 * rows: heights of the two rows of tiles, then their bits. */
static int find_by_rows(u32 n, const u8 *rows)
{
    u32 dx = sprite_x(n) - camera_x, y = sprite_y(n), off_y = 0;
    sprite_off_x(n) = (dx & 0xff00) != 0;
    sprite_far_off(n) = ((dx + 0x40) & 0xffff) >= 0x180;
    if (!sprite_far_off(n)) {
        last_y = sprite_oam(n);
        scratch(0) = (u8)dx;
        scratch(1) = (u8)(y - camera_y);
        if (sprite_traits_2(n) & 0x20 && (y + rows[1] - camera_y) & 0xff00) off_y = rows[3];
        if ((y + rows[0] - camera_y) & 0xff00) off_y |= rows[2];
    }
    sprite_off_y(n) = (u8)off_y;
    return !sprite_far_off(n);
}
int smw_find_on_screen_32(u32 n) { return find_by_rows(n, TABLE(SprGetDrawInfo_B32_Table)); }
int smw_find_on_screen_33(u32 n) { return find_by_rows(n, TABLE(SprGetDrawInfo_B33_Table)); }

/* Adds the speed, vertical for slot n and horizontal for n + 12. */
void smw_move_32(u32 n)
{
    int step = ((s8)sprite_y_speed(n) * 16 + sprite_y_part(n)) >> 8;
    sprite_y_part(n) += (u8)(sprite_y_speed(n) << 4);
    set_sprite_y(n, sprite_y(n) + (u32)step);
    last_y = sprite_y_speed(n) & 0x80 ? 0xFF : 0;
    V(0x1491) = (u8)step;
}

/* The same for the ten extended sprites (fireballs and so on). */
void smw_move_extended(u32 n)
{
    u32 speed = V(0x173D + n), y = (V(0x1715 + n) | (u32)V(0x1729 + n) << 8) + (u32)(((s8)speed * 16 + V(0x1751 + n)) >> 8);
    V(0x1751 + n) += (u8)(speed << 4);
    V(0x1715 + n) = (u8)y;
    V(0x1729 + n) = (u8)(y >> 8);
    last_y = speed & 0x80 ? 0xFF : 0;
}

static void erase(u32 n)
{
    if (sprite_status(n) >= NORMAL) {
        last_y = sprite_list_index(n);
        if (last_y != 0xFF) V(0x1938 + last_y) = 0;
    }
    sprite_status(n) = FREE;
}

/* Erases a sprite that is far from the screen.  range: 0, 2, 4 or 6, how far; limits: a table of distances. */
static void leave_if_far(u32 n, u32 range, const u8 *limits, int bank_32)
{
    u32 which, distance;
    if (!(sprite_off_x(n) | sprite_off_y(n))) return;
    if (!(layer_flags & 1)) {
        if (!(bank_32 && range == 4)) {
            if ((s8)(((sprite_y(n) + 0x50) >> 8 & 0xff) - 2) >= 0) { erase(n); return; }
            if (sprite_traits_4(n) & 4) return;
        }
        which = (frame & 1) | range;
        scratch(1) = (u8)(which >> 1);
        distance = camera_x + (limits[4 + which] | limits[12 + which] << 8) - sprite_x(n);
    } else {
        if (sprite_traits_4(n) & 4 || frame & 1) return;
        which = frame >> 1 & 1;
        scratch(1) = (u8)which;
        distance = camera_y + (limits[which] | limits[2 + which] << 8) - sprite_y(n);
    }
    last_y = which;
    distance = (distance >> 8 & 0xff) ^ (which & 1) << 7;
    scratch(0) = (u8)distance;
    if (distance & 0x80) erase(n);
}

void smw_leave_32(u32 n, u32 range)
{
    scratch(3) = (u8)range;
    leave_if_far(n, range, TABLE(SprEraseIfOffscreen_B32_Table), 1);
}
void smw_leave_33(u32 n, u32 range)
{
    scratch(3) = (u8)range;
    leave_if_far(n, range, TABLE(SprEraseIfOffscreen_B33_Table), 0);
}

/* On which side of the sprite the player is: 0 right or below, 1 left or above.  Leaves the distance at `to`. */
void smw_side_of_player(u32 distance, u32 to)
{
    scratch(to) = (u8)distance;
    last_y = distance >> 15 & 1;
    cpu.CF = !(distance >> 16);
}

/* Four small tiles that make a sprite.  up: how far down, pose: which way they are turned. */
void smw_draw_four_tiles(u32 n, u32 pose, u32 down)
{
    const u8 *tiles = cart_table(AT_SMW_SprDrawFour8x8Tiles - 0x170), *first = tiles + 0xFC, *places = tiles + 0x150;
    scratch(5) = (u8)pose;
    scratch(0x0F) = (u8)down;
    if (!smw_find_on_screen(n)) return;
    u32 k = sprite_oam(n), i, tile = (sprite_frame(n) << 2 & 0xff) + (sprite_frame(n) >> 6 & 1) + first[sprite_id(n)];
    scratch(1) += (u8)down;
    scratch(2) = (u8)tile;
    scratch(3) = sprite_look(n) | sprite_priority;
    for (i = 4; i--; k = (k + 4) & 0xff) {
        oam_x(k) = scratch(0) + places[i];
        oam_y(k) = scratch(1) + places[4 + i];
        oam_tile(k) = tiles[(tile + i) & 0xff];
        oam_look(k) = places[8 + (((pose << 2 & 0xff) + (pose >> 6 & 1) + i) & 0xff)] | scratch(3);
    }
    scratch(4) = 0xFF;
    smw_finish_drawing(n, 0, 3);
}

/* ---------------------------------------------------------------- ball and chain, turning platforms */

/* value (a sine * 256) times radius, rounded, and with a sign. */
static u32 scaled(u32 value, u32 radius, int negative)
{
    u32 result = value >> 8 ? radius : ((value & 0xff) * radius + 0x80) >> 8;
    return (negative ? -result : result) & 0xff;
}

/* distance * 32 / radius, signed. */
static u32 along_the_chain(u32 distance, u32 radius)
{
    u32 size = distance & 0x80 ? -distance & 0xff : distance & 0xff, by = radius >> 1;
    u32 part = by ? (size << 8) / by & 0xffff : 0xffff;
    scratch(0x0E) = (u8)(part << 4);
    part = part >> 4 & 0xff;
    return distance & 0x80 ? -part & 0xff : part;
}

static void draw_ball_or_platform(u32 n, int ball)
{
    const u8 *x = ball ? TABLE(Spr9E_Draw_OAMTable) : TABLE(Spr9E_DrawAlt_OAMTable), *tiles = x + 4;
    if (!smw_find_on_screen_32(n)) return;
    u32 k = last_y;
    for (int i = 3; i >= 0; i--, k = (k + 4) & 0xff) {
        oam_x(k) = scratch(0) + x[i];
        oam_y(k) = scratch(1) + (ball ? tiles[i] : 0);
        oam_tile(k) = ball ? TABLE(WaitForDivider_B32)[i] : tiles[i];           /* code that is used as tile numbers */
        oam_look(k) = ball ? tiles[4 + i] : 0x33;
    }
    last_y = k;
}

static u32 halved(u32 v) { return (v >> 1 | (v & 0x80)) & 0xff; }

static void turning_sprite(u32 n)
{
    enum { ANGLE = 0x1602, ANGLE_HIGH = 0x151C, STANDS = 0x160E };
    u32 angle, x = sprite_x(n), y = sprite_y(n), radius = sprite_misc_187B(n), dx, dy, k, tile, i;
    int ball = sprite_id(n) == 0x9E;

    leave_if_far(n, scratch(3) = 6, TABLE(SprEraseIfOffscreen_B32_Table), 1);
    if (!frozen) {
        angle = (V(ANGLE + n) | (u32)V(ANGLE_HIGH + n) << 8) + (sprite_x_low(n) & 0x10 ? 2 : (u32)-2);
        V(ANGLE + n) = (u8)angle;
        V(ANGLE_HIGH + n) = angle >> 8 & 1;
    }
    angle = V(ANGLE + n) | (u32)V(ANGLE_HIGH + n) << 8;
    dx = rom_word(TABLE(SineTable), (angle & 0xff) * 2);
    dy = rom_word(TABLE(SineTable), ((angle + 0x80) & 0xff) * 2);
    set_word(0x02, (angle + 0x80) & 0xff);
    set_word(0x04, dx);
    set_word(0x06, dy);
    scratch(4) = (u8)(dx = scaled(dx, radius, angle & 0x100));
    scratch(6) = (u8)(dy = scaled(dy, radius, (angle + 0x80) & 0x100));
    scratch(0) = dx & 0x80 ? 0xFF : 0;
    scratch(1) = dy & 0x80 ? 0xFF : 0;
    set_sprite_x(n, x + (u32)(s8)dx);
    set_sprite_y(n, y + (u32)(s8)dy);
    sprite_misc_1528(n) = sprite_x_low(n) - sprite_misc_1534(n);                /* carries along what stands on it */
    sprite_misc_1534(n) = sprite_x_low(n);

    last_y = V(0x0F86 + n);
    if (ball) {
        far_sprite_code(AT_SMW_SprMarioInteract_Long, n);
        draw_ball_or_platform(n, 1);
    } else {
        far_sprite_code(AT_SMW_SprSolidTopInteract_Long, n);
        if (cpu.CF) {
            V(STANDS + n) = V(0x1471) = 3;
            if (!riding_yoshi) {
                smw_draw_player();
                V(0x78) = 0xFF;                                                 /* the usual picture is not shown */
            }
        } else if (V(STANDS + n)) {
            V(STANDS + n) = 0;
            smw_draw_player();
        }
        draw_ball_or_platform(n, 0);
    }
    set_sprite_x(n, x);
    set_sprite_y(n, y);

    /* The chain: one link 32 pixels from the middle, and one half as far. */
    x = x - camera_x;
    y = y - camera_y;
    dx = along_the_chain(scratch(0) - x, radius);
    scratch(0) = (u8)(dx + x);
    dy = along_the_chain(scratch(1) - y, radius);
    scratch(1) = (u8)(dy + y);
    if (sprite_far_off(n)) return;
    scratch(0x0A) = sprite_x_low(n);
    scratch(0x0B) = sprite_y_low(n);
    scratch(8) = (u8)(tile = ball ? 0xE8 : 0xA2);
    k = (sprite_oam(n) + 16) & 0xff;
    for (i = 0; i < 2; i++, k = (k + 4) & 0xff) {
        oam_x(k) = (u8)(dx + x);
        oam_y(k) = (u8)(dy + y);
        oam_tile(k) = (u8)tile;
        oam_look(k) = 0x33;
        dx = halved(dx);
        dy = halved(dy);
    }
    scratch(0) = (u8)(dx + x);
    scratch(1) = (u8)(dy + y);
    smw_finish_drawing(n, 2, 5);
}

/* ---------------------------------------------------------------- the caterpillar */

#define history              (word(0xD5) | ((u32)V(0xD7) << 16 & 0x10000))        /* where its head was: X, Y for 64 frames */

static void remember_position(u32 n)
{
    memmove(wram + history + 2, wram + history, 0x7E);
    wram[history] = sprite_x_low(n);
    wram[history + 1] = sprite_y_low(n);
}

static void draw_caterpillar(u32 n, int angry)
{
    const u8 *when = TABLE(Spr86_Draw_Index), *up = TABLE(Spr86_Draw_OAMTable), *tiles = up + 4;
    u32 k = (sprite_oam(n) + 4) & 0xff, head = sprite_oam(n), i, step, at, sides = sprite_state(n);
    u32 look = sprite_look(n) | sprite_priority;
    scratch(3) = sprite_misc_1570(n);
    scratch(7) = sprite_look(n);
    scratch(8) = sprite_misc_151C(n);
    for (i = 0; i < 5; i++, k = (k + 4) & 0xff) {
        scratch(5) = (u8)i;
        scratch(6) = (u8)(step = ((sprite_misc_1570(n) >> 3) + i) & 3);
        scratch(9) = (u8)(at = angry ? when[i] >> 1 & 0xFE : when[i]);
        oam_x(k) = wram[history + at] - V(0x1A);
        oam_y(k) = wram[history + at + 1] - V(0x1C) - up[step];
        oam_tile(k) = i ? tiles[step] : 0x8C;
        oam_look(k) = (u8)(look | (sides >> i & 1 ? 0 : 0x40));
        oam_size(k >> 2) = 2;
    }
    scratch(2) = (u8)(sides >> 5);
    /* A flower on its head, or anger. */
    oam_x(head) = oam_x(head + 4) + TABLE(Spr86_Draw_Table)[sprite_direction(n) + (angry ? 2 : 0)];
    oam_y(head) = oam_y(head + 4) - (angry ? 0 : 8);
    oam_tile(head) = angry ? 0x88 : 0x98;
    oam_look(head) = angry ? oam_look(head + 4) : (oam_look(head + 4) & 0xF1) | 0x0A;
    oam_size(head >> 2) = 0;
    smw_finish_drawing(n, 0xFF, 5);
}

/* Whether the player touches the part whose tile is k. */
static int touches_part(u32 k)
{
    int from = oam_x(k) - V(0x7E), down = oam_y(k) - V(0x80);
    if (((from + 0x0C + (from >= 0)) & 0xff) >= 0x18) return 0;
    /* The original goes on with the borrow of each subtraction. */
    down = (down & 0xff) - 0x10 - (down < 0);
    if (riding_yoshi) down = (down & 0xff) - 0x10 - (down < 0);
    return ((down + 0x0C) & 0xff) < 0x18;
}

static void touch_caterpillar(u32 n)
{
    u32 left = 5, k = sprite_oam(n);
    set_word(0x00, sprite_x(n));
    if (((sprite_x(n) - player_x + 0x50) & 0xffff) >= 0xA0 || sprite_status(n) != NORMAL) return;
    for (; left--; k = (k + 4) & 0xff) {
        scratch(0) = (u8)left;
        last_y = k;
        if (!touches_part(k + 4)) continue;
        if (star_time) {
            sprite_status(n) = FALLS_DEAD;
            sprite_y_speed(n) = 0xD0;
            if (++V(0x18D2) > 9) V(0x18D2) = 9;
            smw_give_points(n, V(0x18D2));
            last_y = V(0x18D2);
            if (last_y < 8) sound_1 = TABLE(Spr86_Draw_CheckMarioTile_Sound1DF9Table)[last_y];
            return;
        }
        if (sprite_untouchable(n) | V(0x81)) continue;
        sprite_untouchable(n) = 8;
        if (!V(0x1697) && (player_y_speed - 8) & 0x80) {
            far_sprite_code(AT_SMW_HurtPlayer, n);
            return;
        }
        sound_1 = 3;
        smw_bounce_off();
        if (sprite_misc_151C(n) | sprite_on_tongue(n)) return;
        smw_hit_star_at_player(n);
        smw_give_points(n, V(0x1697)++);
        sprite_timer(n) = 0x40;
        sprite_misc_151C(n)++;
        sprite_code(AT_SMW_Spr86_SpawnExtSpr0E, n);
        return;
    }
    scratch(0) = 0xFF;
    last_y = k;
}

/* ---------------------------------------------------------------- the four on a wheel */

static void draw_fire_breath(u32 n)
{
    sprite_oam(n) += 16;
    if (!smw_find_on_screen_33(n)) return;
    u32 k = last_y, up = TABLE(SprA9_DrawExtraTiles_Temp02Table)[sprite_no_sprites(n) >> 1];
    scratch(2) = (u8)up;
    oam_x(k + 4) = scratch(0);
    oam_x(k) = scratch(0) - 16;
    oam_y(k) = oam_y(k + 4) = (u8)(scratch(1) - up);
    oam_tile(k) = oam_tile(k + 4) = 0x4E;
    oam_look(k) = 0x33;
    oam_look(k + 4) = 0x73;
    smw_finish_drawing(n, 2, 1);
}

void smw_draw_wheel_rider(u32 n)
{
    const u8 *x = TABLE(SprA9_Draw_OAMTable), *y = TABLE(SprA9_Draw_OAMTable_2), *tiles = TABLE(SprA9_Draw_OAMTable_3);
    const u8 *looks = TABLE(SprA9_Draw_Table);
    if (!sprite_misc_151C(n)) {
        if (!smw_find_on_screen_33(n)) return;
        u32 pose = sprite_frame(n) << 2 & 0xff, side = sprite_direction(n) << 2 & 0xff, k = last_y;
        scratch(3) = (u8)pose;
        scratch(2) = (u8)side;
        for (u32 i = 4; i--; k = (k + 4) & 0xff) {
            oam_x(k) = scratch(0) + x[pose < 8 ? i | side : i];
            oam_y(k) = scratch(1) + y[i];
            oam_tile(k) = tiles[i | pose];
            oam_look(k) = looks[i | pose] ^ ((i | pose) < 8 && !side ? 0x40 : 0);
        }
        smw_finish_drawing(n, 2, 3);
        if (sprite_status(n) == FALLS_DEAD) return;
    }
    draw_fire_breath(n);
}

/* ---------------------------------------------------------------- the background of a boss's room */

/* It is made of sprites, which move with a quarter or half of the speed: in one kind of room 30 tiles, else 57. */
static void draw_boss_room(void)
{
    enum { FIRST = 0x020C };                    /* the list of sprites that this begins with, 4 bytes each */
    const u8 *at_x = TABLE(DrawBossRoomBgSprites_Tile_OAMTable), *at_y = TABLE(DrawBossRoomBgSprites_Tile_OAMTable_2);
    const u8 *tiles = TABLE(DrawBossRoomBgSprites_Tile_OAMTable_3);
    int second = V(0x1884) == 1;
    u32 k, i, extra = 0x164, table = second ? 0x39 : 0, x, y, down = halved(V(0x1888));

    scratch(5) = -V(0x1A);
    scratch(6) = (u8)-(camera_x >> 1);
    V(0x188D) = (u8)-(camera_x >> 2);
    for (k = extra; k < 0x18C; k += 4) V(FIRST + 1 + k) = 0xF0;
    set_word(0x0C, table);
    scratch(7) = (u8)down;
    k = second ? 0xFC : 0xE0;
    for (i = second ? 0x1E : 0x39; i--; k -= 4) {
        x = (scratch(6) + at_x[table + i]) & 0xff;
        y = (at_y[table + i] - 1 - down) & 0xff;
        V(FIRST + k) = (u8)x;
        V(FIRST + 1 + k) = (u8)y;
        if (!V(0x188C)) {
            V(FIRST + 2 + k) = tiles[table + i];
            V(FIRST + 3 + k) = 0x0D;
        }
        V(0x0423 + (k >> 2)) = 2;
        if (x < 0xF0 || second) continue;
        memcpy(&V(FIRST + extra), &V(FIRST + k), 4);                            /* half of it at the other side */
        V(0x0423 + (extra >> 2)) = 3;
        extra += 4;
    }
    set_word(0x0A, table);
    scratch(0) = 0;
    scratch(1) = 0;
    scratch(2) = (u8)x;
    set_word(0x03, extra);
    V(0x188C) = 1;
    if (second) {
        for (k = 0x02BF; k <= 0x02D3; k += 4) V(k) = 0xCD;
    } else if (!(game_frame & 3)) {                                             /* candle flames */
        for (i = 0; i < 4; i++) {
            k = TABLE(DrawBossRoomBgSprites_Tile_Index)[i];
            if (!(smw_random_number() & 1)) V(FIRST + 2 + k) ^= 2;
            V(FIRST + 3 + k) = 9;
        }
        scratch(0) = 4;
    }
}

/* The moving floor of a room that can turn: a row of 20 tiles. */
static void draw_moving_floor(void)
{
    const u8 *shift = TABLE(DrawFloorRowMode7_Index), *tiles = TABLE(DrawFloorRowMode7_OAMTable);
    if (!frozen) call_near(&cpu, AT_SMW_UpdateFloorRowAnim);
    for (u32 i = 0, k = 0xB0; i < 20; i++, k = (k + 4) & 0xff) {
        oam_x(k) = (u8)(i * 16);
        oam_y(k) = 0xC4;
        oam_look(k) = sprite_priority | 9;
        oam_tile(k) = tiles[((game_frame >> 3) + shift[19 - i]) & 3];
        oam_size(k >> 2) = 2;
    }
    scratch(0) = 0x40;
    scratch(2) = 0;
}

/* ---------------------------------------------------------------- rooms that turn */

/* Multiplies a distance ($14BC, $14BF) with the cosine or sine ($14C5, $14C2).  As in the original,
 * the halves of a negative product are negated one by one. */
static void turned(u32 distance, u32 factor, u32 sign, u32 to)
{
    u32 low, high;
    set_word(0x02, word(factor));
    set_word(0x00, word(distance));
    smw_multiply();
    low = word(0x04);
    high = word(0x06);
    if (V(sign) & 1) { low = -low; high = -high; }
    set_word(to, low);
    set_word(to + 2, high);
}

/* Turns the point at $14BC, $14BF around the middle at $14B0, $14B2, to $14B8, $14BA. */
void smw_turn_point(void)
{
    enum { X = 0x14BC, Y = 0x14BF, SINE = 0x14C2, COSINE = 0x14C5, SINE_SIGN = 0x1866, COSINE_SIGN = 0x1867 };
    u32 low;
    turned(X, COSINE, COSINE_SIGN, 0x08);
    turned(Y, SINE, SINE_SIGN, 0x04);
    low = word(0x04) + word(0x08);
    set_word(0x04, low);
    set_word(0x06, word(0x06) + word(0x0A) + (low >> 16));
    set_word(0x14B8, word(0x14B0) + word(0x05));
    turned(Y, COSINE, COSINE_SIGN, 0x08);
    turned(X, SINE, SINE_SIGN, 0x04);
    low = word(0x04) - word(0x08);
    set_word(0x04, low);
    set_word(0x06, word(0x06) - word(0x0A) - (low >> 31));
    set_word(0x14BA, word(0x14B2) - word(0x05));
}

/* ================================================================ glue */
ROUTINE(SMW_DrawFloorRowMode7, RTL, 15200) { draw_moving_floor(); return DONE; }
ROUTINE(SMW_MulCosByRadius, RTS, 10100) { smw_turn_point(); return DONE; }
ROUTINE(SMW_SprGetDrawInfo_B32, RTS, 1590)
{
    if (!smw_find_on_screen_32(c->X)) c->S += 2;    /* back to the caller's caller */
    return DONE;
}
ROUTINE(SMW_SprGetDrawInfo_B33, RTS, 1590)
{
    if (!smw_find_on_screen_33(c->X)) c->S += 2;
    return DONE;
}
ROUTINE(SMW_SprApplyYSpeed_B32, RTS, 700) { smw_move_32(c->X); set_a(c, V(0x1491)); return DONE; }
ROUTINE(SMW_SprApplyXSpeed_B32, RTS, 885) { smw_move_32(c->X + SPRITES); set_a(c, V(0x1491)); c->X = this_sprite; return DONE; }
ROUTINE(SMW_ExtSprApplyYSpeed, RTS, 570) { smw_move_extended(c->X); return DONE; }
ROUTINE(SMW_ExtSprApplyXSpeed, RTS, 750) { smw_move_extended(c->X + 10); c->X = this_sprite; return DONE; }
ROUTINE(SMW_EraseSprite_B32, RTS, 200) { erase(c->X); return DONE; }

ROUTINE(SMW_SprEraseIfOffscreen_B32, RTS, 499) { smw_leave_32(c->X, 0); return DONE; }
ROUTINE(SMW_SprEraseIfOffscreenRange2_B32, RTS, 932) { smw_leave_32(c->X, 2); return DONE; }
ROUTINE(SMW_SprEraseIfOffscreenRange4_B32, RTS, 300) { smw_leave_32(c->X, 4); return DONE; }
ROUTINE(SMW_SprEraseIfOffscreenRange6_B32, RTS, 597) { smw_leave_32(c->X, 6); return DONE; }
ROUTINE(SMW_SprEraseIfOffscreen_B33, RTS, 384) { smw_leave_33(c->X, 0); return DONE; }
ROUTINE(SMW_SprEraseIfOffscreenRange6_B33, RTS, 400) { smw_leave_33(c->X, 6); return DONE; }

ROUTINE(SMW_SprGetMarioSideX_B32, RTS, 230) { smw_side_of_player(player_x - sprite_x(c->X), 0x0F); return DONE; }
ROUTINE(SMW_SprGetMarioSideX_B33, RTS, 230) { smw_side_of_player(player_x - sprite_x(c->X), 0x0F); return DONE; }
ROUTINE(SMW_SprGetMarioSideY_B32, RTS, 230) { smw_side_of_player(player_y - sprite_y(c->X), 0x0E); return DONE; }
ROUTINE(SMW_SprGetMarioSideY_B33, RTS, 230) { smw_side_of_player(player_y - sprite_y(c->X), 0x0F); return DONE; }

ROUTINE(SMW_SprDrawFour8x8TilesAY, RTS, 10900) { smw_draw_four_tiles(c->X, reg_a(c), c->Y & 255); return DONE; }
ROUTINE(SMW_Spr9E_MainA3, RTS, 21000) { turning_sprite(c->X); return DONE; }
ROUTINE(SMW_Spr86_ShiftHistory, RTS, 7116) { remember_position(c->X); return DONE; }
ROUTINE(SMW_Spr86_Draw, RTS, 20400)
{
    if (!smw_find_on_screen_32(c->X)) return DONE;
    draw_caterpillar(c->X, sprite_misc_151C(c->X) != 0);
    touch_caterpillar(c->X);
    return DONE;
}
ROUTINE(SMW_SprA9_Draw, RTS, 0)
{
    spend_time(c, sprite_misc_151C(c->X) ? 6133 : 17546);
    smw_draw_wheel_rider(c->X);
    return DONE;
}
ROUTINE(SMW_DrawBossRoomBgSprites, RTL, 0)
{
    spend_time(c, V(0x1884) == 1 ? 35300 : 68700);
    draw_boss_room();
    c->mx = 3;
    return AT_SMW_RunDroppingColumns_Long;
}
