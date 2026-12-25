/* Super Mario Bros. 3: the loop over all objects, what is off the screen, and what touches what. */
#include "smb3_objects.h"

/* The generated routines of single kinds of objects get the registers and scratch bytes that they
 * would have in the original, so some of these are set although nothing here needs them. */

/* ---------------------------------------------------------------- off the screen? */

/* A bit in hidden_columns for each eight pixels that are beside the screen; `columns`: how many, less one. */
void hide_columns(Cpu *c, u32 n, u32 columns)
{
    const u8 *offsets = ROM(ObjAllocOAMSlot_Index) + 0x0F, *bits = offsets + 6;
    u32 hidden = 0, x = 0;
    if ((s8)(state(n) - NORMAL) < 0) {
        hidden_columns(n) = 0xFC;
        set_a(c, 0xFC);
        return;
    }
    set_word(0x0E, object_x_place(OBJECT(n)));
    do {
        x = (offsets[columns] + object_x_place(OBJECT(n)) - scroll_x) & 0xFFFF;
        if (x >= 0x100) hidden |= bits[columns];
        c->A = x >= 0x100 ? (x & 0xFF00) | hidden : x;
    } while ((columns = (columns - 1) & 0xFF) < 0x80);
    hidden_columns(n) = (u8)hidden;
    c->Y = 0xFF;
}

/* The same for each sixteen lines. */
void hide_rows_of(Cpu *c, u32 n, u32 rows)
{
    u32 y = object_y_place(OBJECT(n)), hidden = 0, bit = 1, on_screen;
    do {
        y = (y + 16) & 0xFFFF;
        on_screen = (y - split_word(0x0543, 0x0542)) & 0xFFFF;
        if (on_screen >= OFF_SCREEN_Y) hidden |= bit;
        set_a(c, on_screen >= OFF_SCREEN_Y ? hidden : on_screen);
        bit <<= 1;
    } while ((rows = (rows - 1) & 0xFF) < 0x80);
    scratch(0) = (u8)(y >> 8);
    scratch(1) = (u8)y;
    scratch(2) = (u8)bit;
    scratch(3) = (u8)on_screen;
    hidden_rows(n) = (u8)hidden;
    c->Y = 0xFF;
}

/* ---------------------------------------------------------------- touching */

/* Two boxes: the object's and another one.  Each is left, width, top, height. */
#define box_x                scratch(0)
#define box_width            scratch(1)
#define box_y                scratch(4)
#define box_height           scratch(5)
#define other_x              scratch(2)
#define other_width          scratch(3)
#define other_y              scratch(6)
#define other_height         scratch(7)
#define box_distance         scratch(0x0A)
#define box_side             scratch(0x0B)      /* bit 0: the other one is above, bit 1: it is at the left */
#define KIND_FLAGS           ROM(ProjectileHitObjects_Temp00Table)
enum { STAR_PROOF = 0x80 };

static void load_box(Cpu *c, u32 n)
{
    const u8 *box = ROM(GetTileAtObjOffset_Table) + 0x6E;
    u32 k = c->Y = (KIND_FLAGS[kind(n)] & 15) * 4;
    box_x = (u8)(screen_x(n) + box[k]);
    box_width = box[k + 1];
    box_y = (u8)(screen_y(n) + box[k + 2]);
    box_height = box[k + 3];
    set_a(c, box_height);
}

/* Returns the size that was compared last, as the original does in A; the carry says whether they touch. */
static u32 boxes_touch(Cpu *c)
{
    u32 d = (u8)(other_x - box_x), size = box_width;
    c->Y = 0;
    box_side = 0;
    if (d >= 0x80) { d = 0x100 - d; box_side = 1; size = other_width; }
    if (size >= d) {
        box_side <<= 1;
        d = (u8)(other_y - box_y);
        size = box_height;
        if (d >= 0x80) { d = 0x100 - d; box_side++; size = other_height; }
    }
    box_distance = (u8)d;
    c->CF = size >= d;
    set_a(c, size);
    return size;
}

