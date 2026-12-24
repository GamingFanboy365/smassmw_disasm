/* The console's background mode 7: one layer of 1024x1024 dots that can be turned and scaled.  Super Mario World has some of its
 * bosses on it, between a status bar and a floor in mode 1.  The GBA's mode 1 has such a layer (2) and two normal ones,
 * which is just enough for BG1 and BG3.
 *
 * Video memory: tiles of BG1 at $0000, two maps from $2000, the tiles of mode 7 at $4000, those of BG3 at $8000 and the map
 * of mode 7 at $C000.  The console has the map in the low bytes and the tiles in the high bytes of the same words. */
#include <string.h>
#include "video.h"

enum { TILES = 0x4000, MAP = 0xc000, SIZE = 0x8000, MOST = 1300 };
int affine;

/* Converts what is new, 64 bytes at a time: as much as there is room for in work RAM, or all directly to video memory.
 * Returns 1 if all is done. */
COLD int affine_pieces(int direct)
{
    static u32 stopped;
    for (u32 a = direct ? stopped : 0; a < SIZE; a += 64) {
        if (!(a & 0x3ff) && !vram_new[a >> 10]) { a += 0x400 - 64; continue; }
        if (!(vram_new[a >> 10] >> (a >> 5 & 31) & 3)) continue;
        if (!direct && ready.words > MOST) { stopped = a; return 0; }
        const u32 *from = (const u32 *)(vram + a);
        volatile u32 *low = direct ? VIDEO32(MAP + a / 2) : room_for(MAP + a / 2, 8);
        volatile u32 *high = direct ? VIDEO32(TILES + a / 2) : room_for(TILES + a / 2, 8);
        for (int k = 0; k < 8; k++, from += 2) {
            u32 v = from[0], w = from[1];
            low[k] = (v & 0xff) | (v >> 8 & 0xff00) | (w & 0xff) << 16 | (w << 8 & 0xff000000);
            high[k] = (v >> 8 & 0xff) | (v >> 16 & 0xff00) | (w << 8 & 0xff0000) | (w & 0xff000000);
        }
    }
    return 1;
}

static int sign13(u32 v) { return (int)(v << 19) >> 19; }
static int clip10(int v) { return v & 0x2000 ? v | ~0x3ff : v & 0x3ff; }

/* The layer's control register where this set of registers is in use; elsewhere it is behind everything. */
u32 affine_control(u32 set)
{
    return 3u << 14 | (MAP / 0x800) << 8 | 1 << 7 | (TILES / 0x4000) << 2 | (frame_reg[0x1a] >> 6 ? 0 : 1 << 13)
        | (is_mode7(set) ? plans[set].depth[0][1] : 3u);
}

/* Where the layer's first dot on the screen is.  The GBA goes on from line to line by itself, by b and d.  The console multiplies
 * them by the number of the line and leaves out the lowest six bits of 8 bits of fraction; adding half of that up
 * front is never more than an eighth of a dot off. */
COLD void show_affine(void)
{
    int a = (s16)mode7.m[0], b = (s16)mode7.m[1], c = (s16)mode7.m[2], d = (s16)mode7.m[3], line = view.top + 1;
    int cx = sign13(mode7.m[4]), cy = sign13(mode7.m[5]), h = clip10(sign13(mode7.h) - cx), v = clip10(sign13(mode7.v) - cy);
    REG32(0x20) = (u16)a | (u32)b << 16;
    REG32(0x24) = (u16)c | (u32)d << 16;
    REG32(0x28) = (u32)(((a * h) & ~63) + ((b * v) & ~63) + cx * 256 + a * view.left + b * line - (b & 63 ? 32 : 0));
    REG32(0x2c) = (u32)(((c * h) & ~63) + ((d * v) & ~63) + cy * 256 + c * view.left + d * line - (d & 63 ? 32 : 0));
}
