/* Super Mario Bros. 3: how the player moves: walking, jumping, swimming, flying, climbing. */
#include "smb3_level.h"

/* As in smb3_player_blocks.c, c->X is kept as the original leaves it. */

#define speed_size           scratch(2)         /* how fast the player was at the start of the frame */
#define way_back             V(0x0573)          /* the button against the movement, 0 when standing */
#define flap_time            V(0x0511)
#define throw_time           V(0x0513)          /* throws a fireball or a hammer; the frog: hops */
#define stroke_time          V(0x0576)
#define hop                  V(0x0550)          /* the shoe */
#define rises                V(0x0579)          /* a bounce that does not need the A button */
#define slow_fall            V(0x00BE)
#define run_ticks            V(0x057B)
#define FULL_POWER           0x7F
#define CLIMBABLE            0x85

static u32 size(u32 speed) { return speed < 0x80 ? speed : (u8)-speed; }

/* ---------------------------------------------------------------- places and speeds */

enum { ALONG_X = 0, ALONG_Y = 0x12 };           /* also what c->X is after a movement */

static void move(Cpu *c, u32 way)
{
    u32 speed = object_x_speed(way), part;
    if (way == ALONG_X) speed = (u8)(speed + object_push);
    scratch(0x0B) = (u8)(speed << 4);
    scratch(0x0A) = (u8)((s8)speed >> 4);
    scratch(0x0C) = speed < 0x80 ? 0 : 0xFF;
    part = object_x_part(way) + scratch(0x0B);
    object_x_part(way) = (u8)part;
    move_object_x(way, split_word(0x0A, 0x0C) + (part >> 8));
    c->X = way;
}

static void move_along_x(Cpu *c)
{
    enum { FASTEST = 0x40 };
    u32 fast = scratch(0x0F) = size(player_x_speed);
    if ((s8)(fast - FASTEST) >= 0) player_x_speed = player_x_speed < 0x80 ? FASTEST : (u8)-FASTEST;
    move(c, ALONG_X);
}

static void move_along_y(Cpu *c)
{
    enum { FASTEST_FALL = EUROPE ? 0x50 : 0x40 };
    if (player_y_speed < 0x80 && player_y_speed >= FASTEST_FALL) player_y_speed = FASTEST_FALL;
    move(c, ALONG_Y);
}

/* Changes the speed by entry n of the table, in 1/256.  A little chance keeps it from looking even. */
static void add_acceleration(u32 n, int to_the_left)
{
    u32 by = ROM(PlayerAccelFromDPad_Temp00Table)[n] | ROM(PlayerAccelFromDPad_Temp01Table)[n] << 8;
    if (to_the_left) by = -by;
    set_word(0, by);
    player_x_speed += (u8)((word(0) + V(0x055C)) >> 8);
}

/* n: four numbers for slowing down without a button, too fast, speeding up, and turning. */
static void accelerate(u32 n)
{
    u32 way = buttons_held & (LEFT | RIGHT), fastest = scratch(0x0D);
    if (!way) {
        if (!in_air && player_x_speed) add_acceleration(n, player_x_speed >= 0x80);
        return;
    }
    if (way & way_back)
        n += 2;
    else {
        if (speed_size == fastest) return;
        n++;
        if ((s8)(speed_size - fastest) >= 0) {
            if (in_air) return;
            n--;
        }
    }
    add_acceleration(n, !(way & RIGHT));
}

static void walk_or_run(void)
{
    const u8 *limit = ROM(PlayerUpdateXAccel_Index);
    int run = (buttons_held & B_BUTTON) != 0;
    u32 fastest = 0x18;

    if (floor_slope) {
        leg_time++;
        fastest = limit[run ? 1 : 10];
    } else if (V(0x06B6))
        fastest = limit[V(0x06B6)];
    else if (run) {
        if (!in_air && !sliding && (s8)(speed_size - 0x28) >= 0) run_ticks++;
        fastest = power_meter == FULL_POWER ? 0x38 : 0x28;
    }
    scratch(0x0D) = (u8)fastest;
    if (slippery) leg_time++;
    accelerate((slippery ? 0x40 + (slippery - 1) * 8 : power_up * 8) + (run ? 4 : 0));
}

/* ---------------------------------------------------------------- jumping and falling */

