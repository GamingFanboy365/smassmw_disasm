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

static void run_blocks_and_smoke(void)
{
    if (V(0x186B) >= 2 && !frozen) V(0x186B)--;                 /* a block with many coins */
    for (int k = 3; k >= 0; k--) {
        V(0x1698) = (u8)k;
        if (bounce_kind(k)) run_effect(AT_SMW_RunBounceSprite, (u32)k, bounce_kind(k));
        if (quake_kind(k)) run_effect(AT_SMW_RunQuakeSprite, (u32)k, quake_kind(k));
        if (smoke_kind(k)) run_effect(AT_SMW_RunSmokeSprite, (u32)k, smoke_kind(k));
    }
}

static void run_points(void)
{
    if (arena & 0x40) {
        if (arena == 0xC1) return;
        V(0x0205) = V(0x0209) = OFF_SCREEN_Y;
    }
    for (int k = 5; k >= 0; k--) {
        this_sprite = (u8)k;
        if (score_kind(k)) run_effect(AT_SMW_RunScoreSprite, (u32)k, score_kind(k));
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
