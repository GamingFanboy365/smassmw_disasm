/* Super Mario World: the small things: smoke, bouncing blocks, points, fireballs, and new sprites at the screen's edge. */
#include "smw.h"

/* Slots of each kind: 0 if free, otherwise which one it is. */
#define minor_kind(k)        V(0x17F0 + (k))
#define bounce_kind(k)       V(0x1699 + (k))    /* a block that was hit */
#define quake_kind(k)        V(0x16CD + (k))    /* what stands on such a block */
#define smoke_kind(k)        V(0x17C0 + (k))
#define score_kind(k)        V(0x16E1 + (k))
#define extended_kind(k)     V(0x170B + (k))    /* fireballs and what enemies throw */
#define extended_timer(k)    V(0x176F + (k))
#define coin_kind(k)         V(0x17D0 + (k))
#define shooter_kind(k)      V(0x1783 + (k))
#define shooter_timer(k)     V(0x17AB + (k))
#define generator            V(0x18B9)

static void run_effect(u32 routine, u32 k, u32 kind)
{
    set_a(&cpu, kind);
    sprite_code(routine, k);
}

static void run_minor_effects(void)
{
    for (int k = 11; k >= 0; k--) {
        if (!minor_kind(k)) continue;
        V(0x1698) = (u8)k;
        run_effect(AT_SMW_RunMinorExtSprite, (u32)k, minor_kind(k));
    }
}

/* The puffs.  They have places of their own in the sprite list; in a boss's room these are in its second half. */
#define smoke_y(k)           V(0x17C4 + (k))
#define smoke_x(k)           V(0x17C8 + (k))
#define smoke_timer(k)       V(0x17CC + (k))
#define SMOKE_PLACES         cart_table(0x3296B8)
#define SMOKE_PLACES_2       cart_table(0x3296BC)
enum { FIRST_HALF = 0x0200, SECOND_HALF = 0x0300, HORIZONTAL_FLIP = 0x40, VERTICAL_FLIP = 0x80 };

static void put_tile(u32 half, u32 place, u32 x, u32 y, u32 tile, u32 look, u32 size)
{
    u8 *to = wram + half + place;
    to[0] = (u8)x;
    to[1] = (u8)y;
    to[2] = (u8)tile;
    to[3] = (u8)look;
    V((half == FIRST_HALF ? 0x0420 : 0x0460) + (place >> 2)) = (u8)size;
}

/* A sprite that turns into smoke. */
static u32 big_puff(u32 k)
{
    int second = arena & 0x40 && V(0xA5) != 0xA9;
    u32 place = (second ? SMOKE_PLACES_2 : SMOKE_PLACES)[k], x = (smoke_x(k) - V(0x1A)) & 0xff, y = (smoke_y(k) - V(0x1C)) & 0xff;
    u32 half = second ? SECOND_HALF : FIRST_HALF;
    if (!smoke_timer(k)) { smoke_kind(k) = 0; return 200; }
    if (smoke_kind(k) & 0x80 || !frozen) smoke_timer(k)--;
    last_y = place;
    if (x < 0xF4) V(half + place) = (u8)x;
    if (x >= 0xF4 || y >= 0xE0) { smoke_kind(k) = 0; return 600; }
    put_tile(half, place, x, y, cart_table(0x3296D8)[smoke_timer(k) >> 2], sprite_priority, 2);
    last_y = place >> 2;
    return 1300;
}

/* The star where two things met: four tiles that change places. */
static u32 contact_star(u32 k)
{
    int second = arena & 0x40 && arena != 0xC1;
    u32 half = second ? SECOND_HALF : FIRST_HALF, place = second ? 0x90 : 0xF0;
    u32 x = (smoke_x(k) - V(0x1A)) & 0xff, y = smoke_y(k) - V(0x1C), look, other;
    if (!smoke_timer(k)) { smoke_kind(k) = 0; return 200; }
    if (!frozen) smoke_timer(k)--;
    last_y = place;
    if (x >= 0xF0) { smoke_kind(k) = 0; return 500; }
    look = (smoke_timer(k) << 5 & HORIZONTAL_FLIP) | sprite_priority;
    other = smoke_timer(k) >> 1 & 1;
    put_tile(half, place, x, y, 0x7C + other, look, 0);
    put_tile(half, place + 4, x + 8, y, 0x7D - other, look, 0);
    look ^= HORIZONTAL_FLIP | VERTICAL_FLIP;
    put_tile(half, place + 8, x, y + 8, 0x7D - other, look, 0);
    put_tile(half, place + 12, x + 8, y + 8, 0x7C + other, look, 0);
    last_y = place >> 2;
    return 2100;
}

