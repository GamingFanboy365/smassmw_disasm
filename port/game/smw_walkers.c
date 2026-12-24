/* Super Mario World, sprites: Koopas, Goombas and others that walk. */
#include "smw.h"

enum { SPEEDS = 0, WALKER_TRAITS = 4 };         /* in SprMain_Walker_Table */
/* traits: 1 fast, 2 stays on ledges, 4 follows the player, 8 jumps over kicked shells,
 *         $40 two tiles high, $80 moves its legs in the air */

void smw_animate_two_frames(u32 n) { sprite_frame(n) = ++sprite_misc_1570(n) >> 3 & 1; }

/* Every four frames: jumps when a kicked shell is close. */
static void jump_over_shells(u32 n)
{
    if ((n ^ frame) & 3) return;
    for (int k = 9; k >= 0; k--) {
        u32 shell = (u32)k, x;
        if (sprite_status(shell) != KICKED) continue;
        x = sprite_x(shell) - 0x1A;
        scratch(0) = (u8)x;
        scratch(8) = (u8)(x >> 8);
        scratch(2) = 0x44;
        scratch(1) = sprite_y_low(shell);
        scratch(9) = sprite_y_high(shell);
        scratch(3) = 0x10;
        smw_sprite_box(n, 1);
        if (!smw_boxes_touch() || !(sprite_blocked(n) & ON_GROUND)) continue;
        if (sprite_direction(shell) != sprite_direction(n)) {
            sprite_y_speed(n) = 0xC0;
            sprite_timer_163E(n) = 0;
        }
        return;
    }
}

void smw_draw_walker(u32 n)
{
    u32 direction = sprite_direction(n), y;
    if (sprite_turning(n)) {
        sprite_frame(n) = 2;
        sprite_direction(n) ^= sprite_turning(n) >= 5;
    }
    if (TABLE(SprMain_Walker_Table)[WALKER_TRAITS + sprite_id(n)] & 0x40) {
        y = sprite_y(n);
        set_sprite_y(n, y - 0x10 + (sprite_frame(n) & 1));      /* up and down with its steps */
        smw_draw_two_tiles(n);
        set_sprite_y(n, y);
        if (sprite_id(n) >= 8) smw_draw_wing(n);
    } else
        smw_draw_one_tile(n, 0);
    sprite_direction(n) = (u8)direction;
}

/* For small Koopas that a kick can knock out: the player's touch. */
static void touch_small_koopa(u32 n)
{
    if (sprite_id(n) == 2) { smw_touches_player(n); return; }
    sprite_traits_4(n) |= 0x80;
    if (smw_touches_player(n)) sprite_code(AT_SMW_SprKnockOffByKick, n);
    sprite_traits_4(n) &= 0x7F;
}

static u32 walk_on_ground(u32 n)
{
    u32 time = 6000;
    u32 traits = TABLE(SprMain_Walker_Table)[WALKER_TRAITS + sprite_id(n)];

    smw_leave_if_off_screen(n, 0);
    time += smw_move_and_fall(n);
    n = this_sprite;
    smw_animate_two_frames(n);
    if (sprite_blocked(n) & ON_GROUND) {
        smw_set_ground_speed(n);
        sprite_misc_151C(n) = 0;
        if (traits & 4 && !(sprite_misc_1570(n) & 0x7F)) {
            u32 direction = sprite_direction(n);
            smw_face_player(n);
            if (sprite_direction(n) != direction) sprite_turning(n) = 8;
        }
        if (traits & 8) jump_over_shells(n);
    } else {
        if (traits & 0x80) smw_animate_two_frames(n); else sprite_misc_1570(n) = 0;
        if (traits & 2 && !(sprite_misc_151C(n) | sprite_timer_1558(n) | sprite_misc_1528(n) | sprite_misc_1534(n))) {
            smw_turn_sprite(n);                                     /* back from the edge */
            sprite_misc_151C(n) = 1;
        }
    }
    if (sprite_misc_1528(n)) touch_small_koopa(n); else smw_touches_player(n);
    time += smw_touch_sprites(n);
    smw_turn_if_blocked(n);
    smw_draw_walker(n);
    return time;
}

static u32 walk(u32 n)
{
    const u8 *table = TABLE(SprMain_Walker_Table);
    if (sprite_blocked(n) & ON_GROUND) {
        u32 at = sprite_direction(n) + (table[WALKER_TRAITS + sprite_id(n)] & 1) * 2, speed = table[at];
        if ((speed ^ sprite_slope(n)) & 0x80) speed += sprite_slope(n);         /* slower uphill */
        sprite_x_speed(n) = (u8)speed;
    }
    if ((sprite_direction(n) + 1) & sprite_blocked(n) & WALLS) sprite_x_speed(n) = 0;
    if (sprite_blocked(n) & AT_CEILING) sprite_y_speed(n) = 0;
    return walk_on_ground(n) + 700;
}

static u32 run_walker(u32 n)
{
    u32 time;
    if (!frozen) return walk(n);
    smw_touches_player(n);
    time = smw_touch_sprites(n) + 4700;
    smw_draw_walker(n);
    return time;
}

/* ================================================================ glue */
ROUTINE(SMW_SprAnimateTwoFrames, RTS, 222) { smw_animate_two_frames(c->X); return DONE; }
ROUTINE(SMW_SprDrawWalker, RTS, 0)
{
    spend_time(c, TABLE(SprMain_Walker_Table)[WALKER_TRAITS + sprite_id(c->X)] & 0x40 ? 4000 : 2900);
    smw_draw_walker(c->X);
    return DONE;
}
ROUTINE(SMW_WalkerMoveOnGround, RTS, 0) { spend_time(c, walk_on_ground(c->X)); c->X = this_sprite; return DONE; }
ROUTINE(SMW_SprMain_Walker, RTS, 0) { spend_time(c, run_walker(c->X)); c->X = this_sprite; return DONE; }
