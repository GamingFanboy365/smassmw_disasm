/* Super Mario Bros. / The Lost Levels: the title screen with its demo, the pause menu, the row of
 * enemies between the levels. */
#include "smb1.h"

/* ---------------------------------------------------------------- title screen */

#define title_timer          V(0x07B2)          /* until the demo begins */
#define SAVE_FLAG(n)         sram[0x1FF0 + (n)] /* left by the game selection */

/* The mushroom in front of 1 or 2 players. */
void draw_mushroom(void)
{
    u32 from = ROM(DrawMushroomIcon_VRAMBufferPosTable);
    for (u32 n = 0; n < (lost_levels ? 13 : 14); n++) V(0x1700 + n) = rom8(from + n);
    if (two_players) {
        set_word(0x1706, 0x1024);
        set_word(0x170A, 0x122E);
    }
}

/* Builds the title screen anew. */
void title_again(void)
{
    game_mode = TITLE;
    mode_step = 0;
    V(0x0722) = 0;
    screen_fade = 1;
    V(0x0774)++;
}

static void split_number(u32 n, u32 at)
{
    V(0x00E4) = (u8)(n / 10);
    V(at) = V(0x00E4);
    V(at + 1) = (u8)(n % 10);
}

static void start_game(Cpu *c)
{
    if (!title_timer) {
        title_again();
        return;
    }
    if (!lost_levels) {
        world = V(0x0766) = sram[8];
        load_progress();
    }
    sound_3 = 0x29;
    V(0x0E67) = 1;
    if (lost_levels) V(0x0BA5) = 1;
    call_near(c, ROM(PlayerGfxHandler));
    find_area();
    V(0x075D)++;
    V(0x0764)++;
    V(0x0757)++;
    game_mode = PLAYING;
    hard_mode = lost_levels ? letter_world : second_quest;
    mode_step = 0;
    title_timer = 0;
    memset(&V(0x07DA), 0, 12);
    split_number(coin_count, 0x07DE);
    if (!lost_levels) split_number(V(0x06BB), 0x07E4);
    V(0x0E1A) = 1;
}

/* A, B, L and R together forget the top score. */
static int wants_to_clear_score(u32 pad) { return V(0x0FF8 + pad) == 0xB0 && buttons_held(pad) == 0x80; }

static void clear_top_score(void)
{
    memset(sram + (lost_levels ? 0x1FE8 : 0x1FE0), 0, 6);
    memset(&V(0x07C8), 0, 6);
    sound_0 = 8;
    title_again();
}

/* Buttons and times from a list.  Returns 1 at its end. */
static int run_demo(void)
{
    u32 n = V(0x0717), times, buttons;
#define demo_time            V(0x0718)
    if (lost_levels) {
        times = AT_SMBLL_DemoTimingData;
        buttons = AT_SMBLL_DemoEngine_JoyHeld2Table;
    } else {
        times = letter_world ? AT_SMB1_DemoTimingDataAlt : AT_SMB1_DemoTimingData;
        buttons = letter_world ? AT_SMB1_DemoActionDataAlt : AT_SMB1_DemoActionData;
    }
    if (!demo_time) {
        n = ++V(0x0717);
        demo_time = rom8(times + n);
        if (!demo_time) return 1;
    }
    buttons_held(0) = rom8(buttons + n);
    demo_time--;
    return 0;
}

enum title_action { SHOW_DEMO, STAND_STILL, REDRAW, START_GAME, TITLE_AGAIN, CLEAR_SCORE };

/* A button was pressed: 1 or 2 players. */
static enum title_action choose_players(u32 buttons)
{
    enum { PATIENCE = 0x18 };
    u32 wanted;

    if (!title_timer) return TITLE_AGAIN;       /* it only ends the demo */
    title_timer = PATIENCE;
    if (lost_levels) {
        frame &= 0xFE;
    } else if (V(0x1FB06) < 0x80) {
        two_players = V(0x1FB06);
        return REDRAW;
    }
    if (buttons & SELECT) {
        two_players ^= 1;
    } else {
        if (!(buttons & (UP | DOWN))) return REDRAW;
        wanted = buttons & UP ? 0 : 1;
        if (wanted == two_players) return REDRAW;
        two_players = (u8)wanted;
    }
    sound_3 = 1;
    return REDRAW;
}

