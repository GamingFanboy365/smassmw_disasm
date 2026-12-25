/* Super Mario Bros. / The Lost Levels: one frame of a level, scrolling, and what the player's code
 * is doing: entering and leaving, pipes, vines, changing size, dying, the end of a level. */
#include "smb1.h"

/* ---------------------------------------------------------------- scrolling */

#define scroll_now           V(0x0775)          /* pixels this frame */
#define scroll_wanted        V(0x06FF)          /* how far the player moved */
#define new_columns          V(0x073D)          /* pixels scrolled since the last new part of the level */
#define carried_along        V(0x03A1)          /* by a platform */

static void find_right_edge(void)
{
    u32 x = (left_edge_page << 8 | left_edge_x) + 255;
    right_edge_x = (u8)x;
    right_edge_page = (u8)(x >> 8);
}

static void keep_on_screen(void)
{
    u32 hidden = scratch(0) = (u8)hidden_columns(0);
    if (hidden & 0xA0) {
        u32 right = !(hidden & 0x80);
        u32 x = ((right ? right_edge_page : left_edge_page) << 8 | (right ? right_edge_x : left_edge_x))
            - rom8(ROM(ScrollHandler_NoScroll_PlayerXTable) + right);
        object_x(0) = (u8)x;
        object_page(0) = (u8)(x >> 8);
        if (pressed_sideways != rom8(ROM(ScrollHandler_NoScroll_0CLimit) + right)) object_x_speed(0) = 0;
    }
    carried_along = 0;
}

/* The Lost Levels would first wait until $0F01 is 0.  Nothing ever sets it. */
static void scroll_screen(u32 by)
{
    u32 x = (left_edge_page << 8 | left_edge_x) + by;

    scroll_now = (u8)by;
    new_columns += by;
    set_word(0x0EFD, (x & 0xFFFF) >> 1);        /* two layers of background */
    set_word(0x0EEE, (x & 0xFFFF) >> 2);
    left_edge_x = V(0x073F) = V(0x0042) = (u8)x;
    left_edge_page = V(0x0043) = scratch(1) = (u8)(x >> 8);
    scratch(0) = x >> 8 & 1;
    V(0x0778) = (V(0x0778) & 0xFE) | scratch(0);
    find_right_edge();
    V(0x07A1) = 8;
    keep_on_screen();
}

/* The screen follows once the player is far enough to the right, one pixel per frame
 * slower than they are until the middle is reached. */
void follow_player(void)
{
    u32 by = scroll_wanted += carried_along;

    if (scroll_locked || player_screen_x < 0x50 || V(0x078D) || (s8)(by - 1) < 0) {
        scroll_now = 0;
        keep_on_screen();
        return;
    }
    if (player_screen_x < 0x70 && by >= 2) by--;
    scroll_screen(by);
}

/* Reads the next part of the level when the screen has moved by 32 pixels. */
static void extend_level(Cpu *c)
{
    if (V(0x0773) == 6) return;
    if (!V(0x071F)) {
        if ((s8)(new_columns - 0x20) < 0) return;
        new_columns -= 0x20;
        V(0x1A00) = 0;
    }
    call_near(c, ROM(AreaParserTaskHandler));
}

/* ---------------------------------------------------------------- colours */

/* The star and the flower: four sets of 16 colours for each player. */
static void cycle_colours(u32 time)
{
    u32 from = ROM(StarCyclePalettes) + (time * 8 & 0x60) + (current_player ? 0x20 : 0);
    for (u32 n = 0; n < 0x20; n++) V(PLAYER_COLOURS + n) = rom8(from + n);
    V(0x1200) = 1;                              /* the palette has changed */
}

static void normal_colours(void)
{
    player_look = (player_look & 0xF1) | 0x0E;
}

/* ---------------------------------------------------------------- to another area */

#define how_to_enter         V(0x0752)          /* 0 walk in, 1 and 2 out of a pipe or up a vine, 3 fell down */
#define entered_by_vine      V(0x0758)
#define pipe_time            V(0x06DE)
#define behind_level         V(0x0E4F)
#define level_part          V(0x0760)

static void change_area(Cpu *c)
{
    V(0x0E7F) = scene_frozen = 1;
    if (lost_levels && V(0x02FF)) {
        c->X = 0;
        call_far(c, AT_SMBLL_DrawCloudPlatform);
    }
    V(0x0772) = 0;                              /* load it */
    V(0x0722) = 0;
}

