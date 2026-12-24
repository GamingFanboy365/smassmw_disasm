/* Super Mario Bros. 2: scrolling: which rows and columns of blocks come next, as lists of tiles for the
 * video chip. */
#include "smb2.h"

#define layer_1_x            V(0x0200)          /* what the video chip gets; the pages follow each */
#define layer_1_x_page       V(0x0201)
#define layer_2_x            V(0x0202)
#define layer_2_x_page       V(0x0203)
#define layer_3_x            V(0x0204)
#define layer_3_x_page       V(0x0205)
#define layer_2_is_fast      V(0x02C3)          /* scrolls as fast as the level instead of half as fast */
#define layer_3_is_fast      V(0x0772)
#define last_page            V(0x0541)
#define scroll_way           V(0x00D8)
#define new_blocks           V(0x051E)          /* another column of blocks comes: in the level, */
#define new_blocks_2         V(0x0265)          /* in the background */
#define new_blocks_3         V(0x073A)          /* and in the layer behind or in front */

/* A block is four tiles: upper left, lower left, upper right, lower right. */
enum { MIRRORED = 0x4000, IN_FRONT = 0x2000 };

/* ---------------------------------------------------------------- the level itself */

struct Block { const u8 *tiles; u32 changed; };

/* The block at the place the queue has come to.  Those of a second map (its bytes are $7000 further on)
 * have other pictures. */
static struct Block next_block(void)
{
    u32 place = V(0xD7), at = (V(0xC6) & 1) << 16 | V(0xC5) << 8 | V(0xC4), tile = V(at + place), group;
    struct Block block;

    V(0x0712) = V(0xC5);
    block.changed = V(((at + 0x7000) & 0xFFFF) + (at & 0x10000) + place);
    if (block.changed) {
        set_word(0, table_word(TABLE(FlaggedMetatilePtrs)));
        scratch(2) = 0x15;
        V(0x076C)++;
    } else {
        V(0x0720) = (u8)tile;
        group = tile >> 6;
        scratch(0) = TABLE(MetatileGroupPtrLo)[group];
        scratch(1) = TABLE(MetatileGroupPtrHi)[group];
        scratch(2) = 0x11;
        tile &= 0x3F;
    }
    block.tiles = rom_at(smb2_pointer(0)) + tile * 8;
    left.y = tile * 8;
    return block;
}

static void queue_column(void)
{
    u32 x = V(0x0300), at = word(0xD1), and, or, xor, mirrored;
    int i;

    memcpy(wram + 0xC4, wram + 0x0266, 3);
    set_word(0x0302 + x, at);
    set_word(0x0342 + x, ((at >> 8) + 1) << 8 | (at & 0xFF));
    if ((at >> 8) == 0xFF) V(0x0342 + x)++;
    x = (x + 2) & 0xFF;
    set_word(0x0302 + x, 0x3B80);                           /* 60 bytes, downwards */
    set_word(0x0342 + x, 0x3B80);
    x = (x + 2) & 0xFF;
    V(0xD5) = 0;
    V(0xE3) = 0x0F;
    for (i = 0; i < 15; i++) {
        struct Block block;
        u32 tiles[4], k;

        V(0x0769) = V(0x076C) = 0;
        block = next_block();
        if (block.changed) {
            V(0x0713) = (u8)x;
            if (world == 3) V(0x0769)++;
        }
        and = 0xFFFF, or = xor = mirrored = 0;
        if ((in_sub_area & 15) == 1 && V(0x0720) == 0xAB) {
            or = IN_FRONT;
        } else {
            mirrored = (in_sub_area & 15) == 2;             /* subspace is the area's mirror image */
            if (V(0x0769) & 15) {
                and = 0xFF, xor = 0x0A00;
            } else if (!mirrored && (V(0x0773) & 15) && block.changed) {
                and = 0x01FF, or = 0x1800;
            }
            if (mirrored) xor |= MIRRORED;
        }
        for (k = 0; k < 4; k++) tiles[k] = ((table_word(block.tiles + 2 * k) & and) | or) ^ xor;
        k = mirrored ? 0x40 : 0;
        set_word(0x0302 + x + k, tiles[0]);
        set_word(0x0342 + x - k, tiles[1]);
        set_word(0x0304 + x + k, tiles[2]);
        set_word(0x0344 + x - k, tiles[3]);
        x = (x + 4) & 0xFF;
        V(0xD7) += 16;
    }
    left.y += 6;
    V(0xD6) = 15;
    left.x = x;
    V(0x0342 + x) = 0xFF;
    V(0x0300) = (u8)(x + 0x40);
    new_blocks++;
}

