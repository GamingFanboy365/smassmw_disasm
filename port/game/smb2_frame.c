/* Super Mario Bros. 2: one frame of an area: everything but the video chip's part; and the player's
 * sprites and the health meter. */
#include "smb2.h"

#define hurt_time            V(0x0085)
#define player_look          V(0x0064)          /* attributes of the player's sprites */
#define player_x             V(0x0428)          /* on the screen */
#define player_y             V(0x042B)
#define player_y_page        V(0x042A)
#define door                 V(0x0778)          /* going through one: 0 no, $FF done */
#define scroll_x             V(0x00BA)          /* how far the camera is behind, signed */
#define scroll_y             V(0x00D8)          /* 1 up, 2 down, + 4 while it moves */
#define boss_scene           V(0x04C8)          /* the player is no longer there */
#define jar_mode             V(0x04EF)
#define hearts               V(0x04C4)
#define SOUND_OF_THE_END     0x0B

/* ---------------------------------------------------------------- the player's sprites */

/* Which pictures the video chip gets: $02ED-$02F4, four rows of two tiles, for the next frame's upload. */
static void choose_player_tiles(void)
{
    const u8 *first = rom_at(AT_SMB2_PlayerTileOffsetsA), *second = rom_at(AT_SMB2_PlayerTileOffsetsB);
    const u8 *pictures = TABLE(Tbl11_CC03);
    u32 base = table_word(rom_at(AT_SMB2_PlayerGfxBase) + 2 * character), size = player_small ? 0x40 : 0;
    u32 which = 2 * (player_picture < 6 ? player_picture | player_carries : player_picture), tile, upper, lower;

    if (player_picture == 6 && !player_carries) which = 0x16;
    tile = pictures[which] + (player_picture == 4 ? 0 : size);
    upper = (tile & 0xF0) >> 1 | (tile & 0x0F);
    set_word(0x0716, upper);
    tile = pictures[which + 1] + size;
    lower = (tile & 0xF0) >> 1 | (tile & 0x0F);
    set_word(0x0714, lower);
    set_word(0x0712, base);
    set_word(0x02ED, table_word(first + upper) + base);
    set_word(0x02EF, table_word(second + upper) + base);
    if (!V(0x078D) && V(0x078C)) {                          /* walks */
        switch (V(0x078B)) {
        case 0: lower = (player_carries ? 0x0A : 0x04) + (player_small ? 0x20 : 0); break;
        case 1: lower = 0x40 + (player_carries ? 2 : 0) + (player_small ? 4 : 0); break;
        default: lower = (player_carries ? 0x08 : 0x02) + (player_small ? 0x20 : 0);
        }
    }
    set_word(0x02F1, table_word(first + lower) + base);
    set_word(0x02F3, table_word(second + lower) + base);
}

static int is_on_screen(u32 y) { return y >= 0xFFF0 || y < 0x00F0; }

static void draw_player(Cpu *c)
{
    enum { UPPER = 0x80, LOWER = 0x84 };                    /* sprites 32 and 33, and copies in 34 and 35 */
    u32 y, look, front;

    choose_player_tiles();
    player_look &= 0xFC;
    if (player_state == CHANGES_SIZE || star_time) {
        V(0x0D0A) = 0;
        smb2_call_far(c, AT_SMB2_UpdatePlayerFlashPalette, 0, 0);
    } else {
        if (hurt_time) {                                    /* flashes, slower towards the end */
            left.y = hurt_time >> 4;
            if (!(hurt_time & TABLE2(0xCC1B, 0xCCE5)[left.y])) return;
        }
        if (V(0x04CB) >= SPEED(0x3C, 0x30) || V(0x0D0A)) smb2_call_far(c, AT_SMB2_UpdateChargeJumpPalette, 0, 0);
    }
    if (V(0x04E0)) player_look |= 0x20;                     /* in quicksand */

    sprite_x(UPPER) = sprite_x(LOWER) = player_x;
    y = player_y | (u32)player_y_page << 8;
    if (character != PRINCESS && player_picture == 0) y = (y - 1) & 0xFFFF;
    if (is_on_screen(y)) sprite_y(UPPER) = (u8)y;
    y = (y + 16) & 0xFFFF;
    set_word(0, y);
    if (is_on_screen(y)) sprite_y(LOWER) = (u8)y;

    look = player_look;
    front = (look & 0x20) ^ 0x20;
    if (player_picture == 7 || player_picture == 4) {
        front |= look & 0xC0;
        scratch(2) = (u8)front;
        look = (look & 3) << 1 | front;
    } else {
        front |= (look & 3) << 1;
        scratch(2) = (u8)front;
        look = (((player_facing & 1) << 6 | look) & 0xD0) | front;
    }
    sprite_look(UPPER) = (u8)look;
    sprite_look(LOWER) = look & 0xFE;
    if (player_picture == 4) sprite_y(UPPER) = OFF_SCREEN_Y;
    sprite_tile(UPPER) = 0;
    sprite_tile(LOWER) = 2;
    sprite_size(UPPER) = sprite_size(LOWER) = 2;
    if (!horizontal_area && sprite_x(UPPER) >= 0xF0) {      /* areas without sides: also at the other end */
        if (level != 0x0D && level != 0x13) {
            memcpy(wram + SPRITES + 0x88, wram + SPRITES + 0x80, 8);
            sprite_x(0x8C) = sprite_x(UPPER);
            sprite_size(0x88) = sprite_size(0x8C) = 2;
        }
        sprite_size(UPPER) = sprite_size(LOWER) = 3;
    }
    left.y = player_picture;
}

