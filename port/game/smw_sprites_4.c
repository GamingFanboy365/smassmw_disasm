/* Super Mario World: platforms, floating skulls, power-ups and things that lie around. */
#include "smw.h"

#if EUROPE
#define POWER_UP_TILES       cart_table(0x31C613)
#define COIN_TILES           cart_table(0x31C676)
#define GRINDER              cart_table(0x31DBA4)
#define CHAIN_TILES          cart_table(0x31C9C1)
#define HIDDEN_LOOKS         cart_table(0x31C34F)
#define BOUNCES              cart_table(0x3197BB)
#else
#define POWER_UP_TILES       cart_table(0x31C609)
#define COIN_TILES           cart_table(0x31C66C)
#define GRINDER              cart_table(0x31DB96)
#define CHAIN_TILES          cart_table(0x31C9B7)
#define HIDDEN_LOOKS         cart_table(0x31C345)
#define BOUNCES              cart_table(0x3197AF)
#endif

/* ---------------------------------------------------------------- platforms */
/* Four tiles in a row ($C4), which falls after a while. */
static u32 run_falling_platform(u32 n)
{
    const u8 *at_x = TABLE(SprC4_Draw_OAMTable), *tiles = TABLE(SprC4_Draw_OAMTable_2);
    u32 k, time = 9518;
    if (smw_find_on_screen_33(n)) {
        k = sprite_oam(n);
        for (u32 i = 4; i--; ) k = smw_put_tile(k, at_x[i], 0, tiles[i], 3 | sprite_priority);
        smw_finish_drawing(n, 2, 3);
    }
    if (frozen) return time;
    smw_leave_33(n, 0);
    if (sprite_y_speed(n)) {
        if (!sprite_timer(n) && (sprite_y_speed(n) - 0x40) & 0x80) sprite_y_speed(n) += 2;
        smw_move_sprite(n);
        time += 900;
    }
    if (smw_stands_on(n) && !sprite_y_speed(n)) {
        sprite_y_speed(n) = 3;
        sprite_timer(n) = 0x18;
    }
    return time + 3400;
}

/* Two platforms with wings ($C1) that begin to move when the player stands on one. */
#define flying_speed         V(0x1B9A)
static void draw_flying_platform(u32 n)
{
    const u8 *at_x = TABLE(SprC1_Draw_OAMTable), *at_y = TABLE(SprC1_Draw_OAMTable_2), *tiles = TABLE(SprC1_Draw_OAMTable_3);
    const u8 *looks = TABLE(SprC1_Draw_OAMTable_4), *sizes = TABLE(SprC1_Draw_OAMSizeTable);
    u32 k, t, wings = V(0x14) & 8 ? 5 : 0;
    if (!smw_find_on_screen_33(n)) return;
    k = sprite_oam(n);
    scratch(2) = (u8)wings;
    for (u32 i = 5; i--; ) {
        t = i + wings;
        scratch(6) = (u8)i;
        oam_size(k >> 2) = sizes[t];
        k = smw_put_tile(k, at_x[t], at_y[t], tiles[t], looks[t]);
    }
    smw_finish_drawing(n, 0xFF, 4);
}

static u32 run_flying_platform(u32 n)
{
    u32 speed, k, time = 17300;
    draw_flying_platform(n);
    if (frozen) return 13524;
    if (flying_speed) {
        if (!(sprite_misc_1534(n)++ & 1) && --sprite_frame(n) == 0xFF) sprite_direction(n)++;
        last_y = sprite_direction(n) & 1;
        sprite_y_speed(n) = TABLE(SprMain_C1_SprYSpeedTable)[last_y];
        time += 500;
    }
    speed = sprite_y_speed(n);
    last_y = sprite_misc_151C(n);
    if (!sprite_misc_151C(n)) sprite_y_speed(n) = -speed;       /* one goes up when the other goes down */
    smw_move_sprite(n);
    sprite_y_speed(n) = (u8)speed;
    sprite_x_speed(n) = flying_speed;
    smw_move_sprite_x(n);
    sprite_misc_1528(n) = V(0x1491);
    if (!smw_stands_on(n) || flying_speed) return time;
    flying_speed = 8;
    sprite_frame(n) = 0x7F;
    for (k = 10; k--; ) if (k != this_sprite && sprite_id(k) == 0xC1) break;
    if (k & 0x80) k = 0;
    sprite_frame(k) = 0x7F;
    last_y = k;
    return time;
}

