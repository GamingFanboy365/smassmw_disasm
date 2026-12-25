/* Super Mario World: more sprites of banks $31 to $33: how they are drawn and what they do. */
#include "smw.h"

/* Tables of four bank $31 sprites have no name in both versions. */
#if EUROPE
#define BUBBLE               cart_table(0x31E089)
#define BUBBLE_TILES         cart_table(0x31E19E)
#define THWOMP               cart_table(0x31AF47)
#else
#define BUBBLE               cart_table(0x31E07B)
#define BUBBLE_TILES         cart_table(0x31E190)
#define THWOMP               cart_table(0x31AF40)
#endif

static u32 speeds_time(u32 n) { return (sprite_x_speed(n) ? 885 : 300) + (sprite_y_speed(n) ? 700 : 178); }

/* ---------------------------------------------------------------- the lava bubble (bank $31) */
static u32 draw_bubble(u32 n)
{
    u32 k, look, time;
    if (!sprite_state(n)) {
        smw_draw_four_tiles(n, 1, 0);
        set_word(0x0D8B, 0x8600);
        set_word(0x0D95, 0x8800);
        return 11500;
    }
    time = 3400;
    last_y = frozen;
    if (!frozen) {
        if (sprite_blocked(n) & ON_GROUND) {
            sprite_y_speed(n) = 0;
            if (!sprite_timer_1558(n)) sprite_timer_1558(n) = 0x80;
            else if (sprite_timer_1558(n) == 1) { sprite_code(AT_SMW_SprStartSpinKillPuff, n); return 1000; }
        } else {
            sprite_x_speed(n) = (n * 4 + frame) & 4 ? 0x10 : 0xF0;
            smw_move_sprite_x(n);
            time += 1100;
        }
    }
    if (sprite_y_low(n) >= 0xF0) sprite_status(n) = FREE;
    smw_draw_one_tile(n, 0);
    last_y = k = sprite_oam(n);
    look = (((V(0x14) & 0x0C) >> 1) + this_sprite) >> 1 & 3;
    oam_tile(k) = BUBBLE_TILES[look];
    oam_look(k) = BUBBLE_TILES[4 + look] | sprite_priority;
    return time;
}

static u32 run_bubble(u32 n)
{
    u32 speed, look, time = 1200;
    sprite_on_tongue(n) = 0;
    if (sprite_timer(n)) {                      /* waits below */
        sprite_on_tongue(n) = sprite_timer(n);
        if (sprite_timer(n) == 1) sound_4 = 0x27;
        return 220;
    }
    if (frozen) return 200 + draw_bubble(n);
    smw_touches_player(n);
    smw_animate_two_frames(n);
    smw_animate_two_frames(n);
    look = sprite_look(n) & 0x7F;
    last_y = speed = sprite_y_speed(n);
    if (!(speed & 0x80)) {                      /* upside down when it falls */
        sprite_frame(n) += 2;
        look |= 0x80;
    }
    sprite_look(n) = (u8)look;
    time += 900 + smw_sprite_touches_level(n);
    if (sprite_in_water(n) && !(sprite_y_speed(n) & 0x80)) {
        far_sprite_code(AT_SMW_GetRandom, n);
        sprite_timer(n) = (u8)((reg_a(&cpu) & 0x3F) + 0x60 + (cpu.CF & 1));
        sprite_code(AT_SMW_LavaBubbleSetJumpSpeed, n);
        return time;
    }
    smw_move_sprite(n);
    if (!((V(0x14) & 7) | sprite_state(n))) far_sprite_code(AT_SMW_SprSpawnMinorExt04, n);
    if (!sprite_no_sprites(n)) {
        speed = sprite_y_speed(n);
        if (!(speed & 0x80)) last_y = sprite_state(n);
        if (speed & 0x80 || speed < BUBBLE[0x16 + sprite_state(n)]) sprite_y_speed(n) += 2;
    }
    smw_leave_if_off_screen(n, 0);
    return time + 1500 + draw_bubble(n);
}

/* ---------------------------------------------------------------- ghosts that fly straight on (bank $31) */
static u32 run_flying_ghost(u32 n)
{
    const u8 *more = cart_table(0x31EBB4), *top_speeds = cart_table(0x31F88E);
    u32 time = 1800, up;
    if (sprite_status(n) == NORMAL && !frozen) {
        time += 2000 + (sprite_x_speed(n) ? 885 : 300);
        smw_move_sprite_x(n);
        if (sprite_id(n) == 0x39) {             /* up and down */
            up = sprite_state(n) & 1;
            last_y = up;
            sprite_y_speed(n) += more[up];
            if (sprite_y_speed(n) == top_speeds[up]) sprite_state(n)++;
            smw_move_sprite(n);
            smw_leave_if_off_screen(n, 6);
            time += 1000;
        } else
            smw_leave_if_off_screen(n, 0);
        smw_touches_player(n);
        smw_animate_two_frames(n);
    }
    last_y = sprite_x_speed(n);
    if (last_y) sprite_direction(n) = last_y >> 7 & 1;
    smw_draw_one_tile(n, 0);
    return time;
}

/* ---------------------------------------------------------------- a Thwomp (bank $31): four tiles and an angry face */
static void draw_thwomp(u32 n)
{
    const u8 *at = THWOMP;                      /* five each: X, Y, tiles, looks */
    u32 face = sprite_misc_1528(n), k;
    if (!smw_find_on_screen(n)) return;
    k = sprite_oam(n);
    scratch(2) = (u8)face;
    for (u32 i = face ? 5 : 4; i--; )
        k = smw_put_tile(k, at[i], at[5 + i], i == 4 && face == 2 ? 0xCA : at[10 + i], at[15 + i] | sprite_priority);
    last_y = k;
    smw_finish_drawing(n, 2, 4);
}

