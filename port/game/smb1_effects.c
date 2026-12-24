/* Super Mario Bros. / The Lost Levels: small pictures: stars of hits, splashes, sparkles, bullets and their
 * smoke, shells, hammers, coins, vines, the flag of the pole and the cloud. */
#include "smb1.h"

/* Sprites of the first and the second half of the list. */
#define FIRST                0
#define SECOND               0x100
#define size_of(s)           V(SPRITE_SIZES + (s))
enum { SMALL_SPRITE = 0, BIG_SPRITE = 2 };      /* sizes; +1 when it is outside the screen at the left or right */

static void put_sprite(u32 s, u32 x, u32 y, u32 tile, u32 look)
{
    u8 *sprite = &V(SPRITES + s);
    sprite[0] = (u8)x;
    sprite[1] = (u8)y;
    sprite[2] = (u8)tile;
    sprite[3] = (u8)look;
}

/* Position on the screen, 16 bits. */
static u32 on_screen(u32 object)
{
    return ((object_page(object) << 8 | object_x(object)) - scroll_x) & 0xFFFF;
}

/* ---------------------------------------------------------------- stars where something was hit */

#define piece_time(k)         V(0x0B25 + (k))
#define star_page(k)         V(0x0B2A + (k))
#define star_x(k)            V(0x0B2F + (k))
#define star_y(k)            V(0x0B34 + (k))
enum { STARS = 5, STAR_LOOK = 0x25 };

void show_hit(u32 n)
{
    u32 k = 0, x;
    while (k < STARS && piece_time(k)) k++;
    if (k == STARS) k = 0;
    x = (enemy_page(n) << 8 | enemy_x(n)) + (enemy_x_speed(n) & 0x80 ? -8u : 8u);
    piece_time(k) = 1;
    star_x(k) = (u8)x;
    star_page(k) = (u8)(x >> 8);
    star_y(k) = screen_y(1) + 12;
}

/* Pictures 0 and 1 are one sprite, in picture 2 four sparks fly apart. */
void draw_star(u32 k, u32 picture, u32 s)
{
    u32 x = (star_page(k) << 8 | star_x(k)), y = V(0x0B3B) = star_y(k), step, near, far;
    if (picture < 2) {
        x += (picture ? 0 : 4) - scroll_x;
        set_word(0x0B39, x);
        put_sprite(s, x, picture ? y : y + 4, picture ? 0x60 : 0x26, STAR_LOOK);
        size_of(s) = (picture ? BIG_SPRITE : SMALL_SPRITE) | (V(0x0B3A) != 0);
        piece_time(k)++;
        return;
    }
    set_word(0x0B39, x);
    V(0x00F1) = (u8)k;
    step = piece_time(k) & 3;
    near = rom8(ROM(DrawHitEffectFrame2_OAMTable) + step);
    far = rom8(ROM(DrawHitEffectFrame2_OAMTable_2) + step);
    x -= scroll_x;
    for (u32 right = 0; right < 2; right++) {
        u32 at = right ? x + 8 + far : x + (near | 0xFF00);
        for (u32 row = 0; row < 2; row++) {
            u32 spark = s + 4 * right + 8 * row;
            put_sprite(spark, at, row ? y + far + 8 : y + near, 0x39, STAR_LOOK);
            size_of(spark) = (at & 0xFF00) != 0;
        }
        set_word(0x00ED, at);
    }
    set_word(0x00EF, far);
    piece_time(k)++;
}

/* ---------------------------------------------------------------- lava */

#define splash_size          V(0x0096)          /* sprites: 8 for Bowser, 4 for others */
#define splash_x             word(0x02FA)
#define splash_time          V(0x02F9)
#define who_falls            V(0x02FC)          /* slot + 1 */

