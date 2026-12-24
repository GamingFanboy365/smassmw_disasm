/* Super Mario Bros. 3: the vertical blank.  New tiles, colours, sprites and scroll positions go to the video
 * chip, the buttons are read and the sound program gets its orders.
 *
 * All of this happens while no line is drawn, so the registers can be written in one go. */
#include "smb3.h"
#include "../core/snes.h"

#define TWO(a)               word(a)
#define picture_kind         V(0x0100)          /* which of the vertical blanks below */
#define busy                 V(0x0154)          /* not 0: the frame isn't finished, leave the map alone */
#define background           V(0x02BF)          /* how the layers behind the level move */
#define list_number          V(0x0028)          /* which list of new tiles; 0: the one in work RAM */

static u32 taken;                               /* time: 8 for each byte sent, and what is around that */

/* Memory by its address in the console, for the places that the game copies from. */
static const u8 *source(u32 bank, u32 a)
{
    if ((bank & 0xfe) == 0x7e) return wram + ((bank & 1) << 16 | a);
    return a & 0x8000 ? in_rom(bank << 16 | a) : wram + a;
}

/* Registers that only keep their value, and those that take two bytes, one after the other. */
static void keep(u32 n, u32 v) { if (ppu.reg[n] != v) ppu_write(n, v); }
static void write_twice(u32 n, u32 v) { ppu_write(n, v & 255); ppu_write(n, v >> 8 & 255); }

/* ---------------------------------------------------------------- picture memory */
enum { NEXT = 0x80, NEXT_ROW = 0x81 };          /* where the word after this one goes */

static void copy_tiles(u32 step, u32 to, const u8 *from, u32 bytes)
{
    keep(0x15, step);
    ppu_write(0x16, to & 255);
    ppu_write(0x17, to >> 8 & 255);
    taken += 120 + 8 * bytes;
    if (step == NEXT) { to_picture_memory(from, bytes); return; }
#ifdef PORT_GBA
    ppu_dma_vram_down(from, bytes);
#else
    for (u32 k = 0; k < bytes; k++) mem_write(0x2118 + (k & 1), from[k]);
#endif
}

/* The player and what is carried: twice six pieces of two tiles each. */
static void upload_player(void)
{
    if (!V(0x0238)) return;
    for (u32 k = 0; k < 12; k++)
        copy_tiles(NEXT, 0x6000 + (k < 6 ? k * 32 : 0x100 + (k - 6) * 32), source(V(k < 6 ? 0x0238 : 0x0239), TWO(0x0220 + 2 * k)), 0x40);
    V(0x0238) = 0;
}

/* Blocks, water and the like, which have several pictures in turn. */
static void upload_moving_tiles(void)
{
    u32 kind = V(0x1EBF), k = 0;
    int all = V(0x02D3) & 0x80;
    if (!all) {
        if (!kind) {
            if (world == 2 && !V(0x02D7))
                copy_tiles(NEXT, 0x2320, source(0x47, ROM(NMI_BattleVRAMUploads_Ptrs_5)[V(0x07BC)] << 8 | 0x40), 0x100);
            return;
        }
        if (kind == 7 || (kind >= 0x0F && kind < 0x13) || kind == 0x16 || kind == 0x2C) return;
    }
    if (all || !V(0x0567)) {
        u32 step = V(0x02B1) >> 3 & 3;
        copy_tiles(NEXT, 0x2980, source(0x46, ROM(NMI_BattleVRAMUploads_Ptrs)[step] << 8), 0x80);
        copy_tiles(NEXT, 0x2DC0, source(0x46, ROM(NMI_BattleVRAMUploads_Ptrs_2)[step] << 8 | 0x80), 0x80);
        V(0x02B1)++;
        k = V(0x0245);
        if (k && !(k & 0x80)) {
            if (V(0x0243) == 4) V(0x02B2) = (u8)k;
            k = V(0x02B2);
        }
    }
    if (!(V(0x0245) & 0x80) || (!all && V(0x0567)))
        copy_tiles(NEXT, 0x60C0, source(0x41, ROM(NMI_BattleVRAMUploads_Ptrs_3)[k] << 8 | ROM(NMI_BattleVRAMUploads_Ptrs_4)[k]), 0x80);

    /* Water, lava or clouds in the third layer. */
    if (background == 1 || (background >= 5 && background <= 7)) V(4) = 0;
    else if (background == 0x0D) V(4) = 4;
    else return;
    if (++V(0x02C2) == 10) {
        V(0x02C2) = 0;
        V(0x02C0) = (V(0x02C0) + 1) & 3;
    }
    copy_tiles(NEXT, 0x5A00, source(0x38, ROM(NMI_BattleVRAMUploads_Ptrs_6)[(V(0x02C0) + V(4)) & 255] << 8), 0x100);
}

