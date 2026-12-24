/* Super Mario Bros. / The Lost Levels: the player's fireballs, air bubbles, whirlpools, the warp zone. */
#include "smb1.h"

/* ---------------------------------------------------------------- fireballs */

#define fireball_state(n)    V(0x0033 + (n))    /* 1 flies, 2 is new, $80 and more explodes */
#define fireball_bounced(n)  V(0x020D + (n))
#define fireball_sprites(n)  V(0x0B56 + (n))
#define explosion_sprites(n) V(0x0B51 + (n))
enum { FIREBALL = 11, BUBBLE = 26 };            /* their first objects */

static void throw_fireball(void)
{
    u32 n = V(0x06CE) & 1;                          /* two at a time */
    if (fireball_state(n) || object_y_high(0) != 1 || crouching || player_state == CLIMBS) return;
    sound_3 = 6;
    fireball_state(n) = 2;
    V(0x0711) = leg_time;
    leg_timer = leg_time - 1;
    V(0x06CE)++;
}

static void start_fireball(u32 n)
{
    u32 o = FIREBALL + n, x = (object_page(0) << 8 | object_x(0)) + 4;
    object_x(o) = (u8)x;
    object_page(o) = (u8)(x >> 8);
    object_y(o) = object_y(0);
    object_y_high(o) = 1;
    object_x_speed(o) = rom8(ROM(FireballObjCore_EnemyXSpeedTable) + walk_direction - 1);
    object_y_speed(o) = EUROPE ? 5 : 4;
    object_box_type(o) = 7;
    fireball_state(n)--;
}

/* It bounces once on each floor; a wall or a second block right after ends it. */
static void fireball_touches_level(u32 n)
{
    u32 o = FIREBALL + n;
    if (object_y(o) < 0x18 || !stops_enemies(block_at(o, 0x1A, 0)))
        fireball_bounced(n) = 0;
    else if ((object_y_speed(o) & 0x80) || fireball_bounced(n)) {
        fireball_state(n) = 0x80;
        sound_0 = 1;
    } else {
        object_y_speed(o) = 0xFD;
        fireball_bounced(n) = 1;
        object_y(o) &= 0xF8;
    }
}

static void draw_fireball(u32 n)
{
    u32 sprite = fireball_sprites(n);
    u8 *s = &V(SPRITES + sprite);
    s[1] = screen_y(2);
    s[0] = screen_x(2);
    s[2] = 0xBE ^ (frame >> 2 & 1);
    s[3] = frame & 8 ? 0xE8 : 0x28;
    if ((object_x_speed(FIREBALL + n) & 0x80) && screen_x(2) >= 0xF8) V(SPRITE_SIZES + sprite) = 1;     /* ninth bit of X */
}

static void draw_explosion(u32 n)
{
    static const u8 looks[4] = {0x28, 0xA8, 0x68, 0xE8};
    u32 sprite = explosion_sprites(n), step, left = 0, right = 0, tile, x, y;

    if (object_x_speed(FIREBALL + n) & 0x80) {      /* ninth bits of X */
        left = screen_x(2) >= 0xF0;
        right = left && screen_x(2) < 0xF8;
    } else {
        screen_x(2) -= 4;
        right = screen_x(2) >= 0xF8;
    }
    if (left) V(SPRITE_SIZES + sprite) = V(SPRITE_SIZES + 4 + sprite) = 1;
    if (right) V(SPRITE_SIZES + 8 + sprite) = V(SPRITE_SIZES + 12 + sprite) = 1;

    step = fireball_state(n)++ >> 1 & 7;
    if (step >= 3) { fireball_state(n) = 0; return; }
    tile = rom8(ROM(DrawExplosion_Fireball_Table) + step);
    x = screen_x(2);
    y = screen_y(2) - 4u;
    for (u32 k = 0; k < 4; k++) {
        u8 *s = &V(SPRITES + sprite + 4 * k);
        s[0] = (u8)(x + (k & 2) * 4);
        s[1] = (u8)(y + (k & 1) * 8);
        s[2] = (u8)tile;
        s[3] = looks[k];
    }
}

static void run_fireball(Cpu *c, u32 n)
{
    u32 o = FIREBALL + n, hidden;

    slot = (u8)n;
    if (!fireball_state(n)) return;
    if (fireball_state(n) & 0x80) {
        find_screen_position(o, 2);
        draw_explosion(n);
        return;
    }
    if (fireball_state(n) != 1) start_fireball(n);
    scratch(0) = EUROPE ? 0x60 : 0x50;
    scratch(2) = EUROPE ? 5 : 3;
    move_by_gravity(o, 0);
    move_sideways(o);
    find_screen_position(o, 2);
    find_hidden_parts(o, 2);
    make_box(o, 2);
    clip_box(o);
    fireball_touches_level(n);

    hidden = hidden_parts(2) & 0xFC;
    if (!hidden) {
        c->X = n;
        call_near(c, ROM(FireballEnemyCollision));
    } else {
        u32 side = object_x_speed(o) & 0x80 ? 0x0C : 0x0F;
        if ((hidden & 0xF0) || (hidden_parts(2) & side) == side) { fireball_state(n) = 0; return; }
    }
    draw_fireball(n);
}

/* ---------------------------------------------------------------- bubbles */

