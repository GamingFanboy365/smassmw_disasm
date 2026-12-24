/* Super Mario Bros. / The Lost Levels: what happens after Bowser.
 *
 * In worlds 1 to 7 a mushroom retainer waits at the end of the castle: they open a bag, hop out and
 * thank the player, a little differently in every world.  After the last castle the princess comes
 * down, and the ending scene follows.  Both games have their own copy of all this under other names. */
#include "smb1.h"

/* ---------------------------------------------------------------- the retainers' scenes */

#define retainer_x           screen_x(1)
#define retainer_y           enemy_y(0)
#define blink_timer          V(0x0F7D)          /* in a scene: until the next picture of the bag */
#define scene_runs           V(0x0F7E)
#define bag_picture          V(0x0F7F)          /* in world 7 a counter for the whole scene */
#define scene_part           V(0x0B9C)          /* 0: not set up yet */
#define was_high             V(0x0B9D)
#define pose                 V(0x0B9E)
#define pause                V(0x0B9F)
#define counter              V(0x0BA0)
#define landing_pause        V(0x0BA1)
#define sound_played         V(0x0BA4)
#define end_timer            V(0x0BA6)          /* negative: not started */
#define end_reached          V(0x0BA7)
#define spark_x(n)           V(0x0BB0 + (n))
#define spark_y(n)           V(0x0BB4 + (n))
#define spark_age(n)         V(0x0BB8 + (n))
#define hopper_x(n)          V(0x0BB0 + (n))
#define hopper_pose(n)       V(0x0BB8 + (n))
#define all_landed           V(0x0BB4)
#define player_stands_at     V(0x03CE)
enum { NORMAL = 0x2D, FLIPPED = 0x6D, FLOOR = 0xB8, JUMP = 0xFE };

static void sprite(u32 at, u32 x, u32 y, u32 tile, u32 look)
{
    u8 *s = &wram[SPRITES + 0x100 + at];
    s[0] = (u8)x; s[1] = (u8)y; s[2] = (u8)tile; s[3] = (u8)look;
}

static void big_sprite(u32 at, u32 x, u32 y, u32 tile, u32 look)
{
    sprite(at, x, y, tile, look);
    V(SPRITE_SIZES + 0x100 + at) = 2;
}

static void play_once(void)
{
    if (!sound_played) sound_1 = sound_played = 1;
}

/* The retainer jumps out of the bag.  Only once they are above it are they drawn in front of it. */
static void hop(u32 high)
{
    play_once();
    scratch(0) = 0x20;
    scratch(2) = 4;
    move_by_gravity(1, 0);
    if (retainer_y < high) was_high = 1;
}

static void stop_hopping(u32 speed)
{
    enemy_y_speed(0) = (u8)speed;
    enemy_y_force(0) = 0;
    enemy_y_part(0) = 0;
}

static u32 first_sprite(void) { return rom8(EITHER(RetainerScene1_Index, RetainerScene1_Index) + was_high); }

/* After this the player bows once more and the scene ends. */
static void arm_end_timer(void)
{
    if (player_stands_at >= 0xD0 && (player_stands_at & 8)) {
        player_stands_at -= 8;
        end_timer = 0x30;
    }
}

static void finish_scene(void)
{
    if (end_timer) {
        if (!(end_timer & 0x80)) end_timer--;
    } else if (!end_reached) {
        end_reached = 1;
        player_stands_at = player_small ? FLOOR : FLOOR + 0x10;
    }
}

/* A retainer at $00, $01: two small sprites for the head and a big one. */
static void draw_retainer(u32 at, u32 which)
{
    u32 tiles = EITHER(DrawSceneSprite3_OAMTable, DrawNPCSprite3_0902Table) + (u8)(which * 3);
    u32 looks = tiles + (AT_SMB1_RetainerTiles_Plus16 - AT_SMB1_DrawSceneSprite3_OAMTable);
    u32 x = scratch(0), y = scratch(1);
    scratch(2) = (u8)which;
    sprite(at, x, y, rom8(tiles), rom8(looks));
    sprite(at + 4, x + 8, y, rom8(tiles + 1), rom8(looks + 1));
    big_sprite(at + 8, x, y + 8, rom8(tiles + 2), rom8(looks + 2));
}

static u32 draw_first_retainer(void)
{
    u32 at = first_sprite();
    scratch(0) = retainer_x;
    scratch(1) = retainer_y;
    draw_retainer(at, pose);
    return (u8)(at + 0x10);
}

