/* Sprites on a screen that is shown without some of its rows (view.rows, see view.c).  The GBA can't leave out rows of a sprite, so
 * each gets its own tiles without them.  Those are in the half of the sprites' video memory that the console's tiles don't need.
 * There are 128 places, and the same tiles in the same row share one.  A new one is made where nothing is on the screen. */
#include <string.h>
#include "video.h"

#define LARGE __attribute__((section(".ewram")))
enum { PLACES = 128, FIRST_TILE = 512, TILES = 0x10000 };
static struct { u32 made_from[PLACES]; u8 used[PLACES], before[PLACES], found_at[256], rows[ROWS]; u16 blocks[PLACES]; } s LARGE;
/* found_at: the place of the tiles with this number, see `hash`; it can be out of date */
/* blocks: the KBs of the sprites' tiles that a place was made from, a bit each */

static u8 squeezed;                             /* counts pictures */

static u32 tile_at(u32 from, int t) { return (from + (u32)(t & 1) * 32 + (u32)(t >> 1) * 512) & 0xffff; }

COLD static void make(u32 place, u32 from, int size, int top, int y, int flip)
{
    u32 tiles[4][8];
    int wide = size / 8;
    for (int t = 0; t < wide * wide; t++) tile4((const u16 *)(vram + tile_at(from, t)), tiles[t]);
    for (int row = 0; row < size; row++) {
        int now = y + row < ROWS ? s.rows[y + row] - top : size;
        if (flip) now = size - 1 - now;
        for (int x = 0; x < wide; x++)
            VIDEO32(TILES + (place + (u32)x + (u32)(row >> 3) * 32) * 32)[row & 7] = now >= 0 && now < size ? tiles[(now >> 3) * 2 + x][now & 7] : 0;
    }
}

/* Super Mario Bros. 3's title: the copyright line, which is a little too far right for the screen's middle; and the arrow. */
static int is_copyright(const u8 *o) { return o[1] > 193 && o[3] == 0x35; }
static int is_arrow(const u8 *o) { return o[2] == 0x4F && o[3] == 0x20; }

COLD void squeeze_sprites(void)
{
    enum { TOO_FAR = 3 };
    static u32 running, look;                   /* look: where a free place was found last */
    u32 first = frame_reg[3] & 0x80 ? frame_reg[2] >> 1 : 0, any = 0, base = (frame_reg[1] & 7u) << 14;
    if (!view.rows) { running = 0; return; }
    if (!running || memcmp(s.rows, view.rows, ROWS)) {
        memcpy(s.rows, view.rows, ROWS);
        memset(s.made_from, 0, sizeof s.made_from);
        memset(s.used, squeezed - 3, sizeof s.used);
        running = 1;
    }
    squeezed++;
    for (u32 k = 0; k < 16; k++) if (vram_new[(base >> 10 & 63) + k]) any |= 1u << k;
    if (any) for (u32 n = 0; n < PLACES; n++) {     /* those made from tiles that are different now, also if no sprite shows them */
        if (!(s.blocks[n] & any)) continue;
        u32 key = s.made_from[n], from = base + ((key >> 16 & 1) << 8 | (key >> 8 & 255)) * 32;
        if (key) for (int t = 0, num = key >> 29 & 1 ? 4 : 1; t < num; t++)
            if (vram_new[tile_at(from, t) >> 10] >> (tile_at(from, t) >> 5 & 31) & 1) s.made_from[n] = 0;
    }
    for (u32 k = 0; k < 128; k++) {
        u32 *to = sprite_list[k], n;
        if (to[0] & 0x200) continue;            /* most are not on the screen */
        const u8 *o = ppu.oam + (k + first) % 128 * 4;
        u32 from = base + ((o[3] & 1u) << 8 | o[2]) * 32;
        int size = 8 << (to[0] >> 30), top = o[1] < 240 ? o[1] : o[1] - 256, y = row_place[top < 0 ? 0 : top];
        if (size > 16) continue;
        if (view.sprites_up && is_copyright(o)) {
            to[0] = (to[0] & ~(0x1ffu << 16)) | ((to[0] - ((u32)TOO_FAR << 16)) & 0x1ffu << 16);
        } else if (view.sprites_up && !is_arrow(o)) {
            top -= view.sprites_up;
            to[0] = top <= -size || top >= ROWS ? 0x200 : (to[0] & ~255u) | ((u32)top & 255);
            continue;
        }
        if (y >= ROWS) { to[0] = 0x200; continue; }
        u32 key = 1u << 31 | (u32)size << 25 | (u32)(o[3] & 0x81) << 16 | (u32)o[2] << 8 | o[1];
        u32 hash = (key ^ key >> 8 ^ key >> 13) & 255, tile;
        n = s.before[k];                /* the same as in the last picture */
        if (s.made_from[n] != key) n = s.found_at[hash];
        if (s.made_from[n] != key) {
            u32 left = PLACES;
            while (left && (u8)(squeezed - s.used[look]) <= 2) { look = (look + 1) % PLACES; left--; }  /* the picture before may still show it */
            if (!left) { to[0] = 0x200; continue; }
            s.found_at[hash] = (u8)(n = look);
        }
        tile = FIRST_TILE + (n >> 4) * 64 + (n & 15) * 2;
        if (s.made_from[n] != key) {
            make(tile, from, size, top, y, o[3] >> 7);
            s.made_from[n] = key;
            s.blocks[n] = (u16)(1u << ((from - base) >> 10 & 15) | 1u << ((from - base + (size > 8 ? 512 : 0)) >> 10 & 15));
        }
        s.used[n] = squeezed;
        s.before[k] = (u8)n;
        to[0] = (to[0] & ~(255u | 1u << 29)) | (u32)y;
        to[1] = (to[1] & ~0x3ffu) | tile;
    }
}

