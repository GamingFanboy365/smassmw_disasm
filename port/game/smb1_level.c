/* Super Mario Bros. / The Lost Levels: which level it is, and how it becomes columns of blocks.
 *
 * A level has a header of two bytes, then its objects in the order of their columns.  While the player
 * walks, the columns beyond the right edge of the screen are made one after another, in eight steps
 * of one frame each for two columns.  Each column starts with scenery and ground, then the objects
 * under way add their blocks (port/game/smb1_level_objects.c). */
#include "smb1.h"

#define area_number          V(0x0750)          /* bits 5-6 its kind, 0-4 which of the kind */
#define area_of_kind         V(0x074F)
#define tile_set             V(0x00BA)          /* 3: castles and the like */
#define next_byte            word(0x072C)       /* of the level's data */
#define next_page            V(0x072A)
#define page_counted         V(0x072B)
#define catching_up          V(0x0728)          /* starts in the middle: skip the objects before */
#define objects_behind       V(0x0729)
#define ground               V(0x0007)
#define is_long              V(0x010B)
enum { ROWS = 13, LEVEL_END = 0xFD };

/* ---------------------------------------------------------------- which level */

static u32 kind_of_area(void) { return area_number >> 5 & 3; }

static u32 find_area_number(void)
{
    if (world >= (lost_levels ? 13 : 8)) world = V(0x0760) = V(0x075C) = 0;
    return rom8(ROM(AreaPointerBytes) + (u8)(rom8(ROM(WorldAreaOffsets) + world) + V(0x0760)));
}

/* The Lost Levels: the castle of world 8 has its own look. */
static u32 tile_set_of_area(void)
{
    return world == 7 && V(0x0760) == 3 ? 3 : area_type;
}

/* Which area the player's world and level begin with. */
void find_area(void)
{
    area_number = (u8)find_area_number();
    area_type = (u8)kind_of_area();
    if (lost_levels) tile_set = (u8)tile_set_of_area();
}

/* Worlds A to D share the numbers of the others, with other levels behind them. */
static u32 letter_world_area(u32 n)
{
    if (world < 9 || (area_number & 0x60) != 0x20) return n;
    return n == 0x1F ? 0x09 : n == 0x1E ? 0x1B : n + 0x1D;
}

static void read_header(void)
{
    u32 b = level_byte(0), kind = b & 7;

    if (kind >= 4) {
        special_colours = lost_levels ? (u8)kind : 4;
        kind = 0;
    }
    foreground = (u8)kind;
    V(0x0710) = b >> 3 & 7;                     /* where the player starts */
    V(0x0715) = (u8)(b >> 6);                   /* the time */
    b = level_byte(1);
    terrain = b & 15;
    scenery = b >> 4 & 3;
    if (!lost_levels && scenery == 1) scenery = 0;
    if (b >> 6 == 3) cloud_level = 3;
    V(0x0733) = b >> 6 == 3 ? 0 : (u8)(b >> 6);
}

/* Its number in the lists of level data. */
static u32 index_of_area(void)
{
    u32 n = area_number & 31;
    if (lost_levels) n = letter_world_area(n);
    return (u8)(rom8(ROM(LoadAreaPointers_Index) + kind_of_area()) + n);
}

static void find_level_data(void)
{
    u32 bank = lost_levels ? 0x0E : 0x04, n;

    area_type = (u8)kind_of_area();
    area_of_kind = area_number & 31;
    if (lost_levels) {
        tile_set = (u8)tile_set_of_area();
        area_of_kind = (u8)letter_world_area(area_of_kind);
    }
    n = (u8)(rom8(ROM(AreaTypeOffsets) + area_type) + area_of_kind);
    V(0xFD) = rom8(ROM(EnemyDataPtrsLo) + n);
    V(0xFE) = rom8(ROM(EnemyDataPtrsHi) + n);
    n = index_of_area();
    area_id = (u8)n;
    V(0xFA) = rom8(ROM(AreaDataPtrsLo) + n);
    V(0xFB) = rom8(ROM(AreaDataPtrsHi) + n);
    V(0xFC) = V(0xFF) = (u8)bank;
    if (!lost_levels) tile_set = n >= 0x1C || n == 2 ? 3 : n >= 0x19 ? 2 : n >= 3 ? 1 : 0;

    read_header();
    if (cloud_level || (lost_levels ? n == 0x22 || (n == 0x23 && !V(0x42)) : n == 0x12)) V(0x0236) = 1;
    set_word(0xFA, word(0xFA) + 2);
    V(0x0EE8) = 0;
}

/* ---------------------------------------------------------------- reading the objects */

static void go_to_next_object(void)
{
    set_word(0x072C, next_byte + (is_long ? 3 : 2));
    page_counted = is_long = 0;
}