/* Finds the player's place on the screen, and sees if the player has left it. */
static void find_player_on_screen(Cpu *c)
{
    const u8 *speeds = TABLE2(0xCBF2, 0xCCBC);
    u32 y = body_y(0) + ((u32)body_y_page(0) << 8) - camera_y - ((u32)camera_y_page << 8) - 1;

    player_x = (u8)(body_x(0) - camera_x);
    player_y = (u8)y;
    player_y_page = (u8)(y >> 8);
    if (player_state >= LIFTS) return;
    if (player_y_page && !(player_y_page & 0x80)) {         /* fell down */
        V(0x0082) = 0;
        smb2_call_far(c, AT_SMB2_KillPlayer, 0, 0);
        return;
    }
    if (player_y_page) {
        if (!(body_y_page(0) & 0x80)) return;
        if (jar_mode) {                                     /* out of a jar */
            if (body_y(0) >= 0xF0) return;
            player_ducks = body_x_speed(0) = body_y_speed(0) = 0;
            if (jar_mode == 2) { V(0x0627) = 2; return; }
            in_sub_area = 0;
            area = V(0x051B);
            left.y = 0;
            smb2_call_far(c, AT_SMB2_LoadAreaEnemies, 0, area);
            return;
        }
    }
    if (player_state != CLIMBS || in_sub_area == 2) return;
    if (body_y_page(0) & 0x80) {
        body_y_speed(0) = speeds[1];
    } else {
        if (player_y < 0xB8) return;
        body_y(0) |= 1;
        body_y_speed(0) = speeds[0];
    }
    player_state = CLIMBS_OUT;
}

/* ---------------------------------------------------------------- the health meter */

static void draw_health(Cpu *c)
{
    const u8 *tiles = rom_at(AT_SMB2_HealthMeterTiles) + (health ? ((health & 0xF0) >> 2) + 4 : 0);
    u32 s, y = 0x28, count = hearts + 2, i;

    if (V(0x04C7)) {                                        /* a heart more or less: with colours */
        smb2_call_far(c, AT_SMB2_UpdateHealthMeter, 0, 0);
        return;
    }
    for (i = s = 0; i < count; i++, s += 4, y += 16) {
        sprite_tile(s) = sprite_tile(s + 4) = tiles[i];
        sprite_x(s) = 8;
        sprite_look(s) = (u8)(((tiles[i] & 2) ^ 2) + 0x32);
        sprite_y(s) = (u8)y;
        sprite_size(s) = 2;
    }
    scratch(0) = (u8)y;
    scratch(3) = hearts;
    left.y = s;
    if (V(0x04C5)) {                                        /* the ground trembles */
        i = V(0x04C5)-- >> 1 & 1;
        if (V(0x0206) & 0x80) i += 2;
        V(0x04C6) = TABLE(HealthBlinkTable)[i];
        left.y = i;
        smb2_call_far(c, AT_SMB2_VanishAllLiveObjects, 0, 0);
    }
}

/* ---------------------------------------------------------------- small things */

/* The order of the objects' sprites changes each frame: if there are too many, all of them flicker. */
static void next_turn(void)
{
    if (--turn & 0x80) turn = 8;
}

