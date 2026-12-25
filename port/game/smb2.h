/* Super Mario Bros. 2: variables and shared functions. */
#ifndef PORT_SMB2_H
#define PORT_SMB2_H
#include "game.h"

/* A table in the cartridge: by its name in the disassembly, or, if it has none there, by its address in
 * bank $11 of both versions. */
static inline const u8 *rom_at(u32 a) { return cart_rom + ((a >> 1 & 0x3f8000) | (a & 0x7fff)); }
#define TABLE(name)          rom_at(AT_SMB2_##name)
#define TABLE2(usa, europe)  rom_at(0x110000 | (EUROPE ? (europe) : (usa)))
/* The pointer of three bytes in work RAM, and what it leads to. */
static inline u32 smb2_pointer(u32 at) { return word(at) | (u32)V(at + 2) << 16; }
static inline const u8 *smb2_memory(u32 a) { return (a >> 16 | 1) == 0x7F ? wram + (a & 0x1FFFF) : rom_at(a); }
static inline u32 table_word(const u8 *t) { return t[0] | (u32)t[1] << 8; }
/* The European games run 50 frames a second instead of 60. */
#define SPEED(usa, europe)   (EUROPE ? (europe) : (usa))

/* $00-$0F: every routine's scratch bytes.  Some routines read what another one left there, so the values
 * of the original are kept. */
#define scratch(n)           V(n)

/* What the original leaves in the Y register and in the carry flag.  Often some code that comes much later
 * goes on with them: a subtraction that does not set the carry first is off by one then, and
 * jumps through a table save Y in $0D.  So routines that matter note both here. */
extern struct Left { u32 x, y, carry; } left;                /* x: only where it says so */

/* The player and the nine objects share their tables.  "Body" 0 is the player, object n is body n + 1. */
#define body_x_page(b)       V(0x0014 + (b))
#define body_x(b)            V(0x0028 + (b))
#define body_y_page(b)       V(0x001E + (b))
#define body_y(b)            V(0x0032 + (b))
#define body_x_speed(b)      V(0x003C + (b))    /* pixels per frame * 16, signed */
#define body_y_speed(b)      V(0x0046 + (b))
#define body_state(b)        V(0x0050 + (b))
#define body_touches(b)      V(0x005A + (b))
#define body_x_part(b)       V(0x0407 + (b))    /* fractions of a pixel */
#define body_y_part(b)       V(0x0411 + (b))
#define body_x_push(b)       V(0x04CC + (b))    /* added to the speed for one frame */
#define body_y_push(b)       V(0x04D6 + (b))
enum { TOUCH_RIGHT = 1, TOUCH_LEFT = 2, TOUCH_FLOOR = 4, TOUCH_CEILING = 8, WAS_HIT = 0x10 };   /* body_touches */

/* Objects: enemies, things to throw, platforms... */
#define slot                 V(0x0012)          /* the object being worked on */
#define object_x_page(n)     body_x_page((n) + 1)
#define object_x(n)          body_x((n) + 1)
#define object_y_page(n)     body_y_page((n) + 1)
#define object_y(n)          body_y((n) + 1)
#define object_x_speed(n)    body_x_speed((n) + 1)
#define object_y_speed(n)    body_y_speed((n) + 1)
#define object_state(n)      body_state((n) + 1)
#define object_touches(n)    body_touches((n) + 1)
#define object_type(n)       V(0x0090 + (n))
#define object_look(n)       V(0x0065 + (n))    /* sprite attributes and more */
#define object_facing(n)     V(0x006F + (n))    /* 1 right, 2 left */
#define object_timer(n)      V(0x0086 + (n))
#define object_step(n)       V(0x009F + (n))    /* of its animation */
#define object_carried(n)    V(0x00A8 + (n))    /* by the player; more than 1 while it is lifted */
#define object_own(n)        V(0x0079 + (n))    /* two bytes for whatever its kind needs */
#define object_own_2(n)      V(0x00B1 + (n))
#define object_thrown(n)     V(0x042F + (n))
#define object_flags(n)      V(0x046E + (n))    /* see the tables of its kind */
#define object_box(n)        V(0x0489 + (n))    /* number of its rectangle for collisions */
#define object_probes(n)     V(0x0492 + (n))    /* number of its points for touching the level */
#define object_list_entry(n) V(0x0441 + (n))    /* where it is in the area's list, or $FF */
#define object_shakes(n)     V(0x044A + (n))
#define object_flashes(n)    V(0x045C + (n))    /* counts down after a hit */
#define object_waits(n)      V(0x0438 + (n))    /* counts down every other frame */
#define object_timer_2(n)    V(0x0453 + (n))
enum { GONE = 0, ALIVE = 1, DEFEATED = 2, BLOCK_APPEARS = 3, EXPLODES = 4, VANISHES = 5, RISES_AWAY = 6,
       WOBBLES = 7 };                                                                   /* object_state */