/* ---------------------------------------------------------------- bank $33: the inflated fish ($AA) */
static void draw_fish(u32 n)
{
    const u8 *at_x = TABLE(SprAA_Draw_OAMTable), *at_y = TABLE(SprAA_Draw_OAMTable_2);
    const u8 *looks = TABLE(SprAA_Draw_OAMTable_3), *tiles = TABLE(SprAA_Draw_OAMTable_4);
    u32 k, i;
    smw_draw_one_tile_from_afar(n);
    last_y = k = sprite_oam(n);
    oam_tile(k) = sprite_timer_1558(n) ? 0xA8 : 0xA6;
    if (!smw_find_on_screen_33(n)) return;
    scratch(2) = (u8)(sprite_direction(n) << 1);
    scratch(3) = (u8)(sprite_frame(n) << 1);
    sprite_oam(n) += 4;
    k = sprite_oam(n);
    for (i = 2; i--; )
        k = smw_put_tile(k, at_x[i | scratch(2)], at_y[i], tiles[i | scratch(3)], looks[i | scratch(2)] | sprite_priority);
    smw_finish_drawing(n, 0, 2);
}

static u32 run_fish(u32 n)
{
    const u8 *top_speeds = TABLE(SprAA_State_00_SprXSpeedLimit);
    u32 way;
    draw_fish(n);
    if (frozen) return 11038;
    smw_leave_33(n, 0);
    smw_touches_player(n);
    smw_move_sprite_x(n);
    if (!((n * 16 + frame) & 0x7F) && !(smw_random_number() & 1)) sprite_timer_1558(n) = 0x0C;
    smw_state_routine(AT_SMW_SprMain_AA_Ptrs, sprite_state(n));
    if (!sprite_state(n)) {                     /* swims */
        sprite_misc_1570(n)++;
        sprite_frame(n) = sprite_misc_1570(n) >> 1 & 1;
        way = sprite_direction(n);
        if (!sprite_timer(n)) { sprite_state(n)++; sprite_timer(n) = 0x30; }
        else if (!(sprite_timer(n) & 1)) {
            last_y = way;
            if (sprite_x_speed(n) != top_speeds[way]) sprite_x_speed(n) += top_speeds[way + 2];
        }
    } else {                                    /* slows down */
        sprite_frame(n) = 0;
        if (!sprite_timer(n)) { sprite_state(n) = 0; sprite_timer(n) = 0x30; }
        else if (!(sprite_timer(n) & 3) && sprite_x_speed(n)) sprite_x_speed(n) += sprite_x_speed(n) & 0x80 ? 1 : 0xff;
    }
    return 13900 + (sprite_x_speed(n) ? 585 : 0);
}

/* ---------------------------------------------------------------- a statue of Bowser ($BC) */
static void draw_statue(u32 n)
{
    const u8 *at_x = TABLE(SprBC_Draw_OAMTable), *at_y = TABLE(SprBC_Draw_OAMTable_2), *tiles = TABLE(SprBC_Draw_OAMTable_3);
    const u8 *looks = TABLE(SprBC_Draw_OAMTable_4), *sizes = TABLE(SprBC_Draw_OAMSizeTable);
    u32 i, k, side, small = sprite_frame(n);
    if (!smw_find_on_screen_33(n)) return;
    k = sprite_oam(n);
    scratch(4) = (u8)small;
    scratch(3) = (u8)((small ^ 1) - 1);
    scratch(5) = sprite_look(n);
    scratch(2) = sprite_direction(n);
    i = 2;
    do {
        side = (sprite_direction(n) ? i : i + 3) & 0xff;
        oam_size(k >> 2) = sizes[i];
        k = smw_put_tile(k, at_x[side], at_y[i], tiles[(small ? i + 3 : i) & 0xff], looks[side] | sprite_look(n) | sprite_priority);
    } while ((i = (i - 1) & 0xff) != scratch(3));
    smw_finish_drawing(n, 0xFF, 2);
}

static u32 run_statue(u32 n)
{
    u32 time;
    draw_statue(n);
    if (frozen) return 8800;
    smw_leave_33(n, 0);
    if (sprite_state(n)) { smw_own_code(smw_state_routine(AT_SMW_SprMain_BC_Ptrs, sprite_state(n)), n); return 9600; }
    smw_state_routine(AT_SMW_SprMain_BC_Ptrs, 0);
    smw_stands_on(n);
    time = smw_move_and_fall(n);
    if (sprite_blocked(n) & ON_GROUND) sprite_y_speed(n) = 0;
    return 12800 + time;
}

/* ---------------------------------------------------------------- a mechanical Koopa ($A2) */
static void draw_koopa_key(u32 n)
{
    u32 k, pose = sprite_misc_1570(n) >> 2 & 3, side = sprite_direction(n);
    sprite_oam(n) += 0x10;
    if (!smw_find_on_screen_33(n)) return;
    k = sprite_oam(n);
    scratch(2) = (u8)pose;
    smw_put_tile(k, TABLE(SprA2_DrawExtraTiles_OAMTable)[side], 0, TABLE(SprA2_DrawExtraTiles_OAMTable_3)[pose],
             TABLE(SprA2_DrawExtraTiles_OAMTable_2)[side] | sprite_priority);
    smw_finish_drawing(n, 0, 0);
}

