/* Super Mario Bros. / The Lost Levels: the list of enemies in a level.
 *
 * $FD points at the list of the area.  An entry is two bytes:
 *     xxxxyyyy  column and row
 *     pheeeeee  p: first on the next page, h: only in hard mode, e: which enemy
 * Row 15 is no enemy but sets the page.  Row 14 has a third byte and says where the next pipe or
 * vine leads, for one world.  $FF ends the list. */
#include "smb1.h"

#define list                 (word(0x00FD) | (u32)V(0x00FF) << 16)
#define list_position        V(0x0739)
#define list_page            V(0x073A)
#define page_is_set          V(0x073B)          /* the entry has turned the page already */
#define queued_enemy         V(0x06CD)
#define hard_enemies         V(0x06CC)
#define next_area            V(0x0750)
#define next_area_page       V(0x0751)

enum { ROW_AREA = 14, ROW_PAGE = 15, POWER_UP = 0x2E, FIRST_GROUP = 0x37, LAST_GROUP = 0x3E, GREEN_KOOPA_1 = 2, GOOMBA = 6 };

static u32 skip_entry(u32 bytes)
{
    list_position = (u8)(list_position + bytes);
    page_is_set = 0;
    return DONE;
}

/* Where pipes and vines lead from here on, if the entry is for this world. */
static u32 read_area_entry(u32 entry, int lost_levels)
{
    u32 for_world = rom8(entry + 2) >> 5;
    if (lost_levels && V(0x07FB)) for_world += 9;               /* worlds A to D */
    if (for_world == world || (lost_levels && world == 8)) {
        next_area = rom8(entry + 1);
        next_area_page = rom8(entry + 2) & 31;
    }
    return skip_entry(3);
}

/* Puts the next enemy of the list into slot n when it is about to come into view.  Slots from
 * `power_up_slots` on are kept free for power-ups.  Returns what still has to run. */
static u32 fill_slot(Cpu *c, u32 n, u32 power_up_slots, int lost_levels, u32 place_enemy)
{
    u32 limit = (((right_edge_page << 8 | right_edge_x) + 0x30) & 0xFFF0), entry, first, second, row, x, id;

    for (;;) {
        if (queued_enemy) {
            enemy_id(n) = queued_enemy;
            enemy_active(n) = 1;
            enemy_state(n) = 0;
            queued_enemy = 0;
            return tables->init_enemy;
        }
        entry = list + list_position;
        first = rom8(entry);
        if (first == 0xFF) return tables->frenzy;
        second = rom8(entry + 1);
        row = first & 15;
        if (row != ROW_AREA && n >= power_up_slots && (second & 0x3F) != POWER_UP) return DONE;

        scratch(7) = (u8)limit;
        scratch(6) = (u8)(limit >> 8);
        if ((second & 0x80) && !page_is_set) { page_is_set = 1; list_page++; }
        if (row != ROW_PAGE || page_is_set) break;
        list_page = second & 0x3F;
        list_position += 2;
        page_is_set = 1;
    }

    enemy_page(n) = list_page;
    enemy_x(n) = first & 0xF0;
    x = (u32)list_page << 8 | (first & 0xF0);
    if (x < (u32)(right_edge_page << 8 | right_edge_x))             /* already passed */
        return row == ROW_AREA ? read_area_entry(entry, lost_levels) : skip_entry(2);
    if (x > limit) return tables->frenzy;                       /* not yet */
    enemy_y_high(n) = 1;
    enemy_y(n) = (u8)(first << 4);
    if (row == ROW_AREA) return read_area_entry(entry, lost_levels);
    if ((second & 0x40) && !hard_enemies) return skip_entry(2);

    id = second & 0x3F;
    c->Y = (list_position + 1) & 255;
    if (id >= FIRST_GROUP && id <= LAST_GROUP) { set_a(c, id); return tables->enemy_group; }
    if (id == GOOMBA && hard_mode) id = GREEN_KOOPA_1;
    set_a(c, id);
    return place_enemy;
}

/* ================================================================ glue */

/* The checks of a castle maze, at the start of its pages, are still generated code. */
#define IN_MAZE (V(0x0745) && !V(0x0726))

ROUTINE(SMB1_ProcLoopCommand, RTS, 400)
{
    if (IN_MAZE) return GENERATED;
    tables = &smb1_tables;
    return fill_slot(c, c->X, 8, 0, AT_SMB1_ProcessEnemyData_SetEnemyID);
}

ROUTINE(SMBLL_ProcLoopCommand, RTS, 400)
{
    if (IN_MAZE) return GENERATED;
    tables = &smbll_tables;
    return fill_slot(c, c->X, 5, 1, AT_SMBLL_ProcLoopCommand_Test_3);
}
