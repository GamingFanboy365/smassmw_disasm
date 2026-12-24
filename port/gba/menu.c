/* The screens before the games on the GBA: the logo, the title and the game selection with the
 * file windows.  They use the console's background mode 3: BG1 with 256 colours per tile, BG2
 * with 16, and sprites.  The GBA can have the same in its mode 0.
 *
 * Tiles, maps and colours stay at their places: the console's 64 KB of video memory go to the
 * GBA's 64 KB for backgrounds, only each piece in the GBA's own format.  A piece is what it is
 * used for on the screen: map of BG1, map of BG2, tile of BG2, or else tile of BG1.
 *
 *   GBA layer 1   BG1
 *   GBA layer 2   BG2, in front if BG1 is on the "sub screen"
 *
 * The sub screen shows only where nothing covers the backdrop, as light added to it. */
#include <string.h>
#include "video.h"

typedef struct {
    u32 map1, map2, screens1, screens2; /* place and which of the up to four 32x32 parts are in use */
    u32 tiles2, size2;                  /* BG2's tiles */
    u32 sprites;                        /* NONE if there are none */
} Layout;
enum { NONE = 0x40000000 };
enum { MAP1, MAP2, TILE2, TILE1, SPRITE = 4 };
static Layout layout;
static struct LineTable *table;
static int new_colours;

static int too_many;                    /* no room: convert the rest while the screen is black */

static int kind(const Layout *l, u32 a)
{
    int sprite = a - l->sprites < 0x4000 ? SPRITE : 0;
    u32 o = a - l->map1;
    if (o < 0x2000 && l->screens1 >> (o >> 11) & 1) return sprite | MAP1;
    o = a - l->map2;
    if (o < 0x2000 && l->screens2 >> (o >> 11) & 1) return sprite | MAP2;
    return sprite | (a - l->tiles2 < l->size2 ? TILE2 : TILE1);
}

/* One 64-byte tile with eight bit planes.  Runs from the fast memory. */
__attribute__((section(".iwram"), target("arm"), noinline))
static void tile8(const u16 *from, volatile u32 *to)
{
    for (int y = 0; y < 8; y++) {
        u32 a = from[0], b = from[8], c = from[16], d = from[24];
        u32 low = spread[a & 255] | spread[a >> 8] << 1 | spread[b & 255] << 2 | spread[b >> 8] << 3;
        u32 high = spread[c & 255] | spread[c >> 8] << 1 | spread[d & 255] << 2 | spread[d >> 8] << 3;
        for (int half = 0; half < 2; half++) {          /* four pixels each */
            u32 l = low & 0xffff, h = high & 0xffff;
            l = (l | l << 8) & 0xff00ff;
            h = (h | h << 8) & 0xff00ff;
            *to++ = ((l | l << 4) & 0xf0f0f0f) | ((h | h << 4) & 0xf0f0f0f) << 4;
            low >>= 16;
            high >>= 16;
        }
        from++;
    }
}

/* Map entries: the console has flips in bits 14-15, priority in 13 and the palette in 10-12. */
static void map_words(const u16 *from, volatile u32 *to, u32 add)
{
    for (int k = 0; k < 8; k++, from += 2) {
        u32 v = from[0] | (u32)from[1] << 16;
        *to++ = ((v & 0x3ff03ff) + add) | (v >> 4 & 0xc000c00) | (v << 2 & 0x70007000);
    }
}

/* Converts the piece at `a`. */
static void convert(int what, u32 a, volatile u32 *to)
{
    const u16 *from = (const u16 *)(vram + a);
    switch (what & 3) {
    case MAP1: map_words(from, to, 0); return;
    case MAP2: map_words(from, to, (layout.tiles2 & 0x2000) >> 5 | (layout.tiles2 & 0x2000) << 11); return;
    case TILE2: tile4(from, to); return;
    }
    tile8(from, to);
}

static void convert_to(int what, u32 a, u32 to, int direct)
{
    convert(what, a, direct ? VIDEO32(to) : room_for(to, (what & 3) == TILE1 ? 16 : 8));
}

/* Converts new pieces: as many as there is room for in work RAM, or all directly to video memory.
 * Returns 1 if all are done. */
static int new_pieces(int direct)
{
    u32 done = ~0u;
    ready.num = ready.words = 0;
    for (u32 w = 0; w < 64; w++) {
        u32 bits = vram_new[w];
        if (!bits) continue;
        vram_new[w] = 0;
        for (u32 a = w << 10; bits; bits >>= 1, a += 32) {
            if (!(bits & 1)) continue;
            if (!direct && ready.words > ROOM - 24) {
                vram_new[w] = bits << (a >> 5 & 31);
                return 0;
            }
            int what = kind(&layout, a);
            if (what & SPRITE) convert_to(TILE2, a, sprite_place(a - layout.sprites), direct);
            what &= 3;
            if (what != TILE1) convert_to(what, a, a, direct);
            else if (a >> 6 != done) convert_to(what, a & ~63u, a & ~63u, direct), done = a >> 6;  /* both halves */
        }
    }
    return 1;
}

