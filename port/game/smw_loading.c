/* Super Mario World: what is unpacked and copied before a level begins. */
#include "smw.h"

/* ---------------------------------------------------------------- an empty level */

/* These take many frames in the original, so their exact time is counted, in master cycles. */

/* Layer 2 as a picture, which the level's header points to: runs of up to 128 equal bytes (bit 7) or of different ones,
 * to $7EB900; ends with $FF, $FF.  All blocks get tiles from the background's list. */
static u32 unpack_background(void)
{
    const u8 *from = cart_table(word(0x68) | (u32)V(0x6A) << 16);
    u32 at = 0, to = 0, time = 194;
    V(0x0F) = 0x7E;
    do {
        u32 kind = from[at++], size = (kind & 0x7F) + 1;
        for (u32 k = 0; k < size; k++) wram[(word(0x0D) + to++) & 0xffff] = from[kind & 0x80 ? at : at++];
        if (kind & 0x80) { at++; time += 270 + 284 + 144 * size + 156; }
        else time += 270 + 444 * size + 156;
        time += from[at] == 0xFF ? 94 + 6 * (from[at + 1] != 0xFF) : 6;
    } while (from[at] != 0xFF || from[at + 1] != 0xFF);
    V(0x07) = 0xFF;
    set_word(0x03, at);
    set_word(0x05, to);
    for (u32 k = 0; k < 0x200; k++) set_word(0x0FBE + 2 * k, 0x9100 + 8 * k);
    set_word(0x00, 0xA100);
    return time + 102 + 254 * 0x200 - 6 + 70;
}

/* Everything up to the level's objects. */
static u32 clear_level(void)
{
    enum { EMPTY = 0x25, LOW = 0x0C700, HIGH = 0x1C700, SIZE = 0x3800, PICTURE_LOW = 0xB900, PICTURE_HIGH = 0xBD00 };
    u32 time = 90 + 156 * 0x200 - 6 + 88;
    memset(wram + PICTURE_LOW, EMPTY, 0x400);
    V(0x1928) = 0;
    if (V(0x6A) == 0xFF) {                      /* a picture as layer 2, not blocks */
        int second = word(0x68) >= 0xE8FE;
        memset(wram + PICTURE_HIGH, second, 0x400);
        V(0x6A) = 0x2B;
        V(0x1932) = 0;
        tileset = 0;
        set_word(0x0D, PICTURE_LOW);
        time += 118 + (second ? 24 : 6) + 38 + 140 * 0x200 - 6 + 228 + unpack_background();
    } else
        time += 6;
    memset(wram + LOW, EMPTY, SIZE);
    memset(wram + HIGH, 0, SIZE);
    return time;
}

/* ---------------------------------------------------------------- pictures */

/* Where the packed bytes are read: they go on in the next bank of the cartridge. */
struct Reader { const u8 *from; u32 at, time; };

/* Copies from the cartridge.  A word at a time where it can: reading single bytes there is slow. */
static const u8 *copy_packed(u8 *to, const u8 *from, u32 size)
{
    for (; size && (uintptr_t)from & 3; size--) *to++ = *from++;
    if ((uintptr_t)to & 1)
        for (; size >= 4; size -= 4, to += 4, from += 4) {
            u32 v = *(const u32 *)(const void *)from;
            to[0] = (u8)v;
            *(u16 *)(void *)(to + 1) = (u16)(v >> 8);
            to[3] = (u8)(v >> 24);
        }
    else
        for (; size >= 4; size -= 4, to += 4, from += 4) {
            u32 v = *(const u32 *)(const void *)from;
            *(u16 *)(void *)to = (u16)v;
            *(u16 *)(void *)(to + 2) = (u16)(v >> 16);
        }
    while (size--) *to++ = *from++;
    return from;
}

/* Unpacks to `to`.  A command byte has a kind in bits 5-7 and a size - 1 in bits 0-4; for bigger sizes bits 5-7 are set,
 * the kind is in bits 2-4, and bits 0-1 and the next byte are the size - 1. */