static void draw_toy_koopa(u32 n)
{
    const u8 *at_x = TABLE(SprA2_Body_OAMTable), *at_y = TABLE(SprA2_Body_OAMTable_2), *tiles = TABLE(SprA2_Body_OAMTable_3);
    const u8 *looks = TABLE(SprA2_Body_OAMTable_4), *sizes = TABLE(SprA2_Body_OAMSizeTable);
    u32 k, i, time = sprite_timer(n), side;
    sprite_look(n) = 0x0B;
    if (time) {                                 /* it lies on its back, shakes in the end */
        sprite_frame(n) = last_y = time < 5 || time >= 0xFA ? 4 : 5;
        if (time < 0x30) {
            last_y = time & 1;
            sprite_look(n) = TABLE(SprA2_Body_SprPropsTable)[time & 1];
        }
    }
    if (smw_find_on_screen_33(n)) {
        k = (sprite_oam(n) + 12) & 0xff;
        scratch(4) = sprite_look(n);
        scratch(3) = (u8)(sprite_frame(n) << 2);
        scratch(2) = (u8)(sprite_direction(n) << 2 ^ 4);
        for (i = 4; i--; k = (k - 4) & 0xff) {
            side = i + scratch(2);
            oam_size(k >> 2) = sizes[i];
            smw_put_tile(k, at_x[side], at_y[i + scratch(3)], tiles[i + scratch(3)],
                     looks[side] | sprite_look(n) | sprite_priority);
        }
        smw_finish_drawing(n, 0xFF, 3);
        draw_koopa_key(n);
    }
}

static u32 run_toy_koopa(u32 n)
{
    u32 time = 16833;
    draw_toy_koopa(n);
    if (sprite_status(n) != NORMAL || frozen) return time;
    smw_leave_33(n, 0);
    time += 2700 + smw_touch_sprites(n);
    smw_touches_player(n);
    time += smw_move_and_fall(n);
    if (sprite_blocked(n) & ON_GROUND) {
        sprite_y_speed(n) = 0;
        last_y = sprite_direction(n);
        sprite_x_speed(n) = TABLE(SprMain_A2_SprXSpeedTable)[sprite_direction(n)];
        if (!(sprite_state(n)++ & 0x3F)) {
            smw_side_of_player(player_x - sprite_x(n), 0x0F);
            sprite_direction(n) = (u8)last_y;
        }
    }
    if (sprite_blocked(n) & 3) {
        sprite_x_speed(n) = -sprite_x_speed(n);
        sprite_direction(n) ^= 1;
    }
    sprite_misc_1570(n)++;
    sprite_frame(n) = sprite_misc_1570(n) >> 2 & 3;
    return time;
}

/* ---------------------------------------------------------------- a block that moves to and fro ($BB) */
static u32 run_moving_block(u32 n)
{
    const u8 *at_x = TABLE(SprBB_Draw_OAMTable), *at_y = TABLE(SprBB_Draw_OAMTable_2), *tiles = TABLE(SprBB_Draw_OAMTable_3);
    u32 k, i;
    if (smw_find_on_screen_33(n)) {
        k = sprite_oam(n);
        for (i = 4; i--; ) k = smw_put_tile(k, at_x[i], at_y[i], tiles[i], 3 | sprite_priority);
        smw_finish_drawing(n, 2, 3);
    }
    if (frozen) return 9702;
    if (!sprite_timer(n)) sprite_timer(n) = TABLE(SprMain_BB_1540Table)[++sprite_state(n) & 3];
    last_y = sprite_state(n) & 3;
    sprite_x_speed(n) = TABLE(SprMain_BB_SprXSpeedTable)[last_y];
    smw_move_sprite_x(n);
    sprite_misc_1528(n) = V(0x1491);
    smw_stands_on(n);
    return 12500;
}

/* ---------------------------------------------------------------- a fish that follows the player ($C3) */
static void draw_big_fish(u32 n)
{
    const u8 *at_x = TABLE(SprC3_Draw_OAMTable), *at_y = TABLE(SprC3_Draw_OAMTable_2), *tiles = TABLE(SprC3_Draw_OAMTable_3);
    const u8 *looks = TABLE(SprC3_Draw_OAMTable_4);
    u32 k, i, side;
    if (!smw_find_on_screen_33(n)) return;
    k = sprite_oam(n);
    scratch(3) = V(0x14) & 4;
    scratch(2) = sprite_direction(n);
    for (i = 4; i--; ) {
        side = sprite_direction(n) ? i : i | 4;
        k = smw_put_tile(k, at_x[side], at_y[i], tiles[i | scratch(3)], looks[side] | sprite_priority);
    }
    smw_finish_drawing(n, 2, 3);
}

static u32 run_big_fish(u32 n)
{
    u32 way, speed, time = 13200;
    draw_big_fish(n);
    if (frozen || sprite_status(n) != NORMAL) return 10905;
    smw_leave_33(n, 0);
    time += smw_touch_sprites(n);
    smw_touches_player(n);
    smw_side_of_player(player_x - sprite_x(n), 0x0F);
    way = last_y;
    sprite_direction(n) = (u8)way;
    if (!(V(0x14) & 3) && sprite_x_speed(n) != TABLE(SprMain_C3_SprXSpeedLimit)[way])
        sprite_x_speed(n) += TABLE(SprMain_C3_SprXSpeedTable)[way];
    speed = sprite_x_speed(n);
    sprite_x_speed(n) = (u8)(speed + (V(0x17BD) << 3));         /* and with the moving picture */
    time += speeds_time(n);
    smw_move_sprite_x(n);
    sprite_x_speed(n) = (u8)speed;
    time += smw_sprite_touches_level(n);
    sprite_y_speed(n) = sprite_in_water(n) ? 0xFC : 4;
    smw_move_sprite(n);
    return time;
}

