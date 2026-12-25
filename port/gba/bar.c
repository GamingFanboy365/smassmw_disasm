/* A status bar made of sprites (view.bar_text).  Its text is on BG3, and in some levels so are the clouds or the water behind
 * it, further down in the console's picture.  With the text in sprites, BG3 can show those up to the top edge.
 *
 * Eight sprites of 32 dots cover the whole width.  Their tiles are where the console's sprite tiles leave room, like those of
 * squeeze.c, which are never on the screen at the same time.  Only what is different is made again. */
#include <string.h>
#include "video.h"

enum { ACROSS = 32, WIDE = 32, FIRST_TILE = 512, TILES = 0x10000, SPRITES_USED = ACROSS * 8 / WIDE, NONE = 0xffff, SETS_USED = 4,
       MOST_ROWS = 3, EMPTY = 0xfffe, HIDDEN = 0x200, HALF_AS_HIGH = 1 << 14,
       AT_ONCE = 28 };                          /* so many tiles are made for one picture */
static struct {
    u16 made_from[MOST_ROWS][ACROSS];           /* the entry of the map */
    u8 sets[SETS_USED], num_sets;               /* which of BG3's eight sets of four colours they are */
    u8 rows, complete, has_blank;               /* has_blank: the row of tiles below MOST_ROWS is empty */
    u32 place, tiles[16];                       /* what of the map it shows; which tiles are in it, a bit for two, as in vram_new */
} bar __attribute__((section(".ewram")));

struct Spare spare __attribute__((section(".ewram")));
void spare_colour(u32 n, u32 colour)
{
    spare.is_new |= spare.colours[n] != colour;
    spare.colours[n] = (u16)colour;
}
/* In the vertical blank. */
void spare_colours(void)
{
    if (!spare.is_new) return;
    spare.is_new = 0;
    for (u32 n = 0; n < 16; n++) ((volatile u16 *)0x05000200)[SPARE_PALETTE * 16 + n] = spare.colours[n];
}

/* One sprite palette has room for four sets.  While a level is loaded, more can come by: then everything is made again. */
static u32 colour_set(u32 set)
{
    u32 n = 0;
    while (n < bar.num_sets && bar.sets[n] != set) n++;
    if (n == SETS_USED) { bar.rows = 0; return 0; }
    if (n == bar.num_sets) bar.sets[bar.num_sets++] = (u8)set;
    return n;
}