static enum title_action read_title_buttons(void)
{
    enum { LONG_WAIT = EUROPE ? 0x38 : 0x40, NOT_ALLOWED = 0x2A };
    u32 buttons = buttons_new(0) | (lost_levels ? 0 : buttons_new(1));

    if (!lost_levels) {
        if (!SAVE_FLAG(4) && SAVE_FLAG(6) && (buttons_new(1) & START)) {
            if (two_players || !title_timer) return START_GAME;
            sound_3 = NOT_ALLOWED;
            return REDRAW;
        }
        if (buttons & START) return START_GAME;
    }
    if (!SAVE_FLAG(2)) {
        if (wants_to_clear_score(0) || (!lost_levels && wants_to_clear_score(1))) return CLEAR_SCORE;
        if (V(lost_levels ? 0x1FB05 : 0x1FB06) < 0x80) {
            title_timer = LONG_WAIT;
            if (!lost_levels) return STAND_STILL;
        }
    }
    if (!SAVE_FLAG(2) && (buttons & (SELECT | UP | DOWN))) return choose_players(buttons);
    if (title_timer) return STAND_STILL;
    return run_demo() ? TITLE_AGAIN : SHOW_DEMO;
}

static void start_lost_game(Cpu *c)
{
    V(0x0EC2) = current_player = two_players;   /* here: Mario or Luigi */
    two_players = 0;
    V(0x0F08) = V(0x0F09) = letter_world = 0;
    world = sram[8];
    level_part = sram[9];
    level_number = V(0x0E24);
    load_progress();
    if (world >= 9) letter_world++;
    V(0x1FB05) = 0;
    start_game(c);
}

static u32 title_menu(Cpu *c)
{
    enum title_action action;

    if (lost_levels) {
        if (buttons_held(0) & START) {
            start_lost_game(c);
            return DONE;
        }
        cycle_title_colours();
    }
    action = read_title_buttons();
    switch (action) {
    case START_GAME: start_game(c); return DONE;
    case TITLE_AGAIN: title_again(); return DONE;
    case CLEAR_SCORE: clear_top_score(); return DONE;
    case REDRAW: draw_mushroom(); /* fall through */
    case STAND_STILL: buttons_held(0) = 0; break;
    case SHOW_DEMO: break;
    }
    /* One frame of the level behind the title. */
    return lost_levels ? AT_SMBLL_GameMenuRoutine_CallGameCoreRoutine_Demo
                       : AT_SMB1_GameMenuDrawIconRunDemo_CallGameCoreRoutine_NoInit;
}

/* ---------------------------------------------------------------- pause menu */

#define menu_state           V(0x0B75)
enum { OPENING = 0, OPEN = 1, CHOSEN = 2, CLOSING = 3 };
#define menu_steps           V(0x0B6B)          /* of the window, 0x10 to 0 */
#define menu_left            0x0B6D
#define menu_right           0x0B6F
#define menu_top             0x0B71             /* lines * 2 */
#define menu_bottom          0x0B73
#define menu_line            V(0x0B77)
#define menu_delay           V(0x0F8A)
#define ending_kind          V(0x1680)          /* not 0: this menu is the one after the ending */
enum { MENU_LOOK = 0x21 };

static void put_sprite(u32 n, u32 x, u32 y, u32 tile, u32 size)
{
    V(SPRITES + n) = (u8)x;
    V(SPRITES + 1 + n) = (u8)y;
    V(SPRITES + 2 + n) = (u8)tile;
    V(SPRITES + 3 + n) = MENU_LOOK;
    V(SPRITE_SIZES + n) = (u8)size;
}

static void draw_menu_cursor(void)
{
    put_sprite(0, 0x4C, rom8(ROM(PauseMenuCursorY) + menu_line),
               rom8(ROM(PauseMenuCursorTiles) + (menu_blink >> 4 & 1)), 0);
}

