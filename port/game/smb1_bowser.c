/* Super Mario Bros. / The Lost Levels: Bowser, his flames and bridge, and what happens at the end of a
 * level: the flag on the castle, fireworks, points for the time left. */
#include "smb1.h"

#define FASTER(usa, europe)  (EUROPE ? (europe) : (usa))    /* 50 frames a second instead of 60 */

#define dice(n)              V(0x07B7 + (n))    /* random */
#define second_slot          V(0x06CF)
#define bowser_range         V(0x06DC)
#define both_bowsers         V(0x0EC4)          /* The Lost Levels: the castle with two of them */
#define last_hit             V(0x03CB)          /* sparks before the last hit, and since when */
#define last_hit_time        V(0x03CA)
#define flag_task            V(0x0746)
#define fireworks_left       V(0x06D7)

/* A sprite of the second half of the list. */
static void put_sprite(u32 s, u32 x, u32 y, u32 tile, u32 look)
{
    u8 *sprite = &V(SPRITES + 0x100 + s);
    sprite[0] = (u8)x;
    sprite[1] = (u8)y;
    sprite[2] = (u8)tile;
    sprite[3] = (u8)look;
}
#define size_of(s)           V(SPRITE_SIZES + 0x100 + (s))

void erase_all_enemies(void)
{
    for (int n = 8; n >= 0; n--) erase_enemy((u32)n);
    repeated_enemy = 0;
}

/* ---------------------------------------------------------------- the bridge */

/* Pieces fall one after another: thirteen of them, $0300 on for whether one falls, $030D how far,
 * $031A column, $0327 frames until the next picture. */
#define piece_falls(k)       V(0x0300 + (k))
#define piece_picture(k)     V(0x030D + (k))
#define piece_column(k)      V(0x031A + (k))
#define piece_time(k)        V(0x0327 + (k))
enum { PIECES = 13 };

static void drop_piece(void)
{
    u32 piece = V(0x0334) = bridge_piece - 2;           /* the first two are the chain and the axe */
    if (!(scratch(4) & 0x80)) return;
    piece_picture(piece) = 0;
    piece_falls(piece) = 1;
    V(0x00E4) = (u8)((scratch(4) & 31) << 3);
    piece_column(piece) = V(0x00E4) - (u8)scroll_x;
    piece_time(piece) = 3;
}

static void draw_piece(u32 k)
{
    u32 p = piece_picture(k), s = V(0x00E7), tiles = ROM(BridgePieceTiles) + 8 * p;
    V(0x02FC) = slot + 1;
    V(0x00E6) = (u8)p;
    V(0x00E4) = rom8(ROM(BridgePieceFallY) + p) + 0xA0;                 /* left and right half */
    V(0x00E5) = rom8(ROM(DrawBridgePiece_E5Table) + p) + 0xA0;
    for (u32 n = 0; n < 8; n++)
        put_sprite((u8)(s + (n & 4) * 4) + 4 * (n & 3), piece_column(k) + (n & 4 ? 8 : 0),
                   V(0x00E4 + n / 4) + 8 * (n & 3), rom8(tiles + n), p < 4 ? 0x22 : 0x23);
    V(0x00E8) = 0;
    if (--piece_time(k)) return;
    piece_time(k) = 3;
    if ((++piece_picture(k) & 15) == 9) piece_falls(k) = 0;
}

/* The falling pieces take the first sprites; Bowser's own move to the front half of the list. */
static void draw_bridge(u32 n)
{
    if (bridge_piece)
        for (u32 k = 0; k < 32; k++) {
            u32 s = (u8)(enemy_sprites(n) + k);
            V(SPRITES + k) = V(SPRITES + 0x100 + s);
            if ((s & 3) == 1 && V(SPRITES + k) >= OFF_SCREEN_Y) {
                V(SPRITES + k) = OFF_SCREEN_Y;
                size_of(s) = 0;
            }
            V(SPRITE_SIZES + k) = size_of(s);
            size_of(s) = 0;
            V(SPRITES + 0x100 + s) = OFF_SCREEN_Y;
        }
    V(0x00E7) = 0;
    for (u32 k = 0; k < PIECES; k++)
        if (piece_falls(k)) {
            draw_piece(k);
            V(0x00E7) += 32;
        }
}