/* Is the player less than 128 pixels away?  The boxes only know places on the screen. */
static int near(u32 player, u32 object)
{
    u32 d = (player - object) & 0xFFFF;
    if (d >= 0x8000) d = 0x10000 - d;
    set_split_word(0x0E, 0x0D, d);
    return d < 0x80;
}

/* Does the object touch the player?  Then `contact` says from where, and a star kills it or its own handler
 * runs.  The carry is the result. */
static void touch_player(Cpu *c, u32 n, int without_handler)
{
    enum { AT_THE_LEFT = 2, ABOVE = 1 };
    const u8 *player_box = ROM(ObjAllocOAMSlot_Index) + 0x1B;
    u32 k = power_up && !crouching ? 4 : 0, size;

    scratch(0x0F) = (u8)without_handler;
    contact(n) &= (u8)~(AT_THE_LEFT | ABOVE);
    c->CF = 0;
    set_a(c, player_state | V(0x0583) | V(0x0587));
    if (reg_a(c)) return;
    load_box(c, n);
    other_x = (u8)(player_screen_x + player_box[k]);
    other_y = (u8)(player_screen_y + player_box[k + 2]);
    other_width = player_box[k + 1];
    other_height = player_box[k + 3];
    size = boxes_touch(c);
    if (!c->CF) return;
    scratch(0) = (u8)size;
    c->CF = 0;
    if (!vertical_level && !near(object_x_place(0), object_x_place(OBJECT(n)))) return;
    if (!near(object_y_place(0), object_y_place(OBJECT(n)))) return;
    if (box_side & ABOVE && (s8)(size - box_distance - 8) >= 0) box_side ^= ABOVE;     /* too deep in it */
    contact(n) |= box_side;
    if (star_time) c->Y = kind(n);
    if (star_time && !(KIND_FLAGS[kind(n)] & STAR_PROOF)) {
        state(n) = KILLED;
        object_y_speed(OBJECT(n)) = 0xC8;
        sound_0 = 3;
        set_a(c, 5);
        call_far(c, AT_SMB3_SpawnScorePopup);
        call_far(c, AT_SMB3_ObjCalcPlayerXDiff);
        object_x_speed(OBJECT(n)) = ROM(ObjAllocOAMSlot_Index)[0x23 + c->Y];
        c->CF = 0;
        return;
    }
    if (!without_handler) call_far(c, AT_SMB3_ObjRunTouchHandler);
    c->CF = 1;
}

/* The tail, and whatever $07B3 and $07B4 say. */
static void check_hits(Cpu *c, u32 n)
{
    contact(n) &= (u8)~8;
    if (tail_swipe == 12 || tail_swipe == 9) {
        c->X = n;
        call_near(c, AT_SMB3_ObjCheckTailSwipeHit);
    }
    if (V(0x07B3) == 0xFF) return;
    other_y = V(0x07B3);
    other_x = V(0x07B4);
    other_height = other_width = 15;
    c->X = n;
    call_near(c, AT_SMB3_ObjCheckHitAt0203);
}

