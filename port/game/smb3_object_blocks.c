/* Super Mario Bros. 3: the objects move and touch the level. */
#include "smb3_objects.h"

#define at_point_y           V(0x1F79)
#define at_point_y_page      V(0x1F78)
#define at_point_x           V(0x1F7B)
#define at_point_x_page      V(0x1F7A)
#define slope_push           V(0x07B5)          /* added to the speed on slopes */
#define floor_block          V(0x064B)
#define wall_block           V(0x064C)
#define floor_quarter        V(0x064E)
#define wall_quarter         V(0x064F)

/* ---------------------------------------------------------------- moving */

/* One coordinate by its speed.  Returns how many whole pixels it was, as the original has it in A; also in $074D. */
static u32 move(Cpu *c, u32 o)
{
    u32 speed = object_x_speed(o), part = object_x_part(o) + (speed << 4 & 0xF0);
    u32 whole = (u8)((s8)speed >> 4), carry = part >> 8;
    object_x_part(o) = (u8)part;
    move_object_x(o, (u32)(s8)whole + carry);
    c->Y = speed < 0x80 ? 0 : 0xFF;
    c->CF = whole + carry > 0xFF;
    V(0x074D) = (u8)(whole + carry);
    set_a(c, whole + carry);
    return whole + carry;
}

static void move_x(Cpu *c, u32 n)
{
    move(c, OBJECT(n));
    c->Y = vertical_level;
    if (!vertical_level) return;
    c->Y = kind(0);                             /* the original looks at slot 0 here, and does not use it */
    if (!(ROM(ObjReadCollisionTiles_Table)[n] & 8)) object_x_page(OBJECT(n)) = 0;
}

static void move_y(Cpu *c, u32 n)
{
    move(c, OBJECT(n) + 0x12);
    c->X = this_slot;
}

/* ---------------------------------------------------------------- blocks */

static u32 no_block(Cpu *c)
{
    V(0xB3) = 0;
    set_a(c, 0);
    return 0;
}

/* The block at a point of object n; `point` is a place in a table of offsets: down, right. */
u32 object_block(Cpu *c, u32 n, u32 point)
{
    const u8 *offset = ROM(GetTileAtObjOffset_Table) + point;
    u32 y, x, page, screen, at, block;

    c->Y = point;
    if (vertical_level) {
        c->X = n;
        call_far(c, AT_SMB3_GetTileAtObjOffset);
        return V(0xB3);
    }
    y = object_y(OBJECT(n)) + offset[0];
    if (split_level && (u8)(y - V(0x0543)) >= 0xA0) {
        at_point_y = (u8)(y - V(0x0543) - 0x10) & 0xF0;
        touches(n) |= 0x80;
        page = 1;
        x = 0;
    } else {
        at_point_y = y & 0xF0;
        page = object_y_page(OBJECT(n)) + (y >> 8);
        x = page >> 8;                          /* a carry that is left over */
        page &= 0xFF;
    }
    at_point_y_page = (u8)page;
    if (page > 1 || (page == 1 && at_point_y >= 0xB0)) return no_block(c);
    x += object_x_place(OBJECT(n)) + offset[1];
    scratch(2) = (u8)page;
    at_point_x = (u8)x;
    at_point_x_page = (u8)(x >> 8);
    if (at_point_x_page >= 16) return no_block(c);
    screen = 2 * at_point_x_page;
    scratch(0) = ROM(BuildScrollColumn_Temp0DTable)[screen];
    scratch(1) = (u8)(ROM(GetTileAtObjOffset_Temp01Table)[screen] + page);
    V(0xD8) = ROM(GetLevelTileAt_D8Table)[screen];
    V(0xD9) = (u8)(ROM(GetLevelTileAt_D9Table)[screen] + page);
    scratch(2) = V(0xDA) = 0x7E;
    at = c->Y = at_point_x >> 4 | at_point_y;
    block = wram[word(0) + at];
    if (wram[word(0xD8) + at]) {
        c->Y = block;
        V(0xDB) = ROM(GetLevelTileAt_DBTable)[(u8)(2 * tileset)];
        V(0xDC) = ROM(GetLevelTileVertical_DCTable)[(u8)(2 * tileset)];
        block = in_rom(0x210000 | word(0xDB))[block];
    }
    if (!switch_time) c->Y = 0;
    else {
        for (c->Y = 3; c->Y < 0x80 && block != ROM(ApplyPSwitchTileSwap_Limit)[c->Y]; c->Y = (c->Y - 1) & 0xFF) ;
        block = swap_coins_and_blocks(block);
    }
    V(0xB3) = (u8)block;
    set_a(c, block);
    return block;
}

