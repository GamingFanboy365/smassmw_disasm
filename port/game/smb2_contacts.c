/* Super Mario Bros. 2: what happens when an object touches the player or another object. */
#include "smb2.h"

#define gap_x                V(0x0426)          /* negative: how far the rectangles overlap */
#define gap_y                V(0x0427)
#define moved_itself(n)      (!V(0x04A4 + (n)))
#define hits_left(n)         V(0x0465 + (n))
#define hurt_time            V(0x0085)          /* the player flashes and cannot be hurt */
#define body_facing(b)       V(0x006E + (b))
#define contact              scratch(15)        /* sides on which a body meets the object, as in body_touches */
enum { BOX_OF_EXPLOSION = 6 };

/* ---------------------------------------------------------------- hits */

static void hit_sound(u32 b)
{
    if (b && object_type(b - 1) == 0x2C && !hits_left(b - 1)) {
        music = 0xF0;
        sound_3 = 0x47;
    } else {
        sound_3 = 0x28;
    }
}

/* Something hits object body b; object n is what hits.  Returns 1 if that was the last hit it could take. */
static int hit_object(u32 b, u32 n)
{
    u32 k = b - 1;
    if (object_timer_2(k) | object_flashes(k)) return 0;
    if (object_flags(k) & 8) hit_sound(b);
    if (!(--hits_left(k) & 0x80)) {
        object_flashes(k) = 0x21;
        object_waits(k) = 0x10;
        hit_sound(b);
        return 0;
    }
    body_touches(b) |= WAS_HIT;
    body_y_speed(b) = 0xE0;
    body_x_speed(b) = object_x_speed(n);
    return 1;
}

static void hit_and_slow_down(u32 b, u32 n)
{
    u32 speed;
    if (!hit_object(b, n)) return;
    /* A quarter of the speed, but the second shift takes its sign from bit 6. */
    speed = body_x_speed(b);
    body_x_speed(b) = (u8)((speed & 0x40) << 1 | (speed & 0x80) >> 1 | speed >> 2);
}

static void hurt_player(Cpu *c, u32 n)
{
    if (hurt_time) return;
    if (health >= 0x10) {
        health -= 0x10;
        hurt_time = 0x7F;
        body_x_speed(0) = body_y_speed(0) = 0;
        left.y = 0;
        if (health >= 0x10) {                               /* pushed away */
            body_x_speed(0) = (u8)((V(0x0428) - V(0x0429)) << 2);
            body_y_speed(0) = 0xC0;
        }
        sound_0 = 0x33;
        return;
    }
    if (object_type(n) < 0x0F) {
        left.carry = 0;
        if (smb2_player_side(n) + 1 != object_facing(n)) smb2_turn_around(n);
    }
    body_y_speed(0) = 0xC0;
    V(0x0082) = 0x20;
    object_waits(n) = 0x10;
    left.y = n;
    smb2_call_far(c, AT_SMB2_KillPlayer, 0, 0x10);
}

/* ---------------------------------------------------------------- solid objects */

/* The player or an object, body b, runs into object n or lands on it. */
static void meet(u32 b, u32 n)
{
    u32 y, side, lower;

    contact = 0;
    if (gap_y < 0xF4) {                                     /* from the side */
        side = (object_x(n) - body_x(b)) & 0x80 ? TOUCH_LEFT : TOUCH_RIGHT;
        contact = (u8)side;
        left.y = side;
        if (side & body_facing(b)) {
            left.y = n;
            if (moved_itself(n)) body_x_push(b) = object_x_speed(n);
        }
        return;
    }
    left.y = b ? n : player_ducks;
    lower = object_y(n);
    if (!b) lower -= TABLE(PlayerPhysics_AB45)[player_ducks];
    if ((lower - body_y(b)) & 0x80) {                       /* from below */
        if (body_y_speed(b)) {
            if (!(body_y_speed(b) & 0x80)) return;
            left.y = n;
            if (object_type(n) == 0x36) return;
        }
        left.y = n;
        if (object_type(n) == 0x44 || object_type(n) == 0x39) return;
        contact = TOUCH_CEILING;
    } else {
        left.y = n;
        if (body_y_speed(b) & 0x80) {
            if (!(object_y_speed(n) & 0x80)) return;
        } else if (moved_itself(n)) {
            body_x_push(b) = object_x_speed(n);
        }
        gap_y++;
        y = body_y(b) + ((u32)body_y_page(b) << 8) + gap_y - (gap_y & 0x80 ? 0x100 : 0);
        body_y(b) = (u8)y;
        body_y_page(b) = (u8)(y >> 8);
        left.y = gap_y & 0x80 ? 0xFF : 0;
        if (body_y_speed(b) & 0x80) return;
        contact = TOUCH_FLOOR;
        left.y = n;
    }
    if (moved_itself(n)) body_y_push(b) = object_y_speed(n);
    body_y_speed(b) = 0x10;
    body_y_part(b) = 0;
    if (b) object_step(b - 1)++; else V(0x009E)++;
}

