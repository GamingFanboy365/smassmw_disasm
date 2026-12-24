/* Super Mario Bros. 2: building the map of an area: the routines that take the most time.
 *
 * The map is one byte per block, pages of 16 columns and 15 rows.  $7000 further on there is a second byte for
 * each: 1 means that the number belongs to a second set of blocks. */
#include "smb2.h"

#define last_page            V(0x0541)
#define columns_left         scratch(7)         /* of the thing being drawn, less one */
#define thing_width          V(0x050E)
#define cursor               V(0xE7)            /* row in the high half, column in the low one */
#define cursor_page          V(0xE9)

/* The page that $01-$03 point to. */
static u8 *page_at(void) { return wram + (smb2_pointer(1) & 0x1FFFF); }
static u8 *second_page_at(void)
{
    return wram + ((scratch(3) & 1) << 16 | ((scratch(2) + 0x70) & 0xFF) << 8 | scratch(1));
}

static void go_to_page(u32 page, u32 own_map)
{
    scratch(2) = (own_map ? 0 : TABLE(AreaPageBase)[area]) + TABLE(PagePtrHi)[page];
    scratch(1) = TABLE(PagePtrLo)[page];
    scratch(3) = TABLE(PagePtrBank)[page];
}

/* The same, as most of bank $12 does it.  $02F5 keeps Y. */
static void go_to_page_of_area(u32 page, u32 y)
{
    V(0x02F5) = (u8)y;
    go_to_page(page, in_sub_area == 1);
}

/* Copies a rectangle of blocks into the map, column by column: from the pattern at $08, to the page at $01. */
static void copy_pattern(Cpu *c)
{
    const u8 *from = smb2_memory(smb2_pointer(8));
    u8 *page = wram + (smb2_pointer(1) & 0x1FFFF);
    u32 at = V(0xE7), n = 2;

    scratch(12) = (u8)at;
    for (;;) {
        do {
            page[at] = from[n];
            n = (n + 1) & 0xFF;
            at = (at + 0x10) & 0xFF;
            if (at >= 0xF0) { c->X = (u8)(V(0xE9) + 1); at &= 15; }
        } while (!(--scratch(14) & 0x80));
        if (--scratch(15) & 0x80) break;
        at = (scratch(12) + 1) & 0xFF;
        if (!(at & 15)) {
            at = (at - 0x10) & 0xFF;
            scratch(11) = (u8)c->X;
            scratch(13) = (u8)(V(0xE9) + 1);
        }
        scratch(12) = (u8)at;
        scratch(14) = scratch(13);
    }
    V(0x02E2) = (u8)at;
    V(0x02E3) = (u8)n;
    c->Y = at;
}

/* Block $64 becomes $40 wherever nothing was put over it. */
static void replace_blocks_64(void)
{
    u32 size = 0xF0 * (last_page + 1u), n, at, changed;

    scratch(2) = (in_sub_area == 1 ? 0 : TABLE(AreaPageBase)[area]) + TABLE(PagePtrHi)[0];
    scratch(1) = TABLE(PagePtrLo)[0];
    scratch(3) = TABLE(PagePtrBank)[0];
    set_word(0x02C9, size - 1);
    at = smb2_pointer(1) & 0x1FFFF;
    changed = ((at + 0x7000) & 0xFFFF) | (at & 0x10000);
    for (n = size; n-- > 0; ) {
        if (V(at + n) != 0x64) continue;
        set_word(0x0713, word(1));
        if (!V(changed + n)) V(at + n) = 0x40;
    }
}

/* Uses the first set of blocks from now on. */
static void clear_second(u32 at, u32 tile)
{
    V(0x076E) = (u8)tile;
    V(0x076F) = scratch(2);
    second_page_at()[at] = 0;
}

/* ---------------------------------------------------------------- edges of the ground */

/* What is put beside the edge of some ground makes the edge disappear: `edges` become `insides`. */
static void patch(u32 at, const u8 *edges, const u8 *insides, u32 last_column, u32 checks_above)
{
    u8 *page = page_at();
    int i;

    V(0x02C7) = (u8)at;
    if ((at & 15) == last_column || at < 0x10) return;
    for (i = 3; i >= (int)checks_above; i--) if (page[at - 0x10] == edges[i]) return;
    for (i = 3; i >= 0; i--) {
        if (page[at] != edges[i]) continue;
        page[at] = insides[i];
        clear_second(at, insides[i]);
        return;
    }
}

