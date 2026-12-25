/* Super Mario World: names of variables that many routines use. */
#ifndef PORT_SMW_H
#define PORT_SMW_H
#include "../core/snes.h"
#include "game.h"

/* A table in the cartridge, by its address or its label. */
static inline const u8 *cart_table(u32 a) { return cart_rom + ((a >> 1 & 0x3f8000) | (a & 0x7fff)); }
#define TABLE(name)          cart_table(AT_SMW_##name)
void smw_unpack_graphics(u32 file);     /* one of the 50 files to $7EAD00 */
static inline u32 rom_word(const u8 *table, u32 i) { return table[i] | (u32)table[i + 1] << 8; }

/* $00-$0F: every routine's scratch bytes.  Some callers read them, so the values the original leaves
 * there are kept. */
#define scratch(n)           V(n)

/* Register Y, as the original's routines leave it.  SMW_JumpEngine keeps it in scratch $03 when the next sprite's turn
 * comes, and SMW_SprDrawFallingDead takes it for a sprite's number. */
#define last_y               cpu.Y

/* Sprites (enemies, items, platforms ...): twelve slots, one byte of each variable per slot.  The code for
 * vertical movement is used for horizontal movement as well, with a slot number that is 12 higher. */
enum { SPRITES = 12 };
#define this_sprite          V(0x15E9)          /* the slot being worked on */
#define sprite_id(n)         V(0x009E + (n))
#define sprite_y_speed(n)    V(0x00AA + (n))    /* pixels per frame * 16, signed */
#define sprite_x_speed(n)    V(0x00B6 + (n))
#define sprite_state(n)      V(0x00C2 + (n))    /* use depends on the sprite */
#define sprite_y_low(n)      V(0x00D8 + (n))
#define sprite_x_low(n)      V(0x00E4 + (n))
#define sprite_status(n)     V(0x14C8 + (n))
#define sprite_y_high(n)     V(0x14D4 + (n))
#define sprite_x_high(n)     V(0x14E0 + (n))
#define sprite_y_part(n)     V(0x14EC + (n))
#define sprite_misc_1504(n)  V(0x1504 + (n))    /* misc: use depends on the sprite */
#define sprite_misc_1510(n)  V(0x1510 + (n))
#define sprite_misc_151C(n)  V(0x151C + (n))
#define sprite_misc_1528(n)  V(0x1528 + (n))
#define sprite_misc_1534(n)  V(0x1534 + (n))
#define sprite_timer(n)      V(0x1540 + (n))    /* these count down every frame */
#define sprite_untouchable(n) V(0x154C + (n))   /* by the player */
#define sprite_timer_1558(n) V(0x1558 + (n))
#define sprite_no_sprites(n) V(0x1564 + (n))    /* does not touch other sprites */
#define sprite_misc_1570(n)  V(0x1570 + (n))
#define sprite_direction(n)  V(0x157C + (n))    /* 0 right, 1 left */
#define sprite_blocked(n)    V(0x1588 + (n))    /* 1 right, 2 left, 4 below, 8 above; $20-$80 by layer 2 */
#define sprite_misc_1594(n)  V(0x1594 + (n))
#define sprite_off_x(n)      V(0x15A0 + (n))    /* off the screen, left or right */
#define sprite_turning(n)    V(0x15AC + (n))    /* timer */
#define sprite_slope(n)      V(0x15B8 + (n))    /* of the ground it stands on */
#define sprite_far_off(n)    V(0x15C4 + (n))
#define sprite_on_tongue(n)  V(0x15D0 + (n))    /* of Yoshi */
#define sprite_no_blocks(n)  V(0x15DC + (n))    /* ignores the level */
#define sprite_oam(n)        V(0x15EA + (n))    /* its first entry in the picture's sprite list */
#define sprite_look(n)       V(0x15F6 + (n))    /* palette and so on */
#define sprite_frame(n)      V(0x1602 + (n))
#define sprite_misc_160E(n)  V(0x160E + (n))
#define sprite_list_index(n) V(0x161A + (n))    /* in the level's list, or $FF */
#define sprite_kills(n)      V(0x1626 + (n))
#define sprite_behind(n)     V(0x1632 + (n))    /* behind the climbing net */
#define sprite_timer_163E(n) V(0x163E + (n))
#define sprite_in_water(n)   V(0x164A + (n))    /* 1 water, $81 lava */
#define sprite_off_y(n)      V(0x186C + (n))    /* bits: which rows are off the screen */
#define sprite_misc_187B(n)  V(0x187B + (n))
#define sprite_timer_1FE2(n) V(0x1FE2 + (n))
/* What a kind of sprite is like, as six bytes of bits. */
#define sprite_traits_1(n)   V(0x1656 + (n))
#define sprite_traits_2(n)   V(0x1662 + (n))
#define sprite_traits_3(n)   V(0x166E + (n))
#define sprite_traits_4(n)   V(0x167A + (n))
#define sprite_traits_5(n)   V(0x1686 + (n))
#define sprite_traits_6(n)   V(0x190F + (n))
enum { FREE = 0, FIRST_FRAME = 1, FALLS_DEAD = 2, SQUISHED = 3, SPIN_KILLED = 4, SINKS = 5, NORMAL = 8, STUNNED = 9,
       KICKED = 10, CARRIED = 11 };                                             /* sprite_status */
