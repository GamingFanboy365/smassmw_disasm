/* Super Mario Bros. 3: the status bar, score, timer, sprite list, random numbers and the round window. */
#include "smb3.h"

/* ---------------------------------------------------------------- status bar */

#define meter_lights         V(0x0413)          /* the P meter: a bit for each arrow, bit 6 for the P */
#define meter_blink          V(0x0714)
#define meter_tile(n)        V(0x1F40 + (n))
#define coin_digits          0x1F48
#define life_digits          0x1F4A
#define score_digit(n)       V(0x1F4C + (n))
#define time_digit(n)        V(0x1F52 + (n))
enum { DIGIT_0 = 0x90, NO_DIGIT = 0xAD, ARROW_ON = 0x9E, ARROW_OFF = 0x9F, P_OFF = 0x8C, P_ON = 0x8E };

#define score(n)             V(0x0715 + (n))    /* three bytes, the highest first */
#define new_coins            V(0x0422)
#define timer(n)             V(0x05EE + (n))    /* three digits */
#define timer_frames         V(0x05F1)
#define bar_waits            V(0x3954)          /* drawn every second frame if nothing else is */

static void draw_meter(void)
{
    u32 p = P_OFF;
    for (u32 n = 0; n < 6; n++) meter_tile(n) = meter_lights >> n & 1 ? ARROW_ON : ARROW_OFF;
    if (meter_lights & 0x40 && !(--meter_blink & 8)) p = P_ON;
    meter_tile(6) = (u8)p;
    meter_tile(7) = (u8)(p + 1);
    scratch(0x0E) = 0x40;
}

/* A zero in front stays empty. */
static void show_two_digits(u32 at, u32 n)
{
    u32 tens = 0;
    for (; (s8)(n - 10) >= 0; tens++) n -= 10;
    V(at) = (u8)(tens ? DIGIT_0 | tens : NO_DIGIT);
    V(at + 1) = (u8)(DIGIT_0 | n);
}

static void count_coins(void)
{
    enum { EXTRA_LIFE = 5 };
    u32 at = 0x1DA2 + (current_player ? PLAYER_2 : 0), coins = (u8)(V(at) + new_coins);
    V(at) = (u8)coins;
    if (coins >= 100) {
        V(at) -= 100;
        lives(current_player)++;
        sound_3 = EXTRA_LIFE;
        coins = EXTRA_LIFE;                     /* a slip: the bar shows this number for a moment */
    }
    show_two_digits(coin_digits, coins);
    new_coins = 0;
}

/* Shows one more than is stored: the life in play counts.  $FF is the last one. */
static void show_lives(void)
{
    u32 n = lives(current_player);
    if (n != 0xFF && (s8)(n - 99) >= 0) n = lives(current_player) = 98;
    show_two_digits(life_digits, (u8)(n + 1));
}

static void count_score(void)
{
    const u8 *low = ROM(AddPendingScore_Temp00Table), *middle = ROM(AddPendingScore_Temp01Table),
        *high = ROM(AddPendingScore_Temp02Table);
    u32 left = ((score(0) << 16 | score(1) << 8 | score(2)) + word(0x069C)) & 0xFFFFFF, digit = V(0x069E);

    score(0) = (u8)(left >> 16);
    score(1) = (u8)(left >> 8);
    score(2) = (u8)left;
    for (int n = 5; n >= 0; n--, digit = 0) {
        u32 one = (u32)high[n] << 16 | (u32)middle[n] << 8 | low[n];
        for (; left >= one; digit++) left -= one;
        score_digit(5 - n) = (u8)(DIGIT_0 | digit);
    }
    if (score_digit(0) >= DIGIT_0 + 10) {
        for (u32 n = 0; n < 3; n++) score(n) = ROM(AddPendingScore_ScoreTable)[n];
        for (u32 n = 0; n < 6; n++) score_digit(n) = DIGIT_0 + 9;
    }
    set_word(0x069C, 0);
    V(0x069E) = scratch(0) = scratch(1) = scratch(2) = 0;
}

