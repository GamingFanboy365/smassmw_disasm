/* The GBA shows 160 of the console's 224 rows and 240 of its 256 columns, in full size.
 * In play the view follows the player up and down, and the status bar stays at the top edge. */
#include "video.h"

#define V(a) wram[a]
View view = {32, 8, 0, 0, 0, 0};

/* The logo, the title and the game selection. */
static void view_menus(void)
{
    enum { TITLE, INIT_SELECT, COIN = 39 };
    enum { TITLE_TOP = 12, TITLE_BOTTOM = 60 };     /* the names; the characters and the floor */
    enum { HEADING = 12, BOXES = 60 };              /* "SELECT GAME"; a box with its text, a file window */
    static u32 time;
    int state = V(0xE0), step = V(0xE1), want, speed;

    view.bar_rows = 0;
    if (state == TITLE) {
        if (step < 4) { view.top = COIN; return; }
        if (step == 4) { view.top = TITLE_TOP; return; }
        if (step >= 0x1E) return;                   /* Start was pressed */
        /* With the lights on, slowly down and up again. */
        time = (step >= 0x0A && step <= 0x0C) || step >= 0x1B ? time + 1 : 0;
        want = time % 700 < 200 ? TITLE_TOP : TITLE_BOTTOM;
        if (time % 700 >= 500) want = TITLE_TOP;
        speed = time ? time % 3 == 0 : 2;
    } else {
        if (state == INIT_SELECT || !step) { view.top = HEADING; time = 0; return; }
        /* The heading for a moment, or until a button does something. */
        if (V(0x0216) || V(0x0217) || V(0x021A) || V(0x0220)) time = 60;
        if (time < 60) { time++; return; }
        want = BOXES;
        speed = 2;
    }
    if (view.top < want) view.top = view.top + speed < want ? view.top + speed : want;
    if (view.top > want) view.top = view.top - speed > want ? view.top - speed : want;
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

void choose_view(void)
{
    view.left = 8;
    switch (wram[0x1ff00]) {            /* the running game */
    case 0: view_menus(); break;
    case 2: case 4: view_smb1(); break;
    default: view.top = 32; view.bar_rows = 0;
    }
}
