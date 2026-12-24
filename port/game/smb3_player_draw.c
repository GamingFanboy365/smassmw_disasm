/* Super Mario Bros. 3: drawing the player. */
#include "smb3.h"

/* The player is three sprites wide and four high.  The last six are the upper half. */
enum { ROWS = 4, COLUMNS = 3, NUM_SPRITES = 12 };
static inline u32 sprite_of(u32 column, u32 row) { return (row < 2 ? 6 : 0) + 2 * column + (row & 1); }
#define MIRRORED     0x40
#define UPSIDE_DOWN  0x80

typedef struct { u8 x, y, tile, look; } Sprite;
static Sprite *sprite_at(u32 offset) { return (Sprite *)&wram[SPRITES + offset]; }

#define appear_time          V(0x0555)          /* turns into something: flickers */
#define turn_time            V(0x0558)
#define kick_time            V(0x0557)
#define somersault_time      V(0x1CF5)
#define player_screen_page   V(0x0544)          /* not 0: above or below the screen */
#define screen_x(column)     (0xD8 + 2 * (column))

/* ---------------------------------------------------------------- tiles and colours */

/* A two-byte number at any place in the cartridge. */
static inline u32 number(const u8 *at) { return at[0] | (u32)at[1] << 8; }

/* The six pieces of the player's picture that are to be sent to the video chip. */
static void choose_tiles(void)
{
    const u8 *offsets = ROM(PlayerTileOffsets), *pieces;
    u32 page = ROM(PlayerFramePages)[player_picture >> 1], form = power_up, start;
    if (page >= 0x20) form = page == 0x48 ? 7 : 8;
    if (current_player) form += 9;
    start = ((page + ROM(PlayerFormPageBase)[form]) & 0xFF) << 8;
    set_word(0, start);
    V(0x0238) = ROM(PlayerFormBanks)[form];
    set_word(4, AT_SMB3_PlayerFrameSlots & 0xFFFF);
    scratch(6) = AT_SMB3_PlayerFrameSlots >> 16;
    pieces = ROM(PlayerFrameSlots) + number(ROM(PlayerFrameSlotOfs) + player_picture);
    for (u32 n = 0; n < 6; n++)
        HALF(0x0220 + 2 * n) = (u16)(start + number(offsets + pieces[n]));
}

static void load_sprite_palette(void)
{
    u32 n = scratch(0xD8) = V(0x02C7) & 3;
    n *= 3;
    scratch(0x0D) = ROM(LoadSpritePalette02C7_Temp0DTable)[n];
    scratch(0x0E) = ROM(LoadSpritePalette02C7_Temp0ETable)[n];
    scratch(0x0F) = ROM(LoadSpritePalette02C7_Temp0FTable)[n];
    memcpy(&wram[0x14E0], in_memory((u32)scratch(0x0F) << 16 | word(0x0D)), 32);
    V(0x1500) = 1;
}

/* With the star the colours change all the time, and more slowly towards its end. */
static void change_star_colours(void)
{
    if (star_time == 1)
        V(0x02C7) = 0;
    else if (--V(0x02C6) >= 0x80) {
        V(0x02C6) = star_time >= 0x40 ? 3 : star_time < 0x1E ? 6 : 5;
        V(0x02C7) = star_time < 5 ? 0 : V(0x02C7) + 1;
    }
    load_sprite_palette();
}

/* The attributes of the player's sprites without the mirroring: palette and priority. */
static u32 colours(void)
{
    enum { NORMAL = 0x2E, BEHIND = 0x10 };
    u32 look = 0;
    if (appear_time)
        look = frame >> 2 & 3;
    else if (star_time) {
        if (frame & 1) star_time--;
        if (star_time == 0x20 && !switch_time) music = V(0x1062);   /* back to the level's music */
        look = (star_time >= 0x20 ? frame : frame >> 2) & 3;
    }
    look = 0x20 | look << 1;
    if (look == 0x20) look = NORMAL;
    if (star_time) {
        change_star_colours();
        look = (look & 0xF1) | 0x0E;
    }
    if (behind_scenery || sinking) look = (look & 0xCF) | BEHIND;
    return look;
}

/* ---------------------------------------------------------------- the sprites */

static void set_row(Sprite *s, u32 row, u32 y)
{
    for (u32 column = 0; column < COLUMNS; column++) s[sprite_of(column, row)].y = (u8)y;
}

static void move_column(Sprite *s, u32 column, u32 by)
{
    for (u32 row = 0; row < ROWS; row++) s[sprite_of(column, row)].x += (u8)by;
}

static void swap_tiles(Sprite *s, u32 row)
{
    Sprite *left = &s[sprite_of(0, row)], *right = &s[sprite_of(1, row)];
    u8 tile = left->tile;
    left->tile = right->tile;
    right->tile = tile;
}

