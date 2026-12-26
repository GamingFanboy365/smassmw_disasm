/* The GBA shows 160 of the console's 224 rows and 240 of its 256 columns, in full size.
 * In play the view follows the player up and down, and the status bar stays at the top edge. */
#include "video.h"

#define V(a) wram[a]
extern const u32 rom_is_pal;            /* the European game */
View view = {.top = 32, .left = 8};

/* The titles and the game selection are shown whole.  Each list has the first row, and then those that are left out: most of the
 * empty ones and those that are missed least, being most like the one above.  Small text keeps all of its rows.
 * tools/port/pick_rows.py has made them. */
static const u8 MAIN_TITLE[] = {
    14, 20, 25, 30, 40, 51, 59, 73, 74, 75, 76, 77, 78, 79, 80, 81, 82, 83, 84, 85, 86, 87, 88, 89, 90, 91, 92, 93, 94, 95,
    96, 100, 104, 108, 116, 128, 134, 139, 149, 153, 165, 170, 184, 190, 199, 0};
static const u8 SELECT[] = {
    14, 19, 21, 25, 33, 34, 35, 36, 37, 41, 46, 51, 55, 56, 57, 58, 59, 60, 61, 62, 69, 72, 77, 82, 88, 91, 99, 103, 106,
    110, 118, 123, 128, 131, 136, 142, 148, 153, 156, 162, 167, 171, 179, 184, 185, 217, 218, 0};
static const u8 SMB1_TITLE[] = {
    36, 43, 46, 53, 60, 68, 77, 83, 90, 93, 104, 110, 115, 121, 130, 161, 164, 177, 181, 186, 0};
static const u8 SMBLL_TITLE[] = {
    36, 42, 46, 55, 63, 68, 78, 81, 89, 93, 104, 110, 116, 122, 130, 161, 164, 177, 181, 186, 0};
/* The text of these two, a row of tiles further down than on the console, away from the logo.  The year is made of sprites
 * (view.year), just below the logo; its tiles go where they are out of sight. */
static const Move SMB1_TEXT[] = {
    {.row = 16, .column = 8, .to_row = 2, .to_column = 8, .width = 20, .height = 1},                            /* the year */
    {.row = 18, .column = 9, .to_row = 19, .to_column = 9, .width = 16, .height = 1},                           /* what to choose, with the mark */
    {.row = 20, .column = 9, .to_row = 21, .to_column = 9, .width = 16, .height = 1},
    {.row = 23, .column = 11, .to_row = 24, .to_column = 11, .width = 12, .height = 1},                         /* the most points */
    {.height = 0}};
static const Move SMBLL_TEXT[] = {              /* next to the castle and a tree */
    {.row = 16, .column = 10, .to_row = 2, .to_column = 10, .width = 19, .height = 1, .from_right = 1},
    {.row = 18, .column = 12, .to_row = 19, .to_column = 12, .width = 12, .height = 1, .from_right = 1},
    {.row = 20, .column = 12, .to_row = 21, .to_column = 12, .width = 12, .height = 1, .from_right = 1},
    {.row = 23, .column = 11, .to_row = 24, .to_column = 11, .width = 4, .height = 1, .from_right = 1},
    {.row = 23, .column = 16, .to_row = 24, .to_column = 16, .width = 6, .height = 1},
    {.height = 0}};
/* "GAME OVER" with its menu and the logo, all with some room above and below.  For one of two players it begins with a name. */
static const u8 SMB1_OVER[] = {63, 0}, SMBLL_OVER[] = {55, 145, 146, 147, 148, 149, 150, 151, 152, 0};
static const u8 ONE_IS_OVER[] = {43, 88, 89, 90, 91, 92, 93, 94, 95, 145, 146, 147, 148, 149, 150, 151, 152, 0};
/* "TIME UP" gets some distance to the name above it. */
static const Move NAME_TIME_UP[] = {
    {.row = 13, .column = 12, .to_row = 14, .to_column = 12, .width = 8, .height = 2},
    {.height = 0}};
static const u8 SMB2_TITLE[] = {
    10, 12, 14, 16, 20, 28, 30, 33, 36, 43, 45, 50, 57, 64, 66, 68, 70, 76, 83, 86, 89, 95, 97, 100, 102, 108, 113, 115,
    121, 127, 129, 134, 138, 144, 147, 150, 153, 160, 163, 166, 169, 184, 187, 191, 196, 200, 204, 211, 216, 0};
static const u8 SMB2_PLAYERS[] = {     /* without the borders above and below */
    15, 17, 21, 23, 27, 30, 34, 41, 43, 47, 50, 54, 56, 60, 63, 69, 71, 74, 88, 92, 104, 108, 111, 132, 134, 136, 142,
    177, 180, 183, 188, 199, 204, 0};
/* The picture before each world: all of it in the middle of the screen, without the game's logo below. */
static const u8 SMB2_CARD[] = {
    23, 175, 176, 177, 178, 179, 180, 181, 182, 183, 184, 185, 186, 187, 188, 189, 190, 191, 192, 193, 194, 195, 196, 197,
    198, 199, 200, 201, 202, 203, 204, 205, 206, 207, 208, 209, 210, 211, 212, 213, 214, 0};