static void patch_right(u32 at) { patch(at & 0xFF, TABLE(GroundEdgeMatchB), TABLE(GroundEdgeMatchC), 0, 0); }
/* The original means to look for all four edges above here too, but forgets the loop. */
static void patch_left(u32 at) { patch(at & 0xFF, TABLE(GroundEdgeReplace), TABLE(GroundEdgeMatchA), 15, 3); }

/* One block to the right, maybe on the next page.  Two backgrounds are wider than the map is there. */
static u32 go_right(u32 at)
{
    u32 page = cursor_page, stays;

    at = (at + 1) & 0xFF;
    if (at & 15) return at;
    at = (at - 0x10) & 0xFF;
    stays = page == 6 && ((V(0x0246) == 1 && at == 0xB0) || (V(0x0246) == 2 && at == 0xC0)) &&
            columns_left == 4 && !V(0x0247);
    if (!stays) page++;
    scratch(13) = (u8)page;
    go_to_page_of_area(page, at);
    return at;
}

static u32 go_right_with(u32 at, u32 x)
{
    if ((at & 15) == 15) scratch(11) = (u8)x;
    return go_right(at);
}

/* ---------------------------------------------------------------- hills: LargeObj_09 */

static int find(const u8 *list, int n, u32 what)
{
    while (n-- > 0) if (list[n] == what) return n;
    return -1;
}

/* One block of a hill; part 0 to 2: left edge, middle, right edge of the top, and 3 to 5 below.  It goes well with
 * what is there already. */
static void put_hill(u32 at, u32 part)
{
    const u8 *top_ends = TABLE2(0xB68B, 0xB713), *grounds = TABLE2(0xB682, 0xB70A);
    u8 *page = page_at();
    int tile = -1, i;

    scratch(8) = (u8)part;
    V(0x0714) = scratch(2);
    if (!second_page_at()[at]) {
        if (part == 0 || part == 2) {
            i = find(top_ends, 3, page[at]);
            if (i >= 0) tile = top_ends[(part ? 6 : 3) + i];
        }
        if (tile < 0 && find(grounds, 9, page[at]) >= 0) tile = grounds[part];
        if (tile >= 0) {
            patch_left(at - 1);
            page[at] = (u8)tile;
            clear_second(at, (u32)tile);
            patch_right(at + 1);
        }
    }
    columns_left--;
}

static void draw_hill(u32 at)
{
    u32 part = 0;

    if (!level && area == 2 && cursor_page == 9 && cursor == 0x0F) return;
    for (;;) {
        scratch(11) = (u8)part;
        go_to_page_of_area(cursor_page, at);
        at = cursor;
        columns_left = thing_width;
        put_hill(at, part++);
        while (columns_left) {
            at = go_right_with(at, part);
            put_hill(at, part);
        }
        at = go_right_with(at, part);
        put_hill(at, part + 1);
        if (cursor >= 0xE0) return;
        cursor += 0x10;
        part = 3;
    }
}

/* ---------------------------------------------------------------- DrawLargeObj0CTiles */

/* A wide thing that reaches down to the ground: two rows, then a pattern of two by two blocks. */
static void draw_tall_thing(void)
{
    const u8 *on_sky = TABLE(DrawLargeObj0CTiles_Table), *pattern = TABLE(Table_9DC3);
    u32 at, x, last = 0, below_top = 0;
    u8 *page;

    V(0x0714) = V(0x0716) = 0;
    do {
        V(0x02F5) = left.y & 0xFF;
        go_to_page(cursor_page, 0);
        columns_left = thing_width;
        at = cursor;
        do {
            page = page_at();
            x = last ? 4 : (at >> 3 & 2) | (at & 1);
            if (!below_top && page[at] == 0x40) { x &= 1; page[at] = on_sky[x]; }
            else page[at] = pattern[x];
            V(0x0715) = scratch(2);
            second_page_at()[at] = !last;
            at = (at + 1) & 0xFF;
            if (!(at & 15)) {
                scratch(11) = (u8)x;
                scratch(13) = (u8)(cursor_page + 1);
                go_to_page(cursor_page + 1u, 0);
                cursor = V(0xE6) + V(0xE5);
                at = V(0x0713);                             /* not where it was, but what another routine left */
            }
            left.y = at;
        } while (!(--columns_left & 0x80));
        V(0x0716) = below_top = 1;
        cursor += 0x10;
        if (cursor >= 0xC0) V(0x0714) = (u8)++last;
    } while (cursor < 0xD0);
    left.x = x;
}

