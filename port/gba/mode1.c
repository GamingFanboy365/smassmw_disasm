/* The console's background modes 1 and 2 on the GBA's mode 0: two layers with 16 colours per tile, and in mode 1 one with 4.
 * Nearly everything in the five games uses them.
 *
 * On the console every tile chooses between two depths.  A GBA layer has one depth, but it can change from
 * line to line.  So each row of the screen gets the depths its tiles ask for.  The GBA has four layers: those that
 * the console leaves free show the tiles with priority of the layers that most often have both kinds in one row.
 * What is in front of what, windows and mixed colours: plan.c.
 *
 * Colours: background palettes 0-7 are the console's, 8-15 hold BG3's sets of 4 colours.
 *
 * Video memory: tiles of BG1 and BG2 at $0000, of BG3 at $8000, four maps from $C000.  The console's maps are up to
 * 64 rows high, but the screen shows only 21 of them.  So a map here has 32 rows, and `row_at` tells which
 * of the console's rows is in each.  A row is converted when it comes into view.
 *
 * prepare_mode1() makes everything ready in work RAM while the last picture is still on the screen;
 * show_mode1() hands it over in the vertical blank, which is short: 68 of 228 lines. */
#include <string.h>
#include "video.h"

enum { TILES3 = 0x8000, MAPS = 0xc000, MAP_SIZE = 0x1000, SPRITE_TILES = 0x10000 };
enum { MAP_ROOM = 2944 };               /* words of `ready` for the maps */
static u32 maps = MAPS, num_tiles = 0x8000, most_tiles = ROOM - MAP_ROOM - 32;     /* less for affine.c */
#define EWRAM __attribute__((section(".ewram")))
#define SMALL __attribute__((noinline, target("thumb")))
/* In the cartridge, whose bus has 16 bits, short instructions are faster.  What the code in fast memory calls keeps the long
 * ones (FROM_FAST), so that getting there takes less of that memory. */
#define FROM_FAST __attribute__((noinline, section(".cold")))
#undef COLD
#define COLD __attribute__((noinline, target("thumb"), section(".cold")))
#define ALONE __attribute__((noinline))  /* or it would be in the cartridge, with its only caller */

static struct { u32 map[3], tiles, tiles3, sprites, wide, tall, affine; } at;     /* places in the console's memory */
/* wide, tall: one bit for each layer whose map has 64 columns or rows instead of 32 */
u32 spread[256];                        /* one bit plane: bit 7 to the lowest bit of eight digits */
static u32 blank, blank3 = 0x8000;      /* tiles of BG1 and BG3 with nothing in them */
static u32 empty[32] EWRAM, empty3[16] EWRAM;   /* all such tiles, one bit each */
static int recount;                    /* `kinds` is out of date */
static int count_later;                 /* and was left so behind a black screen */
static int all_new;                     /* all of video memory */
static int too_many;                    /* no room: convert the rest while the screen is black */
/* What tiles are in each 16 entries of the maps: 1 some with priority, 2 some without. */
static u8 kinds[3][256] EWRAM;
static u8 seen[3];                      /* the kinds that are on the screen */
static u8 row_at[3][32];                /* NO_ROW: none */
enum { NO_ROW = 255, NONE = 255, MOST_RUNS = 24 };
static u32 due[3], needed[3];           /* rows to convert, rows on the screen: one bit each */

static struct LineTable line_tables[2] EWRAM;
static struct LineTable *next;          /* the one that is not on the screen */
static int wide;                        /* the picture needs struct Effects */
u16 colours[384] EWRAM;
u32 sprite_list[128][2];
u8 sprite_depth[4];
int blend_sprites;
static int new_colours;

/* What the colours and windows in each table were made from, to use them again. */
static struct Made {
    u32 mark;
    u32 layers_mark, age, needed[3];        /* see mark_layers() */
    struct Effects still;
    struct Runs { u8 num, all, at[MOST_RUNS + 1]; } runs[3];    /* of layers, windows, backdrop; see put() */
} made[2] EWRAM;
static u32 rows_age EWRAM;                  /* goes up when the maps, `kinds` or `row_at` change, see mark_layers() */
static u32 same_lines;                  /* the colours and windows of the table being made are from before */
static u32 plan_number;                 /* goes up when the plans change */

COLD struct LineTable *next_table(void)
{
    next = next == line_tables ? line_tables + 1 : line_tables;
    made[next - line_tables].mark = made[next - line_tables].layers_mark = 0;
    return next;
}

COLD void make_spread(void)
{
    if (spread[1]) return;
    for (u32 k = 0; k < 256; k++)
        for (u32 b = 0; b < 8; b++) if (k >> b & 1) spread[k] |= 1u << (7 - b) * 4;
}

/* One 32-byte tile with four bit planes.  Returns 0 if there is nothing in it. */
ALONE u32 tile4(const u16 *from, volatile u32 *to)
{
    u32 any = 0;
    for (int y = 0; y < 8; y++) {
        u32 a = from[0], b = from[8];
        any |= a | b;
        *to++ = spread[a & 255] | spread[a >> 8] << 1 | spread[b & 255] << 2 | spread[b >> 8] << 3;
        from++;
    }
    return any;
}

/* The place for offset o of the console's sprite tiles.  It has 16 tiles in a row, the GBA 32:
 * the second half goes beside the first. */
u32 sprite_place(u32 o)
{
    u32 n = o >> 5;
    return SPRITE_TILES + ((n >> 4 & 15) << 5 | (n >> 8) << 4 | (n & 15)) * 32;
}

ALONE static u32 tile2(const u16 *from, volatile u32 *to)
{
    u32 any = 0;
    for (int y = 0; y < 8; y++) {
        u32 a = *from++;
        any |= a;
        *to++ = spread[a & 255] | spread[a >> 8] << 1;
    }
    return any;
}

int was_dark;
static int passed_over;                 /* there may be empty tiles that aren't in the lists */

/* Keeps the list of empty tiles. */
ALONE static void note_empty(u32 *list, u32 tile, u32 any)
{
    u32 bit = 1u << (tile & 31);
    if (!(list[tile >> 5] & bit) == !!any) return;      /* a clear bit: not empty */
    if (!any && lit && !all_new && !was_dark) {     /* a moving picture may have an empty tile for a while */
        passed_over = 1;
        return;
    }
    list[tile >> 5] ^= bit;
    recount = 1;
}

/* Convert the new tiles, as many as there is room for, or in the vertical blank (`direct`) all that are left.
 * Returns 1 if all are done. */
ALONE static int new_tiles(int direct)
{
    static u32 stopped, bits_left;
    for (u32 w = direct ? stopped : 0; w < 64; w++) {
        u32 bits = direct && w == stopped ? bits_left : vram_new[w];
        if (!bits) continue;
        for (u32 a = w << 10; bits; bits >>= 1, a += 32) {
            if (!(bits & 1)) continue;
            if (!direct && ready.words > most_tiles) {
                stopped = w;
                bits_left = bits << (a >> 5 & 31);
                return 0;
            }
            const u16 *from = (const u16 *)(vram + a);
            u32 o;
            if ((o = a - at.tiles) < num_tiles) note_empty(empty, o >> 5, tile4(from, direct ? VIDEO32(o) : room_for(o, 8)));
            if ((o = a - at.sprites) < 0x4000) {
                o = sprite_place(o);
                tile4(from, direct ? VIDEO32(o) : room_for(o, 8));
            }
            if ((o = a - at.tiles3) < 0x2000) {
                volatile u32 *to = direct ? VIDEO32(TILES3 + o * 2) : room_for(TILES3 + o * 2, 16);
                note_empty(empty3, o >> 4, tile2(from, to));
                note_empty(empty3, (o >> 4) + 1, tile2(from + 8, to + 8));
            }
        }
    }
    return 1;
}

/* Look at the new pieces of the maps for tiles with priority. */
ALONE static void count_priorities(void)
{
    for (int bg = 0; bg < 3; bg++)
        for (u32 n = 0; n < 64u << (at.wide >> bg & 1) << (at.tall >> bg & 1); n++) {
            u32 a = (at.map[bg] + n * 32) & 0xffff;
            if (!recount) {
                if (!vram_new[a >> 10]) { n |= 31; continue; }  /* maps start at a multiple of 1024 */
                if (!(vram_new[a >> 10] >> (a >> 5 & 31) & 1)) continue;
            }
            const u16 *from = (const u16 *)(vram + a);
            const u32 *list = bg == 2 ? empty3 : empty;
            u32 found = 0, most = bg == 2 ? 15 : 31;
            for (int k = 0; k < 16; k++) {
                u32 v = from[k];
                if (!(list[v >> 5 & most] >> (v & 31) & 1)) found |= v & 0x2000 ? 1 : 2;
            }
            kinds[bg][n] = (u8)found;
        }
    recount = 0;
}