static const u8 SMB2_BONUS[] = {
    14, 16, 18, 20, 23, 25, 27, 29, 31, 33, 35, 37, 73, 75, 77, 79, 92, 114, 127, 129, 131, 133, 135, 153, 155, 167, 169,
    171, 183, 185, 187, 189, 191, 193, 196, 198, 200, 204, 207, 209, 211, 213, 215, 0};
/* These two leave out only rows that look like the one before.  When the game is over, the parts of the picture change places for that. */
static const u8 SMB2_WARP[] = {
    15, 68, 71, 72, 73, 74, 75, 76, 77, 78, 79, 80, 81, 82, 83, 84, 85, 86, 87, 88, 89, 90, 91, 92, 93, 94, 95, 152, 153,
    154, 155, 156, 157, 158, 159, 160, 161, 162, 163, 164, 165, 166, 0};
static const u8 SMB2_GAME_OVER[] = {
    15, 87, 88, 89, 90, 91, 92, 93, 94, 95, 96, 97, 98, 99, 100, 101, 102, 143, 144, 145, 146, 147, 148, 149, 150, 151,
    152, 153, 154, 155, 156, 157, 158, 159, 160, 161, 162, 163, 164, 165, 166, 0};
static const Move GAME_OVER[] = {
    {.row = 32 + 4, .column = 13, .to_row = 32 + 4, .to_column = 19, .width = 6, .height = 7, .mirror = 1},     /* Birdo */
    {.row = 32 + 12, .column = 10, .to_row = 32 + 6, .to_column = 7, .width = 12, .height = 4},                 /* "Game over" */
    {.row = 32 + 17, .column = 10, .to_row = 32 + 14, .to_column = 8, .width = 15, .height = 1},               /* what to choose */
    {.row = 32 + 19, .column = 10, .to_row = 32 + 16, .to_column = 8, .width = 15, .height = 1},
    {.row = 32 + 21, .column = 10, .to_row = 32 + 21, .to_column = 8, .width = 15, .height = 1},
    {.height = 0}};
static const u8 SMB3_TITLE[] = {               /* the three choices and the copyright line keep all rows; it is in the middle of the floor */
    20, 33, 40, 52, 57, 65, 73, 81, 97, 101, 105, 113, 118, 122, 126, 133, 137, 140, 152, 154, 156, 168, 170, 172, 184, 186,
    188, 193, 194, 195, 196, 0};
/* The logo is 8 rows further up than on the console, away from the choices.  The curtain above it is left out. */
#define SMB3_LOGO(height_of_3) { \
    {.row = 24, .column = 0, .to_row = 0, .to_column = 0, .width = 32, .height = 4, .all = 1},          /* empty */ \
    {.row = 4, .column = 10, .to_row = 3, .to_column = 10, .width = 12, .height = 4},                   /* "Super" */ \
    {.row = 6, .column = 2, .to_row = 5, .to_column = 2, .width = 4, .height = 2},                      /* a cloud */ \
    {.row = 8, .column = 4, .to_row = 7, .to_column = 4, .width = 24, .height = 5},                     /* "Mario Bros." */ \
    {.row = 8, .column = 28, .to_row = 7, .to_column = 28, .width = 1, .height = 1, .from_right = 1},   /* half of "TM" */ \
    {.row = 13, .column = 14, .to_row = 12, .to_column = 14, .width = 6, .height = height_of_3}, \
    {.height = 0}}
static const Move SMB3_LOGO_ALONE[] = SMB3_LOGO(6), SMB3_LOGO_AND_CHOICES[] = SMB3_LOGO(5);     /* the first choice is where the shadow of the "3" ends */
/* Only for BG3: the logo, the text and the wooden frame.  The demo behind them is shown as it is. */
static const u8 SMW_TITLE[] = {
    10, 18, 25, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 66, 68, 107, 110, 113, 116, 119, 122, 125, 151, 153, 156, 158,
    160, 164, 168, 170, 172, 182, 183, 185, 186, 188, 189, 201, 202, 203, 204, 205, 206, 0};
/* The copyright is eight rows further down here. */
static const u8 SMW_TITLE_EUR[] = {
    10, 18, 25, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 66, 68, 107, 110, 113, 116, 119, 122, 125, 151, 153, 156, 158,
    160, 164, 168, 170, 172, 182, 183, 184, 186, 187, 188, 190, 191, 192, 194, 195, 196, 209, 210, 212, 213, 0};

static u8 rows[ROWS] __attribute__((section(".ewram")));

#define RARE __attribute__((section(".ewram")))
u8 row_place[256] RARE;

/* The window with the files, in the middle of the screen and with all of its rows: as change_window() leaves it. */
static const u8 SHORT_WINDOW[] = {
    14, 19, 21, 25, 33, 34, 35, 36, 37, 41, 46, 51, 55, 56, 157, 158, 159, 160, 161, 162, 163, 164, 165, 166, 167, 168, 169, 170,
    171, 172, 173, 174, 175, 176, 177, 178, 179, 180, 181, 182, 183, 184, 0};

