/* Super Mario Bros. 2: the player: buttons, speed, climbing, lifting and throwing, touching the level. */
#include "smb2.h"

#define walk_timer           V(0x0084)          /* until the next picture of walking */
#define walk_picture         V(0x009B)
#define hurt_time            V(0x0085)
#define state_timer          V(0x0082)
#define slippery             V(0x0624)          /* $0F on ice */
#define float_time           V(0x04CA)          /* how long the princess can still float */
#define charge               V(0x04CB)          /* grows while the player ducks: a higher jump */
#define sinking              V(0x04E0)          /* in quicksand */
#define picture_stays        V(0x078C)
#define next_area_mode       V(0x0536)
#define physics(i)           V(0x054E + (i))    /* of the character: jumps, gravity, top speeds */
#define probe_kind           scratch(7)
#define probe_number         scratch(8)
#define CHARGED              SPEED(0x3C, 0x30)

static u32 absolute(u32 speed) { return speed & 0x80 ? 0x100 - speed : speed; }

/* The buttons A and X, B and Y mean the same or not: a choice in the menu, kept with the saved games. */
static void sort_buttons(void)
{
    u32 more = buttons_held_2 & 0xC0, more_new = buttons_new_2 & 0xC0;
    if (!sram[6]) {
        buttons_held |= more;
        buttons_new |= more_new;
    } else {
        buttons_held = (u8)(((buttons_held | (buttons_held & 0x80) >> 1) & 0x7F) | more);
        buttons_new = (u8)(((buttons_new | (buttons_new & 0x80) >> 1) & 0x7F) | more_new);
        scratch(0) = (u8)more_new;
    }
}

/* ---------------------------------------------------------------- moving */

/* direction 0: sideways, 10: up or down */
static void move(u32 direction)
{
    u32 speed = V(0x003C + direction), push = V(0x04CC + direction), way, size, part, minus, place, sign;

    if (EUROPE) {                                           /* 1.17 times as fast, for 50 frames a second */
        way = absolute(speed) * 300 >> 4;
        if (speed & 0x80) way = 0u - way;
        way = (way + (push << 4) - (push & 0x80 ? 0x1000 : 0)) & 0xFFFF;
        set_word(0, way);
        minus = way & 0x8000;
        size = minus ? 0x10000 - way : way;
    } else {
        way = (speed + push) & 0xFF;
        minus = way & 0x80;
        size = absolute(way) << 4;
    }
    part = V(0x0407 + direction) + (size & 0xFF);
    V(0x0407 + direction) = (u8)part;
    way = (size >> 8) + (part >> 8);
    if (minus) way = (0u - way) & 0xFF;
    sign = way & 0x80 ? 0xFF : 0;
    place = V(0x0028 + direction) + way;
    V(0x0028 + direction) = (u8)place;
    place = V(0x0014 + direction) + sign + (place >> 8);
    V(0x0014 + direction) = (u8)place;
    left.carry = place >> 8;
    V(0x04CC + direction) = 0;
    left.x = direction;
    left.y = sign;
}

static void move_x(void)
{
    move(0);
    if (!horizontal_area) body_x_page(0) = 0;
}
static void move_y(void) { move(10); }

static void gravity(void)
{
    u32 speed = body_y_speed(0), more = physics(8);

    if (sinking >= 2 && physics(10)) {
        body_y_speed(0) = (u8)(speed + physics(10));
    } else {
        if (buttons_held & 0x80) {                          /* falls more slowly while the button is held */
            more = physics(9);
            if (!((speed - 0xFC) & 0x80) && float_time) {
                float_time--;
                body_y_speed(0) = rom_at(0x119B69)[frame >> 3 & 3];
                return;
            }
        }
        if (speed & 0x80 || speed < 0x39) body_y_speed(0) = (u8)(speed + more);
    }
    if (float_time != physics(7)) float_time = 0;
}

static void jump(void)
{
    u32 fast = absolute(body_x_speed(0)) >= 8, charged = charge >= CHARGED;

    if (sinking >= 2 && physics(6)) {
        body_y_speed(0) = physics(6);
    } else {
        body_y_part(0) = 0;
        if (charged) { fast = 0; buttons_held = 0; }
        body_y_speed(0) = physics(fast << 2 | charged << 1 | player_carries);
        float_time = physics(7);
    }
    charge = 0;
}

