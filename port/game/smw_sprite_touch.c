/* Super Mario World, sprites: touching the player and each other. */
#include "smw.h"

#if EUROPE                                      /* the same tables, named after another routine */
#define HEIGHTS              TABLE(SprSprInteract_Loop_Data)
#define STAR_SPEEDS          TABLE(SprKillWithStar_SprStatusTable)
#define HIT_SOUNDS           (TABLE(SprKnockOutOtherSprite_Data) - 1)
#define KICK_SPEEDS          (TABLE(SprDrawOneTile_Data) + 16)
#else
#define HEIGHTS              TABLE(SprSprInteract_Loop_Temp00Table)
#define STAR_SPEEDS          TABLE(SprKillWithStar_SprXSpeedTable)
#define HIT_SOUNDS           (TABLE(SprKnockOutOtherSprite_Sound1DF9Table) - 1)
#define KICK_SPEEDS          (TABLE(CarriedSprite7DTimer_SprXTable) + 16)
#endif

/* ---------------------------------------------------------------- where is the player? */

/* 0 if he is to the right, 1 to the left; the distance goes to scratch $0F. */
u32 smw_player_side(u32 n)
{
    u32 distance = player_x_now - sprite_x(n);
    scratch(0x0F) = (u8)distance;
    return last_y = distance >> 15 & 1;
}

/* 0 below, 1 above; the distance goes to scratch $0E. */
u32 smw_player_above(u32 n)
{
    u32 distance = player_y_now - sprite_y(n);
    scratch(0x0E) = (u8)distance;
    return last_y = distance >> 15 & 1;
}

void smw_face_player(u32 n) { sprite_direction(n) = (u8)smw_player_side(n); }

/* ---------------------------------------------------------------- boxes
 * Two of them: X low, Y low, width, height, X high, Y high, at these places. */
enum { BOX_1 = 0, BOX_2 = 4, HIGH_1 = 8, HIGH_2 = 10 };

void smw_player_box(void)
{
    u32 kind = (player_ducks || !power_up) + (riding_yoshi ? 2 : 0), x = player_x + 2;
    u32 y = player_y + TABLE(GetMarioClipping_Temp01Table)[kind];
    scratch(0) = (u8)x;
    scratch(8) = (u8)(x >> 8);
    scratch(1) = (u8)y;
    scratch(9) = (u8)(y >> 8);
    scratch(2) = 0x0C;
    scratch(3) = TABLE(GetMarioClipping_Temp03Table)[kind];
}

void smw_sprite_box(u32 n, int second)
{
    u32 kind = sprite_traits_2(n) & 0x3F, low = second ? BOX_2 : BOX_1, high = second ? HIGH_2 : HIGH_1;
    s8 dx = (s8)TABLE(GetSprClippingB_Table)[kind], dy = (s8)TABLE(GetSprClippingB_Table_2)[kind];
    u32 x = sprite_x(n) + (u32)dx, y = sprite_y(n) + (u32)dy;
    scratch(low) = (u8)x;
    scratch(high) = (u8)(x >> 8);
    scratch(low + 1) = (u8)y;
    scratch(high + 1) = (u8)(y >> 8);
    scratch(low + 2) = TABLE(GetSprClippingB_Temp06Table)[kind];
    scratch(low + 3) = TABLE(GetSprClippingB_Temp07Table)[kind];
    scratch(0x0F) = dy < 0 ? 0xFF : 0;
}

/* Whether the two boxes overlap, looking at Y first. */
int smw_boxes_touch(void)
{
    for (int k = 1; k >= 0; k--) {
        u32 a = scratch(k) | (u32)scratch(HIGH_1 + k) << 8, b = scratch(BOX_2 + k) | (u32)scratch(HIGH_2 + k) << 8, reach;
        scratch(0x0C) = (u8)((a - b) >> 8);
        if ((a - b + 0x80) & 0xff00) return 0;
        reach = (b - a + scratch(BOX_2 + 2 + k)) & 0xff;
        scratch(0x0F) = (u8)reach;
        if (((scratch(2 + k) + scratch(BOX_2 + 2 + k)) & 0xff) < reach) return 0;
    }
    return 1;
}

/* ---------------------------------------------------------------- the player */
void smw_kick_sound(void) { sound_1 = 3; }

/* A white star where the two met: at the sprite or below the player. */
static void hit_star(u32 n, u32 x, u32 y)
{
    int k;
    if (sprite_off_x(n) | sprite_off_y(n)) return;
    for (k = 3; k > 0 && V(0x17C0 + k); k--) ;
    V(0x17C0 + k) = 2;
    V(0x17C8 + k) = (u8)x;
    V(0x17C4 + k) = (u8)y;
    V(0x17CC + k) = 8;
}