/* From one list on the way to another: `part` of 16 steps. */
static void show_rows(const u8 *list, const u8 *next, int part)
{
    static const u8 *was, *was_next;
    static int was_part;
    view.top = 0;
    view.rows = rows;
    if (list == was && next == was_next && part == was_part) return;
    was = list;
    was_next = next;
    was_part = part;
    rows_made++;
    for (int y = 0, row = *list++; y < ROWS; row++) if (row == *list) list++; else rows[y++] = (u8)row;
    if (part) for (int y = 0, row = *next++; y < ROWS; row++)
        if (row == *next) next++;
        else { rows[y] = (u8)((rows[y] * (16 - part) + row * part) >> 4); y++; }
    for (int row = 0, y = 0; row < 256; row++) {
        while (y < ROWS && rows[y] < row) y++;
        row_place[row] = (u8)y;
    }
}
static void show_whole(const u8 *list) { show_rows(list, list, 0); }

/* The pause menu.  On the console it is above the middle; here it is in the middle of the screen, and what is behind it stays where it
 * was.  `first`: its first sprites, by the tile and place of one of them; top to right: its edges on the console. */
static int show_box(u32 one, int x, int y, u32 tile, int first, int top, int bottom, int left, int right)
{
    const u8 *o = &ppu.oam[one * 4];
    if (o[0] != x || o[1] != y || o[2] != tile) return 0;
    view.box = 1;
    view.box_first = first;
    view.box_num = 128 - first;
    view.box_top = top;
    view.box_bottom = bottom;
    view.box_up = (top + bottom + 1 - ROWS) / 2;
    view.box_right = (256 - (left + right + 1)) / 2;
    return 1;
}
/* Super Mario World's boxes have text in BG3, and at most the first `sprites` ones. */
static void show_text(int top, int bottom, int sprites)
{
    view.box = view.box_text = 1;
    view.box_num = sprites;
    view.box_top = top;
    view.box_bottom = bottom;
    view.box_up = (top + bottom + 1 - ROWS) / 2;
}

/* A text at the top of its box, `by` rows further down: that gets it to the middle.  BG3 has it from row `first` of the map on. */
static void lower_text(int first, int lines, int by)
{
    view.text_bg = 2;
    view.text_from = (u8)(first * 8);
    view.text_rows_num = (u8)(lines * 8);
    view.text_down = (u8)by;
}

/* Super Mario World's messages have up to eight lines, all of which are written at once: the shorter ones get to the middle, too. */
static void centre_message(void)
{
    enum { FIRST = 6, COLUMN = 7, WIDTH = 18, LINES = 8, EMPTY = 0x391F, TEXT_AT = 49 };   /* its row on the screen, see show_text() */
    const u16 *map = (const u16 *)(vram + ((frame_reg[9] & 0xfcu) << 9)) + FIRST * 32 + COLUMN;
    int lines = LINES;
    for (; lines; lines--) {
        const u16 *line = map + (lines - 1) * 32;
        int k = 0;
        while (k < WIDTH && line[k] == EMPTY) k++;
        if (k < WIDTH) break;
    }
    if (!lines || lines == LINES) return;
    view.text_bg = 2;
    view.text_from = (u8)(view.top + TEXT_AT);
    view.text_rows_num = (u8)(lines * 8);
    view.text_down = (u8)((LINES - lines) * 4);
}

/* In Super Mario Bros., The Lost Levels and Super Mario Bros. 3 it is the same box, and has all sprites.  The second one is the first letter. */
static int common_box(int right)
{
    enum { LETTER_C = 0xd4 };
    return show_box(4, 0x58, 0x50, LETTER_C, 0, 66, 135, 68, right) || show_box(4, 0x54, 0x50, LETTER_C, 0, 66, 135, 68, right)
        || show_box(4, 0x68, 0x50, LETTER_C, 0, 66, 135, 68, right);
}

/* The logo, the title and the game selection. */
static void view_menus(void)
{
    enum { TITLE, INIT_SELECT, SELECT_GAME, COIN = 39 };
    static int open;                        /* how far the window with the files is open */
    int state = V(0xE0), step = V(0xE1);

    if (state == TITLE) {
        if (step < 4) view.top = COIN;
        else show_whole(MAIN_TITLE);          /* it is faded in in step 4 */
        return;
    }
    if (state == INIT_SELECT || !step) open = 0;
    else if (V(0x021A) || V(0x0220)) open += open < 16;
    else if (state == SELECT_GAME) open -= open > 0;
    show_rows(SELECT, SHORT_WINDOW, open);
    view.left = 8 - open / 4;               /* the window is in the middle of columns 40 to 207 */
}

static int dark;                        /* the last picture was black, so the view may jump */

/* Looking up and down, as in Super Mario Bros. Deluxe: if the player stands still and only up or down is held, the view glides
 * until just the player's head is left at the other edge, or to the end of the console's picture.  It goes back when the button is let go or the
 * player moves.  It only starts after a moment, so that it doesn't move with each duck, door or pipe.  `want` is where the view
 * would be otherwise; `stands`: the player stands on something and isn't moving to a side; so many rows from `head` on stay visible. */