/* Returns 0 when it is over. */
static int draw_splash(void)
{
    u32 picture = ++splash_time / 4;
    V(0x00E4) = splash_size;
    if (picture >= 6) { who_falls = splash_size = 0; return 0; }
    V(0x00DD) = (u8)picture;
    V(0x00E9) = 0;
    for (u32 k = 8 * picture, s = 0x20; V(0x00E4); V(0x00E4)--, k++, s += 4) {
        /* The original adds 0 and 256 by turns here where it means the sign of the distance. */
        u32 x = (rom8(ROM(LavaSplashXOffsets) + k) | (k & 1 ? 0 : 0xFF00)) + splash_x - scroll_x;
        set_word(0x00E7, x);
        put_sprite(s, x, rom8(ROM(LavaSplashYOffsets) + k) + 0xD8, rom8(ROM(LavaSplashTiles) + picture),
                   rom8(ROM(LavaSplashAttrs) + V(0x00E4)));
        size_of(s) = 0;
    }
    return 1;
}

/* Bowser, or an enemy that was he in disguise, falls into the lava. */
static int check_lava(void)
{
    enum { LAVA = 0xB8, CASTLE = 3 };
    u32 n, x;
    if (V(0x0201) == 1 || world == 8 || V(0x00BA) != CASTLE) return 0;
    if (!splash_size) {
        int k = 8, beside;
        if (!who_falls) return 0;
        for (; k >= 0; k--) {
            if (enemy_id(k) != BOWSER) continue;
            if (enemy_y(k) < LAVA) return 0;
            if (!(enemy_active(k) & 0x80)) break;
        }
        if (k < 0) {
            k = (u8)(who_falls - 1);
            if (enemy_y(k) < LAVA) return 0;
            splash_size = 4;
            beside = 4;
        } else {
            splash_size = 8;
            beside = 16;
        }
        n = (u32)k;
        x = (enemy_page(n) << 8 | enemy_x(n)) + (u32)beside;
        set_word(0x02FA, x);
        sound_0 = 0x25;
        sound_3 = 0x20;
    }
    return draw_splash();
}

/* ---------------------------------------------------------------- Podoboos */

void draw_podoboo(u32 n)
{
    u32 s = SECOND + enemy_sprites(n), x = on_screen(n + 1);
    u32 y = enemy_y_high(n) >= 2 || screen_y(1) >= 0xE8 ? OFF_SCREEN_Y : screen_y(1);
    set_word(0x00E4, enemy_page(n) << 8 | enemy_x(n));
    set_word(0x00E6, x);
    put_sprite(s, screen_x(1), y, (V(0x0E68) >> 2 & 6) + 0x62, enemy_y_speed(n) & 0x80 ? 0x29 : 0xA9);
    size_of(s) = BIG_SPRITE | (x > 0xFF);
}

/* It leaves the lava (1) and comes back (3) with a splash; in between it loses sparks (2). */
#define splash_phase(n)      V(0x0B00 + (n))
#define phase_time(n)        V(0x0B09 + (n))
#define sparks_y(n)          V(0x0B12 + (n))

static void draw_sparks(u32 n)
{
    u32 k = phase_time(n) / 8, x = on_screen(n + 1) + 8, s = SECOND + (u8)(enemy_sprites(n) + 4);
    if (k >= 5) { phase_time(n) = 0x30; return; }
    V(0x00EB) = (u8)k;
    set_word(0, x + rom8(ROM(PodobooSparkX1) + 2 * k) + (rom8(ROM(PodobooSparkX1) + 2 * k + 1) << 8));
    set_word(2, x + rom8(ROM(PodobooSparkX2) + 2 * k) + (rom8(ROM(PodobooSparkX2) + 2 * k + 1) << 8));
    sparks_y(n) += rom8(ROM(PodobooSparkYSpeed) + k);
    scratch(4) = rom8(ROM(PodobooSparkY1) + k) + sparks_y(n);
    V(0x00ED) = rom8(ROM(PodobooSparkY2) + k) + sparks_y(n);
    put_sprite(s, scratch(0), scratch(4), rom8(ROM(PodobooSparkTile1) + k), 0x28);
    put_sprite(s + 4, scratch(2), V(0x00ED), rom8(ROM(PodobooSparkTile2) + k), 0x28);
    if (scratch(1)) size_of(s) = 1;
    if (scratch(3)) size_of(s + 4) = 1;
}

