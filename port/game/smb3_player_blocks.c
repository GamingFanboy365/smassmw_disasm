/* Super Mario Bros. 3: the player touches the level: walls, floors, ceilings, slopes, pipes, spikes. */
#include "smb3_level.h"

/* The original leaves the last index in X, and a later routine stores it.  So some functions here
 * set c->X although they do not use it. */

#define kneeling_time        V(0x0570)
#define touched_block(n)     V(0x0602 + (n))    /* 0 is the one behind the player */
#define PLAYER_BLOCK(n)      (first_solid(near_quarter(n)) <= near_block(n))

/* ---------------------------------------------------------------- one block */

static void ask_for_block_change(u32 how)
{
    map_event = (u8)how;
    V(0x052A) = scratch(0x0C);
    V(0x052B) = scratch(0x0D) & 0xF0;
    V(0x0528) = scratch(0x0E);
    V(0x0529) = scratch(0x0F) & 0xF0;
}

/* Hits a block from below, from the side or with the tail.  Returns 0 if it is not one that does something. */
static int bumps(u32 n)
{
    const u8 *first = ROM(PlayerBumpTile_Table_3), *count = ROM(PlayerBumpTile_Limit);
    int kind = 3;
    if (n == 4 || player_y_speed >= 0x80) kind = blocks_kind == 8 ? 7 : 6;
    for (; kind >= 0; kind--) {
        u32 k = (u8)(near_block(n) - first[kind]);
        if (k >= count[kind]) continue;
        scratch(5) = (u8)(k + ROM(PlayerBumpTile_Temp05Table)[kind]);
        if (ROM(PlayerBumpTile_Table_6)[n] & ROM(PlayerBumpTile_Table_4)[kind]) return 1;
    }
    return 0;
}

static void bump_block(Cpu *c, u32 n)
{
    if (!bumps(n)) return;
    c->X = n;
    call_near(c, AT_SMB3_PlayerBumpTile);
}

/* What happens at once when the player touches a block: coins, the blue switch, blocks to bump.  n is the point:
 * 0 and 1 are the feet or the head. */
static void touch_block(Cpu *c, u32 n)
{
    enum { WHITE_BLOCK = 0x32, COIN = 0x40, SWITCH = 0xF2 };
    u32 block = near_block(n);

    if (!in_shoe && block == WHITE_BLOCK && buttons_new & B_BUTTON && n != 3 && !map_event) {
        c->X = n;
        call_near(c, AT_SMB3_FindFreeObjSlotX);     /* to be carried as an object */
        if (c->X < 0x80) {
            tail_swipe = 0;
            ask_for_block_change(2);
            c->X = n;
            return;
        }
        c->X = n;
        block = near_block(n);
    }
    if (block == COIN) {
        ask_for_block_change(1);
        c->X = n;
        call_far(c, AT_SMB3_SetBitInTable1E04);     /* it stays taken */
        sound_3 = 1;
        near_block(1) = 0;
    } else if (block == SWITCH && n < 2 && map_event != 9) {
        ask_for_block_change(9);
        V(0x1CF3) = 16;                         /* the screen shakes */
        sound_0 = 0x0B;
        switch_time = 0x84;
        music = 4;
    } else
        bump_block(c, n);
}

/* Is one of a pair of points in a block that is solid from all sides? */
static int in_solid(Cpu *c, u32 pair)
{
    c->X = near_quarter(pair + 1);
    if (PLAYER_BLOCK(pair + 1)) return 1;
    c->X = near_quarter(pair);
    return PLAYER_BLOCK(pair);
}

/* Pushes the player out of a wall, one pixel per frame, and stops them. */
static void leave_wall(Cpu *c, const u8 *inside, u32 more, int slopes)
{
    int left = (player_x & 15) < 8;
    c->X = (u32)left + more;
    if (!((inside[c->X] + player_x) & 15)) return;
    move_object_x(0, left ? -1u : 1);
    if (left == (player_x_speed >= 0x80)) return;    /* already on the way out */
    player_x_speed = 0;
    if (slopes) { sliding = 0; leg_time++; }
}

