/* Super Mario World: the player and the level's blocks. */
#include "smw_player.h"

/* Blocks are looked up at points around the player.  Their numbers go up by 2; register X holds the point, so that
 * the generated routines called from here keep it. */
#define point                cpu.X
#define y_in_block           V(0x90)            /* later: how far to move him up, high byte */
#define side_y_in_block      V(0x91)            /* later: how far to move him up */
#define x_in_block           V(0x92)
#define block_side           V(0x93)            /* 1: the block's right half */
#define fell_before          V(0x8D)
#define was_in_air           V(0x8F)
#define layer_now            V(0x8E)            /* bit 7: layer 2 */
#define water_points         V(0x8A)            /* bits: which points are in water */
#define net_points           V(0x8B)            /* bits: which points are at something to climb */

enum { SLOPES = 0x6E, SLOPES_END = 0xD8, SOLID = 0x11 };        /* numbers of solid blocks */
enum { DOOR = 0x1F, DOOR_LOW = 0x20, SWITCH_DOOR = 0x27, SWITCH_DOOR_LOW = 0x28, NET_PIECE = 6, AIR_1UP = 0x6F, MIDWAY_BAR = 0x38,
       TURN_BLOCK = 0x1E, THROW_BLOCK = 0x2E, LAVA = 5, PIPE_TOP = 0x37, PIPE_SIDE = 0x3F };

static const u8 *slope_heights(void) { return PLAYER_TABLE(0xE632, 0xE66F); }

/* Generated code for block n, with the scratch value `a`. */
static void block_code(u32 routine, u32 a, u32 n) { set_a(&cpu, a); cpu.Y = n; call_near(&cpu, routine); }
static void far_block_code(u32 routine, u32 a, u32 n) { set_a(&cpu, a); cpu.Y = n; call_far(&cpu, routine); }

/* The block at the point in block_x, block_y: bit 8 is set for solid ones. */
static u32 block_here(void)
{
    u32 high = smw_block_at_point();
    if (high == 0x100) return 0x25;             /* outside of the level */
    return high ? 0x100 | block_low : block_low;
}

static u32 next_block(void)
{
    point = (point + 2) & 0xff;
    set_block_x(player_x + rom_word(PLAYER_TABLE(0xE830, 0xE86D), point));
    set_block_y(player_y + rom_word(PLAYER_TABLE(0xE89C, 0xE8D9), point));
    return block_here();
}

static int is_slope_set(void) { return tileset == 3 || tileset == 14; }

/* ---------------------------------------------------------------- blocks that are not solid */

/* Coins, berries, the end of a P-switch's coins, a moon. */
static void collect(u32 n)
{
    if (n == 0x6E || (n >= 0x2A && n < 0x2F && (n != 0x2A || coin_switch_time))) block_code(AT_SMW_PlayerTouchCollectible, 0, n);
}

/* `at`: a bit for the point.  Blocks 7 to $1C are nets, 6 is a vine. */
static void touch(u32 at, u32 n)
{
    if (n < NET_PIECE) { water_points |= (u8)at; return; }
    if (n == MIDWAY_BAR) { block_code(AT_SMW_TouchMidwayBar, at, n); return; }
    if (n >= 0x1D) { collect(n); return; }
    if (n > NET_PIECE) at |= 0x80;
    if (at == 1) at = 0x19;
    net_points |= (u8)at;
    V(0x8C) = block_side;
}

/* ---------------------------------------------------------------- blocks that are solid */

/* Hits block a from side y (0 or 1 a wall, 2 ..., 3 from above). */
static void hit_block(u32 a, u32 y)
{
    u32 kind = (a - 0x11) & 0xff;
    if (kind >= 0x1D) {
        if (TABLE(HitBlock_Table)[tileset] & 3) return;
        kind = (kind - 0x59) & 0xff;
        if (kind >= 2) return;
        kind += 0x22;
    }
    if (TABLE(HitBlockByIndex_Table_3)[y] & TABLE(HitBlockByIndex_Table_2)[kind]) far_block_code(AT_SMW_HitBlock, a, y);
}

static void hit_or_hurt(u32 a, u32 y)
{
    int hurts = a == 0x2F;
    if (a >= 0x59 && a < 0x5C) hurts = tileset == 5 || tileset == 13 || tileset == 1;
    if (a == 0x5C || (a >= 0x66 && a < 0x6A)) hurts = tileset == 1;
    if (hurts) far_block_code(AT_SMW_CheckHurtTileOrHitBlock, a, y);
    else hit_block(a, y);
}

