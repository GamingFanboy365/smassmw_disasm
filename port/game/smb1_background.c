/* Super Mario Bros. / The Lost Levels: the picture behind the level (the console's layer 2).
 *
 * It is built once, when an area loads, as a map of 16x16-pixel tiles.  A list per area says which
 * objects stand where: two bytes each, like the level itself.  Names such as hill or trunk are guesses
 * from the shape of the tile maps. */
#include "smb1.h"

/* The map: screens of 16x16 tiles.  A position is the screen in the high byte, then row and column. */
#define map(p)               V(0xD000 + (p))
#define BELOW                0x10
#define map_screen           word(0x0EC0)
#define list_place           word(0x02)

/* One object. */
struct Object {
    u32 kind, at, length;
};

/* One tile to the right, on the next screen where this one ends. */
static u32 to_right(u32 p)
{
    p++;
    return (p & 15 ? p : p + 0xF0) & 0xFFFF;
}

static void put_tiles(u32 p, u32 table, u32 width, u32 height)
{
    for (u32 row = 0; row < height; row++)
        for (u32 column = 0; column < width; column++)
            map(p + row * BELOW + column) = rom8(table + row * width + column);
}


/* ---------------------------------------------------------------- shapes from a list of tiles */

enum { END = 0xFF, NEXT_ROW = 0xFE };

static void put_shape(u32 p, u32 shape, int stop_below)
{
    u32 row = p, tile;
    while ((tile = rom8(shape++)) != END) {
        if (tile == NEXT_ROW) {
            p = row = (row + BELOW) & 0xFFFF;
            if (stop_below && (p & 0xF0) == 0xF0) break;
        } else {
            if (tile) map(p) = (u8)tile;
            p = to_right(p);
        }
    }
    set_word(0xE2, row);
}

static void shape_a(struct Object *o)
{
    u32 shapes = lost_levels ? AT_SMBLL_BGShapes_B46D : AT_SMB1_BGShapes_B323;
    put_shape(o->at, shapes + rom_word(ROM(BGObjShapeAOffsets) + o->kind * 2), 0);
}

static void shape_b_from(u32 p, u32 kind)
{
    u32 shapes = lost_levels ? AT_SMBLL_BGShapes_B52C : AT_SMB1_BGShapes_B3E2;
    put_shape(p, shapes + rom_word(ROM(BGObjShapeBOffsets) + kind * 2), 0);
}
static void shape_b(struct Object *o) { shape_b_from(o->at, o->kind); }
static void shape_b_lower(struct Object *o) { shape_b_from(o->at + BELOW, o->kind); }
static void shape_b_lower_right(struct Object *o) { shape_b_from(o->at + BELOW + 1, o->kind); }

static void shape_c(struct Object *o)
{
    u32 shapes = lost_levels ? AT_SMBLL_BGShapes_AE92 : AT_SMB1_BGShapes_AD48;
    put_shape(o->at, shapes + rom_word(ROM(BGObjShapeCOffsets) + o->kind * 2), 1);
}

/* Hills: where a slope runs over another one, a tile that shows both takes its place. */
static u32 merge(u32 tile, u32 old)
{
    if (!old) return tile;
    switch (tile) {
    case 0x03: return 0x36;
    case 0x04: return old == 0x12 ? 0x14 : 0x37;
    case 0x05: return old == 0x13 ? 0x15 : 0x38;
    case 0x07: return old == 0x16 ? 0x0E : old == 0x04 ? 0x70 : old == 0x0B ? 0x90 : 0x49;
    case 0x12: return old == 0x18 ? 0x02 : old == 0x06 || (EUROPE && old == 0x1A) ? 0x11 : old == 0x16 ? 0x01
                      : old == 0x05 ? 0x62 : 0x10;
    case 0x18: return old == 0x16 || old == 0x13 ? 0x1E : 0x1D;
    }
    return tile;
}

