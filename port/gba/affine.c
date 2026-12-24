/* The console's background mode 7: one layer of 1024x1024 dots that can be turned and scaled.  Super Mario World has some of its
 * bosses on it, between a status bar and a floor in mode 1.  The GBA's mode 1 has such a layer (2) and two normal ones,
 * which is just enough for BG1 and BG3.
 *
 * Video memory: tiles of BG1 at $0000, two maps from $2000, the tiles of mode 7 at $4000, those of BG3 at $8000 and the map
 * of mode 7 at $C000.  The console has the map in the low bytes and the tiles in the high bytes of the same words.
 *
 * The place of each line of the layer goes with the other registers of the layers, which are just before.  That makes this table
 * longer.  What comes after it moves to the end of `ready`: there are fewer other tiles then. */
#include <stddef.h>
#include <string.h>
#include "video.h"

enum { TILES = 0x4000, MAP = 0xc000, SIZE = 0x8000, MOST = 1300 };
int affine;
/* To $4000008. */
struct Place { u32 control[2], scroll[4]; u16 matrix[4]; int x, y; };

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

/* Puts the first dot of each line into the finished table.  Returns where the rest of the table is now. */
COLD const struct LineTable *affine_lines(struct LineTable *t)
{
    enum { REST = offsetof(struct LineTable, backdrop), WORDS = (sizeof(struct LineTable) - REST) / 4 };
    static int other;
    _Static_assert(ROOM - 2 * WORDS >= AFFINE_ROOM, "no room for the tables");
    _Static_assert(sizeof(struct Place) * ROWS <= sizeof(struct LineTable), "the table is too long");
    int a = (s16)mode7.m[0], b = (s16)mode7.m[1], c = (s16)mode7.m[2], d = (s16)mode7.m[3];
    int cx = sign13(mode7.m[4]), cy = sign13(mode7.m[5]), h = clip10(sign13(mode7.h) - cx), v = clip10(sign13(mode7.v) - cy);
    int x = ((a * h) & ~63) + ((b * v) & ~63) + cx * 256 + a * view.left, y = ((c * h) & ~63) + ((d * v) & ~63) + cy * 256 + c * view.left;
    u32 control = 3 << 14 | (MAP / 0x800) << 8 | 1 << 7 | (TILES / 0x4000) << 2 | (frame_reg[0x1a] >> 6 ? 0 : 1 << 13);
    u32 *rest = ready.data + ROOM - (other ^= 1) * WORDS - WORDS;
    memcpy(rest, t->backdrop, WORDS * 4);
    for (int n = ROWS - 1; n >= 0; n--) {               /* it gets longer, so from the end */
        struct Place *to = (struct Place *)t->line + n;
        const u32 *from = (const u32 *)&t->line[n];
        u32 set = line_regs(console_row(n))->set, control0 = from[0], scroll0 = from[2], scroll1 = from[3];
        int line = console_row(n) + 1;
        to->control[0] = control0;
        to->control[1] = control | (is_mode7(set) ? plans[set].depth[0][1] : 3);
        to->scroll[0] = scroll0;
        to->scroll[1] = scroll1;
        to->matrix[0] = (u16)a;
        to->matrix[1] = 0;              /* not needed, each line has its place */
        to->matrix[2] = (u16)c;
        to->matrix[3] = 0;
        to->x = x + ((b * line) & ~63);
        to->y = y + ((d * line) & ~63);
    }
    return (const struct LineTable *)((u8 *)rest - REST);
}

COLD void show_affine(const struct LineTable *t) { every_line(0, t->line, 0x04000008, 10); }
