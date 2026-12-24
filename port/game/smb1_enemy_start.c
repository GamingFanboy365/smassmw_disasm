/* Super Mario Bros. / The Lost Levels: how enemies and platforms begin, in slot n.
 *
 * Besides the enemies of the list there are "frenzies": from some place on the game itself sends
 * more and more of one kind (repeated_enemy) until another entry ends that. */
#include "smb1.h"

#define FASTER(usa, europe)  (EUROPE ? (europe) : (usa))    /* 50 frames a second instead of 60 */

#define frenzy_timer         V(0x079B)
#define dice(n)              V(0x07B7 + (n))    /* random */
#define letter_world         V(0x07FB)          /* The Lost Levels: worlds A to D */
#define centre_column        object_x_part      /* some kinds have another use for these */

enum { SMALL = 9, TALL = 3, HAMMER_BRO_SIZE = 11, PLANT_SIZE = 12, FLAME_SIZE = 8 };   /* shapes of boxes */

static u32 right_edge(void) { return right_edge_page << 8 | right_edge_x; }

static void put_at(u32 n, u32 x)
{
    enemy_x(n) = (u8)x;
    enemy_page(n) = (u8)(x >> 8);
}

/* Faces left and does not fall yet. */
static void ready(u32 n, u32 box)
{
    object_box_type(n + 1) = (u8)box;
    enemy_direction(n) = 2;
    stop_falling(n);
}

static void appears(u32 n) { enemy_active(n) = enemy_y_high(n) = 1; }

static void normal_enemy(u32 n)
{
    enemy_x_speed(n) = rom8(ROM(InitNormalEnemy_EnemyXSpeedTable) + (hard_mode != 0));
    ready(n, TALL);
}

static void flies_level(u32 n)
{
    enemy_x_speed(n) = 0;
    ready(n, TALL);
}

/* ---------------------------------------------------------------- enemies of the list */

void start_podoboo(u32 n)
{
    enemy_y(n) = 0xD0;
    enemy_y_high(n) = 1;
    enemy_long_timer(n) = 1;
    enemy_state(n) = 0;
    V(0x0B00 + n) = 1;                          /* the splash: what it shows, and since when */
    V(0x0B09 + n) = 0;
    sound_3 = 0x27;
    ready(n, SMALL);
}

static void start_hammer_bro(u32 n)
{
    V(0x03A2 + n) = 0;
    enemy_x_speed(n) = 0;
    if (!lost_levels || world < world_7)        /* from there on they come closer at once */
        enemy_long_timer(n) = rom8(ROM(InitHammerBro_07A2Table) + hard_enemies);
    ready(n, HAMMER_BRO_SIZE);
}

/* Flies around a middle that is 48 pixels lower, or 32 higher when it begins in the lower half. */
static void start_red_flying_koopa(u32 n)
{
    centre_column(n + 1) = enemy_y(n);
    enemy_x_speed(n) = enemy_y(n) + (enemy_y(n) & 0x80 ? 0xE0 : 0x30);
    ready(n, TALL);
}

static void start_jumping_koopa(u32 n)
{
    enemy_direction(n) = 2;
    enemy_x_speed(n) = lost_levels ? 0xF4 : FASTER(0xF8, 0xF6);
    object_box_type(n + 1) = TALL;
}

/* Plants of The Lost Levels have two colours; the red ones, from world 4 on, come out even when the
 * player is close. */
void start_piranha_plant(u32 n)
{
    if (lost_levels) {
        int green = !letter_world && world < 3;
        V(0x0F24) = scratch(0) = green ? 0x2A : 0x2C;
        V(0x0F25) = scratch(1) = green ? 0x21 : 0x13;
    }
    enemy_x_speed(n) = 1;
    enemy_state(n) = enemy_y_speed(n) = 0;
    enemy_y_force(n) = enemy_y(n);              /* the lowest and the highest row */
    enemy_y_part(n) = enemy_y(n) - 0x18;
    object_box_type(n + 1) = PLANT_SIZE;
}

static void start_lakitu(u32 n)
{
    V(0x06D1) = 0;
    flies_level(n);
}

static void start_retainer(u32 n)
{
    enemy_y(n) = world == 7 || (lost_levels && world == 12) ? 0x70 : 0xB8;      /* the princess, higher up */
}

/* Long fire bars and Bowser need more sprites than one slot has.  The second slot only points at the
 * first: $80 and its number. */
