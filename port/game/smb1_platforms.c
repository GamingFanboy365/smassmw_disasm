/* Super Mario Bros. / The Lost Levels: platforms.  n is the slot. */
#include "smb1.h"

#define FASTER(usa, europe)  (EUROPE ? (europe) : (usa))    /* 50 frames a second instead of 60 */
#define cloud_level          V(0x0743)

/* ---------------------------------------------------------------- what the player stands on */

/* The player stands at height y with platform n. */
static void lift_player_to(u32 n, u32 y)
{
    u32 to;
    if (player_action == DIES || enemy_y_high(n) != 1) return;
    to = 0x100 + y - 0x20;
    object_y(0) = (u8)to;
    object_y_high(0) = (u8)(to >> 8);
    if (lost_levels && !(to >> 8)) {            /* above the screen: falls off */
        standing_on(n) = 0;
        player_state = 1;
    }
    object_y_speed(0) = object_y_force(0) = 0;
}

static void lift_player(u32 n) { lift_player_to(n, enemy_y(n)); }

static void lift_if_standing(u32 n)
{
    if (!(standing_on(n) & 0x80)) lift_player(n);
}

/* Takes the player along sideways; $00 is how far the platform went. */
static void carry_player(u32 n)
{
    u32 x = (object_page(0) << 8 | object_x(0)) + (u32)(s8)scratch(0);
    object_x(0) = (u8)x;
    object_page(0) = (u8)(x >> 8);
    V(0x03A1) = scratch(0);
    lift_player(n);
}

/* ---------------------------------------------------------------- how they move */

static void platform_moves(u32 n, int up)
{
    scratch(0) = enemy_id(n) == FALLING_PLATFORM ? 9 : 5;
    scratch(1) = 10;
    scratch(2) = 3;
    move_by_gravity(n + 1, up);
}

/* Up and down around a middle ($5E). */
static void vertical_platform(u32 n)
{
    if (!(enemy_y_speed(n) | enemy_y_force(n))) {
        enemy_y_part(n) = 0;
        if (enemy_y(n) < object_x_part(n + 1)) {                /* not yet at its highest row */
            if (!(frame & 7)) enemy_y(n)++;
            lift_if_standing(n);
            return;
        }
    }
    platform_moves(n, enemy_y(n) >= enemy_x_speed(n));
    lift_if_standing(n);
}

static void lift_moves(u32 n)
{
    u32 y;
    if (frozen) return;
    y = (enemy_y(n) << 8 | enemy_y_part(n)) + (enemy_y_speed(n) << 8 | enemy_y_force(n));
    enemy_y_part(n) = (u8)y;
    enemy_y(n) = (u8)(y >> 8);
}

static void sideways_platform(u32 n)
{
    swing(n, 14);
    move_in_swing(n);
    if (!(standing_on(n) & 0x80)) carry_player(n);
}

/* Starts to fly when the player lands on it. */
static void flying_platform(u32 n)
{
    scratch(0) = (u8)move_sideways(n + 1);
    if (standing_on(n) & 0x80) return;
    enemy_x_speed(n) = FASTER(0x10, 0x13);
    carry_player(n);
}

static void falling_platform(u32 n)
{
    if (standing_on(n) & 0x80) return;
    fall(n, 0x7F, 2);
    lift_player(n);
}

/* Which of the two in a small lift the player is on: 1 or 2, half a screen apart. */
static void small_lift(u32 n)
{
    u32 y;
    lift_moves(n);
    if (!standing_on(n) || standing_on(n) == NOBODY) return;
#if EUROPE
    y = enemy_y(n) + rom8(ROM(PositionPlayerOnS_Plat_Table) + standing_on(n) - 1);
#else
    y = enemy_y(n) + rom8((lost_levels ? AT_SMBLL_PositionPlayerOnS_Plat_Table : AT_SMB1_ProcLPlatCollisions_Data)
                          + standing_on(n) - 1);
#endif
    if (y & 255) lift_player_to(n, y & 255);
    else object_y_high(0) = 2;
}

