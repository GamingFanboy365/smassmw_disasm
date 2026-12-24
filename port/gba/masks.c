/* The console decides first which sprite is in front, by its number, and only then whether a layer hides it.  So a
 * sprite with a low number behind a layer also hides the other sprites there: Super Mario Bros. 3 puts one with a
 * single colour where someone goes into a pipe.  The GBA would show the other sprite.  Here the sprites that touch such
 * a mask go behind the layer, too. */
#include "video.h"

/* Every dot of an 8x8 tile is set.  tile: the GBA's number, which list_sprites() has made. */
static int solid(u32 tile)
{
    u32 console = (tile & 16) << 4 | (tile >> 1 & 0xf0) | (tile & 15);
    const u16 *p = (const u16 *)(vram + ((frame_reg[1] & 3u) << 14) + console * 32);
    for (int k = 0; k < 8; k++) {
        u32 v = p[k] | p[k + 8];
        if (((v | v >> 8) & 0xff) != 0xff) return 0;
    }
    return 1;
}

COLD void mask_sprites(u32 seen)
{
    if (!(seen & (seen - 1))) return;           /* all have the same priority */
    for (u32 k = 0; k < 127; k++) {
        const u32 *mask = sprite_list[k];
        u32 depth = mask[1] >> 10 & 3;
        if (mask[0] == 0x200 || !depth || !solid(mask[1] & 0x3ff)) continue;
        int size = 8 << (mask[0] >> 30), x = (int)(mask[0] << 7) >> 23, y = (int)(mask[0] & 255);
        if (y >= ROWS) y -= 256;
        for (u32 n = k + 1; n < 128; n++) {
            u32 *o = sprite_list[n];
            if (o[0] == 0x200 || (o[1] >> 10 & 3) >= depth) continue;
            int size2 = 8 << (o[0] >> 30), x2 = (int)(o[0] << 7) >> 23, y2 = (int)(o[0] & 255);
            if (y2 >= ROWS) y2 -= 256;
            if (x2 < x + size && x < x2 + size2 && y2 < y + size && y < y2 + size2) o[1] = (o[1] & ~0xc00u) | depth << 10;
        }
    }
}