/* Looks at the blocks behind the object (is it in water?), below or above it, and in front. */
static void look_around(Cpu *c, u32 n)
{
    enum { BEHIND = 0x6C, IN_FRONT_OF_FLAT = 0x68, CHEEP_IN_WATERFALL = 0x64 };
    u32 block = object_block(c, n, BEHIND), quarter = block >> 6, point, shape;

    scratch(0) = (u8)quarter;
    if (kind(n) == CHEEP_IN_WATERFALL && V(0xB3) == 0xF0) V(0xB3) = 0x80;
    block = V(0xB3);
    if (block < first_floor(quarter)) {
        u32 water = block != 0xD7 && block != 0xE0 && block != 0xE1
            && ROM(ClassifyTileForWater_Table)[(u8)((blocks_kind << 2) + quarter)] < block;
        if (water != in_water(n) && V(0x1FE1 + n) < first_floor(V(0x1FE1 + n) >> 6)) {
            c->X = n;
            c->Y = V(0x1FE1 + n) >> 6;
            call_far(c, AT_SMB3_SpawnWaterSplash);
        }
        in_water(n) = (u8)water;
    }
    V(0x1FE1 + n) = V(0xB3);

    point = (ROM(ObjReadCollisionTiles_Table)[kind(n)] & 0xF0) >> 1;
    block = object_block(c, n, object_y_speed(OBJECT(n)) < 0x80 ? point : point + 2);
    V(0x1F76) = floor_block = (u8)block;
    if (blocks_kind == 2 && (V(0xB3) == 0x49 || V(0xB3) == 0x4A)) {     /* quicksand */
        V(0x06EB + n)++;
        state(n) = KILLED;
    }
    quarter = floor_quarter = block >> 6;
    scratch(0x0F) = at_point_x;
    if (V(0x0563) && V(0xB3) >= first_floor(quarter)) {
        scratch(2) = ROM(GetLevelTileAt_Temp02Table)[2 * quarter];
        scratch(3) = ROM(GetLevelTileAt_Temp03Table)[2 * quarter];
        shape = in_rom(0x210000 | word(2))[V(0xB3) - first_floor(quarter)];
        near_slope(0) = (u8)shape;
    }

    V(0x1F77) = 0;
    point = point == 8 && V(0x0563) && V(0x1CEF) & 4 ? IN_FRONT_OF_FLAT : point + 4;
    if (object_x_speed(OBJECT(n)) < 0x80) point += 2;
    block = object_block(c, n, point);
    V(0x1F77) = wall_block = (u8)block;
    wall_quarter = block >> 6;
    c->X = n;
}

/* `near`: how far the object may be in the floor. */
static u32 touch_blocks(Cpu *c, u32 n, u32 near)
{
    if (n == 5 && V(0x1A4F + n)) V(0x1A4F + n)--;
    V(0x1CEF) = touches(n);
    touches(n) = V(0x06B3) = slope_push = 0;
    look_around(c, n);
    scratch(0) = (u8)near;
    if (wall_block >= first_solid(wall_quarter)) touches(n) |= object_x_speed(OBJECT(n)) < 0x80 ? 1 : 2;
    c->Y = floor_quarter;
    if (object_y_speed(OBJECT(n)) >= 0x80) {
        if (floor_block >= (V(0x0563) ? first_floor(floor_quarter) : first_solid(floor_quarter))) touches(n) |= 8;
        return DONE;
    }
    set_a(c, floor_block);
    if (floor_block < first_floor(floor_quarter)) {
        if (!V(0x0563)) return DONE;
        return AT_SMB3_ObjTileCollApplySlopeYOffset;
    }
    c->Y = V(0x0563);
    if (V(0x0563)) return AT_SMB3_ObjTileCollision_Test;
    if (split_level || (object_y(OBJECT(n)) & 15) < near) touches(n) |= 4;
    return DONE;
}

/* ---------------------------------------------------------------- falling */

static void move_and_fall(Cpu *c, u32 n)
{
#ifdef AT_SMB3_ObjMoveWithGravity_ObjYSpeedTable
    const u8 *speeds = ROM(ObjMoveWithGravity_ObjYSpeedTable);
#else
    const u8 *speeds = ROM(ObjHeldFollowPlayer_ObjXSpeedTable_2) + 1;
#endif
    u32 o = OBJECT(n), speed = object_x_speed(o), v;
    if (in_water(n) && state(n) != NORMAL) object_x_speed(o) = (u8)((s8)speed >> 1);
    move_x(c, n);
    object_x_speed(o) = (u8)speed;
    move_y(c, n);
    call_far(c, AT_SMB3_ObjTileCollision4);
    c->Y = in_water(n);
    v = object_y_speed(o);
    if (v >= 0x80 && c->Y && v < 0xE8) v = 0xE8;
    v += speeds[2 + c->Y];
    c->CF = v > 0xFF;
    v &= 0xFF;
    if (v < 0x80) {
        c->CF = v >= speeds[c->Y];
        if (c->CF) v = speeds[c->Y];
    }
    object_y_speed(o) = (u8)v;
    set_a(c, v);
}

/* ================================================================ glue */

ROUTINE(SMB3_ObjAddXSpeed, RTS, 696) { move(c, OBJECT(c->X)); return DONE; }
ROUTINE(SMB3_ObjMoveX, RTL, 852) { move_x(c, c->X); return DONE; }
ROUTINE(SMB3_ObjMoveY, RTL, 856) { move_y(c, c->X); return DONE; }
ROUTINE(SMB3_ObjMoveWithGravity, RTL, 2362) { move_and_fall(c, c->X); return DONE; }

ROUTINE(SMB3_GetTileAtObjOffset, RTL, 1685)
{
    if (vertical_level) return GENERATED;
    object_block(c, c->X, c->Y);
    return DONE;
}

ROUTINE(SMB3_ObjReadCollisionTiles, RTL, 7057) { look_around(c, c->X); return DONE; }
ROUTINE(SMB3_ObjTileCollision4, RTL, 8033) { return touch_blocks(c, c->X, 4); }
ROUTINE(SMB3_ObjTileCollisionFF, RTL, 7540) { return touch_blocks(c, c->X, 0xFF); }