static void upload_colours(void)
{
    if (!V(0x1500)) return;
    ppu_write(0x21, 0);
#ifdef PORT_GBA
    ppu_dma_cgram(&V(0x1300), 0x200);
#else
    for (u32 k = 0; k < 0x200; k++) ppu_write(0x22, V(0x1300 + k));
#endif
    taken += 260 + 8 * 0x200;
    V(0x1500) = 0;
}

/* The video chip wants the two extra bits of four sprites in one byte. */
static void upload_sprites(void)
{
    typedef u32 __attribute__((may_alias)) Four;
    const Four *each = (const Four *)&V(SPRITE_SIZES);
    for (u32 k = 0; k < 32; k++) {
        u32 v = each[k], b1 = v >> 8 & 255, b2 = v >> 16 & 255, b3 = v >> 24;
        V(SPRITE_BITS + k) = (u8)(v | b1 << 2 | b2 << 4 | b3 << 6);
    }
    ppu_write(2, 0);
    ppu_write(3, 0);
#ifdef PORT_GBA
    ppu_dma_oam(&V(SPRITES), 0x220);
#else
    for (u32 k = 0; k < 0x220; k++) ppu_write(4, V(SPRITES + k));
#endif
}

/* Things that rarely happen: the battle game, a picture from a list of its own, and the title's third layer. */
static int rare_uploads(void)
{
    return V(0x072B) == 3 || V(0x02D1) & 0x80 || (V(0x1EBF) == 0x11 && !(V(0x02D3) & 0x80))
        || (TWO(0x023E) && !TWO(0x02CA));
}

static void upload_tiles_and_sprites(void)
{
    upload_player();
    if (TWO(0x023E)) {
        copy_tiles(NEXT, TWO(0x023E), source(V(0x0242), TWO(0x0240)), TWO(0x02CA));
        set_word(0x023E, 0);
    }
    keep(0x15, NEXT);
    upload_moving_tiles();
    upload_colours();
    upload_sprites();
}

/* ---------------------------------------------------------------- the map of the level */
/* A new column or row; its place comes high byte first, and then the tiles.  A column has 22 tiles more, below the first 32. */
static void upload_edge(u32 at, u32 step)
{
    if (V(at) & 0x80) return;
    u32 to = (u32)V(at) << 8 | V(at + 1);
    copy_tiles(step, to, &V(at + 2), 0x40);
    if (step == NEXT_ROW) copy_tiles(step, at == 0x0380 ? to | 0x800 : to + 0x800, &V(at + 0x42), 0x2C);
    V(at) = 0xFF;
}
enum { FRONT_EDGE = 0x0380, BACK_EDGE = 0x12000 };

/* A list of pieces of the map: place, length, tiles.  Bit 7 of the length: downwards; bit 6: the same tile again and again. */
static void upload_list(void)
{
    const u8 *list = source(V(0x38), TWO(0x36));
    if (*list & 0x80) return;
    V(6) = 0;
    do {
        u32 down = list[2] >> 7, repeat = list[2] & 0x40, count = ((list[2] & 0x3Fu) << 8 | list[3]) + 1, to = (u32)list[0] << 8 | list[1];
        V(7) = (u8)down;
        V(5) = (u8)repeat;
        list += 4;
        if (repeat) {
            count = (count + 1) >> 1;
            for (u32 high = 0; high < 2; high++) {
                keep(0x15, down | (high ? 0x80 : 0));
                ppu_write(0x16, to & 255);
                ppu_write(0x17, to >> 8);
#ifdef PORT_GBA
                if (!down) { ppu_dma_vram_half((int)high, list + high, 0, count); continue; }
#endif
                for (u32 k = 0; k < count; k++) mem_write(0x2118 + high, list[high]);
            }
            taken += 420 + 16 * count;
            count = 2;
        } else copy_tiles(NEXT | down, to, list, count);
        set_word(3, count);
        taken += 900;
        list += count;
    } while (!(*list & 0x80));
}