#define bubble_time          V(0x079E)
#define bubble_part(n)       V(0x0436 + (n))

static void raise_bubble(u32 n, u32 kind)
{
    u32 o = BUBBLE + n, part = bubble_part(n) - (u32)rom8(ROM(SetupBubble_0436Table) + kind);
    bubble_part(n) = (u8)part;
    object_y(o) -= part >> 31;
    if (object_y(o) < 0x20) object_y(o) = 0xF8;     /* reached the surface */
}

static void start_bubble(u32 n, u32 kind)
{
    u32 o = BUBBLE + n, x = (object_page(0) << 8 | object_x(0)) + (walk_direction & 1 ? 9 : 0);
    object_x(o) = (u8)x;
    object_page(o) = (u8)(x >> 8);
    object_y(o) = object_y(0) + 8;
    object_y_high(o) = 1;
    bubble_time = rom8(ROM(SetupBubble_079ETable) + kind);
    raise_bubble(n, kind);
}

static void draw_bubble(u32 n)
{
    u8 *s = &V(SPRITES + V(0x0B53 + n));
    if (V(0x02F7) || object_y_high(0) != 1 || (hidden_parts(3) & 8)) return;
    s[0] = screen_x(3);
    s[1] = screen_y(3);
    s[2] = 0x9F;
    s[3] = player_action == WALKS_IN ? 0x0A : 0x2A;
}

static void run_bubble(u32 n)
{
    u32 kind = scratch(7) = enemy_random(n) & 1;
    slot = (u8)n;
    if (object_y(BUBBLE + n) != 0xF8) raise_bubble(n, kind);
    else if (!bubble_time) start_bubble(n, kind);
    find_screen_position(BUBBLE + n, 3);
    find_hidden_parts(BUBBLE + n, 3);
    draw_bubble(n);
}

void run_fireballs(Cpu *c)
{
    if (power_up >= 2) {
        if (buttons_now & ~buttons_before & B_BUTTON) throw_fireball();
        run_fireball(c, 0);
        run_fireball(c, 1);
    }
    if (area_type == UNDER_WATER)
        for (int n = 2; n >= 0; n--) run_bubble((u32)n);
}

/* ---------------------------------------------------------------- whirlpools */

#define whirlpool_page(n)    V(0x026B + (n))
#define whirlpool_x(n)       V(0x0271 + (n))
#define whirlpool_width(n)   V(0x0277 + (n))
#define in_whirlpool         V(0x027D)

/* The colours of the water get lighter and darker, line by line.  Both games use the tables of the first one. */
static void cycle_water_colours(void)
{
    u32 step = V(0x15E2), line;
    if (--V(0x15E0)) return;
    V(0x15E0) = rom8(AT_SMB1_GradientCycleDelay + step);
    line = rom8(AT_SMB1_GradientCycleEntry + step);
    V(0x1520 + line) += rom8(AT_SMB1_GradientCycleDelta + step);
    V(0x1560 + line) = V(0x15A0 + line) = V(0x1520 + line);
    V(0x15E2) = (step + 1) & 7;
}

/* Pulls the player down, and to its middle every other frame. */
static void pull_player(u32 n)
{
    u32 half = whirlpool_width(n) >> 1, middle = (whirlpool_page(n) << 8 | whirlpool_x(n)) + half;
    u32 x = object_page(0) << 8 | object_x(0);

    scratch(1) = (u8)middle;
    if (frame & 1) {
        if ((middle - x) & 0x8000) x--;
        else if (V(0x0480) & 1) x++;                /* unless there is a wall */
        object_x(0) = (u8)x;
        object_page(0) = (u8)(x >> 8);
    }
    in_whirlpool = 1;
    scratch(0) = 0x10;
    scratch(2) = 1;
    move_by_gravity(0, 0);
}

void run_whirlpools(void)
{
    if (area_type != UNDER_WATER) return;
    in_whirlpool = 0;
    cycle_water_colours();
    if (frozen) return;
    for (int n = 4; n >= 0; n--) {
        u32 left = whirlpool_page(n) << 8 | whirlpool_x(n), right = left + whirlpool_width(n);
        u32 x = object_page(0) << 8 | object_x(0);
        scratch(2) = (u8)right;
        if (!whirlpool_page(n)) continue;
        scratch(1) = (u8)(right >> 8);
        if (((x - left) & 0x8000) || ((right - x) & 0x8000)) continue;
        pull_player((u32)n);
        return;
    }
}

/* ================================================================ glue */

BOTH_GAMES(ProcFireball_Bubble, RTS, 158)
{
    run_fireballs(c);
    return DONE;
}

/* A level under water begins with three bubbles. */
BOTH_GAMES(SetupBubble, RTS, 400)
{
    start_bubble(c->X, scratch(7));
    return DONE;
}

BOTH_GAMES(ProcessWhirlpools, RTS, 88)
{
    run_whirlpools();
    return DONE;
}

/* An invisible object above the pipes: lets the screen scroll again once the player is up there. */
BOTH_GAMES(WarpZoneObject, RTS, 200)
{
    if (scroll_locked && !(object_y(0) & object_y_high(0))) {
        scroll_locked = 0;
        if (!lost_levels) V(0x06D6)++;
        erase_enemy(c->X);
    }
    return DONE;
}