/* Between the object and the level: 1 from above and below, 2 from both sides, 0 no. */
static u32 is_squeezed(u32 b)
{
    u32 all = body_touches(b) | contact;
    return left.y = (all & 12) == 12 ? 1 : (all & 3) == 3 ? 2 : 0;
}

/* The player stands on object n, and perhaps lifts it. */
static void stand_on(Cpu *c, u32 n)
{
    player_in_air = 0;
    object_touches(n) |= 0x20;
    if ((object_flags(n) & 2) || !(buttons_new & 0x40) || player_carries || player_ducks) return;
    object_touches(n) = 0;
    carried_slot = (u8)n;
    object_shakes(n) = 0;
    object_carried(n) = 7;
    player_state = LIFTS;
    V(0x078C) = 0;
    V(0x0082) = 6;
    player_picture = 8;
    player_carries++;
    sound_3 = 0x3C;
    if (object_type(n) == 0x12) smb2_call(c, AT_SMB2_SpawnType41AtObject, n, 0x12);
}

void smb2_stop_player_at_wall(void)
{
    u32 wall = TABLE(ClearPlayerSpeedIntoWall_Table)[body_facing(0)];
    if ((body_x_speed(0) ^ wall) & 0x80) body_x_speed(0) = 0;
    if ((body_x_push(0) ^ wall) & 0x80) body_x_push(0) = 0;
    body_x_part(0) = 0;
    left.y = body_facing(0);
}

/* ---------------------------------------------------------------- the five groups of objects */

/* Enemies.  With another object: the one that was thrown or explodes hits the other one. */
static void enemy_meets_object(u32 b, u32 n)
{
    left.y = n;
    if (object_flashes(n) | object_flashes(b - 1)) return;
    if (!object_thrown(n) && object_state(n) != EXPLODES) {
        u32 other = b - 1;
        b = n + 1;
        left.y = n = other;
        if (object_state(n) != EXPLODES && (!object_thrown(n) || (body_touches(b) & WAS_HIT))) return;
    }
    if (!(object_timer_2(n) | object_flashes(n))) {
        if (object_flags(n) & 8) hit_sound(b);
        if (!(--hits_left(n) & 0x80)) {
            hit_sound(b);
            object_flashes(n) = 0x21;
            object_waits(n) = 0x10;
        } else {
            object_touches(n) |= WAS_HIT;
            object_y_speed(n) = 0xE0;
            scratch(0) = object_x_speed(n) = (u8)(object_x_speed(n) >> 1 | (object_x_speed(n) & 0x80));
        }
    }
    if (object_type(b - 1) < 0x32 && body_state(b) != DEFEATED) hit_object(b, n);
}

static void enemy_meets_player(Cpu *c, u32 n)
{
    u32 type = object_type(n);

    left.y = n;
    if ((V(0x00ED) & 8) || player_state == GOES_DOWN) return;
    switch (type) {
    case 0x00:                                              /* a small heart */
        object_state(n) = GONE;
        if (health != 0x0F) sound_3 = 0x3B;
        left.y = V(0x04C4);
        health += 0x10;
        left.carry = health >= TABLE(RefillPlayerHealth_HealthTable)[left.y];
        if (left.carry) smb2_call_far(c, AT_SMB2_RefillPlayerHealth, 0, health);
        return;
    case 0x17:
        left.y = V(0x0595);
        if (left.y) return;
        break;
    case 0x45:                                              /* a star */
        star_time = SPEED(0x3F, 0x32);
        music = 0x0D;
        object_state(n) = GONE;
        return;
    case 0x28:
        if (object_own(n) >= 0xDC) return;
        if (star_time) {
            object_own(n) = 0xDC;
            object_y_speed(n) = 0;
            return;
        }
        break;
    case 0x2C:
        if (object_own_2(0)) return;                        /* whatever slot it is in itself */
        type = 0;
        break;
    }
    if (star_time) {
        if (type == 0x27 || type == 0x20) {
            object_flags(n) = 0;
            left.y = star_time;
            smb2_call(c, AT_SMB2_VanishObjectWithSound0F, n, 0);
            left.y = n;
            return;
        }
        left.carry = type >= 0x20;
        object_x_speed(n) = TABLE(ObjContact_00_ObjXSpeedTable)[smb2_player_side(n)];
        object_y_speed(n) = 0xE0;
        object_touches(n) |= WAS_HIT;
        left.y = n;
        return;
    }
    left.y = n;
    if (object_state(n) == EXPLODES || (object_flags(n) & 1)) { hurt_player(c, n); return; }
    meet(0, n);
    if (!contact) return;
    if (contact & 0x0B) hurt_player(c, n); else stand_on(c, n);
}