/* The Lost Levels have only two lines to choose from after a world. */
static int short_menu(void) { return lost_levels && ending_kind && !(ending_kind & 0x10); }

static void draw_menu(void)
{
    enum { GAP = 0x80, TEXT_END = 0xFF };
    u32 text = short_menu() ? AT_SMBLL_PauseMenuSpriteTextAlt : ROM(PauseMenuSpriteText);
    u32 left = lost_levels ? 0x58 : 0x54, right = lost_levels ? 0xC0 : 0xB8, n = 0x10;
    u32 x = left, y = 0x48;

    /* Letters and gaps. */
    for (;;) {
        u32 letter = rom8(text++);
        if (letter < GAP) {
            put_sprite(n, x, y, letter + 0xC0, 0);
            n += 4;
        } else if (letter == TEXT_END) {
            break;
        }
        x += 8;
        if (x >= right) {
            x = left;
            y += 8;
        }
    }
    /* The black behind them. */
    for (y = 0x40; y <= 0x80; y += 16)
        for (x = 0x40; x < 0xC0; x += 16, n += 4) put_sprite(n, x, y, 0xCD, 2);
    scratch(0) = 0xC0;
    scratch(1) = 0x80;
    draw_menu_cursor();
}

#define WINDOW_LINES         0x1F000            /* left and right end for each line */

static void close_window_lines(u32 first, u32 count)
{
    for (u32 n = 0; n < count; n++) set_word(first + 2 * n, 0x00FF);
}

/* The window grows or shrinks from the middle. */
static void draw_window(int grow)
{
    u32 line, side = grow ? 2 : (u32)-2, height = grow ? 4 : (u32)-4;

    set_word(menu_left, word(menu_left) - side);
    set_word(menu_right, word(menu_right) + side);
    set_word(menu_top, word(menu_top) - height);
    set_word(menu_bottom, word(menu_bottom) + height);
    set_word(0x0B6B, word(0x0B6B) - 1);
    close_window_lines(WINDOW_LINES, 0x100);
    line = word(menu_top);
    do {
        set_word(WINDOW_LINES + line, word(menu_left) | V(menu_right) << 8 | V(menu_right + 1));
        line += 2;
    } while (line != word(menu_bottom));
}

static int window_moves(void) { return menu_steps && menu_steps < 0x80; }

static void send_menu_pictures(u32 bank, u32 from)
{
    V(0x0B76)++;
    V(0x0287) = (u8)bank;
    set_word(0x0285, from);
    set_word(0x0288, 0x0800);
    set_word(0x028A, 0x7C00);
}

static void close_menu(void)
{
    menu_state = OPENING;
    V(0x1201) = 15;
    V(0x0776) = 0;
    V(0x1206) ^= 3;
    V(0x1207) ^= 0x10;
    send_menu_pictures(0x07, 0xB800);           /* the pictures the menu took the place of */
    hide_all_sprites();
    V(0x1203) &= 0xF7;
}

static void move_menu_cursor(u32 buttons)
{
    enum { LINES = 3 };
    if (short_menu()) {                         /* the first line and the last */
        if (buttons & SELECT) menu_line ^= 2;
        else if (menu_line != (buttons & DOWN) >> 1) menu_line = (buttons & DOWN) >> 1;
        else return;
    } else if (buttons & SELECT) {
        if (++menu_line >= LINES) menu_line = 0;
    } else if (buttons & UP) {
        if (!menu_line) return;
        menu_line--;
    } else {
        if (menu_line + 1 >= LINES) return;
        menu_line++;
    }
    sound_3 = 1;
    menu_blink = 0;
}

