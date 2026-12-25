/* Super Mario World: the start of the vertical blank, when the picture's memory and colours are
 * brought up to date and the buttons are read.
 *
 * All of this happens while no line is drawn, so the registers can be written in one go. */
#include "smw.h"

/* All times are those of the original's instructions, in master cycles; a transfer takes 8 for each byte. */
static u32 transfer(u32 bytes) { return 24 + 8 * bytes; }

/* Memory by its address in the console, for the places that the game copies from. */
static const u8 *source(u32 bank, u32 a)
{
    if ((bank & 0xfe) == 0x7e) return wram + ((bank & 1) << 16 | a);
    return a & 0x8000 ? cart_table(bank << 16 | a) : wram + a;
}

/* Registers that only keep their value. */
static void keep(u32 n, u32 v) { if (ppu.reg[n] != v) ppu_write(n, v); }
/* Registers that take two bytes, one after the other. */
static void write_twice(u32 n, u32 v) { ppu_write(n, v & 255); ppu_write(n, v >> 8 & 255); }

/* ---------------------------------------------------------------- picture memory */
enum { NEXT_AFTER_LOW = 0x00, NEXT = 0x80, NEXT_ROW = 0x81 };   /* where the word after this one goes */

static void picture_address(u32 step, u32 a)
{
    keep(0x15, step);
    ppu_write(0x16, a & 255);
    ppu_write(0x17, a >> 8 & 255);
}

/* Only the low bytes of the words: tile numbers without their colours, or a rotating background's map. */
static void low_bytes(u32 to, const u8 *from, u32 bytes)
{
    picture_address(NEXT_AFTER_LOW, to);
#ifdef PORT_GBA
    ppu_dma_vram_half(0, from, 1, bytes);
#else
    while (bytes--) mem_write(0x2118, *from++);
#endif
}

static void copy_words(u32 step, u32 to, const u8 *from, u32 bytes)
{
    picture_address(step, to);
    if (step == NEXT) { to_picture_memory(from, bytes); return; }
#ifdef PORT_GBA
    ppu_dma_vram_down(from, bytes);
#else
    for (u32 k = 0; k < bytes; k++) mem_write(0x2118 + (k & 1), from[k]);
#endif
}

/* Numbers of tiles in the status bar. */
static u32 upload_status_bar(void)
{
    low_bytes(0x5042, &V(0x0EF9), 0x1C);
    low_bytes(0x5063, &V(0x0F15), 0x1B);
    return 1854 + transfer(0x1C) + transfer(0x1B);
}

/* What SMW_UpdateAnimatedTiles has chosen. */
static u32 upload_moving_tiles(void)
{
    u32 time = 386, to, k;
    for (k = 0; k < 2; k++)
        if ((to = word(0x0D80 - 2 * k))) {
            copy_words(NEXT, to, source(0x7E, word(0x0D7A - 2 * k)), 0x80);
            time += 196 + transfer(0x80);
        }
    if ((to = word(0x0D7C))) {
        const u8 *from = source(0x7E, word(0x0D76));
        if (to == 0x0800) {                     /* the two halves are not next to each other */
            copy_words(NEXT, to, from, 0x40);
            copy_words(NEXT, 0x0900, from + 0x40, 0x40);
            time += 506 + 2 * transfer(0x40);
        } else {
            copy_words(NEXT, to, from, 0x80);
            time += 258 + transfer(0x80);
        }
    }
    /* And a colour that glows. */
    const u8 *light = cart_table(EUROPE ? 0x30B5FC : 0x30B61C);
    ppu_write(0x21, 0x64);
    ppu_write(0x22, light[V(0x14) >> 1 & 14]);
    ppu_write(0x22, light[(V(0x14) >> 1 & 14) + 1]);
    scratch(0) = 0;
    return time + 340;
}

