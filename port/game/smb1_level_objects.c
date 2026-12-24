/* Super Mario Bros. / The Lost Levels: the objects a level is made of.
 *
 * A level is drawn one column of blocks at a time, from left to right.  An object is two bytes, or three
 * when its first byte ends in F: where it starts, and what it is with its length or height.  Up to
 * five objects can be under way, each in its slot; each of them adds its part to the column that
 * is being made, `block_in_column` 0 to 12 from top to bottom.  port/game/smb1_level.c reads the
 * bytes and calls run_object for every slot and column. */
#include "smb1.h"

#define starting_kind        V(0x0000)          /* the object's number inside its group */
#define object_row           V(0x0007)
#define started(n)           V(0x130F + (n))    /* something of the object is already there */
#define centre(n)            V(0x1314 + (n))

/* Which block is meant: the number in Super Mario Bros., the number in The Lost Levels. */
#define PICK(smb1, ll)       (lost_levels ? (ll) : (smb1))

static u32 from_rom(u32 table, u32 n) { return rom8(table + n); }

static u32 column_x(void) { return (u8)(level_column * 16); }
static u32 column_position(void) { return level_page << 8 | column_x(); }
static u32 row_y(void) { return (u8)(object_row * 16 + 32); }

/* ---------------------------------------------------------------- helpers */

/* Some blocks stay in front of what comes later. */
static int stays(u32 old, u32 block)
{
    if (old > 0xE7) return 1;
    if (lost_levels)
        return old == 0x1F || old == 0x22 || old == 0x0F || old == 0x13 || (old == 0x4E && block == 0x48);
    return old == 0x1B || old == 0x1E || old == 0x46 || old == 0x4A || ((old == 0x56 || old == 0x57) && block == 0x50);
}

/* The block in a row and in `more` rows below it.  Returns the row after the last one. */
static u32 fill(u32 row, u32 block, u32 more)
{
    for (;; more--) {
        V(0x0735) = (u8)more;
        if (!stays(block_in_column(row), block)) block_in_column(row) = (u8)block;
        if (++row >= 13 || (more - 1) & 0x80) return row;
    }
}

/* The object's row, and its length or height from its second byte. */
static u32 read_object(u32 n)
{
    object_row = level_byte(object_start(n)) & 15;
    return level_byte(object_start(n) + 1) & 15;
}

/* The three-byte ones all start at the row in the upper half of the second byte. */
static u32 read_long_object(u32 n)
{
    u32 b = level_byte(object_start(n) + 1);
    object_row = (u8)(b >> 4);
    return b & 15;
}

/* Is this its first column?  Then it gets its length, in columns after this one. */
static int begins(u32 n, u32 length)
{
    if (!(columns_left(n) & 0x80)) return 0;
    columns_left(n) = (u8)length;
    return 1;
}

/* ---------------------------------------------------------------- enemies and things that move */

/* A free enemy slot, or 8 if there is none. */
static u32 free_enemy_slot(void)
{
    u32 e = 0;
    while (e < 8 && enemy_active(e)) e++;
    return e;
}

static void place_enemy(u32 e, u32 id, u32 position, u32 y)
{
    enemy_id(e) = (u8)id;
    enemy_x(e) = (u8)position;
    enemy_page(e) = (u8)(position >> 8);
    enemy_y(e) = (u8)y;
    enemy_y_high(e) = 1;
    enemy_active(e) = 1;
}

static void init_plant(Cpu *c, u32 e)
{
    c->X = e;
    call_near(c, ROM(InitPiranhaPlant));
}

/* ---------------------------------------------------------------- rows and columns of blocks */

static void fill_row(u32 n, u32 block)
{
    begins(n, read_object(n));
    fill(object_row, block, 0);
}

static void fill_column(u32 n, u32 block)
{
    u32 height = read_object(n);
    fill(object_row, block, height);
}

static u32 brick(u32 kind) { return from_rom(ROM(RowOfBricks_Table), kind); }
static u32 solid(void) { return from_rom(ROM(RowOfSolidBlocks_Table), area_type); }

