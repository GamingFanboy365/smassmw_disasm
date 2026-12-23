/* Super Mario Bros. / The Lost Levels: how the enemies move.  n is always the enemy's slot. */
#include "smb1.h"

/* The European games run 50 frames a second instead of 60: falling is a little stronger there. */
#define FALLS(usa, europe)   (EUROPE ? (europe) : (usa))

/* Distance from the player, right positive; $00 keeps the low byte. */
int from_player(u32 n)
{
    int x = (int16_t)((enemy_page(n) << 8 | enemy_x(n)) - (object_page(0) << 8 | object_x(0)));
    scratch(0) = (u8)x;
    return x;
}

static u32 direction_to_player(u32 n) { return from_player(n) < 0 ? 1 : 2; }

/* Empties the slot.  Returns 0, which some callers use. */
static u32 clear_slot(u32 n)
{
    if (n == 9) {
        for (u32 k = 0; k < 4; k++) V(0x09E1 + 4 * k) = OFF_SCREEN_Y;
        if (V(0x00DB) == 0x22) V(0x0743) = 0;
    }
    enemy_active(n) = enemy_id(n) = enemy_state(n) = 0;
    V(0x0110 + n) = V(0x012E + n) = 0;
    enemy_timer(n) = V(0x03A2 + n) = 0;
    enemy_look(n) = 0x20;
    return 0;
}

u32 erase_enemy(u32 n)
{
    enemy_long_timer(n) = 0;
    return clear_slot(n);
}

void stop_falling(u32 n) { enemy_y_speed(n) = enemy_y_force(n) = 0; }

static void reverse(u32 n)
{
    enemy_x_speed(n) = (u8)-enemy_x_speed(n);
    enemy_direction(n) ^= 3;
}

void turn_round(u32 n)
{
    u32 id = enemy_id(n);
    if (id == SPINY || id == JUMPING_KOOPA
            || (id < BLOOBER && id != HAMMER_BRO && !(lost_levels && id == UPSIDE_DOWN_PIRANHA)))
        reverse(n);
}

/* ---------------------------------------------------------------- falling */

static void fall(u32 n, u32 pull, u32 highest_speed)
{
    scratch(0) = (u8)pull;
    scratch(2) = (u8)highest_speed;
    move_by_gravity(n + 1, 0);
}

void enemy_falls(u32 n)
{
    fall(n, enemy_state(n) == EN_SPECIAL ? 0x20 : 0x3D, FALLS(3, 4));
}

static void falls_lightly(u32 n) { fall(n, FALLS(0x1C, 0x1F), FALLS(3, 4)); }
static void sinks(u32 n) { fall(n, FALLS(0x0F, 0x12), 2); }
static u32 moves_sideways(u32 n) { return move_sideways(n + 1); }

/* ---------------------------------------------------------------- walking */

static void walk(u32 n)
{
    u32 state = enemy_state(n), change = 0;

    if (!(state & (EN_IN_AIR | EN_SLIDES))) {
        if (state & EN_DEFEATED) {
            enemy_falls(n);
            moves_sideways(n);
            return;
        }
        if ((state & 7) >= EN_WAKING && (state & 7) != EN_SPECIAL) {    /* lies there */
            if (enemy_long_timer(n)) {
                if (enemy_long_timer(n) == FALLS(14, 11) && enemy_id(n) == GOOMBA) erase_enemy(n);
                return;
            }
            enemy_state(n) = 0;                 /* gets up again */
            enemy_direction(n) = (frame & 1) + 1;
            enemy_x_speed(n) = rom8(ROM(ReviveStunned_EnemyXSpeedTable) + (frame & 1) + (hard_mode ? 2 : 0));
            return;
        }
    }
    if ((state & EN_IN_AIR) || (!(state & EN_SLIDES) && (state & 7))) {
        enemy_falls(n);
        state = enemy_state(n);
        if (state == EN_TURNED_OVER) { moves_sideways(n); return; }
        if ((state & EN_IN_AIR) && enemy_id(n) != POWER_UP) change = 1;     /* slower in the air */
    }
    {
        u8 speed = enemy_x_speed(n);
        if (speed & 0x80) change += 2;
        enemy_x_speed(n) = speed + rom8(ROM(MoveNormalEnemy_EnemyXSpeedTable) + change);
        moves_sideways(n);
        enemy_x_speed(n) = speed;
    }
}