/* Whether two pieces of video memory next to each other are new, one bit each. */
static u32 is_new(u32 a) { return vram_new[a >> 10 & 63] >> (a >> 5 & 31) & 3; }

/* Map entries: the console has flips in bits 14-15, priority in 13 and the palette in 10-12. */
void map_piece(int bg, const u32 *from, u32 o)
{
    u32 back = layers.back[bg], front = layers.front[bg], none = bg == 2 ? blank3 : blank, add = bg == 2 ? 0x80008000 : 0;
    u32 *to = room_for(maps + layers.slot[back] * MAP_SIZE + o, 8);
    u32 *to2 = front < 4 ? room_for(maps + layers.slot[front] * MAP_SIZE + o, 8) : 0;
    none |= none << 16;
    for (int k = 0; k < 8; k++) {       /* two at a time */
        u32 v = *from++, g = (v & 0x3ff03ff) | (v >> 4 & 0xc000c00) | (v << 2 & 0x70007000) | add;
        if (to2) {
            u32 high = (v >> 13 & 0x10001) * 0xffff;    /* all bits of those with priority */
            *to2++ = (g & high) | (none & ~high);
            g = (g & ~high) | (none & high);
        }
        *to++ = g;
    }
}

/* The left half of a row of a map with view.move: without the parts that are elsewhere, and with those that come here. */
FROM_FAST static void moved_row(u32 row, u32 a, u32 o)
{
    u32 line[16];
    u16 *to = (u16 *)line;
    const u16 *from = (const u16 *)(vram + a);
    for (u32 k = 0; k < 32; k++) to[k] = from[k];
    for (const Move *m = view.move; m->height; m++)
        if (row - m->row < m->height && !m->all) for (u32 k = 0; k < m->width; k++) to[m->column + k] = from[m->from_right ? m->column + m->width : m->column - 1];
    for (const Move *m = view.move; m->height; m++) {
        if (row - m->to_row >= m->height) continue;
        const u16 *source = from + (m->row - m->to_row) * 32 + m->column;
        for (u32 k = 0; k < m->width; k++) {
            if (source[k] == source[m->from_right ? m->width : -1] && !m->all) continue;
            if (m->mirror) to[m->to_column + m->width - 1u - k] = source[k] ^ 0x4000;
            else to[m->to_column + k] = source[k];
        }
    }
    map_piece(view.move_bg, line, o);
    map_piece(view.move_bg, line + 8, o + 32);
}
/* Whether a row like that, or one that a part of it comes from, is new. */
FROM_FAST static u32 moved_new(u32 row, u32 a)
{
    u32 bits = is_new(a);
    for (const Move *m = view.move; m->height; m++)
        if (row - m->to_row < m->height) bits |= is_new(a + (u32)(m->row - m->to_row) * 64);
    return bits;
}

/* Background mode 2, columns.c.  Most pictures have the same map as the one before. */
static struct { u32 mark, blank, plan, slots; } columns[2] EWRAM;
FROM_FAST static void in_columns(int bg, u32 new)
{
    u32 slots = maps | (u32)layers.back[bg] << 24 | (u32)layers.front[bg] << 27 | (u32)layers.slot[layers.back[bg]] << 30;
    if (new || all_new || columns[bg].blank != blank || columns[bg].plan != plan_number || columns[bg].slots != slots) columns[bg].mark = 0;
    columns[bg].mark = place_columns(bg, row_at[bg], needed[bg], columns[bg].mark);
    columns[bg].blank = blank;
    columns[bg].plan = plan_number;
    columns[bg].slots = slots;
    memset(row_at[bg], NO_ROW, 32);
    rows_age++;
}

/* Convert the rows that came into view, and what is new in the others. */
ALONE static void new_map_pieces(void)
{
    for (int bg = 0; bg < 3; bg++) {
        if (!(layers.used >> bg & 1)) continue;
        u32 wide = at.wide >> bg & 1;
        u32 any = due[bg], new = 0;
        for (u32 w = at.map[bg] >> 10, n = 2u << wide << (at.tall >> bg & 1); n--; w++) new |= vram_new[w & 63];
        any |= new;
        if ((frame_reg[5] & 7) == 2 && columns_move(bg)) in_columns(bg, new);
        else if (bg < 2) columns[bg].mark = 0;
        for (u32 s = 0; any && s < 32; s++) {
            u32 row = row_at[bg][s], all = due[bg] >> s & 1;
            if (row == NO_ROW) continue;
            u32 a = at.map[bg] + (row & 31) * 64 + ((row >> 5) << (11 + wide));
            for (u32 half = 0; half <= wide; half++, a += 0x800) {
                u32 bits = all ? 3 : is_new(a);
                int by_hand = view.move && bg == view.move_bg && !half;
                if (by_hand) bits |= moved_new(row, a);
                if (!bits) continue;
                if (!(needed[bg] >> s & 1) || ready.words > ROOM - 32) { row_at[bg][s] = NO_ROW; break; }
                if (by_hand) { moved_row(row, a, s * 64); continue; }
                if (bits & 1) map_piece(bg, (const u32 *)(vram + (a & 0xffff)), half * 0x800 + s * 64);
                if (bits & 2) map_piece(bg, (const u32 *)(vram + ((a + 32) & 0xffff)), half * 0x800 + s * 64 + 32);
            }
        }
        due[bg] = 0;
    }
}

/* The number of an empty tile, for the places a split layer leaves free. */
COLD static u32 find_empty(const u32 *list, u32 words)
{
    for (u32 k = 0; k < words; k++) if (list[k]) return k * 32 + (u32)__builtin_ctz(list[k]);
    return words * 32 - 1;
}

/* The console's sum of two colours, all three parts at once.  math: bit 7 takes the second away, bit 6 halves the result. */
static inline u32 mix_colours(u32 a, u32 b, u32 math)
{
    u32 invert = math & 0x80 ? 0x7fff : 0, sum, over;
    if ((math & 0xc0) == 0x40) return ((a ^ b) & 0x7bde) / 2 + (a & b);
    a ^= invert;                        /* a - b is ~(~a + b) */
    u32 green = (a & 0x03e0) + (b & 0x03e0);    /* on its own, and red and blue: so no carry gets into another part */
    sum = a + b;
    over = ((sum - green) & 0x8020) | (green & 0x0400);
    sum = ((sum - over) | (over - (over >> 5))) ^ invert;       /* a part that is over 31 becomes 31 */
    return math & 0x40 ? sum >> 1 & 0x3def : sum;
}

enum { FULL = 0xff00 };                 /* window 2 from 0 to 255 */
/* Whether the fixed colour can show in a line, outside of window 1. */
static u32 colour_added(const LineRegs *l)
{
    return plans[l->set].adds >> (l->windows >> 16 == FULL ? 1 : 2) & 1;
}

/* Which layers get the fixed colour added or taken away (bits as in $2131).  Under water nearly all do.  It changes
 * a little from line to line; here everything but the backdrop gets the one of the middle line.
 * With the sub screen chosen, it is that screen's backdrop.  If no layer is on it and it is taken away, the layers get it
 * all the same: the dark Subspace of Super Mario Bros. 2.  (What is added there is mixed by the GBA, see plan.c.) */
static u32 tinted(const LineRegs *l)
{
    const RegSet *r = &reg_sets[l->set];
    if (!colour_added(l) || (r->select & 2 && (!(r->math & 0x80) || r->sub & 0x1f))) return 0;
    return r->math & 0x1f;
}

ALONE static void put_colours(u16 *to, const u16 *from, int num, u32 tint, u32 math)
{
    while (num--) { *to++ = (u16)dim_colour(math ? mix_colours(*from, tint, math) : *from); from++; }
}

