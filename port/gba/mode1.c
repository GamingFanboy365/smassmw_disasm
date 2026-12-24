/* Background mode 1 on the GBA's mode 0: two layers with 16 colours per tile and one with 4,
 * which the four All-Stars games and most of Super Mario World use.
 *
 *   GBA layer 0   the front half of the split layer
 *   GBA layer 1   BG1
 *   GBA layer 2   BG2
 *   GBA layer 3   BG3
 *
 * On the console every tile chooses between two depths.  A GBA layer has one depth, but it can change from
 * line to line.  So each row of the screen gets the depths its tiles ask for, and the layer
 * that most often has both kinds in one row is split: its tiles with the priority bit go to layer 0.
 *
 * Colours: background palettes 0-7 are the console's, 8-15 hold BG3's sets of 4 colours.
 * Often BG2 and BG3 are on the "sub screen" and only show through as light added to a black
 * backdrop.  That is the same as lying behind everything else.
 *
 * Video memory: tiles of BG1 and BG2 at $0000, of BG3 at $8000, the four maps from $C000.
 *
 * prepare_mode1() makes everything ready in work RAM while the last picture is still on the screen;
 * show_mode1() hands it over in the vertical blank, which is short: 68 of 228 lines. */
#include <string.h>
#include "video.h"

enum { TILES3 = 0x8000, MAPS = 0xc000, MAP_SIZE = 0x1000, SPRITE_TILES = 0x10000 };

static struct { u32 map[3], tiles, tiles3, sprites, size; } at;    /* places in the console's memory */
u32 spread[256];                        /* one bit plane: bit 7 to the lowest bit of eight digits */
static u32 blank, blank3;               /* tiles of BG1 and BG3 with nothing in them */
static int split = 2;                   /* the layer in two halves */
/* What tiles are in each 16 entries of the maps: 1 some with priority, 2 some without. */
static u8 kinds[3][128];
static u16 new_maps[4 * 2048] __attribute__((section(".ewram")));   /* for changing the split layer */

static struct LineTable line_tables[2] __attribute__((section(".ewram")));
static struct LineTable *next;          /* the one that is not on the screen */
u16 colours[384];
static u16 old_colours[256] __attribute__((section(".ewram")));
u32 sprite_list[128][2];
static int new_colours;

struct LineTable *next_table(void)
{
    return next = next == line_tables ? line_tables + 1 : line_tables;
}

COLD void make_spread(void)
{
    if (spread[1]) return;
    for (u32 k = 0; k < 256; k++)
        for (u32 b = 0; b < 8; b++) if (k >> b & 1) spread[k] |= 1u << (7 - b) * 4;
}

/* One 32-byte tile with four bit planes. */
void tile4(const u16 *from, volatile u32 *to)
{
    for (int y = 0; y < 8; y++) {
        u32 a = from[0], b = from[8];
        *to++ = spread[a & 255] | spread[a >> 8] << 1 | spread[b & 255] << 2 | spread[b >> 8] << 3;
        from++;
    }
}

/* The place for offset o of the console's sprite tiles.  It has 16 tiles in a row, the GBA 32:
 * the second half goes beside the first. */
u32 sprite_place(u32 o)
{
    u32 n = o >> 5;
    return SPRITE_TILES + ((n >> 4 & 15) << 5 | (n >> 8) << 4 | (n & 15)) * 32;
}

static void tile2(const u16 *from, volatile u32 *to)
{
    for (int y = 0; y < 8; y++) {
        u32 a = *from++;
        *to++ = spread[a & 255] | spread[a >> 8] << 1;
    }
}

static int is_empty(u32 place, int words)
{
    const u32 *p = (const u32 *)(vram + (place & 0xffff));
    while (words--) if (*p++) return 0;
    return 1;
}

/* Map entries: the console has flips in bits 14-15, priority in 13 and the palette in 10-12. */
static void map_piece(int bg, u32 offset, volatile u16 *maps)
{
    const u16 *from = (const u16 *)(vram + at.map[bg] + offset);
    volatile u16 *first = maps + offset / 2, *to = first + (u32)(bg + 1) * (MAP_SIZE / 2);
    u32 none = bg == 2 ? blank3 : blank;
    for (int k = 0; k < 16; k++) {
        u32 v = from[k], g = (v & 0x3ff) | (v >> 4 & 0xc00) | (v << 2 & 0x7000);
        if (bg == 2) g |= 0x8000;
        if (bg == split) {
            first[k] = (u16)(v & 0x2000 ? g : none);
            if (v & 0x2000) g = none;
        }
        to[k] = (u16)g;
    }
}

