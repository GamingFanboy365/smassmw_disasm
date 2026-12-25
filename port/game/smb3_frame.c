/* Super Mario Bros. 3: one frame of a level, and levels that scroll by themselves (airships, tanks ...). */
#include "smb3_objects.h"

/* ---------------------------------------------------------------- scrolling along a route */

/* A level's route is a list of steps.  A step either sets the acceleration for some time, or it is a wave: a part of
 * another list, done a number of times. */
#define scroll_kind          V(0x1A01)          /* 0 and 1: along a route */
#define route                V(0x1A02)
#define route_step           V(0x1A03)
#define wave                 V(0x1A04)
#define wave_count           V(0x1A05)          /* times to go; $80 and more: for ever */
#define wave_step            V(0x1A06)
#define goes_left            V(0x1A07)
#define step_time            V(0x1A08)
#define speed_wait           V(0x1A09)          /* the speed changes every fourth frame */
enum { X_AXIS = 0, Y_AXIS = 1 };
#define view_page(axis)      V(0x1A0A + (axis))
#define view_place(axis)     V(0x1A0C + (axis))
#define view_speed(axis)     V(0x1A0E + (axis)) /* 1/16 pixels per frame, signed */
#define view_part(axis)      V(0x1A10 + (axis))
#define view_moved           V(0x1A12)          /* pixels in this frame */
#define may_leave            V(0x1A14)
#define scroll_flags         V(0x05F3)          /* bit 7: ended */

#define ROUTES(a)            in_rom(TABLES | (a))
#define ROUTE_START          ROUTES(0x825C)   /* wave after the last step */
#define ROUTE_STEPS          ROUTES(0x8271)   /* wave << 4, or acceleration: X << 2 | Y */
#define ROUTE_TIMES          ROUTES(0x835F)
#define SPEED_CHANGE         ROUTES(0x844D)
#define SWAY_END             ROUTES(0x8450)
#define WAVE_START           ROUTES(0x8458)
#define WAVE_STEPS           ROUTES(0x8462)
#define WAVE_TIMES           ROUTES(0x8490)

/* Y: a jump through a table saves it in $03 later on. */
static void move_view(Cpu *c, u32 axis)
{
    u32 part = view_part(axis) + ((view_speed(axis) << 4) & 0xFF), by = (u32)((s8)view_speed(axis) >> 4) + (part >> 8);
    view_part(axis) = (u8)part;
    set_split_word(0x1A0C + axis, 0x1A0A + axis, split_word(0x1A0C + axis, 0x1A0A + axis) + by);
    view_moved = (u8)by;
    c->Y = view_speed(axis) & 0x80 ? 0xFF : 0;
}

/* The screen's edges take the player along. */
static void push_player(Cpu *c)
{
    V(0x05FC) = 1;
    c->Y = in_air;
    if (!in_air) {
        may_leave = 1;
        if (route >= 0x13) {
            V(0x0427) = 4;
            if (object_y_page(0) == 1 && player_y >= 0x70) may_leave = 0;
        }
        c->Y = may_leave;
    }
    u32 speed = view_speed(X_AXIS);
    if (player_screen_x <= 0x0F || player_screen_x >= 0xE0) {
        if (!((speed ^ player_x_speed) & 0x80)) object_x_part(0) = 0;
        if (!(((speed - player_x_speed - 1) ^ player_screen_x) & 0x80)) player_x_speed = (u8)speed;
    } else if (!may_leave) move_object_x(0, view_moved);
    goes_left = (u8)(speed >> 7);
    if (!player_x_speed || (player_x_speed ^ speed) & 0x80) return;
    c->Y = view_moved & 0x80 ? 0xFF : 0;
    if (view_moved) {
        move_object_x(0, (u32)(s8)view_moved);
        object_x_part(0) = 0;
    }
}