COLD static void palettes(int all)
{
    enum { BAR_LINE = 20 };
    static u32 old_tint;
    const u16 *c = (const u16 *)ppu.cgram;
    const LineRegs *l = line_regs(middle_row());
    const RegSet *bar = &reg_sets[line_regs(BAR_LINE)->set];
    u32 on = tinted(l), tint = on ? l->fixed : 0, key;
    u32 math = reg_sets[l->set].math & (reg_sets[l->set].select & 2 ? 0x80 : 0xc0);    /* a backdrop is never halved */
    if (bar->mode & 8) on = (on & ~4u) | (on & bar->math & 4);      /* the status bar can stay as it is in the dark */
    key = tint | (on | math) << 16;
    u32 fresh = all || key != old_tint ? ~0u : new_cgram;
    new_colours = fresh != 0;
    new_cgram = 0;
    if (!new_colours) return;
    old_tint = key;
    if (!tint && !math) on = 0;
    math |= 0x100;
    /* The layers have the first half, BG3 also the first 32, four for each palette; the sprites have the second half. */
    for (u32 k = 0; fresh; k++, fresh >>= 1, c += 8) {
        if (!(fresh & 1)) continue;
        put_colours(colours + (k < 16 ? k : k + 16) * 8, c, 8, tint, on & (k < 16 ? 1 : k < 24 ? 0 : 16) ? math : 0);
        if (k < 4) for (u32 half = 0; half < 2; half++) put_colours(colours + 128 + (2 * k + half) * 16, c + 4 * half, 4, tint, on & 4 ? math : 0);
    }
}

/* Returns which of the console's four priorities are in use.  `sprites_shown` lists the sprites that are on the screen. */
u8 sprites_shown[129];
u32 list_sprites(void)
{
    static const u8 sizes[8][2] = {{0, 1}, {0, 2}, {0, 3}, {1, 2}, {1, 3}, {2, 3}, {2, 3}, {2, 2}};
    const u8 *size = sizes[frame_reg[1] >> 5];
    u32 first = frame_reg[3] & 0x80 ? frame_reg[2] >> 1 : 0, seen = 0, blend = blend_sprites ? 0x400 : 0;
    int most = -(8 << (size[0] > size[1] ? size[0] : size[1])), end = view.rows ? 224 : ROWS;
    u32 below = (u32)(end + view.top), above = (u32)(256 + view.top + most) - below;    /* most are out of sight there */
    u8 *shown = sprites_shown;
    if (below > 240) below = 240, above = (u32)(16 + view.top + most);
    for (u32 k = 0; k < 128; k++) {
        u32 n = (first + k) & 127;
        const u8 *o = ppu.oam + n * 4;
        u32 *to = sprite_list[k];
        if (o[1] - below <= above) { to[0] = 0x200; continue; }
        int y = o[1] - view.top;
        if (y >= 240 - view.top) y -= 256;
        u32 high = (u32)ppu.oam[0x200 + n / 4] >> (n & 3) * 2, s = size[high >> 1 & 1];
        int x = o[0] - (int)(high & 1) * 256 - view.left, wide = 8 << s;
        if (y <= -wide || x >= COLUMNS || x <= -wide) { to[0] = 0x200; continue; }
        u32 v = o[3];
        seen |= 1u << (v >> 4 & 3);
        *shown++ = (u8)k;
        to[0] = (u32)(y & 255) | (v & 8 ? blend : 0) | ((u32)(x & 511) | (v >> 6) << 12 | s << 14) << 16;
        to[1] = ((o[2] >> 4) << 5 | (v & 1) << 4 | (o[2] & 15) | (u32)sprite_depth[v >> 4 & 3] << 10 | (v >> 1 & 7) << 12);
    }
    *shown = NONE;
    return seen;
}

/* What kinds of tiles a layer has in a row of its map, in the at most 48 entries on the screen: they begin at entry x * 16. */
#define PART(x) (((x) & 1) | ((x) & 2) * wide)
static inline u32 kinds_in_row(int bg, u32 row, u32 h)
{
    const u8 *in = kinds[bg] + (row & 31) * 2;
    u32 x = h >> 7 & 7, wide = at.wide >> bg & 1 ? 32 : 0;
    if (row >> 5) in += wide ? 128 : 64;
    return in[PART(x)] | in[PART(x + 1)] | in[PART(x + 2)];
}

static inline u32 map_row(int bg, u32 line) { return line >> 3 & (at.tall >> bg & 1 ? 63 : 31); }

static inline int in_box(int row) { return row >= view.box_top && row <= view.box_bottom; }

/* Where BG3 goes with a box: the row for line y below the status bar.  Above the box it has what comes after it, which is empty. */
FROM_FAST static int with_box(int y, int normal)
{
    if (view.text_rows) return view.text_rows[y];
    int bar = view.bar_rows > view.high_rows ? view.bar_rows : view.high_rows;
    if (y < bar) return normal;
    return y + view.box_up >= view.box_top ? y + view.box_up : y - bar + view.box_bottom + 1;
}

FROM_FAST static int until_box(int y, int stop)
{
    if (view.text_rows) {
        int n = y + 1;
        while (n < stop && view.text_rows[n] == view.text_rows[y] + n - y) n++;
        return n;
    }
    int begins = view.box_top - view.box_up;
    return y < begins && stop > begins ? begins : stop;
}

/* Which kinds of tiles the layers have on the screen; `both` counts the rows with both. */
ALONE static void look_at_rows(int *both)
{
    const int plain = !view.rows && !view.high_rows && !view.low_rows;
    int y = view.bar_rows, next_y;
    if (view.bar_text && view.top < view.bar_from + view.bar_text) y = view.bar_from + view.bar_text - view.top;
    next_y = y;
    do {                                        /* a part of the screen with the same scroll positions at a time */
        int row = console_row(y);
        const LineRegs *l = line_regs(row);
        const int end = place_from[l->place + 1];
        for (int bg = affine && is_mode7(l->set) ? 3 : 0; bg < 3; bg++) {
            u32 x = l->h[bg] >> 7, wide = at.wide >> bg & 1 ? 32 : 0, any = 0, num = 0;
            u32 a = PART(x), b = PART(x + 1), c = PART(x + 2);
            const int v = l->v[bg] + 1, boxed = bg == 2 && view.box_text;
            const u8 *in = kinds[bg];
            next_y = y;
            if (plain && !boxed) {              /* one row of the map after the other */
                const int last = (end - view.top < ROWS ? end - view.top : ROWS) - 1, tall = at.tall >> bg & 1 ? 63 : 31;
                u32 m = (u32)(row + v) >> 3;
                for (;; m++) {
                    const u8 *at_row = in + (m & 31) * 2 + ((m & (u32)tall) >> 5) * (wide ? 128 : 64);
                    u32 k = at_row[a] | at_row[b] | at_row[c];
                    any |= k;
                    num += k == 3;
                    if (next_y == ROWS - 1) { next_y = ROWS; break; }
                    next_y += 8;
                    if (next_y > ROWS - 1) { next_y = ROWS - 1; m = ((u32)(next_y + view.top + v) >> 3) - 1; }
                    if (next_y > last) break;
                }
            } else for (int r = row; ; r = plain ? next_y + view.top : console_row(next_y)) {
                if (next_y != y && r >= end) break;
                u32 m = (u32)((boxed ? with_box(next_y, r) : r) + v) >> 3;
                const u8 *at_row = in + (m & 31) * 2;
                if (m & 32 && at.tall >> bg & 1) at_row += wide ? 128 : 64;
                u32 k = at_row[a] | at_row[b] | at_row[c];
                any |= k;
                num += k == 3;
                if (next_y == ROWS - 1) { next_y = ROWS; break; }
                next_y += 8;
                if (next_y > ROWS - 1) next_y = ROWS - 1;
            }
            seen[bg] |= (u8)any;
            both[bg] += (int)num;
        }
        if (next_y == y) next_y = y == ROWS - 1 ? ROWS : y + 8 > ROWS - 1 ? ROWS - 1 : y + 8;      /* mode 7: no layers */
        y = next_y;
    } while (y < ROWS);
}

/* The row of the GBA's map that shows this row of the console's. */
static u32 need_row(int bg, u32 row)
{
    u8 *at = row_at[bg];
    u32 s = row & 31, taken = needed[bg];
    if (at[s] != row) {
        if (taken >> s & 1) {           /* a status bar can be from another part of the map */
            for (s = 31; s && at[s] != row; s--) ;
            if (at[s] != row) for (s = 31; s && taken >> s & 1; s--) ;
        }
        if (at[s] != row) { at[s] = (u8)row; due[bg] |= 1u << s; }
    }
    needed[bg] = taken | 1u << s;
    return s;
}

