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
#define circle_done          V(0x1050)
#define circle_step          V(0x028B)
#define background_kind      V(0x02BF)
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

/* Which layers the window cuts.  Returns the layers that are shown. */
static u32 window_layers(void)
{
    u32 k = background_kind, layers = k == 2 ? 0x15 : k >= 9 && k <= 12 ? 0x11 : 0x17;
    if (k == 1 || k == 2 || k == 7) V(0x0209) = 0x13;
    if (k >= 9 && k <= 12) V(0x0209) = 0x06;
    V(0x0208) = V(0x020A) = (u8)layers;
    V(0x020B) = 0x17;
    V(0x0293) = circle_step & 1 ? 0x40 : 0x80;
    circle_step++;
    return layers;
}

/* Fully open: no window any more. */
static void remove_window(void)
{
    u32 k = background_kind;
    circle_done = 0x38;
    V(0x0285) = circle_action = V(0x0293) = 0;
    V(0x0200) = V(0x0201) = V(0x0202) = V(0x020A) = 0;
    V(0x0203) = 2;
    V(0x0208) = k == 1 || k == 5 || k == 6 ? 0x17 : (k >= 9 && k <= 12) || k == 15 ? 0x11 : k == 3 || k == 4 ? 0x13 : 0x15;
    if (k != 3 && k != 4) V(0x028C) = 0;
}

/* One step of the round window that opens and closes around the player. */
static u32 change_circle(u32 last_place)
{
    u32 size = circle_size;
    if (circle_action == 5) {
        circle_size = (u8)(size + 10);
        if (circle_size < 0x20) return window_layers();
        circle_size = 0x20;
        circle_done = 0xFF;
        return last_place;
    }
    if (circle_action == 1 || circle_action == 4) {
        circle_size = (u8)(size - 6);
        if (size < 6) circle_done = 0xFF;
        return window_layers();
    }
    circle_size = (u8)(size + 8);
    if (size + 8 < 0x100) return window_layers();
    remove_window();
    return background_kind;
}

/* ================================================================ glue */

ROUTINE(SMB3_BuildMeterTiles, RTS, 1862) { draw_meter(); return DONE; }
ROUTINE(SMB3_AddPendingCoins, RTS, 562) { count_coins(); return DONE; }
ROUTINE(SMB3_QueueLivesDisplay, RTS, 398) { show_lives(); return DONE; }
ROUTINE(SMB3_TickLevelTimer, RTS, 520) { count_time(); return DONE; }

ROUTINE(SMB3_AddPendingScore, RTL, 5472)
{
    count_score();
    c->X = 0xFF; c->Y = 6; c->V = 0;
    return DONE;
}

ROUTINE(SMB3_UpdateStatusBar, RTL, 15494)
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
ROUTINE(SMB3_NMI_UploadPalette, RTS, 14578)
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

ROUTINE(SMB3_UpdateWindowHDMATable, RTL, 302149)
{
    u32 last = draw_circle();
    V(0x0203) = 0x22;
    c->X = change_circle(last & 0xFF);
    c->A = last;
    return DONE;
}