/* Dust below the player's feet: it rises slowly. */
static u32 dust(u32 k)
{
    u32 time = smoke_timer(k), place, half = FIRST_HALF;
    if (!time) {
        if (arena & 0x40 && !V(0x140F)) {
            last_y = SMOKE_PLACES_2[k];
            V(SECOND_HALF + 1 + last_y) = OFF_SCREEN_Y;
        }
        smoke_kind(k) = 0;
        return 300;
    }
    if (!frozen) {
        smoke_timer(k)--;
        if (!(time & 7)) smoke_y(k)--;
    }
    if (V(0xA5) == 0xA9 || V(0x140F) || !(arena & 0x80)) place = SMOKE_PLACES[k];
    else {
        place = SMOKE_PLACES_2[k];
        if (arena != 0xC1 && arena & 0x40) half = SECOND_HALF;
    }
    put_tile(half, place, smoke_x(k) - V(0x1A), smoke_y(k) - V(0x1C), cart_table(0x329922)[smoke_timer(k) >> 2], sprite_priority, 0);
    last_y = place >> 2;
    return 1300;
}

/* Glitter: a new small spark every fourth frame. */
static u32 glitter(u32 k)
{
    u32 time = smoke_timer(k), turn;
    int to;
    if (!time) { smoke_kind(k) = 0; return 200; }
    last_y = frozen;
    if (frozen) return 200;
    smoke_timer(k)--;
    if (time & 3) return 250;
    for (to = 11; to >= 0 && minor_kind(to); to--) ;
    if (to < 0) {
        V(0x185D)--;
        if (V(0x185D) & 0x80) V(0x185D) = 11;
        to = V(0x185D);
    }
    last_y = (u32)to;
    minor_kind(to) = 2;
    scratch(1) = smoke_y(k);
    scratch(0) = smoke_x(k);
    turn = smoke_timer(k) >> 2 & 3;
    V(0x1808 + to) = (u8)(cart_table(0x3298C2)[turn] + smoke_x(k));
    V(0x17FC + to) = (u8)(cart_table(0x3298C6)[turn] + smoke_y(k));
    V(0x1850 + to) = 0x17;
    return 1000;
}

static u32 run_smoke(u32 k)
{
    smw_state_routine(AT_SMW_RunSmokeSprite_Ptrs, smoke_kind(k) & 0x7F);        /* leaves its address in scratch memory */
    switch (smoke_kind(k) & 0x7F) {
    case 1: return 420 + big_puff(k);
    case 2: return 420 + contact_star(k);
    case 3: return 420 + dust(k);
    case 5: return 420 + glitter(k);
    default: return 420;
    }
}

static void run_blocks_and_smoke(void)
{
    if (V(0x186B) >= 2 && !frozen) V(0x186B)--;                 /* a block with many coins */
    for (int k = 3; k >= 0; k--) {
        V(0x1698) = (u8)k;
        if (bounce_kind(k)) run_effect(AT_SMW_RunBounceSprite, (u32)k, bounce_kind(k));
        if (quake_kind(k)) run_effect(AT_SMW_RunQuakeSprite, (u32)k, quake_kind(k));
        if (smoke_kind(k)) spend_time(&cpu, run_smoke((u32)k));
    }
}

