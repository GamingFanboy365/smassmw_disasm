/* Super Mario Bros. / The Lost Levels: blocks hit from below and what comes out of them, coins and
 * points, power-ups, hammers, vines, springs and the flag of the pole. */
#include "smb1.h"

#define FASTER(usa, europe)  (EUROPE ? (europe) : (usa))    /* 50 frames a second instead of 60 */

/* Two blocks can be on their way at the same time, x = 0 and 1; the pieces of a brick take both
 * of their objects. */
enum { BLOCK_OBJECT = 13, BLOCK_KIND = 4, MISC_OBJECT = 17, MISC_KIND = 6 };
#define next_block           V(0x03F0)
#define block_state(x)       V(0x0035 + (x))
enum { BOUNCES = 0x11, BREAKS = 0x12 };
#define block_page(x)        object_page((x) + BLOCK_OBJECT)
#define block_x(x)           object_x((x) + BLOCK_OBJECT)
#define block_y(x)           object_y((x) + BLOCK_OBJECT)
#define block_row(x)         V(0x03E6 + (x))    /* its place in the level */
#define block_column(x)      V(0x03E8 + (x))
#define block_after(x)       V(0x03EA + (x))    /* the block that is there afterwards */
#define block_redraw(x)      V(0x03EE + (x))

#define misc_state(m)        V(0x0039 + (m))
#define thrower(m)           V(0x06AE + (m))

/* ---------------------------------------------------------------- coins that jump out of blocks */

/* Slots 8 to 6; if none is free 8 is used again. */
static u32 free_misc_slot(void)
{
    u32 m = 8;
    while (m > 5 && misc_state(m)) m--;
    if (m == 5) m = 8;
    V(0x06B7) = (u8)m;
    return m;
}

static void coin_jumps(u32 x, u32 m)
{
    object_y_speed(m + MISC_OBJECT) = 0xFB;
    object_y_high(m + MISC_OBJECT) = 1;
    misc_state(m) = 1;
    sound_3 = 1;
    slot = (u8)x;
    take_one_coin();
    V(0x0748)++;
}

static void coin_from_block(u32 x)
{
    int first = !misc_state(8);
    u32 m = free_misc_slot();
    object_page(m + MISC_OBJECT) = block_page(x);
    object_x(m + MISC_OBJECT) = block_x(x) | 5;
    object_y(m + MISC_OBJECT) = block_y(x) - 16 - first;       /* a carry that is left over */
    coin_jumps(x, m);
}

/* A coin that lay on top of the block. */
static void take_coin_above(Cpu *c)
{
    u32 x = next_block, above, m;
    if (!scratch(2)) return;
    scratch(2) -= 16;
    above = word(0x06) + scratch(2);
    if (V(above) != tables->block.coin) return;
    V(above) = 0;
    sound_3 = 1;
    set_a(c, 1);
    c->X = x;
    c->Y = scratch(2);
    call_near(c, ROM(RemoveCoin_Axe));
    m = free_misc_slot();
    object_page(m + MISC_OBJECT) = V(0x03EC + x);
    object_x(m + MISC_OBJECT) = (u8)(scratch(6) << 4) | 5;
    object_y(m + MISC_OBJECT) = scratch(2) + 0x20 + (scratch(6) >> 4 & 1);
    coin_jumps(x, m);
}

/* ---------------------------------------------------------------- power-ups */

/* In slot 9.  Small players always get a mushroom, others a flower. */
void start_power_up(void)
{
    enemy_state(9) = enemy_active(9) = 1;
    object_box_type(10) = 3;
    if (power_up_kind < 2) power_up_kind = power_up >= 2 ? power_up >> 1 : power_up;
    enemy_look(9) = 0x30;                       /* behind the block */
    sound_3 = 2;
}

static void power_up_from_block(u32 x, u32 kind)
{
    power_up_kind = (u8)kind;
    enemy_id(9) = POWER_UP;
    enemy_page(9) = block_page(x);
    enemy_x(9) = block_x(x);
    enemy_y_high(9) = 1;
    enemy_y(9) = block_y(x) - 8;
    start_power_up();
}