/* Some blocks of the background have several pictures. */
static void next_block_picture(void)
{
    const u8 *levels = TABLE(Tbl11_CE48), *areas = levels + 16;
    u32 i, speed = world;

    if (!(--V(0x06C9) & 0x80)) return;
    for (i = 0; i < 16; i++) if (V(0x04E8) == levels[i] && V(0x04E9) == areas[i]) speed = 7;
    V(0x06C9) = TABLE(Tbl11_CE68)[speed];
    V(0x06C4) += 2;
    if (V(0x06C4) >= 0x26) V(0x06C4) = 0x18;
}

static void find_player_page(void)
{
    u32 page = body_x_page(0), y;
    if (!horizontal_area) {
        y = body_y(0);
        page = smb2_page_and_row(body_y_page(0), &y);
        if (page & 0x80) page = 0;
    }
    V(0x0537) = (u8)page;
}

static void count_down(void)
{
    u32 i;
    for (i = 0; i < 4; i++) if (V(0x0082 + i)) V(0x0082 + i)--;
    if (!star_time || (frame & 7)) return;
    if (star_time-- == 8 && !V(0x078A)) music = V(0x0547) = V(0x0546);      /* the old music again */
}

/* ---------------------------------------------------------------- the frame */

static void run_objects(Cpu *c)
{
    if (V(0x04AE)) smb2_update_objects(c);
    else smb2_call_far(c, AT_SMB2_RunObjects, 0, 0);        /* the first time: prepares them */
}

static void objects_and_colours(Cpu *c)
{
    run_objects(c);
    draw_health(c);
    if (V(0x077C)) smb2_call_far(c, AT_SMB2_UpdatePaletteAnim_077C, 0, 0);
    if (V(0x077F)) smb2_call_far(c, AT_SMB2_UpdateCarried3DPalette, 0, 0);
    else V(0x0780) = 0;
    if (V(0x0784)) smb2_call_far(c, AT_SMB2_UpdatePaletteAnim_0784, 0, 0);
    if (V(0x0791)) smb2_call_far(c, AT_SMB2_UpdatePaletteAnim_0791, 0, 0);
    next_block_picture();
    find_player_page();
    if (level == 0x11 && area == 1 && !V(0x0779) && body_x_page(0) >= 4)
        smb2_call_far(c, AT_SMB2_DrawLevel11DoorSprites, 0, 0);
    count_down();
}

/* The music that was interrupted goes on after a while. */
static void wait_for_music(u32 timer)
{
    if (V(timer) && !--V(timer)) music = V(0x0547);
}

/* Goes through a door, if the player does.  Returns 1 if the player is not to be moved. */
static int door_or_scene(Cpu *c, int moves)
{
    if (moves) {
        smb2_call_far(c, AT_SMB2_UpdateDoorTransition, 0, door);
        if (door != 0xFF) return 1;
    }
    return scenes_stop != 0;
}

/* Behind the door: one more frame.  Then the area ends. */
static int door_is_done(Cpu *c)
{
    if (door != 0xFF) return 0;
    buttons_held = buttons_new = buttons_held_2 = buttons_new_2 = 0;
    smb2_update_player(c);
    scenes_stop++;
    run_objects(c);
    scenes_stop = 0;
    count_down();
    return 1;
}

static void follow_sideways(Cpu *c)
{
    scroll_x = V(0x04FB) ? V(0x04FB) : (u8)(body_x(0) - 0x78 - camera_x);
    left.y = V(0x04FB);
    smb2_scroll_sideways(c);
}

static void horizontal_frame(Cpu *c)
{
    next_turn();
    if (!boss_scene) {
        if (sound_reply(2) != SOUND_OF_THE_END) {
            wait_for_music(0x078A);
            if (!door_or_scene(c, door >= 5)) {
                if (door_is_done(c)) return;
                smb2_update_player(c);
            }
        }
        follow_sideways(c);
        find_player_on_screen(c);
        draw_player(c);
    }
    objects_and_colours(c);
}

/* The camera follows upwards or downwards by whole screens' halves, when the player comes near the edge. */
static void start_scrolling(void)
{
    u32 way = 0, before = V(0x0425), page = player_y_page;

    if (scroll_y || player_state >= LIFTS) return;
    if (!page && player_y >= 0x21 && player_y < 0xB4) way = 0;
    else if (page ? !(page & 0x80) : player_y >= 0xB4) way = 2;
    else if (!player_in_air) way = 1;
    V(0x0425) = (u8)way;
    if (!before) scroll_y = (u8)way;
}

