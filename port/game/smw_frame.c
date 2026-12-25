/* Super Mario World: what every frame of a level needs besides objects: status bar, moving tiles, sprite sizes. */
#include "smw.h"

#if EUROPE                                      /* tables without a name of their own */
#define PLACES               cart_table(0x30904B)
#define STAR_DIGITS          cart_table(0x308E57)
#define LUIGI                cart_table(0x308E46)
#define ITEM_TILES           cart_table(0x308E4A)
#define ITEM_STAR_LOOKS      cart_table(0x308E4F)
#define ITEM_LOOKS           cart_table(0x308E52)
enum { SECOND = 0x22 };                         /* frames of the game's seconds, minus one */
#else
#define PLACES               cart_table(0x308FDE)
#define STAR_DIGITS          cart_table(0x308DEA)
#define LUIGI                cart_table(0x308DD9)
#define ITEM_TILES           cart_table(0x308DDD)
#define ITEM_STAR_LOOKS      cart_table(0x308DE2)
#define ITEM_LOOKS           cart_table(0x308DE5)
enum { SECOND = 0x28 };
#endif

/* The status bar's tiles: $0EF9 the upper row, $0F15 the lower one; digits are their own tiles. */
enum { SPACE = 0xFC, NAME = 0x0EF9, BONUS_STARS = 0x0EFF, STARS_TOP = 0x0F03, COINS = 0x0F13, LIVES = 0x0F16,
       STARS_BOTTOM = 0x0F1E, TIME = 0x0F25, SCORE = 0x0F29 };
#define timer(k)             V(0x0F31 + (k))    /* three digits */
#define score(player)        (0x0F34 + 3 * (player))
#define coins                V(0x0DBF)
#define lives                V(0x0DBE)          /* minus one */
#define luigi                V(0x0DB3)
#define bonus_stars          V(0x0F48 + luigi)
#define item_in_box          V(0x0DC2)

/* A number as digits, from the place `first` (0: hundred thousands ... 5: ones) on.  Scratch $04-$07 are left as if ones were
 * tried once more. */
static void show_number(u32 to, u32 value, u32 first)
{
    for (u32 k = first; k < 6; k++) {
        u32 place = rom_word(PLACES, 4 * k) << 16 | rom_word(PLACES, 4 * k + 2), digit = 0;
        while (value >= place) { value -= place; digit++; }
        V(to++) = (u8)digit;
    }
    set_word(0x00, 0);
    set_word(0x02, 0);
    set_word(0x06, 0xffff);
}

static void show_score(u32 player)
{
    u32 k;
    show_number(SCORE, word(score(player)) | (u32)V(score(player) + 2) << 16, 0);
    set_word(0x04, 0xffff);
    for (k = 0; k < 6 && !V(SCORE + k); k++) V(SCORE + k) = SPACE;
}

/* Two digits, a space instead of a first zero. */
static void show_two(u32 to, u32 value)
{
    V(to) = value >= 10 ? (u8)(value / 10) : SPACE;
    V(to + 1) = (u8)(value % 10);
}

static void count_time(void)
{
    int k;
    if (V(0x1493) | frozen || arena == 0xC1) return;
    if (!(--V(0x0F30) & 0x80)) return;
    V(0x0F30) = SECOND;
    if (!(timer(0) | timer(1) | timer(2))) return;
    for (k = 2; k >= 0; k--) {
        if (!(--timer(k) & 0x80)) break;
        timer(k) = 9;
    }
    if (!timer(0) && (timer(1) & timer(2)) == 9) sound_1 = 0xFF;        /* hurry up */
    if (!(timer(0) | timer(1) | timer(2))) call_far(&cpu, AT_SMW_KillPlayer);
}

/* The item in the box, as the first sprite; at Bowser's it is number 0 of the list too. */
static void draw_item(void)
{
    u32 k = 0xE0, item = item_in_box, look;
    if (arena & 0x40) {
        k = 0;
        if (arena != 0xC1) V(0x0201) = OFF_SCREEN_Y;
    }
    scratch(1) = (u8)k;
    if (!item) return;
    look = item == 3 ? ITEM_STAR_LOOKS[frame >> 1 & 3] : ITEM_LOOKS[item];
    scratch(0) = (u8)look;
    V(0x0200 + k) = 0x78;
    V(0x0201 + k) = 0x0F;
    V(0x0202 + k) = ITEM_TILES[item];
    V(0x0203 + k) = 0x30 | (u8)look;
    V(0x0420 + (k >> 2)) = 2;
}

