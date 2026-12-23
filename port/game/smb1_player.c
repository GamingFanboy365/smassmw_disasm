/* Super Mario Bros. / The Lost Levels: the player and the level, score numbers, the clock. */
#include "smb1.h"

/* ---------------------------------------------------------------- blocks */

/* Blocks come in four groups of 64.  In each, solid ones start at some number and ones to climb on
 * at another. */
static int is_solid(u32 block) { return block >= rom8(tables->solid_blocks + (block >> 6)); }
static int is_climbable(u32 block) { return block >= rom8(tables->climb_blocks + (block >> 6)); }
static int is_hidden(u32 block) { return block >= tables->first_hidden_block && block <= tables->last_hidden_block; }
static int is_spring(u32 block) { return block >= tables->block.spring_first && block <= tables->block.spring_last; }
static int is_coin(u32 block) { return block == tables->block.coin || block == tables->block.coin + 1; }

static u32 take_coin(void)
{
    sound_3 = 1;
    return tables->take_coin;
}

/* ---------------------------------------------------------------- touching the level */

#define probe_now            V(0x00EB)
#define count_hidden         V(0x00E4)          /* let block_at() see hidden blocks */
#define spring_is_moving     V(0x070E)
enum { STANDS = 0, JUMPS = 1, FALLS = 2, CLIMBS = 3 };

/* The player walks against the side of a pipe that lies on the ground: go in. */
static void enter_side_pipe(void)
{
    if (V(0x0256) && !V(0x009A)) {
        sound_0 = 4;
        V(0x009A) = 4;
        V(0x07AF) = 0;
    }
    V(0x0256) &= 0xCF;                          /* behind the level */
    if (object_x(0) & 15) V(0x06DE) = rom8(tables->exit_time + (left_edge_page != 0));
    if (player_action == IN_CONTROL) player_action = ENTERS_PIPE;
}

/* Something at the player's side.  scratch(0) is 2 for the right side and 1 for the left one. */
static u32 touch_side(Cpu *c, u32 block)
{
    set_a(c, block);
    if (is_hidden(block)) return DONE;
    if (is_climbable(block)) return tables->climb;
    if (is_coin(block)) return take_coin();
    if (is_spring(block)) return spring_is_moving ? DONE : tables->stop_player;
    if (player_state == STANDS && walk_direction == 1
            && (block == tables->block.pipe_side_1 || block == tables->block.pipe_side_2)) {
        enter_side_pipe();
        return DONE;
    }
    return tables->stop_player;
}

/* Head, feet and sides of the player against the blocks of the level.  Returns what still has to
 * run, for the few blocks that need more. */
static u32 touch_level(Cpu *c)
{
    enum { DEEP_IN_FLOOR = EUROPE ? 6 : 5 };    /* pixels; they fall faster in Europe */
    u32 size, probe, block, left, right;

    if (V(0x0716) || player_action == DIES || player_action < 4) return DONE;
    if (swimming)
        player_state = JUMPS;
    else if (player_state == STANDS || player_state == CLIMBS)
        player_state = FALLS;                   /* unless something is under the feet, below */
    if (object_y_high(0) != 1) return DONE;
    V(0x0480) = 0xFF;                           /* both directions are free */
    if (object_y(0) >= 0xCF) return DONE;

    size = crouching || player_small ? 2 : swimming ? 1 : 0;
    probe = probe_now = rom8(tables->level_probes + size);

    if (object_y(0) >= rom8(tables->highest_y + player_small + (crouching != 0))) {
        count_hidden = 1;
        block = block_at(0, probe, 0);
        if (block && is_coin(block)) return take_coin();
        if (block && (s8)object_y_speed(0) < 0 && scratch(4) >= 4) {
            if (!is_solid(block) && area_type != UNDER_WATER && !V(0x078C)) {
                set_a(c, block);
                call_near(c, tables->hit_block);
            } else {
                if (is_solid(block) && block != tables->block.vine) sound_0 = 1;
                /* The European version lets go of the ceiling under water at once. */
                object_y_speed(0) = !(EUROPE && area_type == UNDER_WATER);
            }
        }
    }

    if (object_y(0) < 0xCF) {
        count_hidden = 0;
        left = block_at(0, probe + 1, 0);
        if (is_coin(left)) return take_coin();
        count_hidden = 0;
        right = block_at(0, probe + 2, 0);
        scratch(0) = (u8)right;
        scratch(1) = (u8)left;
        if (!left && is_coin(right)) return take_coin();
        block = left ? left : right;
        if (block && !is_climbable(block) && (s8)object_y_speed(0) >= 0) {
            if (block == tables->block.axe) return tables->touch_axe;
            if (!is_hidden(block)) {
                if (!spring_is_moving) {
                    if (scratch(4) >= DEEP_IN_FLOOR) {          /* too deep to stand on it */
                        scratch(0) = facing;
                        return tables->stop_player;
                    }
                    if (is_spring(block)) { set_a(c, block); call_near(c, tables->land_on_spring); }
                    object_y(0) &= 0xF0;
                    if (V(0x000B) & 4) call_near(c, tables->enter_pipe);    /* down is pressed */
                    object_y_speed(0) = 0;
                    object_y_force(0) = 0;
                    V(0x0284) = 0;                              /* the next enemy gives 100 again */
                }
                player_state = STANDS;
            }
        }
    }

    /* Two points on each side. */
    probe = probe_now + 2;
    for (scratch(0) = 2; scratch(0); scratch(0)--) {
        probe_now = (u8)++probe;
        if (object_y(0) >= 0x20) {
            if (object_y(0) >= 0xE4) return DONE;
            count_hidden = 0;
            block = block_at(0, probe, 1);
            if (block && block != tables->block.half_pipe_1 && block != tables->block.half_pipe_2
                    && !is_climbable(block))
                return touch_side(c, block);
        }
        if (object_y(0) < 8 || object_y(0) >= 0xD0) return DONE;
        count_hidden = 0;
        block = block_at(0, ++probe, 1);
        if (block) return touch_side(c, block);
    }
    return DONE;
}

