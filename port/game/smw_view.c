/* Super Mario World: the part of the level that is on the screen, and the strips of tiles that come into it. */
#include "smw.h"

/* Positions of the layers: these are set for the next frame, those at $1462 are what the frame began with. */
enum { NEXT = 0x1A, BEFORE = 0x1462 };          /* layer 1 X, Y, layer 2 X, Y; two bytes each */
#define direction_1          V(0x55)            /* 0 left or up, 2 right or down: where new tiles are needed */
#define direction_2          V(0x56)
#define middle_x             word(0x142A)       /* where the player is on the screen, moved with L and R */
#define scroll_y_mode        V(0x1412)          /* 0 off, 1 on, 2 only when climbing, flying ... */

static inline int negative(u32 v) { return v >> 15 & 1; }

/* ---------------------------------------------------------------- following the player */

/* While L or R moves the picture: scratch $02 is how far it goes this frame. */
static void scroll_with_buttons(void)
{
    const u8 *step = TABLE(ApplyLRScrollToDeltaX_Table);
    u32 way = V(0x13FF), change = word(0x02), at;
    if (V(0x13FD)) return;
    at = negative(middle_x - rom_word(TABLE(ApplyLRScrollToDeltaX_142ALimit), way)) ? 10 : 8;
    if (!negative(rom_word(step, at) ^ change) || !negative(rom_word(step, way) ^ change)) return;
    change = (change + rom_word(TABLE(ApplyLRScrollToDeltaX_Table_2), at)) & 0xffff;
    if (!change) return;
    set_word(0x02, change);
    V(0x1400) = (u8)at;
}

static void follow_y(u32 lowest)
{
    const u8 *speeds = TABLE(UpdateScrollY_Table);
    u32 y = 0, at, change, limit;
    int up;
    if (!scroll_y_mode) return;
    set_word(0x04, lowest);
    at = (player_y - camera_y) & 0xffff;
    set_word(0x00, at);
    if (!negative(at - 0x70)) y = 2;
    direction_1 = direction_2 = (u8)y;
    change = (at - rom_word(TABLE(UpdateScrollY_Temp02Table), y)) & 0xffff;
    if (!negative(change ^ rom_word(TABLE(UpdateScreenScroll_Table), y))) { y = 2; change = 0; }
    set_word(0x02, change);
    up = negative(change);
    if (!up)
        V(0x1404) = 0;
    else {
        u32 free = V(0x13E3);                   /* runs up a wall, flies, swims, climbs ... */
        if (free < 6) free = V(0x1410) >> 1 | V(0x149F) | player_climbs | V(0x13F3) | V(0x18C2) | V(0x1406);
        if (free || (riding_yoshi && V(0x141E) >= 2) || (V(0x75) && player_in_air)) {
            if (!free) free = riding_yoshi && V(0x141E) >= 2 ? V(0x141E) : player_in_air;
            V(0x13F1) = (u8)free;
        } else if (scroll_y_mode == 1 || V(0x13F1)) {
            if (!V(0x1404)) {
                if (player_in_air) return;
                V(0x1404)++;
            }
            goto move;
        } else
            V(0x13F1) = 0;
        if (!V(0x13F1)) y = 4;
    }
move:
    limit = rom_word(speeds, y);                /* not faster than this */
    if (!negative((change - limit) ^ limit)) change = limit;
    change = (change + camera_y) & 0xffff;
    limit = rom_word(TABLE(UpdateScrollY_Layer1YLimit), y);
    if (negative(change - limit)) change = limit;
    set_word(NEXT + 2, change);
    if (negative(lowest - change)) {
        set_word(NEXT + 2, lowest);
        V(0x13F1) = 0;
    }
}

