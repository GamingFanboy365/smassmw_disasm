/* Super Mario Bros. / The Lost Levels: score, coins and lives, the text on the screens, and the
 * steps that build a screen. */
#include "smb1.h"

/* ---------------------------------------------------------------- numbers */

/* All numbers of the status bar are single digits from $07C8 on: top score, scores, coins, time. */
#define digits(n)            V(0x07C8 + (n))
#define to_add(n)            V(0x0145 + (n))    /* six digits, may be negative */

/* `last`: the last digit of the number. */
void add_digits(u32 last)
{
    if (game_mode != TITLE && (lost_levels || game_mode != WORLD_CLEARED || mode_step == 5)) {
        for (int n = 5; n >= 0; n--, last--) {
            u32 sum = (u8)(to_add(n) + digits(last));
            if (sum & 0x80) {
                V(0x0144 + n)--;                /* borrow from the next digit */
                sum = 9;
            } else if (sum >= 10) {
                if (n == 0) {                   /* 999,999 is the limit, but only of Mario's score */
                    for (u32 k = 1; k < 6; k++) V(0x07CE + k) = 9;
                    sum = 19;
                }
                sum -= 10;
                V(0x0144 + n)++;
            }
            digits(last) = (u8)sum;
        }
    }
    for (u32 n = 0; n < 7; n++) V(0x0144 + n) = 0;
}

#if EUROPE
#define STRIPES              EITHER(PrintStatusBarNumbers_1620Table, PrintStatusBarNumbers_Data)
#define SCORES               EITHER(PrintStatusBarNumbers_Table, GetSBNybbles_Table)

/* The European games write the whole status bar anew each time, into a list of its own. */
static u32 stripe_end;                          /* for the glue: it stays in the CPU's X register */

static void print_number(u32 which)
{
    u32 at = rom8(ROM(CopyDigitsToStatusStripe_Index) + which + 1);
    u32 digit = rom8(ROM(CopyDigitsToStatusStripe_Index_2) + which + 1);
    for (scratch(2) = rom8(STRIPES + at - 2) >> 1; scratch(2); scratch(2)--, at += 2)
        V(0x1620 + at) = digits(digit++);
    stripe_end = at;
}

static void print_top_score(void)
{
    u32 at = screen_list_end;
    screen_list(at) = 0x02;
    screen_list(at + 1) = 0xEF;
    screen_list(at + 2) = 0;
    screen_list(at + 3) = 11;
    for (u32 n = 0; n < 6; n++) {
        screen_list(at + 4 + 2 * n) = digits(n);
        screen_list(at + 5 + 2 * n) = 0x28;
    }
    scratch(2) = 0;
    screen_list(at + 16) = 0xFF;
    screen_list_end = (u8)(at + 16);
    stripe_end = screen_list_end;
    if (!screen_list(at + 4)) screen_list(at + 4) = 0x24;     /* a blank for a leading zero */
}

/* Two numbers, one in each half of `which`. */
void print_digits(u32 which)
{
    scratch(0) = (u8)which;
    if (which == 0xFA) {
        print_top_score();
        return;
    }
    for (u32 n = 0; n < 0x23; n++) V(0x1620 + n) = rom8(STRIPES + n);
    which = rom8(SCORES + (lost_levels ? 0 : V(0x0EC3)));
    print_number(which & 15);
    print_number(which >> 4);
    if (!V(0x162C)) V(0x162C) = 0x28;
    if ((scratch(0) & 15) == 4) {               /* the clock */
        V(0x1638) = 0x58;
        print_number(4);
    }
}

void print_score(u32 which) { print_digits(which); }
#else
static void print_number(u32 which)
{
    u32 entry, at = screen_list_end, count, digit, look = 0x20;

    which = (which + 1) & 15;
    if (which >= 6) return;
    entry = ROM(StatusBarDigitData) + which * 4;
    screen_list(at) = 0x58;
    if (which == 0) {                           /* the top score on the title screen */
        screen_list(at) = 0x02;
        look = lost_levels ? 0x08 : 0x28;
    }
    V(0x00F9) = (u8)look;
    screen_list(at + 1) = rom8(entry);
    screen_list(at + 2) = rom8(entry + 1);
    count = rom8(entry + 2);
    screen_list(at + 3) = (u8)(count * 2 - 1);
    scratch(2) = (u8)at;
    scratch(3) = 0;
    digit = rom8(EITHER(StatusBarDigitOffsets, OutputNumbers_Index) + which) - count;
    for (; count; count--, at += 2) {
        screen_list(at + 4) = digits(digit++);
        screen_list(at + 5) = (u8)look;
    }
    screen_list(at + 4) = 0xFF;
    screen_list_end = (u8)(at + 4);
}

