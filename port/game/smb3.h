/* Super Mario Bros. 3: variables and tables that its hand-written files share. */
#ifndef PORT_SMB3_H
#define PORT_SMB3_H
#include "game.h"

/* A table of the cartridge by its name in the disassembly, as an array of bytes. */
static inline const u8 *in_rom(u32 a) { return cart_rom + ((a >> 1 & 0x3f8000) | (a & 0x7fff)); }
#define ROM(name)            in_rom(AT_SMB3_##name)
/* The same for an address that can also be in work RAM. */
static inline const u8 *in_memory(u32 a) { return (a >> 17) == 0x3F ? &wram[a & 0x1ffff] : in_rom(a); }
/* Entry n of a table of two-byte numbers. */
static inline u32 rom_word(const u8 *t, u32 n) { return t[2 * n] | (u32)t[2 * n + 1] << 8; }

/* A two-byte number at any place in the cartridge. */
static inline u32 number(const u8 *at) { return at[0] | (u32)at[1] << 8; }

/* Two bytes at an even address. */
typedef u16 __attribute__((may_alias)) Pair16;
#define HALF(a)              (*(Pair16 *)(wram + (a)))

/* Every routine's scratch bytes, $00-$0F.  Some callers read them, so the values the original leaves
 * there are kept. */
#define scratch(n)           V(n)

/* What the original's jump through a table of routines leaves behind.  Returns the routine's address. */
static inline u32 jump_through(Cpu *c, u32 table, u32 n)
{
    u32 bank = table & 0xFF0000, routine = rom_word(in_rom(table), n);
    set_word(0, routine);
    scratch(2) = (u8)(bank >> 16);
    scratch(3) = (u8)c->Y;
    c->A = routine;
    return bank | routine;
}

/* The game as a whole. */
#define frame                V(0x0015)
#define buttons_held         V(0x0017)          /* of the player whose turn it is */
#define buttons_new          V(0x0018)
enum { RIGHT = 1, LEFT = 2, DOWN = 4, UP = 8, START = 0x10, SELECT = 0x20, B_BUTTON = 0x40, A_BUTTON = 0x80 };
#define current_player       V(0x0726)          /* 0 Mario, 1 Luigi */
#define PLAYER_2             0x23               /* from player 1's items, cards and coins to player 2's */
#define lives(player)        V(0x0736 + (player))
#define world                V(0x0727)
#define random_number(n)     V(0x0782 + (n))
#define tileset              V(0x070A)          /* what the level is built from; 0 is the world map */
#define sound_0              V(0x1200)
#define sound_1              V(0x1201)
#define music                V(0x1202)
#define sound_3              V(0x1203)

/* Tiles for the background, sent to the video chip at the next frame. */
#define screen_list_end      V(0x1600)
#define screen_list(n)       V(0x1602 + (n))

/* Sprites as the video chip wants them (X, Y, tile, attributes), and one byte each with
 * the ninth bit of X and the size. */
#define SPRITES              0x0800
#define SPRITE_SIZES         0x0A20
#define SPRITE_BITS          0x0A00
#define OFF_SCREEN_Y         0xF0
#define MIRRORED             0x40               /* in `look`; the low bits are priority, palette and tile set */
#define UPSIDE_DOWN          0x80
typedef struct { u8 x, y, tile, look; } Sprite;
static inline Sprite *sprite_at(u32 offset) { return (Sprite *)&wram[SPRITES + offset]; }

/* Scrolling. */
#define scroll_way           V(0x0025)          /* 0 to the right, 1 to the left */
#define scroll_x             word(0x0210)
#define scroll_y             word(0x0216)
#define scroll_x_low         V(0x0210)
#define scroll_page          V(0x0012)          /* the same as $0211 */
#define last_page            V(0x0022)
#define vertical_level       V(0x0425)

/* The level: 16 x 16 blocks, one byte each, in screens of 16 columns and 27 rows.  A second map of the
 * same shape says which of them use the other 256 blocks. */
#define LEVEL_MAP            0x2000
#define SECOND_MAP           0x2000             /* from a block to its entry there */

/* A 16-bit number in two bytes that are not next to each other. */
static inline u32 split_word(u32 low, u32 high) { return V(low) | (u32)V(high) << 8; }
static inline void set_split_word(u32 low, u32 high, u32 v) { V(low) = (u8)v; V(high) = (u8)(v >> 8); }

/* Moving objects share one set of tables.  Object 0 is the player, slot n of the enemies and items is
 * object n + 1. */
