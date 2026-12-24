/* Super Mario Bros. 3: the special objects: hammers, boomerangs, bouncing balls, coins ...  What all of them do each
 * frame, and the hammer and the micro Goomba's kind of flight.  The generated code moves the others. */
#include "smb3_objects.h"

#define special_kind(n)      V(0x1FC8 + (n))
enum { NOTHING = 0, HAMMER_THROWN = 1, FALLING_ENEMY = 0x0B, PUFF = 0x16 };
#define special_x_low(n)     V(0x05C9 + (n))
#define special_y_low(n)     V(0x05BF + (n))
#define special_y_page(n)    V(0x1FD7 + (n))
#define special_x(n)         split_word(0x05C9 + (n), 0xE2 + (n))
#define special_y(n)         split_word(0x05BF + (n), 0x1FD7 + (n))
#define special_x_speed(n)   V(0x05DD + (n))
#define special_y_speed(n)   V(0x05D3 + (n))
#define pictures(n)          V(0x06BD + (n))    /* counts frames */
#define hold(n)              V(0x06C7 + (n))    /* low bits: how long the thrower still holds it; high bits: who */
#define way_changed(n)       V(0x0597 + (n))
#define timer(n)             V(0x06D1 + (n))
#define off_screen           scratch(0x0D)

/* ---------------------------------------------------------------- moving */

static void heavier(u32 n)
{
    enum { FASTEST = 0x6E };
    if (special_y_speed(n) >= 0x80 || special_y_speed(n) < FASTEST) special_y_speed(n) += 2;
}

static void fly(Cpu *c, u32 n)
{
    move_special_x(c, n);
    move_special_y(c, n);
    heavier(n);
}

/* ---------------------------------------------------------------- touching the player */

static void touch(Cpu *c, u32 n)
{
    if (hurt_time | statue_time | time_stopped | player_state | V(0x0583) | V(0x0587) | off_screen) return;
    if (special_kind(n) == 6) { hold(n) = 5; return; }
    if (!star_time) {
        c->X = n;
        call_far(c, AT_SMB3_HurtPlayer);
        return;
    }
    sound_0 = 3;
    special_kind(n) = PUFF;
    hold(n) = 0x1F;
}

/* Every other frame. */
static void check_player(Cpu *c, u32 n)
{
    const u8 *size = ROM(SpecObjCheckPlayer_Table) + (power_up && !crouching);
    u32 x = (u8)(special_x_low(n) + 6);
    if (!((n + frame) & 1)) return;
    c->Y = power_up && !crouching;
    if ((u8)(special_y_low(n) + 8 - player_y - size[0]) >= size[2]) return;
    if ((u8)(x - player_x - (x < player_x)) >= 0x10) return;
    touch(c, n);
}

/* ---------------------------------------------------------------- drawing */

/* The object's place in $D8 and that of its right half in $DA. */
static void places(u32 n)
{
    u32 x = special_x(n) - scroll_x;
    set_word(0xD8, x);
    set_word(0xDA, x + 8);
}

/* Four sprites; the first of two sprites one above the other is at the top. */
static void put_square(Sprite *s, u32 n)
{
    u32 x = special_x_low(n) - scroll_x_low, y = special_y_low(n) - V(0x0543);
    s[0].x = s[1].x = (u8)x;
    s[2].x = s[3].x = (u8)(x + 8);
    s[0].y = s[2].y = (u8)y;
    s[1].y = s[3].y = (u8)(y + 8);
}
static void square_looks(Sprite *s, u32 left, u32 right, u32 look)
{
    u32 turned = look >> 7 & 1;
    s[0].tile = (u8)(left + turned);
    s[1].tile = (u8)(left + (turned ^ 1));
    s[2].tile = (u8)(right + turned);
    s[3].tile = (u8)(right + (turned ^ 1));
    s[0].look = s[1].look = s[2].look = s[3].look = (u8)look;
}
static void square_bits(u32 at, u32 left_page, u32 right_page)
{
    u8 *bits = &V(SPRITE_SIZES + (at >> 2));
    bits[0] = bits[1] = left_page & 1;
    bits[2] = bits[3] = right_page & 1;
}

