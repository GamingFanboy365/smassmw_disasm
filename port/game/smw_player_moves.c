/* Super Mario World: the player's moves, from the buttons. */
#include "smw_player.h"

#define steps                V(0x13DB)          /* of walking: which picture */
#define step_time            V(0x1496)
#define run_meter            V(0x13E4)
#define flight_way           V(0x1408)          /* where he leans in the air */
#define flight_dive          V(0x1409)          /* the greatest speed down */
#define cape_spin_time       V(0x14A6)

enum { MAX_RUN = EUROPE ? 0x68 : 0x70 };

/* ---------------------------------------------------------------- walking and running */

/* The run meter goes up or down by kind; kind + 1 when it is full. */
static u32 fill_run_meter(u32 kind)
{
    u32 run = (run_meter + PLAYER_TABLE(0xD5EB, 0xD5D8)[kind]) & 0xff;
    if (run & 0x80) run = 0;
    if (run >= MAX_RUN) { run = MAX_RUN; kind++; }
    run_meter = (u8)run;
    return kind;
}

/* carry: the processor's carry flag, which the original forgets to clear. */
static void skid_smoke(u32 carry)
{
    u32 slot = 3, x, y;
    if ((frame & 3) | player_in_air | V(0x7F) | V(0x81) | frozen) return;
    if (buttons_held & HELD_DOWN) {
        if (((player_x_speed + 8) & 0xff) < 0x10) return;
        carry = 1;
    }
    while (V(0x17C0 + slot)) if (!--slot) return;
    x = V(0x94) + 4 + carry;
    y = V(0x96) + 0x1A + (x >> 8);
    if (riding_yoshi) y = (y & 0xff) + 0x10 + (y >> 8);
    V(0x17C0 + slot) = 3;
    V(0x17C8 + slot) = (u8)x;
    V(0x17C4 + slot) = (u8)y;
    V(0x17CC + slot) = 0x13;
}

/* Brings the speed nearer to the one of index x. */
static void slow_down(u32 x, u32 y)
{
    const u8 *steps_table = PLAYER_TABLE(0xD2CD, 0xD2BA), *slippery_table = PLAYER_TABLE(0xD309, 0xD2F6);
    u32 wanted = rom_word(PLAYER_TABLE(0xD5C9, 0xD5B6), x), step, speed;
    if ((player_x_speed - (wanted >> 8)) & 0x80) y += 2;
    last_y = y;
    step = rom_word(!(goal_time | player_in_air) && slippery & 0x80 ? slippery_table : steps_table, y);
    speed = (player_speed_x + step) & 0xffff;
    if (!(((speed - wanted) ^ rom_word(steps_table, y)) & 0x8000)) speed = wanted;
    set_player_speed_x(speed);
}

static void slow_down_on_slope(void) { slow_down(on_slope >> 2, on_slope >> 1); }

/* No button to the left or right. */
static void slow_down_by_himself(void)
{
    last_y = fill_run_meter(0);
    if (!player_in_air) slow_down_on_slope();
}

/* x: which acceleration, y: which greatest speed. */
static void speed_up(u32 x, u32 y)
{
    u32 most = PLAYER_TABLE(0xD535, 0xD522)[y], left = (player_x_speed - most) & 0xff;
    const u8 *table = slippery && !player_in_air ? PLAYER_TABLE(0xD43D, 0xD42A) : PLAYER_TABLE(0xD345, 0xD332);
    if (!left || !((left ^ most) & 0x80)) { slow_down_on_slope(); return; }
    set_player_speed_x(player_speed_x + rom_word(table, x));
}

static void slide(void)
{
    skid_smoke(V(0x1471) >= 2);
    if (V(0x13EE)) {
        u32 kind = on_slope >> 2, y = kind >> 1;
        fill_run_meter(0);
        speed_up((kind + 0x76 + (on_slope >> 1 & 1)) & 0xff, (y + 0x87 + (kind & 1)) & 0xff);
    } else
        slow_down_by_himself();
}