static void follow_x(int vertical_level)
{
    u32 at, y, change, right;
    if (!V(0x1411)) return;
    at = (player_x - camera_x) & 0xffff;
    set_word(0x00, at);
    y = negative(at - middle_x) ? 0 : 2;
    if (!vertical_level) direction_1 = direction_2 = (u8)y;
    change = (at - word(0x142C + y)) & 0xffff;
    if (!vertical_level && !change) return;
    set_word(0x02, change);
    if (!negative(change ^ rom_word(TABLE(UpdateScreenScroll_Table), y))) return;
    scroll_with_buttons();
    at = (word(0x02) + camera_x) & 0xffff;
    if (negative(at)) at = 0;
    if (vertical_level) {
        if (!negative(at - 0x101)) at = 0x100;
    } else {
        right = ((V(0x5E) - 1) & 0xff) << 8;
        if (negative(right)) right = 0x80;
        if (negative(right - at)) at = right;
    }
    set_word(NEXT, at);
}

static void scroll_screen(void)
{
    u32 mode, y;
    set_word(0x142C, middle_x - 12);
    set_word(0x142E, middle_x + 12);
    memcpy(&V(NEXT), &V(BEFORE), 8);
    follow_y(layer_flags & 1 ? ((V(0x5F) - 1) & 0xff) << 8 : 0xC0);
    follow_x(layer_flags & 1);
    /* Layer 2: as fast as layer 1 or slower. */
    mode = V(0x1413);
    if (mode) set_word(NEXT + 4, camera_x >> (mode != 1));
    mode = V(0x1414);
    if (mode) {
        y = camera_y >> (mode == 1 ? 0 : mode == 2 ? 1 : 5);
        set_word(NEXT + 6, y + word(0x1417));
    }
    V(0x17BD) = V(NEXT) - V(BEFORE);
    V(0x17BC) = V(NEXT + 2) - V(BEFORE + 2);
    V(0x17BF) = V(NEXT + 4) - V(BEFORE + 4);
    V(0x17BE) = V(NEXT + 6) - V(BEFORE + 6);
    memcpy(&V(BEFORE), &V(NEXT), 8);
}

/* ---------------------------------------------------------------- layers that move by themselves */
static void move_layer_3(void)
{
    u32 way = V(0x1460), want, speed, part;
    if (V(0x1403)) {                                            /* the tide */
        if (V(0x1403) == 1 && !frozen) {
            if (!(V(0x14) & 3) && (V(0x145A) || !--V(0x1B9D))) {
                if (V(0x145A) != TABLE(UpdateLayer3Scroll_Tide_Limit)[way])
                    V(0x145A) += TABLE(UpdateLayer3Scroll_Tide_145ATable)[way];
                V(0x1B9D) = 0x4B;
            }
            if (V(0x24) == TABLE(UpdateLayer3Scroll_Tide_Layer3YLimit)[way]) V(0x1460) = (u8)(way ^ 1);
            speed = V(0x145A);
            part = (speed << 4 & 0xF0) + V(0x145C);
            V(0x145C) = (u8)part;
            V(0x24) = (u8)(V(0x24) + (u32)((s8)speed >> 4) + (part >> 8));
        }
        V(0x22) = (u8)(V(0x22) + V(0x17BD) + 1);
        V(0x23) = 1;
        return;
    }
    if (tileset == 1 || tileset == 3) { set_word(0x22, camera_x >> 1); return; }
    if (!frozen) {
        want = (u32)TABLE(UpdateLayer3Scroll_Table)[0] << 4;
        if (way != 1) want = -want;
        speed = word(0x1458);
        if ((want & 0xffff) != speed) {
            speed += rom_word(TABLE(UpdateLayer3Scroll_1458Table), negative(want - speed) ? 2 : 0);
            set_word(0x1458, speed);
        }
        part = (V(0x145C) + speed) & 0xffff;
        set_word(0x145C, part);
        set_word(0x00, (u32)(s8)V(0x17BD));
        set_word(0x22, word(0x22) + (u32)((s16)part >> 8) + (u32)(s8)V(0x17BD));
    }
    set_word(0x24, camera_y);
}

