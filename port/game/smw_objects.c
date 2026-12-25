/* Super Mario World: building a level.  Its data is a list of objects of three bytes, which are drawn one after the
 * other as blocks: 16 x 27 to a screen, halves of the numbers at $7EC800 and $7FC800.  The most common
 * objects are here; for the others the original's code is called.
 *
 * The times are the original's to the cycle, because they decide in which frame the level begins. */
#include "smw.h"

#define object_position      V(0x57)            /* row * 16 + column, in the screen's upper or lower half */
#define object_size          V(0x59)            /* use depends on the object: often height * 16 + width, less 1 */
#define object_number        V(0x5A)
#define object_data          (word(0x65) | (u32)V(0x67) << 16)
#define object_byte(k)       V(0x0A + (k))
#define low_blocks           word(0x6B)         /* of the screen half; bank $7E at $6D, $7F for the high halves at $6E */
#define object_screen        V(0x1928)
#define pen_screen           V(0x1BA1)
#define left_edge            0x04               /* pointer that the next row begins with */

/* What draws an object: where in the screen half, and the time so far. */
struct Pen { u32 at, time; };

/* ---------------------------------------------------------------- drawing */

static void set_blocks(u32 to)
{
    set_word(0x6B, to);
    set_word(0x6E, to);
}

static u8 *under(const struct Pen *p) { return &V(low_blocks + p->at); }

/* Draws a block. */
static void put(struct Pen *p, u32 block)
{
    u32 to = low_blocks + p->at;
    wram[to] = (u8)block;
    wram[(to + 0x10000) & 0x1ffff] = (u8)(block >> 8);
    p->time += 200;
}

static void step_right(struct Pen *p)
{
    p->time += 108;
    if (++p->at & 15) return;
    set_blocks(low_blocks + 0x1B0);                                             /* the next screen */
    pen_screen++;
    p->at = object_position & 0xF0;
    p->time += 284;
}

static void draw(struct Pen *p, u32 block)
{
    put(p, block);
    step_right(p);
    p->time += 46;
}

static void step_down(struct Pen *p)
{
    u32 to = object_position + 0x10;
    object_position = (u8)to;
    p->at = to & 0xff;
    p->time += 202;
    if (to < 0x100) return;
    set_blocks(low_blocks + 0x100);
    V(0x05) = V(0x6C);
    p->time += 106;
}

static void begin_rows(struct Pen *p)
{
    set_word(left_edge, low_blocks);
    p->time += 184;
}

static void next_row(struct Pen *p)
{
    set_blocks(word(left_edge));
    pen_screen = object_screen;
    p->time += 296;
    step_down(p);
}

/* ---------------------------------------------------------------- objects */

static u32 width(void) { return object_size & 15; }
static u32 height(void) { return object_size >> 4; }

/* Whether the player has already taken the thing at this place. */
static int is_taken(struct Pen *p)
{
    u32 set = V(0x13BE), from = 0x19F8 + (TABLE(ExtObj_PlaceSingleTile_Temp08Table)[set] | TABLE(ExtObj_PlaceSingleTile_Temp09Table)[set] << 8);
    u32 place = (pen_screen << 2 & 0xff) | (object_byte(0) & 0x10 ? 2 : 0) | (p->at & 8 ? 1 : 0);
    set_word(0x08, from);
    scratch(0x0E) = (u8)place;
    scratch(0x0F) = V(from + place) & TABLE(ExtObj_PlaceSingleTile_Table)[p->at & 7];
    p->time += 760 + (object_byte(0) & 0x10 ? 64 : 6) + (p->at & 8 ? 64 : 6) + (((from & 0xff) + place) >> 8) * 6;
    return scratch(0x0F) != 0;
}