void print_digits(u32 which)
{
    scratch(0) = (u8)which;
    print_number(which);
    print_number(which >> 4);
}

/* With a blank for a leading zero. */
void print_score(u32 which)
{
    u32 end;
    print_digits(which);
    end = screen_list_end;
    if (!V(0x16F6 + end)) V(0x16F6 + end) = V(0x16F2 + end) == 2 ? 0x24 : 0x28;
}
#define SCORES               ROM(GetSBNybbles_Table)
#endif

void print_own_score(void) { print_score(rom8(SCORES + (lost_levels ? 0 : V(0x0EC3)))); }

void add_to_score(void)
{
    add_digits(rom8(ROM(AddToScore_Index) + (lost_levels ? 0 : current_player)));
    print_own_score();
}

void gain_life(void)
{
    if (++lives_left >= 0x80) lives_left = 0x7F;
}

void take_one_coin(void)
{
    to_add(5) = 1;
    add_digits(rom8(ROM(GiveOneCoin_Index) + (lost_levels ? 0 : current_player)));
    if (++coin_count == 100) {
        coin_count = 0;
        gain_life();
        sound_3 = 5;
    }
    to_add(4) = 2;                              /* 200 points */
    add_to_score();
}

/* ---------------------------------------------------------------- text */

enum { WHITE = 0x20, STAR = 0x2A, BLANK = 0x24, END = 0xFF };
enum { TOP_LINE = 0, WORLD_AND_LIVES = 1, TIME_UP = 2, GAME_OVER = 3, WARP_ZONE = 4 };

static void write_player_name(Cpu *c)
{
    u32 from = current_player ? AT_SMB1_PlayerNameLuigi : AT_SMB1_PlayerNameMario;
    u8 letter;
    do screen_list(c->Y++) = letter = rom8(from++); while (letter != END);
}

static void write_two_player_text(Cpu *c)
{
    u32 from = AT_SMB1_TwoPlayerVRAMList, v;
    do {
        v = rom_word(from);
        set_word(0x1702 + c->Y, v);
        from += 2;
        c->Y += 2;
    } while (v != 0xFFFF);
    screen_list_end = (u8)c->Y;
    V(0x1701) = 0;
    c->Y &= 255;
}

/* Lives, world and level; `at` is where the text begins. */
static void write_lives_and_world(u32 at)
{
    u32 n = (u8)(lives_left + 1);
    if (n >= 10) {
        V(0x00E4) = (u8)(n / 100);
        V(0x00E5) = (u8)(n / 10 % 10);
        V(0x00E6) = (u8)(n % 10);
        if (n >= 100) screen_list(at + 12) = V(0x00E4);
        screen_list(at + 14) = V(0x00E5);
        n %= 10;
    }
    screen_list(at + 16) = (u8)n;
    if (lost_levels) {
        screen_list(at + 42) = world + 1;
        screen_list(at + 46) = level_number + 1;
    } else {
        screen_list(at + 44) = world + 1;
        screen_list(at + 48) = level_number + 1;
        if (second_quest) screen_list(at + 42) = STAR;
    }
}

/* Luigi's name in place of Mario's. */
static void write_luigi(u32 at)
{
    u32 n = (u8)(at + 9);
    int long_text = V(0x00F3) == 4 || V(0x00F3) == 6;
    do {
        if (long_text) {
            V(0x1706 + n) = rom8(ROM(WarpZoneTextA) + n);
            V(0x1714 + n) = rom8(ROM(WarpZoneTextB) + n);
        } else {
            V(0x1706 + n) = rom8(ROM(WarpZoneTextC) + n);
        }
        n = (u8)(n - 1);
    } while (n < 0x80);
}

/* The worlds over the three pipes of a warp zone. */
static void write_warp_zone(u32 kind)
{
    u32 from = AT_SMB1_WarpZoneWorlds + (u8)((kind - WARP_ZONE) * 4), at = screen_list_end;
    V(0x00E6) = (u8)(at + 18);
    for (u32 n = 0; n < 3; n++) V(0x1734 + at + 6 * n) = rom8(from + n);
    set_word(0x1700, word(0x1700) + 64);
}