/* ---------------------------------------------------------------- Dry Bones ($30, $32) and other skeletons */
static void draw_dry_bones(u32 n)
{
    const u8 *at_x = TABLE(DryBones_Draw_OAMTable), *looks = TABLE(DryBones_Draw_OAMTable_2);
    const u8 *at_y = TABLE(DryBones_Draw_OAMTable_3), *tiles = TABLE(DryBones_Draw_OAMTable_4);
    u32 k, i, side, turned;
    if (!smw_find_on_screen_33(n)) return;
    k = sprite_oam(n);
    scratch(5) = sprite_turning(n);
    turned = sprite_turning(n) ? 6 : 0;
    scratch(2) = (u8)(sprite_direction(n) * 3);
    scratch(3) = (u8)(sprite_frame(n) * 3);
    scratch(4) = TABLE(DryBones_Draw_Temp04Table)[sprite_frame(n)];
    for (i = 2; i != scratch(4); i = (i - 1) & 0xff) {
        side = i + scratch(2);
        k = smw_put_tile(k, at_x[side + turned], at_y[i + scratch(3)], tiles[i + scratch(3)], looks[side] | sprite_priority);
    }
    smw_finish_drawing(n, 2, 2);
}

static void draw_turning_bones(u32 n)
{
    u32 direction = sprite_direction(n);
    last_y = sprite_turning(n);
    if (sprite_turning(n) >= 5) sprite_direction(n) ^= 1;
    if (sprite_id(n) == 0x31) smw_draw_one_tile_from_afar(n); else draw_dry_bones(n);
    sprite_direction(n) = (u8)direction;
}

static void throw_bone(u32 n)
{
    u32 y;
    if (sprite_off_x(n) | sprite_off_y(n)) return;
    for (u32 k = 8; k--; ) {
        if (V(0x170B + k)) continue;
        y = sprite_y(n) - 0x10;
        V(0x170B + k) = 6;
        V(0x1715 + k) = (u8)y;
        V(0x1729 + k) = (u8)(y >> 8);
        V(0x171F + k) = sprite_x_low(n);
        V(0x1733 + k) = sprite_x_high(n);
        V(0x1747 + k) = sprite_direction(n) & 1 ? 0xE8 : 0x18;
        return;
    }
}

/* From above it falls to pieces for a while, everything else hurts the player. */
static void touch_bones(u32 n)
{
    enum { WITH_SPIKES = 0x31 };
    if (!smw_touches_player(n)) return;
    if (!((V(0xD3) + 0x14 - sprite_y_low(n)) & 0x80) || (!V(0x1697) && player_y_speed & 0x80)
        || (sprite_id(n) == WITH_SPIKES && ((sprite_timer(n) - 8) & 0xff) < 0x60)) {
        far_sprite_code(AT_SMW_HurtPlayer, n);
        if (!protected_time) smw_face_player(n);
        return;
    }
    sprite_code(AT_SMW_GiveStompPoints, n);
    smw_hit_star_at_player(n);
    sound_1 = 7;
    smw_bounce_off();
    sprite_misc_1534(n)++;
    sprite_timer(n) = 0xFF;
}

/* $30 throws bones, $32 stays on ledges (and throws them in one level), $31 is a beetle that puts out its spikes. */
static u32 run_dry_bones(u32 n)
{
    enum { THROWS = 0x30, WITH_SPIKES = 0x31, STAYS = 0x32, LEVEL = 0x31 };
    u32 time = 8200, kind = sprite_id(n), direction = sprite_direction(n), speed = cart_table(0x31E41F)[direction], left;
    int throws = kind == THROWS || (kind == STAYS && V(0x13BF) == LEVEL);

    if (!frozen && !sprite_timer_163E(n)) {
        if ((speed ^ sprite_slope(n)) & 0x80) speed += sprite_slope(n);
        sprite_x_speed(n) = (u8)speed;
        if (sprite_timer(n) || ((direction + 1) & sprite_blocked(n) & WALLS)) sprite_x_speed(n) = 0;
        if (sprite_blocked(n) & AT_CEILING) sprite_y_speed(n) = 0;
        smw_leave_if_off_screen(n, 0);
        time += 2400 + smw_move_and_fall(n);
        n = this_sprite;
        kind = sprite_id(n);
        left = sprite_timer(n);
        if (kind == WITH_SPIKES && left) {
            sprite_frame(n) = left >= 0x70 ? 0 : left < 8 || left >= 0x68 ? 2 : 3;
            sprite_misc_1570(n) = 0;
        } else if (throws && left) {
            if (left == 1) throw_bone(n);
            sprite_frame(n) = 2;
            goto draw;
        } else if (sprite_blocked(n) & ON_GROUND) {
            smw_set_ground_speed(n);
            smw_animate_two_frames(n);
            if (kind == STAYS) sprite_state(n) = 0;
            else if (!(sprite_misc_1570(n) & 0x7F)) smw_face_player(n);
        } else {
            sprite_misc_1570(n) = 0;
            if (kind == STAYS && !sprite_state(n)) {            /* back from the edge */
                sprite_state(n)++;
                smw_turn_sprite(n);
                smw_move_sprite_x(n);
                smw_move_sprite_x(n);
            }
        }
        if (kind == WITH_SPIKES) {
            if (frame & 1) sprite_misc_1528(n)++;
            if (!sprite_misc_1528(n)) { sprite_misc_1528(n) = 1; sprite_timer(n) = 0xA0; }
        } else if (throws && !((sprite_misc_1570(n) + 0x40) & 0x7F))
            sprite_timer(n) = 0x3F;
    }
draw:
    touch_bones(n);
    time += smw_touch_sprites(n);
    smw_turn_if_blocked(n);
    draw_turning_bones(n);
    return time + (kind == WITH_SPIKES ? 0 : 5000);
}

/* ---------------------------------------------------------------- a fireball that bounces off walls ($B6) */
static void draw_bouncing_fire(u32 n)
{
    u32 k, look = V(0x14) & 2 ? 8 : 4;
    smw_draw_one_tile_from_afar(n);
    if (sprite_x_speed(n) & 0x80) look ^= 0x40;
    if (!(sprite_y_speed(n) & 0x80)) look ^= 0x80;
    scratch(0) = (u8)look;
    last_y = k = sprite_oam(n);
    oam_tile(k) = 0xAC;
    oam_look(k) = (oam_look(k) & 0x31) | (u8)look;
}