static void unpack(struct Reader *r, u8 *to)
{
    enum { COPY = 0, SAME = 1, TWO = 2, COUNT = 3 };            /* 4 and more: a part that is already there */
    const u8 *from = r->from;
    u8 *next = to;
    u32 time = 0, last = 0x100, left = 0, bytes, banks = 0;
    for (;;) {
        u32 command = *from++, kind = command >> 5, size = (command & 31) + 1, a, b;
        if (command == 0xFF) break;
        last = command;
        time += 110 + 114 + 112;
        if (kind == 7) {
            kind = command >> 2 & 7;
            size = (command & 3) << 8;
            size += *from++ + 1;
            time += 78;
        }
        left = size;
        switch (kind) {
        case COPY:
            time += 162 * size + 22;
            from = copy_packed(next, from, size);
            next += size;
            left = 0;
            break;
        case SAME:
            time += 16 + 30 + 32 + 98 * size + 22;
            memset(next, *from++, size);
            next += size;
            break;
        case TWO:
            a = *from++;
            b = *from++;
            time += 16 + 60 + 20 + 32 + 112 * size + ((size - 1) / 2 + (size & 1)) * 6 + 30;
            for (u32 k = 0; k < size; k++) *next++ = (u8)(k & 1 ? b : a);
            break;
        case COUNT:
            a = *from++;
            time += 16 + 60 + 32 + 112 * size + 18;
            while (size--) *next++ = (u8)a++;
            break;
        default:
            a = *from++;
            b = *from++;
            time += 22 + 20 + (EUROPE ? 34 : 14) + 338 * size + 18;
            {
                const u8 *there = to + (EUROPE ? b << 8 | a : a << 8 | b);
                /* Two bytes at a time, unless the part goes on into what it makes. */
                if (!(((uintptr_t)there | (uintptr_t)next) & 1) && (u32)(next - there) >= 2)
                    for (; size >= 2; size -= 2, next += 2, there += 2) *(u16 *)(void *)next = *(const u16 *)(const void *)there;
                while (size--) *next++ = *there++;
            }
            left = 0;
        }
    }
    if (last != 0x100) {                        /* what the original leaves behind */
        V(0x8F) = (u8)last;
        set_word(0x8D, left);
    }
    /* Each byte read takes its time, and more where a bank ends. */
    bytes = (u32)(from - r->from);
    if (bytes >= 0x10000 - (r->at & 0xffff)) banks = 1 + (bytes - (0x10000 - (r->at & 0xffff))) / 0x8000;
    r->time += time + 236 * bytes + 56 * banks;
    r->at += bytes + banks * 0x8000;
    r->from = from;
}

/* Unpacks one of the 50 graphics files to $7EAD00.  Returns the time it takes in the original. */
static u32 unpack_graphics(u32 file)
{
    u32 at = TABLE(DecompressGfxFile_Ptrs)[file] | (u32)TABLE(DecompressGfxFile_Ptrs_2)[file] << 8 |
             (u32)TABLE(DecompressGfxFile_Ptrs_3)[file] << 16;
    struct Reader r = {cart_table(at), at, 0};
    set_word(0x00, 0xAD00);
    V(0x02) = 0x7E;
    unpack(&r, wram + 0xAD00);
    set_word(0x8A, r.at);
    V(0x8C) = (u8)(r.at >> 16);
    return r.time + 670 + 6 * (((AT_SMW_DecompressGfxFile_Ptrs_2 & 255) + file) >> 8) + 6 * (((AT_SMW_DecompressGfxFile_Ptrs_3 & 255) + file) >> 8);
}

/* The player's and the animated tiles: 384 of them with three bits per pixel, which get an empty fourth bit and go to $7E7D00.
 * They are made in place of the packed ones from the end on.  Then the first file of that bank is unpacked and stays packed that way. */
static u32 unpack_moving_tiles(void)
{
    enum { TILES = 384, PACKED = 0x2000, UNPACKED = 0x7D00 };
    struct Reader r = {cart_table(0x4ABFC0), 0x4ABFC0, 0};
    unpack(&r, wram + PACKED);
    for (u32 n = 0; n < TILES; n++) {
        const u8 *from = wram + PACKED + 24 * n;
        u8 *to = wram + UNPACKED + 32 * n;
        memcpy(to, from, 16);
        for (u32 k = 0; k < 8; k++) { to[16 + 2 * k] = from[16 + k]; to[17 + 2 * k] = 0; }
    }
    set_word(0x00, PACKED);
    V(0x02) = 0x7E;
    r.at = (r.at & 0xff0000) | 0x8000;
    r.from = cart_table(r.at);
    unpack(&r, wram + PACKED);
    set_word(0x8A, r.at);
    V(0x8C) = (u8)(r.at >> 16);
    return r.time + 1798498;
}