/* The player, the cape and Yoshi share these places; $0D84: bytes in a list of addresses.  Luigi has pictures of his own. */
static u32 upload_player(void)
{
    u32 bytes = V(0x0D84), other = V(0x0DB3), bank = other ? 2 : 0x7E, from = other ? 0x8000 : 0, time, row, k;
#if EUROPE
    set_word(0, from);
    scratch(2) = (u8)bank;
    time = 992;
#else
    if (other && bytes < 6) bytes = 6;
    time = other ? 964 : 738;
#endif
    if (V(0x0D84)) {
        const u8 *colours = source(0x30, word(0x0D82));
        ppu_write(0x21, 0x86);
#ifdef PORT_GBA
        ppu_dma_cgram(colours, 0x14);
#else
        for (k = 0; k < 0x14; k++) ppu_write(0x22, colours[k]);
#endif
        time += 312 + transfer(0x14);
    }
    copy_words(NEXT, 0x67F0, source(bank, (word(0x0D99) + from) & 0xffff), 0x20);
    time += transfer(0x20);
    for (row = 0; row < 2; row++) {
        picture_address(NEXT, row ? 0x6100 : 0x6000);
        k = 0;
        do {
            u32 a = word((row ? 0x0D8F : 0x0D85) + k);
            to_picture_memory(k < 4 ? source(bank, (a + from) & 0xffff) : source(0x7E, a), 0x40);
            time += (EUROPE ? 364 : other ? 272 : 248) + transfer(0x40);
            k += 2;
        } while (k < bytes);
    }
    cpu.A = 0x40;
    return time;
}

/* Pictures of letters, two rows of twelve. */
static u32 upload_letters(void)
{
    if (!V(0x1935)) return 96;
    V(0x1935) = 0;
    copy_words(NEXT, 0x64A0, &V(0x0BF6), 0xC0);
    copy_words(NEXT, 0x65A0, &V(0x0CB6), 0xC0);
    return 870 + 2 * transfer(0xC0);
}

/* New blocks at the edge of the screen, for one layer: a column or a row, 16 pixels wide.  At `strip` the place (high byte
 * first), then the tiles of the first and of the second half. */
static u32 upload_strip(u32 strip, int row)
{
    u32 high = V(strip), low = V(strip + 1), k;
    for (k = 0; k < 4; k++) {
        u32 to = ((high + (k & 1) * (row ? 4 : 8)) & 0xff) << 8 | ((low + (k >> 1) * (row ? 0x20 : 1)) & 0xff);
        copy_words(row ? NEXT : NEXT_ROW, to, &V(strip + 2 + 0x40 * k), k & 1 && !row ? 0x2C : 0x40);
    }
    return row ? 4048 + 4 * transfer(0x40) : 3930 + 2 * transfer(0x40) + 2 * transfer(0x2C);
}

static u32 upload_strips(void)
{
    u32 time = 306;
    if (V(0x1BE4)) time += upload_strip(0x1BE4, layer_flags & 1);
    V(0x1BE4) = 0;
    if (V(0x1CE6)) time += upload_strip(0x1CE6, layer_flags & 2);
    V(0x1CE6) = 0;
    return time;
}

/* A list of pieces for the picture's memory, used for blocks that change: place (high byte first), length minus one with two
 * flags, and the words; with the flag $4000 only one word, for the whole length.  $8000: downwards. */
static u32 upload_pieces(const u8 *list)
{
    u32 time = 204;
    while (!(list[0] & 0x80)) {
        u32 to = (u32)list[0] << 8 | list[1], down = list[2] >> 7, one = list[2] >> 3 & 8, k;
        u32 bytes = ((list[2] << 8 | list[3]) & 0x3fff) + 1, length = one ? 2 : bytes;
        list += 4;
        scratch(5) = (u8)one;
        scratch(6) = 0;
        scratch(7) = (u8)down;
        if (one) {
            /* First the low bytes, then the high ones. */
            picture_address(down, to);
            for (k = 0; k < bytes; k++) mem_write(0x2118 + (k & 1), list[0]);
            picture_address(NEXT | down, to);
            for (k = 0; k < bytes; k++) mem_write(0x2119 + (k & 1), list[1]);
            time += 408 + transfer(bytes);
        } else copy_words(NEXT | down, to, list, bytes);
        set_word(3, length);
        list += length;
        time += 1264 + transfer(bytes);
    }
    return time;
}

/* A list that would take longer than the vertical blank: then the time of each piece matters. */
static int list_is_long(void)
{
    const u8 *list = &V(0x1837D);
    u32 total = 0;
    if (V(0x12)) return 1;                      /* one of the ready-made ones: whole screens */
    while (!(list[0] & 0x80) && total < 512) {
        u32 bytes = ((list[2] << 8 | list[3]) & 0x3fff) + 1;
        total += 64 + bytes;
        list += 4 + (list[2] & 0x40 ? 2 : bytes);
    }
    return total >= 512;
}

