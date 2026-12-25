/* Super Mario World: the world map: the players' pictures, moving water and the map's own sprites. */
#include "smw_player.h"

#define map_player           word(0x0DD6)       /* who moves: 0 or 4 */
#define map_part(player)     V(0x1F11 + (player))                               /* 0: the big map, 1-6 the small ones */
#define map_x(offset)        word(0x1F17 + (offset))                            /* offset: player * 4 */
#define map_y(offset)        word(0x1F19 + (offset))
#define map_pose(player)     V(0x1F13 + 2 * (player))
#define map_state            V(0x13D9)          /* what happens on the map */
#define yoshi_colour(player) V(0x0DBA + (player))                               /* 0: no Yoshi */
#define lives(player)        V(0x0DB4 + (player))

/* The map's sprites: 16 slots, 0 to 2 for clouds and 13 to 15 for ghosts.  The code for sideways movement serves for
 * the other directions too, with a slot number that is 16 or 32 higher. */
#define map_sprite           V(0x0DDE)          /* the slot being worked on */
#define cloud_oam            V(0x0DDF)          /* next free entry of the sprite list for clouds */
#define order(k)             V(0x0DE0 + (k))    /* slots 0 to 4 from top to bottom */
#define kind(n)              V(0x0DE5 + (n))
#define step(n)              V(0x0DF5 + (n))    /* use depends on the kind */
#define misc_0E05(n)         V(0x0E05 + (n))
#define misc_0E15(n)         V(0x0E15 + (n))
#define timer(n)             V(0x0E25 + (n))
#define at_x(n)              (V(0x0E35 + (n)) | (u32)V(0x0E65 + (n)) << 8)
#define at_y(n)              at_x((n) + 16)
#define height(n)            V(0x0E55 + (n))
#define x_speed(n)           V(0x0E95 + (n))    /* pixels per frame * 16, signed */
#define y_speed(n)           V(0x0EA5 + (n))
#define z_speed(n)           V(0x0EB5 + (n))
#define fraction(n)          V(0x0EC5 + (n))
#define near_player          V(0x0EF7)          /* a sprite is where the player is */
enum { CLOUDS = 3, SORTED = 5, KINDS_DRAWN_LATE = 13 };

#define frame_offsets        (TABLE(OWSprCheckVisible_Temp00Table) + 10)        /* so that not all move alike */
#define own_oam              (TABLE(OWSprCheckVisible_Temp00Table) + 26)        /* entry of the sprite list * 4 */

static inline void set_at_x(u32 n, u32 x) { V(0x0E35 + n) = (u8)x; V(0x0E65 + n) = (u8)(x >> 8); }
static inline void set_at_y(u32 n, u32 y) { set_at_x(n + 16, y); }

/* ---------------------------------------------------------------- movement */

/* Sideways; n + 16: up and down, n + 32: height. */
static void move_axis(u32 n)
{
    u32 part = fraction(n) + ((u32)x_speed(n) << 4 & 0xff);
    fraction(n) = (u8)part;
    set_at_x(n, at_x(n) + (u32)((s8)x_speed(n) >> 4) + (part >> 8));
}
static void move(u32 n)
{
    move_axis(n + 32);
    if (height(n) & 0x80) height(n) = 0;
    move_axis(n + 16);
    move_axis(n);
}

/* Leaves the position on the screen in $00 (X) and $02 (Y). */
static void find_map_sprite(u32 n)
{
    set_word(0x02, at_y(n) - camera_y - height(n));
    set_word(0x00, at_x(n) - camera_x);
}

/* The speed swings between two limits.  way: which limit it goes to, + 2 for each pair of limits. */
static void swing(u32 n, u32 axis, u32 way)
{
    const u8 *change = TABLE(OWSprOscillateSpeed_0E95Table) + 6, *limit = change + 10;
    x_speed(n + axis) += change[way];
    if (x_speed(n + axis) == limit[way]) way ^= 1;
    step(n + axis) = (u8)way;
}
/* Only in some of the frames, by the count in $00. */
static void swing_sometimes(u32 n, u32 axis, u32 pair)
{
    const u8 *mask = TABLE(OWSprOscillateSpeed_0E95Table) - 4;
    u32 way = pair | step(n + axis);
    if (mask[way] & scratch(0)) step(n + axis) = (u8)way;
    else swing(n, axis, way);
}