static void next_area(Cpu *c, int finished_level)
{
    level_part++;
    if (lost_levels) {
        if (world == 8 && level_number == 4) {    /* World 9 is over */
            level_number = level_part = 0;
            world++;
            V(0x07FA) = 0xFF;
            V(0x07FB) = 1;
            hard_mode = 1;
        }
    } else if (finished_level) {
        V(0x075B) = 0;                          /* begin at the first page */
        call_near(c, AT_SMB1_TransposePlayers);
    }
    find_area();
    V(0x0757)++;
    change_area(c);
    if (lost_levels) V(0x075B) = 0;
}

static void leave_by_pipe(Cpu *c, u32 enter)
{
    if (--pipe_time) return;
    how_to_enter = (u8)enter;
    change_area(c);
}

void leave_by_vine(Cpu *c)
{
    how_to_enter = 2;
    change_area(c);
}

/* Walks to the middle of the pipe and stops there. */
static void walk_into_pipe(Cpu *c)
{
    u32 arrived = !(object_x(0) & 15);
    object_x_speed(0) = arrived ? 0 : 8;
    press_buttons(c, arrived ? 0 : RIGHT);
}

static void go_down_pipe(Cpu *c)
{
    behind_level = V(0x0218) = 1;
    if (frame & 1) object_y(0)++;
    follow_player();
    leave_by_pipe(c, V(0x06D6) ? 0 : area_type == 3 ? 2 : 1);
}

static void climb_out_of_screen(Cpu *c)
{
    if (!object_y_high(0) && object_y(0) < 0xE4) { leave_by_vine(c); return; }
    entered_by_vine = scene_frozen = 8;
    player_state = CLIMBS;
    press_buttons(c, UP);
}

/* Where the player comes from decides how a level begins. */
static void enter_level(Cpu *c)
{
    if (how_to_enter != 2) {
        if (object_y(0) < 0x30) { press_buttons(c, 0); return; }        /* falls in */
        if (V(0x0710) == 6 || V(0x0710) == 7) {     /* walks to a pipe that leads into the level */
            if (player_look & 0xF0) { press_buttons(c, RIGHT); return; }
            walk_into_pipe(c);
            if (--pipe_time) return;
            V(0x0E7F) = behind_level = 1;
            V(0x0769)++;
            next_area(c, 0);
            return;
        }
    } else if (!entered_by_vine) {                  /* rises out of a pipe */
        V(0x0E4E) = object_y(0);
        if (object_y(0) == 0xB0) V(0x0E4E) = sound_0 = 4;
        if (--object_y(0) >= 0x91) return;
    } else {                                        /* climbs up a vine that has grown to its full height */
        u32 climbs;
        if (V(0x0399) != 0x60) return;
        climbs = object_y(0) >= 0x99;
        if (climbs) {
            player_state = CLIMBS;
            V(0x05B4) = 8;
        }
        ignore_level = (u8)climbs;
        press_buttons(c, climbs ? UP : RIGHT);
        if (object_x(0) < 0x48) return;
    }
    V(0x0E4E) = 0;
    player_action = IN_CONTROL;
    walk_direction = 1;
    how_to_enter = ignore_level = entered_by_vine = 0;
}

/* ---------------------------------------------------------------- the player changes */

/* `frozen` counts down from $FF meanwhile. */
static void change_size(void)
{
    if (size_changes) return;
    leg_position = 0;
    size_changes++;
    player_small ^= 1;
}

static void change_is_over(Cpu *c)
{
    frozen = 0;
    call_far(c, ROM(LoadBackdropAndPlayerPalette));
    player_action = IN_CONTROL;
}

static void grow(Cpu *c)
{
    if (frozen == 0xF8) change_size();
    else if (frozen == 0xC4) change_is_over(c);
}

static void shrink(Cpu *c)
{
    if (frozen == 0xF0) change_size();
    else if (frozen == 0xC8) change_is_over(c);
    else if (frozen < 0xF0) control_player(c);
}

static void take_flower(Cpu *c)
{
    if (frozen == 0xC0) {
        change_is_over(c);
        normal_colours();
    } else
        cycle_colours((frozen ^ 0xFFu) << 1);
}

/* ---------------------------------------------------------------- the end of a level */

static void slide_down_flagpole(Cpu *c)
{
    if (enemy_id(EUROPE ? 9 : 5) == FLAGPOLE) {
        V(0x0713) = 0;
        press_buttons(c, object_y(0) < 0x9E ? DOWN : 0);
    } else
        player_action++;
}

static void darken_player(void)
{
    enum { RED = 0x001F, GREEN = 0x03E0, BLUE = 0x7C00 };
    for (u32 n = 0; n < 0x20; n += 2) {
        u32 colour = word(PLAYER_COLOURS + n);
        if (colour & BLUE) colour -= 0x0400;
        if (colour & GREEN) colour -= 0x0020;
        if (colour & RED) colour -= 0x0001;
        set_word(PLAYER_COLOURS + n, colour);
        set_word(0x00E4, colour);
    }
    V(0x1200)++;
}

