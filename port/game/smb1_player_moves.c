/* Super Mario Bros. / The Lost Levels: buttons, walking, jumping, swimming, climbing, falling
 * down, and the wind of The Lost Levels. */
#include "smb1.h"

/* ---------------------------------------------------------------- wind (The Lost Levels) */

#define wind_blows           V(0x0F04)
#define leaf_x(n)            V(0x0F0C + (n))
#define leaf_y(n)            V(0x0F18 + (n))
enum { LEAVES = 12 };

static void start_wind(void)
{
    for (u32 n = 0; n < LEAVES; n++) {
        leaf_x(n) = rom8(AT_SMBLL_WindLeafX + n);
        leaf_y(n) = rom8(AT_SMBLL_WindLeafY + n);
    }
    V(0x0F4B) = 0x10;
    sound_1 |= 0x10;
    wind_blows = 1;
}

static void stop_wind(void)
{
    V(0x0F4B) = 0;
    sound_1 |= 0x20;
    wind_blows = 0;
}

void draw_wind(void)
{
    u32 sprite = 0;

    if (scene_frozen || !wind_blows) return;
    for (u32 n = 0; n < LEAVES; n++) {
        u32 speed = rom8(AT_SMBLL_WindLeafSpeed + n), x = leaf_x(n) + speed;
        leaf_x(n) = (u8)(x + speed + (x >> 8));     /* the carry goes in again */
        leaf_y(n) += speed;
    }
    for (u32 n = 0; n < LEAVES; n++) {
        u8 *s;
        while (V(SPRITES + 0x101 + sprite) != OFF_SCREEN_Y) {
            sprite = (sprite + 4) & 255;
            if (!sprite) return;                    /* none is free */
        }
        s = &V(SPRITES + 0x100 + sprite);
        s[0] = leaf_x(n);
        s[1] = leaf_y(n);
        s[2] = rom8(AT_SMBLL_WindLeafTiles + n);
        s[3] = 0x2A;
        V(SPRITE_SIZES + 0x100 + sprite) = 0;
        sprite = (sprite + 4) & 255;
    }
}

/* ---------------------------------------------------------------- moving */

#define spring_is_moving     V(0x070E)
#define pull                 V(0x0709)          /* how fast the player falls faster */
#define pull_falling         V(0x070A)          /* the same after letting go of the button */
#define climb_wait           V(0x0791)

static void move_player_by(int pixels)
{
    u32 x = (object_page(0) << 8 | object_x(0)) + (u32)pixels;
    object_x(0) = (u8)x;
    object_page(0) = (u8)(x >> 8);
}

static void move_player_sideways(void)
{
    u32 mask;

    V(0x06FF) = (u8)(spring_is_moving ? spring_is_moving : move_sideways(0));
    if (!lost_levels || !wind_blows || area_type != 1) return;
    mask = scratch(0) = frame & 0x80 ? 1 : 3;
    if (frame & mask) return;
    move_player_by(1);
    V(0x06FF)++;
}

static void walk_or_run(void)
{
    choose_animation_speed();
    if (pressed_sideways) walk_direction = pressed_sideways;
    change_player_speed(pressed_sideways);
    move_player_sideways();
}

static void fly(void)
{
    enum { FASTEST = EUROPE ? 5 : 4 };
    if (pressed_sideways) change_player_speed(pressed_sideways);
    move_player_sideways();
    if (player_action == DIES) pull = 0x28;
    if (!frozen && spring_is_moving) return;
    scratch(0) = pull;
    scratch(2) = FASTEST;
    move_by_gravity(0, 0);
}

static void jump_or_swim(void)
{
    /* The jump goes on while the button is held, and for the first pixel. */
    int holds = buttons_now & buttons_before & A_BUTTON;
    if ((s8)object_y_speed(0) >= 0 || (!holds && (u8)(V(0x0708) - object_y(0)) >= V(0x0706)))
        pull = pull_falling;
    if (swimming) {
        choose_animation_speed();
        if (object_y(0) < 0x14) pull = 0x18;        /* stay below the surface */
        if (pressed_sideways) walk_direction = pressed_sideways;
    }
    fly();
}

static void climb(void)
{
    int speed = (s8)object_y_speed(0);
    u32 part = object_y_part(0) + object_y_force(0);
    u32 y = (object_y_high(0) << 8 | object_y(0)) + (u32)speed + (part >> 8), way, step;

    object_y_part(0) = (u8)part;
    object_y(0) = (u8)y;
    object_y_high(0) = (u8)(y >> 8);
    scratch(0) = speed < 0 ? 0xFF : 0;

    /* To the other side of the vine, or off it. */
    way = pressed_sideways & V(0x0480);
    if (!way) { climb_wait = 0; return; }
    if (climb_wait) return;
    climb_wait = 0x18;
    step = 0;
    if (!(way & 1)) {
        if (screen_x(0) < 0x10) return;
        step = 2;
    }
    if (walk_direction != 1) step++;
    move_player_by((int16_t)(rom8(ROM(ClimbingSub_PlayerXTable) + step)
                             | rom8(ROM(ClimbingSub_PlayerPageTable) + step) << 8));
    walk_direction = pressed_sideways ^ 3;
}

