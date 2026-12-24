/* Super Mario Bros. 2: the nine objects: letting them appear, moving them, letting them disappear, and the
 * kinds that walk. */
#include "smb2.h"

#define enemy_list(i)        V(word(0x00CC) + (i))      /* of the area: per page its length, then pairs */
#define random_byte          V(0x0587)
#define camera_x_end         V(0x04C2)
#define camera_x_end_page    V(0x04C0)
#define off_screen_x         V(0x00ED)          /* which parts of the object are beside the screen */
#define off_screen_y         V(0x00EE)
#define screen_x             V(0x0429)
#define screen_x_page        V(0x021F)
#define screen_y             V(0x042C)
#define list_command         V(0x04B9)          /* kinds $47-$5B of the list are commands */
#define hard_hits(type)      (TABLE(Tbl11_CC8C)[type] & 8)

/* Subtraction and addition of a byte, with the carry as the CPU does it. */
static u32 sub(u32 a, u32 b) { u32 d = a - b - !left.carry; left.carry = !(d >> 31); return d & 0xFF; }
static u32 add(u32 a, u32 b) { u32 d = a + b + left.carry; left.carry = d >> 8; return d & 0xFF; }

/* What a jump through a table leaves in the scratch bytes.  Returns the address of the routine. */
u32 smb2_jump_table(u32 table, u32 entry)
{
    u32 to = table_word(rom_at(table) + 2 * entry);
    set_word(10, to);
    scratch(12) = (u8)(table >> 16);
    scratch(13) = (u8)left.y;
    left.carry = 0;
    return (table & 0xFF0000) | to;
}

/* ---------------------------------------------------------------- moving */

/* direction 0: sideways, 10: up or down */
static void move(u32 n, u32 direction)
{
    u32 i = n + direction, type = object_type(n);
    u32 speed = (V(0x003D + i) + V(0x04CD + i)) & 0xFF, sign = speed & 0x80 ? 0xFF : 0;
    u32 part = V(0x0408 + i) + (speed << 4 & 0xFF);
    u32 pixels = speed >> 4 | (sign & 0xF0);
    u32 place = V(0x0029 + i) + pixels + (part >> 8);

    V(0x0408 + i) = (u8)part;
    V(0x0029 + i) = (u8)place;
    scratch(0) = (u8)pixels;
    scratch(1) = speed << 4 & 0x7F;
    scratch(2) = (u8)sign;
    left.y = sign;
    if (!direction) {
        V(0x04A4 + n) = 0;                                  /* it has moved by itself */
        if (type != 0x1B && type != 0x0F && type != 0x10 && !horizontal_area) {
            scratch(1) = (u8)(speed << 5 | place >> 8);     /* areas that go up and down have one page */
            left.y = 0;
            left.carry = type >= 0x10;
            return;
        }
        if (type != 0x1B && type != 0x0F && type != 0x10) left.y = horizontal_area;
    }
    place = V(0x0015 + i) + sign + (place >> 8);
    V(0x0015 + i) = (u8)place;
    left.carry = place >> 8;
}
static void move_x(u32 n) { move(n, 0); }
static void move_y(u32 n) { move(n, 10); }

static void fall(u32 n)
{
    u32 speed;
    move_y(n);
    speed = object_y_speed(n);
    if (!(speed & 0x80)) {
        left.carry = speed >= 0x3E;
        if (left.carry) return;
    }
    object_y_speed(n) = (u8)(speed + 2);
}

static void move_and_fall(u32 n)
{
    if (!object_shakes(n)) move_x(n);
    fall(n);
}

void smb2_turn_around(u32 n)
{
    object_x_speed(n) = (u8)-object_x_speed(n);
    if (object_x_speed(n)) object_facing(n) ^= 3;
    move_x(n);
}

static void halve_x_speed(u32 n)
{
    u32 speed = object_x_speed(n);
    scratch(0) = (u8)speed;
    object_x_speed(n) = (u8)(speed >> 1 | (speed & 0x80));
    left.carry = speed & 1;
}

/* Where the player is: 0 to the right, 1 to the left; $0F: the distance. */
u32 smb2_player_side(u32 n)
{
    scratch(15) = (u8)sub(body_x(0), object_x(n));
    sub(body_x_page(0), object_x_page(n));
    return left.y = !left.carry;
}

static void walk_to_player(u32 n)
{
    left.y = smb2_player_side(n) + 1;
    object_facing(n) = (u8)left.y;
    object_x_speed(n) = TABLE(SetObjectWalkDirection_ObjXSpeedTable)[left.y];
    if (object_flags(n) & 0x40) {                           /* the fast ones */
        left.carry = object_x_speed(n) >> 7;
        object_x_speed(n) <<= 1;
    }
}

void smb2_set_attributes(u32 n)
{
    u32 type = left.y = object_type(n);
    object_look(n) = TABLE(Tbl11_CC45)[type] & 0x7F;
    object_flags(n) = TABLE(Tbl11_CC8C)[type];
    object_box(n) = TABLE(Tbl11_CD1A)[type];
    object_probes(n) = TABLE(Tbl11_CCD3)[type];
}