/* Takes the next step.  0: the route has ended. */
static int next_step(void)
{
    for (int first = 1; ; first = 0) {
        if (step_time) return 1;
        if (!first || !wave_count) {
            V(0x00DA) = Y_AXIS;
            if (route_step == ROM(AutoScrollState_00_1A03Limit)[route]) {
                if (route >= 0x13) scroll_flags = 0x80 | scroll_flags >> 1;
                view_speed(X_AXIS) = 0;
                if (!ROUTE_START[route]) { view_speed(Y_AXIS) = view_part(X_AXIS) = 0; return 0; }
                wave = ROUTE_START[route];
                wave_count = 0xFF;
            } else {
                route_step++;
                if (ROUTE_STEPS[route_step] < 0x10) { step_time = ROUTE_TIMES[route_step]; return 1; }
                wave = ROUTE_STEPS[route_step] >> 4;
                wave_count = ROUTE_TIMES[route_step];
            }
            wave_step = WAVE_START[wave];
        }
        if (wave_step == WAVE_START[wave + 1]) {
            wave_step = WAVE_START[wave];
            if (!(wave_count & 0x80) && !--wave_count) continue;
        }
        wave_step++;
        step_time = WAVE_TIMES[wave_step] ? WAVE_TIMES[wave_step] : ROUTE_TIMES[wave_step];
        return 1;
    }
}

static void change_speed(Cpu *c)
{
    u32 step = wave_count ? WAVE_STEPS[wave_step] : 0x80, level = V(0x02BF), n = 8;
    step_time--;
    if (step & 0x80) step = ROUTE_STEPS[route_step];
    view_speed(X_AXIS) += SPEED_CHANGE[step >> 2 & 3];
    view_speed(Y_AXIS) += SPEED_CHANGE[step & 3];
    c->Y = step & 3;
    speed_wait = 4;
    if (level == 3) n = world;
    else if (level != 4) return;
    V(0x0351) += 2;                             /* the clouds of the airships sway */
    if (V(0x0351) >= SWAY_END[n]) V(0x0351) &= SWAY_END[n];
    if (V(0x0350) != 0x23) call_far(c, AT_SMB3_RandomBackdropFlash);
    for (u32 k = 0; k < 4; k++) set_word(0x035D - 2 * k, word(0x0212) >> k);
    V(0x0427) = 7;
}

static void scroll_by_itself(Cpu *c)
{
    if (puff_time | V(0x0551) | time_stopped) {
        if (route >= 0x13) scroll_flags = 0x80;
        return;
    }
    scroll_flags = 0;
    if (speed_wait) speed_wait--;
    if (scroll_kind > 1) { call_near(c, AT_SMB3_RunAutoScrollState); return; }
    jump_through(c, AT_SMB3_RunAutoScrollState_Ptrs, scroll_kind);
    move_view(c, X_AXIS);
    c->X = X_AXIS;
    if (route == 0x11) call_near(c, AT_SMB3_AutoScrollCycle07C9);
    if (route == 0x0E) {
        c->CF = 1;                              /* from the comparison; the callee adds it to a place */
        call_near(c, AT_SMB3_AutoScrollSetPlayerTileMask);
    }
    push_player(c);
    if (speed_wait & 1) return;
    move_view(c, Y_AXIS);
    if (speed_wait >= 2) return;
    c->Y = route;
    if (next_step()) change_speed(c);
}

/* ---------------------------------------------------------------- the flame of a rocket engine */

#define ticks                V(0x0565)
enum { FLAME = 0xD0, FLAME_LOOK = 0x2C };       /* four tiles: left, left below, right, right below */
#define FLAME_PLACES         in_rom(c->DB | 0xC5CB)