enum { RIGHT_BLOCKED = 1, LEFT_BLOCKED = 2, WALLS = 3, ON_GROUND = 4, AT_CEILING = 8 }; /* sprite_blocked */

static inline u32 sprite_x(u32 n) { return sprite_x_low(n) | (u32)sprite_x_high(n) << 8; }
static inline u32 sprite_y(u32 n) { return sprite_y_low(n) | (u32)sprite_y_high(n) << 8; }
static inline void set_sprite_x(u32 n, u32 x) { sprite_x_low(n) = (u8)x; sprite_x_high(n) = (u8)(x >> 8); }
static inline void set_sprite_y(u32 n, u32 y) { sprite_y_low(n) = (u8)y; sprite_y_high(n) = (u8)(y >> 8); }

/* The screen's position in the level. */
#define camera_x             word(0x001A)
#define camera_y             word(0x001C)
#define layer_flags          V(0x005B)          /* bit 0: a vertical level, bit 7: layer 2 is solid too */
#define level_screens        V(0x005D)
#define frame                V(0x0013)
#define frozen               V(0x009D)          /* sprites stand still */
#define water_level          V(0x0085)
#define sprite_priority      V(0x0064)          /* of sprites against the layers */
#define tileset              V(0x1931)

/* The player. */
#define player_x             word(0x0094)
#define player_y             word(0x0096)
#define player_x_now         word(0x00D1)       /* this frame */
#define player_y_now         word(0x00D3)
#define player_x_speed       V(0x007B)
#define player_y_speed       V(0x007D)
#define player_action        V(0x0071)          /* 0: in control */
#define player_in_air        V(0x0072)
#define player_ducks         V(0x0073)
#define player_climbs        V(0x0074)
#define player_direction     V(0x0076)
#define power_up             V(0x0019)
#define riding_yoshi         V(0x187A)
#define spin_jump            V(0x140D)
#define carries_something    V(0x1470)
#define protected_time       V(0x1497)          /* after being hurt */
#define star_time            V(0x1490)
#define buttons_held         V(0x0015)          /* B, Y, Select, Start, directions */
#define buttons_new          V(0x0016)
#define coin_switch_time     V(0x14AD)
#define silver_switch_time   V(0x14AE)
#define arena                V(0x0D9B)          /* bit 7: a rotating room, bit 6: a boss's */

/* The level's blocks: numbers of nine bits, low bytes at $7EC800, high ones at $7FC800. */
#define block_low            V(0x1693)          /* of the block found last */
#define block_x              word(0x009A)       /* a point in it */
#define block_y              word(0x0098)
#define looks_at_layer_2     V(0x185E)

/* Sprites as the video chip wants them (X, Y, tile, attributes), and one byte each with
 * the ninth bit of X and the size.  Those of the slots use the second half. */
#define oam_x(k)             V(0x0300 + (k))    /* k: number * 4 */
#define oam_y(k)             V(0x0301 + (k))
#define oam_tile(k)          V(0x0302 + (k))
#define oam_look(k)          V(0x0303 + (k))
#define oam_size(i)          V(0x0460 + (i))    /* i: number */
enum { OFF_SCREEN_Y = 0xF0 };