/* The number of an object, or -1 for the commands in row D that only change the page. */
static int object_number(u32 at, u32 row)
{
    u32 b = level_byte(at + (row == 15 ? 2 : 1));

    /* STX with 16 bits: $08 becomes 0 */
    set_word(0x07, row == 15 ? 0x10 : row == 12 ? 8 : 0);
    if (row == 14) {
        scratch(7) = 0;
        return lost_levels ? 0x36 : 0x2E;
    }
    if (row == 13) {
        scratch(7) = lost_levels ? 0x28 : 0x22;
        if (!(b & 0x40)) return -1;
        if ((b & 0x7F) == 0x4B) V(0x0745)++;    /* a place where the level can repeat */
        return b & 0x3F;
    }
    if (row < 12 && !(b & 0x70)) {
        scratch(7) = lost_levels ? 0x18 : 0x16;
        return b & 15;
    }
    if (row < 12 && (b & 0x78) == 0x78) return 0;       /* a pipe that can be entered */
    return b >> 4 & 7;
}

/* One slot in one column: starts the next object if this is its column, or goes on with the
 * object that is there. */
static void run_slot(Cpu *c, u32 n)
{
    int idle = columns_left(n) >> 7, kind;
    u32 at = idle ? next_byte : object_start(n), first, row;

    if (V(0x0F82)) {
        reset_block_buffer();
        V(0x0F82) = 0;
        return;
    }
    set_word(0xF7, at);
    V(0xF6) = is_long = 0;
    first = level_byte(at);
    if (first == LEVEL_END) return;
    row = first & 15;
    if (row == 15) V(0xF6)++;
    kind = object_number(at, row);
    if (kind < 0) return;
    scratch(0) = (u8)kind;

    if (idle) {
        if (next_page != level_page) {
            if (row != 14 || !catching_up) return;
        } else if (catching_up) {
            catching_up = objects_behind = 0;
            set_word(0x9E, 0);                  /* that was the last slot */
            return;
        } else if (first >> 4 != level_column) {
            return;
        }
        set_word(0x1305 + 2 * n, next_byte);
        if (row == 15) is_long++;
        go_to_next_object();
    }
    if (row == 15) run_long_object(c, n, at);
    else run_object(c, n, (u8)(kind + scratch(7)));
}

/* Before a new object starts: counts pages.  True if it is behind the column that is
 * being made, and has to be skipped. */
static int skip_object(void)
{
    u32 at = next_byte, row = level_byte(at) & 15, b = level_byte(at + (is_long ? 2 : 1));

    if (b & 0x80 && !page_counted) {
        page_counted++;
        next_page++;
    }
    if (row == 13 && !(b & 0x40) && !page_counted) {
        next_page = b & 31;
        return 1;
    }
    if ((row == 14 && catching_up) || next_page >= level_page) return 0;
    objects_behind++;
    return 1;
}

static void run_all_slots(Cpu *c)
{
    u32 n, first;
    do {
        for (n = 5; n--;) {
            is_long = objects_behind = 0;
            set_word(0x9E, n);
            first = level_byte(next_byte);
            if (first != LEVEL_END && (first & 15) == 15) is_long++;
            if (first != LEVEL_END && columns_left(n) & 0x80 && skip_object()) go_to_next_object();
            else run_slot(c, n);
            n = word(0x9E);
            if (!(columns_left(n) & 0x80)) columns_left(n)--;
        }
    } while (objects_behind || catching_up);
}

/* ---------------------------------------------------------------- one column of blocks */

/* Hills, clouds and so on, from a picture 48 columns wide. */
static void draw_scenery(void)
{
    u32 at = rom8(ROM(BackSceneryOffsets) + scenery - 1) + level_page % 3 * 16 + level_column;
    u32 b = rom8(ROM(BackSceneryData) + at), row = b >> 4, part;
    if (!b) return;
    part = ROM(BackSceneryMetatiles) + ((b & 15) - 1) * 3;
    for (u32 k = 0; k < 3 && row < 11; k++) block_in_column(row++) = rom8(part + k);
}

/* The surface of the water, a wall. */
static void draw_foreground(void)
{
    u32 blocks = ROM(ForeSceneryData) + rom8(ROM(ForeSceneryOffsets) + foreground - 1);
    for (u32 row = 0; row < ROWS; row++) {
        u32 b = rom8(blocks + row);
        if (!b) continue;
        if (area_type == UNDER_WATER) {
            if (!lost_levels || area_id != 0x45) {
                V(0x0EF0) = !V(0x0EF0);         /* two kinds in turns */
                if (V(0x0EF0)) b += 3;
            }
        } else if (area_type == 3 && b == 0x86) {
            b += 2;
        }
        block_in_column(row) = (u8)b;
    }
}

static u32 block_of_ground(void)
{
    if (area_type == UNDER_WATER && (lost_levels ? area_id == 0x41 : world == 7)) return lost_levels ? 0x63 : 0x65;
    if (cloud_level) return lost_levels ? 0x86 : 0x8C;
    return rom8(ROM(TerrainMetatiles) + area_type);
}