static void row_of_bricks(Cpu *c, u32 n) { (void)c; fill_row(n, brick(cloud_level ? 4 : area_type)); }
static void row_of_solid_blocks(Cpu *c, u32 n) { (void)c; fill_row(n, solid()); }
static void row_of_coins(Cpu *c, u32 n) { (void)c; fill_row(n, from_rom(ROM(RowOfCoins_Table), area_type)); }
static void column_of_bricks(Cpu *c, u32 n) { (void)c; fill_column(n, brick(area_type)); }
static void column_of_solid_blocks(Cpu *c, u32 n) { (void)c; fill_column(n, solid()); }

static void question_blocks(u32 n, u32 row)
{
    begins(n, read_object(n));
    block_in_column(row) = 0xE7;
}
static void question_blocks_high(Cpu *c, u32 n) { (void)c; question_blocks(n, 3); }
static void question_blocks_low(Cpu *c, u32 n) { (void)c; question_blocks(n, 7); }

/* ---------------------------------------------------------------- single blocks */

static void item_block(u32 n, u32 item)
{
    u32 block = from_rom(lost_levels ? AT_SMBLL_BrickQBlockMetatiles : AT_SMB1_BlockBumpedChk_Limit, item);
    read_object(n);
    block_in_column(object_row) = (u8)block;
}

static void question_block(Cpu *c, u32 n) { (void)c; item_block(n, starting_kind); }

static void brick_with_item(Cpu *c, u32 n)
{
    (void)c;
    object_row = starting_kind;
    item_block(n, starting_kind + (area_type == 1 ? 0 : PICK(5, 6)));
}

static void brick_with_coins(Cpu *c, u32 n)
{
    V(0x06BC) = 0;                              /* the time for its coins starts at the first hit */
    brick_with_item(c, n);
}

/* Only there if the player has earned it in the world before. */
static void hidden_1up_block(Cpu *c, u32 n)
{
    if (!V(0x075D)) return;
    V(0x075D) = 0;
    brick_with_item(c, n);
}

static void empty_block(Cpu *c, u32 n)
{
    (void)c;
    read_object(n);
    fill(object_row, PICK(0xFC, 0xFD), 0);
}

/* The castle's end: the axe, the chain that holds the bridge, the bridge. */
static void chain(Cpu *c, u32 n)
{
#if EUROPE
    u32 rows = ROM(ChainObj_Index);
#else
    u32 rows = ROM(RowOfCoins_Data);
#endif
    (void)c, (void)n;
    fill(from_rom(rows, starting_kind - 2), from_rom(rows + 3, starting_kind - 2), 0);
}

static void axe(Cpu *c, u32 n)
{
    V(0x0773) = 8;                              /* new colours */
    chain(c, n);
}

static void castle_bridge(Cpu *c, u32 n)
{
    begins(n, 12);
    chain(c, n);
}

static void jumpspring(Cpu *c, u32 n)
{
    u32 e = free_enemy_slot();
    (void)c;
    read_object(n);
    if (lost_levels && e > 7) e = 7;
    if (EUROPE && e == (u32)PICK(8, 7)) return;
    enemy_x(e) = (u8)column_x();
    enemy_page(e) = level_page;
    enemy_y(e) = enemy_x_speed(e) = (u8)row_y();
    enemy_id(e) = JUMPSPRING;
    enemy_y_high(e) = 1;
    enemy_active(e) = (u8)(lost_levels ? 1 : enemy_active(e) + 1);
    block_in_column(object_row) = PICK(0x6F, 0x6E);
    block_in_column(object_row + 1) = PICK(0x70, 0x6F);
}

/* ---------------------------------------------------------------- pipes */

static u32 pipe_tile(u32 n)
{
    return from_rom(lost_levels ? AT_SMBLL_UpsideDownPipe_MetatileColumnTable : AT_SMB1_VerticalPipeTiles, n);
}

/* Both kinds of pipe: two columns wide.  Returns its height. */
static u32 begin_pipe(u32 n)
{
    begins(n, 1);
    return scratch(6) = read_object(n) & 7;
}