void draw_power_up(void)
{
    u32 s = (u8)(enemy_sprites(9) + 8), kind = power_up_kind, tiles = ROM(PowerUpGfxTable) + 4 * kind;
    scratch(2) = screen_y(1) + 8;
    scratch(5) = screen_x(1);
    scratch(4) = rom8(ROM(PowerUpAttributes) + kind) ^ enemy_look(9);
    scratch(3) = 1;
    for (u32 row = 0; row < 2; row++) {
        scratch(0) = rom8(tiles + 2 * row);
        scratch(1) = rom8(tiles + 2 * row + 1);
        if (scratch(2) == 0xF9) scratch(2) = OFF_SCREEN_Y;
        draw_sprite_pair(SPRITES + 0x100, (u8)(s + 8 * row));
    }
    scratch(7) = 0xFF;
    if (kind == 1 || kind == 2 || kind > (lost_levels ? 4 : 3)) {       /* these shine in all colours */
        u32 look = (((frame & 6) == 6 ? 14 : frame & 6) | enemy_look(9)) ^ 0x28;
        scratch(0) = (u8)kind;
        V(0x0903 + s) = V(0x090B + s) = (u8)look;
        V(0x0907 + s) = V(0x090F + s) = (u8)look | 0x40;
    }
    finish_enemy_sprites(9, s);
}

static int rises_now(void)
{
    return EUROPE ? (frame & 7) == 0 || (frame & 7) == 3 || (frame & 7) == 6 : !(frame & 3);
}

static void run_power_up(Cpu *c)
{
    enum { MUSHROOM, FLOWER, STAR, EXTRA_LIFE };
    slot = 9;
    if (!enemy_state(9)) return;
    if (enemy_state(9) & 0x80) {
        if (!frozen) {
            if (power_up_kind == MUSHROOM || power_up_kind == EXTRA_LIFE
                    || (lost_levels && (power_up_kind == 4 || power_up_kind == 5))) {
                walk(9);
                enemy_touches_level(9);
            } else if (power_up_kind == STAR) {
                falls_lightly(9);
                move_sideways(10);
                jumping_koopa_touches_level(9);
            }
        }
    } else {                                    /* comes out of the block */
        if (rises_now()) {
            enemy_y(9)--;
            if (enemy_state(9)++ >= 0x11) {
                enemy_x_speed(9) = FASTER(0x10, 0x13);
                enemy_state(9) = 0x80;
                enemy_look(9) = 0;
                enemy_direction(9) = 1;
            }
        }
        if (enemy_state(9) < 6) return;
    }
    find_enemy_position(9);
    find_hidden_parts(10, 1);
    make_enemy_box(9);
    draw_power_up();
    touch_player(c, 9);
    erase_if_far(9);
}

/* What the player does while they change is still generated code. */
static void player_changes(Cpu *c, u32 how)
{
    set_a(c, how);
    c->Y = 0;
    call_near(c, ROM(SetKRout));
}

void take_power_up(Cpu *c, u32 n)
{
    u32 x;
    clear_slot(n);
    if (lost_levels && power_up_kind == 4) { injure_player(c); return; }        /* a poison mushroom */
    V(0x0110 + n) = 6;                          /* 1000 points */
    V(0x0138 + n) = 0x30;
    V(0x0124 + n) = enemy_y(n);
    V(0x011A + n) = screen_x(1);
    x = enemy_page(n) << 8 | enemy_x(n);
    set_word(0x00ED, x);
    set_word(0x0E50 + 2 * n, x - scroll_x);
    sound_0 = 10;
    if (power_up_kind == 3) {
        V(0x0110 + n) = 11;
        sound_0 = 0;
    } else if (power_up_kind >= 2) {
        V(0x07AF) = 0x23;                       /* a star */
        music = 13;
    } else if (!power_up) {
        power_up = 1;
        player_changes(c, 9);
    } else if (power_up == 1) {
        c->X = slot;
        power_up = 2;
        call_far(c, ROM(LoadBackdropAndPlayerPalette));
        player_changes(c, 12);
    }
}

/* ---------------------------------------------------------------- hitting a block */

/* Position in the list of bricks and question blocks with something inside, or -1. */
static int block_contents(u32 block)
{
    u32 list = lost_levels ? AT_SMBLL_BrickQBlockMetatiles : AT_SMB1_BlockBumpedChk_Limit;
    for (int k = lost_levels ? 20 : 13; k >= 0; k--)
        if (rom8(list + k) == block) return k;
    return -1;
}

static void place_block_at_player(u32 x)
{
    u32 at = (object_page(0) << 8 | object_x(0)) + 8;
    block_x(x) = V(0x0E16) = at & 0xF0;
    block_page(x) = V(0x03EC + x) = V(0x0E17) = (u8)(at >> 8);
    object_y_high(x + BLOCK_OBJECT) = object_y_high(0);
}