/* ---------------------------------------------------------------- Hammer Bros. */

/* Hammers have their own list; a hammer slot is free when the slot of an enemy that would share its
 * sprites is, too. */
static int throw_hammer(u32 n)
{
    u32 hammer = V(0x07B8) & 7 ? V(0x07B8) & 7 : V(0x07B8) & 8;
    if (V(0x0039 + hammer) || enemy_active(rom8(ROM(SpawnHammerObj_Index) + hammer))) return 0;
    V(0x06AE + hammer) = (u8)n;                 /* who threw it */
    V(0x0039 + hammer) = 0x90;
    V(0x049C + hammer) = 7;
    return 1;
}

static void hammer_bro_walks(u32 n)
{
    enemy_x_speed(n) = frame & 0x40 ? FALLS(0xFC, 0xFB) : FALLS(4, 5);
    enemy_direction(n) = (u8)direction_to_player(n);
    if (enemy_direction(n) == 2 && !enemy_long_timer(n)) enemy_x_speed(n) = FALLS(0xF8, 0xF6);      /* comes closer */
    walk(n);
}

/* $00 is 1 if the length of the wait may be chosen at random. */
void hammer_bro_jumps(u32 n, u32 speed)
{
    u32 wait = scratch(0) & enemy_random(n + 1);
    enemy_y_speed(n) = (u8)speed;
    enemy_state(n) |= 1;
    enemy_timer(n) = rom8(ROM(ProcHammerBro_SetJump_0792Table) + (hard_enemies ? wait : 0));
    V(0x020F + n) = enemy_random(n) | 0xC0;     /* frames until the next jump */
    hammer_bro_walks(n);
}

static void hammer_bro(u32 n)
{
    if (enemy_state(n) & EN_DEFEATED) {
        enemy_falls(n);
        moves_sideways(n);
    } else if (V(0x020F + n)) {
        V(0x020F + n)--;
        if (!(hidden_parts(1) & 12)) {
            u8 *until_throw = &V(0x03A2 + n);
            if (!*until_throw) {
                *until_throw = rom8(ROM(ProcHammerBro_03A2Table) + hard_enemies);
                if (throw_hammer(n)) enemy_state(n) |= 8;
                else --*until_throw;
            } else
                --*until_throw;
        }
        hammer_bro_walks(n);
    } else if ((enemy_state(n) & 7) == 1)
        hammer_bro_walks(n);
    else {
        /* High up they drop to the floor below, low down they jump to the one above, and in
         * between it is random. */
        u32 speed = 0xFA;
        scratch(0) = 0;
        if (enemy_y(n) < 0x70) { speed = 0xFD; scratch(0) = 1; }
        else if (enemy_y(n) < 0x80 && (enemy_random(n) & 1)) speed = 0xFD;
        hammer_bro_jumps(n, speed);
    }
}

/* ---------------------------------------------------------------- flying */

static void red_flying_koopa(u32 n)
{
    if (!enemy_y_speed(n) && !enemy_y_force(n)) {
        enemy_y_part(n) = 0;
        if (enemy_y(n) < object_x_part(n + 1)) {                /* above its way: this holds the top */
            if (!(frame & 7)) enemy_y(n)++;
            return;
        }
    }
    scratch(0) = 3;
    scratch(1) = 6;
    scratch(2) = 2;
    move_by_gravity(n + 1, enemy_y(n) >= enemy_x_speed(n));     /* and this the middle */
}

/* Speeds up to `limit` and slows down again, every fourth frame.  The speed on the Y axis counts the
 * half swings. */