/* ---------------------------------------------------------------- two Koopa kids in a pipe ($29) */
/* Up to six tiles in one of 23 poses, for the kid or (state 6) its puppets. */
static void draw_kid_in_pipe(u32 n)
{
    int puppet = sprite_state(n) == 6;
    const u8 *at_x = puppet ? TABLE(Spr29Mode5_Draw_OAMTable_2) : TABLE(Spr29Mode5_Draw_OAMTable);
    const u8 *at_y = puppet ? TABLE(Spr29Mode5_Draw_OAMTable_4) : TABLE(Spr29Mode5_Draw_OAMTable_3);
    const u8 *tiles = puppet ? TABLE(Spr29Mode5_Draw_OAMTable_6) : TABLE(Spr29Mode5_Draw_OAMTable_5);
    const u8 *looks = puppet ? TABLE(Spr29Mode5_Draw_OAMTable_8) : TABLE(Spr29Mode5_Draw_OAMTable_7);
    const u8 *sizes = puppet ? TABLE(Spr29Mode5_Draw_OAMSizeTable_2) : TABLE(Spr29Mode5_Draw_OAMSizeTable);
    const u8 *last = puppet ? TABLE(Spr29Mode5_Draw_Index_2) : TABLE(Spr29Mode5_Draw_Index);
    u32 k, t, pose = sprite_frame(n);
    if (!smw_find_on_screen_33(n)) return;
    k = sprite_oam(n);
    scratch(2) = (u8)(pose * 6);
    for (int i = last[pose]; i >= 0; i--) {
        t = scratch(2) + (u32)i;
        oam_size(k >> 2) = sizes[t];
        k = smw_put_tile(k, at_x[t], at_y[t], tiles[t], looks[t] | 0x10);
    }
    last_y = k;
}

/* ---------------------------------------------------------------- bank $32: dolphins ($41 to $43) */
static u32 draw_dolphin(u32 n)
{
    u32 k, x, i, pose, look;
    int left = sprite_x_speed(n) >> 7;
    if (!smw_find_on_screen_32(n)) return 1700;
    k = sprite_oam(n);
    x = scratch(0);
    scratch(2) = (u8)(sprite_x_speed(n) << 1);
    oam_x(k) = (u8)(left ? x : x + 0x18);
    oam_x(k + 4) = (u8)(left ? x + 0x10 : x + 8);
    oam_x(k + 8) = (u8)(left ? x + 0x18 : x);
    pose = V(0x14) >> 3 & 1;
    oam_tile(k) = TABLE(Spr41_Draw_OAMTable)[pose];
    oam_tile(k + 4) = TABLE(Spr41_Draw_OAMTable_2)[pose];
    oam_tile(k + 8) = TABLE(Spr41_Draw_OAMTable_3)[pose];
    look = sprite_look(n) | sprite_priority | (left ? 0 : 0x40);
    for (i = 0; i < 12; i += 4) {
        oam_y(k + i) = scratch(1);
        oam_look(k + i) = (u8)look;
    }
    smw_finish_drawing(n, 2, 2);
    return 7620;
}

static u32 run_dolphin(u32 n)
{
    u32 time, speed, kind;
    if (sprite_id(n) == 0x43) { smw_own_code(AT_SMW_Spr43_Draw, n); time = 300; }
    else time = draw_dolphin(n);
    if (frozen) return time;
    smw_leave_32(n, 2);
    time += 4100;
    smw_move_32(n);
    smw_move_32(n + SPRITES);
    sprite_misc_1528(n) = V(0x1491);
    if (sprite_y_speed(n) & 0x80 || sprite_y_speed(n) < 0x3F) sprite_y_speed(n)++;
    if ((n ^ frame) & 1) time += smw_sprite_touches_level(n);
    speed = sprite_y_speed(n);
    if (!(speed & 0x80) && sprite_in_water(n)) {                /* dives, then jumps */
        if (speed) {
            speed = (speed - 8) & 0xff;
            sprite_y_speed(n) = speed & 0x80 ? 0 : (u8)speed;
        }
        if (sprite_misc_151C(n)) sprite_y_speed(n) = 0xC0;
        else {
            kind = ((u32)(sprite_id(n) - 0x41) << 1 | (sprite_state(n) & 1)) & 0xff;
            last_y = kind;
            sprite_x_speed(n) += TABLE(Spr41_MainBody_SprXSpeedTable)[kind];
            if (sprite_x_speed(n) == TABLE(Spr41_MainBody_Limit)[kind]) {
                sprite_state(n)++;
                sprite_y_speed(n) = 0xC0;
            }
        }
    }
    time += 1200;
    smw_stands_on(n);
    return time;
}

/* ---------------------------------------------------------------- what crawls around blocks: Spike Top ($2E), Sparky ($A5),
 * Hothead ($A6), and Urchins ($3A to $3C) */
static u32 draw_flame_ball(u32 n)
{
    const u8 *at_x = TABLE(Spr2E_Draw_OAMTable_2), *at_y = TABLE(Spr2E_Draw_OAMTable_3);
    const u8 *tiles = TABLE(Spr2E_Draw_OAMTable_4), *looks = TABLE(Spr2E_Draw_OAMTable_5);
    u32 k, i, x, y, eyes;
    if (sprite_id(n) == 0xA5) {
        smw_draw_one_tile_from_afar(n);
        last_y = k = sprite_oam(n);
        if (V(0x192B) == 2) {
            oam_tile(k) = 0xC8;
            oam_look(k) = TABLE(Spr2E_Draw_OAMTable)[V(0x14) >> 2 & 1] | sprite_priority;
        } else {
            oam_tile(k) = 0x0A;
            oam_look(k) ^= (u8)((V(0x14) & 0x0C) << 4);
        }
        return 3000;
    }
    if (!smw_find_on_screen_32(n)) return 1700;
    k = sprite_oam(n);
    sprite_oam(n) += 4;
    k = sprite_oam(n);
    scratch(3) = V(0x14) & 4;
    for (i = 4; i--; )
        k = smw_put_tile(k, at_x[i], at_y[i], tiles[i | scratch(3)], looks[i | scratch(3)] | sprite_priority);
    x = scratch(0);
    y = scratch(1);
    smw_finish_drawing(n, 2, 3);
    scratch(0) = (u8)x;
    scratch(1) = (u8)y;
    eyes = sprite_timer_1558(n) ? 0x19 : 9;
    scratch(2) = (u8)eyes;
    sprite_oam(n) -= 4;
    k = sprite_oam(n);
    i = sprite_state(n);
    smw_put_tile(k, TABLE(Spr2E_Draw_OAMTable_6)[i], TABLE(Spr2E_Draw_OAMTable_7)[i], eyes, 5 | sprite_priority);
    smw_finish_drawing(n, 0, 0);
    return 13400;
}