/* The bag and what falls out of it.  Returns 0 until the scene can go on. */
static u32 open_bag(void)
{
    if (--blink_timer & 0x80) { bag_picture++; blink_timer = 7; }
    if (bag_picture >= 3) bag_picture = 3;
    set_word(0, rom_word(EITHER(AnimateRetainer_Ptrs, StepCastleNPCAnim_Ptrs) + bag_picture * 2u));

    switch (bag_picture) {
    case 0:
        big_sprite(0x58, 0x94, 0xBB, 0xC0, NORMAL);
        big_sprite(0x60, 0x88, 0xB8, 0x8C, NORMAL);
        big_sprite(0x64, 0x90, 0xB8, 0x8D, NORMAL);
        big_sprite(0x70, 0x88, 0xC0, 0x9C, NORMAL);
        big_sprite(0x74, 0x90, 0xC0, 0x9D, NORMAL);
        break;
    case 1:
        big_sprite(0x58, 0x9A, 0xBE, 0xC2, NORMAL);
        big_sprite(0x70, 0x88, 0xC0, 0x99, NORMAL);
        big_sprite(0x74, 0x90, 0xC0, 0x9A, NORMAL);
        break;
    case 2:
        big_sprite(0x58, 0x9C, 0xC1, 0xC4, NORMAL);
        /* and */ /* fall through */
    default:
        big_sprite(0x70, 0x88, 0xC0, 0xC6, NORMAL);
        big_sprite(0x74, 0x90, 0xC0, 0xC7, NORMAL);
    }
    return bag_picture;
}

/* World 1: they hop again and again. */
static void scene_1(void)
{
    if (bag_picture == 3 && !pause) {
        hop(0xB0);
        if (retainer_y >= FLOOR) {
            retainer_y = FLOOR;
            stop_hopping(JUMP);
            pose = 0;
            pause = 0x18;
            sound_played = 0;
            arm_end_timer();
        }
    }
    if (pause) pause--; else pose = 1;
    draw_first_retainer();
}

/* World 2: one hop, then a second retainer shows up beside the first. */
static void scene_2(void)
{
    u32 at, which;
    if (bag_picture == 3) {
        int landed = pause != 0;
        if (!landed) {
            if (scene_part == 2)
                pose = 2;
            else {
                hop(0xB0);
                pose = 1;
                if (retainer_y >= FLOOR) {
                    retainer_y = FLOOR;
                    stop_hopping(0);
                    pause = 0x28;
                    scene_part = 2;
                    pose = 0;
                    landed = 1;
                }
            }
        }
        if (landed) pause--;
    }
    at = draw_first_retainer();
    scratch(0) = retainer_x + 0x10;
    which = pose;
    if (which == 2) { arm_end_timer(); which = 3; }
    draw_retainer(at, which);
}

/* World 3: three of them. */
static void draw_trio(void)
{
    u32 at = draw_first_retainer(), apart = object_x(4) + 7u;
    scratch(0) = (u8)(retainer_x - apart);
    draw_retainer(at, pause == 1 ? 0 : 4u + pose);
    scratch(0) = (u8)(retainer_x + apart);
    draw_retainer((u8)(at + 0x10), pause == 1 ? 0 : 6u + pose);
    if (!(counter & 0x80)) counter++;
}

static void draw_stretched_bag(void)
{
    u32 x = retainer_x, y = retainer_y;
    if (counter < 0x2C) {
        big_sprite(0xA0, x - 5, y, 0xE0, FLIPPED);
        big_sprite(0xA4, x + 5, y, 0xE0, NORMAL);
    } else if (counter < 0x30) {
        big_sprite(0xA0, x - 9, y + 1, 0xE0, FLIPPED);
        big_sprite(0xA4, x + 9, y + 1, 0xE0, NORMAL);
    } else {
        big_sprite(0xA0, x - 14, y + 8, 0xCE, FLIPPED);
        big_sprite(0xA4, x - 13, y + 1, 0xE0, FLIPPED);
        big_sprite(0xA8, x + 14, y + 8, 0xCE, NORMAL);
        big_sprite(0xAC, x + 13, y + 1, 0xE0, NORMAL);
    }
}

static void scene_3(void)
{
    if (bag_picture == 3 && counter >= 0x50) {
        if (counter >= 0x58) {
            hop(0xB0);
            pose = 1;
            if (retainer_y >= FLOOR) {
                stop_hopping(0);
                retainer_y = FLOOR;
                pose = 0;
                pause = 1;
                arm_end_timer();
            }
            if (!pause && !(frame & 1)) object_x(4)++;
        }
        draw_trio();
        return;
    }
    if (bag_picture == 3) {
        if (counter >= 0x28) draw_stretched_bag();
        counter++;
    }
    draw_first_retainer();
}

