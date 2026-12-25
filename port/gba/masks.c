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
    int end = view.rows ? 240 : ROWS;
    for (const u8 *shown = sprites_shown, *others; *shown != 255; shown++) {
        u32 k = *shown;
        const u32 *mask = sprite_list[k];
        u32 depth = mask[1] >> 10 & 3;
        if (mask[0] == 0x200 || !depth || !solid(mask[1] & 0x3ff)) continue;
        int size = 8 << (mask[0] >> 30), x = (int)(mask[0] << 7) >> 23, y = (int)(mask[0] & 255);
        if (y >= end) y -= 256;
        for (others = shown + 1; *others != 255; others++) {
            u32 n = *others;
            u32 *o = sprite_list[n];
            if (o[0] == 0x200 || (o[1] >> 10 & 3) >= depth) continue;
            int size2 = 8 << (o[0] >> 30), x2 = (int)(o[0] << 7) >> 23, y2 = (int)(o[0] & 255);
            if (y2 >= end) y2 -= 256;
            if (x2 < x + size && x < x2 + size2 && y2 < y + size && y < y2 + size2) o[1] = (o[1] & ~0xc00u) | depth << 10;
        }
    }
}

COLD static void move_sprites(int from, int num, int above, int up, int right)
{
    static const u8 sizes[8][2] = {{0, 1}, {0, 2}, {0, 3}, {1, 2}, {1, 3}, {2, 3}, {2, 3}, {2, 2}};
    u32 first = frame_reg[3] & 0x80 ? frame_reg[2] >> 1 : 0;
    for (u32 n = (u32)from; n < (u32)(from + num); n++) {
        const u8 *o = ppu.oam + n * 4;
        if (o[1] >= above) continue;
        u32 high = (u32)ppu.oam[0x200 + n / 4] >> (n & 3) * 2, *to = sprite_list[(n - first) & 127], v = o[3];
        int y = o[1] - up, x = o[0] - (int)(high & 1) * 256 - view.left + right;
        if (x >= COLUMNS || x <= -64) { to[0] = 0x200; continue; }
        if (to[0] == 0x200) {                   /* also belongs into the list of those that are shown */
            u8 *at = sprites_shown, k = (u8)((n - first) & 127);
            while (*at < k) at++;
            for (; k != 255; at++) { u8 next = *at; *at = k; k = next; }
            *at = 255;
        }
        to[0] = (u32)(y & 255) | ((u32)(x & 511) | (v >> 6) << 12 | (u32)sizes[frame_reg[1] >> 5][high >> 1 & 1] << 14) << 16;
        to[1] = (u32)(o[2] >> 4) << 5 | (v & 1) << 4 | (o[2] & 15) | (u32)sprite_depth[v >> 4 & 3] << 10 | (v >> 1 & 7) << 12;
    }
}

/* A text that has sprites is in front of the others: on the console those are below its box, but here Mario would be in the middle of it. */
COLD static void clear_box(void)
{
    int top = view.box_top - view.box_up, bottom = view.box_bottom - view.box_up;
    for (const u8 *at = sprites_shown; *at != 255; at++) {
        u32 *to = sprite_list[*at];
        int y = (int)(to[0] & 255), x = (int)(to[0] >> 16 & 511);
        if ((u32)(*at - view.box_first) >= (u32)view.box_num && y > top - 8 && y <= bottom && x > 32 && x < COLUMNS - 40) to[0] = 0x200;
    }
}

/* Parts of a screen that are at other places than on the console, each made of `num` sprites from number `first` on: on the screen
 * they are `up` rows higher than on the console and `right` columns further to the right. */
enum { HIDDEN = COLUMNS };
static const struct { u8 groups, first, num; s16 up, right; } parts[] = {
    /* the last page of Super Mario World's enemies: */
    {KOOPALINGS, 57, 6, 84, 2},             /* Lemmy */
    {KOOPALINGS, 47, 3, 132, 28},           /* Iggy */
    {KOOPALINGS, 27, 4, 133, -44},          /* Larry */
    {KOOPALINGS, 50, 7, 84, -8},            /* Wendy */
    {KOOPALINGS, 71, 9, -58, -8},           /* Morton */
    {KOOPALINGS, 31, 16, 75, 8},            /* Ludwig */
    {KOOPALINGS, 63, 8, -58, 22},           /* Roy */
    {KOOPALINGS, 80, 48, 0, HIDDEN},        /* Bowser */
    {BOWSER_ALONE, 27, 53, 0, HIDDEN},
    /* World 7 in Super Mario Bros. 3's ending: */
    {WORLD_7_TITLE, 0, 12, 5, 0},           /* "WORLD 7" */
    {WORLD_7_TITLE, 12, 16, 8, 0},          /* "PIPE MAZE" */
};

COLD void move_groups(void)
{
    for (u32 k = 0; k < sizeof parts / sizeof *parts; k++)
        if (parts[k].groups == view.groups) move_sprites(parts[k].first, parts[k].num, 224, parts[k].up, parts[k].right);
}

/* Sprites that belong to a status bar or the pause menu, which are at another place on the screen. */
COLD void pin_sprites(void)
{
    if (view.pin_num) move_sprites(view.pin_first, view.pin_num, view.pin_above, view.pin_up, view.pin_right);
    if (view.box) move_sprites(view.box_first, view.box_num, 224, view.box_up, view.box_right);
    if (view.box_text && view.box_num) clear_box();
}