/* Whether the player still has to walk. */
static int walk_into_castle(void)
{
    if (V(0x03FA)) {                                /* on the way to the door */
        u32 door;
        set_word(0x00E4, object_page(0) << 8 | object_x(0));
        V(0x02FE) = 0;
        door = (V(0x02FD) + word(0x03CC)) & 0xFFFF;
        if (door >= word(0x00E4)) return 1;
        V(0x03FA) = 0;
        V(0x02F7) = V(0x03CF) = 0x34;
    }
    if (V(0x03CF)) {                                /* turns round and opens it */
        picture_instead = V(0x03CF) >= 0x28 ? 0xF8 : 0xF0;
        if (player_small) picture_instead -= 0x10;
        V(0x03CF)--;
        object_x_speed(0) = V(0x0705) = 0;
        return 0;
    }
    scroll_locked = V(0x0254) = 1;
    darken_player();
    picture_instead = 0;
    if (V(0x03FB)) { V(0x03FB)--; return 1; }
    if (!V(0x0746)) V(0x0746)++;                    /* now the clock turns into points */
    return 0;
}

static void end_level(Cpu *c)
{
    if (walk_into_castle()) {
        press_buttons(c, RIGHT);
        if (object_y(0) >= 0xAE) scroll_locked = 0;
    }
    if (V(0x0746) != 5) return;
    /* Enough coins in the third level: the next world has its hidden extra life. */
    if (++level_number == 3 && V(0x0748) >= (lost_levels ? 16 : rom8(AT_SMB1_PlayerEndLevel_0748Limit + world)))
        V(0x075D)++;
    next_area(c, 1);
}

/* ---------------------------------------------------------------- one frame */

static void run_player(Cpu *c)
{
    switch (player_action) {
    case STARTS_LEVEL:    call_near(c, ROM(Entrance_GameTimerSetup)); break;
    case CLIMBS_VINE:     climb_out_of_screen(c); break;
    case ENTERS_PIPE:
        scene_frozen = behind_level = 1;
        walk_into_pipe(c);
        leave_by_pipe(c, 2);
        break;
    case GOES_DOWN_PIPE:  go_down_pipe(c); break;
    case SLIDES_DOWN:     slide_down_flagpole(c); break;
    case WALKS_TO_CASTLE: end_level(c); break;
    case LOSES_LIFE:      call_near(c, ROM(PlayerLoseLife)); break;
    case WALKS_IN:        enter_level(c); break;
    case IN_CONTROL:      control_player(c); break;
    case GROWS:           grow(c); break;
    case SHRINKS:         shrink(c); break;
    case DIES:            if (frozen < 0xF0) control_player(c); break;
    case TAKES_FLOWER:    take_flower(c); break;
    }
}

static void show_player(Cpu *c)
{
    find_hidden_parts(0, 0);
    find_screen_position(0, 0);
    draw_player(c);
}

static void run_level(Cpu *c)
{
    enum { ENEMIES_STOPPED = 0x7F };
    int fell_down;

    if (!lost_levels) {
        if (player_state == STANDS) scene_frozen = 0;
        V(0x0FF4) = V(0x0FF4 + current_player);
    }
    run_player(c);
    if (V(0x0772) < 3) return;                      /* another area has to be loaded */

    run_fireballs(c);
    slot = 0;
    if (scene_frozen != ENEMIES_STOPPED) {
        for (u32 n = 0; n != 10; n = (n + 1) & 255) {
            slot = (u8)n;
            if (scene_frozen == ENEMIES_STOPPED) break;
            c->X = n;
            call_near(c, ROM(EnemiesAndLoopsCore));
            n = c->X;                               /* a few of its ways end with another number: slots are skipped */
            if (!scene_frozen) show_points(n);
        }
        show_hits();
        if (scene_frozen) scene_frozen = ENEMIES_STOPPED;
    }

    show_player(c);
    for (int n = 1; n >= 0; n--) {
        slot = (u8)n;
        c->X = (u32)n;
        call_near(c, ROM(BlockObjectsCore));
    }
    update_hit_blocks(c);
    call_near(c, ROM(MiscObjectsCore));
    call_near(c, ROM(ProcessCannons));
    run_whirlpools();
    call_near(c, ROM(FlagpoleRoutine));
    run_clock(c);
    if (lost_levels) draw_wind();

    fell_down = (s8)(object_y_high(0) - 2) >= 0;
    if (fell_down || star_time) {
        if (!fell_down && star_time == 4 && !V(0x0787)) call_far(c, ROM(GetAreaMusic));     /* it is over */
        cycle_colours(star_time < 8 ? frame >> 2 : frame);
    } else {
        if (V(0x0787) == 1 && player_action != TAKES_FLOWER) call_far(c, ROM(LoadBackdropAndPlayerPalette));
        normal_colours();
    }
    buttons_before = buttons_now;
    pressed_sideways = 0;
    extend_level(c);
}