/* A hammer: eight pictures while it turns. */
static void draw_hammer(u32 n, u32 at)
{
    const u8 *looks = ROM(DrawSpecObj01_OAMTable), *tiles = looks + 8;
    u32 k = pictures(n) >> 2 & 7, look = (scratch(0) ^ looks[k]) | 0x21;
    Sprite *s = sprite_at(at);
    places(n);
    V(0xDC) = V(0xD9);
    V(0xDD) = V(0xDB);
    if (scratch(0)) k = (k + 4) & 7;
    square_looks(s, tiles[k], tiles[k + 4], look);
    for (k = 0; k < 4; k++) V(0xD8 + k) = s[k].tile;
    square_bits(at, V(0xDC), V(0xDD));
}

static void draw_boomerang(u32 n, u32 at)
{
    const u8 *looks = ROM(DrawSpecObjFacingSpeed_OAMTable) + 4, *tiles = looks + 4;
    u32 k = pictures(n) >> 2 & 3, look = (scratch(0) ^ looks[k]) | 0x23;
    places(n);
    if (scratch(0)) k = (k + 2) & 3;
    square_looks(sprite_at(at), tiles[k], tiles[k + 2], look);
    square_bits(at, V(0xD9), V(0xDB));
}

/* Things that are thrown look to where they fly. */
static void draw_thrown(Cpu *c, u32 n)
{
    u32 at = find_sprites(c, n), way = special_x_speed(n);
    if (off_screen) return;
    scratch(1) = (u8)at;
    if (special_kind(n) != HAMMER_THROWN) way ^= 0x80;
    scratch(0) = way >> 1 & MIRRORED;
    if (special_kind(n) == HAMMER_THROWN) draw_hammer(n, at); else draw_boomerang(n, at);
    put_square(sprite_at(at), n);
    c->Y = at & 0xFF;
    if (!(hold(n) & 15)) check_player(c, n);
}

/* ---------------------------------------------------------------- single kinds */

/* Still in the hand of the one who throws it. */
static void held(Cpu *c, u32 n)
{
    enum { HAMMER_BROTHER_BIG = 0x86, THROW_SOUND = 0x37 };
    const u8 *right = ROM(SpecObjFollowParentObj_05C9Table), *down = ROM(SpecObjFollowParentObj_DCTable);
    u32 o, k, y;
    hold(n)--;
    if (special_kind(n) == HAMMER_THROWN && !(hold(n) & 15)) sound_0 = THROW_SOUND;
    c->Y = scratch(1) = (u8)(o = hold(n) >> 4);
    if (state(o) != NORMAL || hidden_columns(o) & 0xC0) { special_kind(n) = NOTHING; return; }
    scratch(2) = object_facing(o) & MIRRORED;
    k = (scratch(2) ? 1 : 0) + (special_kind(n) == HAMMER_THROWN ? 0 : 2) + (kind(o) == HAMMER_BROTHER_BIG ? 4 : 0);
    scratch(0) = (u8)k;
    special_x_low(n) = object_x(OBJECT(o)) + right[k];
    set_word(0xDC, (u32)(s8)down[k]);
    y = object_y_place(OBJECT(o)) + word(0xDC);
    set_split_word(0x05BF + n, 0x1FD7 + n, y);
    if ((special_x_speed(n) < 0x80 ? MIRRORED : 0) != scratch(2)) {
        special_x_speed(n) = (u8)-special_x_speed(n);
        way_changed(n)++;
    }
    draw_thrown(c, n);
}

static void hammer(Cpu *c, u32 n)
{
    if (!time_stopped) {
        if (hold(n) & 15) { held(c, n); return; }
        pictures(n)++;
        fly(c, n);
        if (EUROPE && !(frame & 1)) heavier(n);
    }
    draw_thrown(c, n);
}