void draw_podoboo_splash(u32 n)
{
    u32 k = phase_time(n) / 4;
    if (splash_phase(n) == 2) { draw_sparks(n); return; }
    if (!(splash_phase(n) & 1)) return;
    if (k == 6) {
        splash_phase(n)++;
        phase_time(n) = 0;
        if (splash_phase(n) == 2) sparks_y(n) = enemy_y(n);
        return;
    }
    V(0x00ED) = rom8(ROM(PodobooEffectTiles) + k);
    set_word(0, on_screen(n + 1) + 8);
    V(0x00F2) = enemy_sprites(n) + 4;
    V(0x00EC) = (u8)k;
    V(0x00EB) = (u8)(4 * k);
    for (u32 drop = 0; drop < 4; drop++) {
        u32 at = 4 * k + drop, s = SECOND + (u8)(V(0x00F2) + 4 * drop);
        V(0x00EE) = rom8(ROM(PodobooEffectY) + at) + 0xD8;
        if (lost_levels && area_type == UNDER_WATER) V(0x00EE) = OFF_SCREEN_Y;
        V(0x00EF) = rom8(ROM(PodobooEffectAttrs) + drop);
        set_word(0x00F0, word(0) + rom8(ROM(PodobooEffectX) + 2 * at) + (rom8(ROM(PodobooEffectX) + 2 * at + 1) << 8));
        put_sprite(s, V(0x00F0), V(0x00EE), V(0x00ED), V(0x00EF));
        if (V(0x00F1)) size_of(s) = 1;
    }
}

/* ---------------------------------------------------------------- bullets */

#define smoke(n)             V(0x0E9D + (n))
#define smoke_time(n)        V(0x0EA2 + (n))
#define smoke_page(n)        V(0x0EA7 + (n))
#define smoke_x(n)           V(0x0EAC + (n))
#define smoke_y(n)           V(0x0EB1 + (n))
#define spins(n)             V(0x0F4F + (n))

void draw_bullet(u32 n)
{
    u32 s = SECOND + (u8)(enemy_sprites(n) + 4), look = (enemy_direction(n) == 2 ? 0x41 : enemy_direction(n)) ^ 0x2B;
    u32 picture = V(0x00E4) = spins(n) >> 2 & 15, x, y = screen_y(1) + 8;
    if (enemy_id(n) != BULLET_BILL && smoke_time(n) < 10) look ^= 0x20;         /* still behind the cannon */
    if ((enemy_state(n) & EN_DEFEATED) || picture >= 9) spins(n) = 0;
    if (player_action < 9 && !V(0x0E67)) spins(n)++;
    x = on_screen(slot + 1);
    set_word(0x00E4, x);
    if (screen_y(1) >= 0xE0 || enemy_y_high(slot) != 1) y = OFF_SCREEN_Y;
    put_sprite(s, screen_x(1), y, rom8(ROM(BowserFlameTiles) + picture), look);
    size_of(s) = BIG_SPRITE | (x > 0xFF);
}

/* Smoke in front of the cannon. */
void start_smoke(u32 n, u32 state)
{
    smoke(n) = (u8)state;
    smoke_time(n) = 0;
    smoke_x(n) = enemy_x(n);
    smoke_page(n) = enemy_page(n);
    smoke_y(n) = enemy_y(n) + 8;
}

void draw_smoke(u32 n)
{
    u32 picture, s, x;
    if (!smoke(n)) return;
    picture = ++smoke_time(n) / 8;
    if (picture == 3) {
        smoke(n) = 0;
        V(0x00E8) = (u8)(8 * n);
        s = SECOND + (u8)(24 * n);
        V(SPRITES + 1 + s) = OFF_SCREEN_Y;
        size_of(s) = 0;
        return;
    }
    V(0x00E4) = (u8)(2 * picture + 0x40);
    x = (smoke_page(n) << 8 | smoke_x(n)) - scroll_x + (V(0x0EB6) & 0x80 ? -12u : 12u);
    set_word(0x00E5, x);
    s = SECOND + enemy_sprites(n);
    put_sprite(s, x, smoke_y(n), V(0x00E4), 0x2D);
    size_of(s) = BIG_SPRITE | (V(0x00E6) != 0);
}

/* ---------------------------------------------------------------- shells, retainers */

