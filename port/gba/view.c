/* The GBA shows 160 of the console's 224 rows and 240 of its 256 columns, in full size.
 * In play the view follows the player up and down, and the status bar stays at the top edge. */
#include "video.h"

#define V(a) wram[a]
View view = {.top = 32, .left = 8};

/* The title is shown whole: rows 12 to 218 without the 47 that are missed least, being most like the one above.
 * None is taken out of the last line of text, and the others are spread evenly enough to keep everyone in shape. */
static const u8 *title_rows(void)
{
    static const u8 left_out[] = {14, 16, 22, 25, 29, 33, 39, 41, 47, 51, 54, 58, 64, 67, 73, 76, 80, 84, 89, 94, 97, 99, 104, 109,
        111, 115, 119, 124, 127, 133, 138, 140, 146, 148, 152, 156, 162, 164, 169, 174, 177, 183, 186, 189, 193, 198, 200, 0};
    static u8 rows[ROWS] __attribute__((section(".ewram")));
    if (!rows[0]) for (int y = 0, row = 12, k = 0; y < ROWS; row++) if (row == left_out[k]) k++; else rows[y++] = (u8)row;
    return rows;
}

/* The logo, the title and the game selection. */
static void view_menus(void)
{
    enum { TITLE, INIT_SELECT, COIN = 39 };
    enum { HEADING = 12, BOXES = 60, SPEED = 2 };   /* "SELECT GAME"; a box with its text, a file window */
    static u32 time;
    int state = V(0xE0), step = V(0xE1);

    view.bar_rows = 0;
    if (state == TITLE) {
        if (step < 4) { view.top = COIN; return; }
        if (step < 5) return;
        view.top = 0;
        view.rows = title_rows();
        return;
    }
    if (state == INIT_SELECT || !step) { view.top = HEADING; time = 0; return; }
    /* The heading for a moment, or until a button does something. */
    if (V(0x0216) || V(0x0217) || V(0x021A) || V(0x0220)) time = 60;
    if (time < 60) { time++; return; }
    view.top = view.top + SPEED < BOXES ? view.top + SPEED : BOXES;
}

/* Super Mario Bros. and The Lost Levels. */
static void view_smb1(void)
{
    enum { TITLE, PLAY, CASTLE_END, GAME_OVER, RUNS = 3, HIGHEST = 16, LOWEST = 64 };
    enum { BAR_ROW = 14, BAR_ROWS = 16, HEAD_HIGH = 32, HEAD_LOW = 48, SPEED = 4 };
    static int fresh, kind, waited;
    int mode = V(0x0770), step = V(0x0772), want = view.top;
    int now = mode == TITLE ? 1 : mode == GAME_OVER ? 2 : mode == PLAY && step < RUNS ? 3 : 0;

    /* The last picture of a scene fades out in its old place. */
    if (now != kind && (frame_reg[0] & 0x8f) - 1u < 15 && waited < 60) { waited++; return; }
    kind = now;
    waited = 0;
    view.bar_rows = BAR_ROWS;
    view.bar_from = BAR_ROW;
    if (kind) {
        /* The logo and the menu, "GAME OVER" with its menu, "WORLD 1-1" while the level is built. */
        view.top = mode == TITLE ? 36 : mode == GAME_OVER ? 54 : 40;
        view.bar_rows = 0;
        fresh = 1;
        return;
    }
    if (fresh) { view.top = LOWEST; }           /* a new area starts at the ground */
    if (V(0x0B75)) want = 36;                   /* the pause menu is in rows 64 to 135 */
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
    }
    if (!fresh && want > view.top + SPEED) want = view.top + SPEED;
    if (!fresh && want < view.top - SPEED) want = view.top - SPEED;
    fresh = 0;
    view.top = want;
}

/* ---------------------------------------------------------------- the other three games */
static int dark;                        /* the last picture was black, so the view may jump */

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
    move_to(want);
}

/* Slowly down and up again, where the text doesn't fit. */
static void pan(int highest, int lowest)
{
    enum { STAY = 120 };
    static int time;
    int way = (lowest - highest) * 2, at;
    if (dark) time = 0;
    at = time++ % (2 * (way + STAY));
    if (at > way + STAY) at = at > 2 * way + STAY ? 0 : 2 * way + STAY - at;
    if (at > way) at = way;
    move_to(highest + at / 2);
}

/* Super Mario Bros. 2.  The hearts are the first sprites and there only while playing. */
static void view_smb2(void)
{
    enum { SCENES = 40, ENDING = 26, PAUSE = 25, LOWEST = 64, HEAD_HIGH = 44, HEAD_LOW = 72 };
    enum { HEARTS_X = 8, HEARTS_Y = 40, HEARTS = 4, HEARTS_UP = 34 };
    int y = V(0x042B) - (V(0x042A) & 0x80 ? 256 : 0);       /* the player's row in the console's picture */
    if (V(0x0800) != HEARTS_X || V(0x0801) != HEARTS_Y) {
        move_to(V(0x0631) ? ENDING : SCENES);   /* $0631: the ending has counted who won how often */
        return;
    }
    view.pin_num = HEARTS;
    view.pin_above = HEARTS_Y + HEARTS * 16;
    view.pin_up = HEARTS_UP;
    if (V(0x0232) && !V(0x0231)) move_to(PAUSE);            /* the pause menu is in rows 51 to 158 */
    else follow(V(0x042A) == 1 ? view.top + HEAD_LOW : y, HEAD_HIGH, HEAD_LOW, 0, LOWEST);
}