static void walk(void)
{
    u32 way = buttons_held & 1, x, y = 0;
    if (slides & 0x80) { slide(); return; }
    if (!(buttons_held & HELD_SIDES)) {
        if (slides) slide();
        else slow_down_by_himself();
        return;
    }
    slides = 0;
    if (cape_flight) {
        if (way != player_direction && !(buttons_new & BUTTON_JUMP)) { slow_down_by_himself(); return; }
        on_slope = PLAYER_TABLE(0xD5EE, 0xD5DB)[player_direction];
        scratch(1) = (u8)way;
        x = way << 2 | on_slope;
    } else {
        if (way != player_direction) {
            if (!carries) player_direction = (u8)way;
            else if (!V(0x1499)) { V(0x1499) = 8; player_direction = (u8)way; }         /* turns with it slowly */
        }
        scratch(1) = (u8)way;
        x = way << 2 | on_slope;
        if (player_x_speed && (player_x_speed ^ PLAYER_TABLE(0xD346, 0xD333)[x]) & 0x80 && !V(0x14A1)) {
            if (!slippery) { V(0x13DD) = 0x0D; skid_smoke(0); }
            x = (x + 0x90) & 0xff;
        }
    }
    if (buttons_held & BUTTON_RUN) {
        x = (x + 2) & 0xff;
        y = 1;
        if (magnitude(player_x_speed) >= (EUROPE ? 0x2C : 0x23)) {
            if (!player_in_air) { V(0x14A0) = 0x10; y = 2; }
            else if (player_in_air == JUMPS_FAST) y = 2;
        }
    }
    y = fill_run_meter(y);
    speed_up(x, y << 1 | on_slope | way);
}

/* ---------------------------------------------------------------- jumping */
static void jump_or_walk(void)
{
    if (player_in_air) { walk(); return; }
    player_ducks = 0;
    if (!slides && buttons_held & HELD_DOWN) { player_ducks = HELD_DOWN; V(0x13E8) = 0; }
    if (V(0x1471) != 2 && !(player_blocked & AT_CEILING) && (buttons_new | buttons_2_new) & BUTTON_JUMP) {
        u32 fast = magnitude(player_x_speed) >> 2 & 0xFE;
        if (buttons_2_new & 0x80 && !carries) {
            spin_jump = 1;
            sound_4 = 4;
            spin_steps = PLAYER_TABLE(0xD5F0, 0xD5DD)[player_direction];
            if (riding_yoshi) { walk(); return; }               /* leaves him */
            fast++;
        } else
            V(0x1DFA) = 1;
        player_y_speed = PLAYER_TABLE(0xD2BD, 0xD2AA)[fast];
        player_in_air = JUMPS;
        if (run_meter >= MAX_RUN) {
            if (!V(0x149F)) V(0x149F) = 0x50;   /* time to fly up */
            player_in_air = JUMPS_FAST;
        }
        slides = 0;
    } else if (player_ducks) {
        if (player_x_speed && !slippery) skid_smoke(1);
        slow_down_by_himself();
        return;
    }
    walk();
}

/* ---------------------------------------------------------------- falling and flying */

/* Speeds down are bytes in the American version; the European one, which runs at 50 pictures a second, has a
 * fraction. */
#if EUROPE
#define speed_down()         word(0x7C)
#define DOWN_WORD(usa, eur, k) rom_word(PLAYER_TABLE(usa, eur), 2 * (k))
#else
#define speed_down()         player_y_speed
#define DOWN_WORD(usa, eur, k) PLAYER_TABLE(usa, eur)[k]
#endif
enum { RISING = EUROPE ? 0x8000 : 0x80 };

static void add_gravity(u32 speed, u32 kind)
{
    speed += DOWN_WORD(0xD7A5, 0xD792, kind);
#if EUROPE
    set_word(0x7C, speed);
#else
    player_y_speed = (u8)speed;
#endif
}

