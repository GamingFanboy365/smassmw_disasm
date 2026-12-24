/* Super Mario Bros. 3: loading: packed data, and the first filling of a level's map. */
#include "smb3.h"

/* ---------------------------------------------------------------- packed data */

/* Reads on from the pointer in $08-$0A.  A bank of the cartridge begins at $8000. */
static u32 next_byte(void)
{
    u32 low = word(0x08), v = in_memory((u32)V(0x0A) << 16 | low)[0];
    if (++low == 0x10000) { low = 0x8000; V(0x0A)++; }
    set_word(0x08, low);
    return v;
}

/* Unpacks to the address in $00-$02.  Each piece begins with its kind (three bits) and length (five bits);
 * kind 7 means that the kind and a longer length of ten bits follow. */
static void unpack(Cpu *c)
{
    enum { COPY = 0, SAME = 1, TWO_IN_TURN = 2, COUNT_UP = 3, LONG = 7, END = 0xFF };  /* 4 and more: repeat */
    u32 to = word(0x00) | (u32)V(0x02) << 16, done = 0, piece;

    while ((piece = next_byte()) != END) {
        u32 kind = piece >> 5, length = (piece & 0x1F) + 1, first, second, n;
        V(0x05) = (u8)piece;
        if (kind == LONG) {
            kind = piece >> 2 & 7;
            length = ((piece & 3) << 8 | next_byte()) + 1;
        }
        set_word(0x03, length);
#define OUT(v) (wram[(to + (done++ & 0xFFFF)) & 0x1FFFF] = (u8)(v))
        c->A = length;
        if (kind == COPY) {
            for (n = 0; n < length; n++) OUT(next_byte());
            set_word(0x03, 0);
            continue;
        }
        first = next_byte();
        if (kind == SAME)
            for (n = 0; n < length; n++) OUT(first);
        else if (kind == COUNT_UP)
            for (n = 0; n < length; n++) OUT(first + n);
        else {
            second = next_byte();
            if (kind == TWO_IN_TURN) {
                for (n = 0; n < length; n++) OUT(n & 1 ? second : first);
                c->A = (length & 1 ? second : first) << 8;
            } else {                            /* what is there already, from this place on */
                u32 from = first << 8 | second;
                for (n = 0; n < length; n++) OUT(wram[(to + ((from + n) & 0xFFFF)) & 0x1FFFF]);
                set_word(0x03, 0);
                c->A = first << 8;
            }
        }
#undef OUT
    }
    set_a(c, END);
    c->X = V(0x08);
    c->Y = done & 0xFF;
}

/* ---------------------------------------------------------------- the map of a level */

enum { SCREENS = 15, SCREEN_BYTES = 0x1B0, LOWER_PART = 0xC0 };

/* The same block at one place of every screen; none in the second map. */
static void fill_place(u32 at, u32 block)
{
    u8 *map = &wram[LEVEL_MAP + at], *second = map + SECOND_MAP;
    for (u32 n = 0; n < SCREENS; n++, map += SCREEN_BYTES, second += SCREEN_BYTES) {
        *map = (u8)block;
        *second = 0;
    }
}

/* ================================================================ glue */

ROUTINE(SMB3_Decompress, RTS, 1697003) { unpack(c); return DONE; }

ROUTINE(SMB3_StoreTileAllScreens_Row00, RTL, 1316)
{
    fill_place(c->X, reg_a(c));
    c->X = (c->X + 1) & 0xFF;
    return DONE;
}

ROUTINE(SMB3_StoreTileAllScreens_Row0C, RTL, 1296) { fill_place(LOWER_PART + c->X, reg_a(c)); return DONE; }

ROUTINE(SMB3_ClearTileAttrAtY, RTL, 400)
{
    wram[((word(0x2E) | (u32)V(0x30) << 16) + SECOND_MAP + c->Y) & 0x1FFFF] = 0;
    return DONE;
}