static void release_contents(u32 x, u32 block)
{
    enum { FLOWER_OR_MUSHROOM, COIN, STAR, EXTRA_LIFE, POISON, CLIMBS };
    static const u8 smb1[] = {FLOWER_OR_MUSHROOM, COIN, COIN, EXTRA_LIFE, FLOWER_OR_MUSHROOM, CLIMBS, STAR, COIN,
                              EXTRA_LIFE};
    static const u8 smbll[] = {FLOWER_OR_MUSHROOM, POISON, COIN, COIN, EXTRA_LIFE, POISON, FLOWER_OR_MUSHROOM,
                               FLOWER_OR_MUSHROOM, POISON, CLIMBS, STAR, COIN, EXTRA_LIFE, CLIMBS, STAR};
    int k = block_contents(block);
    u32 what, entry;
    if (k < 0) return;
    /* Bricks come twice in the list, once for each colour. */
    if (lost_levels) { if (k >= 13) k -= 6; } else if (k >= 9) k -= 5;
    entry = ROM(BumpBlock_Ptrs) + 2 * (u32)k;
    scratch(4) = rom8(entry);
    scratch(5) = rom8(entry + 1);
    what = lost_levels ? smbll[k] : smb1[k];
    switch (what) {
    case FLOWER_OR_MUSHROOM: power_up_from_block(x, 0); break;
    case COIN: coin_from_block(x); break;
    case CLIMBS: start_vine(9, next_block); break;
    default: power_up_from_block(x, what);      /* 2 star, 3 extra life, 4 poison */
    }
}

/* Taking a coin above overwrites $05, where the block's number is: such a block gives nothing. */
static void bounce_block(Cpu *c, u32 x)
{
    take_coin_above(c);
    sound_0 = 1;
    object_x_speed(x + BLOCK_OBJECT) = 0;
    object_y_force(x + BLOCK_OBJECT) = 0;
    object_y_speed(0) = 0;
    object_y_speed(x + BLOCK_OBJECT) = 0xFE;
    release_contents(x, scratch(5));
}

static void break_brick(Cpu *c, u32 x)
{
    u32 a = x + BLOCK_OBJECT, b = a + 2;        /* two pieces fly to each side */
    take_coin_above(c);
    block_redraw(x) = 1;
    if (!sound_3) sound_3 = 7;
    V(0x03F3 + x) = object_x(a);
    object_x_speed(a) = object_x_speed(b) = 0xF0;
    object_y_speed(a) = 0xFA;
    object_y_speed(b) = 0xFC;
    object_y_force(a) = object_y_force(b) = 0;
    object_page(b) = object_page(a);
    object_x(b) = object_x(a);
    object_y(b) = object_y(a) + 8;
    object_y_speed(0) = 0xFE;
    V(0x014A) = 5;                              /* 50 points */
    add_to_score();
}

/* The block at row $02 of column $06. */
static void hit_block(Cpu *c, u32 block)
{
    enum { MANY_COINS_1 = 0, MANY_COINS_2 = 1 };
    static const u8 many_coins[2][2] = {{0x5B, 0x60}, {0x54, 0x5A}};
    u32 x = next_block, at, was, after, lower;
    const u8 *many = many_coins[lost_levels];

    block_state(x) = player_small ? BOUNCES : BREAKS;
    c->X = x;
    call_near(c, ROM(DestroyBlockMetatile));
    x = next_block;
    block_row(x) = scratch(2);
    block_column(x) = scratch(6);
    at = word(0x06) + scratch(2);
    scratch(0) = (u8)(was = V(at));
    after = player_small ? was : 0;
    if (block_contents(was) >= 0) {
        block_state(x) = BOUNCES;
        after = lost_levels ? 0xFD : 0xFC;      /* used up */
        if (was == many[MANY_COINS_1] || was == many[MANY_COINS_2]) {   /* gives coins for some time */
            if (!V(0x06BC)) { V(0x07AD) = 11; V(0x06BC)++; }
            if (V(0x07AD)) after = was;
        }
    }
    block_after(x) = (u8)after;
    place_block_at_player(x);
    V(word(0x06) + scratch(2)) = lost_levels ? 0x2C : 0x27;     /* bumped: hurts enemies on it */
    V(0x078C) = FASTER(0x10, 0x0C);
    scratch(5) = (u8)block;
    lower = crouching || player_small;
    block_y(x) = (object_y(0) + rom8(ROM(PlayerHeadCollision_0244Table) + lower)) & 0xF0;
    if (block_state(x) == BOUNCES) bounce_block(c, x);
    else break_brick(c, x);
    next_block ^= 1;
}