static void swing(u32 n, u32 limit)
{
    scratch(1) = (u8)limit;
    if (frame & 3) return;
    if (enemy_y_speed(n) & 1) {
        if (enemy_x_speed(n)) enemy_x_speed(n)--; else enemy_y_speed(n)++;
    } else {
        if (enemy_x_speed(n) != limit) enemy_x_speed(n)++; else enemy_y_speed(n)++;
    }
}

static void move_in_swing(u32 n)
{
    u8 speed = enemy_x_speed(n);
    int right = enemy_y_speed(n) & 2;
    if (!right) enemy_x_speed(n) = (u8)-speed;
    enemy_direction(n) = right ? 1 : 2;
    scratch(0) = (u8)moves_sideways(n);
    enemy_x_speed(n) = speed;
}

static void green_flying_koopa(u32 n)
{
    swing(n, 0x13);
    move_in_swing(n);
    if (frame & 3) return;
    scratch(0) = frame & 0x40 ? 1 : 0xFF;
    enemy_y(n) += scratch(0);
}

/* How fast Lakitu flies.  $01-$03 hold three speeds for how fast the player runs. */
static u32 lakitu_speed(u32 n)
{
    enum { PLAYER_RUNS = FALLS(0x19, 0x1D) };
    int distance = from_player(n);
    u32 side = distance < 0, which = 0, player_speed = object_x_speed(0), moved = V(0x0775);

    if (side) scratch(0) = (u8)-scratch(0);
    if (scratch(0) >= 0x3C) {
        scratch(0) = 0x3C;
        if (enemy_id(n) == LAKITU && side != enemy_y_speed(n)) {
            if (enemy_y_speed(n) && --enemy_x_speed(n)) return enemy_x_speed(n);    /* brakes first */
            enemy_y_speed(n) = (u8)side;
        }
    }
    scratch(0) = (scratch(0) & 0x3C) >> 2;
    if (player_speed && moved) {
        which = player_speed >= PLAYER_RUNS && moved >= 2 ? 2 : 1;
        if (enemy_id(n) != SPINY && !enemy_y_speed(n)) which = 0;
    }
    return (u8)(scratch(1 + which) - scratch(0) - 1);
}

static void lakitu(u32 n)
{
    u32 speed = 0x10;
    if (enemy_state(n) & EN_DEFEATED) { enemy_falls(n); return; }
    if (enemy_state(n)) {
        enemy_y_speed(n) = 0;
        repeated_enemy = 0;
    } else {
        repeated_enemy = SPINY;
        for (u32 k = 0; k < 3; k++) scratch(1 + k) = rom8(ROM(MoveLakitu_Temp01Table) + k);
        speed = lakitu_speed(n);
    }
    enemy_x_speed(n) = (u8)speed;
    enemy_direction(n) = 1;
    if (!(enemy_y_speed(n) & 1)) {
        enemy_x_speed(n) = (u8)-speed;
        enemy_direction(n) = 2;
    }
    moves_sideways(n);
}

static void bullet_bill(u32 n)
{
    if (enemy_state(n) & EN_DEFEATED) { falls_lightly(n); return; }
    enemy_x_speed(n) = 0xE8;
    moves_sideways(n);
}

static void flying_cheep(u32 n)
{
    int defeated = enemy_state(n) & EN_DEFEATED;
#if EUROPE
    if (!defeated) moves_sideways(n);
    fall(n, defeated ? 0x20 : 0x17, 5);
#else
    u32 k, away;
    if (defeated) {
        enemy_look(n) = 0x20;
        falls_lightly(n);
        return;
    }
    moves_sideways(n);
    fall(n, 0x0D, 5);
    /* Sprite priority by height.  The table has 5 entries, and k can be up to 15. */
    k = enemy_y_force(n) >> 4;
    away = (u8)(enemy_y(n) - rom8(ROM(MoveFlyingCheepCheep_Table) + k));
    if (away & 0x80) away = (u8)-away;
    if (away < 8) k = (u8)(enemy_y_force(n) + 0x10) >> 4;
    enemy_look(n) = rom8(ROM(MoveFlyingCheepCheep_0257Table) + k);
#endif
}

