/* Super Mario Bros. 3: objects that are made of many sprites: jets of fire, turning platforms, bosses, and
 * everything that pulls a tail or a chain behind it.  Also the magic of the bosses. */
#include "smb3_objects.h"

/* As in smb3_object_draw.c: what the original leaves in its scratch bytes is kept where some caller could read it. */
#define flicker              V(0x0565)          /* counts frames */

static u8 *bits_of(u32 at) { return &V(SPRITE_SIZES + (at >> 2)); }
static u32 far_from_screen(u32 x) { return x >= 0x100 && x < 0xFFE0; }
static u32 sign_16(u32 v) { return (u32)(s8)v & 0xFFFF; }

/* Two sprites, one above the other, with tiles that follow each other. */
static void two_tiles(Sprite *top, Sprite *bottom, u32 tile, u32 look)
{
    u32 turned = look >> 7 & 1;
    top->tile = (u8)(tile + turned);
    bottom->tile = (u8)(tile + (turned ^ 1));
    top->look = bottom->look = (u8)look;
}

/* ---------------------------------------------------------------- a jet of fire */

/* Six pieces side by side.  Kind $B1 has them the other way round. */
static void draw_jet(Cpu *c, u32 n)
{
    enum { PIECES = 6, TO_THE_LEFT = 0xB1, FULL_SIZE = 3 };
    const u8 *tiles = ROM(ObjMain_9D_Table) + 6;
    u32 phase = V(0x4D + n), reversed = kind(n) == TO_THE_LEFT, k, look, x;

    picture(n) = ROM(ObjMain_9D_Table)[phase];
    screen_y(n) = object_y(OBJECT(n)) - V(0x0543);
    screen_x(n) = object_x(OBJECT(n)) - scroll_x_low;
    scratch(0) = screen_y(n) - 1;
    x = screen_x(n);
    look = reversed ? 0x62 : 0x22;
    if (flicker >> (phase == FULL_SIZE ? 1 : 4) & 1) look |= 0xA2;
    for (k = 0; k < PIECES; k++, x = (x + 8) & 0xFF) {
        u32 at = first_sprite(n) + 8 * k, place;
        Sprite *s = sprite_at(at);
        scratch(2) = (u8)c->Y;
        scratch(3) = (u8)n;
        if (hidden_rows(n)) continue;
        place = (object_x_place(OBJECT(n)) + ((x - screen_x(n)) & 0xFF) - scroll_x) & 0xFFFF;
        set_word(0xDA, place);
        V(0xDC) = object_x(OBJECT(n));
        V(0xDD) = object_x_page(OBJECT(n));
        c->A = place;
        if (far_from_screen(place)) continue;
        s[0].y = scratch(0);
        s[1].y = (u8)(scratch(0) + 8);
        s[0].x = s[1].x = (u8)x;
        scratch(2) = flicker >> (phase == FULL_SIZE ? 2 : 5);
        set_word(0xD8, reversed ? PIECES - 1 - k : k);
        two_tiles(s, s + 1, tiles[8 * picture(n) + V(0xD8)], look);
        bits_of(at)[0] = bits_of(at)[1] = place >> 8 & 1;
        c->Y = at >> 2 & 0xFF;
        c->A = 0;
    }
    scratch(1) = (u8)x;
    scratch(0x0F) = PIECES;
    c->X = n;
    set_a(c, PIECES);
}

/* ---------------------------------------------------------------- platforms that turn around their middle */

/* Seven pieces of 8 x 16 pixels, three at each side of the middle one.  The steps from one to the next are in $00-$05:
 * X in the odd and Y in the even ones. */
enum { PLANK_PIECES = 7 };

/* A bit for each piece that is beside the screen. */
static void hide_plank(u32 n)
{
    const u8 *step = ROM(RotPlankDraw_Table), *bit = step + 6;
    u32 half = (u8)(scratch(1) + scratch(3) + scratch(5)), hidden = 0, k, y;
    u32 x = object_x_place(OBJECT(n)) - sign_16(half);
    for (k = 0; k < PLANK_PIECES; k++) {
        if ((x - split_word(0x0210, 0x0012)) & 0xFF00) hidden |= bit[k];
        x = (x + sign_16(V(step[k]))) & 0xFFFF;     /* the last step is any byte, but nobody reads the sum */
    }
    scratch(0x0A) = (u8)(x >> 8);
    scratch(0x0B) = (u8)x;
    scratch(0x0F) = PLANK_PIECES - 1;
    scratch(0x0E) = object_x(OBJECT(n)) - scroll_x_low;
    scratch(0x0D) = y = (u8)(object_y(OBJECT(n)) - V(0x0543));
    k = (u8)(object_y_page(OBJECT(n)) + (object_y(OBJECT(n)) >= V(0x0543)));
    scratch(0x0C) = (u8)(k == 1 && y < 0xE0 ? hidden : 0xFF);
}

