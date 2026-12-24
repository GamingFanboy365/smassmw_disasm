/* Super Mario Bros. / The Lost Levels: starting a game and a level, losing lives, game over, the
 * end of a world. */
#include "smb1.h"

/* ---------------------------------------------------------------- setting up */

/* Clears work RAM up to $0700 + `last`, except the stack, and a page for the video chip. */
void clear_memory(u32 last)
{
    if (!lost_levels && area_id == 0x21) screen_fade++;
    memset(&V(0), 0, 0x150);
    memset(&V(0x0200), 0, 0x501 + last);
    screen_list(0) = 0xFF;
    for (u32 n = 0; n < 5; n++) V(0x0B25 + n) = 0;
    if (!lost_levels) hard_mode = second_quest;
    memset(&V(0x0F40), 0, 0xC0);
    if (V(0x0F0B) && --V(0x0F0B) == 0) {
        if (!lost_levels) letter_world = hard_mode = second_quest = V(0x1FB05);
        load_top_score();
    }
}

static void set_up_area(Cpu *c)
{
    enum { PAST_LAST_WORLD = 8, PAST_LAST_LETTER = 13 };
    u32 page, right, hard_world = lost_levels ? 3 : 4, hard_level = lost_levels ? 3 : 2;

    if (world >= (lost_levels ? PAST_LAST_LETTER : PAST_LAST_WORLD)) find_area();
    clear_memory(0x4B);
    memset(&V(0x0788), 0, 0x2A);                /* timers */

    page = V(0x0752) ? V(0x0751) : V(0x075B);   /* the pipe's exit, or half of the level */
    left_edge_page = V(0x0725) = V(0x0728) = (u8)page;
    set_word(0x0042, page << 8);
    set_word(0x0EFD, page << 7);
    set_word(0x0EEE, page << 6);
    right = (page << 8 | left_edge_x) + 0xFF;
    right_edge_x = (u8)right;
    right_edge_page = (u8)(right >> 8);
    V(0x0720) = right_edge_page & 1 ? 4 : 0;
    V(0x0721) = 0;
    V(0x06A0) = right_edge_page & 1 ? 0x10 : 0;
    memset(&V(0x1300), 0xFF, 5);
    V(0x071E) = 11;
    call_far(c, ROM(LoadAreaPointers));

    if ((lost_levels ? letter_world : hard_mode) || world > hard_world
            || (world == hard_world && level_number >= hard_level))
        hard_enemies++;
    if (V(0x075B)) V(0x0710) = 2;
    if (lost_levels ? area_id != 7 && area_id != 0x41 : area_id != 0x21 && area_id != 2) music = 0x80;
    screen_fade = 1;
    mode_step++;
}

/* The scores stay when the console was only reset: then $07FF still holds a mark. */
static void set_up_game(Cpu *c)
{
    enum { MARK = 0xA5, ALL = 0xFE, BELOW_THE_SCORES = 0xC7 };
    int warm = V(0x07FF) == MARK;

    V(0x1201) = 0x80;
    V(0x1102) = 0xFF;
    V(0x1103) = 0x7F;
    send_colours++;
    screen_list(0) = screen_list(1) = 0xFF;
    V(0x120D) = 9;
    V(0x120B) = 0x10;
    V(0x120A) = V(0x0EE0) = 0x20;
    V(0x0EE1) = 0x40;
    V(0x0EE2) = 0x80;
    for (u32 n = 0; n < 6; n++) if (V(0x07C8 + n) >= 10) warm = 0;
    clear_memory(warm ? BELOW_THE_SCORES : ALL);
    V(0x07FF) = V(0x07B7) = MARK;               /* also starts the random numbers */
    for (u32 n = 0; n < 4; n++) V(0x0EF6 + n) = 0;
    clear_memory(0x6F);
    V(0x07B2) = 0x18;
    find_area();
    set_up_area(c);
    screen_fade = 0;
}