/* Things to throw. */
static void thing_meets_player(Cpu *c, u32 n)
{
    left.y = n;
    if (object_state(n) == EXPLODES) {
        if (!star_time) hurt_player(c, n);
        return;
    }
    meet(0, n);
    if (contact & TOUCH_CEILING) {
        if (player_carries) return;
        carried_slot = (u8)n;
        object_carried(n) = 1;
        player_carries++;
        left.y = n;
    }
    if (contact & TOUCH_FLOOR) stand_on(c, n);
}

static void thing_meets_object(u32 b, u32 n)
{
    u32 k = b - 1, type = object_type(k);

    left.y = n;
    if (type == 0x2C) {
        if (!object_timer(k)) return;
        object_state(n) = GONE;
        hit_object(b, n);
        object_flashes(k) = 0x60;
        object_waits(k) = 0x30;
        if (!hits_left(k)) V(0x04FB)++;
        return;
    }
    if (type >= 0x32) return;
    if (type == 0x11) {
        object_state(n) = VANISHES;
        object_timer(n) = 0x1E;
        return;
    }
    if (object_state(n) == EXPLODES) { hit_object(b, n); return; }
    if (object_type(n) != 0x35) {
        object_y_speed(n) = 0xE8;
        scratch(0) = (u8)b;
        object_x_speed(n) = object_x_speed(n) & 0x80 ? 0xE8 : 0x18;
    }
    hit_and_slow_down(b, n);
}

/* Solid ones. */
static void block_meets_object(u32 b, u32 n)
{
    left.y = n;
    if (object_type(n) == 0x3D && (object_touches(n) & TOUCH_FLOOR)) return;
    if (!object_thrown(n)) {
        meet(b, n);
        if (contact & body_facing(b)) smb2_turn_around(b - 1);
        if (!is_squeezed(b)) return;
        left.y = n;
    }
    hit_and_slow_down(b, n);
}

static void block_meets_player(Cpu *c, u32 n)
{
    u32 speed;

    object_touches(n) |= 0x40;
    meet(0, n);
    if (contact & body_facing(0)) smb2_stop_player_at_wall();
    if (contact & TOUCH_FLOOR) stand_on(c, n);
    if (is_squeezed(0) != 1) return;
    left.y = n;
    speed = object_y_speed(n);
    if (!speed) return;
    left.y = speed >> 7;
    if (!(contact & TABLE(ObjContact_02_Table)[left.y])) return;
    left.y = n;
    object_y_speed(n) = (u8)-speed;
    player_ducks = 1;
    V(0x078C) = 0;
    player_picture = 4;
    V(0x0082) = 0x10;
}

static void enter_door(Cpu *c)
{
    if ((buttons_new & 8) && (body_touches(0) & TOUCH_FLOOR) && gap_x < 0xFA)
        smb2_call(c, AT_SMB2_ObjContact_EnterDoor, 0, 0);
}

static void contact_with(Cpu *c, u32 b, u32 n)
{
    u32 to;

    left.y = 0xFE;
    if (!b && player_carries && carried_slot == n) return;
    left.y = object_type(n);
    to = smb2_jump_table(AT_SMB2_DispatchObjectContact_Ptrs, V(0x120B + left.y));
    switch (to) {
    case AT_SMB2_ObjContact_00: if (b) enemy_meets_object(b, n); else enemy_meets_player(c, n); break;
    case AT_SMB2_ObjContact_01: if (b) thing_meets_object(b, n); else thing_meets_player(c, n); break;
    case AT_SMB2_ObjContact_02: if (b) block_meets_object(b, n); else block_meets_player(c, n); break;
    case AT_SMB2_ObjContact_03: if (b) { left.y = n; hit_and_slow_down(b, n); } break;
    case AT_SMB2_ObjContact_EnterDoor: if (!b) enter_door(c); break;
    }
}