/* World 4: a tower of retainers that fall down one after the other. */
static void draw_tower(void)
{
    /* Which of the sprites at $B0, $B4, $B8, $C8, $CC and $D0 are not there (yet), by time. */
    static const struct { u8 hidden, sound; } steps[7] = {
        {0x3F, 0}, {0x37, 1}, {0x3B, 0}, {0x2B, 1}, {0x39, 0}, {0x19, 1}, {0x38, 0}};
    static const u8 parts[6] = {0xB0, 0xB4, 0xB8, 0xC8, 0xCC, 0xD0};
    u32 n;

    for (n = 0; n < 9; n++) {
        u32 at = EITHER(RetainerScene4Sprites, RetainerScene4Sprites) + n * 2;
        big_sprite(0xB0 + n * 4, retainer_x, rom8(at), rom8(at + 1), NORMAL);
    }
    V(SPRITES + 0x1C3) = FLIPPED;
    V(SPRITE_SIZES + 0x1C0) = 0;
    V(SPRITE_SIZES + 0x1BC) = 0;
    V(SPRITES + 0x1C0) = V(SPRITES + 0x1BC) + 8;

    for (n = 0; n < 6; n++)
        if (rom8(EITHER(RetainerScene4Thresholds, RetainerScene4Thresholds) + n) >= pause) break;
    set_word(0, rom_word(EITHER(RetainerScene4Step_06_Ptrs, RetainerScene4Step_06_Ptrs) + n * 2));
    for (u32 k = 0; k < 6; k++)
        if (steps[n].hidden >> k & 1) V(SPRITE_SIZES + 0x100 + parts[k]) = 1;
    if (steps[n].sound) sound_0 = 9;
}

static void let_tower_fall(void)
{
    u32 at, y;
    hop(0xB0);
    at = first_sprite();

    scratch(0) = retainer_x;
    y = retainer_y;
    if (y >= FLOOR) { y = FLOOR; hopper_pose(0) = 0; }
    scratch(1) = (u8)y;
    draw_retainer(at, hopper_pose(0));

    scratch(0) = hopper_x(1);
    y = (u8)(retainer_y - 12);
    if (y >= FLOOR) { y = FLOOR; hopper_pose(1) = 0; }
    else if (frame & 1) hopper_x(1)++;
    scratch(1) = (u8)y;
    draw_retainer((u8)(at + 0x10), hopper_pose(1) + 6u);

    scratch(0) = hopper_x(2);
    y = (u8)(retainer_y - 24);
    if (y >= FLOOR) { y = FLOOR; hopper_pose(2) = 0; }
    else hopper_x(2)--;
    scratch(1) = (u8)y;
    draw_retainer((u8)(at + 0x20), hopper_pose(2) + 4u);

    scratch(0) = hopper_x(3);
    y = (u8)(retainer_y - 36);
    if (y >= FLOOR) { hopper_pose(3) = 0; all_landed++; landing_pause = 0x28; }
    else hopper_x(3)++;
    scratch(1) = (u8)y;
    draw_retainer((u8)(at + 0x30), hopper_pose(3) + 6u);
}

static void scene_4(void)
{
    if (++pause >= 0xC0) {
        pause = 0xC0;
        scene_part = 2;
        for (u32 n = 0; n < 4; n++) hopper_pose(n) = 1;
    }
    V(0x0E67) = 0;
    if (!all_landed) {
        if (scene_part == 2) let_tower_fall(); else draw_tower();
        return;
    }
    if (landing_pause) { landing_pause--; pose = 0; }
    else { arm_end_timer(); pose = 2; }
    for (u32 n = 0; n < 4; n++) {
        scratch(0) = hopper_x(3 - n);
        scratch(1) = FLOOR;
        draw_retainer(n * 0x10, pose);
        V(0x0E67) = (u8)(n * 0x10 + 0x10);
    }
}

/* World 5: the retainer rolls to the right and becomes a group with sparks above it. */
static void draw_group(void)
{
    u32 x = scratch(0) = retainer_x + pause;
    big_sprite(0x00, x + 0x06, 0xC0, 0xEA, NORMAL);
    big_sprite(0x04, x + 0x16, 0xC0, 0xEA, FLIPPED);
    sprite(0x10, x, 0xB8, 0xBE, NORMAL);
    sprite(0x14, x + 0x08, 0xB8, 0xBF, NORMAL);
    big_sprite(0x18, x, 0xC0, 0xEC, NORMAL);
    sprite(0x20, x + 0x1C, 0xB8, 0xBF, FLIPPED);
    sprite(0x24, x + 0x24, 0xB8, 0xBE, FLIPPED);
    big_sprite(0x28, x + 0x1C, 0xC0, 0xEC, FLIPPED);
    sprite(0x30, x + 0x06, 0xB8, 0xB6, NORMAL);
    sprite(0x34, x + 0x0E, 0xB8, 0xB6, FLIPPED);
    big_sprite(0x38, x + 0x06, 0xC0, 0xC9, NORMAL);
    sprite(0x40, x + 0x16, 0xB8, 0xB6, NORMAL);
    sprite(0x44, x + 0x1E, 0xB8, 0xB6, FLIPPED);
    big_sprite(0x48, x + 0x16, 0xC0, 0xC9, NORMAL);
}

