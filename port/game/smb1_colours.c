/* Super Mario Bros. / The Lost Levels: colours that depend on the area and the player, colours
 * that move, the waves under water. */
#include "smb1.h"

static u32 last_colour;                         /* for the glue: it stays in the CPU's A register */

/* `count` colours from the cartridge. */
static void copy_colours(u32 first, u32 from, u32 count)
{
    for (u32 n = 0; n < count; n++) set_colour(first + n, last_colour = rom_word(from + 2 * n));
}

/* ---------------------------------------------------------------- loading */

/* The colour behind everything, and the row of the player. */
void load_player_colours(void)
{
    enum { ABOVE_THE_CLOUDS = 0x522A };
    u32 special = V(0x0744), colour, row;

    if (V(0x0743) && !(special & 4) && lives_left < 0x80)
        colour = ABOVE_THE_CLOUDS;
    else
        colour = rom_word(ROM(BackdropColors) + 2 * (special ? special : V(0x00BA)));
    /* The video chip wants it as three separate parts. */
    V(0x0EE0) = 0x20 | (colour & 31);
    V(0x0EE1) = 0x40 | (colour >> 5 & 31);
    V(0x0EE2) = 0x80 | (colour >> 10 & 31);
    V(0x0EE3) = 0;
    set_colour(0, 0);

    if (V(0x0254)) return;
    row = (current_player ? 0x20 : 0) + (power_up == 2 ? 0x40 : 0);
    copy_colours(0xF0, ROM(PlayerPalettes) + row, 8);
    copy_colours(0xF8, ROM(LoadBackdropAndPlayerPalette_PaletteBufferTable) + row, 8);
    send_colours++;
}

/* Two bonus areas look different in some worlds.  The real number comes back next time. */
static void choose_look(void)
{
    if (V(0x0E65)) {
        area_id = V(0x0E65);
        V(0x0E65) = 0;
    } else if (lost_levels ? area_id == 0x17 || area_id == 0x26 : area_id == 0x0C) {
        V(0x0E65) = area_id;
        if (lost_levels) {
            if (world == 0 || world == 4 || world == 9) {
                area_id = 0x37;
                V(0x0F26) = 3;
            } else {
                area_id = 0x3E;
            }
        } else {
            area_id = world == 0 || world == 3 ? 0x19 : 1;
        }
    }
}

/* Where a column of the distant background goes in video memory: $F3 the page, $F4 the column. */
static void find_background_column(void)
{
    V(0x00F3) = V(0x00F3) & 1 ? 0x5C : 0x58;
    V(0x00F4) = (V(0x00F4) >> 3) + 0x80;
}

/* All colours of an area, and the part of its distant background that is on the screen. */
static void load_area_colours(Cpu *c)
{
    enum { ROWS = 15, COLUMNS = 0x13, LAST = 0x0A80 };
    u32 rows, column, far;

    choose_look();
    rows = ROM(AreaBGPaletteRows) + area_id * 16u;
    for (u32 n = 0; n < ROWS; n++) {
        u32 row = rom_word(ROM(BGPaletteRowOffsets) + 2 * rom8(rows + n));
        copy_colours(n * 16, ROM(BGPaletteRows) + row, 8);
        copy_colours(n * 16 + 8, ROM(LoadAreaBGPalettes_PaletteBufferTable) + row, 8);
    }
    set_word(2, ROWS * 32);
    set_word(4, 0xFFFF);
    set_word(6, area_id * 16u + ROWS);
    if ((lost_levels ? word(0x02F8) : V(0x02F8)) && current_player)
        copy_colours(0x70, ROM(PaletteRow7Alt), 16);

    /* It moves at a quarter of the speed and starts further right in each world. */
    far = scroll_x >> 2;
    set_word(0x0EEE, far);
    column = ((far >> 8) + (world < 6 ? world * 2u : 0)) * 0xE0 + (far >> 4 & 15);
    set_word(0x0ED9, column < LAST ? column : 0);
    set_word(0x00F3, 0);
    call_near(c, ROM(DecodeBG2RunList));
    if (V(0x0EDC)) {
        V(0x00F3) = V(0x0EEF);
        V(0x00F4) = V(0x0EEE);
        find_background_column();
        for (V(0x00F5) = COLUMNS; V(0x00F5); V(0x00F5)--) {
            call_far(c, ROM(RenderBG2Column_Now));
            if (V(0x00F4) >= 0xA0) {
                V(0x00F3) ^= 4;
                V(0x00F4) = 0x80;
            }
        }
    }
    send_colours = 1;
    screen_step++;
}