static void vertical_pipe(Cpu *c, u32 n)
{
    u32 height = begin_pipe(n), part = columns_left(n) + (starting_kind ? 4 : 0), e = 8;

    /* Super Mario Bros. has no plants in its first level. */
    if ((lost_levels || (V(0x0760) | world)) && columns_left(n)) {
        while (e < 9 && enemy_active(e)) e--;
        if (e < 9) {
            place_enemy(e, PIRANHA_PLANT, column_position() + 8, row_y());
            init_plant(c, e);
        }
    }
    block_in_column(object_row) = (u8)pipe_tile(part);
    fill(object_row + 1, pipe_tile(part + 2), height - 1);
}

/* Pipes from the ceiling, only in The Lost Levels. */
static void pipe_from_above(Cpu *c, u32 n, u32 row, u32 part)
{
    u32 height = begin_pipe(n), e;
    object_row = (u8)row;
    part += columns_left(n);
    if (columns_left(n) && (e = free_enemy_slot()) < 8) {
        place_enemy(e, UPSIDE_DOWN_PIRANHA, column_position() + 8, row_y());
        init_plant(c, e);
        enemy_y(e) = enemy_y_force(e) = (u8)(enemy_y(e) + scratch(6) * 16 - 10);        /* hidden */
        enemy_y_part(e) = (u8)(enemy_y(e) + 0x18);                                      /* outside */
        enemy_y_speed(e)++;
    }
    row = fill(row, from_rom(AT_SMBLL_UpsideDownPipe_Table, part), height - 1);
    block_in_column(row) = block_in_column(row - 1) == 0x1B ? 0x1D : 0x1C;
}
static void pipe_from_row_1(Cpu *c, u32 n) { pipe_from_above(c, n, 1, 0); }
static void pipe_from_row_4(Cpu *c, u32 n) { pipe_from_above(c, n, 4, 0); }

/* A pipe up out of the picture with an entrance at its side, four columns wide. */
static u32 side_pipe(u32 n, u32 height, u32 up, u32 top, u32 bottom)
{
    u32 part = columns_left(n), row, block;
    scratch(5) = (u8)height;
    scratch(6) = (u8)part;
    row = (u8)(height + 1);
    block = from_rom(up, part);
    if (block) row = fill(0, block, height);
    block_in_column(row) = (u8)from_rom(top, part);
    block_in_column(row + 1) = (u8)from_rom(bottom, part);
    return block;
}

/* At the start of a level that begins underground. */
static void intro_pipe(Cpu *c, u32 n)
{
    (void)c;
    begins(n, 3);
    if (!side_pipe(n, 8, ROM(IntroPipe_Table), ROM(IntroPipe_MetatileColumnTable), ROM(IntroPipe_MetatileColumnTable_2)))
        return;
    memset(&block_in_column(0), 0, 7);
    block_in_column(7) = (u8)pipe_tile(columns_left(n));
}

static void exit_pipe(Cpu *c, u32 n)
{
    u32 length;
    (void)c;
    begins(n, 3);
    length = read_long_object(n);
    side_pipe(n, length - 2, ROM(ExitPipe_Table), ROM(ExitPipe_MetatileColumnTable), ROM(ExitPipe_MetatileColumnTable_2));
}

static void water_pipe(Cpu *c, u32 n)
{
    (void)c;
    read_object(n);
    block_in_column(object_row) = PICK(0x75, 0x76);
    block_in_column(object_row + 1) = PICK(0x76, 0x77);
}

/* ---------------------------------------------------------------- holes, bridges, ropes */

/* Remembers where the current pulls the player down, in the same list as the cannons. */
static void remember_whirlpool(u32 length)
{
    u32 k = V(0x026A), x = column_position() - 16;
    V(0x0271 + k) = (u8)x;
    V(0x026B + k) = (u8)(x >> 8);
    V(0x0277 + k) = (u8)((length + 2) * 16);
    V(0x026A) = k + 1 >= 5 ? 0 : (u8)(k + 1);
}

