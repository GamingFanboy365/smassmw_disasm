/* Super Mario Bros. 2: the pause menu. */
#include "smb2.h"

#define window_size          V(0x022B)          /* opens in five steps, 0 to 4 */
#define window_done          V(0x0232)          /* quite open or closed */
#define window_closes        V(0x0231)
#define window_light         V(0x0245)          /* what is behind it gets darker with each step */

/* The window's edges for each line are in work RAM; HDMA takes them from there.  In the lines before and after it the left
 * edge is right of the right one: nothing. */
static void draw_window(void)
{
    enum { EDGES = 0x1F000, SHADE = 0x1F200, SHADE_FROM = 0x66, SHADE_END = 0x13A, NOTHING = 0x00FF };
    u32 n = 2 * window_size, from = table_word(TABLE(PauseWindowParams) + n), end = table_word(TABLE(UpdatePauseWindow_0714Table) + n);
    u32 edges = table_word(TABLE(UpdatePauseWindow_0716Table) + n), last = table_word(TABLE(UpdatePauseWindow_0718Table));
    set_word(0x0712, from);
    set_word(0x0714, end);
    set_word(0x0716, edges);
    set_word(0x0718, last);
    for (u32 k = table_word(TABLE(UpdatePauseWindow_Index)); k != last; k += 2) set_word(EDGES + k, k < end && k >= from ? edges : NOTHING);
    for (u32 k = SHADE_FROM; k != SHADE_END; k += 2) set_word(SHADE + k, 0xC43B);
}

ROUTINE(SMB2_UpdatePauseWindow, RTL, 53070)
{
    enum { STEPS = 5, LIGHT = 4 };
    draw_window();
    if (!window_done) {
        int step = window_closes ? -1 : 1;
        window_light = (u8)(window_light + step * LIGHT);
        V(0x023D) = (V(0x023D) & 0x20) | window_light;          /* red, green and blue */
        V(0x023E) = (V(0x023E) & 0x40) | window_light;
        V(0x023F) = (V(0x023F) & 0x80) | window_light;
        V(0x0237) = 0xCA;
        window_size = (u8)(window_size + step);
        if (window_size & 0x80) {
            window_size = 0;
            V(0x0722) = 2;
            window_done = 1;
        } else if (window_size == STEPS) {
            V(0x0237) = 0xC0;
            window_done = 1;
        }
    }
    V(0x023A) = 0x88;
    V(0x0243) = V(0x023B) = 0x17;
    c->mx = 3;
    return DONE;
}

/* Its 111 sprites: frame, text and the game's logo.  Then the numbers of the world, the level and the lives. */
ROUTINE(SMB2_DrawPauseSprites, RTL, 73110)
{
    enum { NUM = 111, FIRST = 0x0820, SIZES = 0x0A28, DIGIT_0 = 4, NO_DIGIT = 0x11 };
    const u8 *from = rom_at(0x14C200), *digits = TABLE(Table_D25F);
    u32 the_world = V(0x0635), left_over = V(0x04EE), tens = left_over / 10;
    set_word(0x00, 0xC200);
    set_word(0x02, 0x14);
    for (u32 n = 0; n < NUM; n++, from += 5) {
        memcpy(&V(FIRST + 4 * n), from, 4);
        V(SIZES + n) = from[4];
    }
    V(FIRST + 2) = (u8)(the_world + DIGIT_0);
    V(FIRST + 6) = (u8)(V(0x0533) - TABLE(WorldFirstLevel)[the_world] + DIGIT_0);
    V(FIRST + 14) = digits[left_over % 10];
    V(FIRST + 10) = tens ? digits[tens] : NO_DIGIT;
    set_word(0x0712, tens | (NUM * 5 & 0xff00));
    c->mx = 3;
    return DONE;
}
