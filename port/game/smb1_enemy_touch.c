/* Super Mario Bros. / The Lost Levels: enemies against the level, each other and the player. */
#include "smb1.h"

#define touching(n)          V(0x0481 + (n))    /* bit 0: the player, 7 to 1: enemy slots 0 to 6 */
#define kicked_in_a_row(n)   V(0x012E + (n))
#define stomped_in_a_row     V(0x0284)
#define stomp_timer          V(0x079D)
#define injury_timer         V(0x07AE)
#define star_timer           V(0x07AF)

/* ---------------------------------------------------------------- points, stars */

/* Lets points rise from an enemy unless it already shows more.  Returns what the original leaves in
 * the A register, which decides some things by accident. */
u32 give_points(u32 n, u32 kind)
{
    u32 x;
    if (kind < V(0x0110 + n)) return kind;
    V(0x0110 + n) = (u8)kind;
    V(0x0138 + n) = 0x30;                       /* frames */
    V(0x0124 + n) = enemy_y(n);
    V(0x00E4) = enemy_x(n);
    V(0x00E5) = enemy_page(n);
    x = word(0x00E4) - scroll_x;
    set_word(0x0E50 + 2 * n, x);
    V(0x011A + n) = (u8)x;
    return x & 255;
}

/* ---------------------------------------------------------------- collision boxes */

/* A box that runs over the edge of the screen must not come in again at the other side. */
void clip_box(u32 object)
{
    u32 middle = (left_edge_page << 8 | left_edge_x) + 0x80, box = (u8)(object * 4);
    u8 *left = &box_edge(box), *right = &box_edge(box + 2);

    scratch(2) = (u8)middle;
    scratch(1) = (u8)(middle >> 8);
    if ((u32)(object_page(object) << 8 | object_x(object)) >= (middle & 0xFFFF)) {
        if (*right & 0x80) return;
        if (!(*left & 0x80)) *left = 0xFF;
        *right = 0xFF;
    } else {
        if (*left < 0xA0) return;
        if (*right & 0x80) *right = 0;
        *left = 0;
    }
}

/* parts: which parts have to be on the screen, others for enemies at the left edge. */
void make_masked_box(u32 n, u32 parts, u32 parts_at_left)
{
    int right = (int16_t)((enemy_page(n) << 8 | enemy_x(n)) - (left_edge_page << 8 | left_edge_x));
    scratch(0) = (u8)parts;
    scratch(1) = (u8)right;
    enemy_box_hidden(n) = hidden_parts(1) & (right <= 0 ? parts_at_left : parts);
    if (n != 9 && enemy_box_hidden(n)) {
        memset(&box_edge(4 * n + 4), 0xFF, 4);
        return;
    }
    make_box(n + 1, 1);
    clip_box(n + 1);
}

void make_enemy_box(u32 n) { make_masked_box(n, 0x48, 0x44); }

/* Enemies stay a little longer than they can be seen, except for a few that stay for good. */
void erase_if_far(u32 n)
{
    enum { MARGIN = 0x48 };
    u32 id = enemy_id(n), left, right, borrow;
    int wide = id == HAMMER_BRO || id == PIRANHA_PLANT || (lost_levels && id == UPSIDE_DOWN_PIRANHA), x;

    if (id == FLYING_CHEEP) return;
    /* The original does not take the carry between these steps along. */
    left = left_edge_x;
    if (wide) {
        left += 0x39;
        borrow = left < 0x100;
    } else
        borrow = id < PIRANHA_PLANT;
    left = (left & 255) - MARGIN - borrow;
    left = (left_edge_page << 8) + (left & 0x80000000 ? left | 0xFFFFFF00 : left);
    right = (right_edge_page << 8 | right_edge_x) + MARGIN;
    scratch(1) = (u8)left;
    scratch(0) = (u8)(left >> 8);
    scratch(3) = (u8)right;
    scratch(2) = (u8)(right >> 8);
    x = enemy_page(n) << 8 | enemy_x(n);
    if ((int16_t)((u32)x - left) >= 0) {
        if ((int16_t)((u32)x - right) < 0 || enemy_state(n) == EN_SPECIAL || id == PIRANHA_PLANT
                || (lost_levels && id == UPSIDE_DOWN_PIRANHA)
                || id == FLAGPOLE || id == STAR_FLAG || id == JUMPSPRING) return;
    }
    erase_enemy(n);
}