static void move_by_conveyor(u32 way)
{
    if (frame & 3) return;
    set_player_x(player_x + rom_word(PLAYER_TABLE(0xE913, 0xE950), way));
    set_player_y(player_y + rom_word(PLAYER_TABLE(0xE91F, 0xE95C), way));
}

/* Down into a pipe or up; `way`: 2 up, 3 down. */
static void try_pipe(u32 way, u32 n)
{
    if (((n - PIPE_TOP) & 0xff) < 2) block_code(AT_SMW_CheckEnterVerticalPipe, way, n);
}

static void try_to_grab(u32 n)
{
    if (n == THROW_BLOCK && buttons_new & BUTTON_RUN && !(carries | riding_yoshi)) block_code(AT_SMW_TryGrabThrowBlock, 0, n);
}

/* ---------------------------------------------------------------- the ground */

/* Stands on a slope of kind n (up to $1F; $20: flat). */
static void stand(u32 n)
{
    u32 steep = PLAYER_TABLE(0xE53D, 0xE57A)[n], y = n, speed;
    if (!steep && slides && !player_x_speed) slides = 0;
    else if (steep || slides) {
        V(0x13EE) = (u8)steep;
        if (buttons_held & HELD_DOWN && !(carries | slides)) slides = 0x1C;
    }
    on_slope = PLAYER_TABLE(0xE4B9, 0xE4F6)[n];

    /* The speed down has to be enough to follow the slope. */
    speed = player_y_speed;
    if (n < 0x1C && player_x_speed && steep && (steep ^ player_x_speed) & 0x80) {
        V(0x13E5) = on_slope;
        if (magnitude(player_x_speed) >= (EUROPE ? 0x34 : 0x28)) {
            speed = PLAYER_TABLE(0xE4FB, 0xE538)[n];
            goto done;
        }
        y = 0x20;
    }
    if (n >= 0x1C || speed >= PLAYER_TABLE(0xE4DA, 0xE517)[y]) speed = PLAYER_TABLE(0xE4DA, 0xE517)[y];
    if (layer_now & 0x80) {
        V(0x140E)++;
        set_player_x(player_x - (s8)V(0x17BF));
        speed = (speed + 0x28) & 0xff;
    }
done:
    player_y_speed = (u8)speed;
    if (speed & 0x80) V(0x13EF)++;
    V(0x18B5) = 0;
    player_in_air = 0;
    player_climbs = 0;
    V(0x1406) = 0;
    spin_jump = 0;
    player_blocked |= ON_GROUND;
    if (cape_flight) {                          /* lands after a flight */
        u32 stage = cape_flight;
        V(0x1697) = 0;
        cape_flight = 0;
        if (stage < 5) {
            if (power_up == CAPE) slides = slides >> 1 | 0x80;
        } else if (was_in_air) {
            call_far(&cpu, AT_SMW_ShakeGroundKnockSprites);
            sound_4 = 9;
        }
        return;
    }
    if (riding_yoshi && was_in_air && V(0x18E7)) {
        call_far(&cpu, AT_SMW_SpawnQuakeBelowMario);
        sound_4 = 0x25;
    }
    V(0x1697) = 0;                              /* enemies in a row */
}

static void no_ground(void)
{
    if (V(0x1471) && !(player_y_speed & 0x80)) {                /* on a sprite */
        layer_now = 0;
        stand(0x20);
    } else if (!((player_blocked & ON_GROUND) | player_in_air))
        player_in_air = FALLS;
}

static void snap_to_ground(u32 slope)
{
    V(0x13EF)++;
    set_player_y(player_y - (side_y_in_block | (u32)y_in_block << 8));
    stand(slope);
}

static void land(u32 slope)
{
    if (player_y_speed & 0x80 && fell_before < 2) return;
    if (V(0x1423)) { block_code(AT_SMW_PlayerCollide_Land, 0, slope); return; }        /* a switch palace's switch */
    snap_to_ground(slope);
}

static void land_on_solid(void)
{
    u32 n = block_low, depth = y_in_block & 15, set = tileset;
    if (player_y_speed & 0x80) return;
    if (is_slope_set() && n >= 0x59 && n < 0x5C) { no_ground(); return; }
    y_in_block = 0;
    side_y_in_block = (u8)depth;
    if (depth >= 8) { no_ground(); return; }
    if ((set == 2 || set == 8) && ((n - 0x0C) & 0xff) < 2) {
        move_by_conveyor((n - 0x0C) * 2);
        land(0x20);
        return;
    }
    try_to_grab(n);
    n = block_low;
    if (n == TURN_BLOCK) {
        if (was_in_air && power_up && spin_jump) {              /* breaks it by spinning */
            far_block_code(AT_SMW_HitBlockByIndex, 0x21, 3);
            no_ground();
            return;
        }
    } else {
        if (n == 0x32) V(0x1909) = 0;
        if (riding_yoshi) hit_block(n, 3);
        else hit_or_hurt(n, 3);
    }
    land(0x20);
}