static void draw_shell_row(u32 s, u32 y, u32 tiles)
{
    u8 *sprite = &V(SPRITES + SECOND + s);
    sprite[0] = screen_x(1);
    sprite[4] = screen_x(1) + 8;
    sprite[1] = sprite[5] = (u8)y;
    sprite[2] = rom8(ROM(ShellSpriteTiles) + tiles);
    sprite[6] = rom8(ROM(DrawShellSpriteRow_OAMTable) + tiles);
}

/* A Koopa or a Buzzy Beetle in its shell that slides: two rows of two sprites at s + 8.  Returns whether
 * it was one. */
int draw_shell(u32 n, u32 s)
{
    u32 state = enemy_state(n), turn, tiles, y;
    V(0x0F49) = 0;
    if (enemy_id(n) >= 4 || (!(state & EN_SLIDES) && (state & 6))) return 0;
    V(0x00E0) = (u8)state;
    if (!(state & EN_SLIDES)) return 0;
    if (player_action < 10) V(0x0F40 + n)++;
    turn = V(0x00E4) = V(0x0F40 + n) & 12;
    tiles = turn + (enemy_id(n) == BUZZY_BEETLE ? 0x10 : 0);
    if ((state & 15) == EN_STOMPED) {
        tiles += 0x20;
        scratch(4) |= 0x80;                     /* upside down */
    }
    s = (u8)(s + 8);
    y = (u8)(screen_y(1) + 8);
    if (y >= OFF_SCREEN_Y) y = OFF_SCREEN_Y;
    draw_shell_row(s, scratch(4) & 0x80 ? y + 2 : y, tiles);
    draw_shell_row(s + 8, screen_y(1) + (scratch(4) & 0x80 ? 18 : 16), tiles + 2);
    V(SPRITES + SECOND + 3 + s) = rom8(ROM(ShellSpriteAttrs) + turn) | scratch(4);
    V(SPRITES + SECOND + 7 + s) = rom8(ROM(DrawShellEnemy_OAMTable) + turn) | scratch(4);
    V(SPRITES + SECOND + 11 + s) = rom8(ROM(DrawShellEnemy_OAMTable_2) + turn) | scratch(4);
    V(SPRITES + SECOND + 15 + s) = rom8(ROM(DrawShellEnemy_OAMTable_3) + turn) | scratch(4);
    V(0x0F49)++;
    return 1;
}

/* ---------------------------------------------------------------- hammers, coins, sparkles */

void draw_hammer(u32 m)
{
    u32 s = V(0x0B62 + m), turn = !frozen && (V(0x0039 + m) & 0x7F) == 1 ? frame >> 2 & 3 : 0, x;
    x = word(0x0E93) + rom8(ROM(SpinningShellX) + turn) - 8;
    set_word(0x00E4, x);
    put_sprite(s, x, screen_y(6) + rom8(ROM(SpinningShellY) + turn), rom8(ROM(SpinningShellTiles) + turn),
               rom8(ROM(SpinningShellAttrs) + turn));
    size_of(s) = BIG_SPRITE | (V(0x00E5) != 0);
    if ((hidden_parts(6) & 15) == 15 || (hidden_parts(6) & 0xF0)) V(0x0039 + slot) = 0;
}

#define sparkle_y            V(0x0E6D)
#define sparkle_time         V(0x0E6E)
#define sparkle_picture      V(0x0E6F)

static void sparkle_beside_screen(u32 s, u32 x)
{
    if ((x & 255) >= 0xF8) size_of(s) = size_of(s + 4) = 1;
}

static u32 sparkle_row(u32 y) { return y >= 0xB0 ? OFF_SCREEN_Y : y; }