/* ---------------------------------------------------------------- defeated enemies */

static u32 face_player(u32 n) { return enemy_direction(n) = from_player(n) < 0 ? 2 : 1; }

/* Turns an enemy over: it hops up and away from the player.  a: see give_points(). */
static void turn_over(u32 n, u32 a)
{
    if (lost_levels) {
        if (a != POWER_UP && a != GOOMBA) enemy_state(n) = EN_TURNED_OVER;
    } else
        enemy_state(n) = (enemy_state(n) & 0xF0) | EN_TURNED_OVER;
    enemy_y(n) -= 2;
    enemy_y_speed(n) = enemy_id(n) == BLOOBER || area_type == UNDER_WATER ? 0xFF : 0xFD;
    {
        u32 direction = from_player(n) < 0 ? 2 : 1;
        if (enemy_id(n) != CANNON_BULLET && enemy_id(n) != BULLET_BILL) enemy_direction(n) = (u8)direction;
        enemy_x_speed(n) = rom8(ROM(SetStun_EnemyXSpeedTable) + direction - 1);
    }
}

/* Enemies with wings lose them first and become a Koopa of the same colour.  Super Mario Bros. does not
 * always look at the enemy's number for that but takes what is in the A register. */
static void lose_wings_turn_over(u32 n, u32 a)
{
    int wings;
    if (lost_levels) a = enemy_id(n);
    wings = a == 9 || (a >= PIRANHA_PLANT && a <= GREEN_FLYING_KOOPA && !(lost_levels && a == PIRANHA_PLANT));
    if (wings) enemy_id(n) = (u8)(a &= 1);
    turn_over(n, a);
}

/* Points, a sound and a star. */
static void show_defeat(u32 n, u32 points)
{
    enum { HIT = 3 };
    u32 a = give_points(n, points);
    if (lost_levels) {
        if (a != HIT) sound_0 = HIT;            /* meant to look at the sound, as below */
    } else if (sound_0 != HIT) {
        sound_0 = HIT;
        if (!EUROPE) show_hit(n);               /* no star in Europe */
    }
}

/* By a shell, a block from below, a fireball or a star. */
void defeat(u32 n)
{
    u32 a = enemy_id(n);
    if (a == PIRANHA_PLANT) a = enemy_y(n) += 0x19;
    else if (lost_levels && a == UPSIDE_DOWN_PIRANHA) enemy_y(n) -= 0x18;
    lose_wings_turn_over(n, a);
    enemy_state(n) = (enemy_state(n) & 0x1F) | EN_DEFEATED;
    show_defeat(n, enemy_id(n) == HAMMER_BRO ? 6 : enemy_id(n) == GOOMBA ? 1 : 2);
}

/* ---------------------------------------------------------------- fireballs */

/* Bowser takes five.  In worlds 1 to 7 of Super Mario Bros. he then turns out to be another enemy. */
static void hit_bowser(u32 n, u32 hit)
{
    u32 id;
    bowser_pose = 8;
    bowser_pose_time = 0x18;
    if (--bowser_health) {
        if (bowser_health == 1) { V(0x03CA) = 0; V(0x03CB) = 1; }
        if (EUROPE) sound_0 = 3;
        return;
    }
    bowser_pose_time = 0xFF;
    stop_falling(n);
    enemy_x_speed(n) = lost_levels ? 0xFF : 0;  /* there by mistake: what was in the A register */
    repeated_enemy = 0;
    enemy_y_speed(n) = 0xFE;
    id = enemy_id(n) = rom8(ROM(HandleEnemyFBallCol_EnemyIDTable) + world);
    V(0x02FC) = (u8)(n + 1);
    if (id != BOWSER && V(0x00DB) != 0x21) {    /* the other half goes */
        V(0x0077) = (u8)(n + 1);
        for (int k = 8; k > 0; k--)
            if (enemy_id(k) == BOWSER) { enemy_active(k) = enemy_id(k) = 0; break; }
    }
    enemy_state(n) = world < 3 ? EN_DEFEATED | 3 : EN_DEFEATED;
    show_defeat(hit, 9);
}