/* Distances of the player from sprite n: leaves $00 and $02, and without signs $06 and $08.
 * Whether both are below 8. */
static int player_is_near(u32 n)
{
    u32 player = V(0x0DD6), dx = (at_x(n) + 8 - map_x(player)) & 0xffff, dy = (at_y(n) + 8 - map_y(player)) & 0xffff;
    set_word(0x00, dx);
    set_word(0x02, dy);
    dx = dx & 0x8000 ? 0x10000 - dx : dx;
    dy = dy & 0x8000 ? 0x10000 - dy : dy;
    set_word(0x06, dx);
    set_word(0x08, dy);
    return dx < 8 && dy < 8;
}

/* ---------------------------------------------------------------- drawing */

/* Puts a tile at $00, $02 into entry k (* 4) of the sprite list.  Returns the next free entry: they
 * are used from the last one on. */
static u32 map_tile(u32 k, u32 tile, u32 look, int big)
{
    V(0x0242 + k) = (u8)tile;
    V(0x0243 + k) = (u8)look;
    if (scratch(1)) return k;
    V(0x0240 + k) = scratch(0);
    if (scratch(3)) return k;
    V(0x0241 + k) = scratch(2);
    V(0x0430 + (k >> 2)) = big ? 2 : 0;
    return (k - 4) & 0xff;
}
static u32 own_tile(u32 n, u32 tile, u32 look) { return map_tile(own_oam[n], tile, look, 1); }

/* ---------------------------------------------------------------- what they do */

/* Kind 3, a fish that jumps out of the water where the player goes by. */
static void jumping_fish(u32 n)
{
    const u8 *start = TABLE(OWSpr_03_0E35Table), *splash = start + 12;
    if (!step(n)) {
        u32 place = (V(0x13C1) - 0x4E) & 0xff;          /* the kind of path the player is on */
        if (place >= 3) return;
        set_at_x(n, start[place] | (u32)start[place + 3] << 8);
        set_at_y(n, start[place + 6] | (u32)start[place + 9] << 8);
        u32 chance = frame + frame_offsets[n];
        step(n) = (chance & 1 ? 0x40 : 0) | 0x12;
        z_speed(n) = 0x24;
        sound_1 = 0x0E;
        timer(n) = 0x0F;
        return;
    }
    if (--z_speed(n) == 0xE4) timer(n) = 0x0F;
    move(n);
    if (!(height(n) | timer(n))) step(n) = 0;
    find_map_sprite(n);
    int falls = z_speed(n) >> 7;
    u32 k = own_tile(n, frame & (falls ? 0x10 : 8) ? 0x48 : 0x4A, falls ? step(n) ^ 0xC0 : step(n));
    set_word(0x02, word(0x02) + height(n) - 8);         /* on the water */
    if (!timer(n)) return;
    u32 tile = splash[timer(n) >> 2];
    k = map_tile(k, tile, 0x36, 0);
    set_word(0x00, word(0x00) + 8);
    map_tile(k, tile, 0x76, 0);
}

/* Kind 5. */
static void cloud(u32 n)
{
    x_speed(n) = 2;
    y_speed(n) = 0xFF;
    move(n);
    find_map_sprite(n);
    if (((word(0x00) + 0x20) & 0xffff) >= 0x140 || ((word(0x02) + 0x80) & 0xffff) >= 0x1A0) kind(n) = 0;
    cloud_oam = (u8)map_tile(cloud_oam, 0x44, 0x32, 1);
    set_word(0x00, word(0x00) + 16);
    cloud_oam = (u8)map_tile(cloud_oam, 0x44, 0x72, 1);
}

/* Kind 6, a plant that comes out of a pipe the player goes through. */
static void pipe_plant(u32 n)
{
    const u8 *seen = TABLE(OWInitPlayerTile_0EF5Table), *start = seen + 3, *mask = seen + 14, *stop = seen + 16;
    if (!step(n)) {
        u32 place = (V(0x13C1) - 0x49) & 0xff;
        if (place >= 3) return;
        V(0x0EF6) = (u8)place;
        if (V(0x0EF5) & seen[place]) return;
        set_at_x(n, start[place] | (u32)start[place + 3] << 8);
        set_at_y(n, start[place + 6] | (u32)start[place + 9] << 8);
        step(n) = 2;
        x_speed(n) = 0xF0;
        timer(n) = 0;
    }
    find_map_sprite(n);
    u32 now = scratch(0) & 0;
    if (!timer(n)) {
        misc_0E05(n)++;
        move_axis(n);
        now = step(n);
        if ((V(0x0E35 + n) & 15) == stop[now]) {
            step(n)--;
            x_speed(n) = 4;
            timer(n) = 0x60;
        }
    }
    own_tile(n, 0x6A, mask[now] & misc_0E05(n) ? 0x22 : 0x62);
    if (player_is_near(n)) near_player = (u8)n | 0x80;
}