/* Commands of a level that use the hardware, to divide or to choose the layers to show, stay generated. */
static int command_uses_hardware(void) { return V(0x143E) == 5; }

/* What the level's scroll commands do, and how far layer 2 is from layer 1. */
static void run_scroll_commands(void)
{
    u32 second;
    V(0x1456) = 0;
    if (!frozen && V(0x143E)) call_near(&cpu, AT_SMW_RunLayer1Scroll);
    V(0x1456) = 4;
    if (!frozen && V(0x143F)) call_near(&cpu, AT_SMW_RunLayer2Scroll);
    second = V(0x1403) ? 0x22 : BEFORE + 4;                     /* layer 3 takes its place */
    set_word(0x26, word(second) - word(BEFORE));
    set_word(0x28, word(second + 2) - word(BEFORE + 2));

    V(0x17BD) += V(BEFORE) - V(NEXT);
    V(0x17BC) += V(BEFORE + 2) - V(NEXT + 2);
    V(0x17BF) = V(0x143F) == 1 ? 0 : V(BEFORE + 4) - V(NEXT + 4);
    V(0x17BE) = V(BEFORE + 6) - V(NEXT + 6);
    if (!V(0x13D5)) move_layer_3();
}

/* ---------------------------------------------------------------- strips of tiles
 * Two columns or rows of 8 x 8 tiles for each layer, made when the screen reaches new blocks.  SMW_NMI puts them into
 * the picture's memory. */
enum { STRIP_1 = 0x1BE4, STRIP_2 = 0x1CE6 };    /* where to (two bytes), then the tiles */
#define tiles_of(block)      (0x0FBE + 2 * (block))     /* address of a block's four tiles */
#define first_block(layer, k) word((layer ? 0x49 : 0x45) + (k))

/* The blocks around the screen, in blocks from the level's beginning: first and last ones. */
static void find_strip_range(u32 at, u32 pixels)
{
    set_word(at, (pixels >> 4) - 8);
    set_word(at + 2, (pixels >> 4) + 0x17);
}

static void find_strips(void)
{
    if (layer_flags & 1)
        find_strip_range(0x45, camera_y);
    else {
        u32 tiles;
        find_strip_range(0x45, camera_x);
        /* eight kinds of blocks look different from screen to screen */
        tiles = rom_word(TABLE(DrawInitialLevelTilemaps_0FBETable), V(0x45 + direction_1) >> 3 & 6);
        for (u32 k = 0; k < 8; k++) set_word(tiles_of(0x133 + k), tiles + 8 * k);
        set_word(0x00, 0xffff);
    }
    find_strip_range(0x49, layer_flags & 2 ? word(NEXT + 6) : word(NEXT + 4));
}

static inline const u8 *memory(u32 a) { return a >> 17 == 0x3F ? wram + (a & 0x1ffff) : cart_table(a); }