/* ---------------------------------------------------------------- ground */

/* One column of ground, 15 blocks from its pattern at $C4.  Where the kind of ground changes ($0757, $0758: the
 * row; $075B, $075C: for the next column), the lower part comes from another pattern. */
static void write_ground(u32 at)
{
    u8 *page = page_at();
    const u8 *pattern = smb2_memory(smb2_pointer(0xC4));
    u32 row, change = V(0x0715), tile;

    if ((V(0x0757) & 0xF0) || (V(0x075B) & 15)) {
        change = (0x0E - (V(0x075B) & 15 ? V(0x075C) : V(0x0758))) & 0xFF;
        V(0x0757) = 0;
    }
    for (row = 0; row < 15; row++) {
        if (change && (change - row) & 0x80) {
            left.x = (V(0x0756) & 3);
            tile = rom_at((V(0xC6) << 16) + ((table_word(TABLE(GroundColumnPatternPtrs) + 2 * V(0x0543)) +
                                              TABLE(Table_9512)[left.x]) & 0xFFFF))[row];
        } else {
            tile = pattern[row];
        }
        V(0x0714) = (u8)at;
        page[at] = (u8)tile;
        if (tile != 0x40) page[at + 0x7000] = 1;
        at = (at + 0x10) & 0xFF;
    }
    V(0x0713) = 15;
    V(0x0716) = V(0xC4);
    V(0x0717) = V(0xC5);
    V(0x075B) = V(0x0757);
    V(0x075C) = V(0x0758);
    V(0x0715) = 0;
    left.y = at;
}

/* A column of the background's pattern goes wherever the map has no block yet. */
static void fill_pattern_column(void)
{
    const u8 *pattern = smb2_memory(smb2_pointer(0xC4));
    u8 *page = page_at();
    u32 n = scratch(12), from = 0, to = scratch(15);

    from = n ? (n << 4) - n * V(0x02DE) : scratch(13);      /* n columns, each of 16 - $02DE rows */
    from = (from + 1) & 0xFF;
    do {
        if (page[to] == 0xFF) page[to] = pattern[from];
        from = (from + 1) & 0xFF;
        to = (to + 0x10) & 0xFF;
    } while (to != 0xF0);
    scratch(13) = (u8)from;
    scratch(15) = (u8)to;
}

/* ================================================================ glue */

ROUTINE(SMB2_CopyPatternBlock, RTS, 110000) { copy_pattern(c); return DONE; }

ROUTINE(SMB2_ClearUnflaggedTile64, RTS, 146000)
{
    if (!V(0x0776)) {
        V(0x02F5) = (u8)c->Y;
        replace_blocks_64();
        c->Y = 0xFF;
    }
    return DONE;
}

static u32 result(Cpu *c, u32 value) { c->Z = value; return DONE; }

ROUTINE(SMB2_ClearTileFlag, RTS, 330)            { clear_second(c->Y, c->A & 0xFF); return result(c, c->A & 0xFF); }
ROUTINE(SMB2_PatchRightNeighborTile, RTS, 1080)   { patch_right(c->Y); return DONE; }
ROUTINE(SMB2_PatchLeftNeighborTile, RTS, 830)    { patch_left(c->Y); return DONE; }
ROUTINE(SMB2_LargeObj09_PutTile, RTS, 3000)      { put_hill(c->Y, c->X); return result(c, columns_left); }

ROUTINE(SMB2_TileCursorRight, RTS, 140)
{
    c->Y = go_right_with(c->Y, c->X);
    return DONE;
}

ROUTINE(SMB2_LargeObj_09, RTS, 148000)
{
    if (world == 6) return GENERATED;                       /* another picture */
    draw_hill(c->Y);
    return DONE;
}

ROUTINE(SMB2_DrawLargeObj0CTiles, RTL, 20000)
{
    left.y = c->Y;
    draw_tall_thing();
    c->X = left.x;
    c->Y = left.y;
    return DONE;
}

ROUTINE(SMB2_WriteGroundColumnTiles, RTS, 12300)
{
    left.x = c->X;
    write_ground(c->Y);
    c->X = left.x;
    c->Y = left.y;
    return DONE;
}

ROUTINE(SMB2_FillPatternColumn, RTS, 5500) { fill_pattern_column(); c->Y = 0xE0 | (scratch(15) & 15); return DONE; }
