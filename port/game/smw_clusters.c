/* Super Mario World: groups of simple sprites that move together: ghosts in a crowd, in a ring or fading in and out,
 * candle flames.  There are twenty slots. */
#include "smw.h"

enum { CLUSTERS = 20 };
#define kind(n)              V(0x1892 + (n))    /* 0: free */
#define y_low(n)             V(0x1E02 + (n))
#define x_low(n)             V(0x1E16 + (n))
#define y_high(n)            V(0x1E2A + (n))
#define x_high(n)            V(0x1E3E + (n))
#define y_speed(n)           V(0x1E52 + (n))
#define x_speed(n)           V(0x1E66 + (n))
#define y_part(n)            V(0x1E7A + (n))
#define x_part(n)            V(0x1E8E + (n))
#define misc(n)              V(0x0F4A + (n))    /* these depend on the kind */
#define place(n)             V(0x0F72 + (n))
#define group(n)             V(0x0F86 + (n))
#define timer(n)             V(0x0F9A + (n))
enum { CROWD = 3, RING = 4, CANDLE = 5, FADING = 7, SWOOPER = 8 };

#if EUROPE
#define OAM_PLACES           cart_table(0x32FF3E)
#define RING_ANGLES          TABLE(ClusterSpr_04_Temp01Table)
#define CANDLES              cart_table(0x32F9F6)
#define FADING_MOVES         cart_table(0x32F82B)
#define FLYING_TILES         TABLE(DrawClusterSprTile_OAMTable_2)
#else
#define OAM_PLACES           cart_table(0x32FF50)
#define RING_ANGLES          TABLE(ClusterSpr_04_Temp00Table)
#define CANDLES              cart_table(0x32FA02)
#define FADING_MOVES         cart_table(0x32F837)
#define FLYING_TILES         TABLE(DrawClusterSprTile_OAMTable_2)
#endif

static u32 at_x(u32 n) { return x_low(n) | (u32)x_high(n) << 8; }
static u32 at_y(u32 n) { return y_low(n) | (u32)y_high(n) << 8; }
static void set_x(u32 n, u32 x) { x_low(n) = (u8)x; x_high(n) = (u8)(x >> 8); }
static void set_y(u32 n, u32 y) { y_low(n) = (u8)y; y_high(n) = (u8)(y >> 8); }

/* Down by its speed; with n + 20 to the right. */
static void move(u32 n)
{
    u32 part = y_part(n) + (y_speed(n) << 4 & 0xff);
    y_part(n) = (u8)part;
    set_y(n, at_y(n) + (u32)((s8)y_speed(n) >> 4) + (part >> 8));
    last_y = y_speed(n) & 0x80 ? 0xFF : 0;
}
enum { MOVE_TIME = 571, MOVE_X_TIME = 770 };

/* ---------------------------------------------------------------- drawing */
static u32 draw_ghost(u32 n, u32 palette)
{
    u32 k = OAM_PLACES[n], step = V(0x14) >> 3 & 1;
    scratch(2) = (u8)palette;
    oam_x(k) = x_low(n) - V(0x1A);
    oam_y(k) = y_low(n) - V(0x1C);
    oam_tile(k) = TABLE(DrawClusterSprTile_OAMTable)[(n & 3) * 2 + step];
    oam_look(k) = (u8)((x_speed(n) & 0x80 ? 0 : 0x40) | 0x31 | palette);
    oam_size(k >> 2) = 2;
    last_y = k >> 2;
    if (kind(n) == SWOOPER) {
        step = V(0x14) >> 2 & 1;
        oam_tile(k) = FLYING_TILES[(group(n) * 2 & 0xff) | step];
        oam_look(k) = 0x37;
        last_y = k;
    }
    scratch(0) = (u8)step;
    return kind(n) == SWOOPER ? 1300 : 970;
}

static u32 draw_if_near(u32 n)
{
    u32 k = OAM_PLACES[n], x = at_x(n), low, time;
    set_word(0, x);
    if (((x - camera_x + 0x40) & 0xffff) >= 0x180) return 420;
    time = 850 + draw_ghost(n, 2);
    low = y_low(n) + 0x10;
    last_y = k;
    if ((((((u32)y_high(n) << 8 | (low & 0xff)) - camera_y) >> 8) + (low >> 8)) & 0xff) {
        oam_y(k) = OFF_SCREEN_Y;
        return time;
    }
    last_y = k >> 2;
    if ((x - camera_x) & 0xff00) oam_size(k >> 2) = 3;
    return time;
}

