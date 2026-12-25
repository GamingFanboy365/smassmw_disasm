/* Super Mario Bros. 3: the title, with Mario and Luigi and what falls down on them. */
#include "smb3_level.h"

/* ---------------------------------------------------------------- colours that come up slowly */

/* The final colours are in $7F9400.  For each of the 32 levels of red, green and blue a table at $7F9600 says whether it
 * changes this time (then it is 0).  The changes for the eight combinations are in a table of the cartridge. */
#define fade_table           word(0x02B3)
#define fade_step            word(0x02B5)
#define fade_end             word(0x02B7)
enum { TARGET = 0x19400, LEVELS = 0x19600, COLOURS = 0x1300, SLOT = 0x80 };

static void choose_levels(void)
{
    static const u32 PART = AT_SMB3_PaletteFadeStep_Table_2 - AT_SMB3_PaletteFadeStep_Table;
    const u8 *masks = ROM(PaletteFadeStep_Table) + (fade_step >= 0x10 ? 2 : 0);
    u32 bit = rom_word(ROM(PaletteFadeStep_DBTable), fade_step & 15);
    set_word(0xD8, number(ROM(PaletteFadeStep_D8Table) + fade_table));
    set_word(0xDA, 0x29);
    set_word(0xDB, bit);
    for (u32 n = 0; n < 4; n++) for (u32 part = 0; part < 8; part++)
        set_word(LEVELS + 8 * part + 2 * n, number(masks + PART * part + 4 * n) & bit);
}

/* One step for the colours from `n` to before `end` (both in bytes).  Returns the time. */
static u32 fade(u32 n, u32 end)
{
    const u8 *change = in_memory(word(0xD8) | (u32)V(0xDA) << 16);
    u32 which = 0, colour = 0, last = n, time = 0;
    for (; n < end; n += 2) {
        last = n;
        colour = word(TARGET + n);
        which = (word(LEVELS + (colour & 31) * 2) ? 0 : 2) | (word(LEVELS + (colour >> 5 & 31) * 2) ? 0 : 4)
              | (word(LEVELS + (colour >> 10) * 2) ? 0 : 8);
        set_word(COLOURS + n, word(COLOURS + n) + number(change + which));
        time++;
    }
    set_word(0x029F, last);
    set_word(0x0299, colour);
    V(0x029B) = 0;
    set_word(0xDB, which);
    return time;
}

ROUTINE(SMB3_PaletteFadeStep, RTL, 0)
{
    u32 end = 0x200, count;
    choose_levels();
    V(0x029B) = 0;
    count = fade(0, 2);
    /* All from the ninth palette on but for their first colours; or up to where a bit of `fade_end` is set. */
    for (u32 n = SLOT; n < end; n += 2) if (n & fade_end && (n & 31) != 2) end = n;
    for (u32 n = SLOT + 2; n < end; n += 32) count += fade(n, end < n + 30 ? end : n + 30);
    set_word(0x02B5, fade_step + 1);
    if (fade_step == 0x20) {
        set_word(0x02B3, fade_table ^ 2);
        set_word(0x02B5, 0);
    }
    V(0x1500) = 1;
    c->mx = 3;
    spend_time(c, 7379 + 1140 * count);
    return DONE;
}
ROUTINE(SMB3_PaletteFadeStepBG0, RTL, 17279)
{
    V(0x029B) = 0;
    fade(0x02, 0x20);
    fade(0x3E, 0x40);
    fade(0x5E, 0x60);
    c->mx = 3;
    return DONE;
}
ROUTINE(SMB3_PaletteFadeStep1310, RTL, 56700)
{
    V(0x029B) = 0;
    fade(0x10, 0x80);
    c->mx = 3;
    return DONE;
}

/* ---------------------------------------------------------------- moving */