/* Kind 7, smoke from a chimney. */
static void smoke(u32 n)
{
    const u8 *places = TABLE(OWSpr_07_0E35Table), *move_x = places + 8, *move_y = places + 24;
    u32 part = map_part(V(0x0DD6) >> 2), puff, k = own_oam[n], up = 0, count = frame;
    set_at_x(n, rom_word(places, 2 * part));
    set_at_y(n, rom_word(places + 4, 2 * part));
    if (!(frame & 15)) step(n) = step(n) + 1 < 12 ? step(n) + 1 : 0;
    puff = step(n);
    for (int left = 3; left--; ) {
        find_map_sprite(n);
        u32 y = scratch(2) + ((up + move_y[puff]) & 0xff);
        scratch(2) = (u8)y;
        if (!(y >> 8)) scratch(3)--;
        set_word(0x00, word(0x00) + move_x[puff]);
        if ((puff += 12) >= 16) up = (up - 12) & 0xff;
        puff &= 15;
        count += 10;
        k = map_tile(k, count & 0x20 ? 0x5F : 0x28, 0x30, 0);
    }
    scratch(4) = 0;
    scratch(6) = (u8)count;
    scratch(7) = (u8)up;
}

/* Kind 8, the name over the valley: a row of four tiles. */
static void sign(u32 n)
{
    u32 k = own_oam[n], look = (frame >> 1 & 6) | 0x30;
    find_map_sprite(n);
    for (u32 tile = 0x6F; tile > 0x6B; tile--) {
        k = map_tile(k, tile, look, 0);
        /* The high byte stays: the part left of the screen's edge would show at its right end. */
        scratch(0) -= 8;
    }
    scratch(4) = 0;
    scratch(5) = 0x6B;
}

/* Kind 9, something that swings from side to side. */
static void swinging(u32 n)
{
    move(n);
    find_map_sprite(n);
    own_tile(n, 0x68, x_speed(n) & 0x80 ? 0 : 0x40);
    if (++misc_0E15(n) & 1) return;
    swing(n, 16, misc_0E05(n) | 2);
    swing(n, 0, step(n));
}

/* Kind 10, a ghost. */
static void ghost(u32 n)
{
    move(n);
    find_map_sprite(n);
    if (map_part(V(0x0DB3))) {                          /* the small maps are in another place */
        const u8 *there = TABLE(InitOWSprites_0DE8Table) + 0x27;
        if (n == 15 && !(V(0x1F07) & 0x12)) scratch(3) = (u8)n;         /* hides it */
        set_word(0x00, word(0x00) + rom_word(there, 2 * n));
        set_word(0x02, word(0x02) + rom_word(there + 6, 2 * n));
    }
    own_tile(n, 0x60, x_speed(n) & 0x80 ? 0x34 : 0x44);
    scratch(0) = timer(n)++;
    swing_sometimes(n, 32, 8);
    swing_sometimes(n, 16, 6);
    swing_sometimes(n, 0, 4);
}

/* Whether sprites with these bits don't show on this part of the map (bit 7: the big map). */
static int is_hidden(u32 mask)
{
    scratch(0) = (u8)mask;
    last_y = V(0x1DE8);
    if (map_state == 10 && last_y != 1) return 1;       /* between two parts */
    last_y = map_part(V(0x0DD6) >> 2);
    return (TABLE(OWSprCheckVisibleMask_Table)[last_y] & mask) != 0;
}

static void run_map_sprite(u32 n)
{
    u32 to, what = kind(n);
    map_sprite = (u8)n;
    if (is_hidden(rom8(AT_SMW_OWSpr_00 + what))) return;
    to = smw_table_entry(AT_SMW_RunOWSprite_Ptrs, what);
    scratch(3) = (u8)last_y;
    switch (what) {
    case 0: break;
    case 3: jumping_fish(n); break;
    case 5: cloud(n); break;
    case 6: pipe_plant(n); break;
    case 7: smoke(n); break;
    case 8: sign(n); break;
    case 9: swinging(n); break;
    case 10: ghost(n); break;
    default: sprite_code(to, n);                        /* 1, 2 and 4 are not used in the game */
    }
}