static void start_again(u32 n)
{
    object_own(n) = object_own_2(n) = object_thrown(n) = object_carried(n) = object_step(n) = 0;
    object_shakes(n) = object_touches(n) = object_waits(n) = object_timer_2(n) = 0;
    body_x_push(n + 1) = body_y_push(n + 1) = object_flashes(n) = 0;
    V(0x0477 + n) = V(0x0480 + n) = V(0x0465 + n) = V(0x0702 + n) = V(0x0D00 + n) = 0;
    object_y_speed(n) = 0;
    smb2_set_attributes(n);
    walk_to_player(n);
}

static void appear(u32 n)
{
    object_timer(n) = 0;
    start_again(n);
}

/* ---------------------------------------------------------------- the camera */

/* Which points of the object (2 or 4) are not on the screen's page. */
static void find_off_screen_x(u32 n)
{
    const u8 *offsets = TABLE2(0x97E4, 0x97D4);
    u32 type = object_type(n), camera = camera_x | (u32)camera_x_page << 8, d = 0, bits = 0;
    int i = (object_look(n) & 4) || type == 0x1A || type == 0x08 || type == 0x2D || type == 0x21 ||
        (object_flags(n) & 0x20) ? 3 : 1;

    for (; i >= 0; i--) {
        d = (object_x(n) | (u32)object_x_page(n) << 8) + offsets[i];
        set_word(14, d);
        d = (d & 0xFFFF) - camera;
        if (d >> 8 & 0xFF) bits |= TABLE(ObjAttr_97E0)[i];
    }
    off_screen_x = (u8)bits;
    left.carry = !(d >> 31);
    left.y = 0xFF;
}

/* Height of the point whose page decides if the object is below or above the screen. */
static u32 height_of(u32 type)
{
    switch (type) {
    case 0x2C: return 0x31;
    case 0x38: case 0x12: case 0x41: return 0x1F;
    case 0x1F: case 0x18: case 0x19: case 0x1C: case 0x1D: case 0x21: case 0x08: case 0x26: case 0x2D: case 0x35:
        return 0x23;
    default: return type >= 0x35 ? 0x11 : 0x10;
    }
}

/* It may come back when its place comes onto the screen again. */
static void disappear(u32 n)
{
    left.y = object_list_entry(n);
    if (!(left.y & 0x80)) enemy_list(left.y) &= 0x7F;
    object_state(n) = GONE;
    object_thrown(n) = 0;
}

/* Two lines around the screen, 48 pixels before and after it: is the object between them?
 * Every other frame. */
static int is_near(u32 place, u32 page, u32 from, u32 from_page, u32 to, u32 to_page, int upright)
{
    u32 carry;
    scratch(1) = (u8)sub(from, 0x30);
    scratch(0) = (u8)(sub(from_page, 0) + 1);
    if (upright) {
        to = add(to, 0xFF);
        carry = left.carry;
        scratch(3) = (u8)add(to, 0x30);
        to_page = add(to_page, 0);
        left.carry = carry;
        scratch(2) = (u8)(add(to_page, 0) + 1);
    } else {
        scratch(3) = (u8)add(to, 0x30);
        scratch(2) = (u8)(add(to_page, 0) + 1);
    }
    left.y = (page + 1) & 0xFF;
    left.carry = place >= scratch(1);
    if (sub(left.y, scratch(0)) & 0x80) return 0;
    left.carry = place >= scratch(3);
    return sub(left.y, scratch(2)) >> 7;
}

static void disappear_far_away(u32 n)
{
    u32 type = object_type(n);

    find_off_screen_x(n);
    if (EUROPE) {
        off_screen_y = 0;
    } else {
        u32 y = object_y(n) + ((u32)object_y_page(n) << 8) + height_of(type);
        set_word(0, y);
        off_screen_y = (u8)((y - camera_y - ((u32)camera_y_page << 8)) >> 8);
    }
    left.y = type;
    left.carry = 1;
    if (type == 0x17 || type == 0x41 || type == 0x43 || type == 0x2D) return;
    left.carry = type >= 0x2D;
    scratch(0) = n & 1;
    if ((frame ^ n) & 1) return;
    if (is_near(object_y(n), object_y_page(n), camera_y, camera_y_page, camera_y, camera_y_page, 1)) {
        if (is_near(object_x(n), object_x_page(n), camera_x, camera_x_page, camera_x_end, camera_x_end_page, 0)) return;
        left.y = type;
        if (hard_hits(type)) return;
    }
    if (!object_carried(n)) disappear(n);
}

static void find_screen_place(u32 n)
{
    u32 x = object_x(n) + ((u32)object_x_page(n) << 8) - camera_x - ((u32)camera_x_page << 8);
    u32 y = object_y(n) + ((u32)object_y_page(n) << 8) - camera_y - ((u32)camera_y_page << 8) - 1;

    left.y = object_carried(n);
    if (left.y) {
        left.y = player_picture;
        if (!left.y) {
            left.y = (character - 1) & 0xFF;
            if (left.y) y--;
        }
    }
    screen_y = (u8)y;
    if (EUROPE) V(0x07A4) = (u8)(y >> 8);
    scratch(14) = camera_x;
    scratch(15) = camera_x_page;
    screen_x = (u8)x;
    screen_x_page = (u8)(x >> 8);
    V(0x0248) = V(0x0249) = 0;
    left.carry = !(x >> 31);
}