#define score_y(k)           V(0x16E7 + (k))
#define score_x(k)           (V(0x16ED + (k)) | (u32)V(0x16F3 + (k)) << 8)
#define score_y_high(k)      V(0x16F9 + (k))
#define score_timer(k)       V(0x16FF + (k))
#define score_layer(k)       V(0x1705 + (k))
enum { FIRST_LIFE = 13, FIRST_COINS = 17, OWN_COLOUR = 14 };

/* Points, lives and coins are given a little after the number appears. */
static void give_score(u32 k)
{
    u32 kind = score_kind(k), at = 0x0F34 + 3 * V(0x0DB3), sum;
    if (kind >= FIRST_LIFE && kind < FIRST_COINS) {
        V(0x18E4) += cart_table(0x32ADCC)[kind];
        V(0x18E5) = 0;
        return;
    }
    if (kind >= FIRST_COINS) {
        set_a(&cpu, cart_table(0x32ADCC)[kind]);
        cpu.X = k;
        cpu.Y = kind;
        call_far(&cpu, AT_SMW_AddCoinsWithSound);
    }
    sum = (word(at) | (u32)V(at + 2) << 16) + (TABLE(RunScoreSprite_0F34Table)[kind] | (u32)TABLE(RunScoreSprite_0F35Table)[kind] << 8);
    set_word(at, sum & 0xffff);
    V(at + 2) = (u8)(sum >> 16);
}

static u32 draw_score(u32 k)
{
    u32 kind = score_kind(k), layer = 4 * score_layer(k), left = word(0x1A + layer), top = word(0x1C + layer), place, look;
    u32 x = score_x(k) - left, y = (score_y(k) | (u32)score_y_high(k) << 8) - top;
    set_word(2, top);
    set_word(4, left);
    last_y = layer;
    if ((x | (x + 12) | y) & 0xff00) return 750;                /* the second digit has to fit, too */
    place = arena & 0x40 ? 4 : TABLE(DrawScoreSprite_Index)[k];
    look = (kind < OWN_COLOUR ? 8 : cart_table(0x32ADD4)[kind]) | 0x30;
    put_tile(FIRST_HALF, place, x, y, TABLE(DrawScoreSprite_OAMTable)[kind], look, 0);
    put_tile(FIRST_HALF, place + 4, x + 8, y, TABLE(DrawScoreSprite_OAMTable_2)[kind], look, 0);
    last_y = place >> 2;
    if (kind >= FIRST_COINS) {                                  /* and a coin before the number */
        put_tile(FIRST_HALF, 0x4C, x - 8, y, 0x5F, 0x34, 0);
        last_y = 0x4C >> 2;
    }
    return 2050;
}

static u32 run_score(u32 k)
{
    u32 time = 120;
    if (!frozen) {
        if (!score_timer(k)) { score_kind(k) = 0; return time; }
        time += 400;
        if (score_timer(k)-- == 0x2A) give_score(k);
        if (!(frame & TABLE(RunScoreSprite_Table)[score_timer(k) >> 4]) && ((score_y(k) - V(0x1C)) & 0xff) >= 4 && !score_y(k)--)
            score_y_high(k)--;
    }
    return time + draw_score(k);
}

static void run_points(void)
{
    if (arena & 0x40) {
        if (arena == 0xC1) return;
        V(0x0205) = V(0x0209) = OFF_SCREEN_Y;
    }
    for (int k = 5; k >= 0; k--) {
        this_sprite = (u8)k;
        if (score_kind(k)) spend_time(&cpu, run_score((u32)k));
    }
}

static void run_extended(void)
{
    for (int k = 9; k >= 0; k--) {
        this_sprite = (u8)k;
        if (extended_kind(k)) run_effect(AT_SMW_RunExtendedSprite, (u32)k, extended_kind(k));
    }
}

static void run_coins(void)
{
    for (int k = 3; k >= 0; k--) {
        this_sprite = (u8)k;
        if (coin_kind(k)) run_effect(AT_SMW_RunSpinningCoin, (u32)k, coin_kind(k));
    }
}

static void run_shooters(void)
{
    if (frozen) return;
    for (int k = 7; k >= 0; k--) {
        this_sprite = (u8)k;
        if (!shooter_kind(k)) continue;
        last_y = shooter_timer(k);
        if (last_y && frame & 1) shooter_timer(k)--;
        run_effect(AT_SMW_RunShooter, (u32)k, shooter_kind(k));
    }
}

