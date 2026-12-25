/* Super Mario Bros. 3: what a level does each frame besides the player and the objects.  Most of it is
 * lists that are nearly always empty: this file looks through them, and the generated code moves what is there. */
#include "smb3_objects.h"

#define slot                 V(0x009B)
#define busy                 V(0x058C)          /* special movements: see PlayerPreUpdate */
#define palette_flash        V(0x1CFB)

/* Calls `routine` for each entry that is not 0, the last one first. */
static void run_slots(Cpu *c, u32 list, u32 count, u32 routine)
{
    while (count--) {
        if (!wram[list + count]) continue;
        slot = (u8)count;
        c->X = count;
        call_near(c, routine);
    }
    slot = 0;
}

/* Fireballs, coins, dust, bubbles of the enemies ... */
static void special_objects(Cpu *c)
{
    for (u32 n = 10; n--;) {
        u32 rest;
        if (!V(0x1FC8 + n)) continue;
        slot = (u8)n;
        c->X = n;
        rest = c->DB == TABLES ? update_special(c, n) : AT_SMB3_UpdateSpecialObject;
        if (rest) call_near(c, rest);
    }
    slot = 0;
}

/* ---------------------------------------------------------------- a bubble of air */

static void pop(u32 n) { V(0x1F7C + n) = 0; }

/* Rises until it leaves the water. */
static void air_bubble(Cpu *c, u32 n)
{
    enum { WATERFALL = 0xE0, TILE = 0xC6, LOOK = 0x23, NO_ROOM = 0x80 };
    const u8 *sway = ROM(UpdateAirBubble_CheckWater_Temp00Table), *places = ROM(UpdateAirBubble_CheckWater_Table);
    u32 y, x, page, at, block, quarter, left;
    Sprite *s;

    if (vertical_level) { c->X = n; call_near(c, AT_SMB3_UpdateAirBubble); return; }
    if (!time_stopped) {
        V(0x1F7C + n) = (u8)(V(0x1F7C + n) + 1) | 0x80;
        if (V(0x1F7C + n) & 0x30) set_split_word(0x1F84 + n, 0x1F80 + n, split_word(0x1F84 + n, 0x1F80 + n) - 1);
    }
    y = split_word(0x1F84 + n, 0x1F80 + n);
    scratch(4) = V(0x1F8C + n);
    page = (u8)(2 * V(0x1F88 + n));
    scratch(0) = V(0xD8) = ROM(BuildScrollColumn_Temp0DTable)[page];
    scratch(1) = (u8)(((y + 2) >> 8 & 1) + ROM(GetTileAtObjOffset_Temp01Table)[page]);
    V(0xD9) = (u8)(scratch(1) + (SECOND_MAP >> 8));
    scratch(2) = V(0xDA) = 0x7E;
    at = ((y + 2) & 0xF0) | scratch(4) >> 4;
    block = wram[word(0) + at];
    if (wram[word(0xD8) + at]) {
        V(0xD8) = ROM(GetLevelTileAt_DBTable)[(u8)(2 * tileset)];
        V(0xD9) = ROM(GetLevelTileVertical_DCTable)[(u8)(2 * tileset)];
        block = in_rom(0x210000 | word(0xD8))[block];
    }
    c->Y = scratch(0) = (u8)(quarter = block >> 6);
    scratch(1) = (u8)block;
    if (block < first_floor(quarter)) c->Y = (u8)((blocks_kind << 2) + quarter);
    if (block >= first_floor(quarter) || block == WATERFALL || block == WATERFALL + 1
        || ROM(ClassifyTileForWater_Table)[(u8)((blocks_kind << 2) + quarter)] >= block) { pop(n); return; }

    left = sway[V(0x0565) >> 2 & 3];
    set_word(0, (u32)(s8)left);
    c->Y = (frame & 3) + slot + (left >= 0x80);
    at = places[c->Y];
    if (at >= NO_ROOM) return;
    c->Y = at;
    s = sprite_at(at);
    if (s[0].y != OFF_SCREEN_Y) return;
    set_word(0xD8, split_word(0x0543, 0x0542));
    y = (y - word(0xD8)) & 0xFFFF;
    if (y >= 0xC8) { pop(n); return; }
    s[0].y = s[1].y = (u8)y;
    x = split_word(0x1F8C + n, 0x1F88 + n) + word(0) - scroll_x;
    set_word(0xD8, x);
    if ((x & 0xFF) >= 0xF8) { pop(n); return; }
    s[0] = (Sprite){(u8)x, (u8)y, TILE, LOOK};
    s[1] = (Sprite){(u8)x, (u8)y, TILE + 1, LOOK};
    V(SPRITE_SIZES + (at >> 2)) = V(SPRITE_SIZES + (at >> 2) + 1) = x >> 8 & 1;
    c->Y = at >> 2;
}

