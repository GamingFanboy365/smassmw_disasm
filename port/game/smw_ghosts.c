/* Super Mario World: ghosts (Boo, Big Boo, the block that is a ghost), the bonus game's blocks and the spotlight. */
#include "smw.h"

/* ---------------------------------------------------------------- standing on a sprite */
/* Returns 1 if the player stands on it; he then moves with it. */
int smw_stands_on(u32 n)
{
    u32 height, x;
    if (!smw_touches_player_often(n)) return 0;
    scratch(0) = sprite_y_low(n) - V(0x1C);
    if (((V(0x80) + 0x18 - scratch(0)) & 0x80) == 0) {          /* he is beside it or below */
        sprite_code(AT_SMW_SprSolidTopInteract_CheckSprTweak190F, n);
        return (int)cpu.CF;
    }
    if (player_y_speed & 0x80 || V(0x77) & 8) return 0;
    player_y_speed = 0x10;
    V(0x1471) = 1;
    last_y = riding_yoshi;
    height = riding_yoshi ? 0x2F : 0x1F;
    scratch(1) = (u8)height;
    set_word(0x96, sprite_y(n) - height);
    if (!(V(0x77) & 3)) {
        x = player_x + (u32)(s8)sprite_misc_1528(n);
        last_y = sprite_misc_1528(n) & 0x80 ? 0xFF : 0;
        set_word(0x94, x);
    }
    return 1;
}
/* How long that takes, before it runs. */
static u32 stand_time(u32 n)
{
    if (((player_x_now - sprite_x(n) + 0x50) & 0xff) >= 0xA0) return 600;
    return ((player_y_now - sprite_y(n) + 0x60) & 0xff) >= 0xC0 ? 1050 : 3700;
}

/* ---------------------------------------------------------------- ghosts */
enum { BIG = 0x28, SMALL = 0x37, BLOCK = 0xAF };        /* sprite numbers */
enum { FOLLOWS = 3 };                                   /* sprite_frame of a big one; smaller: it hides */

static void draw_big_ghost(u32 n)
{
    const u8 *at_x = TABLE(Boo_Draw_Table), *at_y = TABLE(Boo_Draw_OAMTable), *tiles = TABLE(Boo_Draw_OAMTable_2);
    const u8 *looks = TABLE(Boo_Draw_Table_2);
    u32 pose = sprite_frame(n), left = !(sprite_direction(n) & 1), k, i, t;
    if (!smw_find_on_screen_33(n)) return;
    u32 x = scratch(0), y = scratch(1), priority = sprite_priority;
    k = last_y;
    t = pose * 20 & 0xff;
    scratch(6) = (u8)pose;
    scratch(3) = (u8)(pose << 2);
    scratch(4) = sprite_direction(n);
    scratch(5) = sprite_look(n);
    if (pose >= 3) at_y += 20;
    for (i = 0; i < 20; i++, t++, k = (k + 4) & 0xff) {
        oam_tile(k) = tiles[t];
        oam_look(k) = (u8)((looks[t] | sprite_look(n)) ^ (left ? 0x40 : 0)) | (u8)priority;
        oam_x(k) = (u8)(x + (left ? 0x28 - at_x[t] : at_x[t]));
        oam_y(k) = (u8)(y + at_y[i]);
    }
    scratch(2) = (u8)t;
    if (pose == 3 && sprite_timer_1558(n)) {            /* its eyes */
        k = sprite_oam(n);
        oam_y(k) = oam_y(k + 4) = oam_y(k) + 5;
    }
    smw_finish_drawing(n, 2, 19);
}

static void draw_ghost(u32 n)
{
    u32 wink = sprite_timer_1558(n);
    if (sprite_id(n) != SMALL) { draw_big_ghost(n); return; }
    sprite_frame(n) = !sprite_state(n) ? 0 : !wink ? 6 : (u8)((wink >> 2 & 1) + 2 + (wink >> 1 & 1));
    u32 bank = cpu.DB;
    cpu.DB = 0x310000;                                  /* that one looks at the data bank */
    smw_draw_one_tile(n, 0);
    cpu.DB = bank;
}
static u32 draw_time(u32 n)
{
    if (sprite_id(n) == SMALL) return 2870;
    return sprite_frame(n) >= 3 ? 48100 : sprite_direction(n) & 1 ? 50700 : 51700;
}