/* ---------------------------------------------------------------- in the water */

/* The vertical part: gather speed, glide, sink, again and again.  $043D is the speed. */
static void bloober_swims(u32 n, u32 carry)
{
    u32 step = !(frame & 7);
    if (enemy_y_speed(n) & 2) {
        /* The original adds a carry that is left over from before. */
        if (!enemy_long_timer(n) && (u8)(enemy_y(n) + FALLS(0x10, 0x0C) + carry) >= object_y(0))
            enemy_y_speed(n) = 0;               /* deep enough */
        else if (!(frame & 1))
            enemy_y(n)++;
    } else if (enemy_y_speed(n) & 1) {
        if (!step) return;
        enemy_x_speed(n) = --enemy_y_force(n);
        if (!enemy_y_force(n)) {
            enemy_y_speed(n)++;
            enemy_long_timer(n) = 2;
        }
    } else {
        if (!step) return;
        enemy_x_speed(n) = ++enemy_y_force(n);
        if (enemy_y_force(n) == 2) enemy_y_speed(n)++;
    }
}

static void bloober(u32 n)
{
    u32 carry = 0, y, x;
    if (enemy_state(n) & EN_DEFEATED) { sinks(n); return; }
    if (!(enemy_random(n) & rom8(ROM(MoveBloober_Table) + hard_enemies))) {     /* a new direction */
        carry = 1;
        if (n & 1)
            enemy_direction(n) = facing;        /* the player's */
        else {
            carry = (enemy_page(n) << 8 | enemy_x(n)) >= (object_page(0) << 8 | object_x(0));
            enemy_direction(n) = from_player(n) < 0 ? 1 : 2;
        }
    }
    bloober_swims(n, carry);
    y = (u8)(enemy_y(n) - enemy_y_force(n));
    if (y >= 0x20) enemy_y(n) = (u8)y;
    x = enemy_page(n) << 8 | enemy_x(n);
    x = enemy_direction(n) == 1 ? x + enemy_x_speed(n) : x - enemy_x_speed(n);
    enemy_x(n) = (u8)x;
    enemy_page(n) = (u8)(x >> 8);
}

static void swimming_cheep(u32 n)
{
    u32 x, y, by = lost_levels ? 0x40 : 0x20, away;
    if (enemy_state(n) & EN_DEFEATED) { sinks(n); return; }
    scratch(3) = 0;
    x = (enemy_page(n) << 16 | enemy_x(n) << 8 | object_x_part(n + 1))
        - rom8(ROM(MoveSwimmingCheepCheep_Temp02Table) + enemy_id(n) - SWIMMING_CHEEP_1);
    object_x_part(n + 1) = (u8)x;
    enemy_x(n) = (u8)(x >> 8);
    enemy_page(n) = (u8)(x >> 16);
    scratch(2) = (u8)by;
    if (n < 2) return;                          /* the first two swim straight ahead */

    y = enemy_y_high(n) << 16 | enemy_y(n) << 8 | enemy_y_part(n);
    y = enemy_x_speed(n) >= 0x10 ? y + by : y - by;             /* 16 down, 0 up */
    enemy_y_part(n) = (u8)y;
    enemy_y(n) = (u8)(y >> 8);
    enemy_y_high(n) = (u8)(y >> 16);
    away = (u8)(enemy_y(n) - enemy_y_force(n));                 /* from where it began */
    if (away & 0x80) {
        if ((u8)-away >= 15) enemy_x_speed(n) = 0x10;
    } else if (away >= 15)
        enemy_x_speed(n) = 0;
}

/* ---------------------------------------------------------------- lava, pipes */

