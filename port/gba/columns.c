/* Background mode 2: the console can scroll every column of BG1 and BG2 on its own.  Super Mario Bros. 2 changes
 * from its title to the menus and to the picture of a level's name this way.  The GBA can't, but the columns move by whole
 * tiles, so the map is put together the way it looks. */
#include "video.h"

/* How many tiles column c of the screen is moved: to the right in bits 0-5, down in bits 8-13. */
static u32 moved(int bg, u32 c, const LineRegs *l)
{
    const u16 *m = (const u16 *)(vram + ((frame_reg[9] & 0xfcu) << 9));
    u32 x = ((l->h[2] >> 3) + c - 1) & (frame_reg[9] & 1 ? 63 : 31), y = l->v[2] >> 3 & 31;
    u32 bit = 0x2000u << bg, out = 0;
    if (!c) return 0;
    m += (x & 31) + (x & 32) * 32;
    if (m[y * 32] & bit) out = (u32)((m[y * 32] & 0x3f8) - (l->h[bg] & 0x3f8)) >> 3 & 63;
    y = (y + 1) & 31;
    if (m[y * 32] & bit) out |= ((u32)((m[y * 32] & 0x3ff) - (l->v[bg] & 0x3ff)) >> 3 & 63) << 8;
    return out;
}

/* Whether any column of a layer is not where the layer's scroll position puts it. */
COLD int columns_move(int bg)
{
    for (u32 c = 1; c < 33; c++) if (moved(bg, c, line_regs(112))) return 1;
    return 0;
}

/* All rows of the layer that are on the screen.  old: a number for what the last picture had, if the map and tiles are still the same;
 * returns the one for this picture. */
COLD u32 place_columns(int bg, const u8 *row_at, u32 needed, u32 old)
{
    const LineRegs *l = line_regs(112);
    const u16 *map = (const u16 *)(vram + ((frame_reg[7 + bg] & 0xfcu) << 9));
    u16 from[64];
    for (u32 x = 0; x < 64; x++) from[x] = (u16)x;
    for (u32 c = 0; c < 33; c++) {
        u32 x = (l->h[bg] >> 3) + c, m = moved(bg, c, l);
        from[x & 63] = (u16)(((x + m) & 63) | (m & 0x3f00));
    }
    u32 mark = needed;
    for (u32 x = 0; x < 64; x++) mark = (mark ^ from[x]) * 0x01000193u;
    for (u32 s = 0; s < 32; s++) if (needed >> s & 1) mark = (mark ^ row_at[s]) * 0x01000193u;
    mark |= 1;
    if (mark == old) return mark;
    for (u32 s = 0; s < 32; s++) {
        if (!(needed >> s & 1)) continue;
        for (u32 x = 0; x < 64; x += 16) {
            u32 piece[8];
            for (u32 k = 0; k < 16; k++) {
                u32 a = from[x + k], y = row_at[s] + (a >> 8);
                u32 v = map[(a & 31) + (a & 32) * 32 + (y & 31) * 32 + (y & 32) * 64];
                piece[k / 2] = k & 1 ? piece[k / 2] | v << 16 : v;
            }
            map_piece(bg, piece, (x >> 5) * 0x800 + s * 64 + (x & 16) * 2);
        }
    }
    return mark;
}