/* ---------------------------------------------------------------- appearing */

static void next_random_byte(u32 i)
{
    u32 b;
    V(0x0585) = (u8)(V(0x0585) * 5 + 1);
    left.carry = V(0x0586) >> 7;
    b = V(0x0586) = (u8)(V(0x0586) << 1);
    if (left.carry == (b >> 5 & 1)) V(0x0586)++;
    V(0x0587 + i) = V(0x0586) ^ V(0x0585);
}

/* An entry of the list has come to the edge of the screen: object n becomes what it says. */
static void appear_from_list(Cpu *c, u32 n, u32 entry)
{
    u32 type = enemy_list(entry) & 0x3F, to, k;

    V(0x049B + n) = 0;
    scratch(12) = (u8)entry;
    if (type < 0x32 && horizontal_area) {                   /* not right beside the player */
        left.carry = 0;
        smb2_player_side(n);
        if (add(scratch(15), 0x18) < 0x30) return;
    }
    left.y = entry;
    type = enemy_list(entry) |= 0x80;
    if (type >= 0xDC) V(0x049B + n) = type &= 0x3F;         /* with a flag */
    else type &= 0x7F;
    if (type == 0x1C && V(0x04B5)) return;
    if (type == 0x17 || type == 0x1D) {                     /* there is only one of each */
        for (k = 6; k-- > 0; ) if (object_type(k) == type) { object_state(k) = GONE; break; }
    }
    object_type(n) = (u8)type;
    object_list_entry(n) = (u8)entry;
    object_state(n)++;
    to = smb2_jump_table(AT_SMB2_SpawnEnemyFromEntry_Ptrs, type);
    if (to == AT_SMB2_ObjInit_Default) appear(n);
    else smb2_call(c, to, n, to & 0xFF);
}

/* Looks through the list for one column (or, in areas that go up and down, one row) of 16 pixels: the one
 * at $05, $06. */
static void appear_in_line(Cpu *c)
{
    u32 across = horizontal_area, at = 0, page, size, i, type = 0, place = 0, end_page = scratch(6), line = scratch(5);
    int n;

    for (page = 0; page < end_page; page++) at = (at + enemy_list(at)) & 0xFF;
    scratch(0) = (u8)at;
    size = scratch(1) = enemy_list(at);
    for (i = 1; ; i += 2) {
        left.y = (at + i) & 0xFF;
        left.carry = 1;
        if (i >= size) return;
        type = enemy_list(left.y);
        if (type & 0x80) continue;                          /* is there already */
        place = enemy_list((left.y + 1) & 0xFF);
        if (line == (across ? place & 0xF0 : place << 4 & 0xF0)) break;
    }
    left.carry = type >= 0x47;
    if (type >= 0x47 && type < 0x5C) { list_command = (u8)type; return; }
    left.carry = type >= 0x5C;
    for (n = 4; object_state(n); n--) if (!n) return;       /* no place for it */
    slot = (u8)n;
    if (across) {
        object_x(n) = (u8)line;
        object_x_page(n) = (u8)end_page;
        object_y(n) = (u8)(place << 4);
        object_y_page(n) = 0;
    } else {
        object_y(n) = (u8)line;
        object_y_page(n) = (u8)end_page;
        object_x(n) = place & 0xF0;
        object_x_page(n) = 0;
    }
    appear_from_list(c, (u32)n, left.y);
}

static void appear_in_column(Cpu *c)
{
    if (in_sub_area != 2) appear_in_line(c);
}

/* The list's next line in the direction the player goes. */
static void appear_at_edge(Cpu *c)
{
    const u8 *offsets = TABLE2(0x978F, 0x977F), *pages = TABLE2(0x9791, 0x9781);
    u32 way, place;

    if (V(0x04B8)) return;
    smb2_jump_table(AT_SMB2_SpawnEnemiesAtEdge_Ptrs, horizontal_area);
    if (horizontal_area) {
        way = V(0x006E);
        place = camera_x + ((u32)camera_x_page << 8);
    } else {
        way = V(0x00D8) ? (V(0x00D8) & 3) ^ 3 : (frame & 1) + 1u;
        place = camera_y + ((u32)camera_y_page << 8);
    }
    place += offsets[way] + ((u32)pages[way] << 8);
    left.y = way;
    scratch(5) = place & 0xF0;
    scratch(6) = (u8)(place >> 8);
    left.carry = 1;
    if (scratch(6) >= 0x0A) return;
    if (horizontal_area) appear_in_column(c); else appear_in_line(c);
}

