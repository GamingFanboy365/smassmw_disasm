/* Super Mario Bros. / The Lost Levels: from the level's blocks and backgrounds to lists of tiles for the
 * video chip.  The lists are copied to video memory while the picture is not being drawn.
 *
 * An entry is an address and a length, both high byte first, and then the tiles; $FFFF ends a list. */
#include "smb1.h"

/* The first list: columns of blocks.  The second: single blocks that change.  Each has its
 * length in bytes before it. */
#define COLUMNS              0x1A00
#define CHANGES              0x1700
/* The lists for layer 2, and its maps (port/game/smb1_background.c). */
#define LAYER2_LIST          0x10000
#define GROUND_LIST          0x12000
#define GROUND_MAP           0x13000
#define TILEMAP              0x2000
enum { LIST_END = 0xFFFF, DOWNWARDS = 0x80 };

#define which_list           V(0x0773)          /* what to copy next */
#define layer2_column        word(0x0EF7)

static u32 swapped(u32 v) { return (v << 8 | v >> 8) & 0xFFFF; }

static void put_words(u32 at, u32 first, u32 count, u32 value)
{
    for (u32 n = 0; n < count; n++) set_word(at + first + 2 * n, value);
}

/* ---------------------------------------------------------------- the level's blocks */

/* Where the sky is empty at the right edge, The Lost Levels and some areas of Super Mario Bros.
 * have ground that ends in a shadow. */
static void draw_shadow(void)
{
    u32 above = word(COLUMNS - 8 + word(COLUMNS)), list = CHANGES + 2 + word(CHANGES), address, first;
    if (above == 0x0024 || above == 0x10A4) {
        if (V(0x0ECE)) return;
        set_word(0x0ECE, word(0x0ECE) + 1);
        address = ((word(0x0ECC) - 1) & 0x041F) + 0x0340;
        first = 0x0A0D;
    } else {
        if (above != 0x0A08 || !V(0x0ECF)) return;
        set_word(0x0ECE, 0);
        if (!word(0x43) && !word(0x0ECC)) return;
        address = word(0x0ECC) + 0x0340;
        first = 0x0A0C;
    }
    set_word(list, swapped(address & 0xFFFF));
    set_word(list + 2, 0x0780);
    set_word(list + 4, first);
    set_word(list + 6, first + 0x10);
    set_word(list + 8, first + 2);
    set_word(list + 10, first + 0x12);
    set_word(list + 12, LIST_END);
    set_word(CHANGES, word(CHANGES) + 12);
}

/* Half a column of blocks, 8 pixels wide. */
void draw_level_column(void)
{
    u32 start = word(COLUMNS), list = COLUMNS + start, right_half = !(V(0x071F) & 1), last;

    if (V(0x0EC9)) return;
    set_word(0x00, start);
    set_word(list + 2, word(0x0720));
    set_word(0x0ECC, swapped(word(0x0720)));
    set_word(list + 4, 0x3D00 | DOWNWARDS);
    put_words(list, 6, 4, 0x0024);              /* four empty tiles for the status bar */
    if (V(0x0EE7)) {
        V(0x0EE6) = V(0x0EE7);
        V(0x0EF5) = V(0x0720);
        V(0x0EF4) = (u8)(V(0x0721) + 1);
    }

    for (u32 row = 0; row < 13; row++) {
        u32 block = V(0x06A1 + row), bank = ROM(MetatileGfxPtrLo) & 0xFF0000, tiles;
        scratch(2) = (u8)row;
        scratch(6) = rom8(ROM(MetatileGfxPtrLo) + (block >> 6));
        scratch(7) = rom8(ROM(MetatileGfxPtrHi) + (block >> 6));
        set_word(0x03, (block & 0x3F) * 8);
        tiles = bank + word(0x06) + word(0x03) + 4 * right_half;
        set_word(COLUMNS + 0x0E + word(0x00), rom_word(tiles));
        set_word(COLUMNS + 0x10 + word(0x00), rom_word(tiles + 2));
        set_word(0x00, word(0x00) + 4);
    }

    last = word(list + 0x0E);
    if (last == 0x18A2 || last == 0x18A3) put_words(list, 6, 4, last);      /* a wall up to the top */
    set_word(COLUMNS, word(0x00) + 0x0E);
    list = COLUMNS + word(COLUMNS);
    set_word(list + 2, LIST_END);

    if (!V(0x0743) && area_type != 0 && area_type != 3) {
        last = word(list - 8);
        if (lost_levels && (last == 0x086A || last == 0x0863)) set_word(0x0ECE, word(0x0ECE) + 1);
        if (last == 0x0024 || last == 0x10A4) V(0x0ECF) |= 1;
        else if (last == 0x0A08) V(0x0ECE) = 0;
        draw_shadow();
    }
    V(0x0721)++;
    if (!(V(0x0721) & 0x1F)) {
        V(0x0721) = 0;
        V(0x0720) ^= 4;                         /* on to the other screen of video memory */
    }
    which_list = 6;
}