/* A steep slope or a corner that he can run up.  Returns 1 if Yoshi jumps off it, which ends all. */
static int check_wall_run(u32 slope)
{
    u32 way = (slope - 0x0E) & 0xff, x = x_in_block, limit;
    if (way >= 2) return 0;
    way ^= 1;
    if (way != player_direction) return 0;
    if (way & 1) x ^= 15;
    if (x >= (EUROPE ? 9 : 8)) return 0;
    if (riding_yoshi) {
        sound_4 = 8;
        player_y_speed = 0x80;
        V(0x1406) = 0x80;
        player_in_air = FALLS;
        return 1;
    }
    limit = PLAYER_TABLE(0xEAB9, 0xEAF6)[way];
    if (((player_x_speed - limit) ^ limit) & 0x80 || carries | player_ducks) return 0;
    wall_run = (u8)(way + 2);
    return 0;
}

static u32 slope_kind(u32 n) { return mem_read((V(0x82) | (u32)V(0x83) << 8 | (u32)V(0x84) << 16) + n - SLOPES); }

/* The second point at his feet. */
static void check_other_foot(void)
{
    u32 n = next_block();
    if (n < 0x100) { collect(n); no_ground(); }
    else if (n >= 0x100 + SLOPES) no_ground();
    else land_on_solid();
}

static void kill_player(void) { call_near(&cpu, AT_SMW_KillPlayerClearInput); }

static void check_feet(void)
{
    u32 n = next_block(), slope, depth;
    if (n < 0x100) {
        if (n == LAVA) kill_player();
        else touch(4, n);
        check_other_foot();
        return;
    }
    n &= 0xff;
    if (n < SLOPES) { try_pipe(3, n); land_on_solid(); return; }
    if (n >= 0xFB) { kill_player(); return; }
    if (n >= SLOPES_END) {                      /* inside a slope: look one block up */
        set_block_y(block_y - 16);
        n = block_here();
        if (n < 0x100 + SLOPES || n >= 0x100 + SLOPES_END) { check_other_foot(); return; }
        n &= 0xff;
        y_in_block = (u8)(y_in_block + 16);
    }
    if (is_slope_set() && n >= 0xD2) { check_other_foot(); return; }
    slope = slope_kind(n);
    depth = (y_in_block - slope_heights()[slope * 16 | x_in_block]) & 0xff;
    if (depth & 0x80) V(0x13EF)++;
    if (depth >= PLAYER_TABLE(0xE51C, 0xE559)[slope]) { check_other_foot(); return; }
    side_y_in_block = (u8)depth;
    y_in_block = 0;
    if (check_wall_run(slope)) return;
    if (slope >= 0x1C) {
        V(0x14A1) = 8;
        snap_to_ground(slope);
        return;
    }
    if (block_low >= 0xCE && block_low < 0xD2) move_by_conveyor((block_low - 0xCCu) * 2);
    land(slope);
}

/* ---------------------------------------------------------------- the head and the sides */
static void bump_head(u32 depth)
{
    depth = (depth + side_y_in_block) & 0xff;
    if (!(depth & 0x80)) return;
    if (depth < 0xF9 && !player_in_air) {
        player_blocked = (u8)((player_blocked & 0xFC) | 9);
        player_x_speed = 0;
    } else {
        if (player_in_air) set_player_y(player_y + (~depth & 0xff));
        player_blocked |= AT_CEILING;
    }
    if (player_y_speed & 0x80) {
        player_y_speed = 0;
        if (!sound_1) sound_1 = 1;
    }
}