/* Everything on the title has a place in 1/256 pixels and a speed in 1/16 pixels per frame; `n` + 8 is the same for up and down. */
static void move(u32 n)
{
    int speed = (s8)V(0x63 + n);
    u32 place = (u32)(V(0x43 + n) << 16 | V(0x53 + n) << 8 | V(0x73 + n)) + (u32)(speed * 16);
    scratch(0x0A) = (u8)(speed >> 4);
    scratch(0x0B) = (u8)(speed << 4);
    scratch(0x0C) = speed < 0 ? 0xFF : 0;
    V(0x73 + n) = (u8)place;
    V(0x53 + n) = (u8)(place >> 8);
    V(0x43 + n) = (u8)(place >> 16);
}
ROUTINE(SMB3_TitleObj_ApplyXVel, RTS, 628) { move(c->X & 255); c->Y = scratch(0x0C); return DONE; }
ROUTINE(SMB3_TitleObj_ApplyYVel, RTS, 837) { move((c->X & 255) + 8); c->Y = scratch(0x0C); return DONE; }

/* ---------------------------------------------------------------- Mario and Luigi */

#define who                  V(0x9F)
#define title_player_x(n)    V(0x53 + (n))
#define title_player_y(n)    V(0x5B + (n))
#define title_player_look(n) V(0x85 + (n))
#define title_picture(n)     V(0x8D + (n))
#define title_power(n)       V(0x8F + (n))
#define title_sprites(n)     V(0x91 + (n))      /* where they are in the list */
#define title_hidden(n)      V(0x93 + (n))      /* a bit for each column outside the screen */
#define title_keys(n)        V(0xB8 + (n))
#define title_sprite(at)     (&wram[SPRITES + (at)])

/* The columns that are beside the screen.  Three for each direction. */
static void find_hidden_columns(u32 n)
{
    const u8 *low = ROM(TitleDemo_SetOffscreenBits_Table_2), *high = ROM(TitleDemo_SetOffscreenBits_Table);
    u32 first = title_player_look(n) & MIRRORED ? 3 : 0, x = V(0x43 + n) << 8 | title_player_x(n), hidden = 0;
    for (u32 k = first; k < first + 3; k++)
        if ((x + low[k] + (u32)(high[k] << 8)) & 0xff00) hidden |= ROM(TitleDemo_SetOffscreenBits_93Table)[k];
    title_hidden(n) = (u8)hidden;
}
ROUTINE(SMB3_TitleDemo_SetOffscreenBits, RTS, 1042) 
{
    find_hidden_columns(c->X & 255);
    c->Y = title_player_look(c->X & 255) & MIRRORED ? 2 : 0xFF;
    return DONE;
}

/* The pieces of one player's picture that are to be sent to the video chip. */
static void choose_title_tiles(Cpu *c, u32 n)
{
    enum { SLOTS = EUROPE ? 0x20BA6D : 0x20BA5A };
    const u8 *offsets = in_rom(c->DB | 0x89E7), *pieces = in_rom(SLOTS) + ROM(PlayerFrameSlotIndex)[title_picture(n)];
    u32 page = ROM(PlayerFramePageOffset)[title_picture(n)], form = title_power(n), start;
    if (page >= 0xF0) { form = page - 0xF0; page = 0; }
    start = ((page + (n ? ROM(PlayerGfxPages2) : ROM(PlayerGfxPages1))[form]) & 255) << 8;
    set_word(0x00, start);
    set_word(0x04, SLOTS & 0xffff);
    scratch(0x06) = SLOTS >> 16;
    V(0x0238 + n) = (n ? ROM(PlayerGfxBanks2) : ROM(PlayerGfxBanks1))[form];
    for (u32 k = 0; k < 6; k++) set_word(0x0220 + 12 * n + 2 * k, start + number(offsets + pieces[k]));
}
ROUTINE(SMB3_TitleSetupPlayerTileDMA, RTS, 3993)
{
    choose_title_tiles(c, 0);
    choose_title_tiles(c, 1);
    c->mx = 3;
    return DONE;
}