static void draw_sparks(void)
{
    u32 n;
    for (n = 0; n < 4; n++)
        if (spark_age(n)) spark_age(n) = spark_age(n) < 0x1E ? spark_age(n) + 1 : 0;
    if (!(frame & 7)) {
        const u8 *random = &V(0x07B9 + (frame & 3));
        for (n = 3; n && spark_age(n); n--) ;
        spark_x(n) = ((random[0] ^ frame) & 0x1F) + 0xCC;
        spark_y(n) = ((random[1] ^ frame) & 7) + 0xB0;
        spark_age(n)++;
    }
    for (n = 4; n--; ) {
        u8 *s = &wram[SPRITES + n * 4];
        scratch(0) = rom8(EITHER(RetainerScene5_DrawGroup_Temp00Table, RetainerScene5_DrawGroup_Temp00Table)
                          + (spark_age(n) >> 3));
        s[0] = spark_x(n); s[1] = spark_y(n); s[2] = scratch(0); s[3] = 0x25;
    }
}

static void scene_5(void)
{
    hop(0xA0);
    if (retainer_y >= 0xB0) {
        retainer_y = 0xB0;
        enemy_y_force(0) = 0;
        object_y_part(0) = 0;                   /* the player's: a slip of the original */
        if (!(++pose & 0x80)) pose = 0;
        enemy_y_speed(0) = pose;
    }
    if (++pause < 0x44) {
        u32 at = first_sprite(), x = retainer_x + pause, turn = pause & 12;
        for (u32 n = 0; n < 4; n++)
            big_sprite((u8)(at + n * 4), x + (n & 1) * 16, retainer_y + (n >> 1) * 16u,
                       rom8(EITHER(RetainerScene5Tiles, RetainerScene5Tiles) + turn + n),
                       rom8(EITHER(RetainerScene5Attrs, RetainerScene5Attrs) + turn + n));
        scratch(0) = 0;
        return;
    }
    if (pause == 0x44) sound_0 = 8;
    pause = 0x45;
    draw_group();
    draw_sparks();
    arm_end_timer();
}

/* World 6: something rises on wheels and drives away. */
static void draw_wagon(void)
{
    int up = (s8)(pause - 0x28);
    u32 shake = counter >> 3 & 1, x = retainer_x + counter + shake, y, wheel = (counter & 8) << 1 | 0xCB;

    scratch(0) = (u8)((up < 0 ? 0 : up) >> 2);
    scratch(1) = (u8)shake;
    y = retainer_y - scratch(0) + shake;
    big_sprite(0x00, x, y + 8, 0xDE, NORMAL);
    big_sprite(0x04, x + 0x10 - shake, y + 8, 0xEC, NORMAL);
    big_sprite(0x08, x + 0x20 - 2 * shake, y + 8, 0xDE, FLIPPED);
    big_sprite(0x10, x, y, 0xCE, NORMAL);
    big_sprite(0x14, x + 0x10 - shake, y, 0xEA, NORMAL);
    big_sprite(0x18, x + 0x20 - 2 * shake, y, 0xCE, FLIPPED);
    for (u32 n = 0; n < 8; n++)
        sprite(0x20 + n * 4, retainer_x + counter + 2 + n / 2 * 9 + n % 2 * 8, 0xC8, wheel + n % 2, NORMAL);
    if ((counter & 15) == 15) sound_0 = 0x0E;
    for (u32 n = 0; n < 0x100; n += 4)          /* what has come round to the left side again */
        if (V(SPRITES + 0x100 + n) < 0x40) V(SPRITES + 0x101 + n) = OFF_SCREEN_Y;
}

static void scene_6(void)
{
    play_once();
    scratch(0) = 0x20;
    scratch(1) = 4;                             /* meant for $02, which keeps what was there */
    move_by_gravity(1, 0);
    if (retainer_y < 0xA0) was_high = 1;
    if (retainer_y < FLOOR) {
        u32 at = first_sprite(), x = retainer_x, y = retainer_y;
        big_sprite(at, x, y + 8, 0xDE, NORMAL);
        big_sprite((u8)(at + 4), x + 16, y + 8, 0xDE, FLIPPED);
        big_sprite((u8)(at + 8), x, y, 0xCE, NORMAL);
        big_sprite((u8)(at + 12), x + 16, y, 0xCE, FLIPPED);
        return;
    }
    retainer_y = FLOOR;
    stop_hopping(0);
    if (sound_played == 1) sound_0 = sound_played = 0x20;
    if (scene_part != 2) {
        scene_part++;
        retainer_x -= 8;
        enemy_x(0) -= 8;
        frame = 0;
    }
    if (!counter) {
        if (++pause >= 0x40) { pause = 0x40; counter = 1; }
    } else if (++counter >= 0x88)
        counter = 0x88;
    draw_wagon();
    arm_end_timer();
}

