/* Super Mario Bros. 3: what single kinds of enemies do each frame, for those of which there are many in some levels:
 * Koopa Troopas and Goombas, the boomerang and hammer brothers, Lakitu's eggs, and the plants in the pipes. */
#include "smb3_objects.h"

/* What each kind does with its own variables is different. */
#define phase(n)             V(0x004D + (n))
#define steps(n)             V(0x0068 + (n))
#define wait_1(n)            V(0x0518 + (n))
#define wait_2(n)            V(0x0520 + (n))
#define speed_x(n)           object_x_speed(OBJECT(n))
#define speed_y(n)           object_y_speed(OBJECT(n))

/* Is the object not more than two screens away? */
static int near_screen(u32 n)
{
    u32 pages = (object_x_place(OBJECT(n)) - scroll_x) >> 8 & 0xFF;
    return (pages < 0x80 ? pages : 0x100 - pages) < 2;
}

/* ---------------------------------------------------------------- Koopa Troopas and all the others that just walk */

static void draw_walker(Cpu *c, u32 n)
{
    enum { FIRST_SIMPLE = 0x70, FIRST_BIG = 0x7A, ALIKE = 0x10 };
    u32 k = kind(n), before = object_facing(n);
    if (k < FIRST_SIMPLE) draw_with_top(c, n);
    else if (k >= FIRST_BIG) { c->X = n; call_near(c, AT_SMB3_ObjDraw32x32); }
    else if (V(0x0689 + n)) {                   /* comes out of a pipe, behind it */
        object_facing(n) |= 0x10;
        draw_simple(c, n, 0, 1);
        object_facing(n) = (u8)before;
    } else
        draw_simple(c, n, 0, (ROM(Obj6C_DrawByID_Table)[number_in_group] & ALIKE) != 0);
}

static void walk(Cpu *c, u32 n)
{
    enum { WINGED = 0x6E, BIG_WINGED = 0x7E };
    const u8 *on_slope = ROM(ObjMain_84_ObjAttrTable) + 0x25, *speeds = on_slope + 5;
    int flies = kind(n) == WINGED || kind(n) == BIG_WINGED;
    u32 k = object_facing(n) >> 6 & 1, sum;

    delete_if_far(c, n);
    if (time_stopped) { draw_walker(c, n); return; }
    if (V(0x0776 + n) >= 0x80) k += V(0x0776 + n) == 0xFE ? 4 : 2;
    speed_x(n) = speeds[k];
    picture(n) = steps(n) >> 2 & 1;
    if (V(0x0689 + n)) {
        V(0x0689 + n)--;
        move_x(c, n);
        hide_columns(c, n, (ROM(ObjCalcHOffscreen_Index)[kind(n)] & 0x70) >> 4);
        steps(n)++;
        if (!near_screen(n)) return;
        draw_walker(c, n);
        meet_player(c, n);
        return;
    }
    draw_walker(c, n);
    move_and_fall(c, n);
    V(0x0776 + n) = V(0x07B5);
    turn_others(c, n);
    sum = V(0x1021 + n) + on_slope[(u8)(V(0x07B5) + 2)];    /* the legs move faster downhill */
    V(0x1021 + n) = (u8)sum;
    steps(n) += sum >> 8;
    c->Y = (u8)(V(0x07B5) + 2);
    if (touches(n) & 4) {
        stand_on_floor(c, n);
        if (flies) {
            c->Y = in_water(n);
            speed_y(n) = c->Y ? 0xE8 : 0xD0;
        }
    } else {
        c->Y = kind(n);
        if (touches(n) & 8) speed_y(n) = 1;
        if (flies) speed_y(n)--;
        else steps(n) = (touches(n) & 8) != 0;
    }
    if (touches(n) & 3) object_facing(n) ^= MIRRORED;
    meet_block_and_player(c, n);
}

/* ---------------------------------------------------------------- the hammer brother */

static void hammer_brother(Cpu *c, u32 n)
{
    enum { TO_AND_FRO = 0x40, ON_FLOOR = 4, HELD_FOR = 15 };
    const u8 *looks = ROM(ObjMain_81_ObjAttrTable), *jump = ROM(ObjMain_82_ObjAttrTable) + 2, *pause = jump + 3;
    u32 o = OBJECT(n), y, k;

    delete_if_far(c, n);
    object_facing(n) = looks[player_side(c, n)];
    if (!time_stopped) {
        steps(n)++;
        speed_x(n) = steps(n) & TO_AND_FRO ? 6 : 0xFA;
        if (!(touches(n) & ON_FLOOR)) phase(n) = 0;
        else if (!wait_2(n)) {
            phase(n)++;
            stand_on_floor(c, n);
            if (!V(0x06A6 + n)) {               /* jumps up, down or up again */
                V(0x06A6 + n) = (u8)((random_number(1 + n) & 0x3E) + 0xC0 + c->CF);
                y = object_y(o);
                k = y >= 0x80 ? 2 : y < 0x30 ? 0 : random_number(1 + n) & 2;
                speed_y(n) = jump[k];
                wait_2(n) = pause[k];
            }
        }
        move_and_fall(c, n);
        meet_block_and_player(c, n);
        if (state(n) == KILLED) sound_0 = 3;
        if (frame & 7) V(0x0771 + n)++;
        if ((V(0x0771 + n) & (touches(n) & ON_FLOOR ? 0x1F : 0x3F)) == 0x1F && !wait_1(n)) {
            wait_1(n) = HELD_FOR;
            c->X = n;
            call_far(c, AT_SMB3_Obj81_86_ShootAtPlayer);
        }
    }
    picture(n) = (phase(n) >> 4 & 1) + (wait_1(n) ? 2 : 0);
    y = object_y_place(o);
    move_object_y(o, 8);
    hide_columns(c, n, (ROM(ObjCalcHOffscreen_Index)[kind(n)] & 0x70) >> 4);
    hide_rows_of(c, n, (ROM(ObjCalcHOffscreen_Index)[kind(n)] & 0x0C) >> 2);
    draw_wide(c, n);
    set_split_word(0x70 + o, 0x55 + o, y);
    place_on_screen(n);
}

