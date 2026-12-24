/* Super Mario World: what is unpacked and copied before a level begins. */
#include "smw.h"

/* ---------------------------------------------------------------- sound programs and music */

void apu_block(const u8 *from, u32 bytes) __attribute__((weak));       /* port/gba/sound.c */

/* Gives the sound CPU blocks of data from the address in $00: size, address, bytes ...; a block without bytes says
 * where the program starts.  Every byte comes with a number, and the original waits until it is sent back.  Where a
 * player on the GBA stands in for the sound CPU, that is at once. */
static void upload_to_sound(void)
{
    u32 at = word(0x00) | (u32)V(0x02) << 16, number = 0xCC, size;
    do {
        const u8 *from = cart_table(at), *end;
        size = rom_word(from, 0);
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

/* Reads bytes that go on in the next bank of the cartridge. */
struct Reader { const u8 *from; u32 at, time; };
static u32 next_byte(struct Reader *r)
{
    u32 v = *r->from++;
    r->time += 236;                             /* with the call */
    if (++r->at & 0xffff) return v;
    r->at += 0x8000;
    r->time += 56;
    return v;
}

/* Unpacks to `to`.  A command byte has a kind in bits 5-7 and a size - 1 in bits 0-4; for bigger sizes bits 5-7 are set,
 * the kind is in bits 2-4, and bits 0-1 and the next byte are the size - 1. */
static void unpack(struct Reader *r, u8 *to)
{
    enum { COPY = 0, SAME = 1, TWO = 2, COUNT = 3 };            /* 4 and more: a part that is already there */
    u8 *next = to;
    for (;;) {
        u32 command = next_byte(r), kind = command >> 5, size = (command & 31) + 1, a, b;
        if (command == 0xFF) break;
        V(0x8F) = (u8)command;
        r->time += 110 + 114 + 112;
        if (kind == 7) {
            kind = command >> 2 & 7;
            size = (command & 3) << 8;
            size += next_byte(r) + 1;
            r->time += 78;
        }
        set_word(0x8D, size);
        switch (kind) {
        case COPY:
            r->time += 162 * size + 22;
            while (size--) *next++ = (u8)next_byte(r);
            set_word(0x8D, 0);
            break;
        case SAME:
            r->time += 16 + 30 + 32 + 98 * size + 22;
            memset(next, (int)next_byte(r), size);
            next += size;
            break;
        case TWO:
            a = next_byte(r);
            b = next_byte(r);
            r->time += 16 + 60 + 20 + 32 + 112 * size + ((size - 1) / 2 + (size & 1)) * 6 + 30;
            for (u32 k = 0; k < size; k++) *next++ = (u8)(k & 1 ? b : a);
            break;
        case COUNT:
            a = next_byte(r);
            r->time += 16 + 60 + 32 + 112 * size + 18;
            while (size--) *next++ = (u8)a++;
            break;
        default:
            a = next_byte(r);
            b = next_byte(r);
            r->time += 22 + 20 + (EUROPE ? 34 : 14) + 338 * size + 18;
            for (const u8 *there = to + (EUROPE ? b << 8 | a : a << 8 | b); size--; ) *next++ = *there++;
            set_word(0x8D, 0);
        }
    }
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
extern const int apu_takes_time __attribute__((weak));
ROUTINE(SMW_UploadToSPC700, RTS, 0)
{
    if (&apu_takes_time || sound_reply(0) != 0xAA || sound_reply(1) != 0xBB) return GENERATED;
    upload_to_sound();
    return DONE;
}

ROUTINE(SMW_LoadLevel, RTL, 0)
{
    u32 time = clear_level();
    wram[c->S--] = (u8)packp(c->N, c->V, c->Z, c->CF, c->I, c->mx);
    spend_time(c, time + 46 + 0x1FF * 2536);
    c->mx = 2;
    c->X = 0x1FF;                               /* the last turn of the original's loop, and what follows */
    return AT_SMW_LoadLevel_Loop_3;
}

ROUTINE(SMW_UploadGfxFile, RTS, 0)
{
    spend_time(c, put_up_graphics(c->Y & 255));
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

ROUTINE(SMW_BuildMap16PointerTable, RTS, 0)
{
    spend_time(c, find_block_looks());
    c->mx = 3;
    return DONE;
}