/* ---------------------------------------------------------------- two platforms on a rope */

/* Two tiles of rope above platform n, longer or shorter by a row.  Only if they are in the part of the
 * map that is visible. */
static void draw_rope(u32 n, int longer, int left)
{
    u32 x = enemy_x(n) + 8, y = enemy_y(n), at, corner;
    if (!hard_enemies) x = (x & 255) + 16;      /* the original loses a carry here */
    scratch(2) = enemy_page(n) + (x >> 8);
    if (!longer) y = (y + 8) & 255;
    scratch(0) = (u8)((y << 2 & 0xE0) + ((x & 0xF0) >> 3));
    scratch(1) = 0x20 | (scratch(2) & 1) << 2 | y >> 6;
    if (enemy_y(n) >= 0xE8) scratch(0) &= 0xBF;

    at = word(0) & 0x241F;
    if (at < word(0x00F3) && at >= word(0x00F5)) return;
    at = word(0) & 0x1FFF;
    corner = at & 0x03F0;
    corner = corner == 0x00A0 || corner == 0x00B0;              /* the wheel */
    {
        u32 end = word(0x1700);
        set_word(0x1702 + end, at >> 8 | at << 8);
        set_word(0x1704 + end, 0x0300);
        set_word(0x1706 + end, !longer ? 0x24 : left && corner ? 0x185C : 0x10A2);
        set_word(0x1708 + end, !longer ? 0x24 : !left && corner ? 0x183F : 0x18A3);
        set_word(0x170A + end, 0xFFFF);
        set_word(0x1700, end + 8);
    }
}

static void draw_ropes(u32 n, u32 other)
{
    int down = !(enemy_y_speed(n) & 0x80);
    u32 column = V(0x0042) >> 3;
    /* The left and the right edge of the visible part. */
    V(0x00F3) = (u8)column;
    V(0x00F4) = (V(0x0043) & 1) << 2 | 0x20;
    column += 31;
    V(0x00F5) = column & 31;
    if (column & 32) V(0x00F6) = V(0x00F4) ^ 4;
    draw_rope(n, down, 1);
    draw_rope(other, !down, 0);
}

/* The Lost Levels stops the other one by mistake with whatever is in the A register. */
static void stop_both(u32 n, u32 other, u32 a)
{
    stop_falling(n);
    enemy_y_speed(other) = enemy_y_force(other) = lost_levels ? (u8)a : 0;
}

/* The rope breaks: both fall. */
static void break_rope(u32 n, u32 other)
{
    find_hidden_parts(other + 1, 1);
    give_points(n, 6);
    V(0x011A + n) = screen_x(0);
    V(0x0124 + n) = object_y(0);
    enemy_direction(n) = 1;
    stop_both(n, 1, 1);                         /* 1 is meant to be the other one */
}

static void balance_platform(u32 n)
{
    enum { HIGHEST = 0x2D };
    u32 other = enemy_state(n), y = enemy_y(n), sum;

    if (enemy_y_high(n) == 3) { erase_enemy(n); return; }
    if (other & 0x80) return;                   /* the first of the two does everything */
    if (lost_levels && enemy_id(other) != BALANCE_PLATFORM) return;
    scratch(0) = standing_on(n);

    if (enemy_direction(n)) {                   /* no rope any more */
        fall(n, 0x20, FASTER(3, 4));
        if (lost_levels || (enemy_state(other) & 0x80)) fall(other, 0x20, FASTER(3, 4));
        if (!(standing_on(n) & 0x80)) lift_player(standing_on(n));
        return;
    }
    if (y <= HIGHEST || enemy_y(other) <= HIGHEST) {
        u32 high = y <= HIGHEST ? n : other, low = high == n ? other : n;
        if (low == scratch(0)) { break_rope(n, other); return; }
        enemy_y(high) = HIGHEST + 2;
        stop_both(n, other, HIGHEST + 2);
        return;
    }

    if (!(standing_on(n) & 0x80))
        platform_moves(n, standing_on(n) != slot);
    else {                                      /* nobody: slows down */
        sum = (enemy_y_speed(n) << 8 | enemy_y_force(n)) + 5;
        scratch(0) = (u8)sum;
        sum &= 0xFFFF;
        if (sum & 0x8000) platform_moves(n, 0);
        else if (sum >= 11) platform_moves(n, 1);
        else stop_both(n, other, sum);
    }
    other = enemy_state(n);
    enemy_y(other) += (u8)(y - enemy_y(n));
    if (!(standing_on(n) & 0x80)) lift_player(standing_on(n));
    if (enemy_y_speed(n) | enemy_y_force(n)) draw_ropes(n, other);
}