enum { HEAD = 14 };
static u8 stands RARE;                  /* that, for the next follow() */
static int look(int want, int head, int highest, int lowest)
{
    enum { UP = 0x800, DOWN = 0x400, OTHERS = 0xC380, DELAY = 20, SPEED = 2, TOP = 40 };
    static u8 waited RARE;
    static s16 last_head RARE;
    u32 way = pad_held & (UP | DOWN);
    int same = head == last_head, to;
    last_head = (s16)head;
    if (dark || !stands || !same || pad_held & OTHERS || (way != UP && way != DOWN)) { waited = 0; return want; }
    if (waited < DELAY) { waited++; return want; }
    to = way == UP ? head - (ROWS - view.low_rows - stands) : head - TOP;
    if (to < highest) to = highest;
    if (to > lowest) to = lowest;
    if (way == UP ? to >= view.top : to <= view.top) return view.top;
    to = way == UP ? view.top - SPEED < to ? to : view.top - SPEED : view.top + SPEED > to ? to : view.top + SPEED;
    return to;
}

/* Super Mario Bros. and The Lost Levels. */
static void show_title(const u8 *title)
{
    show_whole(title);
    if (V(0x071A)) return;                  /* a screen further on in the demo, the level is there */
    view.move = title == SMB1_TITLE ? SMB1_TEXT : SMBLL_TEXT;
    view.year = 80;
}

/* These two follow each other, so the logo is in the same place. */
static void show_game_over(void)
{
    show_whole(V(0x077A) ? ONE_IS_OVER : wram[0x1ff00] == 2 ? SMB1_OVER : SMBLL_OVER);      /* 077A: two players */
    view.left = 4;
}
/* The text is in the middle of the black space above the logo. */
static void show_time_up(void)
{
    int two = V(0x077A);
    view.top = two ? 59 : 63;
    view.left = 4;
    if (two) {
        view.move = NAME_TIME_UP;
        view.move_bg = 1;
    }
    view.text_bg = 1;
    view.text_from = two ? 87 : 103;
    view.text_rows_num = two ? 40 : 16;
    view.text_down = two ? 3 : 1;
}

/* Whether BG2's map has "GAME OVER" already: "TIME UP" is further down. */
static int over_is_there(void)
{
    enum { MAP = 0x1000, ROW = 9, COLUMN = 13 };
    const u16 *map = (const u16 *)(vram + MAP);
    return map[ROW * 32 + COLUMN] != map[COLUMN];
}

static void view_smb1(void)
{
    enum { TITLE, PLAY, CASTLE_END, GAME_OVER, RUNS = 3, HIGHEST = 16, LOWEST = 64 };
    enum { BAR_ROW = 14, BAR_ROWS = 16, HEAD_HIGH = 32, HEAD_LOW = 48, SPEED = 4 };
    static int fresh, kind, waited;
    static const u8 *last_title = SMB1_TITLE;
    int mode = V(0x0770), step = V(0x0772), want = view.top;
    int time_up = step == 1 && (V(0x073C) == 4 || V(0x073C) == 5);     /* or nothing, for a moment */
    int now = mode == TITLE ? 1 : mode != PLAY && mode != GAME_OVER ? 0 : time_up ? 4 : mode == GAME_OVER ? 2 : step < RUNS ? 3 : 0;

    if (kind == 4 && now == 2 && !over_is_there()) now = 4;
    /* The last picture of a scene fades out in its old place.  "TIME UP" becomes "GAME OVER" without that. */
    if (now != kind && !(kind == 4 && now == 2) && (frame_reg[0] & 0x8f) - 1u < 15 && waited < 60) {
        if (kind == 1) show_title(last_title);
        if (kind == 2) show_game_over();
        if (kind == 4) show_time_up();
        waited++;
        return;
    }
    kind = now;
    waited = 0;
    view.bar_text = BAR_ROWS;
    view.bar_from = BAR_ROW;
    if (kind) {
        /* The logo and the menu, "GAME OVER" with its menu, "WORLD 1-1" while the level is built: each in the middle. */
        view.top = 48;
        if (kind == 2) show_game_over();
        if (kind == 4) show_time_up();
        view.bar_text = 0;
        if (mode == TITLE) show_title(last_title = wram[0x1ff00] == 2 ? SMB1_TITLE : SMBLL_TITLE);
        fresh = 1;
        return;
    }
    if (fresh) { view.top = LOWEST; }           /* a new area starts at the ground */
    if (V(0x1680) && V(0x0B75)) want = 36;      /* the menu after the ending is in rows 64 to 135 */
    else if (V(0x0776) && common_box(191)) ;    /* paused */
    else if (mode == CASTLE_END && step > 1) want = V(0x075F) == 7 || V(0x075F) == 12 ? 45 : 54;    /* text: from row 64, 80 */
    else if (V(0x000F) == 11 || V(0x00BB) > 1) ;        /* no life left, or in a pit: stay */
    else {
        /* Row of the player's head.  The ground stays in view as long as that is not too high up. */
        int head = V(0x00BB) ? V(0x0237) + (V(0x0754) ? 18 : 2) : 0;
        want = view.top;
        if (head - want < HEAD_HIGH) want = head - HEAD_HIGH;
        if (head - want > HEAD_LOW) want = head - HEAD_LOW;
        if (want < HIGHEST) want = HIGHEST;
        if (want > LOWEST) want = LOWEST;
        stands = V(0x000F) == 8 && !V(0x0028) && !V(0x005D) && !V(0x0776) ? HEAD : 0;
        if (!fresh && head) want = look(want, head, HIGHEST, LOWEST);
    }
    if (!fresh && want > view.top + SPEED) want = view.top + SPEED;
    if (!fresh && want < view.top - SPEED) want = view.top - SPEED;
    fresh = 0;
    view.top = want;
}

