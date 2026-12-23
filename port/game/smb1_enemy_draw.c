/* Super Mario Bros. / The Lost Levels: drawing enemies.  Most have three rows of two sprites. */
#include "smb1.h"

/* Sprites of the second half of the list. */
#define sprite_y(s)          V(0x0901 + (s))
#define sprite_tile(s)       V(0x0902 + (s))
#define sprite_look(s)       V(0x0903 + (s))
#define SECOND_SIZES         0x0D00
enum { FLIPPED_Y = 0x80, FLIPPED_X = 0x40 };

#define picture              V(0x00EF)          /* as the enemy number, 24 and up for springs */
#define pose                 V(0x00EC)
#define upside_down          V(0x00F0)
#define brakes               V(0x0F49)

/* The parts of an enemy outside the screen, and the ninth bits of X. */
void finish_enemy_sprites(u32 n, u32 sprite)
{
    u32 x = enemy_page(n) << 8 | enemy_x(n), hidden;
    for (u32 column = 0; column < 2; column++, x += 8) {
        u32 on_screen = (x - scroll_x) & 0xFFFF;
        set_word(0x0E12, on_screen);
        for (u32 row = 0; row < 3; row++)
            V(SECOND_SIZES + (u8)(sprite + 4 * column) + 8 * row) = on_screen > 0xFF;
    }
    set_word(0x0E14, x - 8);
    scratch(4) = 0;

    hidden = hidden_parts(1) >> 5;              /* bit 0 the lowest row */
    for (u32 row = 0; row < 3; row++) {
        if (hidden >> row & 1) {
            u32 s = (u8)(enemy_sprites(n) + 16 - 8 * row);
            sprite_y(s) = sprite_y(s + 4) = OFF_SCREEN_Y;
        }
    }
    if ((hidden & 4) && enemy_id(n) != PODOBOO && enemy_y_high(n) == 2) erase_enemy(n);
}

/* Chooses the tiles: a position in the list, 6 for each picture. */
static u32 choose_tiles(u32 n, u32 state)
{
    u32 tiles = rom8(ROM(EnemyGfxTableOffsets) + picture) + (V(0x0E85) ? 6 : 0), defeated = state & EN_DEFEATED;
    int walks = 0;

    tiles &= 255;
    if (tiles == 0x24) {
        if (pose == 5) { tiles = 0x30; scratch(3) = 2; }
    } else if (tiles == 0x90)                   /* Lakitu ducks before he throws */
        return !defeated && V(0x079B) < 0x10 ? 0x96 : tiles;
    else {
        if (picture < 4 && pose >= 2) {
            tiles = 0x5A;
            if (picture == BUZZY_BEETLE) { tiles = 0x7E; scratch(2)++; }
        }
        if (pose == 4) {
            tiles = 0x72;
            scratch(2)++;
            if (picture != BUZZY_BEETLE) { tiles = 0x66; scratch(2)++; }
            if (picture == GOOMBA) {
                tiles = 0x54;
                if (!defeated) { tiles = 0x8A; scratch(2)--; }
            }
        }
    }

    if (picture == HAMMER_BRO) {
        if (state) {
            if (!(state & 8)) return tiles;
            tiles = 0xB4;                       /* throws */
        }
    } else if (tiles != 0x48) {
        if (enemy_long_timer(n) >= 5) return tiles;
        if (tiles == 0x3C) {
            if (enemy_long_timer(n) == 1) return tiles;
            scratch(2) += 3;
            walks = 1;
        }
    }
    if (!walks) {
        if (picture == GOOMBA || picture == BULLET_BILL || picture == PODOBOO || picture >= 24) return tiles;
        if (frame & rom8(ROM(EnemyAnimTimingBMask))) return tiles;
    }
    if (!(state & (EN_DEFEATED | EN_SLIDES)) && !frozen) tiles += 6;
    return tiles & 255;
}

/* Many pictures are only half in the cartridge: the right side is the left one mirrored. */
static void mirror(u32 s)
{
    u32 look = sprite_look(s) & 0xBE;
    if ((picture != BLOOBER && picture != PIRANHA_PLANT && picture != PODOBOO
                && !(lost_levels && picture == UPSIDE_DOWN_PIRANHA)
                && !(picture == SPINY ? pose == 5 : pose >= 2))
            || brakes)
        return;
    sprite_look(s) = sprite_look(s + 8) = sprite_look(s + 16) = (u8)look;
    look |= FLIPPED_X | (pose == 5 ? FLIPPED_Y : 0);
    sprite_look(s + 4) = sprite_look(s + 12) = sprite_look(s + 20) = (u8)look;
    if (pose == 4) {
        look = sprite_look(s + 8) | FLIPPED_Y;
        sprite_look(s + 8) = sprite_look(s + 16) = (u8)look;
        sprite_look(s + 12) = sprite_look(s + 20) = (u8)(look | FLIPPED_X);
    }
}

static void turn_picture_over(u32 s)
{
    u32 look = sprite_look(s) | FLIPPED_Y, top = s;
    for (u32 k = 0; k < 24; k += 4) sprite_look(s + k) = (u8)look;
    /* Three rows for the tall ones, two for the others. */
    if (picture != HAMMER_BRO && picture != LAKITU && picture < 21 && !(lost_levels && picture == UPSIDE_DOWN_PIRANHA))
        top = (u8)(s + 8);
    for (u32 k = 0; k < 8; k += 4) {
        u8 tile = sprite_tile(top + k);
        sprite_tile(top + k) = sprite_tile(s + 16 + k);
        sprite_tile(s + 16 + k) = tile;
    }
}