/* World 7: a caterpillar of six walks past. */
static void scene_7(void)
{
    u32 step = ++bag_picture, picture, x, at;
    if (step >= 0xD0) {
        arm_end_timer();
        step = bag_picture = 0xD0;
    } else if (step >= 0x20 && !(step & 15))
        sound_0 = 0x0E;
    picture = step >> 3 < 3 ? step >> 3 : 3;

    big_sprite(0x08, 0x88, 0xB0, 0x80, NORMAL);
    big_sprite(0x0C, 0x90, 0xB0, 0x81, NORMAL);
    big_sprite(0x10, 0x88, 0xC0, 0xA0, NORMAL);
    for (u32 n = 0; n < 8; n++)
        V(SPRITES + 0x100 + n) = rom8(EITHER(RetainerScene7Frames, RetainerScene7Frames) + picture * 8 + n);
    V(SPRITE_SIZES + 0x100) = 2;
    V(SPRITE_SIZES + 0x104) = 2;

    scratch(1) = frame >> 2 & 2;
    x = (u8)(0x7E + step);
    big_sprite(0x1C, x, x >= 0x88 ? 0xC0 : OFF_SCREEN_Y, 0xE6u + scratch(1), NORMAL);
    x = 0x78 + step;
    for (at = 0x20; at < 0x50; at += 8, x -= 10) {
        int seen = (u8)x >= 0x91;
        sprite(at, x, seen ? 0xC0 : OFF_SCREEN_Y, 0xBAu + scratch(1), NORMAL);
        sprite(at + 4, x, seen ? 0xC8 : OFF_SCREEN_Y, 0xBBu + scratch(1), NORMAL);
    }
    scratch(0) = (u8)x;
    if (picture == 2 && !sound_played) sound_0 = sound_played = 0x2B;
}

/* Which scene belongs to a world: 1 to 7, and in The Lost Levels A to C are like 5 to 7. */
static u32 scene_of_world(void)
{
    return world < 7 ? world : world >= 9 && world < 12 ? world - 5u : 0;
}

static void set_up_scene(u32 scene)
{
    static const u8 to_the_left[7] = {4, 12, 4, 4, 12, 12, 0};
    u32 by = to_the_left[scene];

    sound_0 = 0x0F;
    player_stands_at = (u8)(((player_small ^ 1) << 4) + 0xE8);
    memset(&scene_part, 0, 0xBF - 0x9C);
    scene_part = 1;
    end_timer = 0xFF;

    enemy_x(0) -= by;
    if (scene < 4) retainer_x -= by;
    if (scene < 3) blink_timer = 8;
    if (scene == 6) sound_0 = 0; else sound_1 = 1;
    stop_hopping(scene == 5 ? 0xFD : JUMP);
    if (scene == 2) { object_x(4) = 0; counter = 0; }
    if (scene == 3) {
        for (u32 n = 0; n < 4; n++) hopper_x(n) = retainer_x;
        V(0x0E67) = 0;
    }
    if (scene == 4) { retainer_y -= 12; pose = JUMP; }
}

static void run_scene(void)
{
    static void (*const scenes[7])(void) = {scene_1, scene_2, scene_3, scene_4, scene_5, scene_6, scene_7};
    u32 scene = scene_of_world();
    if (!scene_part) set_up_scene(scene);
    if (scene == 6 || open_bag()) scenes[scene]();
    finish_scene();
}

/* One column of the waiting retainer. */
static void draw_half(u32 at, u32 x, u32 y, u32 tile)
{
    u32 on_screen = (x - 8 - scroll_x) & 0xFFFF, size = on_screen >> 8 ? 3 : 2;
    set_word(1, on_screen);
    sprite(at, on_screen, y, tile, NORMAL);
    sprite(at + 8, on_screen, 0xC0, tile + (y == FLOOR ? 0x10 : 0x20), NORMAL);
    V(SPRITE_SIZES + 0x100 + at) = V(SPRITE_SIZES + 0x108 + at) = (u8)size;
}