static void podoboo(Cpu *c, u32 n)
{
    if (!enemy_long_timer(n)) {                 /* jumps again */
        c->X = n;
        call_near(c, ROM(InitPodoboo));
        enemy_y_force(n) = enemy_random(n) | 0x80;
        enemy_long_timer(n) = (enemy_y_force(n) & 15) | 6;
        enemy_y_speed(n) = 0xF9;
    }
    if ((s8)enemy_y_speed(n) >= 0 && enemy_y(n) >= 0xC0 && V(0x0B00 + n) == 2) {
        V(0x0B00 + n)++;
        V(0x0B09 + n) = 0;
        sound_3 = 0x27;
    }
    V(0x0B09 + n)++;
    c->X = n;
    call_far(c, ROM(RunPodobooEffect));
    falls_lightly(n);
}

/* Between the row in $043D (down) and the one in $041D (up).  The speed on the Y axis is 1 while it moves. */
static void piranha_plant(u32 n)
{
    enum { RED = 0x2C };                        /* The Lost Levels: this colour moves twice as fast */
    int fast = lost_levels && V(0x0F24) == RED;
    if (!enemy_state(n) && !enemy_timer(n)) {
        if (!enemy_y_speed(n)) {
            if (!(enemy_x_speed(n) & 0x80)) {   /* does not come out beside the player */
                if (from_player(n) < 0) scratch(0) = (u8)-scratch(0);
                if (scratch(0) < (lost_levels ? V(0x0F25) : 0x21)) { enemy_look(n) = 0; return; }
            }
            enemy_x_speed(n) = (u8)-enemy_x_speed(n);
            enemy_y_speed(n)++;
        }
        scratch(0) = enemy_x_speed(n) & 0x80 ? enemy_y_part(n) : enemy_y_force(n);
        if ((fast || (frame & 1)) && !frozen) {
            enemy_y(n) += enemy_x_speed(n);
            if (enemy_y(n) == scratch(0)) {
                enemy_y_speed(n) = 0;
                enemy_timer(n) = 0x40;
            }
        }
    }
    enemy_look(n) = 0;
}

static void upside_down_piranha(u32 n)
{
    if (enemy_state(n) || enemy_timer(n)) return;
    if (!enemy_y_speed(n)) {
        enemy_x_speed(n) = (u8)-enemy_x_speed(n);
        enemy_y_speed(n)++;
    }
    scratch(0) = enemy_x_speed(n) & 0x80 ? enemy_y_force(n) : enemy_y_part(n);
    if (frozen) return;
    enemy_y(n) += enemy_x_speed(n);
    if (enemy_y(n) == scratch(0)) {
        enemy_y_speed(n) = 0;
        enemy_timer(n) = 0x20;
    }
}

/* ---------------------------------------------------------------- each kind its own way */

void move_enemy(Cpu *c, u32 n)
{
    u32 id = enemy_id(n), entry = ROM(EnemyMovementSubs_Ptrs) + 2 * id;
    scratch(4) = rom8(entry);                   /* where the original jumps to */
    scratch(5) = rom8(entry + 1);
    switch (id) {
    case UPSIDE_DOWN_PIRANHA: if (lost_levels) upside_down_piranha(n); else walk(n); break;
    case HAMMER_BRO: hammer_bro(n); break;
    case BLOOBER: bloober(n); break;
    case BULLET_BILL: bullet_bill(n); break;
    case SWIMMING_CHEEP_1: case SWIMMING_CHEEP_2: swimming_cheep(n); break;
    case PODOBOO: podoboo(c, n); break;
    case PIRANHA_PLANT: piranha_plant(n); break;
    case JUMPING_KOOPA: falls_lightly(n); moves_sideways(n); break;
    case RED_FLYING_KOOPA: red_flying_koopa(n); break;
    case GREEN_FLYING_KOOPA: green_flying_koopa(n); break;
    case LAKITU: lakitu(n); break;
    case FLYING_CHEEP: flying_cheep(n); break;
    case 9: case 19: break;                     /* not used */
    default: walk(n);
    }
}

/* ---------------------------------------------------------------- bars of fire */

/* Position of flame number `flame` for one of 32 angles: distances from the centre in $01 and
 * $02, and in $03 which of them count to the left or upwards. */