/* A new object beside object n, in the last free slot up to k.  Returns -1 if there is none, or the slot ($00). */
static int make_object(u32 n, int k)
{
    for (; object_state(k); k--) if (!k) { left.y = 0xFF; return -1; }
    object_state(k) = ALIVE;
    V(0x049B + k) = 0;
    object_type(k) = 1;
    left.carry = 1;
    object_x(k) = (u8)add(object_x(n), 5);
    object_x_page(k) = (u8)add(object_x_page(n), 0);
    object_y(k) = object_y(n);
    object_y_page(k) = object_y_page(n);
    scratch(0) = (u8)k;
    appear((u32)k);
    object_list_entry(k) = 0xFF;
    return k;
}

/* ---------------------------------------------------------------- hit, carried, thrown */

/* These return 1 if nothing else is to be done for the object in this frame. */

static int is_hit(Cpu *c, u32 n)
{
    u32 type = object_type(n);

    if (!(object_touches(n) & WAS_HIT)) return 0;
    if (object_carried(n)) player_carries = 0;
    if (hard_hits(type)) sound_0 = 0x10;
    else if (!sound_1) sound_0 = 0x34;
    left.y = type;
    left.carry = type >= 0x12;
    if (type == 0x12 && !object_thrown(n)) smb2_call(c, AT_SMB2_SpawnType41AtObject, n, 0);
    type = left.y;
    object_state(n) = DEFEATED;
    object_carried(n) = 0;
    object_look(n) &= 0xDF;
    smb2_draw_object(c, n);
    left.y = type;
    return 1;
}

static void put_at_player(Cpu *c, u32 n)
{
    const u8 *lower = TABLE2(0x9832, 0x9822);
    u32 y = body_y(0), page = body_y_page(0), carry = 0, how, type;

    object_facing(n) = (u8)((player_facing ^ 1) + 1);
    object_x(n) = body_x(0);
    object_x_page(n) = body_x_page(0);
    if (object_box(n) != 3 && object_box(n) != 2) {
        left.carry = object_box(n) > 3;
        y = sub(y, 0x0E);
        if (!left.carry) page--;
    }
    scratch(7) = (u8)page;
    if (player_picture == 4) {                              /* ducks */
        y += lower[character + (player_small ? 4 : 0)] + (player_small ? 1u : 0);
        carry = y >> 8;
        y &= 0xFF;
    }
    how = object_carried(n) + (player_small ? 7 : 0);
    y += V(0x1EFF + how);
    object_y(n) = (u8)y;
    object_y_page(n) = (u8)(scratch(7) + V(0x1F0D + how) + (y >> 8) + carry);
    type = object_type(n);
    if (object_carried(n) < 5 && type != 0x22 && type < 0x32) {
        if (!object_waits(n)) object_step(n)++;
        object_look(n) |= 0x80;
    }
    find_screen_place(n);
    if (type == 0x37) smb2_call_far(c, AT_SMB2_DrawType37FuseSprite, n, type);
    smb2_draw_object(c, n);
}

static int is_carried(Cpu *c, u32 n)
{
    if (!object_carried(n)) return 0;
    put_at_player(c, n);
    return 1;
}

/* ---------------------------------------------------------------- kinds 1 to 7: they walk */

/* Lies on the floor, at a multiple of 16 pixels. */
static void jump_from_floor(u32 n, u32 speed)
{
    u32 y = object_y(n), type = object_type(n);
    object_y_speed(n) = (u8)speed;
    left.carry = type >= 0x32;
    if (!left.carry) {
        y += 8;
        left.carry = y >> 8;
        if (left.carry) object_y_page(n)++;
    }
    object_y(n) = y & 0xF0;
}

static void walk_on(u32 n)
{
    object_look(n) &= 0x7F;
    jump_from_floor(n, 0);
}

/* The egg or bullet of a walker. */
static int throw_something(u32 n, int k)
{
    k = make_object(n, k);
    if (k < 0) return k;
    left.y = object_facing(n);
    object_x_speed(k) = TABLE2(0x982F, 0x981F)[left.y];
    object_y_speed(k) = 0;
    object_type(k) = 0x1B;
    smb2_set_attributes((u32)k);
    return k;
}

/* On the floor.  mask: how often it turns to the player, 0: never */
static void land(u32 n, u32 mask)
{
    if (!mask || (object_step(n) & mask)) {
        if (object_thrown(n)) {
            left.carry = object_y_speed(n) >= 0x1A;
            if (left.carry) {                               /* bounces */
                jump_from_floor(n, 0xF0);
                move_y(n);
                halve_x_speed(n);
                return;
            }
            start_again(n);
        }
    } else {
        start_again(n);
    }
    if (object_type(n) == 1 && object_y_speed(n) >= 4) {
        left.carry = 1;
        start_again(n);
    }
    walk_on(n);
}