/* The Lost Levels have one pipe per zone; kind - 0x80 is its number. */
static void write_lost_warp_zone(u32 kind)
{
    enum { TEXT = 0x165 };                      /* behind the other texts */
    u32 from = AT_SMBLL_GameTextLists + TEXT, at = screen_list_end;
    u8 letter;
    do screen_list(at++) = letter = rom8(from++); while (letter != END);
    screen_list_end = (u8)at;
    V(0x16F9 + (u8)at) = rom8(AT_SMBLL_WarpZoneWorlds + (u8)(kind - 0x80));
}

/* Which list a text is: two each for one and two players from TIME_UP on. */
static u32 text_number(u32 kind)
{
    u32 n = (u8)(kind * 2);
    if (lost_levels && n == 0) return two_players != 0;
    if (n < 4) return n;
    if (n >= 8) n = 8;
    return n + !two_players;
}

static void write_smb1_text(Cpu *c, u32 kind)
{
    u32 n = text_number(kind), from, at = word(0x1700);
    u8 letter;

    V(0x00F3) = (u8)n;
    from = AT_SMB1_GameTextLists + rom_word(AT_SMB1_GameTextOffsets + n * 2);
    while ((letter = rom8(from++)) != END) screen_list(at++) = letter;
    screen_list(at) = END;
    set_word(0x00E4, at);
    c->Y = at & 255;
    if (kind >= WARP_ZONE) {
        c->Y = (screen_list_end + 18) & 255;
        write_warp_zone(kind);
    } else if (kind == WORLD_AND_LIVES) {
        write_player_name(c);
        write_lives_and_world(screen_list_end);
        c->Y = (level_number + 1) & 255;
    } else if (two_players && V(0x0EC3)) {
        write_luigi(screen_list_end);
    }
}

static void write_lost_text(Cpu *c, u32 kind)
{
    u32 n = text_number(kind), from, at = 0, player;
    u8 letter;

    if (world == 8 && n == 7) n = 6;
    V(0x00F3) = (u8)n;
    set_word(0x00DE, rom8(AT_SMBLL_GameTextOffsetsHi + n) << 8);
    from = AT_SMBLL_GameTextLists + (word(0x00DE) | rom8(AT_SMBLL_GameTextOffsetsLo + n));
    while ((letter = rom8(from++)) != END) screen_list(at++) = letter;
    screen_list(at) = END;
    c->Y = at;
    if (kind >= WARP_ZONE) {
        write_lost_warp_zone(kind);
    } else if (kind == WORLD_AND_LIVES) {
        write_lives_and_world(0);
    } else if (two_players) {
        player = current_player;
        /* Time up: the players have already changed places, if the other one has lives. */
        if (kind == TIME_UP && game_mode != GAME_IS_OVER && other_lives < 0x80) player ^= 1;
        if (player & 1) write_luigi(0);
    }
}

/* c->Y becomes the end of the text. */
void write_text(Cpu *c, u32 kind)
{
    if (lost_levels) write_lost_text(c, kind); else write_smb1_text(c, kind);
}

/* ---------------------------------------------------------------- the steps of a screen */

static void next_screen_step(void) { screen_step++; }

static void wait_a_moment(void)
{
    V(0x07B0) = 7;
    next_screen_step();
}

/* The player's colours for the screen between the levels. */
static void set_up_intermediate(void)
{
    u32 special = V(0x0744), power = power_up;
    power_up = 0;
    V(0x0744) = 2;
    load_player_colours();
    power_up = (u8)power;
    V(0x0744) = (u8)special;
    next_screen_step();
}

/* World and level at the top right. */
static void write_world(void)
{
    static const u8 lost[] = { 0x58, 0x73, 0, 5 }, smb1[] = { 0x58, 0x72, 0, 7, 0x28, 0x20 };
    u32 at, text;

    print_own_score();
    at = word(0x1700);
    if (lost_levels) memcpy(&screen_list(at), lost, 4); else memcpy(&screen_list(at), smb1, 6);
    text = lost_levels ? at + 4 : at + 6;
    screen_list(text) = world + 1;
    screen_list(text + 2) = 0x24;                      /* - */
    screen_list(text + 4) = level_number + 1;
    screen_list(text + 1) = screen_list(text + 3) = screen_list(text + 5) = WHITE;
    screen_list(text + 6) = END;
    /* The demo on the title screen shows the world of the chosen file. */
    if (game_mode == TITLE && !sram[0x1FF2] && V(lost_levels ? 0x1FB05 : 0x1FB06) < 0x80) {
        screen_list(text) = V(0x1FB00) + 1;
        if (lost_levels) screen_list(text + 4) = V(0x1FB01) + 1;
    }
    set_word(0x1700, text + 6);
    if (!lost_levels && second_quest) screen_list(at + 4) = STAR;
    next_screen_step();
}