static void fireball_hits_enemy(u32 n)
{
    u32 hit = n, id;
    find_enemy_position(n);
    sound_0 = 1;
    if ((enemy_active(n) & 0x80) && enemy_id(enemy_active(n) & 15) == BOWSER) {
        hit_bowser(enemy_active(n) & 15, hit);
        return;
    }
    id = enemy_id(n);
    if (id == BOWSER) hit_bowser(n, hit);
    else if (id != BUZZY_BEETLE && id != BULLET_BILL && id != PODOBOO && id < FIRST_SPECIAL) defeat(n);
}

/* Fireball 0 or 1 against all enemies. */
void fireball_hits(u32 fireball)
{
    u32 state = V(0x0033 + fireball), box = 4 * fireball + 0x2C;
    if (!state || (state & 0x80) || (frame & 1)) return;
    for (int n = 8; n >= 0; n--) {
        u32 id = enemy_id(n);
        scratch(1) = (u8)n;
        if ((enemy_state(n) & EN_DEFEATED) || !enemy_active(n) || (id >= BALANCE_PLATFORM && id <= SMALL_LIFT_UP - 1)
                || (id == GOOMBA && enemy_state(n) >= 2) || enemy_box_hidden(n))
            continue;
        if (lost_levels) V(0x00E4) = (u8)n;
        if (!boxes_touch(4 * (u32)n + 4, box)) continue;
        V(0x0033 + slot) = 0x80;                /* bursts */
        fireball_hits_enemy((u32)n);
    }
}

/* ---------------------------------------------------------------- enemies and the level */

enum { UNDER = 0x15, RIGHT_SIDE = 0x16, LEFT_SIDE = 0x17 };     /* probes of block_at() */
#define BUMPED_BLOCK (lost_levels ? 0x2C : 0x27)

/* Coins, vines and hidden blocks do not stop enemies. */
int stops_enemies(u32 block)
{
    return block && block != tables->block.vine && block != tables->block.coin && block != tables->block.coin + 1
        && !(block >= tables->first_hidden_block && block <= tables->last_hidden_block);
}

static void bump(u32 n)
{
    if (n != 9 && (enemy_state(n) & EN_SLIDES)) {
        sound_0 = 1;
        show_hit(n);
    }
    if (enemy_id(n) == HAMMER_BRO) {
        scratch(0) = 0;
        hammer_bro_jumps(n, 0xFA);
    } else {
        enemy_x_speed(n) = (u8)-enemy_x_speed(n);
        enemy_direction(n) ^= 3;
    }
}

/* Two points at the side it moves to. */
static void check_side(u32 n)
{
    if (enemy_y(n) < 0x20) return;
    V(0x00EB) = 2;
    for (u32 probe = RIGHT_SIDE; probe <= LEFT_SIDE; probe++, V(0x00EB)--)
        if (enemy_direction(n) == V(0x00EB) && stops_enemies(block_at(n + 1, probe, 1))) {
            bump(n);
            return;
        }
}

static void land(u32 n)
{
    stop_falling(n);
    enemy_y(n) = (enemy_y(n) & 0xF0) | 8;
}

static void defeat_from_below(u32 n)
{
    defeat(n);
    enemy_y_speed(n) = 0xFC;
}

/* Nothing to stand on. */
static void walk_over_edge(u32 n)
{
    if (enemy_id(n) == RED_KOOPA && !enemy_state(n)) { bump(n); return; }    /* turns round */
    if (enemy_state(n) & EN_SLIDES)
        enemy_state(n) |= EN_IN_AIR;
    else
        enemy_state(n) = rom8(ROM(ChkForRedKoopa_EnemyStateTable) + enemy_state(n));
    check_side(n);
}

void jumping_koopa_touches_level(u32 n)
{
    if ((u8)(enemy_y(n) + 0x3E) >= 0x44 && (u8)(enemy_y_speed(n) + 2) >= 3
            && stops_enemies(block_at(n + 1, UNDER, 0))) {
        land(n);
        enemy_y_speed(n) = 0xFD;
    }
    check_side(n);
}