/* Sound effects to start this frame. */
#define sound_1              V(0x1DF9)
#define sound_4              V(0x1DFC)

/* One tile of a sprite of several, relative to the place in scratch $00 and $01.  Returns the next k. */
static inline u32 smw_put_tile(u32 k, u32 x, u32 y, u32 tile, u32 look)
{
    oam_x(k) = (u8)(V(0) + x);
    oam_y(k) = (u8)(V(1) + y);
    oam_tile(k) = (u8)tile;
    oam_look(k) = (u8)look;
    return (k + 4) & 0xff;
}

/* Runs code that is not rewritten, for sprite slot n: ending with RTS or with RTL. */
static inline void sprite_code(u32 routine, u32 n) { cpu.X = n; call_near(&cpu, routine); }
static inline void far_sprite_code(u32 routine, u32 n) { cpu.X = n; call_far(&cpu, routine); }

/* Calls through a table of addresses: the original leaves some scratch bytes behind. */
u32 smw_table_entry(u32 table, u32 index);
u32 smw_state_routine(u32 table, u32 state);

/* smw_blocks.c */
u32 smw_switch_block(u32 high);
u32 smw_block_at_point(void);
/* smw_sprites.c */
u32 smw_sprite_tile(u32 n, u32 point);
void smw_save_hit_block(void);
u32 smw_slope_height(u32 tile);
void smw_sprite_wall(u32 n, u32 side);
void smw_sprite_floor_or_ceiling(u32 n);
u32 smw_sprite_touches_level(u32 n);          /* these return the time */
void smw_move_sprite(u32 n);
void smw_move_sprite_x(u32 n);
u32 smw_move_and_fall(u32 n);
void smw_turn_sprite_now(u32 n);
void smw_turn_sprite(u32 n);
void smw_turn_if_blocked(u32 n);
void smw_set_ground_speed(u32 n);
void smw_leave_if_off_screen(u32 n, u32 range);
void smw_erase_sprite(u32 n);
u32 smw_run_sprite_timers(u32 n);
u32 smw_random_number(void);
void smw_multiply(void);                       /* $00 * $02 to $04, 16 bits each */
/* smw_sprite_draw.c */
int smw_find_on_screen(u32 n);
void smw_hide_sprite_tiles(u32 n, u32 i);
void smw_draw_one_tile(u32 n, u32 extra);
void smw_draw_one_tile_from_afar(u32 n);
u32 smw_in_bank_31(u32 (*run)(u32), u32 n);
void smw_own_code(u32 routine, u32 n);
void smw_draw_two_tiles(u32 n);
void smw_finish_drawing(u32 n, u32 size, u32 last);
void smw_draw_wing(u32 n);
void smw_draw_shell(u32 n, u32 shown);
void smw_draw_spinning_shell(u32 n);
/* smw_sprite_touch.c */
u32 smw_player_side(u32 n);
u32 smw_player_above(u32 n);
void smw_player_box(void);
void smw_sprite_box(u32 n, int second);
int smw_boxes_touch(void);
int smw_touches_player(u32 n);
int smw_touches_player_often(u32 n);
int smw_player_contact(u32 n);
u32 smw_touch_sprites(u32 n);
void smw_face_player(u32 n);
void smw_kick_sound(void);
void smw_hit_star_at_sprite(u32 n);
void smw_hit_star_at_player(u32 n);
void smw_bounce_off(void);
void smw_give_points(u32 n, u32 kind);
/* smw_sprites_2.c */
int smw_find_on_screen_32(u32 n);
int smw_find_on_screen_33(u32 n);
void smw_draw_four_tiles(u32 n, u32 pose, u32 down);
void smw_leave_32(u32 n, u32 range);
void smw_leave_33(u32 n, u32 range);
void smw_move_32(u32 n);
void smw_move_extended(u32 n);
void smw_side_of_player(u32 distance, u32 to);
void smw_turn_point(void);
void smw_draw_wheel_rider(u32 n);
/* smw_sprites_3.c */
int smw_run_bank_33(u32 n, u32 *time);
/* smw_ghosts.c */
int smw_stands_on(u32 n);
/* smw_boss_rooms.c */
void smw_on_a_circle(u32 at, u32 radius);
/* smw_walkers.c */
void smw_animate_two_frames(u32 n);
void smw_draw_walker(u32 n);
#endif