/* Every row begins one tile further left than the one above. */
static void hill(u32 p, u32 shape)
{
    u32 row = p, tile;
    shape += lost_levels ? AT_SMBLL_BGShapes_B2EF : AT_SMB1_BGShapes_B1A5;
    while ((tile = rom8(shape++)) != END) {
        if (tile != NEXT_ROW) {
            map(p) = (u8)merge(tile, map(p));
            p = to_right(p);
            continue;
        }
        p = (row + BELOW) & 0xFFFF;
        if (!(p & 0xF0)) break;
        p = (p - 1) & 0xFFFF;
        if ((p & 15) == 15) p = (p - 0xF0) & 0xFFFF;
        row = p;
    }
    set_word(0xE2, row);
}
static void big_hill(struct Object *o) { hill(o->at, 0); }
static void big_hill_lower(struct Object *o) { hill(o->at + BELOW, 0); }

static void small_hill(u32 at, u32 n) { hill(at, rom_word(ROM(BGObjFixedShapeOffsets) + 2 * n)); }
static void small_hill_0(struct Object *o) { small_hill(o->at + 0x02, 0); }
static void small_hill_1(struct Object *o) { small_hill(o->at + 0x12, 1); }
static void small_hill_2(struct Object *o) { small_hill(o->at + 0x01, 2); }
static void small_hill_3(struct Object *o) { small_hill(o->at + 0x11, 3); }
static void small_hill_4(struct Object *o) { small_hill(o->at + 0x20, 4); }
static void small_hill_5(struct Object *o) { small_hill(o->at + 0x01, 5); }
static void small_hill_6(struct Object *o) { small_hill(o->at + 0x12, 6); }

/* ---------------------------------------------------------------- blocks of tiles */

static void block_4x5(struct Object *o) { put_tiles(o->at + 0x20, ROM(BGObjBlock4x5), 4, 5); }
static void block_2x4(struct Object *o) { put_tiles(o->at + 0x20, ROM(BGObj_Block2x4At20_7ED020Table), 2, 4); }
static void block_2x3(struct Object *o) { put_tiles(o->at + 0x20, ROM(BGObj_Block2x3At20_7ED000Table), 2, 3); }
static void block_2x2_low(struct Object *o) { put_tiles(o->at + 0x30, ROM(BGObj_Block2x3At20_7ED000Table), 2, 2); }
static void block_4x4(struct Object *o) { put_tiles(o->at + 1, ROM(BGObjBlock4x4), 4, 4); }

static void block_2x2(struct Object *o)
{
    put_tiles(o->at, ROM(BGBlock2x2) + (((o->kind - 1) & 3) * 16 + o->length) * 4, 2, 2);
}

static void block_6x6(struct Object *o)
{
    u32 table = ROM(BGObjBlock6x6), p;
    if (!lost_levels) { put_tiles(o->at + 0x20, table, 6, 6); return; }
    for (u32 row = 0; row < 6; row++) {         /* may lie across two screens */
        p = o->at + row * BELOW;
        for (u32 column = 0; column < 6; column++, p = to_right(p)) map(p + 0x20) = rom8(table++);
    }
}

static void window(struct Object *o)
{
    u32 p = o->at + BELOW;
    map(p) = 0x67; map(p + 1) = 0x69;
    map(p + BELOW) = 0x68; map(p + BELOW + 1) = 0x6A;
}

static void two_tiles(struct Object *o) { map(o->at) = 0x1A; map(o->at + 1) = 0x1B; }

/* A strip of blocks of 2x2 tiles, with a set of blocks for each type of area. */
static void block_strip(struct Object *o)
{
    u32 bank = ROM(BGMetatileRunSetPtrs) & 0xFF0000, set = rom_word(ROM(BGMetatileRunSetPtrs) + area_type * 2);
    u32 p = o->at + 0x20 + (area_type < 2 ? BELOW : 0);
    set_word(0xD8, set);
    V(0xDA) = (u8)(bank >> 16);
    for (u32 n = 0; n <= o->length; n++, p += 2) put_tiles(p, bank + set + (o->kind - 0x10) * 4, 2, 2);
}