/* ---------------------------------------------------------------- Lakitu's eggs */

static void egg(Cpu *c, u32 n)
{
    enum { SPINY = 0x71 };
    u32 speed = speed_x(n), at;
    Sprite *s;
    u8 tile;
    if (!time_stopped) {
        delete_if_far(c, n);
        picture(n) = frame >> 3 & 1;
        if (in_water(n)) {
            speed_x(n) = (u8)((s8)speed >> 1);
            move_and_fall(c, n);
            speed_x(n) = (u8)speed;
        } else {
            if ((s8)(speed_y(n) - 0x30) < 0) speed_y(n) += 2;
            move_y(c, n);
            move_x(c, n);
            touch_level_blocks(c, n);
        }
        meet_block_and_player(c, n);
        if (touches(n) & 4) {
            kind(n) = SPINY;
            object_facing(n) = ROM(ObjMain_84_ObjAttrTable)[player_side(c, n)];
            stand_on_floor(c, n);
            if (!in_water(n)) speed_y(n) = 0xF2;
        }
    }
    if (touches(n) & 3) {
        speed_x(n) = (u8)-speed_x(n);
        object_facing(n) ^= MIRRORED;
    }
    hide_columns(c, n, (ROM(ObjCalcHOffscreen_Index)[kind(n)] & 0x70) >> 4);
    c->A = (u8)(object_x(OBJECT(n)) - scroll_x_low) << 8 | (c->A & 0xFF);
    if (!near_screen(n)) return;
    draw_simple(c, n, 0, 1);
    at = first_sprite(n);
    c->Y = at & 0xFF;
    s = sprite_at(at);
    s[1].look |= UPSIDE_DOWN;
    s[3].look |= UPSIDE_DOWN;
    tile = s[1].tile; s[1].tile = s[3].tile; s[3].tile = tile;
}

/* ---------------------------------------------------------------- plants in pipes */

/* Each of the eight kinds is a set of flags. */
/* The European version has another name for the beginning of this table. */
#define PLANT_KINDS          (ROM(ObjMain_9D_Table_2_Plus1B) + 2)
#define plant_kind(n)        V(0x0691 + (n))
enum { LOOKS_AT_PLAYER = 0x80, SHORT_OR_LONG = 1 };
#define hangs(n)             (object_facing(n) >= UPSIDE_DOWN)
#define plant_home(n)        split_word(0x0068 + (n), 0x1021 + (n))
#define plant_length(n)      V(0x077B + (n))
#define bites(n)             V(0x1FD2 + (n))

static void swap_tiles(Sprite *a, Sprite *b) { u8 t = a->tile; a->tile = b->tile; b->tile = t; }

/* The head can have another palette and direction than the stem.  s: of the head, then of the stem. */
static void colour_plant(Sprite *s, u32 n, u32 above)
{
    enum { STEM = 0x24, HANGING_STEM = 0xA4 };
    const u8 *up_or_down = PLANT_KINDS + 10;
    Sprite *head = hangs(n) ? s : s - 4, *stem = hangs(n) ? s - 4 : s;
    u32 look, k;
    if (plant_kind(n) & LOOKS_AT_PLAYER) {
        look = ((head[0].look & 0x7F) | up_or_down[above]) & 0xCF;
        look |= hangs(n) ? 0x10 : 0x20;
        for (k = 0; k < 4; k++) head[k].look = (u8)look;
        if (!(look & UPSIDE_DOWN) == hangs(n)) {
            swap_tiles(&head[0], &head[2]);
            swap_tiles(&head[1], &head[3]);
        }
    } else {
        look = head[0].look & ~MIRRORED;
        head[0].look = head[2].look = (u8)look;
        head[1].look = head[3].look = (u8)(look | MIRRORED);
    }
    look = hangs(n) ? HANGING_STEM : STEM;
    stem[0].look = stem[2].look = (u8)look;
    stem[1].look = stem[3].look = (u8)(look | MIRRORED);
}