static void walker_lands(u32 n)
{
    u32 type = left.y = object_type(n), when;

    V(0x0477 + n) = 0;
    left.carry = 1;
    switch (type) {
    case 2:                                                 /* jumps, and every fourth time higher */
        land(n, 0x3F);
        object_own(n)++;
        left.y = object_own(n) & 3 ? 0xF0 : 0xE0;
        object_y_speed(n) = (u8)left.y;
        move_y(n);
        return;
    case 0x09: case 0x29:
        land(n, 0x1F);
        return;
    case 0x0D:
        land(n, 0x3F);
        return;
    case 6:
        if (object_thrown(n)) { land(n, 0); return; }
        left.y = smb2_player_side(n) + 1;
        object_facing(n) = (u8)left.y;
        if (!(object_step(n) & 0x3F)) {
            object_y_speed(n) = 0xE8;
            move_y(n);
            return;
        }
        break;
    case 5: case 7:
        break;
    default:
        left.carry = type >= 6;
        land(n, 0);
        return;
    }
    if (object_shakes(n)) {
        object_step(n)--;
        if (!--object_shakes(n)) {
            throw_something(n, 5);
            if (object_type(n) == 1 && object_y_speed(n) >= 4) {
                left.carry = 1;
                start_again(n);
            }
            walk_on(n);
            return;
        }
    }
    when = n * 8 + frame;
    left.carry = when >> 7 & 1;
    if (!(when << 1 & 0xFF)) {
        if (type == 6) {
            throw_something(n, 5);
            walk_on(n);
            return;
        }
        when = (object_y(n) - 0x10u) & 0xFF;
        left.carry = when >= body_y(0);
        if (when == body_y(0)) object_shakes(n) = 0x30;
    }
    land(n, 0x7F);
}

/* In the air. */
static void walker_flies(u32 n)
{
    u32 type = object_type(n);

    if (!object_thrown(n) && type == 2) {
        object_step(n)--;
        if (!(object_y_speed(n) & 0x80)) {
            object_step(n) = 0;
        } else {
            left.y = object_own(n) & 3 ? 3 : 1;
            if (!(frame & left.y)) object_step(n) ^= 8;
        }
    } else {
        if (!object_thrown(n) && type == 6 && object_y_speed(n) == 0xFE && (random_byte & 0x80))
            throw_something(n, 5);
        object_step(n)--;
    }
    if ((type == 7 || type == 3) && !object_thrown(n) && !V(0x0477 + n)) {     /* not over an edge */
        V(0x0477 + n)++;
        smb2_turn_around(n);
    }
}

static void walk(Cpu *c, u32 n)
{
    if (is_hit(c, n)) return;
    if (V(0x0480 + n)) {
        if (object_touches(n) & TOUCH_CEILING) { disappear(n); return; }
        V(0x0480 + n)--;
        object_timer(n)++;
        object_look(n) = (object_look(n) & 0xEF) | 0x20;
        move_y(n);
        smb2_draw_object(c, n);
        return;
    }
    if (object_touches(n) & object_facing(n)) {
        smb2_turn_around(n);
        if (object_thrown(n)) { halve_x_speed(n); halve_x_speed(n); }
    }
    object_step(n)++;
    if (is_carried(c, n)) return;
    smb2_draw_object(c, n);
    if (object_type(n) == 6 && !object_thrown(n)) object_x_speed(n) = 0;
    move_and_fall(n);
    left.y = object_y_speed(n);
    if (left.y & 0x80) {
        if (object_touches(n) & TOUCH_CEILING) { object_y_speed(n) = 0; return; }
    } else if (object_touches(n) & TOUCH_FLOOR) {
        walker_lands(n);
        return;
    }
    walker_flies(n);
}

/* ---------------------------------------------------------------- other kinds */

/* Kinds $1B, $1E (thrown by others) and $27: fly straight on until they touch something. */
static void missile(Cpu *c, u32 n)
{
    if (is_hit(c, n) || is_carried(c, n)) return;
    if (object_own_2(n) | object_thrown(n)) {               /* falls */
        smb2_draw_object(c, n);
        move_and_fall(n);
        return;
    }
    if (object_y_speed(n) & 0x80) object_own_2(n) = object_y_speed(n);
    if (object_touches(n) & 3) {
        object_own_2(n) = object_touches(n) & 3;
        if (object_type(n) == 0x1B) {
            object_state(n) = DEFEATED;
            object_y(n) += 2;
        }
        smb2_turn_around(n);
        halve_x_speed(n);
        halve_x_speed(n);
    }
    move_x(n);
    smb2_draw_object(c, n);
}

/* Things that were pulled out or picked up. */
static void loose_thing(Cpu *c, u32 n)
{
    if (is_carried(c, n)) return;
    move_and_fall(n);
    if (object_type(n) == 0x37) smb2_call_far(c, AT_SMB2_DrawType37FuseSprite, n, 0x37);
    if (object_own_2(n)) {
        smb2_draw_object_tiles(n, object_own_2(n));
    } else if (object_type(n) == 0x38) {
        smb2_call(c, AT_SMB2_RenderType38, n, 0x38);
    } else {
        left.y = object_type(n);
        left.carry = left.y >= 0x38;
        smb2_draw_object_tiles(n, TABLE(ObjAttr_993B)[left.y]);
    }
}

