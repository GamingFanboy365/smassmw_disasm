/* Super Mario Bros. / The Lost Levels: what happens when the player touches a coin, the axe, a vine or
 * the flagpole, a spring, a pipe or a wall. */
#include "smb1.h"

/* The block at the point that block_at() has just looked at disappears. */
static void remove_block(Cpu *c)
{
    V(word(0x06) + scratch(2)) = 0;
    call_near(c, ROM(RemoveCoin_Axe));
}

/* RemoveCoin_Axe leaves X in scratch(0): 3 when a side has touched it, or 0. */
void take_coin(Cpu *c, u32 x)
{
    sound_3 = 1;
    c->X = x;
    remove_block(c);
    V(0x0748)++;                                    /* coins in this level */
    call_near(c, ROM(GiveOneCoin));
}

void touch_axe(Cpu *c)
{
    enum { VICTORY = 2, SONG_STOPS = 0xF0 };
    V(0x0772) = 0;
    V(0x0770) = VICTORY;
    if (sound_reply(2) != 0x0B) music = SONG_STOPS;
    object_x_speed(0) = 0x18;
    for (u32 n = 0; n < 9; n++) {
        if (enemy_id(n) != BOWSER || enemy_active(n) != 1) continue;
        screen_x(1) = enemy_x(n) - V(0x073F);
        screen_y(1) = enemy_y(n);
        c->X = n;
        call_far(c, ROM(DrawBowser));
    }
    c->X = tables->block.axe >> 6;                  /* its group; the next routine leaves it in scratch(0) */
    remove_block(c);
}

/* A vine or the flagpole.  In front of the first routine are its tables: X distance and page for each side of
 * the vine, and the heights for the points at the flagpole. */
#define VINE_SIDES           (ROM(HandleClimbing) - 9)
#define VINE_PAGES           (ROM(HandleClimbing) - 7)
#define FLAG_HEIGHTS         (ROM(HandleClimbing) - 5)

static void grab_flagpole(Cpu *c)
{
    u32 points = 4;

    if (!lost_levels) walk_direction = 1;
    scroll_locked++;
    if (player_action == SLIDES_DOWN) return;
    set_a(c, CANNON_BULLET);
    call_near(c, ROM(KillEnemies));
    call_far(c, ROM(CopyTileListAt0EF4));
    music = 0xF0;
    sound_0 = 0x46;
    V(0x0713) = 0x23;
    V(0x070F) = object_y(0);
    while (points && object_y(0) < rom8(FLAG_HEIGHTS + points)) points--;
    V(0x010F) = (u8)points;
    /* An extra life if the two digits of the coins and the last one of the clock are the same. */
    if (lost_levels && V(0x07DE) == V(0x07DF) && V(0x07DE) == V(0x07EB)) V(0x010F) = 5;
    player_action = SLIDES_DOWN;
}

static void hang_on(void)
{
    u32 side, x;

    player_state = CLIMBS;
    object_x_speed(0) = V(0x0705) = 0;
    if (V(0x0398) && screen_x(1) >= 0xF8) {         /* the vine is about to leave the screen */
        x = (object_page(10) << 8 | object_x(10)) + 7;
        set_word(0x00E4, x);
        object_x(0) = (u8)x;
        object_page(0) = (u8)(x >> 8);
        walk_direction = 2;
        return;
    }
    if ((u8)(object_x(0) - left_edge_x) < 0x10) walk_direction = 2;
    side = walk_direction - 1u;
    object_x(0) = (u8)(scratch(6) * 16 + rom8(VINE_SIDES + side));
    if (!scratch(6)) object_page(0) = (u8)(right_edge_page + rom8(VINE_PAGES + side));
}

void climb_block(Cpu *c, u32 block)
{
    u32 vine = tables->block.vine;

    if (scratch(4) < 6 || scratch(4) >= 10) return;     /* not in its middle */
    if (block == vine - 2 || block == vine - 1) {       /* the flagpole and its top */
        if (player_action != WALKS_TO_CASTLE) grab_flagpole(c);
    } else if (block == vine && object_y(0) < 0x20)
        player_action = CLIMBS_VINE;
    hang_on();
}

void land_on_spring(void)
{
    V(0x0709) = 0x70;
    if (lost_levels) V(0x070A) = 0x70;
    V(0x06DB) = EUROPE ? 0xF8 : 0xF9;
    V(0x078E) = 3;
    V(0x070E) = 1;
}

/* Three pipes lead to other worlds.  $06D6 is the group; Super Mario Bros. chooses it here. */
static void choose_warp(void)
{
    u32 pipe = object_x(0) < 0x60 ? 0 : object_x(0) < 0xA0 ? 1 : 2;

    if (lost_levels) {
        pipe = V(0x06D6) & 15;
        if (world < 8) V(0x0F2B) = 1;
    } else {
        if (V(0x06D6) < 4) V(0x06D6) = !world ? 4 : area_type != 1 ? 5 : 6;
        pipe += (V(0x06D6) & 3) * 4;
    }
    world = (u8)(rom8(ROM(WarpZoneWorlds) + pipe) - 1);
    V(0x0750) = rom8(ROM(AreaPointerBytes) + rom8(ROM(WorldAreaOffsets) + world));
    V(0x0751) = V(0x0760) = V(0x075C) = V(0x0752) = 0;
    V(0x075D)++;
    V(0x0757)++;
    music = V(0x0E1A) = 0xF3;
}

/* Down is pressed.  scratch(0) and scratch(1) are the blocks under the two feet. */
void enter_pipe(void)
{
    enum { LEFT_TOP = 0x14, RIGHT_TOP = 0x15 };
    if (scratch(0) != RIGHT_TOP + 2 * lost_levels || scratch(1) != LEFT_TOP + 2 * lost_levels) return;
    V(0x06DE) = EUROPE ? 0x28 : 0x30;
    player_action = GOES_DOWN_PIPE;
    V(0x07AE) = 4;
    star_time = 0;
    player_look = 0;
    if (V(0x06D6)) choose_warp();
    sound_0 = 4;
}

/* Pushes the player out of a wall by a pixel.  scratch(0): 1 for one at the left side, 2 for the right side. */
void stop_player(void)
{
    u32 side = scratch(0) == 1 ? 1 : 2;
    int speed = (s8)object_x_speed(0);

    if (side == 1 ? speed >= 0 : (s8)(speed - 1) < 0) {
        u32 x = (object_page(0) << 8 | object_x(0)) + (side == 1 ? 0xFFFFu : 1);
        V(0x078D) = 0x10;
        object_x_speed(0) = 0;
        scratch(0) = side == 1 ? 0xFF : 0;
        object_x(0) = (u8)x;
        object_page(0) = (u8)(x >> 8);
    }
    V(0x0480) &= ~side;                             /* this way is blocked */
}

/* ================================================================ glue */

BOTH_GAMES(ImpedePlayerMove, RTS, 400)
{
    stop_player();
    return DONE;
}