static void check_head(void)
{
    u32 n = next_block(), height;
    if (n < 0x100) {
        touch(2, n);
        if (player_y_speed & 0x80 && block_low >= 0x21 && block_low < 0x25) {   /* hidden blocks */
            far_block_code(AT_SMW_HitBlockByIndex, block_low - 4u, 0);
            bump_head(0xF0);
        }
        return;
    }
    n &= 0xff;
    if (n < SOLID) return;
    if (n < SLOPES) {
        try_pipe(2, n);
        n = block_low;
        hit_or_hurt(n, 0);
        if (block_low != TURN_BLOCK) bump_head(0xF0);
        else if (player_y_speed & 0x80) {
            player_y_speed = 0;
            if (!sound_1) sound_1 = 1;
        }
        return;
    }
    if (n >= SLOPES_END) {                      /* inside a slope: look one block down */
        set_block_y(block_y + 16);
        n = block_here();
        if (n < 0x100 + SLOPES || n >= 0x100 + SLOPES_END) return;
        n &= 0xff;
        side_y_in_block = (u8)(side_y_in_block - 16);
    }
    height = slope_heights()[slope_kind(n) * 16 | x_in_block];
    if (height & 0x80) bump_head(height);
}

static void blocked_at_side(u32 side)
{
    if (!V(0x1402) || block_low != 0x52) {
        u32 bits = PLAYER_TABLE(0xE90A, 0xE947)[side];
        player_blocked |= (u8)bits;
        hit_or_hurt(block_low, bits & 3);
    }
}

static int before_door(void) { return ((player_x + 4) & 15) < 8; }

/* Through a door, with the button up. */
static void try_door(void)
{
    if (was_in_air || !(buttons_new & HELD_UP)) return;
    sound_4 = 0x0F;
    V(0x141A)++;
    game_mode = 0x0F;
    player_action = 0x0D;
    buttons_held = buttons_new = buttons_2_held = buttons_2_new = 0;
}

/* His middle: doors, water, or inside a block.  Returns 1 if he is inside one, whose side pushes him. */
static int check_middle(void)
{
    u32 n = next_block();
    if (n >= 0x100) {
        n &= 0xff;
        if (n >= SLOPES) {
            const u8 *list = TABLE(IsTileInTable_30EAC1_Limit);
            for (u32 k = 0; k < 26; k++) if (list[k] == n) { water_points |= 1; break; }
        } else if (n >= SOLID) {
            point += 4;
            blocked_at_side(n == TURN_BLOCK || n == 0x52 ? 0 : 2);
            return 1;
        }
        return 0;
    }
    if (n == 0x9C && tileset == 1) try_door();
    else if (n == DOOR_LOW || (coin_switch_time && n == SWITCH_DOOR_LOW)) {
        if (before_door()) try_door();
    } else if (n == DOOR || (coin_switch_time && n == SWITCH_DOOR)) {
        if (!power_up && before_door()) try_door();
    } else if (n >= AIR_1UP && n < AIR_1UP + 4) block_code(AT_SMW_PlayerTouch1UpCheckpoint, 0, n);
    else touch(1, n);
    return 0;
}

/* The two points at the side he is nearer to. */
static void check_side(void)
{
    u32 n = next_block();
    if (n < 0x100 && n >= NET_PIECE) touch(0x10, n);
    if (n >= 0x100 + SOLID && n < 0x100 + SLOPES) point += 2;
    else {
        n = next_block();
        if (n < 0x100 && n >= NET_PIECE) touch(8, n);
        if (n < 0x100 + SOLID || n >= 0x100 + SLOPES) return;
    }
    if (player_direction != block_side) {
        n &= 0xff;
        if (n == PIPE_SIDE) { block_code(AT_SMW_CheckEnterPipeTile3F, player_direction, n); n = last_y; }
        try_to_grab(n);
    }
    V(0x13E5) = 3;
    if ((player_x & 15) != PLAYER_TABLE(0xE911, 0xE94E)[block_side]) blocked_at_side(block_side);
}

/* All points for one layer.  There are sets for a small and a big player, on foot and on Yoshi, and for the block's
 * two halves. */
static void touch_layer(void)
{
    u32 x = player_x & 15;
    y_in_block = player_y & 15;
    if (wall_run) { call_near(&cpu, AT_SMW_PlayerTileCollision); return; }
    point = power_up && !player_ducks ? 0x18 : 0;
    if (riding_yoshi) point += 0x30;
    x_in_block = (x + 8) & 15;
    block_side = x >= 8;
    if (x >= 8) point += 12;
    side_y_in_block = (y_in_block + PLAYER_TABLE(0xE8A4, 0xE8E1)[point]) & 15;
    if (!check_middle()) check_side();
    check_head();
    check_feet();
}

/* ---------------------------------------------------------------- the screen's sides, and water */
static void splash(void) { call_near(&cpu, AT_SMW_SpawnWaterSplash); }
static void breathe(void)
{
    if (!((buttons_held & 0x83 ? 0x3F : 0x7F) & game_frame) && !frozen) call_near(&cpu, AT_SMW_SpawnPlayerExtSprite12Timed);
}