static void set_up_level(void)
{
    screen_fade = 2;
    if (lost_levels) {
        sound_1 |= 0x20;
        V(0x0F04) = V(0x0F02) = 0;
        V(0x0F05) = left_edge_page & 1;
    } else {
        V(0x0778) = (V(0x0778) & 0xFE) | (left_edge_page & 1);
    }
    V(0x1201) = V(0x0774) = 0;
    memset(&V(0x0300), 0, 0x100);
    V(0x0759) = V(0x0769) = V(0x0728) = 0;
    V(0x03A0) = screen_list(0) = 0xFF;
    V(0x0B43) = 0x38;
    V(0x0B42) = 0x48;
    V(0x0B41) = 0x58;
    for (u32 n = 0; n < 0x1D; n++) V(0x0B45 + n) = rom8(ROM(AreaInitValues_0B45) + n);
    V(0x06C9) = 0xFF;
    V(0x0722)++;
    mode_step++;
}

/* Where and how the player enters, and the time. */
static void place_player(Cpu *c)
{
    enum { ON_VINE = 3, ENTERS = 7 };
    u32 way = V(0x0752), height = V(0x0710);

    object_page(0) = left_edge_page;
    V(0x070A) = EUROPE && !lost_levels ? 0x70 : 0x28;
    walk_direction = object_y_high(0) = 1;
    player_state = 0;
    V(0x0480)--;
    V(0x075B) = 0;
    swimming = area_type == UNDER_WATER;
    if (way >= 2) height = rom8(ROM(PlayerStartX) + 2 + way);
    object_x(0) = rom8(ROM(PlayerStartX) + way);
    object_y(0) = rom8(ROM(PlayerStartY) + height);
    V(0x0256) = rom8(ROM(PlayerStartPriority) + height);
    make_box(0, way);
    load_player_colours();
    if (V(0x0715) && V(0x0757)) {
        V(0x07E9) = rom8(ROM(GameTimerStart) + V(0x0715));
        V(0x07EA) = 0;
        V(0x07EB) = 1;
        V(0x0757) = 0;
        V(0x07AF) = 0;
    }
    c->X = 0;
    if (V(0x0758)) {
        player_state = ON_VINE;
        c->Y = V(0x0758);
        call_near(c, ROM(InitBlock_XY_Pos));
        V(0x0044) = 0xF0;
        c->X = 9;
        c->Y = 0;
        call_near(c, ROM(Setup_Vine));
    }
    if (area_type == UNDER_WATER) call_near(c, ROM(SetupBubble));
    player_action = ENTERS;
}

/* ---------------------------------------------------------------- progress */

void load_top_score(void)
{
    memcpy(&V(0x07C8), sram + (lost_levels ? 0x1FE8 : 0x1FE0), 6);
}

/* The chosen file, which the game selection left in bank $7F. */
void load_progress(void)
{
    u32 part = V(0x1FB02);

    if (lost_levels && V(0x0F03)) {             /* goes on after a world: only what the letters need */
        level_part = sram[9];
        level_number = V(0x0E24);
        lives_left = 2;
        coin_count = 0;
        V(0x0F2B) = 0;
        memset(&V(0x07CE), 0, 6);
        return;
    }
    world = V(0x0766) = V(0x1FB00);
    level_number = V(0x0763) = V(0x1FB01);
    level_part = V(0x0767) = (u8)(part < 0x80 ? part : part + 1);
    lives_left = V(0x1FB03);
    if (lost_levels) {
        V(0x0F2B) = V(0x1FB04);
    } else {
        other_lives = V(0x1FB04);
        second_quest = V(0x0781) = V(0x1FB05);
    }
    load_top_score();
}

static void swap(u32 a, u32 b)
{
    u8 v = V(a);
    V(a) = V(b);
    V(b) = v;
}

/* The other player's turn.  Returns 1 if there is none and the game is over for good. */
int change_players(void)
{
    if (!two_players || other_lives >= 0x80) return lost_levels || V(0x0F03);
    if (!lost_levels) {
        swap(0x0754, 0x077F);                   /* size */
        swap(0x0756, 0x0780);                   /* power */
        swap(0x07FC, 0x0781);                   /* quest */
    }
    current_player ^= 1;
    if (!lost_levels) V(0x0EC2) = current_player;
    for (u32 n = 0; n < 7; n++) swap(0x075A + n, 0x0761 + n);
    return 0;
}

