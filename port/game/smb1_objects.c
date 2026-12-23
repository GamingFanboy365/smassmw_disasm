/* Super Mario Bros. / The Lost Levels: positions, movement, collisions and sprites. */
#include "smb1.h"

#define TABLES(game, luigi, ...) { __VA_ARGS__, \
    .block_rows_low = AT_##game##_GetBlockBufferAddr_Temp06Table, \
    .block_rows_high = AT_##game##_GetBlockBufferAddr_Temp07Table, \
    .probe_x = AT_##game##_BlockBufferXAdder, .probe_y = AT_##game##_BlockBufferYAdder, \
    .box_shapes = AT_##game##_BoundBoxCtrlData, .animation_speed = AT_##game##_GetPlayerAnimSpeed_070CTable, \
    .max_speed_left = AT_##game##_MaxLeftXSpdData, .max_speed_right = AT_##game##_MaxRightXSpdData, \
    .friction = AT_##game##_FrictionData, .friction_luigi = AT_##game##_##luigi, \
    .level_probes = AT_##game##_PlayerBGCollision_EBTable, .highest_y = AT_##game##_PlayerBGCollision_PlayerYLimit, \
    .solid_blocks = AT_##game##_CheckForSolidMTiles_Limit, .climb_blocks = AT_##game##_CheckForClimbMTiles_Limit, \
    .exit_time = AT_##game##_PlayerBGCollision_06DETable, \
    .player_tiles = AT_##game##_PlayerGraphicsTable, .player_tiles_right = AT_##game##_DrawPlayerLoop_Table, \
    .score_values = AT_##game##_FloateyNumScore, .score_tiles = AT_##game##_FloateyNumTiles, \
    .score_tiles_right = AT_##game##_FloateyNumbersRoutine_OAMTable, \
    .cannon_odds = AT_##game##_ProcessCannons_Table, .hit_effect_sprites = AT_##game##_ProcessHitEffects_Index, \
    .init_enemy = AT_##game##_InitEnemyObject, .enemy_group = AT_##game##_HandleGroupEnemies, \
    .run_enemy = AT_##game##_RunEnemyObjectsCore, .read_list = AT_##game##_ProcLoopCommand, \
    .take_coin = AT_##game##_HandleCoinMetatile, .touch_axe = AT_##game##_HandleAxeMetatile, \
    .climb = AT_##game##_HandleClimbing, .stop_player = AT_##game##_ImpedePlayerMove, \
    .hit_block = AT_##game##_PlayerHeadCollision, .land_on_spring = AT_##game##_ChkForLandJumpSpring, \
    .enter_pipe = AT_##game##_HandlePipeEntry, .add_to_score = AT_##game##_AddToScore, \
    .erase_far_enemy = AT_##game##_OffscreenBoundsCheck, .run_bullet = AT_##game##_BulletBillHandler, \
    .run_hammer = AT_##game##_ProcHammerObj, .misc_box = AT_##game##_GetMiscBoundBox, \
    .draw_misc = AT_##game##_DrawMiscObject, .replace_block = AT_##game##_ReplaceBlockMetatile, \
    .hit_effect = {AT_##game##_DrawHitEffectFrame0, AT_##game##_DrawHitEffectFrame1, AT_##game##_DrawHitEffectFrame2}, \
    .injure = AT_##game##_ForceInjury, .add_digits = AT_##game##_DigitsMathRoutine, \
    .print_digits = AT_##game##_PrintStatusBarNumbers }
/* The same level blocks have other numbers in the two games. */
const struct Smb1Tables smb1_tables = TABLES(SMB1, FrictionData,
    .first_hidden_block = 0x62, .last_hidden_block = 0x63,
    .block = {.coin = 0xE9, .axe = 0xFD, .pipe_side_1 = 0x76, .pipe_side_2 = 0x23, .vine = 0x2A,
              .half_pipe_1 = 0x20, .half_pipe_2 = 0x75, .spring_first = 0x6F, .spring_last = 0x70});
const struct Smb1Tables smbll_tables = TABLES(SMBLL, FrictionDataLuigi,
    .first_hidden_block = 0x5C, .last_hidden_block = 0x61,
    .block = {.coin = 0xEA, .axe = 0xFE, .pipe_side_1 = 0x77, .pipe_side_2 = 0x28, .vine = 0x2F,
              .half_pipe_1 = 0x25, .half_pipe_2 = 0x76, .spring_first = 0x6E, .spring_last = 0x6F});
const struct Smb1Tables *tables;

/* ---------------------------------------------------------------- where on the screen? */

/* Distances wrap around after 128 screens, and objects that were never placed do use that. */
#define DISTANCE(a, b) ((int16_t)((a) - (b)))

/* Which 8-pixel columns of an object are outside the screen: bit 7 is the leftmost.
 * Checks the right edge first and the left edge only if nothing sticks out there. */
u32 hidden_columns(u32 object)
{
    int x = object_page(object) << 8 | object_x(object);
    int inside = DISTANCE(right_edge_page << 8 | right_edge_x, x);  /* pixels up to the right edge */
    int outside = DISTANCE(left_edge_page << 8 | left_edge_x, x);   /* pixels left of the left edge */
    u32 bits;

    scratch(4) = (u8)object;
    scratch(7) = (u8)inside;
    if (inside >= 0 && inside < 0x100) { scratch(6) = 0x38; scratch(5) = 8; }
    bits = inside < 0 ? 0xFF : inside < 0x38 ? 0x7F >> inside / 8 : 0;
    if (bits) return bits;

    scratch(7) = (u8)outside;
    if (outside >= 0 && outside < 0x100) { scratch(6) = 0x38; scratch(5) = 8; }
    return outside < 0 ? 0 : outside < 0x38 ? 0xFF80 >> outside / 8 & 0xFF : 0xFF;
}

/* The same for four rows: bit 3 is the top one. */
u32 hidden_rows(u32 object)
{
    int y = object_y_high(object) << 8 | object_y(object);
    int above = DISTANCE(0x100, y), room = DISTANCE(0x1FF, y);
    u32 bits;

    scratch(4) = (u8)object;
    scratch(7) = (u8)above;
    if (above >= 0 && above < 0x100) { scratch(6) = 0x20; scratch(5) = 4; }
    bits = above < 0 ? 0 : above < 0x20 ? 0xF0 >> above / 8 & 0xF : 0xF;
    if (bits) return bits;

    scratch(7) = (u8)room;
    if (room >= 0 && room < 0x100) { scratch(6) = 0x20; scratch(5) = 4; }
    return room < 0 ? 0xF : room < 0x20 ? 0xF >> room / 8 : 0;
}

void find_hidden_parts(u32 object, u32 kind)
{
    u32 columns = hidden_columns(object) >> 4, bits = hidden_rows(object) << 4 | columns;
    scratch(0) = (u8)bits;
    hidden_parts(kind) = (u8)bits;
    V(0x0E08 + kind) = bits >> 2 & 1;
    V(0x0E00 + kind) = (u8)(bits >> 3);
}

void find_screen_position(u32 object, u32 kind)
{
    screen_y(kind) = object_y(object);
    if (V(0x0E) && object_x(0) == 0)
        object_x(0) = 0x28;
    else {
        int x = (object_page(object) << 8 | object_x(object)) - (left_edge_page << 8 | left_edge_x);
        screen_x(kind) = (u8)x;
        screen_x_page(kind) = (u8)(x >> 8);
    }
    /* Once more in 16 bits, from the scroll position of the picture. */
    V(0xE4) = object_x(object);
    V(0xE5) = object_page(object);
    set_word(0x0E87 + (u8)(kind * 2), word(0xE4) - scroll_x);
}

/* ---------------------------------------------------------------- blocks */

/* The level's blocks are kept in two pages of 16 columns; points $06 at the top of one. */
void block_column_address(u32 column)
{
    scratch(6) = (u8)(rom8(tables->block_rows_low + (column >> 4)) + (column & 15));
    scratch(7) = rom8(tables->block_rows_high + (column >> 4));
}

/* The block at one of the points around an object where it can touch something.
 * Also leaves how far into the block the point is, across or down. */
u32 block_at(u32 object, u32 probe, int from_side)
{
    u32 x = (object_page(object) << 8 | object_x(object)) + rom8(tables->probe_x + probe);
    u32 y = object_y(object) + rom8(tables->probe_y + probe);
    u32 block;

    scratch(5) = (u8)x;
    block_column_address(x >> 4 & 31);
    scratch(2) = (u8)((y & 0xF0) - 0x20);
    block = V(word(0x06) + scratch(2));
    scratch(4) = (from_side ? object_x(object) : object_y(object)) & 15;
    /* Hidden blocks do not count here unless the caller asks for them. */
    if (!V(0xE4) && block >= tables->first_hidden_block && block <= tables->last_hidden_block) block = 0;
    scratch(3) = (u8)block;
    return block;
}

/* ---------------------------------------------------------------- collisions */

void make_box(u32 object, u32 kind)
{
    u32 shape = tables->box_shapes + (u8)(object_box_type(object) * 4), box = (u8)(object * 4);
    scratch(0) = (u8)object;
    scratch(1) = screen_x(kind);
    scratch(2) = screen_y(kind);
    box_edge(box) = (u8)(scratch(1) + rom8(shape));
    box_edge(box + 1) = (u8)(scratch(2) + rom8(shape + 1));
    box_edge(box + 2) = (u8)(scratch(1) + rom8(shape + 2));
    box_edge(box + 3) = (u8)(scratch(2) + rom8(shape + 3));
}

/* One direction.  Boxes can run over the edge of the screen, so an end can be smaller than
 * its start. */
static int spans_touch(u32 a, u32 b)
{
    u32 a_start = box_edge(a), a_end = box_edge(a + 2), b_start = box_edge(b), b_end = box_edge(b + 2);
    if (b_start < a_start) {
        if (b_start < a_end) return a_end < a_start || b_end >= a_start;
        return b_start == a_end || b_end < b_start || b_end >= a_start;
    }
    if (b_start == a_start || b_start <= a_end) return 1;
    return b_start > b_end && b_end >= a_start;
}

int boxes_touch(u32 a, u32 b)
{
    scratch(6) = (u8)b;
    scratch(7) = 1;
    if (!spans_touch(a, b)) return 0;
    scratch(7) = 0;
    if (!spans_touch(a + 1, b + 1)) return 0;
    scratch(7) = 0xFF;
    return 1;
}

/* ---------------------------------------------------------------- movement */

/* Returns the whole pixels it moved. */
u32 move_sideways(u32 object)
{
    int speed = (s8)object_x_speed(object), pixels = speed >> 4;
    u32 part = object_x_part(object) + (speed << 4 & 0xFF), x;

    scratch(1) = (u8)(speed << 4);
    scratch(0) = V(0x0EB6) = (u8)pixels;
    scratch(2) = pixels < 0 ? 0xFF : 0;
    object_x_part(object) = (u8)part;
    pixels += (int)(part >> 8);
    x = (object_page(object) << 8 | object_x(object)) + (u32)pixels;
    object_x(object) = (u8)x;
    object_page(object) = (u8)(x >> 8);
    return (u8)pixels;
}

/* Moves an object up or down, then lets it fall faster: $00 is the pull down in 1/256 pixel and $02
 * the highest speed.  With both_ways, $01 pulls up at the same time (platforms). */
void move_by_gravity(u32 object, int both_ways)
{
    u32 part = object_y_part(object) + object_y_force(object);
    s8 most = (s8)scratch(2), speed = (s8)object_y_speed(object);
    u32 y = (object_y_high(object) << 8 | object_y(object)) + (u32)speed + (part >> 8), sum;

    object_y_part(object) = (u8)part;
    scratch(7) = speed < 0 ? 0xFF : 0;
    object_y(object) = (u8)y;
    object_y_high(object) = (u8)(y >> 8);

    sum = (object_y_speed(object) << 8 | object_y_force(object)) + scratch(0);
    if ((s8)((sum >> 8) - (u8)most) >= 0 && (sum & 0x80)) sum = (u32)(u8)most << 8;
    if (both_ways) {
        u8 least = (u8)-most;
        scratch(7) = least;
        sum -= scratch(1);
        if ((s8)((sum >> 8) - least) < 0 && !(sum & 0x80)) sum = (u32)least << 8 | 0xFF;
    }
    object_y_speed(object) = (u8)(sum >> 8);
    object_y_force(object) = (u8)sum;
}

/* Speeds the player up or slows them down.  direction: the pressed directions (1 right, 2 left)
 * that count; without one the player rolls to a stop. */
void change_player_speed(u32 direction)
{
    u32 by = V(0x0701) << 8 | V(0x0702);
    u32 speed = object_x_speed(0) << 8 | V(0x0705);
    u32 limit;
    s8 now;

    direction &= V(0x0480);
    if (direction || object_x_speed(0)) {
        int to_right = direction ? direction & 1 : object_x_speed(0) >> 7;
        speed += to_right ? by : (u32)-(int)by;
        limit = V(to_right ? 0x0463 : 0x045D);
        now = (s8)((speed >> 8) - limit);
        V(0x0705) = (u8)speed;
        object_x_speed(0) = (u8)(to_right ? now >= 0 ? limit : speed >> 8 : now < 0 ? limit : speed >> 8);
        if (to_right && now >= 0) { V(0x0700) = (u8)limit; return; }
    }
    now = (s8)object_x_speed(0);
    V(0x0700) = (u8)(now < 0 ? -now : now);
}

/* How fast the player's legs move.  The European games run 50 frames a second instead of 60 and
 * make up for it with higher speeds. */
enum { RUNNING = EUROPE ? 0x20 : 0x1C, WALKING = EUROPE ? 0x10 : 0x0E, CAN_TURN = EUROPE ? 0x0D : 0x0B };

static void choose_animation_speed(void)
{
    u32 speed = V(0x0700), buttons = V(0x0FF4) & 0x7F, step = speed >= RUNNING ? 0 : speed >= WALKING ? 1 : 2;
    if (speed >= RUNNING)
        V(0x0703) = (u8)speed;
    else if (buttons) {
        if ((buttons & 3) == V(0x46))                   /* in the direction they are moving */
            V(0x0703) = 0;
        else if (speed < CAN_TURN) {                    /* slow enough to turn round */
            V(0x46) = V(0x0202);
            object_x_speed(0) = 0;
            V(0x0705) = 0;
        }
    }
    V(0x070C) = rom8(tables->animation_speed + step);
}

/* ---------------------------------------------------------------- sprites */

/* Two sprites side by side: tiles $00 and $01, row $02, bit 1 of $03 swaps and flips them,
 * attributes $04, column $05.  Goes on to the next row. */
void draw_sprite_pair(u32 page, u32 sprite)
{
    u8 *s = &wram[page + sprite];
    int flip = scratch(3) >> 1 & 1;
    s[0] = scratch(5);
    s[4] = (u8)(scratch(5) + 8);
    s[1] = s[5] = scratch(2);
    s[2] = scratch(flip);
    s[6] = scratch(!flip);
    s[3] = s[7] = scratch(4) | (flip ? 0x40 : 0);
    scratch(2) += 8;
}

void hide_all_sprites(void)
{
    for (u32 n = 0; n < 0x200; n += 4) {
        V(SPRITES + 1 + n) = OFF_SCREEN_Y;
        V(SPRITE_SIZES + n) = 0;
    }
}

/* The chip wants the size bits of four sprites in one byte. */
void pack_sprite_sizes(void)
{
    const u8 *size = &wram[SPRITE_SIZES];
    u32 rest = 0;
    for (u32 n = 0; n < 32; n++, size += 16) {
        rest = (u8)(size[12] << 6 | size[12] >> 3 | size[8] << 4 | size[4] << 2);
        V(SPRITE_BITS + n) = (u8)(rest | size[0]);
        V(SPRITE_SIZES + 1) = (u8)rest;                 /* where the original puts it together */
    }
}

/* ---------------------------------------------------------------- score, buttons */

/* Six digits each, highest first. */
void update_top_score(const u8 *score)
{
    u8 *top = &wram[0x07C8];
    if (memcmp(score, top, 6) >= 0) memcpy(top, score, 6);
}

/* The games know one run button and one jump button.  By default X counts as Y and A as B; with
 * the other setting ($70:0006) Y and B mean the same and A and X take their places.
 * Each pad has two bytes: held and newly pressed buttons. */
void merge_buttons(int bytes)
{
    static const u16 pads[4][2] = {{0x0FF4, 0x0FF8}, {0x0FF6, 0x0FFA}, {0x0FF5, 0x0FF9}, {0x0FF7, 0x0FFB}};
    for (int n = 0; n < bytes; n++) {
        u8 *main = &wram[pads[n][0]], extra = V(pads[n][1]) & 0xC0;
        if (!sram[6])
            *main |= extra;
        else {
            *main |= (*main & 0x80) >> 1;
            *main = (*main & 0x7F) | extra;
            scratch(0) = extra;
        }
    }
}

/* ================================================================ glue */

BOTH_GAMES(GetPlayerOffscreenBits, RTS, 2800)
{
    find_hidden_parts(0, 0);
    c->X = slot; c->Y = 0;
    return DONE;
}

BOTH_GAMES(GetEnemyOffscreenBits, RTS, 2850)
{
    find_hidden_parts(c->X + 1, 1);
    c->X = slot; c->Y = 1;
    return DONE;
}

BOTH_GAMES(RelativePlayerPosition, RTS, 900)
{
    find_screen_position(0, 0);
    c->X = slot; c->Y = 0;
    return DONE;
}

BOTH_GAMES(RelativeEnemyPosition, RTS, 980)
{
    scratch(0) = (u8)c->X;
    find_screen_position(c->X + 1, 1);
    c->A = word(0x0E87 + 2);
    c->X = slot; c->Y = 1;
    return DONE;
}

BOTH_GAMES(MoveEnemyHorizontally, RTS, 900)
{
    u32 v = move_sideways(c->X + 1);
    set_a(c, v);
    c->X = slot;
    return DONE;
}

BOTH_GAMES(GetXOffscreenBits, RTS, 1080)
{
    u32 v = hidden_columns(c->X);
    set_a(c, v); set_nz(c, v);
    return DONE;
}

BOTH_GAMES(GetOffScreenBitsSet, RTS, 2750)
{
    find_hidden_parts(c->X, c->Y);
    c->X = slot;
    return DONE;
}

BOTH_GAMES(RelWOfs, RTS, 860)
{
    find_screen_position(c->X, c->Y);
    c->X = slot;
    return DONE;
}

BOTH_GAMES(VariableObjOfsRelPos, RTS, 930)
{
    scratch(0) = (u8)c->X;
    find_screen_position((c->X + reg_a(c)) & 255, c->Y);
    c->A = word(0x0E87 + c->Y * 2);
    c->X = slot;
    return DONE;
}

BOTH_GAMES(GetBlockBufferAddr, RTS, 300)
{
    block_column_address(reg_a(c));
    c->Y = reg_a(c) >> 4;
    set_a(c, scratch(6));
    return DONE;
}

BOTH_GAMES(BlockBufferCollision, RTS, 1220)
{
    u32 v = block_at(c->X, c->Y, reg_a(c) != 0);
    set_a(c, v); set_nz(c, v);
    return DONE;
}

BOTH_GAMES(BoundingBoxCore, RTS, 860)
{
    make_box(c->X, c->Y);
    c->Y = (c->X * 4) & 255;
    return DONE;
}

BOTH_GAMES(SprObjectCollisionCore, RTS, 430)
{
    c->CF = (u32)boxes_touch(c->X, c->Y);
    return DONE;
}

BOTH_GAMES(MoveObjectHorizontally, RTS, 830)
{
    u32 v = move_sideways(c->X);
    set_a(c, v); set_nz(c, v);
    return DONE;
}

BOTH_GAMES(ImposeGravity, RTS, 730)
{
    move_by_gravity(c->X, reg_a(c) != 0);
    return DONE;
}

BOTH_GAMES(ImposeFriction, RTS, 390)
{
    change_player_speed(reg_a(c));
    return DONE;
}

BOTH_GAMES(GetPlayerAnimSpeed, RTS, 390)
{
    choose_animation_speed();
    return DONE;
}

BOTH_GAMES(DrawSpriteObject_Page08, RTS, 750)
{
    draw_sprite_pair(SPRITES, c->Y);
    c->Y = (c->Y + 8) & 255;
    c->X = (c->X + 2) & 255;
    return DONE;
}

BOTH_GAMES(DrawSpriteObject, RTS, 760)
{
    draw_sprite_pair(SPRITES + 0x100, c->Y);
    c->Y = (c->Y + 8) & 255;
    c->X = (c->X + 2) & 255;
    return DONE;
}

BOTH_GAMES(ClearOAMBuffer, RTS, 11300)
{
    hide_all_sprites();
    set_a(c, OFF_SCREEN_Y);                 /* The Lost Levels stores it as a sound command */
    return DONE;
}

BOTH_GAMES(PackOAMHighBits, RTL, 16250)
{
    pack_sprite_sizes();
    c->X = 0;
    return DONE;
}

/* The Lost Levels has one player only. */
ROUTINE(SMB1_UpdateTopScore, RTL, 1780)
{
    update_top_score(&wram[current_player ? 0x07D4 : 0x07CE]);
    return DONE;
}

ROUTINE(SMBLL_UpdateTopScore, RTS, 1730)
{
    update_top_score(&wram[0x07CE]);
    return DONE;
}

ROUTINE(SMB1_MergeJoypadButtons, RTL, 600)
{
    merge_buttons(4);
    return DONE;
}

ROUTINE(SMBLL_MergeJoypadButtons, RTL, 410)
{
    merge_buttons(2);
    return DONE;
}