/* ---------------------------------------------------------------- moving colours */

#define colour_clock         V(0x0E74)

/* Next of three steps. */
static u32 next_of_three(u32 counter)
{
    if (++V(counter) == 3) V(counter) = 0;
    return V(counter) * 8u;
}

/* A thunderstorm behind the castle: a flash now and then that fades to blue. */
static void flash(void)
{
    enum { THUNDER = 0x18 };
#define flash_blue           V(0x0EB8)
#define flash_green          V(0x0EB9)
#define flash_red            V(0x0EBA)
#define flashing             V(0x0EB7)
    if (enemy_id(0) == RETAINER) return;
    if (!flashing) {
        if (V(0x07B8) & 15) return;             /* random */
        if (player_action == IN_CONTROL) sound_3 = THUNDER;
        flash_blue = 0x11;
        flash_green = flash_red = 0x1F;
        flashing = 1;
    } else {
        flash_blue -= 2;
        flash_green -= 4;
        flash_red -= 4;
        if (flash_blue == 3) flashing = 0;
    }
    set_word(0x00E4, (u32)flash_blue << 10 | (u32)flash_green << 5 | flash_red);
    set_colour(0x71, last_colour = word(0x00E4));
}

enum look { PLAIN, CASTLE, NIGHT, STORM };

static void cycle_area_colours(enum look look)
{
    u32 step = colour_clock >> 3 & 7;

    if (look == CASTLE) {
        copy_colours(0x73, ROM(PalCycleCastleA) + step * 2, 1);
        copy_colours(0x74, ROM(PalCycleCastleB) + step * 2, 1);
        copy_colours(0x7D, ROM(PalCycleCastleC) + step * 2, 1);
        copy_colours(0x7E, ROM(PalCycleCastleD) + step * 2, 1);
        copy_colours(0x7F, ROM(PalCycleCastleE) + step * 2, 1);
    } else if (look == NIGHT) {
        copy_colours(0x73, ROM(PalCycleArea19) + step * 16, 6);
    } else if (look == STORM) {
        copy_colours(0x71, ROM(PalCycleArea21A) + step * 8, 4);
        copy_colours(0x7E, ROM(PalCycleArea21B) + step * 4, 2);
        flash();
    }
    send_colours = 1;
}

static void cycle_colours(void)
{
    if (lost_levels && V(0x0200)) return;
    colour_clock++;
    if (!(colour_clock & 7)) {
        u32 step = next_of_three(0x0E75);
        copy_colours(0x13, ROM(PalCycleColorsA) + step, 3);     /* coins and ? blocks */
        copy_colours(0x05, ROM(PalCycleColorsC) + step, 3);
        copy_colours(0x16, ROM(PalCycleColorsB) + step, 3);
        if (lost_levels) {
            u32 kind = V(0x0F26);
            if (kind) {
                set_word(0x00E4, rom_word(AT_SMBLL_CyclePalettes_Ptrs + 2 * (kind - 1)));
                V(0x00E6) = 5;                  /* no use, but the original leaves it there */
            }
            cycle_area_colours(kind == 1 ? CASTLE : kind == 3 ? NIGHT : kind == 4 ? STORM : PLAIN);
        } else if (!V(0x0E20)) {
            if (area_id == 0 || area_id == 0x1B) return;
            cycle_area_colours(area_id == 0x21 ? STORM : area_id == 9 ? CASTLE
                               : area_id == 0x19 || area_id == 0x1A ? NIGHT : PLAIN);
        }
    }
    if (!(colour_clock & 3)) {
        copy_colours(0x19, ROM(PalCycleColorsFast) + next_of_three(0x0E76), 3);
        send_colours = 1;
    }
}

/* The title of The Lost Levels glitters. */
void cycle_title_colours(void)
{
    u32 step = (frame >> 3 & 3) * 2u;
    copy_colours(0x66, AT_SMBLL_TitlePalCycleA + step, 1);
    copy_colours(0x67, AT_SMBLL_TitlePalCycleB + step, 1);
    copy_colours(0x68, AT_SMBLL_TitlePalCycleC + step, 1);
    copy_colours(0x6D, AT_SMBLL_TitlePalCycleD + step, 1);
    send_colours++;
}