static void hole(Cpu *c, u32 n)
{
    u32 length = read_object(n);
    (void)c;
    if (begins(n, length) && area_type == UNDER_WATER) remember_whirlpool(length);
    fill(8, 0, 15);
}

static void hole_with_water(Cpu *c, u32 n)
{
    u32 row = area_type == 3 ? 11 : 10;
    (void)c;
    begins(n, read_object(n));
    block_in_column(row) = (u8)from_rom(ROM(Hole_Water_MetatileColumnTable), area_type);
    fill(row + 1, from_rom(ROM(Hole_Water_Table), area_type >> 1), 1);
}

/* A bridge with a handrail: its left end, the middle, its right end. */
static void bridge(u32 n, u32 row)
{
    u32 rail = PICK(0x0D, 0x07);
    begins(n, read_object(n));
    if (!columns_left(n)) {
        started(n) = 0;
        rail = PICK(0x0F, 0x09);
    } else if (!started(n)) {
        started(n)++;
        rail = PICK(0x0E, 0x08);
    }
    block_in_column(row) = (u8)rail;
    fill(row + 1, PICK(0x6B, 0x6A), 0);
}
static void bridge_high(Cpu *c, u32 n) { (void)c; bridge(n, 6); }
static void bridge_middle(Cpu *c, u32 n) { (void)c; bridge(n, 7); }
static void bridge_low(Cpu *c, u32 n) { (void)c; bridge(n, 9); }

static void pulleys(Cpu *c, u32 n)
{
    u32 part = begins(n, read_object(n)) ? 0 : columns_left(n) ? 1 : 2;
    (void)c;
    block_in_column(0) = (u8)from_rom(ROM(PulleyRopeObject_MetatileColumnTable), part);
}

static void endless_rope(Cpu *c, u32 n) { (void)c, (void)n; fill(0, 0x40, 15); }

static void balance_rope(Cpu *c, u32 n)
{
    (void)c;
    fill(1, 0x44, 15);
    fill(1, 0x40, read_long_object(n));
}

/* ---------------------------------------------------------------- what the level's style decides */

/* A treetop with its trunk below. */
static void tree(u32 n)
{
    u32 width = read_object(n), left, row, first;

    V(0x0ECA) = (u8)n;
    left = columns_left(n);
    if (!left) {
        fill(object_row, PICK(0x1C, 0x20), 0);
        return;
    }
    if (left & 0x80) {
        columns_left(n) = (u8)width;
        if (level_page | level_column) {
            fill(object_row, PICK(0x1A, 0x1E), 0);
            return;
        }
        left = 0;                               /* the level starts on top of a tree */
    }
    V(0x0ECB) = (u8)(left - 1);
    block_in_column(object_row) = PICK(0x1B, 0x1F);
    /* The trunk: its left side, its middle, its right side; 3 is one that is only one block wide. */
    if (left != 1) first = started(n) ? 1 : 0;
    else first = started(n) ? 2 : 3;
    started(n) = left != 1;
    row = object_row + 1u;
    block_in_column(row) = (u8)(PICK(0x45, 0x0E) + first);
    fill(row + 1, PICK(0x49, 0x12) + first, 15);
}

static void mushroom(u32 n)
{
    u32 width = read_object(n);
    scratch(6) = (u8)width;
    if (begins(n, width)) {
        centre(n) = columns_left(n) >> 1;
        fill(object_row, PICK(0x1D, 0x21), 0);
    } else if (!columns_left(n)) {
        fill(object_row, PICK(0x1F, 0x23), 0);
    } else {
        scratch(6) = centre(n);
        block_in_column(object_row) = PICK(0x1E, 0x22);
        if (lost_levels || columns_left(n) != centre(n)) return;        /* no stem */
        block_in_column(object_row + 1) = 0x4F;
        fill(object_row + 2u, 0x50, 15);
    }
}