void smw_hit_star_at_sprite(u32 n) { hit_star(n, sprite_x_low(n), sprite_y_low(n)); }
void smw_hit_star_at_player(u32 n)
{
    u32 y = V(0x96) + (riding_yoshi ? 0x1E : 0x14);
    if (!(sprite_off_x(n) | sprite_off_y(n))) cpu.CF = y >> 8;
    hit_star(n, V(0x94), y);
}

void smw_bounce_off(void)
{
    if (!player_climbs) player_y_speed = buttons_held & 0x80 ? 0xA8 : 0xD0;
}

void smw_give_points(u32 n, u32 kind)
{
    set_a(&cpu, kind);
    far_sprite_code(AT_SMW_GiveScoreAtSprite, n);
}

/* Star or slide: knocked out of the picture, for more points each time. */
static void knock_out(u32 n)
{
    u32 count;
    smw_kick_sound();
    smw_hit_star_at_sprite(n);
    count = V(0x18D2) + 1;
    if (count > 8) count = 8;
    V(0x18D2) = (u8)count;
    smw_give_points(n, count);
    if (count < 8) sound_1 = HIT_SOUNDS[count];
    sprite_status(n) = FALLS_DEAD;
    sprite_y_speed(n) = 0xD0;
    sprite_x_speed(n) = STAR_SPEEDS[smw_player_side(n)];
}

static void hurt_player(u32 n) { far_sprite_code(AT_SMW_HurtPlayer, n); }

/* What happens when the player and the sprite meet.  The result is what the original leaves in the carry flag;
 * it means something only for sprites that see to it themselves (sprite_traits_4, bit 7). */
int smw_player_contact(u32 n)
{
    u32 below;
    int from_above, carry;

    if (player_action) return 0;
    if (!(arena & 0x40) && (V(0x13F9) ^ sprite_behind(n))) return 0;    /* one in front of the net, one behind it */
    smw_player_box();
    smw_sprite_box(n, 1);
    if (!smw_boxes_touch()) return 0;
    if (sprite_traits_4(n) & 0x80) return 1;
    if (star_time && !(sprite_traits_4(n) & 2)) { knock_out(n); return 0; }
    V(0x18D2) = 0;
    if (sprite_untouchable(n)) return 0;
    sprite_untouchable(n) = 8;
    if (sprite_status(n) == STUNNED) {
        sprite_code(AT_SMW_MarioTouchStunnedSprite, n);
        return 0;
    }

    /* Is the player well above it, and not on the way up? */
    below = (scratch(5) | (u32)scratch(0x0B) << 8) - 0x14;
    scratch(1) = 0x14;
    scratch(0) &= 0x7F;
    carry = (below & 0xffff) >= player_y_now;
    from_above = !((below - player_y_now) & 0x8000);
    if (from_above && player_y_speed & 0x80 && !(sprite_traits_6(n) & 0x10) && !V(0x1697)) from_above = 0;
    if (from_above && sprite_blocked(n) & ON_GROUND && !player_in_air) from_above = 0;
    if (from_above) {
        if (sprite_traits_1(n) & 0x10) {
            cpu.CF = (u32)carry;
            sprite_code(AT_SMW_SprMarioContactCheck_Check140D, n);
            return (int)cpu.CF;
        }
        if (spin_jump | riding_yoshi) {                         /* bounces off, no harm done */
            sound_1 = 2;
            smw_bounce_off();
            cpu.CF = (u32)carry;
            smw_hit_star_at_player(n);
            return (int)cpu.CF;
        }
    }
    if (V(0x13ED) && !(sprite_traits_6(n) & 4)) {               /* slides into it */
        smw_kick_sound();
        knock_out(n);
        return 0;
    }
    if (protected_time || riding_yoshi) return carry;
    if (!(sprite_traits_5(n) & 0x10)) sprite_direction(n) = (u8)smw_player_side(n);
    if (sprite_id(n) == 0x53) return 1;
    cpu.CF = sprite_id(n) >= 0x53;
    hurt_player(n);
    return (int)cpu.CF;
}

/* The same for sprites that are close to him. */
int smw_touches_player_often(u32 n)
{
    smw_player_side(n);
    if ((u8)(scratch(0x0F) + 0x50) >= 0xA0) return 0;
    smw_player_above(n);
    if ((u8)(scratch(0x0E) + 0x60) >= 0xC0) return 0;
    return smw_player_contact(n);
}