/* ---------------------------------------------------------------- columns */

static void column_of_5(struct Object *o) { put_tiles(o->at, ROM(BGObjColumn5Data) + o->length, 1, 5); }

/* Two tiles wide, down to the ground: a top, a middle part as often as it fits, a foot. */
static void column_to_ground(struct Object *o, u32 table)
{
    u32 p = o->at + 1;
    put_tiles(p, table, 2, 2);
    put_tiles(p + 0x20, table + 6, 2, 1);
    for (p += 0x30; (p & 0xFF) < 0xD0; p += 0x20) put_tiles(p, table + 4, 2, 2);
    put_tiles(p, table + 8, 2, 3);
}
static void column_a(struct Object *o) { column_to_ground(o, ROM(BGObjTallColumnData)); }
static void column_b(struct Object *o) { column_to_ground(o, ROM(BGObjTallColumnData) + 14); }

/* A trunk below a top; changes the leaves it runs through. */
static void trunk(struct Object *o, u32 side)
{
    u32 p = o->at, old;
    map(p) = rom8(ROM(BGObj_VColumnA_At0_7ED000Table) + side);
    for (u32 n = o->length > 1 ? o->length : 1; n; n--) {
        old = map(p += BELOW);
        map(p) = old == 0x0E ? 0x0D : old == 0x02 ? 0x0B : rom8(ROM(BGObj_VColumnA_At0_7ED000Table_2) + side);
    }
}
static void trunk_a(struct Object *o) { trunk(o, 0); }
static void trunk_b(struct Object *o) { trunk(o, 1); }

static void posts(struct Object *o, u32 side)
{
    for (u32 n = 0, p = o->at + 0x20 + side; n <= o->length; n++, p += 0x20) {
        map(p) = map(p) == (side ? 0x0B : 0x09) ? 0x0A : 0x04;
        map(p + BELOW) = 1;
    }
}
static void posts_left(struct Object *o) { posts(o, 0); }
static void posts_right(struct Object *o) { posts(o, 1); }

static void pillar(struct Object *o)
{
    u32 table = ROM(BGObj_FixedColumn2Wide_7ED020Table), p = o->at + 0x20;
    put_tiles(p, table, 2, 1);
    for (u32 n = 0; n < 6; n++) put_tiles(p += BELOW, table + 2, 2, 1);
    put_tiles(p + BELOW, table + 4, 2, 1);
    put_tiles(p + 2 * BELOW, table + 6, 3, 1);
}

/* Plain tree trunks, two tiles wide. */
static void wide_trunk(struct Object *o)
{
    s8 rows = (s8)o->length;
    u32 p = o->at + 0x20;
    do {
        map(p) = rom8(ROM(BGObj_Column2Wide_7ED020Table) + o->kind);
        map(p + 1) = rom8(ROM(BGObj_Column2Wide_7ED021Table) + o->kind);
        p += BELOW;
    } while (--rows >= 0);
}

/* The same with a top, which looks different in front of leaves. */
static void trunk_with_top(struct Object *o)
{
    int leaves = map(o->at + 0x20) == 0x0C;
    put_tiles(o->at + 0x10, ROM(BGObjCappedColumnData) + (leaves ? 0 : 8), 2, 4);
    o->length -= 3;
    o->at += 0x30;
    o->kind = 1;
    wide_trunk(o);
}

static void trunk_3_wide(struct Object *o)
{
    u32 table = ROM(BGObjColumn3WideData), p = o->at;
    s8 rows = (s8)o->length;
    do {
        if ((p & 0xF0) && map(p + 0x20) == 0x0C) {
            put_tiles(p + 0x20, table + 9, 3, 4);
            p += 0x20;
            rows--;
        } else {
            put_tiles(p + 0x20, table + (p & 0xF0 ? 0 : 6), 3, 1);
            put_tiles(p + 0x30, table + 3, 3, 1);
        }
        p += 0x20;
    } while (--rows >= 0);
}