/* ---------------------------------------------------------------- the other three games */
static void move_to(int want)
{
    enum { SPEED = 4 };
    if (!dark && want > view.top + SPEED) want = view.top + SPEED;
    if (!dark && want < view.top - SPEED) want = view.top - SPEED;
    view.top = want;
}

/* Keeps the player's head between two rows of the screen, and the view between two rows of the console's picture. */
static void follow(int head, int high, int low, int highest, int lowest)
{
    int want = view.top;
    if (head - want < high) want = head - high;
    if (head - want > low) want = head - low;
    if (want < highest) want = highest;
    if (want > lowest) want = lowest;
    move_to(look(want, head, highest, lowest));
}

/* Mario 2 stops the game and moves the camera by 144 rows when the player comes near the top or the bottom.  The view has to get to
 * the other end of the console's picture meanwhile.  It moves by the same share in each frame, so the picture never stands still. */
static int move_with_camera(int lowest)
{
    enum { DISTANCE = 144 };
    static int from RARE, top_from RARE, moving RARE;
    int way = V(0x00D8) & 3, camera = V(0x00CA) << 8 | V(0x00CB), done;     /* 1 up, 2 down */
    if (!way || dark) return moving = 0;
    if (!moving) { from = camera; top_from = view.top; moving = 1; }
    done = way == 2 ? camera - from : from - camera;
    if (done < 0 || done > DISTANCE) return moving = 0;
    move_to(top_from + ((way == 2 ? 0 : lowest) - top_from) * done / DISTANCE);
    return 1;
}

/* Super Mario Bros. 2.  The hearts are the first sprites and there only while playing. */
static int played;              /* a level, since the title */
static void view_smb2(void)
{
    enum { SCENES = 40, ENDING = 26, LOWEST = 64, HEAD_HIGH = 44, HEAD_LOW = 72 };
    enum { HEARTS_X = 8, HEARTS_Y = 40, HEARTS = 4, HEARTS_UP = 34, HEARTS_RIGHT = 4 };
    enum { STEPS = 16, TO_CARD = 2, AGAIN = 4, BORDER = 16 };
    if (V(0x0217) & 0x80) played = 1;                       /* in a level */
    else if (((frame_reg[5] & 7) == 2 || (frame_reg[5] & 15) == 1) && V(0x024C) == 3 && !V(0x0631)) {
        /* A curtain opens between the screens in 16 steps, counted down in $7F:F804.  $7F:F806 says which: 0 to the player
         * selection, 4 as well, after the game was over, and 2 to the picture before a world.  Before a level was played, 0 is
         * what the title has, too.  $0217 is 1 once the players are there.  After a lost life they are there again with the
         * curtain of the last picture, which waits at its first step until one is chosen. */
        int left = V(0x1F804), card = V(0x1F806) == TO_CARD && left != STEPS, there = V(0x0217);
        const u8 *list = there ? card ? SMB2_CARD : SMB2_PLAYERS
            : V(0x0243) == 1 ? V(0x078F) ? SMB2_GAME_OVER : SMB2_WARP
            : left != STEPS || V(0x1F806) == AGAIN ? SMB2_PLAYERS : played ? SMB2_BONUS : SMB2_TITLE;
        show_whole(list);
        if (list == SMB2_GAME_OVER) view.move = GAME_OVER;
        if (list == SMB2_PLAYERS && (there || ((left + 1) & 255) < 4)) view.sides = BORDER;     /* from the curtain's last steps on */
        return;
    }
    if (V(0x0631)) played = 0;                              /* the ending; then the title comes */
    int y = V(0x042B) - (V(0x042A) & 0x80 ? 256 : 0);       /* the player's row in the console's picture */
    if (V(0x0800) != HEARTS_X || V(0x0801) != HEARTS_Y) {
        move_to(V(0x0631) ? ENDING : SCENES);   /* $0631: the ending has counted who won how often */
        return;
    }
    view.pin_num = HEARTS;
    view.pin_above = HEARTS_Y + HEARTS * 16;
    view.pin_up = HEARTS_UP;
    view.pin_right = HEARTS_RIGHT;
    if (show_box(24, 56, 48, 0, HEARTS, 51, 158, 58, 197)) view.box_colour = 1;         /* the pause menu */
    else if (!move_with_camera(LOWEST)) {
        stands = !V(0x0050) && !V(0x0099) && !V(0x003C) ? HEAD : 0;
        follow(V(0x042A) == 1 ? view.top + HEAD_LOW : y, HEAD_HIGH, HEAD_LOW, 0, LOWEST);
    }
}

/* Super Mario Bros. 3. */
/* The page of World 7 in the ending, whose title is higher up: without some rows of the hills. */
static const u8 WORLD_7[] = {11, 153, 154, 155, 156, 157, 0};