static void update_status_bar(void)
{
    u32 k, stars;
    count_time();
    memcpy(&V(TIME), &timer(0), 3);
    for (k = 0; k < 2 && !timer(k); k++) V(TIME + k) = SPACE;

    for (k = 0; k < 2; k++)
        if ((word(score(k)) | (u32)V(score(k) + 2) << 16) >= 999999) {
            set_word(score(k), 999999 & 0xffff);
            V(score(k) + 2) = 999999 >> 16;
        }
    show_score(0);
    if (luigi) show_score(1);

    if (V(0x13CC)) {                                            /* coins still to be counted */
        V(0x13CC)--;
        if (++coins >= 100) { V(0x18E4)++; coins -= 100; }
    }
    if (!(lives & 0x80) && lives > 98) lives = 98;
    show_two(LIVES, (lives + 1) & 0xff);
    if (bonus_stars >= 100) { V(0x1425) = 0xFF; bonus_stars -= 100; }
    show_two(COINS, coins);

    /* Bonus stars in large digits. */
    stars = bonus_stars;
    show_number(STARS_BOTTOM, stars, 4);
    k = 0;
    if (!V(STARS_BOTTOM)) { V(STARS_BOTTOM) = V(STARS_TOP) = SPACE; k = 1; }
    for (; k < 2; k++) {
        const u8 *digit = STAR_DIGITS + (2 * V(STARS_BOTTOM + k) & 0xff);
        V(STARS_TOP + k) = digit[0];
        V(STARS_BOTTOM + k) = digit[1];
    }
    draw_item();
    if (luigi) memcpy(&V(NAME), LUIGI, 5);
    stars = V(0x1422) < 5 ? V(0x1422) : 0;                      /* Yoshi coins */
    for (k = 0; k < 4; k++) V(BONUS_STARS + k) = k < stars ? 0x2E : SPACE;
    scratch(0) = (u8)(stars - 5);
}

/* Sizes and ninth bits, four sprites in a byte as the video chip wants them. */
static void pack_sizes(void)
{
    for (u32 k = 0; k < 32; k++) {
        const u8 *four = &V(0x0420 + 4 * k);
        V(0x0400 + k) = (u8)(four[0] | four[1] << 2 | four[2] << 4 | four[3] << 6);
    }
}

/* Coins, water, switches ...: which pictures SMW_UploadAnimatedTiles copies this frame, three of 24 kinds. */
static void choose_moving_tiles(void)
{
    const u8 *use = TABLE(UpdateAnimatedTiles_Index), *what = TABLE(UpdateAnimatedTiles_Index_3);
    u32 step = V(0x14) & 7, first = step * 3, picture = V(0x14) >> 2 & 6, kind;
    set_word(0x0D80, rom_word(TABLE(UpdateAnimatedTiles_0D80Table), 2 * first));
    set_word(0x0D7E, rom_word(TABLE(UpdateAnimatedTiles_0D7ETable), 2 * first));
    set_word(0x0D7C, rom_word(TABLE(UpdateAnimatedTiles_0D7CTable), 2 * first));
    set_word(0x00, picture);
    for (u32 k = 0; k < 3; k++) {
        kind = first + k;
        if (use[kind] == 1) {                                   /* depends on a P-switch */
            if (V(0x14AD + TABLE(UpdateAnimatedTiles_Index_2)[kind])) kind += 0x26;
        } else if (use[kind])
            kind = (kind + what[tileset]) & 0xff;
        set_word(0x0D7A - 2 * k, rom_word(TABLE(UpdateAnimatedTiles_Table), 8 * kind + picture));
    }
}

/* ================================================================ glue */
ROUTINE(SMW_UpdateStatusBar, RTS, 8940) { update_status_bar(); return DONE; }
ROUTINE(SMW_PackOAMSizeBits, RTS, 9364) { pack_sizes(); c->Y = 0xFE; return DONE; }
ROUTINE(SMW_UpdateAnimatedTiles, RTL, 2370) { choose_moving_tiles(); return DONE; }

/* ---------------------------------------------------------------- the enemies at the end */

/* The sprites of one of the pages with the enemies and their names, from the last sprite down.  The list has x, y, tile and attributes of each and
 * ends with x = $FF.  Bit 5 of the attributes chooses which of the two scroll positions moves it, bit 4 is its size. */
static u32 draw_cast_page(void)
{
    enum { FRONT = 0x001A, BACK = 0x1462, POSITIONS = 0x0200, SIZES = 0x0420, SPRITES_NUM = 128, WATER = 5, END = 0xFF };
    u32 page = V(0x1DE9), n = SPRITES_NUM, priority = page == WATER ? 0x30 : 0x20, time = 316 + (page == WATER ? 16 : 6);
    const u8 *from = TABLE(EndingOAMLists) + rom_word(TABLE(EndingOAMListOffsets), page * 2);
    u32 scroll;
    scratch(0x00) = (u8)priority;
    for (;; from += 4) {
        u32 kind = from[3];
        scroll = word(kind & 0x20 ? BACK : FRONT);
        time += 270 + (kind & 0x20 ? 40 : 6);
        if (from[0] == END) break;
        u32 x = from[0] - scroll;
        u8 *to = wram + POSITIONS + 4 * --n;
        to[0] = (u8)x;
        to[1] = from[1];
        to[2] = from[2];
        to[3] = (u8)((kind & 0xCF) | priority);
        V(SIZES + n) = (u8)((x >> 8 & 1) | (kind >> 3 & 2));
        time += 852;
    }
    set_word(0x01, (n - 1) & 0xff);
    set_word(0x03, scroll);
    return time + 6 + 64;
}
ROUTINE(SMW_DrawCreditsPageSprites, RTS, 0)
{
    spend_time(c, draw_cast_page());
    c->A = 0xFF;                                /* A's high byte is 0 */
    c->mx = 3;
    return DONE;
}