/* Before the scene the retainer stands there and sometimes moves. */
static void draw_waiting_retainer(void)
{
    u32 x = enemy_page(0) << 8 | enemy_x(0), picture;
    if (frame & 7)
        picture = blink_timer;
    else if ((picture = ++blink_timer) >= 3) {
        picture = !((V(0x07B9) ^ V(0x07BA)) & 1);
        blink_timer = picture ? 3 : 0;
    }
    scratch(0) = (u8)picture;
    for (u32 n = 0; n < 2; n++)
        if (picture == 2) draw_half(n * 4, x + n * 8, FLOOR, 0x86 + n);
        else draw_half(n * 4, x + n * 8, 0xB0, (picture ? 0x80 : 0x83) + n);
}

/* ---------------------------------------------------------------- pictures to load */

static void load_picture(u32 bank, u32 from, u32 to)
{
    V(0x0287) = (u8)bank;
    set_word(0x0285, from);
    set_word(0x0288, 0x0800);
    set_word(0x028A, to);
}

void load_waiting_retainer(void)
{
    load_picture(0x1E, world == world_7 + 1 ? 0xD000 : 0xC000, 0x7800);
    blink_timer = scene_runs = bag_picture = scene_part = 0;
    V(0x0B76) = 2;
}

void load_scene_pictures(void)
{
    load_picture(0x1E, rom_word(EITHER(DMAToVRAM_0285_Ptrs_5, RetainerSceneGfxSrc) + (u8)(world * 2)), 0x7C00);
}

void load_next_ending_picture(void)
{
    u32 n = V(0x0F83) * 2u;
    if (n >= 20) return;
    V(0x0F83)++;
    load_picture(rom8(EITHER(DMAToVRAM_0285_Ptrs, QueueEndingGFXChunk_0287Table) + n),
                 rom_word(EITHER(DMAToVRAM_0285_Ptrs_2, QueueEndingGFXChunk_0285Table) + n),
                 rom_word(EITHER(EndingGfxChunkVRAM, EndingGfxChunkVRAM) + n));
    V(0x0B76)++;
}

/* ---------------------------------------------------------------- the princess */

void prepare_ending(void)
{
    V(0x0F82) = 1;
    V(0x0F83) = 0;
    V(0x0717) = 0;
}

/* The player walks to the princess by a list of buttons and times. */
u32 ending_buttons(void)
{
    if (!V(0x0F85)) {
        u32 n = (sram[0x0F] ? current_player * 8u : 0) | V(0x0F84), time;
        if (++V(0x0F84) == 3) { enemy_y_speed(0) = 0xFF; enemy_y_force(0) = 0; }
        time = rom8(EITHER(EndingWalkTimes, EndingWalkTimes) + n);
        if (!time) {
            mode_step++;
            V(0x0705) = 0;
            object_x_speed(0) = 0;
        }
        V(0x0F85) = (u8)time;
        V(0x0F86) = rom8(EITHER(EndingWalkPad, EndingWalkPad) + n);
    }
    V(0x0F85)--;
    V(0x0D) = (u8)((V(0x0F86) & 8) << 4);
    if (V(0x0723) && object_x(0) >= 0xA2) object_x(0) = 0xA2;
    return V(0x0F86);
}

/* A small player gets a mushroom first: the princess kisses grown-ups only. */
void send_mushroom(void)
{
    enemy_id(9) = POWER_UP;
    enemy_state(9) = 0x80;
    enemy_active(9) = 1;
    enemy_page(9) = object_page(0);
    enemy_x(9) = object_x(0);
    enemy_y_high(9) = 1;
    enemy_y(9) = 0x18;
    enemy_x_speed(9) = 0;
    V(0x020C) = 0;
}

enum { PRINCESS_WALKS = 3, PRINCESS_JUMPS = 4 };
#define princess_step        V(0x0F87)

void move_princess(void)
{
    if (--V(0x0F88) & 0x80) {
        if (++princess_step == 5) object_x(0) = 0xA0;
        V(0x0F88) = rom8(EITHER(RunPrincessScript_0F88Table, StepVictoryTimer_0F88Table) + princess_step);
    }
    set_word(0, rom_word(EITHER(RunPrincessScript_Ptrs, StepVictoryTimer_Ptrs) + (u8)(princess_step * 2)));
    if (princess_step == PRINCESS_JUMPS) {
        scratch(0) = 0x20;
        scratch(2) = 4;
        move_by_gravity(1, 0);
    }
    if (princess_step == PRINCESS_WALKS || princess_step == PRINCESS_JUMPS) enemy_x(0)--;
}