/* Kind $37, a bomb with its fuse, and others that bounce like it. */
static void bomb(Cpu *c, u32 n)
{
    u32 touches, speed;

    smb2_object_touches_level(n, 0);
    touches = object_touches(n);
    if (touches & object_facing(n)) {
        smb2_turn_around(n);
        halve_x_speed(n);
        halve_x_speed(n);
        halve_x_speed(n);
    }
    if (touches & TOUCH_FLOOR) {
        speed = object_y_speed(n);
        if (speed >= 9) {
            left.y = speed >> 4;
            jump_from_floor(n, TABLE2(0x9819, 0x9809)[left.y]);
            move_y(n);
            halve_x_speed(n);
        } else {
            jump_from_floor(n, 0);
            if (!scratch(11)) object_x_speed(n) = 0;        /* unless it lies on a conveyor belt */
        }
    }
    if (object_type(n) == 0x37) {
        if (!object_timer(n)) {
            left.y = object_carried(n);
            if (left.y) player_carries = object_carried(n) = 0;
            smb2_call(c, AT_SMB2_StartObjectExplode, n, 0);
            return;
        }
        if (object_timer(n) < 0x40) object_flashes(n) = frame;
    }
    loose_thing(c, n);
}

/* Kinds $39 and $3A: blocks and the like: they lie still until the player throws them. */
static void block(Cpu *c, u32 n)
{
    u32 type = object_type(n), touches, speed;

    if (is_carried(c, n)) return;
    smb2_draw_object(c, n);
    smb2_object_touches_level(n, type >= 0x3A ? 0 : 4);
    if (!object_thrown(n)) return;
    move_and_fall(n);
    touches = object_touches(n);
    if (touches & 3) {
        u32 x = object_x(n) + 8 + left.carry;
        object_x_speed(n) = 0;
        object_x(n) = x & 0xF0;
        left.carry = x >> 8;
        if (horizontal_area) object_x_page(n) = (u8)add(object_x_page(n), 0);
    }
    left.y = object_y_speed(n);
    if ((left.y & 0x80) || !(touches & TOUCH_FLOOR)) return;
    if (scratch(14) == 0x26 && object_x_speed(n)) {
        jump_from_floor(n, 0x14);
        return;
    }
    if (type == 0x3A) {
        V(0x04C5) = 0x20;                                   /* everything trembles */
        sound_3 = 9;
        object_state(n) = 8;
        object_timer(n) = 0x18;
        return;
    }
    speed = object_x_speed(n);
    left.carry = 0;
    if (object_y_speed(n) < 0x16) {
        speed = speed & 0x80 ? 0x100 - speed : speed;
        left.carry = speed >= 0x30;
        if (left.carry) {                                   /* slides on */
            object_x_speed(n) = object_x_speed(n) & 0x80 ? 0xD1 : 0x2F;
            return;
        }
        jump_from_floor(n, 0);                              /* becomes a part of the level again */
        smb2_call_far(c, AT_SMB2_SetTileAtObject, n, object_own(n));
        disappear(n);
        return;
    }
    jump_from_floor(n, 0);
    jump_from_floor(n, 0xF5);
    move_y(n);
    halve_x_speed(n);
}

/* ---------------------------------------------------------------- every frame */

static void run_kind(Cpu *c, u32 n)
{
    u32 to = smb2_jump_table(AT_SMB2_RunObjectMain_Ptrs, object_type(n));

    switch (to) {
    case AT_SMB2_ObjMain_Walker: smb2_object_touches_level(n, 0); walk(c, n); break;
    case AT_SMB2_ObjMain_1B: smb2_object_touches_level(n, 0); missile(c, n); break;
    case AT_SMB2_ObjMain_32: loose_thing(c, n); break;
    case AT_SMB2_ObjMain_37: bomb(c, n); break;
    case AT_SMB2_ObjMain_39: block(c, n); break;
    default:
        smb2_call(c, to, n, to & 0xFF);
    }
}

static void lives(Cpu *c, u32 n)
{
    u32 type;

    V(0x04A4 + n) = 1;
    if ((u8)(object_thrown(n) - 1) < 0x1F) object_thrown(n)++;
    disappear_far_away(n);
    type = object_type(n);
    if (player_state != CHANGES_SIZE && (V(0x00D8) & 4)) {  /* the screen moves up or down */
        if (type == 0x18 && (object_touches(n) & TOUCH_CEILING)) return;
        smb2_draw_object(c, n);
        return;
    }
    if (player_state == CHANGES_SIZE || (time_stopped ? type != 0x1A && type != 0x08 : object_waits(n))) {
        if (type < 0x32 ? type != 0x2B && type != 0 : type == 0x41) {           /* does not move */
            left.carry = type >= (type < 0x32 ? 0x32 : 0x41);
            if (is_hit(c, n)) return;
            if (object_thrown(n) && player_state != CHANGES_SIZE) move_and_fall(n);
            if (object_carried(n)) {
                object_step(n)--;
                put_at_player(c, n);
                return;
            }
            smb2_object_contacts(c, n);
            if (object_type(n) == 0x18 && (object_touches(n) & TOUCH_CEILING)) return;
            smb2_draw_object(c, n);
            return;
        }
    }
    if (object_x_speed(n)) object_facing(n) = object_x_speed(n) & 0x80 ? 2 : 1;
    left.y = type;
    if (!(TABLE(Tbl11_CC45)[type] & 0x20)) {
        object_look(n) &= 0xDF;                             /* in front of the background again, unless... */
        V(0x0712) = player_small ? 4 : 6;
        if (object_carried(n) >= V(0x0712) && !V(0x0D00 + n) &&
            ((type == 9 && (object_touches(n) & TOUCH_FLOOR)) || (TABLE(Tbl11_CC45)[type] & 0x80)) && !V(0x04EF))
            object_look(n) = (object_look(n) | 0x20) & 0xEF;
    }
    run_kind(c, n);
    if (!horizontal_area && object_type(n) == 0x0F && screen_x >= 0xF4) return;
    if (!(object_y_page(n) & 0x80) && screen_y >= 0xE8) return;
    smb2_object_contacts(c, n);
}