/* Objects 1 to 14: a rectangle of one kind of block. */
static void rectangle(struct Pen *p, u32 kind)
{
    u32 block = TABLE(ObjFillRectangle_TileLoop_Temp0CTable)[kind], x, y;
    scratch(0) = (u8)width();
    scratch(1) = 0xFF;
    begin_rows(p);
    p->time += 240;
    for (y = height() + 1; y--; ) {
        for (x = width() + 1; x--; ) {
            p->time += 116;
            if (kind == 4 && is_taken(p)) {
                step_right(p);
                p->time += 70;
                continue;
            }
            p->time += 126 + (kind < 7 ? 6 : 152);
            scratch(0x0C) = (u8)block;
            draw(p, block | (kind >= 7 ? 0x100 : 0));
        }
        next_row(p);
        p->time += 120;
    }
    scratch(2) = (u8)width();
}

/* A row of one block, and below it rows of another one. */
static void ground_of(struct Pen *p, u32 top, u32 body, u32 columns, u32 rows, u32 tile_time, u32 row_time)
{
    u32 x, y;
    begin_rows(p);
    for (x = columns; x--; ) draw(p, top);
    next_row(p);
    for (y = rows - 1; y--; next_row(p))
        for (x = columns; x--; ) draw(p, body);
    p->time += rows * (columns * tile_time + row_time) + 60;
}

static void ground(struct Pen *p, u32 top, u32 body, u32 tile_time, u32 row_time)
{
    ground_of(p, top, body, width() + 1, height() + 1, tile_time, row_time);
}

/* Objects 24 to 27 and 34 to 47. */
static void ground_by_table(struct Pen *p, u32 kind)
{
    ground(p, TABLE(ObjFillTopAndBody_Table)[kind - 23], TABLE(ObjFillTopAndBody_NextRow_Table)[kind - 23], 100, 102);
    p->time += 274;
    scratch(0) = scratch(2) = (u8)width();
    scratch(1) = 0xFF;
}

/* Object 20: the usual ground. */
static void grass(struct Pen *p)
{
    ground(p, 0x100, 0x03F, 68, 78);
    p->time += 206;
    scratch(0) = (u8)width();
    scratch(2) = 0xFF;
}

/* Object 61 of the ghost houses' tileset: the same of two other blocks. */
static void boards(struct Pen *p)
{
    ground(p, 0x15D, 0x153, 52, 78);
    p->time += 216;
    scratch(0) = (u8)width();
    scratch(1) = 0xFF;
}

/* Objects 53 and 54 of that tileset: a rectangle of one block from a table; the second one is of the blocks from 256 on. */
static void plain_rectangle(struct Pen *p, u32 kind)
{
    u32 block = TABLE(ObjFillRectTileECC6_Table)[kind] | (kind == 1 ? 0x100 : 0), x, y;
    begin_rows(p);
    p->time += 216;
    for (y = height() + 1; y--; ) {
        for (x = width() + 1; x--; ) {
            put(p, block);
            step_right(p);
            p->time += 32 + (kind == 1 ? 152 : 6) + 40 + 46 + 38 + 24 + 16 + 6;
        }
        next_row(p);
        p->time += 24 + 24 + 38 + 16;
    }
    p->time += 42 - 6;
    scratch(0) = scratch(2) = (u8)width();
    scratch(1) = 0xFF;
}

/* Object 33: the same, three rows high and up to 256 blocks long. */
static void long_grass(struct Pen *p)
{
    ground_of(p, 0x100, 0x03F, object_size + 1, 3, 68, 78);
    p->time += 150;
    scratch(0) = object_size;
    scratch(2) = 0xFF;
}

/* Extended objects 130 and 131: a picture of blocks from a table, the bushes.  Block 37 of the table leaves what is there;
 * blocks from 84 on join what is there, if that is not block 37: one of two other blocks instead. */
