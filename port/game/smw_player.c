/* Super Mario World: the player's turn in a level. */
#include "smw_player.h"

/* ---------------------------------------------------------------- looking around with L and R */
#define look_x               word(0x142A)       /* where the player is on the screen when the camera is still */
#define look_way             V(0x13FE)          /* 0 middle, 2 left, 4 right */
#define looks                V(0x13FD)
#define look_time            V(0x1401)

/* Returns the way that the camera goes, or -1 if L or R have not been held for long enough. */
static int start_to_look(void)
{
    u32 way = (buttons_2_held & 0x30) >> 3, limit;
    if (buttons_2_held & 0xCF || buttons_held || !way || way == 6) { look_time = 0; return look_way; }
    if (++look_time < 0x10 || look_x == rom_word(PLAYER_TABLE(0xF6CB, 0xF708), way)) return look_way;
    V(0x142A) &= ~1;
    looks++;
    limit = way == 2 ? (V(0x5E) - 1u) & 0xff : 0;
    if (limit << 8 != camera_x) sound_4 = 0x0E;
    look_way = (u8)way;
    look_time = 0;
    return (int)way;
}

static void look_around(void)
{
    u32 way, x;
    if (!V(0x1411)) return;
    way = look_way;
    frozen = looks;
    if (!looks) {
        if (V(0x1400)) {
            way = V(0x1400);
            look_way = 0;
            look_time = 0;
        } else
            way = (u32)start_to_look();
    }
    V(0x13FF) = (u8)(player_direction << 1);
    x = look_x;
    if (x == rom_word(PLAYER_TABLE(0xF6CB, 0xF708), way)) looks = 0;
    else {
        x += rom_word(PLAYER_TABLE(0xF6BF, 0xF6FC), way);
        way = V(0x13FF);
        if ((x & 0xffff) == rom_word(PLAYER_TABLE(0xF6B3, 0xF6F0), way)) { look_way = 0; looks = 0; }
    }
    set_word(0x142A, x);
    V(0x1400) = 0;
    last_y = way;
}

/* ---------------------------------------------------------------- the player in control */
static void check_below_screen(void)
{
    u32 top = (camera_y - 0x80) & 0xffff;
    if (!((top - player_y) & 0x8000)) set_player_y(top);
    if ((V(0x81) - 1) & 0x80) return;
    if (V(0x1B95)) call_near(&cpu, AT_SMW_PlayerGoalSequence_EndLevel);
    else call_far(&cpu, AT_SMW_StartPlayerDeath);
}

/* Whether the rest is left to generated code: the walk to the goal, and rooms that turn. */
static int is_special(void) { return player_action || goal_time || (arena & 0x81) == 0x80; }

static void run_player(void)
{
#if !EUROPE
    /* A counter that is left from testing: L held and A pressed. */
    if (buttons_2_held & 0x20 && buttons_2_new == 0x80 && ++V(0x1E01) >= 3) V(0x1E01) = 0;
#endif
    look_around();
    if (frozen) return;
    V(0x13E8) = 0;
    V(0x13DE) = 0;
    if (V(0x18BD)) {                            /* stunned */
        V(0x18BD)--;
        player_x_speed = 0;
        player_pose = 0x0F;
        return;
    }
    if (player_y_speed & 0x80 && player_blocked & AT_CEILING) player_y_speed = 0;
    smw_move_player();
    smw_player_touches_level();
    check_below_screen();
    smw_control_player();
}

/* ---------------------------------------------------------------- timers */
static void count_down(void)
{
    u32 time, music = V(0x0DDA);
    game_frame++;
    for (u32 k = 0x13; k; k--) if (V(0x1495 + k)) V(0x1495 + k)--;
    if (game_frame & 3) return;
    if (V(0x1425)) {                            /* a bonus game ends */
        if (V(0x14AB) == 0x44) V(0x1DFB) = 0x14;
        if (V(0x14AB) == (EUROPE ? 8 : 1)) game_mode = 0x0B;
    }
    time = coin_switch_time < silver_switch_time ? silver_switch_time : coin_switch_time;
    if (!(music & 0x80) && time == 1) {         /* back to the level's music */
        time = V(0x190C);
        if (!time) V(0x1DFB) = (u8)music;
    }
    last_y = time;
    if (music != 0xFF && time == (EUROPE ? 0x18 : 0x1E)) sound_4 = 0x24;        /* nearly over */
    for (u32 k = 6; k; k--) if (V(0x14A8 + k)) V(0x14A8 + k)--;
}

/* ================================================================ glue */
ROUTINE(SMW_ProcessPlayer, RTS, 0)
{
    u32 bank = c->DB;
    if (V(0x1434) || goal_time) return GENERATED;       /* the circle at a level's end */
    V(0x78) = 0;
    if (V(0x13CB) & 0x80) { call_far(c, AT_SMW_GiveStarPower); V(0x13CB) = 0; }
    last_y = 0;
    if (!V(0x13FB)) {
        if (!frozen) count_down();
        spend_time(c, frozen ? 1886 : game_frame & 3 ? 2206 : 3046);
        if (is_special()) return AT_SMW_ProcessPlayer_CallRunPlayerState;
        if (!frozen) spend_time(c, layer_flags & 0x80 ? 37200 : 23200);
        smw_table_entry(AT_SMW_RunPlayerState_Ptrs, 0);
        scratch(3) = (u8)last_y;
        run_player();
        if (buttons_new & 0x20) {
            c->DB = 0x320000;
            call_far(c, AT_SMW_DropReserveItem);
            c->DB = bank;
        }
    }
    V(0x1402) = 0;
    return DONE;
}