/* `map`, `tiles`: BG3's in the console's memory.  To be called when the list of sprites is ready, and with little else to come for `ready`. */
void bar_sprites(u32 map, u32 tiles, u32 wide, u32 tall, int again)
{
    if (!view.bar_text) { bar.rows = bar.complete = 0; return; }
    const LineRegs *l = line_regs(view.bar_from);
    const RegSet *r = &reg_sets[l->set];
    u32 line = (u32)view.bar_from + 1 + l->v[2], x = l->h[2] + (u32)view.left;
    u32 rows = ((line & 7) + (u32)view.bar_text + 7) / 8 > 2 ? 4 : 2;
    if (again || rows != bar.rows) {
        memset(bar.made_from, 0xff, sizeof bar.made_from);
        memset(spare.colours, 0xff, sizeof spare.colours);
        bar.rows = (u8)rows;
        bar.has_blank = rows <= MOST_ROWS;
        bar.num_sets = bar.complete = 0;
        bar.place = ~0u;                        /* also if there is nothing to show yet */
    }
    if (r->mode & 0x80 || !((r->main | r->sub) & 4)) return;
    /* Mostly nothing has changed: then neither the entries of the map nor the tiles need a look. */
    u32 place = ((line & 0x1ff) | (x & 0x1f8) << 9) ^ (map << 11 ^ tiles << 5), look = again || place != bar.place;
    for (u32 y = 0; y < rows; y++) {
        u32 a = (map + ((line >> 3) + y) % 32 * 64 + (tall && ((line >> 3) + y) & 32 ? wide ? 0x1000 : 0x800 : 0)) & 0xffff;
        look |= vram_new[a >> 10] >> (a >> 5 & 31) & 3;
        if (wide) look |= vram_new[(a + 0x800) >> 10 & 63] >> (a >> 5 & 31) & 3;
    }
    for (u32 k = 0; k < 16; k++) look |= vram_new[((tiles >> 10) + k) & 63] & bar.tiles[k];
    if (look) {
        memset(bar.tiles, 0, sizeof bar.tiles);
        bar.place = place;
    }
    u32 room = AT_ONCE, missing = 0;
    if (!bar.has_blank && ready.words <= ROOM - ACROSS * 8 - 32) {
        memset(room_for(TILES + (FIRST_TILE + MOST_ROWS * 32) * 32, ACROSS * 8), 0, ACROSS * 32);
        bar.has_blank = 1;
    }
    missing = !bar.has_blank;
    for (u32 y = 0; look && y < rows && y < MOST_ROWS; y++) {
        u32 row = ((line >> 3) + y) & (tall ? 63 : 31), a = map + (row & 31) * 64 + ((row >> 5) << (wide ? 12 : 11));
        for (u32 k = 0; k < ACROSS; k++) {
            u32 column = ((x >> 3) + k) & (wide ? 63 : 31), entry = *(const u16 *)(vram + ((a + (column & 31) * 2 + (column >> 5) * 0x800) & 0xffff));
            u32 from = (tiles + (entry & 0x3ff) * 16) & 0xffff;
            if (y * 8 >= (line & 7) + (u32)view.bar_text) entry = EMPTY;                 /* below the bar */
            else bar.tiles[entry >> 6 & 15] |= 1u << (entry >> 1 & 31);
            if (bar.made_from[y][k] == entry && !(vram_new[from >> 10] >> (from >> 5 & 31) & 1)) continue;
            if (!room || ready.words > ROOM - 32) { bar.made_from[y][k] = NONE; missing = 1; continue; }     /* next time */
            room--;
            u32 *to = room_for(TILES + (FIRST_TILE + y * 32 + k) * 32, 8), set = entry == EMPTY ? 0 : colour_set(entry >> 10 & 7) * 0x44444444u;
            for (u32 n = 0; n < 8; n++) {
                u32 v = entry == EMPTY ? 0 : *(const u16 *)(vram + from + (entry & 0x8000 ? 7 - n : n) * 2);
                v = spread[v & 255] | spread[v >> 8] << 1;
                v |= ((v | v >> 1) & 0x11111111) * 0xf & set;
                if (entry & 0x4000) {
                    v = v >> 16 | v << 16;
                    v = (v >> 8 & 0xff00ff) | (v & 0xff00ff) << 8;
                    v = (v >> 4 & 0x0f0f0f0f) | (v & 0x0f0f0f0f) << 4;
                }
                to[n] = v;
            }
            bar.made_from[y][k] = (u16)entry;
        }
    }
    if (!bar.rows) { bar.complete = 0; return; }
    if (missing) bar.place = ~0u;
    else bar.complete = 1;
    if (!bar.complete) return;                  /* a new one appears when it is dark, so it can wait */
    for (u32 n = 0; n < bar.num_sets * 4u; n++) spare_colour(n, colours[128 + bar.sets[n / 4] * 16 + (n & 3)]);
    /* The first places in the list are in front of the others, so what is there moves on to free ones. */
    u32 end = 0;
    for (u32 found = 0; end < 128 && found < SPRITES_USED; end++) found += sprite_list[end][0] == HIDDEN;
    for (u32 k = end, to = end; k--; ) {
        if (sprite_list[k][0] == HIDDEN || to <= SPRITES_USED) continue;
        to--;
        if (to == k) continue;
        sprite_list[to][0] = sprite_list[k][0];
        sprite_list[to][1] = sprite_list[k][1];
    }
    for (u32 k = 0; k < SPRITES_USED; k++) {
        sprite_list[k][0] = ((0u - (line & 7)) & 255) | ((k * WIDE - (x & 7)) & 511) << 16 | 2u << 30 | (rows == 2 ? HALF_AS_HIGH : 0);
        sprite_list[k][1] = (FIRST_TILE + k * (WIDE / 8)) | (u32)SPARE_PALETTE << 12;
    }
}
