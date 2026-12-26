/* The GBA's buttons, and the menus without what it doesn't need. */
#include "video.h"

#define V(a) wram[a]

enum { MENUS = 0, WORLD = 10 };         /* the running game */

static u32 running(void) { return wram[0x1ff00]; }

enum { START = 0x1000, SELECT = 0x2000, Y = 0x4000, B = 0x8000, R = 0x10, L = 0x20, A = 0x80, DOWN = 0x400, RIGHT = 0x100, SIDES = 0x300 };
enum { SELECT_GAME = 2 };               /* the menus' state in $E0 */

static int window_shown(void) { return wram[0xe0] == SELECT_GAME && (wram[0x21a] || wram[0x220]); }
static int asks_to_erase(void) { return wram[0xe0] - 3u < 3; }      /* opens the question, waits for the answer, closes it */

/* The menus.  The game and file selection: A plays like Start, R asks whether to erase the file and B goes back; on the console R is
 * A and B is Y.  Select moves on like the directions; on the console it changes the control type.  In the question left and right
 * choose too, and B is always no.  A button that is still held from before, when it had another meaning, does nothing until it is
 * pressed again. */
COLD static int menu_buttons(int pad)
{
    static int old_place, held;
    int place = asks_to_erase() ? 2 : wram[0xe0] == SELECT_GAME, own = pad & (A | R | Y | START | SELECT);
    if (place != old_place) held = own;
    old_place = place;
    held &= own;
    pad &= ~(held | SELECT | L);
    own &= ~held;
    if (own & SELECT && place) pad |= place == 2 || window_shown() ? DOWN : RIGHT;
    if (place == 0) return own & Y ? pad ^ (Y | B) : pad;
    pad &= ~(A | R);
    if (place == 1) return pad | (own & A ? START : 0) | (own & R ? A : 0);
    if (pad & SIDES) pad = (pad & ~SIDES) | DOWN;
    if (own & Y) {
        wram[0x222] = 0;                /* "no" */
        own |= A;
    }
    return (pad & ~Y) | (own & A);
}

/* The pause menu waits for a choice. */
static int pause_menu(u32 game)
{
    if (game == 2 || game == 4) return V(0x0B75) == 1;
    if (game == 6) return V(0x0217) & 0x80 && V(0x0232) && !V(0x0231);
    return game == 8 && V(0x028C) == 2;
}

/* There A chooses like Start.  If it was pressed for that, the player doesn't jump when the game goes on, until it is pressed again;
 * if it was held since before the pause, it is still held then. */
static int pause_buttons(int pad)
{
    static int in_menu, before, used;
    int open = pause_menu(running()), a = pad & A;
    if (open && !in_menu) before = a;
    before &= a;
    if (open) used = a & ~before;
    used &= a;
    in_menu = open;
    if (!open) return pad & ~used;
    return (pad & ~A) | (used ? START : 0);
}

/* Super Mario World can move its picture to the side with the console's L and R, if nothing else is pressed.  R is the spin jump here,
 * so L does both, like Select in Super Mario Bros. Deluxe: first where the player looks, and the next time the other way.  A
 * short press is enough, though the game wants the button for 16 frames. */
static int scroll_button(int pad)
{
    enum { LOOKS_RIGHT = 0x76, LONG = 18 };
    static int before, behind, left, way;
    int others = pad & ~L, pressed = pad & L & ~before;
    before = pad & L;
    if (others) { left = 0; if (pad & SIDES) behind = 0; return pad; }
    if (pressed) {
        way = !V(LOOKS_RIGHT) == behind ? R : L;
        behind = !behind;
        left = LONG;
    }
    if (left) { left--; return way; }
    return pad & L ? way : 0;
}

/* The console has four more buttons than the GBA.  In the games B is the console's Y, which runs with both of the
 * control types that a file can have (its B jumps with type A).  In Super Mario World, where the console's B jumps
 * and A spins, those are on A and R. */
COLD int real_buttons(void)
{
    static const u16 as[10] = {A, Y, SELECT, START, 0x100, 0x200, 0x800, DOWN, R, L};
    u32 up = REG16(0x130);
    int pad = 0;
    for (int k = 0; k < 10; k++) if (!(up >> k & 1)) pad |= as[k];
    if (running() == MENUS) return menu_buttons(pad);
    if (running() == WORLD) pad = (pad & ~(A | R)) | (pad & A ? B : 0) | (pad & R ? A : 0);
    if (running() == WORLD) pad = scroll_button(pad);
    return pause_buttons(pad);
}

/* The question whether to erase a file: a bar at the bottom edge of the screen, "ERASE FILE A ?  NO  YES". */
enum { BAR_ROWS = 3, BAR_CELLS = 31, BLACK = 0x2ff, OWN_LETTER = 0x38c, LETTER_A = 0x396, LETTER_E = 0x383 };