static void queue_row(void)
{
    u32 x = V(0x0300), i, k, tile;

    memcpy(wram + 0xC4, wram + 0x0266, 3);
    V(0x0302 + x) = V(0xD1); x = (x + 1) & 0xFF;
    V(0x0302 + x) = V(0xD2); x = (x + 1) & 0xFF;
    V(0x0302 + x) = 0;       x = (x + 1) & 0xFF;
    V(0x0302 + x) = 0x3F;    x = (x + 1) & 0xFF;            /* 64 bytes */
    V(0xE3) = 0x0F;
    for (i = 0; i < 16; i++) {
        struct Block block;
        const u8 *tiles;
        V(0x076C) = 0;
        block = next_block();
        if (block.changed) V(0x0713) = (u8)x;
        tiles = block.tiles + (V(0xD5) ? 4 : 0);            /* the second half of the block */
        for (k = 0; k < 4; k += 2, x += 2) {
            tile = table_word(tiles + k);
            if (V(0x04EF) && V(0x0720) == 0xAB) tile |= IN_FRONT;
            else if (V(0x0773) && block.changed) tile = (tile & 0x01FF) | 0x1800;
            set_word(0x0302 + x, tile);
        }
        x &= 0xFF;
        V(0xD7)++;
    }
    left.y += V(0xD5) ? 8 : 4;
    V(0xD6) = 0x20;
    left.x = x;
    V(0x0302 + x) = 0xFF;
    V(0x0300) = (u8)x;
    V(0xD5) ^= 1;
}

/* ---------------------------------------------------------------- the two layers of background */

struct Layer {
    u32 map, blocks;                                        /* pointers */
    u32 place, count, half;
    u32 vram;                                               /* where on the video chip */
    u32 buffer;
    u32 blank;                                              /* pointer to the block for "nothing" */
};
static const struct Layer background = {
    0x0269, 0x02DF, 0x0256, 0x0255, 0x02C1, 0x025A, 0x10000, AT_SMB2_BlankMetatilePtr };
static const struct Layer third_layer = {
    0x073F, 0x0744, 0x0742, 0x0743, 0x074F, 0x073B, 0x10800, AT_SMB2_BG3BlankMetatile };

static const u8 *background_block(const struct Layer *l)
{
    u32 tile = *smb2_memory(smb2_pointer(0xC4) + V(l->place)), from;

    if (tile == 0xFF) {
        set_word(0, table_word(rom_at(l->blank)));
        set_word(2, l->blank >> 16);
        tile = 0;
    } else {
        memcpy(wram, wram + l->blocks, 3);
    }
    from = smb2_pointer(0);
    left.y = tile * 8;
    return smb2_memory(from + tile * 8);
}

static void queue_background_row(const struct Layer *l, u32 at)
{
    u8 *to = wram + l->buffer + 2;
    u32 x = V(l->buffer), i;

    memcpy(wram + 0xC4, wram + l->map, 3);
    to[x] = (u8)at;          x = (x + 1) & 0xFF;
    to[x] = V(l->vram + 1);  x = (x + 1) & 0xFF;
    to[x] = 0;               x = (x + 1) & 0xFF;
    to[x] = 0x40;            x = (x + 1) & 0xFF;
    V(0xE3) = 0x0F;
    for (i = 0; i < 16; i++) {
        const u8 *tiles = background_block(l) + (V(l->half) ? 4 : 0);
        memcpy(to + x, tiles, 4);
        x = (x + 4) & 0xFF;
        V(l->place)++;
    }
    left.y += V(l->half) ? 8 : 4;
    V(l->count) = 0x20;
    left.x = x;
    to[x] = 0xFF;
    V(l->buffer) = (u8)x;
    V(l->half) ^= 1;
}