/* ---------------------------------------------------------------- levels without slopes */

static void hit_ceiling(u32 slowest)
{
    u32 v = (u8)-V(0x1A0F);
    player_y_speed = (u8)(v < 0x80 ? v : slowest);
    sound_0 = 1;
}

static void touch_plain_blocks(Cpu *c)
{
    const u8 *down = ROM(PlayerCheckTiles_ProbeLoop_Temp09Table), *right = ROM(PlayerCheckTiles_ProbeLoop_Temp0ATable);
    u32 at = power_up && !crouching ? 0x06 : 0x26, above;

    if (player_y_speed >= 0x80) at += 16;
    if ((player_x & 15) >= 8) at += 8;
    c->X = 3;
    do {                                        /* two points at the side, two at the feet or the head */
        u32 n = c->X, block;
        c->Y = at;
        block = block_at_player(c, down[at], right[at]);
        near_block(n) = (u8)block;
        near_quarter(n) = (u8)(block >> 6);
        touch_block(c, n);
        at -= 2;
    } while ((--c->X & 0xFF) < 0x80);
    c->X &= 0xFF;

    if (in_solid(c, 2) && !stopped_by_block) {
        leg_time++;
        leave_wall(c, ROM(PlayerCheckTiles_ProbeLoop_Table), power_up ? 0 : 2, 0);
    }
    if (player_y_speed >= 0x80 && in_air) {     /* on the way up */
        if (in_solid(c, 0)) { head_hit = 1; hit_ceiling(1); }
        return;
    }
    c->X = near_quarter(1);
    if (near_block(1) < first_floor(c->X)) {
        c->X = near_quarter(0);
        if (near_block(0) < first_floor(c->X)) {    /* walks off the edge */
            if (!in_air) { player_y_speed = 0; in_air = 1; }
            return;
        }
    }
    if (V(0x1CEF)) {                            /* the part of the screen that does not scroll */
        u32 y = ((player_y - V(0x0543)) & 0xF0) + 1 + V(0x0543);
        player_y = (u8)y;
        object_y_page(0) = (u8)(y >> 8);
    } else {
        above = player_y & 15;
        if (above >= (EUROPE ? 8 : 6)) return;
        if (above > 1) player_y--;
        if (above) player_y--;
    }
    in_air = player_y_speed = V(0x05F4) = 0;
}

/* ---------------------------------------------------------------- levels with slopes */

static void look_at_point(Cpu *c, u32 n, u32 at)
{
    u32 block;
    c->X = n;
    c->Y = at;
    block = block_at_player(c, ROM(PlayerProbeTile_Temp09Table)[at], ROM(PlayerCheckTiles_ProbeFloor_Temp00Table)[at]);
    near_block(n) = (u8)block;
    near_quarter(n) = (u8)(block >> 6);
    near_slope(n) = V(0xB4);
}

static void slide(Cpu *c)
{
    enum { FASTEST = 0x40 };
    u32 slope = scratch(0x0F), v;               /* how steep: signed */

    c->X = slope;
    floor_slope = slope ? (slope ^ player_x_speed) & 0x80 : 0;
    if (swimming)
        sliding = 0;
    else {
        int uphill = sliding && ((sliding >= 0x80 ? -slope : slope) & 0x80);
        if (!uphill && !sliding && slope) {
            if (PLAYER_POWER_FLAGS & CANNOT_SLIDE || in_shoe || (buttons_held & 7) != DOWN) slope = 0;
            else player_picture = power_up ? 0x62 : 0x66;
        }
        if (sliding || slope) {
            v = sliding;
            if (!uphill) {
                v = sliding = (u8)(slope + sliding);
                if (v >= 0x80) v = (u8)-v;
                if ((s8)(v - FASTEST) >= 0) sliding = sliding < 0x80 ? FASTEST : (u8)-FASTEST;
            }
            if (--sliding >= 0x80) sliding += 2;
            player_x_speed = sliding;
        }
    }
    if (player_x_speed) push = (u8)c->X;
}