static inline void swap(u8 *a, u8 *b) { u8 t = *a; *a = *b; *b = t; }

/* Twelve sprites: three columns of two and two, the upper ones first in the list's second half. */
static void draw_title_player(u32 n)
{
    enum { UPPER = 0x18, X = 0, Y = 1, TILE = 2, LOOK = 3, SITS = 0x0D };
    u32 first = title_sprites(n), look = title_player_look(n) & 0xC0, tile = ROM(TitleDemo_DrawPlayerSprites_Temp00Table)[n];
    u32 x = title_player_x(n), y = title_player_y(n), hidden = title_hidden(n), front = !title_power(n) && title_keys(n) & 0x10 ? 0x10 : 0x20;
    u8 *s = title_sprite(first);
    scratch(0x08) = (u8)(ROM(TitleDemo_DrawPlayerSprites_Temp08Table)[who] << 1);
    scratch(0x0B) = (u8)front;
    scratch(0x0D) = title_player_look(n);
    scratch(0x0E) = (u8)y;
    scratch(0x0F) = (u8)x;
    look |= scratch(0x08) | front;
    for (int k = 2; k >= 0; k--, s += 8, tile++, hidden <<= 1) {
        u8 *size = &V(SPRITE_SIZES + ((u32)(s - title_sprite(0)) >> 2));
        s[UPPER + TILE] = ROM(TitleDemo_DrawPlayerSprites_OAMTable_2)[tile];
        s[UPPER + 4 + TILE] = (u8)(s[UPPER + TILE] + 1);
        s[TILE] = ROM(TitleDemo_DrawPlayerSprites_OAMTable_3)[tile];
        s[4 + TILE] = (u8)(s[TILE] + 1);
        s[LOOK] = s[4 + LOOK] = s[UPPER + LOOK] = s[UPPER + 4 + LOOK] = (u8)look;
        if (!(hidden & 0x80)) {
            s[UPPER + Y] = (u8)y;
            s[UPPER + 4 + Y] = (u8)(y + 8);
            s[Y] = (u8)(y + 16);
            s[4 + Y] = (u8)(y + 24);
        }
        s[X] = s[4 + X] = s[UPPER + X] = s[UPPER + 4 + X] = (u8)(x + ROM(TitleDemo_DrawPlayerSprites_OAMTable)[k]);
        size[0] = size[1] = size[6] = size[7] = 0;
    }
    scratch(0x00) = (u8)tile;
    scratch(0x0C) = (u8)hidden;
    s -= 24;
    if (scratch(0x0D) & MIRRORED) {
        swap(&s[TILE], &s[8 + TILE]);
        swap(&s[4 + TILE], &s[12 + TILE]);
        s[16 + X] = s[20 + X] = s[UPPER + 16 + X] = s[UPPER + 20 + X] = (u8)(s[16 + X] - 24);
        swap(&s[UPPER + TILE], &s[UPPER + 8 + TILE]);
        swap(&s[UPPER + 4 + TILE], &s[UPPER + 12 + TILE]);
    }
    if (word(0x0226 + (who ? 12 : 0)) == word(0x0228 + (who ? 12 : 0))) {       /* seen from the front: both halves are the same */
        s[LOOK] = s[4 + LOOK] = s[UPPER + 4 + LOOK] = s[UPPER + LOOK] &= (u8)~MIRRORED;
        s[8 + LOOK] = s[12 + LOOK] = s[UPPER + 8 + LOOK] = s[UPPER + 12 + LOOK] = s[UPPER + LOOK] | MIRRORED;
    }
    if (title_picture(who) == SITS) {
        s[16 + Y] = s[Y];
        s[20 + Y] = s[4 + Y];
        s[16 + X] = s[20 + X] = (u8)(s[UPPER + X] + (scratch(0x0D) ? 16 : -8));
        s[16 + TILE] = ROM(TitleDemo_DrawPlayerSprites_OAMTable_4)[who];
        s[20 + TILE] = (u8)(s[16 + TILE] + 1);
        s[16 + LOOK] = s[20 + LOOK] = s[UPPER + LOOK];
    }
}
ROUTINE(SMB3_TitleDemo_DrawPlayerSprites, RTS, 6217)
{
    draw_title_player(c->X & 255);
    c->X = c->Y = who;
    c->A = (word(0x0226 + (who ? 12 : 0)) & 0xff00) | (c->A & 255);
    return DONE;
}