/* ---------------------------------------------------------------- the player against them */

/* `box` touches the player. */
static void player_touches_platform(Cpu *c, u32 n, u32 box)
{
    if ((u8)(box_edge(box + 3) - box_edge(1)) < 4 && (object_y_speed(0) & 0x80))
        object_y_speed(0) = 1;                  /* head from below */
    if ((u8)(box_edge(3) - box_edge(box + 1)) < 6 && !(object_y_speed(0) & 0x80)) {
        int small = enemy_id(n) == SMALL_LIFT_UP || enemy_id(n) == SMALL_LIFT_DOWN;
        standing_on(slot) = small ? scratch(0) : (u8)n;
        player_state = 0;
        return;
    }
    scratch(0) = 1;
    if ((u8)(box_edge(2) - box_edge(box)) >= 8) {
        scratch(0) = 2;
        if ((u8)(box_edge(box + 2) - box_edge(0) - 1) >= 9) return;
    }
    call_near(c, ROM(ImpedePlayerMove));
}

static void check_large_platform(Cpu *c, u32 n)
{
    if (hidden_parts(0) & 0xF0) return;
    scratch(0) = enemy_y(n);
    if (boxes_touch(0, 4 * n + 4)) player_touches_platform(c, n, 4 * n + 4);
}

static void large_platform_collision(Cpu *c, u32 n)
{
    standing_on(n) = NOBODY;
    if (frozen || (enemy_state(n) & 0x80)) return;
    if (enemy_id(n) == BALANCE_PLATFORM) check_large_platform(c, enemy_state(n));
    check_large_platform(c, n);
}

/* One slot is two platforms; the box is moved to the other one and back. */
static void small_platform_collision(Cpu *c, u32 n)
{
    u32 box = 4 * n + 4;
    if (frozen) return;
    standing_on(n) = 0;
    if (hidden_parts(0) & 0xF0) return;
    for (scratch(0) = 2; scratch(0); scratch(0)--) {
        if (hidden_parts(1) & 2) return;
        if (box_edge(box + 1) >= 0x20 && boxes_touch(0, box)) {
            player_touches_platform(c, n, box);
            return;
        }
        box_edge(box + 1) += 0x80;
        box_edge(box + 3) += 0x80;
    }
}

/* ---------------------------------------------------------------- pictures */

enum { TILE = 0x87, LOOK = 0x2C };
#define platform_x(s)        V(SPRITES + 0x100 + (s))
#define platform_y(s)        V(SPRITES + 0x101 + (s))
#define platform_size(s)     V(SPRITE_SIZES + 0x100 + (s))