static void hammer_bro_touches_level(u32 n)
{
    u32 block = block_at(n + 1, UNDER, 0);
    if (block == BUMPED_BLOCK)
        defeat_from_below(n);
    else if (!block || enemy_timer(n))
        enemy_state(n) |= 1;
    else {
        enemy_state(n) &= 0x88;
        land(n);
        check_side(n);
    }
}

void enemy_touches_level(u32 n)
{
    u32 id = enemy_id(n), state = enemy_state(n), block;

    if ((state & EN_DEFEATED) || (u8)(enemy_y(n) + 0x3E) < 0x44 || (id == SPINY && enemy_y(n) < 0x25)) return;
    if (id == JUMPING_KOOPA) { jumping_koopa_touches_level(n); return; }
    if (id == HAMMER_BRO) { hammer_bro_touches_level(n); return; }
    if (lost_levels && id == UPSIDE_DOWN_PIRANHA) return;
    if (id >= BLOOBER && id != SPINY && id != POWER_UP) return;

    block = block_at(n + 1, UNDER, 0);
    if (!stops_enemies(block)) { walk_over_edge(n); return; }
    if (block == BUMPED_BLOCK) {
        u32 a = id;
        if (!lost_levels) V(word(0x06) + scratch(2)) = 0;
        if (id < FIRST_SPECIAL) {
            if (id == GOOMBA) defeat_from_below(n);
            a = give_points(n, 1);
        }
        lose_wings_turn_over(n, a);
        return;
    }
    if ((u8)(scratch(4) - 8) >= 5) { walk_over_edge(n); return; }    /* not at the top of the block */
    if (!(state & EN_IN_AIR)) {
        if ((state & EN_SLIDES) || !state) { check_side(n); return; }
        if (state != EN_SPECIAL) {
            if (state >= EN_WAKING) return;
            if (state == EN_TURNED_OVER) {
                enemy_long_timer(n) = id == SPINY ? 0 : 16;
                enemy_state(n) = EN_WAKING;
                land(n);
                return;
            }
        }
        if (id != GOOMBA) {
            int walks = 1;
            if (id == SPINY) {
                enemy_direction(n) = 1;
                enemy_x_speed(n) = 8;
                walks = (frame & 7) != 0;
            }
            if (walks && enemy_direction(n) == (from_player(n) < 0 ? 2 : 1)) bump(n);
        }
    }
    land(n);
    enemy_state(n) = enemy_state(n) & EN_SLIDES ? enemy_state(n) & ~EN_IN_AIR : 0;
}

/* ---------------------------------------------------------------- enemies and each other */

static int takes_part(u32 n)
{
    u32 id = enemy_id(n);
    return id < FIRST_SPECIAL && id != LAKITU && id != PIRANHA_PLANT && !(lost_levels && id == UPSIDE_DOWN_PIRANHA)
        && !enemy_box_hidden(n);
}

/* One sound after another gets higher for every enemy that a shell hits. */
static void kick_sound(u32 shell)
{
    u32 sound = (u8)(++kicked_in_a_row(shell) + 0x12);
    sound_0 = sound >= 0x1A ? 0 : (u8)sound;
}

static void two_enemies_meet(u32 n, u32 other)
{
    if ((enemy_state(n) | enemy_state(other)) & EN_DEFEATED) return;
    if (enemy_id(n) == HAMMER_BRO) enemy_state(n) = 0;
    if (enemy_state(n) >= EN_KICKED) {
        if (enemy_state(other) & EN_SLIDES) {   /* two shells */
            give_points(n, 6);
            defeat(n);
        }
        defeat(other);
        give_points(other, (u8)(kicked_in_a_row(n) + 4));
        kick_sound(n);
    } else if (enemy_state(other) >= EN_KICKED) {
        if (enemy_id(other) == HAMMER_BRO) return;
        defeat(n);
        if (lost_levels) show_hit(n);
        give_points(n, (u8)(kicked_in_a_row(other) + 4));
        kick_sound(other);
    } else {
        turn_round(other);
        turn_round(n);
    }
}