static void flame_position(u32 angle, u32 flame)
{
    u32 row = rom8(ROM(FirebarTblOffsets) + flame), across = angle & 15, up = (angle + 8) & 15;
    if (across > 8) across = 16 - across;
    if (up > 8) up = 16 - up;
    scratch(1) = rom8(ROM(FirebarPosLookupTbl) + (u8)(row + across));
    scratch(2) = rom8(ROM(FirebarPosLookupTbl) + (u8)(row + up));
    scratch(3) = rom8(ROM(FirebarMirrorData) + (angle >> 3));
}

/* Four pictures, and hurts the player where they are within 8 pixels of the flame at $06, $07. */
static void show_flame(Cpu *c, u32 n, u32 sprite)
{
    V(0x0902 + sprite) = 0xBE ^ (frame >> 2 & 1);
    V(0x0903 + sprite) = 0x38 | (frame & 8 ? 0xC0 : 0);

    if (!V(0x07AF) && !frozen) {
        scratch(5) = 0;
        if (object_y_high(0) == 1) {
            u32 y = object_y(0);
            if (player_small || crouching) {    /* only the lower half counts */
                scratch(5) = 2;
                y = (u8)(y + 0x18);
            }
            for (;;) {
                u32 away = (u8)(y - scratch(7));
                if (away & 0x80) away = (u8)-away;
                if (away < 8 && scratch(6) < 0xF0) {
                    u32 across;
                    scratch(4) = screen_x(0) + 4;
                    across = (u8)(scratch(4) - scratch(6));
                    if (across & 0x80) across = (u8)-across;
                    if (across < 8) {
                        u8 flame = scratch(0);
                        /* Super Mario Bros. always turns the enemy in slot 0. */
                        enemy_direction(lost_levels ? n : 0) = scratch(4) >= scratch(6) ? 1 : 2;
                        injure_player(c);
                        scratch(0) = flame;
                        break;
                    }
                }
                if (scratch(5) == 2) break;
                y = (u8)(object_y(0) + rom8(ROM(FirebarYPos) + scratch(5)));
                scratch(5)++;
            }
        }
    }
    scratch(6) = (u8)(sprite + 4);              /* the next sprite */
}

static void place_flame(Cpu *c, u32 n)
{
    enum { NOWHERE = 0xF8 };
    u32 sprite = scratch(6), x, y, away;
    x = (u8)(screen_x(1) + (scratch(3) & 1 ? scratch(1) : (u8)-scratch(1)));
    V(0x0900 + sprite) = scratch(6) = (u8)x;
    away = x >= screen_x(1) ? x - screen_x(1) : screen_x(1) - x;
    scratch(5) = scratch(3) >> 1;
    if (away >= 0x59)                           /* came out at the other edge */
        y = NOWHERE;
    else if (screen_y(1) == NOWHERE)
        y = NOWHERE;
    else {
        y = (u8)(screen_y(1) + (scratch(5) & 1 ? scratch(2) : (u8)-scratch(2)));
        scratch(5) >>= 1;
    }
    V(0x0901 + sprite) = scratch(7) = (u8)y;
    V(0x0D00 + sprite) = y >= OFF_SCREEN_Y;
    show_flame(c, n, sprite);
}

void run_firebar(Cpu *c, u32 n)
{
    u32 angle, flames;
    find_hidden_parts(n + 1, 1);
    if (hidden_parts(1) & 8) return;
    if (!frozen) {                              /* turns: angle and its fraction */
        u32 turn = enemy_y_speed(n) << 8 | enemy_x_speed(n);
        scratch(7) = V(0x0388 + n);
        turn = V(0x0203 + n) ? turn - scratch(7) : turn + scratch(7);
        enemy_x_speed(n) = (u8)turn;
        enemy_y_speed(n) = turn >> 8 & 31;
    }
    angle = enemy_y_speed(n);
    if (enemy_id(n) >= LONG_FIREBAR && (angle == 8 || angle == 24)) enemy_y_speed(n) = (u8)++angle;
    V(0x00EF) = (u8)angle;
    find_screen_position(n + 1, 1);
    V(0x0901 + enemy_sprites(n)) = scratch(7) = screen_y(1);
    V(0x0900 + enemy_sprites(n)) = scratch(6) = screen_x(1);
    scratch(0) = 1;
    show_flame(c, n, enemy_sprites(n));
    flames = V(0x00ED) = enemy_id(n) >= LONG_FIREBAR ? 11 : 5;
    for (scratch(0) = 0; scratch(0) < flames; ) {
        flame_position(V(0x00EF), scratch(0));
        place_flame(c, n);
        if (scratch(0) == 4) scratch(6) = enemy_sprites(V(0x06CF));     /* the rest borrow another slot's sprites */
        scratch(0)++;
    }
}