/* ---------------------------------------------------------------- physics */

static void choose_climbing_speed(void)
{
    u32 pressed = pressed_up_down & V(0x0480), way = !pressed ? 0 : pressed & UP ? 1 : 2;
    u32 speeds = ROM(PlayerPhysicsSub) - 6;         /* two tables in front of the routine */

    if (way == 1 && !(frame & 7)) sound_0 = 0x30;
    object_y_force(0) = rom8(speeds + 3 + way);
    object_y_speed(0) = rom8(speeds + way);
    leg_time = object_y_speed(0) & 0x80 ? 8 : 4;
}

static void begin_jump(void)
{
    /* The faster the player runs, the higher the jump.  Different speeds in Europe, as there are fewer
     * frames in a second. */
    static const u8 speeds[4] = {EUROPE ? 0x0A : 0x09, EUROPE ? 0x12 : 0x10, EUROPE ? 0x1D : 0x19, EUROPE ? 0x22 : 0x1C};
    int luigi = lost_levels && current_player;
    u32 kind = 0;

    V(0x078A) = 0x20;
    object_y_part(0) = object_y_force(0) = 0;
    V(0x0707) = object_y_high(0);
    V(0x0708) = object_y(0);
    player_state = JUMPS;
    if (swimming)
        kind = V(0x027D) ? 6 : 5;                   /* 6: inside a whirlpool */
    else
        while (kind < 4 && speed_now >= speeds[kind]) kind++;
    V(0x0706) = 1;
    pull = rom8((luigi ? AT_SMBLL_JumpMForceDataLuigi : ROM(JumpMForceData)) + kind);
    pull_falling = rom8((luigi ? AT_SMBLL_FallMForceDataLuigi : ROM(FallMForceData)) + kind);
    object_y_force(0) = rom8(ROM(InitMForceData) + kind);
    object_y_speed(0) = rom8(ROM(PlayerYSpdData) + kind);
    if (swimming) {
        sound_0 = 0x0E;
        if (object_y(0) < 0x14) object_y_speed(0) = 0;
    } else
        sound_1 = lost_levels ? sound_1 | 1 : 1;
}

static void choose_speeds(void)
{
    int pressed_jump = buttons_now & ~buttons_before & A_BUTTON;

    if (player_state == CLIMBS) { choose_climbing_speed(); return; }
    if (!spring_is_moving && pressed_jump
            && (player_state == STANDS || (swimming && (V(0x078A) || (s8)object_y_speed(0) >= 0))))
        begin_jump();
    choose_speed_limits(lost_levels);
}

static void move_player(void)
{
    if (player_small)
        crouching = 0;
    else if (player_state == STANDS)
        crouching = pressed_up_down & DOWN;
    choose_speeds();
    if (size_changes) return;
    if (player_state != CLIMBS) climb_wait = 0x18;
    switch (player_state) {
    case STANDS: walk_or_run(); break;
    case JUMPS:  jump_or_swim(); break;
    case FALLS:  pull = pull_falling; fly(); break;
    case CLIMBS: climb(); break;
    }
}

/* ---------------------------------------------------------------- the hidden debug controls */

#define flies_freely         V(0x0E73)

static void set_clock(u32 digit) { V(0x07E9) = V(0x07EA) = V(0x07EB) = (u8)digit; }