static void limit_jump(void)
{
    if (V(0x06B6) && player_y_speed >= 0x80
        && (s8)(player_y_speed - ROM(PlayerJump_Limit06B6_Limit)[V(0x06B6) >> 1]) >= 0) player_y_speed = 0x20;
}

static void jump_and_fall(Cpu *c)
{
    enum { UP_MOST = 0xE8, GRAVITY = EUROPE ? 7 : 5, GRAVITY_WHILE_HELD = EUROPE ? 2 : 1 };
    const u8 *jump_speeds = ROM(UpdatePlayerAnimFrame_0574Limit) + 9;
    u32 pull = GRAVITY;

    if (on_object) on_object--;
    scratch(0) = buttons_new & A_BUTTON;
    if (scratch(0) && (on_object || !in_air)) {
        sound_1 = 1;
        if (star_time && power_meter != FULL_POWER && !carrying && power_up && power_up != FROG) {
            spinning_jump = power_up;
            on_object = 0;
        }
        c->X = size(player_x_speed) >> 4;
        player_y_speed = (u8)(jump_speeds[0] - jump_speeds[1 + c->X]);
        in_air = 1;
        slow_fall = on_object = 0;
        if (power_meter == FULL_POWER && !flying_time) flying_time = 0x80;
    }
    if (!in_air) {
        if (!(PLAYER_POWER_FLAGS & HAS_TAIL)) flying_time = 0;
        limit_jump();
        return;
    }
    if ((s8)(player_y_speed - 0xE0) >= 0 || (!rises && !(buttons_held & A_BUTTON))) rises = 0;
    else if (!rises) pull = GRAVITY_WHILE_HELD;
    player_y_speed += (u8)pull;

    if (slow_fall) slow_fall--;
    if (!in_shoe) {
        c->X = power_up;
        if (PLAYER_POWER_FLAGS & HAS_TAIL && scratch(0)) slow_fall = 16;
    }
    if (slow_fall && (s8)(player_y_speed - UP_MOST) >= 0) {     /* flies, or floats down with the tail */
        if (flying_time) player_y_speed = flying_time >= 15 ? UP_MOST : flying_time & 8 ? 0xF0 : 0;
        else if (player_y_speed < 0x80 && player_y_speed >= 0x10) player_y_speed = 0x10;
    }
    limit_jump();
}

/* ---------------------------------------------------------------- pictures */

static void animate_walking(void)
{
    if ((s8)(++leg_time - ROM(UpdatePlayerAnimFrame_0574Limit)[size(player_x_speed) >> 3]) >= 0) {
        leg_time = 0;
        V(0x057F)++;
        if ((s8)(++leg_position - 4) >= 0) leg_position = 0;
    }
    if (!(buttons_held & (LEFT | RIGHT)) && !player_x_speed) leg_position = 2;
    if (!tail_swipe && buttons_held & (LEFT | RIGHT)) facing = buttons_held & LEFT ? 0 : 0x40;

    if (V(0x0160) == 0x80 && buttons_new & SELECT) {        /* a test mode: SELECT changes the power-up */
        if (buttons_held & (A_BUTTON | B_BUTTON)) in_shoe ^= 1;
        else power_change = (s8)(power_up + 1 - 7) >= 0 ? 1 : (u8)(power_up + 2);
    }

    player_picture = ROM(SetPlayerWalkFrameAndDraw_PlayerFrameTable)[(u8)(power_up << 2) | leg_position];
    if (!swimming && (u8)(player_x_speed + 1) >= 3 && way_back & buttons_held && !in_air) {     /* turns round */
        player_picture = ROM(PlayerAnim_WalkOrSkidFrame_PlayerFrameTable)[power_up != 0];
        if (!V(0x1C522) && !V(0x1C523)) {       /* dust */
            V(0x1C522) = 16;
            V(0x1C524) = player_x;
            V(0x1C526) = object_x_page(0);
            V(0x1C528) = player_y;
            V(0x1C52A) = object_y_page(0);
            V(0x1C52C) = facing;
        }
    }
    if (crouching) player_picture = ROM(PlayerAnim_WalkOrSkidFrame_PlayerFrameTable_2)[PLAYER_POWER_FLAGS & 1];
    if (!sliding) return;
    if (in_air || buttons_held & (UP | LEFT | RIGHT)) sliding = 0;      /* the picture still once */
    player_picture = power_up ? 0x62 : 0x66;
}