static void details(u32 n, u32 s, int *gone)
{
    if (picture == HAMMER_BRO) return;
    mirror(s);
    if (picture == LAKITU) {
        if (upside_down) {
            sprite_look(s) &= ~FLIPPED_X;
            sprite_look(s + 4) |= FLIPPED_X;
        } else {
            sprite_look(s + 16) &= ~FLIPPED_X;
            sprite_look(s + 20) |= FLIPPED_X;
            if (V(0x079B) < 0x10) {
                sprite_look(s + 12) = sprite_look(s + 20);
                sprite_look(s + 8) = sprite_look(s + 20) & ~FLIPPED_X;
            }
        }
    }
    if (picture >= 24) {                        /* a spring */
        u32 look = lost_levels && (V(0x0F30) & 1) ? 0xAA : 0xAC;
        sprite_look(s + 8) = sprite_look(s + 16) = (u8)look;
        sprite_look(s + 12) = sprite_look(s + 20) = (u8)(look | FLIPPED_X);
        sprite_look(s) = look & 0x3F;
        sprite_look(s + 4) = (look & 0x3F) | FLIPPED_X;
    }
    /* The stem of a plant is always green. */
    if (picture == PIRANHA_PLANT || (lost_levels && picture == UPSIDE_DOWN_PIRANHA)) {
        u32 stem = picture == PIRANHA_PLANT ? s + 16 : s;
        *gone = lost_levels && (enemy_state(n) & EN_DEFEATED);
        if (!*gone) {
            sprite_look(stem) = (sprite_look(stem) & 0xF0) | 8;
            sprite_look(stem + 4) = (sprite_look(stem + 4) & 0xF0) | 8;
        }
    }
}

static void draw_by_list(Cpu *c, u32 n)
{
    u32 id = enemy_id(n), state = enemy_state(n), s = enemy_sprites(n), tiles;
    int gone = 0;

    if (lost_levels)                            /* colours of springs and others in some worlds */
        V(0x0F30) = V(0x0F31) = V(0x0F32) = world == 1 || world == 2 || world == 6 || world == 11 ? 1 : 2;
    scratch(2) = enemy_y(n);
    scratch(5) = screen_x(1);
    V(0x00EB) = (u8)s;
    upside_down = 0;
    scratch(3) = enemy_direction(n);
    scratch(4) = enemy_look(n);
    if (id == PIRANHA_PLANT && !(enemy_x_speed(n) & 0x80) && enemy_timer(n)) return;    /* in the pipe */

    V(0x00ED) = (u8)state;
    pose = state & 0x1F;
    picture = (u8)id;
    if (id == JUMPSPRING) {
        pose = 3;
        picture = rom8(ROM(JumpspringFrameOffsets) + V(0x070E));
    }
    if (picture == GOOMBA) {
        if (state >= 2) pose = 4;
        if (!(state & EN_DEFEATED) && !frozen && !(frame & 8)) scratch(3) ^= 3;    /* its feet */
    }
    scratch(4) = picture == FLYING_CHEEP ? 0x3C
        : scratch(4) ^ (lost_levels && picture == PIRANHA_PLANT ? V(0x0F24) : rom8(ROM(EnemyAttributeData) + picture));

    tiles = choose_tiles(n, state);
    if ((lost_levels && picture == UPSIDE_DOWN_PIRANHA) || ((state & EN_DEFEATED) && picture >= 4)) {
        upside_down = 1;
        pose = 0;
    }

    c->X = tiles;
    c->Y = s;
    call_far(c, ROM(DrawShellEnemy));
    if (!c->CF)
        for (u32 row = 0; row < 3; row++) {
            u32 at = ROM(EnemyGraphicsTable) + (u8)(tiles + 2 * row);
            scratch(0) = rom8(at);
            scratch(1) = rom8(at + 1);
            if (scratch(2) == 0xF9) scratch(2) = OFF_SCREEN_Y;
            draw_sprite_pair(SPRITES + 0x100, (u8)(s + 8 * row));
        }

    if (picture != BULLET_BILL) {
        if (upside_down) turn_picture_over(s);
        details(n, s, &gone);
    }
    if (gone) for (u32 k = 0; k < 24; k += 4) sprite_y(s + k) = OFF_SCREEN_Y;
    finish_enemy_sprites(n, s);
}

void draw_enemy(Cpu *c, u32 n)
{
    u32 id = enemy_id(n), by;
    if (id == PODOBOO)
        by = ROM(DrawPodoboo);
    else if (id == BULLET_BILL || id == CANNON_BULLET) {
        if (enemy_y_high(n) == 2) erase_enemy(n);
        by = ROM(DrawBulletBill);
    } else if (id == BOWSER)
        by = ROM(DrawBowser);
    else if (id == RETAINER) {
        if (lost_levels) by = world == 7 || world == 12 ? AT_SMBLL_DrawVictorySprites : AT_SMBLL_UpdateCastleNPC;
        else by = world == 7 ? AT_SMB1_DrawPrincess : AT_SMB1_DrawRetainer;
    } else {
        draw_by_list(c, n);
        return;
    }
    c->X = n;
    call_far(c, by);
}

/* ================================================================ glue */

BOTH_GAMES(EnemyGfxHandler, RTS, 8140)
{
    u32 n = c->X;
    if ((V(0x036A) && enemy_id(n) != BOWSER) || enemy_id(n) == FIRST_SPECIAL) return GENERATED;     /* Bowser's flame */
    draw_enemy(c, n);
    c->X = slot;
    return DONE;
}

BOTH_GAMES(SprObjectOffscrChk, RTS, 1910)
{
    finish_enemy_sprites(slot, c->Y);
    c->X = slot;
    return DONE;
}