/* How long it goes on after a corner. */
static u32 corner_time(u32 n, u32 urchin, u32 others) { return sprite_id(n) == 0x3C ? urchin : sprite_id(n) == 0xA5 ? others >> 1 : others; }

/* Along a wall.  States 0 to 3 go one way round, 4 to 7 the other; each is a direction. */
static u32 crawl(u32 n)
{
    u32 way, time = 2700;
    if (!sprite_timer(n)) {                     /* is there still something to hold on to? */
        way = sprite_state(n);
        sprite_y_speed(n) = TABLE(Spr2E_MainBody_SprYSpeedTable_2)[way];
        sprite_x_speed(n) = TABLE(Spr2E_MainBody_SprXSpeedTable_2)[way];
        time += 300 + smw_sprite_touches_level(n);
        if (!(sprite_blocked(n) & 0x0F)) {
            sprite_no_sprites(n) = 8;
            sprite_timer(n) = (u8)corner_time(n, 0x38, 0x1A);
        }
    }
    if (sprite_timer(n) == corner_time(n, 0x20, 0x10)) {        /* around a corner outside */
        sprite_state(n)++;
        if (sprite_state(n) == 4) sprite_state(n) = 0;
        if (sprite_state(n) == 8) sprite_state(n) = 4;
    }
    if (sprite_blocked(n) & TABLE(Spr2E_MainBody_Table)[sprite_state(n)]) {     /* or inside */
        sprite_no_sprites(n) = 8;
        way = (u8)--sprite_state(n);
        if (way & 0x80) sprite_state(n) = 3;
        else if (way == 3) sprite_state(n) = 7;
    }
    way = sprite_state(n);
    sprite_y_speed(n) = TABLE(Spr2E_MainBody_SprYSpeedTable)[way];
    sprite_x_speed(n) = TABLE(Spr2E_MainBody_SprXSpeedTable)[way];
    if (sprite_id(n) == 0xA5) {                 /* twice as fast */
        sprite_x_speed(n) <<= 1;
        sprite_y_speed(n) <<= 1;
    }
    time += 1585;
    smw_move_32(n + SPRITES);
    smw_move_32(n);
    return time;
}

static u32 run_crawler(u32 n)
{
    u32 time, id = sprite_id(n), pose;
    if (n) last_y = n;
    time = 1800 + smw_touch_sprites(n);
    if (!(smw_random_number() | frozen)) sprite_timer_1558(n) = 0x0C;
    if (id == 0x2E) {
        pose = sprite_state(n) + (sprite_no_sprites(n) ? 8 : 0);
        last_y = pose;
        sprite_frame(n) = TABLE(Spr2E_MainBody_SprFrameTable)[pose] + (sprite_no_sprites(n) ? 0 : V(0x14) >> 3 & 1);
        sprite_look(n) = (sprite_look(n) & 0x3F) | TABLE(Spr2E_MainBody_SprPropsTable)[pose];
        smw_draw_one_tile_from_afar(n);
        time += 3100;
    } else if (id < 0xA5)
        smw_own_code(AT_SMW_Spr2E_DrawAnimated, n);
    else
        time += draw_flame_ball(n);
    if (sprite_status(n) != NORMAL) {
        sprite_misc_1528(n) = 0;
        sprite_timer_1558(n) = 0xFF;
        return time;
    }
    if (frozen) return time;
    smw_leave_32(n, 6);
    smw_touches_player(n);
    if (id == 0x2E && ((sprite_y_low(n) - V(0x1C)) & 0xff) >= 0xE0) sprite_status(n) = FREE;
    if (id == 0x2E || id == 0x3C || id >= 0xA5) return time + crawl(n);
    cpu.DB = 0x320000;
    far_sprite_code(smw_state_routine(AT_SMW_Spr2E_MainBody_Ptrs, sprite_state(n) & 1), n);
    return time;
}

/* ---------------------------------------------------------------- things that fly and bounce ($B0, $B6) */
/* A bubble for the trail. */
static void leave_bubble(u32 n)
{
    u32 k = 12;
    while (k-- && V(0x17F0 + k)) { }
    if (k & 0x80) {                             /* all places taken: they take turns */
        if (--V(0x185D) & 0x80) V(0x185D) = 0x0B;
        k = V(0x185D);
    }
    V(0x17F0 + k) = 0x0A;
    V(0x1808 + k) = sprite_x_low(n);
    V(0x18EA + k) = sprite_x_high(n);
    V(0x17FC + k) = sprite_y_low(n);
    V(0x1814 + k) = sprite_y_high(n);
    V(0x1850 + k) = 0x30;
    V(0x182C + k) = sprite_x_speed(n);
    last_y = k;
}