/* Two that walk into each other turn round, every other frame. */
void turn_others(Cpu *c, u32 n)
{
    enum { TURNS = 0x10 };
    const u8 *box = ROM(GetTileAtObjOffset_Table) + 0x6E + (KIND_FLAGS[kind(n)] & 15) * 4;

    if (!((n + frame) & 1) || hidden_rows(n) || (hidden_columns(n) & 0xC0) == 0xC0) return;
    other_x = (u8)(screen_x(n) + box[0]);
    other_width = box[1];
    other_y = (u8)(screen_y(n) + box[2]);
    other_height = box[3];
    for (u32 o = n; o--;) {
        u32 d, way;
        if ((state(o) != NORMAL && state(o) != STUNNED) || !(KIND_FLAGS[kind(o)] & TURNS)) continue;
        if (V(0x0689 + o) || hidden_rows(o) || (hidden_columns(o) & 0xC0) == 0xC0) continue;
        screen_y(o) = object_y(OBJECT(o)) - V(0x0543);
        screen_x(o) = object_x(OBJECT(o)) - scroll_x_low;
        load_box(c, o);
        boxes_touch(c);
        if (!c->CF) continue;
        d = (object_x_place(OBJECT(o)) - object_x_place(OBJECT(n))) & 0xFFFF;
        scratch(0) = (u8)(d >> 8);
        way = object_x_place(OBJECT(o)) >= object_x_place(OBJECT(n));
        d += 0x80 + (box_width >> 7);
        box_width = (u8)(box_width << 1 | way);
        if (d >> 8 & 0xFF) continue;
        box_width >>= 1;
        scratch(0) = object_facing(n) = way ? 0 : MIRRORED;
        if (state(o) == NORMAL) object_facing(o) = scratch(0) ^ MIRRORED;
    }
}

/* ---------------------------------------------------------------- where the player is */

void place_on_screen(u32 n)
{
    screen_y(n) = object_y(OBJECT(n)) - V(0x0543);
    screen_x(n) = object_x(OBJECT(n)) - scroll_x_low;
}

static u32 distance(Cpu *c, u32 player, u32 object)
{
    u32 d = (player - object) & 0xFFFF;
    scratch(0x0F) = (u8)d;
    c->CF = player >= object;
    set_a(c, d >> 8);
    return c->Y = d >> 15;
}
u32 player_side(Cpu *c, u32 n) { return distance(c, object_x_place(0), object_x_place(OBJECT(n))); }
u32 player_height(Cpu *c, u32 n) { return distance(c, object_y_place(0), object_y_place(OBJECT(n))); }

void hide_parts(Cpu *c, u32 n)
{
    u32 size = ROM(ObjCalcHOffscreen_Index)[kind(n)];
    hide_rows_of(c, n, (size & 0x0C) >> 2);
    hide_columns(c, n, (size & 0x70) >> 4);
}

/* What happens when they touch is left to the generated code. */
void meet_player(Cpu *c, u32 n)
{
    touch_player(c, n, 1);
    contact(n) = 0;
    set_a(c, 0);
    if (!c->CF) return;
    c->X = n;
    call_near(c, AT_SMB3_ObjInteractPlayer_Check0520);
}

void meet_block_and_player(Cpu *c, u32 n)
{
    enum { THROWS_UP = 0xF3 };
    set_a(c, hidden_columns(n) | hidden_rows(n));
    if (reg_a(c)) return;
    if (V(0x1F76) != THROWS_UP) { meet_player(c, n); return; }
    c->X = n;
    call_near(c, AT_SMB3_ObjInteractBumpAndPlayer);
}

/* ---------------------------------------------------------------- too far away */

/* The object is gone, but can come again when its place in the level comes into view. */
static void delete_object(Cpu *c, u32 n)
{
    u32 k = kind(n);
    if (k == 0x58 || k == 0x4F || k == 0x6A || k == 0x61 || k == 0x59) V(0x06B4 + V(0x0771 + n)) = 0;
    c->Y = V(0x0659 + n);
    if (c->Y < 0x80) V(0x1B10 + c->Y) &= 0x7F;
    state(n) = NO_OBJECT;
}

/* Looks at the distance to one side of the screen in a frame, and to the other side two frames later.
 * `margin`: 0, 2 or 4: how far away it may be. */