static void set_ninth_bits(u32 first, u32 column)
{
    u32 bit = V(screen_x(column) + 1) & 1;
    for (u32 row = 0; row < ROWS; row++) V(SPRITE_SIZES + first + sprite_of(column, row)) = (u8)bit;
}

static void find_place_on_screen(void)
{
    u32 x = object_x_place(0) - scroll_x, y = object_y_place(0) - split_word(0x0543, 0x0542);
    set_word(0, object_x_place(0));
    for (u32 column = 0; column < COLUMNS; column++) set_word(screen_x(column), x + 8 * column);
    if (vertical_level) V(0xD9) = V(0xDB) = V(0xDD) = 0;
    player_screen_x = (u8)x;
    player_screen_y = (u8)y;
    player_screen_page = (u8)(y >> 8);
}

/* The shoe covers the lower half, and the player sits higher in it. */
static void draw_shoe(Sprite *s)
{
    u32 y = power_up ? 0 : 6, tile = frame & 8 ? 0x2C : 0x2A, look;
    set_word(0, y);
    if (in_air) {
        u32 speed = player_y_speed < 0x80 ? player_y_speed : (u8)~player_y_speed;
        int up = 2 - (int)(speed >> 4);
        if (up > 0) y += (u32)up;
    }
    y += player_screen_y;
    set_row(s, 0, y);
    set_row(s, 1, (y & 0xFF) + 8);
    look = (s[0].look & 0xF0) | 5;
    s[0].tile = 0x28;
    s[1].tile = 0x29;
    s[2].tile = (u8)tile;
    s[3].tile = (u8)(tile + 1);
    for (u32 n = 0; n < 4; n++) s[n].look = (u8)look;
    if (look & MIRRORED) { swap_tiles(s, 2); swap_tiles(s, 3); }
}

/* The third column holds the tail while the player kicks. */
static void draw_tail_behind(Sprite *s)
{
    u32 tile = ROM(DrawPlayer_Table)[power_up];
    for (u32 n = 0; n < 2; n++) {
        Sprite *tail = &s[sprite_of(2, n)];
        tail->x = (u8)(s[6].x + (facing ? 16 : -8));
        tail->y = s[n].y;
        tail->tile = (u8)(tile + n);
        tail->look = s[6 + n].look | 1;
    }
}

static void place_sprites(void)
{
    enum { WITH_TAIL_BEHIND = 0x5A };
    u32 look = scratch(0) = (u8)colours(), at = word(0xC4), row, column;
    Sprite *s = sprite_at(at);

    look |= facing & (MIRRORED | UPSIDE_DOWN);
    for (column = 0; column < COLUMNS; column++) {
        for (row = 0; row < ROWS; row++) {
            Sprite *p = &s[sprite_of(column, row)];
            p->x = (u8)(player_screen_x + 8 * column);
            p->y = (u8)(player_screen_y + 8 * row);
            p->tile = (u8)((row < 2 ? 0 : 6) + 2 * column + (row & 1));
            p->look = (u8)look;
        }
        set_ninth_bits(at >> 2, column);
    }
    if (HALF(0x0226) == HALF(0x0228))           /* seen from the front: the right half is the left one mirrored */
        for (row = 0; row < ROWS; row++) {
            s[sprite_of(0, row)].look &= (u8)~MIRRORED;
            s[sprite_of(1, row)].look |= MIRRORED;
        }
    if (facing & MIRRORED) {
        swap_tiles(s, 2);
        swap_tiles(s, 3);
        move_column(s, 2, -24u);
        if (!vertical_level) {
            set_word(screen_x(2), word(screen_x(2)) - 24);
            set_ninth_bits(at >> 2, 2);
        }
        swap_tiles(s, 0);
        swap_tiles(s, 1);
        if (spinning_jump) for (column = 0; column < COLUMNS; column++) move_column(s, column, 8);
    }
    if (in_shoe) draw_shoe(s);
    if (player_picture == WITH_TAIL_BEHIND && !spinning_jump) draw_tail_behind(s);
    if (facing & UPSIDE_DOWN) {
        u32 third = s[0].y, fourth = s[1].y;
        set_row(s, 1, third);
        set_row(s, 2, third - 8);
        set_row(s, 0, fourth);
        set_row(s, 3, fourth - 24);
    }
}

/* Hides the halves of the player that are above or below the screen. */
static void hide_rows(u32 at)
{
    enum { STATUS_BAR = 0xC0 };
    Sprite *s = sprite_at(at);
    u32 y = player_screen_page << 8 | player_screen_y;
    int upper, lower;
    if (y >= 0x8000) {
        upper = y < 0x10000 - 16;
        lower = y < 0x10000 - 32;
    } else {
        upper = y >= STATUS_BAR;
        lower = y >= STATUS_BAR - 16;
    }
    V(0x0583) = (u8)upper;
    if (upper) { set_row(s, 0, OFF_SCREEN_Y); set_row(s, 1, OFF_SCREEN_Y); }
    if (lower) { set_row(s, 2, OFF_SCREEN_Y); set_row(s, 3, OFF_SCREEN_Y); }
}