/* Unpacks a file of 128 tiles, which have three bits per pixel, and puts them where the picture's memory address points.
 * The fourth bit is 0, or for some files or tiles 1 where the pixel is not 0: colours 8 to 15. */
static u32 put_up_graphics(u32 file)
{
    const u8 *from = wram + 0xAD00;
    u32 time = unpack_graphics(file), all, some, k = 0;
    if (file == 1 && V(0x1EEB) & 0x80) time += unpack_graphics(0x31);           /* the special world is done */
    all = (tileset >= 0x11 && file == 8) || file == 0x1E;
    some = file == 1 || file == 0x17;
    if (!all) set_word(0x1BBC, some ? 0xffff : 0);
    for (u32 left = 128; left--; from += 24) {
        u16 tile[16];
        int fourth = all || (some && (left >= 0x7E || (left & 0x7E) == 0x6E));
        for (k = 0; k < 8; k++) {
            u32 low = from[2 * k], high = from[2 * k + 1], third = from[16 + k];
            tile[k] = (u16)(low | high << 8);
            tile[8 + k] = (u16)(third | (fourth ? (low | high | third) << 8 : 0));
        }
        to_picture_memory((const u8 *)tile, 32);
        set_word(0x0A, fourth ? 0xFF00 : 0);
    }
    /* What the original leaves behind. */
    from -= 24;
    for (k = 0; k < 8; k++) V(0x1BB3 + 7 - k) = from[2 * k] | from[2 * k + 1];
    V(0x1BB2) = V(0x1BB3);
    set_word(0x0C, from[23]);
    set_word(0x00, 0xB900);
    if (all) return time + 210 + (tileset < 0x11 ? 6 + 32 + 6 : file == 8 ? 32 + 6 : 32 + 32 + 6) + 128 * 6296 + 120 * 6 + 154;
    if (some) time += file == 1 ? 16670 + (V(0x1EEB) & 0x80 ? 88 : 0) : 16654;
    return time + 128 * 6326 + 528 + (tileset < 0x11 ? 0 : 26);
}

/* ---------------------------------------------------------------- blocks and sprites of a level */

/* Where the look of each of the 512 blocks is described: many are the same in all tilesets, the others have their own.
 * Returns the time it takes. */
static u32 find_block_looks(void)
{
    enum { SLOPE_KINDS = EUROPE ? 0xE59B : 0xE55E, WHERE = 0x0FBE, COMMON = 0, BY_TILESET = 1 };
    const u8 *shared = TABLE(Map16SharedBitmap);
    u32 at[2] = {0x8000, rom_word(TABLE(Map16TilesetBase), 2 * tileset)}, time = 684 + 64 * 172 - 6 + 48, k;
    for (k = 0; k < 512; k++) {
        int kind = shared[k >> 3] << (k & 7) & 0x80 ? COMMON : BY_TILESET;
        set_word(WHERE + 2 * k, at[kind]);
        at[kind] += 8;
        time += kind == COMMON ? 468 : 450;
    }
    set_word(0x00, at[BY_TILESET]);
    set_word(0x02, at[COMMON]);
    set_word(0x04, 0);
    set_word(0x09, 0);
    set_word(0x0B, 0);
    set_word(0x0D, (u16)AT_SMW_Map16SharedBitmap);
    scratch(0x0F) = 0x35;
    /* Kinds of slopes, and which blocks behave differently in tilesets 0 and 7. */
    set_word(0x1430, 0xCAC4);
    set_word(0x82, SLOPE_KINDS);
    V(0x84) = 0x30;
    last_y = 0x40;
    if (tileset != 0 && tileset != 7) return time + 32 + 6 + 64;
    set_word(0x1430, 0xFFFF);
    set_word(0x82, SLOPE_KINDS + 0x6A);
    for (k = 0; k < 8; k++) set_word(WHERE + 2 * (k < 4 ? 0x1C4 + k : 0x1E8 + k), 0x8A70 + 8 * k);
    set_word(0x00, 0x8A70 + 8 * 8);
    last_y = 0xE0;
    return time + (tileset ? 32 : 6) + 290 + 2 * (4 * 206 + 18) + 76 + 64;
}

