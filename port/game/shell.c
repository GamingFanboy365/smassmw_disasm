/* The screens before the games: the logo, the title, the game selection.  Only what takes much time.  And sound programs and
 * music, which all games send in the same way. */
#include "game.h"
#include "snes.h"

enum { SPRITES = 0x0800, SPRITE_SIZES = 0x0A20, SPRITE_BITS = 0x0A00, OFF_SCREEN_Y = 0xF0, SMALL = 0, LARGE = 2 };
enum { GREY = 0x20, COLOURED = 0x22 };      /* attributes: in front, the palette, the second half of the tiles */

static inline const u8 *cart(u32 a) { return cart_rom + ((a >> 1 & 0x3f8000) | (a & 0x7fff)); }

/* The same for an address that can also be in work RAM. */
static inline const u8 *memory(u32 a) { return (a >> 16 | 1) == 0x7f ? wram + (a & 0x1ffff) : cart(a); }

/* ---------------------------------------------------------------- sound programs and music */

void apu_block(const u8 *from, u32 bytes) __attribute__((weak));       /* port/gba/sound.c */

/* Gives the sound CPU blocks of data from the address in $00: size, address, bytes ...; a block without bytes says
 * where the program starts.  Some are copied to work RAM first.  Every byte comes with a number, and the original waits until it is sent back.  Where a
 * player on the GBA stands in for the sound CPU, that is at once. */
static void upload_to_sound(void)
{
    u32 at = word(0x00) | (u32)V(0x02) << 16, number = 0xCC, size;
    do {
        const u8 *from = memory(at), *end;
        size = from[0] | (u32)from[1] << 8;
        apu_write(2, from[2]);
        apu_write(3, from[3]);
        apu_write(1, size != 0);
        apu_write(0, number);
        from += 4;
        end = from + size;
        if (apu_block) {
            apu_block(from, size);
            number = size;
        } else for (number = 0; from < end; number++) {
            apu_write(0, number & 255);
            apu_write(1, *from++);
        }
        number = (number + 3) & 255;
        if (!number) number = 4;
        at += size + 4;
    } while (size);
    for (u32 k = 0; k < 4; k++) apu_write(k, 0);
}

/* ---------------------------------------------------------------- the title */

static inline void put_sprite(u32 n, u32 x, u32 y, u32 tile, u32 attributes, u32 size)
{
    *(u32 *)(wram + SPRITES + 4 * n) = (x & 255) | y << 8 | tile << 16 | attributes << 24;
    V(SPRITE_SIZES + n) = (u8)size;
}

/* So many in a row, with the tiles from a list, or with tiles that count up. */
static u32 sprite_row(u32 n, u32 count, u32 x, u32 y, const u8 *tiles, u32 attributes, u32 size)
{
    for (u32 k = 0; k < count; k++) put_sprite(n + k, x + k * (size ? 16 : 8), y, tiles[k], attributes, size);
    return n + count;
}
static u32 counted_row(u32 n, u32 count, u32 x, u32 y, u32 tile, u32 step, u32 size)
{
    for (u32 k = 0; k < count; k++) put_sprite(n + k, x + k * (size ? 16 : 8), y, tile + k * step, COLOURED, size);
    return n + count;
}

/* The logo is made of sprites, and so is the line with the year at the bottom. */
static void draw_title(void)
{
    enum { YEAR = 96, YEAR_Y = 0xC8, LOGO_X = 0x2A, LOGO_Y = 0x10, TOP = 1, LAST = 0x4F };
    const u8 *tiles = cart(AT_Shell_DrawSpriteRowY54_Return);           /* for number n; it begins with 1 */
    u32 n = TOP;
#if EUROPE
    sprite_row(YEAR, 10, 0x38, YEAR_Y, cart(AT_Shell_DrawTitleSprites_0982Table), COLOURED, LARGE);
#else
    counted_row(YEAR, 7, 0x48, YEAR_Y, 0xE0, 2, LARGE);
#endif
    put_sprite(0, 0x74, 0x3D, 0x9E, COLOURED, LARGE);
    n = sprite_row(n, 10, LOGO_X, LOGO_Y, tiles + n, GREY, LARGE);
    n = sprite_row(n, 11, LOGO_X, LOGO_Y + 16, tiles + n, GREY, LARGE);
    n = sprite_row(n, 11, LOGO_X, LOGO_Y + 32, tiles + n, GREY, LARGE);
    n = sprite_row(n, 23, LOGO_X, LOGO_Y + 48, tiles + n, GREY, SMALL);
    n = sprite_row(n, 4, 0x62, 0x4C, tiles + n, COLOURED, LARGE);           /* "+ Super Mario World" */
    n = sprite_row(n, 9, 0x32, 0x5C, tiles + n, COLOURED, LARGE);
    n = counted_row(n, 6, 0x32, 0x54, 0xB6, 1, SMALL);
    n = counted_row(n, 4, 0xA2, 0x54, 0xBC, 1, SMALL);
    put_sprite(LAST, 0xC2, 0x54, 0x7F, COLOURED, SMALL);
    put_sprite(LAST + 1, 0xC2, 0x5C, 0x8F, COLOURED, SMALL);
    put_sprite(LAST + 2, 0xC2, 0x64, 0x7E, COLOURED, SMALL);
    put_sprite(LAST + 3, 0xCA, 0x54, 0x8E, COLOURED, SMALL);
    /* What the original's counters are at the end. */
    V(0x00) = 0xC2;
    V(0x01) = 0x4C;
    V(0x02) = 0xC0;
    V(0x03) = 1;
    V(0x0A) = 0;
}

/* The video chip wants the size and the ninth bit of X of four sprites in one byte. */
static void pack_sprite_sizes(void)
{
    const u32 *from = (const u32 *)(wram + SPRITE_SIZES);
    for (u32 n = 0; n < 32; n++) {
        u32 v = from[n];
        V(SPRITE_BITS + n) = (u8)(v | v >> 8 << 2 | v >> 16 << 4 | v >> 24 << 6);
    }
}

/* ================================================================ glue */

ROUTINE(Shell_DrawTitleSprites, RTS, EUROPE ? 48106 : 46750)
{
    draw_title();
    return DONE;
}

ROUTINE(Shell_PackOAMHighTable, RTS, 9000)
{
    pack_sprite_sizes();
    return DONE;
}

ROUTINE(Shell_ClearOAMBuffer, RTS, 5504)
{
    for (u32 n = 0; n < 128; n++) *(u16 *)(wram + SPRITES + 4 * n) = OFF_SCREEN_Y << 8;
    c->mx = 3;
    return DONE;
}

extern const int apu_takes_time __attribute__((weak));
static u32 upload(void)
{
    if (&apu_takes_time || sound_reply(0) != 0xAA || sound_reply(1) != 0xBB) return GENERATED;
    upload_to_sound();
    return DONE;
}
ROUTINE(UploadToSPC700, RTS, 0) { return upload(); }            /* the menus, and all games but the last */
ROUTINE(SMW_UploadToSPC700, RTS, 0) { return upload(); }