/* Slot n and all below it, every other frame. */
void enemies_touch(u32 n)
{
    if (!(frame & 1) || area_type == UNDER_WATER || !takes_part(n)) return;
    for (u32 other = n; other--; ) {
        scratch(1) = (u8)other;
        if (!enemy_active(other) || !takes_part(other)) continue;
        if (!boxes_touch(4 * other + 4, 4 * n + 4)) {
            touching(other) &= rom8(ROM(EnemiesCollision_0481Table) + n);
            continue;
        }
        if (!((enemy_state(n) | enemy_state(other)) & EN_SLIDES)) {
            u32 bit = rom8(ROM(EnemiesCollision_Table) + n);
            if (touching(other) & bit) continue;                /* they have met already */
            touching(other) |= bit;
        }
        two_enemies_meet(n, other);
    }
}

/* ---------------------------------------------------------------- enemies and the player */

void injure_player(Cpu *c)
{
    if (injury_timer || (lost_levels && star_timer)) return;
    set_a(c, 0);
    call_near(c, ROM(ForceInjury));
}

static void bounce(u32 id)
{
    u32 speed = 0xFB;
    if (lost_levels) speed = id == RED_FLYING_KOOPA || id == GREEN_FLYING_KOOPA ? 0xF8 : 0xFA;
    object_y_speed(0) = (u8)(EUROPE ? speed - 1 : speed);
}

static void stomp(Cpu *c, u32 n)
{
    u32 id = enemy_id(n), points;

    if (id == SPINY) { injure_player(c); return; }
    sound_0 = 2;
    points = id == FLYING_CHEEP || id == BULLET_BILL || id == CANNON_BULLET || id == PODOBOO ? 0
           : id == HAMMER_BRO ? 1 : id == LAKITU ? 2 : id == BLOOBER ? 3 : 4;
    if (points < 4) {                           /* falls down at once */
        u8 direction = enemy_direction(n);
        give_points(n, rom8(ROM(EnemyStomped_Table) + points));
        turn_over(n, direction);
        enemy_direction(n) = direction;
        enemy_state(n) = EN_DEFEATED;
        stop_falling(n);
        enemy_x_speed(n) = 0;
        if (lost_levels) bounce(id); else object_y_speed(0) = 0xFD;
    } else if (id >= 9) {                       /* loses its wings */
        enemy_id(n) = id & 1;
        enemy_state(n) = 0;
        give_points(n, 3);
        stop_falling(n);
        enemy_x_speed(n) = rom8(ROM(EnemyStomped_EnemyXSpeedTable) + face_player(n) - 1);
        bounce(id);
    } else {
        enemy_state(n) = EN_STOMPED;
        give_points(n, (u8)(++stomped_in_a_row + stomp_timer));
        stomp_timer++;
        enemy_long_timer(n) = rom8(ROM(EnemyStomped_07A2Table) + hard_mode);
        bounce(id);
    }
}

/* Is the player's lower part above the enemy? */
static int comes_from_above(u32 n)
{
    u32 id = enemy_id(n);
#if EUROPE
    return (u8)(object_y(0) + (id == FLYING_CHEEP ? 7 : 0x14) + (id >= FLYING_CHEEP)) < enemy_y(n);
#else
    return id >= BLOOBER && (u8)(object_y(0) + 12) < enemy_y(n);
#endif
}

static void kick(u32 n)
{
    u32 points = (u8)(stomped_in_a_row + 3);
    sound_0 = 3;
    show_hit(n);
    V(0x0F40 + n) = 0;
    enemy_state(n) |= EN_SLIDES;
    enemy_x_speed(n) = rom8(ROM(PlayerEnemyCollision_EnemyXSpeedTable) + face_player(n) - 1);
    if (enemy_long_timer(n) < 3) points = rom8(ROM(PlayerEnemyCollision_Table) + enemy_long_timer(n));  /* just in time */
    give_points(n, points);
}