/* ---------------------------------------------------------------- Bowser's pictures */

/* Two pairs of sparks that take turns. */
static void draw_last_hit(void)
{
    u32 k = ++last_hit_time / 4, left = ROM(BowserLastHitX1), right = ROM(BowserLastHitX2), y;
    if (last_hit_time >= 0x34) { last_hit = 0; return; }
    V(0x08F8) = rom8(left + k) + screen_x(1) + 0x18;
    V(0x08FC) = rom8(right + k) + screen_x(1) + 0x18;
    y = rom8(ROM(BowserLastHitY1) + k);
    V(0x08F9) = y ? (u8)(y + screen_y(1) + 0x10) : OFF_SCREEN_Y;
    y = rom8(ROM(BowserLastHitY2) + k);
    V(0x08FD) = y ? (u8)(y + screen_y(1) + 0x10) : OFF_SCREEN_Y;
    V(0x08FA) = rom8(ROM(BowserLastHitTile1) + k);
    V(0x08FE) = rom8(ROM(BowserLastHitTile2) + k);
    V(0x08FB) = rom8(ROM(BowserLastHitAttr1) + k);
    V(0x08FF) = rom8(ROM(BowserLastHitAttr2) + k);
}

/* The flame leaves his mouth. */
static void breathe_flame(void)
{
    u32 b = bowser_slot, n = new_flame, row = dice(n) & 3;
    enemy_x(n) = enemy_x(b) - 14;
    enemy_page(n) = enemy_page(b);
    enemy_y(n) = enemy_y(b) + 8;
    enemy_y_part(n) = (u8)row;                  /* the row it flies to */
    enemy_y_force(n) = rom8(ROM(SetupBowserFlamePos_043DTable) + (rom8(ROM(SetupBowserFlamePos_Table) + row) >= enemy_y(n)));
    repeated_enemy = 0;
    object_box_type(n + 1) = 8;
    enemy_y_high(n) = enemy_active(n) = 1;
    object_x_part(n + 1) = 0;
    enemy_state(n) = 0;
}

static u32 choose_pose(u32 n)
{
    if (bowser_pose_time)
        return bowser_pose == 8 ? rom8(ROM(BowserHitFramesFlash) + (bowser_pose_time >> 2 & 1)) : bowser_pose;
    if (!enemy_timer(n)) bowser_pose = 0;
    return bowser_pose >> 3;
}

static void next_pose(void)
{
    if (!bowser_pose_time) {
        if (++bowser_pose >= 0x30) bowser_pose = 0;
    } else if (!--bowser_pose_time) {
        if (bowser_pose == 6) {                 /* has taken a breath */
            bowser_pose = 7;
            bowser_pose_time = 0x28;
            sound_0 = 0x3A;
            breathe_flame();
        } else
            bowser_pose = 0;
    }
}

