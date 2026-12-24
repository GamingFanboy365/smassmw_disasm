/* Super Mario Bros. 3: the screen follows the player, and the columns of blocks that come into view. */
#include "smb3.h"

#define scroll_x_low         V(0x0210)
#define scroll_page          V(0x0012)          /* the same as $0211 */
#define last_page            V(0x0022)
#define scrolled_x           V(0x0781)          /* by how much in this frame */
#define scrolled_y           V(0x0780)
#define screen_y             V(0x0543)          /* scroll_y as the objects see it: high byte first */
#define screen_y_page        V(0x0542)
#define scroll_y_low         V(0x0216)
#define back_scroll_x        HALF(0x0212)       /* the picture behind the level */
#define back_scroll_y        V(0x0218)
#define auto_scroll          V(0x05FC)
#define up_and_down          V(0x0424)          /* 0: only when flying or climbing, 1: always, else never */
#define LOWEST               0xEF

/* ---------------------------------------------------------------- following the player */

static void copy_scroll_y(void)
{
    screen_y = scroll_y_low;
    screen_y_page = V(0x0217);
}

static void follow_y(void)
{
    enum { UPPER_EDGE = 0x30, LOWER_EDGE = 0x79, FASTEST_UP = EUROPE ? 0xFC : 0xFD };
    u32 place = object_y_place(0) - split_word(0x0543, 0x0542), y = place & 0xFF, by;

    scratch(0) = (u8)y;
    if (!(place & 0x8000) && y >= UPPER_EDGE) {
        if (y < LOWER_EDGE) { copy_scroll_y(); return; }
        scrolled_y = (u8)(y - LOWER_EDGE);
        y = scrolled_y + scroll_y_low;
        if (y >= LOWEST) { scrolled_y = 0; y = LOWEST; }
    } else {
        by = place & 0x8000 ? FASTEST_UP : (u8)(y - UPPER_EDGE);
        scrolled_y = (u8)(by < FASTEST_UP ? FASTEST_UP : by);
        y = scrolled_y + scroll_y_low;
        if (y < 0x100) y = scrolled_y = 0;
    }
    scroll_y_low = (u8)y;
    back_scroll_y = V(0x034F) ? scroll_y_low : scroll_y_low - (scroll_y_low >> 2);
    copy_scroll_y();
}

/* The level scrolls by itself: up and down to $1A0D, and a player in the air comes along. */
static void scroll_to_given_y(void)
{
    enum { FAR = 1, SKY = 2, ALSO_SKY = 0x23 };  /* pictures behind the level */
    scrolled_y = V(0x1A0D) - scroll_y_low;
    scroll_y_low = screen_y = V(0x1A0D);
    if (V(0x0350) == FAR || (world == 5 && V(0x0350) != SKY && V(0x0350) != ALSO_SKY))
        set_word(0x0218, V(0x034F) ? scroll_y : scroll_y - (scroll_y >> 2));
    if (in_air && !climbing && !V(0x05FE)) move_object_y(0, (u32)(s8)scrolled_y);
}

static void scroll_up_and_down(void)
{
    if (up_and_down > 1) copy_scroll_y();
    else if (!up_and_down && auto_scroll) scroll_to_given_y();
    else if (up_and_down || scroll_y_low != LOWEST || flying_time || climbing) follow_y();
    else copy_scroll_y();
}

/* Keeps the player on the screen when it scrolls by itself. */
static void hold_at_edge(u32 x)
{
    player_screen_x = (u8)x;
    object_x_page(0) += (u8)(((x - player_x) & 0x80 ? -1 : 0) + (x < player_x));
    player_x = (u8)x;
    player_x_speed = player_x_speed < 0x80 ? player_x_speed & 15 : player_x_speed | 0xF0;
}

static void follow_x(void)
{
    enum { RIGHT_EDGE = 0x80, LEFT_EDGE = 0x70 };
    int right = (u8)(player_x - scroll_x_low) >= 0x80;
    u32 edge = (scroll_page << 8 | scroll_x_low) + (right ? RIGHT_EDGE : LEFT_EDGE), by, x;

    scratch(0) = (u8)(edge >> 8);
    scratch(1) = (u8)edge;
    by = (u8)(player_x - edge);
    if (right) {
        if ((s8)(object_x_page(0) - scratch(0)) < 0 || !by || by >= 0x80) return;
    } else if ((s8)(scratch(0) - object_x_page(0)) < 0 || by < 0x80)
        return;
    scrolled_x = (u8)by;
    x = scroll_x_low + by;
    scroll_x_low = (u8)x;
    if (right) {
        if (x >= 0x100) { scroll_page++; V(0x0211)++; }
        scroll_way = 0;
        if ((s8)(scroll_page - last_page) >= 0) scroll_x_low = scrolled_x = 0;
    } else {
        if (x < 0x100) { scroll_page--; V(0x0211)--; }
        scroll_way = 1;
        if (scroll_page >= 0x80) scroll_page = scroll_x_low = V(0x0211) = scrolled_x = 0;
    }
}