static void rocket_flame(Cpu *c, u32 n)
{
    delete_if_far(c, n);
    if (hidden_rows(n)) return;
    place_on_screen(n);
    u32 x = object_x_place(OBJECT(n)) - scroll_x, top = screen_y(n), down = ticks >> 1 & 1, wide = ticks >> 2 & 1;
    Sprite *s = sprite_at(first_sprite(n));
    u8 *size = &V(SPRITE_SIZES + first_sprite(n) / 4);
    set_word(0x00D8, x + 2 * wide);
    set_word(0x00DA, x);
    scratch(0) = (u8)top;
    scratch(2) = (u8)(FLAME_LOOK | (down ? UPSIDE_DOWN : 0));
    c->Y = first_sprite(n) / 4 & 0xFF;
    c->A = (first_sprite(n) / 4 & 0xFF00) | (x >> 8 & 1);
    for (u32 k = 0; k < 4; k++) {               /* left, right, left below, right below */
        u32 right = k & 1, below = k >> 1;
        s[k].x = (u8)(screen_x(n) + (right ? 0 : 2 * wide));
        s[k].y = (u8)(top + FLAME_PLACES[down + 2 * right] + 8 * below);
        s[k].tile = (u8)(FLAME + 2 * right + (below ^ down));
        s[k].look = (u8)(scratch(2) | (right || !wide ? 0 : MIRRORED));
        size[k] = V(right ? 0x00DB : 0x00D9) & 1;
    }
}

/* ---------------------------------------------------------------- a frame */

#define leaves_level         V(0x0014)
#define scrolls_by_itself    V(0x0580)
#define tiles_wanted         V(0x0028)          /* a list of tiles from the cartridge */

/* All of a frame without a door or a pause.  Where it goes on. */
static u32 level_frame(Cpu *c)
{
    if (!player_state) {
        c->Y = scroll_way;
        V(0x00B7) = scroll_x_low;
        if (vertical_level) V(0x00B7) = (V(0x0216) & 0xF0) | V(0x0013);
        set_a(c, vertical_level ? V(0x00B7) : scroll_page);
        call_far(c, AT_SMB3_SetTileColumnsFromScroll);
        if (!vertical_level) { V(0x0024)--; V(0x0023)++; }
    }
    call_far(c, AT_SMB3_ClearOAMBuffer);
    call_far(c, AT_SMB3_UpdateScrollTiles);
    V(0x0780) = V(0x0781) = 0;
    call_far(c, AT_SMB3_PlayerMain);
    if (an_object_asks_hardware())              /* right after that call */
        return AT_SMB3_LevelFrame_AfterPauseCheck_CallClearOAMBuffer + 0x12;
    if (player_state != 3) {
        call_far(c, AT_SMB3_UpdateObjects);
        call_far(c, AT_SMB3_UpdateScorePopups);
        call_far(c, AT_SMB3_UpdateLevelEffects);
        if (V(0x034E)) call_far(c, AT_SMB3_UpdateDoorEnterAnim);
        if (scrolls_by_itself) scroll_by_itself(c);
    }
    if (leaves_level) {
        V(0x0747 + current_player) = power_up;
        V(0x07BE) = 0;
    }
    call_far(c, AT_SMB3_ProcessBlockChange);
    if (leaves_level) return AT_SMB3_LevelFrame_AfterPauseCheck_CallProcessBlockChange + 4;     /* right after that call */
    int list = 1;
    if (V(0x0380) == 0xFF && !V(0x03EE) && !V(0x037B) && !tiles_wanted) {
        list = V(0x041C);
        if (!list) {
            call_far(c, AT_SMB3_UpdateStatusBar);
            list = V(0x05F2);
        }
        if (list) call_far(c, AT_SMB3_Run041CState);
    }
    if (list) V(0x3954) = 0;
    V(0x037B) = 0;
    return AT_SMB3_LevelFrameLoop;
}

/* ================================================================ glue */

ROUTINE(SMB3_LevelFrame_AfterPauseCheck, RTL, 1800)
{
    if (beside_emulator() || V(0x037A) || V(0x028C) == 3 || transition || leaves_level) return GENERATED;
    stays_in_loop();
    return level_frame(c);
}

ROUTINE(SMB3_UpdateAutoScroll, RTL, 2600)
{
    if (c->DB != TABLES) return GENERATED;
    scroll_by_itself(c);
    return DONE;
}

ROUTINE(SMB3_ObjMain_AA, RTL, 4200) { rocket_flame(c, c->X); return DONE; }