static void cannon(u32 n)
{
    u32 height = read_object(n), row = object_row, k = V(0x026A), block = PICK(0x6C, 0x6B);

    block_in_column(row) = (u8)block;
    if (height >= 1) block_in_column(row + 1) = (u8)(block + 1);
    if (height >= 2) fill(row + 2, block + 2, height - 2);
    V(0x0277 + k) = (u8)row_y();
    V(0x026B + k) = level_page;
    V(0x0271 + k) = (u8)column_x();
    V(0x026A) = k + 1 >= 6 ? 0 : (u8)(k + 1);
}

static void style_object(Cpu *c, u32 n)
{
    (void)c;
    scratch(4) = (u8)from_rom(ROM(AreaStyleObject_Ptrs), V(0x0733) * 2u);
    scratch(5) = (u8)from_rom(ROM(AreaStyleObject_Ptrs), V(0x0733) * 2u + 1);
    if (V(0x0733) == 0) tree(n);
    else if (V(0x0733) == 1) mushroom(n);
    else cannon(n);
}

/* ---------------------------------------------------------------- the level's end */

static void flagpole(Cpu *c, u32 n)
{
    u32 e = EUROPE ? 9 : 5, x = column_position() + PICK(-8, 8);
    (void)c, (void)n;
    block_in_column(0) = PICK(0x28, 0x2D);
    fill(1, PICK(0x29, 0x2E), 8);
    block_in_column(10) = PICK(0x64, 0x62);
    enemy_x(e) = (u8)x;
    enemy_page(e) = (u8)(x >> 8);
    enemy_y(e) = 0x30;
    V(0x010D) = 0xB0;                           /* the points on the flag */
    enemy_id(e) = FLAGPOLE;
    enemy_active(e)++;
    memset(&V(0x0FB4), 0xFF, 4);
}

static void flag_balls(Cpu *c, u32 n) { (void)c; fill(2, PICK(0x77, 0x78), read_long_object(n)); }

static void castle(Cpu *c, u32 n)
{
    u32 top = read_long_object(n), row, part, rows_left = 22, e;
    (void)c;

    object_row = (u8)top;                       /* 0 the big one, else the small one's first row */
    V(0x0EE7) = 0;
    begins(n, (top ? top : 8) + 1);
    part = columns_left(n);
    row = top;
    do {
        block_in_column(row) = (u8)from_rom(ROM(CastleObjectMetatiles), part);
        row = (u8)(row + 1);
        if (rows_left) {
            part = (u8)(part + 10);
            rows_left--;
        }
    } while (row != 11);
    scratch(6) = (u8)rows_left;
    if (top && !columns_left(n)) block_in_column(10) = 0;

    if (!level_page) return;                    /* the castle at the start is only a picture */
    if (columns_left(n) == 5) {
        e = free_enemy_slot();
        place_enemy(e, STAR_FLAG, column_position() + 8, 0x90);
        V(0x0EE7) = top ? 2 : 1;
    }
    if (!lost_levels) {
        if (block_in_column(11) == 0x56) block_in_column(11) = 0xFB;
        return;
    }
    switch (block_in_column(11)) {
    case 0x4E: block_in_column(11) = 0xFC; break;
    case 0x22: block_in_column(11) = 0x24; break;
    case 0x66: block_in_column(11) = 0x69; break;
    case 0x70: block_in_column(11) = block_in_column(12) = 0x73; break;
    default: block_in_column(11) = 0x74;
    }
}

static void staircase(Cpu *c, u32 n)
{
    u32 step;
    (void)c;
    if (begins(n, read_long_object(n))) V(0x0734) = 9;
    step = --V(0x0734);
    fill(from_rom(ROM(StaircaseRows), step), PICK(0x64, 0x62), from_rom(ROM(StaircaseHeights), step));
}

/* ---------------------------------------------------------------- changes for the rest of the level */

static void change_landscape(Cpu *c, u32 n)
{
    u32 b = level_byte(object_start(n) + 1), kind = b & 7;
    (void)c;
    if (!(b & 0x40)) {
        terrain = b & 15;
        scenery = b >> 4 & 3;
        return;
    }
    if (kind >= 4) {
        special_colours = lost_levels ? (u8)kind : 4;
        kind = 0;
    }
    foreground = (u8)kind;
}