void touch_player(Cpu *c, u32 n)
{
    u32 id = enemy_id(n), state = enemy_state(n);

    if ((frame & 1) || (hidden_parts(0) & 0xF0)) return;
    if (!(n == 9 && screen_x(1) >= 0xF4) && enemy_box_hidden(n)) return;
    if (player_action != IN_CONTROL || (state & EN_DEFEATED)) return;
    if (!boxes_touch(0, 4 * n + 4)) { touching(n) &= 0xFE; return; }
    if (id == POWER_UP) { take_power_up(c, n); return; }
    if (star_timer) { defeat(n); return; }
    if ((touching(n) & 1) || enemy_box_hidden(n)) return;
    touching(n) |= 1;

    if (id != SPINY && id != CANNON_BULLET) {
        if (id == PIRANHA_PLANT || id == PODOBOO || (lost_levels && id == UPSIDE_DOWN_PIRANHA)
                || id >= FIRST_SPECIAL || area_type == UNDER_WATER) {
            injure_player(c);
            return;
        }
        if (!(state & EN_SLIDES) && (state & 7) >= 2) {         /* a shell, or a flat Goomba */
            if (id != GOOMBA) kick(n);
            return;
        }
    }
    if ((s8)object_y_speed(0) > 0 || comes_from_above(n) || stomp_timer) {
        stomp(c, n);
        return;
    }
    if (injury_timer) return;
    /* An enemy that comes from this side turns round as well. */
    if ((screen_x(0) >= screen_x(1)) != (enemy_direction(n) == 1)) turn_round(n);
    injure_player(c);
}

/* ---------------------------------------------------------------- one enemy, one frame */

static void run_normal_enemy(Cpu *c, u32 n)
{
    enemy_look(n) = 0x20;
    find_hidden_parts(n + 1, 1);
    find_enemy_position(n);
    draw_enemy(c, n);
    make_enemy_box(n);
    enemy_touches_level(n);
    enemies_touch(n);
    touch_player(c, n);
    if (!frozen) move_enemy(n);
    erase_if_far(n);
}

/* ================================================================ glue */

BOTH_GAMES(SetupFloateyNumber, RTS, 650)
{
    set_a(c, give_points(c->X, reg_a(c)));
    return DONE;
}

BOTH_GAMES(GetEnemyBoundBox, RTS, 1590)
{
    make_enemy_box(c->X);
    c->X = slot;
    return DONE;
}

BOTH_GAMES(OffscreenBoundsCheck, RTS, 800)
{
    erase_if_far(c->X);
    return DONE;
}

BOTH_GAMES(ShellOrBlockDefeat, RTS, 2160)
{
    defeat(c->X);
    return DONE;
}

BOTH_GAMES(EnemyToBGCollisionDet, RTS, 2610)
{
    enemy_touches_level(c->X);
    c->X = slot;
    return DONE;
}

BOTH_GAMES(EnemiesCollision, RTS, 360)
{
    enemies_touch(c->X);
    c->X = slot;
    return DONE;
}

BOTH_GAMES(PlayerEnemyCollision, RTS, 590)
{
    u32 n = c->X;
    touch_player(c, n);
    c->X = n;
    return DONE;
}

BOTH_GAMES(RunNormalEnemies, RTS, 19570)
{
    run_normal_enemy(c, c->X);
    c->X = slot;
    return DONE;
}

BOTH_GAMES(RunFirebarObj, RTS, 8120)
{
    u32 n = c->X;
    run_firebar(c, n);
    erase_if_far(n);
    c->X = n;
    return DONE;
}

/* The enemies have one list of routines, the items, platforms and Bowser another. */
BOTH_GAMES(RunEnemyObjectsCore, RTS, 290)
{
    u32 id = enemy_id(slot), entry = ROM(RunEnemyObjectsCore_Ptrs) + 2 * (id < FIRST_SPECIAL ? 0 : id - 20);
    c->X = slot;
    scratch(4) = rom8(entry);
    scratch(5) = rom8(entry + 1);
    c->Y = 2 * (id < FIRST_SPECIAL ? 0 : id - 20);
    set_a(c, scratch(5));
    return (entry & 0xFF0000) | word(0x04);
}

BOTH_GAMES(FireballEnemyCollision, RTS, 1500)
{
    fireball_hits(c->X);
    c->X = slot;
    return DONE;
}
