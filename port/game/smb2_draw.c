/* Super Mario Bros. 2: sprites. */
#include "smb2.h"

struct Left left;

/* Run a routine that is not rewritten, or not always, for object n. */
static void run(Cpu *c, u32 routine, u32 n, u32 a, void (*how)(Cpu *, u32))
{
    c->X = n;
    c->Y = left.y;
    c->CF = left.carry;
    set_a(c, a);
    how(c, routine);
    left.y = c->Y;
    left.carry = c->CF;
}
void smb2_call(Cpu *c, u32 routine, u32 n, u32 a) { run(c, routine, n, a, call_near); }
void smb2_call_far(Cpu *c, u32 routine, u32 n, u32 a) { run(c, routine, n, a, call_far); }

/* All 128 sprites go below the screen. */
static void hide_all_sprites(void)
{
    u8 *y = &sprite_y(0);
    for (u32 n = 0; n < 0x200; n += 16) {
        y[n] = OFF_SCREEN_Y;
        y[n + 4] = OFF_SCREEN_Y;
        y[n + 8] = OFF_SCREEN_Y;
        y[n + 12] = OFF_SCREEN_Y;
    }
    memset(&wram[SPRITE_SIZES], 0, 128);
}

/* The chip wants the size bits of four sprites in one byte. */
void smb2_pack_sprite_sizes(void)
{
    const u8 *size = &wram[SPRITE_SIZES];
    for (u32 n = 0; n < 32; n++, size += 4)
        V(SPRITE_BITS + n) = (u8)(size[3] << 6 | size[2] << 4 | size[1] << 2 | size[0]);
}

/* ---------------------------------------------------------------- objects */

static int pair_is_free(u32 s) { return sprite_y(s) == OFF_SCREEN_Y && sprite_y(s + 4) == OFF_SCREEN_Y; }

/* Each slot has two sprites of its own; which ones changes with every frame.  This finds two that are
 * not in use, first those of the empty slots, then any others.  The result is in $02F8 too. */
u32 smb2_find_free_sprites(void)
{
    const u8 *order = TABLE2(0xCC23, 0xCCED);
    int n = 8;
    u32 s;

    for (;;) {
        for (; n >= 0; n--) {
            if (object_state(n)) continue;
            s = table_word(order + 2 * ((n + turn) & 0xFF));
            if (pair_is_free(s)) goto found;
        }
        for (s = 0x90; s < 0x1A0; s += 8)
            if (pair_is_free(s)) goto found;
        s = table_word(order + 2 * ((n + turn) & 0xFF));
        if (pair_is_free(s)) goto found;
        n--;
    }
found:
    set_word(0x02F8, s);
    left.y = s & 0xFF;
    left.carry = 1;
    return s;
}

/* Where the next part of the object goes, and how. */
#define part_y               scratch(0)
#define part_x               scratch(1)
#define part_facing          scratch(2)         /* 1: mirrored */
#define part_look            scratch(3)
#define layout               scratch(5)         /* $40: two rows, $04: rows and columns */
#define kept_bits            scratch(8)
#define other_tiles          scratch(11)
#define flags_now            scratch(12)        /* $20: four narrow sprites */
#define outside              V(0x00ED)          /* bit 3: this column is left or right of the screen, bit 2: the next */
#define below                V(0x00EE)          /* vertically outside of the screen */
#define tile_attributes      V(0x0213)
#define tile_size            V(0x0218)
#define first_sprite         word(0x02F6)
#define next_sprite          word(0x02F8)
#define second_row           word(0x0700)
#define object_screen_x      V(0x0429)
#define object_screen_y      V(0x042C)
/* Europe looks at the whole height, to leave out sprites above and below the screen. */
#define wide_y               word(0x07A5)
#define hides_y              V(0x07A9)

static int is_far_away(void)
{
    u32 x = object_screen_x | (u32)V(0x021F) << 8;
    if (EUROPE) {
        hides_y = 0;
        if (((x + 0x80) & 0xFFFF) >= 0x200) { left.carry = 1; return 1; }
        hides_y = ((wide_y + 0x10) & 0xFFFF) >= 0x100;
        return 0;
    }
    set_word(0x0712, x);
    left.carry = x < 0x8000;
    return x >= 0x180 && x < 0xFF80;
}