static void take_second_slot(u32 n)
{
    u32 other = 0;
    while (enemy_active(other)) other++;
    V(0x06CF) = (u8)other;
    enemy_active(other) = (u8)(n | 0x80);
    enemy_page(other) = enemy_page(n);
    enemy_x(other) = enemy_x(n);
    enemy_active(n) = 1;
    enemy_y_high(other) = 1;
    enemy_y(other) = enemy_y(n);
}

static void start_firebar(u32 n)
{
    enum { FIRST = 27 };
    u32 kind;
    if (enemy_id(n) == LONG_FIREBAR) take_second_slot(n);
    enemy_x_speed(n) = 0;
    kind = enemy_id(n) - FIRST;
    V(0x0388 + n) = rom8(ROM(InitShortFirebar_0388Table) + kind);       /* how fast it turns */
    V(0x0203 + n) = rom8(ROM(InitShortFirebar_0203Table) + kind);       /* and which way */
    enemy_y(n) += 4;
    put_at(n, (enemy_page(n) << 8 | enemy_x(n)) + 4);
    object_box_type(n + 1) = TALL;
}

static void start_bowser(u32 n)
{
    if (lost_levels)                            /* only one at a time; some castles have two */
        for (int k = 4; k >= 0; k--)
            if (k != slot && enemy_id(k) == BOWSER) enemy_id(k) = enemy_active(k) = 0;
    take_second_slot(n);
    bowser_slot = (u8)n;
    bowser_body = 0;
    bridge_piece = 0;
    bowser_home = enemy_x(n);
    flame_timer = 0xDF;
    enemy_direction(n) = 0xDF;
    bowser_step = 0x20;
    enemy_timer(n) = 0x20;
    enemy_look(n) = 0x20;
    bowser_health = 5;
    bowser_way = 2;
}

/* ---------------------------------------------------------------- platforms */

static void shift(u32 n, u32 how)
{
    u32 by = rom8(ROM(PosPlatform_EnemyXTable) + how) | (u32)rom8(ROM(PosPlatform_EnemyPageTable) + how) << 8;
    put_at(n, (enemy_page(n) << 8 | enemy_x(n)) + by);
}

static void size_of_platform(u32 n)             /* shorter in castles and later in the game */
{
    object_box_type(n + 1) = area_type == 3 || hard_enemies ? 5 : 6;
}

static void still_platform(u32 n)
{
    stop_falling(n);
    size_of_platform(n);
}

/* Two platforms on one rope: $03A0 holds the slot of the first until the second one comes. */
static void start_balance_platform(u32 n)
{
    u8 other = V(0x03A0);
    enemy_y(n) -= 2;
    if (!hard_enemies) shift(n, 2);
    enemy_state(n) = other;
    V(0x03A0) = other & 0x80 ? (u8)n : 0xFF;
    enemy_direction(n) = 0;
    shift(n, 0);
    standing_on(n) = NOBODY;
    still_platform(n);
}

static void start_vertical_platform(u32 n)      /* its highest row and its middle */
{
    int low = enemy_y(n) & 0x80;
    centre_column(n + 1) = low ? (u8)-enemy_y(n) : enemy_y(n);
    enemy_x_speed(n) = enemy_y(n) + (low ? 0xC0 : 0x40);
    still_platform(n);
}

static void start_lift(u32 n, int up)
{
    enemy_y_force(n) = up ? 0x10 : 0xF0;
    enemy_y_speed(n) = up ? 0xFF : 0;
    shift(n, 1);
    object_box_type(n + 1) = 4;
}

/* ---------------------------------------------------------------- frenzies */

/* Just right of the screen. */
static void enter_from_right(u32 n, u32 y)
{
    enemy_y(n) = (u8)y;
    put_at(n, right_edge() + 0x20);
    object_box_type(n + 1) = FLAME_SIZE;
    appears(n);
    object_x_part(n + 1) = 0;
    enemy_state(n) = 0;
}