/* Jumping or falling, and not from an object or in quicksand? */
static int off_the_ground(void) { return !(sinking & 1) && !on_object && in_air; }

static void jump_picture(void)
{
    if (off_the_ground() && !crouching) player_picture = flying_time ? 0x70 : player_y_speed >= 0x80 ? 0x9E : 0x0C;
}

static void animate_swimming(void)
{
    const u8 *strokes = ROM(UpdatePlayerPoseSprites_Limit) + 1, *walks = strokes + 12;
    if (buttons_new & A_BUTTON && !stroke_time++) V(0x057F) = leg_time = 0;
    if (stroke_time) {
        u32 picture = V(0x057F);
        if (picture >= 6) {
            picture = 5;
            if (--stroke_time) { V(0x057F) = leg_time = 0; stroke_time = 1; picture = 0; }
        }
        player_picture = strokes[picture + (power_up ? 0 : 6)];
    } else {
        if (!player_x_speed) leg_position = frame >> 4 & 3;
        player_picture = walks[leg_position + (power_up ? 0 : 4)];
    }
}

static void throw_picture(void)
{
    if (throw_time) player_picture = ROM(PlayerAnim_WalkOrSkidFrame_PlayerFrameTable_2)[2 + (throw_time >> 2) + (in_air ? 3 : 0)];
}

/* ---------------------------------------------------------------- the tail */

static void flap_tail(void)
{
    if (!off_the_ground()) return;
    if (!crouching) {
        if (buttons_new & A_BUTTON) {
            if (sound_1 != 1) sound_3 = 4;
            flap_time = 10;
        }
        scratch(0) = flap_time >> 2;
        player_picture = ROM(PlayerAirBPress_PlayerFrameTable)[scratch(0) + (flying_time ? 0 : 6) + (player_y_speed < 0x80 ? 3 : 0)];
    }
    if ((flying_time || slow_fall) && (s8)(size(player_x_speed) - 0x18) >= 0)
        player_x_speed += player_x_speed < 0x80 ? 0xFF : 1;
}

static void swipe_with_tail(void)
{
    if (buttons_held & DOWN) return;
    if (buttons_new & B_BUTTON && !tail_swipe) { tail_swipe = 0x12; sound_3 = 4; }
    if (!tail_swipe) return;
    player_picture = ROM(UpdatePlayerPoseSprites_Limit)[0x15 + (tail_swipe >> 2) + (in_air ? 5 : 0)];
    if (tail_swipe == 11 || tail_swipe == 3) facing ^= 0x40;
}

/* DOWN and B: a statue for some seconds.  Returns 1 while the player is one. */
static int statue(Cpu *c)
{
    enum { TURN_TO_STONE = 0x20, PUFF = 0x17, STONE = 0x3C };
    if (buttons_held & DOWN && buttons_new & B_BUTTON && !statue_time) {
        sound_0 = 0x0C;
        power_change = TURN_TO_STONE;
        puff_time = PUFF;
        return 0;
    }
    if (!statue_time) return 0;
    if (statue_time == 0x60) hurt_time = 0x60;
    if (statue_time == 1 || (statue_time--, !(buttons_held & DOWN))) {
        statue_time = hurt_time = 0;
        call_near(c, AT_SMB3_SetPlayerPalette);
        sound_0 = 0x0C;
        puff_time = PUFF;
    }
    player_picture = STONE;
    player_x_speed = 0;
    if (in_air) player_y_speed += 7;
    return 1;
}

/* ---------------------------------------------------------------- one frame, by power-up */

static void walk_and_jump(Cpu *c) { walk_or_run(); jump_and_fall(c); }

static void raccoon(Cpu *c)
{
    walk_and_jump(c);
    flap_tail();
    swipe_with_tail();
}

static void frog(Cpu *c)
{
    const u8 *pictures = ROM(PlayerAnim_WalkOrSkidFrame_PlayerFrameTable_2) + 8;
    walk_and_jump(c);
    if (carrying) return;
    if (in_air && !(sinking & 1)) {
        throw_time = 0;
        player_picture = pictures[1];
        return;
    }
    if (!throw_time) {
        player_x_speed = 0;
        if (buttons_held & (LEFT | RIGHT)) {
            sound_0 = 0x40;
            throw_time = 0x1F;
        }
    }
    player_picture = pictures[throw_time >> 3];
}

