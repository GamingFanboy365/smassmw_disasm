/* Super Mario World: what is unpacked and copied before a level begins. */
#include "smw.h"

/* ---------------------------------------------------------------- sound programs and music */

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
        for (number = 0; from < end; number++) {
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