static void lakitu_throws_spiny(u32 n, u32 lakitu)
{
    u32 speeds, at = dice(n) & 3;
    if (object_y(0) < 0x2C || enemy_state(lakitu)) return;
    enemy_page(n) = enemy_page(lakitu);
    enemy_x(n) = enemy_x(lakitu);
    enemy_y_high(n) = 1;
    enemy_y(n) = enemy_y(lakitu) - 8;
    speeds = lost_levels ? AT_SMBLL_LakituAndSpinyHandler_Temp03Table : AT_SMB1_CreateSpiny_Temp01Table;
    for (u32 k = 0; k < 3; k++) scratch(3 - k) = rom8(speeds + at + 4 * k);
    /* The original works out here how fast to throw it at the player, and then
     * overwrites the result by mistake: it always drops straight down (0), or nearly (2). */
    lakitu_speed(n);
    ready(n, SMALL);
    enemy_x_speed(n) = lost_levels ? 2 : 0;
    enemy_direction(n) = 1;
    enemy_y_speed(n) = 0xFD;
    enemy_active(n) = 1;
    enemy_state(n) = EN_SPECIAL;                /* still an egg */
}

/* Lakitu throws one every now and then.  If he is gone he comes back after some time. */
static void send_spiny(u32 n)
{
    if (frenzy_timer || n >= 9) return;
    frenzy_timer = 0x80;
    for (int k = 8; k >= 0; k--)
        if (enemy_id(k) == LAKITU) { lakitu_throws_spiny(n, (u32)k); return; }
    if (++V(0x06D1) < (lost_levels ? 3 : 7)) return;
    for (int k = 8; k >= 0; k--)
        if (!enemy_active(k)) {
            enemy_state(k) = 0;
            enemy_id(k) = LAKITU;
            start_lakitu((u32)k);
            enter_from_right((u32)k, lost_levels && (letter_world || world >= world_7) ? 0x60 : 0x20);
            return;
        }
}

/* Jumps out of the depth in front of a player who runs, or somewhere around one who stands. */
static void send_flying_cheep(u32 n)
{
    u32 random = dice(n) & 3, k, side, distance, x, running = object_x_speed(0);
    if (frenzy_timer) return;
    ready(n, SMALL);
    frenzy_timer = rom8(ROM(FlyCCTimerData) + (dice(n + 1) & 3));
    scratch(0) = hard_enemies ? 4 : 3;          /* so many at once */
    if (n >= scratch(0)) return;

    scratch(1) = (u8)random;
    enemy_y_speed(n) = FASTER(0xFB, 0xFA);
    k = !running ? 0 : running < FASTER(0x19, 0x1D) ? 4 : 8;
    scratch(0) = dice(n + 1) & 3 ? dice(n + 2) & 15 : (u8)(k + random);
    k += random;
    enemy_x_speed(n) = rom8(ROM(FlyCCXSpeedData) + k);
    enemy_direction(n) = 1;
    if (!running) {
        k = scratch(0);
        if (k & 2) {
            enemy_x_speed(n) = (u8)-enemy_x_speed(n);
            enemy_direction(n)++;
        }
    }
    side = k & 2;
    distance = rom8(ROM(FlyCCXPositionData) + k);
    x = object_page(0) << 8 | object_x(0);
    put_at(n, side ? x + distance : x - distance);
    appears(n);
    enemy_y(n) = 0xF8;
}

/* While Bowser is not there yet his flames already fly in from the right.  Otherwise he
 * breathes the flame: his own code places it. */
static void send_flame(u32 n)
{
    if (frenzy_timer) return;
    enemy_y_force(n) = 0;
    bowser_pose = 6;
    bowser_pose_time = 0x18;
    V(0x0F4D) = (u8)n;
    if (enemy_id(bowser_slot) != BOWSER) {
        frenzy_timer = next_flame_time() + (hard_enemies ? 0x10 : 0x20);
        enemy_y_part(n) = dice(n) & 3;
        enter_from_right(n, rom8(ROM(Unref_PlaceEnemyFromSlotY_Table) + enemy_y_part(n)));
        bowser_pose_time = V(0x0F4D) = bowser_pose = 0;
        sound_3 = 0x17;
    }
    new_flame = (u8)n;
}

static void send_firework(u32 n)
{
    u32 flag = 9, x, k;
    if (frenzy_timer) return;
    frenzy_timer = 0x20;
    V(0x06D7)--;                                /* fireworks to go */
    while (enemy_id(flag) != STAR_FLAG) flag = (flag - 1) & 255;
    x = (enemy_page(flag) << 8 | enemy_x(flag)) - 0x30;
    scratch(0) = (u8)(x >> 8);
    k = (u8)(V(0x06D7) + enemy_state(flag));
    put_at(n, x + rom8(ROM(InitFireworks_EnemyXTable) + k));
    enemy_y(n) = rom8(ROM(InitFireworks_EnemyYTable) + k);
    appears(n);
    enemy_x_speed(n) = 0;
    enemy_y_speed(n) = 8;                       /* frames of one picture */
}