void draw_bowser(u32 n)
{
    u32 s = enemy_sprites(n), x = screen_x(1), y = screen_y(1), first, at;
    int right;

    if (last_hit) draw_last_hit();
    V(0x014C) = rom8(ROM(BowserHitFrames) + choose_pose(n));
    V(0x00DE) = enemy_direction(n);
    right = enemy_direction(n) == 1;
    slot = (u8)n;

    /* Six big sprites: head and body, three columns 8 pixels apart. */
    first = 6 * V(0x014C) + (right ? 0 : 0x2A);
    V(0x00DD) = (u8)(first + 6);
    for (u32 k = 0; k < 6; k++) {
        static const u8 column[] = {0, 0, 8, 16, 16, 16}, row[] = {0, 16, (u8)-8, 0, 16, (u8)-8};
        V(0x0900 + s + 4 * k) = (u8)(x + column[k]);
        V(0x0901 + s + 4 * k) = (u8)(y + row[k]);
        V(0x0903 + s + 4 * k) = right ? 0x21 : 0x61;
    }
    for (u32 k = 0; k < 6; k++) {
        V(0x0902 + (u8)(s + 4 * k)) = rom8(ROM(BowserHitTiles) + first + k);
        size_of((u8)(s + 4 * k)) = 2;
    }
    V(0x0CFC + (u8)(s + 24)) = V(0x0CF0 + (u8)(s + 24)) = 0;            /* the third and the last are small */

    at = ((enemy_page(n) << 8 | enemy_x(n)) - scroll_x) & 0xFFFF;
    set_word(0x00E4, at);
    set_word(0x00E6, at + 8);
    set_word(0x00E8, at + 16);
    if (lost_levels) {
        set_word(0x00E2, at + 0x40);
        if (V(0x00E3) == 0xFF) enemy_active(n) = enemy_state(n) = enemy_id(n) = 0;      /* far to the left */
    }
    if (V(0x00E5)) size_of(s) = size_of(s + 4) = 3;
    if (V(0x00E7)) size_of(s + 8) = 1;
    if (V(0x00E9)) size_of(s + 12) = size_of(s + 16) = size_of(s + 20) = 1;

    next_pose();
    if (!bowser_health) {                       /* falls, upside down */
        for (u32 k = 0; k < 6; k++) V(0x0903 + (u8)(s + 4 * k)) |= 0x80;
        V(0x0901 + s) = V(0x090D + s) = V(0x0901 + s) + 8;
        V(0x0905 + s) = V(0x0911 + s) = V(0x0905 + s) - 0x18;
        V(0x0909 + s) = V(0x0915 + s) = V(0x0909 + s) + 0x20;
    }
    draw_bridge(n);
}

/* ---------------------------------------------------------------- what Bowser does */

u32 next_flame_time(void)
{
    u32 k = V(0x0367);
    V(0x0367) = (k + 1) & 7;
    return rom8(ROM(SetFlameTimer_Table) + k);
}

/* Draws him and lets him hurt the player.  The second slot stands 16 pixels behind him so that fireballs hit
 * his back as well. */
static void show_bowser(Cpu *c, u32 n)
{
    u32 other;
    V(0x036A)++;
    find_hidden_parts(n + 1, 1);
    find_enemy_position(n);
    draw_enemy(c, n);
    if (!enemy_state(n)) {
        object_box_type(n + 1) = 10;
        make_enemy_box(n);
        if (V(0x0770) != 2) touch_player(c, n);
    }
    other = second_slot;
    enemy_x(other) = enemy_x(n) + (enemy_direction(n) & 1 ? -16 : 16);
    enemy_y(other) = enemy_y(n) + 8;
    enemy_state(other) = enemy_state(n);
    enemy_direction(other) = enemy_direction(n);
    if (!V(0x0097)) V(0x0097) = music = (lost_levels ? both_bowsers != 0 : world == 7) ? 5 : 4;
    enemy_id(other) = BOWSER;
    enemy_look(other) = 0x20;
    V(0x036A) = 0;
}

static void walk_to_and_fro(u32 n)
{
    if (!--bowser_step) {
        bowser_step = 0x20;
        bowser_body ^= 1;
    }
    if (!(frame & 15)) enemy_direction(n) = 2;
    if (enemy_timer(n) && from_player(n) < 0) {                 /* the player is behind him: turns and runs */
        enemy_direction(n) = 1;
        bowser_way = 2;
        enemy_timer(n) = 0x20;
        flame_timer = 0x20;
        if (enemy_x(n) >= 0xB0) return;
    }
    if (frame & 3) return;
    if (enemy_x(n) == bowser_home) bowser_range = rom8(ROM(RunBowser_06DCTable) + (dice(n) & 3));
    enemy_x(n) += bowser_way;
    if (enemy_direction(n) != 1) {
        u8 away = enemy_x(n) - bowser_home, back = 0xFF;
        if (away & 0x80) { away = (u8)-away; back = 1; }
        if (away >= bowser_range) bowser_way = back;
    }
}