/* Returns the carry of the last addition, which the original forgets to clear afterwards. */
static u32 go_down_a_row(void)
{
    u32 y = part_y + 0x10, carry = y >> 8;
    if (EUROPE) {
        V(0x07A5) = (u8)y;
        y = V(0x07A6) + carry;
        V(0x07A6) = (u8)y;
        carry = y >> 8;
    }
    part_y += 0x10;
    return carry;
}

static u32 attributes_now(u32 more)
{
    u32 a = (part_look & 3) << 1 | more;
    if (part_facing & 1) a |= 0x40;
    return a | tile_attributes;
}

/* Two narrow sprites side by side. */
static u32 draw_narrow_pair(u32 x)
{
    const u8 *tiles = TABLE2(0x9992, 0x9982) + x;
    u32 look, s = next_sprite, mirrored;

    tile_attributes |= part_look & 0xC0;
    look = V(0x0712) = (u8)attributes_now(0x20);
    mirrored = look >> 6 & 1;
    sprite_tile(s) = tiles[mirrored];
    sprite_tile(s + 4) = tiles[!mirrored];
    if (!EUROPE || !hides_y) sprite_y(s) = sprite_y(s + 4) = part_y;
    sprite_x(s) = part_x;
    sprite_x(s + 4) = part_x + 8 + go_down_a_row();
    sprite_look(s) = sprite_look(s + 4) = (u8)look;
    sprite_size(s) = (outside >> 3 & 1) | tile_size;
    sprite_size(s + 4) = (outside >> 2 & 1) | tile_size;
    smb2_find_free_sprites();
    if (!second_row) {
        set_word(0x0700, next_sprite);
        left.y = next_sprite >> 8;
    }
    return (x + 3) & 0xFF;
}

/* Kind $36, when it is on: eight pictures, the second half mirrored. */
static void turn_type_36(u32 n)
{
    if (object_type(n) != 0x36 || !object_own(n)) return;
    if (++V(0x079E) >= 14) V(0x079E) = 0;
    V(0x0712) = TABLE(Table_D000)[V(0x079E) >> 1];
    if (V(0x079E) >= 8) V(0x0713) |= 0x40;
}

/* One sprite, or a pair of narrow ones.  Returns which tile comes next. */
static u32 draw_tile(u32 n, u32 x)
{
    u32 s;
    if (is_far_away()) return x;
    if (flags_now & 0x20) return draw_narrow_pair(x);

    V(0x0712) = (other_tiles ? TABLE2(0x9992, 0x9982) : TABLE2(0x986F, 0x985F))[x];
    tile_attributes |= part_look & 0xC0;
    if (object_carried(n) && object_type(n) == 0x19) {
        object_look(n) &= 0xDF;
        part_look &= 0xDF;
    }
    tile_attributes |= (part_look & 0x20) ^ 0x20;
    V(0x0713) = (u8)attributes_now(0);
    turn_type_36(n);

    s = next_sprite;
    if (!EUROPE || !hides_y) sprite_y(s) = part_y;
    go_down_a_row();
    sprite_x(s) = part_x;
    sprite_tile(s) = V(0x0712);
    sprite_look(s) = V(0x0713);
    set_word(0x02F8, s + 4);
    sprite_size(s) = (outside >> 3 & 1) | tile_size;
    left.y = s >> 2 & 0xFF;
    left.carry = 0;
    return (x + 2) & 0xFF;
}

static void swap(u32 a, u32 b) { u8 v = V(a); V(a) = V(b); V(b) = v; }