void continue_game(void)
{
    find_area();
    if (lost_levels || (!V(0x1680) && !two_players)) {
        player_small = 1;
        power_up = 0;
    }
    V(0x0757)++;
    frozen = 0;
    player_action = 0;
    mode_step = 0;
    game_mode = PLAYING;
}

static void lose_life(void)
{
    screen_fade = 1;
    V(0x0E67) = 1;
    V(0x0722) = 0;
    if (--lives_left >= 0x80) {
        mode_step = 0;
        game_mode = GAME_IS_OVER;
        return;
    }
    /* Half of the level, if the player got that far: four bits for each level. */
    u32 half = rom8(ROM(HalfwayPageNybbles) + (u8)(world * 2) + (level_number & 2 ? 1 : 0));
    half = level_number & 1 ? half & 15 : half >> 4;
    V(0x075B) = (u8)(half <= left_edge_page ? half : 0);
    change_players();
    continue_game();
}

/* ---------------------------------------------------------------- game over */

static void draw_continue_cursor(u32 sprite)
{
    menu_blink++;
    V(SPRITE_SIZES) = (menu_blink >> 4 & 1) | 2;
    for (u32 n = 0; n < 4; n++) V(SPRITES + n) = rom8(sprite + n);
}

static void draw_cursor(void)
{
    draw_continue_cursor(EITHER(DrawGameOverCursor_OAMTable, GameOverCursorSprite));
    V(SPRITES + 1) = rom8(EITHER(DrawGameOverCursor_OAMTable_2, GameOverCursorY) + menu_choice);
}

/* A chosen line starts to blink from the beginning. */
static void draw_moved_cursor(void)
{
    if (sound_3) menu_blink = 0;
    draw_cursor();
}

static void end_game(void)
{
    if (change_players()) {
        V(0x07FD) = world;
        mode_step = 0;
        V(0x07B0) = 0;
        game_mode = TITLE;
    } else {
        continue_game();
    }
}

/* SMB1, while the other player has lives: go on in this world or start again in World 1. */
static void two_player_menu(void)
{
    enum { OTHER_LINE = 0x10 };
    u32 buttons = buttons_new(current_player), scores;

    if (buttons & (SELECT | UP | DOWN)) {
        sound_3 = 1;
        menu_blink = 0;
        menu_choice ^= OTHER_LINE;
    }
    draw_continue_cursor(AT_SMB1_GameOverContinueMenu_OAMTable);
    V(SPRITES + 1) += menu_choice;
    if (!(buttons & START)) return;
    sound_3 = 0x29;
    V(0x075B) = coin_count = level_part = level_number = 0;
    if (menu_choice) world = 0;
    scores = rom8(AT_SMB1_GameOverContinueMenu_Index + current_player);
    memset(&V(0x07DA + scores), 0, 6);
    memset(&V(0x07CE + scores), 0, 6);
    if (!menu_choice) {
        lives_left = 4;
        V(0x075D)++;
    }
    end_game();
}

static void move_cursor(u32 buttons)
{
    enum { LINES = 3 };
    if (buttons & (UP | DOWN)) {
        sound_3 = 1;
        if (buttons & UP) {
            if (menu_choice) menu_choice--; else sound_3 = 0;
        } else {
            if (menu_choice + 1 != LINES) menu_choice++; else sound_3 = 0;
        }
    }
}