/* ================================================================ glue */
ROUTINE(SMW_LoadLevel, RTL, 0)
{
    u32 time = clear_level();
    wram[c->S--] = (u8)packp(c->N, c->V, c->Z, c->CF, c->I, c->mx);
    spend_time(c, time + 46 + 0x1FF * 2536);
    c->mx = 2;
    c->X = 0x1FF;                               /* the last turn of the original's loop, and what follows */
    return AT_SMW_LoadLevel_Loop_3;
}

void smw_unpack_graphics(u32 file) { unpack_graphics(file); }

ROUTINE(SMW_UploadGfxFile, RTS, 0)
{
    spend_time(c, put_up_graphics(c->Y & 255));
    return DONE;
}
ROUTINE(SMW_DecompressGfx_4ABFC0, RTS, 0)
{
    spend_time(c, unpack_moving_tiles());
    return DONE;
}
ROUTINE(SMW_DecompressGfxFile, RTL, 0)
{
    spend_time(c, unpack_graphics(c->Y & 255));
    c->CF = 1;
    return DONE;
}

/* Most variables of a level or of the map. */
ROUTINE(SMW_ClearLevelRAM, RTS, 160610)
{
    memset(&V(0x001A), 0, 0x00BE);
    memset(&V(0x13D3), 0, 0x07CF);
    return DONE;
}

/* All variables but the stack's page, when the game starts and before the title; also empties the list of pieces for the
 * picture.  The original takes nearly two frames for it, with the screen off and nothing else going on. */
ROUTINE(SMW_ClearRAM, RTS, 46 + 3968 * (38 + 40 + 6) - 6 + 4096 * 68 + 3839 * 6 + 257 * 40 + 128 * 6 + 72 + 40 + 78 + 42)
{
    enum { PIECES = 0x1837B };
    if (c->D || (c->DB >> 16 & 0x40 && c->DB != 0x7E0000)) return GENERATED;
    memset(&V(0x0000), 0, 0x100);
    memset(&V(0x0200), 0, 0x1E00);
    set_word(PIECES, 0);
    V(PIECES + 2) = 0xFF;
    c->A = 0x00FF;
    c->X = 0xFE;
    c->Y &= 0xFF;
    c->Z = 0xFF;
    c->N = 1;
    c->CF = 1;
    c->mx = 3;
    return DONE;
}

/* The tiles every part of the game has: four files with two bits per pixel for the texts, as they are, and the first file
 * of the sprites. */
ROUTINE(SMW_UploadLayer3AndSpriteGfx, RTS, 0)
{
    enum { TEXT_FILES = 0x28, WORDS = 0x400, ADDRESS = 0x2116 };
    u32 time = 30 + 46 + 40 + 40, file;
    if (c->D || (c->DB >> 16 & 0x40) || (c->mx & 3) != 3) return GENERATED;
    mem_write(ADDRESS, 0);
    mem_write(ADDRESS + 1, 0x40);
    for (file = TEXT_FILES; file < TEXT_FILES + 4; file++) {
        time += 24 + 76 + unpack_graphics(file) + 70 + WORDS * (56 + 36 + 58 + 6) - 6 + 60 + 38 + 16 + 6;
        to_picture_memory(wram + 0xAD00, 2 * WORDS);
    }
    scratch(0x0E) = TEXT_FILES + 4;
    scratch(0x0F) = 0xFF;
    mem_write(ADDRESS, 0);
    mem_write(ADDRESS + 1, 0x60);
    spend_time(c, time - 6 + 30 + 46 + 62 + put_up_graphics(0) + 42);
    return DONE;
}

ROUTINE(SMW_BuildMap16PointerTable, RTS, 0)
{
    spend_time(c, find_block_looks());
    c->mx = 3;
    return DONE;
}
