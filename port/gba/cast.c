/* Super Mario World's last page of enemies is shown as two, the Koopalings and then Bowser (show_cast() in view.c), who gets
 * the floor of his last fight.  On the console it is one black page.  The music ends with "THE END", so the time for one more
 * comes from the other pages: each is there for a little shorter, and the ending is as long as before. */
#include "../game/smw.h"
#include "video.h"

#undef V
#define V(a) wram[a]
#define LARGE __attribute__((section(".ewram")))
extern const u32 rom_is_pal;            /* the European game */

enum { WIDE = 32, HIGH = 32, MAP = 0x4000 / 2, BLACK = 0x14FA };         /* BG1's map in words, and the tile that it is full of */

COLD static void put_words(u32 to, const u16 *from, u32 words)
{
    ppu_write(0x15, 0x80);
    ppu_write(0x16, to & 255);
    ppu_write(0x17, to >> 8);
    while (words--) {
        ppu_write(0x18, *from & 255);
        ppu_write(0x19, *from++ >> 8);
    }
}

/* The colours of one of the game's backgrounds: six in each of the first two palettes, from the third on. */
COLD static void background_colours(u32 number)
{
    const u8 *from = cart_table(rom_is_pal ? 0x30B0A0 : 0x30B0C0) + TABLE(LoadLevelPalettes_Temp00Table)[number];
    for (u32 row = 0; row < 2; row++) {
        ppu_write(0x21, row * 16 + 2);
        for (u32 k = 0; k < 12; k++) ppu_write(0x22, *from++);
    }
}

/* The castle's roof below a black sky, where the last fight is.  There it is made of sprites, whose tiles aren't loaded here. */
COLD static void draw_roof(void)
{
    enum { COLOURS = 6, FILE = 0x24, UNPACKED = 0xAD00, PACKED = 24, PLACE = 0x180, TOP = 18, UNEVEN = TOP + 3,
           BRICKS = 0, ENDS = 2, BATTLEMENT = 4 };
    static const u8 tiles[6] = {0x08, 0x09, 0x18, 0x19, 0x13, 0x14};    /* pairs: a row of bricks, the next one, a battlement */
    u16 line[WIDE];
    smw_unpack_graphics(FILE);
    for (u32 n = 0; n < 6; n++) {       /* three bits per pixel */
        const u8 *from = wram + UNPACKED + tiles[n] * PACKED;
        for (u32 y = 0; y < 8; y++) {
            line[y] = (u16)rom_word(from, y * 2);
            line[8 + y] = from[16 + y];
        }
        put_words((PLACE + n) * 16, line, 16);
    }
    for (u32 y = 0; y < HIGH; y++) {
        for (u32 x = 0; x < WIDE; x++) {
            u32 block = x / 2 % 6, pair = (y - TOP) & 1 ? BRICKS : ENDS;
            int there = y == TOP ? block % 3 == 0 : y > TOP && (y < UNEVEN || block == 0 || block > 2);
            line[x] = (u16)(there ? PLACE + (y == TOP ? BATTLEMENT : pair) + (x & 1) : BLACK);
        }
        put_words(MAP + y * WIDE, line, WIDE);
    }
    background_colours(COLOURS);
}

u8 bowser_alone LARGE;                  /* the second half of the page */
COLD void split_last_page(void)
{
    enum { WORLD = 10, LOADING = 0x23, FADE_IN, SHOW, FADE_OUT, LAST = 12, NONE = 0xff, BRIGHT = 15, DARK = 2 };
    static u8 page LARGE, half LARGE;
    u8 *left = &V(0x145B), *light = &V(0x0DAE);
    u32 mode = V(0x1ff00) == WORLD ? V(0x0100) : 0, shorter = rom_is_pal ? 14 : 20;
    if (mode < LOADING || mode > FADE_OUT) {
        page = NONE;
        bowser_alone = 0;
    } else if (mode == FADE_IN && page != V(0x1DE9)) {      /* a new page, with its time set; the screen is still black */
        page = V(0x1DE9);
        if (page < LAST) *left = (u8)(*left - shorter);
        else *left = half = (u8)((*left + LAST * shorter) / 2);
    } else if (mode == SHOW && page == LAST) {
        if (bowser_alone) {
            u32 since = (u32)half - *left;
            if (since <= BRIGHT) *light = (u8)since;
        } else if (*left <= BRIGHT + DARK) {
            *light = *left > DARK ? (u8)(*left - DARK) : 0;
            if (*left == 1) {
                *left = half;
                bowser_alone = 1;
                draw_roof();
            }
        }
    }
}