static void view_smb3(void)
{
    enum { BAR_FROM = 193, BAR_ROWS = 28, LOWEST = BAR_FROM - (ROWS - BAR_ROWS) };
    enum { MAP = 0, BATTLE = 0x12, PLAYING = 0xC0, TITLE = 0x20, SCENES = 28, RESULT = 28, WORLDS = 20, PRINCESS = 34 };
    enum { PIPE_MAZE = 6 };                                 /* a page of the ending */
    enum { LOGO_AT = 9 * 32 + 4, LOGO_TILE = 0x141, SHADOW_AT = 18 * 32 + 16, SHADOW_TILE = 0xEE, FLOOR = 192 };
    enum { THRONE = 2, TOADS_HOUSE = 7, IS_LETTER = 4, TERRIBLE = 0xD5, EMPTY = 0x1FE };       /* the last: Toad beside a king who is an animal */
    enum { KING = 12, LETTER = 19, GOAL = 38, NEARLY_OUT = 0xCC };     /* first rows that leave their texts whole */
    static int with_bar, place;
    static u8 scene RARE, lines RARE;       /* of a text in the throne room, for which there are six */
    int text = V(0x02D4) | V(0x02D5) << 8;  /* its next letter */
    enum { SECOND = 0x84 };                 /* where the shorter ones begin */
    const LineRegs *bar = line_regs(BAR_FROM + 6);
    if (V(0x0100) == TITLE && V(0x078E)) {      /* the ending is in the title's mode, too: the princess, the eight worlds, "Quit" */
        with_bar = 0;
        if (V(0x009F)) move_to(PRINCESS);                   /* until the curtain is down */
        else if (V(0x004D) == PIPE_MAZE) {
            show_whole(WORLD_7);
            view.groups = WORLD_7_TITLE;
        }
        else move_to(WORLDS);
        return;
    }
    if (V(0x0100) == TITLE) {
        const u16 *map = (const u16 *)(vram + ((frame_reg[7] & 0xfcu) << 9));
        with_bar = 0;
        show_whole(SMB3_TITLE);
        view.sprites_up = (u8)(FLOOR - row_place[FLOOR]);                     /* the floor's row on the console and here */
        if ((map[LOGO_AT] & 0x3ff) == LOGO_TILE)      /* before, there is only the curtain */
            view.move = (map[SHADOW_AT] & 0x3ff) == SHADOW_TILE ? SMB3_LOGO_ALONE : SMB3_LOGO_AND_CHOICES;
        return;
    }
    if (dark || place != V(0x070A)) with_bar = 0;           /* it stays while the picture closes */
    if (place != V(0x070A) || V(0x0544) == 1) scene = 0;
    place = V(0x070A);
    if (V(0x0100) == PLAYING && V(0x070A) == THRONE && V(0x073D + (V(0x0726) & 1))) {   /* the king and then a letter, without the bar */
        with_bar = 0;
        if (!scene || V(0x0728) == IS_LETTER) scene = V(0x0728) == IS_LETTER ? LETTER : KING;
        move_to(scene);
        if (V(0x0728) < 2) lines = 6;
        else if (V(0x0728) == 2 && text >= SECOND) lines = 5;       /* to a frog, a raccoon or a hammer brother */
        if (scene == KING && lines == 5) lower_text(4, 5, 4);
        return;
    }
    if (V(0x070A) == THRONE && V(0x1B41) == TERRIBLE) {     /* the same without a letter */
        with_bar = 0;
        move_to(KING);
        if (!V(0x004D)) lines = 6;
        else if (V(0x004D) == 1 && text >= SECOND) lines = 4;       /* he has said the first part before */
        if (lines == 4) lower_text(4, 4, 8);
        return;
    }
    if ((V(0x0100) == PLAYING && V(0x070A) == MAP) || (bar->h[0] == 256 && bar->v[0] == 256 && reg_sets[bar->set].main == 1)) with_bar = 1;
    int paused = V(0x028C) && common_box(196);
    if (with_bar) {
        view.low_rows = BAR_ROWS;
        view.low_from = BAR_FROM;
        if (V(0x02D9) && V(0x0079) >= NEARLY_OUT && V(0x070A) != MAP) scene = GOAL;     /* with the card, before "COURSE CLEAR" is written */
        if (paused) ;
        else if (scene) move_to(view.top > scene ? view.top - 1 : scene);
        else if (V(0x070A) == MAP) follow(V(0x0043 + (V(0x0726) & 1)), 34, 70, 22, LOWEST);
        else if (V(0x0544) == 1) follow(view.top + 60, 36, 60, 0, LOWEST);                 /* in a pit: stay */
        else {
            stands = V(0x008B) ? 0 : HEAD + 8;
            follow(V(0x0082) - (V(0x0544) & 0x80 ? 256 : 0) + (V(0x00BB) ? 0 : 8), 36, 60, 0, LOWEST);
        }
    } else if (V(0x070A) == BATTLE) {
        if (V(0x0014)) move_to(RESULT);
        else follow(V(0x1811), 44, 80, 0, 64);
    } else {
        move_to(SCENES);
        if (V(0x070A) != TOADS_HOUSE) return;
        /* His box has five lines, "Pick a box" four.  Two other texts, from letter 70 on, have five: then the last one isn't empty. */
        const u16 *last = (const u16 *)(vram + ((frame_reg[9] & 0xfcu) << 9)) + 11 * 32 + 9;
        if (text < 70 && (last[0] & 0x3ff) == EMPTY) lower_text(7, 4, 4);
    }
}