static u32 bounce_around(u32 n)
{
    u32 time;
    if (sprite_status(n) != NORMAL || frozen) return 200;
    if (!(((n ^ V(0x14)) & 7) | sprite_off_y(n)) && sprite_id(n) == 0xB0) leave_bubble(n);
    smw_move_sprite(n);
    smw_move_sprite_x(n);
    time = smw_sprite_touches_level(n);
    if (sprite_blocked(n) & 3) sprite_x_speed(n) = -sprite_x_speed(n);
    if (sprite_blocked(n) & 0x0C) sprite_y_speed(n) = -sprite_y_speed(n);
    smw_touches_player(n);
    smw_leave_33(n, 0);
    return time + 5200;
}
static u32 run_bouncing_fire(u32 n)
{
    draw_bouncing_fire(n);
    return 3092 + bounce_around(n);
}
static u32 run_bouncing_bubbles(u32 n)
{
    u32 k, blink = V(0x14) >> 4 & 1;
    sprite_direction(n) = sprite_x_speed(n) >> 7;
    smw_draw_one_tile(n, 0);
    scratch(0) = (u8)blink;
    last_y = k = sprite_oam(n);
    oam_tile(k) = TABLE(SprMain_B0_OAMTable)[(n & 3) * 2 + blink];
    return 3026 + bounce_around(n);
}

/* ---------------------------------------------------------------- a fish that swims up and down ($C2) */
static u32 run_swimmer(u32 n)
{
    u32 k, up;
    smw_draw_one_tile(n, 0);
    last_y = k = sprite_oam(n);
    oam_tile(k) = ((V(0x14) >> 3) + n) & 1 ? 0xEC : 0xA2;
    if (sprite_status(n) != NORMAL) { oam_look(k) |= 0x80; return 3003; }
    if (frozen) return 3003;
    smw_leave_33(n, 0);
    if (!(V(0x14) & 3)) {
        up = sprite_state(n) & 1;
        sprite_y_speed(n) += TABLE(SprMain_C2_SprYSpeedTable)[up];
        if (sprite_y_speed(n) == TABLE(SprMain_C2_Limit)[up]) sprite_state(n)++;
    }
    last_y = sprite_direction(n);
    sprite_x_speed(n) = TABLE(SprMain_C2_SprXSpeedTable)[last_y];
    smw_move_sprite_x(n);
    smw_move_sprite(n);
    k = smw_touch_sprites(n);
    smw_touches_player(n);
    return 7300 + k;
}

/* ---------------------------------------------------------------- dinosaurs that spit fire ($6E, $6F) */
static void draw_dinosaur(u32 n)
{
    const u8 *at_x = TABLE(Spr6D_Draw_OAMTable_4), *looks = TABLE(Spr6D_Draw_OAMTable_5);
    const u8 *at_y = TABLE(Spr6D_Draw_OAMTable_6), *tiles = TABLE(Spr6D_Draw_OAMTable_7);
    u32 k = sprite_oam(n), side = sprite_direction(n), pose = sprite_frame(n), t;
    for (u32 i = 4; i--; ) {
        t = side ? i : i + 4;
        k = smw_put_tile(k, at_x[t], at_y[i] + (pose != 0), tiles[(pose << 2 & 0xff) + i], looks[t]);
    }
    scratch(0x0F) = 0;
    smw_finish_drawing(n, 2, 3);
}
/* The small one: the last tile is itself, the others are its fire, up or to the side. */
static void draw_small_dinosaur(u32 n)
{
    const u8 *at_x = TABLE(Spr6D_Draw_Table), *at_y = TABLE(Spr6D_Draw_OAMTable), *tiles = TABLE(Spr6D_Draw_OAMTable_2);
    const u8 *looks = TABLE(Spr6D_Draw_OAMTable_3);
    u32 k = sprite_oam(n), pose = sprite_frame(n), end = sprite_misc_151C(n), t, i = 4;
    u32 mirror = sprite_direction(n) ? 0 : 0x40, blink = (V(0x14) & 2) << (pose == 3 ? 5 : 6);
    scratch(3) = (u8)end;
    scratch(5) = (u8)blink;
    do {
        t = pose == 3 ? i + 5 : i;
        k = smw_put_tile(k, mirror ? -at_x[t] : at_x[t], at_y[t], i == 4 ? TABLE(Spr6D_Draw_Table_2)[pose] : tiles[t],
                         (i == 4 ? mirror : mirror ^ blink) | looks[i] | sprite_priority);
        scratch(6) = (u8)i;
        i = (i - 1) & 0xff;
    } while (!((i - end) & 0x80));
    smw_finish_drawing(n, 2, TABLE(Spr6D_Draw_Table_3)[end]);
}

/* ---------------------------------------------------------------- the original's long list of comparisons for bank $33 */
static const struct { u32 code, place; } B33[] = {      /* the place in that list costs time */
    [0xC8] = {AT_SMW_SprMain_C8, 0}, [0xC7] = {AT_SMW_SprMain_C7, 1}, [0x51] = {AT_SMW_SprMain_51, 2},
    [0x1B] = {AT_SMW_SprMain_1B, 3}, [0x7A] = {AT_SMW_SprMain_7A, 5}, [0x7C] = {AT_SMW_SprMain_7C, 6},
    [0xC4] = {AT_SMW_SprMain_C4, 8}, [0xC2] = {AT_SMW_SprMain_C2, 9}, [0xC3] = {AT_SMW_SprMain_C3, 10},
    [0xC1] = {AT_SMW_SprMain_C1, 11}, [0xC0] = {AT_SMW_SprMain_C0, 12}, [0xBF] = {AT_SMW_SprMain_BF, 13},
    [0xBE] = {AT_SMW_SprMain_BE, 14}, [0xBD] = {AT_SMW_SprMain_BD, 15}, [0xBC] = {AT_SMW_SprMain_BC, 16},
    [0xB8] = {AT_SMW_SprMain_B7, 17}, [0xB7] = {AT_SMW_SprMain_B7, 18}, [0xB9] = {AT_SMW_SprMain_B9, 19},
    [0xBA] = {AT_SMW_SprMain_BA, 20}, [0xBB] = {AT_SMW_SprMain_BB, 21}, [0xB3] = {AT_SMW_SprMain_B3, 22},
    [0xB2] = {AT_SMW_SprMain_B2, 23}, [0xAE] = {AT_SMW_SprMain_AE, 24}, [0xB6] = {AT_SMW_SprMain_B6, 25},
    [0xB0] = {AT_SMW_SprMain_B0, 26}, [0xB1] = {AT_SMW_SprMain_B1, 27}, [0xAC] = {AT_SMW_SprMain_AC, 28},
    [0xAD] = {AT_SMW_SprMain_AC, 29}, [0xAB] = {AT_SMW_SprMain_AB, 30}, [0xAA] = {AT_SMW_SprMain_AA, 31},
    [0xA9] = {AT_SMW_SprMain_A9, 32}, [0xA8] = {AT_SMW_SprMain_A8, 33}, [0xA1] = {AT_SMW_SprMain_A1, 34},
    [0xA2] = {AT_SMW_SprMain_A2, 35},
};