static void walk_animation(void)
{
    if (player_ducks) return;
    if (player_in_air) {
        left.carry = character == LUIGI;
        if (character != LUIGI) return;
    }
    if (!walk_timer) {
        if (player_in_air) walk_timer = 2;
        else if (slippery) walk_timer = 5;
        else {
            walk_timer = rom_at(0x119B6F)[absolute(body_x_speed(0)) >> 3];
            left.carry = absolute(body_x_speed(0)) >> 2 & 1;
        }
        picture_stays = 2;
        if (--V(0x078B) & 0x80) V(0x078B) = 2;
        if (--walk_picture & 0x80) walk_picture = 1;
    }
    player_picture = rom_at(0x119B79)[walk_picture];
}

static void slow_down(void)
{
    u32 left_way = body_x_speed(0) >> 7, speed;

    if (player_in_air) return;
    if (!(frame & slippery)) {
        speed = (body_x_speed(0) + rom_at(0x119B6D)[left_way]) & 0xFF;
        if (!((speed ^ rom_at(0x119B67)[left_way]) & 0x80)) speed = 0;
        body_x_speed(0) = (u8)speed;
    }
    if (!player_ducks && player_picture != 9) {
        player_picture = 2;
        walk_timer = walk_picture = V(0x078B) = 0;
    }
}

/* ---------------------------------------------------------------- throwing */

static void throw_it(void)
{
    u32 n = carried_slot, x, how, fast = absolute(body_x_speed(0)) >= 8;

    player_picture = 9;
    walk_picture = 2;
    walk_timer = 10;
    player_carries--;
    sound_0 = 0x31;
    V(0x04AF) = 0;
    player_ducks = 0;
    buttons_new = 0;
    how = scratch(1) = (u8)((object_type(n) <= 0x36) << 1 | fast);
    if (!how) {                                             /* big things are put down beside the player */
        x = object_x(n) + TABLE(ThrowCarriedObject_ObjXTable)[player_facing];
        object_x(n) = (u8)x;
        if (horizontal_area) object_x_page(n) = (u8)(object_x_page(n) + player_facing - 1 + (x >> 8));
    }
    object_y_speed(n) = TABLE(ThrowCarriedObject_ObjYSpeedTable)[how];
    object_x_speed(n) = TABLE(ThrowCarriedObject_ObjXSpeedTable)[how << 1 | player_facing];
    object_thrown(n) = 1;
    object_carried(n) = 0;
    object_touches(n) = 0;
}

/* Is there room in front of the player for what is carried? */
static void throw_if_room(void)
{
    u32 n = carried_slot, type = object_type(n), kind = 2, probe;

    if (object_state(n) == RISES_AWAY) return;
    if (type >= 0x37) {
        if (type == 0x39) kind = 0;
        probe_kind = (u8)kind;
        probe = TABLE(LimitPlayerSpeedAndThrow_Index)[player_facing << 1 | player_ducks];
        if (absolute(body_x_speed(0)) >= 8) probe++;
        if (smb2_is_solid(smb2_tile_at(0, probe), kind)) return;
    }
    throw_it();
}

static void limit_speed_and_throw(void)
{
    u32 type = object_type(carried_slot), load = 0, most, least;

    if (sinking >= 2) load = 2;
    else if (player_carries && (type < 0x32 || type == 0x39 || type == 0x3A)) load = 1;
    most = physics(11 + load);
    least = physics(14 + load);
    if (buttons_held & 0x40) {                              /* runs */
        most += most >> 1;
        least += least >> 1 | 0x80;
    }
    if ((most - body_x_speed(0)) & 0x80) body_x_speed(0) = (u8)most;
    if (!((least - body_x_speed(0)) & 0x80)) body_x_speed(0) = (u8)least;
    if ((buttons_new & 0x40) && player_carries) throw_if_room();
}

/* ---------------------------------------------------------------- buttons */

static void slow_down_and_throw(void)
{
    slow_down();
    limit_speed_and_throw();
}