/* "ADVANCE" below "SUPER MARIO ALL-STARS", which is only on the GBA.  It has the colours of "SUPER MARIO", so it appears with it.
 * Its tiles take the last places, as long as the title is there; `like` is one of the logo's sprites. */
COLD void add_advance(const u32 *like)
{
    enum { WIDE = 87, HIGH = 12, LEFT = 76, TOP = 53, SPRITES_USED = 3, FIRST_SPRITE = 56, FIRST_PLACE = PLACES - 2 * SPRITES_USED,
           WHITE = 4, CREAM = 6, EDGE = 15, MADE = 1, NOT_SHOWN = 0x200, WIDE_SHAPE = 1 << 14 };
    static const char word[HIGH - 2][WIDE - 1] = {
        "     #####     ########    ####   ####   #####     ###    ###     #######   #########",
        "     ######    #########   ####   ####   ######    ####   ###    ########   #########",
        "   ### ###     ###  ####   ###   ###   ### ###    #####  ###   ####  ###   ###       ",
        "   ### ###     ###   ###   ###   ###   ### ###    ###### ###   ###         ###       ",
        "   ### ###     ###   ###    ### ###    ### ###    ##########   ###         #######   ",
        "  #########    ###   ###    ### ###   #########   ### ######   ###         #######   ",
        " #########    ###   ###    ### ###   #########   ###  #####   ###         ###        ",
        " ###   ###    ###  ####     #####    ###   ###   ###   ####   ####  ###   ###        ",
        "####   ####  #########      #####   ####   ####  ###    ###    ########   #########  ",
        "####   ####  ########        ###    ####   ####  ###    ###     ######    #########  ",
    };
    int made = 1;
    for (u32 n = FIRST_PLACE; n < PLACES; n++) {
        if (s.made_from[n] == MADE) continue;
        if ((u8)(squeezed - s.used[n]) <= 2) return;        /* the picture before may still show something else there */
        made = 0;
    }
    for (u32 n = FIRST_PLACE; n < PLACES; n++) {
        s.made_from[n] = MADE;
        s.used[n] = (u8)squeezed;
        s.blocks[n] = 0;
    }
    u32 tile = FIRST_TILE + (FIRST_PLACE >> 4) * 64 + (FIRST_PLACE & 15) * 2;
    if (!made) for (int y = 0; y < 16; y++) for (int at = 0; at < SPRITES_USED * 32; at += 8) {
        u32 pixels = 0;
        for (int x = at; x < at + 8; x++) {
            int near = 0, on = 0;                           /* a letter, or next to one */
            for (int v = y - 2; v <= y; v++) for (int u = x - 2; u <= x; u++)
                if (v >= 0 && v < HIGH - 2 && u >= 0 && u < WIDE - 2 && word[v][u] == '#') { near = 1; on |= v == y - 1 && u == x - 1; }
            pixels |= (u32)(on ? y < 5 ? WHITE : CREAM : near ? EDGE : 0) << (x & 7) * 4;
        }
        VIDEO32(TILES + (tile + (u32)at / 8 + (u32)(y >> 3) * 32) * 32)[y & 7] = pixels;
    }
    for (u32 n = 0; n < SPRITES_USED; n++) {
        u32 *to = sprite_list[FIRST_SPRITE + n];
        to[0] = like[0] & NOT_SHOWN ? NOT_SHOWN : 2u << 30 | (LEFT + n * 32) << 16 | WIDE_SHAPE | (like[0] & 0x1c00) | TOP;
        to[1] = (like[1] & 0xfc00) | (tile + n * 4);
    }
}