/* ---------------------------------------------------------------- running */

/* Chooses how fast the player can get and how quickly.  scratch(0): 0 to 2, strength of the friction. */
static void choose_speed_limits(int is_lost_levels)
{
    enum { FAST_IN_AIR = EUROPE ? 0x1D : 0x19, WAS_RUNNING = EUROPE ? 0x27 : 0x21, B_BUTTON = 0x40 };
    u32 limit = 0, grip = 0, slow, by;

    if (player_state != STANDS)
        slow = speed_now < FAST_IN_AIR;
    else if (area_type == UNDER_WATER)
        limit = slow = 1;
    else if (V(0x000C) != facing)
        slow = 1;
    else if (V(0x000A) & B_BUTTON) {
        V(0x078B) = 10;                         /* keeps running for 10 frames without it */
        slow = 0;
    } else
        slow = !V(0x078B);
    if (slow) {
        limit++;
        grip = V(0x0703) || speed_now >= WAS_RUNNING ? 2 : 1;
    }
    scratch(0) = (u8)grip;

    V(0x045D) = rom8(tables->max_speed_left + limit);
    V(0x0463) = rom8(tables->max_speed_right + (player_action == WALKS_IN ? 3 : limit));
    by = rom8((EUROPE && is_lost_levels && current_player ? tables->friction_luigi : tables->friction) + grip);
    if (EUROPE) by += 0x100;
    if (walk_direction != facing && !(is_lost_levels && V(0x0EC2))) by *= 2;       /* turning round */
    V(0x0702) = (u8)by;
    V(0x0701) = (u8)(by >> 8);
}

/* ---------------------------------------------------------------- drawing */

static void draw_player_rows(Cpu *c)
{
    do {
        scratch(0) = rom8(tables->player_tiles + c->X);
        scratch(1) = rom8(tables->player_tiles_right + c->X);
        draw_sprite_pair(SPRITES, c->Y);
        c->X = (c->X + 2) & 255;
        c->Y = (c->Y + 8) & 255;
    } while (--scratch(7));
    if (scratch(5) >= 0xF8)                     /* the right half has left the screen: ninth bit of X */
        for (u32 n = 0; n < 4; n++) V(0x0CD0 + 8 * n) = 1;
}

/* The points that rise from an enemy, by slot.  Kind 11 is an extra life. */
#define points_kind(n)       V(0x0110 + (n))
#define points_y(n)          V(0x0124 + (n))
#define points_time(n)       V(0x0138 + (n))
#define points_x(n)          word(0x0E50 + 2 * (n))
enum { ONE_UP = 11 };