/* ---------------------------------------------------------------- what falls down */

#define thing_x(n)           V(0x55 + (n))
#define thing_page(n)        V(0x45 + (n))
#define thing_y(n)           V(0x5D + (n))
#define thing_look(n)        V(0xA0 + (n))
#define thing_picture(n)     V(0x051F + (n))

static void set_thing_bits(Cpu *c, u32 n, u32 at)
{
    u8 *bits = &V(0x0A60 + (at >> 2));
    scratch(0xD8) = thing_page(n) != 0;
    scratch(0xD9) = (u8)(thing_page(n) + (thing_x(n) >= 0xF8)) != 0;
    bits[0] = bits[2] = scratch(0xD8);
    bits[1] = bits[3] = scratch(0xD9);
    c->Y = at >> 2;
}
ROUTINE(SMB3_TitleObj_SetOAMHighBits, RTS, 564) { set_thing_bits(c, c->X & 255, c->Y & 255); return DONE; }

/* Two by two sprites: two pictures of 8x16, which can be the same one and its mirror image. */
ROUTINE(SMB3_TitleObj_DrawAtOAM, RTS, 2330)
{
    enum { X = 0, Y = 1, TILE = 2, LOOK = 3, RIGHT_ONE = 4, BELOW = 8 };
    u32 n = c->X & 255, at = c->A & 255, k = (u8)(thing_picture(n) * 2 + ROM(TitleObj_DrawAtOAM_Index)[n]), a, b;
    u32 left = scratch(0x00) = ROM(TitleObj_DrawAtOAM_Temp00Table)[k], right = scratch(0x01) = ROM(TitleObj_DrawAtOAM_Temp01Table)[k];
    int same = left == right, down = (thing_look(n) & UPSIDE_DOWN) != 0;
    u8 *s = &V(0x0900 + at);
    scratch(0x02) = (u8)(ROM(TitleObj_DrawAtOAM_Temp02Table)[n] << 1);
    c->Y = at;
    if (thing_y(n) >= 0xE8) return DONE;
    s[Y] = s[RIGHT_ONE + Y] = thing_y(n);
    s[BELOW + Y] = s[BELOW + RIGHT_ONE + Y] = (u8)(thing_y(n) + 8);
    s[X] = s[BELOW + X] = thing_x(n);
    s[RIGHT_ONE + X] = s[BELOW + RIGHT_ONE + X] = (u8)(thing_x(n) + 8);
    a = thing_look(n) ? right : left;
    b = thing_look(n) ? left : right;
    s[TILE] = (u8)(a + (u32)down);
    s[BELOW + TILE] = (u8)(a + !down);
    s[RIGHT_ONE + TILE] = (u8)(b + (u32)down);
    s[BELOW + RIGHT_ONE + TILE] = (u8)(b + !down);
    s[LOOK] = s[RIGHT_ONE + LOOK] = s[BELOW + LOOK] = s[BELOW + RIGHT_ONE + LOOK] = scratch(0x02) | thing_look(n) | 0x30;
    if (same) {
        s[LOOK] = s[BELOW + LOOK] &= (u8)~MIRRORED;
        s[RIGHT_ONE + LOOK] = s[BELOW + RIGHT_ONE + LOOK] = s[LOOK] | MIRRORED;
    }
    set_thing_bits(c, n, at);
    return DONE;
}