/* kind: 0 falls, 1 with the jump button, 2 on Yoshi with wings. */
static void fall(u32 kind)
{
    u32 speed = speed_down(), most = DOWN_WORD(0xD7AF, 0xD7A6, kind);
    if (!(speed & RISING)) {
        if (speed >= most) speed = most;
        if (player_in_air == JUMPS) player_in_air = FALLS;
    }
    add_gravity(speed, kind);
}

static void fall_or_glide(void)
{
    u32 kind = 0, most, button = buttons_held;
    if (player_in_air) {
        if (riding_yoshi && V(0x141E) >> 1) {
            kind = 2;
            if (power_up != CAPE) button = buttons_new;
        } else if (power_up != CAPE) goto no_glide;
        else if (player_in_air == JUMPS_FAST) {
            if (V(0x149F) > 1) kind = 1;
            else V(0x149F)++;
        }
        if (!V(0x14A5)) {
            if (!(button & BUTTON_JUMP)) goto not_slower;
            V(0x14A5) = 0x10;
        }
        most = PLAYER_TABLE(0xD7B9, 0xD7BA)[kind];
        if (player_y_speed & 0x80 && (!(most & 0x80) || player_y_speed < most)) goto not_slower;
        if (most == player_y_speed || (most - player_y_speed) & 0x80) { player_y_speed = (u8)most; return; }
not_slower:
        if (kind == 2) { fall(2); return; }
    }
no_glide:
    fall(buttons_held & BUTTON_JUMP ? 1 : 0);
}

static void note_dive(void)
{
    u32 dive = PLAYER_TABLE(0xD7D9, 0xD7E0)[player_y_speed & 0x80 ? 0 : player_y_speed >> 3];
    V(0x140A) = 0;
    if ((dive - flight_dive) & 0x80) flight_dive = (u8)dive;
}

/* Flying with the cape: he leans forward and back, which gives stages 1 to 6 of cape_flight. */
static void fly(void)
{
    u32 way, stage = cape_flight, speed, most;
    if (!stage) {
        if (!player_in_air || carries | riding_yoshi | spin_jump || (slides && !(slides & 0x80))) { fall_or_glide(); return; }
        slides = 0;
        if (power_up != CAPE || player_y_speed & 0x80 || !V(0x149F)) { fall_or_glide(); return; }
        player_ducks = 0;
        player_in_air = JUMPS;
        flight_dive = 0;
        note_dive();
        way = 2;
    } else {
        if (stage >= 2) note_dive();
        way = flight_way;
        if (way != 4) {
            way = 3;
            if (!(player_y_speed & 0x80)) {
                u32 sides = buttons_held & HELD_SIDES;
                if (sides) {
                    way = sides >> 1 ^ (player_direction != 0);
                    if (way != flight_way) goto lean;
                } else if (stage < 4) way = 2;
            }
        }
        if (V(0x14A4)) goto leans;
    }
lean:
    if (!(buttons_held & BUTTON_RUN)) way = 4;
    if (cape_flight != PLAYER_TABLE(0xD7D4, 0xD7DB)[way]) {
        cape_flight = (u8)(cape_flight + PLAYER_TABLE(0xD7CF, 0xD7D6)[way]);
        V(0x14A4) = flight_dive == 0xC8 ? 2 : 8;
    }
leans:
    flight_way = (u8)way;
    stage = cape_flight;
    if (!stage) { fall_or_glide(); return; }
    speed = speed_down();
    most = DOWN_WORD(0xD7C8, 0xD7C8, stage);
    if (speed & RISING) { if (speed < 0xC8) speed = 0xC8; }     /* never in Europe: a mistake there */
    else if (speed >= most) speed = most;
    if (stage == 1) {                           /* leans back: up again, as fast as he came down */
        u32 dive = flight_dive;
        if (dive) {
            if (!(player_y_speed & 0x80)) sound_1 = 9;
            else if (player_y_speed < dive) { player_y_speed = (u8)dive; flight_dive = 0; }
        }
        if (!dive || !player_x_speed || (player_x_speed ^ PLAYER_TABLE(0xD535, 0xD522)[player_direction]) & 0x80) stage = 2;
    }
    add_gravity(speed, stage + 3);
}