static void draw_plank(Cpu *c, u32 n)
{
    enum { BOTTOM = 6, LAST_LINE = 0xC2, TILE = 0xEC };
    const u8 *bit = ROM(RotPlankDraw_Table) + 0x0D;
    u32 at = first_sprite(n), end, hidden, k;
    Sprite *s = sprite_at(at), *last;
    u8 x, y;

    set_word(0xDA, at);
    c->X = n;
    call_far(c, AT_SMB3_ObjAllocOAMSlotOther);      /* there is no room for the seventh piece in the object's own sprites */
    end = first_sprite(n);
    last = sprite_at(end);
    hide_plank(n);
    hidden = scratch(0x0C);

    s[0].y = y = scratch(0x0D);
    for (k = 1; k <= 3; k++) s[k].y = y = (u8)(y + scratch(2 * k - 2));
    y = scratch(0x0D);
    for (k = 1; k <= 2; k++) s[3 + k].y = y = (u8)(y - scratch(2 * k - 2));
    last[0].y = y = (u8)(y - scratch(4));
    last[BOTTOM].y = (u8)(y + 8);
    for (k = 0; k < BOTTOM; k++) s[BOTTOM + k].y = (u8)(s[k].y + 8);
    s[0].x = s[BOTTOM].x = x = scratch(0x0E);
    for (k = 1; k <= 3; k++) s[k].x = s[BOTTOM + k].x = x = (u8)(x + scratch(2 * k - 1));
    x = scratch(0x0E);
    for (k = 1; k <= 2; k++) s[3 + k].x = s[BOTTOM + 3 + k].x = x = (u8)(x - scratch(2 * k - 1));
    last[0].x = last[BOTTOM].x = (u8)(x - scratch(5));

    set_word(0xD8, end);
    for (k = PLANK_PIECES; k--; s++, at += 4) {
        if (!k) { s = last; at = end; }
        if (hidden == 0xFF || s[0].y >= LAST_LINE) s[0].y = s[BOTTOM].y = OFF_SCREEN_Y;
        else two_tiles(s, s + BOTTOM, TILE, k == PLANK_PIECES - 1 ? 0x24 : 0x22);
        bits_of(at)[0] = bits_of(at)[BOTTOM] = (hidden & bit[k]) != 0;
        c->A = (hidden & bit[k]) != 0;
    }
    c->X = this_slot;
    c->Y = at & 0xFF;
}

/* ---------------------------------------------------------------- the Koopalings */

/* Three sprites wide and two high.  `first`: place in the list of tiles; $07: a bit for each column beside the screen. */
static void draw_boss(Cpu *c, u32 first)
{
    const u8 *tiles = ROM(WorldBossAnimate_ObjAttrTable_2) + first;
    u32 at = first_sprite(this_slot), hidden_row = scratch(4) & 1, k, look;
    Sprite *top = sprite_at(at), *bottom = top + 3;

    scratch(4) >>= 1;
    c->A = this_slot;
    c->Y = at & 0xFF;
    if (hidden_row) return;
    scratch(0x0F) = (u8)(scratch(7) << 1);
    look = scratch(2) | scratch(3) | 0x20;
    for (k = 0; k < 3; k++) {
        u32 tile = tiles[scratch(2) & MIRRORED ? 2 - k : k];
        if (!(scratch(7) << k & 0x80)) {
            top[k].y = scratch(0);
            bottom[k].y = (u8)(scratch(0) + 8);
        }
        top[k].x = bottom[k].x = (u8)(scratch(1) + 8 * k);
        top[k].tile = (u8)tile;
        bottom[k].tile = (u8)(tile + 1);
        top[k].look = bottom[k].look = (u8)look;
    }
    memset(bits_of(at), 0, 6);
    c->A = 0;
}

/* ---------------------------------------------------------------- special objects: magic, fireballs, bubbles ... */

#define special_x(n)         split_word(0x05C9 + (n), 0xE2 + (n))
#define special_y_low(n)     V(0x05BF + (n))

/* Looks for two free sprites and returns their place.  The object gets place 0, and the original goes on with
 * it, if there are none. */