/* The parts of a map that rows 1 to 224 show with this scroll position. */
static u32 parts(u32 size, u32 v)
{
    static const u8 rows[4][2] = {{1, 1}, {3, 3}, {1, 2}, {3, 12}};
    return rows[size & 3][(v + 1) >> 8 & 1] | rows[size & 3][(v + 224) >> 8 & 1];
}

/* The layers on the main screen, and those on the sub screen if that is used. */
static u32 main_layers(void) { return frame_reg[0x2c]; }
static u32 sub_layers(void) { return (frame_reg[0x30] & 2) && (frame_reg[0x31] & 0x20) ? frame_reg[0x2d] : 0; }

static void find_layout(void)
{
    const u8 *reg = frame_reg;
    const LineRegs *l = line_regs(0);
    Layout now = {.map1 = (reg[7] & 0xfcu) << 9, .map2 = (reg[8] & 0xfcu) << 9,
                  .tiles2 = (reg[0x0b] >> 4 & 15u) << 13, .sprites = NONE};
    u32 shown = main_layers() | sub_layers();
    now.screens1 = parts(reg[7], l->v[0]);
    if (shown & 2) {
        const u32 *m = (const u32 *)(vram + now.map2);
        static u32 most, map;
        now.screens2 = 1;               /* they only use this one */
        if (map != now.map2 || vram_new[now.map2 >> 10] | vram_new[now.map2 >> 10 | 1]) map = now.map2, most = 0;
        for (u32 k = most ? 512 : 0; k < 512; k++) {
            u32 a = m[k] & 0x3ff, b = m[k] >> 16 & 0x3ff;
            if (a > most) most = a;
            if (b > most) most = b;
        }
        now.size2 = (most + 1) * 32;
        if (now.size2 > 0x10000 - now.tiles2) now.size2 = 0x10000 - now.tiles2;
    }
    if (shown & 16) {
        u32 at = (reg[1] & 7u) << 14;
        if (at) now.sprites = at;       /* the game selection has BG1's tiles there, and hardly sprites */
        else for (int k = 0; k < 128 && now.sprites == NONE; k++) if (!(sprite_list[k][0] & 0x200)) now.sprites = at;
    }
    if (!memcmp(&now, &layout, sizeof now)) return;
    /* Pieces with a new use are new.  Everything but the end of BG2's tiles is at a multiple of 2 KB. */
    for (u32 block = 0; block < 0x10000; block += 0x800) {
        int what = kind(&now, block);
        if (what == kind(&layout, block) && ((what & 3) != TILE2 || now.size2 == layout.size2)) continue;
        for (u32 a = block; a < block + 0x800; a += 32)
            if (kind(&now, a) != kind(&layout, a)) vram_new[a >> 10] |= 1u << (a >> 5 & 31);
    }
    layout = now;
}

static u32 added(u32 a, u32 b)
{
    u32 sum = 0;
    for (int k = 0; k < 15; k += 5) {
        u32 p = (a >> k & 31) + (b >> k & 31);
        sum |= (p > 31 ? 31 : p) << k;
    }
    return sum;
}

static void lines(void)
{
    const LineRegs *was = 0;
    u32 black = *(u16 *)ppu.cgram, scroll1 = 0, scroll2 = 0, colour = 0, front2 = (main_layers() & 3) == 2;
    u32 control1 = 2 | 0x80 | layout.map1 >> 3 | (frame_reg[7] & 3u) << 14;
    u32 control2 = (front2 ? 0 : 3) | (layout.tiles2 >> 14) << 2 | layout.map2 >> 3 | (frame_reg[8] & 3u) << 14;
    for (int y = 0; y < ROWS; y++) {
        int row = view.rows ? view.rows[y] : y + view.top;
        const LineRegs *l = line_regs(row);
        u32 *s = table->line[y].scroll;
        if (l != was) {
            u32 left = (u32)view.left, down = (u32)view.top + 1;
            scroll1 = ((l->h[0] + left) & 0x1ff) | ((l->v[0] + down) & 0x1ff) << 16;
            scroll2 = ((l->h[1] + left) & 0x1ff) | ((l->v[1] + down) & 0x1ff) << 16;
            colour = dim_colour(frame_reg[0x31] & 0x20 ? added(black, l->fixed) : black);
            was = l;
        }
        s[0] = s[3] = 0;
        table->line[y].control[1] = (u16)control1;
        table->line[y].control[2] = (u16)control2;
        u32 more = view.rows ? (u32)(row - y) << 16 : 0;        /* the GBA ignores what gets too large */
        s[1] = scroll1 + more;
        s[2] = scroll2 + more;
        table->backdrop[y] = (u16)colour;
    }
}

