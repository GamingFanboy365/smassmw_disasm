/* Super Mario Bros. 3: the world map: what walks about on it, and the player's own sprites. */
#include "smb3.h"

/* The fourteen things on a map.  Number 1 is the airship or the like, 0 is a counter only. */
enum { MAP_OBJECTS = 14, HAMMERS_FROM = 2, HELP_BUBBLE = 1, LAST_WALKER = 16 };
#define map_kind(n)          V(0x1F17 + (n))
#define map_y(n)             V(0x0500 + (n))    /* where it is drawn */
#define map_x(n)             V(0x050F + (n))
#define map_page(n)          V(0x051E + (n))
#define map_looks_left(n)    V(0x052D + (n))
#define map_steps(n)         V(0x053C + (n))    /* still to go; that of number 0 counts the time for swaying */
#define map_visible(n)       V(0x0587 + (n))
#define map_home_y(n)        V(0x1EED + (n))    /* the place that it belongs to */
#define map_home_x(n)        V(0x1EFB + (n))
#define map_home_page(n)     V(0x1F09 + (n))
#define map_player_y(p)      V(0x0043 + (p))
#define map_player_page(p)   V(0x0045 + (p))
#define map_player_x(p)      V(0x0047 + (p))
#define map_phase            V(0x0729)
enum { THEY_WALK = 0x0B, PLAYER_MOVES = 0x0D, MEETING = 0x0F };
#define map_frozen           V(0x1F55)          /* by the music box */
#define map_scrolling        V(0x0710)
#define map_n                V(0x000C)
#define DRAWN_IN(k)          ((k) >= 9 && (k) < 13)

/* ---------------------------------------------------------------- walking */

static void sway(Cpu *c, u32 n)
{
    const u8 *offsets = ROM(MapObjMove_03_050FTable) + 0x0C;
    u32 odd = n & 1, x;
    if (map_frozen && !DRAWN_IN(map_kind(n))) return;
    map_looks_left(n) = (map_steps(0) >> 4 & 1) ^ odd;
    scratch(0x0F) = (u8)(odd << 4);
    c->Y = (map_steps(0) & 0x1F) ^ odd << 4;
    x = map_home_x(n) + offsets[c->Y];
    map_x(n) = (u8)x;
    map_page(n) += (u8)(offsets[0x20 + c->Y] + (x >> 8));
}

static void move_map_objects(Cpu *c)
{
    if (V(0x396D)) return;
    if (map_phase == THEY_WALK && !V(0x0596)) {
        for (u32 n = MAP_OBJECTS - 1; n >= HAMMERS_FROM; n--)
            if (map_kind(n)) map_steps(n) = ROM(MoveMapObjects_053CTable)[map_kind(n)];
        V(0x0596)++;
    }
    for (u32 n = MAP_OBJECTS; n--;) {
        u32 column, routine;
        map_n = (u8)n;
        if (!map_kind(n)) continue;
        column = scratch(1) = (u8)(map_home_page(n) << 4 | map_home_x(n) >> 4);
        map_visible(n) = c->Y = (u8)(V(0x0023) - 2) >= column && V(0x0024) < column;
        if (map_kind(n) < LAST_WALKER) {
            c->Y = map_phase;
            if (map_phase == THEY_WALK && !(c->Y = map_steps(n))) continue;
        }
        routine = jump_through(c, AT_SMB3_MoveMapObject_Ptrs, map_kind(n));
        c->X = n;
        if (routine == AT_SMB3_MapObjMove_03 && map_phase == PLAYER_MOVES) sway(c, n);
        else if (routine != AT_SMB3_MapObjMove_00) call_near(c, routine);
    }
    map_n = 0xFF;
}

/* ---------------------------------------------------------------- drawing */

/* Does the player whose turn it is stand where thing n is? */
static int meets_player(u32 n)
{
    u32 k = map_kind(n), p = current_player;
    if (map_frozen && k != 2 && !(k >= 9 && k < 16)) return 0;
    return !V(0x0417) && !map_scrolling && map_phase == PLAYER_MOVES && map_home_y(n) == map_player_y(p)
        && map_home_page(n) == map_player_page(p) && map_home_x(n) == map_player_x(p);
}

/* Returns 1 when the player meets it: then a battle begins and nothing more is drawn. */
static int draw_map_object(Cpu *c, u32 n)
{
    u32 k = map_kind(n), blink = 8, picture = 3 * k;
    Sprite *s = sprite_at(0x98 + scratch(5));

    if (n && n == V(0x00A5)) return 0;
    jump_through(c, AT_SMB3_DrawMapObject_Ptrs, k);
    if (!k) return 0;
    s->y = map_y(n) + (k == LAST_WALKER && map_y(n) != OFF_SCREEN_Y ? 7 : 0);
    s->x = map_x(n) - scroll_x_low;
    if (k == HELP_BUBBLE) blink = 0x30;
    else if (k < LAST_WALKER && map_phase == THEY_WALK && map_steps(n)) blink = 4;
    scratch(7) = (u8)k;
    scratch(8) = (u8)blink;
    if (k < 3 || (k >= 13 && k <= 16) || !map_frozen) picture += frame & blink ? 2 : 1;
    s->tile = ROM(DrawMapObjectSprite_SetFrameMask_OAMTable)[picture - 4];
    s->look = ROM(DrawMapObjectSprite_SetFrameMask_OAMTable_2)[picture];
    V(SPRITE_SIZES + 0x26 + (scratch(5) >> 2)) = 2;
    c->X = n;
    c->Y = scratch(5);
    if (k == HELP_BUBBLE || k >= LAST_WALKER) return 0;
    if (k != 7 && !DRAWN_IN(k) && !map_looks_left(n)) s->look ^= MIRRORED;
    c->Y = n;
    if (!meets_player(n)) return 0;
    V(0x073F + current_player) = V(0x0728) = 0;
    V(0x1E) = (u8)k;
    if (k == 9 || k == 10) V(0x396D)++;
    V(0x3963) = V(0x3956 + n);
    map_phase = MEETING;
    c->X = current_player;
    return 1;
}