/* A defeated one falls out of the picture. */
static void falls_out(Cpu *c, u32 n)
{
    u32 y;

    smb2_object_contacts(c, n);
    disappear_far_away(n);
    if (V(0x00D8) & 4) { smb2_draw_object(c, n); return; }
    if (!object_state(n)) {                                 /* it is out */
        if (V(0x049B + n)) {
            smb2_call(c, AT_SMB2_OnFlaggedObjectDefeated, n, V(0x049B + n));
            return;
        }
        if (object_type(n) != 0x1B && ++V(0x04AD) >= 8) {   /* every eighth leaves a small heart */
            V(0x04AD) = 0;
            object_state(n) = object_look(n) = ALIVE;
            object_flags(n) = 7;
            object_type(n) = 0;
            y = object_y(n) + ((u32)object_y_page(n) << 8) - SPEED(0x60, 0x50);
            object_y(n) = (u8)y;
            object_y_page(n) = (u8)(y >> 8);
            left.y = V(0x04AD);
            object_list_entry(n) = 0xFF;
            return;
        }
    }
    object_look(n) |= 0x80;
    smb2_draw_object(c, n);
    move_and_fall(n);
}

static void count_down(u32 n)
{
    if (object_state(n) >= DEFEATED || object_type(n) >= 0x32 || !time_stopped) {
        if (object_timer(n)) object_timer(n)--;
        if (object_timer_2(n)) object_timer_2(n)--;
    }
    if (object_flashes(n)) object_flashes(n)--;
    if (object_waits(n) && (frame & 1)) object_waits(n)--;
}

void smb2_update_objects(Cpu *c)
{
    const u8 *sprites = TABLE2(0xCC23, 0xCCED);
    u32 to, end;
    int n;

    appear_at_edge(c);
    if (time_stopped) {
        if (!(frame & 0x1F) && !V(0x079C)) sound_0 = 0x2F;
        if (frame & 1) time_stopped--;
    }
    end = camera_x + ((u32)camera_x_page << 8) + 0xFF;
    camera_x_end = (u8)end;
    camera_x_end_page = (u8)(end >> 8);
    for (n = 8; n >= 0; n--) {
        slot = (u8)n;
        /* The original means to take 0x20 for objects of kind $38, but compares the wrong register. */
        if (object_carried(n) && V(0x04BE) < 0x19) set_word(0x02F6, 0x70);
        else set_word(0x02F6, table_word(sprites + ((((u32)n + turn) & 0xFF) << 1 & 0xFF)));
        count_down((u32)n);
        next_random_byte(0);
        next_random_byte(1);
        find_screen_place((u32)n);
        to = smb2_jump_table(AT_SMB2_RunObjectState_Ptrs, object_state(n));
        if (to == AT_SMB2_ObjState_Alive) lives(c, (u32)n);
        else if (to == AT_SMB2_ObjState_Defeated) falls_out(c, (u32)n);
        else if (object_state(n)) smb2_call(c, to, (u32)n, to & 0xFF);
    }
    if (in_sub_area || !list_command) return;
    left.carry = 1;
    to = smb2_jump_table(AT_SMB2_UpdateObjects_Ptrs, list_command - 0x47u);
    smb2_call(c, to, 0xFF, to & 0xFF);
}

/* ================================================================ glue */

static void enter(const Cpu *c) { left.y = c->Y; left.carry = c->CF; }
static u32 leave(Cpu *c) { c->Y = left.y; c->CF = left.carry; return DONE; }
/* Goes back to the caller of the caller. */
static void end_caller(Cpu *c) { c->S += 2; }

ROUTINE(SMB2_RunObjects, RTL, 90000)
{
    if (!V(0x04AE)) { set_a(c, 0); return AT_SMB2_InitAreaObjects; }
    enter(c);
    smb2_update_objects(c);
    c->X = 0xFF;
    return leave(c);
}