/* The blocks of one layer, a column (from the level's top down) or a row. */
static void make_strip(u32 layer, int row)
{
    u32 kind = V(0x1925) * 2, strip = layer ? STRIP_2 : STRIP_1, k = layer ? direction_2 : direction_1;
    u32 first = first_block(layer, k), look = 0, bank, at, now, x, to, count, block, tiles, place;
    const u8 *low, *high, *described;           /* halves of the block numbers; the blocks' tiles */

    if (layer) {
        look = tileset == 3 ? 0x1000 : 0;
        set_word(0x03, look);
        low = cart_table(0x300000 | TABLE(Layer1RowLo)[kind] | TABLE(BuildLayer2Column_Temp0BTable)[kind] << 8);
        V(0x0D) = TABLE(Layer2RowLo)[kind];
        V(0x0E) = TABLE(BuildLayer2Column_Temp0ETable)[kind];
    } else {
        low = cart_table(0x300000 | TABLE(Layer1ColumnLo)[kind] | TABLE(BuildLayer1Column_Temp0BTable)[kind] << 8);
        V(0x0D) = TABLE(Layer2ColumnLo)[kind];
        V(0x0E) = TABLE(BuildLayer1Column_Temp0ETable)[kind];
    }
    V(0x0F) = 0x30;
    high = cart_table(0x300000 | word(0x0D));

    /* Where in the picture's memory. */
    place = (layer ? 0x3000 : 0x2000) | (row ? (first & 15) << 6 | (first & 16) << 7 : (first & 15) << 1 | (first & 16) << 6);
    V(strip) = (u8)(place >> 8);
    V(strip + 1) = (u8)place;

    memcpy(&V(0x6B), low + 3 * (first >> 4 & 31), 3);           /* the screen's blocks */
    memcpy(&V(0x6E), high + 3 * (first >> 4 & 31), 3);
    low = memory(word(0x6B) | (u32)V(0x6D) << 16);
    high = memory(word(0x6E) | (u32)V(0x70) << 16);
    bank = (tileset - 0x10) & 0x80 ? 0x2C : 0x35;
    V(0x0C) = (u8)bank;

    at = row ? (first & 15) * 16 : first & 15;
    count = row ? 32 : 27;
    x = 0;
    to = strip + 2;
    do {
        now = at;
        block = low[now] | (u32)high[now] << 8;
        tiles = word(tiles_of(block));
        described = cart_table(bank << 16 | tiles);
        /* Upper left, lower left, upper right, lower right.  A strip is two columns or two rows, one after the other. */
        set_word(to, rom_word(described, 0) | look);
        set_word(to + (row ? 0x80 : 2), rom_word(described, 2) | look);
        set_word(to + (row ? 2 : 0x80), rom_word(described, 4) | look);
        set_word(to + 0x82, rom_word(described, 6) | look);
        to += 4;
        if (!row) at += 16;
        else if (!(++at & 15)) at = (now & ~15u) + 0x100;       /* the next screen */
    } while (++x < count);
    set_word(0x00, block);
    V(0x02) = high[now + 1];
    set_word(0x08, at);
    set_word(0x0A, tiles);
}

/* Layer 2 as a background: a column of its picture, which is unpacked at $7EB900.  Only when a level begins. */
static void make_background_strip(void)
{
    enum { LOW = 0xB900, HIGH = 0xBD00, HALF = 0x1B0 };         /* halves of the picture, 16 columns each */
    const u8 *described = TABLE(Map16Background), *tiles;
    u32 column = V(0x1928), half = column & 0xF0 ? HALF : 0, at = column & 15, block = 0, k;
    V(STRIP_2) = column & 0x10 ? 0x34 : 0x30;
    V(STRIP_2 + 1) = (u8)((column & 15) * 2);
    set_word(0x6B, LOW + half);
    set_word(0x6E, HIGH + half);
    V(0x6D) = V(0x70) = 0x7E;
    for (k = 0; k < 27; k++, at += 16) {
        block = V(LOW + half + at) | (u32)V(HIGH + half + at) << 8;
        tiles = described + (8 * block & 0xffff);
        memcpy(&V(STRIP_2 + 2 + 4 * k), tiles, 4);
        memcpy(&V(STRIP_2 + 0x82 + 4 * k), tiles + 4, 4);
    }
    set_word(0x00, block);
    V(0x02) = V(HIGH + half + at - 16 + 1);
    set_word(0x08, at);
    set_word(0x0A, 0x9100);
    V(0x0C) = 0x2C;
}

/* Before the level's beginning there is no screen, and the original takes blocks from an address that comes out by
 * chance: that is left to it. */