/* Levels that go up. */
static void follow_y_vertical(void)
{
    enum { UPPER_EDGE = 0x30, LOWER_EDGE = 0x58, FASTEST_UP = EUROPE ? 0xFC : 0xFD, FASTEST_DOWN = EUROPE ? 5 : 4 };
    u32 place, y, by, last;

    object_x_page(0) = 0;
    scratch(0) = ROM(InitPlayerScrollY_0542Table)[last_page];
    scratch(1) = ROM(InitPlayerScrollY_0543Table)[last_page];
    y = split_word(0x0543, 0x0542);
    place = (object_y_place(0) - y) & 0xFFFF;
    if (place >= 0x100 || (place >= UPPER_EDGE && place < LOWER_EDGE)) return;
    if (place < UPPER_EDGE) {
        by = (u8)(place - UPPER_EDGE);
        scrolled_y = (u8)(by < FASTEST_UP ? FASTEST_UP : by);
        scroll_way = 0;
        y = (y + scrolled_y - 0x100) & 0xFFFF;
        if (y >= 0x8000) y = scrolled_y = 0;
    } else {
        by = place - LOWER_EDGE;
        scrolled_y = (u8)(by < FASTEST_DOWN ? by : FASTEST_DOWN);
        scroll_way = 1;
        y = (y + scrolled_y) & 0xFFFF;
        last = scratch(0) << 8 | scratch(1);
        if (y >= last) { y = last; scrolled_y = 0; }
    }
    set_split_word(0x0543, 0x0542, y);
    set_word(0x0216, y);
    set_word(0x0218, y - (y >> 2));
    V(0x0013) = screen_y_page;
    if (vertical_level) V(0x0016) = 15;
}

static void follow_player(void)
{
    enum { SCROLLS_WITH_LEVEL = 0x0B, RIGHT_LIMIT = 0xE8, LEFT_LIMIT = 0x10 };
    if (vertical_level) { follow_y_vertical(); return; }
    if (!V(0x1EB8) && auto_scroll && auto_scroll < 0x80) {
        scrolled_x = V(0x1A0C) - scroll_x_low;
        scroll_x_low = V(0x1A0C);
        scroll_page = V(0x0211) = V(0x1A0A);
        back_scroll_x = (u16)(HALF(0x0210) >> 1);
        scroll_way = V(0x1A07);
        scroll_up_and_down();
        return;
    }
    if (!V(0x1EB8)) follow_x();
    if (V(0x02BF) == SCROLLS_WITH_LEVEL) set_word(0x0353, word(0x0353) + (u32)(s8)scrolled_x);
    back_scroll_x = (u16)(HALF(0x0210) >> 1);
    if (!holds_wand) {
        if (player_x_speed < 0x80) { if (player_screen_x >= RIGHT_LIMIT) hold_at_edge(RIGHT_LIMIT); }
        else if (player_screen_x < LEFT_LIMIT + 1) hold_at_edge(LEFT_LIMIT);
    }
    scroll_up_and_down();
}

/* A level that scrolls by itself, with the part that moves: whoever stands in it moves along. */
static void move_with_scrolling(void)
{
    int second = V(0x1A13) & 1;
    u32 by, page = 0;
    V(0x05FE) = V(0x05FF);
    if (!V(0x05FE) || time_stopped) return;

    if (second) scrolled_x--;
    by = V(0x3952) = scrolled_x;
    scrolled_x = (u8)second;
    move_object_x(0, by);

    if (second) scrolled_y++;
    by = V(0x3953) = scrolled_y;
    scrolled_y = second ? 0xFF : 0;
    if (in_air) {
        by = (u8)(by + scrolled_y);
        if (by == 0xFF) page = 0xFF00;
    }
    move_object_y(0, page | by);
}

static void shake_screen(void)
{
    u32 by = 0;
    if (V(0x1CF3)) {
        by = ROM(UpdateScreenShake_Table)[(V(0x1CF3) & 3) | (scroll_y_low >= 0x80 ? 4 : 0)];
        V(0x1CF3)--;
        screen_y += (u8)by;
    }
    V(0x1CF2) = (u8)by;
}

/* ---------------------------------------------------------------- columns of tiles */

enum { ROWS = 27, TILES_OF_BLOCK = 8 };
#define left_column          V(0x0024)          /* the blocks at the edges of the screen */
#define right_column         V(0x0023)
#define drawn_column(way)    V(0x0026 + (way))  /* the last one that was sent, in pixels */
#define column_waits         V(0x0707)