static void draw_princess(void)
{
    u32 tile = rom8(EITHER(DrawPrincess_Table, DrawVictorySprites_Table) + princess_step), n = V(0x0B58);
    u32 far = (enemy_page(0) << 8) + (u8)(enemy_x(0) + 7) - scroll_x;
    if (princess_step == PRINCESS_WALKS && !(frame & 4)) tile += 2;
    for (u32 k = 0; k < 2; k++) {
        u8 *s = &wram[SPRITES + 0xB0 + k * 4];
        s[0] = retainer_x + 7;
        s[1] = (u8)(screen_y(1) + k * 0x10);
        s[2] = (u8)(tile + k * 0x20);
        s[3] = 0x25;
        V(SPRITE_SIZES + 0xB0 + k * 4) = (u8)(far >> 8 | 2);
    }
    if (V(SPRITES + 2 + n) == 0xF6) V(SPRITES + 1 + n) = V(SPRITES + 5 + n) = OFF_SCREEN_Y;
    if (enemy_id(9))                            /* the mushroom */
        for (u32 k = 0; k < 4; k++) {
            V(SPRITES + 0x1E2 + k * 4) = (u8)(0x80 + (k & 1) + (k >> 1) * 0x10);
            V(SPRITES + 0x1E3 + k * 4) = 0x1C;
        }
}

/* ---------------------------------------------------------------- the ending scene */

#define ending_step          V(0x0F80)
#define ending_step_time     V(0x0F81)
#define ending_star_time            V(0x0F89)
#define left_the_ending      V(0x1680)

/* Sprites from a list: Y, X, tile, attributes.  For Luigi everything that has no fixed colour uses
 * the next palette, and the second list is a few pixels further to the right. */
static u32 draw_list(u32 list, u32 sprites, int moves)
{
    for (; rom8(list) != 0xFF; list += 4, sprites += 4) {
        u8 *s = &wram[SPRITES + sprites];
        u32 x = (u8)(rom8(list + 1) + 0xC0);
        if (moves) {
            x += current_player;
            for (u32 n = 0; n < 3; n++) x = (u8)x + current_player + (x >> 8);
        }
        s[0] = (u8)x;
        s[1] = rom8(list) + 0x80;
        s[2] = rom8(list + 2);
        scratch(0) = rom8(list + 2) >= 0x80 ? 0 : current_player;
        s[3] = rom8(list + 3) | scratch(0) | 0x20;
        V(SPRITE_SIZES + sprites) = 2;
    }
    return sprites;
}

static void draw_heart(void)
{
    u32 step = ending_star_time >> 5 & 3;
    u8 *s = &wram[SPRITES];
    scratch(0) = ending_star_time >> 2;
    s[0] = rom8(EITHER(EndingExtraSpriteX, EndingExtraSpriteX) + (ending_star_time >> 3 & 3)) + 0xB0;
    s[1] = 0x60 - scratch(0);
    s[2] = rom8(EITHER(EndingExtraSpriteTiles, EndingExtraSpriteTiles) + step);
    s[3] = 0x26;
    V(SPRITE_SIZES) = 0;
    ending_star_time = step == 3 ? 0 : ending_star_time + 1;
}

/* "PUSH START" */
static void write_push_start(void)
{
    static const u8 text[] = {0x19, 0x1E, 0x1C, 0x11, 0x28, 0x1C, 0x1D, 0x0A, 0x1B, 0x1D};
    set_word(0x1702, 0xF15A);
    set_word(0x1704, 0x1300);
    for (u32 n = 0; n < sizeof text; n++) set_word(0x1706 + n * 2, text[n]);
    V(0x1706 + sizeof text * 2) = 0xFF;
    sound_3 = 0x15;
}

static void wait_for_start(void)
{
    if (V(0x0EEE)) { V(0x0EEE)--; return; }
    if (V(0x0BA3) < 0xC0) {
        if (++V(0x0BA3) == 0xC0) write_push_start();
        return;
    }
    if (left_the_ending & 0x80) return;
    if (!left_the_ending) {
        if (!(V(0x0FF6 + (lost_levels ? 0 : current_player)) & 0x10)) return;
        left_the_ending = 1;
        sound_0 = 0x43;
    }
    circle -= 2;
    if (circle & 0x80) {
        V(0x0772) = 13;
        if (lost_levels) V(0x07FC) = 1;
    }
}

/* The princess has to reach a little higher for Luigi. */
static void change_sprites_for_luigi(void)
{
    u8 *s = &wram[SPRITES + 4];
    if (!current_player || s[2] != 0xEE) return;
    s[0] -= 2;
    s[2] = 0x82;
    s[4] = s[0] + 8;
    s[6] = 0x83;
    s[10] = 0x85;
    s[14] = 0x89;
}

/* Which list of pictures: the ending of Super Mario Bros., and with $70:000F set those of The
 * Lost Levels for World 8 and for the last world.  The code is in both games. */