static void hop_in_shoe(Cpu *c)
{
    walk_and_jump(c);
    if (!in_air) {
        hop = buttons_held & (LEFT | RIGHT);
        if (hop) { in_air++; player_y_speed = 0xE0; }
    }
    if (hop && buttons_new & A_BUTTON) {
        hop = 0;
        player_y_speed = ROM(UpdatePlayerAnimFrame_0574Limit)[9];
    }
    player_picture = ROM(SetPlayerWalkFrameAndDraw_Table)[power_up != 0];
    if (frame & 8) player_picture += 2;
}

static void swim(void)
{
    enum { STROKE = EUROPE ? 0x30 : 0x20, FASTEST_DOWN = EUROPE ? 0x30 : 0x20 };
    u32 floating = in_air, v;

    scratch(0x0D) = floating ? 0x18 : 8;
    in_air = 0;
    accelerate(floating ? 0x3C : 0x38);
    in_air = (u8)floating;

    if (buttons_new & A_BUTTON) {
        sound_0 = 0x0E;
        if (!in_air) in_air = player_y_speed = (u8)-STROKE;
        else player_y_speed -= STROKE;
    }
    if (!in_air) return;
    if (player_y_speed >= 0x80 || !(frame & 2)) player_y_speed += EUROPE ? 2 : 1;
    v = player_y_speed;
    if (v >= 0x80 && V(0x0544) >= 0x80 && player_screen_y < 0xF8) v = player_y_speed += 16;    /* above the screen */
    if ((u8)(v + STROKE) >= STROKE + FASTEST_DOWN) player_y_speed = v < 0x80 ? FASTEST_DOWN : (u8)-STROKE;

    animate_swimming();
}

/* A whole movement: first with the speed of the last frame, then the speed changes. */
static u32 walk_jump_or_swim(Cpu *c)
{
    enum { IN_SHOE = 14, SWIMMING = 7 };
    u32 form;

    player_x_speed += push;
    move_along_x(c);
    if (push) player_x_speed -= push;
    push = 0;
    way_back = !player_x_speed ? 0 : player_x_speed < 0x80 ? LEFT : RIGHT;
    speed_size = size(player_x_speed);
    if (in_air && (object_y_page(0) < 0x80 || player_y >= 0x80 || player_y_speed < 0x80)) move_along_y(c);
    animate_walking();

    form = in_shoe ? IN_SHOE : (u32)power_up + (swimming ? SWIMMING : 0);
    set_word(0, rom_word(ROM(PlayerMoveAndRunForm_Ptrs), form));
    switch (form) {
    case SMALL:
        walk_and_jump(c);
        if (off_the_ground()) player_picture = flying_time ? 0x9C : 0x80;
        break;
    case BIG:
        walk_and_jump(c);
        jump_picture();
        break;
    case FIRE: case HAMMER:
        walk_and_jump(c);
        jump_picture();
        throw_picture();
        break;
    case TANOOKI:
        if (statue(c)) break;
        /* fall through */
    case RACCOON:
        raccoon(c);
        break;
    case FROG:
        frog(c);
        break;
    case SWIMMING + TANOOKI:
        if (!statue(c)) swim();
        break;
    case SWIMMING + SMALL: case SWIMMING + BIG: case SWIMMING + RACCOON:
        swim();
        break;
    case SWIMMING + FIRE: case SWIMMING + HAMMER:
        swim();
        throw_picture();
        break;
    case IN_SHOE:
        hop_in_shoe(c);
        break;
    default:                                    /* the frog swims by itself */
        return (AT_SMB3_PlayerMoveAndRunForm_Ptrs & 0xFF0000) | word(0);
    }
    return DONE;
}

/* ---------------------------------------------------------------- where the player is */

/* Is that block solid (-1), or water (1), a waterfall (2) or neither (0)?  n: 0 behind the player, 1 below. */
static int water(u32 n)
{
    u32 block = scratch(n), quarter = block >> 6;
    scratch(0x0E) = 1;
    if (V(0x0584) & ROM(ClassifyTileForWater_Table_2)[n]) return 1;
    if (block >= first_floor(quarter)) return -1;
    if (block == 0xD7) return scratch(0x0E) = 0;
    if (block <= ROM(ClassifyTileForWater_Table)[quarter | scratch(2)]) return scratch(0x0E) = 0;
    return scratch(0x0E) = block == 0xE0 || block == 0xE1 ? 2 : 1;
}