/* Every second frame is enough for most. */
int smw_touches_player(u32 n)
{
    if (!(sprite_traits_4(n) & 0x20) && ((n ^ frame) & 1 || sprite_off_x(n))) return 0;
    return smw_touches_player_often(n);
}

/* ---------------------------------------------------------------- each other */

/* Compares slot n with the slots before it, every second frame. */
u32 smw_touch_sprites(u32 n)
{
    u32 time = 150;
    const u8 *heights = HEIGHTS;
    if (!n) return time;
    last_y = n;
    if (!((n ^ frame) & 1)) return time + 50;
    for (int m = (int)n - 1; m >= 0; m--) {
        u32 k = (u32)m, ax, bx, ay, by;
        time += 110;
        if (sprite_status(k) < NORMAL) continue;
        time += 700;
        if (((((sprite_traits_5(k) | sprite_traits_5(n)) & 8) | sprite_no_sprites(k) | sprite_no_sprites(n)
              | sprite_on_tongue(k) | sprite_behind(k)) ^ sprite_behind(n))) continue;
        V(0x1695) = (u8)k;
        ax = sprite_x(k);
        bx = sprite_x(n);
        if (((ax - bx + 0x10) & 0xffff) >= 0x20) { set_word(0x00, ax); set_word(0x02, bx); continue; }
        ay = sprite_y(k) + heights[(sprite_traits_2(k) & 15) != 0];
        by = sprite_y(n) + heights[(sprite_traits_2(n) & 15) != 0];
        set_word(0x00, ay);
        set_word(0x02, by);
        if (((ay - by + 0x0C) & 0xffff) >= 0x18) continue;
        cpu.Y = n;
        sprite_code(AT_SMW_SprSprInteractByStatus, k);
        m = (int)cpu.X;
        n = cpu.Y;
    }
    return time;
}

/* ================================================================ glue */
ROUTINE(SMW_SprGetMarioSideX, RTS, 230) { smw_player_side(c->X); return DONE; }
ROUTINE(SMW_SprGetMarioSideY, RTS, 230) { smw_player_above(c->X); return DONE; }
ROUTINE(SMW_GetMarioClipping, RTL, 700) { smw_player_box(); return DONE; }
ROUTINE(SMW_GetSprClippingB, RTL, 833) { smw_sprite_box(c->X, 1); return DONE; }
ROUTINE(SMW_GetSprClippingA, RTL, 820) { smw_sprite_box(c->X, 0); return DONE; }
ROUTINE(SMW_CheckForContact, RTL, 815) { c->CF = (u32)smw_boxes_touch(); return DONE; }

/* How long the second of these takes, before it runs: most sprites are far away. */
static u32 often_time(u32 n)
{
    if (((player_x - sprite_x(n) + 0x50) & 0xff) >= 0xA0) return 480;
    return ((player_y - sprite_y(n) + 0x60) & 0xff) >= 0xC0 ? 900 : 3700;
}
ROUTINE(SMW_SprMarioInteract, RTS, 0)
{
    u32 n = c->X;
    spend_time(c, sprite_traits_4(n) & 0x20 || !((n ^ frame) & 1 || sprite_off_x(n)) ? often_time(n) + 300 : 330);
    c->CF = (u32)smw_touches_player(n);
    return DONE;
}
ROUTINE(SMW_SprMarioInteractAlways, RTS, 0)
{
    spend_time(c, often_time(c->X));
    c->CF = (u32)smw_touches_player_often(c->X);
    return DONE;
}
ROUTINE(SMW_SprMarioContactCheck, RTS, 2540) { c->CF = (u32)smw_player_contact(c->X); return DONE; }
ROUTINE(SMW_SprKillWithStar, RTS, 2000) { knock_out(c->X); c->CF = 0; return DONE; }
ROUTINE(SMW_BounceMarioOffSprite, RTL, 200) { smw_bounce_off(); return DONE; }
ROUTINE(SMW_SpawnContactGfxAtSprite, RTL, 400) { smw_hit_star_at_sprite(c->X); return DONE; }
ROUTINE(SMW_SpawnContactGfxAtMario, RTL, 400) { smw_hit_star_at_player(c->X); return DONE; }

ROUTINE(SMW_SprSprInteract, RTS, 0)
{
    u32 n = c->X;
    spend_time(c, smw_touch_sprites(n));
    c->X = n;
    return DONE;
}