/* The enemies and their names at the end, 13 pages of up to 192 rows.  The rows left out are gaps between the pictures and plain
 * ground or sky: all names and enemies stay whole.  The last page is shown as two, first the Koopalings in two rows and then Bowser. */
static const u8 SMW_CAST[12][34] = {
    {23, 113, 114, 115, 116, 117, 118, 123, 124, 125, 126, 127, 128, 129, 130, 131, 132, 133, 134, 161, 163, 165,
     166, 191, 192},  /* Lakitu */
    {31, 105, 108, 109, 110, 111, 112, 113, 114, 115, 116, 117, 118, 123, 124, 125, 126, 127, 128, 129, 130, 131,
     132, 133, 134},  /* Hammer Brother */
    {31, 131, 132, 133, 134, 135, 136, 137, 138, 139, 140, 141, 142, 143, 144, 145, 146, 147, 148, 149, 150, 155,
     156, 157, 158, 159, 160, 161, 162, 163, 164, 165, 166},  /* Sumo Brother */
    {47, 117, 118, 123, 124, 125, 126, 127, 134},  /* Rex */
    {34, 139, 140, 141, 142, 143, 144, 145, 146, 147, 148, 149, 150, 191},  /* Dino-Rhino */
    {35, 115, 116, 117, 118, 119, 120, 121, 122, 123, 124, 125, 126},  /* Spike Top */
    {31, 111, 112, 113, 114, 115, 116, 117, 118, 123, 124, 125, 126, 127, 128, 129, 130, 131, 132, 133, 134, 135,
     136, 137, 138},  /* Blurps */
    {39, 113, 114, 115, 116, 117, 118, 119, 120, 121, 122, 123, 124, 125, 126, 213, 214},  /* Boo */
    {23, 80, 81, 82, 83, 84, 85, 86, 91, 92, 93, 94, 95, 96, 97, 98, 99, 100, 101, 102, 103, 104, 105, 205, 206,
     207, 208, 209, 210, 211, 212, 213, 214},  /* Thwomp */
    {31, 111, 112, 113, 114, 115, 116, 117, 118, 123, 124, 125, 126, 127, 128, 129, 130, 131, 132, 133, 134, 135,
     136, 137, 138},  /* Grinder */
    {31, 159, 166, 174, 183, 195, 196, 197, 198, 199, 200, 201, 202, 203, 204, 205, 206},  /* Reznor */
    {0},  /* Mechakoopas: small enough */
};

static const Move KOOPALING_NAMES[] = {
    {.row = 18, .column = 3, .to_row = 10, .to_column = 2, .width = 5, .height = 2},        /* Lemmy */
    {.row = 24, .column = 6, .to_row = 10, .to_column = 9, .width = 5, .height = 2},        /* Iggy */
    {.row = 24, .column = 23, .to_row = 10, .to_column = 16, .width = 5, .height = 2},      /* Larry */
    {.row = 18, .column = 24, .to_row = 10, .to_column = 23, .width = 7, .height = 2},      /* Wendy */
    {.row = 9, .column = 4, .to_row = 19, .to_column = 2, .width = 9, .height = 2},         /* Morton */
    {.row = 25, .column = 13, .to_row = 19, .to_column = 13, .width = 9, .height = 2},      /* Ludwig */
    {.row = 9, .column = 22, .to_row = 19, .to_column = 24, .width = 5, .height = 2},       /* Roy */
    {.row = 16, .column = 13, .to_row = 28, .to_column = 13, .width = 6, .height = 1},      /* Bowser: below the screen */
    {.height = 0}};
static const Move BOWSER_NAME[] = {         /* the others: below the screen */
    {.row = 9, .column = 1, .to_row = 26, .to_column = 1, .width = 30, .height = 2},
    {.row = 18, .column = 1, .to_row = 28, .to_column = 1, .width = 30, .height = 2},
    {.height = 0}};

static void show_cast(u32 page)
{
    enum { SMALL = 39, LAST = 12, TOP = 20 };
    if (page == LAST) {
        view.top = TOP;
        view.move = bowser_alone ? BOWSER_NAME : KOOPALING_NAMES;
        view.move_bg = 2;
        view.groups = bowser_alone ? BOWSER_ALONE : KOOPALINGS;
    } else if (page > LAST || !SMW_CAST[page][0]) move_to(SMALL);
    else show_whole(SMW_CAST[page]);
}