#define frame                V(0x0010)
#define horizontal_area      V(0x00EB)          /* 0: the area goes up and down */
#define player_state         body_state(0)
enum { NORMAL = 0, CLIMBS = 1, LIFTS = 2, CLIMBS_OUT = 3, GOES_DOWN = 4, COMES_UP = 5, WALKS_AWAY = 6, DIES = 7, CHANGES_SIZE = 8 };
#define player_facing        V(0x009D)          /* 1 right, 0 left */
#define player_carries       V(0x009C)
#define carried_slot         V(0x042D)
#define player_ducks         V(0x009A)
#define player_in_air        V(0x0099)
#define player_picture       V(0x00C7)
#define character            V(0x008F)
enum { MARIO = 0, PRINCESS = 1, TOAD = 2, LUIGI = 3 };
#define player_small         V(0x06C2)
#define health               V(0x04C3)
#define scenes_stop          V(0x041B)          /* the player stands still */
#define in_sub_area          V(0x0628)          /* 1 a jar, 2 subspace */
#define level                V(0x0533)
#define area                 V(0x0534)
#define world                V(0x0635)
#define star_time            V(0x04E1)
#define time_stopped         V(0x0500)          /* after a stopwatch */

/* The camera. */
#define camera_x             V(0x04C1)
#define camera_x_page        V(0x04BF)
#define camera_y             V(0x00CB)
#define camera_y_page        V(0x00CA)

#define buttons_held         V(0x00F6)          /* right, left, down, up, start, select, B, A from bit 0 on */
#define buttons_new          V(0x00FA)
#define buttons_held_2       V(0x00F8)          /* -, -, -, -, R, L, X, A */
#define buttons_new_2        V(0x00FC)
#define sound_0              V(0x1DE0)
#define sound_1              V(0x1DE1)
#define music                V(0x1DE2)
#define sound_3              V(0x1DE3)

/* Sprites as the video chip wants them (X, Y, tile, attributes), and one byte each with
 * the ninth bit of X and the size. */
#define SPRITES              0x0800
#define SPRITE_SIZES         0x0A20
#define SPRITE_BITS          0x0A00
#define turn                 V(0x0400)          /* which sprites belong to which slot: counts 8 to 0 */
#define sprite_x(s)          V(SPRITES + (s))   /* s: sprite number * 4 */
#define sprite_y(s)          V(SPRITES + 1 + (s))
#define sprite_tile(s)       V(SPRITES + 2 + (s))
#define sprite_look(s)       V(SPRITES + 3 + (s))
#define sprite_size(s)       V(SPRITE_SIZES + ((s) >> 2))
enum { OFF_SCREEN_Y = 0xF0 };

/* smb2_tiles.c */
u32 smb2_page_and_row(u32 page, u32 *y);
u32 smb2_tile_at(u32 body, u32 probe);
int smb2_is_solid(u32 tile, u32 mode);
u32 smb2_clear_touches(u32 body);
u32 smb2_object_touches_level(u32 n, u32 mode);

/* smb2_draw.c */
void smb2_call(Cpu *c, u32 routine, u32 n, u32 a);
void smb2_call_far(Cpu *c, u32 routine, u32 n, u32 a);
u32 smb2_find_free_sprites(void);
void smb2_draw_object(Cpu *c, u32 n);
void smb2_draw_object_tiles(u32 n, u32 tile);

/* smb2_objects.c */
u32 smb2_jump_table(u32 table, u32 entry);
void smb2_update_objects(Cpu *c);
u32 smb2_player_side(u32 n);
void smb2_turn_around(u32 n);
void smb2_set_attributes(u32 n);

/* smb2_contacts.c */
void smb2_object_contacts(Cpu *c, u32 n);
void smb2_stop_player_at_wall(void);

/* smb2_player.c */
void smb2_update_player(Cpu *c);

/* smb2_scroll.c */
void smb2_scroll_sideways(Cpu *c);
void smb2_pack_sprite_sizes(void);       /* smb2_draw.c */
#endif