static void copy_title_list(void)
{
    u32 from = ROM(TitleScreenList), at = word(0x1700), v;
    V(0x0EC8) = 1;
    for (;; at += 2, from += 2) {
        v = rom_word(from);
        set_word(0x1702 + at, v);
        if (v == 0xFFFF) break;
    }
    set_word(0x1700, at);
    if (lost_levels) V(0x0F2B) = 0;
}

/* The game selection already knows how many play: the other line goes. */
static void blank_other_line(void)
{
    u32 at = word(0x1700), where;
    where = 0x024A + rom_word(AT_SMB1_BlankUnchosenPlayerCountLine_VRAMBufferTable + 2 * (V(0x1FB06) & 1));
    screen_list(at) = (u8)(where >> 8);
    screen_list(at + 1) = (u8)where;
    screen_list(at + 2) = 0x40;
    screen_list(at + 3) = 0x18;
    set_word(0x1706 + at, BLANK);
    set_word(0x1708 + at, 0xFFFF);
    set_word(0x1700, at + 6);
}

static void draw_title(void)
{
    if (game_mode != TITLE) {
        mode_step++;
        return;
    }
    copy_title_list();
    if (lost_levels) {
        V(0x0EC2) = 0;
    } else {
        V(0x0E20) = 0;
        music = 0x80;
    }
    V(0x0ED6) = 0x80;
    ready_list = 5;
    if (!lost_levels && V(0x1FB06) < 0x80) blank_other_line();
    next_screen_step();
}

static void clear_buffers(void)
{
    if (game_mode != TITLE) {
        mode_step++;
        return;
    }
    memset(&V(0x0300), 0, 0x200);
    if (!lost_levels && V(0x1FB06) < 0x80) two_players = V(0x1FB06);
    draw_mushroom();
    next_screen_step();
}

/* The song of an area. */
static void start_area_music(void)
{
    enum { IN_CLOUDS = 4, THROUGH_PIPE = 5, CASTLE_SONG = 1 };
    u32 song, look = V(0x0710), a = player_action;

    if (game_mode == TITLE) return;
    if (a != 4 && a != 5) {
        if (V(0x0752) != 2 && (look == 6 || look == 7)) song = THROUGH_PIPE;
        else song = V(0x0743) ? IN_CLOUDS : V(0x00BA);
        if (lost_levels ? area_id == 0x39 || area_id == 0x3B || area_id == 0x3D : area_id == 0x1B)
            a = CASTLE_SONG;
        else
            a = rom8(ROM(GetAreaMusic_Table) + song);
        if (!V(0x0EDF)) music = (u8)a;
    }
    if (area_id == (lost_levels ? 7 : 0x21)) V(0x0EDF) = (u8)a;
}

/* ---------------------------------------------------------------- glue */

BOTH_GAMES(DigitsMathRoutine, RTS, 2000) { add_digits(c->Y); c->X = 0xFF; return DONE; }
/* print_digits(), with what the original leaves in X. */
void print_digits_x(Cpu *c, u32 which)
{
#if EUROPE
    print_digits(which);
    c->X = stripe_end;
#else
    u32 before = screen_list_end;
    print_digits(which);
    if (screen_list_end != before) c->X = screen_list_end;
#endif
}