static void count_time(void)
{
    enum { WARNS_AT_100 = 0xFF };
    if (tileset && tileset != 7 && tileset < 0x0F && !(V(0x05F3) & 0x7F) && !V(0x058C) && (s8)--timer_frames < 0) {
        timer_frames = 40;
        if ((s8)--timer(2) < 0) {
            timer(2) = 9;
            if ((s8)--timer(1) < 0) {
                timer(1) = 9;
                if ((s8)--timer(0) < 0) timer(0) = timer(1) = timer(2) = 0;
            }
        }
        if (timer(0) == 1 && !timer(1) && !timer(2)) sound_0 = WARNS_AT_100;
    }
    for (u32 n = 0; n < 3; n++) time_digit(n) = DIGIT_0 | timer(n);
}

/* Adds the status bar to the list of tiles for the next frame. */
static void draw_status_bar(void)
{
    const u8 *empty = ROM(UpdateStatusBar_StripeBufferTable);
    u32 at = screen_list_end;

    if (at) bar_waits = 0;
    else if (!(++bar_waits & 1)) { bar_waits = 0; return; }
    for (u32 n = 0; n < 63; n++) screen_list((u8)(at + n)) = empty[n];
#define DIGITS(to, from, count) for (u32 n = 0; n < (count); n++) screen_list((to) + (u8)(at + 2 * n)) = V((from) + n)
    DIGITS(0x04, 0x1F40, 8);
    DIGITS(0x18, coin_digits, 1);
    DIGITS(0x1A, coin_digits + 1, 1);
    DIGITS(0x20, life_digits, 1);
    DIGITS(0x22, life_digits + 1, 1);
    DIGITS(0x26, 0x1F4C, 6);
    DIGITS(0x38, 0x1F52, 3);
    screen_list_end = (u8)(at + 62);
}

/* ---------------------------------------------------------------- sprites */

static void hide_all_sprites(void)
{
    for (u32 n = 0; n < 128; n++) HALF(SPRITES + 4 * n) = OFF_SCREEN_Y << 8;
}

/* The video chip wants the ninth bit of X and the size of four sprites in one byte. */
static void pack_sprite_bits(void)
{
    const u8 *from = &V(SPRITE_SIZES);
    for (u32 n = 0; n < 32; n++, from += 4)
        V(SPRITE_BITS + n) = (u8)(((from[3] << 2 | from[2]) << 2 | from[1]) << 2 | from[0]);
}

/* ---------------------------------------------------------------- random numbers */

/* 80 bits move one to the right; the new one comes from two of them. */
static u32 next_random_number(void)
{
    u32 bit = (random_number(0) ^ random_number(1)) >> 1 & 1, made = bit << 1;
    scratch(0) = random_number(0) & 2;
    for (u32 n = 0; n < 10; n++) {
        u32 v = random_number(n);
        random_number(n) = (u8)(v >> 1 | bit << 7);
        bit = v & 1;
    }
    return made;
}

/* ---------------------------------------------------------------- the round window */

#define circle_size          V(0x0281)
#define circle_action        V(0x0291)          /* 1 and 4 close, 5 opens a little, others open */
#define circle_step          V(0x028B)
enum { ROWS = 224 };

/* The left and right edge of the hole on every row, in one of two tables that take turns.  Returns the last
 * place it looked at. */
