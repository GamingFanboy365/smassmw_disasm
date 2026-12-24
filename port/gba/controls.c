/* The GBA's buttons, and the menu without what it says about the console's controller. */
#include "video.h"

enum { MENUS = 0, WORLD = 10 };         /* the running game */

static u32 running(void) { return wram[0x1ff00]; }

/* The console has four more buttons than the GBA.  In the games B is the console's Y, which runs with both of the
 * control types that a file can have (its B jumps with type A).  In Super Mario World, where the console's B jumps
 * and A spins, those are on A and R. */
COLD int real_buttons(void)
{
    enum { B = 0x8000, Y = 0x4000, SELECT = 0x2000, A = 0x80, L = 0x20, R = 0x10 };
    static const u16 as[10] = {A, Y, SELECT, 0x1000, 0x100, 0x200, 0x800, 0x400, R, L};
    u32 up = REG16(0x130);
    int pad = 0;
    for (int k = 0; k < 10; k++) if (!(up >> k & 1)) pad |= as[k];
    if (running() == MENUS) {
        if (pad & Y) pad ^= Y | B;
        pad &= ~SELECT;                 /* it would change the control type */
    }
    if (running() == WORLD) pad = (pad & ~(A | R)) | (pad & A ? B : 0) | (pad & R ? A : 0);
    return pad;
}

/* The window with the four files shows a controller and the control type, A or B.  Both play the same here, so
 * that part of the window stays black.  Super Mario World has Yoshi there instead. */
COLD void hide_control_type(void)
{
    enum { CHOOSING = 2, SCREENS = 2, SCREEN = 0x400, ROW = 32, FIRST_ROW = 20, NUM_ROWS = 7 };
    enum { FIRST_TILE = 0x364, LAST_TILE = 0x394, BLACK = 0x2ff };
    u16 *map = (u16 *)(vram + 0xf000);
    if (running() != MENUS || wram[0xe0] != CHOOSING || wram[0xd0] == WORLD / 2 - 1) return;
    for (int screen = 0; screen < SCREENS; screen++, map += SCREEN)
        for (int k = FIRST_ROW * ROW; k < (FIRST_ROW + NUM_ROWS) * ROW; k++) {
            u32 tile = map[k] & 0x3ff, at = (u32)((u8 *)&map[k] - vram);
            if (tile < FIRST_TILE || tile > LAST_TILE) continue;
            map[k] = BLACK;
            vram_new[at >> 10] |= 1u << (at >> 5 & 31);
        }
}

/* The title just says "Super Mario All-Stars": the "+", which is on top of the letters, and "Super Mario World" are left out. */
COLD void shorten_title(void)
{
    enum { TITLE = 0, FIRST_STEP = 5, PLUS = 0, FIRST = 56, LAST = 82, NOT_SHOWN = 0x200 };
    if (running() != MENUS || wram[0xe0] != TITLE || wram[0xe1] < FIRST_STEP) return;
    sprite_list[PLUS][0] = NOT_SHOWN;
    for (int k = FIRST; k <= LAST; k++) sprite_list[k][0] = NOT_SHOWN;
}
