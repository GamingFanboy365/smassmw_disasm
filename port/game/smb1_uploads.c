/* Super Mario Bros. and The Lost Levels: the vertical blank.  New tiles, colours, sprites and scroll positions go to the
 * video chip; and the buttons are read. */
#include "smb1.h"
#include "uploads.h"

#define busy                 V(0x0154)          /* not 0: the frame isn't finished, only the registers are written */
#define moving_steps         V(0x0B76)          /* a picture of the player that goes over several frames */
enum { COLOURS = 0x1000, FRONT = 0x10000, BACK = 0x12000 };

static u32 taken;                               /* time: 8 for each byte sent, and what is around that */

static void copy_tiles(u32 step, u32 to, const u8 *from, u32 bytes)
{
    chip_tiles(step, to, from, bytes);
    taken += 200 + 8 * bytes;
}

/* Where list `n` is.  The Lost Levels has other ones for some screens in its second half. */
static u32 list_address(u32 n)
{
    if (!lost_levels) return rom8(ROM(VRAMStringPtrLo) + n) | (u32)rom8(ROM(VRAMStringPtrHi) + n) << 8 | 0x030000;
    if (V(0x0753)) n = n == 0x0C ? 0x1F : n == 0x10 ? 0x20 : n == 0x13 ? 0x21 : n;
    return rom8(ROM(VRAMStringPtrLo) + n) | (u32)rom8(ROM(VRAMStringPtrHi) + n) << 8 | 0x0F0000;
}

/* New columns of a layer: each with its place in the picture before it. */
static void upload_columns(u32 at, u32 bytes)
{
    for (u32 k = 0; ; k += bytes + 2) {
        u32 to = word(at + 2 + k);
        if (k && to & 0x8000) break;
        copy_tiles(NEXT_ROW, to, wram + at + 4 + k, bytes);
    }
}

/* The sprites, and tiles that change: the player and what moves in the level. */
static void upload_sprites_and_tiles(void)
{
    chip_sprites(SPRITES);
    ppu_write(3, 0x80);
    ppu_write(2, 0);
    taken += 900 + 8 * 0x220;
    int more = moving_steps;
    if (!more) {
        if (V(0x028E)) copy_tiles(NEXT, word(0x0295), source(V(0x0291), word(0x028F)), word(0x0293));
        more = !V(0x028C) && V(0x028D);
    }
    if (more) {
        copy_tiles(NEXT, word(0x028A), source(V(0x0287), word(0x0285)), word(0x0288));
        if (moving_steps && --moving_steps) {
            V(0x0286) = (u8)(V(0x0286) + 8);
            V(0x028B) = (u8)(V(0x028B) + 4);
        }
    }
    V(0x028C) = 0;
}

static void upload_picture(void)
{
    if (V(0x0EF9)) {
        upload_columns(FRONT, 0x40);
        V(0x0EF9) = 0;
    }
    if (V(0x0ED4)) {
        upload_columns(BACK, 0x38);
        V(0x0ED4) = 0;
        if (!lost_levels) V(0x0ED5) = 0;
    }
    keep(0x15, NEXT);
    upload_sprites_and_tiles();
    if (send_colours & 0x80) send_colours = 1;
    else if (send_colours) {
        chip_colours(COLOURS);
        taken += 260 + 8 * 0x200;
        send_colours = 0;
    }
    /* Both lists are empty again. */
    set_word(0x1700, 0);
    set_word(0x1702, 0xFFFF);
#if EUROPE
    set_word(0x1620, 0xFFFF);
#endif
    set_word(FRONT, 0);
    if (V(0x5C)) set_word(BACK, 0);
    ready_list = 0;
}