/* ---------------------------------------------------------------- attacks, Yoshi, climbing, swimming */
static void throw_fireball(void) { call_near(&cpu, AT_SMW_SpawnPlayerFireball); }

static void attack(void)
{
    if (power_up == CAPE) {
        if (buttons_new & BUTTON_RUN && !(player_ducks | riding_yoshi | spin_jump)) { cape_spin_time = 0x12; sound_4 = 4; }
    } else if (power_up == FIRE && !(player_ducks | riding_yoshi)) {
        if (buttons_new & BUTTON_RUN) throw_fireball();
        else if (spin_jump && !(++spin_steps & 15)) {
            player_direction = spin_steps >> 4 & 1;
            throw_fireball();
        }
    }
}

static void sit_on_yoshi(void)
{
    u32 way = riding_yoshi, sits;
    last_y = way;
    if (!way) return;
    if (V(0x14A3)) way = V(0x14A3) >= 0x0C ? 3 : 4;             /* his tongue */
    sits = PLAYER_TABLE(0xCDA8, 0xCD95)[way--];
    if (!way) {
        way = player_ducks;
        if (way) sits = 0x1D;
    }
    last_y = way;
    player_pose = (u8)sits;
    if (V(0x141E) == 1 && buttons_new & BUTTON_RUN) { V(0x18DB) = 8; throw_fireball(); }
}

static int wants_to_climb(void)
{
    if (player_climbs) return 1;
    if (carries | riding_yoshi || (V(0x8B) & 0x1B) != 0x1B || !(buttons_held & (HELD_UP | HELD_DOWN))) return 0;
    return player_in_air || buttons_held & HELD_UP || V(0x8B) & 4;
}

void smw_control_player(void)
{
    if (V(0x13F3)) { call_near(&cpu, AT_SMW_PlayerHandleControls); return; }    /* a balloon */
    V(0x13DD) = 0;
    if (V(0x18BE)) V(0x8B) = 0x1F;
    if (wants_to_climb()) {
        player_climbs = V(0x8B);
        call_near(&cpu, AT_SMW_PlayerClimbMovement);
        return;
    }
    if (swims) call_near(&cpu, AT_SMW_PlayerSwimMovement);
    else {
        jump_or_walk();
        attack();
        fly();
        smw_choose_player_pose();
    }
    sit_on_yoshi();
}

/* ---------------------------------------------------------------- his picture */
static void show_pose(u32 picture)
{
    if (wall_run) {
        player_direction = wall_run & 1;
        picture = wall_run < 6 ? 0x10 : steps + 0x11u;
    }
    player_pose = (u8)picture;
}

static void walk_pose(u32 speed)
{
    u32 step = steps;
    if (!speed) {
        step = 0;
        if (buttons_held & HELD_UP) V(0x13DE) = 3;              /* looks up */
    } else if (slippery && !(buttons_held & HELD_SIDES)) step = 0;
    else {
        if (slippery) V(0x13E5) = 0x68;
        if (!step_time) {
            step = (step - 1) & 0xff;
            if (step & 0x80) step = PLAYER_TABLE(0xDC78, 0xDCB5)[power_up];
            step_time = PLAYER_TABLE(0xDC7C, 0xDCB9)[speed >> 3 | V(0x13E5)];
        }
    }
    steps = (u8)step;
    step += V(0x13DE);
    if (carries) step += 7;
    else if (speed >= (EUROPE ? 0x3A : 0x2F)) step += 4;
    show_pose(step);
}