/* `at`: which column of the slope the player stands on; $52 points at the heights of every column. */
static void land_on_slope(Cpu *c, u32 at)
{
    u32 height = in_rom(0x210000 | word(0x52))[at], y;

    c->X = scratch(0x0F);
    if (in_air) {
        if ((s8)(player_y_speed - 0xE4) < 0) return;
        if ((s8)((player_y & 15) - height) < 0) return;
    }
    in_air = player_y_speed = V(0x05F4) = 0;
    scratch(0) = height & 15;
    y = (player_y & 0xF0) + scratch(0);
    player_y = (u8)y;
    slide(c);
}

static void touch_slopes(Cpu *c)
{
    const u8 *head_room = ROM(PlayerCheckTiles_Mode0563_Table);
    u32 at = crouching || !power_up ? 0x16 : 0x06, n, shape, height;

    if ((player_x & 15) < 8) at += 8;
    c->X = 3;
    do {
        n = c->X;
        look_at_point(c, n, at);
        touch_block(c, n);
        at -= 2;
    } while ((--c->X & 0xFF) < 0x80);

    /* Puts the player on the right row and looks at the block there once more. */
    enum { STAYS, UP_ONE, DOWN_ONE, OUT_OF_CEILING } move = STAYS;
    c->X = 0;
    shape = near_slope(0);
    if (shape == 4 || shape == 8)
        move = UP_ONE;
    else if (in_air || V(0x027F) || shape) {
        V(0x027F) = 0;
        c->X = 1;
        if (near_slope(1) == 7 || near_slope(1) == 4) move = OUT_OF_CEILING;
    } else if ((player_y & 15) >= 10)
        move = DOWN_ONE;
    if (move == OUT_OF_CEILING) {
        c->X = power_up && !crouching;
        move_object_y(0, -(player_y + head_room[c->X]) & 15);
    } else if (move != STAYS) {
        n = move == DOWN_ONE;
        set_split_word(0x70, 0x55, (player_y & 0xF0) + (object_y_page(0) << 8)
                       + (ROM(PlayerCheckTiles_Mode0563_PlayerYTable)[n] | ROM(PlayerCheckTiles_Mode0563_PlayerYHighTable)[n] << 8));
    }
    if (move != STAYS)
        look_at_point(c, c->X, ROM(PlayerCheckTiles_ProbeFloor_Table_3)[c->X] + (power_up ? 16 : 0));

    if (in_solid(c, 2) && !stopped_by_block) leave_wall(c, ROM(PlayerCheckTiles_ProbeFloor_Table), 0, 1);

    n = ROM(PlayerCheckTiles_ProbeFloor_Table_2)[near_slope(0)] != 0;       /* the slope at the feet or above */
    c->X = n;
    shape = near_slope(n);
    scratch(0) = (u8)(player_x + ROM(PlayerCheckTiles_ProbeFloor_Temp00Table)[0]) & 15;
    V(0x53) += shape >> 4;
    at = scratch(0) = (u8)(shape << 4 | scratch(0));
    scratch(0x0F) = ROM(PlayerCheckTiles_ProbeFloor_Temp0FTable)[shape];
    if (!n) { land_on_slope(c, at); return; }

    if (!near_slope(1)) {                       /* nothing below the feet? */
        if (in_air) return;
        look_at_point(c, 4, (player_x & 15) < 8 ? 0x22 : 0x20);
        if (near_slope(4) != 3) { player_y_speed = 0; in_air++; }
        return;
    }
    c->X = power_up && !crouching;
    scratch(0) = (u8)(player_y + head_room[c->X]) & 15;
    height = scratch(1) = in_rom(0x210000 | word(0x52))[at] >> 4;
    if (height < scratch(0)) return;
    head_hit++;
    if (player_y_speed >= 0x80) hit_ceiling(0);
    if (near_slope(1) == 3 && stopped_by_block) return;
    move_object_y(0, height - scratch(0));
}

/* Looks at the four blocks around the player. */
void touch_level(Cpu *c)
{
    head_hit = 0;
    if (pipe_travel) return;
    if (V(0x0563) && tileset != 3 && tileset != 14) {
        V(0x52) = ROM(PlayerCheckTiles_52Table)[0];
        V(0x53) = ROM(PlayerCheckTiles_53Table)[0];
    } else {
        V(0x52) = ROM(PlayerCheckTiles_52Table_2)[0];
        V(0x53) = ROM(PlayerCheckTiles_53Table_2)[0];
    }
    if (V(0x0563)) touch_slopes(c);
    else touch_plain_blocks(c);
}