static void write_registers(void)
{
    if (!lost_levels) {
        keep(0x28, V(0x120E));
        keep(0x29, V(0x120F));
        ppu_write(0x32, V(0x1210));
    }
    keep(0x30, V(0x1209));
    keep(0x31, V(0x120A));
    for (u32 k = 0; k < 3; k++) keep(0x23 + k, V(0x1204 + k));              /* windows */
    keep(0x2C, V(0x120B));                      /* layers */
    keep(0x2D, V(0x120C));
    keep(0x2E, V(0x1207));
    keep(0x2F, V(0x1208));
    for (u32 k = 0; k < 3; k++) ppu_write(0x32, V(0x0EE0 + k));             /* the sky */
    keep(0x05, V(0x120D));
    keep(0x06, V(0x0E7E));
    /* Scroll positions.  With waves, the second layer's comes from somewhere else. */
    int waves = V(0x0ED1);
    write_twice(0x11, 0);
    if (waves) write_twice(0x0F, word(0x0EEE));
    if (!V(0x0E7F)) {
        write_twice(0x0D, V(0x073F) | (u32)V(0x071A) << 8);
        if (!waves) write_twice(0x0F, word(0x0EFD));
        write_twice(0x0E, V(0x0740));
        write_twice(0x10, word(0x0ED2));
    }
    mem_write(0x420C, V(0x1203));
    /* The interrupt below the status bar. */
    if (V(0x0EDE)) {
        mem_read(0x4211);
        mem_write(0x4209, V(0x0EF2));
        mem_write(0x420A, 0);
        mem_write(0x4207, 0);
        mem_write(0x4208, 0);
        mem_write(0x4200, 0xA1);
    } else mem_write(0x4200, 0x81);
}

/* Held, and pressed just now. */
static void note_buttons(u32 player)
{
    u32 pad = pad_of(player), first = pad >> 8, second = pad & 255;
    V(0x0FF8 + player) = (u8)second;
    V(0x0FFA + player) = (u8)(second & ~V(0x0FFD + player));
    V(0x0FFD + player) = (u8)second;
    V(0x0FF4 + player) = (u8)first;
    V(0x0FF6 + player) = (u8)(first & ~V(0x0FFC + 3 * player));
    V(0x0FFC + 3 * player) = (u8)first;
}

/* ================================================================ glue */
static int vertical_blank(void)
{
    if (!busy) {                                /* lists of new pieces are left to the original */
        u32 list = list_address(ready_list);
        if (ready_list == 6 || !(*source(list >> 16, list & 0xffff) & 0x80)) return 0;
        if (EUROPE && !(V(0x1620) & 0x80)) return 0;
        V(0x00) = (u8)list;
        V(0x01) = (u8)(list >> 8);
        V(0x02) = (u8)(list >> 16);
        V(0x06) = 0;
    }
    taken = 2200;
    mem_read(0x4210);
    mem_write(0x2100, V(0x1201) ? V(0x1201) : 0x80);
    mem_write(0x420C, 0);
    if (!busy) {
        busy = 1;
        taken += 2400;
        upload_picture();
    }
    write_registers();
    return 1;
}

int smb1_blank(Cpu *c, int second_game)
{
    tables = second_game ? &smbll_tables : &smb1_tables;
    if (!vertical_blank()) return 0;
    spend_time(c, taken);
    return 1;
}

/* Below the status bar the level begins, and one of the layers scrolls. */
int smb1_line(Cpu *c)
{
    if (!(mem_read(0x4211) & 0x80) || !V(0x0EDE)) return 1;
    wait_for_gap(c);
    mem_write(0x2100, ppu.reg[0]);              /* what is above is drawn first */
    if (V(0x0ED1)) write_twice(0x0F, word(0x0EFD)); else write_twice(0x11, word(0x0EEE));
    c->cyc += 250;
    return 1;
}

BOTH_GAMES(NMI, RTL, 0)
{
    if ((c->D && !busy) || !vertical_blank()) return GENERATED;
    c->A = 0x2100;
    spend_time(c, taken);
    return DONE;
}

/* The same without anything new; the original goes here from the middle. */
BOTH_GAMES(NMI_WritePPURegs, RTL, 1750)
{
    write_registers();
    c->A = 0x2100;
    c->DB = (u32)wram[++c->S] << 16;
    return DONE;
}

BOTH_GAMES(DMA_OAMAndDynamicTiles, RTS, 0)
{
    taken = 0;
    upload_sprites_and_tiles();
    spend_time(c, taken);
    return DONE;
}

ROUTINE(SMB1_ReadJoypads, RTL, 1300)
{
    if (mem_read(0x4212) & 1) return GENERATED;
    mem_write(0x4016, 0);
    note_buttons(0);
    note_buttons(1);
    return DONE;
}
ROUTINE(SMBLL_ReadJoypads, RTS, 750)
{
    if (mem_read(0x4212) & 1) return GENERATED;
    mem_write(0x4016, 0);
    note_buttons(0);
    return DONE;
}

ROUTINE(SMB1_UpdateSoundPorts, RTL, 500) { send_sounds(0x1600); return DONE; }          /* both games */