static void hop_and_throw(u32 n)
{
    if (!enemy_timer(n)) {
        sinks(n);
        if (world >= 5 && !(frame & 3)) throw_hammer(n);
        if (enemy_y(n) >= 0x80) enemy_timer(n) = rom8(ROM(RunBowser_06DCTable) + (dice(n) & 3));
    } else if (enemy_timer(n) == 1) {
        enemy_y(n)--;
        stop_falling(n);
        enemy_y_speed(n) = 0xFE;
    }
}

/* In worlds 1 to 5 and 8: opens his mouth, and 32 frames later comes the flame. */
static void maybe_breathe(void)
{
    if (world != 7 && world >= 5) return;
    if (flame_timer) return;
    flame_timer = 0x20;
    bowser_body ^= 0x80;
    if (bowser_body & 0x80) return;
    flame_timer = next_flame_time() - (hard_enemies ? 16 : 0);
    repeated_enemy = 21;
}

static void run_bowser(Cpu *c, u32 n)
{
    if (enemy_state(n) & EN_DEFEATED) {
        if (enemy_y(n) < 0xE0) {
            sinks(n);
            show_bowser(c, n);
        } else if (!lost_levels || both_bowsers || V(0x0201) == 2)
            erase_all_enemies();
        return;
    }
    repeated_enemy = 0;
    if (!frozen) {
        if (!(bowser_body & 0x80)) walk_to_and_fro(n);
        hop_and_throw(n);
    }
    maybe_breathe();
    show_bowser(c, n);
}

/* After the player has touched the axe.  Bowser waits until the bridge is gone, then he falls. */
static void collapse_bridge(Cpu *c)
{
    u32 n = bowser_slot;
    if (enemy_id(n) == BOWSER) {
        slot = (u8)n;
        if (enemy_state(n) & EN_IN_AIR && enemy_y(n) < 0xE0) {
            sinks(n);
            show_bowser(c, n);
            return;
        }
        if (!enemy_state(n)) {
            if (!--bowser_step) {
                bowser_step = 4;
                bowser_body ^= 1;
                scratch(5) = 2;                 /* address of the piece in video memory */
                scratch(4) = rom8(ROM(BridgeCollapse_Temp04Table) + bridge_piece);
                drop_piece();
                c->X = 0x18;                    /* nothing in its place */
                c->Y = (V(0x1700) + 1) & 255;
                call_near(c, lost_levels ? AT_SMBLL_PutBlockMetatile_Write : AT_SMB1_PutBlockMetatile_AtAddr);
                set_word(0x1700, word(0x1700) + 16);
                sound_3 = 0x16;
                if (!bridge_piece) {
                    bowser_pose = 8;
                    bowser_pose_time = 0xFF;
                }
                if (++bridge_piece == 15) {
                    stop_falling(n);
                    enemy_state(n) = EN_IN_AIR;
                }
            }
            show_bowser(c, n);
            return;
        }
    }
    if (!V(0x0095)) V(0x0095) = music = 11;
    V(0x0772)++;                                /* on with the end of the world */
    erase_all_enemies();
}

/* ---------------------------------------------------------------- flames */