ROUTINE(SMB2_SpawnEnemiesInColumn, RTS, 1500) { enter(c); appear_in_column(c); c->X = slot; return leave(c); }
ROUTINE(SMB2_SpawnEnemiesInRow, RTS, 1000) { enter(c); appear_in_line(c); c->X = slot; return leave(c); }
ROUTINE(SMB2_UpdateRandomBytes, RTS, 960) { next_random_byte(0); next_random_byte(1); left.y = 1; return leave(c); }
ROUTINE(SMB2_CalcObjectScreenPos, RTS, 620) { find_screen_place(c->X); return leave(c); }
ROUTINE(SMB2_CalcObjectOffscreenBits, RTS, 1100) { find_off_screen_x(c->X); return leave(c); }
ROUTINE(SMB2_DespawnIfOffscreen, RTS, 2900) { enter(c); disappear_far_away(c->X); return leave(c); }
ROUTINE(SMB2_DespawnObject, RTS, 260) { enter(c); disappear(c->X); return leave(c); }
ROUTINE(SMB2_ApplyObjectPhysicsX, RTS, 970) { if (c->X < 10) move_x(c->X); else move_y(c->X - 10); c->X = slot; return leave(c); }
ROUTINE(SMB2_ApplyObjectPhysicsY, RTS, 920) { move_y(c->X); c->X = slot; return leave(c); }
ROUTINE(SMB2_ApplyObjectPhysicsXY, RTS, 1900) { move_x(c->X); move_y(slot); c->X = slot; return leave(c); }
ROUTINE(SMB2_MoveObjectWithGravity, RTS, 2300) { move_and_fall(c->X); c->X = slot; return leave(c); }
ROUTINE(SMB2_MoveObjectYWithGravity, RTS, 1200) { fall(c->X); c->X = slot; return leave(c); }
ROUTINE(SMB2_TurnObjectAround, RTS, 1300) { smb2_turn_around(c->X); c->X = slot; return leave(c); }
ROUTINE(SMB2_HalveObjectXSpeed, RTS, 200) { enter(c); halve_x_speed(c->X); return leave(c); }
ROUTINE(SMB2_GetPlayerSide, RTS, 220) { enter(c); smb2_player_side(c->X); return leave(c); }
ROUTINE(SMB2_ObjectFacePlayer, RTS, 500) { enter(c); walk_to_player(c->X); return leave(c); }
ROUTINE(SMB2_SetObjectAttributes, RTS, 360) { enter(c); smb2_set_attributes(c->X); return leave(c); }
ROUTINE(SMB2_ResetObjectVars, RTS, 1550) { enter(c); start_again(c->X); return leave(c); }
ROUTINE(SMB2_ObjInit_Default, RTS, 1600) { enter(c); appear(c->X); return leave(c); }
ROUTINE(SMB2_LandObject, RTS, 260) { enter(c); jump_from_floor(c->X, 0); return leave(c); }
ROUTINE(SMB2_SetObjectYSpeedAndSnap, RTS, 250) { enter(c); jump_from_floor(c->X, reg_a(c)); return leave(c); }

/* The sign tells if there was a free slot. */
static u32 made(Cpu *c, int k) { set_nz(c, k < 0 ? 0xFF : slot); c->X = slot; return leave(c); }
ROUTINE(SMB2_SpawnChildObject, RTS, 1500) { enter(c); return made(c, make_object(c->X, 5)); }
ROUTINE(SMB2_SpawnChildObject_Slot8, RTS, 1500) { enter(c); return made(c, make_object(c->X, 8)); }
ROUTINE(SMB2_SpawnChildWithSpeed, RTS, 1500) { enter(c); return made(c, throw_something(c->X, 5)); }
ROUTINE(SMB2_SpawnChildWithSpeed_Slot8, RTS, 1500) { enter(c); return made(c, throw_something(c->X, 8)); }

ROUTINE(SMB2_CheckObjectHit, RTS, 110)
{
    enter(c);
    if (is_hit(c, c->X)) end_caller(c);
    c->X = slot;
    return leave(c);
}

ROUTINE(SMB2_CheckObjectCarried, RTS, 90)
{
    if (!object_carried(c->X)) return DONE;
    end_caller(c);
    return AT_SMB2_PutObjectAtPlayer;
}

ROUTINE(SMB2_CheckObjectThrown, RTS, 90)
{
    if (!object_thrown(c->X)) return DONE;
    end_caller(c);
    return AT_SMB2_DrawAndMoveObject;
}

ROUTINE(SMB2_PutObjectAtPlayer, RTS, 7000)
{
    enter(c);
    put_at_player(c, c->X);
    c->X = slot;
    return leave(c);
}

ROUTINE(SMB2_ObjMain_Walker, RTS, 17500)
{
    enter(c);
    smb2_object_touches_level(c->X, 0);
    walk(c, c->X);
    c->X = slot;
    return leave(c);
}

ROUTINE(SMB2_ObjMain_37, RTS, 16000) { enter(c); bomb(c, c->X); c->X = slot; return leave(c); }
ROUTINE(SMB2_ObjMain_32, RTS, 7000) { enter(c); loose_thing(c, c->X); c->X = slot; return leave(c); }

ROUTINE(SMB2_ObjMain_WalkerNoTiles, RTS, 9000)
{
    enter(c);
    walk(c, c->X);
    c->X = slot;
    return leave(c);
}