/* Returns 0 if the sprite needs its exact time and has to be run by the original. */
int smw_run_bank_33(u32 n, u32 *time)
{
    u32 id = sprite_id(n), bank = cpu.DB;
    if (id >= sizeof B33 / sizeof B33[0] || !B33[id].code) return 0;
    *time += 252 + 38 * B33[id].place;
    cpu.DB = 0x330000;
    sprite_code(B33[id].code, n);
    cpu.DB = bank;
    return 1;
}

/* ================================================================ glue */
ROUTINE(SMW_RunSpriteMainB33, RTL, 0)
{
    u32 time = 0;
    if (!smw_run_bank_33(c->X, &time)) return GENERATED;
    spend_time(c, time);
    return DONE;
}

ROUTINE(SMW_SprMain_LavaBubble, RTS, 0) { spend_time(c, run_bubble(c->X)); return DONE; }
ROUTINE(SMW_SprMain_FloatingGhost, RTS, 0) { spend_time(c, run_flying_ghost(c->X)); return DONE; }
ROUTINE(SMW_ThwompDraw, RTS, 0)
{
    spend_time(c, sprite_misc_1528(c->X) ? 11768 : 11200);
    draw_thwomp(c->X);
    return DONE;
}

ROUTINE(SMW_SprMain_AA, RTS, 0) { spend_time(c, smw_in_bank_31(run_fish, c->X)); return DONE; }
ROUTINE(SMW_SprMain_BC, RTS, 0) { spend_time(c, smw_in_bank_31(run_statue, c->X)); return DONE; }
ROUTINE(SMW_SprMain_A2, RTS, 0) { spend_time(c, smw_in_bank_31(run_toy_koopa, c->X)); return DONE; }
ROUTINE(SMW_SprA2_Body, RTS, 11000) { draw_toy_koopa(c->X); return DONE; }
ROUTINE(SMW_SprMain_BB, RTS, 0) { spend_time(c, smw_in_bank_31(run_moving_block, c->X)); return DONE; }
ROUTINE(SMW_SprMain_C3, RTS, 0) { spend_time(c, smw_in_bank_31(run_big_fish, c->X)); return DONE; }
ROUTINE(SMW_SprMain_B0, RTS, 0) { spend_time(c, smw_in_bank_31(run_bouncing_bubbles, c->X)); return DONE; }
ROUTINE(SMW_SprMain_B6, RTS, 0) { spend_time(c, smw_in_bank_31(run_bouncing_fire, c->X)); return DONE; }
ROUTINE(SMW_SprMain_C2, RTS, 0) { spend_time(c, smw_in_bank_31(run_swimmer, c->X)); return DONE; }
ROUTINE(SMW_Spr6D_Draw, RTS, 0)
{
    u32 n = c->X;
    if (!smw_find_on_screen_33(n)) { spend_time(c, 1400); return DONE; }
    scratch(2) = sprite_direction(n);
    scratch(4) = sprite_frame(n);
    spend_time(c, sprite_id(n) != 0x6F ? 11043 : 5038 + 1250 * (4 - (s8)sprite_misc_151C(n)));
    if (sprite_id(n) == 0x6F) draw_small_dinosaur(n); else draw_dinosaur(n);
    return DONE;
}
ROUTINE(SMW_SprB6_Draw, RTS, 3066) { draw_bouncing_fire(c->X); return DONE; }
ROUTINE(SMW_Spr29Mode5_Draw, RTS, 0)
{
    spend_time(c, 50 + 1350u * TABLE(Spr29Mode5_Draw_Index)[sprite_frame(c->X)]);
    draw_kid_in_pipe(c->X);
    return DONE;
}
ROUTINE(SMW_DryBones_Draw, RTS, 0)
{
    spend_time(c, sprite_id(c->X) == 0x31 ? 2712 : sprite_frame(c->X) == 2 ? 9600 : 8700);
    if (sprite_id(c->X) == 0x31) smw_draw_one_tile_from_afar(c->X);
    else draw_dry_bones(c->X);
    return DONE;
}
ROUTINE(SMW_SprMain_DryBones, RTS, 0)
{
    if (sprite_status(c->X) != NORMAL || sprite_misc_1534(c->X)) return GENERATED;       /* in pieces */
    spend_time(c, run_dry_bones(c->X));
    c->X = this_sprite;
    return DONE;
}
ROUTINE(SMW_Spr41_MainBody, RTL, 0) { spend_time(c, smw_in_bank_31(run_dolphin, c->X)); return DONE; }
ROUTINE(SMW_Spr2E_MainBody, RTL, 0) { spend_time(c, smw_in_bank_31(run_crawler, c->X)); return DONE; }