/* A block that changes: 2x2 tiles, at the row and column of $02 and $06.  what: 0 and 1 the two
 * kinds of brick, 2 nothing, 3 as 2 for blocks of the level. */
static void put_block_at(u32 what, u32 at)
{
    u32 tiles = ROM(BlockChangeTiles) + (u8)(what * 8), list = CHANGES + 1 + (u8)at, address = swapped(word(0x04));
    set_word(list, address);
    set_word(list + 8, address + 0x2000);       /* one row further down */
    set_word(list + 2, 0x0300);
    set_word(list + 10, 0x0300);
    set_word(list + 4, rom_word(tiles));
    set_word(list + 6, rom_word(tiles + 2));
    set_word(list + 12, rom_word(tiles + 4));
    set_word(list + 14, rom_word(tiles + 6));
    set_word(list + 16, LIST_END);
}

static void put_block(u32 what, u32 at, u32 x)
{
    u32 address = (u8)(scratch(2) + 0x20) * 4u + (scratch(6) & 15u) * 2;
    scratch(0) = (u8)x;
    scratch(1) = (u8)at;
    scratch(3) = scratch(6) >= 0xD0 ? 4 : 0;
    set_word(0x04, address + scratch(3) * 0x100u);
    put_block_at(what, at);
}

static void next_change(void) { set_word(CHANGES, word(CHANGES) + 16); }

static void draw_changed_block(u32 block, u32 x)
{
    u32 what = 2;
    if (!block) what = 3;
    else if (block == (lost_levels ? 0x54 : 0x5B) || block == (lost_levels ? 0x49 : 0x51)) what = 0;
    else if (block == (lost_levels ? 0x5A : 0x60) || block == (lost_levels ? 0x4A : 0x52)) what = 1;
    put_block(what, V(CHANGES) + 1, x);
    next_change();
}

/* ---------------------------------------------------------------- flags, animated tiles */

/* Three columns of four tiles that change. */
static void draw_tile_list(void)
{
    u32 table = ROM(CopyTileListAt0EF4_F3Table), list = CHANGES + 2 + word(CHANGES), tiles, value, address;
    tiles = rom_word(table + (V(0x0EE6) & 1) * 2);
    set_word(0xF3, tiles);
    V(0xF5) = (u8)(table >> 16);
    for (u32 n = 0; value = rom_word((table & 0xFF0000) + tiles + n), set_word(list + n, value), value != LIST_END; )
        n += 2;

    if (word(0x0EF4) & 0x20) set_word(0x0EF4, (word(0x0EF4) & 0x0FDF) ^ 0x0400);    /* the other screen */
    address = (word(0x0EF4) + 0x02C1) & 0x0FDF;
    set_word(list, swapped(address));
    if (++address & 0x20) address = (address & 0x0FDF) ^ 0x0400;
    set_word(list + 12, swapped(address));
    set_word(list + 24, swapped(address + 1));
    set_word(CHANGES, word(CHANGES) + 0x24);
    V(0x0EE6) = 0;
    which_list = 6;
}

/* Coins, question blocks and water change every eight frames, a few other tiles in between. */
static void queue_animated_tiles(void)
{
    u32 step = frame >> 3 & 7;
    if (!lost_levels && V(0x0B76)) return;
    V(0x028D) = 0;
    if (frame & 7) {
        u32 other = (u8)(frame + 4);
        V(0x0285) = (u8)other;
        if (other & 7) return;
        V(0x0287) = 0x0C;
        set_word(0x0285, 0xFB00 + (other & 0x38) * 8);
        set_word(0x028A, 0x5160);
        set_word(0x0288, 0x0040);
    } else {
        scratch(4) = (u8)step;
        V(0x0287) = lost_levels ? 0x10 : 0x06;
        set_word(0x0285, 0xC000 + step * 0x800);
        set_word(0x028A, 0x1C00);
        set_word(0x0288, 0x0600);
    }
    V(0x028D) = 1;
}

/* ---------------------------------------------------------------- layer 2 */