/* A platform on a chain: tiles are placed between the middle and its end, then those off the screen are taken out. */
static void chain_ways(u32 way, u32 end, u32 middle)
{
    u32 length = (end - middle) & 0xff, step;
    last_y = length >> 7;
    if (length & 0x80) length = -length & 0xff;
    scratch(way) = (u8)last_y;
    step = (length << 8) / 5;
    set_word(2 + 2 * way, step);
    set_word(6 + 2 * way, step);
}
static u32 chain_place(u32 way)
{
    u32 off = scratch(7 + 2 * way);
    off = scratch(0x0A + way) + (scratch(way) ? -off : off);
    set_word(6 + 2 * way, word(6 + 2 * way) + word(2 + 2 * way));
    return off;
}

static void draw_on_chain(u32 n)
{
    const u8 *at_x = CHAIN_TILES, *tiles = at_x + 4;
    u32 k = sprite_oam(n), first = k, i, x, y, off_x, off_y;
    oam_y(k) = V(0x14BA) - V(0x1C) - 8;
    oam_x(k) = V(0x14B8) - V(0x1A) - 8;
    oam_tile(k) = 0xA2;
    oam_look(k) = 0x31;
    chain_ways(0, V(0x14BA), V(0x14B2));
    chain_ways(1, V(0x14B8), V(0x14B0));
    k = (k + 4) & 0xff;
    oam_y(k) = scratch(0x0A) = V(0x14B2) - V(0x1C) - 8;
    oam_x(k) = scratch(0x0B) = V(0x14B0) - V(0x1A) - 8;
    oam_tile(k) = 0xA2;
    oam_look(k) = 0x31;
    for (i = 4; i--; ) {
        k = (k + 4) & 0xff;
        oam_y(k) = (u8)chain_place(0);
        oam_x(k) = (u8)chain_place(1);
        oam_tile(k) = 0xA2;
        oam_look(k) = 0x31;
    }
    for (i = 4; i--; ) {
        k = (k + 4) & 0xff;
        oam_y(k) = V(0x14BA) - V(0x1C) - 0x10;
        oam_x(k) = (u8)(V(0x14B8) - V(0x1A) + at_x[i]);
        oam_tile(k) = tiles[i];
        oam_look(k) = 0x31;
    }
    set_word(0, word(0x14B2) - 8);
    set_word(2, word(0x14B0) - 8);
    k = first;
    scratch(6) = off_y = oam_y(k + 4);
    scratch(7) = off_x = oam_x(k + 4);
    for (i = 0; i < 10; i++, k = (k + 4) & 0xff) {
        x = word(2) + (u32)(s8)(oam_x(k) - off_x);
        y = word(0) + (u32)(s8)(oam_y(k) - off_y);
        oam_size(k >> 2) = ((x - camera_x) & 0xffff) >= 0x100 ? 3 : 2;
        if (((y + 0x10 - camera_y) & 0xffff) >= 0x100) oam_y(k) = OFF_SCREEN_Y;
        if (!i) {
            set_word(0x14B8, x);
            set_word(0x14BA, y);
        }
    }
    set_word(4, x);
    set_word(9, y);
    scratch(8) = 0xFF;
    last_y = first;
    oam_y(first + 4) = OFF_SCREEN_Y;
}