static u32 draw_circle(void)
{
    const u8 *curve = in_rom(AT_Shell_IrisCircleTable), *steps = in_rom(AT_Shell_ReciprocalTable);
    u32 table = 0x19000 + (circle_step & 1) * 0x200, y = V(0x0294), x = word(0x0295), radius = word(0x0281);
    u32 step = rom_word(steps, circle_size), angle = 0, half = word(0x02A1);
    u32 up, down, left, right, edges, n = 0;

    if (circle_action != 2) x = (x - scroll_x) & 0xFFFF;
    do {                                        /* row n above and below the middle */
        left = right = 0x100;
        if (n + 1 < radius) {
            angle = (angle + step) & 0xFFFF;
            half = curve[angle >> 9] * circle_size >> 8;
            right = (x + half) & 0xFFFF;
            left = (x - half) & 0xFFFF;
        }
        edges = (right < 0x100 ? right : 0xFF) << 8 | (left < 0x100 ? left : left < 0x200 ? 0xFF : 0);
        up = (y - n - 1) * 2 & 0xFFFF;
        down = (y + n - 1) * 2 & 0xFFFF;
        n++;
        if (up < 2 * ROWS) HALF(table + up) = (u16)(edges == 0xFFFF ? 0xFF : edges);   /* no hole: 255 to 0 */
        if (down < 2 * ROWS) HALF(table + down) = (u16)(edges == 0xFFFF ? 0xFF : edges);
    } while (up < 2 * ROWS || down < 2 * ROWS);

    set_word(0x02AB, table);
    V(0x02AD) |= 0x7F;
    set_word(0x02A9, step);
    set_word(0x0297, angle);
    set_word(0x0289, y);
    set_word(0x028D, x);
    set_word(0x0283, n);
    set_word(0x0299, left);
    set_word(0x029B, right);
    set_word(0x029D, up);
    set_word(0x029F, edges);
    set_word(0x02A1, half);
    set_word(0x02A7, down);
    return down;
}

/* After a level or a boss: some of the time left becomes points, with a sound that goes on.  Returns 1 while it counts. */
static int count_down_bonus(Cpu *c)
{
    enum { WAIT_OVER = 0x10, COUNTING = 0x4B, END_OF_COUNTING = 0x4C };
    u32 wait = word(0x02E3), digit;
    c->A = wait;
    if (!wait) return 0;
    if (wait != WAIT_OVER) {
        set_word(0x02E3, wait - 1);
        return wait != 1;
    }
    digit = V(0x05EE) | V(0x05EF) ? 1 : 2;      /* tens, or in the end ones */
    c->Y = digit;
    if (!(V(0x05EE) | V(0x05EF) | V(0x05F0))) {
        sound_3 = END_OF_COUNTING;
        set_word(0x02E3, 0);
        set_a(c, 0);
        return 0;
    }
    V(0x069C) = ROM(UpdateObjects_ObjOAMPosTable)[0x1D + digit];
    while (digit < 3 && --V(0x05EE + digit) >= 0x80) V(0x05EE + digit--) = 9;
    c->X = V(0x009B);
    if ((sound_reply(3) & 0x7F) != COUNTING) sound_3 = COUNTING;
    set_a(c, 1);
    return 1;
}

/* ================================================================ glue */

ROUTINE(SMB3_CountDownTimeBonus, RTL, 500)
{
    set_nz(c, (u32)count_down_bonus(c));
    return DONE;
}

ROUTINE(SMB3_BuildMeterTiles, RTS, 1864) { draw_meter(); return DONE; }
ROUTINE(SMB3_AddPendingCoins, RTS, 562) { count_coins(); return DONE; }
ROUTINE(SMB3_QueueLivesDisplay, RTS, 398) { show_lives(); return DONE; }
ROUTINE(SMB3_TickLevelTimer, RTS, 529) { count_time(); return DONE; }

ROUTINE(SMB3_AddPendingScore, RTL, 5502)
{
    count_score();
    c->X = 0xFF; c->Y = 6; c->V = 0;
    return DONE;
}

ROUTINE(SMB3_UpdateStatusBar, RTL, 15591)
{
    draw_meter();
    count_coins();
    show_lives();
    count_score();
    count_time();
    draw_status_bar();
    return DONE;
}

ROUTINE(SMB3_ClearOAMBuffer, RTL, 5506)
{
    hide_all_sprites();
    c->A = 0xFF80; c->X = 0x80; c->Y = 0; c->CF = 0;
    return DONE;
}