static void update_map_objects(Cpu *c)
{
    enum { PLACES = 11 };                       /* for sprites: they take turns */
    move_map_objects(c);
    if (++V(0x1F25) >= PLACES) V(0x1F25) = 0;
    for (u32 n = MAP_OBJECTS; n--;) {
        u32 place = n - 1 + V(0x1F25);
        map_n = (u8)n;
        c->Y = n ? n - 1 : 0;
        if (place >= PLACES) place -= PLACES;
        scratch(5) = n ? ROM(UpdateMapObjects_Temp05Table)[place] : 0;
        c->X = n;
        if (map_visible(n) && draw_map_object(c, n)) break;
        if (!n) map_n = 0xFF;
    }
    if (map_phase == PLAYER_MOVES && !(frame & 3)) map_steps(0)++;
}

/* ---------------------------------------------------------------- the player */

/* When the player comes near the edge, the map scrolls by half a screen. */
static void scroll_map(void)
{
    u32 p = current_player, way;
    if (map_phase != 2 && (V(0x073F + p) || V(0x0059))) return;
    if (map_scrolling || world == 7 || world == 4) return;
    if (sprite_at(0x84)->x >= 0xD0) {
        if (V(0x0023) == ROM(DrawMapPlayer_Near_23Limit)[world]) return;
        way = 0;
    } else {
        if (!V(0x0024) || sprite_at(0x84)->x >= 0x21) return;
        way = 1;
    }
    scroll_way = (u8)way;
    map_scrolling = 0x80;
    V(0x0417) = 4;
}

/* Two sprites, 16 by 16: number 34 is the player, 33 what is above. */
static void draw_map_player(Cpu *c)
{
    const u8 *p2_tiles = ROM(DrawMapPlayer_Near_OAMTable_3), *looks = ROM(DrawMapPlayer_Near_OAMTable_4);
    const u8 *tiles = ROM(DrawMapPlayer_Near_OAMTable);
    Sprite *above = sprite_at(0x84), *body = above + 1;
    u32 p = current_player, k = 2 * V(0x0429) + (frame & 8 ? 0x12 : 0);

    if (map_player_y(p) != OFF_SCREEN_Y) { body->y = map_player_y(p); above->y = body->y - 16; }
    above->x = body->x = map_player_x(p) - scroll_x_low;
    if (p) tiles = p2_tiles;
    above->tile = tiles[k];
    body->tile = tiles[k + 1];
    above->look = looks[k] | (p ? 1 : 0);
    body->look = looks[k + 1] | (p ? 1 : 0);
    if (V(0x0428)) {
        if (--V(0x02C6) >= 0x80) { V(0x02C6) = 3; V(0x02C7)++; }
        call_far(c, AT_SMB3_LoadSpritePalette02C7);
    }
    V(SPRITE_SIZES + 0x21) = V(SPRITE_SIZES + 0x22) = 2;
    if (above->tile == 0x26) above->y = OFF_SCREEN_Y;
    if (V(0x005A + p)) {
        u32 turn = (--V(0x0064) & 6) >> 1;
        body->tile = ROM(DrawMapPlayer_Near_OAMTable_10)[turn];
        body->look = ROM(DrawMapPlayer_Near_OAMTable_11)[turn];
    } else if ((map_phase >= 6 && map_phase < PLAYER_MOVES) || map_phase == MEETING) {
        body->tile = ROM(DrawMapPlayer_Near_OAMTable_6)[p];
        body->look = ROM(DrawMapPlayer_Near_OAMTable_8)[p];
        above->y = OFF_SCREEN_Y;
    }
    scroll_map();

    /* The other player waits on the map. */
    p ^= 1;
    if (V(0x072B) != 1 && world != 8 && lives(p) < 0x80) {
        u32 x = map_player_x(p) | (u32)map_player_page(p) << 8;
        Sprite *other = sprite_at(0x94);
        x = (x - (scroll_x_low | (u32)scroll_page << 8)) & 0xFFFF;
        if (x && x < 0x100) {
            other->y = map_player_y(p);
            other->tile = ROM(DrawMapPlayer_Near_OAMTable_6)[p];
            other->look = ROM(DrawMapPlayer_Near_OAMTable_8)[p];
            other->x = (u8)(x - 4);
            V(SPRITE_SIZES + 0x25) = 2;
        }
    }
    call_far(c, AT_SMB3_UpdateMapObjects);
    if (world == 8) call_near(c, AT_SMB3_MapLoadSprites0898);
}

/* ================================================================ glue */

ROUTINE(SMB3_MoveMapObjects, RTS, 5479) { move_map_objects(c); return DONE; }
ROUTINE(SMB3_UpdateMapObjects, RTL, 15436) { update_map_objects(c); return DONE; }

ROUTINE(SMB3_DrawMapPlayer_Near, RTS, 2054)
{
    if (!map_phase) return GENERATED;           /* while the map appears */
    draw_map_player(c);
    return DONE;
}