static u32 run_on_chain(u32 n)
{
    u32 angle, speed, part, x = sprite_x(n), y = sprite_y(n);
    smw_leave_if_off_screen(n, 4);
    speed = sprite_misc_1504(n);
    if (!frozen && !((frame & 3) | sprite_frame(n)) && speed)   /* comes to rest */
        sprite_misc_1504(n) = (u8)(speed & 0x80 ? speed + 1 : speed - 1);
    angle = sprite_misc_151C(n) | (u32)sprite_misc_1528(n) << 8;
    set_word(0x36, (0x200 - angle) & 0x1FF);
    set_word(0x14BC, 0x50);
    V(0x14BF) = V(0x14C0) = 0;
    set_word(0x14B4, x);
    set_word(0x14B0, x - 0x50);
    set_word(0x14B6, y);
    set_word(0x14B2, y);
    sprite_code(AT_SMW_GetSinCosFromAngle36, n);
    smw_turn_point();
    V(0x1491) = V(0x14B8) - sprite_state(n);
    sprite_state(n) = V(0x14B8);
    draw_on_chain(n);
    if (frozen) return 35357;
    speed = sprite_misc_1504(n);
    part = sprite_misc_1510(n) + (speed << 4 & 0xff);
    sprite_misc_1510(n) = (u8)part;
    last_y = speed & 0x80 ? 0xFF : 0;
    angle += (u32)((s8)speed >> 4) + (part >> 8);
    sprite_misc_151C(n) = (u8)angle;
    sprite_misc_1528(n) = (u8)(angle >> 8);
    sprite_code(AT_SMW_SprSolidPlatform14B8Interact, n);
    return 36039;
}

/* ---------------------------------------------------------------- skulls on lava ($61) */
static u32 run_skull(u32 n)
{
    u32 k, time = 3144, below, height;
    if (sprite_state(n)) {                      /* the first of them takes the others along when it leaves */
        smw_leave_32(n, 0);
        if (!sprite_status(n)) {
            for (k = 10; k--; ) if (sprite_id(k) == 0x61) sprite_status(k) = FREE;
            last_y = 0xFF;
            return 1000;
        }
    }
    smw_draw_one_tile_from_afar(n);
    last_y = k = sprite_oam(n);
    oam_tile(k) = V(0x14) & 8 ? 0xE2 : 0xE0;
    if (oam_y(k) < OFF_SCREEN_Y) oam_y(k) += 3;
    if (frozen) return time;
    for (below = 0, k = 10; k--; )
        if (sprite_status(k) && sprite_id(k) == 0x61 && sprite_blocked(k) & 0x0F) below = sprite_blocked(k) & 0x0F;
    scratch(0) = (u8)below;
    last_y = 0xFF;
    sprite_x_speed(n) = V(0x18BC);
    if (!((sprite_y_speed(n) - 0x20) & 0x80)) sprite_y_speed(n) = 0x20;
    time += 4900 + smw_move_and_fall(n);
    if (sprite_blocked(n) & ON_GROUND) sprite_y_speed(n) = 0x10;
    if (!smw_touches_player(n) || player_y_speed & 0x80) return time;
    V(0x18BC) = 0x0C;                           /* he stands on it: all of them move */
    oam_y(sprite_oam(n))++;
    V(0x1471) = 1;
    player_in_air = 0;
    last_y = riding_yoshi;
    height = riding_yoshi ? 0x2C : 0x1C;
    scratch(1) = (u8)height;
    set_word(0x96, sprite_y(n) - height);
    if (!(V(0x77) & 1)) {
        last_y = V(0x1491) & 0x80 ? 0xFF : 0;
        set_word(0x94, player_x + (u32)(s8)V(0x1491));
    }
    return time + 900;
}