/* The cape waves: its picture and the time to the next one. */
static void wave_cape(void)
{
    u32 picture = V(0x13DF), wait = 4;
    int flies = 0;
    if (!player_in_air) {
        flies = player_x_speed != 0;
        wait = flies ? PLAYER_TABLE(0xDC7C, 0xDCB9)[magnitude(player_x_speed) >> 3] : 8;
    } else if (!(player_y_speed & 0x80)) {      /* down */
        picture = (picture + 1) & 0xff;
        if (picture < 5) picture = 5;
        else if (picture >= 11) picture = 7;
        goto done;
    } else
        flies = player_in_air == JUMPS_FAST || swims;
    if (flies) {
        picture = (picture + 1) & 0xff;
        if (picture < 3) picture = 5;
        if (picture >= 7) picture = 3;
    } else if (picture && --picture >= 3) picture = 2;
done:
    V(0x13DF) = (u8)picture;
    V(0x14A2) = (u8)(swims ? wait << 1 : wait);
}

/* Turns round and round, by jumping or with the cape. */
static void spin_pose(void)
{
    u32 k = game_frame & 6;
    player_ducks = 0;
    V(0x13DF) = PLAYER_TABLE(0xCEA9, 0xCE96)[k + (player_in_air && !(player_y_speed & 0x80))];
    if (power_up) k++;
    player_direction = PLAYER_TABLE(0xCEA1, 0xCE8E)[k];
    if (power_up == CAPE) {                     /* where the cape hits */
        u32 side = 2 * player_direction;
        V(0x13E8) = 1;
        set_word(0x13E9, player_x + rom_word(PLAYER_TABLE(0xD034, 0xD021), side));
        set_word(0x13EB, player_y + rom_word(PLAYER_TABLE(0xD03C, 0xD029), side));
    }
    show_pose(PLAYER_TABLE(0xCE99, 0xCE86)[k]);
}

void smw_choose_player_pose(void)
{
    if (!V(0x14A2)) wave_cape();
    if (spin_jump | cape_spin_time) spin_pose();
    else if (slides & 0x80) show_pose(PLAYER_TABLE(0xCE7F, 0xCE6C)[on_slope >> 2 | player_direction]);
    else if (slides) show_pose(slides);
    else if (player_ducks) show_pose(carries ? 0x1D : 0x3C);
    else if (V(0x149C)) show_pose(player_in_air ? 0x16 : 0x3F); /* threw a fireball */
    else if (V(0x149A)) show_pose(0x0E);                        /* kicked something */
    else if (V(0x1498)) show_pose(0x1D);                        /* picked something up */
    else if (V(0x1499)) show_pose(0x0F);                        /* turns with it */
    else if (V(0x18C2)) walk_pose(0);
    else if (player_in_air && !V(0x14A0)) {
        if (carries) show_pose(9);
        else show_pose(cape_flight ? PLAYER_TABLE(0xCE78, 0xCE65)[cape_flight] : player_in_air);
    } else if (!player_in_air && V(0x13DD)) show_pose(V(0x13DD));
    else walk_pose(magnitude(player_x_speed));
}

/* ---------------------------------------------------------------- moving */

/* k: 0 for x, 2 for y.  Speeds are pixels per frame * 16; in Europe the player's are 1/6 faster up and down, for its
 * 50 pictures a second, and a little more exact. */
static void move_axis(u32 k)
{
    u32 speed = V(0x7B + k), part;
#if EUROPE
    u32 way = magnitude(speed);
    scratch(1) = (u8)way;
    V(0x02) = V(0x03) = 0;
    part = ((way << 8) + (k ? way * 0x28 : 0)) & 0xffff;
    part >>= 4;
    if (speed & 0x80) { part = -part & 0xffff; V(0x02) = V(0x03) = 0xFF; }
    set_word(0x00, part);
    speed = (part >> 8 | (speed & 0x80 ? 0xFF00 : 0)) & 0xffff;
    part = (part & 0xff) + V(0x13DA + k);
#else
    part = (speed << 4 & 0xff) + V(0x13DA + k);
    speed = (u32)((int)(s8)speed >> 4);
#endif
    V(0x13DA + k) = (u8)part;
    set_word(0x94 + k, word(0x94 + k) + speed + (part >> 8));
}