/* The pieces of this frame; $12 chooses a list, 0 the one that the level fills. */
static u32 upload_new_pieces(void)
{
    u8 *list = &V(0x1837D);                     /* after its length */
    scratch(0) = 0x7D;
    scratch(1) = 0x83;
    scratch(2) = 0x7F;
    u32 time = upload_pieces(list);
    list[-2] = list[-1] = 0;                    /* empty again */
    list[0] = 0xFF;
    return time + 478;
}

/* A rotating room: pictures of the lava or the bridge, and the parts of the map that show the boss. */
static u32 upload_rotating_room(void)
{
    const u8 *places = TABLE(UploadMode7AnimTiles_VMADDLTable);
    u32 bowser = V(0x0D9B) & 1, step = bowser ? 8 : 4, from = 0xC680, time = 370;
    if (!bowser) {
        const u8 *pictures = TABLE(UploadMode7AnimTiles_DMA2Table);
        copy_words(NEXT, 0x7800, source(0x7E, rom_word(pictures, V(0x14) >> 2 & 6)), 0x80);
        time += 560 + transfer(0x80);
    }
    for (int k = bowser ? 0x16 : 6; k >= 0; k -= 2, from += step) {
        low_bytes(rom_word(places, (u32)k), &V(from), step);
        time += 380 + transfer(step);
    }
    set_word(0, step);
    set_word(2, from);
    return time;
}

/* The sprites. */
static u32 upload_sprites(void)
{
    ppu_write(2, 0);
    ppu_write(3, 0);
#ifdef PORT_GBA
    ppu_dma_oam(&V(0x0200), 0x220);
#else
    for (u32 k = 0; k < 0x220; k++) ppu_write(4, V(0x0200 + k));
#endif
    ppu_write(3, 0x80);
    ppu_write(2, V(0x3F));
    cpu.A = 0x0200 | V(0x3F);
    return 478 + transfer(0x220);
}

/* ---------------------------------------------------------------- colours */
/* What is added to the picture everywhere: the background's colour, as three parts of five bits. */
static u32 set_background_colour(void)
{
    const u8 *part = TABLE(SetFixedColorFromBackdrop_COLDATATable);
    for (int k = 2; k >= 0; k--) ppu_write(0x32, (word(0x0701) >> 5 * k & 0x1F) | part[k]);
    cpu.A = (cpu.A & 0xff) | (u32)V(0x0702) << 8;
    return 1840;
}

/* Lists of colours: bytes, first colour, colours. */
static u32 upload_colours(void)
{
    u32 k = V(0x0680), time = 604 + set_background_colour(), bytes;
    u32 bank = TABLE(UploadPaletteStripes_Temp02Table)[k];
    const u8 *list = source(bank, rom_word(TABLE(UploadPaletteStripes_Index), k));
    scratch(0) = scratch(1) = scratch(4) = 0;
    scratch(2) = (u8)bank;
    while ((bytes = *list)) {
        scratch(3) = (u8)bytes;
        ppu_write(0x21, list[1]);
        list += 2;
#ifdef PORT_GBA
        ppu_dma_cgram(list, bytes);
#else
        for (u32 n = 0; n < bytes; n++) ppu_write(0x22, list[n]);
#endif
        list += bytes;
        time += 572 + transfer(bytes);
    }
    if (!k) V(0x0681) = V(0x0682) = 0;
    V(0x0680) = 0;
    return time;
}

/* ---------------------------------------------------------------- buttons */
/* Bits of the first byte of a controller: B, Y, Select, Start, directions; of the second: A, X, L, R. */
static u32 read_controllers(void)
{
    u32 k;
    for (k = 0; k < 2; k++) {
        u32 port = 0x4218 + sram[k ? 0x1FF6 : 0x1FF4];          /* which one this player uses */
        u32 second = mem_read(port) & 0xF0, first = mem_read(port + 1);
        V(0x0DA4 + k) = (u8)second;
        V(0x0DA8 + k) = (u8)(second & ~V(0x0DAC + k));          /* pressed just now */
        V(0x0DAC + k) = (u8)second;
        V(0x0DA2 + k) = (u8)first;
        V(0x0DA6 + k) = (u8)(first & ~V(0x0DAA + k));
        V(0x0DAA + k) = (u8)first;
    }
    k = V(0x0DB3);
    buttons_held = (V(0x0DA4 + k) & 0xC0) | V(0x0DA2 + k);      /* A counts as B, X as Y */
    V(0x17) = V(0x0DA4 + k);
    buttons_new = (V(0x0DA8 + k) & 0x40) | V(0x0DA6 + k);
    V(0x18) = V(0x0DA8 + k);
    return 1350;
}