#define object_x(o)          V(0x005E + (o))
#define object_x_page(o)     V(0x0043 + (o))
#define object_y(o)          V(0x0070 + (o))
#define object_y_page(o)     V(0x0055 + (o))
#define object_x_speed(o)    V(0x008B + (o))    /* pixels per frame * 16, signed */
#define object_y_speed(o)    V(0x009D + (o))
#define object_x_part(o)     V(0x074E + (o))    /* 1/256 pixels */
#define object_y_part(o)     V(0x0760 + (o))
static inline u32 object_x_place(u32 o) { return split_word(0x5E + o, 0x43 + o); }
static inline u32 object_y_place(u32 o) { return split_word(0x70 + o, 0x55 + o); }
static inline void move_object_x(u32 o, u32 by) { set_split_word(0x5E + o, 0x43 + o, object_x_place(o) + by); }
static inline void move_object_y(u32 o, u32 by) { set_split_word(0x70 + o, 0x55 + o, object_y_place(o) + by); }

/* The player. */
#define player_x             object_x(0)
#define player_y             object_y(0)
#define player_x_speed       object_x_speed(0)
#define player_y_speed       object_y_speed(0)
#define player_screen_x      V(0x0079)
#define player_screen_y      V(0x0082)
#define power_up             V(0x00BB)
enum { SMALL = 0, BIG = 1, FIRE = 2, RACCOON = 3, FROG = 4, TANOOKI = 5, HAMMER = 6 };
#define in_air               V(0x00A6)
#define player_picture       V(0x00BC)
#define facing               V(0x00BD)          /* bit 6: to the right, bit 7: upside down */
#define leg_position         V(0x00BA)
#define leg_time             V(0x0574)
#define player_state         V(0x00BF)          /* not 0: dying */
#define player_sprites       V(0x00C4)          /* where the player's sprites begin */
#define crouching            V(0x056F)
#define climbing             V(0x056B)
#define swimming             V(0x0575)
#define sliding              V(0x0545)          /* down a slope: speed */
#define in_shoe              V(0x0577)
#define carrying             V(0x06A4)          /* a shell or a block */
#define statue_time          V(0x057A)          /* how long the player stays a statue */
#define holds_wand           V(0x0559)
#define pipe_travel          V(0x0571)
#define flying_time          V(0x056E)          /* $FF: for ever */
#define power_meter          V(0x0413)
#define star_time            V(0x0553)
#define hurt_time            V(0x0552)
#define spinning_jump        V(0x054F)          /* jumps with the star, and turns over */
#define tail_swipe           V(0x0517)
#define head_hit             V(0x056D)
#define push                 V(0x0569)          /* conveyor belts and slopes: added to the speed */
#define floor_slope          V(0x0546)
#define sinking              V(0x058A)          /* in quicksand: the row, and bit 0 without a jump */
#define slippery             V(0x0589)          /* 1 or 2: kinds of ice */
#define on_object            V(0x101F)          /* stands on an object, not on the level */
#define object_push          V(0x1020)          /* and moves along with it */
#define stopped_by_block     V(0x0585)
#define power_change         V(0x0578)          /* wish for another power-up */
#define puff_time            V(0x0554)          /* disappears in a cloud */
#define behind_scenery       V(0x0588)
#define blocks_kind          V(0x0560)          /* what the tile set's blocks do */
#define switch_time          V(0x0567)          /* of the blue switch: coins and blocks change places */
#define time_stopped         V(0x009C)          /* everything but the player stands still */
#define transition           V(0x0414)          /* the player goes to another place */
#define map_event            V(0x0564)          /* a block of the level is about to change, and how */
#define debug_mode           sram[7]
#define frame_count          frame

/* Blocks around the player, as numbers and as the quarter of the block set they are from. */
#define near_block(n)        V(0x0603 + (n))
#define near_quarter(n)      V(0x0608 + (n))
#define near_slope(n)        V(0x060D + (n))
/* The first number in each quarter that is solid from above, and from all sides. */
#define first_floor(q)       V(0x1E96 + (q))
#define first_solid(q)       V(0x1E9A + (q))

/* The games are linked together: names that several files share get the game's name. */
#define level_block          smb3_level_block
#define swap_coins_and_blocks smb3_swap_coins_and_blocks
#define block_at_player      smb3_block_at_player
#define draw_player          smb3_draw_player

/* smb3_blocks.c */
u32 level_block(void);
u32 swap_coins_and_blocks(u32 block);
u32 block_at_player(Cpu *c, u32 down, u32 right);

/* smb3_player.c */
#define PLAYER_POWER_FLAGS   ROM(PlayerAnim_WalkOrSkidFrame_Index)[power_up]
enum { HAS_TAIL = 1, CANNOT_SLIDE = 2 };

/* smb3_player_draw.c */
void draw_player(Cpu *c);
#endif