/* A block with eyes, solid while it stands almost still. */
static u32 ghost_block(u32 n)
{
    const u8 *tiles = cart_table(0x31FA37), *looks = tiles + 3;
    u32 speed = sprite_x_speed(n), pose = 0, k, time = 4100;
    if (speed & 0x80) speed = -speed & 0xff;
    if (speed < 8) {
        u32 traits_2 = sprite_traits_2(n), traits_4 = sprite_traits_4(n);
        sprite_traits_4(n) |= 0x80;
        sprite_traits_2(n) = 0x0C;
        time += 300 + stand_time(n);
        smw_stands_on(n);
        sprite_traits_4(n) = (u8)traits_4;
        sprite_traits_2(n) = (u8)traits_2;
        pose = speed >= 4 ? 1 : 2;
    } else if (sprite_status(n) == NORMAL) {
        time += 600;
        smw_touches_player(n);
    }
    sprite_frame(n) = (u8)pose;
    smw_draw_one_tile(n, 0);
    k = sprite_oam(n);
    pose = sprite_frame(n);
    oam_tile(k) = tiles[pose];
    oam_look(k) = (oam_look(k) & 0xF1) | looks[pose];
    last_y = k;
    return time;
}

static u32 touch_and_draw(u32 n)
{
    u32 time = 500;
    if (sprite_id(n) == BLOCK) return ghost_block(n);
    if (sprite_status(n) == NORMAL) { smw_touches_player(n); time = 1500; }
    time += draw_time(n);
    draw_ghost(n);
    return time;
}

/* A speed goes to 0, one at a time. */
static u32 slower(u32 speed) { return !speed ? 0 : speed & 0x80 ? speed + 1 : speed - 1; }

/* It comes nearer while the player looks away.  `above`: how far over his feet it aims. */
static u32 run_ghost(u32 n, u32 above)
{
    const u8 *top_speeds = cart_table(0x31F8CF), *poses = top_speeds + 2, *more = cart_table(0x31EBB4);
    u32 side, turning, time = 100, when;
    int near;
    V(0x18B6) = (u8)above;
    if (sprite_status(n) != NORMAL || frozen) return 200 + touch_and_draw(n);

    side = smw_player_side(n);
    near = (u8)(scratch(0x0F) + 0x0A) < 0x14;
    if (!sprite_timer(n)) {
        sprite_timer(n) = 0x20;
        if (!sprite_state(n) || !near) {
            sprite_state(n) = 0;
            if (side == player_direction) sprite_state(n) = 1;
        }
    }
    turning = near ? 0 : sprite_turning(n);
    if (!near && !turning && side != sprite_direction(n)) turning = sprite_turning(n) = 0x1F;
    if (!turning) {
        sprite_frame(n) = 0;
        if (sprite_state(n)) {                          /* he looks at it: it stops */
            sprite_frame(n) = FOLLOWS;
            last_y = sprite_id(n);
            when = sprite_id(n) == BIG ? 3 : sprite_id(n) == BLOCK ? 0 : 1;
            if (!(when & frame)) {
                if (!++sprite_misc_1570(n)) sprite_timer_1558(n) = 0x20;
                sprite_x_speed(n) = (u8)slower(sprite_x_speed(n));
                sprite_y_speed(n) = (u8)slower(sprite_y_speed(n));
            }
            goto move;
        }
    } else {
        if (turning == 0x10) sprite_direction(n) ^= 1;
        sprite_frame(n) = poses[turning >> 3];
        last_y = turning >> 3;
    }
    sprite_misc_1570(n) = 0;
    if (!(frame & 7)) {
        u32 y = player_y_now;
        side = smw_player_side(n);
        if (sprite_x_speed(n) != top_speeds[side]) sprite_x_speed(n) += more[side];
        set_word(0xD3, y - above);
        side = smw_player_above(n);
        set_word(0xD3, y);
        if (sprite_y_speed(n) != top_speeds[side]) sprite_y_speed(n) += more[side];
        time += 1200;
    }
move:
    time += (sprite_x_speed(n) ? 885 : 300) + (sprite_y_speed(n) ? 700 : 178);
    smw_move_sprite_x(n);
    smw_move_sprite(n);
    return time + touch_and_draw(n);
}

/* ---------------------------------------------------------------- the bonus game */
/* Nine blocks turn over and over, slots 1 to 9, and stop when the player hits them. */
#if EUROPE
#define BLOCK_TILES          cart_table(0x31DEF1)
#define BLOCK_WAYS           cart_table(0x31DE1F)
#else
#define BLOCK_TILES          cart_table(0x31DEE3)
#define BLOCK_WAYS           cart_table(0x31DE11)
#endif