static void walk_jump_duck(void)
{
    walk_animation();
    if (!player_in_air) {
        if (player_ducks) {
            if (state_timer) { slow_down_and_throw(); return; }
            player_ducks--;
        }
        if (buttons_new & 0x80) {
            player_in_air++;
            player_picture = 6;
            jump();
            sound_1 = 1;
            picture_stays = 0;
        }
        if (V(0x04B2)) { slow_down_and_throw(); return; }
        if (!sinking && (buttons_held & 4) && !V(0x0778)) {
            player_ducks++;
            picture_stays = 0;
            player_picture = 4;
            if (!player_in_air) {
                if (charge < CHARGED && ++charge == CHARGED) sound_3 = 0x2D;
                slow_down_and_throw();
                return;
            }
        }
    }
    if (charge < CHARGED) charge = 0;
    if (!(buttons_held & 3)) { slow_down_and_throw(); return; }
    player_facing = buttons_held & 1;
    if (!(slippery >> 2 & frame)) body_x_speed(0) += rom_at(0x119B67)[player_facing];
    charge = 0;
    limit_speed_and_throw();
}

/* ---------------------------------------------------------------- the level */

/* Looks at the next one of the player's eight points: feet, head (or the other way), right, left. */
static void touch_point(void)
{
    u32 k = probe_kind, tile = smb2_tile_at(0, probe_number), side = rom_at(0x119B8A)[k];

    if (smb2_is_solid(tile, side)) {
        if (side) {
            if (tile == 0x2E) scratch(14) = (u8)side;       /* spikes */
            else if (tile == 0x26) scratch(12) = (u8)side;  /* ice */
        }
        if (tile - 0x60 < 2) scratch(10) = (u8)((tile - 0x60) << 1 | side);     /* a conveyor belt */
        body_touches(0) |= rom_at(0x119B92)[k];
    }
    probe_kind++;
    probe_number++;
}
static void touch_two(void) { touch_point(); touch_point(); }
static void skip_two(void) { probe_kind += 2; probe_number += 2; }

static int can_be_climbed(u32 probe)
{
    u32 tile = smb2_tile_at(0, probe), i;
    for (i = 0; i < 12; i++) if (rom_at(0x119B50)[i] == tile) return 1;
    return 0;
}

/* Vines, ladders and cherries behind the player.  Returns 1 if the player begins to climb. */
static int touch_background(Cpu *c)
{
    if (!can_be_climbed(TABLE(Tbl11_CB07)[0] + !(frame & 1))) {
        if (scratch(0) != 0x4E) return 0;
        left.y = 0xFF;
        c->X = 0;
        if (++V(0x062A) == 5) {                             /* the fifth cherry */
            V(0x062A) = 0;
            smb2_call(c, AT_SMB2_SpawnCherryReward, 0, 0);
        }
        sound_3 = 0x3B;
        V(0x0212) = (scratch(6) + 8) & 0xF0;
        smb2_call_far(c, AT_SMB2_SetTileAndQueue, c->X, 0x40);
        return 0;
    }
    if (!(buttons_held & 12) || player_carries || ((body_x(0) + 4) & 15) >= 8) return 0;
    player_state = CLIMBS;
    picture_stays = 0;
    player_in_air = player_ducks = 0;
    player_picture = 10;
    left.y = left.carry = 0;
    return 1;
}

/* Sinks into quicksand: returns 1 at its surface, 4 or more in it, or 0 if it is none. */
static u32 sink(Cpu *c)
{
    u32 tile = scratch(0), y = body_y(0) & 15;

    if (tile != 0x92 && tile != 0x93) return 0;
    body_y_speed(0) = tile == 0x92 ? 1 : 8;
    if (!sinking) V(0x04EC) = body_y(0) & 0x10;
    if ((V(0x04EC) ^ body_y(0)) & 0x10) {
        if (y >= 12) {
            state_timer = 0;
            left.y = y;
            smb2_call_far(c, AT_SMB2_KillPlayer, 1, 0);
        }
        y = 4;
    }
    return y < 4 ? 1 : y;
}

