/* Super Mario Bros. 3: one frame of a level. */
#include "smb3_level.h"

#define frames_played        V(0x0565)
#define time_left(n)         V(0x05EE + (n))    /* three digits */

/* ---------------------------------------------------------------- the player */

static int dies(void)
{
    if (!V(0x0544) && (V(0x0082) & 0xF0) == 0xC0) return 1;             /* fell out of the picture */
    if (V(0x0160) != 0x80) {
        if (V(0x05F3) & 0x7F) return 0;
        if (!(time_left(0) | time_left(1) | time_left(2))) return 1;
    }
    return player_screen_x >= 0xF8 && !vertical_level && !holds_wand;   /* squeezed at the edge */
}

/* Is it an ordinary frame, in which the player just runs about?  The generated code does the others: the
 * start of a level, changes of power, pipes, doors, dying and the test functions. */
static int ordinary_frame(void)
{
    enum { WAITING = 0x16 };
    if (!V(0x00B9) || V(0x055F) || power_change || sram[7] || V(0x1EBF) == WAITING) return 0;
    if (V(0x0556) | player_state | puff_time | V(0x0555) | V(0x0551) | holds_wand | pipe_travel | V(0x055A)) return 0;
    if (V(0x0572) >= 0x80 || V(0x07BE) >= 3 || transition == 3) return 0;
    return !dies();
}

static void run_and_jump(Cpu *c)
{
    enum { OUT_OF_SIGHT = 0x2E };
    u32 rest;
    V(0x058C) = 0;
    if (V(0x0280)) buttons_held = buttons_new = 0;
    rest = control_player(c);
    if (rest) call_near(c, rest);
    fill_power_meter();
    follow_player();
    move_with_scrolling();
    touch_level(c);
    swing_tail(c);
    if (feel_blocks(c)) return;
    shake_screen();
    if (player_picture != OUT_OF_SIGHT) choose_special_picture();
    draw_player(c);
    object_push = 0;
}

static void player_frame(Cpu *c)
{
    enum { STAR_MUSIC = 0x0D };
    blocks_kind = ROM(PlayerMain_0560Table)[tileset];
    read_pads();

    /* A star that was used on the map. */
    if (tileset == 7 || (V(0x05F3) && V(0x0350) == 0x0B)) V(0x0428) = 0;
    else if (V(0x0428) && V(0x1B41) != 0xD5 && V(0x1B41) != 0x09) {
        V(0x0428)--;
        star_time = 0xE0;
        V(0x02C7) = 0;
        V(0x02C6) = 3;
        music = STAR_MUSIC;
    }
    V(0x055C) = (u8)((V(0x055C) & 0xF0) - 0x90);

    run_and_jump(c);

    time_stopped = player_state;
    if (hurt_time && V(0x1C586)) {
        V(0x1C586)--;
        time_stopped = V(0x0556) = player_state | 2;
    }
    time_stopped |= pipe_travel | puff_time | V(0x0555) | V(0x0551);
    if (!time_stopped) frames_played++;
    if (map_event == 1) { V(0x069C) += 5; V(0x0422)++; V(0x3966)++; }
    stopped_by_block = 0;
    for (u32 n = 0; n < 8; n++)
        if (V(0x0510 + n)) V(0x0510 + n)--;
    if (switch_time == 1) {                     /* the usual music again */
        music = star_time >= 0x20 ? STAR_MUSIC : V(0x1062);
        if (music) { switch_time = 0; return; }
    }
    if (switch_time && !(frame & 3)) switch_time--;
}

/* ================================================================ glue */

ROUTINE(SMB3_PlayerMain, RTL, 41024)
{
    if (!ordinary_frame()) return GENERATED;
    player_frame(c);
    return DONE;
}