/* In the valley, lightning: every now and then colours change for some frames. */
static void lightning(void)
{
    u32 colour = V(0x1FFB), at = V(0x0681);
    if (is_hidden(0xF7)) return;
    if (!colour) {
        if (!(frame & 1) || --V(0x1FFC)) return;
        u32 by = TABLE(ProcessOWSprites)[frame >> 1] & 7;               /* its own code as random numbers */
        V(0x1FFC) = TABLE(SprA0_UpdateBGFlash_1FFCTable)[by];
        V(0x1FFB) = (u8)(colour = TABLE(SprA0_UpdateBGFlash_1FFBTable)[by]);
        V(0x1FFD) = 8;
        sound_4 = 0x18;
    }
    if (--V(0x1FFD) & 0x80) {
        V(0x1FFB)--;
        V(0x1FFD) = 4;
    }
    V(0x0682 + at) = 2;                                 /* a list of colours to put up: how many, from which on */
    V(0x0683 + at) = 0x47;
    set_word(0x0684 + at, word(0x0753 + (2 * colour & 0xff)));
    V(0x0686 + at) = 0;
    V(0x0681) = (u8)(at + 4);
}

static void run_map_sprites(void)
{
    u32 n, k, i;
    lightning();
    for (n = CLOUDS; n--; ) {                           /* a cloud that has left comes back somewhere else */
        if (kind(n)) continue;
        kind(n) = 5;
        k = (frame + frame_offsets[n]) & 7;
        height(n) = TABLE(ProcessOWSprites_0E55Table)[k];
        set_at_x(n, camera_x + rom_word(TABLE(ProcessOWSprites_0E35Table), 2 * k));
        set_at_y(n, camera_y + rom_word(TABLE(ProcessOWSprites_0E45Table), 2 * k));
    }
    for (k = 0; k < SORTED; k++) order(k) = (u8)k;
    for (i = SORTED - 1; i; i--)
        for (k = i; k; k--) {
            u32 a = order(i), b = order(k - 1);
            set_word(0x02, at_y(a));
            if ((at_y(b) - at_y(a)) & 0x8000) { order(k - 1) = (u8)a; order(i) = (u8)b; }
        }
    scratch(0) = scratch(1) = 1;
    cloud_oam = 0x30;
    near_player = 0;
    for (n = 16; n--; ) {
        if (n < KINDS_DRAWN_LATE && timer(n)) timer(n)--;
        run_map_sprite(n < SORTED ? order(n) : n);
    }
}

/* ---------------------------------------------------------------- the players */

/* Two tiles over the head of a player who has lost the last life. */
static void draw_halo(u32 who, u32 k)
{
    u32 x = V(0x8A), y = V(0x8B) - 7;
    if (!(lives(who) & 0x80)) return;
    V(0x02B4 + k) = (u8)x;
    V(0x02B8 + k) = (u8)(x + 8);
    V(0x02B5 + k) = V(0x02B9 + k) = (u8)y;
    V(0x02B6 + k) = V(0x02BA + k) = 0x7C;
    V(0x02B7 + k) = 0x20;
    V(0x02BB + k) = 0x60;
}

static u32 other_pose(void) { return TABLE(OWPlayerAltPose)[frame >> 2 & 3]; }

/* Player who (0, 1), tiles from entry k (* 4) of the sprite list on, at $8A, $8B.  The look has the player's palette. */
static void draw_on_foot(u32 who, u32 k, u32 look)
{
    u32 pose = word(0x1F13 + 2 * who) << 4 & 0xffff, at = (pose + (frame & 0x18)) & 0xffff;
    set_word(0x00, pose);
    if (lives(look >> 9 & 1) & 0x80) at = pose;
    else if (!k && word(0x13D9) == 11) at = other_pose();
    for (V(0x8C) = 3; !(V(0x8C) & 0x80); k += 4, at += 2) {
        V(0x029C + k) = V(0x8A);
        V(0x029D + k) = V(0x8B);
        set_word(0x029E + k, rom_word(TABLE(OWPlayerTileOffsets), at) + look);
        V(0x8A) += 8;
        if (--V(0x8C) & 1) {
            V(0x8A) = V(0x06);
            V(0x8B) += 8;
        }
    }
}