/* ---------------------------------------------------------------- bullets from cannons */

static void run_cannon_bullet(Cpu *c, u32 n)
{
    if (!frozen) {
        if (!enemy_state(n)) {                  /* leaves the cannon now */
            int away;
            u32 right;
            if ((hidden_parts(1) & 12) == 12) { erase_enemy(n); return; }
            away = from_player(n);
            enemy_direction(n) = away < 0 ? 1 : 2;
            enemy_x_speed(n) = rom8(ROM(BulletBillHandler_EnemyXSpeedTable) + (away >= 0));
            right = (enemy_page(n) << 8 | enemy_x(n)) >= (object_page(0) << 8 | object_x(0));
            if ((u8)(scratch(0) + 0x28 + right) < 0x50) { erase_enemy(n); return; }     /* too close */
            enemy_state(n) = 1;
            enemy_timer(n) = FALLS(10, 9);
            sound_3 = 0x4A;
            set_a(c, 0x4A);
            c->X = n;
            call_near(c, ROM(InitBulletBillSpawnEffect));
        }
        if ((hidden_parts(1) & 0xF0) == 0xF0) { erase_enemy(n); return; }
        if (enemy_state(n) & EN_DEFEATED) enemy_falls(n);
        if (!V(0x0E67)) {
            moves_sideways(n);
            c->X = n;
            call_near(c, ROM(DrawBulletBillSpawnEffect));
        }
    }
    find_hidden_parts(n + 1, 1);
    find_screen_position(n + 1, 1);
    make_enemy_box(n);
    touch_player(c, n);
    draw_enemy(c, n);
}

/* ================================================================ glue */

BOTH_GAMES(PlayerEnemyDiff, RTS, 200)
{
    int x = from_player(c->X);
    set_a(c, (u32)x >> 8); set_nz(c, (u32)x >> 8);
    c->CF = (enemy_page(c->X) << 8 | enemy_x(c->X)) >= (object_page(0) << 8 | object_x(0));
    return DONE;
}

BOTH_GAMES(EraseEnemyObject, RTS, 440)
{
    set_a(c, erase_enemy(c->X));
    set_nz(c, 0);
    return DONE;
}

BOTH_GAMES(MoveD_EnemyVertically, RTS, 1040)
{
    enemy_falls(c->X);
    c->X = slot;
    return DONE;
}

BOTH_GAMES(MoveJ_EnemyVertically, RTS, 960)
{
    falls_lightly(c->X);
    c->X = slot;
    return DONE;
}

BOTH_GAMES(MoveNormalEnemy, RTS, 1500)
{
    walk(c->X);
    c->X = slot;
    return DONE;
}

BOTH_GAMES(EnemyMovementSubs, RTS, 1300)
{
    u32 n = c->X;
    move_enemy(c, n);
    c->X = slot;
    return DONE;
}

BOTH_GAMES(EnemyTurnAround, RTS, 470)
{
    turn_round(c->X);
    return DONE;
}

BOTH_GAMES(ProcFirebar, RTS, 7260)
{
    run_firebar(c, c->X);
    c->X = slot;
    return DONE;
}

BOTH_GAMES(BulletBillHandler, RTS, 7720)
{
    run_cannon_bullet(c, c->X);
    c->X = slot;
    return DONE;
}