static void picture(struct Pen *p, const u8 *blocks, u32 columns, u32 rows)
{
    enum { NOTHING = 0x25, JOINS = 0x54, EDGE = 0x49 };
    u32 x, y;
    begin_rows(p);
    p->time += 120;
    for (y = 0; y < rows; y++) {
        p->time += 48;
        for (x = 0; x < columns; x++) {
            u32 block = *blocks++;
            u8 *there = under(p);
            there[0x10000] = 0;
            p->time += 152 + 40 + 46 + 24 + 32 + 52 + 16 + 6;
            if (block == NOTHING) p->time += 24;
            else {
                p->time += 6 + 32 + 6;
                if (block >= JOINS) {
                    p->time += 32 + 48 + 32;
                    if (*there != NOTHING) {
                        p->time += 32 + 38;
                        block += *there == EDGE ? 1 : 2;
                        if (*there != EDGE) p->time += 38 - 6;
                    }
                } else if (block >= EDGE) p->time += 32;
                *there = (u8)block;
                p->time += 24 + 24 + 48;
            }
            scratch(0x0F) = (u8)block;
            step_right(p);
        }
        next_row(p);
        p->time += 38 + 16;
    }
    p->time += 42 - 6;
    scratch(0) = (u8)(columns - 1);
    scratch(1) = scratch(2) = 0xFF;
}

/* What is already there changes the end of a ledge: a block of the list `there` becomes the one from `instead`. */
static int blend(struct Pen *p, const u8 *there, const u8 *instead, int count, u32 block, u32 *result)
{
    u32 old = *under(p);
    scratch(0x0C) = (u8)block;
    p->time += 112;
    while (count--) {
        p->time += 56;
        if (there[count] == old) {
            *result = instead[count] | 0x100;
            p->time += 264;
            return 1;
        }
        p->time += count ? 36 : 30;
    }
    p->time += 114;
    *result = block;
    return 0;
}

/* Object 19: the side of a ledge, or a wall, in 15 kinds. */
static void ledge_side(struct Pen *p, u32 kind)
{
    u32 block = TABLE(Obj_13_Table)[kind] | (kind >= 3 ? 0x100 : 0), old = *under(p), y = height();
    p->time += 354 + (kind < 3 ? 6 + 38 : kind < 9 ? 152 + 70 : kind < 11 ? 152 + 144 : 152 + 96) + (kind < 9 || kind >= 11 ? 32 : 0)
               + (kind == 2 ? 48 : 0) + (y ? 0 : 6);
    const u8 *there = TABLE(Obj_13_BlendTopTile_Limit), *instead = TABLE(Obj_13_BlendTopTile_Table);
    if (kind != 2 && (kind < 9 || kind >= 11)) {
        u32 low = block & 0xff;
        scratch(0x0B) = (u8)kind;
        if (!blend(p, there, instead, 18, low, &block)) {
            if (old != 0x25 && (low == 1 || low == 3 || low == 0x45 || low == 0x48)) block = ++scratch(0x0C);
            p->time += old == 0x25 ? 38 : low == 1 ? 132 : low == 3 ? 164 : low == 0x45 ? 196 : low == 0x48 ? 222 : 190;
            block |= kind >= 3 ? 0x100 : 0;
        }
    }
    put(p, block);
    step_down(p);
    for (const u8 *body = TABLE(Obj_13_Table_2); y--; body = TABLE(Obj_13_Table_3)) {
        int by_itself = kind == 2 || (kind >= 3 && kind < 7) || kind >= 9;
        u32 high = (kind >= 3 && kind < 7) || kind >= 9 ? 0x100 : 0;
        block = body[kind];
        p->time += (kind >= 9 ? 38 + 152 : kind >= 7 ? 70 : kind < 3 ? 102 : 96 + 152) + 140 + (!y == (body == TABLE(Obj_13_Table_2)) ? 6 : 0);
        p->time += kind < 3 ? 38 + 32 + (kind == 2 ? 48 : 0) : kind < 7 ? 70 + 42 : kind < 9 ? 96 + 32 : 102 + 42;
        if (!by_itself) {
            scratch(0x0B) = (u8)kind;
            blend(p, TABLE(Obj_13_BlendBodyTile_Limit), TABLE(Obj_13_BlendBodyTile_Table), 30, block, &block);
        }
        put(p, block | high);
        step_down(p);
    }
    scratch(0) = 0xFF;
    p->time += kind < 11 ? 80 : 114;
    if (kind >= 11) put(p, TABLE(Obj_13_Table_4)[kind] | 0x100);
}