/* ---------------------------------------------------------------- rows */

static void row_from_list(struct Object *o)
{
    u32 tiles = lost_levels ? AT_SMBLL_BGShapes_B5DE : AT_SMB1_BGShapes_B494, tile;
    tiles += rom_word(ROM(BGObj_RowStreamByLength_Index) + 2 * o->length);
    for (u32 p = o->at + BELOW; (tile = rom8(tiles++)) != END; p++) map(p) = (u8)tile;
}

/* Seven rows of bushes with a cap at both ends. */
static void bushes(struct Object *o)
{
    u32 p = o->at, last = p, n = o->length < 4 ? o->length : 4, crossed = word(0xE8) & 0xFF00;
    for (u32 column = 0; column <= o->length; column++) {
        u32 side = column & 1;
        map(p) = 9;
        map(p + 0x10) = map(p + 0x30) = map(p + 0x50) = (u8)(0x0E + side);
        map(p + 0x20) = map(p + 0x40) = (u8)(0x12 + side);
        last = p;
        p = to_right(p);
        if (p != last + 1) crossed++;
    }
    set_word(0xE8, crossed);
    V(0xE6) = 0xFF;
    V(0xE7) = 0;
    /* Right after a change of screens the original looks far behind these two tables. */
    if (p != last + 1) n |= p & 0xFF00;
    map(o->at - 1) = rom8(ROM(BGObjBandLeftCap) + n);
    map(o->at + (crossed ? 0xF0 : 0) + o->length + 1) = rom8(ROM(BGObjBandRightCap) + n);
}

static void clouds_from(struct Object *o)
{
    u32 tiles = ROM(BGObjRowSegmentData) + rom8(ROM(BGObjRowSegmentStart) + o->length);
    u32 count = rom8(ROM(BGObjRowSegmentCount) + o->length) + 1u;
    for (u32 p = o->at; count; count--, p = to_right(p)) map(p) = rom8(tiles++);
}
static void clouds(struct Object *o) { clouds_from(o); }
static void clouds_lower(struct Object *o) { o->at += BELOW; clouds_from(o); }
static void trunk_a_lower(struct Object *o) { o->at += BELOW; trunk_a(o); }
static void trunk_b_lower(struct Object *o) { o->at += BELOW; trunk_b(o); }

static void fence(struct Object *o)
{
    for (u32 n = 0, p = o->at + 0x20; n <= o->length; n++, p += 2) { map(p) = 0x09; map(p + 1) = 0x0B; }
}

static void roots(struct Object *o)
{
    u32 table = ROM(BGObj_Row3TallRun_7ED020Table), p = o->at;
    s8 rest = (s8)o->length;
    do {
        if (map(p + 0x20) == 0x1F) {            /* a trunk */
            put_tiles(p + 0x10, table + 3, 2, 4);
            p++;
            rest--;
        } else
            put_tiles(p + 0x20, table, 1, 3);
        p++;
    } while (--rest >= 0);
}