/* ---------------------------------------------------------------- blocks on their way */

static void draw_block(u32 x)
{
    u32 s = V(0x0B51 + x), at;
    V(SPRITES + s) = screen_x(BLOCK_KIND);
    V(SPRITES + 1 + s) = screen_y(BLOCK_KIND);
    V(SPRITES + 2 + s) = block_after(x) == (lost_levels ? 0xFD : 0xFC) ? 0 : 2;
    V(SPRITES + 3 + s) = 0x2B;
    at = (block_page(x) << 8 | block_x(x)) - scroll_x;
    set_word(0x00E4, at);
    V(SPRITE_SIZES + s) = at & 0xFF00 ? 3 : 2;
}

static void draw_pieces(u32 x)
{
    u32 s = V(0x0B51 + x), y1 = screen_y(BLOCK_KIND), y2 = screen_y(BLOCK_KIND + 1), look, tile, from, t;
    int walks = player_action == WALKS_TO_CASTLE;
    u8 *sprite = &V(SPRITES + s);
    look = walks ? 0x2C : 0x2A;
    tile = walks ? 0x75 : 0x84;
    look |= frame << 4 & 0xC0;
    for (u32 k = 0; k < 16; k += 4) { sprite[2 + k] = (u8)tile; sprite[3 + k] = (u8)look; }
    sprite[1] = sprite[5] = y1 < OFF_SCREEN_Y ? (u8)y1 : OFF_SCREEN_Y;
    sprite[9] = sprite[13] = y2 < OFF_SCREEN_Y ? (u8)y2 : OFF_SCREEN_Y;

    /* The right pieces: as far to the other side of where the brick was.  The original keeps the
     * carries between the steps. */
    from = scratch(0) = V(0x03F3 + x) - left_edge_x;
    sprite[0] = screen_x(BLOCK_KIND);
    t = from - screen_x(BLOCK_KIND);
    t = (t & 255) + from + (from >= screen_x(BLOCK_KIND));
    sprite[4] = (u8)((t & 255) + 6 + (t >> 8));
    sprite[8] = screen_x(BLOCK_KIND + 1);
    t = from - screen_x(BLOCK_KIND + 1);
    t = (t & 255) + from + (from >= screen_x(BLOCK_KIND + 1));
    sprite[12] = (u8)((t & 255) + 6 + (t >> 8));

    if (hidden_parts(BLOCK_KIND) & 0x80) sprite[1] = sprite[5] = OFF_SCREEN_Y;
    if (hidden_parts(BLOCK_KIND)) V(SPRITE_SIZES + s) = V(SPRITE_SIZES + 8 + s) = 1;
    if (hidden_parts(BLOCK_KIND + 1)) V(SPRITE_SIZES + 4 + s) = V(SPRITE_SIZES + 12 + s) = 1;
}

static void block_falls(u32 object)
{
    scratch(0) = FASTER(0x50, 0x58);
    scratch(2) = rom8(ROM(ImposeGravityBlock_Temp02Table) + 1);
    move_by_gravity(object, 0);
}

static void find_block(u32 x)
{
    find_screen_position(x + BLOCK_OBJECT, BLOCK_KIND);
    scratch(0) = (u8)(slot + 2);
    find_screen_position(slot + 2 + BLOCK_OBJECT, BLOCK_KIND + 1);
    find_hidden_parts(x + BLOCK_OBJECT, BLOCK_KIND);
}

static void run_block(u32 x)
{
    u32 kind = block_state(x) & 15, object = x + BLOCK_OBJECT;
    if (!block_state(x)) return;
    block_falls(object);
    if (kind == 1) {
        find_block(x);
        draw_block(x);
        block_state(x) = 1;
        if ((block_y(x) & 15) >= 5) return;     /* still in the air */
        block_redraw(x) = 1;
        block_state(x) = 0;
        return;
    }
    move_sideways(object);
    block_falls(object + 2);
    move_sideways(object + 2);
    find_block(x);
    draw_pieces(x);
    if (!object_y_high(object)) return;
    if (object_y(object + 2) > OFF_SCREEN_Y) object_y(object + 2) = OFF_SCREEN_Y;
    if (object_y(object) >= OFF_SCREEN_Y) block_state(x) = 0;
}