static u32 window(u32 left, u32 right)
{
    int a = (int)left - view.left, b = (int)right + 1 - view.left;
    if (a < 0) a = 0;
    if (b > COLUMNS) b = COLUMNS;
    return b > a ? (u32)(a << 8 | b) : 0;
}

static struct Effects still;            /* for the whole picture, if not `wide` */

/* A table has the values of all lines only if many of them differ (`all`).  Otherwise just the first line of each group of
 * equal ones is written, and `at` lists these. */
enum { LAYERS, WINDOWS, BACKDROP };

/* The same 24 bytes for each of a number of lines. */
static inline __attribute__((always_inline)) void fill(void *to, const void *from, int num)
{
    __asm__ volatile("ldmia %1, {r3-r8}\n1:\tstmia %0!, {r3-r8}\n\tsubs %2, %2, #1\n\tbne 1b" : "+r"(to), "+r"(from), "+r"(num)
                     : : "r3", "r4", "r5", "r6", "r7", "r8", "cc", "memory");
}

ALONE static void copies(u32 which, int from, const void *v, int num)
{
    if (which == LAYERS) fill(next->line + from, v, num);
    else if (which == WINDOWS && wide) fill(next->effects + from, v, num);
    else for (u16 *to = (which == WINDOWS ? next->window : next->backdrop) + from, *end = to + num; to < end; ) *to++ = *(const u16 *)v;
}

/* Writes the lines that put() left out, up to `end`. */
FROM_FAST static void need_all(u32 which, int end)
{
    struct Runs *r = &made[next - line_tables].runs[which];
    if (r->all) return;
    r->all = 1;
    r->at[r->num] = (u8)end;
    for (u32 k = 0; k < r->num; k++) {
        int from = r->at[k], num = r->at[k + 1] - from;
        if (which == LAYERS) { struct Line v = next->line[from]; copies(which, from, &v, num); }
        else if (which == WINDOWS && wide) { struct Effects v = next->effects[from]; copies(which, from, &v, num); }
        else { u16 v = (which == WINDOWS ? next->window : next->backdrop)[from]; copies(which, from, &v, num); }
    }
}

/* The same value for a number of lines, from the top of the screen to its bottom. */
SMALL static void put(u32 which, int from, const void *v, int num)
{
    struct Runs *r = &made[next - line_tables].runs[which];
    if (!r->all) {
        if (which && r->num && !(which == WINDOWS && wide)) {   /* often the next one is the same */
            if ((which == WINDOWS ? next->window : next->backdrop)[r->at[r->num - 1]] == *(const u16 *)v) return;
        }
        if (r->num == MOST_RUNS) need_all(which, from);
        else { r->at[r->num++] = (u8)from; num = 1; }
    }
    copies(which, from, v, num);
}

/* Of the water that was seen last, a bit each: its palettes, and the KBs of BG3's tiles that it is in, empty tiles too. */
static u32 wet_banks, wet_tiles;

/* The register sets where water() has something to do. */
COLD static u32 wet_sets(void)
{
    u32 wet = 0;
    for (u32 k = 0; k < num_sets; k++) if (is_water(&reg_sets[k]) && (plans[k].blend & 0x20ff) > 0x2000 && plans[k].adds && !plans[k].unused) wet |= 1u << k;
    return wet;
}

/* Goes up when the map or these tiles of BG3 change. */
COLD static u32 water_age(int wet)
{
    static u32 age, dry;                        /* dry: nobody has looked for a while */
    if (!wet) { dry = 1; return 0; }
    u32 new = dry, map = (u32)at.map[2] >> 10, tiles = at.tiles3 >> 10;
    for (u32 w = 0, n = 2u << (at.wide >> 2 & 1) << (at.tall >> 2 & 1); w < n; w++) new |= vram_new[(map + w) & 63];
    for (u32 w = 0; w < 16; w++) if (wet_tiles >> w & 1) new |= vram_new[(tiles + w) & 63];
    dry = 0;
    if (new) age++;
    return age;
}

/* A number for everything that the colours and windows of the lines depend on. */
COLD static u32 mark_lines(void)
{
    const u32 *v = (const u32 *)&view, also[] = {*(u16 *)ppu.cgram, lit, (u32)affine, (u32)wide, plan_number, frame_reg[6]};
    u32 mark = 1, wet = wet_sets(), age = water_age(wet != 0);
#define ADD(x) mark = (mark ^ (x)) * 0x01000193u, mark ^= mark >> 15
    for (u32 k = 0; k < sizeof view / 4; k++) ADD(v[k]);
    for (u32 k = 0; k < sizeof also / 4; k++) ADD(also[k]);
    for (u32 k = 0; ; k++) {
        if (!k || kept[k].windows != kept[k - 1].windows || kept[k].fixed != kept[k - 1].fixed || kept[k].set != kept[k - 1].set) {
            ADD(kept[k].windows);
            ADD(kept[k].fixed | (u32)kept[k].set << 16 | (u32)kept_from[k] << 24);
        }
        if (wet >> kept[k].set & 1) ADD((((u32)kept[k].h[2] + (u32)view.left) >> 3 & 63) | (u32)kept[k].v[2] << 6 | (u32)kept_from[k] << 24);
        if (kept_from[k + 1] >= 224) break;
    }
    if (wet) {
        ADD(age);
        ADD((u32)at.map[2] | at.tiles3 << 16);
        ADD((u32)at.wide | (u32)at.tall << 8);
        ADD(wet_banks | wet_tiles << 8);
        for (u32 k = 0; k < 8; k++) if (wet_banks >> k & 1) { ADD(((const u32 *)ppu.cgram)[k * 2]); ADD(((const u32 *)ppu.cgram)[k * 2 + 1]); }
    }
#undef ADD
    return mark | 1;
}

/* The wave goes into the tables that are made without it. */
FROM_FAST static void wave_in_parts(u32 bg, u32 n, u32 f, u32 left)
{
    struct Line *line = next->line;
    for (int y = 0; y < ROWS; y++, line++) {
        int row = y < view.bar_rows && bg == 2 ? view.bar_from + y : console_row(y);
        if (row >= wave.from) *(u16 *)&line->scroll[n] = *(u16 *)&line->scroll[f] = (u16)((wave.h[row] + left) & 0x1ff);
    }
}
ALONE static void wave_lines(void)
{
    u32 bg = wave.on - 1u, n = layers.back[bg], f = layers.front[bg], left = (u32)view.left;
    if (!(layers.used >> bg & 1)) return;
    need_all(LAYERS, ROWS);
    if (f > 3) f = n;
    if (view.rows || view.high_rows || view.low_rows || (view.bar_rows && bg == 2)) { wave_in_parts(bg, n, f, left); return; }
    int y = wave.from > view.top ? wave.from - view.top : 0;
    const u16 *h = wave.h + view.top + y;
    struct Line *line = next->line + y, *end = next->line + ROWS;
    f -= n;
    for (u32 *to = &line->scroll[n]; line < end; line++, to += sizeof *line / 4) *(u16 *)to = *(u16 *)(to + f) = (u16)((*h++ + left) & 0x1ff);
}

/* The line of the GBA that shows a row of the console's; a and r: one that is known. */
#define LINE(to, a, r) (skips ? row_place[to] : (a) + (to) - (r))
/* The colours and windows of the lines from y to stop, which begin with those of l: what can differ in each line.
 * p, q: the plan for them, and that of a status bar in front of them.  Returns 0 if it needs `wide`. */