static void check_water(Cpu *c)
{
    enum { JUMP_OUT = EUROPE ? 0xBC : 0xCC };
    int here, into = -1;                        /* what the player gets into */

    scratch(2) = (u8)(blocks_kind << 2);
    c->X = 0;
    here = water(0);
    if (here > 0)
        into = scratch(0x0E);
    else if (!swimming)
        return;
    else if (!in_air) {
        if (here < 0) return;
        into = 0;
    } else {
        int rises_out = here == 0 && player_y_speed >= 0x80;
        if (!rises_out) {
            int below;
            scratch(0x0F) = here < 0 ? 0x80 | in_air >> 1 : player_y_speed >> 1;
            c->X = 1;
            below = water(1);
            if (below == 0) into = 0;
            else if (here < 0) into = scratch(0x0E);
            else rises_out = 1;
        }
        if (rises_out) {                        /* at the surface */
            u32 held = buttons_held;
            if ((s8)(player_y_speed - 0xF4) < 0) player_y_speed = 0xF4;
            if (!(frame & 7)) player_y_speed++;
            buttons_new &= (u8)~A_BUTTON;
            buttons_held &= (u8)~UP;
            if ((held & (A_BUTTON | UP)) != (A_BUTTON | UP)) return;
            player_y_speed = JUMP_OUT;
            into = 0;
        }
    }
    if (into == 0) stroke_time = 0;
    else if (into == swimming) return;
    here = into | swimming;
    swimming = (u8)into;
    if (here != 2) call_far(c, AT_SMB3_PlayerSpawnWaterSplash);
}

static void check_doors(Cpu *c)
{
    enum { DOOR = 0x43, DOOR_IN_FORTRESS = 0x42 };
    c->X = 0;
    if (scratch(0) != DOOR) {
        if (blocks_kind != 1 || scratch(0) != DOOR_IN_FORTRESS) return;
        c->X = 1;
    }
    if (!(buttons_new & UP) || in_air) return;
    transition = V(0x0379) ? 3 : 1;
    V(0x0713) = player_x_speed = V(0x034E) = 0;
    if (c->X) return;
    set_word(0xD8, object_x_place(0));
    set_split_word(0x5E, 0x43, (object_x_place(0) + (player_x & 8 ? 16 : 0)) & 0xFFF0);
    V(0x034E) = 1;
    sound_3 = 0x0F;
    set_a(c, object_x_page(0));                 /* odd pages are on the right half of the background */
    call_near(c, AT_SMB3_QueueStripeAtPlayerPos);
}

static void climb(Cpu *c)
{
    u32 way = buttons_held & (UP | DOWN);
    climbing = 1;
    player_x_speed = player_y_speed = 0;
    if (way & UP) {
        if (!(frame & 7)) sound_0 = 0x30;
        c->Y = power_up ? 0 : 16;
        if (block_at_player(c, c->Y, 8) == CLIMBABLE) player_y_speed = in_air = 0xF0;
    } else if (way)
        player_y_speed = 0x10;
    if (buttons_held & (LEFT | RIGHT)) player_x_speed = buttons_held & LEFT ? 0xF0 : 0x10;
    if (!in_air && !way) climbing = 0;
    move_along_x(c);
    move_along_y(c);
    if (climbing) {
        player_picture = ROM(PlayerSetFrame056B_PlayerFrameTable)[power_up];
        if (way) facing = (u8)((frame & 8) << 3);
    }
    draw_player(c);
}