/* ---------------------------------------------------------------- pipes, spikes, ice, clouds, quicksand */

/* Is the player about to go into a pipe?  Then Y says into which kind and X in which way. */
enum { NO_PIPE, AT_THE_SIDE, UP_OR_DOWN };
static int enters_pipe(Cpu *c)
{
    const u8 *way = ROM(PlayerCheckEnterPipe_Table_2);
    u32 kinds = scratch(0x0F) = ROM(PlayerCheckEnterPipe_Temp0FTable)[blocks_kind];
    u32 way_in = 2, block, k, y, x;

    if (!in_air) {                              /* into one at the side */
        block = near_block(2);
        if (((vertical_level && block == 0x9E) || block == 0xB5 || (kinds & 0x40 && block == 0xBF))
            && buttons_held & way[(player_x & 15) >= 8]) {
            c->X = (player_x & 15) >= 8;
            c->Y = vertical_level && block == 0x9E ? 2 : block == 0xB5 ? 0 : 3;
            if (!c->Y) c->Y = !V(0x1EB8);
            return AT_THE_SIDE;
        }
        block = near_block(0);
    } else {
        if (!head_hit || crouching) return NO_PIPE;
        way_in = 3;
        block = near_block(1);
    }
    scratch(0) = (u8)block;
    scratch(2) = way_in;
    k = (u8)(0xB0 - block);
    if (k < 4) {
        if (V(0x1EB8)) k &= 1;
        y = k;
    } else {
        k = (u8)(0xBE - block);
        y = 6;
        if (!(kinds & 0x80) || k >= 2) {
            k = (u8)((vertical_level ? 0x92 : 0xB4) - block);
            if (k >= 2) return NO_PIPE;
            y = 4;
        }
    }
    scratch(0) = y;
    scratch(1) = (k & 1) << 4;
    if (!(buttons_held & way[way_in]) || pipe_travel) return NO_PIPE;
    /* The player has to stand near its middle. */
    x = player_x & 15;
    if (!((x + ROM(PlayerCheckEnterPipe_Table)[in_air || V(0x0563) ? 0 : power_up ? 1 : 2]) & 16)) x -= 16;
    if ((u8)(x + scratch(1) - 3) >= 10) return NO_PIPE;
    c->X = way_in;
    c->Y = y >> 1;
    return UP_OR_DOWN;
}

/* Spikes and the like.  In the shoe the player only minds them at the head. */
static int hurts(void)
{
    enum { NONE = 0xFF, ANY_SPIKES = 0x66 };
    u32 spikes = ROM(PlayerCheckHurtTiles_Table)[blocks_kind];
    u32 ceiling = ROM(PlayerCheckHurtTiles_0603Limit)[blocks_kind];

    if (in_shoe && !head_hit) return 0;
    if (spikes != NONE)
        for (int n = 2; n >= 0; n--)
            if ((u8)(spikes - touched_block(n)) < 2) return 1;
    for (int n = 3; n >= 0; n--)
        if (near_block(n) == ceiling || near_block(n) == ANY_SPIKES) return 1;
    return 0;
}

/* Tile set 5: plants that are part of the level and change between two pictures. */
static int plant_bites(void)
{
    u32 picture = V(0x0245) != 1;
    if (tileset != 5 || V(0x0245) > 1 || in_shoe) return 0;
    for (int n = 2; n >= 0; n--)
        if (touched_block(n) == ROM(PlayerCheckHurtTiles_Table_2)[picture]
            || touched_block(n) == ROM(PlayerCheckHurtTiles_Limit)[picture]) return 1;
    return 0;
}

static void walk_on_ice(void)
{
    slippery = 0;
    if (blocks_kind != 11 || in_air) return;
    for (int n = 1; n >= 0 && !slippery; n--) {
        u32 block = near_block(n);
        if (block - 0x22 < 3 || block - 0x4A < 3) slippery = 1;
        else if (block - 0x36 < 5 || block == 0x55 || block == 0x56) slippery = 2;
    }
}