static void vertical_frame(Cpu *c)
{
    next_turn();
    start_scrolling();
    if (!boss_scene) {
        if (sound_reply(2) == SOUND_OF_THE_END) {
            follow_sideways(c);
        } else {
            wait_for_music(0x078A);
            if (!door_or_scene(c, door == 5)) {
                if (door_is_done(c)) return;
                smb2_update_player(c);
            }
            if (scroll_y & 7) smb2_call_far(c, AT_SMB2_UpdateVertScroll, 0, 0);
            else V(0x0265) = V(0x073A) = scroll_y = 0;
        }
        find_player_on_screen(c);
        draw_player(c);
    }
    objects_and_colours(c);
}

/* In a jar or in subspace: the camera does not move. */
static void small_room_frame(Cpu *c)
{
    next_turn();
    if (!boss_scene) {
        wait_for_music(V(0x079B) ? 0x079B : 0x078A);
        if (!door_or_scene(c, door >= 5 && door < 0x80)) {
            if (door_is_done(c)) return;
            smb2_update_player(c);
        }
        find_player_on_screen(c);
        draw_player(c);
    }
    objects_and_colours(c);
}

/* ---------------------------------------------------------------- the picture that waves before and after a warp */

#define wave_angle           0x0240             /* of the first line, 512 are a full turn; words from here on */
#define wave_step            0x0754             /* from one line to the next */
#define wave_time            0x0752
#define wave_height          V(0x022B)
#define wave_turns           V(0x0232)          /* added to the angle in each frame, signed */
#define wave_grows           V(0x0231)          /* 1 or -1 */
#define brightness           V(0x00FE)
#define LINES                (EUROPE ? 256 : 224)

static u32 sign_extend(u32 v) { return v & 0x80 ? v | 0xFF00 : v; }

/* How far each line of the picture is shifted: the table at $7F:F400, which HDMA gives to the video chip.
 * The later it is, the more often the waves grow: every eighth frame at first, every frame in the end. */
static void wave_picture(void)
{
    const u8 *sine = TABLE(SineTable);
    u32 angle = word(wave_angle), step = word(wave_step), scroll = word(0x0200), height = wave_height, bend, time, wait;

    for (u32 n = 0; n < LINES; n++) {
        bend = (sine[angle] * height >> 8) + (sine[angle + 1] * height & 0xFF);
        set_word(0x1F400 + 2 * n, sign_extend(bend & 0xFF) + scroll);
        angle = (angle + step) & 0x1FF;
    }
    set_word(0x0229, angle);
    set_word(wave_angle, (word(wave_angle) + sign_extend(wave_turns)) & 0x1FF);

    time = (word(wave_time) + sign_extend(wave_grows)) & 0xFFFF;
    set_word(wave_time, time);
    set_word(0x0716, time);
    wait = time < 0x80 ? 7 : time < 0xA0 ? 3 : time < 0xC0 ? 1 : 0;
    set_word(0x0714, wait);
    if (!(time & wait)) height = (word(0x022B) + sign_extend(wave_grows)) & 0xFFFF;
    else height = word(0x022B);
    set_word(0x0712, height);
    wave_height = (u8)height;
    if (time >= 0xF8 && time & 1) {                         /* and it gets darker, or lighter up to $0F */
        u32 light = (brightness - wave_grows) & 0xFF;
        if (light < 0x80 && light != 0x10) brightness = (u8)light;
    }
    V(0x023A) = 0x80;                                       /* HDMA channel 7 */
}

/* ================================================================ glue */

ROUTINE(SMB2_HorizAreaFrame, RTL, 140000)
{
    left.y = c->Y;
    left.carry = c->CF;
    horizontal_frame(c);
    return DONE;
}

ROUTINE(SMB2_VertAreaFrame, RTL, 75000)
{
    left.y = c->Y;
    left.carry = c->CF;
    vertical_frame(c);
    return DONE;
}

ROUTINE(SMB2_SubAreaFrame, RTL, 65000)
{
    left.y = c->Y;
    left.carry = c->CF;
    small_room_frame(c);
    return DONE;
}

ROUTINE(SMB2_UpdateWarpZoomEffect, RTL, EUROPE ? 317000 : 278000)
{
    wave_picture();
    return DONE;
}