/* Continue; save and continue; save and quit. */
static u32 game_over_menu(Cpu *c)
{
    u32 buttons;

    if (!lost_levels) {
        if (two_players && other_lives < 0x80) {
            two_player_menu();
            return DONE;
        }
        buttons_new(0) |= buttons_new(1);
    }
    buttons = buttons_new(0);
    move_cursor(buttons);
    if (!V(0x0F8A)) {
        if (!(buttons & START)) {
            if (buttons & SELECT) {
                sound_3 = 1;
                if (++menu_choice == 3) menu_choice = 0;
            }
            if (lost_levels || world != 8) draw_moved_cursor();
            return DONE;
        }
        V(0x0F8A) = 0x20;                       /* frames to wait */
        sound_0 = menu_choice ? 0x3B : 0x43;
        music = 0xF3;
    }
    draw_cursor();
    if (--V(0x0F8A)) return DONE;

    menu_blink = 0;
    lives_left = 4;
    coin_count = 0;
    if (!lost_levels) {
        V(0x0F03) = V(0x0765) = 0;
        sram[8] = world;
        level_number = V(0x0E24) = V(0x0763) = V(0x0767) = level_part = 0;
        sram[9] = 0;
    }
    memset(&V(0x07CE), 0, lost_levels ? 0x12 : 0x18);
    V(0x075D)++;
    if (menu_choice) {
        call_far(c, lost_levels ? AT_Save_SMBLL : AT_Save_SMB1);
        if (menu_choice != 1) return AT_Shell_ExitToGameSelect;
    }
    if (lost_levels) continue_game(); else end_game();
    return DONE;
}

/* ---------------------------------------------------------------- a world is done */

static void set_up_walk(void)
{
    V(0x0203) = right_edge_page + 1;            /* the page to walk to */
    if (EUROPE) V(0x0705) = object_x_speed(0) = 0;
    mode_step++;
}

/* The player walks to whoever waits behind the bridge, and the screen follows. */
static void walk_to_the_end(Cpu *c)
{
    enum { NEAR = EUROPE ? 0x4C : 0x44, FAR = EUROPE ? 0x5C : 0x54 };
#define still_walking        V(0x0204)
    u32 buttons = 0;

    if (V(0x0096)) return;
    if (V(0x0F82)) load_next_ending_picture();
    still_walking = 0;
    if (object_page(0) == V(0x0203) && (world == 7 || (lost_levels && world == 12))) {
        still_walking++;
        buttons = ending_buttons();
    } else if (object_page(0) != V(0x0203) || object_x(0) < (world == 2 ? NEAR : FAR)) {
        still_walking++;
        buttons = 1;                            /* right */
    }
    set_a(c, buttons);
    call_near(c, ROM(AutoControlPlayer));
    if (left_edge_page != V(0x0203)) {
        u32 part = V(0x0768) + 0x80;            /* one and a half pixels a frame */
        V(0x0768) = (u8)part;
        c->Y = 1 + (part >> 8);
        set_a(c, c->Y);
        call_near(c, ROM(ScrollScreen));
        call_near(c, ROM(UpdScrollVar));
        still_walking++;
    }
    if (!still_walking) mode_step++;
}

/* The thanks appear one after the other. */
static void write_thanks(void)
{
    enum { FIRST_LIST = 12 };
#define thanks_time          V(0x0719)
#define thanks_part          V(0x0749)
    u32 n = thanks_time, last = world == 7;
    int finished = 0;

    if (!thanks_part) {
        int show;
        if (lost_levels) {
            show = n < 2;
            finished = n >= 3 && n < 8;
        } else {
            show = n < 9 && (n == 0 || n >= (last ? 3 : 2));
            if (show && last && n) n--;
            if (n == 0) {
                if (current_player) n = 1;
            } else if (show && last) {
                n++;
            } else if (show) {
                finished = n >= 4;
                show = n < 3;
            }
        }
        if (show) ready_list = (u8)(n + FIRST_LIST);
    }
    if (!finished) {
        u32 t = thanks_part + 4;
        thanks_part = (u8)t;
        thanks_time += t >> 8;
        if (thanks_time < (lost_levels ? 6 : 7)) return;
    }
    V(0x07B1) = V(0x0E67) = lost_levels ? 8 : 6;
    mode_step++;
}