static u32 find_sprites(Cpu *c, u32 n)
{
    const u8 *places = ROM(UpdateObjects_ObjOAMPosTable);
    u32 k = n, at, tries;
    V(0xD9) = 0;
    for (tries = 8; tries--; ) {
        at = rom_word(places, k);
        k = (k + 1) & 7;
        if (V(SPRITES + 1 + at) == OFF_SCREEN_Y && V(SPRITES + 9 + at) == OFF_SCREEN_Y) break;
    }
    V(0xD8) = (u8)k;
    V(0xDA) = (u8)tries;
    c->A = at & 0xFF00;
    if (tries == ~0u) {
        for (at = 0x80; at < 0x200; at += 8) {
            if (V(SPRITES + 1 + at) == OFF_SCREEN_Y && V(SPRITES + 5 + at) == OFF_SCREEN_Y) break;
            c->A = (at + 8) & 0xFF00;
        }
        if (at == 0x200) at = 0;
    }
    set_word(0xC6 + n, at);
    c->Y = at & 0xFF;
    set_a(c, scratch(0x0D));
    set_nz(c, scratch(0x0D));
    return at;
}

/* The speed is in 1/16 pixels; `part` keeps what is left. */
static void move_special(Cpu *c, u32 speed, u32 part, u32 low, u32 high)
{
    int by = (s8)V(speed);
    u32 sum = V(part) + ((u32)by << 4 & 0xFF);
    V(part) = (u8)sum;
    sum = split_word(low, high) + (u32)(by >> 4) + (sum >> 8);
    set_split_word(low, high, sum);
    c->Y = by < 0 ? 0xFF : 0;
    set_a(c, sum >> 8);
}
static void move_special_x(Cpu *c, u32 n) { move_special(c, 0x05DD + n, 0x05AB + n, 0x05C9 + n, 0xE2 + n); }
static void move_special_y(Cpu *c, u32 n) { move_special(c, 0x05D3 + n, 0x05A1 + n, 0x05BF + n, 0x1FD7 + n); }

/* The rings that the Koopalings' wands shoot. */
static void draw_magic(Cpu *c, u32 n)
{
    u32 at, age = V(0x06D1 + n), x;
    Sprite *s;
    if (!time_stopped) {
        move_special_x(c, n);
        move_special_y(c, n);
    }
    at = find_sprites(c, n);
    s = sprite_at(at);
    x = special_x(n) - scroll_x;
    set_word(0xD8, x);
    scratch(0) = (u8)(n << 7);
    s[0].x = s[1].x = (u8)x;
    s[0].y = special_y_low(n) - V(0x0543);
    s[1].y = (u8)(s[0].y + 8);
    two_tiles(s, s + 1, age >= 0xE0 ? 0xBE : age >= 0xC0 ? 0xBA : 0xBC, ((frame << 5 & 0x80) | 0x22) ^ scratch(0));
    bits_of(at)[0] = bits_of(at)[1] = V(0xD9) & 1;
    c->A = V(0xD9) & 1;
    c->X = n;
    c->Y = at & 0xFF;
}

/* ---------------------------------------------------------------- tails and chains */

/* Where the object was on the screen in the last 32 frames; the latest is the first. */
#define TRAIL_X              0x1C20
#define TRAIL_Y              0x1C60
#define TRAIL_Y_HIGH         0x18000
#define trail_of(n)          (((V(0x0771 + (n)) & 1) << 7 | V(0x0771 + (n)) >> 2) >> 2)
#define scrolled_y           V(0x0780)          /* how far the screen went in this frame */
#define scrolled_x           V(0x0781)

static void record_trail(Cpu *c, u32 n)
{
    u32 first = trail_of(n), down = sign_16(scrolled_y), k, y;
    c->Y = (ROM(ObjCalcHOffscreen_Index)[kind(n)] & 0x70) >> 4;
    hide_columns(c, n, c->Y);
    y = (object_y_place(OBJECT(n)) - scroll_y + down) & 0xFFFF;
    set_word(0xDA, down);
    V(TRAIL_X + first) = (u8)(object_x(OBJECT(n)) - scroll_x_low + scrolled_x);
    V(TRAIL_Y + first) = (u8)y;
    V(TRAIL_Y_HIGH + first) = (u8)(y >> 8);
    for (k = first + 0x1F; k-- > first; ) {
        y = (split_word(TRAIL_Y + k, TRAIL_Y_HIGH + k) - down) & 0xFFFF;
        V(TRAIL_X + 1 + k) = (u8)(V(TRAIL_X + k) - scrolled_x);
        V(TRAIL_Y + 1 + k) = (u8)y;
        V(TRAIL_Y_HIGH + 1 + k) = (u8)(y >> 8);
    }
    c->A = y >> 8 | (y & 0xFF) << 8;
    c->X = 0xFF;
    c->Y = (first - 1) & 0xFF;
}