/* A second look at the block above the one the player stands on: something to pull out, or a door. */
static void look_at_block_in_front(Cpu *c)
{
    u32 y = scratch(6) - 0x10u, page = scratch(4), row, tile, high = horizontal_area, at, i;
    const u8 *limits = rom_at(0x119BB6);

    scratch(6) = V(0xE6) = (u8)y;
    page = scratch(4) = scratch(1) = (u8)(page - (y >> 31));
    scratch(2) = scratch(3);
    scratch(15) = row = y & 0xFF;
    if (page & 0x80) {
        row = page;
    } else {
        row += page << 4 & 0xFF;
        if (row >= 0xF0) { row = (row + 0x10) & 0xFF; page++; }
    }
    scratch(1) = (u8)page;
    V(0xE6) = (u8)row;
    V(0xE9) = scratch(1 + high);
    if (scratch(2) >= limits[1 + high] || scratch(1) >= limits[high]) return;

    V(0x02F5) = (u8)high;
    page = V(0xE9);
    at = V(0xE7) = V(0xE6) + V(0xE5);
    scratch(2) = (in_sub_area ? 0 : TABLE(AreaPageBase)[area]) + TABLE(PagePtrHi)[page];
    scratch(1) = TABLE(PagePtrLo)[page];
    set_word(0xC4, word(1) + 0x7000);
    V(0xC6) = TABLE(PagePtrBank)[page];
    at += word(1) + ((TABLE(PagePtrBank)[page] & 1) << 16);
    tile = V(at);
    if (V(at + 0x7000) && tile != 0x2B && tile != 0x2A) tile = TABLE(TileAboveRemap)[tile];
    scratch(0) = (u8)tile;
    left.y = V(0xE7);
    if (player_carries) {
        left.y = object_type(carried_slot);
        if (left.y != 0x3D) return;
    }
    if (in_sub_area != 2) {
        for (i = 8; i-- > 0; ) {
            if (tile != rom_at(0x119BAE)[i]) continue;
            left.y = i;                                     /* a door */
            left.carry = 1;
            smb2_call(c, AT_SMB2_CheckEnterDoor, in_sub_area, tile);
            return;
        }
        left.y = 0xFF;
    }
    if (!(buttons_new & 0x40) || tile >= 0x4D || tile < 0x43) return;
    tile -= 0x43;
    if (in_sub_area == 2) {                                 /* two coins from each visit of subspace */
        tile = 2;
        if (V(0x0621) < 2) { V(0x0622)++; tile = 0; }
    }
    scratch(9) = (u8)(tile + 4);
    left.carry = 0;
    smb2_call(c, V(0x04AE) ? AT_SMB2_PluckObjectFromTile : AT_SMB2_CheckEnterDoor, in_sub_area, tile + 4);
}

/* On the floor: ducking on a jar, pulling out sand. */
static void look_at_floor(Cpu *c)
{
    u32 tile = scratch(0), jar = 0;

    if (!player_carries && player_ducks) {
        if (in_sub_area == 2) jar = tile == 0x6F ? 1 : 0;
        else jar = tile == 0x6E ? 2 : tile == 0x6A ? 3 : 0;
        if (jar && ((body_x(0) + 4) & 15) < 8) {
            u32 x = body_x(0) + 8;
            sound_3 = 0x4D;
            body_x_speed(0) = 0;
            player_state = GOES_DOWN;
            V(0x04EF) = (u8)(jar - 1);
            body_x(0) = x & 0xF0;
            if ((x >> 8) && horizontal_area) body_x_page(0)++;
            return;
        }
    } else if (!player_carries && (buttons_new & 0x40) && ((body_x(0) + 6) & 15) < 12 &&
               (tile == 0x9D || (tile >= 0x64 && tile < 0x68))) {
        scratch(9) = (u8)(tile == 0x9D ? 14 : tile - 0x64);
        left.y = 0;
        left.carry = 1;
        smb2_call(c, AT_SMB2_PluckObjectFromTile, 0, scratch(9));
        return;
    }
    if (!player_ducks) look_at_block_in_front(c);
}

/* Returns 1 if the player begins to climb. */
static int touch_level(Cpu *c)
{
    u32 inside;

    body_touches(0) = 0;
    slippery = 0;
    probe_kind = scratch(10) = scratch(12) = scratch(14) = 0;
    if (touch_background(c)) return 1;
    probe_number = TABLE(Tbl11_CAFD)[player_ducks << 1 | player_carries];
    if ((body_y_speed(0) + body_y_push(0)) & 0x80) {        /* goes up */
        touch_two();
        skip_two();
        inside = body_touches(0);
    } else {
        skip_two();
        touch_two();
        inside = 0;
        if (!body_touches(0)) {
            sinking = world == 1 || world == 5 ? (u8)sink(c) : 0;
            player_in_air = !sinking;
        } else {
            sinking = 0;
            inside = EUROPE ? (body_y(0) & 15) < 5 : !(body_y(0) & 12);
            if (inside) {                                   /* on the floor */
                player_in_air = 0;
                body_y(0) &= 0xF0;
                if (scratch(10) & 1) body_x_push(0) = TABLE(PlayerTileCollision_04CCTable)[scratch(10) >> 1];
                scratch(10) >>= 1;
                if (scratch(12) & 1) slippery = 15;
                scratch(12) >>= 1;
                look_at_floor(c);
            }
        }
    }
    if (inside) {
        body_y_speed(0) = body_y_push(0) = 0;
        if (!star_time) {
            u32 spikes = scratch(14) & 1;
            scratch(14) >>= 1;
            if (spikes) {
                V(0x0429) = V(0x0428);
                slot = (u8)(slot >> 1 | 0x80);              /* no object: only its sign counts */
                left.carry = 0;
                smb2_call(c, AT_SMB2_DamagePlayer, 0, 0);
            }
        }
    }
    V(0x006E) = 2;
    if (!((body_x_speed(0) + body_x_push(0)) & 0x80)) {
        V(0x006E) = 1;
        skip_two();
    }
    touch_two();
    if (body_touches(0) & 3) smb2_stop_player_at_wall();
    return 0;
}