/* A cannon ball or an enemy that falls.  The player can jump on it. */
static void falling_enemy(Cpu *c, u32 n)
{
    enum { LOOK = 0x2A, TILE = 0xCC, GRAVITY = 2 };
    const u8 *size = ROM(UpdateBlockCoin_OAMTable_2) + 0x3C + (power_up && !crouching);
    u32 at, d;
    if (!time_stopped) {
        fly(c, n);
        if (V(0x05FC)) set_split_word(0x05BF + n, 0x1FD7 + n, special_y(n) + (u32)(s8)V(0x0780));
        if (!hold(n)) special_y_speed(n) -= GRAVITY;
    }
    at = find_sprites(c, n);
    if (off_screen) return;
    places(n);
    put_square(sprite_at(at), n);
    square_looks(sprite_at(at), TILE, TILE + 2, LOOK);
    square_bits(at, V(0xD9), V(0xDB));
    c->Y = at >> 2 & 0xFF;

    if (hold(n) | player_state | V(0x0583)) return;
    c->Y = power_up && !crouching;
    if ((u8)(special_y_low(n) - player_y - size[0]) >= size[2]) return;
    if ((u8)(special_x_low(n) + 8 - player_x) >= 0x14) return;
    if (!star_time) {
        int above;
        if (player_y_speed >= 0x80) { touch(c, n); return; }
        d = (special_y(n) - scroll_y - 0x13) & 0xFFFF;
        set_word(0xD8, d);
        above = (d & 0xFF) >= player_screen_y;
        c->Y = V(0x0544) >= 0x80 ? d >> 8 : V(0x0544);
        if (V(0x0544) >= 0x80 && d < 0x8000) above = !above;
        if (!above) { touch(c, n); return; }
    }
    hold(n) = 1;
    special_x_speed(n) = special_y_speed(n) = 0;
    player_y_speed = EUROPE ? 0xC0 : 0xD0;
    sound_0 = 2;
    c->X = n;
    call_near(c, AT_SMB3_SpecObj0B_GiveChainScore);
}

/* ---------------------------------------------------------------- all of them */

/* These may be above the screen. */
static int flies_high(u32 k) { return k == 0x0E || k == 6 || k == 0x10 || k == 0x13 || k == 7 || k == 1; }

u32 update_special(Cpu *c, u32 n)
{
    u32 k = special_kind(n), x, y, routine;
    if (!k) return DONE;
    if (V(0x05FE) && !time_stopped) {           /* the level moves by itself */
        special_x_low(n) += V(0x3952);
        y = special_y_low(n) + V(0x3953);
        special_y_low(n) = (u8)y;
        special_y_page(n) += y >> 8;
    }
    c->Y = time_stopped;
    if (!time_stopped) {
        c->Y = timer(n);
        if (timer(n)) timer(n)--;
    }
    x = (special_x(n) - scroll_x) & 0xFFFF;
    if (x >= 0xF8 && x < 0xFFF8) { special_kind(n) = NOTHING; return DONE; }
    y = special_y(n) + 0x14;
    scratch(0) = (u8)(y >> 8);
    off_screen = (u8)((y - split_word(0x0543, 0x0542)) >> 8);
    if (off_screen && (off_screen < 0x80 || !flies_high(k))) { special_kind(n) = NOTHING; return DONE; }

    routine = jump_through(c, AT_SMB3_UpdateSpecialObject_Ptrs, k);
    if (k == HAMMER_THROWN) hammer(c, n);
    else if (k == FALLING_ENEMY) falling_enemy(c, n);
    else return routine;
    return DONE;
}

/* ================================================================ glue */

ROUTINE(SMB3_UpdateSpecialObject, RTS, 3000) { return c->DB == TABLES ? update_special(c, c->X) : GENERATED; }
ROUTINE(SMB3_SpecObjMove, RTS, 1300) { fly(c, c->X); return DONE; }
ROUTINE(SMB3_SpecObjFollowParentObj, RTS, 3500)
{
    if (c->DB != TABLES) return GENERATED;
    held(c, c->X);
    return DONE;
}
ROUTINE(SMB3_DrawSpecObjFacingSpeed, RTS, 2500)
{
    if (c->DB != TABLES) return GENERATED;
    draw_thrown(c, c->X);
    return DONE;
}
ROUTINE(SMB3_SpecObjCheckPlayer, RTS, 400)
{
    enum { WAND_OR_ORB = 0x10 };
    if (c->DB != TABLES || special_kind(c->X) == WAND_OR_ORB) return GENERATED;
    check_player(c, c->X);
    return DONE;
}