/* The pieces behind the object: one for every eight frames. */
static void draw_trail(Cpu *c, u32 n)
{
    enum { CHAIN = 0x4F, FIRE_SNAKE = 0x58, TAILS = 0x5A };
    const u8 *flames = ROM(ObjDrawWithTrail_SegmentLoop_OAMTable);
    u32 at = (first_sprite(n) + 0x10) & 0xFFFF, k = kind(n), when, look, tile;
    set_word(0xD8, at);
    scratch(3) = (u8)(trail_of(n) + 7);
    c->A = (at & 0xFF00) | V(0x1021 + n);
    c->X = n;
    if (!V(0x1021 + n)) return;
    for (scratch(0x0F) = V(0x1021 + n); scratch(0x0F); scratch(0x0F)--) {
        Sprite *s = sprite_at(at);
        when = scratch(3);
        scratch(0) = V(TRAIL_Y + when);
        scratch(1) = (u8)(V(TRAIL_X + when) + 4);
        set_word(0xDC, object_x_place(OBJECT(n)) + sign_16((u8)(scratch(1) - screen_x(n))) - scroll_x);
        V(0xDA) = V(TRAIL_Y + when);
        V(0xDB) = V(TRAIL_Y_HIGH + when);
        c->Y = when;
        if (word(0xDA) < OFF_SCREEN_Y) {
            c->Y = at & 0xFF;
            bits_of(at)[0] = bits_of(at)[1] = V(0xDD) & 1;
            s[0].y = scratch(0);
            s[1].y = (u8)(scratch(0) + 8);
            s[0].x = s[1].x = scratch(1);
            look = sprite_at(first_sprite(n))->look;
            if (k == FIRE_SNAKE) {
                u32 turn = (scratch(0x0F) * 2u + flicker) >> 2 & 3;
                tile = flames[turn];
                look = flames[4 + turn] | 0x20;
            } else if (k == CHAIN) {
                tile = 0x9A;
                look = 0x26;
            } else if (k < TAILS)
                tile = k < CHAIN ? 0x8A : 0x88;
            else
                tile = (scratch(0x0F) * 2u + flicker) & 8 ? 0xB4 : 0xB6;
            two_tiles(s, s + 1, tile, look);
            /* half of the pieces in each frame can hurt the player */
            if (k != CHAIN && !(V(0xDD) & 1) && (scratch(0x0F) + frame) & 1 && !V(0x0689 + n)) {
                c->A = 0;
                c->X = n;
                call_near(c, AT_SMB3_CheckPointTouchesPlayerAlt);
            }
        }
        scratch(3) = (u8)(scratch(3) + 8);
        at += 8;
        set_word(0xD8, at);
        c->A = at;
    }
    c->X = this_slot;
}

/* ---------------------------------------------------------------- two faint pictures behind a moving object */

/* Where it was, in two bytes each: X and Y, each low and high. */
#define TWO_AGO              0x1C53A
#define ONE_AGO              0x1C532
#define image_part(from, n, k) V((from) + 0x10 * (k) + (n))
#define image_time(n)        V(0x1C572 + (n))
#define image_turn(n)        V(0x1C57A + (n))
#define IS_BOO(k)            ((k) == 0x2F)

static void record_images(u32 n)
{
    u32 o = OBJECT(n);
    if (--image_time(n) < 0x80) return;
    for (u32 k = 0; k < 4; k++) image_part(TWO_AGO, n, k) = image_part(ONE_AGO, n, k);
    image_part(ONE_AGO, n, 0) = object_x(o);
    image_part(ONE_AGO, n, 1) = object_x_page(o);
    image_part(ONE_AGO, n, 2) = object_y(o);
    image_part(ONE_AGO, n, 3) = object_y_page(o);
    image_time(n) = IS_BOO(kind(n)) ? 5 : 4;
}

/* One sprite of 16 x 16 pixels. */
static void draw_image(Cpu *c, u32 at, u32 x, u32 y, u32 tile, u32 look)
{
    Sprite *s = sprite_at(at);
    x = (x - scroll_x) & 0xFFFF;
    y = (y - scroll_y) & 0xFFFF;
    scratch(0x0A) = (u8)tile;
    scratch(0x0B) = (u8)look;
    set_word(0x0C, x);
    set_word(0x0E, y);
    *s = (Sprite){(u8)x, (u8)(y >= OFF_SCREEN_Y ? OFF_SCREEN_Y : y), (u8)tile, (u8)look};
    c->A = *bits_of(at) = 2 | (x > 0xFF);
    c->CF = 0;
    c->Y = at >> 2 & 0xFF;
}