static void draw_on_yoshi(u32 who, u32 k, u32 look)
{
    u32 pose = word(0x1F13 + 2 * who) << 4 & 0xffff, at = (pose + 2 * (frame & 8)) & 0xffff, colour = yoshi_colour(who);
    set_word(0x0E, colour);
    set_word(0x00, pose);
    if (!k && word(0x13D9) == 11) at = other_pose();
    for (V(0x8C) = 7; !(V(0x8C) & 0x80); k += 4, at += 2, V(0x8C)--) {
        u32 tile = rom_word(TABLE(OWSpriteTileWords), at);
        V(0x029C + k) = (u8)(TABLE(OWSpriteTileX)[at / 2] + V(0x8A));
        V(0x029D + k) = (u8)(TABLE(OWSpriteTileY)[at / 2] + V(0x8B));
        if (tile == 0xFFFF) continue;
        if ((tile & 0x0F00) == 0x0200) {                                        /* a part of Yoshi */
            set_word(0x08, at);
            tile = (tile & 0xF0FF) | rom_word(TABLE(DrawOWPlayerOnYoshi_Table), colour - 4);
        } else tile += look;
        set_word(0x029E + k, tile);
    }
}

static void draw_map_player(u32 who, u32 k, u32 look)
{
    draw_halo(look >> 9 & 1, k);
    if (yoshi_colour(who)) draw_on_yoshi(who, k, look);
    else draw_on_foot(who, k, look);
    memset(&V(0x0447 + k / 4), 0, 8);                                           /* small tiles */
}

/* Where to draw a player at $00, $01: a bit higher on land than in the water or on a ladder. */
static void set_map_position(u32 x, u32 y, u32 who)
{
    u32 pose = map_pose(who);
    if (!(pose == 0x12 || (pose >= 7 && pose < 0x0F))) y -= 5;
    V(0x8C) = 3;
    V(0x06) = V(0x8A) = (u8)x;
    V(0x07) = V(0x8B) = (u8)y;
}

/* Position on the screen into words at `to` and `to` + 8, 240 for Y if it is not on it. */
static void find_map_player(u32 offset, u32 to)
{
    u32 x = (map_x(offset) - camera_x) & 0xffff, y = (map_y(offset) - camera_y) & 0xffff;
    if (x < 0x100) {
        set_word(to, x);
        set_word(to + 8, x);
    }
    if (x >= 0x100 || y >= 0x100) y = 0xF0;
    set_word(to + 2, y);
    set_word(to + 10, y);
}

static void draw_map_players(void)
{
    u32 offset = map_player, who = offset >> 2 & 1, look = ((offset << 8 | offset >> 8) & 0xffff) >> 1, part;
    find_map_player(offset, 0x00);
    find_map_player(offset ^ 4, 0x04);
    V(0x00) -= 8;
    V(0x01) = V(0x02) - 9;
    V(0x02) = V(0x04) - 8;
    V(0x03) = V(0x06) - 9;
    set_map_position(V(0x00), V(0x01), who);
    set_word(0x04, look);
    draw_map_player(who, 0, look);
    /* The other one, if there is one and in the same part. */
    V(0x8C) = 3;
    part = map_part(0);
    if (map_state == 10) part ^= 1;
    if (part != map_part(1)) return;
    set_map_position(V(0x02), V(0x03), who ^ 1);
    if (!V(0x0DB2) || word(0x0C) >= 0xF0 || word(0x0E) >= 0xF0) return;
    look ^= 0x200;
    set_word(0x04, look);
    draw_map_player(who ^ 1, 0x20, look);
}

/* The player in the frame at the top of the screen, which is drawn like in a level, and the 16 tiles behind. */
static void draw_player_in_frame(void)
{
    set_player_x(camera_x + 0x1E);
    set_player_y(camera_y + 6);
    player_x_speed = 8;
    smw_choose_player_pose();
    V(0x13F9) = 3;
    smw_draw_player();
    V(0x0D84) = 6;
    if (V(0x1496)) V(0x1496)--;
    if (V(0x14A2)) V(0x14A2)--;
    for (u32 k = 0; k < 16; k++) {
        V(0x0200 + 4 * k) = (u8)(0x18 + 8 * (k & 3));
        V(0x0201 + 4 * k) = (u8)(7 + 8 * (k >> 2));
        V(0x0202 + 4 * k) = 0x7E;
        V(0x0203 + 4 * k) = 0x36;
        V(0x0420 + k) = 0;
    }
    scratch(0) = 0x18;
    scratch(1) = 0x27;
}