/* Six sprites; the short ones hide the last two. */
static void draw_large_platform(u32 n)
{
    u32 s = enemy_sprites(n), x = enemy_page(n) << 8 | enemy_x(n);
    int is_short = area_type == 3 || hard_enemies;
    if (cloud_level) { draw_cloud(); return; }
    for (u32 k = 0; k < 24; k += 4) {
        platform_x(s + k) = (u8)(screen_x(1) + 2 * k);
        platform_y(s + k) = is_short && k >= 16 ? OFF_SCREEN_Y : enemy_y(n);
        V(SPRITES + 0x102 + s + k) = TILE;
        V(SPRITES + 0x103 + s + k) = LOOK;
    }
    hidden_columns(n);
    scratch(2) = (u8)s;
    scratch(4) = 6;
    for (u32 k = 0; k < 24; k += 4, x += 8) {
        set_word(0x0E12, x - scroll_x);
        platform_size((u8)(s + k)) = V(0x0E13) != 0;
    }
    set_word(0x0E14, x - 8);
    if ((hidden_parts(1) & 0x80) && enemy_id(n) != BIG_LIFT_DOWN && enemy_id(n) != BIG_LIFT_UP
            && (enemy_y_high(n) != 1 || screen_y(1) >= OFF_SCREEN_Y))
        for (u32 k = 0; k < 24; k += 4) platform_y(s + k) = OFF_SCREEN_Y;
}

static void draw_small_platform(u32 n)
{
    u32 s = enemy_sprites(n);
    for (u32 k = 0; k < 3; k++) {
        for (u32 half = 0; half < 2; half++) {
            u32 at = s + 4 * k + 12 * half;
            platform_x(at) = (u8)(screen_x(1) + 8 * k);
            platform_y(at) = enemy_y(n) + 0x80 * half;
            V(SPRITES + 0x102 + at) = TILE;
            V(SPRITES + 0x103 + at) = LOOK;
            if (hidden_parts(1) & 8 >> k) platform_size(at) = 1;
        }
    }
}

/* ================================================================ glue */

BOTH_GAMES(BalancePlatform, RTS, 210)
{
    balance_platform(c->X);
    c->X = slot;
    return DONE;
}

BOTH_GAMES(LargePlatformSubroutines, RTS, 960)
{
    u32 n = c->X, id = enemy_id(n), entry = ROM(LargePlatformSubroutines_Ptrs) + 2 * (id - BALANCE_PLATFORM);
    scratch(4) = rom8(entry);
    scratch(5) = rom8(entry + 1);
    switch (id) {
    case BALANCE_PLATFORM: balance_platform(n); break;
    case VERTICAL_PLATFORM: vertical_platform(n); break;
    case BIG_LIFT_UP: case BIG_LIFT_DOWN: lift_moves(n); lift_if_standing(n); break;
    case SIDEWAYS_PLATFORM: sideways_platform(n); break;
    case FALLING_PLATFORM: falling_platform(n); break;
    case FLYING_PLATFORM: flying_platform(n); break;
    }
    c->X = slot;
    return DONE;
}

BOTH_GAMES(RunLargePlatform, RTS, 16900)
{
    u32 n = c->X;
    find_hidden_parts(n + 1, 1);
    find_enemy_position(n);
    if (hidden_columns(n + 1) >= 0xFE) memset(&box_edge(4 * n + 4), 0xFF, 4);
    else {
        make_box(n + 1, 1);
        clip_box(n + 1);
    }
    large_platform_collision(c, n);
    if (!frozen) {
        c->X = n;
        both_LargePlatformSubroutines(c);
    }
    find_enemy_position(n);
    draw_large_platform(n);
    erase_if_far(n);
    c->X = slot;
    return DONE;
}

BOTH_GAMES(RunSmallPlatform, RTS, 10500)
{
    u32 n = c->X;
    find_hidden_parts(n + 1, 1);
    find_enemy_position(n);
    make_masked_box(n, 8, 4);
    small_platform_collision(c, n);
    find_enemy_position(n);
    draw_small_platform(n);
    small_lift(n);
    erase_if_far(n);
    c->X = slot;
    return DONE;
}

BOTH_GAMES(DrawCloudPlatform, RTL, 5900)
{
    draw_cloud();
    c->X = slot;
    return DONE;
}