/* Tiles and looks: $00 and $02 for the object, $01 and $03 for the pictures behind it. */
static void draw_images(Cpu *c, u32 n, int behind)
{
    u32 at = first_sprite(n), t = image_time(n), from;
    if (behind && t != 1 && t != 3) {
        from = TWO_AGO + n;
        draw_image(c, at + 8, split_word(from, from + 0x10), split_word(from + 0x20, from + 0x30), scratch(1), scratch(3));
    }
    if (behind && t != 2 && t != 5) {
        from = ONE_AGO + n;
        draw_image(c, at + 4, split_word(from, from + 0x10), split_word(from + 0x20, from + 0x30), scratch(1), scratch(3));
    }
    draw_image(c, at, object_x_place(OBJECT(n)), object_y_place(OBJECT(n)), scratch(0), scratch(2));
}

static void draw_boo(Cpu *c, u32 n)
{
    u32 k;
    for (k = 0; k < 4; k++) sprite_at(first_sprite(n))[k].y = OFF_SCREEN_Y;
    scratch(2) = scratch(3) = (object_facing(n) ? MIRRORED : 0) | 0x2A;
    scratch(0) = 0xAC;
    if (state(n) == KILLED) scratch(2) = 0xAA;
    else if (picture(n)) {
        scratch(0) = 0xAE;
        scratch(1) = 0x84;
    }
    draw_images(c, n, state(n) != KILLED && picture(n));
}

static void draw_with_images(Cpu *c, u32 n)
{
    u32 k = kind(n), turns = image_turn(n);
    if (!turns) {
        record_images(n);
        turns = k == 0x51 || k == 0x5E || k == 0x5F || k == 0x60;
    }
    if (turns) image_turn(n) ^= 1;              /* these go on only in every second frame */
    if (IS_BOO(k)) { draw_boo(c, n); return; }
    scratch(0) = picture(n) ? 0x88 : 0x8A;
    scratch(1) = 0x8C;
    scratch(2) = (frame & 0x0E) | 0x20;         /* all colours in turn */
    scratch(3) = scratch(2) | (picture(n) ? 0 : 0xC0);
    draw_images(c, n, 1);
}

/* ================================================================ glue */

ROUTINE(SMB3_Obj9D_DrawSegments, RTS, 15500)
{
    scratch(0x0F) = 0;
    c->Y = V(0x4D + c->X);
    if (!c->Y) return DONE;
    draw_jet(c, c->X);
    return AT_SMB3_ObjInteractPlayerIf4D3;
}

ROUTINE(SMB3_ObjDrawWithAfterimages, RTL, 4000) { draw_with_images(c, c->X); return DONE; }
ROUTINE(SMB3_Obj2F_DrawOverlay, RTL, 2350) { draw_boo(c, c->X); return DONE; }
ROUTINE(SMB3_RotPlankDraw, RTS, 13250) { draw_plank(c, c->X); return DONE; }
ROUTINE(SMB3_WorldBossWrite24x16Sprites, RTS, 2350) { draw_boss(c, c->X); return DONE; }
/* A few callers have another data bank, and the original then takes places from a table that isn't one. */
#define TABLES (AT_SMB3_UpdateObjects_ObjOAMPosTable & 0xFF0000)

ROUTINE(SMB3_SpecObjAllocOAM, RTS, 900)
{
    if (c->DB != TABLES) return GENERATED;
    find_sprites(c, c->X);
    return DONE;
}

ROUTINE(SMB3_SpecObjAddXSpeed, RTS, 565) { move_special_x(c, c->X); return DONE; }
ROUTINE(SMB3_SpecObjAddYSpeed, RTS, 570) { move_special_y(c, c->X); return DONE; }
ROUTINE(SMB3_SpecObj_08, RTS, 4850)
{
    if (c->DB != TABLES) return GENERATED;
    draw_magic(c, c->X);
    return AT_SMB3_SpecObjCheckPlayer;
}
ROUTINE(SMB3_ObjRecordTrail, RTS, 21540) { record_trail(c, c->X); return AT_SMB3_ObjDrawWithTrail; }
ROUTINE(SMB3_ObjDrawWithTrail_Segments, RTS, 5300) { draw_trail(c, c->X); return DONE; }