static void stop_at_edge(void)
{
    u32 x = V(0x0428), way = V(0x006E);
    if (!horizontal_area || (way == 1 ? x < 0xE8 : x >= 8)) return;
    body_touches(0) |= rom_at(0x119BB8)[way];
    smb2_stop_player_at_wall();
}

/* ---------------------------------------------------------------- states */

/* With a byte that only a changed saved game has: flying anywhere, and a star.  Returns 1 while it flies. */
static int test_mode(void)
{
    if (buttons_new_2 & 0x80) V(0x0214) = (V(0x0214) & 1) ^ 1;
    if (buttons_new_2 & 0x40) {
        star_time = 0x30;
        V(0x04C4) = 2;
        health = 0x3F;
        music = 13;
    }
    if (!V(0x0214)) return 0;
    body_y_speed(0) = TABLE(DebugFreeRoamMove_PlayerYSpeedTable)[buttons_held & 15];
    move_y();
    body_x_speed(0) = TABLE(DebugFreeRoamSpeedX)[buttons_held & 15];
    move_x();
    return 1;
}

static void normal(Cpu *c)
{
    sort_buttons();
    if (sram[7] && test_mode()) return;
    left.x = 0;
    gravity();
    walk_jump_duck();
    if (touch_level(c)) return;
    stop_at_edge();
    move_y();
    move_x();
}

/* The pictures of climbing are one picture and its mirror image. */
static void turn_while_climbing(void)
{
    if (frame & 7) return;
    player_facing ^= 1;
    sound_0 = 0x30;
}

static void climbing(void)
{
    u32 way = buttons_held >> 2 & 3;

    if (way == 2) turn_while_climbing();
    body_y_speed(0) = TABLE(Tbl11_CBF1)[way];
    body_x_speed(0) = rom_at(0x119B4D)[buttons_held & 3];
    left.y = buttons_held & 3;
    left.carry = 1;
    if (((body_x(0) + 4) & 15) >= 8) { player_state = NORMAL; return; }
    left.x = 0;
    if (!can_be_climbed(TABLE2(0xCB08, 0xCBD2)[0] + !(body_y_speed(0) & 0x80))) {
        left.y = 0xFF;
        left.carry = 0;
        if (!(body_y_speed(0) & 0x80)) { player_state = NORMAL; return; }
        body_y_speed(0) = 0;
    }
    move_x();
    move_y();
}

static void lifting(void)
{
    u32 n = carried_slot, step = object_carried(n), time;

    if (state_timer) return;
    left.x = n;
    left.y = step;
    left.carry = step >= 2;
    if (step < 2) {
        player_state = NORMAL;
        player_in_air++;
        player_ducks++;
        return;
    }
    object_carried(n)--;
    player_picture = TABLE(PlayerState_Lifting_PlayerFrameTable)[step];
    time = V(0x0546 + step);
    if ((object_state(n) == RISES_AWAY || object_type(n) == 0x32) && !(rom_at(0x119B3F)[step] & 0x80))
        time = rom_at(0x119B3F)[step];
    left.carry = object_state(n) == RISES_AWAY || object_type(n) >= 0x32;
    state_timer = (u8)time;
}

/* Has the player's height on the screen come to this line? */
static int is_at(u32 line)
{
    u32 y = V(0x042B), away = (y - line) & 0xFF;
    left.carry = y >= line;
    if (!EUROPE) return !away;
    if ((y ^ line) & 0x80) return 0;
    return !away || !((away ^ body_y_speed(0)) & 0x80);     /* or beyond it: the steps are bigger */
}

