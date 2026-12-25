/* Super Mario Bros. 2: the vertical blank.  New tiles, colours, sprites and scroll positions go to the video chip, the sound
 * program gets its orders; and the buttons are read. */
#include "smb2.h"
#include "uploads.h"

#define brightness           V(0xFE)
#undef frame
#define frame                V(0x10)
#define animated             V(0x0217)          /* the level has tiles with several pictures in turn */
#define second_set           V(0x025E)          /* these are other ones, in some rooms */
#define cut_at               V(0x024B)          /* the line where the second layer moves on; 0: none */
#define new_colours          V(0x02A9)
enum { COLOURS = 0x0B00, PLACE = 0x1F800, TILES = 0x1F600 };

static u32 taken;                               /* time: 8 for each byte sent, and what is around that */

static void copy_tiles(u32 to, u32 bank, u32 from, u32 bytes)
{
    chip_tiles(NEXT, to, source(bank, from), bytes);
    taken += 200 + 8 * bytes;
}

static u32 entry(const u8 *table, u32 n) { return table_word(table + 2 * n); }

/* The player's tiles, what is carried, and cherries, water and the like. */
static void upload_animated_tiles(void)
{
    u32 step = frame >> 3 & 7, bank = V(0x0788);
    if (!V(0x0722)) {
        const u32 to = 0x6000, row = 0x100;
        for (u32 k = 0; k < 2; k++) {
            chip_tiles(NEXT, to + k * row, source(0x2F, word(0x02ED + 2 * k)), 0x40);
            to_picture_memory(source(0x2F, word(0x02F1 + 2 * k)), 0x40);
            to_picture_memory(source(0x16, entry(k ? TABLE(NMI_UploadAnimatedTiles_Ptrs_2) : TABLE(NMI_UploadAnimatedTiles_Ptrs), step)), 0xC0);
            taken += 700 + 8 * 0x140;
        }
    }
    copy_tiles(word(0x0765), bank, word(0x021B), 0x200);
    copy_tiles(0x22E0, bank, word(0x0252), 0x40);
}

/* Which tiles are next: one of three parts in each frame, another picture after eight frames. */
static void next_animated_tiles(void)
{
    if (++V(0x0767) >= 3) V(0x0767) = 0;
    if (++V(0x0219) >= 8) {
        V(0x021A)++;
        V(0x0219) = 0;
    }
    u32 part = V(0x0767);
    set_word(0x021B, entry(TABLE(NMI_UploadAnimatedTiles_Ptrs_3), V(0x021A) & 7) + entry(TABLE(AnimTileStepOffset), part));
    set_word(0x0765, entry(TABLE(AnimTileStepVRAM), part));
    V(0x0788) = TABLE(NMI_UploadAnimatedTiles_Ptrs_4)[V(0x0787)];
    set_word(0x0252, entry(TABLE(NMI_UploadAnimatedTiles_Ptrs_3), frame & 7) + 0x05C0);
}

static void upload_sprites_and_colours(void)
{
    smb2_pack_sprite_sizes();
    keep(0x15, NEXT);
    chip_sprites(SPRITES);
    taken += 10000 + 8 * 0x220;
    if (V(0x0D0B)) {                            /* a table for the lines of the picture */
        mem_write(0x4372, 0x0C);
        mem_write(0x4373, 0x0D);
    }
    if (word(PLACE)) copy_tiles(word(PLACE), 0x7F, TILES & 0xFFFF, word(PLACE + 2));
    if (new_colours) {
        chip_colours(COLOURS);
        taken += 260 + 8 * 0x200;
    }
    new_colours = 0;
}

static void write_registers(void)
{
    for (u32 k = 0; k < 3; k++) {               /* scroll positions of the three layers; the screen can shake */
        write_twice(0x0D + 2 * k, word(0x0200 + 2 * k));
        write_twice(0x0E + 2 * k, k ? word(0x0206 + 2 * k) : ((V(0x0206) + V(0x04C6)) & 255) | (u32)V(0x0207) << 8);
    }
    for (u32 k = 0; k < 3; k++) keep(0x23 + k, V(0x0235 + k));              /* windows */
    keep(0x30, V(0x0238));
    keep(0x31, V(0x0239));
    keep(0x2E, V(0x023B));
    keep(0x2F, V(0x023C));
    for (u32 k = 0; k < 3; k++) ppu_write(0x32, V(0x023D + k));             /* the sky */
    keep(0x2C, V(0x0243));                      /* layers */
    keep(0x2D, V(0x0244));
    keep(0x07, V(0x024C));
    keep(0x05, V(0x0775));
    if (cut_at) {
        if (cut_at != 0xBE) write_twice(0x0F, ((u32)V(0x04BF) << 8 | V(0x0200)) >> 2);
        mem_read(0x4211);
        mem_write(0x4209, cut_at);
        mem_write(0x420A, 0);
        mem_write(0x4207, 0);
        mem_write(0x4208, 0);
        mem_write(0x4200, 0xA1);
    }
    mem_write(0x2100, brightness);
    mem_write(0x420C, V(0x023A));
}

/* ================================================================ glue */
ROUTINE(SMB2_NMI_UploadAnimatedTiles, RTL, 0)
{
    taken = 420;
    wram[c->S] = wram[c->S - 1] = 0;            /* what it saves there; between levels it can be uploaded as tiles */
    /* The original means to do nothing while the picture is off, but asks $43FE for that and not $FE: it always goes on. */
    if (animated) upload_animated_tiles();
    else if (second_set) return GENERATED;
    spend_time(c, taken);
    return DONE;
}

ROUTINE(SMB2_NMI_DMAOAMAndBuffers, RTS, 0)
{
    taken = 900;
    upload_sprites_and_colours();
    spend_time(c, taken);
    return DONE;
}

ROUTINE(SMB2_UpdateAnimatedTileSource, RTL, 900)
{
    if (second_set) return GENERATED;
    next_animated_tiles();
    c->A = word(0x0252);
    return DONE;
}

/* The end of the vertical blank. */
ROUTINE(SMB2_NMI_WritePPURegisters, RTL, 700)
{
    enum { UNTIL_SOUND = 2900 };
    if (second_set) return GENERATED;
    write_registers();
    next_animated_tiles();
    cpu.cyc += UNTIL_SOUND;                     /* the sound program needs it for its answer */
    send_sounds(0x1DE0);
    c->A = word(0x0252);
    c->DB = (u32)wram[++c->S] << 16;
    return DONE;
}

ROUTINE(SMB2_NMI_WriteAPUPorts, RTS, 700) { send_sounds(0x1DE0); return DONE; }

ROUTINE(SMB2_ReadJoypads, RTL, 750)
{
    if (mem_read(0x4212) & 1) return GENERATED;
    mem_write(0x4016, 0);
    u32 pad = pad_of(0), first = pad >> 8, second = pad & 255;
    V(0xF8) = (u8)second;                       /* held, and pressed just now */
    V(0xFC) = (u8)(second & ~V(0x020D));
    V(0x020D) = (u8)second;
    V(0xF6) = (u8)first;
    V(0xFA) = (u8)(first & ~V(0x020C));
    V(0x020C) = (u8)first;
    c->X = sram[0x1FF4];
    c->Y = first;
    return DONE;
}