/* ---------------------------------------------------------------- hammers */

static void hammer_hits_player(Cpu *c, u32 m)
{
    u32 object = m + MISC_OBJECT;
    if (!(frame & 1) || frozen || hidden_parts(MISC_KIND) || (lost_levels && hidden_parts(0))) return;
    if (!boxes_touch(0, 4 * m + 0x34)) {
        V(0x06BE + m) = 0;
        return;
    }
    if (V(0x06BE + m)) return;                  /* has hit already */
    V(0x06BE + m) = 1;
    object_x_speed(object) = (u8)-object_x_speed(object);
    if (!V(0x07AF)) injure_player(c);
}

void run_hammer(Cpu *c, u32 m)
{
    u32 object = m + MISC_OBJECT, state = misc_state(m) & 0x7F, by = thrower(m), x;
    if (!frozen) {
        if (state < 2) {                        /* flies */
            scratch(0) = FASTER(0x10, 0x23);
            scratch(1) = 15;
            scratch(2) = 4;
            move_by_gravity(object, 0);
            move_sideways(object);
            hammer_hits_player(c, m);
        } else {                                /* still in the hand */
            if (state == 2) {
                object_y_speed(object) = FASTER(0xFE, 0xFD);
                enemy_state(by) &= ~8;
                object_x_speed(object) = rom8(ROM(ProcHammerObj_Table) + (u8)(enemy_direction(by) - 1));
            }
            if (--misc_state(m) == 0x81) sound_0 = 0x37;
            x = (enemy_page(by) << 8 | enemy_x(by)) + (enemy_id(by) == BOWSER ? 8 : enemy_direction(by) == 2 ? 6 : 2);
            object_x(object) = (u8)x;
            object_page(object) = (u8)(x >> 8);
            object_y(object) = enemy_y(by) - 10;
            object_y_high(object) = 1;
        }
    }
    find_hidden_parts(object, MISC_KIND);
    find_screen_position(object, MISC_KIND);
    /* Its box is the one with the same number among 13 and up, but where it is looked at to cut it
     * off at the edge, that is the object with that number, too: a block. */
    make_box(m + 13, MISC_KIND);
    clip_box(m + 13);
    draw_hammer(m);
}

/* ---------------------------------------------------------------- vines */

#define vine_height          V(0x0399)
#define vine_parts           V(0x0398)
#define sky_area             V(0x0236)

/* From block `from`. */
void start_vine(u32 n, u32 from)
{
    u8 y = V(0x0244 + from);
    enemy_id(n) = VINE;
    enemy_active(n) = 1;
    enemy_page(n) = V(0x0085 + from);
    enemy_x(n) = V(0x0226 + from);
    enemy_y(n) = y ? y : 0xF0;
    if (!vine_parts) V(0x039D) = enemy_y(n);
    V(0x039A + vine_parts) = (u8)n;
    vine_parts++;
    sound_3 = 3;
}

static void run_vine(u32 n)
{
    enum { PROBE = 0x1B };
    if (n != 9) return;
    if (vine_height != (sky_area ? 0x60 : 0x90) && (EUROPE ? frame & 3 : frame & 1)) {
        enemy_y(9)--;
        vine_height++;
    }
    if (vine_height < 8) return;
    find_enemy_position(9);
    find_hidden_parts(10, 1);
    draw_vine(0);
    if ((hidden_parts(1) & 15) == 15) {
        erase_enemy(9);
        vine_parts = vine_height = 0;
    }
    /* The blocks that the player can climb. */
    if (!lost_levels && vine_height < 0x20) return;
    block_at(10, PROBE, 1);
    if (scratch(2) >= 0xD0 || (!sky_area && scratch(2) & 0x80)) return;
    for (int row = scratch(2); ; row -= 16) {
        u8 *block = &V(word(0x06) + row);
        if (*block) return;
        *block = tables->block.vine;
        if (!lost_levels || row & 0x80 || row <= 16) return;
    }
}

/* ---------------------------------------------------------------- springs, the flag of the pole */