u32 control_player(Cpu *c)
{
    u32 block, held = buttons_held;

    V(0x056C) = facing;
    if (holds_wand || V(0x1CF4)) {
        if (!holds_wand) V(0x1CF4)--;
        player_x_speed = buttons_held = buttons_new = 0;
    }
    if (sliding) buttons_new &= (u8)~B_BUTTON;

    if (!power_up || power_up == FROG || carrying || sliding || in_shoe || (in_air && swimming))
        crouching = 0;
    else if (in_air) {
        if (crouching) crouching = power_up;
    } else {
        crouching = 0;
        held = buttons_held;
        if (!(V(0x0563) && push) && (held & 15) == DOWN) crouching = power_up;
    }

    c->Y = power_up && !crouching ? 10 : 20;
    block = block_at_player(c, c->Y, 8);
    V(0x0602) = scratch(0) = (u8)block;
    scratch(1) = near_block(0);
    V(0x0587) = behind_scenery;
    if (behind_scenery) {
        if (frame & 1) behind_scenery--;
        V(0x0587) = 0;
        if (block != 0x41 && block != 0x80) {   /* in front of the scenery again? */
            V(0x0587) = 1;
            if (!behind_scenery) behind_scenery = 1;
        }
    }
    if (block >= first_solid(block >> 6) && !in_air && !swimming && !pipe_travel) {
        player_x_speed = buttons_new = 0;       /* stuck in a wall: pushed to the right */
        stopped_by_block = 1;
        move_object_x(0, 1);
    }
    check_water(c);
    facing &= 0x7F;
    check_doors(c);
    /* The original looks at the block's number again here; drawing a splash has put something else there, so
     * nobody grabs a vine in the frame in which he leaves the water. */
    if (!swimming && !carrying && !in_shoe && scratch(0) == CLIMBABLE
        && (climbing || buttons_held & UP || (buttons_held & DOWN && in_air))) {
        climb(c);
        return DONE;
    }
    climbing = 0;
    return walk_jump_or_swim(c);
}

/* ---------------------------------------------------------------- flying */

static void warn_with_sound(void)
{
    if (V(0x02D8) || --V(0x02E0) < 0x80) return;
    V(0x02E0) = 6;
    sound_0 = 0x41;
}

void fill_power_meter(void)
{
    if (flying_time) {
        if (flying_time != 0xFF) {
            if (frame & 1) flying_time--;
            if (!flying_time) power_meter = 0;
        }
        warn_with_sound();
        return;
    }
    if (power_meter == FULL_POWER) warn_with_sound();
    if (power_meter == FULL_POWER && run_ticks)
        V(0x0515) = 16;
    else if (!V(0x0515)) {                      /* one arrow more or less */
        power_meter = run_ticks ? (u8)(power_meter << 1 | 1) : power_meter >> 1;
        if (power_meter) V(0x0515) = run_ticks ? 8 : 24;
        else flying_time = 0;
    }
    run_ticks = 0;
}

/* ---------------------------------------------------------------- buttons */

/* The game knows two layouts of the pad (in save RAM): either A and X jump and B and Y run, or B jumps and Y runs. */
void read_pads(void)
{
    enum { A_AND_X = 0xC0 };
    for (u32 n = 0; n < 4; n++) {               /* held by player 1 and 2, new of player 1 and 2 */
        u8 *buttons = &V(0xF2 + n + (n & 2));
        u32 others = buttons[2] & A_AND_X;
        if (!sram[6]) buttons[0] |= others;
        else {
            buttons[0] |= (buttons[0] & 0x80) >> 1;
            scratch(0) = (u8)others;
            buttons[0] = (u8)((buttons[0] & 0x7F) | others);
        }
    }
    buttons_held = V(0xF2 + current_player);
    buttons_new = V(0xF6 + current_player);
}

/* ================================================================ glue */

ROUTINE(SMB3_DebugFreeMove, RTS, 10167)
{
    if (debug_mode && V(0x023D)) return GENERATED;      /* flies through walls */
    return control_player(c);
}

ROUTINE(SMB3_Tick056EAndSound41, RTS, 470) { fill_power_meter(); return DONE; }

ROUTINE(SMB3_PlayerApplyXSpeed, RTL, 865) { move_along_x(c); return DONE; }
ROUTINE(SMB3_PlayerApplyYSpeed, RTL, 876) { move_along_y(c); return DONE; }
ROUTINE(SMB3_UpdatePlayerAnimFrame, RTS, 1078) { animate_walking(); return DONE; }

ROUTINE(SMB3_GetPlayerInput, RTL, 724) { read_pads(); return DONE; }

/* Nothing special going on?  Otherwise the generated code shows it. */
ROUTINE(SMB3_PlayerPreUpdate, RTS, 999)
{
    if (V(0x0556) | player_state | puff_time | V(0x0555) | V(0x0551) | holds_wand | V(0x0571) | V(0x055A)
        || V(0x0572) >= 0x80 || V(0x07BE) >= 3 || transition == 3) return GENERATED;
    V(0x058C) = 0;
    if (V(0x0280)) buttons_held = buttons_new = 0;
    return DONE;
}