COLD static u32 bar_cell(u32 row, u32 n, u32 file, u32 yes)
{
    enum { LEFT = 1, RIGHT = 29, CORNER = 0x388, EDGE, SIDE, H_FLIP = 0x4000, V_FLIP = 0x8000, LETTER = 14, NO_AT = 19, YES_AT = 24 };
    static const u16 text[BAR_CELLS] = {
        [3] = 0x383, 0x395, 0x396, 0x397, 0x383,  [9] = 0x398, 0x399, 0x39a, 0x383,  [16] = 0x35f,
        [NO_AT + 1] = 0x36f, 0x37f,  [YES_AT + 1] = 0x381, 0x383, 0x397};
    u32 flip = row ? V_FLIP : 0;
    if (n < LEFT || n > RIGHT) return BLACK;
    if (row == 0 || row == BAR_ROWS - 1) return flip | (n == LEFT ? CORNER : n == RIGHT ? CORNER | H_FLIP : EDGE);
    if (n == LEFT || n == RIGHT) return n == LEFT ? SIDE : SIDE | H_FLIP;
    if (n == LETTER) return file ? OWN_LETTER : LETTER_A;
    if (n == (yes ? YES_AT : NO_AT)) return 0x34f;          /* the arrow */
    return text[n] ? text[n] : BLACK;
}

static void put(u16 *cell, u32 what)
{
    u32 at = (u32)((u8 *)cell - vram);
    if (*cell == what) return;
    *cell = (u16)what;
    if (at < 0x10000) vram_new[at >> 10] |= 1u << (at >> 5 & 31);
}

/* These capital letters have no B, C and D.  So here are their shapes, in the same style; the colours, one for each row, are
 * those of the E.  They go to a tile of the picture of the controller, which isn't shown. */
COLD static void make_letter(u32 file)
{
    enum { SIZE = 64, ROW = 8, FIRST = 2, STROKE = 0x80 };
    static const u8 shapes[3][ROW - FIRST] = {
        {0xfc, 0xee, 0xfc, 0xee, 0xee, 0xfc}, {0x7e, 0xe0, 0xe0, 0xe0, 0xe0, 0x7e}, {0xfc, 0xee, 0xee, 0xee, 0xee, 0xfc}};
    const u8 *from = vram + LETTER_E * SIZE;
    u16 *to = (u16 *)(vram + OWN_LETTER * SIZE);
    for (u32 k = 0; k < SIZE; k += 2) {
        u32 y = k / 2 % ROW, shape = file && y >= FIRST ? shapes[file - 1][y - FIRST] : 0;
        put(&to[k / 2], (from[k] & STROKE ? shape : 0) | (from[k + 1] & STROKE ? shape << 8 : 0));
    }
}

/* The window with the four files shows a controller and the control type, A or B, below them; in Super Mario World it's Yoshi.
 * Both types play the same here, and the screen is small, so the window ends above that, and the menu goes on there.  The
 * console's own question is also in that place. */
COLD void change_window(void)
{
    enum { CELLS = 21, FIRST_ROW = 20, LAST_ROW = 27, BAR = 24 };
    static const u8 from[5] = {5, 17, 29, 41, 55};      /* its first column in the map, which is 64 wide */
    static int asked;
    const u16 *menu = (const u16 *)(wram + 0x11000);    /* the map without the window */
    u16 *map = (u16 *)(vram + 0xf000);
    u32 game = wram[0x218], file = wram[0xd1] & 3u, yes = wram[0x222] != 0;
    int ask = running() == MENUS && game < 5 && asks_to_erase();
    if (running() == MENUS && game < 5 && (ask || asked || window_shown())) {
        if (ask) make_letter(file);
        for (u32 row = FIRST_ROW; row <= LAST_ROW; row++) for (u32 n = 0; n < BAR_CELLS; n++) {
            u32 x = from[game] - 5u + n, k = row * 32 + (x & 31) + (x & 32) * 32;
            int bar = row - BAR < BAR_ROWS;
            if (ask && bar) put(&map[k], bar_cell(row - BAR, n, file, yes));
            else if ((asked && bar) || n - 5 < CELLS) put(&map[k], menu[k]);
        }
    }
    asked = ask;
}

/* The title just says "Super Mario All-Stars": the "+", which is on top of the letters, and "Super Mario World" are left out. */
COLD int shorten_title(void)
{
    enum { TITLE = 0, FIRST_STEP = 4, PLUS = 0, FIRST = 56, LAST = 82, NOT_SHOWN = 0x200 };
    if (running() != MENUS || wram[0xe0] != TITLE || wram[0xe1] < FIRST_STEP) return 0;
    sprite_list[PLUS][0] = NOT_SHOWN;
    for (int k = FIRST; k <= LAST; k++) sprite_list[k][0] = NOT_SHOWN;
    return 1;
}