/* The next columns of the background.  Europe does fewer at a time, more often. */
static void copy_layer2_columns(void)
{
    u32 list = word(LAYER2_LIST);
    for (u32 n = V(0xBA) == 3 ? 8 : EUROPE ? 2 : 4; n; n--) {
        u32 from;
        if (word(0x00) & 0x20) set_word(0x00, (word(0x00) + 0x0400) & (lost_levels ? 0x16C0 : 0x1400));
        set_word(LAYER2_LIST + 2 + list, word(0x00) - 0x0800);
        if (layer2_column & 0x40) set_word(0x0EF7, (layer2_column + 0x0800) & 0xFF00);
        from = layer2_column;
        for (u32 row = 0; row < 33; row++, list += 2, from += 0x40)
            set_word(LAYER2_LIST + 4 + list, word(TILEMAP + (from & 0xFFFF)));
        set_word(LAYER2_LIST + list, 0x0024);   /* the row at the bottom edge is empty */
        set_word(0x04, from);
        set_word(0x02, 0xFFFF);
        set_word(0x0EF7, layer2_column + 2);
        set_word(0x00, word(0x00) + 1);
    }
    set_word(0x0EFA, 0);
    set_word(LAYER2_LIST, list);
    set_word(LAYER2_LIST + 2 + list, LIST_END);
    V(0x0EF9) = 1;
}

static void start_layer2(void)
{
    u32 column = V(0x0EFD) >> 4;
    V(0x0EF7) = (u8)(column * 4);
    scratch(0) = (u8)(column * 2);
    V(0x0EF8) = (u8)(V(0x0EFE) * 8);
    scratch(1) = V(0x0EFE) & 1 ? 0x14 : 0x10;
}

/* The columns that will come into the picture next. */
void next_layer2_columns(void)
{
    u32 ahead = V(0xBA) == 3 ? 0x40 : EUROPE ? 0x10 : 0x20;
    u32 column = (u8)(V(0x0EFD) + ahead) >> 4, screen = V(0x0EFE);

    if (lost_levels) {
        if (screen == 0x7F) screen = V(0x0ED0); else V(0x0ED0) = (u8)screen;
        V(0xF3) = (u8)screen;
    }
    V(0x0EF7) = (u8)(column * 4);
    scratch(0) = (u8)(column * 2);
    if (column) scratch(1) = screen & 1 ? 0x10 : 0x14;
    else {
        scratch(1) = V(0x0EF6) ? 0x14 : 0x10;
        V(0x0EF6) = V(0x0EF6) ? 0 : 0x10;
    }
    V(0x0EF8) = (u8)(((screen & 15) + (column ? 1 : 2)) * 8);
    copy_layer2_columns();
}

/* A strip along the bottom of layer 2 that moves on its own: ground, or the surface of water. */
static void find_strip_address(void)
{
    set_word(0xF3, swapped((word(0x0EEE) + 0x0120) & 0xFFFF));
}
static void strip_address_in_video_memory(void)
{
    V(0xF3) = V(0xF3) & 1 ? 0x5C : 0x58;
    V(0xF4) = (u8)((V(0xF4) >> 3) + 0x80);
}

static void draw_ground_column(void)
{
    u32 list = GROUND_LIST + word(GROUND_LIST), column = word(0x0ED9), address = swapped(word(0xF3));
    set_word(list + 2, address);
    set_word(list + 0x3C, address + 1);
    for (u32 n = 0; n < 14; n++) {
        u32 tiles = ROM(BG2ColumnMetatiles) + V(GROUND_MAP + column + n * 0x10) * 8u;
        set_word(list + 4 + 4 * n, rom_word(tiles));
        set_word(list + 6 + 4 * n, rom_word(tiles + 2));
        set_word(list + 0x3E + 4 * n, rom_word(tiles + 4));
        set_word(list + 0x40 + 4 * n, rom_word(tiles + 6));
    }
    set_word(0x00, column + 14 * 0x10);
    set_word(0xF7, 0);
    set_word(list + 0x76, LIST_END);
    set_word(GROUND_LIST, word(GROUND_LIST) + 0x74);

    column++;
    if (!(column & 15)) column += 0xD0;         /* the next 14 rows */
    set_word(0x0ED9, column < 0x0A80 ? column : 0);
    set_word(0xF3, word(0xF3) + 0x0200);
}

static void draw_water_column(void)
{
    u32 list = COLUMNS + word(COLUMNS), address = word(0xF3), tile;
    set_word(list + 2, address);
    set_word(list + 8, address + 0x0100);
    set_word(0xF3, address + 0x0200);
    set_word(list + 4, 0x0100);
    set_word(list + 10, 0x0100);
    tile = word(0xF3) & 0x0200 ? 0x2C2E : 0x2C2C;
    set_word(list + 6, tile);
    set_word(list + 12, tile + 1);
    set_word(list + 14, LIST_END);
    set_word(COLUMNS, word(COLUMNS) + 12);
}

static void draw_strip(void)
{
    V(0x0ED6) &= 0x80;
    if (area_type > 1) return;
    if (area_type == UNDER_WATER) {
        draw_water_column();
        which_list = 6;
    } else {
        draw_ground_column();
        V(0x0ED4) = 1;
    }
    V(0x0EDE) = 1;
}