/* Look at the new pieces of the maps for tiles with priority. */
static void count_priorities(void)
{
    for (int bg = 0; bg < 3; bg++)
        for (u32 n = 0; n < 128; n++) {
            u32 a = at.map[bg] + n * 32;
            if (!vram_new[a >> 10 & 63]) { n |= 31; continue; }     /* maps start at a multiple of 1024 */
            if (!(vram_new[a >> 10 & 63] >> (a >> 5 & 31) & 1)) continue;
            const u16 *from = (const u16 *)(vram + (a & 0xffff));
            u32 found = 0, last = ~0u, something = 0;
            for (int k = 0; k < 16; k++) {
                u32 tile = from[k] & 0x3ff;
                if (tile != last) {
                    last = tile;
                    something = !(bg == 2 ? is_empty(at.tiles3 + tile * 16, 4) : is_empty(at.tiles + tile * 32, 8));
                }
                if (something) found |= from[k] & 0x2000 ? 1 : 2;
            }
            kinds[bg][n] = (u8)found;
        }
}

static void whole_map(int bg, volatile u16 *maps)
{
    for (u32 o = 0; o < MAP_SIZE; o += 32) map_piece(bg, o, maps);
}

/* The number of an empty tile, for the places a split layer leaves free. */
static u32 find_empty(u32 tiles, u32 most, int words)
{
    u32 n = 0;
    while (n < most && !is_empty(tiles + n * (u32)words * 4, words)) n++;
    return n;
}

/* Hand over the pieces of video memory that are new. */
static void new_pieces(void)
{
    for (u32 w = 0; w < 64; w++) {
        u32 bits = vram_new[w];
        if (!bits) continue;
        vram_new[w] = 0;
        for (u32 a = w << 10; bits; bits >>= 1, a += 32) {
            if (!(bits & 1)) continue;
            u32 o;
            if ((o = a - at.tiles) < 0x8000) tile4((const u16 *)(vram + a), VIDEO32(o));
            if ((o = a - at.sprites) < 0x4000) tile4((const u16 *)(vram + a), VIDEO32(sprite_place(o)));
            if ((o = a - at.tiles3) < 0x2000) {
                tile2((const u16 *)(vram + a), VIDEO32(TILES3 + o * 2));
                tile2((const u16 *)(vram + a + 16), VIDEO32(TILES3 + o * 2 + 32));
            }
            for (int bg = 0; bg < 3; bg++)
                if ((o = a - at.map[bg]) < MAP_SIZE) map_piece(bg, o, VIDEO16(MAPS));
        }
    }
}

/* Two colours added, part by part. */
static u32 add_colours(u32 a, u32 b)
{
    u32 sum = 0;
    for (int k = 0; k < 15; k += 5) {
        u32 p = (a >> k & 31) + (b >> k & 31);
        sum |= (p > 31 ? 31 : p) << k;
    }
    return sum;
}

/* Which layers get the fixed colour added (bits as in $2131).  Under water nearly all do.  It changes
 * a little from line to line; here everything but the backdrop gets the one of the middle line. */
static u32 tinted(void)
{
    const u8 *reg = frame_reg;
    if ((reg[0x30] & 2) || (reg[0x31] & 0xc0) || line_regs(view.top + ROWS / 2)->fixed >> 15) return 0;
    return reg[0x31] & 0x1f;
}

int colours_changed(void)
{
    const u32 *now = (const u32 *)ppu.cgram;
    u32 *old = (u32 *)old_colours;
    int changed = 0;
    for (u32 k = 0; k < 128; k++) if (old[k] != now[k]) { old[k] = now[k]; changed = 1; }
    return changed;
}