static void queue_background_column(const struct Layer *l, u32 at, u32 or, u32 size, u32 rows)
{
    u8 *to = wram + l->buffer + 2;
    u32 x = V(l->buffer), i, next = (((at >> 8 | (at & 0xFF) << 8) + 1) & 0xFFFF);

    next = (next >> 8 | (next & 0xFF) << 8) | or;
    to[x] = (u8)at, to[x + 1] = (u8)(at >> 8);
    to[x + size] = (u8)next, to[x + size + 1] = (u8)(next >> 8);
    x = (x + 2) & 0xFF;
    to[x] = to[x + size] = 0;
    to[x + 1] = to[x + size + 1] = (u8)(size - 4);
    x = (x + 2) & 0xFF;
    for (i = 0; i < rows; i++) {
        const u8 *tiles = background_block(l);
        memcpy(to + x, tiles, 2);
        memcpy(to + x + size, tiles + 2, 2);
        memcpy(to + x + 2, tiles + 4, 2);
        memcpy(to + x + size + 2, tiles + 6, 2);
        x = (x + 4) & 0xFF;
        V(l->place) += 16;
    }
    left.y += 6;
    V(l->count) = (u8)rows;
    left.x = x;
    to[x + size] = 0xFF;
    V(l->buffer) = (u8)(x + size);
}

static void queue_background(void)
{
    u32 at = word(0x025A) | 0x10;
    memcpy(wram + 0xC4, wram + 0x0269, 3);
    V(0xD5) = 0;
    if (V(0x024B)) {                                        /* a background of 20 rows */
        V(0x0256) += 0x50;
        queue_background_column(&background, (at + 0x4001) & 0xFFFF, 0x10, 0x2C, 10);
    } else {
        queue_background_column(&background, at, 0x10, 0x40, 15);
    }
    new_blocks_2++;
}

static void queue_third_layer(void)
{
    memcpy(wram + 0xC4, wram + 0x073F, 3);
    V(0x074F) = 0;
    queue_background_column(&third_layer, (word(0x073B) + 0x48) & 0xFFFF, 0, 0x40, 15);
    new_blocks_3++;
}

/* ---------------------------------------------------------------- the camera moves sideways */

/* A column number: the page in the low half and the column in the high one.  Ten pages are a circle. */
static void next_column(u32 at)
{
    u32 column = V(at) + 0x10;
    if (column > 0xFF) { column++; if ((column & 0xFF) == 10) column = 0; }
    V(at) = (u8)column;
}

static void previous_column(u32 at)
{
    u32 column = V(at) - 0x10u;
    if (column > 0xFF) { column--; if ((column & 0xFF) == 0xEF) column = 0xF9; }
    V(at) = (u8)column;
}

enum { LEVEL_COLUMNS = 0x00CE, COLUMNS_2 = 0x0257, COLUMNS_3 = 0x0725 };   /* + 1 and + 2: at the two edges */

static void find_columns(Cpu *c, u32 edge)
{
    u32 column = V(LEVEL_COLUMNS + edge), page = in_sub_area ? 10 : column & 15;

    V(0x02F5) = (u8)edge;
    V(0x0267) = (in_sub_area ? 0 : TABLE(AreaPageBase)[area]) + TABLE(PagePtrHi)[page];
    V(0x0266) = TABLE(PagePtrLo)[page];
    V(0x0268) = TABLE(PagePtrBank)[page];
    V(0xD7) = (u8)(column >> 4);
    V(0xD2) = (u8)(column >> 4 << 1);
    V(0xD1) = column & 1 ? 0 : 4;
    if (new_blocks_2) smb2_call_far(c, AT_SMB2_GetBG2ColumnPointer, edge, 0);
    if (new_blocks_3) smb2_call_far(c, AT_SMB2_GetBG3ColumnPointer, edge, 0);
    queue_column();
    if (new_blocks_2) queue_background();
    if (new_blocks_3) queue_third_layer();
}

/* Has a layer come to another column?  `now`: the last one, noted. */
static int is_new(u32 x, u32 now)
{
    x &= 0xF0;
    if (x == V(now)) return 0;
    V(now) = (u8)x;
    return 1;
}