static void air_bubbles(Cpu *c)
{
    for (u32 n = 4; n--;)
        if (V(0x1F7C + n)) { slot = (u8)n; air_bubble(c, n); }
    slot = 0;
}

/* ---------------------------------------------------------------- the block at the player's feet */

static void special_blocks(Cpu *c)
{
    enum { TRAMPOLINE_CLOUD = 0xF3, DEADLY = 0x94, FALLS_AFTER_A_WHILE = 0x5B };
    u32 y, x, page, map, second, at, block;

    if (player_state) return;
    if (vertical_level) { call_near(c, AT_SMB3_CheckPlayerSpecialTilesVert); return; }
    y = object_y_place(0) + 32;
    x = object_x_place(0) + 8;
    scratch(4) = y & 0xF0;
    scratch(2) = y >> 8 & 1;
    scratch(3) = x & 0xF0;
    page = scratch(5) = (u8)(x >> 8);
    if (page >= 16) return;
    map = ROM(BuildScrollColumn_Temp0DTable)[2 * page]
        | (u32)(u8)(ROM(GetTileAtObjOffset_Temp01Table)[2 * page] + scratch(2)) << 8;
    second = (map + SECOND_MAP) & 0xFFFF;
    set_word(0x2E, map);
    set_word(0xD8, second);
    V(0x30) = V(0xDA) = 0x7E;
    at = (x >> 4 & 15) | (y & 0xF0);
    block = wram[map + at];
    if (wram[second + at]) {
        V(0xDB) = ROM(GetLevelTileAt_DBTable)[(u8)(2 * tileset)];
        V(0xDC) = ROM(GetLevelTileVertical_DCTable)[(u8)(2 * tileset)];
        block = in_rom(0x210000 | word(0xDB))[block];
    }
    if (block == TRAMPOLINE_CLOUD) player_y_speed = 0xD0;
    else if (block == DEADLY && (tileset == 11 || tileset == 2)) call_near(c, AT_SMB3_PlayerSpecialTileKill);
    else if (block == FALLS_AFTER_A_WHILE) call_near(c, AT_SMB3_PlayerTile5BSpawnObj54);
}

/* ---------------------------------------------------------------- the player */

static void water_around_player(Cpu *c)
{
    if (flying_time == 0xFF) V(0x05F4) = 0;
    c->Y = time_stopped;                        /* a jump through a table saves Y in $03 later on */
    if (time_stopped || !swimming) return;
    if (swimming == 1) c->Y = buttons_held & (A_BUTTON | LEFT | RIGHT) ? 0x3F : 0x7F;
    if (swimming == 1 && frame & c->Y)
        V(0x05F4) = 0;                          /* no bubble this time */
    else
        call_near(c, AT_SMB3_UpdatePlayer0575Effect);
}

/* Dust under the feet. */
static void dust(Cpu *c)
{
    const u8 *turning = ROM(PlayerAnim_WalkOrSkidFrame_PlayerFrameTable);
    if (player_picture != turning[0] && player_picture != turning[1] && !V(0x1C522) && !V(0x1C523)) {
        V(0xD8) = 0;
        c->CF = player_picture >= turning[1];
    } else
        call_near(c, AT_SMB3_UpdatePlayerPoseSprites);
}

/* Some pictures behind the level have colours that move. */
static void move_colours(Cpu *c)
{
    switch (V(0x0350)) {
    case 0x06: case 0x14: case 0x16: case 0x17: case 0x1C: case 0x1D: case 0x1E: case 0x1F:
        call_far(c, AT_SMB3_AnimateLevelBGPalette);
    }
}