static void draw_sparkle(void)
{
    u32 s = V(0x0B53), x = word(0x0E70) - scroll_x, k = sparkle_picture;
    set_word(0x0E6B, x);
    if (!k) {
        put_sprite(s, x, EUROPE && lost_levels ? sparkle_row(sparkle_y) : sparkle_y, 0x26, 0x29);
        sparkle_beside_screen(s, x);
    } else if (k < 6) {                         /* four sparks fly apart */
        for (u32 right = 0; right < 2; right++) {
            u32 at = right ? word(0x0E6B) + rom8(ROM(CoinSparkleY) + k)
                           : word(0x0E6B) + (rom8(ROM(CoinSparkleX) + k) | 0xFF00);
            u32 y = (u8)(sparkle_y + rom8(ROM(CoinSparkleSize) + k)), low = (u8)(y + 8), first = s + 8 * right;
            V(SPRITES + first) = V(SPRITES + 4 + first) = (u8)at;
            sparkle_beside_screen(s, at);
            if (at & 0xFF00) size_of(first) = size_of(first + 4) = 1;
            if (low >= 0xB0 && low < 0xF8) y = low = OFF_SCREEN_Y;
            V(SPRITES + 1 + first) = (u8)y;
            V(SPRITES + 5 + first) = (u8)low;
        }
        for (u32 n = 0; n < 4; n++) {
            V(SPRITES + 2 + s + 4 * n) = rom8(ROM(CoinSparkleTiles) + 4 * (k - 1) + n);
            V(SPRITES + 3 + s + 4 * n) = rom8(ROM(CoinSparkleAttrs) + 4 * (k - 1) + n);
        }
        scratch(4) = 0xFF;
    } else
        return;
    if (!--sparkle_time) {
        sparkle_time = 6;
        sparkle_picture++;
    }
}

/* A coin out of a block, then the number that rises from it. */
void draw_misc_object(u32 m)
{
    u32 object = m + 17, s = V(0x0B62 + m), y, x;
    if (V(0x0039 + m) >= 2) {
        if (!(frame & 1)) object_y(object)--;
        put_sprite(s, screen_x(6), object_y(object), 0x2E, 0x23);
        size_of(s) = BIG_SPRITE;
    } else if (object_y_speed(object) & 0x80) { /* flies up */
        y = object_y(object) < 0xB0 ? object_y(object) : OFF_SCREEN_Y;
        x = V(0x00E4) = screen_x(6) - 4;
        put_sprite(s, x, y, rom8(ROM(DrawMiscObject_OAMTable) + (frame >> 1 & 3)), 0x28);
        size_of(s) = BIG_SPRITE | (x >= 0xF0);
        return;
    }
    draw_sparkle();
}

/* ---------------------------------------------------------------- vines, the flag, the cloud */

/* Nine big sprites, the leaves on top. */
void draw_vine(u32 part)
{
    enum { PIECES = 9 };
    u32 s = V(0x0B46 + V(0x039A + part)), y = (u8)(screen_y(1) - 1), x = on_screen(10);
    scratch(0) = (u8)part;
    scratch(2) = (u8)s;
    set_word(0x00E4, x);
    V(0x00DD) = 2;
    for (u32 k = 0; k < PIECES; k++, y = (u8)(y + 16)) {
        u32 at = SECOND + s + 4 * k, shown = y;
        if (!V(0x0236) && (y & 0x80) && y < OFF_SCREEN_Y) shown = OFF_SCREEN_Y;         /* in the ground */
        if (k > V(0x0399) / 16) shown = OFF_SCREEN_Y;                                   /* not grown yet */
        put_sprite(at, screen_x(1), shown, k || part ? 0x2C : 0x2A, 0x1B);
        size_of(at) = BIG_SPRITE | (x > 0xFF);
    }
}

/* The flag, and the points that rise next to the pole.  Returns what the original leaves in X. */
u32 draw_flagpole_flag(u32 n)
{
    enum { S = 0xF0 };
    u32 x = on_screen(n + 1) + (lost_levels ? 0 : 16), wave = frame >> 3 & 3, points = 2 * V(0x010F);
    int big = 0;                                /* 5000 and 2000: the first sprite is a big one */
    set_word(0x00E4, x);
    set_word(0x00E6, x + 4);
    set_word(0x00E8, x + 12);
    if (lost_levels && (V(0x00E9) & 0x80) && word(0x00E8) < 0xFF80) return n;     /* far to the left */
    put_sprite(S, x, enemy_y(n), rom8(ROM(DrawFlagpoleFlag_OAMTable_3) + (wave == 3 ? 1 : wave)), 0x2B);
    if (V(0x070F)) {
        big = points < 4;
        put_sprite(S + 4, V(0x00E6), V(0x010D), rom8(ROM(DrawFlagpoleFlag_OAMTable) + points), 0x22);
        put_sprite(S + 8, V(0x00E8), V(0x010D), rom8(ROM(DrawFlagpoleFlag_OAMTable_2) + points), big ? 0x23 : 0x22);
    }
    size_of(S) = BIG_SPRITE | (V(0x00E5) != 0);
    size_of(S + 4) = V(0x00E7) != 0;
    V(0x00DD) = big ? 2 : 0;
    size_of(S + 8) = V(0x00DD) | (V(0x00E9) != 0);
    return V(0x070F) ? points : n;
}