/* Two sprites, and a puff of smoke that it leaves behind every 24 frames. */
static void draw_flame(u32 n)
{
    u32 s = enemy_sprites(n), x = enemy_page(n) << 8 | enemy_x(n), k = V(0x0F58 + n) >> 3, tile;
    if (k == 3) {
        u32 puff = x + 16;
        V(0x0F36 + n) = 1;
        V(0x0F62 + n) = (u8)puff;
        V(0x0F6B + n) = (u8)(puff >> 8);
        V(0x0F74 + n) = screen_y(1);
        V(0x0F58 + n) = 0;
        k = 0;
    }
    tile = rom8(ROM(DrawBowserFlame_OAMTable) + k);
    put_sprite(s, screen_x(1), screen_y(1), tile, 0x21);
    put_sprite(s + 4, screen_x(1) + 8, screen_y(1), tile + 1, 0x21);
    V(0x00E4) = (u8)k;
    set_word(0x00E5, x - scroll_x);
    set_word(0x00E7, word(0x00E5) + 8);
    V(0x00E9) = 2;
    size_of(s) = 2 | (V(0x00E6) != 0);
    size_of(s + 4) = 2 | (V(0x00E8) != 0);
    if (V(0x0F36 + n)) {
        set_word(0x00E5, (V(0x0F6B + n) << 8 | V(0x0F62 + n)) - scroll_x);
        put_sprite(s + 8, V(0x00E5), (V(0x0F58 + n) >> 1) + 4 + V(0x0F74 + n), rom8(ROM(DrawBowserFlame_OAMTable_2) + k), 0x28);
        V(0x00E9) = 0;
        size_of(s + 8) = V(0x00E6) != 0;
    }
    V(0x0F58 + n)++;
}

static void fly_flame(u32 n)
{
    if (n == V(0x0F4D) && bowser_pose_time && bowser_pose == 6) return;        /* not breathed yet */
    if (!frozen) {
        u32 speed = scratch(0) = hard_enemies ? FASTER(0x60, 0x90) : FASTER(0x40, 0x70), x;
        x = (enemy_page(n) << 16 | enemy_x(n) << 8 | object_x_part(n + 1)) - 0x100 - speed;
        object_x_part(n + 1) = (u8)x;
        enemy_x(n) = (u8)(x >> 8);
        enemy_page(n) = (u8)(x >> 16);
        if (enemy_y(n) != rom8(ROM(Unref_PlaceEnemyFromSlotY_Table) + enemy_y_part(n)))
            enemy_y(n) += enemy_y_force(n);
    }
    find_enemy_position(n);
    if (!enemy_state(n)) draw_flame(n);
}

/* ---------------------------------------------------------------- the end of a level */

/* Four big sprites around the middle. */
static void draw_explosion(u32 picture, u32 s)
{
    u32 tile = rom8(ROM(DrawExplosion_Fireworks_Table) + picture);
    u32 look = rom8(ROM(DrawExplosion_Fireworks_OAMTable) + (u8)(enemy_y_speed(slot) - 1));
    for (u32 k = 0; k < 4; k++) {
        static const u8 turn[] = {0x20, 0xA0, 0x60, 0xE0};
        put_sprite(s + 4 * k, screen_x(2) - 8 + (k & 2) * 8, screen_y(2) - 16 + (k & 1) * 16, tile, look | turn[k]);
        size_of(s + 4 * k) = 2;
    }
}

static void end_area_points(void)
{
    add_digits(!lost_levels && current_player ? 0x11 : 0x0B);
    print_score(current_player << 4 | 4);
}

static void run_firework(u32 n)
{
    if (!--enemy_y_speed(n)) {
        enemy_y_speed(n) = 8;
        if (++enemy_x_speed(n) == 1)
            sound_0 = 0x29;
        else if (enemy_x_speed(n) >= 4) {
            u32 s = enemy_sprites(n);
            enemy_active(n) = 0;
            for (u32 k = 0; k < 16; k += 4) size_of(s + k) = 3;
            V(0x0149) = 5;                      /* 500 points */
            end_area_points();
            return;
        }
    }
    find_enemy_position(n);
    screen_x(2) = screen_x(1);
    screen_y(2) = screen_y(1);
    draw_explosion(enemy_x_speed(n), enemy_sprites(n));
}

/* 50 points for each unit of time. */
static void tally_time(void)
{
    V(0x014A) = 0xFF;                           /* one less */
    add_digits(0x23);
    V(0x014A) = 5;
    end_area_points();
}

static void draw_star_flag(u32 n)
{
    u32 s = enemy_sprites(n);
    find_enemy_position(n);
    put_sprite(s, screen_x(1), screen_y(1), ((frame & 0x18) >> 2) + 4, 0x0B);
    size_of(s) = 2;
}