static void delete_if_beyond(Cpu *c, u32 n, u32 margin)
{
    const u8 *limits = ROM(ObjCheckShellWakeUp_ObjAttrTable) + 4;
    u32 far_side, d;
    scratch(0) = (u8)margin;
    set_a(c, hidden_columns(n) | hidden_rows(n));
    if (!reg_a(c)) return;
    if (vertical_level) {
        if (frame & 1) return;
        far_side = frame >> 1 & 1;
        d = split_word(0x0543, 0x0542) + (limits[far_side] | (u32)limits[2 + far_side] << 8) - object_y_place(OBJECT(n));
    } else {
        if ((s8)(object_y_page(OBJECT(n)) - 2) >= 0) { delete_object(c, n); return; }
        if ((n + frame) & 1) return;
        far_side = (n + frame) >> 1 & 1;
        margin += far_side;
        d = split_word(0x0210, 0x0012) + (limits[4 + margin] | (u32)limits[10 + margin] << 8) - object_x_place(OBJECT(n));
    }
    scratch(1) = (u8)(c->Y = far_side);
    scratch(0) = (u8)(d >> 8) ^ (far_side ? 0x80 : 0);
    if (scratch(0) >= 0x80) delete_object(c, n);
}

void delete_if_far(Cpu *c, u32 n)
{
    if (V(0x1FF1 + n)) {
        if (hidden_columns(n)) { delete_if_beyond(c, n, 2); return; }
        V(0x1FF1 + n) = 0;
    }
    delete_if_beyond(c, n, 0);
}

/* ---------------------------------------------------------------- one object */

/* The fireball that jumps out of the lava drops sparks while it rises fast.  Each takes a random number from the
 * place of the television's beam ($2137), and only generated code that no hand-written code has called may ask the hardware.
 * `waiting`: what is left of the time at the bottom when it doesn't wait any more. */
static int asks_hardware(u32 n, u32 waiting)
{
    enum { LAVA_FIREBALL = 0x9E, FAST = 0x20 };
    return kind(n) == LAVA_FIREBALL && state(n) == NORMAL && V(0x0518 + n) <= waiting && V(0x0691 + n) <= 1
        && (s8)object_y_speed(OBJECT(n)) < -FAST;
}

int an_object_asks_hardware(void)
{
    for (u32 n = 0; n < NUM_OBJECTS; n++)
        if (asks_hardware(n, 1)) return 1;      /* count_down() comes first */
    return 0;
}

static void run_object(Cpu *c, u32 n)
{
    const u8 *main = ROM(ObjMainPtrs) + 3 * kind(n);
    scratch(0) = main[0];
    scratch(1) = main[1];
    scratch(2) = main[2];
    c->A = ((3u * kind(n)) & 0xFF00) | main[2];
    c->X = n;
    call_far(c, word(0) | (u32)main[2] << 16);
}

static void update_object(Cpu *c, u32 n)
{
    u32 group, routine;
    if (!state(n)) return;
    if (state(n) != POOF) {
        for (group = 4; group && kind(n) < ROM(UpdateObjectSlot_ObjIDLimit)[group]; group--) ;
        tile_group = (u8)group;
        number_in_group = kind(n) - ROM(UpdateObjectSlot_0418Table)[group + 1];
    }
    if (V(0x05FE) && !time_stopped) {           /* the level moves by itself */
        move_object_x(OBJECT(n), V(0x3952));
        move_object_y(OBJECT(n), V(0x3953));
    }
    hide_rows_of(c, n, (ROM(ObjCalcHOffscreen_Index)[kind(n)] & 0x0C) >> 2);
    c->Y = (ROM(ObjCalcHOffscreen_Index)[kind(n)] & 0x70) >> 4;
    hide_columns(c, n, c->Y);

    routine = jump_through(c, AT_SMB3_UpdateObjectSlot_Ptrs, state(n));
    c->X = n;
    if (routine == AT_SMB3_ObjState_Normal && !time_stopped) {
        c->A &= 0xFF00;
        run_object(c, n);
    } else
        call_near(c, routine);
}

/* ---------------------------------------------------------------- all of them */