static int strip_is_outside(u32 layer)
{
    u32 kind = V(0x1925) * 2, screen = first_block(layer, layer ? direction_2 : direction_1) >> 4 & 31, low, high;
    if (layer) {
        low = TABLE(Layer1RowLo)[kind] | TABLE(BuildLayer2Column_Temp0BTable)[kind] << 8;
        high = TABLE(Layer2RowLo)[kind] | TABLE(BuildLayer2Column_Temp0ETable)[kind] << 8;
    } else {
        low = TABLE(Layer1ColumnLo)[kind] | TABLE(BuildLayer1Column_Temp0BTable)[kind] << 8;
        high = TABLE(Layer2ColumnLo)[kind] | TABLE(BuildLayer1Column_Temp0ETable)[kind] << 8;
    }
    return (cart_table(0x300000 | low)[3 * screen + 2] & 0xFE) != 0x7E || (cart_table(0x300000 | high)[3 * screen + 2] & 0xFE) != 0x7E;
}

/* The kind of level says by a table whether a layer has columns or rows.  Returns the time. */
static u32 make_strip_for(u32 table, u32 y)
{
    u32 at = table + 3 * V(0x1925), routine = rom8(at) | (u32)rom8(at + 1) << 8 | (u32)rom8(at + 2) << 16;
    set_word(0x00, routine);
    V(0x02) = (u8)(routine >> 16);
    V(0x03) = (u8)((table - 1) >> 8);
    V(0x04) = (u8)(table >> 16);
    V(0x05) = (u8)y;
    if (routine == AT_SMW_BuildLayer1Column) make_strip(0, 0);
    if (routine == AT_SMW_BuildLayer1Row) make_strip(0, 1);
    if (routine == AT_SMW_BuildLayer2Column) make_strip(1, 0);
    if (routine == AT_SMW_BuildLayer2Row) make_strip(1, 1);
    if (routine == AT_SMW_BuildLayer2BGColumn) {
        make_background_strip();
        return 29130;
    }
    if (routine == AT_SMW_BuildLayer1Row || routine == AT_SMW_BuildLayer2Row) return 40690;
    return routine == AT_SMW_BuildLayer1Column || routine == AT_SMW_BuildLayer2Column ? 31830 : 1000;      /* or no strip */
}

/* Whether the screen has come to new blocks: $4D and $51 have the last positions, one for each direction. */
static int new_blocks(u32 last, u32 way, u32 pixels) { return word(last + way) != (pixels & 0xfff0); }

static u32 draw_blocks(u32 table, u32 y, u32 last, u32 way, u32 pixels)
{
    set_word(last + way, pixels & 0xfff0);
    set_word(last + (way ^ 2), 0xffff);
    return make_strip_for(table, y);
}

/* Returns the time, or 0, having changed nothing that matters, if the new blocks are outside the level. */
static u32 update_strips(void)
{
    u32 time = layer_flags & 1 ? 1650 : 3430;
    u32 first = layer_flags & 1 ? camera_y : camera_x, second = layer_flags & 2 ? word(NEXT + 6) : word(NEXT + 4);
    find_strips();
    if (new_blocks(0x4D, direction_1, first)) {
        if (strip_is_outside(0)) return 0;
        time += draw_blocks(AT_SMW_BuildLayer1Strip_Ptrs, second >> 4, 0x4D, direction_1, first);
    } else if (new_blocks(0x51, direction_2, second)) {
        if (strip_is_outside(1)) return 0;
        time += draw_blocks(AT_SMW_BuildLayer2Strip_Ptrs, second >> 4, 0x51, direction_2, second);
    }
    return time;
}