/* Object 63: a row with ends of its own. */
static void row_with_ends(struct Pen *p)
{
    u32 kind = height(), x = width() ? width() : 0x100;
    p->time += 328 + x * 100 - 46;
    draw(p, TABLE(Obj_3F_Table)[kind]);
    while (--x) draw(p, TABLE(Obj_3F_RowLoop_Table)[kind]);
    put(p, TABLE(Obj_3F_RowLoop_Table_2)[kind]);
    scratch(0) = 0;
}

/* The objects of the underground. */
static void cave_rows(struct Pen *p, u32 rows, u32 block)
{
    while (rows--) {
        for (u32 x = width() + 1; x--; ) draw(p, block);
        next_row(p);
        p->time += (width() + 1) * 52 + 78;
    }
}
/* Object 63 there: rock. */
static void rock(struct Pen *p)
{
    begin_rows(p);
    cave_rows(p, height() + 1, 0x165);
    p->time += 192 + 36;
    scratch(0) = 0xFF;
    scratch(1) = (u8)width();
}
/* Object 61: rock with its lower edge. */
static void rock_above(struct Pen *p)
{
    begin_rows(p);
    cave_rows(p, height(), 0x165);
    for (u32 x = width() + 1; x--; ) draw(p, 0x14E);
    p->time += 232 + (width() + 1) * 52 + 60 + (height() ? -6 : 6);
    scratch(0) = 0;
    scratch(1) = (u8)width();
}
/* Object 62: a side of the rock, with a corner below. */
static void rock_side(struct Pen *p)
{
    u32 kind = width();
    for (u32 y = height(); y--; step_down(p)) put(p, TABLE(ObjTS3_3E_Table)[kind] | 0x100);
    draw(p, TABLE(ObjTS3_3E_Table_2)[kind] | 0x100);
    p->time += 222 + height() * 100 + (height() ? -6 : 6) + 82;
    scratch(0) = 0;
}
/* Object 54: a rectangle with borders. */
static void framed_rectangle(struct Pen *p, const u8 *left, const u8 *middle, const u8 *right)
{
    u32 row = 0, y = height();
    begin_rows(p);
    for (;;) {
        draw(p, left[row] | 0x100);
        for (u32 x = width() ? width() : 0x100; --x; ) draw(p, middle[row] | 0x100);
        put(p, right[row] | 0x100);
        next_row(p);
        p->time += 112 + (width() ? width() : 0x100) * 100 - 46 + 40 + 70;
        if (!y--) break;
        row = y ? 1 : 2;
        p->time += y ? 46 : 56;
    }
    p->time += 208 + 48;
    scratch(0) = (u8)width();
    scratch(1) = 0xFF;
    scratch(2) = 0;
}