/* Four empty sprites in front of the plant hide what is still in the pipe. */
static void cover_plant(Cpu *c, u32 n, u32 at)
{
    enum { EMPTY = 0x76, BEHIND = 0x12 };
    Sprite *s = sprite_at(at) - 8;
    u8 *bits = &V(SPRITE_SIZES + (at >> 2)) - 8;
    u32 y, k, limit = 0xFFFF, x;
    set_word(0, 1);
    if (plant_kind(n) & SHORT_OR_LONG) { scratch(0) = V(0x0689 + n); limit = 0xFFF4; }
    if (vertical_level) limit = 0xFFF9;
    set_word(0xDC, limit);
    y = (plant_home(n) - word(0) - split_word(0x0543, 0x0542)) & 0xFFFF;
    set_word(0xDA, y);
    set_word(0xD8, y + 8);
    for (k = 0; k < 2; k++, y = (y + 8) & 0xFFFF)
        if (y < OFF_SCREEN_Y || y >= limit) s[k].y = s[2 + k].y = (u8)y;
    x = object_x(OBJECT(n)) - scroll_x_low;
    for (k = 0; k < 4; k++) {
        s[k].tile = EMPTY;
        s[k].look = BEHIND;
        s[k].x = (u8)(x + (k >= 2 ? 8 : 0));
        bits[k] = hidden_columns(n) >> (k < 2 ? 7 : 6) & 1;
    }
    c->X = n;
}

static void draw_plant(Cpu *c, u32 n)
{
    const u8 *kinds = PLANT_KINDS;
    u32 out, above, at;
    object_facing(n) = (object_facing(n) & ~MIRRORED) | kinds[8 + player_side(c, n)];
    set_word(0xC6 + n, first_sprite(n) + 0x10);
    plant_kind(n) = kinds[(u8)(kind(n) - 0xA0)];
    scratch(1) = plant_kind(n) & SHORT_OR_LONG;
    out = (u8)(steps(n) - object_y(OBJECT(n)));
    picture(n) = (bites(n) >> 3 & 1) + ((scratch(1) ? out >= V(0x0689 + n) : out < 0x11) ? 2 : 0);
    draw_wide(c, n);
    above = player_height(c, n);
    at = first_sprite(n);
    colour_plant(sprite_at(at), n, above);
    cover_plant(c, n, at);
    c->Y = at & 0xFF;
    c->A = at >> 2;
}

/* Shoots when it has been out for a while. */
static void plant_shoots(Cpu *c, u32 n)
{
    u32 left = wait_1(n);
    bites(n) = 0;
    c->Y = world;
    if (world ? left == 0x10 || left == 0x40 : left == 0x28) {
        c->X = n;
        call_near(c, AT_SMB3_ObjA0_FireSpecObj05);
    }
}

/* 0 and 2: rests in the pipe or outside; 1 and 3: moves. */
static void move_plant(Cpu *c, u32 n)
{
    enum { TOO_NEAR = 0x1B };
    u32 o = OBJECT(n), now = phase(n) & 3, end;
    if (now & 1) {
        end = now == 1 ? (plant_home(n) - plant_length(n)) & 0xFFFF : plant_home(n);
        scratch(0) = (u8)((now == 1 ? end : object_y_place(o) + 1) >> 8);
        if (now == 1 ? end < object_y_place(o) : ((object_y_place(o) + 1) & 0xFFFF) < end) {
            speed_y(n) = now == 1 ? 0xF0 : 0x10;
            move_y(c, n);
            return;
        }
    } else {
        int inside = (now == 0) != hangs(n);
        if (plant_kind(n) & LOOKS_AT_PLAYER && !inside) plant_shoots(c, n);
        if (wait_1(n)) return;
        if (inside && !(plant_kind(n) & SHORT_OR_LONG)) {
            player_side(c, n);
            if ((u8)(scratch(0x0F) + TOO_NEAR) < 2 * TOO_NEAR + 1) return;
        }
    }
    phase(n)++;
    c->Y = kind(n);
    wait_1(n) = kind(n) < 0xA4 ? 0x30 : 0x60;
}

static void plant(Cpu *c, u32 n)
{
    delete_if_far(c, n);
    if (!((phase(n) + (hangs(n) ? 2 : 0)) & 3)) {
        c->Y = object_facing(n);
        place_on_screen(n);
        hidden_columns(n) = 1;                  /* so that nothing touches it */
    } else
        draw_plant(c, n);
    if (time_stopped) return;
    meet_player(c, n);
    bites(n)++;
    jump_through(c, AT_SMB3_ObjA0_InteractAndRunState_Ptrs, phase(n) & 3);
    move_plant(c, n);
}

/* ================================================================ glue */

ROUTINE(SMB3_ObjMain_6C, RTL, 14000) { walk(c, c->X); return DONE; }
ROUTINE(SMB3_ObjMain_81, RTL, 22000) { hammer_brother(c, c->X); return DONE; }
ROUTINE(SMB3_ObjMain_84, RTL, 14000) { egg(c, c->X); return DONE; }
ROUTINE(SMB3_ObjMain_A0, RTL, 14000) { plant(c, c->X); return DONE; }