/* The line with the year on the first two titles, which can so be in any row.  It takes the last places, too. */
COLD void add_year(u32 map, u32 tiles)
{
    enum { WIDE = 20, FIRST_PLACE = PLACES - WIDE / 2, MADE = 2, LAST_SPRITE = 127, WIDE_SHAPE = 1 << 14, IN_FRONT = 2 };
    const Move *m = view.move;
    const u16 *text = (const u16 *)(vram + map) + m->row * 32 + m->column;
    const LineRegs *l = line_regs(m->row * 8);
    u32 tile = FIRST_TILE + (FIRST_PLACE >> 4) * 64 + (FIRST_PLACE & 15) * 2, dots[8], palette = 0;
    int make = 0, x = m->column * 8 - (l->h[0] & 0x1ff) - view.left;
    for (u32 n = FIRST_PLACE; n < PLACES; n++) {
        if (s.made_from[n] != MADE) {
            if ((u8)(squeezed - s.used[n]) <= 2) return;    /* the picture before may still show something else there */
            make = 1;
        }
    }
    for (u32 n = FIRST_PLACE; n < PLACES; n++) {
        s.made_from[n] = MADE;
        s.used[n] = (u8)squeezed;
        s.blocks[n] = 0;
    }
    make |= vram_new[(map + m->row * 64) >> 10] >> ((map + m->row * 64) >> 5 & 31) & 3;
    for (u32 k = 0; k < WIDE; k++) {
        u32 v = k < m->width ? text[k] : 0, from = (tiles + (v & 0x3ff) * 32) & 0xffff;
        if (!k) palette = v >> 10 & 7;
        if (!make && !(vram_new[from >> 10] >> (from >> 5 & 31) & 1)) continue;
        tile4((const u16 *)(vram + from), dots);
        for (u32 n = 0; n < 8; n++) VIDEO32(TILES + (tile + k) * 32)[n] = k < m->width ? dots[n] : 0;
    }
    for (u32 n = 0; n < 16; n++) spare_colour(n, colours[palette * 16 + n]);
    for (u32 n = 0; n < WIDE / 4; n++) {
        u32 *to = sprite_list[LAST_SPRITE - n];
        int at = x + (int)n * 32;
        if (to[0] != 0x200 || at <= -32 || at >= COLUMNS) continue;
        to[0] = (u32)view.year | WIDE_SHAPE | ((u32)at & 511) << 16 | 1u << 30;
        to[1] = (tile + n * 4) | (u32)sprite_depth[IN_FRONT] << 10 | (u32)SPARE_PALETTE << 12;
    }
}