/* DMA channel n: from work RAM to one of the video chip's registers. */
static void send(u32 n, u32 how, u32 from, u32 count)
{
    u32 channel = 0x4300 + 16 * n;
    mem_write16(channel, how);
    mem_write16(channel + 2, from);
    mem_write(channel + 4, 0);
    mem_write16(channel + 5, count);
    mem_write(0x420B, 1u << n);
}

/* The end of the uploads in the vertical blank: colours and sprites.  Packing the sprite bits is most of its
 * work, so it is here although it drives the hardware. */
ROUTINE(SMB3_NMI_UploadPalette, RTS, 14772)
{
    Time began = c->cyc;
    int colours = V(0x1500) != 0;
    if (colours) {
        mem_write(0x2121, 0);
        send(1, 0x2200, 0x1300, 0x200);
        V(0x1500) = 0;
    }
    pack_sprite_bits();
    mem_write16(0x2102, 0);
    send(0, 0x0400, SPRITES, 0x220);
    c->cyc = began + (colours ? 4300 : 0);      /* the rest is in the routine's time */
    c->DB = (u32)V(c->S + 1) << 16;             /* PLB, PLD */
    c->D = word(c->S + 2);
    c->S += 3;
    return DONE;
}

ROUTINE(SMB3_UpdateRNG, RTL, 688)
{
    set_a(c, next_random_number());
    return DONE;
}

/* Takes most of a frame.  Then the generated code makes the circle larger or smaller: only after that time
 * may the video interrupt see which of the two tables is the new one. */
ROUTINE(SMB3_UpdateWindowHDMATable, RTL, 299707)
{
    V(0x0203) = 0x22;
    c->A = c->X = draw_circle();
    wram[c->S] = (u8)(c->DB >> 16);
    set_word(c->S - 2, c->D);
    c->S -= 3;
    c->DB = AT_SMB3_UpdateWindowHDMATable & 0xFF0000;
    c->D = 0x0200;
    c->mx = 0;
    return AT_SMB3_UpdateWindowHDMATable_CheckObjXSpeed;
}

/* ---------------------------------------------------------------- pause menu
 * The menu when the game is paused on the map (Continue, Save & Continue, Save & Quit; or two choices) is made of sprites
 * in front of a window: letters of 8x8 dots from a list in the cartridge, then five rows of nine dark squares behind them. */
#define two_choices          V(0x02E5)
#define MENU_TEXT            0x29EF15           /* a letter, $80-$FE for a gap, $FF at the end; 13 in a row */
#define MENU_TEXT_2          0x29EF64
enum { FIRST_MENU_SPRITE = 0x10, LETTERS = 0xC0, SQUARE = 0xCD, SMALL_SPRITE = 0, LARGE_SPRITE = 2 };

/* Returns the place in the list after the last sprite. */
static u32 draw_pause_menu(u32 *letters)
{
    u32 text = two_choices ? MENU_TEXT_2 : MENU_TEXT, at = FIRST_MENU_SPRITE, n = 0, x, y, v;
    u32 look = V(0x0598) ? 0x2B : 0x21;
    for (y = 0x48; ; y += 8)
        for (x = 0x58; x < 0xC0; x += 8) {
            v = rom8(text + n++);
            if (v == 0xFF) goto squares;
            if (v & 0x80) continue;
            *sprite_at(at) = (Sprite){(u8)x, (u8)y, (u8)(v + LETTERS), (u8)look};
            set_word(SPRITE_SIZES + at / 4, SMALL_SPRITE);
            at += 4;
        }
squares:
    *letters = n;
    for (y = 0x40; y <= 0x80; y += 0x10)
        for (x = 0x40; x < 0xD0; x += 0x10) {
            *sprite_at(at) = (Sprite){(u8)x, (u8)y, SQUARE, (u8)look};
            set_word(SPRITE_SIZES + at / 4, LARGE_SPRITE);
            at += 4;
        }
    return at;
}