/* Super Mario Bros. 3. */
static void view_smb3(void)
{
    enum { BAR_FROM = 193, BAR_ROWS = 28, LOWEST = BAR_FROM - (ROWS - BAR_ROWS) };
    enum { MAP = 0, BATTLE = 0x12, PLAYING = 0xC0, SCENES = 28, RESULT = 28 };
    static int with_bar, place;
    const LineRegs *bar = line_regs(BAR_FROM + 6);
    if (dark || place != V(0x070A)) with_bar = 0;           /* it stays while the picture closes */
    place = V(0x070A);
    if ((V(0x0100) == PLAYING && V(0x070A) == MAP) || (bar->h[0] == 256 && bar->v[0] == 256 && reg_sets[bar->set].main == 1)) with_bar = 1;
    if (with_bar) {
        view.low_rows = BAR_ROWS;
        view.low_from = BAR_FROM;
        if (V(0x070A) == MAP) follow(V(0x0043 + (V(0x0726) & 1)), 34, 70, 22, LOWEST);
        else if (V(0x0544) == 1) follow(view.top + 60, 36, 60, 0, LOWEST);                 /* in a pit: stay */
        else follow(V(0x0082) - (V(0x0544) & 0x80 ? 256 : 0) + (V(0x00BB) ? 0 : 8), 36, 60, 0, LOWEST);
    } else if (V(0x070A) == BATTLE) {
        if (V(0x0014)) move_to(RESULT);
        else follow(V(0x1811), 44, 80, 0, 64);
    } else move_to(SCENES);
}

/* Super Mario World.  Its status bar is BG3, with the item that is kept as a sprite in the box. */
static void view_smw(void)
{
    /* Game modes, as in SMW_RunGameMode_Ptrs: the last one of each kind. */
    enum { TITLE = 0x0A, MAP = 0x0F, TEXT = 0x12, PLAY = 0x15, OVER = 0x18, CUTSCENE = 0x1C, ENDING = 0x22, ENEMIES = 0x26 };
    /* These fade out what was there before. */
    enum { FADES = 1 << 0x02 | 1 << 0x0B | 1 << 0x0F | 1 << 0x15 | 1 << 0x18 | 1 << 0x1C };
    enum { BAR_FROM = 8, BAR_ROWS = 30, HEAD_FROM = 17, HEAD_ROWS = 22, ITEM = 56, ITEM_X = 0x78, ITEM_Y = 0x0F,
           BOX = 4, BOWSER = 0xC1, BOSS = 0x40 };
    static int kind;
    int mode = V(0x0100);
    if (mode > 31 || !((u32)FADES >> mode & 1))
        kind = mode <= TITLE ? 0 : mode <= MAP ? 1 : mode <= TEXT ? 2 : mode <= PLAY ? 3 : mode <= OVER ? 2 : mode <= CUTSCENE ? 4
            : mode <= ENDING ? 5 : mode <= ENEMIES ? 6 : 5;
    switch (kind) {
    case 0: move_to(42); break;                             /* the title */
    case 1: {                                               /* the map, with the name of the place above it */
        u32 at = 0x1F19 + (V(0x0DD6) & 4);
        view.high_rows = HEAD_ROWS;
        view.high_from = HEAD_FROM;
        view.pin_num = 128;
        view.pin_above = 32;          /* the player, and what covers the map below him */
        view.pin_up = HEAD_FROM;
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
        if (V(0x1426) || V(0x1493)) move_to(BAR_FROM);      /* text: from row 40 */
        else follow(head > 200 ? view.top + 76 : head, 50, 76, BAR_FROM, 64);
        break;
    }
    case 4: move_to(56); break;                             /* a castle falls; text below it */
    case 5: move_to(40); break;
    default: pan(18, 52);                                   /* the enemies and their names */
    }
}

void choose_view(void)
{
    int bright = frame_reg[0] & 0x80 ? 0 : frame_reg[0] & 15;
    u32 game = wram[0x1ff00];
    view.left = 8;
    view.rows = 0;
    view.low_rows = view.high_rows = view.pin_num = view.pin_first = 0;
    dark |= !bright;
    if (game > 4) view.bar_rows = 0;    /* view_smb1() keeps it for a while */
    switch (game) {                     /* the running game */
    case 0: view_menus(); break;
    case 2: case 4: view_smb1(); break;
    case 6: view_smb2(); break;
    case 8: view_smb3(); break;
    case 10: view_smw(); break;
    default: view.top = 32; view.bar_rows = 0;
    }
    dark = !bright;
}