/* A block that has changed: two tiles in each of two rows. */
static void upload_block(void)
{
    u32 to = V(0x036D);
    if (V(0x036C) & 0x80) return;
    keep(0x15, NEXT);
    ppu_write(0x17, V(0x036C));
    ppu_write(0x16, to);
    to_picture_memory(&V(0x036E), 4);
    ppu_write(0x16, (to + 0x20) & 255);
    to_picture_memory(&V(0x0372), 4);
    V(0x036C) = 0xFF;
}

static void list_is_done(void)
{
    if (!list_number) {
        set_word(0x1600, 0);
        set_word(0x1602, 0xFFFF);
    }
    list_number = 0;
}

/* ---------------------------------------------------------------- registers */
static void write_registers(void)
{
    cpu.A = 0x2100;
    static const u8 plain[][2] = {{0x23, 0}, {0x24, 1}, {0x25, 2}, {0x30, 3}, {0x31, 4}, {0x2C, 8}, {0x2D, 9}, {0x2E, 10}, {0x2F, 11}, {0x06, 13}, {0x05, 12}};
    for (u32 k = 0; k < sizeof plain / 2; k++) keep(plain[k][0], V(0x0200 + plain[k][1]));
    for (u32 k = 5; k < 8; k++) ppu_write(0x32, V(0x0200 + k));     /* red, green and blue of the backdrop */
}

#define level_x              TWO(0x0210)
#define back_x               TWO(0x0212)
#define third_x              TWO(0x0214)
#define level_y              TWO(0x0216)
#define back_y               TWO(0x0218)
#define third_y              TWO(0x021A)
enum { LAYER_1 = 0x0D, LAYER_2 = 0x0F, LAYER_3 = 0x11 };
static void layer_x(u32 layer, u32 v) { write_twice(layer, v); }
static void layer_y(u32 layer, u32 v) { write_twice(layer + 1, v); }

/* What a 16-bit calculation leaves in the high half of register A is still there at the end. */
static u32 slower(u32 v, u32 shift) { cpu.A = v = (v & 0xffff) >> shift; set_word(0, v); return v; }
/* Seven eighths of the height, so that the background moves a little slower. */
static u32 slower_y(void) { u32 v = TWO(2); cpu.A = v -= v >> 3; set_word(0x02C3, v); return v; }

static void third_layer(void) { layer_x(LAYER_3, third_x); layer_y(LAYER_3, third_y); }

/* In levels whose status bar begins at a line that changes, on the map and on vertical screens. */
static void scroll_plain(void)
{
    layer_x(LAYER_1, level_x);
    layer_y(LAYER_1, level_y);
    set_word(2, level_y);
    layer_x(LAYER_2, back_x);
    layer_y(LAYER_2, back_y);
    if (picture_kind != 0x20 && background == 1) {
        u32 y = 0x100;
        if (V(0x02C1) == 0x1C) {                /* water that rises from the bottom of the level */
            y = level_y < 0x0950 ? 0 : level_y - 0x0950;
            set_word(0x02CC, y);
            cpu.A = y;
        }
        layer_y(LAYER_3, y);
        layer_x(LAYER_3, third_x);
    } else if (picture_kind != 0x20 && background == 8) {
        u32 x = level_x >> 3;
        set_word(0, x);
        slower_y();
        layer_x(LAYER_3, x);
        layer_y(LAYER_3, 0x17);
    } else if (picture_kind != 0x20 && background == 9) {
        layer_x(LAYER_3, slower(level_x, 2));
        layer_y(LAYER_3, back_y + 0x11);
    } else third_layer();
}

/* Clouds that move on their own, 1/16 pixel at a time. */
static void drift(void)
{
    u32 speed, part, whole;
    if (V(0x9C) || V(0x037A)) return;
    speed = V(0x0351);
    part = V(0x0352) + (speed << 4 & 255);
    whole = speed >> 4;
    if (whole >= 8) whole |= 0xFFF0;
    V(0x0352) = (u8)part;
    set_word(0x0353, TWO(0x0353) + whole + (part >> 8));
}