/* Some rows are left out: gives each sprite its own tiles without them, in the half of the sprites' memory that is free. */
COLD static void squeeze_sprites(int all)
{
    static u32 was[128] __attribute__((section(".ewram")));         /* what each of them was made from */
    static u8 place_of[256] __attribute__((section(".ewram")));     /* the first row of the screen that shows this one or a later one */
    const u8 *shown = view.rows;
    u32 any = 0;
    if (all) for (int row = 0, y = 0; row < 256; row++) {
        while (y < ROWS && shown[y] < row) y++;
        place_of[row] = (u8)y;
    }
    for (u32 k = 0; k < 16; k++) any |= vram_new[(frame_reg[1] & 3u) << 4 | k];
    for (u32 k = 0; k < 128; k++) {
        const u8 *o = ppu.oam + k * 4;
        u32 *to = sprite_list[k], place = 512 + (k >> 4) * 64 + (k & 15) * 2, tiles[4][8], new = 0;
        int size = to[0] >> 30 ? 16 : 8, wide = size / 8, top = o[1], y = place_of[o[1]], flip = o[3] >> 7;
        if (to[0] & 0x200) continue;
        u32 key = 1u << 31 | (u32)size << 25 | (u32)(o[3] & 0x81) << 16 | (u32)o[2] << 8 | o[1];
        u32 from = ((frame_reg[1] & 7u) << 14) + ((o[3] & 1u) << 8 | o[2]) * 32;
        if (any) for (int t = 0; t < wide * wide; t++) {
            u32 a = (from + (u32)(t & 1) * 32 + (u32)(t >> 1) * 512) & 0xffff;
            new |= vram_new[a >> 10] >> (a >> 5 & 31) & 1;
        }
        if (all || new || was[k] != key) {
            was[k] = key;
            for (int t = 0; t < wide * wide; t++) tile4((const u16 *)(vram + ((from + (u32)(t & 1) * 32 + (u32)(t >> 1) * 512) & 0xffff)), tiles[t]);
            for (int row = 0; row < size; row++) {
                int now = y + row < ROWS ? shown[y + row] - top : size;
                if (flip) now = size - 1 - now;
                for (int x = 0; x < wide; x++)
                    VIDEO32(0x10000 + (place + (u32)x + (u32)(row >> 3) * 32) * 32)[row & 7] = now >= 0 && now < size ? tiles[(now >> 3) * 2 + x][now & 7] : 0;
            }
        }
        to[0] = (to[0] & ~(255u | 1u << 29)) | (u32)y;
        to[1] = (to[1] & ~0x3ffu) | place;
    }
}

int prepare_menu(int new_light)
{
    if (frame_reg[0x0b] & 15) return 0;         /* BG1's tiles are always at 0 */
    static int squeezed;
    make_spread();
    table = next_table();
    static const u8 depth[4] = {2, 2, 1, 0};
    memcpy(sprite_depth, depth, sizeof depth);
    blend_sprites = 0;
    list_sprites();
    if (view.rows) squeeze_sprites(!squeezed);
    squeezed = view.rows != 0;
    find_layout();
    too_many = !new_pieces(0);
    new_colours = new_cgram | new_light;
    new_cgram = 0;
    if (new_colours) {
        const u16 *c = (const u16 *)ppu.cgram;
        for (u32 k = 0; k < 256; k++) colours[k] = (u16)dim_colour(c[k]);
        memcpy(colours + 256, colours + 128, 256);
    }
    lines();
    return 1;
}

void show_menu(int lit)
{
    u32 on = main_layers() | sub_layers();

    memcpy((void *)SPRITES, sprite_list, sizeof sprite_list);
    if (new_colours) memcpy((void *)PALETTE, colours, sizeof colours);
    if (too_many) {
        REG16(0) = 0;
        PALETTE[0] = 0;
    }
    put_ready();
    if (too_many) new_pieces(1);
    if (!lit) return;

    if ((sub_layers() & 17) && *(u16 *)ppu.cgram) {     /* add the backdrop to BG1 and the sprites */
        REG16(0x52) = 0x1010;
        REG16(0x50) = 0x2052;
    }
    every_line(0, table->line, 0x04000008, 6);
    every_line(3, table->backdrop, 0x05000000, 0);
    REG16(0) = (u16)((on & 1 ? 0x200 : 0) | (on & 2 ? 0x400 : 0) | (on & 16 ? 0x1000 : 0));
}