/* ---------------------------------------------------------------- only drawn here */
/* Ten tiles at the left of a certain level's first screen. */
static u32 draw_level_start(void)
{
    u32 k = 0xA0, x;
    if (V(0x1A) >= 0x46) return 80;
    for (u32 i = 10; i--; k += 4) {
        x = (TABLE(Spr8D_DrawFixedTiles_Temp00Table)[i] | (u32)TABLE(Spr8D_DrawFixedTiles_Table)[i] << 8) - camera_x;
        scratch(0) = (u8)x;
        scratch(2) = (x & 0xff00) != 0;
        oam_x(k) = (u8)x;
        oam_y(k) = TABLE(Spr8D_DrawFixedTiles_OAMTable)[i];
        oam_tile(k) = TABLE(Spr8D_DrawFixedTiles_OAMTable_2)[i];
        oam_look(k) = TABLE(Spr8D_DrawFixedTiles_OAMTable_3)[i];
        oam_size(k >> 2) = 2 | scratch(2);
    }
    last_y = k;
    cpu.X = 0xFF;
    return 7700;
}

/* A bubble of five tiles, the last frames of which are smaller ones ($9D). */
static void draw_bubble_around(u32 n)
{
    const u8 *at_x = TABLE(Spr9D_Draw_OAMTable), *at_y = TABLE(Spr9D_Draw_OAMTable_2), *tiles = TABLE(Spr9D_Draw_OAMTable_3);
    const u8 *looks = TABLE(Spr9D_Draw_OAMTable_4), *sizes = TABLE(Spr9D_Draw_OAMSizeTable);
    u32 k, t, left = sprite_misc_1534(n);
    if (!smw_find_on_screen_32(n)) return;
    scratch(2) = TABLE(Spr9D_Draw_Temp02Table)[V(0x14) >> 3 & 3];
    sprite_oam(n) -= 0x14;
    k = sprite_oam(n);
    scratch(3) = (u8)left;
    for (u32 i = 5; i--; ) {
        t = i + scratch(2);
        oam_size(k >> 2) = sizes[i];
        k = smw_put_tile(k, at_x[t], at_y[t], left >= 6 ? tiles[i] : left >= 3 ? 0x64 : 0x66,
                         (left >= 6 ? looks[i] : 2) | sprite_priority);
    }
    smw_finish_drawing(n, 0xFF, 4);
}

/* Blargg or whatever has four tiles in one of six poses ($9A). */
static void draw_four_poses(u32 n)
{
    const u8 *at_x = TABLE(Spr9A_Draw_OAMTable), *at_y = TABLE(Spr9A_Draw_OAMTable_2), *tiles = TABLE(Spr9A_Draw_OAMTable_3);
    const u8 *sizes = TABLE(Spr9A_Draw_OAMSizeTable);
    u32 k, t, i, look = sprite_direction(n) & 1 ? 0 : 0x40;
    if (!smw_find_on_screen_32(n)) return;
    k = sprite_oam(n);
    scratch(2) = (u8)look;
    t = sprite_frame(n) << 2 & 0xff;
    for (i = 0; i < 4; i++, t++) {
        oam_size(k >> 2) = sizes[t];
        k = smw_put_tile(k, at_x[look ? t + 0x18 : t], at_y[t], tiles[t], 0x34 + look + (tiles[t] != 0x66));
    }
    scratch(5) = 0xFF;
    smw_finish_drawing(n, 0xFF, 3);
}

static void draw_grinder(u32 n)
{
    const u8 *at = GRINDER;                     /* four each: X, Y, looks */
    u32 k;
    if (!smw_find_on_screen(n)) return;
    k = sprite_oam(n);
    for (u32 i = 4; i--; ) k = smw_put_tile(k, at[i], at[4 + i], (V(0x14) & 2) | 0x6C, at[8 + i]);
    smw_finish_drawing(n, 2, 3);
}