/* Bullet Bills on land, Cheep Cheeps in the water.  No height comes twice before
 * all eight have been used: a bit each in $06DD. */
static void send_bullet_or_cheep(Cpu *c, u32 n)
{
    u32 id = BULLET_BILL, k, bit;
    if (frenzy_timer) return;
    if (area_type != UNDER_WATER) {
        for (k = 0; k < 9; k++)
            if (enemy_active(k) && enemy_id(k) == BULLET_BILL) return;
        sound_3 = 9;
    } else {
        if (n >= 3) return;
        id = rom8(ROM(BulletBillCheepCheep_EnemyIDTable) + (((dice(n) >= 0xAA) + (world != 1)) & 1));
    }
    enemy_id(n) = (u8)id;
    if (V(0x06DD) == 0xFF) V(0x06DD) = 0;
    for (k = dice(n) & 7; (bit = rom8(ROM(BitMasks) + k)) & V(0x06DD); ) k = (k + 1) & 7;
    V(0x06DD) |= bit;
    enter_from_right(n, rom8(ROM(BulletBillCheepCheep_Table) + k));
    enemy_y_part(n) = 0;
    frenzy_timer = 0x20;
    start_kind(c, n);
}

static void send_repeated_enemy(Cpu *c, u32 n)
{
    u32 kind = enemy_id(n) - 0x12, entry = ROM(InitEnemyFrenzy_Ptrs) + 2 * kind;
    repeated_enemy = enemy_id(n);
    scratch(4) = rom8(entry);
    scratch(5) = rom8(entry + 1);
    switch (kind) {
    case 0: send_spiny(n); break;
    case 2: send_flying_cheep(n); break;
    case 3: send_flame(n); break;
    case 4: send_firework(n); break;
    case 5: send_bullet_or_cheep(c, n); break;
    }
}

static void end_of_repeating(u32 n)
{
    for (int k = 9; k >= 0; k--)
        if (enemy_id(k) == LAKITU) enemy_state(k) = 1;          /* flies away */
    repeated_enemy = 0;
    enemy_active(n) = 0;
}

/* ---------------------------------------------------------------- each kind its own way */

void start_kind(Cpu *c, u32 n)
{
    u32 id = enemy_id(n), entry = ROM(CheckpointEnemyID_Ptrs) + 2 * id;
    if (id < FIRST_SPECIAL) {
        enemy_y(n) += 8;
        enemy_box_hidden(n) = 1;
    }
    scratch(4) = rom8(entry);                   /* where the original jumps to */
    scratch(5) = rom8(entry + 1);
    switch (id) {
    case GREEN_KOOPA: case 1: case BUZZY_BEETLE: normal_enemy(n); break;
    case RED_KOOPA: normal_enemy(n); enemy_state(n) = 1; break;
    case UPSIDE_DOWN_PIRANHA: if (lost_levels) start_piranha_plant(n); break;
    case HAMMER_BRO: start_hammer_bro(n); break;
    case GOOMBA: normal_enemy(n); ready(n, SMALL); break;
    case BLOOBER: enemy_x_speed(n) = 0; ready(n, SMALL); break;
    case BULLET_BILL: enemy_direction(n) = 2; object_box_type(n + 1) = SMALL; break;
    case SWIMMING_CHEEP_1: case SWIMMING_CHEEP_2:
        ready(n, SMALL);
        enemy_x_speed(n) = dice(n) & 0x10;      /* up or down first */
        enemy_y_force(n) = enemy_y(n);
        break;
    case PODOBOO: start_podoboo(n); break;
    case PIRANHA_PLANT: start_piranha_plant(n); break;
    case JUMPING_KOOPA: start_jumping_koopa(n); break;
    case RED_FLYING_KOOPA: start_red_flying_koopa(n); break;
    case GREEN_FLYING_KOOPA: flies_level(n); break;
    case LAKITU: if (repeated_enemy) erase_enemy(n); else start_lakitu(n); break;
    case SPINY: case FLYING_CHEEP: case 21: case 22: case 23: send_repeated_enemy(c, n); break;
    case 24: end_of_repeating(n); break;
    case 27: case 28: case 29: case 30: case LONG_FIREBAR: start_firebar(n); break;
    case BALANCE_PLATFORM: start_balance_platform(n); break;
    case VERTICAL_PLATFORM: start_vertical_platform(n); break;
    case BIG_LIFT_UP: case BIG_LIFT_DOWN: start_lift(n, id == BIG_LIFT_UP); size_of_platform(n); break;
    case FALLING_PLATFORM: standing_on(n) = NOBODY; still_platform(n); break;
    case SIDEWAYS_PLATFORM: case FLYING_PLATFORM: enemy_x_speed(n) = 0; still_platform(n); break;
    case SMALL_LIFT_UP: case SMALL_LIFT_DOWN: start_lift(n, id == SMALL_LIFT_UP); break;
    case BOWSER: start_bowser(n); break;
    case POWER_UP: start_power_up(); break;
    case VINE: start_vine(n, 2 * VINE); break;
    case RETAINER: start_retainer(n); break;
    }
}

