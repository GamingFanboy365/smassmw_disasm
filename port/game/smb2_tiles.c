/* Super Mario Bros. 2: which blocks of the level something touches. */
#include "smb2.h"

/* Vertical areas have pages of 15 rows, horizontal ones of 16 with the last one unused: a position
 * turns into page and row.  Returns the page.  (Above the area the row is lost: it becomes the page's number.) */
u32 smb2_page_and_row(u32 page, u32 *y)
{
    u32 row;
    scratch(15) = (u8)*y;
    if (page & 0x80) return *y = page;
    row = (page << 4 & 0xFF) + *y;
    if (row > 0xFF || row >= 0xF0) { row += 0x10; page++; }
    *y = row & 0xFF;
    return page;
}

/* The block at one of the points around a body; 0 outside of the area.  Leaves the block's place in
 * $E7 (within its page) and $01-$02 (address of the page), its position in $05 and $06, and
 * the page of the point in $02-$04. */
u32 smb2_tile_at(u32 body, u32 probe)
{
    int dx = (s8)TABLE(Tbl11_CB0E)[probe], dy = (s8)TABLE(Tbl11_CB56)[probe];
    u32 x = body_x(body) + (body_x_page(body) << 8) + dx, y = body_y(body) + (body_y_page(body) << 8) + dy;
    u32 high = horizontal_area;
    u32 column_page = high ? x >> 8 & 0xFF : 0, row_page = y >> 8 & 0xFF, row = y & 0xF0;
    u32 page, at, tile;
    const u8 *limits = rom_at(0x119BB6);

    scratch(5) = x & 0xF0;
    V(0xE5) = x >> 4 & 15;
    scratch(6) = (u8)row;
    scratch(3) = (u8)column_page;
    scratch(4) = (u8)row_page;
    row_page = smb2_page_and_row(row_page, &row);
    V(0xE6) = (u8)row;
    page = V(0xE9) = high ? column_page : row_page;
    if (column_page >= limits[1 + high] || row_page >= limits[high]) {
        scratch(1) = (u8)row_page;
        scratch(2) = (u8)column_page;
        return scratch(0) = 0;
    }
    V(0x070F) = scratch(13);
    V(0x0710) = scratch(14);
    V(0x0711) = scratch(15);
    V(0x02F5) = (u8)high;
    at = V(0xE7) = V(0xE6) + V(0xE5);
    scratch(1) = TABLE(PagePtrLo)[page];
    scratch(2) = (in_sub_area ? 0 : TABLE(AreaPageBase)[area]) + TABLE(PagePtrHi)[page];
    at += word(1) + ((TABLE(PagePtrBank)[page] & 1) << 16);
    tile = V(at);
    if (V(at + 0x7000)) tile = TABLE(TileAboveRemap)[tile];     /* a second map marks changed ones */
    return scratch(0) = (u8)tile;
}

/* The four quarters of the block numbers each have a first solid one, for each kind of question. */
int smb2_is_solid(u32 tile, u32 mode)
{
    left.y = TABLE(CompareTileSolid_Index)[mode] + (tile >> 6);
    left.carry = tile >= TABLE2(0xCDA8, 0xCE72)[left.y];
    return (int)left.carry;
}

/* ---------------------------------------------------------------- objects and blocks */

u32 smb2_clear_touches(u32 body)
{
    scratch(13) = body_touches(body);
    body_touches(body) &= 0xF0;
    return TABLE(Tbl11_CAFD)[object_probes(body - 1)];
}

/* Looks at one point; k counts the four directions.  Returns the block. */
static u32 touch_point(u32 body, u32 probe, u32 k)
{
    u32 tile = smb2_tile_at(body, probe);
    if (smb2_is_solid(tile, TABLE(PlayerPhysics_AB31)[k])) {
        body_touches(body) |= TABLE(PlayerPhysics_AB39)[k];
        left.y = k;
    }
    return tile;
}

/* One point in the direction an object goes, up or down and then sideways.  `kind`: 0, or 4 for other
 * questions about the blocks.  $0D: what it touched before, $0E: the block below, $0B: speed of a conveyor belt.
 * Returns what it touches now if the last block is solid, or else that block. */
u32 smb2_object_touches_level(u32 n, u32 kind)
{
    u32 b = n + 1, probe, tile;

    scratch(11) = scratch(14) = 0;
    probe = smb2_clear_touches(b);
    if (body_y_speed(b) & 0x80) {
        touch_point(b, probe, kind);
    } else {
        u32 type = object_type(n), belt;
        tile = touch_point(b, probe + 1, kind + 1);
        if (type != 0x18 && type != 0x19 && (u8)(tile - 0x92) < 2) {    /* quicksand */
            body_y_speed(b) = (u8)((tile - 0x92) * 2 + 1);
            body_state(b) = WOBBLES;
            object_timer(n) = 0xFF;
        }
        scratch(14) = (u8)tile;
        belt = (u8)(tile - 0x60);
        if (belt < 2 && !object_waits(n)) {
            if (type < 0x32) {                              /* walks on a conveyor belt */
                u32 speed = body_x_speed(b);
                if (speed && !((belt ^ object_facing(n)) & 1)) object_step(n) -= 2;
                object_step(n)++;
            } else if (body_y_speed(b) < 3 && !(scratch(13) & 3)) {
                scratch(11) = body_x_speed(b) = TABLE(ObjectTileCollision_PlayerXSpeedTable)[belt];
            }
        }
    }
    probe += 2, kind += 2;
    if (!((body_x_speed(b) + body_x_push(b)) & 0x80)) probe++, kind++;  /* goes right */
    tile = touch_point(b, probe, kind);
    scratch(7) = (u8)(kind + 1);
    scratch(8) = (u8)(probe + 1);
    return left.carry ? body_touches(b) : tile;
}

/* ================================================================ glue */

ROUTINE(SMB2_GetTileAtOffset, RTL, 3000)
{
    smb2_tile_at(c->X, c->Y);
    set_a(c, c->X); set_nz(c, c->X);
    return DONE;
}

ROUTINE(SMB2_CompareTileSolid, RTL, 230)
{
    u32 tile = reg_a(c);
    smb2_is_solid(tile, c->Y);
    c->Y = left.y;
    c->CF = left.carry;
    return DONE;
}

ROUTINE(SMB2_ObjectTileCollision, RTS, 8400)
{
    set_a(c, smb2_object_touches_level(c->X, 0));
    c->Y = left.y;
    c->CF = left.carry;
    return DONE;
}

ROUTINE(SMB2_ObjectTileCollision_Probe4, RTS, 8400)
{
    set_a(c, smb2_object_touches_level(c->X, 4));
    c->Y = left.y;
    c->CF = left.carry;
    return DONE;
}

ROUTINE(SMB2_ClearObjectWallBits, RTS, 230)
{
    c->X++;
    set_a(c, smb2_clear_touches(c->X));
    return DONE;
}
