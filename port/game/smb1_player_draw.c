/* Super Mario Bros. / The Lost Levels: the player's picture. */
#include "smb1.h"

#define picture              V(0x06D5)
#define first_sprite         V(0x0B45)
/* Pictures are 8 apart. */
enum { SMALL = 8, PICTURE = 8, SKIDS_BIG = 0x18, SKIDS_SMALL = 0x78 };

static u32 first_picture(u32 kind) { return rom8(ROM(PlayerGfxTblOffsets) + kind); }

/* ---------------------------------------------------------------- dust */

#define puffs_run            V(0x0E40)
#define puffs_wanted         V(0x0E41)
#define puff_time(n)         V(0x0E42 + (n))
#define puff_x(n)            V(0x0E46 + (n))
#define puff_y(n)            V(0x0E4A + (n))

static u32 place_puff(u32 n)
{
    puff_x(n) = (u8)(object_x(0) + (walk_direction & 1 ? 6 : 2));
    if (picture == SKIDS_BIG || picture == SKIDS_SMALL) {
        u32 y = (u8)((V(0x07B8) & 4) - 2) + screen_y(0);
        puff_y(n) = (u8)(y + (y >> 8) + rom8(ROM(SetPlayerPuffPos_OAMSizeTable)));      /* the carry goes in again */
    } else
        puff_y(n) = 0xF8;
    return puff_y(n);
}

/* Four of them, one after the other. */
static void draw_puffs(void)
{
    if (!puffs_run) {
        for (u32 n = 0; n < 4; n++) puff_time(n) = rom8(ROM(InitPlayerPuffs_OAMSizeTable) + n);
        puffs_run++;
    }
    for (u32 n = 0; n < 4; n++) {
        u8 *s = &V(SPRITES + 0x30 + 4 * (3 - n));
        u32 time = puff_time(n);
        if (!time) time = place_puff(n);            /* a slip: goes on with the height instead of the time */
        if (!(puff_time(n) & 0x80) && time >> 2 < 3) {
            s[2] = rom8(ROM(DrawPlayerPuffs_OAMTable) + (time >> 2));
            s[3] = 0x38;
            s[0] = (u8)(puff_x(n) - left_edge_x);
            s[1] = puff_y(n);
        } else
            s[1] = lost_levels ? 0xF8 : OFF_SCREEN_Y;
        puff_time(n)++;
    }
    if (puff_time(0) & 0x20) puffs_run = puffs_wanted = 0;
}

/* ---------------------------------------------------------------- choosing the picture */

static u32 still_picture(u32 kind)
{
    leg_position = 0;
    return first_picture(kind + (player_small ? SMALL : 0));
}

static u32 leg_picture(u32 kind)
{
    return (u8)(first_picture(kind + (player_small ? SMALL : 0)) + PICTURE * leg_position);
}

static u32 moving_picture(u32 kind, u32 pictures)
{
    u32 now = leg_picture(kind);
    scratch(0) = (u8)pictures;
    if (!leg_timer) {
        leg_timer = leg_time;
        if (++leg_position >= pictures) leg_position = 0;
    }
    return now;
}

static u32 choose_picture(void)
{
    enum { JUMP = 0, SWIM = 1, STAND = 2, SKID = 3, WALK = 4, CLIMB = 5, CROUCH = 6 };
    enum { SLOW = EUROPE ? 10 : 9 };

    switch (player_state) {
    case CLIMBS: return object_y_speed(0) ? moving_picture(CLIMB, 2) : still_picture(CLIMB);
    case FALLS:  return leg_picture(WALK);
    case JUMPS:
        if (!swimming) return still_picture(crouching ? CROUCH : JUMP);
        return V(0x078A) || leg_position || (buttons_now & A_BUTTON) ? moving_picture(SWIM, 3) : leg_picture(SWIM);
    }
    if (crouching) return still_picture(CROUCH);
    if (!object_x_speed(0) && !pressed_sideways) return still_picture(STAND);
    if (speed_now >= SLOW && !(facing & walk_direction)) return still_picture(SKID);
    return moving_picture(WALK, 3);
}

/* Growing or shrinking: ten steps between the two sizes. */
static u32 changing_picture(void)
{
    enum { STEPS = 10, GROWS_FROM = 15, SHRINKS_TO = 9, SHRINKS_FROM = 1 };
    u32 step = leg_position;

    if (!(frame & 3)) {
        if (++step >= STEPS) step = size_changes = 0;
        leg_position = (u8)step;
    }
    if (player_small)
        return first_picture(rom8(ROM(HandleChangeSize_Table) + STEPS + step) ? SHRINKS_TO : SHRINKS_FROM);
    return (u8)(first_picture(GROWS_FROM) + PICTURE * rom8(ROM(HandleChangeSize_Table) + step));
}

/* ---------------------------------------------------------------- drawing */