static void show_points(Cpu *c, u32 n)
{
    u32 kind = points_kind(n), sprite, x, right;

    if (!kind) return;
    if (kind >= ONE_UP) {
        kind = points_kind(n) = ONE_UP;
        if (n != 9) V(0x0284) = ONE_UP;
    }
    if (!points_time(n)) { points_kind(n) = 0; return; }
    if (points_time(n)-- == 0x2B) {             /* the first frame counts */
        u32 value = rom8(tables->score_values + kind);
        if (kind == ONE_UP) {
            V(0x075A) = V(0x075A) >= 0x7F && V(0x075A) != 0xFF ? 0x7F : V(0x075A) + 1;  /* lives */
            sound_3 = 5;
        }
        V(0x0145 + (value >> 4)) = value & 15;  /* which digit, and how much */
        call_near(c, tables->add_to_score);
    }

    /* The first free pair of sprites. */
    for (sprite = V(0x0B58); V(SPRITES + 1 + sprite) != OFF_SCREEN_Y; ) {
        sprite = (sprite + 8) & 255;
        if (sprite == 0x90) { sprite = V(0x0B58); break; }
    }
    if (points_y(n) >= 0x18) points_y(n)--;
    V(SPRITES + 1 + sprite) = V(SPRITES + 5 + sprite) = points_y(n);

    V(0x00E0) = (u8)n;
    x = points_x(n);
    right = (x + 8) & 0xFFFF;
    set_word(0x00E2, x);
    set_word(0x00DE, right);
    kind = points_kind(n);
    V(SPRITE_SIZES + sprite) = x >> 8 != 0;
    V(0x00DD) = (kind >= 6 && kind != ONE_UP ? 2 : 0) | (right >> 8 != 0);      /* 2: a big sprite */
    V(SPRITE_SIZES + 4 + sprite) = V(0x00DD);
    V(SPRITES + sprite) = (u8)x;
    V(SPRITES + 4 + sprite) = (u8)right;
    V(SPRITES + 2 + sprite) = rom8(tables->score_tiles + 2 * kind);
    V(SPRITES + 6 + sprite) = rom8(tables->score_tiles_right + 2 * kind);
    V(SPRITES + 3 + sprite) = 0x32;
    V(SPRITES + 7 + sprite) = V(SPRITES + 6 + sprite) == 0x0E ? 0x33 : 0x32;
}

/* Stars where the player hit something: five at a time, three pictures of four frames. */
static void show_hits(Cpu *c)
{
    u32 bank = c->DB;
    c->DB = tables->hit_effect[0] & 0xFF0000;
    for (u32 n = 0; n < 5; n++) {
        u32 picture;
        if (!V(0x0B25 + n)) continue;
        V(0x00E4) = V(0x0B25 + n) & 12;
        picture = V(0x00E4) / 4;
        if (picture == 3) { V(0x0B25 + n) = 0; continue; }
        c->X = n;
        c->Y = rom8(tables->hit_effect_sprites + n);
        call_near(c, tables->hit_effect[picture]);
    }
    c->DB = bank;
}

/* ---------------------------------------------------------------- the clock */

static u32 run_clock(Cpu *c)
{
    enum { FRAMES = EUROPE ? 20 : 24 };         /* per unit */
    u8 *digits = &V(0x07E9);

    if (!V(0x0770) || player_action < IN_CONTROL || player_action == DIES || (s8)(object_y_high(0) - 2) >= 0
            || V(0x078F))
        return DONE;
    if (!digits[0] && !digits[1] && !digits[2]) {               /* time is up */
        power_up = 0;
        set_a(c, 0);
        call_near(c, tables->injure);
        V(0x0759)++;
        return DONE;
    }
    if (digits[0] == 1 && !digits[1] && !digits[2]) sound_0 = 0xFF;     /* 100 left: hurry up */
    V(0x078F) = FRAMES;
    V(0x014A) = 0xFF;                                           /* one less */
    if (!V(0x0E73)) { c->Y = 0x23; call_near(c, tables->add_digits); }
    set_a(c, 0xA4);
    return tables->print_digits;
}

/* Blocks that were hit get their new look. */
static void update_hit_blocks(Cpu *c)
{
    for (int n = 1; n >= 0; n--) {
        slot = (u8)n;
        if (!V(0x03EE + n)) continue;
        scratch(6) = V(0x03E8 + n);
        scratch(7) = 5;
        scratch(2) = V(0x03E6 + n);
        V(word(0x06) + scratch(2)) = V(0x03EA + n);
        set_a(c, V(0x03EA + n));
        c->X = (u32)n;
        call_near(c, tables->replace_block);
        V(0x03EE + n) = 0;
    }
}

/* ================================================================ glue */

BOTH_GAMES(PlayerBGCollision, RTS, 9332)
{
    return touch_level(c);
}

ROUTINE(SMB1_PlayerXPhysics, RTS, 900)
{
    tables = &smb1_tables;
    choose_speed_limits(0);
    return DONE;
}

ROUTINE(SMBLL_PlayerXPhysics, RTS, 900)
{
    tables = &smbll_tables;
    choose_speed_limits(1);
    return DONE;
}

BOTH_GAMES(DrawPlayerLoop, RTS, 4000)
{
    draw_player_rows(c);
    return DONE;
}

BOTH_GAMES(FloateyNumbersRoutine, RTS, 100)
{
    show_points(c, c->X);
    return DONE;
}

BOTH_GAMES(ProcessHitEffects, RTL, 1014)
{
    Cpu before = *c;
    show_hits(c);
    c->A = before.A; c->X = before.X; c->Y = before.Y;
    return DONE;
}

BOTH_GAMES(RunGameTimer, RTS, 272)
{
    return run_clock(c);
}

BOTH_GAMES(BlockObjMT_Updater, RTS, 250)
{
    update_hit_blocks(c);
    return DONE;
}