/* Four small tiles in front of a large one. */
static u32 draw_bonus_block(u32 n)
{
    const u8 *tiles = BLOCK_TILES + 4 * sprite_misc_1570(n);
    u32 bounce = BLOCK_TILES[0x2D + (sprite_timer(n) >> 1)], look = BLOCK_TILES[0x24 + sprite_misc_1570(n)] | sprite_priority;
    u32 k = sprite_oam(n), x = sprite_x_low(n) - V(0x1A), y = sprite_y_low(n) - bounce - V(0x1C), i;
    int blinks = sprite_untouchable(n) >> 4 & 1;
    scratch(0) = (u8)bounce;
    oam_x(k + 16) = oam_x(k) = oam_x(k + 8) = (u8)x;
    oam_x(k + 4) = oam_x(k + 12) = (u8)(x + 8);
    oam_y(k + 16) = (u8)y;
    if (!blinks) {
        oam_y(k) = oam_y(k + 4) = (u8)y;
        oam_y(k + 8) = oam_y(k + 12) = (u8)(y + 8);
    }
    for (i = 0; i < 4; i++) {
        oam_tile(k + 4 * i) = tiles[i];
        oam_look(k + 4 * i) = (u8)look;
        oam_size((k >> 2) + i) = 0;
    }
    oam_tile(k + 16) = 0xE4;
    oam_look(k + 16) = (u8)look | 1;
    oam_size((k >> 2) + 4) = 2;
    last_y = k >> 2;
    return sprite_untouchable(n) ? 2010 : 1990;
}

static u32 bonus_block(u32 n)
{
    const u8 *speeds = BLOCK_WAYS, *ends_x = speeds + 8, *ends_y = speeds + 12, *results = speeds + 16;
    u32 time = 550, way, k;
    sprite_off_x(n) = 0;
    if (n == 1) sprite_code(AT_SMW_BonusGameSpawnClusterTimed, n);
    time += draw_bonus_block(n);
    if (frozen || V(0x188F)) return time;
    if (!sprite_state(n)) {                             /* not hit yet */
        if (!(V(0x14) & 3) && ++sprite_misc_1570(n) == 9) sprite_misc_1570(n) = 0;
        time += 900;
        if (smw_touches_player(n) && player_y_speed & 0x80
            && ((sprite_y_low(n) + (power_up ? EUROPE ? 0xFC : 0 : 0xF4) - V(0x1C)) & 0xff) < V(0x80)) {
            player_y_speed = 0x10;
            sound_1 = 0x0B;
            sprite_state(n)++;
            sprite_misc_1570(n) = results[sprite_misc_1570(n)];
            sprite_timer(n) = 0x10;
        }
    }
    way = sprite_direction(n);
    last_y = way;
    if (way & 0x80) return time;
    if (sprite_x_low(n) == ends_x[way] && sprite_y_low(n) == ends_y[way]) {     /* at a corner */
        for (k = 9; k && sprite_state(k); k--) {
            sprite_y_low(k) = (sprite_y_low(k) + 4) & 0xF8;
            sprite_x_low(k) = (sprite_x_low(k) + 4) & 0xF8;
        }
        if (!k) {                                       /* all have stopped */
            V(0x188F)++;
            sprite_code(AT_SMW_BonusGameCheckRows, n);
            return time;
        }
        last_y = sprite_direction(n) = (u8)(way = (way + 1) & 3);
    }
    sprite_x_speed(n) = speeds[way];
    sprite_y_speed(n) = speeds[way + 4];
    time += (sprite_x_speed(n) ? 885 : 300) + (sprite_y_speed(n) ? 700 : 178) + 500;
    smw_move_sprite_x(n);
    smw_move_sprite(n);
    return time;
}

/* ---------------------------------------------------------------- the spotlight */
/* The light of a disco ball: a table of the left and right edge for every row, which the window registers get. */
enum { LIGHT = 0x04A0, LIGHT_END = EUROPE ? 0x1E0 : 0x1C0, FIRST_ROW = 0x5F };
#define light_steps(side)    V(0x147E + (side)) /* counts up to 207 rows ... */
#define light_edge(side)     V(0x147A + (side)) /* ... and then the edge moves by a pixel */