/* Ground and ceiling: 13 bits, one for each row.  Castles have two blocks in turns, and others
 * at the upper edge of the ground ($F9 counts the rows since the last gap). */
static void draw_ground(void)
{
    u32 at = terrain * 2u, row = 0, bits, new_edge;
    int castle = tile_set == 3;

    V(0x0109) = V(0xF9) = 0;                    /* gaps so far */
    V(0x0EE9) = V(0x0EE8);
    V(0x0EE8)++;
    ground = (u8)block_of_ground();
    for (;;) {
        bits = rom8(ROM(TerrainRenderBits) + at++);
        scratch(1) = (u8)at;
        if (cloud_level && row) bits &= 8;
        for (u32 bit = 0; bit < 8; bit++) {
            if (bits >> bit & 1) {
                if (castle && V(0xF9) && !(lost_levels && area_id == 9))
                    ground = lost_levels ? 0x66 : 0x68;
                block_in_column(row) = ground;
                if (castle && V(0xF9)) {
                    new_edge = ++V(0xF9) == 0;
                    block_in_column(row) = (u8)(block_in_column(row) + new_edge);
                    ground = (u8)(ground + new_edge);
                } else if (castle && !(lost_levels && cloud_level) && !V(0x0109) && !(V(0x0EE9) & 1)) {
                    block_in_column(row)++;
                }
            } else {
                V(0xF9) = 0xFE;
                V(0x0109)++;
            }
            if (++row == ROWS) return;
            if (area_type == 2 && row == 11) ground = lost_levels ? 0x4E : 0x56;
            V(0x0EE9)++;
        }
    }
}

/* What the game itself knows about the level: only blocks that can be touched. */
static void store_column(void)
{
    for (u32 row = 0; row < ROWS; row++) {
        u32 block = block_in_column(row);
        scratch(0) = (u8)(row * 16);
        if (V(0x0EC9)) return;
        if (block < rom8(ROM(AreaParserCore_TerrainLoop_MetatileColumnLimit) + (block >> 6))) block = 0;
        V(word(0x06) + row * 16) = (u8)block;
    }
}

static void make_column(Cpu *c)
{
    if (catching_up) run_all_slots(c);
    memset(&block_in_column(0), 0, ROWS);
    if (scenery) draw_scenery();
    if (foreground) draw_foreground();
    draw_ground();
    if (block_in_column(12) == (lost_levels ? 0x4E : 0x56) || block_in_column(12) == (lost_levels ? 0x71 : 0x72))
        block_in_column(12)++;
    run_all_slots(c);
    block_column_address(V(0x06A0));
    if (lost_levels && block_in_column(11) == 0x70) block_in_column(12) = 0x70;
    store_column();
}

static void go_to_next_column(void)
{
    level_column = (level_column + 1) & 15;
    if (!level_column) level_page++;
    V(0x06A0) = (V(0x06A0) + 1) & 31;           /* its place in the block buffer */
}

/* ---------------------------------------------------------------- one step per frame */

/* The backgrounds move more slowly, so they need new columns less often: whenever a bit
 * of their position has changed. */
static int half_way(u32 bit, u32 memory)
{
    if (!bit == !V(memory)) return 0;
    V(memory) = bit != 0;
    return 1;
}

static u32 steps_time;

static void next_step(Cpu *c)
{
    if (!V(0x071F)) V(0x071F) = 8;
    steps_time = 1000;
    switch ((V(0x071F) - 1) & 3) {
    case 0: go_to_next_column(); break;
    case 3: make_column(c); steps_time = 27000; break;
    default: draw_level_column(); steps_time = 18800;
    }
    V(0x071F)--;

    /* Europe looks after every step, and does half the work each time. */
    if (EUROPE || !V(0x071F)) {
        scratch(0) = tile_set == 3 ? 0x40 : EUROPE ? 0x10 : 0x20;
        if (!V(0x0ED1) && half_way(V(0x0EFD) & scratch(0), 0x0EFC)) {
            next_layer2_columns();
            steps_time += EUROPE ? 26500 : 48200;
        }
    }
    if (half_way(V(0x0EEE) & 0x10, 0x0EDD)) {
        next_ground_column();
        steps_time += V(0x0EDC) ? 13800 : 500;
    }
}

/* ---------------------------------------------------------------- glue */

BOTH_GAMES(AreaParserTaskHandler, RTS, steps_time)
{
    next_step(c);
    return DONE;
}

BOTH_GAMES(FindAreaPointer, RTL, 340)
{
    set_a(c, find_area_number());
    return DONE;
}

BOTH_GAMES(GetAreaTypeFromWorld, RTL, 700) { find_area(); return DONE; }

BOTH_GAMES(LoadAreaPointers, RTL, 2450)
{
    /* Some numbers in world D belong to no level; what is read then is not in the cartridge. */
    if (rom8(ROM(AreaDataPtrsHi) + index_of_area()) < 0x80) return GENERATED;
    find_level_data();
    return DONE;
}