void start_enemy(Cpu *c, u32 n)
{
    enemy_state(n) = 0;
    start_kind(c, n);
}

/* Two or three of a kind next to each other: numbers $37 to $3E of the list. */
void start_group(Cpu *c, u32 kind)
{
    scratch(1) = kind >= 4 ? GREEN_KOOPA : hard_mode ? BUZZY_BEETLE : GOOMBA;
    scratch(0) = kind & 2 ? 0x70 : 0xB0;
    scratch(2) = right_edge_page;
    scratch(3) = right_edge_x;
    for (V(0x06D3) = 2 + (kind & 1); V(0x06D3); V(0x06D3)--) {
        u32 n = 0, x = scratch(2) << 8 | scratch(3);
        while (n < 9 && enemy_active(n)) n++;
        if (n == 9) break;
        enemy_id(n) = scratch(1);
        put_at(n, x);
        x += 0x18;
        scratch(3) = (u8)x;
        scratch(2) = (u8)(x >> 8);
        enemy_y(n) = scratch(0);
        appears(n);
        start_kind(c, n);
    }
}

/* ---------------------------------------------------------------- mazes */

/* At the start of some pages of three castles the game looks whether the player took the
 * right way, $0745: at the given height on the ground.  If not, it goes back four pages. */
#define way_checked          V(0x0745)
#define ways_so_far          V(0x06DA)
#define right_ways           V(0x06D9)
#define wrong_way_heard      V(0x0EDB)

static void go_back(u32 place)
{
    static const u16 pages[] = {0x0078, 0x0725, 0x071A, 0x071B, 0x072A};
    for (u32 k = 0; k < 5; k++) V(pages[k]) -= 4;
    V(0x073B) = V(0x072B) = V(0x0739) = V(0x073A) = 0;          /* the lists from the start */
    V(0x072C) = rom8((lost_levels ? AT_SMBLL_LoopCmdAreaPointers : AT_SMB1_ExecGameLoopback_AreaDataOffsetTable) + place);
    wrong_way_heard = 0;
    erase_all_enemies();
}

static void wrong_way_sound(void)
{
    if (!wrong_way_heard) sound_3 = wrong_way_heard = 0x2A;
}

void check_maze(void)
{
    int place = lost_levels ? 12 : 11, right, back;
    if (!way_checked || V(0x0726)) return;
    while (--place >= 0)
        if (rom8(ROM(LoopCmdWorld) + place) == world && rom8(ROM(LoopCmdPage) + place) == V(0x0725)) break;
    if (place < 0) return;

    right = object_y(0) == rom8(ROM(LoopCmdYPos) + place) && !player_state;
    if (right && !wrong_way_heard) sound_3 = 0x29;
    if (!right) wrong_way_sound();
    if (lost_levels || world == world_7 || (right && wrong_way_heard)) {
        /* Several forks in a row count together. */
        u32 forks = lost_levels ? rom8(AT_SMBLL_LoopCmdCount + place) : 3;
        if (right && (lost_levels || !wrong_way_heard)) right_ways++;
        if (++ways_so_far != forks) { way_checked = 0; return; }
        back = right_ways != forks;
    } else
        back = !right;
    if (back) go_back((u32)place);
    ways_so_far = right_ways = 0;
    way_checked = 0;
}

/* ================================================================ glue */

BOTH_GAMES(InitEnemyObject, RTS, 900)
{
    start_enemy(c, c->X);
    return DONE;
}

BOTH_GAMES(CheckpointEnemyID, RTS, 790)
{
    start_kind(c, c->X);
    return DONE;
}

BOTH_GAMES(InitPiranhaPlant, RTS, 740)
{
    start_piranha_plant(c->X);
    return DONE;
}