static void scroll_shaking(void)
{
    layer_x(LAYER_1, level_x);
    V(2) = (u8)(V(0x0216) + V(0x1CF2));         /* the screen shakes */
    V(3) = V(0x0217);
    layer_y(LAYER_1, TWO(2));
    if (background == 3 || background == 4) {
        drift();
        layer_x(LAYER_2, TWO(0x0353));
        layer_y(LAYER_2, 0x3F);
        layer_x(LAYER_3, back_x);
        layer_y(LAYER_3, back_y);
        return;
    }
    if (V(0x0350) == 0x12) {
        if (background) {
            layer_x(LAYER_2, slower(level_x, 1));
            layer_y(LAYER_2, slower_y() + 0x20);
        } else {
            layer_y(LAYER_2, TWO(0x02CC));
            layer_x(LAYER_2, TWO(0x02CE));
        }
        third_layer();
        return;
    }
    layer_x(LAYER_2, back_x);
    layer_y(LAYER_2, back_y);
    switch (background) {
    case 1: layer_y(LAYER_3, V(0x02C1) == 0x34 ? 0x100 : TWO(2)); layer_x(LAYER_3, level_x); break;
    case 5: layer_y(LAYER_3, 0);                                  layer_x(LAYER_3, level_x); break;
    case 6: layer_y(LAYER_3, 0x100);                              layer_x(LAYER_3, level_x); break;
    case 8: layer_y(LAYER_3, 0x17);                               layer_x(LAYER_3, level_x); break;
    case 7:
        set_word(4, cpu.A = TWO(2) + 0xB8);
        layer_y(LAYER_2, TWO(4));
        layer_y(LAYER_3, TWO(2));
        layer_x(LAYER_3, level_x);
        break;
    case 2:
        set_word(0x0353, slower(level_x, 2));
        layer_x(LAYER_3, TWO(0));
        layer_y(LAYER_3, slower_y() + 0x20);
        break;
    case 9: case 0x0A: case 0x0F:
        layer_x(LAYER_3, slower(level_x, 2));
        layer_y(LAYER_3, back_y + 0x11);
        break;
    case 0x0E:
        layer_y(LAYER_3, TWO(2));
        layer_x(LAYER_3, slower(level_x, 3));
        break;
    case 0x0B:
        drift();
        layer_x(LAYER_3, TWO(0x0353));
        layer_y(LAYER_3, slower_y() + 0x28);
        break;
    default: third_layer();
    }
}

/* ---------------------------------------------------------------- buttons, chance and sound */
/* Two bytes for each player: the directions, Start, Select, Y and B; and A, X, L and R. */
static void read_buttons(void)
{
    for (u32 k = 0; k < 2; k++) {
        u32 port = 0x4218 + sram[k ? 0x1FF6 : 0x1FF4];          /* which one this player uses */
        u32 second = mem_read(port), first = mem_read(port + 1);
        V(0) = (u8)second;
        V(1) = (u8)first;
        V(0xF4 + k) = (u8)second;
        V(0xF8 + k) = (u8)(second & ~V(0xFC + k));              /* pressed just now */
        V(0xFC + k) = (u8)second;
        V(0xF2 + k) = (u8)first;
        V(0xF6 + k) = (u8)(first & ~V(0xFA + k));
        V(0xFA + k) = (u8)first;
    }
    buttons_held = V(0xF2 + (current_player != 0));
    buttons_new = V(0xF6 + (current_player != 0));
}

/* A shift register of ten bytes. */
static void next_random_numbers(void)
{
    u32 bit = (random_number(0) ^ random_number(1)) >> 1 & 1;
    V(0) = random_number(0) & 2;
    for (u32 k = 0; k < 10; k++) {
        u32 v = random_number(k);
        random_number(k) = (u8)(bit << 7 | v >> 1);
        bit = v & 1;
    }
}

/* The sound program answers with what it got.  An order stays until it has, or for three frames. */
static int answered(u32 port, u32 mask)
{
    if (port) cpu.cyc += 260;                   /* the time between two questions */
    if ((sound_reply(port) & mask) == V(0x1204 + port)) return 1;
    return ++V(0x120A + port) >= 3;
}