/* ---------------------------------------------------------------- the interrupt */
/* Sounds for the sound program: effects, music and effects again. */
static u32 send_sounds(void)
{
    u32 music, time = 550;
    if (sram[0x1FF2]) return 142;
    music = V(0x1DFB);
    if (music || sound_reply(2) == V(0x1DFF)) {
        time += music ? 16 : 88;
        mem_write(0x2142, music);
        V(0x1DFF) = (u8)music;
        V(0x1DFB) = 0;
    }
    mem_write(0x2140, V(0x1DF9));
    mem_write(0x2141, V(0x1DFA));
    mem_write(0x2143, V(0x1DFC));
    V(0x1DF9) = V(0x1DFA) = V(0x1DFC) = 0;
    return time;
}

/* The screen is dark from here on. */
static u32 start_vertical_blank(void)
{
    u32 time;
    mem_read(0x4210);
    time = send_sounds();
    mem_write(0x2100, 0x80);
    mem_write(0x420C, 0);
    keep(0x23, V(0x41));
    keep(0x24, V(0x42));
    keep(0x25, V(0x43));
    keep(0x30, V(0x44));
    return time + 346;
}

static void end_vertical_blank(u32 interrupts)
{
    mem_write(0x4200, interrupts);
    write_twice(0x11, 0);
    write_twice(0x12, 0);
    mem_write(0x2100, V(0x0DAE));
    mem_write(0x420C, V(0x0D9F));
}

/* The status bar ends at this line. */
static void interrupt_at(u32 y)
{
    mem_read(0x4211);
    mem_write(0x4209, y);
    mem_write(0x420A, 0);
    V(0x11) = 0;
}

static u32 level_blank(void)
{
    u32 time = start_vertical_blank();
    keep(0x31, V(0x40) & 0xFB);
    keep(0x05, 9);
    if (!V(0x10)) {
        V(0x10)++;                              /* the frame is taken */
        time += upload_colours();
        time += upload_status_bar();
        time += upload_strips();
        time += upload_moving_tiles();
        time += upload_letters();
        time += upload_player();
        time += upload_new_pieces();
        time += upload_sprites();
        time += read_controllers() + 630;
    }
    write_twice(0x0D, camera_x);
    write_twice(0x0E, camera_y + word(0x1888));
    write_twice(0x0F, word(0x1E));
    write_twice(0x10, word(0x20));
    interrupt_at(0x24);
    end_vertical_blank(0xA1);
    return time + 1252;
}

static u32 rotating_room_blank(void)
{
    u32 time = start_vertical_blank(), k;
    if (!V(0x10)) {
        V(0x10)++;
        time += upload_letters();
        time += upload_player();
        if (arena & 0x40) time += upload_rotating_room();
        time += upload_status_bar();
        time += upload_colours();
        time += upload_new_pieces();
        time += upload_sprites();
        time += read_controllers() + (arena & 0x40 ? 564 : 462);
    }
    keep(0x05, 9);
    write_twice(0x1F, word(0x2A) + 0x80);
    write_twice(0x20, word(0x2C) + 0x80);
    for (k = 0; k < 4; k++) write_twice(0x1B + k, word(0x2E + 2 * k));
    keep(0x07, 0x59);
    keep(0x0B, 0x07);
    write_twice(0x0D, camera_x);
    ppu_write(0x0E, camera_y + V(0x1888));
    ppu_write(0x0E, camera_y >> 8);
    return time + (arena & 0x40 ? 2026 : 1902);
}

/* ================================================================ glue */
/* These parts are used by other screens too.  What was to be drawn before is drawn first. */
static void draw_until_now(void) { mem_write(0x2100, ppu.reg[0]); }