/* ================================================================ glue */
ROUTINE(SMW_UpdateScreenScroll, RTL, 3470) { scroll_screen(); return DONE; }
ROUTINE(SMW_RunLayerScrollCommands, RTL, 1700) 
{
    if (command_uses_hardware()) return GENERATED;
    u32 bank = c->DB;
    c->DB = 0x350000;
    run_scroll_commands();
    c->DB = bank;
    return DONE;
}
ROUTINE(SMW_InitStripBounds, RTS, 0) { find_strips(); spend_time(c, layer_flags & 1 ? 1000 : 2698); return DONE; }
ROUTINE(SMW_UpdateLevelScrollStrips, RTL, 0)
{
    u32 time = update_strips();
    if (!time) return GENERATED;
    spend_time(c, time);
    return DONE;
}
ROUTINE(SMW_BuildLayer1Strip, RTL, 0)       /* for the world map */
{
    if (strip_is_outside(0)) return GENERATED;
    spend_time(c, make_strip_for(AT_SMW_BuildLayer1Strip_Ptrs, c->Y & 255));
    c->mx = 3;
    return DONE;
}
ROUTINE(SMW_BuildLayer1StripInit, RTL, 0)
{
    if (strip_is_outside(0)) return GENERATED;
    spend_time(c, make_strip_for(AT_SMW_BuildLayer1StripInit_Ptrs, c->Y & 255));
    c->mx = 3;
    return DONE;
}
ROUTINE(SMW_BuildLayer2StripInit, RTL, 0)
{
    if (strip_is_outside(1)) return GENERATED;
    spend_time(c, make_strip_for(AT_SMW_BuildLayer2StripInit_Ptrs, c->Y & 255));
    c->mx = 3;
    return DONE;
}

/* ---------------------------------------------------------------- the round window */

/* The circle that opens and closes around a point: the window's left and right edge for each line, at $04A0.  `radius` grows and
 * shrinks; two tables of 128 have the shape, one for the upper and one for the lower half.  It goes from the middle to both
 * ends.  Returns the time that takes. */
#define circle_x             V(0x00)
#define circle_y             V(0x01)            /* counts down to 0 */
#define circle_radius        V(0x1433)
#define EDGES                0x04A0
static void set_edges(u32 line, int left, int right)
{
    V(EDGES + line) = (u8)(left < 0 ? 0 : left);
    V(EDGES + 1 + line) = (u8)(right > 255 ? 255 : right);
}
static u32 make_circle(Cpu *c, u32 bank, u32 middle)
{
    enum { NOTHING = 0xFF, OUTSIDE_END = EUROPE ? 0x1E0 : 0x1C0, END = 0x1E0 };
    const u8 *upper = cart_table(bank | word(0x04)), *lower = cart_table(bank | word(0x06));
    u32 up = 0, down = (4 * middle - 2) & 0xffff, radius = circle_radius, y = circle_y, time = 330;
    int x = circle_x;
    for (; y >= radius; y--, up += 2, down = (down - 2) & 0xffff) {     /* no window in these lines */
        V(EDGES + up) = NOTHING;
        V(EDGES + 1 + up) = 0;
        time += 366;
        if (down < OUTSIDE_END) { V(EDGES + down) = NOTHING; V(EDGES + 1 + down) = 0; time += 84; }
        if (!y) break;
    }
    /* The original divides and multiplies with the hardware: y / radius is the place in the table. */
    u32 step = y < radius ? (256u << 16) / radius + 1 : 0, at = y * step;
    if (step) for (;; up += 2, down = (down - 2) & 0xffff) {
        u32 n = at >> 17;
        int half = (int)(upper[n] * radius >> 8), other = (int)(lower[n] * radius >> 8);
        set_edges(up, x - half, x + half);
        scratch(0x02) = (u8)half;
        scratch(0x03) = (u8)other;
        time += 1388 + 10 * (u32)((x - half < 0) + (x + half > 255));
        if (down >= END) time += 22;
        else if (!scratch(0x07)) { V(EDGES + down) = NOTHING; V(EDGES + 1 + down) = 0; time += 184; }
        else { set_edges(down, x - other, x + other); time += 292 + 10 * (u32)((x - other < 0) + (x + other > 255)); }
        if (!y || !--y) break;                  /* the last line stays as it is */
        at -= step;
    }
    circle_y = 0;
    c->X = (up + 2) & 255;
    c->Y = (down - 2) & 255;
    return time;
}
ROUTINE(SMW_BuildCircleWindowHDMA, RTS, 0)
{
    spend_time(c, make_circle(c, c->DB, c->A & 255));
    V(0x0D9F) = 0x80;
    c->mx = 3;
    c->A = (c->A & 0xff00) | 0x80;
    return DONE;
}