/* ---------------------------------------------------------------- moving tiles */

#define TILES 0x0AF6                            /* 4 tiles of moving water, then 8 with several pictures */

/* Turns two rows of 16 bytes by one word to the right. */
static void turn_rows(u32 at)
{
    for (int row = 0; row < 2; row++, at += 16) {
        u32 last = word(at + 14);
        memmove(&V(at + 2), &V(at), 14);
        set_word(at, last);
        set_word(0x00, last);
        set_word(0x02, last);
    }
}

static void move_map_tiles(void)
{
    u32 k, i;
    if (!(frame & 7)) {
        for (k = 0; k < 32; k++) {
            u32 row = V(TILES + k);
            V(TILES + k) = (u8)(k & 8 ? row >> 1 | row << 7 : row << 1 | row >> 7);
        }
        turn_rows(TILES + 0x20);
        for (k = 0; k < 32; k++) V(TILES + 0x40 + k) = (u8)(V(TILES + 0x40 + k) << 1 | V(TILES + 0x40 + k) >> 7);
        turn_rows(TILES + 0x40);
    }
    for (k = 0; k < 8; k++) {                   /* the first two change every 16 frames, the others every 8 */
        u32 which = k < 2 ? (frame & 0x70) >> 3 : (frame & 0x38) >> 2;
        u32 from = rom_word(TABLE(OWAnimateTileBuffer_Temp00Table), which + 16 * k);
        u8 *to = &V(TILES + 0x60 + 32 * k);
        memcpy(to, wram + from, 16);
        for (i = 0; i < 8; i++) {               /* three bits per pixel */
            to[16 + 2 * i] = wram[from + 16 + i];
            to[17 + 2 * i] = 0;
        }
        set_word(0x00, from);
    }
    scratch(2) = 0x7E;
    set_word(0x07, 0);
    set_word(0x09, 0);
    set_word(0x0B, 0x80);
    set_word(0x0D, 0x160);
}

/* ---------------------------------------------------------------- loading */

enum { EVENTS = 0x6F, BLOCKS = 0xC700 };        /* the map's blocks, from $7EC700 on: one byte each */

/* Returns the time without that of the events. */
static u32 load_map(void)
{
    u32 k, levels = 1, b, time = 1507622;
    tileset = TABLE(OWSwitch_05_TilesetTable)[map_part(V(0x0DD6) >> 2)];
    V(0x192B) = 0x11;
    V(0x1925) = 7;
    layer_flags = 3;
    memset(wram + 0x1C700, 0, 0x3600);
    for (k = 0; k < 0x200; k++) set_word(0x0FBE + 2 * k, 0xD000 + 8 * k);       /* what blocks look like */
    memcpy(&V(BLOCKS), cart_table(0x2BF7DF), 0x800);
    /* Numbers the levels, whose blocks are $56 to $80, and notes the directions in which one can leave them. */
    memset(&V(0xCF00), 0, 0x800);
    memset(&V(0xD700), 0, 0x800);
    for (k = 0; k < 0x800; k++) {
        b = V(BLOCKS + k);
        if (b < 0x56 || b > 0x80) continue;
        V(0xCF00 + k) = (u8)levels;
        V(0xD700 + k) = TABLE(OWIndexLevelTiles_Table)[levels++];
    }
    set_word(0x00, levels);
    set_word(0x04, BLOCKS);
    V(0x06) = 0x7E;
    set_word(0x0A, 0xD700);
    V(0x0C) = 0x7E;
    set_word(0x0D, 0xCF00);
    /* What has happened on the map so far changes blocks. */
    for (k = 0; k < EVENTS; k++) {
        V(0x0F) = (u8)k;
        if (!(V(0x1F02 + (k >> 3)) & TABLE(OWApplyEventMap16IfSet_Table_2)[k & 7])) continue;
        call_near(&cpu, AT_SMW_OWApplyEventMap16IfSet);
        time -= 368;
    }
    V(0x0F) = EVENTS;
    return time;
}