/* The level's list has three bytes for each sprite: Y (with the fifth bit of the screen), X and screen, number.  Every second
 * frame, looks for those in the column that comes into the picture. */
static void load_sprites_at_edge(void)
{
    u32 way = V(0x55), at, column, screen, here, k = 0, y = 1, list = V(0xCE) | (u32)V(0xCF) << 8 | (u32)V(0xD0) << 16;
    if (frame & 1) return;
    at = (layer_flags & 1 ? camera_y : camera_x) + (TABLE(LoadSpritesInNextColumn_Temp00Table)[way]
                                                    | TABLE(LoadSpritesInNextColumn_Table)[way] << 8);
    last_y = way;
    column = scratch(0) = at & 0xF0;
    screen = at >> 8 & 0xff;
    if (screen & 0x80) return;
    scratch(1) = (u8)screen;
    for (;; y += 3, k++) {
        const u8 *item = cart_table(list + (y & 0xff));
        last_y = y & 0xff;
        if (item[0] == 0xFF) return;
        scratch(2) = item[0] << 3 & 0x10;
        here = (item[1] & 15) | scratch(2);
        last_y = (y + 1) & 0xff;
        if (here < screen) continue;
        if (here > screen) return;
        if ((item[1] & 0xF0) != column || V(0x1938 + (k & 0xff))) continue;
        cpu.X = k & 0xff;                                       /* a new one: the rest is not rewritten */
        cpu.Y = (y + 1) & 0xff;
        cpu.Z = 0;
        call_near(&cpu, AT_SMW_LoadSpritesListLoop_Test);
        return;
    }
}

/* A star, or the time after one or a hurt: sparkles around the player. */
static void sparkle(void)
{
    u32 star = star_time;
    if (star >= 8) {
        last_y = star >> 5;
        star = frame & TABLE(RunSpriteSubsystems_Table)[star >> 5];
    } else if (V(0x18D3))
        star = V(0x18D3)-- & 1;
    else
        return;
    if (star | V(0x7F) | V(0x81) || V(0x80) >= 0xD0) return;
    call_far(&cpu, AT_SMW_SpawnSparkleNearMario);
}

/* One life after another, with some time between them. */
static void give_lives(void)
{
    if (!V(0x18E4)) return;
    if (V(0x18E5)) { V(0x18E5)--; return; }
    if (--V(0x18E4)) V(0x18E5) = 0x23;
    sound_4 = 5;
    V(0x0DBE)++;
}

/* Some sprites come back at the left edge after a while. */
static void bring_back(void)
{
    u32 n, x;
    if (!V(0x18C0) || (frame & 1) | frozen | V(0x18BF) || --V(0x18C0)) return;
    call_far(&cpu, AT_SMW_FindFreeSpriteSlot);
    n = cpu.Y & 255;
    if (n & 0x80) return;
    sprite_status(n) = FIRST_FRAME;
    sprite_id(n) = V(0x18C1);
    x = camera_x - 0x20;
    set_sprite_x(n, x & ~0x10u);
    sprite_y_low(n) = V(0x18C3);
    sprite_y_high(n) = V(0x18C4);
    far_sprite_code(AT_SMW_InitSpriteSlot, n);
}

static void run_effects(void)
{
    give_lives();
    sparkle();
    run_minor_effects();
    run_blocks_and_smoke();
    run_points();
    run_extended();
    run_coins();
    run_shooters();
    if (generator && !frozen) call_near(&cpu, AT_SMW_RunGenerator);
    if (V(0x13E8)) call_near(&cpu, AT_SMW_RunCapeInteraction);
    load_sprites_at_edge();
    bring_back();
}

/* ================================================================ glue */
ROUTINE(SMW_RunSpriteSubsystems, RTL, 9000)
{
    u32 bank = c->DB;
    c->DB = 0x320000;
    run_effects();
    c->DB = bank;
    return DONE;
}