/* Draws an object that is written here: 1, else 0.  X: its number - 1. */
static int draw_object(struct Pen *p, u32 routine, u32 kind)
{
    p->at = object_position;
    switch (routine) {
    case AT_SMW_ObjFillRectangle: rectangle(p, kind); return 1;
    case AT_SMW_ObjFillTopAndBody: ground_by_table(p, kind); return 1;
    case AT_SMW_Obj_14: grass(p); return 1;
    case AT_SMW_Obj_21: long_grass(p); return 1;
    case AT_SMW_ObjTS4_3D: boards(p); return 1;
    case AT_SMW_ObjTS4_35: p->time += 58; plain_rectangle(p, (kind - 0x34) & 0xff); return 1;
    case AT_SMW_ExtObj_82: picture(p, TABLE(ExtObj_82_Table), 9, 5); return 1;
    case AT_SMW_ExtObj_83: picture(p, TABLE(ExtObj_83_Table), 6, 4); return 1;
    case AT_SMW_Obj_13: ledge_side(p, width()); return 1;
    case AT_SMW_Obj_3F: row_with_ends(p); return 1;
    case AT_SMW_ObjTS3_3F: rock(p); return 1;
    case AT_SMW_ObjTS3_3D: rock_above(p); return 1;
    case AT_SMW_ObjTS3_3E: rock_side(p); return 1;
    case AT_SMW_ObjTS3_36:
        framed_rectangle(p, TABLE(ObjTS3_36_RowLoop_Table), TABLE(ObjTS3_36_NextTile_Table), TABLE(ObjTS3_36_NextTile_Table_2));
        return 1;
    case AT_SMW_ObjTS1_3C:
        framed_rectangle(p, TABLE(ObjTS1_3C_RowLoop_Table), TABLE(ObjTS1_3C_NextTile_Table), TABLE(ObjTS1_3C_NextTile_Table_2));
        return 1;
    }
    return 0;
}

/* ---------------------------------------------------------------- the list */

/* In vertical levels, and for the second layer of some, X and Y change places. */
static u32 swap_position(void)
{
    u32 a = object_byte(0), b = object_byte(1);
    if (!object_number && object_size < 2) return 190;
    object_byte(0) = (u8)((a & 0xF0) | (b & 15));
    object_byte(1) = (u8)((b & 0xF0) | (a & 15));
    scratch(0) = a & 15;
    scratch(1) = b & 15;
    return object_number ? 438 : 488;
}

/* Finds the blocks of the object's screen.  The kind of level says how its screens lie in memory. */
static void find_screen(void)
{
    u32 kind = (V(0x1925) & 31) * 2, layer = V(0x1933), k;
    const u8 *lists = TABLE(ChangeMap16Tile_Layer1PtrTable) + 2 * layer, *high_lists = TABLE(ParseLevelObjects_Temp06Table) + 2 * layer;
    const u8 *low, *high;
    set_word(0x03, rom_word(lists, 0));
    set_word(0x06, rom_word(high_lists, 0));
    V(0x05) = V(0x08) = V(0x02) = V(0x0F) = 0x30;
    set_word(0x00, rom_word(cart_table(0x300000 | word(0x03)), kind));
    set_word(0x0D, rom_word(cart_table(0x300000 | word(0x06)), kind));
    low = cart_table(0x300000 | word(0x00));
    high = cart_table(0x300000 | word(0x0D));
    object_screen += object_byte(0) >> 7;                                       /* this object begins a new screen */
    pen_screen = object_screen;
    last_y = object_screen * 3 & 0xff;
    for (k = 0; k < 3; k++) {
        V(0x6B + k) = low[(last_y + k) & 0xff];
        V(0x6E + k) = high[(last_y + k) & 0xff];
    }
    last_y = (last_y + 2) & 0xff;
    if (object_byte(0) & 0x10) { V(0x6C)++; V(0x6F)++; }                        /* the lower half */
}

/* The routine for an object: by tileset, and then by number.  0: not a usual one. */
static u32 find_routine(void)
{
    u32 table, k;
    if (!object_number || tileset > 14) return 0;
    table = TABLE(RunStandardObject_Ptrs)[3 * tileset] | (u32)TABLE(RunStandardObject_Ptrs)[3 * tileset + 1] << 8 | 0x2C0000;
    table += 10;                                                                /* the table comes after a few instructions */
    k = 3 * (object_number - 1);
    scratch(3) = (u8)((table - 1) >> 8);
    scratch(4) = 0x2C;
    scratch(5) = (u8)last_y;
    set_word(0x00, rom8(table + k) | (u32)rom8(table + k + 1) << 8);
    scratch(2) = rom8(table + k + 2);
    return word(0x00) | (u32)scratch(2) << 16;
}