static void toggle_scrolling(Cpu *c, u32 n) { (void)c, (void)n; V(0x0723) ^= 1; }

static void remove_enemies(u32 id)
{
    scratch(0) = (u8)id;
    for (u32 e = 0; e < 9; e++)
        if (enemy_id(e) == id) enemy_active(e) = 0;
}

/* Which worlds the pipes lead to. */
static u32 warp_zone(void)
{
    if (!lost_levels) return world == 0 ? 4 : area_type == 1 ? 6 : 5;
    if (V(0x07FB)) return 0x87 + V(0x075C);     /* worlds A to D */
    if (world == 0) return area_type == 1 ? 0x81 : V(0x074F) ? 0x82 : 0x80;
    if (world == 2) return 0x83;
    if (world == 4) return V(0x074F) == 0x0B ? 0x84 : area_type == 1 ? 0x86 : 0x85;
    return 0x87;
}

static void enter_warp_zone(Cpu *c, u32 n)
{
    u32 zone = warp_zone();
    V(0x06D6) = (u8)zone;
    set_a(c, zone);
    c->X = zone & 255;
    call_near(c, lost_levels ? AT_SMBLL_WriteWarpZoneText : AT_SMB1_WriteGameText);
    remove_enemies(PIRANHA_PLANT);
    toggle_scrolling(c, n);
}

/* Enemies that keep coming, unless one of the kind is there already. */
static void start_frenzy(Cpu *c, u32 n)
{
#if EUROPE
    u32 kinds = ROM(AreaFrenzy_Table);
#else
    u32 kinds = lost_levels ? AT_SMBLL_AreaFrenzy_Table : AT_SMB1_KillEnemies_Data;
#endif
    u32 id = from_rom(kinds, starting_kind - 8);
    (void)c, (void)n;
    for (u32 e = 0; e < 9; e++)
        if (enemy_id(e) == id) id = 0;
    V(0x06CD) = (u8)id;
}

static void wind_starts(Cpu *c, u32 n) { (void)n; call_far(c, AT_SMBLL_WindOn); }
static void wind_stops(Cpu *c, u32 n) { (void)n; call_far(c, AT_SMBLL_WindOff); }

/* ---------------------------------------------------------------- details of the ground
 *
 * Edges and corners, mostly where ground, walls and ceilings meet.  The numbers of these
 * blocks in The Lost Levels are one higher or two lower. */

static u32 begin_detail(u32 n)
{
    begins(n, read_long_object(n));
    return object_row;
}

static void one_block(u32 n, u32 block) { block_in_column(begin_detail(n)) = (u8)block; }
static void no_block(Cpu *c, u32 n) { (void)c; one_block(n, 0); }
static void block_60(Cpu *c, u32 n) { (void)c; one_block(n, 0x60); }
static void block_61(Cpu *c, u32 n) { (void)c; one_block(n, 0x61); }

static void block_07(u32 n, u32 row) { begin_detail(n); block_in_column(row) = 0x07; }
static void block_07_row_6(Cpu *c, u32 n) { (void)c; block_07(n, 6); }
static void block_07_row_7(Cpu *c, u32 n) { (void)c; block_07(n, 7); }
static void block_07_row_9(Cpu *c, u32 n) { (void)c; block_07(n, 9); }

/* Its length counts rows here: the top block and its neighbour in turns. */
static void checked_wall(Cpu *c, u32 n)
{
    u32 row = begin_detail(n);
    (void)c;
    V(0xF3) = block_in_column(0);
    V(0xF4) = (u8)(block_in_column(0) + (block_in_column(0) == PICK(0x65, 0x63) ? 1 : -1));
    do {
        block_in_column(row) = V(0xF3 + (row & 1));
        row++;
    } while (!(--columns_left(n) & 0x80));
}