/* The cloud that carries the player through the coin heavens: five big sprites and its face. */
void draw_cloud(void)
{
    enum { CLOUD = 5 };
    u32 x = on_screen(slot + 1), wave = frame & 0x18, face;
    V(0x02FF) = 4;
    for (u32 k = 0; k < CLOUD; k++)
        put_sprite(4 + 4 * k, rom8(ROM(FireworkSpriteXOffsets) + k) + screen_x(1) - 8, screen_y(1) - 4,
                   rom8(ROM(FireworkSpriteTiles) + wave + k), rom8(ROM(FireworkSpriteAttrs) + wave + k));
    /* $E6 to $EA get the high bytes of the five positions, one over the other. */
    set_word(0x00E9, x - 8);
    set_word(0x00E8, x + 8);
    set_word(0x00DF, x + 12);
    set_word(0x00DD, x + 20);
    set_word(0x00E7, x + 24);
    set_word(0x00E6, x + 40);
    set_word(0x00E5, x + 24);
    for (u32 k = 0; k < CLOUD; k++) size_of(4 + 4 * k) = BIG_SPRITE | (V(0x00EA - k) != 0);
    V(0x00E4) = 0;
    if (hard_enemies) {                         /* a short one */
        V(SPRITES + 0x0D) = V(SPRITES + 0x11) = OFF_SCREEN_Y;
        face = word(0x00DF);
    } else {
        V(SPRITES + 0x15) = OFF_SCREEN_Y;
        face = word(0x00DD);
    }
    size_of(0) = face > 0xFF;
    put_sprite(0, face, (frame >> 4 & 1) + screen_y(1), 0xE7, 0x2C);
}

/* ================================================================ glue */

BOTH_GAMES(SpawnHitEffect, RTL, 700)
{
    show_hit(c->X);
    return DONE;
}

/* Goes on with the colours of the level. */
BOTH_GAMES(ChkLavaSplash, RTL, 300)
{
    if (check_lava()) c->A = reg_a(c) | (u32)V(0x00E8) << 8;    /* the colours start with this */
    V(c->S) = (u8)(c->DB >> 16);
    c->S--;
    c->DB = ROM(CyclePalettes) & 0xFF0000;
    return ROM(CyclePalettes);
}

BOTH_GAMES(DrawPodoboo, RTL, 970)
{
    draw_podoboo(c->X);
    return DONE;
}

BOTH_GAMES(RunPodobooEffect, RTL, 1800)
{
    draw_podoboo_splash(c->X);
    return DONE;
}

BOTH_GAMES(DrawBulletBill, RTL, 1700)
{
    draw_bullet(c->X);
    c->X = slot;
    return DONE;
}

BOTH_GAMES(DrawBulletBillSpawnEffect, RTS, 400)
{
    draw_smoke(c->X);
    return DONE;
}

BOTH_GAMES(DrawShellEnemy, RTL, 370)
{
    c->CF = (u32)draw_shell(slot, c->Y);
    if (c->CF) c->Y = (c->Y + 24) & 255;
    return DONE;
}

BOTH_GAMES(DrawHammer, RTL, 1100)
{
    draw_hammer(c->X);
    c->X = slot;
    return DONE;
}

BOTH_GAMES(DrawMiscObject, RTL, 2100)
{
    draw_misc_object(c->X);
    return DONE;
}

BOTH_GAMES(DrawVine, RTL, 10000)
{
    draw_vine(c->Y);
    return DONE;
}

BOTH_GAMES(DrawFlagpoleFlag, RTL, 2100)
{
    c->X = draw_flagpole_flag(c->X);
    return DONE;
}