/* Ground for the strip, from a list of two bytes: place, block; bit 7 starts the next 14 rows
 * and bit 6 repeats the block down to the bottom. */
static u32 build_ground(void)
{
    u32 list = ROM(BG2RunList), at = 0x3000, n = 0, data, place = 0, down;
    memset(&V(GROUND_MAP), 0, 0x0B00);
    V(0xF5) = 0x7F;
    V(0xF6) = V(0xF7) = 0;
    for (; (data = rom_word(list + n)) != 0xFFFF; n += 2) {
        if (data & 0x8000) at += 0xE0;
        place = data & 0xFF;
        down = data >> 14 & 1;
        V(0xF7) = data >> 8 & 0x3F;
        V(0xF6) = (u8)down;
        for (;; place += 0x10) {
            V(0x10000 + at + place) = V(0xF7);
            if (!down || (place & 0xF0) == 0xD0) break;
        }
    }
    set_word(0xF3, at);
    set_word(0xF8, n);
    return place;
}

/* ================================================================ glue */

void next_ground_column(void)
{
    if (!V(0x0EDC)) return;
    find_strip_address();
    strip_address_in_video_memory();
    draw_strip();
}

/* The space behind the last castle, where the block buffer is not filled as usual. */
void reset_block_buffer(void)
{
    static const u8 filled[] = {0x70, 0x71, 0x72, 0xA3, 0xA4, 0xA5, 0xA6, 0x79, 0x7A, 0x7B, 0x7C, 0x7D, 0x7E};
    memset(&V(0x05D0), 0, 0xD0);
    for (u32 n = 0; n < sizeof filled; n++) V(0x05D0 + filled[n]) = lost_levels ? 0x66 : 0x68;
    V(0x0EC9) = 1;
}

BOTH_GAMES(RenderAreaGraphics, RTS, 17850)
{
    u32 before = word(CHANGES);
    if (!V(0x0EC9)) {
        draw_level_column();
        c->X = word(CHANGES) != before ? before & 255 : 13;
        c->Y = V(COLUMNS);
    }
    return DONE;
}

BOTH_GAMES(PutBlockMetatile, RTS, 1540)
{
    put_block(reg_a(c), c->Y, c->X);
    return DONE;
}

ROUTINE(SMB1_PutBlockMetatile_AtAddr, RTS, 950)
{
    tables = &smb1_tables;
    put_block_at(c->X / 8, c->Y);
    c->X = scratch(0);
    return DONE;
}

ROUTINE(SMBLL_PutBlockMetatile_Write, RTS, 950)
{
    tables = &smbll_tables;
    put_block_at(c->X / 8, c->Y);
    c->X = scratch(0);
    return DONE;
}

BOTH_GAMES(RemoveCoin_Axe, RTS, 1920)
{
    put_block(3, V(CHANGES) + 1, c->X);
    which_list = 6;
    next_change();
    return DONE;
}

BOTH_GAMES(ReplaceBlockMetatile, RTS, 2200)
{
    draw_changed_block(reg_a(c), c->X);
    V(0x03F2)++;
    V(0x03EE + c->X)--;
    return DONE;
}

BOTH_GAMES(DestroyBlockMetatile, RTS, 1920)
{
    draw_changed_block(0, c->X);
    return DONE;
}

BOTH_GAMES(WriteBlockMetatile, RTS, 1950)
{
    draw_changed_block(reg_a(c), c->X);
    return DONE;
}

BOTH_GAMES(CopyTileListAt0EF4, RTL, 5100)
{
    draw_tile_list();
    return DONE;
}

BOTH_GAMES(QueueAnimatedTiles, RTL, 420)
{
    queue_animated_tiles();
    return DONE;
}

BOTH_GAMES(ResetBlockBuffer, RTL, 9500)
{
    reset_block_buffer();
    c->mx |= 1;
    return DONE;
}

BOTH_GAMES(CopyBG2ColumnsToVRAMList, RTS, EUROPE ? 23700 : 47200)
{
    copy_layer2_columns();
    return DONE;
}

BOTH_GAMES(InitBG2ColumnPtr, RTS, 400)
{
    start_layer2();
    return DONE;
}

BOTH_GAMES(QueueBG2Columns, RTL, EUROPE ? 26500 : 48200)
{
    next_layer2_columns();
    return DONE;
}

BOTH_GAMES(RenderBG2Column, RTL, V(0x0EDC) ? 13800 : 500)
{
    next_ground_column();
    return DONE;
}

BOTH_GAMES(RenderBG2Column_Now, RTL, 13300)
{
    draw_strip();
    return DONE;
}

BOTH_GAMES(DecodeBG2RunList, RTS, 913100)
{
    c->Y = build_ground();
    c->X = V(0xF8);
    return DONE;
}