/* The generated code goes on with the cursor and the buttons; Save & Quit never returns. */
ROUTINE(SMB3_PauseState_02, RTL, 71746)
{
    u32 letters;
    if (c->D || c->DB != (MENU_TEXT & 0xFF0000)) return GENERATED;
    c->Y = draw_pause_menu(&letters);
    c->X = letters;
    c->A = 0x0080;                              /* the last row */
    scratch(0) = 0xD0;
    scratch(1) = 0x80;
    c->CF = 1; c->Z = 0; c->N = 0; c->V = 0;
    c->mx = 2;
    stays_in_loop();
    return AT_SMB3_PauseState_02_Check02E5;
}

/* ---------------------------------------------------------------- the box that the map is seen through */
#define box_half_height word(0x0281)
#define box_half_width  word(0x0287)
/* $0283: the line; $0289, $028B: the first line of the box and the one after it; $028D: its middle */
#define BOX_EDGES 0x19200                       /* $7F:9200: left and right edge of the window for each line */
enum { BOX_ROWS = 0xE0, BOX_MIDDLE_Y = 0x60, BOX_MIDDLE_X = 0x80 };

/* The table for a box around the middle of the picture; outside it the window is closed (left edge 255, right 0).
 * Returns the overflow flag as the console's last sum leaves it. */
static u32 draw_box(Cpu *c)
{
    u32 half = box_half_height, wide = box_half_width, top = (BOX_MIDDLE_Y - half) & 0xFFFF, bottom = (top + 2 * half) & 0xFFFF;
    u32 sum = (BOX_MIDDLE_Y + half) & 0xFFFF, overflow = ((BOX_MIDDLE_Y ^ sum) & (half ^ sum)) >> 15 & 1;
    u32 left = (BOX_MIDDLE_X - wide) & 0xFFFF, right = (wide + BOX_MIDDLE_X - 1) & 0xFFFF, edges, outside = 0xFF;
    u32 a = left & 0x8000 ? 0 : left < 0x100 ? left : left < 0x200 ? 0xFF : 0, b = right < 0x100 ? right : 0xFF;
    int any = 0;
    edges = b << 8 | a;
    V(0x92) = 2;
    set_word(4, 0);
    set_word(0x0E, BOX_MIDDLE_Y);
    set_word(0x0289, top);
    set_word(0x028B, bottom);
    set_word(0x028D, BOX_MIDDLE_X);
    for (u32 row = 0; row <= BOX_ROWS; row++) {
        int inside = (top & 0x8000 || row >= top) && row < bottom;
        any |= inside;
        if (row) set_word(BOX_EDGES + 2 * (row - 1), inside ? (edges == 0xFFFF ? 0x00FF : edges) : outside);
        if (row == BOX_ROWS) {                  /* what the last line leaves behind */
            set_word(0, inside ? left : 0x100);
            set_word(2, inside ? right : 0x100);
            set_word(6, inside ? edges : 0xFFFF);
            c->Y = inside ? b : 0xFF;
        }
    }
    set_word(0x0283, BOX_ROWS + 1);
    if (any) overflow = ((BOX_MIDDLE_X ^ wide) & (BOX_MIDDLE_X ^ left)) >> 15 & 1;
    return overflow;
}

/* The generated code goes on: it makes the box smaller and sets the window registers. */
ROUTINE(SMB3_InitWindowShape, RTL, 285586)
{
    if (c->D) return GENERATED;
    wram[c->S] = (u8)(c->DB >> 16);
    c->S -= 1;
    c->DB = AT_SMB3_InitWindowShape & 0xFF0000;
    c->V = (u8)draw_box(c);
    c->A = BOX_ROWS + 1;
    c->X = (2 * (BOX_ROWS - 1)) & 0xFF;
    c->CF = 1;
    c->mx = 3;
    return AT_SMB3_InitWindowShape_Check0285;
}