static u32 build_level(void)
{
    struct Pen p = {0, 0};
    for (;;) {
        const u8 *data = cart_table(object_data);
        u32 routine;
        object_byte(0) = data[0];
        object_byte(1) = data[1];
        object_size = data[2];
        set_word(0x65, word(0x65) + 3);
        object_number = object_byte(1) >> 4 | (object_byte(0) & 0x60) >> 1;
        p.time += V(0x1933) ? 728 : 720;
        p.time += (layer_flags >> (V(0x1933) ? 1 : 0)) & 1 ? 32 + swap_position() : 38;
        object_position = (u8)(object_byte(0) << 4 | (object_byte(1) & 15));
        find_screen();
        p.time += 1806 + (object_byte(0) & 0x10 ? 76 : 6);
        cpu.mx = 3;
        cpu.Y = last_y;
        routine = V(0x6D) == 0x7E && V(0x70) == 0x7F ? find_routine() : 0;
        if (routine && draw_object(&p, routine, object_number - 1)) p.time += 1702;
        else {
            p.time += object_number ? 52 : 70;
            call_near(&cpu, object_number ? AT_SMW_CallStandardObject : AT_SMW_CallExtendedObject);
        }
        p.time += 148;
        if (rom8(object_data) == 0xFF) break;
        p.time += 24;
    }
    return p.time + 48;
}

/* ================================================================ glue */
/* (In the original's loop this is entered again for every object.) */
ROUTINE(SMW_ParseLevelObjects, RTS, 0)
{
    spend_time(c, build_level());
    c->mx = 2;
    c->Y = 0;
    return DONE;
}

static u32 one_object(Cpu *c, u32 routine)
{
    struct Pen p = {0, 0};
    if (V(0x6D) != 0x7E || V(0x70) != 0x7F) return GENERATED;
    draw_object(&p, routine, c->X & 255);
    spend_time(c, p.time);
    return DONE;
}
ROUTINE(SMW_ObjFillRectangle, RTS, 0) { return one_object(c, AT_SMW_ObjFillRectangle); }
ROUTINE(SMW_ObjFillTopAndBody, RTS, 0) { return one_object(c, AT_SMW_ObjFillTopAndBody); }
ROUTINE(SMW_Obj_14, RTS, 0) { return one_object(c, AT_SMW_Obj_14); }
ROUTINE(SMW_Obj_21, RTS, 0) { return one_object(c, AT_SMW_Obj_21); }
ROUTINE(SMW_ExtObj_82, RTS, 0) { return one_object(c, AT_SMW_ExtObj_82); }
ROUTINE(SMW_ExtObj_83, RTS, 0) { return one_object(c, AT_SMW_ExtObj_83); }
ROUTINE(SMW_ObjTS4_3D, RTS, 0) { return one_object(c, AT_SMW_ObjTS4_3D); }
ROUTINE(SMW_ObjTS4_35, RTS, 0) { return one_object(c, AT_SMW_ObjTS4_35); }
ROUTINE(SMW_Obj_13, RTS, 0) { return one_object(c, AT_SMW_Obj_13); }
ROUTINE(SMW_Obj_3F, RTS, 0) { return one_object(c, AT_SMW_Obj_3F); }
ROUTINE(SMW_ObjTS3_3F, RTS, 0) { return one_object(c, AT_SMW_ObjTS3_3F); }
ROUTINE(SMW_ObjTS3_3D, RTS, 0) { return one_object(c, AT_SMW_ObjTS3_3D); }
ROUTINE(SMW_ObjTS3_3E, RTS, 0) { return one_object(c, AT_SMW_ObjTS3_3E); }
ROUTINE(SMW_ObjTS1_3C, RTS, 0) { return one_object(c, AT_SMW_ObjTS1_3C); }
ROUTINE(SMW_ObjTS3_36, RTS, 0) { return one_object(c, AT_SMW_ObjTS3_36); }