/* A row of treetops, four tiles high, in front of what is already there. */
static void treetops(struct Object *o)
{
    u32 p = o->at + BELOW, old;
    int behind;

    map(p + 0x30) = 0x4E;
    map(p) = map(p) ? 0x38 : 0x34;
    old = map(p + 0x10); map(p + 0x10) = old && old != 0x12 ? 0x44 : 0x40;
    old = map(p + 0x20); map(p + 0x20) = old && old != 0x12 ? 0x4D : 0x4C;
    p++;
    old = map(p);
    map(p) = !old || old == 0x12 ? 0x35 : old == 0x18 || old == 0x07 ? 0x36 : old == 0x17 ? 0x3D : 0x39;
    map(p + 0x10) = 0x41; map(p + 0x20) = 0x48; map(p + 0x30) = 0x4E;
    p++;

    for (u8 rest = (u8)(o->length - 1); rest; rest--) {
        behind = map(p) && map(p) != 0x18;
        map(p) = behind ? 0x3A : 0x36;        map(p + 1) = behind ? 0x39 : 0x35;
        map(p + 0x10) = 0x42;                 map(p + 0x11) = 0x41;
        map(p + 0x20) = 0x47;                 map(p + 0x21) = 0x48;
        map(p + 0x30) = map(p + 0x31) = 0x4E;
        p = to_right(p + 1);
    }

    behind = map(p) != 0;
    map(p) = behind ? 0x3A : 0x36;            map(p + 1) = behind ? 0x3B : 0x37;
    map(p + 0x10) = 0x42;                     map(p + 0x11) = behind ? 0x45 : 0x43;
    map(p + 0x20) = 0x47;                     map(p + 0x21) = behind ? 0x4A : 0x49;
    map(p + 0x30) = map(p + 0x31) = 0x4E;
}

/* ---------------------------------------------------------------- all objects */

/* As in the list BGObjHandlers.  Each area has its own set of up to 16 of these; the sets are
 * pieces of this list.  "right": the object's place is one tile further to the right. */
static const struct { void (*draw)(struct Object *); int right; } objects[] = {
    {column_b, 0}, {column_a, 0}, {column_of_5, 0}, {row_from_list, 0}, {0, 0},
    {shape_b, 0}, {shape_b, 1}, {shape_b_lower, 0}, {shape_b_lower_right, 0}, {shape_b, 0},
    {shape_b, 0}, {shape_b_lower_right, 0}, {shape_b, 1}, {shape_b, 0}, {block_2x3, 1},
    {block_2x3, 0}, {block_2x2_low, 1}, {block_2x2_low, 0}, {block_6x6, 0}, {block_2x2, 0}, {block_2x2, 0},
    {block_2x2, 0}, {big_hill, 0}, {big_hill, 1}, {big_hill_lower, 0}, {big_hill_lower, 1}, {small_hill_0, 0},
    {small_hill_1, 0}, {small_hill_2, 0}, {small_hill_3, 0}, {small_hill_4, 0}, {small_hill_5, 0},
    {small_hill_6, 0}, {treetops, 0},
    {fence, 0}, {posts_left, 0}, {posts_right, 0}, {shape_a, 0}, {shape_a, 1},
    {shape_a, 0}, {shape_a, 1}, {shape_a, 0}, {shape_a, 1}, {shape_a, 0},
    {shape_a, 1}, {shape_a, 0}, {shape_a, 1}, {shape_a, 0}, {shape_a, 1},
    {shape_a, 0}, {shape_a, 1}, {shape_a, 0}, {shape_a, 1}, {wide_trunk, 0}, {wide_trunk, 0},
    {trunk_3_wide, 0}, {roots, 0}, {trunk_with_top, 0}, {block_4x5, 0}, {block_2x4, 0}, {pillar, 0},
    {block_4x4, 0}, {window, 0}, {window, 1}, {two_tiles, 0}, {shape_c, 0}, {shape_c, 0},
    {shape_c, 0}, {shape_c, 0}, {shape_c, 0}, {shape_c, 0}, {shape_c, 0}, {shape_c, 0},
    {shape_c, 0}, {shape_c, 0}, {shape_c, 0}, {shape_c, 0}, {shape_c, 0}, {shape_c, 0},
    {shape_c, 0}, {shape_c, 0}, {trunk_a, 0}, {trunk_a, 1}, {trunk_a_lower, 0}, {trunk_a_lower, 1},
    {trunk_b, 0}, {trunk_b, 1}, {trunk_b_lower, 0}, {trunk_b_lower, 1}, {clouds, 0}, {clouds, 1},
    {clouds_lower, 0}, {clouds_lower, 1}, {bushes, 0},
};