/* A sky with a gradient: one line of it changes at a time. */
static void move_gradient(void)
{
    u32 step, line;
    if (--V(0x15E0)) return;
    step = V(0x15E2);
    V(0x15E0) = rom8(AT_SMB1_GradientCycleDelay + step);
    line = rom8(AT_SMB1_GradientCycleEntry + step);
    V(0x1520 + line) += rom8(AT_SMB1_GradientCycleDelta + step);
    V(0x1560 + line) = V(0x15A0 + line) = V(0x1520 + line);
    V(0x15E2) = (step + 1) & 7;
}

/* Under water every line of the background is shifted a little: 32 lines from a sine table,
 * repeated down the screen. */
static void make_waves(void)
{
    enum { LINES = 32, TABLE = 0x12000 };
    u32 at = word(0x0EEC), shift = 0;

    V(0x00F6) = 0;
    for (u32 n = 0; n < LINES; n++) {
        shift = rom_word(ROM(WaveScrollSine) + at);     /* 1/256 pixels; here 1/128 */
        set_word(TABLE + 2 * n, (u32)(s8)(shift >> 7) + word(0x0EFD) + 8);
        at = (at + 16) & 0x1FF;
    }
    V(0x00F5) = shift >> 7 & 1;
    set_word(0x00F3, at);
    set_word(0x00F7, LINES * 2);
    set_word(0x0EEC, (word(0x0EEC) + 4) & 0x1FF);
    for (u32 n = 1; n < 8; n++) memcpy(&V(TABLE + n * LINES * 2), &V(TABLE), LINES * 2);
}

/* ---------------------------------------------------------------- glue */

BOTH_GAMES(LoadBackdropAndPlayerPalette, RTL, 3500) { load_player_colours(); return DONE; }
BOTH_GAMES(BackgroundColorTask, RTL, 3600)
{
    if (!V(0x0E22)) {
        screen_step++;
        load_player_colours();
    }
    return DONE;
}
SAME_IN_BOTH(GetBackgroundColor, BackgroundColorTask_Near, RTS, 3700)
{
    if (!V(0x0E22)) {
        screen_step++;
        load_player_colours();
    }
    return DONE;
}
BOTH_GAMES(CopyPaletteRow, RTS, 3900)
{
    u32 bank = lost_levels ? 0x0E0000 : 0x040000, from = bank | word(2);
    set_word(4, bank >> 16);
    for (u32 n = 0; n < 16; n++, c->X += 2, c->Y += 2) set_word(0x1000 + c->X, rom_word(from + c->Y));
    set_word(0, 0);
    return DONE;
}
BOTH_GAMES(LoadAreaBGPalettes, RTS, 48200)
{
    /* Some broken areas of World D have colours that lie beyond the end of the bank. */
    if (!V(0x0E65))
        for (u32 n = 0; n < 15; n++) {
            u32 row = rom_word(ROM(BGPaletteRowOffsets) + 2 * rom8(ROM(AreaBGPaletteRows) + area_id * 16u + n));
            if ((ROM(LoadAreaBGPalettes_PaletteBufferTable) & 0xFFFF) + row > 0xFFF0) return GENERATED;
        }
    load_area_colours(c);
    return DONE;
}
SAME_IN_BOTH(ConvertBG2ColumnAddr, GetBG2ColumnAddr_Alt, RTS, 270) { find_background_column(); return DONE; }
/* The caller has already saved the data bank. */
BOTH_GAMES(CyclePalettes, RTL, 600)
{
    enum { KINDS = 4 };
    /* In the broken areas of World D the original goes astray here. */
    if (lost_levels && V(0x0F26) > KINDS) return GENERATED;
    last_colour = c->A;
    cycle_colours();
    c->A = (last_colour & 0xFF00) | reg_a(c);
    c->DB = (u32)V(++c->S) << 16;
    return DONE;
}
ROUTINE(SMBLL_CycleTitlePalette, RTL, 640) { cycle_title_colours(); return DONE; }
ROUTINE(SMB1_CycleGradientHDMA, RTL, 230) { move_gradient(); return DONE; }
BOTH_GAMES(UpdateWaveScrollTable, RTL, 39800) { make_waves(); return DONE; }