static void run_open_menu(Cpu *c)
{
    enum { TO_NEXT_WORLD = 14 };
    u32 pad = 0, buttons;

    draw_menu();
    if (!lost_levels) {
        pad = current_player;
        if (ending_kind && two_players && other_lives < 0x80) pad ^= 1;
    }
    buttons = V(0x00F2) = buttons_new(pad);
    if (buttons & (SELECT | UP | DOWN)) move_menu_cursor(buttons);
    draw_menu_cursor();
    menu_blink++;
    if (!(buttons & START)) return;

    menu_blink = 0;
    menu_state = CHOSEN;
    if (menu_line) {
        music = menu_line == 2 ? 0xF3 : 0xF2;
        menu_delay = 0x30;
        sound_0 = 0x3B;
    } else {
        music = 0xF2;
        menu_delay = menu_steps = 0x10;
        sound_0 = 0x43;
    }
    if ((lost_levels ? ending_kind == 0x10 : ending_kind) && menu_line != 2) {
        V(0x0776) = 0;
        mode_step = TO_NEXT_WORLD;
    } else {
        menu_delay = 0x20;
    }
    if (menu_line) call_far(c, lost_levels ? AT_Save_SMBLL : AT_Save_SMB1);
}

static void run_menu(Cpu *c)
{
    switch (menu_state) {
    case OPENING:
        if (window_moves()) draw_window(1); else menu_state = OPEN;
        draw_menu();
        break;
    case OPEN:
        run_open_menu(c);
        break;
    case CHOSEN:
        if (!--menu_delay) {
            menu_state = CLOSING;
            menu_steps = menu_delay = 0x10;
        }
        draw_menu();
        break;
    case CLOSING:
        if (window_moves()) {
            draw_window(0);
            draw_menu();
        } else {
            close_menu();
        }
        break;
    }
}

/* Start was pressed at a moment when the game can stop.  Counts the pauses between two. */
static int pause_begins(void)
{
#define pause_timer          V(0x0777)
    enum { RUNS = 3, FULL_LIGHT = 15 };
    if (game_mode != PLAYING || mode_step != RUNS || V(0x0E67) || V(0x1201) != FULL_LIGHT) return 0;
    if (pause_timer) {
        pause_timer--;
        return 0;
    }
    if (player_action == 2 || player_action == 3 || V(0x0B7A) || menu_state >= CHOSEN) return 0;
    if (menu_delay) {
        menu_delay--;
        return 0;
    }
    return !menu_state && (buttons_new(lost_levels ? 0 : current_player) & START);
}

/* ---------------------------------------------------------------- between the levels */

#define next_x               V(0x00E2)

static u32 enemy_to_show(u32 n)
{
    if (lost_levels) return rom8((world < 8 ? AT_SMBLL_MidScreenEnemyIds : AT_SMBLL_MidScreenEnemyIdsW9) + n);
    return rom8((second_quest ? AT_SMB1_MidScreenEnemyIdsHard : AT_SMB1_MidScreenEnemyIds) + n);
}

/* A hammer in the hand. */
static void draw_shown_hammer(u32 n)
{
    V(0x0881) = enemy_y(n) - 10;
    V(0x0880) = screen_x(1) + 3;
    V(0x0883) = 0x2A;
    V(0x0882) = 0x44;
    V(0x0C80) = 2;
}

/* Returns 2 if there is an enemy at this place, else the X position. */
static u32 show_enemy(u32 n, u32 place)
{
    enum { NOBODY = 0xFF };
    u32 id = enemy_to_show(place);

    V(0x0E85) = 0;
    next_x += 24;
    if (id == NOBODY) return next_x;
    enemy_y_high(n) = 0;
    enemy_id(n) = (u8)id;
    enemy_y(n) = id == BULLET_BILL || id == FLYING_CHEEP
                 || (id >= JUMPING_KOOPA && id <= GREEN_FLYING_KOOPA) ? 0x88 : 0x98;
    screen_x(1) = next_x;
    enemy_look(n) = 0x20;
    if ((lost_levels ? id : rom8(AT_SMB1_MidScreenEnemyIds + place)) == HAMMER_BRO) {
        V(0x0E85) = HAMMER_BRO;
        draw_shown_hammer(n);
    }
    enemy_direction(n) = 2;
    return 2;
}