void run_ending_scene(void)
{
    u32 kind = !sram[0x0F] ? 0 : world < 8 ? 1 : 2, last = kind == 0 ? 8 : 9, times, first, second;
    u32 sprites = 4;

    times = kind == 0 ? EITHER(EndingStepTimes, EndingStepTimes)
          : kind == 1 ? EITHER(EndingStepTimesLL, EndingStepTimesLL)
          : EITHER(EndingStepTimesLLW9, EndingStepTimesLLW9);
    if (ending_step_time >= rom8(times + ending_step)) {
        ending_step_time = 0;
        ending_step++;
        if (kind == 1) {
            if (ending_step == 5) ending_star_time = 0;
            if (ending_step >= 15) ending_step = 6;
        } else if (ending_step >= last) {
            if (ending_step == last) ending_star_time = 0;
            ending_step = (u8)last;
        }
    }
    ending_step_time++;

    first = kind == 2 ? EITHER(EndingFrameAW9, EndingFrameAW9) : EITHER(EndingFrameA, EndingFrameA);
    second = kind == 0 ? EITHER(EndingFrameB, EndingFrameB)
           : kind == 1 ? EITHER(EndingFrameBLL, EndingFrameBLL) : EITHER(EndingFrameBW9, EndingFrameBW9);
    set_word(0xED, rom_word(second + ending_step * 2));
    sprites = draw_list(EITHER(EndingSpriteLists, EndingSpriteLists) + rom_word(first + ending_step * 2),
                        sprites, 0);
    draw_list(EITHER(EndingSpriteLists, EndingSpriteLists) + word(0xED), sprites, 1);

    if (kind == 1 ? ending_step >= 6 : ending_step == last) {
        wait_for_start();
        draw_heart();
    }
    change_sprites_for_luigi();
}

/* Colours and text of the last scene. */
static void prepare_ending_text(void)
{
    u32 colours = current_player ? EITHER(EndingPaletteLuigi, EndingPaletteLuigi)
                                 : EITHER(EndingPaletteMario, EndingPaletteMario);
    u32 shown_world = !sram[0x0F] && V(0x07FC) ? 12 : world, text, end = word(0x1700);

    for (u32 n = 0; n < 0x20; n++) V(0x1160 + n) = rom8(colours + n);
    V(0x1200)++;

    V(0x0EEE) = 0xFF;
    V(0x0EEF) = 0;
    V(0x0BA3) = 0;
    V(0x120B) = 0x15;
    V(0x120C) = 2;
    scratch(0) = (u8)(current_player * 4);
    text = EITHER(VictoryMessageText, VictoryMessageText)
         + rom_word(EITHER(VictoryMessageOffsets, VictoryMessageOffsets) + (scratch(0) | (shown_world & 8) >> 2));
    while ((V(0x1702 + end) = rom8(text++)) != 0xFF) end++;
    set_word(0x1700, end);
}

/* ================================================================ glue */

SAME_IN_BOTH(DrawRetainer, UpdateCastleNPC, RTL, 6400)
{
    if (scene_runs) run_scene();
    else { draw_waiting_retainer(); c->Y = 4; }
    return DONE;
}

SAME_IN_BOTH(QueueRetainerGfx, InitCastleNPCScene, RTL, 610) { load_waiting_retainer(); return DONE; }
SAME_IN_BOTH(QueueRetainerSceneGfx, QueueCastleNPCGFX, RTL, 490) { load_scene_pictures(); return DONE; }
SAME_IN_BOTH(QueueEndingGfxChunk, QueueEndingGFXChunk, RTL, 380) { load_next_ending_picture(); return DONE; }
SAME_IN_BOTH(InitEndingVars, InitEndingGFXQueue, RTL, 420) { prepare_ending(); return DONE; }
SAME_IN_BOTH(SpawnEndingPowerUp, SpawnEndingPowerUp, RTL, 440) { send_mushroom(); return DONE; }
SAME_IN_BOTH(RunPrincessScript, StepVictoryTimer, RTL, 470) { move_princess(); return DONE; }
SAME_IN_BOTH(DrawPrincess, DrawVictorySprites, RTL, 1000) { draw_princess(); return DONE; }
/* At first the picture opens in a circle.  The game works out its edges while the screen is drawn, so
 * the time of each one matters. */
SAME_IN_BOTH(RunEndingScene, AnimateRescueScene, RTL, 31500)
{
    if (circle < CIRCLE_OPEN) return GENERATED;
    run_ending_scene();
    return DONE;
}
SAME_IN_BOTH(LoadEndingPalette, SetupVictoryMessage, RTL, 30600) { prepare_ending_text(); return DONE; }

SAME_IN_BOTH(GetEndingWalkInput, StepVictoryInputScript, RTL, 490)
{
    c->Y = ending_buttons();
    return DONE;
}