static void send_sounds(void)
{
    u32 v = sound_0;
    if (v || answered(0, 255)) {
        mem_write(0x2140, v);
        V(0x1204) = (u8)v;
        V(0x120A) = 0;
    }
    v = sound_1;
    if (v || answered(1, 0x0F)) {
        mem_write(0x2141, v);
        V(0x1205) = v & 0x0F;
        V(0x120B) = 0;
    }
    v = music;
    if (v) {
        V(0x120C) = 4;
        mem_write(0x2142, v);
        if (v < 0xF0) V(0x1206) = (u8)v;
    } else if (cpu.cyc += 260, sound_reply(2) == V(0x1206) && !--V(0x120C)) {
        V(0x120C) = 1;
        mem_write(0x2142, 0);
    }
    v = sound_3;
    if (!v) {
        if (answered(3, 0x7F)) {
            mem_write(0x2143, 0);
            V(0x1207) = V(0x120D) = 0;
        }
    } else {
        V(0x1207) = (u8)v;
        if (v == 1 || v == 5 || v == 6 || v == 0x4A) {          /* can follow itself: bit 7 changes each time */
            mem_write(0x2143, v | V(0x120F));
            V(0x120F) ^= 0x80;
            V(0x120D) = 0;
        } else mem_write(0x2143, v);
    }
    sound_0 = sound_1 = music = sound_3 = 0;
}

/* ---------------------------------------------------------------- the interrupt */
/* The next interrupt comes at this line: above the status bar, or where the picture is cut before. */
static void interrupt_at(u32 y)
{
    mem_read(0x4211);
    mem_write(0x4209, y);
    mem_write(0x420A, 0);
    mem_write(0x4207, 0);
    mem_write(0x4208, 0);
    mem_write(0x4200, 0xA1);
    cpu.I = 0;
}

enum { ONLY_SPRITES = 0x00, MAP_SCREEN = 0x20, SLOT_MACHINE = 0x40, VERTICAL = 0x80, CUT_AT_A0 = 0xA0, CUT_AT_91 = 0x95 };

static u32 vertical_blank(void)
{
    u32 kind = picture_kind;
    taken = 1800;
    mem_read(0x4210);
    mem_write(0x2100, 0x80);
    mem_write(0x420C, 0);
    keep(0x01, V(0x021E));
    if (!V(0x3955)) {
        upload_tiles_and_sprites();
        if (kind != ONLY_SPRITES && !busy) {
            if (kind != MAP_SCREEN) upload_edge(FRONT_EDGE, kind == VERTICAL ? NEXT : NEXT_ROW);
            if (kind == VERTICAL) upload_edge(BACK_EDGE, NEXT);
            if (kind == CUT_AT_A0 || kind == CUT_AT_91) upload_edge(BACK_EDGE, NEXT_ROW);
            upload_list();
            if (kind != MAP_SCREEN) upload_block();
            list_is_done();
        }
        taken += 12600 + 8 * 0x220;
        write_registers();
        if (kind == MAP_SCREEN || kind == VERTICAL || kind == CUT_AT_A0) scroll_plain(); else scroll_shaking();
        if (kind != MAP_SCREEN) interrupt_at(kind == CUT_AT_A0 ? 0xA0 : kind == CUT_AT_91 ? 0x91 : 0xC0);
        if (kind == ONLY_SPRITES) busy--;
        else if (V(0x1C)) {
            read_buttons();
            next_random_numbers();
            busy--;
            taken += 2650;
        }
    }
    frame++;
    mem_write(0x2100, V(0x16));
    mem_write(0x420C, V(0x0293));
    return taken;
}

/* ================================================================ glue */
ROUTINE(SMB3_NMI, RTL, 0)
{
    u32 set = V(0x0427) & 0x7F, kind = V(0x0427) ? ROM(NMI_NMIModeTable)[set] : picture_kind;
    if (!V(0x3955) && (kind == SLOT_MACHINE || rare_uploads()
        || (kind == MAP_SCREEN ? V(0xC2) || (V(0x02D3) & 0x80 && V(0x02D3) != 0xFF) : V(0x02BB) && !busy && kind != VERTICAL && kind != CUT_AT_A0 && kind != CUT_AT_91 && kind))) return GENERATED;
    if (V(0x0427)) {
        picture_kind = (u8)kind;
        V(0x0101) = ROM(NMI_IRQModeTable)[set];
    }
    wram[c->S--] = V(2);
    spend_time(c, vertical_blank());
    return AT_SMB3_NMI_SoundAndReturn;          /* the sound program needs the time until then for its answer */
}

ROUTINE(SMB3_UpdateSoundPorts, RTL, 500) { send_sounds(); return DONE; }