SMALL static int colour_lines(int y, int stop, const LineRegs *l, const Plan *p, const Plan *q, int bar, struct Effects *now, int *varies)
{
    int row = console_row(y), skips = view.rows && !((frame_reg[6] >> 4) && (frame_reg[6] & 7)), varied = *varies;
    u32 black = *(u16 *)ppu.cgram;
    struct Effects e = *now;
    const RegSet *r = &reg_sets[l->set];
    u32 how = r->math & (r->select & 2 ? 0x80 : 0xc0), c = 0, colour = ~0u, windows = 0, part2 = 0;
    u32 in = q->show[0] | (u32)q->show[1] << 8, more = 0, out = 0, adds = 0, seen_adds = p->adds;
    if (affine && bar && is_mode7(l->set)) {        /* the bar is in front of it */
        q = p;
        more = 1u << layers.back[2];
        in = p->show[0] | more | (p->show[1] | more) << 8;
    }
    const u16 show1 = (u16)(q->show[1] | more), show2 = (u16)(q->show[2] | more);
    if (y && (in != e.in || q->blend != e.blend || q->amounts != e.amounts)) varied = 1;
    e.in = (u16)in;
    e.blend = q->blend;
    e.amounts = q->amounts;
    e.fade = q->fade;
    if (!(r->math & 0x20)) seen_adds = 0;
    for (int n = y, run; n < stop; n += run) {
        int r = skips ? view.rows[n] : row + n - y;
        u32 k = kept_at[r];
        run = LINE(kept_from[k + 1], n, r) - n;
        if (run > stop - n) run = stop - n;
        l = &kept[k];
        if (l->windows != windows || n == y) {
            u32 full2 = (windows = l->windows) >> 16 == FULL;
            part2 = !full2 && show1 != show2 && l->left2 <= l->right2;
            adds = seen_adds >> (full2 ? 1 : 2) & 1;
            if ((seen_adds & 1) && window(windows & 255, windows >> 8 & 255)) adds = 1;    /* plan.c makes it black outside */
            out = full2 ? show1 : show2;
            e.h[0] = (u16)((in & 0xff) != out || part2 ? window(windows & 255, windows >> 8 & 255) : 0);
            if (n && out != e.out) varied = 1;
            e.out = (u16)out;
            e.h[1] = (u16)(part2 ? window(l->left2, l->right2) : 0);
            varied |= (int)part2;
            if (!wide && varied) { wide = 1; return 0; }
        }
        u32 add = adds ? l->fixed : 0x8000;
        if (add != colour) {
            colour = add;
            c = p->unused ? 0 : dim_colour(adds ? mix_colours(black, add, how) : black);
        }
        u16 back = (u16)c;
        put(BACKDROP, n, &back, run);
        put(WINDOWS, n, wide ? (void *)&e : e.h, run);
    }
    *now = e;
    *varies = varied;
    return 1;
}

/* Makes the tables for all lines.  Returns 0 if they need struct Effects, but `wide` isn't set. */
SMALL static int lines(u32 mark)
{
    const u8 *reg = frame_reg;
    int mosaic = (reg[6] >> 4) + 1, stop, varied = 0;
    u32 control[4], blocky = mosaic > 1 ? reg[6] & 7 : 0;
    struct Line now = {{0}, {0}};
    struct Made *m = &made[next - line_tables];
    u32 again = m->mark == mark;
    same_lines = again;
    struct Effects e = {{0, 0}, {ROWS, ROWS}, 0, 0, (u16)(reg[6] >> 4), 0, 0, 0, 0, 0};
    for (u32 k = LAYERS; k <= (again ? LAYERS : BACKDROP); k++) m->runs[k].num = m->runs[k].all = 0;
    m->runs[LAYERS].all = blocky != 0;
    needed[0] = needed[1] = needed[2] = 0;
    for (u32 n = 0; n < 4; n++) {
        u32 bg = layers.bg[n];
        control[n] = bg > 2 ? 0 : (maps / 0x800 + layers.slot[n] * 2u) << 8 | (reg[6] >> bg & 1) << 6 | (at.wide >> bg & 1) << 14
            | (bg == 2 ? 2 << 2 : 0);
    }
    /* Groups of lines in which only the colour and the windows change. */
    for (int y = 0; y < ROWS; y = stop) {
        int row = console_row(y), until[3] = {y, y, y}, next_y, skips = view.rows && !blocky;
        stop = y < view.high_rows ? view.high_rows : ROWS - view.low_rows;
        if (y >= stop) stop = ROWS;
        if (view.rows && blocky) for (int n = y + 1; n < stop; n++) if (view.rows[n] != row + n - y) stop = n;
        if (view.box_text) stop = until_box(y, stop);
        const LineRegs *l = line_regs(row), *bar = 0;
        const Plan *p = &plans[l->set], *q = p;
        if (stop > LINE(place_from[l->place + 1], y, row)) stop = LINE(place_from[l->place + 1], y, row);
        if (y < view.bar_rows) {        /* BG3 in front of everything, with the rest as it is behind it */
            bar = line_regs(view.bar_from + y);
            q = &plans[bar->set];
            if (stop > view.bar_rows) stop = view.bar_rows;
            if (stop > place_from[bar->place + 1] - view.bar_from) stop = place_from[bar->place + 1] - view.bar_from;
        }
        if (affine) now.control[2] = (u16)affine_control(l->set);
        /* The layers: a new row of tiles begins at another line in each of them. */
        for (int a = y; a < stop; a = next_y) {
            next_y = stop;
            for (int bg = 0; bg < 3; bg++) {
                if (!(layers.used >> bg & 1)) continue;
                if (until[bg] <= a) {
                    const LineRegs *from = l;
                    if (affine && is_mode7(l->set) && !(bar && bg == 2)) { until[bg] = stop; continue; }
                    int r = skips ? view.rows[a] : row + a - y, back = 0, left;
                    const u8 *depth = p->depth[bg];
                    if (bar && bg == 2) {
                        static const u8 front[2] = {0, 0};
                        from = bar;
                        r = view.bar_from + a;
                        depth = front;
                    } else if (bg == 2 && view.box_text) from = line_regs(r = with_box(a, r));
                    const int hidden = bg == 2 && view.bar_text && r < view.bar_from + view.bar_text;
                    if (hidden) r &= 7;         /* the text's place on the console: empty rows from above it */
                    /* The rows of large pixels are made here, because they must begin at the console's row 0. */
                    if (blocky >> bg & 1) back = r % mosaic;
                    u32 line = (u32)(r - back + 1 + from->v[bg]), mapped = map_row(bg, line);
                    left = blocky >> bg & 1 ? mosaic - back : 8 - (int)(line & 7);
                    until[bg] = LINE(r + left, a, r);
                    u32 n = layers.back[bg], f = layers.front[bg];
                    u32 scroll = ((from->h[bg] + (u32)view.left) & 0x1ff)
                        | ((need_row(bg, mapped) * 8 + (line & 7) - (u32)a) & 0xff) << 16;
                    now.scroll[n] = scroll;
                    if (f < 4) {
                        now.scroll[f] = scroll;
                        now.control[f] = (u16)(control[f] | depth[0]);
                        now.control[n] = (u16)(control[n] | depth[1]);
                    } else now.control[n] = (u16)(control[n]
                        | depth[seen[bg] == 3 ? kinds_in_row(bg, mapped, from->h[bg]) != 1 : seen[bg] != 1]);
                    /* Mostly the next rows go on where this one ends, and nothing changes. */
                    if (skips || hidden || blocky >> bg & 1) continue;
                    const int look = f > 3 && seen[bg] == 3 && depth[0] != depth[1], one = now.control[n] == (u16)(control[n] | depth[0]);
                    const u8 *there = row_at[bg];
                    int y2 = until[bg];
                    for (; y2 < stop; y2 += 8) {
                        mapped = map_row(bg, line += 8);
                        u32 s = mapped & 31;
                        if (there[s] == mapped) needed[bg] |= 1u << s;
                        else s = need_row(bg, mapped);
                        if (((s * 8 - (u32)y2) & 0xff) != scroll >> 16) break;
                        if (look && (kinds_in_row(bg, mapped, from->h[bg]) == 1) != one) break;
                    }
                    until[bg] = y2;
                }
            }
            for (int bg = 0; bg < 3; bg++) if (layers.used >> bg & 1 && next_y > until[bg]) next_y = until[bg];
            if (skips) {
                for (int k = a, from = a; k < next_y; from = k) {
                    int r = view.rows[k];
                    while (++k < next_y && view.rows[k] == r + k - from) ;
                    put(LAYERS, from, &now, k - from);
                    if (k == ROWS) break;
                    u32 more = (u32)(view.rows[k] - r - (k - from)) << 16;      /* the rows that are left out here */
                    if (more) for (u32 n = 0; n < 4; n++) now.scroll[n] = (now.scroll[n] & 0xffff) | ((now.scroll[n] + more) & 0xff0000);
                }
                continue;
            }
            if (!blocky) {
                put(LAYERS, a, &now, next_y - a);
                continue;
            }
            for (int k = a; k < next_y; k++) {      /* the same row again in each line */
                next->line[k] = now;
                for (u32 n = 0; n < 4; n++)
                    if (blocky >> layers.bg[n] & 1) now.scroll[n] = (now.scroll[n] & 0xffff) | ((now.scroll[n] - 0x10000) & 0xff0000);
            }
        }

        if (!again && !colour_lines(y, stop, l, p, q, bar != 0, &e, &varied)) return 0;
    }
    if (wave.on) wave_lines();
    if (!again) {
        m->mark = mark;
        m->still = e;
        if (wide && !varied) wide = 2;  /* not needed for the next picture */
    }
    still = m->still;
    return 1;
}