/* On a white block: down for four seconds, and the player drops behind the scenery. */
static void kneel(void)
{
    if (!(buttons_held & DOWN) || (near_block(0) - 0x25u >= 3 && near_block(1) - 0x25u >= 3)) {
        kneeling_time = 0;
        return;
    }
    if (++kneeling_time != 0xF0) return;
    behind_scenery = 0xF0;
    player_y_speed = 0;
    player_y += EUROPE ? 8 : 6;
    in_air++;
    buttons_new &= (u8)~A_BUTTON;
}

static void sink_in_quicksand(void)
{
    u32 deep;
    int n = 3;
    if (player_y_speed >= 0x80) return;
    while (n >= 0 && near_block(n) != 0x49 && near_block(n) != 0x4A) n--;
    if (n < 0) { sinking = 0; return; }
    crouching = sliding = 0;
    sinking = (sinking ? sinking : player_y) & 0xF0;
    deep = (u8)(player_y - sinking);
    if (buttons_new & A_BUTTON) {
        sound_1 = 1;
        player_y_speed = deep < 3 ? 0xD0 : 0xE0;
    } else {
        sinking++;
        player_y_speed = 6;
    }
    player_x_speed = (u8)((s8)player_x_speed >> 1);
    if (player_x_speed >= 0x80) player_x_speed++;
}

/* What the blocks around the player do to them.  Returns 0, with nothing but scratch bytes changed, if they enter a pipe. */
int feel_blocks(Cpu *c)
{
    int pipe = statue_time | tail_swipe | spinning_jump ? NO_PIPE : enters_pipe(c);
    if (pipe) call_near(c, AT_SMB3_PlayerStartPipeEntry);
    if (pipe == UP_OR_DOWN) {
        call_far(c, AT_SMB3_SetPlayerFrontFrame);
        draw_player(c);
        return 1;
    }

    if (!in_air && !switch_time) {              /* conveyor belts */
        u32 belt = ROM(PlayerCheckFloorEffects_Table)[blocks_kind];
        for (int n = 1; belt && n >= 0; n--) {
            u32 way = (u8)(belt - near_block(n));
            if (way < 2) { push = ROM(PlayerCheckFloorEffects_0569Table)[way]; break; }
        }
    }
    if (hurts()) { call_far(c, AT_SMB3_HurtPlayer); return 0; }
    if (plant_bites()) call_far(c, AT_SMB3_HurtPlayer);
    walk_on_ice();
    if (blocks_kind == 0) kneel();
    if (blocks_kind == 2 || blocks_kind == 13) sink_in_quicksand();
    if (blocks_kind == 6 && ((buttons_new | V(0xF8 + (current_player != 0))) & B_BUTTON)) {
        call_far(c, AT_SMB3_SelectBlock14ByPlayerX);        /* picks up an ice block */
        if (c->X & 0xFF) {
            c->X = (c->X - 1) & 0xFF;
            set_a(c, V(0x0529));
            call_far(c, AT_SMB3_SpawnObject35InSlot0);
        }
    }
    return 0;
}

void swing_tail(Cpu *c)
{
    if (tail_swipe != 9) return;
    c->Y = facing ? 0 : 2;
    near_block(4) = (u8)block_at_player(c, ROM(PlayerSwingHitTile_Temp09Table)[c->Y], ROM(PlayerSwingHitTile_Temp0ATable)[c->Y]);
    bump_block(c, 4);
    V(0x057D) = 1;
}

/* ================================================================ glue */

ROUTINE(SMB3_PlayerCheckTiles, RTS, 19543) { touch_level(c); return DONE; }

ROUTINE(SMB3_PlayerSwingHitTile, RTS, 121) { swing_tail(c); return DONE; }

ROUTINE(SMB3_PlayerCheckEnterPipe, RTS, 2418)
{
    if (feel_blocks(c)) c->S += 2;              /* the rest of the player's frame is left out */
    return DONE;
}