static u32 update_effects(Cpu *c)
{
    if (palette_flash) call_near(c, AT_SMB3_UpdatePaletteFlash1CFB);
    special_blocks(c);
    run_slots(c, 0x1F9C, 2, AT_SMB3_UpdateBlockEffect);
    water_around_player(c);
    air_bubbles(c);
    if (V(0x1F90) || V(0x1F91) || V(0x1F92)) call_near(c, AT_SMB3_UpdateWaterSplashes);
    run_slots(c, 0x1FB4, 4, AT_SMB3_UpdateBlockCoin);
    V(0x06B6) = 0;
    special_objects(c);
    if (!time_stopped && !V(0x3973)) run_slots(c, 0x1A15, 8, AT_SMB3_UpdateSpawner);
    run_slots(c, 0x1CE1, 2, AT_SMB3_UpdatePlayerProjectile);
    move_colours(c);
    c->CF = power_up >= FIRE;
    if ((power_up == HAMMER || power_up == FIRE) && buttons_new & B_BUTTON
        && !(V(0x0556) | crouching | V(0x0557) | busy | time_stopped))
        call_near(c, AT_SMB3_SpawnPlayerProjectile);
    if (V(0x1A46)) return AT_SMB3_UpdateLevelEffects_Dec1A46;   /* a sprite of its own; also does the dust */
    if (!V(0x0556)) dust(c);
    return DONE;
}

/* ---------------------------------------------------------------- blocks that change */

static void change_block(Cpu *c)
{
    u32 page = V(0x052A), row = V(0x052B), map;
    if (vertical_level) {
        if (page < 0x80) {                      /* a screen has only 15 rows */
            row += ROM(SubRowWrap_Table)[page];
            if (row >= 0xF0) { row = (u8)(row + 16); page++; }
        }
        V(0x052A) = (u8)(c->Y = page);
        V(0x052B) = (u8)row;
        map = ROM(SetTilePtrFromColumn_2ETable)[page] | (u32)ROM(SetTilePtrFromColumn_2FTable)[page] << 8;
        scratch(6) = 0;
    } else {
        u32 screen = (u8)(V(0x0528) * 2);
        map = ROM(BuildScrollColumn_Temp0DTable)[screen]
            | (u32)(u8)(ROM(GetTileAtObjOffset_Temp01Table)[screen] + (page != 0)) << 8;
        scratch(6) = page || row >= 0xF0;
    }
    set_word(0x2E, map);
    scratch(5) = row & 0xF0;
    scratch(4) = (row & 0xF0) | V(0x0529) >> 4;
    if (!map_event) return;
    set_a(c, map_event);
    call_near(c, AT_SMB3_RunBlockChangeHandler);
}

/* ---------------------------------------------------------------- points */

static void score_popups(Cpu *c)
{
    if (V(0x05F4) >= 8) V(0x05F4) = 8;
    for (int n = 4; n >= 0; n--) {
        u32 kind = V(0x079F + n) & 0x7F;
        if (!kind) continue;
        if (kind >= 13) { kind = 13; V(0x079F + n) = (V(0x079F + n) & 0x80) | 13; }
        slot = (u8)n;
        c->X = (u32)n;
        scratch(0) = (u8)kind;
        call_near(c, AT_SMB3_UpdateScorePopup);
    }
    slot = 0;
}

/* ---------------------------------------------------------------- moving blocks: one of eight pieces per frame */

static void next_moving_tiles(void)
{
    const u8 *from = ROM(SetupWorldMapScreen_Index_2) + 1 + V(0x0245);
    u32 step = V(0x0243);
    if (step >= 0x80) return;
    if (step >= 8) { V(0x0243) = 0xFF; return; }
    set_word(0x02CA, 0x200);
    V(0x0242) = from[0];
    set_word(0x0240, (from[10] | (u32)from[5] << 8) + rom_word(ROM(WorldMapFrame_0240Table), step));
    set_word(0x023E, 0x2800 + rom_word(ROM(WorldMapFrame_TileDMASlotTable), step));
    V(0x0243)++;
}

/* ================================================================ glue */

ROUTINE(SMB3_UpdateLevelEffects, RTL, 8821) { return update_effects(c); }
ROUTINE(SMB3_ProcessBlockChange, RTL, 745) { change_block(c); return DONE; }
ROUTINE(SMB3_UpdateScorePopups, RTL, 805) { score_popups(c); return DONE; }
ROUTINE(SMB3_StepAnimTileDMA8, RTS, 506) { next_moving_tiles(); return DONE; }