BOTH_GAMES(PrintStatusBarNumbers, RTS, EUROPE ? 11000 : 4000) { print_digits_x(c, reg_a(c)); return DONE; }
ROUTINE(SMB1_PrintStatusBarNumbers_Long, RTL, EUROPE ? 11000 : 4000)
{
    tables = &smb1_tables;
    print_digits(reg_a(c));
#if EUROPE
    V(0x163C) = V(0x163E) = V(0x1640) = 0x28;   /* the colours of the clock, which has no digits here */
#endif
    return DONE;
}
BOTH_GAMES(UpdateNumber, RTS, 4400) { print_score(reg_a(c)); c->X = slot; return DONE; }
BOTH_GAMES(GetSBNybbles, RTS, 4200) { print_own_score(); c->X = slot; return DONE; }
BOTH_GAMES(AddToScore, RTS, 5800) { add_to_score(); c->X = slot; return DONE; }
BOTH_GAMES(GiveOneCoin, RTS, 7500) { take_one_coin(); c->X = slot; return DONE; }
ROUTINE(SMB1_GiveExtraLife, RTL, 160) { gain_life(); return DONE; }

BOTH_GAMES(WriteGameText, RTS, 10000) { write_text(c, reg_a(c)); return DONE; }
ROUTINE(SMBLL_WriteWarpZoneText, RTS, 9200)
{
    tables = &smbll_tables;
    write_lost_warp_zone(reg_a(c));
    return DONE;
}
ROUTINE(SMB1_WritePlayerNameText, RTL, 2300) { write_player_name(c); return DONE; }
ROUTINE(SMB1_CopyVRAMList_86FD, RTL, 3500) { write_two_player_text(c); return DONE; }

BOTH_GAMES(InitScreen, RTS, 220)
{
    if (game_mode != TITLE) {
        ready_list = 0;
        send_colours = 1;
    }
    next_screen_step();
    return DONE;
}
BOTH_GAMES(SetupIntermediate, RTS, 4000) { set_up_intermediate(); return DONE; }
BOTH_GAMES(WriteTopStatusLine, RTS, 9600)
{
    static const u8 luigi[] = { 0x15, 0x1E, 0x12, 0x10, 0x12 };
    write_text(c, TOP_LINE);
    if (lost_levels && current_player)
        for (u32 n = 0; n < 5; n++) screen_list(4 + 2 * n) = luigi[n];
    next_screen_step();
    return DONE;
}
BOTH_GAMES(WriteBottomStatusLine, RTS, 5300) { write_world(); return DONE; }
BOTH_GAMES(DisplayTimeUp, RTS, 210)
{
    if (V(0x0759)) return GENERATED;            /* sets the video chip */
    screen_step += 2;
    return DONE;
}
BOTH_GAMES(ResetSpritesAndScreenTimer, RTS, 100)
{
    if (V(0x07B0)) return DONE;
    if (game_mode != GAME_IS_OVER) screen_fade = 1;
    wait_a_moment();
    return DONE;
}
BOTH_GAMES(DisplayIntermediate, RTS, 220)
{
    if (game_mode == GAME_IS_OVER || (game_mode != TITLE && !V(0x0752) && (area_type == 3 || !V(0x0769))))
        return GENERATED;                       /* sets the video chip */
    screen_step = lost_levels ? 9 : 8;
    return DONE;
}
BOTH_GAMES(WriteTextAndResetScreen, RTS, 11600)
{
    write_text(c, reg_a(c));
    wait_a_moment();
    V(0x1204) = V(0x1205) = V(0x1206) = V(0x1209) = 0;
    V(0x120A) = 0x20;
    V(0x1203) = 0;
    screen_fade = 2;
    V(0x0E4F) = V(0x1201) = V(0x0E7E) = V(0x0774) = 0;
    return DONE;
}
BOTH_GAMES(GetAlternatePalette1, RTS, 90) { next_screen_step(); return DONE; }
BOTH_GAMES(DrawTitleScreen, RTS, 24400) { draw_title(); return DONE; }
BOTH_GAMES(ClearBuffersDrawIcon, RTS, 30300) { clear_buffers(); return DONE; }
BOTH_GAMES(WriteTopScore, RTS, 3100)
{
    print_score(0xFA);
    c->X = slot;
    mode_step++;
    return DONE;
}
BOTH_GAMES(GetAreaMusic, RTL, 600) { start_area_music(); return DONE; }

/* The Lost Levels: the text before World 9, once. */
ROUTINE(SMBLL_QueueFantasyWorldText, RTS, 300)
{
    if (game_mode == GAME_IS_OVER) {
        V(0x07B0) = 0x20;
        ready_list = 0x1E;
        mode_step++;
    } else {
        if (!V(0x0F07)) {
            ready_list = 0x1D;
            V(0x0F07)++;
        }
        V(0x0774) = 0;
        next_screen_step();
    }
    return DONE;
}