/* The map's two layers are packed in the cartridge: a count - 1 with bit 7 for a run of one byte, without it for
 * that many different bytes.  This one fills every second byte from $7F4000 + `to` on, up to `end`.
 * Returns the time it takes. */
static u32 unpack_map_half(Cpu *c, u32 from, u32 end)
{
    u32 to = c->X, at = c->Y, time = 0, v = 0;
    do {
        u32 count = rom8(from + at);
        at = (at + 1) & 0xffff;
        if (count & 0x80) {
            count &= 0x7F;
            v = rom8(from + at);
            for (u32 k = 0; k <= count; k++, to = (to + 2) & 0xffff) wram[(0x14000 + to) & 0x1ffff] = (u8)v;
            time += 148 + 132 + 122 * (count + 1) + 6 * count;
        } else {
            for (u32 k = 0; k <= count; k++, to = (to + 2) & 0xffff) {
                v = rom8(from + at);
                at = (at + 1) & 0xffff;
                wram[(0x14000 + to) & 0x1ffff] = (u8)v;
            }
            at = (at - 1) & 0xffff;
            time += 148 + 184 * (count + 1) + 6 * count + 24;
        }
        at = (at + 1) & 0xffff;
        time += 46 + 16 + 6;
    } while (to < end);
    scratch(3) = 0xFF;
    set_a(c, v);
    c->X = to;
    c->Y = at;
    c->Z = (to - end) & 0xffff;
    c->N = c->Z >> 15;
    c->CF = 1;
    return time - 6 + 42;
}

/* The same for the picture around the map: every byte from $7F0000 + `to` on, until the next two packed bytes are $FF. */
static u32 unpack_map_frame(Cpu *c, u32 from)
{
    u32 to = c->X, at = c->Y, time = 0;
    do {
        u32 count = rom8(from + at), v;
        at = (at + 1) & 0xffff;
        if (count & 0x80) {
            count &= 0x7F;
            v = rom8(from + at);
            at = (at + 1) & 0xffff;
            for (u32 k = 0; k <= count; k++, to = (to + 1) & 0xffff) wram[0x10000 + to] = (u8)v;
            time += 140 + 6 + 112 + 108 * (count + 1) + 6 * count + 14;
        } else {
            for (u32 k = 0; k <= count; k++, to = (to + 1) & 0xffff) {
                wram[0x10000 + to] = rom8(from + at);
                at = (at + 1) & 0xffff;
            }
            time += 140 + 170 * (count + 1) + 6 * count + 24;
        }
        time += 78 + 40 + 6;
    } while (rom8(from + at) != 0xFF || rom8(from + ((at + 1) & 0xffff)) != 0xFF);
    scratch(5) = 0xFF;
    c->A = 0xFFFF;
    c->X = to;
    c->Y = at;
    c->Z = 0;
    c->N = 0;
    c->CF = 1;
    return time - 6 + 42;
}

static int in_cartridge(u32 a) { return (a & 0x8000) && (a & 0x7fffff) < 0x500000; }

/* ================================================================ glue */
ROUTINE(SMW_OWDecodeRLE, RTS, 0)
{
    u32 from = word(0x00) | (u32)V(0x02) << 16, end = word(0x0E);
    if (!in_cartridge(from + c->Y) || end > 0x8000 || c->X > 0x8000) return GENERATED;
    spend_time(c, unpack_map_half(c, from, end));
    c->mx = 2;
    return DONE;
}
ROUTINE(SMW_OWDecodeRLEUntilFFFF, RTS, 0)
{
    u32 from = word(0x02) | (u32)V(0x04) << 16;
    if (!in_cartridge(from + c->Y) || (c->mx & 1)) return GENERATED;
    spend_time(c, unpack_map_frame(c, from));
    c->mx = 0;
    return DONE;
}
ROUTINE(SMW_LoadOverworldMap, RTL, 0) { spend_time(c, load_map()); c->mx = 3; return DONE; }
ROUTINE(SMW_ProcessOWSprites, RTS, 47100) { run_map_sprites(); return DONE; }
ROUTINE(SMW_DrawOWPlayers, RTS, 6850) { draw_map_players(); return DONE; }
ROUTINE(SMW_OWDrawBorderPlayer, RTS, 13220) { draw_player_in_frame(); return DONE; }
ROUTINE(SMW_OWAnimateTileBuffer, RTS, 0) { move_map_tiles(); spend_time(c, frame & 7 ? 38310 : 62130); return DONE; }