/* The last digit of the clock decides.  In The Lost Levels it must also be the last digit of the coins. */
static void count_fireworks(u32 n)
{
    enum { COUNTING_SOUND = 0x4B };
    u32 digit = V(0x07EB), fireworks = 0xFF, place = 0;     /* none; place: where the first one is */
    if (lost_levels) {
        if (digit == V(0x07DF)) fireworks = digit & 1 ? 3 : 6;
    } else if (digit == 1 || digit == 3 || digit == 6)
        fireworks = digit;
    if (fireworks == 1) place = 5;
    if (fireworks == 3) place = 3;
    fireworks_left = (u8)fireworks;
    enemy_state(n) = (u8)place;
    if ((sound_reply(3) & 0x7F) != COUNTING_SOUND) sound_3 = COUNTING_SOUND;
    flag_task++;
}

static void raise_flag(u32 n)
{
    V(0x001B) = 1;
    if (enemy_y(n) >= 0x72) {
        enemy_y(n)--;
        draw_star_flag(n);
    } else if ((s8)fireworks_left > 0) {
        repeated_enemy = 22;                    /* first the fireworks */
        draw_star_flag(n);
    } else {
        draw_star_flag(n);
        enemy_long_timer(n) = 6;
        flag_task++;
    }
}

/* ================================================================ glue */

BOTH_GAMES(KillAllEnemies, RTS, 4700)
{
    erase_all_enemies();
    c->X = slot;
    return DONE;
}

BOTH_GAMES(BridgeCollapse, RTS, 11800)
{
    collapse_bridge(c);
    c->X = slot;
    return DONE;
}

BOTH_GAMES(RunBowser, RTS, 14800)
{
    run_bowser(c, c->X);
    c->X = slot;
    return DONE;
}

BOTH_GAMES(DrawBowser, RTL, 12000)
{
    draw_bowser(c->X);
    c->X = slot;
    return DONE;
}

BOTH_GAMES(RunBowserFlame, RTS, 10900)
{
    u32 n = c->X;
    fly_flame(n);
    find_hidden_parts(n + 1, 1);
    find_enemy_position(n);
    make_enemy_box(n);
    touch_player(c, n);
    erase_if_far(n);
    c->X = n;
    return DONE;
}

BOTH_GAMES(RunFireworks, RTS, 2800)
{
    run_firework(c->X);
    c->X = slot;
    return DONE;
}

BOTH_GAMES(TallyTimerToScore, RTS, 460)
{
    tally_time();
    c->X = slot;
    return DONE;
}

BOTH_GAMES(RunStarFlagObj, RTS, 480)
{
    enum { WAIT, COUNT_FIREWORKS, POINTS, RAISE, DELAY, OVER };
    u32 n = c->X, entry = ROM(RunStarFlagObj_Ptrs) + 2 * flag_task;
    repeated_enemy = 0;
    if (flag_task >= OVER) return DONE;
    scratch(4) = (u8)(ROM(RunStarFlagObj_Ptrs) - 1);
    scratch(5) = (u8)((ROM(RunStarFlagObj_Ptrs) - 1) >> 8);
    scratch(6) = rom8(entry);
    scratch(7) = rom8(entry + 1);
    switch (flag_task) {
    case COUNT_FIREWORKS: count_fireworks(n); break;
    case POINTS:
        if (V(0x07E9) | V(0x07EA) | V(0x07EB))
            tally_time();
        else {
            sound_3 = V(0x0E1A) = 0x4C;
            flag_task++;
        }
        break;
    case RAISE: raise_flag(n); break;
    case DELAY:
        draw_star_flag(n);
        if (!enemy_long_timer(n) && !V(0x07B1)) flag_task++;
    }
    c->X = slot;
    return DONE;
}

BOTH_GAMES(RunRetainerObj, RTS, 14300)
{
    u32 n = c->X;
    find_hidden_parts(n + 1, 1);
    find_enemy_position(n);
    draw_enemy(c, n);
    c->X = slot;
    return DONE;
}