/* The video memory only ever holds the tiles of the picture in use. */
static void queue_player_tiles(void)
{
    if (V(0x0BA5)) return;
    if ((picture == SKIDS_BIG || picture == SKIDS_SMALL) && !(frame & 7) && !sound_1) sound_1 = 4;
    V(0x028E) = 1;
    set_word(0x028F, 0x8000 + picture / 8 * 0x100);
    set_word(0x0295, 0x6000);
    set_word(0x0293, 0x0100);
    if (V(0x0EC2)) V(0x0290) |= 0x40;               /* Luigi's follow after Mario's */
    V(0x0291) = 0x0A;
}

static void draw_rows(Cpu *c, u32 rows)
{
    scratch(7) = (u8)rows;
    scratch(5) = player_screen_x = screen_x(0);
    scratch(2) = screen_y(0);
    scratch(3) = walk_direction;
    queue_player_tiles();
    scratch(4) = player_look;
    c->X = picture & 7;
    c->Y = first_sprite;
    draw_player_rows(c);
}

static void hide_rows(void)
{
    u32 sprite = first_sprite + 0x18;
    for (scratch(0) = hidden_parts(0) >> 4; scratch(0); scratch(0) >>= 1, sprite -= 8)
        if (scratch(0) & 1) V(SPRITES + 1 + (u8)sprite) = V(SPRITES + 5 + (u8)sprite) = OFF_SCREEN_Y;
}

/* While something is in front of the player, their sprites have to come later in the list. */
static void draw_player_behind(void)
{
    enum { FROM = 0xD0, TO = 0x1E0 };
    if (!V(0x0E4E)) return;
    for (u32 n = 0; n < 0x20; n++) V(SPRITES + TO + n) = V(SPRITES + FROM + n);
    for (u32 n = 0; n < 0x20; n += 4) {
        V(SPRITES + FROM + 1 + n) = OFF_SCREEN_Y;
        V(SPRITE_SIZES + TO + n) = V(SPRITE_SIZES + FROM + n);
    }
}

static void draw_picture(Cpu *c, u32 chosen)
{
    u32 throws = V(0x0711);

    picture = (u8)chosen;
    if (picture_instead) picture = picture_instead;
    else if (V(0x0218)) picture = player_small ? 0xE0 : 0xD8;       /* in a pipe */
    draw_rows(c, 4);
    if (scratch(2) == 3 && (u8)(((object_page(0) << 8 | object_x(0)) - scroll_x) >> 8))
        for (u32 n = 0; n < 4; n++) V(SPRITE_SIZES + 0xD0 + 8 * n) = 1;

    if (throws) {                                   /* a fireball: another picture, over the legs' own */
        V(0x0711) = 0;
        if (leg_timer < throws) {
            V(0x0711) = leg_timer;
            if (player_state != JUMPS) picture = (u8)first_picture(7);
            draw_rows(c, object_x_speed(0) || pressed_sideways ? 3 : 4);
        }
    }
    hide_rows();
    draw_player_behind();
}

/* A big player who swims has feet that stick out: one big sprite in place of two small ones. */
static void draw_swimming_feet(void)
{
    u32 sprite = first_sprite + (walk_direction & 1 ? 0 : 4);
    u8 *x = &V(SPRITES + 0x10 + (u8)sprite), *size = &V(SPRITE_SIZES + 0x10 + (u8)sprite);

    if (player_small || (lost_levels && (player_state == CLIMBS || player_action == DIES))) return;
    *size = 2;
    if (walk_direction != 2) {
        if (*x < 8) *size = 3;
        *x -= 8;
    }
    x[2] = (u8)(((u8)(picture - 0x28) >> 2) + 8);
    if (x[9] >= OFF_SCREEN_Y) x[1] = OFF_SCREEN_Y;
    x[9] = OFF_SCREEN_Y;
}

void draw_player(Cpu *c)
{
    if (puffs_wanted)
        draw_puffs();
    else if (picture == SKIDS_BIG || picture == SKIDS_SMALL) {
        puffs_wanted++;
        puffs_run = 0;
        draw_puffs();
    }
    if (player_action != GOES_DOWN_PIPE && V(0x07AE) && (frame & 1)) return;        /* blinks after an injury */
    if (player_action == DIES)
        draw_picture(c, first_picture(14));
    else if (size_changes)
        draw_picture(c, changing_picture());
    else {
        draw_picture(c, choose_picture());
        if (swimming && player_state != STANDS) draw_swimming_feet();
    }
}

/* ================================================================ glue */

BOTH_GAMES(PlayerGfxHandler, RTS, 8130)
{
    draw_player(c);
    return DONE;
}

ROUTINE(SMB1_QueuePlayerTileDMA, RTL, 742)
{
    queue_player_tiles();
    return DONE;
}

ROUTINE(SMBLL_QueuePlayerGFXUpload, RTL, 740)
{
    queue_player_tiles();
    return DONE;
}