static void count_down(u32 n)
{
    if (V(0x0518 + n)) V(0x0518 + n)--;
    if (V(0x0520 + n)) V(0x0520 + n)--;
    if (n >= FIRST_SPECIAL) return;
    if (wake_up_time(n)) wake_up_time(n)--;
    if (V(0x06A6 + n)) {
        /* Time until a shell wakes up; at first it passes more slowly. */
        u32 slow = V(0x06A6 + n) < 0x60 || state(n) == NORMAL ? 0 : state(n) == HELD ? 3 : 1;
        if (!(frame & slow)) V(0x06A6 + n)--;
    }
}

/* The level's list of objects: does the next one come into view? */
static void appear_objects(Cpu *c)
{
    enum { NONE_ON_PAGE = 0x80, WAS_THERE = 0x80, END = 0xFF };
    u32 at, page, n;
    if (!V(0x0561) || V(0x057C) || vertical_level) { call_far(c, AT_SMB3_SpawnObjectsFromList_Long); return; }
    at = scroll_x_low + ROM(SpawnListObjectsHoriz_Temp05Table)[scroll_way];
    page = (scroll_page + ROM(SpawnListObjectsHoriz_Temp06Table)[scroll_way] + (at >> 8)) & 0xFF;
    scratch(5) = at & 0xF0;
    scratch(6) = (u8)page;
    c->Y = scroll_way;
    if (page > last_page) return;
    n = V(0x1B00 + page);
    if (n >= NONE_ON_PAGE) return;
    scratch(1) = (u8)n;
    for (;; n++) {                              /* three bytes each: kind, page and column, row */
        const u8 *entry = &wram[0x1B40 + (u8)(3 * n + 2)];
        if (entry[0] >> 4 != page || entry[-1] == END) break;
        if (V(0x1B10 + n) >= WAS_THERE || (u8)(entry[0] << 4) != scratch(5)) continue;
        c->X = (n - 1) & 0xFF;
        c->Y = (3 * n - 1) & 0xFF;
        call_near(c, AT_SMB3_SpawnListNextEntry);
        return;
    }
    c->Y = (3 * n + 2) & 0xFF;
}

static void update_objects(Cpu *c)
{
    if (V(0x1A45)) V(0x1A45)--;
    if (power_up == HAMMER) V(0x071E) = 0x4F;
    if (player_state == 3 && V(0x071B) == 0x52) return;
    V(0x06A5) = carrying;
    carrying = V(0x07BD) = 0;
    V(0x07B3) = 0xFF;
    if (V(0x0566)) call_far(c, AT_SMB3_RunAutoSpawner0566_Long);
    appear_objects(c);

    /* The objects take turns with the sprites, so that not always the same ones vanish when there are too many. */
    if (--V(0x055D) >= 0x80) V(0x055D) = NUM_OBJECTS - 1;
    for (u32 n = NUM_OBJECTS; n--;) {
        this_slot = (u8)n;
        if (!time_stopped) count_down(n);
        c->Y = 2 * (n + V(0x055D));
        set_word(0x00C6 + n, rom_word(ROM(UpdateObjects_ObjOAMPosTable), n + V(0x055D)));
        update_object(c, n);
        check_hits(c, n);
        if (!state(n)) V(0x0659 + n) = 0xFF;
    }

    if (V(0x05FD)) call_far(c, AT_SMB3_MsgScene_Update_Long);
    if (V(0x0350) == 3) call_far(c, AT_SMB3_RandomPalette135EFlash);
    if (spinning_jump && (swimming || sinking || !in_air)) spinning_jump = 0;
    if (!map_event)
        for (u32 n = 0; n < 3; n++) {           /* the next block that is to change */
            if (!V(0x052E + n)) continue;
            map_event = V(0x052E + n);
            V(0x0528) = V(0x0531 + n);
            V(0x0529) = V(0x0534 + n);
            V(0x052A) = V(0x0537 + n);
            V(0x052B) = V(0x053A + n);
            V(0x052E + n) = 0;
            break;
        }
    if (transition) { V(0x055F) = transition; V(0x07BE) = 0; }
}