/* Lakitu's cloud: four puffs that turn, two of them behind him, and its face. */
static void draw_cloud(u32 n)
{
    const u8 *at_x = TABLE(DrawLakituCloud_Data), *at_y = at_x + 16;
    u32 k, t, x, y, behind = sprite_state(n) ? 0 : 0x30, tile = 0x60;
    if (!smw_find_on_screen(n) || sprite_off_y(n)) return;
    scratch(0x0C) = 0xF8;
    scratch(0x0D) = 0xFC;
    scratch(0x0E) = V(0x18B6) = (u8)behind;
    scratch(0x0F) = (u8)(behind + 4);
    V(0x14B0) = (u8)(x = scratch(0));
    V(0x14B2) = (u8)(y = scratch(1));
    scratch(2) = V(0x14) >> 2 & 0x0C;
    if (sprite_timer(n)) tile = TABLE(DrawLakituCloud_OAMTable)[sprite_timer(n) >> 3];
    for (u32 i = 4; i--; ) {
        t = i + scratch(2);
        k = scratch(0x0C + i);
        oam_x(k) = (u8)(at_x[t] + x);
        oam_y(k) = (u8)(at_y[t] + y);
        oam_tile(k) = (u8)tile;
        oam_look(k) = sprite_priority;
    }
    scratch(3) = 0xFF;
    sprite_oam(n) = 0xF8;
    smw_finish_drawing(n, 2, 1);
    sprite_oam(n) = V(0x18B6);
    smw_finish_drawing(n, 2, 1);
    if (sprite_off_x(n)) return;
    V(0x0208) = (u8)(V(0x14B0) + 4);
    V(0x0209) = (u8)(V(0x14B2) + 7);
    V(0x020A) = 0x4D;
    V(0x020B) = 0x39;
    V(0x0422) = 0;
}

/* ---------------------------------------------------------------- power-ups */
static void draw_coin(u32 n)
{
    u32 k, step, tile;
    if (!smw_find_on_screen(n)) return;
    k = sprite_oam(n);
    step = ((n + V(0x14)) & 0xff) >> 2 & 3;
    if (!step) {
        smw_put_tile(k, 0, 0, 0xE8, sprite_look(n) | sprite_priority);
        smw_finish_drawing(n, 2, 1);
        return;
    }
    tile = COIN_TILES[step];                    /* seen from the side: two small tiles */
    smw_put_tile(k, 4, 0, tile, sprite_look(n) | sprite_priority);
    smw_put_tile(k + 4, 4, 8, tile, sprite_look(n) | sprite_priority | 0x80);
    smw_finish_drawing(n, 0, 1);
}

enum { MUSHROOM = 0x74, FEATHER = 0x77, STAR = 0x76, FLOWER = 0x75, COIN = 0x21 };

static u32 draw_power_up(u32 n)
{
    u32 k, look, shine = 0;
    if (!smw_find_on_screen(n)) return 1500;
    if (!V(0x140F) && arena != 0xC1 && arena & 0x40) last_y = sprite_oam(n) = 0xD8;
    k = sprite_oam(n);
    if (sprite_id(n) == COIN) {
        scratch(0x0A) = 0;
        draw_coin(n);
        return 7500;
    }
    if (sprite_id(n) == STAR) shine = POWER_UP_TILES[13 + (frame >> 1 & 3)];
    scratch(0x0A) = (u8)shine;
    look = ((sprite_direction(n) & 1 ? 0 : 0x40) | sprite_priority | sprite_look(n)) ^ shine;
    smw_put_tile(k, 0, 0xff, POWER_UP_TILES[(sprite_id(n) - MUSHROOM) & 0xff], look);
    smw_finish_drawing(n, 2, 0);
    return 4150;
}

static void walking_speed(u32 n)
{
    last_y = sprite_direction(n);
    sprite_x_speed(n) = sprite_direction(n) ? 0xF8 : 8;
}