static void draw_object(struct Object *o)
{
    u32 tables_of_areas = ROM(BGObjHandlerTables), set = rom_word(tables_of_areas + word(0xDB) * 2);
    u32 n = (set - (ROM(BGObjHandlers) & 0xFFFF)) / 2 + o->kind;
    if (n >= sizeof objects / sizeof *objects || !objects[n].draw) return;      /* no list has one */
    o->at = (o->at + (u32)objects[n].right) & 0xFFFF;
    objects[n].draw(o);
    set_word(0x06, tables_of_areas >> 16);
}

/* ---------------------------------------------------------------- whole backgrounds */

/* The same column of tiles on all screens from top to bottom. */
static void fill(u32 p, u32 tile)
{
    for (u32 screen = 0; screen < (lost_levels ? 16 : 15); screen++) map(screen * 0x100 + p) = (u8)tile;
}

static void area_below(struct Object *o)
{
    for (u32 n = 0; n < 16; n++) {
        fill(0xD0 + n, rom8(ROM(BGSpecialObj_03_Table) + o->length));
        fill(0xE0 + n, rom8(ROM(BGSpecialObj_03_Table_2) + o->length));
    }
    fill(0xF0, 0x50);
    fill(0xF1, 0);
}

static void two_top_rows(struct Object *o __attribute__((unused)))
{
    for (u32 p = 0; p < 0x20; p++) fill(p, area_type == 2 ? 0 : 0x5F);
}

static void checkered(struct Object *o __attribute__((unused)))
{
    for (u32 p = 0; p < 0x800; p += 0x20)
        for (u32 n = 0; n < 16; n += 2) put_tiles(p + n, ROM(BGSpecialObj_06_7ED000Table), 2, 2);
}

static void three_top_rows(struct Object *o __attribute__((unused)))
{
    for (u32 p = 0; p < 0x30; p++) fill(p, p < 0x20 ? 2 : 1);
}

static void water(struct Object *o __attribute__((unused)))
{
    for (u32 p = 0x80; p < 0x1000; p += 0x100)
        for (u32 n = 0; n < 0x70; n++) map(p + n) = n >= 0x10 ? 9 : n & 1 ? 4 : 3;
}

static void set_look(struct Object *o) { V(0x0EDC) = (u8)o->length; }

static void forest(struct Object *o __attribute__((unused)))
{
    for (u32 p = 0xA0; p < 0x6A0; p += 0x100)
        for (u32 n = 0; n < 16; n++) {
            map(p + n) = rom8(ROM(BGSpecialObj0ARow) + n);
            for (u32 row = 0x10; row < 0x60; row += 0x10) map(p + n + row) = (u8)((row & 0x10 ? 0x0C : 0x10) + (n & 1));
        }
}

static void three_low_rows(struct Object *o __attribute__((unused)))
{
    for (u32 n = 0; n < 0x30; n++) fill(0xD0 + n, rom8(ROM(BGSpecialObj0CColumns) + n));
}

static void next_screen(struct Object *o __attribute__((unused))) { set_word(0x0EC0, map_screen + 1); }

/* 1 and 2 set up a gradient of colors, 4 and 11 load other graphics.  That is the hardware's
 * business and stays with the generated code. */
static void (*const specials[13])(struct Object *) = {
    [0] = next_screen, [3] = area_below, [5] = two_top_rows, [6] = checkered, [7] = three_top_rows, [8] = water,
    [9] = set_look, [10] = forest, [12] = three_low_rows,
};

/* ---------------------------------------------------------------- the list */

