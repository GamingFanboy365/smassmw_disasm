/* Super Mario World: one frame of a level (game mode $14). */
#include "smw.h"

#define message              V(0x1426)
#define bonus_game           V(0x1425)
#define bonus_game_time      V(0x14AB)
#define goal_time            V(0x1493)
#define player_does          V(0x0071)          /* 0: as the buttons say; dies, uses a pipe, a door ... */
#define pause_wait           V(0x13D3)
#define paused               V(0x13D4)
#define sound_1              V(0x1DF9)
#define screen_kind          V(0x0D9B)          /* bit 7: a boss room with a turning background */
#define shake_time           V(0x1887)
enum { NO_DUCKING = 4, NO_JUMP = 0x40, START = 0x10, SELECT = 0x20 };
#if EUROPE
#define SHAKE                cart_table(0x30A252)
enum { BONUS_NO_BUTTONS = 0x48, BONUS_WALKS_OUT = 0x24 };
#else
#define SHAKE                cart_table(0x30A1E1)
enum { BONUS_NO_BUTTONS = 0x40, BONUS_WALKS_OUT = 0x1C };
#endif

/* The buttons that count, and the pause. */
static void look_at_buttons(Cpu *c)
{
    u32 busy = bonus_game;                      /* like the original, any number that is not 0 */
    if (busy) {
        busy = bonus_game_time;
        if (busy && busy < BONUS_NO_BUTTONS) {
            for (u32 k = 0; k < 4; k++) V(0x15 + k) = 0;
            if (busy < BONUS_WALKS_OUT) {
                set_a(c, busy);
                call_near(c, AT_SMW_SetPlayerGoalPose);
                player_does = busy = 0x0D;
            }
        }
    }
    if (busy | player_does | goal_time) {
        V(0x15) &= (u8)~NO_DUCKING;
        V(0x16) &= (u8)~NO_JUMP;
        V(0x18) &= (u8)~NO_JUMP;
    }
    if (pause_wait) pause_wait--;
    else if (V(0x16) & START && !goal_time && player_does < 9) {
        pause_wait = 60;
        paused ^= 1;
        sound_1 = paused ? 0x11 : 0x12;
    }
}

/* The status bar and the player, with the screen shaking.  The sprites have to wait for what comes at the end of the status
 * bar: that shows a boss, and the colours, as they were in the last frame. */
static int run_objects(Cpu *c)
{
    wram[c->S--] = V(0x1C);                     /* without the shaking */
    wram[c->S--] = V(0x1D);
    set_word(0x1888, 0);
    if (shake_time) {
        u32 k = shake_time-- & 3, low;
        V(0x1888) = SHAKE[k];
        low = V(0x1C) + V(0x1888);
        V(0x1C) = (u8)low;
        V(0x1889) = SHAKE[4 + k];
        V(0x1D) += (u8)(V(0x1889) + (low >> 8));
        c->Y = k;
    }
    call_near(c, AT_SMW_UpdateStatusBar);
    call_far(c, AT_SMW_DrawPlayer);
    set_word(0xD1, word(0x94));
    set_word(0xD3, word(0x96));
    call_near(c, AT_SMW_ProcessPlayer);
    return AT_SMW_GM_Level_RunObjects_CallUpdateStatusBar + 0x0D;       /* the call of SMW_RunSprites */
}

/* ================================================================ glue */

ROUTINE(SMW_GM_Level, RTS, 1600)
{
    if (beside_emulator() || message || paused) return GENERATED;
    look_at_buttons(c);
    if (paused) return DONE;
    if (screen_kind & 0x80) call_near(c, AT_SMW_UpdateMode7Level);
    else {
        call_far(c, 0x7F8000);                  /* hides all sprites: code in work RAM, made by the game */
        call_far(c, AT_SMW_UpdateScreenScroll);
        call_far(c, AT_SMW_RunLayerScrollCommands);
        call_far(c, AT_SMW_UpdateLevelScrollStrips);
        call_far(c, AT_SMW_UpdateAnimatedTiles);
    }
    return run_objects(c);
}