static u32 move_power_up(u32 n)
{
    u32 id = sprite_id(n), speed, time = 1800;
    sprite_misc_1570(n)++;
    walking_speed(n);
    if (id == FLOWER && !sprite_misc_151C(n)) sprite_x_speed(n) = 0;
    if (id != STAR && id != COIN && !sprite_misc_151C(n)) sprite_x_speed(n) <<= 1;

    if (sprite_state(n)) {                      /* comes out of a block */
        if (!(sprite_state(n) & 0x80)) {
            time += smw_sprite_touches_level(n);
            if (!sprite_blocked(n)) sprite_state(n) = 0;
        }
    } else {
        if (arena != 0xC1 && arena & 0x40) {    /* a boss's room without blocks */
            sprite_blocked(n) = sprite_x_speed(n) = 0;
            if (!sprite_y_high(n) && sprite_y_low(n) >= 0xA0) {
                sprite_y_low(n) &= 0xF0;
                sprite_blocked(n) |= ON_GROUND;
                walking_speed(n);
            }
            smw_move_sprite_x(n);
            smw_move_sprite(n);
            sprite_y_speed(n) += 3;
            time += 1700;
        } else
            time += smw_move_and_fall(n);
        if (frame & 3) sprite_y_speed(n)--;
    }
    smw_leave_if_off_screen(n, 0);
    if (sprite_blocked(n) & 8) sprite_y_speed(n) = 0;
    if (sprite_blocked(n) & ON_GROUND) {
        if (id == COIN) {                       /* bounces lower and lower */
            walking_speed(n);
            speed = (u32)-(((sprite_y_speed(n) + 1) & 0xff) >> 1) & 0xff;
            smw_set_ground_speed(n);
            if (speed < 0xFC) {
                last_y = sprite_blocked(n);
                if (!(sprite_blocked(n) & 0x80)) sprite_y_speed(n) = (u8)speed;
            }
        } else {
            smw_set_ground_speed(n);
            if (sprite_misc_151C(n) || id == STAR) sprite_y_speed(n) = 0xC8;
        }
    }
    if (!(sprite_timer_1558(n) | sprite_state(n)) && sprite_blocked(n) & 3) smw_turn_sprite(n);
    return time;
}

static u32 run_power_up(u32 n)
{
    u32 k, priority = sprite_priority, time = 3600;
    if (sprite_misc_160E(n)) {                  /* only a place in the list, for one in Yoshi's mouth */
        smw_draw_one_tile(n, 0);
        last_y = k = sprite_oam(n);
        oam_tile(k) = 0x80;
        oam_look(k) = HIDDEN_LOOKS[V(0x18D6)] | sprite_priority;
        return 2800;
    }
    if (smw_player_contact(n) && !(sprite_misc_151C(n) && sprite_state(n)) && !sprite_untouchable(n))
        sprite_code(AT_SMW_CollectPowerUp, n);
    if (sprite_misc_1534(n)) {                  /* the one in reserve: it blinks and falls */
        if (!frozen) {
            sprite_y_speed(n) = 0x10;
            smw_move_sprite(n);
        }
        if (!(V(0x14) & 0x0C)) return time + 500;
    } else if (sprite_timer(n)) {               /* grows out of a block */
        time += smw_sprite_touches_level(n);
        if (!sprite_misc_1528(n)) sprite_priority = 0x10;
        if (!frozen) {
            sprite_y_speed(n) = 0xFC;
            smw_move_sprite(n);
            time += 700;
        }
    } else if (!frozen && sprite_status(n) != 0x0C)
        time += move_power_up(n);
    if (sprite_timer(n) < 0x36) {
        if ((sprite_state(n) && sprite_state(n) != 0xFF) || sprite_behind(n)) sprite_priority = 0x10;
        time += draw_power_up(n);
    }
    sprite_priority = (u8)priority;
    return time;
}

/* ---------------------------------------------------------------- things that lie around */
/* Half as fast to the side, and up again. */
static void bounce_on_landing(u32 n)
{
    u32 speed = sprite_x_speed(n), fall = sprite_y_speed(n);
    sprite_x_speed(n) = (u8)(speed & 0x80 ? -((-speed & 0xff) >> 1) : speed >> 1);
    smw_set_ground_speed(n);
    fall = (fall >> 2) + (sprite_id(n) == 0x0F ? 0x13 : 0);
    last_y = sprite_blocked(n);
    if (!(sprite_blocked(n) & 0x80)) sprite_y_speed(n) = BOUNCES[fall];
}