/* ================================================================ glue */

/* Under water a frame often takes longer than the picture, which then shows how far this has got.
 * So there the original's order in time matters: beside the emulator the pieces run one by one. */
BOTH_GAMES(GameCoreRoutine, RTS, 43500)
{
    if (!area_type && beside_emulator()) return GENERATED;
    merge_buttons(lost_levels ? 2 : 4);
    run_level(c);
    return DONE;
}

/* The title of Super Mario Bros. with its demo. */
ROUTINE(SMB1_GameCoreRoutine_NoInit, RTS, 43300)
{
    if (!area_type && beside_emulator()) return GENERATED;
    tables = &smb1_tables;
    run_level(c);
    return DONE;
}

/* The title of The Lost Levels, with a demo or only the player. */
ROUTINE(SMBLL_GameCoreRoutine_Demo, RTS, 204)
{
    tables = &smbll_tables;
    if (sram[0x1FF2] || (wram[0x1FB05] & 0x80)) {
        if (!area_type && beside_emulator()) return GENERATED;
        run_level(c);
        return DONE;
    }
    run_player(c);
    show_player(c);
    return DONE;
}

BOTH_GAMES(GameRoutines, RTS, 23700)
{
    run_player(c);
    return DONE;
}

BOTH_GAMES(UpdScrollVar, RTS, 224)
{
    extend_level(c);
    return DONE;
}

BOTH_GAMES(ScrollScreen, RTS, 2580)
{
    scroll_screen(c->Y);
    return DONE;
}

BOTH_GAMES(ScrollHandler, RTS, 1820)
{
    follow_player();
    return DONE;
}

BOTH_GAMES(GetScreenPosition, RTS, 216)
{
    find_right_edge();
    set_a(c, right_edge_page);
    return DONE;
}

/* A turn of the main loop while a level is played, after the buttons and the sound. */
static u32 play_frame(Cpu *c)
{
    enum { TIMERS = 0x0788, SLOW_AFTER = 0x18, ALL = 0x2B, SLOW_EVERY = EUROPE ? 18 : 21, SPLASH_STEPS = 0x18 };

    if (!lost_levels || !V(0x0B76)) call_far(c, ROM(QueueAnimatedTiles));
    if (lost_levels) {
        call_far(c, AT_SMBLL_PauseRoutine);
        call_near(c, AT_SMBLL_UpdateTopScore);
    } else {
        call_near(c, AT_SMB1_PauseRoutine);
        call_far(c, AT_SMB1_UpdateTopScore);
    }
    if (!area_type) call_far(c, ROM(UpdateWaveScrollTable));
    if (V(0x0776) & 1) return ROM(MainLoop_CallResetOAM);       /* paused now */

    if (!frozen || !--frozen) {                 /* the timers; some only run now and then */
        int last = SLOW_AFTER;
        if (--V(0x0787) & 0x80) { V(0x0787) = SLOW_EVERY - 1; last = ALL; }
        for (u8 *timer = &V(TIMERS), *end = timer + last; timer <= end; timer++) if (*timer) --*timer;
    }
    frame++;
    if ((++V(0x0E68) & SPLASH_STEPS) == SPLASH_STEPS) V(0x0E68) = 0;
    call_far(c, ROM(ChkLavaSplash));
    if (V(0x0722) && !(V(0x001B) & 1)) call_near(c, ROM(ResetSpriteOffsetsAndClearOAM));
    call_near(c, ROM(GameCoreRoutine));
    if (V(0x1680) & 0x80) return ROM(MainLoop_CallResetOAM);
    call_far(c, ROM(PackOAMHighBits));
    V(0x0154) = 0;
    return ROM(MainLoop);
}

SAME_IN_BOTH(MainLoop_CallQueueAnimatedTiles, MainLoop_Check0B76, RTL, 1700)
{
    if (beside_emulator() || V(0x0770) != 1 || V(0x0772) != 3 || V(0x0ED6) || V(0x0E7F) || V(0x0776) & 1) return GENERATED;
    if (V(0x0FF6 + (lost_levels ? 0 : V(0x0753))) & 0x10) return GENERATED;         /* the pause menu sets up the video chip */
    stays_in_loop();
    return play_frame(c);
}