/* ---------------------------------------------------------------- the player */
static u32 touch_player(u32 n)
{
    u32 height;
    set_word(2, 0x14);
    set_word(0, at_x(n));
    if (((player_x - at_x(n) + 0x0A) & 0xffff) >= 0x14) return 480;
    set_word(2, at_y(n) + 3);
    height = power_up ? 0x20 : 0x14;
    last_y = power_up;
    set_word(4, height);
    if (((player_y - at_y(n) - 3 + 0x1C) & 0xffff) < height) sprite_code(AT_SMW_ClusterSprHurtMario, n);
    return 960;
}

static int every_fourth(u32 n) { return !((n ^ frame) & 3); }

/* ---------------------------------------------------------------- a crowd of ghosts */
/* It waits below the ceiling, floats to and fro and up and down. */
static u32 wait_in_crowd(u32 n)
{
    const u8 *more = TABLE(ClusterSpr03_Idle_1E66Table);        /* speed is added up to a limit, one way, then the other */
    u32 time = 60, k, up;
    if (!frozen && kind(n) != SWOOPER) {
        if (!timer(n) && !(frame & 1)) {
            k = misc(n) & 1;
            x_speed(n) += more[k];
            if (x_speed(n) == more[k + 2]) {
                misc(n)++;
                timer(n) = V(0x148D) | 0x3F;
            }
            time += 300;
        }
        move(n + CLUSTERS);
        time += 250 + MOVE_X_TIME;
        if (every_fourth(n)) {
            up = (n * 8 + frame) & 0x40;
            scratch(0) = up ? 0xFF : 0;
            set_y(n, at_y(n) + (up ? 0xffffffff : 1));
            time += 480;
        }
    }
    return time + draw_ghost(n, 0x0E);
}

/* One that has left it flies in a curve through the player's place and back. */
static u32 fly_from_crowd(u32 n)
{
    u32 time = 150;
    if (!frozen && timer(n)) timer(n)--;
    if (!group(n)) return time + wait_in_crowd(n);
    if (!frozen) {
        if (!timer(n)) {
            move(n + CLUSTERS);
            move(n);
            time += 260 + MOVE_X_TIME + MOVE_TIME;
            if (every_fourth(n)) {
                time += 150 + touch_player(n);
                if (!((y_speed(n) - 0xE1) & 0x80)) y_speed(n)--;
            }
        }
        time += 100;
        if ((y_low(n) & 0xFC) == place(n) && y_speed(n) & 0x80) group(n) = x_speed(n) = 0;
    }
    return time + draw_if_near(n);
}

/* ---------------------------------------------------------------- a ring of ghosts */
/* For each of two rings: */
#define ring_angle(g)        V(0x0FAE + (g))
#define ring_angle_high(g)   V(0x0FB0 + (g))
#define ring_x(g)            (V(0x0FB2 + (g)) | (u32)V(0x0FB4 + (g)) << 8)
#define ring_y(g)            (V(0x0FB6 + (g)) | (u32)V(0x0FB8 + (g)) << 8)
#define ring_is_gone(g)      V(0x0FBA + (g))
#define ring_list_index(g)   V(0x0FBC + (g))    /* in the level's list of sprites */

static u32 run_ring(u32 n)
{
    u32 g = group(n), at, time = 2530;
    const u8 *angles = RING_ANGLES + 2 * (place(n) & 0x7f);
    last_y = g;
    if (ring_is_gone(g)) { kind(n) = 0; return 250; }
    if (!frozen && misc(n)) {                   /* the first of them turns the ring */
        at = ring_angle(g) + misc(n);
        ring_angle(g) = (u8)at;
        ring_angle_high(g) = (ring_angle_high(g) + (misc(n) & 0x80 ? 0xFF : 0) + (at >> 8)) & 1;
        set_word(0, ring_x(g));
        time += 700;
        if (((ring_x(g) - camera_x + 0x80) & 0xffff) >= 0x200) {
            ring_is_gone(g) = 1;
            V(0x1938 + ring_list_index(g)) = 0;
            V(0x18BA)--;
        }
    }
    at = angles[0] + ring_angle(g);
    at = (at & 0xff) | ((angles[1] + ring_angle_high(g) + (at >> 8)) & 1) << 8;
    smw_on_a_circle(at, 0x50);
    scratch(0) = scratch(4) & 0x80 ? 0xFF : 0;
    set_x(n, ring_x(g) + (u32)(s8)scratch(4));
    scratch(1) = scratch(6) & 0x80 ? 0xFF : 0;
    set_y(n, ring_y(g) + (u32)(s8)scratch(6));
    time += draw_if_near(n);
    if (every_fourth(n)) time += touch_player(n);
    return time;
}