static u32 shape_light(int on)
{
    u32 at, side, now[2], steps[2], slope[2], way[2], time = 11224;
    for (side = 0; side < 2; side++) {
        u32 top = V(0x1472 + 2 * side), bottom = V(0x1476 + 2 * side);
        now[side] = top;
        way[side] = top < bottom;
        slope[side] = top < bottom ? bottom - top : top - bottom;
        steps[side] = 0;
        V(0x1480 + side) = (u8)slope[side];
        V(0x1484 + side) = (u8)way[side];
        time += way[side] ? 38 : 0;
    }
    for (at = 0; at != LIGHT_END; at += 2) {
        if (at >= FIRST_ROW) {
            for (side = 0; side < 2; side++) {
                u32 t = steps[side] + slope[side];
                time += 126;
                if (t >= 0xCF) {
                    t -= 0xCF;
                    now[side] += way[side] ? 1 : 0xff;
                    time += way[side] ? 124 : 216;
                }
                steps[side] = t & 0xff;
            }
            time += 46;
        }
        V(LIGHT + at) = on && at >= FIRST_ROW ? (u8)now[0] : 1;
        V(LIGHT + 1 + at) = on && at >= FIRST_ROW ? (u8)now[1] : 0;
        time += 250;
    }
    for (side = 0; side < 2; side++) {
        light_edge(2 * side) = (u8)now[side];
        light_steps(side) = (u8)steps[side];
    }
    return time;
}

static u32 spotlight(u32 n)
{
    const u8 *colours = TABLE(SprMain_C6_BackdropColorTable), *moves = TABLE(SprMain_C6_1476Table), *ends = TABLE(SprMain_C6_Limit);
    u32 time = 560, k;
    if (!sprite_misc_1534(n)) {                         /* only one of them */
        for (k = 10; k--; )
            if (k != this_sprite && sprite_status(k) == NORMAL && sprite_id(k) == 0xC6) {
                sprite_status(n) = FREE;
                last_y = k;
                return 1000;
            }
        sprite_misc_1534(n)++;
        time += 900;
    }
    sprite_code(AT_SMW_SprC6_DrawFixedTile, n);
    V(0x40) = 0xFF;
    V(0x44) = V(0x43) = 0x20;
    V(0x0D9F) = 0x80;
    k = sprite_state(n) & 1;
    last_y = k;
    V(0x0701) = colours[k];
    V(0x0702) = colours[k + 2];
    if (frozen) return time;
    time += 1016;
    if (!V(0x1482)) {
        V(0x1476) = 0;
        V(0x1478) = 0x90;
        V(0x1472) = 0x78;
        V(0x1474) = 0x87;
        V(0x1486) = 1;
        V(0x1483) = 0;
        V(0x1482)++;
        time += 300;
    }
    k = V(0x1483);
    last_y = k;
    V(0x1476) += moves[k];
    V(0x1478) += moves[k];
    if (V(0x1478) == ends[k]) V(0x1483) = (V(0x1483) + 1) & 1;
    if (frame & 3) return time + 400;
    scratch(0x0F) = sprite_state(n);
    last_y = V(0x1474) < V(0x1478);
    return time + shape_light(sprite_state(n) != 0);
}

/* ================================================================ glue */
ROUTINE(SMW_SprSolidTopInteract, RTS, 0)
{
    spend_time(c, stand_time(c->X));
    c->CF = (u32)smw_stands_on(c->X);
    return DONE;
}
ROUTINE(SMW_Boo_Draw, RTS, 0) { spend_time(c, draw_time(c->X)); draw_ghost(c->X); return DONE; }
ROUTINE(SMW_SprMain_Boo_Draw, RTS, 0) { spend_time(c, touch_and_draw(c->X)); return DONE; }
ROUTINE(SMW_SprMain_Boo, RTS, 0)
{
    u32 n = c->X;
    smw_leave_if_off_screen(n, 0);
    spend_time(c, 400 + run_ghost(n, 0x10));
    return DONE;
}
ROUTINE(SMW_SprMain_BigBoo, RTS, 0)
{
    u32 n = c->X;
    smw_leave_if_off_screen(n, 2);
    spend_time(c, 2300 + run_ghost(n, 0x20));
    return DONE;
}
ROUTINE(SMW_BonusGame_Draw, RTS, 0) { spend_time(c, draw_bonus_block(c->X)); return DONE; }
ROUTINE(SMW_SprMain_BonusGame, RTS, 0) { spend_time(c, bonus_block(c->X)); return DONE; }
ROUTINE(SMW_SprMain_C6, RTS, 0) { spend_time(c, spotlight(c->X)); return DONE; }