/* Goes down behind what is there already: the left side of the last column, otherwise the right. */
static void wall_behind(Cpu *c, u32 n)
{
    u32 row = begin_detail(n), block = PICK(0xF3, 0xF4);
    (void)c;
    if (!columns_left(n)) {
        block_in_column(row) = (u8)block;
        row = (u8)(row + 1);
        if (!block_in_column(row)) {
            block_in_column(row) = (u8)(block + 1);
            row = (u8)(row + 1);
        }
    } else if (!block_in_column(row)) {
        block_in_column(row) = (u8)(block + 2);
    }
    do {
        if (!block_in_column(row)) block_in_column(row) = (u8)(block + 3);
        row = (u8)(row + 1);
    } while (row != 13);
}

/* Every other row, as long as there is wall. */
static void wall_edge(Cpu *c, u32 n)
{
    u32 row = begin_detail(n), block = PICK(0x67, 0x65);
    (void)c;
    do {
        block_in_column(row) = (u8)block;
        row = (u8)(row + 2);
    } while (block_in_column(row) == block - 2 || block_in_column(row) == block - 1);
}

/* Down to the block `end`. */
static void fill_until(u32 row, u32 block, u32 end)
{
    do {
        if (block_in_column(row) == end) return;
        block_in_column(row) = (u8)block;
        row = (u8)(row + 1);
    } while (row != 13);
}

static void left_edge(Cpu *c, u32 n)
{
    u32 row = begin_detail(n);
    (void)c;
    block_in_column(row) = PICK(0xF7, 0xF8);
    fill_until(row + 1, PICK(0xF8, 0xF9), PICK(0xEB, 0xEC));
}

static void right_edge(Cpu *c, u32 n)
{
    u32 row = begin_detail(n);
    (void)c;
    if (block_in_column(row) != PICK(0xFC, 0xFD)) block_in_column(row) = PICK(0xF9, 0xFA);
    fill_until(row + 1, PICK(0xFA, 0xFB), PICK(0xF0, 0xF1));
}

static void left_corner(Cpu *c, u32 n)
{
    u32 row = begin_detail(n), old = block_in_column(row);
    (void)c;
    if (!columns_left(n)) {
        if (!lost_levels || old != 0x68) block_in_column(row) = 0x02;
        block_in_column(row + 1) = PICK(0xED, 0xEE);
        return;
    }
    if (lost_levels) block_in_column(row) = old == 0x66 ? 0xEF : 0xEC;
    else block_in_column(row) = old == 0x68 ? 0xEE : 0xEB;
    block_in_column(row + 1) = PICK(0xEC, 0xED);
    block_in_column(12) = PICK(0x69, 0x67);
}

static void right_corner(Cpu *c, u32 n)
{
    u32 row = begin_detail(n), old = block_in_column(row), k = row;
    (void)c;
    if (columns_left(n)) {
        if (!lost_levels || old != 0x68) block_in_column(row) = 0x03;
        block_in_column(row + 1) = PICK(0xEF, 0xF0);
    } else if (lost_levels) {
        if (old != 0x66) {
            k = (u8)(row + 2);
            do {
                block_in_column(k) = 0x67;
                k = (u8)(k + 1);
            } while (k != 13);
        }
        block_in_column(row) = old == 0x66 ? 0xF3 : 0xF1;
        block_in_column(row + 1) = 0xF2;
    } else {
        block_in_column(row) = old == 0x68 ? 0xF2 : 0xF0;
        block_in_column(row + 1) = 0xF1;
        while ((k = (u8)(k + 1)) != 12) block_in_column(k + 1) = 0x69;
    }
}

/* Its length counts rows here, too. */
static void plain_wall(Cpu *c, u32 n)
{
    u32 row = begin_detail(n);
    (void)c;
    do block_in_column(row++) = PICK(0x71, 0x70); while (!(--columns_left(n) & 0x80));
}

/* ---------------------------------------------------------------- which is which */

typedef void Object(Cpu *c, u32 n);

/* By number: first the objects in rows 0 to B, then row C, the small things of rows 0 to B, row D
 * and row E. */