/* Climbs out of the screen, or into the next area. */
static void climbs_out(void)
{
    u32 down = left.y = body_y_speed(0) >> 7;

    if (V(0x042A) == rom_at(0x119B5C)[down] && is_at(rom_at(0x119B5E)[down])) {
        V(0x0627)++;
        next_area_mode = 3;
        return;
    }
    if (!V(0x042A) && is_at(rom_at(0x119B60)[down])) { player_state = CLIMBS; return; }
    if (down) turn_while_climbing();
    move_y();
}

static void goes_down(Cpu *c)
{
    V(0x0064) = 0x20;
    if (++body_y(0) & 15) return;
    smb2_call_far(c, AT_SMB2_SavePlayerTransitionPos, 0, 0);
    next_area_mode = 2;
    if (V(0x04EF)) left.carry = 1;
    if (!V(0x04EF)) V(0x04ED) = 4;
    else if (V(0x04EF) == 1) in_sub_area = 1;
    else V(0x0627) = V(0x04EF);
}

static void comes_up(void)
{
    V(0x0064) = 0x20;
    body_y(0)--;
    if ((body_y(0) & 15) == 15) sound_3 = 0x4E;
    left.carry = (body_y(0) & 15) == 15;
    if (!(body_y(0) & 15)) player_state = NORMAL;
}

/* After the last enemy of a world: into the open door. */
static void walks_away(void)
{
    if (!state_timer) { player_state = NORMAL; return; }
    move_y();
    if (!body_touches(0)) return;
    V(0x0064) = 0x20;
    body_x_speed(0) = SPEED(4, 3);
    player_facing = 1;
    move_x();
    walk_animation();
}

static void dies(void)
{
    u32 speed;

    if (state_timer) return;
    if (V(0x042A) == 2) {
        player_picture = 2;
        left.y = V(0x04ED) = --V(0x04EE) ? 1 : 2;           /* another try, or the end */
        left.carry = 1;
        return;
    }
    move_y();
    speed = body_y_speed(0);
    if (!(speed & 0x80)) left.carry = speed >= 0x39;
    if (speed & 0x80 || speed < 0x39) body_y_speed(0) += 2;
}

static void changes_size(void)
{
    int i;

    if (!state_timer) {
        left.y = player_picture;
        left.carry = left.y >= 10;
        player_state = left.y == 10 ? CLIMBS : NORMAL;
        return;
    }
    hurt_time++;
    for (i = 4; i >= 0; i--) if (rom_at(0x119B62)[i] == state_timer) { player_small ^= 1; break; }
    left.y = (u32)i & 0xFF;
    left.carry = state_timer >= rom_at(0x119B62)[i < 0 ? 0 : i];
}

void smb2_update_player(Cpu *c)
{
    if (player_state < 2) {
        left.y = 0x10;
        if ((health <= 0x10) != player_small) {
            if (in_sub_area != 2) {
                left.y = player_small;
                sound_0 = rom_at(0x119B3F)[left.y];
            }
            state_timer = 0x1E;
            player_state = CHANGES_SIZE;
        }
    }
    V(0x0064) = 0;
    smb2_jump_table(AT_SMB2_RunPlayerState_Ptrs, player_state);
    switch (player_state) {
    case NORMAL: normal(c); break;
    case CLIMBS: climbing(); break;
    case LIFTS: lifting(); break;
    case CLIMBS_OUT: climbs_out(); break;
    case GOES_DOWN: goes_down(c); break;
    case COMES_UP: comes_up(); break;
    case WALKS_AWAY: walks_away(); break;
    case DIES: dies(); break;
    case CHANGES_SIZE: changes_size(); break;
    }
}

/* ================================================================ glue */

ROUTINE(SMB2_UpdatePlayer, RTL, 24000)
{
    left.x = c->X;
    left.y = c->Y;
    smb2_update_player(c);
    c->X = left.x;
    c->Y = left.y;
    c->CF = left.carry;
    return DONE;
}

ROUTINE(SMB2_ApplyPlayerPhysicsY, RTS, 800) { move_y(); c->X = 10; c->Y = left.y; c->CF = left.carry; return DONE; }
ROUTINE(SMB2_ApplyPlayerPhysicsX, RTS, 900) { move_x(); c->X = 0; c->Y = left.y; c->CF = left.carry; return DONE; }