void smw_move_player(void)
{
    u32 speed = player_y_speed;
    V(0x8A) = (u8)speed;
    if (wall_run) player_y_speed = wall_run & 1 ? (u8)-player_x_speed : player_x_speed;
    move_axis(0);
    move_axis(2);
    player_y_speed = (u8)speed;
}

/* ---------------------------------------------------------------- under water */
static void swim_stroke(void)
{
    sound_1 = 0x0E;
    V(0x1496) |= 0x10;
}

static void swim(void)
{
    u32 speed = player_y_speed, item = V(0x148F), way = buttons_held & 3, most, slow = V(0x1403), x, pose;
    int stroke;
    V(0x13ED) = player_ducks = V(0x1407) = spin_jump = 0;
    if (item) {
        stroke = !player_in_air && (buttons_new | V(0x18)) & 0x80;
        if (stroke) {                                           /* off the ground */
            player_in_air = 0x0B;
            speed = 0xF0;
        }
        if (stroke || buttons_held & 4) {
            swim_stroke();
            speed += 8;
        }
        speed = (speed + (V(0x13FA) ? 1 : V(0x14) & 3 ? 0 : 0xFE)) & 0xff;
        if (speed < 0x80) { if (speed > 0x10) speed = 0x10; }
        else if (speed < 0xF0) speed = 0xF0;
        player_y_speed = (u8)speed;
        most = way ? 0x80 : 0x78;
        if (!way) way = player_direction;
    } else {
        if ((buttons_new | V(0x18)) & 0x80 && !V(0x13FA)) {
            swim_stroke();
            if (!player_in_air) {
                player_in_air = 0x0B;
                speed = 0xF0;
            }
            speed -= 0x20;
        }
        if (!(V(0x14) & 3)) speed += 2;
        speed &= 0xff;
        most = PLAYER_TABLE(0xD984, 0xD9A5)[buttons_held >> 2 & 3];         /* up and down */
        if (speed < 0x80) { if (speed > 0x40) speed = 0x40; }
        else if (speed < most) speed = most;
        player_y_speed = (u8)speed;
        most = 0x78;
        if (!player_in_air && buttons_held & 4) {
            V(0x13E8) = 0;
            player_ducks++;
            way = 0;
        }
    }
    if (item || way) {
        scratch(0) = (u8)most;
        way &= 1;
        player_direction = (u8)way;
        x = ((way | most) + (slow ? 4 : 0)) & 0xff;
        speed_up(way << 2, (x + (player_in_air ? 2 : 0)) & 0xff);
    } else
        slow_down(slow ? player_in_air ? 0x1E : 0x20 : 0, 0);
    call_near(&cpu, AT_SMW_CheckPowerUpAttack);
    smw_choose_player_pose();
    if (V(0x14A6) || !player_in_air) return;
    pose = V(0x149C) ? 0x18 : PLAYER_TABLE(0xD980, 0xD9A1)[V(0x1496) >> 2 & 3];
    V(0x13E0) = (u8)(pose + (V(0x148F) ? 1 : 0));
}

/* ================================================================ glue */
ROUTINE(SMW_PlayerSwimMovement, RTS, 3000) { swim(); return DONE; }
ROUTINE(SMW_UpdatePlayerPosition, RTS, 1410)
{
    smw_move_player();
    set_a(c, player_y_speed);
    return DONE;
}
ROUTINE(SMW_PlayerHandleControls, RTS, 4080)
{
    if (V(0x13F3)) return GENERATED;
    smw_control_player();
    return DONE;
}
ROUTINE(SMW_SetPlayerPose, RTL, 1250) { smw_choose_player_pose(); return DONE; }
ROUTINE(SMW_PlayerAccelerateX, RTS, 500) { speed_up(c->X, c->Y); return DONE; }
ROUTINE(SMW_PlayerDecelerateXByIndex, RTS, 603) { slow_down(c->X, c->Y); return DONE; }