static u32 lie_around(u32 n)
{
    u32 id = sprite_id(n), time = 700, priority;
    if (id == 0x2C && sprite_state(n)) {        /* an egg that opens */
        priority = sprite_priority;
        sprite_priority = 0x10;
        smw_draw_one_tile(n, 0);
        sprite_priority = (u8)priority;
        return 2700;
    }
    if (id == 0x7D) sprite_y_speed(n) = 0;
    if (id == 0x2F || id == 0x85 || id == 0x7D) {
        sprite_status(n) = NORMAL;
        sprite_code(AT_SMW_SprDrawCarryable, n);
        return 400;
    }
    if (!frozen) {
        sprite_code(AT_SMW_StunnedBobOmbFuse, n);
        time += smw_move_and_fall(n);
        if (sprite_blocked(n) & ON_GROUND) {
            bounce_on_landing(n);
            time += 550;
            if (id == 0x16 || id == 0x15) {
                sprite_status(n) = NORMAL;
                sprite_code(AT_SMW_SprDrawCarryable, n);
                return time;
            }
            if (id == 0x2C) {
                sprite_y_speed(n) = 0xF0;
                far_sprite_code(AT_SMW_SprSetNormalTimer20Sound0A, n);
            }
        }
        if (sprite_blocked(n) & 8) {
            sprite_y_speed(n) = 0x10;
            if (!(sprite_blocked(n) & 3)) {     /* hits the block above */
                set_word(0x9A, sprite_x(n) + 8);
                set_word(0x98, sprite_y(n) & 0xFFF0);
                V(0x1933) = sprite_blocked(n) >> 5 & 1;
                cpu.Y = 0;
                set_a(&cpu, V(0x1868));
                far_sprite_code(AT_SMW_HitBlock, n);
                sprite_timer_1FE2(n) = 8;
            }
        }
        if (sprite_blocked(n) & 3) {
            if (id >= 0x0D) sprite_code(AT_SMW_KickedSprHitBlockSide, n);
            sprite_x_speed(n) = (u8)((s8)sprite_x_speed(n) >> 2);
        }
        time += smw_touch_sprites(n);
        smw_touches_player(n);
        time += 1000;
    }
    sprite_code(AT_SMW_SprDrawCarryable, n);
    smw_leave_if_off_screen(n, 0);
    return time;
}

/* ================================================================ glue */
ROUTINE(SMW_SprMain_C4, RTS, 0) { spend_time(c, smw_in_bank_31(run_falling_platform, c->X)); return DONE; }
ROUTINE(SMW_SprMain_C1, RTS, 0) { spend_time(c, smw_in_bank_31(run_flying_platform, c->X)); return DONE; }
ROUTINE(SMW_SprMain_ChainedPlatform, RTS, 0) { spend_time(c, run_on_chain(c->X)); return DONE; }
ROUTINE(SMW_Spr61_Main, RTS, 0) { spend_time(c, smw_in_bank_31(run_skull, c->X)); return DONE; }
ROUTINE(SMW_Spr8D_DrawFixedTiles, RTS, 0) { spend_time(c, draw_level_start()); return DONE; }
ROUTINE(SMW_Spr9D_Draw, RTS, 14090) { draw_bubble_around(c->X); return DONE; }
ROUTINE(SMW_Spr9A_Draw, RTS, 11850) { draw_four_poses(c->X); return DONE; }
ROUTINE(SMW_DrawGrinder, RTS, 9530) { draw_grinder(c->X); return DONE; }
ROUTINE(SMW_DrawLakituCloud, RTS, 11400) { draw_cloud(c->X); return DONE; }
ROUTINE(SMW_SprDrawPowerUp, RTS, 0) { spend_time(c, draw_power_up(c->X)); return DONE; }
ROUTINE(SMW_SprMain_PowerUp, RTS, 0) { spend_time(c, run_power_up(c->X)); return DONE; }
ROUTINE(SMW_SprBounceOnLanding, RTS, 550) { bounce_on_landing(c->X); return DONE; }
ROUTINE(SMW_SprStatus09_Stunned, RTS, 0) { spend_time(c, lie_around(c->X)); return DONE; }