/* A spiny, or what else has number 18: three rows of two. */
static void show_enemy_18(u32 n)
{
    u32 tiles = ROM(IntermediateDrawEnemy12_OAMTable);
    enemy_y(n) -= 40;
    for (u32 row = 0; row < 3; row++) {
        u32 at = 0x0990 + row * 8;
        V(at) = screen_x(1);
        V(at + 4) = screen_x(1) + 8;
        V(at + 1) = V(at + 5) = enemy_y(n);
        V(at + 2) = rom8(tiles + row * 2);
        V(at + 6) = rom8(tiles + row * 2 + 1);
        V(at + 3) = V(at + 7) = 0x2A;
        enemy_y(n) += 8;
    }
    scratch(3) = 0;
    V(0x00E3) = 6;
}

/* Number 22, with two more sprites beside it. */
static void show_enemy_22(u32 n)
{
    static const u8 x[] = { 0, 16, 0, 16, 8, 16 }, tile[] = { 0xEE, 0xC0, 0xE2, 0xE0, 0xC5, 0xC4 };
    static const u8 beside[] = { 0x70, 0x98, 0x86, 0x21, 0x78, 0x98, 0x87, 0x21 };

    screen_y(1) = enemy_y(n) - 8;
    screen_x(1) -= 16;
    for (u32 k = 0; k < 6; k++) {
        u32 at = 0x0990 + 4 * k;
        V(at) = screen_x(1) + x[k];
        V(at + 1) = screen_y(1) + (k < 2 ? 0 : k < 4 ? 16 : -8);
        V(at + 2) = tile[k];
        V(at + 3) = 0x61;
        if (k < 4) V(0x0D90 + 4 * k) = 2;
    }
    V(0x0CA0) = V(0x0CA4) = 0;                  /* meant for the last two, but the wrong half */
    memcpy(&V(0x09F0), beside, sizeof beside);
    V(0x0DF0) = V(0x0DF4) = 2;
}

/* ---------------------------------------------------------------- glue */

BOTH_GAMES(GameMenuRoutine, RTS, 1100) { return title_menu(c); }

BOTH_GAMES(InitPauseWindowSize, RTS, 440)
{
    set_word(0x0B6B, 0x10);
    set_word(menu_left, 0x64);
    set_word(menu_right, 0xA4);
    set_word(menu_top, 0xC4);
    set_word(menu_bottom, 0xD0);
    if (!lost_levels && ending_kind && two_players) menu_steps = 14;
    return DONE;
}
BOTH_GAMES(QueuePauseMenuGfx, RTS, 370) { send_menu_pictures(0x38, 0xB000); return DONE; }
BOTH_GAMES(ClearWindowTable, RTS, 22400)
{
    close_window_lines(WINDOW_LINES, 0xE0);
    close_window_lines(WINDOW_LINES + 0x200, 0xE0);
    return DONE;
}
BOTH_GAMES(RunPauseMenu, RTL, 54300)
{
    u32 x = c->X, y = c->Y;
    if (menu_state == CHOSEN && menu_delay == 1 && (menu_line == 2 || (lost_levels && ending_kind == 1)))
        return GENERATED;                       /* leaves for the game selection */
    run_menu(c);
    c->X = x;
    c->Y = y;
    return DONE;
}
ROUTINE(SMB1_PauseRoutine, RTS, 390)
{
    tables = &smb1_tables;
    return pause_begins() ? GENERATED : DONE;   /* sets the video chip */
}
ROUTINE(SMBLL_PauseRoutine, RTL, 460)
{
    tables = &smbll_tables;
    return pause_begins() ? GENERATED : DONE;
}

BOTH_GAMES(SetupIntermediateEnemy, RTS, 710) { set_a(c, show_enemy(c->X, c->Y)); return DONE; }
BOTH_GAMES(IntermediateDrawEnemy12, RTS, 2900) { show_enemy_18(c->X); return DONE; }
BOTH_GAMES(IntermediateDrawEnemy16, RTS, 2300) { show_enemy_22(c->X); return DONE; }