static void run_spring(Cpu *c, u32 n)
{
#define spring_picture       V(0x070E)
#define spring_speed         V(0x06DB)
#define spring_timer         V(0x078E)
    find_hidden_parts(n + 1, 1);
    if (!frozen && spring_picture) {
        u32 k = spring_picture - 1;
        object_y(0) += k & 2 ? -2 : 2;
        enemy_y(n) = enemy_x_speed(n) + rom8(ROM(JumpspringHandler_SetY_EnemyYTable) + k);
        if (k >= 1 && (V(0x0A) & 0x80) && !(V(0x0D) & 0x80)) {          /* the button is pressed in time */
            int strong = lost_levels && (world == 11 || world == 1 || world == 2 || world == 6);
            spring_speed = strong ? FASTER(0xE0, 0xE1) : lost_levels ? 0xF4 : FASTER(0xF4, 0xF2);
        }
        if (k == 3) {
            object_y_speed(0) = spring_speed;
            if (EUROPE && lost_levels) V(0x0709) = 0x40;
            spring_picture = 0;
            sound_3 = 8;
        }
    }
    find_enemy_position(n);
    draw_enemy(c, n);
    erase_if_far(n);
    if (spring_picture && !spring_timer) {
        spring_timer = 4;
        spring_picture++;
    }
}

/* Returns a number that the original leaves in the X register; a caller uses it. */
static u32 run_flagpole(void)
{
    enum { ON_POLE = 4, SLOT = FASTER(5, 9) };
#define pole_height          V(0x010F)          /* where the player has caught it: 0 the best */
    slot = SLOT;
    if (enemy_id(SLOT) != FLAGPOLE) return SLOT;
    if (player_action == ON_POLE && player_state == 3) {
        if (enemy_y(SLOT) < 0xAA && object_y(0) < 0xA2) {
            u32 y = (enemy_y(SLOT) << 8 | enemy_y_part(SLOT)) + 0x1FF;
            u32 points_y = (V(0x010D) << 8 | V(0x010E)) - 0x1FF;       /* rise as the flag comes down */
            enemy_y_part(SLOT) = (u8)y;
            enemy_y(SLOT) = (u8)(y >> 8);
            V(0x010E) = (u8)points_y;
            V(0x010D) = (u8)(points_y >> 8);
        } else {
            if (lost_levels && pole_height == 5) {
                gain_life();
                sound_3 = 5;
            } else {
                V(0x0145 + rom8(ROM(FlagpoleRoutine_Index) + pole_height)) = rom8(ROM(FlagpoleRoutine_Table) + pole_height);
                add_to_score();
            }
            player_action = WALKS_TO_CASTLE;
            music = 12;
            V(0x02FD) = walk_direction & 2 ? 0x60 : 0x6E;
            V(0x03CC) = object_x(0);
            V(0x03CD) = object_page(0);
            V(0x03FA) = V(0x03FB) = FASTER(0x20, 0x18);
        }
    }
    find_hidden_parts(SLOT + 1, 1);
    find_enemy_position(SLOT);
    return draw_flagpole_flag(SLOT);
}

/* ================================================================ glue */

BOTH_GAMES(HandlePowerUpCollision, RTS, 1600)
{
    take_power_up(c, c->X);
    return DONE;
}

BOTH_GAMES(PowerUpObjHandler, RTS, 16700)
{
    run_power_up(c);
    c->X = slot;
    return DONE;
}

BOTH_GAMES(PlayerHeadCollision, RTS, 5800)
{
    hit_block(c, reg_a(c));
    return DONE;
}

BOTH_GAMES(InitBlock_XY_Pos, RTS, 380)
{
    place_block_at_player(c->X);
    return DONE;
}

BOTH_GAMES(BlockObjectsCore, RTS, 100)
{
    run_block(c->X);
    c->X = slot;
    return DONE;
}

BOTH_GAMES(ProcHammerObj, RTS, 7600)
{
    run_hammer(c, c->X);
    c->X = slot;
    return DONE;
}

BOTH_GAMES(Setup_Vine, RTS, 500)
{
    start_vine(c->X, c->Y);
    return DONE;
}

BOTH_GAMES(VineObjectHandler, RTS, 15300)
{
    run_vine(c->X);
    c->X = slot;
    return DONE;
}

BOTH_GAMES(JumpspringHandler, RTS, 14500)
{
    run_spring(c, c->X);
    c->X = slot;
    return DONE;
}

BOTH_GAMES(FlagpoleRoutine, RTS, 150)
{
    c->X = run_flagpole();
    return DONE;
}