/* ---------------------------------------------------------------- rectangles */

/* The rectangle of body b goes to scratch bytes 1 to 12: every second one, for the object from 1 and for
 * the other body from 2 on: page of X, page of Y, X, Y, width, height. */
static void put_box(u32 b, u32 box, u32 to)
{
    u32 right = V(0x1100 + box), down = V(0x1114 + box), x, y;

    x = body_x(b) + right;
    y = body_y(b) + down;
    scratch(0) = down & 0x80 ? 0xFF : 0;
    scratch(to) = horizontal_area ? (u8)(body_x_page(b) + (right & 0x80 ? 0xFF : 0) + (x >> 8)) : 0;
    scratch(to + 2) = (u8)(body_y_page(b) + scratch(0) + (y >> 8));
    scratch(to + 4) = (u8)x;
    scratch(to + 6) = (u8)y;
    scratch(to + 8) = V(0x1128 + box);
    scratch(to + 10) = V(0x113C + box);
}

/* Do they overlap in one direction (0 across, 2 down)?  The left or upper one's size counts. */
static int overlaps(u32 way)
{
    u32 size = way + 10, gap, far = way || horizontal_area ? 0xFFFF : 0xFF;

    gap = (u32)(scratch(way + 5) - scratch(way + 6)) + ((u32)(scratch(way + 1) - scratch(way + 2)) << 8);
    if (gap & (far + 1) >> 1) { gap = -gap; size--; }
    gap &= far;
    if (far == 0xFFFF) scratch(way + 6) = (u8)gap;
    if (gap >= scratch(size)) return 0;
    V(0x0426 + way / 2) = (u8)(gap - scratch(size));
    return 1;
}

/* Alive, or on its way after a throw. */
static int is_there(u32 n)
{
    left.y = object_type(n);
    if (left.y != 0x1E && left.y != 0x1A) {
        left.y = object_thrown(n);
        if (left.y) return 1;
    }
    return object_state(n) == ALIVE;
}

/* May the body be touched at all?  Returns the number of its rectangle or -1. */
static int box_of(u32 b, u32 n)
{
    u32 k = b - 1, state = body_state(b);

    if (!b) {
        if (V(0x04C8) || scenes_stop || state >= LIFTS) return -1;
        left.y = n;
        if (object_thrown(n) && object_thrown(n) < 0x20) return -1;
        return player_ducks;
    }
    left.y = n;
    if (object_state(n) != EXPLODES && (object_flags(n) & 4)) return -1;
    if (state == EXPLODES) return BOX_OF_EXPLOSION;
    if (state != WOBBLES && !is_there(k)) return -1;
    if (object_carried(k) || (object_touches(k) & WAS_HIT) || (object_flags(k) & 4)) return -1;
    return object_box(k);
}

/* Object n against the player and all objects in slots before it. */
void smb2_object_contacts(Cpu *c, u32 n)
{
    u32 state = object_state(n), height;
    int b, box;

    body_x_push(n + 1) = 0;
    object_touches(n) &= 0x0F;
    if (state == EXPLODES) {
        box = BOX_OF_EXPLOSION;
    } else {
        if (state != WOBBLES && !is_there(n)) return;
        if (object_carried(n)) return;
        box = object_box(n);
    }
    put_box(n + 1, (u32)box, 1);
    left.y = (u32)box;
    for (b = (int)n; b >= 0; b--) {
        V(0x00EC) = (u8)b;
        box = box_of((u32)b, n);
        if (box < 0) continue;
        put_box((u32)b, (u32)box, 2);
        left.y = 2;
        if (!overlaps(2)) continue;
        left.y = 0;
        if (!overlaps(0)) continue;
        height = scratch(11);
        contact_with(c, (u32)b, n);
        scratch(11) = (u8)height;
    }
}

/* ================================================================ glue */

ROUTINE(SMB2_CheckObjectContacts, RTS, 6500)
{
    left.y = c->Y;
    left.carry = c->CF;
    smb2_object_contacts(c, c->X);
    c->X = slot;
    c->Y = left.y;
    c->CF = left.carry;
    return DONE;
}