/* ---------------------------------------------------------------- candle flames in the background */
static u32 draw_flame(u32 n)
{
    const u8 *when = CANDLES, *places = when + 8, *tiles = when + 12, *looks = when + 16;
    u32 k = places[n], x = x_low(n) - V(0x1E), time = 730;
    if (!frozen) {
        if (!(frame & when[smw_random_number() & 7])) misc(n)++;
        time += 1350;
    }
    oam_x(k) = (u8)x;
    oam_y(k) = y_low(n) - V(0x20);
    oam_tile(k) = tiles[misc(n) & 3];
    oam_look(k) = looks[misc(n) & 3];
    oam_size(k >> 2) = 2;
    last_y = k;
    if (oam_x(k) >= 0xF0) {                     /* the part at the left edge */
        memcpy(&V(0x03EC), &oam_x(k), 4);
        V(0x049B) = 3;
        time += 370;
    }
    return time;
}

/* ---------------------------------------------------------------- ghosts that fade in and out */
#define fade_time            V(0x190A)
#define fade_step            V(0x190B)          /* 0-8: how much of them can be seen */

static u32 run_fading(u32 n)
{
    const u8 *moves = FADING_MOVES;
    u32 at = fade_time, time = 700, step, k;
    looks_at_layer_2 = (u8)at;                  /* here only a place to keep it */
    last_y = n;
    if (!n) {
        fade_time--;
        if (!at) { V(0x18BA)++; last_y = fade_time = 0xFF; }
    }
    if (!at) {                                  /* new places, from two lists by turns */
        if (V(0x18BF)) { kind(n) = 0; V(0x18BA) = 0; return time; }
        scratch(0) = V(0x18BA) & 1 ? x_speed(n) : x_part(n);
        scratch(1) = V(0x18BA) & 1 ? y_speed(n) : y_part(n);
        set_x(n, camera_x + scratch(0));
        set_y(n, camera_y + scratch(1));
        time += 700;
    }
    scratch(0) = (u8)(n * 4 + V(0x14));
    if (!(scratch(0) & 7) && !frozen) {
        k = scratch(0) >> 5 & 1;
        set_y(n, at_y(n) + (moves[k] | (u32)moves[k + 2] << 8));
        time += 400;
    }
    last_y = at;
    if (at < 0x20) return time;
    if (at < 0x40) step = (at - 0x20) >> 2;
    else if (at >= 0xE0) step = (((at - 0xE0) ^ 0x1F) + 1) >> 2;
    else {
        if (every_fourth(n)) time += touch_player(n);
        step = 8;
    }
    fade_step = (u8)step;
    if (!n) far_sprite_code(AT_SMW_QueuePalette190B, n);
    return time + 300 + draw_ghost(n, 0x0F);
}

/* ================================================================ glue */
/* One slot.  Returns 0 if its kind is left to the original's code. */
static u32 run_cluster(u32 n)
{
    u32 before = last_y;
    if (kind(n) == CROWD || kind(n) >= RING) {
        smw_table_entry(AT_SMW_RunClusterSprite_Ptrs, kind(n));
        scratch(3) = (u8)before;
    }
    switch (kind(n)) {
    case CROWD: case SWOOPER:
        /* Now and then the first slot chooses one that leaves the crowd. */
        return !n && !(frame & 7) && !frozen ? 0 : fly_from_crowd(n);
    case RING: return run_ring(n);
    case CANDLE: return draw_flame(n);
    case FADING: return run_fading(n);
    }
    return 0;
}

ROUTINE(SMW_RunClusterSpritesLoop, RTS, 0)
{
    u32 time = 52, n, t;
    for (n = CLUSTERS; n--; ) {
        this_sprite = (u8)n;
        time += 122;
        if (!kind(n)) continue;
        if ((t = run_cluster(n))) time += 570 + t;
        else {
            set_a(c, kind(n));
            sprite_code(AT_SMW_RunClusterSprite, n);
        }
    }
    c->X = 0xFF;
    spend_time(c, time);
    return DONE;
}
ROUTINE(SMW_DrawClusterSprTile, RTS, 0) { spend_time(c, draw_ghost(c->X, reg_a(c))); return DONE; }
ROUTINE(SMW_ClusterSprApplyYSpeed, RTS, MOVE_TIME) { move(c->X); return DONE; }
ROUTINE(SMW_ClusterSprApplyXSpeed, RTS, MOVE_X_TIME) { move(c->X + CLUSTERS); return DONE; }