/* Areas that go up and down are one screen wide: what leaves it at the right comes in at the left. */
static void draw_other_side(u32 n)
{
    u32 type = object_type(n), from = first_sprite, to;

    set_word(0x0700, next_sprite - 4);
    left.carry = 1;
    if (type == 0x0F || type == 0x10 || type == 0x1B || type == 0x20) return;
    left.y = from & 0xFF;
    left.carry = 0;
    if (sprite_x(from) < 0xF0) return;
    if (!(type == 0x2A && from == 0x20) && !(object_carried(n) && V(0x04BE) < 0x19)) smb2_find_free_sprites();
    for (u32 row = 0; ; row++) {
        to = next_sprite;
        memcpy(&sprite_x(to), &sprite_x(from), 4);
        sprite_size(from) = tile_size | 1;
        sprite_size(to) = (tile_size | 1) - 1;
        if (row || !(layout & 0x40)) break;
        smb2_find_free_sprites();
        from = second_row;
    }
    left.y = from >> 2 & 0xFF;
    left.carry = 0;
}

static void draw_last_pair(u32 n, u32 x)
{
    u32 s;
    draw_tile(n, x);
    s = first_sprite;
    left.carry = layout >= 0x40;
    if (layout == 0x40 && (part_look & 0x80)) {             /* upside down: change the rows */
        u32 other = flags_now & 0x20 ? second_row : s + 4, narrow = flags_now & 0x20;
        swap(SPRITES + 1 + s, SPRITES + 1 + other);
        if (narrow) swap(SPRITES + 5 + s, SPRITES + 5 + other);
        if (EUROPE) {
            swap(SPRITE_SIZES + (s >> 2), SPRITE_SIZES + (other >> 2));
            if (narrow) swap(SPRITE_SIZES + 1 + (s >> 2), SPRITE_SIZES + 1 + (other >> 2));
            left.carry = 0;
        }
        left.y = (EUROPE ? s >> 2 : s) & 0xFF;
    }
    if (object_look(n) & 0x10) {                            /* the right half is the left one mirrored */
        u32 look = ((part_look << 1 | tile_attributes) & 0x3F) | 0x20;
        sprite_look(s) = (u8)look;
        sprite_look(s + 4) = (u8)(look | 0x40);
        left.y = s & 0xFF;
        left.carry = part_look >> 7;
    }
    if (!horizontal_area) draw_other_side(n);
}

static void next_column(void)
{
    part_x += 0x10;
    outside <<= 2;
}

static void start_at_top(void)
{
    part_y = object_screen_y;
    if (EUROPE) { V(0x07A5) = part_y; V(0x07A6) = V(0x07A4); }
}

static void draw_tile_pairs(u32 n, u32 x)
{
    x = draw_tile(n, x);
    if (layout & 4) {
        start_at_top();
        part_x = object_screen_x;
        outside = kept_bits;
        if (part_facing != 1) {
            if (!part_facing) part_x--;
            next_column();
        }
    }
    draw_last_pair(n, x);
}

/* Colours after a hit; a few kinds of object have a table of their own. */
static u32 flash(u32 n, u32 look)
{
    const u8 *own = TABLE(Table_91D0);
    kept_bits = (u8)look;
    for (int k = 5; k >= 0; k--)
        if (own[k] == object_type(n)) {
            V(0x0712) = TABLE(GetFlashPaletteOverride_0712Table)[V(0x0254)];
            tile_attributes = (tile_attributes & 0xF1) | V(0x0712);
            return look;
        }
    tile_attributes &= 0xF1;
    return (object_flashes(n) >> 1 & 3) | look;
}

/* The usual way to draw an object: one or two rows and columns, from two tables of tiles. */
void smb2_draw_object_tiles(u32 n, u32 tile)
{
    u32 type = object_type(n), look = object_look(n), x, now, attributes;

    scratch(15) = (u8)tile;
    if (below) return;
    other_tiles = object_flags(n) & 0x10;
    part_facing = !(look & 0x18) ? object_facing(n) : in_sub_area == 2 && type != 0x3D ? 1 : 2;
    layout = look & 0x44;
    start_at_top();
    set_word(0x0700, 0);
    part_x = object_screen_x + (outside ? 0 : object_shakes(n) >> 1 & 1);

    attributes = TABLE(ObjectAttributeA)[type];
    now = (attributes & 15) | V(0x0249) | (type == 0x17 ? 0x10 : 0);
    if (attributes & 0x40) now = (now & 0xF1) | V(0x0248);
    tile_attributes = (u8)now;
    tile_size = attributes >> 7 << 1;
    part_y += TABLE(ObjectAttributeB)[type];

    look &= 0xA0;
    left.y = object_flashes(n);
    if (left.y) look = flash(n, look);
    part_look = (u8)look;
    flags_now = object_flags(n);

    x = tile;
    if (object_step(n) & 8) {                               /* second picture */
        if (flags_now & 0x80) part_facing = 1;
        else x += !(layout & 0x40) ? 2 : flags_now & 0x20 ? 6 : 4;
    }
    set_word(0x02F8, first_sprite);
    if (!(layout & 0x40)) { draw_last_pair(n, (u8)x); return; }
    if (layout & 4) {
        kept_bits = outside;
        if (part_facing == 1) next_column();
    }
    draw_tile_pairs(n, (u8)x);
}