static void palettes(int all)
{
    static u32 old_tint;
    const u16 *c = (const u16 *)ppu.cgram;
    u32 tint = 0, on = tinted();
    if (on) tint = line_regs(view.top + ROWS / 2)->fixed;
    new_colours = colours_changed() | all | ((tint | on << 16) != old_tint);
    if (!new_colours) return;
    old_tint = tint | on << 16;
    for (u32 k = 0; k < 256; k++) {
        u32 v = c[k];
        if (tint && on & (k < 128 ? 1 : k < 192 ? 0 : 16)) v = add_colours(v, tint);
        colours[k < 128 ? k : k + 128] = (u16)dim_colour(v);
    }
    for (u32 k = 0; k < 32; k++) colours[128 + (k >> 2) * 16 + (k & 3)] = (u16)dim_colour(on & 4 ? add_colours(c[k], tint) : c[k]);
}

/* The console's order from front to back is: BG3 with priority, sprites 3, BG1 and BG2 with
 * priority, sprites 2, BG1, BG2, sprites 1 and 0, BG3.  Where numbers are equal, the GBA puts
 * sprites first and then the layer with the lower number. */
static const u8 depth_main[3][2] = {{1, 2}, {1, 2}, {0, 3}};    /* with and without priority */
static const u8 depth_sub[3][2] = {{0, 1}, {3, 3}, {2, 3}};     /* BG2 and BG3 on the sub screen */
static const u8 depth_mixed[3][2] = {{1, 2}, {3, 3}, {0, 2}};   /* only BG2 on the sub screen */
static const u8 sprite_main[4] = {3, 3, 2, 1}, sprite_sub[4] = {2, 2, 1, 0};

static int on_sub(void)                 /* BG2 and BG3 only show behind everything else; also right for menu.c */
{
    return (frame_reg[5] & 7) == 3 || !(frame_reg[0x2c] & 6);
}

void list_sprites(void)
{
    static const u8 sizes[8][2] = {{0, 1}, {0, 2}, {0, 3}, {1, 2}, {1, 3}, {2, 3}, {2, 3}, {2, 2}};
    const u8 *size = sizes[frame_reg[1] >> 5];
    const u8 *order = on_sub() ? sprite_sub : sprite_main;
    u32 first = frame_reg[3] & 0x80 ? frame_reg[2] >> 1 : 0;
    for (u32 k = 0; k < 128; k++) {
        u32 n = (first + k) & 127, high = (u32)ppu.oam[0x200 + n / 4] >> (n & 3) * 2;
        const u8 *o = ppu.oam + n * 4;
        u32 s = size[high >> 1 & 1];
        int y = o[1] - view.top, x = o[0] - (int)(high & 1) * 256 - view.left, wide = 8 << s;
        if (y >= 240 - view.top) y -= 256;
        u32 *to = sprite_list[k];
        if (y >= ROWS || y <= -wide || x >= COLUMNS || x <= -wide) { to[0] = 0x200; continue; }
        u32 v = o[3];
        to[0] = (u32)(y & 255) | ((u32)(x & 511) | (v >> 6) << 12 | s << 14) << 16;
        to[1] = ((o[2] >> 4) << 5 | (v & 1) << 4 | (o[2] & 15) | (u32)order[v >> 4 & 3] << 10 | (v >> 1 & 7) << 12);
    }
}

/* What kinds of tiles a layer has in a row of the screen, at most 48 entries wide. */
static inline u32 kinds_in_row(const LineRegs *l, int bg, int row)
{
    const u8 *in = kinds[bg] + (((u32)row + 1 + l->v[bg]) >> 3 & 31) * 2;
    u32 x = l->h[bg] >> 7 & 7, wide = at.size >> bg * 2 & 1 ? 32 : 0;      /* x in 16 entries */
#define PART(x) in[((x) & 1) | ((x) & 2) * wide]
    return PART(x) | PART(x + 1) | PART(x + 2);
#undef PART
}

static int choose_split(void)
{
    int need[3] = {0, 0, 0}, best = split;
    for (int y = view.bar_rows; y < ROWS; y += 8)
        for (int bg = 0; bg < 3; bg++)
            need[bg] += kinds_in_row(line_regs(y + view.top), bg, y + view.top) == 3 ? bg ? 2 : 3 : 0;
    for (int bg = 0; bg < 3; bg++) if (need[bg] > need[best]) best = bg;
    return best;
}

/* What window 1 hides inside (bits 0-5) and outside it (bits 8-13), as the GBA wants to know it:
 * a bit for each layer to be shown there. */