static void look_for_new_columns(void)
{
    if (!is_new(layer_1_x, 0x0538)) return;
    new_blocks = 1;
    if (is_new(layer_2_x, 0x026C)) new_blocks_2 = 1;
    if (is_new(layer_3_x, 0x0750)) new_blocks_3 = 1;
}

static void turn_page(u32 layer)
{
    V(0x0201 + layer) ^= 1;
    V(0x0207 + layer) = (u8)(V(0x0201 + layer) << 1);
}

/* Returns 0 at the end of the area. */
static int one_right(void)
{
    u32 x;
    if (!++layer_1_x) { camera_x_page++; turn_page(0); }
    camera_x = layer_1_x;
    x = layer_1_x | camera_x_page << 8;
    set_word(0x0202, layer_2_is_fast ? word(0x0200) : ((x >> 1) ^ 0x0100) & 0x01FF);
    set_word(0x0204, layer_3_is_fast ? word(0x0200) : ((x >> 2) ^ 0x0100) & 0x01FF);
    if (camera_x_page == last_page) return 0;
    look_for_new_columns();
    return 1;
}

/* A slower layer goes left: at every second or fourth step. */
static void slow_layer_left(u32 layer)
{
    if (!V(0x0200 + layer)--) turn_page(layer);
    if (!V(0xE9) && !V(0x0201 + layer) && V(0x0200 + layer) & 0x80) { V(0x0200 + layer) = 0; V(0x0201 + layer)++; }
}

static void one_left(void)
{
    if (!layer_1_x--) { camera_x_page--; turn_page(0); }
    camera_x = layer_1_x;
    if (layer_2_is_fast) set_word(0x0202, word(0x0200));
    else if (!(layer_1_x & 1)) slow_layer_left(2);
    if (layer_3_is_fast) set_word(0x0204, word(0x0200));
    else if (!(layer_1_x & 3)) slow_layer_left(4);
    look_for_new_columns();
}

void smb2_scroll_sideways(Cpu *c)
{
    u32 steps = V(0x00BA), goes_left = steps >> 7, i;

    new_blocks = new_blocks_2 = new_blocks_3 = 0;
    if (!steps) return;
    scroll_way = goes_left ? 1 : 2;
    for (; steps & 0xFF; steps += goes_left ? 1 : 0xFF) {
        if (!layer_1_x && camera_x_page == (goes_left ? 0 : last_page)) {
            left.x = steps & 0xFF;
            scroll_way = 0;
            return;
        }
        if (goes_left) one_left();
        else if (!one_right()) break;
    }
    left.x = steps & 0xFF;
    if (new_blocks) {
        void (*step)(u32) = goes_left ? previous_column : next_column;
        for (i = 2; i; i--) {
            step(LEVEL_COLUMNS + i);
            if (new_blocks_2) step(COLUMNS_2 + i);
            if (new_blocks_3) step(COLUMNS_3 + i);
        }
        find_columns(c, goes_left ? 1 : 2);
    }
    scroll_way = 0;
}

/* ================================================================ glue */

static u32 leave(Cpu *c)
{
    c->X = left.x;
    c->Y = left.y & 0xFF;
    return DONE;
}

ROUTINE(SMB2_UpdateHorizScroll, RTL, 2500)
{
    left.x = c->X;
    left.y = c->Y;
    smb2_scroll_sideways(c);
    return leave(c);
}

ROUTINE(SMB2_QueueHorizTileColumn, RTS, 30000) { queue_column(); return leave(c); }
ROUTINE(SMB2_QueueVertTileRow, RTS, 32000)     { queue_row(); return leave(c); }

ROUTINE(SMB2_QueueBG2Row, RTL, 23000)
{
    queue_background_row(&background, V(0x025A) | 0x10);
    return leave(c);
}

ROUTINE(SMB2_QueueBG3Row, RTL, 22000)
{
    queue_background_row(&third_layer, V(0x073B) + 0x48);
    return leave(c);
}

ROUTINE(SMB2_QueueBG2Column, RTL, 20000) { queue_background(); return leave(c); }
ROUTINE(SMB2_QueueBG3Column, RTL, 20000) { queue_third_layer(); return leave(c); }