/* ================================================================ glue */

ROUTINE(SMB3_ObjCalcHOffscreenY, RTL, 1155) { hide_columns(c, c->X, c->Y); return DONE; }
ROUTINE(SMB3_ObjCalcVOffscreenY, RTL, 885) { hide_rows_of(c, c->X, c->Y); return DONE; }

ROUTINE(SMB3_ObjCalcHOffscreen, RTL, 1305)
{
    c->Y = (ROM(ObjCalcHOffscreen_Index)[kind(c->X)] & 0x70) >> 4;
    hide_columns(c, c->X, c->Y);
    return DONE;
}

ROUTINE(SMB3_ObjCalcVOffscreen, RTL, 1009)
{
    hide_rows_of(c, c->X, (ROM(ObjCalcHOffscreen_Index)[kind(c->X)] & 0x0C) >> 2);
    return DONE;
}

ROUTINE(SMB3_ObjLoadHitbox, RTL, 479) { load_box(c, c->X); return DONE; }
ROUTINE(SMB3_CheckHitboxOverlap, RTL, 388) { boxes_touch(c); return DONE; }
ROUTINE(SMB3_ObjCheckPlayerContact, RTS, 1786) { touch_player(c, c->X, 1); return DONE; }
ROUTINE(SMB3_ObjCheckPlayerContactRun, RTS, 1752) { touch_player(c, c->X, 0); return DONE; }
ROUTINE(SMB3_ObjHitOtherObjects, RTS, 725) { turn_others(c, c->X); return DONE; }

ROUTINE(SMB3_ObjCalcScreenPos, RTL, 250) { place_on_screen(c->X); set_a(c, screen_x(c->X)); return DONE; }
ROUTINE(SMB3_ObjCalcPlayerXDiff, RTL, 270) { player_side(c, c->X); return DONE; }
ROUTINE(SMB3_ObjCalcPlayerYDiff, RTL, 270) { player_height(c, c->X); return DONE; }

ROUTINE(SMB3_ObjDeleteIfOffscreen, RTS, 297) { delete_if_far(c, c->X); return DONE; }
ROUTINE(SMB3_ObjDeleteIfOffscreen_Long, RTL, 352) { delete_if_far(c, c->X); return DONE; }
ROUTINE(SMB3_ObjDeleteIfOffscreenM2, RTS, 297) { delete_if_beyond(c, c->X, 2); return DONE; }
ROUTINE(SMB3_ObjDeleteIfOffscreenM4, RTS, 297) { delete_if_beyond(c, c->X, 4); return DONE; }

ROUTINE(SMB3_ObjInteractPlayer, RTS, 1900) { meet_player(c, c->X); return DONE; }
ROUTINE(SMB3_ObjInteractPlayer_Long, RTL, 1950) { meet_player(c, c->X); return DONE; }
ROUTINE(SMB3_ObjInteractBumpAndPlayer, RTS, 2000)
{
    if (V(0x1F76) == 0xF3) return GENERATED;
    meet_block_and_player(c, c->X);
    return DONE;
}
ROUTINE(SMB3_ObjInteractBumpAndPlayer_Long, RTL, 2050) { meet_block_and_player(c, c->X); return DONE; }

ROUTINE(SMB3_ObjCheckAttackHit, RTS, 341) { check_hits(c, c->X); return DONE; }

ROUTINE(SMB3_UpdateObjectSlot, RTS, 2110)
{
    if (asks_hardware(c->X, 0)) return GENERATED;
    update_object(c, c->X);
    return DONE;
}

ROUTINE(SMB3_UpdateObjects, RTL, 26782)
{
    if (an_object_asks_hardware()) return GENERATED;
    update_objects(c);
    return DONE;
}