static u32 window_masks(void)
{
    const u8 *reg = frame_reg;
    u32 use[4] = {reg[0x23], reg[0x23] >> 4u, reg[0x24], reg[0x25]}, in = 0x3f, out = 0x3f;
    static const u8 screen_bit[4] = {1, 2, 4, 16}, gba_bit[4] = {2, 4, 8, 16};
    for (int k = 0; k < 4; k++) {
        u32 bits = gba_bit[k] | (k == split), on = reg[0x2c] & screen_bit[k] ? reg[0x2e] : reg[0x2f];
        if (!(on & screen_bit[k]) || !(use[k] & 2)) continue;
        if (use[k] & 1) out &= ~bits; else in &= ~bits;
    }
    return in | out << 8;
}

static void lines(void)
{
    const u8 *reg = frame_reg, (*depth)[2] = on_sub() ? depth_sub : reg[0x2c] & 2 ? depth_main : depth_mixed;
    int hide = window_masks() != 0x3f3f, light = reg[0x31], half = split, mosaic = (reg[6] >> 4) + 1;
    u32 black = *(u16 *)ppu.cgram, control[4], bar = 0;
    struct Line now;
    int count;
    for (u32 k = 0; k < 4; k++) {
        u32 bg = k ? k - 1 : (u32)split;
        control[k] = (24 + k * 2) << 8 | (reg[6] >> bg & 1) << 6 | (reg[7 + bg] & 1u) << 14 | (bg == 2 ? 2 << 2 : 0);
    }
    /* Groups of lines that have everything in common. */
    for (int y = 0; y < ROWS; y += count) {
        int row = y + view.top;
        const LineRegs *l = line_regs(row);
        u32 c = black, window = 0;
        count = reg[6] & 7 ? 1 : ROWS - y;
        for (int bg = 0; bg < 3; bg++) {
            /* The rows of large pixels are made here, because they must begin at the console's row 0. */
            int down = view.top + 1 - (reg[6] >> bg & 1 ? row % mosaic : 0), left = 8 - ((row + 1 + l->v[bg]) & 7);
            now.scroll[bg + 1] = ((l->h[bg] + (u32)view.left) & 0x1ff) | (l->v[bg] + (u32)down) << 16;
            now.control[bg + 1] = (u16)(control[bg + 1] | depth[bg][bg == half || kinds_in_row(l, bg, row) != 1]);
            if (count > left) count = left;
        }
        for (int n = 1; n < count; n++) if (line_regs(row + n) != l) count = n;
        now.scroll[0] = now.scroll[half + 1];
        now.control[0] = (u16)(control[0] | depth[half][0]);
        if ((light & 0xa0) == 0x20 && !(l->fixed >> 15)) c = add_colours(c, l->fixed);
        c = dim_colour(c);
        if (hide) {
            int a = l->left - view.left, b = l->right + 1 - view.left;
            if (a < 0) a = 0;
            if (b > COLUMNS) b = COLUMNS;
            if (b > a) window = (u32)(a << 8 | b);
        }
        for (int n = y; n < y + count; n++) {
            next->line[n] = now;
            next->backdrop[n] = (u16)c;
            next->window[n] = (u16)window;
        }
    }
    /* The status bar is BG3, in front of everything. */
    for (int y = 0; y < view.bar_rows; y++) {
        const LineRegs *l = line_regs(view.bar_from + y);
        struct Line *to = next->line + y;
        bar = ((l->h[2] + (u32)view.left) & 0x1ff) | (u32)(l->v[2] + view.bar_from + 1) << 16;
        to->scroll[3] = bar;
        to->control[3] = (u16)control[3];
        if (half == 2) { to->scroll[0] = bar; to->control[0] = (u16)control[0]; }
    }
}

/* The tables being sent.  The DMA doesn't go back to their start by itself, so on_blank() does it for each picture:
 * the game may need more than one to be ready with the next. */
static struct { const u16 *from; u32 to; int words; } sent[4];

static void send(int channel)
{
    u32 d = 0xb0 + (u32)channel * 12, to = sent[channel].to;
    int words = sent[channel].words, size = words ? words * 2 : 1;
    const u16 *from = sent[channel].from;
    REG16(d + 10) = 0;
    for (int k = 0; k < size; k++) ((volatile u16 *)to)[k] = from[k];       /* the first line */
    REG32(d) = (u32)(from + size);
    REG32(d + 4) = to;
    REG16(d + 8) = (u16)(words ? words : 1);
    REG16(d + 10) = (u16)(0xa260 | (words ? 0x400 : 0));  /* on, each horizontal blank, back to the start */
}