static void next_world(void)
{
    if (V(0x07B1)) return;
    if (lost_levels) {
        level_part = level_number = mode_step = 0;
        if (V(0x1680) != 0x90) {
            u32 next = world + 1 < 12 ? world + 1 : 12;
            if (next == 8 && V(0x0F2B)) {       /* World 9 only for those who never warped */
                letter_world = 1;
                world++;
            }
            world++;
        }
    } else {
        if (V(0x1680) || world >= 7) {
            continue_game();
            return;
        }
        level_part = level_number = mode_step = 0;
        world++;
        V(0x0BA5) = 1;
        change_players();
    }
    find_area();
    V(0x0757)++;
    game_mode = PLAYING;
}

/* After the ending: World 1 again, with other enemies and a star next to the world. */
static void start_second_quest(void)
{
    sram[0x1FF8] = second_quest;
    sram[0x1FF9] = world;
    second_quest = V(0x075D) = letter_world = hard_mode = V(0x1FB05) = 1;
    music = 0x80;
    world = level_part = level_number = V(0x075B) = V(0x0F0B) = 0;
    change_players();
}

/* A piece of a level that repeats until the player takes the right way: four pages back. */
static void loop_back(u32 loop)
{
    object_page(0) -= 4;
    V(0x0725) -= 4;
    left_edge_page -= 4;
    right_edge_page -= 4;
    V(0x072A) -= 4;
    V(0x073B) = V(0x072B) = V(0x0739) = V(0x073A) = 0;
    V(0x072C) = rom8(EITHER(ExecGameLoopback_AreaDataOffsetTable, LoopCmdAreaPointers) + loop);
    V(0x0EDB) = 0;
}

/* ---------------------------------------------------------------- sprites */

/* The first 16 belong to a castle scene. */
static void hide_sprites_except_first(void)
{
    for (u32 n = 0x40; n < 0x200; n += 4) {
        V(SPRITES + 1 + n) = OFF_SCREEN_Y;
        V(SPRITE_SIZES + n) = 0;
    }
}

/* While the screen fades out the picture stays, but for a few sprites. */
static void hide_sprites(void)
{
    if (V(0x0E67)) {
        V(0x0851) = V(0x0855) = OFF_SCREEN_Y;
        for (u32 n = 0xB1; n <= 0xCD; n += 4) V(SPRITES + n) = OFF_SCREEN_Y;
    } else {
        hide_all_sprites();
    }
}

static void hide_level_sprites(void)
{
    if (V(0x0096)) hide_sprites_except_first(); else hide_sprites();
}

/* ---------------------------------------------------------------- glue */

/* The routines that only pick the next step from a table stay generated: with the one at the top
 * by hand, tools/port/hand.py would take the whole game for one long routine. */
ROUTINE(SMB1_InitializeMemory, RTS, 274900) { tables = &smb1_tables; clear_memory(c->Y); return DONE; }
ROUTINE(SMBLL_InitializeMemory, RTL, 275000) { tables = &smbll_tables; clear_memory(c->Y); return DONE; }
BOTH_GAMES(InitializeArea, RTS, 274000) { set_up_area(c); return DONE; }
BOTH_GAMES(InitializeGame, RTS, 840400) { set_up_game(c); return DONE; }
BOTH_GAMES(SecondaryGameSetup, RTS, 23000) { set_up_level(); return DONE; }
BOTH_GAMES(Entrance_GameTimerSetup, RTS, 5600) { place_player(c); return DONE; }

BOTH_GAMES(LoadSavedProgress, RTL, 1400) { load_progress(); return DONE; }
BOTH_GAMES(LoadTopScore, RTL, 880) { load_top_score(); return DONE; }
BOTH_GAMES(PlayerLoseLife, RTS, 1600) { lose_life(); return DONE; }
BOTH_GAMES(TransposePlayers, RTS, 450)
{
    u32 before = current_player;
    c->CF = (u32)change_players();
    if (current_player != before) c->X = 0xFF;
    return DONE;
}
ROUTINE(SMB1_TransposePlayers_Long, RTL, 1400)
{
    tables = &smb1_tables;
    c->CF = (u32)change_players();
    return DONE;
}
BOTH_GAMES(ContinueGame, RTS, 780) { continue_game(); return DONE; }
BOTH_GAMES(SetupGameOver, RTS, 280)
{
    screen_step = V(0x0722) = 0;
    if (lost_levels) menu_choice = menu_blink = 0;
    music = 10;
    V(0x0774)++;
    mode_step++;
    return DONE;
}
BOTH_GAMES(RunGameOver, RTS, 1200) { return game_over_menu(c); }
ROUTINE(SMBLL_RestartGameOverCursorBlink, RTS, 820)
{
    tables = &smbll_tables;
    draw_moved_cursor();
    return DONE;
}