static void push_from_side(u32 side)
{
    if (!V(0x1411)) {                           /* the screen moves by itself */
        u32 screen = (word(0x1446) >> 4) & 0xff;
        player_blocked |= 0x80;
        scratch(0) = (u8)screen;
        if (!(((screen - player_x_speed) ^ PLAYER_TABLE(0xE90E, 0xE94B)[side]) & 0x80)) {
            player_x_speed = (u8)screen;
            V(0x13DA) = V(0x144E);
        }
    }
    player_blocked |= PLAYER_TABLE(0xE90A, 0xE947)[side];
}

/* Returns 1 if he is squeezed or left behind. */
static int stay_on_screen(void)
{
    if (V(0x1B96)) {
        if (word(0x7E) >= 0xFA) { call_far(&cpu, AT_SMW_SetGameMode0BNoExit); return 2; }
    } else {
        if (V(0x7E) >= 0xF0) return 1;
        if (!(player_blocked & WALLS)) {
            u32 left = word(0x1462);
            u32 right = (left + 0xE8 - player_x) & 0xffff;
            last_y = right && !(right & 0x8000);                /* a splash takes it for a slot's number */
            if (right & 0x8000) push_from_side(0);
            else if (right && (player_x - 8u - left) & 0x8000) push_from_side(1);
        }
    }
    return (player_blocked & 0x1C) == 0x1C && !V(0x1471);
}

static void check_water(void)
{
    u32 points = water_points;
    V(0x13FA) = 0;
    if (water_level) { swims = 1; breathe(); return; }
    water_points = (u8)(points >> 1);
    if (!(points & 1)) { swims = 0; return; }
    water_points = (u8)(points >> 2);
    if (!swims && !(player_y_speed & 0x80)) {
        if (!(points & 2)) return;
        splash();
        player_y_speed = 0;
        points = 2;
    }
    if (points & 2) { swims = 1; breathe(); return; }
    if (!swims) return;
    if (!((0xFC - player_y_speed) & 0x80)) player_y_speed = 0xFC;               /* at the surface */
    V(0x13FA)++;
    if ((buttons_held & 0x88) != 0x88) { breathe(); return; }
    if (buttons_2_held & 0x80 && !carries) { spin_jump = 1; sound_4 = 4; }
    if (player_blocked & AT_CEILING) { breathe(); return; }
    splash();
    player_in_air = JUMPS;
    player_y_speed = 0xAA;
    swims = 0;
}

static void check_screen_and_water(void)
{
    int squeezed = stay_on_screen();
    if (squeezed == 2) return;
    if (squeezed) {
        kill_player();
        player_x_speed = 0;
    } else if (player_blocked & WALLS) {
        const u8 *push = PLAYER_TABLE(0xE90D, 0xE94A) + (player_blocked & 2);
        last_y = player_blocked & 2;
        set_player_x(player_x + rom_word(push, 0));
        if (!(player_blocked & 0x80)) {
            V(0x13E5) = 3;
            if ((player_x_speed ^ push[0]) & 0x80) player_x_speed = 0;
        }
    }
    if (V(0x13F9) == 1 && !net_points) V(0x13F9) = 0;
    check_water();
}

void smw_player_touches_level(void)
{
    V(0x13E5) = player_blocked = on_slope = V(0x13EE) = water_points = net_points = V(0x140E) = 0;
    if (V(0x185C)) no_ground();
    else {
        fell_before = V(0x13EF);
        V(0x13EF) = 0;
        was_in_air = player_in_air;
        if (layer_flags & 0x80) {
            layer_now = layer_flags & 0x82;
            V(0x1933) = 1;
            set_player_x(player_x + word(0x26));
            set_player_y(player_y + word(0x28));
            touch_layer();
            set_player_x(player_x - word(0x26));
            set_player_y(player_y - word(0x28));
        }
        V(0x13EF) = (u8)(V(0x13EF) << 1);
        layer_now = layer_flags & 0x41;
        if (!(layer_now & 0x40)) {
            V(0x1933) = 0;
            fell_before = (u8)(fell_before << 1);
            touch_layer();
        }
    }
    check_screen_and_water();
}

/* ================================================================ glue */
ROUTINE(SMW_PlayerObjectInteract, RTS, 0) { spend_time(c, layer_flags & 0x80 ? 29900 : 15230); smw_player_touches_level(); return DONE; }