ROUTINE(SMW_UploadPlayerGfx, RTS, 0) { draw_until_now(); spend_time(c, upload_player()); return DONE; }
ROUTINE(SMW_UploadStatusBar, RTS, 0) { draw_until_now(); spend_time(c, upload_status_bar()); return DONE; }
ROUTINE(SMW_UploadAnimatedTiles, RTS, 0) { draw_until_now(); spend_time(c, upload_moving_tiles()); return DONE; }
ROUTINE(SMW_UploadPaletteStripes, RTS, 0) { draw_until_now(); spend_time(c, upload_colours()); return DONE; }
ROUTINE(SMW_SetFixedColorFromBackdrop, RTS, 0) { draw_until_now(); spend_time(c, set_background_colour()); return DONE; }
ROUTINE(SMW_UploadOAM, RTS, 0) { draw_until_now(); spend_time(c, upload_sprites()); return DONE; }
ROUTINE(SMW_UploadMode7AnimTiles, RTS, 0) { draw_until_now(); spend_time(c, upload_rotating_room()); return DONE; }
ROUTINE(SMW_ReadControllers, RTS, 0) { spend_time(c, read_controllers()); return DONE; }
ROUTINE(SMW_UploadStripeByIndex, RTS, 0)
{
    if (list_is_long()) return GENERATED;
    draw_until_now();
    spend_time(c, upload_new_pieces());
    return DONE;
}
ROUTINE(SMW_UploadLayer12ScrollTiles, RTL, 0) { draw_until_now(); spend_time(c, upload_strips()); return DONE; }

/* Some screens need more: cutscenes, large letters, the map, and Bowser's room, which begins with the rotating part. */
static int is_special(void) { return V(0x143A) || list_is_long() || V(0x13C6) == 8 || (arena & 0x80 ? arena & 1 : arena); }

int smw_blank(Cpu *c)
{
    if (is_special()) return 0;
    if (EUROPE) spend_time(c, 16);
    if (!(arena & 0x80)) { spend_time(c, level_blank()); return 1; }
    spend_time(c, rotating_room_blank());
    interrupt_at(arena & 0x40 && TABLE(NMI_Mode7_Table)[2 * V(0x13FC)] == 0x2A ? 0x2D : 0x24);
    end_vertical_blank(0xA1);
    return 1;
}

/* Below the status bar the level begins.  It takes until the middle of the next line. */
int smw_line(Cpu *c)
{
#ifdef PORT_GBA
    u32 again = 0x81;
    if (!(mem_read(0x4211) & 0x80)) return 1;
    if (arena & 0x80) {
        int second = arena & 0x40 && V(0x11);
        if (arena & 0x40 && !second) {          /* the floor below the rotating part needs another one */
            V(0x11)++;
            mem_write(0x4209, (0xAE - V(0x1888)) & 0xff);
            mem_write(0x420A, 0);
            again = 0xA1;
        }
        if (second || !V(0x1493) || V(0x1495) < 0x40) {
            mem_write(0x4200, again);
            if (again == 0xA1) next_line(c);    /* all that takes until the horizontal blank, so it waits for another */
            next_line(c);
            c->cyc += second ? 480 : 950;
            mem_write(0x2100, ppu.reg[0]);
            if (second) {
                keep(0x07, 0x59);
                keep(0x0B, 0x07);
                write_twice(0x0D, camera_x);
                ppu_write(0x0E, camera_y + V(0x1888));
                ppu_write(0x0E, camera_y >> 8);
                keep(0x05, V(0x3E));
                keep(0x31, V(0x40));
                c->cyc += 480;
            } else {
                keep(0x05, 7);
                write_twice(0x0D, word(0x3A));
                write_twice(0x0E, word(0x3C));
                c->cyc += 260;
            }
            return 1;
        }
    }
    mem_write(0x4200, 0x81);
    next_line(c);
    c->cyc += 850;
    mem_write(0x2100, ppu.reg[0]);              /* what is above is drawn first */
    write_twice(0x11, word(0x22));
    write_twice(0x12, word(0x24));
    keep(0x05, V(0x3E));
    keep(0x31, V(0x40));
    c->cyc += 330;
    return 1;
#else
    return !c;                                  /* the desktop build does it the long way, to compare the two */
#endif
}

ROUTINE(SMW_NMI, RTL, 0)
{
    if (!smw_blank(c)) return GENERATED;
    c->DB = 0x300000;
    return DONE;
}