static Object *const smb1_objects[] = {
    vertical_pipe, style_object, row_of_bricks, row_of_solid_blocks, row_of_coins, column_of_bricks,
    column_of_solid_blocks, vertical_pipe,
    hole, pulleys, bridge_high, bridge_middle, bridge_low, hole_with_water, question_blocks_high, question_blocks_low,
    [0x16] = question_block, question_block, question_block, hidden_1up_block, brick_with_item, brick_with_item,
    brick_with_item, brick_with_coins, brick_with_item, water_pipe, empty_block, jumpspring,
    [0x22] = intro_pipe, flagpole, axe, chain, castle_bridge, enter_warp_zone, toggle_scrolling, toggle_scrolling,
    start_frenzy, start_frenzy, start_frenzy,
    [0x2E] = change_landscape,
};

static Object *const lost_levels_objects[] = {
    vertical_pipe, style_object, row_of_bricks, row_of_solid_blocks, row_of_coins, column_of_bricks,
    column_of_solid_blocks, vertical_pipe,
    hole, pulleys, bridge_high, bridge_middle, bridge_low, hole_with_water, question_blocks_high, question_blocks_low,
    [0x18] = question_block, question_block, question_block, question_block, hidden_1up_block, question_block,
    question_block, brick_with_item, brick_with_item, brick_with_item, brick_with_item, brick_with_coins,
    brick_with_item, water_pipe, empty_block, jumpspring,
    [0x28] = intro_pipe, flagpole, axe, chain, castle_bridge, enter_warp_zone, toggle_scrolling, toggle_scrolling,
    start_frenzy, start_frenzy, start_frenzy,
    [0x34] = wind_starts, wind_stops, change_landscape,
};

/* The objects of three bytes.  The Lost Levels have some more of them. */
static Object *const long_objects[64] = {
    [0x00] = endless_rope, [0x08] = balance_rope, [0x09] = no_block, [0x10] = castle, [0x14] = checked_wall,
    [0x18] = staircase, wall_behind, wall_edge, left_edge, right_edge, left_corner, right_corner, plain_wall,
    [0x20] = exit_pipe, [0x28] = flag_balls,
};
static Object *const more_long_objects[64] = {
    [0x0B] = block_60, block_61, [0x11] = block_07_row_6, block_07_row_7, block_07_row_9,
    [0x30] = pipe_from_row_1, [0x38] = pipe_from_row_4,
};

/* n: the object's slot. */
void run_object(Cpu *c, u32 n, u32 number)
{
    u32 count = lost_levels ? sizeof lost_levels_objects / sizeof *lost_levels_objects
                            : sizeof smb1_objects / sizeof *smb1_objects;
    Object *object = number >= count ? 0 : lost_levels ? lost_levels_objects[number] : smb1_objects[number];
    scratch(4) = (u8)from_rom(ROM(DecodeAreaData_Ptrs), number * 2);
    scratch(5) = (u8)from_rom(ROM(DecodeAreaData_Ptrs), number * 2 + 1);
    if (object) object(c, n);
}

void run_long_object(Cpu *c, u32 n, u32 at)
{
    u32 number = level_byte(at + 2) >> 1 & 63;
    Object *object = long_objects[number];
    if (!object && lost_levels) object = more_long_objects[number];
    memcpy(&V(0xF3), &V(0xFA), 3);
    scratch(0) = (u8)from_rom(ROM(DecodeAreaObjRow0F_Ptrs), number * 2);
    scratch(1) = (u8)from_rom(ROM(DecodeAreaObjRow0F_Ptrs), number * 2 + 1);
    if (object) object(c, n);
}

/* ---------------------------------------------------------------- glue */

BOTH_GAMES(KillEnemies, RTS, 1100)
{
    remove_enemies(reg_a(c));
    set_a(c, 0);
    c->X = 255;
    return DONE;
}

BOTH_GAMES(DecodeAreaObjRow0F, RTL, 3100)
{
    run_long_object(c, V(0x9E), c->Y);
    c->mx |= 1;
    return DONE;
}