/* Sends one table, one line of it after each line of the picture. */
void every_line(int channel, const void *from, u32 to, int words)
{
    sent[channel].to = to;
    sent[channel].words = words;
    sent[channel].from = from;
    send(channel);
}

void stop_lines(void)
{
    for (int n = 0; n < 4; n++) { sent[n].from = 0; REG16(0xba + n * 12) = 0; }
}

/* The interrupt at the start of each vertical blank. */
void on_blank(void)
{
    for (int n = 0; n < 4; n++) if (sent[n].from) send(n);
    REG16(0x202) = 1;                   /* done, for the hardware and for the BIOS */
    *(volatile u16 *)0x03007ff8 |= 1;
}

static void copy_map(int n)
{
    REG32(0xd4) = (u32)(new_maps + n * 2048);
    REG32(0xd8) = (u32)VIDEO16(MAPS + (u32)n * MAP_SIZE);
    REG32(0xdc) = 0x84000000 | MAP_SIZE / 4;
}

static u32 maps_due;                    /* maps to redo, one bit each */

int prepare_mode1(int new_light)
{
    const u8 *reg = frame_reg;
    typeof(at) here = {{(reg[7] & 0xfcu) << 9, (reg[8] & 0xfcu) << 9, (reg[9] & 0xfcu) << 9},
                       (reg[0x0b] & 15u) << 13, (reg[0x0c] & 15u) << 13, (reg[1] & 7u) << 14,
                       (reg[7] & 3u) | (reg[8] & 3u) << 2 | (reg[9] & 3u) << 4};
    make_spread();
    if (memcmp(&here, &at, sizeof at)) { at = here; all_vram_new(); }
    next_table();
    count_priorities();
    maps_due = 1u << split;
    split = choose_split();
    maps_due = maps_due == 1u << split ? 0 : maps_due | 1u << split;
    if (!is_empty(at.tiles + blank * 32, 8)) { blank = find_empty(at.tiles, 1023, 8); maps_due |= split < 2 ? 1u << split : 0; }
    if (!is_empty(at.tiles3 + (blank3 & 0x1ff) * 16, 4)) {
        blank3 = 0x8000 | find_empty(at.tiles3, 511, 4);
        if (split == 2) maps_due |= 4;
    }
    for (int bg = 0; bg < 3; bg++) if (maps_due >> bg & 1) whole_map(bg, new_maps);
    palettes(new_light);
    list_sprites();
    lines();
    return 1;
}

void show_mode1(int lit)
{
    const u8 *reg = frame_reg;
    u32 shown = reg[0x2c] | reg[0x2d], news = 0, windows = window_masks();
    for (u32 w = 0; w < 64; w++) if (vram_new[w]) news += vram_new[w] == ~0u ? 32 : 8;
    if (news > 320) {                   /* takes longer than the vertical blank */
        REG16(0) = 0;
        PALETTE[0] = 0;
    }
    memcpy((void *)SPRITES, sprite_list, sizeof sprite_list);
    if (new_colours) memcpy((void *)PALETTE, colours, sizeof colours);
    new_pieces();
    for (int bg = 0; bg < 3; bg++) if (maps_due >> bg & 1) copy_map(bg + 1);
    if (maps_due) copy_map(0);

    if (!lit) return;

    REG16(0x4c) = reg[6] >> 4;
    REG16(0x48) = (u16)(windows & 0x3f);
    REG16(0x4a) = (u16)(windows >> 8);
    REG16(0x44) = ROWS;
    every_line(0, next->line, 0x04000008, 6);
    every_line(1, next->window, 0x04000040, 0);
    every_line(3, next->backdrop, 0x05000000, 0);
    shown = (shown & ~8u) | (shown >> split & 1) << 3;  /* layer 0 */
    REG16(0) = (u16)((shown & 8 ? 0x100 : 0) | (shown & 1 ? 0x200 : 0) | (shown & 2 ? 0x400 : 0) | (shown & 4 ? 0x800 : 0)
                     | (shown & 16 ? 0x1000 : 0) | (windows != 0x3f3f ? 0x2000 : 0));
}