/* Draws the objects on the list.  Stops early at one for the hardware and returns 0. */
static int draw_objects(void)
{
    u32 list = lost_levels ? AT_SMBLL_BGObjList0E : AT_SMB1_BGObjList00;
    for (;;) {
        u32 data = rom_word(list + list_place), place = (data & 0xE000) >> 8 | (data >> 9 & 0x0E);
        struct Object o = {.kind = data >> 4 & 0x3F, .length = data & 15};
        set_word(0x02, list_place + 2);
        set_word(0x04, data);
        set_word(0xED, place);
        set_word(0xEF, o.kind);
        set_word(0xF1, o.length);
        if ((place & 0xF0) == 0xE0) {           /* below the picture: concerns all of it */
            if (o.kind == 0x3F) break;
            if (o.kind >= 13 || !specials[o.kind]) return 0;
            specials[o.kind](&o);
            continue;
        }
        o.at = ((map_screen << 8 | map_screen >> 8) + place) & 0xFFFF;
        if (o.kind < 0x10) draw_object(&o); else block_strip(&o);
        set_word(0xEB, o.at);
    }
    set_word(0x0EC0, map_screen + 2);
    set_word(0xD000 + ((map_screen << 8 | map_screen >> 8) & 0xFFFF), 0xFFFF);
    return 1;
}

/* Each tile of the map is 2x2 of the video chip's tiles.  Ends where the list ended. */
static void expand_map(void)
{
    enum { TILEMAP = 0x2000, ROW = 0x40 };
    u32 set = rom_word(ROM(BGMetatileSetIndex) + (word(0xDB) * 2 & 0xFFFF));
    u32 tiles = rom_word(ROM(BGMetatileSetPtrs) + set * 2), bank = ROM(BGMetatileSetPtrs) & 0xFF0000;
    u32 to = 0, last = lost_levels ? 0x1200 : 0x1000;

    set_word(0x00, tiles);
    set_word(0x02, bank >> 16);
    for (u32 p = 0; p < last; p++) {
        set_word(0xE4, to);
        if (word(0xD000 + p) == 0xFFFF) break;
        for (u32 n = 0; n < 4; n++) {
            u32 a = bank + tiles + map(p) * 8u + n * 2;
            V(TILEMAP + to + (n & 1) * 2 + (n >> 1) * ROW) = rom8(a);
            V(TILEMAP + to + (n & 1) * 2 + (n >> 1) * ROW + 1) = rom8(a + 1);
        }
        to += (p & 15) == 15 ? 4 + ROW : 4;
    }
}

/* ================================================================ glue */

/* The rest of the list, or the next object for the hardware; after that it goes on here. */
static u32 go_on(Cpu *c, u32 list_code, u32 special_code)
{
    if (draw_objects()) {
        expand_map();
        c->mx = 3;                              /* and takes the caller's data bank back */
        c->DB = (u32)wram[c->S + 1] << 16;
        c->S++;
        if (lost_levels) V(0xDB) = V(0x0F35);
        return DONE;
    }
    wram[c->S] = (u8)((list_code - 1) >> 8);
    wram[c->S - 1] = (u8)(list_code - 1);
    c->S -= 2;
    c->mx = 0;
    return special_code;
}

BOTH_GAMES(DecodeBackgroundObject, RTL, 1765000)
{
    return go_on(c, ROM(DecodeBackgroundObject), ROM(RunBGSpecialObject));
}

BOTH_GAMES(BuildAreaBackground, RTL, lost_levels ? 134000 : 89000)
{
    if (lost_levels) {
        call_far(c, AT_SMBLL_SetAreaStyle0F26);
        V(0x0F35) = V(0xDB);
        if (V(0xDB) == 0x23 && V(0x43) == 0x0C) V(0xDB) = 0x47;
    }
    V(0x0EDC) = 0;
    memset(&map(0), 0, lost_levels ? 0x1300 : 0x0D00);
    set_word(0x0EC0, 0);
    if (V(0x0E65)) set_word(0xDB, V(0x0E65));
    set_word(0x02, rom_word(ROM(BGObjListOffsets) + V(0xDB) * 2));
    wram[c->S--] = (u8)(c->DB >> 16);
    c->DB = ROM(DecodeBackgroundObject) & 0xFF0000;
    return go_on(c, ROM(DecodeBackgroundObject), ROM(RunBGSpecialObject));
}