BOTH_GAMES(SetupVictoryMode, RTS, 780)
{
    if (V(0x0B76)) {                            /* one picture is on its way: the other */
        load_scene_pictures();
        set_up_walk();
    } else {
        load_waiting_retainer();
    }
    return DONE;
}
BOTH_GAMES(SetupVictoryModeW8, RTS, 690) { prepare_ending(); set_up_walk(); return DONE; }
BOTH_GAMES(PlayerVictoryWalk, RTS, 1100) { walk_to_the_end(c); return DONE; }
BOTH_GAMES(VictoryPause, RTS, 160)
{
    if (++V(0x0F7F) == 0x70) {
        V(0x0F7E) = 1;                          /* starts the retainer's scene */
        V(0x0F7F) = 0;
        mode_step++;
    }
    return DONE;
}
BOTH_GAMES(PrintVictoryMessages, RTS, 310) { write_thanks(); return DONE; }
BOTH_GAMES(PlayerEndWorld, RTS, 110) { next_world(); return DONE; }
BOTH_GAMES(EndingChkSmallPlayer, RTS, 630)
{
    if (player_small) send_mushroom(); else mode_step++;
    mode_step++;
    return DONE;
}
BOTH_GAMES(EndingStartPrincessScript, RTS, 130) { mode_step++; V(0x0F87)++; return DONE; }
BOTH_GAMES(EndingRunPrincessScript, RTS, 640)
{
    move_princess();
    if (V(0x0F87) >= 6) mode_step++;
    return DONE;
}
SAME_IN_BOTH(EndingSceneTask, AnimateRescueScene_Near, RTS, 31600)
{
    if (circle < CIRCLE_OPEN) return GENERATED;
    run_ending_scene();
    return DONE;
}
SAME_IN_BOTH(IncVictoryTask, IncVictoryTaskC, RTS, 90) { mode_step++; return DONE; }
SAME_IN_BOTH(IncVictoryTaskB, IncVictoryTaskD, RTS, 90) { mode_step++; return DONE; }
ROUTINE(SMB1_EndingWaitLoop, RTS, 110)
{
    if (!--V(0x1201)) mode_step = 12;
    return DONE;
}
ROUTINE(SMB1_StartSecondQuest, RTL, 2200)
{
    tables = &smb1_tables;
    start_second_quest();
    return DONE;
}
BOTH_GAMES(ExecGameLoopback, RTS, 800) { loop_back(c->Y); return DONE; }

BOTH_GAMES(ResetSpriteOffsetsAndClearOAM, RTS, 10200)
{
    static const u8 first[] = { 0x90, 0x94, 0x98, 0x9C, 0xA0, 0xA4, 0xA8, 0xAC, 0x58 };
    memcpy(&V(0x0B62), first, sizeof first);
    hide_level_sprites();
    c->A = 0x0B00 | OFF_SCREEN_Y;
    return DONE;
}
ROUTINE(SMBLL_ResetOAMOrKeepFirst16, RTS, 9800) { hide_level_sprites(); return DONE; }
BOTH_GAMES(ResetOAM, RTS, 9800)
{
    hide_sprites();
    set_a(c, OFF_SCREEN_Y);                     /* The Lost Levels stores it as a sound command */
    return DONE;
}
BOTH_GAMES(ClearAllOAM, RTS, 14800) { hide_all_sprites(); return DONE; }
BOTH_GAMES(HideOAM_D0toEF, RTS, 1200)
{
    for (u32 n = 0xD0; n < 0xF0; n += 4) V(SPRITES + 1 + n) = OFF_SCREEN_Y;
    return DONE;
}