/* A still picture has the same scroll positions and rows of tiles in every line as the one before, and so has the table that
 * was made two pictures ago.  mark_layers() is a number for what lines() makes the layers' part of a table from, beyond what
 * mark_lines() looks at. */
u32 rows_made EWRAM;                        /* view.c: goes up when the rows of view.rows are other ones */

COLD static u32 mark_layers(void)
{
    u32 mark = rows_made ^ (u32)seen[0] << 8 ^ (u32)seen[1] << 16 ^ (u32)seen[2] << 24;
    if (affine || wave.on || view.text_down || ((frame_reg[6] >> 4) && (frame_reg[6] & 7))) return 0;   /* changed after lines() */
#define ADD(x) mark = (mark ^ (x)) * 0x01000193u, mark ^= mark >> 15
    for (u32 place = 0, row; (row = place_from[place]) < 224; place++) {    /* in one of these, only colours and windows change */
        const LineRegs *l = line_regs((int)row);
        ADD(l->h[0] | (u32)l->h[1] << 16);
        ADD(l->h[2] | (u32)l->v[0] << 16);
        ADD(l->v[1] | (u32)l->v[2] << 16);
        ADD(l->set | row << 8);
    }
#undef ADD
    return mark | 1;
}

/* Whether a map has something new. */
COLD static u32 maps_new(void)
{
    u32 new = 0;
    for (int bg = 0; bg < 3; bg++)
        for (u32 w = at.map[bg] >> 10, n = 2u << (at.wide >> bg & 1) << (at.tall >> bg & 1); n--; w++) new |= vram_new[w & 63];
    return new;
}

/* The tables for all lines: those of two pictures ago, if they would be the same, or new ones. */
COLD static void all_lines(void)
{
    struct Made *m = &made[next - line_tables];
    u32 mark = mark_lines(), layers_mark = mark_layers();
    if (layers_mark && m->layers_mark == layers_mark && m->mark == mark && m->age == rows_age) {
        same_lines = 1;
        still = m->still;
        for (u32 bg = 0; bg < 3; bg++) needed[bg] = m->needed[bg];
        return;
    }
    m->layers_mark = 0;
    if (!lines(mark)) lines(mark_lines());
    for (u32 bg = 0; bg < 3; bg++) if (layers.used >> bg & 1 && due[bg]) rows_age++;      /* rows have another place now */
    m->layers_mark = layers_mark;
    m->age = rows_age;
    for (u32 bg = 0; bg < 3; bg++) m->needed[bg] = needed[bg];
}

/* Whether BG3 has something in most rows of the view. */
COLD int mostly_water(void)
{
    int rows = 0;
    for (int y = 0; y < ROWS; y += 8) {
        int first = console_row(y);
        const LineRegs *l = line_regs(first);
        u32 row = map_row(2, (u32)first + 1 + l->v[2]), column = ((u32)l->h[2] + (u32)view.left) >> 3 & (at.wide & 4 ? 63 : 31);
        u32 t = *(const u16 *)(vram + at.map[2] + ((row & 31) * 32 + (column & 31) + (column & 32) * 32 + ((row & 32) << (at.wide & 4 ? 6 : 5))) * 2);
        const u32 *dots = (const u32 *)(vram + ((at.tiles3 + (t & 0x3ff) * 16) & 0xffff));
        rows += (dots[0] | dots[1] | dots[2] | dots[3]) != 0;
    }
    return rows > ROWS / 16;
}

/* Where BG3 is mixed half and half but only the fixed colour is behind it, the console adds this colour without halving:
 * the water in Super Mario Bros. 3.  With a backdrop of twice the fixed colour plus the water's, half of the sum is right.
 * The water has nearly one colour in a line, so its first dot is good enough.  Lines without water keep the fixed colour. */
__attribute__((noinline, target("thumb"), section(".cold"))) static void water(void)
{
    const u16 *c = (const u16 *)ppu.cgram, *map = (const u16 *)(vram + at.map[2]);
    u32 wet = wet_sets();
    if (!wet || same_lines) return;             /* mark_lines() is also about the water */
    need_all(BACKDROP, ROWS);
    /* What the eight rows of these tiles gave with this fixed colour: below the surface all lines have the same ones. */
    enum { UNKNOWN = 1 << 16, DRY = 2 << 16 };
    u32 known[8], known_fixed = ~0u, known_num = 0, from = ~0u, mixed = 0, banks = 0, tiles = 0;
    const u16 *known_tile[4] = {0};
    u8 known_how[4] = {0};
    int whole = -1;                             /* the row where a run of eight such lines ended */
    /* In steps of lines that show the same row of tiles; most have no water, or one tile all over. */
    for (int y = 0, run; y < ROWS; y += run) {
        int first = console_row(y), edge = y < view.high_rows ? view.high_rows : y < ROWS - view.low_rows ? ROWS - view.low_rows : ROWS;
        const LineRegs *l = line_regs(first);
        u32 line = (u32)first + 1 + l->v[2], x = ((u32)l->h[2] + (u32)view.left) >> 3, row = map_row(2, line), num = 0, last = ~0u;
        const u16 *tile[4];
        u8 how[4];                              /* the first of its colours, and 1 if it is upside down */
        run = 8 - (int)(line & 7);
        if (run > place_from[l->place + 1] - first) run = place_from[l->place + 1] - first;
        if (run > edge - y) run = edge - y;
        if (view.rows) run = 1;
        if (!(wet >> l->set & 1)) continue;
        for (u32 n = 0; n < 4; n++) {
            u32 column = (x + n * 7) & (at.wide & 4 ? 63 : 31);
            u32 t = map[(row & 31) * 32 + (column & 31) + (column & 32) * 32 + ((row & 32) << (at.wide & 4 ? 6 : 5))];
            if (t == last) continue;
            last = t;
            const u32 *dots = (const u32 *)(vram + ((at.tiles3 + (t & 0x3ff) * 16) & 0xffff));
            tiles |= 1u << (t >> 6 & 15);
            if (!(dots[0] | dots[1] | dots[2] | dots[3])) continue;
            tile[num] = (const u16 *)dots;
            banks |= 1u << (t >> 10 & 7);
            how[num++] = (u8)((t >> 8 & 0x1c) | t >> 15);
        }
        if (!num) continue;
        int same = num == known_num;
        for (u32 n = 0; n < num; n++) {
            same &= known_tile[n] == tile[n] && known_how[n] == how[n];
            known_tile[n] = tile[n];
            known_how[n] = how[n];
        }
        known_num = num;
        if (!same) known_fixed = ~0u;
        else if (run == 8 && whole == y && first >= 8 && kept_at[first - 8] == kept_at[first + 7]) {     /* the same again */
            memcpy(next->backdrop + y, next->backdrop + y - 8, 8 * sizeof *next->backdrop);
            whole = y + 8;
            continue;
        }
        whole = run == 8 ? y + 8 : -1;
        for (int k = 0; k < run; k++) {
            u32 dot = 0, fixed = line_regs(first + k)->fixed, at_row = (line + (u32)k) & 7;
            if (fixed != known_fixed) {
                known_fixed = fixed;
                for (u32 n = 0; n < 8; n++) known[n] = UNKNOWN;
            }
            if (known[at_row] == UNKNOWN) {
                for (u32 n = 0; n < num && !dot; n++) {
                    u32 b = tile[n][how[n] & 1 ? 7 - at_row : at_row];
                    dot = (b >> 3 & 1) | (b >> 10 & 2);
                    if (dot) dot += how[n] & 0x1c;
                }
                if (dot && from != (fixed | dot << 16)) {
                    from = fixed | dot << 16;
                    mixed = dim_colour(mix_colours(mix_colours(fixed, fixed, 0), c[dot], 0));
                }
                known[at_row] = dot ? mixed : DRY;
            }
            if (known[at_row] < UNKNOWN) next->backdrop[y + k] = (u16)known[at_row];
        }
    }
    if (banks != wet_banks || tiles != wet_tiles) made[next - line_tables].mark = 0;    /* made without looking at these */
    wet_banks = banks;
    wet_tiles = tiles;
}