/* Super Mario World.  Its status bar is BG3, with the item that is kept as a sprite in the box. */
static void view_smw(void)
{
    /* Game modes, as in SMW_RunGameMode_Ptrs: the last one of each kind. */
    enum { TITLE = 0x0A, MAP = 0x0F, TEXT = 0x12, PLAY = 0x15, OVER = 0x18, CUTSCENE = 0x1C, ENDING = 0x21, ENEMIES = 0x26, LAST_CASTLE = 8 };
    /* These fade out what was there before. */
    enum { FADES = 1 << 0x02 | 1 << 0x0B | 1 << 0x0F | 1 << 0x15 | 1 << 0x18 | 1 << 0x1C };
    enum { BAR_FROM = 8, BAR_ROWS = 30, HEAD_FROM = 17, HEAD_ROWS = 22, ITEM = 56, ITEM_X = 0x78, ITEM_Y = 0x0F,
           DEMO = 48, NEARLY_OPEN = 0x30, BOX = 4, BOWSER = 0xC1, BOSS = 0x40, CLEAR_UP = 24, CLEAR_HEAD = 104 };
    static int kind;
    int mode = V(0x0100);
    if (mode > 31 || !((u32)FADES >> mode & 1))
        kind = mode <= TITLE ? 0 : mode <= MAP ? 1 : mode <= TEXT ? 2 : mode <= PLAY ? 3 : mode <= OVER ? 2 : mode <= CUTSCENE ? 4
            : mode <= ENDING ? 5 : mode <= ENEMIES ? 6 : 5;
    switch (kind) {
    case 0:                                                 /* the title, with a demo behind it */
        show_whole(rom_is_pal ? SMW_TITLE_EUR : SMW_TITLE);
        view.text_rows = view.rows;
        view.rows = 0;
        view.box_text = 1;
        view.top = DEMO;
        break;
    case 1: {                                               /* the map, with the name of the place above it */
        u32 at = 0x1F19 + (V(0x0DD6) & 4);
        view.high_rows = HEAD_ROWS;
        view.high_from = HEAD_FROM;
        view.pin_num = 128;
        view.pin_above = 32;          /* the player, and what covers the map below him */
        view.pin_up = HEAD_FROM;
        if (V(0x1B87)) show_text(84, 159, 0);               /* continue, save or give lives? */
        follow((s16)(V(at) | V(at + 1) << 8) - (s16)(V(0x001C) | V(0x001D) << 8) - 16, 60, 90, HEAD_FROM, 48);
        break;
    }
    case 2: move_to(32); break;                             /* "MARIO START!", "GAME OVER" */
    case 3: {
        int head = (s16)(V(0x0096) | V(0x0097) << 8) - (s16)(V(0x001C) | V(0x001D) << 8);
        int number = V(0x0D9B) & BOSS ? 0 : ITEM;           /* as in SMW_DrawReserveItem */
        const u8 *item = &ppu.oam[number * 4];
        if (!is_mode7(line_regs(BAR_FROM)->set)) view.bar_rows = BAR_ROWS;
        view.bar_from = BAR_FROM;
        if (item[0] == ITEM_X && item[1] == ITEM_Y) {
            view.pin_first = number;
            view.pin_num = V(0x0D9B) == BOWSER ? 1 + BOX : 1;   /* there the box is made of sprites, too */
            view.pin_above = ITEM_Y + 17;
            view.pin_up = BAR_FROM;
        }
        if (V(0x1426)) show_text(38, 117, V(0x13D2) && V(0x1B89) >= NEARLY_OPEN ? 8 : 0);  /* a message; the ones of the switch palaces have blocks */
        if (V(0x1493)) {                                    /* "COURSE CLEAR!": the text is higher up, so the player fits below it */
            view.box_text = 1;
            view.box_top = 0;
            view.box_up = CLEAR_UP;
            follow(head > 200 ? view.top + CLEAR_HEAD : head, CLEAR_HEAD, CLEAR_HEAD + 8, BAR_FROM, 64);
        } else {
            stands = !V(0x0071) && !V(0x0072) && !V(0x0074) && !V(0x007B) && !V(0x009D) && !V(0x1426)
                ? V(0x0019) || V(0x187A) ? HEAD : HEAD + 16 : 0;              /* small: below the place in $96 */
            follow(head > 200 ? view.top + 76 : head, 50, 76, BAR_FROM, 64);
        }
        if (V(0x1426)) centre_message();
        break;
    }
    case 4: move_to(V(0x13C6) == LAST_CASTLE ? 31 : 56); break;     /* a castle falls; text below it.  Or the staff, with a scene in rows 47 to 174 */
    case 5: move_to(40); break;
    default: show_cast(V(0x1DE9));
    }
}

void choose_view(void)
{
    int bright = frame_reg[0] & 0x80 ? 0 : frame_reg[0] & 15;
    u32 game = wram[0x1ff00];
    view.left = 8;
    view.rows = 0;
    view.move = 0;
    view.move_bg = view.sprites_up = view.text_down = 0;
    view.low_rows = view.high_rows = view.pin_num = view.pin_first = view.pin_right = view.sides = view.box = view.box_first = view.box_right = view.box_colour = view.box_text = 0;
    view.text_rows = 0;
    view.year = 0;
    view.groups = 0;
    stands = 0;
    dark |= !bright;
    if (game != 6) played = 0;
    view.bar_rows = 0;
    if (game != 2 && game != 4) view.bar_text = 0;      /* view_smb1() keeps it for a while */
    switch (game) {                     /* the running game */
    case 0: view_menus(); break;
    case 2: case 4: view_smb1(); break;
    case 6: view_smb2(); break;
    case 8: view_smb3(); break;
    case 10: view_smw(); break;
    default: view.top = 32;
    }
    dark = !bright;
}