/* In a level that goes up the screen's left and right edge are connected: a column that is cut by the edge
 * is drawn on both sides. */
static void draw_across_the_edge(Cpu *c, u32 at)
{
    for (u32 column = 0; column < COLUMNS; column++) {
        Sprite *s = sprite_at(at + 8 * column), *copy = sprite_at(0);
        c->CF = s->x >= 0xF8;
        c->Y = 8 * column;
        if (!c->CF) continue;
        V(0xD8) = (u8)(8 * column);
        copy[0] = s[0];
        copy[1] = s[1];
        copy[2] = s[6];
        copy[3] = s[7];
        copy[1].x = copy[2].x = copy[3].x = copy[0].x;
        at = c->Y = (at + 8 * column) >> 2;
        c->CF = 0;
        V(SPRITE_SIZES + at) = V(SPRITE_SIZES + at + 1) = V(SPRITE_SIZES + at + 6) = V(SPRITE_SIZES + at + 7) = 1;
        memset(&wram[SPRITE_SIZES], 0, 4);
        return;
    }
}

/* The original's callers may look at all registers afterwards. */
static u32 draw(Cpu *c)
{
    u32 at = word(0xC4);
    choose_tiles();
    find_place_on_screen();
    c->A = (object_x_place(0) - scroll_x + 16) & 0xFF00;
    /* After a hit the player blinks.  In those frames the original has its index still on the picture's number, and
     * hides a few bytes somewhere else. */
    if (hurt_time && hurt_time-- & 2) at = player_picture;
    else {
        place_sprites();
        c->A = 0;
    }
    hide_rows(at);
    c->X = at & 0xFF;
    c->Y = OFF_SCREEN_Y;
    c->CF = V(0x52) >= V(0x53);
    if (pipe_travel && !(V(0x52) == 0xFF && V(0x53) == 0xFF)) {
        if (V(0x0350) != 3) return AT_SMB3_DrawPlayer_HideOffscreenRows_Check52;     /* and the pipe in front */
        c->CF = 1;
    }
    c->X = V(0xC4);
    if (vertical_level) draw_across_the_edge(c, V(0xC4));
    return DONE;
}

void draw_player(Cpu *c) { call_far(c, AT_SMB3_DrawPlayer); }

/* ---------------------------------------------------------------- pictures for special movements */

static void choose_special_picture(void)
{
    const u8 *carry = ROM(PlayerSetFastRunFrame_PlayerFrameTable_2);
    u32 small = power_up ? 0 : 4, speed = player_x_speed < 0x80 ? player_x_speed : (u8)-player_x_speed;

    if (speed >= 0x37 && !flying_time && !crouching && !in_shoe && !climbing && !sliding)
        player_picture = ROM(PlayerSetFastRunFrame_PlayerFrameTable)[leg_position + small];
    if (spinning_jump) {
        facing = ROM(PlayerSetFastRunFrame_Table)[frame >> 1 & 7] ^ (player_x_speed < 0x80 ? 0 : MIRRORED);
        player_picture = (u8)((frame >> 1 & 3) * 2 + 0x34);
    }
    if (carrying) player_picture = carry[(in_air ? power_up ? 0 : 1 : leg_position) + small];
    if (!turn_time && carrying && facing != V(0x056C)) turn_time = 7;
    if (turn_time) {                            /* turns round with a shell in the hands */
        turn_time--;
        player_picture = power_up ? 0x0A : 0x64;
    }
    if (kick_time) {
        tail_swipe = 0;
        player_picture = power_up ? 0x5A : 0x84;
        kick_time--;
    }
    if (somersault_time) {
        u32 form = !power_up ? 0 : power_up == FROG ? 12 : PLAYER_POWER_FLAGS & HAS_TAIL ? 8 : 4, step = frame >> 2 & 3;
        somersault_time--;
        scratch(0) = (u8)form;
        facing = ROM(PlayerSetFastRunFrame_PlayerFacingTable)[step >> 1];
        player_picture = ROM(PlayerSetFastRunFrame_PlayerFrameTable_3)[form + step];
    }
    if (V(0x1CF4)) player_picture = ROM(PlayerSetFastRunFrame_PlayerFrameTable_4)[power_up];
}

/* ================================================================ glue */

ROUTINE(SMB3_SetupPlayerTileDMAFromFrame, RTL, 0) 
{
    choose_tiles();
    c->A = HALF(0x022A);
    return DONE;
}

ROUTINE(SMB3_LoadSpritePalette02C7, RTL, 0) 
{
    load_sprite_palette();
    c->A = (c->A & 0xFF) | V(0x14E1) << 8;
    c->Y = 0xFE;
    return DONE;
}

ROUTINE(SMB3_DrawPlayer, RTL, 0) { return draw(c); }
ROUTINE(SMB3_PlayerSetFastRunFrame, RTS, 0) { choose_special_picture(); return DONE; }