/* The tables being sent, by DMA channels 0, 1 and 3 (2 is for sound).  Either one line of a table goes to the hardware after
 * each line of the picture, or, if only a few lines differ from the one before, just these: on_line() asks for each of them
 * when the line before it begins, and the DMA waits for the end of that line. */
static struct Sent {
    const u8 *from, *first, *at;        /* the lines that differ, and the next one of them; the last is NONE */
    u32 to;
    u16 words, step;
    u32 line;                           /* *at */
} sent[4];
static const u8 no_lines[1] = {NONE};
static u8 sound_waits;

SMALL static void send(int channel)
{
    struct Sent *s = &sent[channel];
    u32 d = 0xb0 + (u32)channel * 12;
    REG16(d + 10) = 0;
    for (u32 k = 0; k < s->step; k += 2) *(volatile u16 *)(s->to + k) = *(const u16 *)(s->from + k);    /* the first line */
    REG32(d) = (u32)(s->from + s->step);
    REG32(d + 4) = s->to;
    REG16(d + 8) = (u16)(s->words ? s->words : 1);
    s->at = s->first;
    s->line = *s->at;
    if (s->first == no_lines) REG16(d + 10) = (u16)(0xa260 | (s->words ? 0x400 : 0));   /* on, each horizontal blank, back to the start */
}

/* Words: 0 for half a word.  Lines: those that differ from the one before, or 0 to send all. */
COLD void every_line(int channel, const void *from, u32 to, int words, const u8 *lines)
{
    struct Sent *s = &sent[channel];
    s->to = to;
    s->words = (u16)words;
    s->step = (u16)(words ? words * 4 : 2);
    s->from = from;
    s->first = lines ? lines : no_lines;
    send(channel);
}

COLD void stop_lines(void)
{
    for (int n = 0; n < 4; n++) if (n != 2) { sent[n].from = 0; sent[n].line = NONE; REG16(0xba + n * 12) = 0; }
}

/* At the start of each vertical blank, called by interrupt() in mix.s. */
SMALL void on_blank(void)
{
    sound_blank();
    for (int n = 0; n < 4; n++) if (n != 2) {
        if (!picture_waits && sent[n].from) send(n);
        if (!sent[n].from) sent[n].line = NONE;
    }
    sound_waits = 1;
    REG16(4) = 0x28;                    /* interrupts: vertical blank, and line 0 */
}

/* At the start of the line it asked for, also called by interrupt().  Returns 1 if it is time to make sound. */
int on_line(void)
{
    enum { MIX_AT = 2 };                /* line: when the vertical blank's work is over */
    int sound = 0;
    for (;;) {
        u32 line = REG16(6), next_one = NONE;
        if (line >= ROWS) return sound;
        for (int n = 0; n < 4; n += n + 1) {            /* 0, 1, 3 */
            struct Sent *s = &sent[n];
            u32 y = s->line;
            if (y <= line + 1) {
                u32 last, d = 0xb0 + (u32)n * 12;
                const u8 *at = s->at;
                do last = y, y = *++at; while (y <= line + 1);
                s->at = at;
                s->line = y;
                if (last) {
                    REG16(d + 10) = 0;
                    REG32(d) = (u32)(s->from + last * s->step);
                    REG16(d + 10) = (u16)(0xa000 | (s->words ? 0x400 : 0));     /* on, once, in the next horizontal blank */
                }
            }
            if (y < next_one) next_one = y;
        }
        if (sound_waits) {
            if (line >= MIX_AT) sound = 1, sound_waits = 0;
            else if (next_one > MIX_AT + 1) next_one = MIX_AT + 1;
        }
        REG16(4) = (u16)(0x28 | (next_one - 1) << 8);
        if (REG16(6) + 1u < next_one) return sound;
    }
}

/* What make_plans() came to for the last few different pictures, and what that depends on: often some sprites come and go. */
static struct Known {
    RegSet sets[SETS];
    Plan plans[SETS];
    struct Layers layers;
    u32 num, sprites, middle, lit, black, places, bar, number;
    int faults, blend;
    u8 depth[4], seen[4];
} known[4] EWRAM;
static struct Known *in_use = known;

static int is_known(const struct Known *k, u32 places, u32 sprites, u32 middle)
{
    if (k->num != num_sets || k->places != places || k->middle != middle || k->lit != lit || k->bar != (u32)view.bar_rows
        || k->black != *(u16 *)ppu.cgram || memcmp(k->sets, reg_sets, num_sets * sizeof(RegSet))) return 0;
    if (k == in_use && !k->faults) {            /* a good plan stays good if something isn't on the screen any more */
        if (sprites & ~k->sprites) return 0;
        for (int bg = 0; bg < 3; bg++) if (seen[bg] & ~k->seen[bg] || !k->seen[bg] != !seen[bg]) return 0;
        return 1;
    }
    return k->sprites == sprites && !memcmp(k->seen, seen, 3);
}

COLD static void find_plans(u32 sprites, const int *both, u32 middle)
{
    static u32 newest;                          /* plan number */
    u32 places = 0;
    for (u32 k = 0; k < num_sets; k++)          /* what depends on the lines */
        places = places * 5 ^ ((u32)((reg_sets[k].windows[2] && window_closes(k) ? 1 + 512 * layers_before_circle(k) : 1024 * nearly_black(k)) | is_water(&reg_sets[k]) << 1) | lamp(&reg_sets[k]) << 2);
    for (u32 n = 0; n < 4; n++) {
        struct Known *k = known + ((u32)(in_use - known) + n) % 4;
        if (!is_known(k, places, sprites, middle) || layers_to_split(k->layers.used, both) != k->layers.split) continue;
        if (!n) return;
        in_use = k;
        layers = k->layers;
        memcpy(plans, k->plans, num_sets * sizeof(Plan));
        memcpy(sprite_depth, k->depth, 4);
        blend_sprites = k->blend;
        plan_number = k->number;
        return;
    }
    make_plans(sprites, seen, both, middle);
    struct Known *k = in_use = in_use == known + 3 ? known : in_use + 1;
    plan_number = k->number = ++newest;
    k->num = num_sets;
    k->places = places;
    k->bar = (u32)view.bar_rows;
    k->sprites = sprites;
    k->middle = middle;
    k->lit = lit;
    k->black = *(u16 *)ppu.cgram;
    k->layers = layers;
    k->faults = plan_faults;
    k->blend = blend_sprites;
    memcpy(k->seen, seen, 3);
    memcpy(k->depth, sprite_depth, 4);
    memcpy(k->sets, reg_sets, num_sets * sizeof(RegSet));
    memcpy(k->plans, plans, num_sets * sizeof(Plan));
}

/* Decide what the GBA's layers show and forget the maps that are at another place then. */
COLD static void set_layers(void)
{
    static struct Layers was;
    static const Move *moved EWRAM;
    int both[3] = {0, 0, 0}, middle = middle_row();
    u8 depth[4];
    was = layers;
    memset(seen, 0, sizeof seen);
    if (moved != view.move) { moved = view.move; memset(due, 0xff, sizeof due); }     /* all of the map is different */
    look_at_rows(both);
    memcpy(depth, sprite_depth, 4);
    int blended = blend_sprites;
    u32 kinds_seen = list_sprites();
    find_plans(kinds_seen, both, line_regs(middle)->set);
    if (memcmp(depth, sprite_depth, 4) || blended != blend_sprites) list_sprites();
    if (view.pin_num || view.box) pin_sprites();
    if (!affine) mask_sprites(kinds_seen);
    squeeze_sprites();
    if (view.groups) move_groups();
    if (view.year) add_year(at.map[0], at.tiles);
    for (int bg = 0; bg < 3; bg++) {
        u32 now2 = layers.front[bg] < 4 ? layers.slot[layers.front[bg]] : 4, was2 = was.front[bg] < 4 ? was.slot[was.front[bg]] : 4;
        if (now2 != was2 || !(was.used >> bg & 1)) { memset(row_at[bg], NO_ROW, 32); if (layers.used >> bg & 1) rows_age++; }
    }
}