/* The kinds that have a routine of their own.  0 for all others. */
static u32 own_drawing(u32 type)
{
    switch (type) {
#define OWN(type, name) case type: return AT_SMB2_RenderType##name;
    OWN(0x00, 00) OWN(0x04, 04) OWN(0x08, 08) OWN(0x0A, 0A_0C) OWN(0x0B, 0A_0C) OWN(0x0C, 0A_0C) OWN(0x12, 12)
    OWN(0x1A, 1A) OWN(0x1C, 1C) OWN(0x1D, 1D) OWN(0x1F, 1F) OWN(0x21, 21) OWN(0x22, 22) OWN(0x26, 26)
    OWN(0x28, 28) OWN(0x2A, 2A) OWN(0x2C, 2C) OWN(0x2D, 2D) OWN(0x33, 33) OWN(0x38, 38) OWN(0x41, 41) OWN(0x43, 43)
#undef OWN
    }
    return 0;
}

void smb2_draw_object(Cpu *c, u32 n)
{
    u32 type = object_type(n), tile = TABLE(ObjAttr_993B)[type], own = own_drawing(type);

    left.y = type;
    left.carry = 1;
    if (tile == 0xFF) return;
    if (type == 0x41) set_word(0x02F8, first_sprite);
    if (own) {
        smb2_call(c, own, n, tile);
    } else {
        left.carry = type >= 0x38;
        smb2_draw_object_tiles(n, tile);
    }
}

/* ================================================================ glue */

ROUTINE(SMB2_HideAllSprites, RTL, 11000)
{
    hide_all_sprites();
    c->X = 0x80;
    c->CF = 1;
    return DONE;
}

ROUTINE(SMB2_BuildOAMHighTable, RTS, 9000)
{
    smb2_pack_sprite_sizes();
    return DONE;
}

/* Y and the carry before and after a routine. */
static void enter(const Cpu *c) { left.y = c->Y; left.carry = c->CF; }
static u32 leave(Cpu *c) { c->Y = left.y; c->CF = left.carry; c->X = slot; return DONE; }

ROUTINE(SMB2_FindFreeOAMPair, RTL, 800)
{
    smb2_find_free_sprites();
    c->mx = 3;
    return leave(c);
}

ROUTINE(SMB2_DrawObjectSpriteTile, RTS, 2100)
{
    u32 x;
    enter(c);
    x = draw_tile(slot, c->X);
    leave(c);
    c->X = x;
    return DONE;
}

ROUTINE(SMB2_RenderObjectTilePairs, RTS, 5000)
{
    enter(c);
    draw_tile_pairs(slot, c->X);
    return leave(c);
}

ROUTINE(SMB2_RenderObjectFinalPair, RTS, 2500)
{
    enter(c);
    draw_last_pair(slot, c->X);
    return leave(c);
}

ROUTINE(SMB2_RenderObjectTiles, RTS, 4300)
{
    u32 n = c->X;
    enter(c);
    smb2_draw_object_tiles(n, reg_a(c));
    leave(c);
    c->X = n;
    return DONE;
}

ROUTINE(SMB2_RenderObject, RTS, 5200)
{
    u32 n = c->X;
    smb2_draw_object(c, n);
    leave(c);
    c->X = n;
    return DONE;
}