/* Only with a byte in the save RAM that the game itself never sets.  Returns whether the player has been moved. */
static int debug_controls(Cpu *c)
{
    u32 steps = lost_levels ? AT_SMBLL_DebugPlayerControls_PlayerXTable : AT_SMB1_PlayerEntrance_Data;
    u32 held = V(0x0FF4), pad = V((lost_levels ? 0x0FFA : 0x0FF8) + V(0x0EC3)), way;

    if (pad & 0xC0) {
        player_small = 0;
        power_up = pad & 0x80 ? 1 : 2;
    }
    if (V(0x0FF6) & 0x20) {                         /* Select */
        flies_freely ^= 0x20;
        ignore_level = flies_freely >> 5;
    }
    if (!flies_freely) return 0;
    star_time = 0x10;

    if ((V(0x0FF8 + (lost_levels ? 0 : current_player)) & 0x10) && !(frame & 7)) {
        if (held & RIGHT)
            set_clock(9);
        else if (held & LEFT) {
            set_clock(0);
            flies_freely = 0;
        } else if (!(held & DOWN) && (held & UP))
            gain_life();
        return 1;
    }
    if (!(frame & 7) && (V(lost_levels ? 0x0FF6 : 0x0FF4) & 0x80)) {
        player_small ^= 1;
        power_up ^= 2;
        call_far(c, ROM(LoadBackdropAndPlayerPalette));
    }
    way = held & (RIGHT | LEFT);
    if (way) {
        walk_direction = pressed_sideways;
        move_player_by((int16_t)(rom8(steps + way - 1) | rom8(steps + way + 1) << 8));
    }
    way = held >> 2 & 3;
    if (way) {
        u32 y = (object_y_high(0) << 8 | object_y(0)) + rom8(steps + way - 1) + (rom8(steps + way + 1) << 8);
        object_y(0) = (u8)y;
        object_y_high(0) = (u8)(y >> 8);
    }
    return 1;
}

/* ---------------------------------------------------------------- control */

/* The player has left the screen at the bottom. */
static void fall_out_of_screen(Cpu *c)
{
    u32 depth = object_y_high(0), limit = 4;
    int from_clouds = !V(0x0759) && V(0x0743);      /* unless the time is up */

    scroll_locked = 1;
    if (!from_clouds && player_action != DIES) {
        if (!V(0x0712)) {
            V(0x0712) = 1;
            music = 9;
            scene_frozen = (u8)depth;
            if (lost_levels)
                sound_1 |= 0x20;                    /* no more wind */
            else {
                player_small = depth = 1;
                power_up = 0;
            }
        }
        limit = 6;
    }
    scratch(7) = (u8)limit;
    if ((s8)(depth - limit) < 0) return;
    if (from_clouds) {                              /* back to the ground */
        V(0x0758) = 0;
        leave_by_vine(c);
        V(0x0752)++;
    } else if (!V(0x07B1))
        player_action = LOSES_LIFE;
}

static void run_control(Cpu *c)
{
    if (player_action != DIES) {
        /* No control below the screen, except in water. */
        if (area_type == UNDER_WATER && (object_y_high(0) != 1 || object_y(0) >= 0xD0)) V(0x0FF4) = 0;
        buttons_now = V(0x0FF4) & (A_BUTTON | B_BUTTON);
        pressed_sideways = V(0x0FF4) & (RIGHT | LEFT);
        pressed_up_down = V(0x0FF4) & (UP | DOWN);
        if ((pressed_up_down & DOWN) && player_state == STANDS && pressed_sideways)
            pressed_sideways = pressed_up_down = 0;
    }
    if (!sram[7] || !debug_controls(c)) move_player();

    object_box_type(0) = player_small ? 1 : crouching ? 2 : 0;
    if (object_x_speed(0)) facing = object_x_speed(0) & 0x80 ? 2 : 1;
    follow_player();
    find_hidden_parts(0, 0);
    find_screen_position(0, 0);
    make_box(0, 0);
    touch_level(c);

    if (object_y(0) >= 0x40 && player_action >= SLIDES_DOWN && player_action != WALKS_TO_CASTLE
            && player_action != WALKS_IN) {
        if (lost_levels && player_action == DIES) wind_blows = 0;
        player_look = (player_look & 0xCE) | (player_action == DIES ? 0x30 : 0x20);     /* in front of the level or not */
    }
    if ((s8)(object_y_high(0) - 2) >= 0) fall_out_of_screen(c);
}

void control_player(Cpu *c)
{
    V(0x0B7A) = 0;
    run_control(c);
}

/* The game walks for the player. */
void press_buttons(Cpu *c, u32 buttons)
{
    V(0x0FF4) = (u8)buttons;
    V(0x0B7A) = 1;
    run_control(c);
}

/* ================================================================ glue */

BOTH_GAMES(PlayerCtrlRoutine, RTS, 24000)
{
    control_player(c);
    return DONE;
}

BOTH_GAMES(AutoControlPlayer, RTS, 3000)
{
    u32 way_in = V(0x0752);
    press_buttons(c, reg_a(c));
    set_a(c, V(0x0752) != way_in ? 0 : player_action == LOSES_LIFE ? LOSES_LIFE : object_y_high(0));
    return DONE;
}

BOTH_GAMES(PlayerMovementSubs, RTS, 3490)
{
    move_player();
    return DONE;
}

/* Called for each frame that an invisible object with one of these numbers is on the screen. */
ROUTINE(SMBLL_WindOn_Near, RTS, 2000)
{
    start_wind();
    return DONE;
}

ROUTINE(SMBLL_WindOff_Near, RTS, 200)
{
    stop_wind();
    return DONE;
}