/* The pause menu's window at its place on the screen, after lines() has put it where it was on the console. */
COLD static void move_box(void)
{
    u32 black = *(u16 *)ppu.cgram;
    need_all(WINDOWS, ROWS);
    if (view.box_colour) need_all(BACKDROP, ROWS);
    for (int y = 0; y < ROWS; y++) {
        int row = console_row(y), is_box = in_box(y + view.box_up);
        if (!is_box && !in_box(row) && !view.box_colour) continue;
        const LineRegs *l = line_regs(row), *b = line_regs(y + view.box_up);
        int from = b->left + view.box_right;
        u32 inside = is_box && from >= 0 && b->left <= b->right ? window((u32)from, (u32)(b->right + view.box_right)) : 0;
        *(wide ? &next->effects[y].h[0] : &next->window[y]) = (u16)inside;
        if (!view.box_colour) continue;
        const RegSet *r = &reg_sets[l->set];
        const Plan *p = &plans[l->set];
        u32 adds = r->math & 0x20 ? p->adds : 0, add = adds >> (inside ? 0 : l->windows >> 16 == FULL ? 1 : 2) & 1;
        next->backdrop[y] = p->unused ? 0 : (u16)dim_colour(add ? mix_colours(black, (inside ? b : l)->fixed, r->math & (r->select & 2 ? 0x80 : 0xc0)) : black);
    }
}

/* A text a little further down: above it comes what is below it, a part of an empty row. */
COLD static void move_text(void)
{
    need_all(LAYERS, ROWS);
    for (int y = 0; y < ROWS; y++) {
        int at = console_row(y) - view.text_from;
        if (at < 0 || at >= view.text_rows_num + view.text_down) continue;
        for (u32 n = 0; n < 4; n++) {
            u32 *to = &next->line[y].scroll[n], by = (u32)(at < view.text_down ? view.text_rows_num : -view.text_down) << 16;
            if (layers.bg[n] == view.text_bg) *to = (*to & 0xffff) | ((*to + by) & 0xff0000);
        }
    }
}

/* Looks at all tiles, if the list has no empty one left. */
COLD static void find_all_empty(u32 *list, u32 tiles, u32 num, u32 words)
{
    for (u32 t = 0; t < num; t++) {
        const u32 *from = (const u32 *)(vram + ((tiles + t * words * 4) & 0xffff));
        u32 k = 0;
        while (k < words && !from[k]) k++;
        if (k == words) list[t >> 5] |= 1u << (t & 31);
    }
    recount = 1;
}

static int none_left(const u32 *list, u32 words)
{
    while (words--) if (*list++) return 0;
    return 1;
}

COLD int prepare_mode1(int new_light)
{
    const u8 *reg = frame_reg;
    typeof(at) here = {{(reg[7] & 0xfcu) << 9, (reg[8] & 0xfcu) << 9, (reg[9] & 0xfcu) << 9},
                       (reg[0x0b] & 15u) << 13, (reg[0x0c] & 15u) << 13, (reg[1] & 7u) << 14,
                       (reg[7] & 1u) | (reg[8] & 1u) << 1 | (reg[9] & 1u) << 2,
                       (reg[7] >> 1 & 1u) | (reg[8] >> 1 & 1u) << 1 | (reg[9] >> 1 & 1u) << 2, (u32)affine};
    make_spread();
    /* While a game loads behind a black screen, the lists of empty tiles change in nearly every frame, and each time all
     * maps would be counted again.  Nobody sees it, so that is done once, when the lists are as they stay. */
    int owed = count_later;
    if (owed) recount = 0;              /* to see whether this frame asks for it, too */
    if (memcmp(&here, &at, sizeof at)) {
        if (here.tiles != at.tiles || here.tiles3 != at.tiles3 || here.sprites != at.sprites || here.affine != at.affine) all_vram_new();
        maps = affine ? 0x2000 : MAPS;
        num_tiles = affine ? 0x2000 : 0x8000;
        most_tiles = (affine ? AFFINE_ROOM - MAP_ROOM / 2 : ROOM - MAP_ROOM) - 32;
        at = here;
        recount = 1;
        memset(row_at, NO_ROW, sizeof row_at);
    }
    all_new = vram_new[0] == ~0u && vram_new[63] == ~0u;
    if (all_new) memset(row_at, NO_ROW, sizeof row_at);
    struct Made was = made[next == line_tables];
    made[next_table() - line_tables] = was;
    ready.num = ready.words = 0;
    too_many = affine && !affine_pieces(0);
    too_many |= !new_tiles(0);
    if (passed_over && ((!(empty[blank >> 5] >> (blank & 31) & 1) && none_left(empty, 32))
        || (!(empty3[blank3 >> 5 & 15] >> (blank3 & 31) & 1) && none_left(empty3, 16)))) {
        if (owed && !recount) {         /* with the lists as they were until now */
            recount = 1;
            count_priorities();
        }
        owed = 0;
        find_all_empty(empty, at.tiles, num_tiles / 32, 8);
        find_all_empty(empty3, at.tiles3, 512, 4);
        passed_over = 0;
    }
    if (owed) recount = 1;
    if (recount || all_new || maps_new()) rows_age++;
    count_later = !lit && recount;
    if (!count_later) count_priorities();
    if (!(empty[blank >> 5] >> (blank & 31) & 1)) {
        blank = find_empty(empty, 32);
        memset(row_at, NO_ROW, 64);
        rows_age++;
    }
    if (!(empty3[blank3 >> 5 & 15] >> (blank3 & 31) & 1)) {
        blank3 = 0x8000 | find_empty(empty3, 16);
        memset(row_at + 2, NO_ROW, 32);
        rows_age++;
    }
    was_dark = 0;
    set_layers();
    palettes(new_light);
    if (wide == 2) wide = 0;
    all_lines();
    if (view.box && !same_lines) move_box();    /* or the table has the box from last time: mark_lines() is also about it */
    if (view.text_down) move_text();
    water();
    new_map_pieces();
    if (ready.words > ROOM - 32) rows_age++;    /* a row that is needed may have had no room */
    bar_sprites(at.map[2], at.tiles3, at.wide >> 2 & 1, at.tall >> 2 & 1, all_new);
    if (too_many) return MUST_WAIT;
    memset(vram_new, 0, sizeof vram_new);       /* from now on it is about the next picture */
    return 1;
}

COLD void show_mode1(int lit)
{
    if (too_many) {
        REG16(0) = 0;
        PALETTE[0] = 0;
    }
    memcpy((void *)SPRITES, sprite_list, sizeof sprite_list);
    if (new_colours) memcpy((void *)PALETTE, colours, sizeof colours);
    spare_colours();
    put_ready();
    if (too_many) { if (affine) affine_pieces(1); new_tiles(1); }
    if (too_many) memset(vram_new, 0, sizeof vram_new);

    if (!lit) return;

    u32 shown = (layers.bg[0] < 3) | (layers.bg[1] < 3) << 1 | (layers.bg[2] < 3) << 2 | (layers.bg[3] < 3) << 3 | 16;
    if (affine) shown |= 4, show_affine();
    struct Made *m = &made[next - line_tables];
    const u8 *differ[3];
    for (u32 k = 0; k < 3; k++) {
        m->runs[k].at[m->runs[k].num] = NONE;
        differ[k] = m->runs[k].all ? 0 : m->runs[k].at + 1;     /* the first is line 0 */
    }
    every_line(0, next->line, 0x04000008, 6, differ[LAYERS]);
    if (wide) every_line(1, next->effects, 0x04000040, 6, differ[WINDOWS]);
    else {
        for (u32 n = 1; n < 6; n++) ((volatile u32 *)0x04000040)[n] = ((u32 *)&still)[n];
        every_line(1, next->window, 0x04000040, 0, differ[WINDOWS]);
    }
    every_line(3, next->backdrop, 0x05000000, 0, differ[BACKDROP]);
    int sides = view.sides && !wide;
    if (sides) {                        /* window 0 is what is between them, and the backdrop is black */
        sent[1].from = sent[3].from = 0;
        sent[1].line = sent[3].line = NONE;
        REG16(0xba + 12) = REG16(0xba + 36) = 0;
        REG16(0x40) = (u16)(view.sides << 8 | (COLUMNS - view.sides));
        REG16(0x4a) = 0;
        *(volatile u16 *)0x05000000 = 0;
    }
    REG16(0) = (u16)((affine ? 1 : 0) | shown << 8 | (wide ? 0x6000 : sides ? 0x2000 : (still.in & still.out & (shown | 32)) != (shown | 32) ? 0x2000 : 0));
}