/* Two tiles for each of the 27 blocks: the left or the right half.  `at`: the first block in the map. */
static void collect_column(u8 *to, u32 map, u32 at, const u8 *tiles, int right, int two_sets)
{
    for (u32 row = 0; row < ROWS; row++, at += 16, to += 4) {
        const u8 *t = tiles + wram[map + at] * TILES_OF_BLOCK + (right ? 4 : 0);
        if (two_sets && wram[map + SECOND_MAP + at]) t += 256 * TILES_OF_BLOCK;
        to[0] = t[0]; to[1] = t[1]; to[2] = t[2]; to[3] = t[3];
    }
    set_word(0, 0xFFFF);
    set_word(9, at);
}

static void build_scroll_column(void)
{
    u32 way = scroll_way, column = V(0x0023 + way), low = scroll_x_low & 15, right;

    V(0x12000) = 0xFF;
    right = V(0xC2) = drawn_column(way) >> 3 & 1;
    if (way ? low < 12 : low >= 4) column_waits = 1;
    scratch(6) = ROM(Map16PtrLo)[2 * tileset];
    scratch(7) = ROM(BuildScrollColumn_Temp07Table)[2 * tileset];
    scratch(8) = ROM(Map16PtrBank)[tileset];
    set_word(0x0D, rom_word(ROM(BuildScrollColumn_Temp0DTable), column >> 4));
    scratch(0x0F) = 0x7E;
    collect_column(&wram[0x0382], word(0x0D), column & 15, in_rom((u32)scratch(8) << 16 | word(6)), (int)right, 1);
    V(0x0381) = (u8)((column & 15) << 1 | right);
    V(0x0380) = column & 16 ? 4 : 0;
}

/* Returns 1 if a new column was built. */
static int next_column(void)
{
    u32 way = scroll_way, at = scroll_x_low & 0xF8, low = scroll_x_low & 7;
    if (at == drawn_column(way) || (!V(0x0612) && (way ? low >= 5 : low < 2))) return 0;
    drawn_column(way) = (u8)at;
    drawn_column(way ^ 1) = 0xFF;
    build_scroll_column();
    return 1;
}

/* A column of the picture behind the level. */
static void build_back_column(void)
{
    u32 kind = V(0x0350), column = V(0x024B), right = V(0x0249) >> 3 & 1, map;
    const u8 *tiles = ROM(DrawInitialBGColumns_Dec0612_2) + 9;

    V(0xC2) = (u8)right;
    kind = (u8)(kind * 3);
    scratch(6) = tiles[kind];
    scratch(7) = tiles[kind + 1];
    scratch(8) = tiles[kind + 2];
    map = (u16)(0x1B0 * (u8)((((column >> 4) + 1) & 15) - 1));
    set_word(0x0D, map);
    scratch(0x0F) = 0x7F;
    collect_column(&wram[0x12002], 0x10000 + map, column & 15, in_rom((u32)scratch(8) << 16 | word(6)), (int)right, 0);
    V(0x12001) = (u8)((column & 15) << 1 | right);
    V(0x12000) = column & 16 ? 0x14 : 0x10;
    if (V(0x0350) == 2 || V(0x0350) == 0x23) set_word(0x12000, word(0x12000) + 0x40);
}

/* ================================================================ glue */

ROUTINE(SMB3_UpdateScrollFromPlayer, RTL, 0) { follow_player(); return DONE; }
ROUTINE(SMB3_SetVScrollFrom1A0D, RTL, 0) { scroll_to_given_y(); return DONE; }
ROUTINE(SMB3_ApplyScrollDeltaToPlayer, RTL, 0) { move_with_scrolling(); return DONE; }
ROUTINE(SMB3_UpdateScreenShake, RTS, 0) { shake_screen(); return DONE; }

/* A: pages, $B7: pixels */
ROUTINE(SMB3_SetTileColumnsFromScroll, RTL, 0)
{
    u32 at;
    c->Y = vertical_level;
    if (!vertical_level) {
        V(0xB7) = left_column = (u8)((reg_a(c) << 8 | V(0xB7)) >> 4);
        right_column = left_column + 16;
    } else {
        at = V(0xB7);
        if (at) {
            at = V(0xB7) = (u8)(at - 16);
            if (at >= 0xF0) { V(0xB7) -= 17; at = (u8)(at - 1); }
        }
        right_column = (u8)at;
        at += 0xE0;
        left_column = (u8)(at + (at >> 8));
    }
    return DONE;
}

ROUTINE(SMB3_BuildScrollColumn, RTS, 0)
{
    build_scroll_column();
    c->A = 0x0100;
    c->X = scroll_way;
    return DONE;
}

ROUTINE(SMB3_UpdateScrollTiles, RTL, 0)
{
    if (vertical_level) return GENERATED;
    c->X = scroll_way;
    if (next_column()) c->A = 0x0100;
    return DONE;
}

ROUTINE(SMB3_BuildBGColumn, RTL, 0) { build_back_column(); return DONE; }
