/* Super Mario Bros. 3: variables and tables that its hand-written files share. */
#ifndef PORT_SMB3_H
#define PORT_SMB3_H
#include "game.h"

/* A table of the cartridge by its name in the disassembly, as an array of bytes. */
static inline const u8 *in_rom(u32 a) { return cart_rom + ((a >> 1 & 0x3f8000) | (a & 0x7fff)); }
#define ROM(name)            in_rom(AT_SMB3_##name)
/* Entry n of a table of two-byte numbers. */
static inline u32 rom_word(const u8 *t, u32 n) { return t[2 * n] | (u32)t[2 * n + 1] << 8; }

/* Two bytes at an even address. */
typedef u16 __attribute__((may_alias)) Pair16;
#define HALF(a)              (*(Pair16 *)(wram + (a)))

/* Every routine's scratch bytes, $00-$0F.  Some callers read them, so the values the original leaves
 * there are kept. */
#define scratch(n)           V(n)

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

/* Scrolling. */
#define scroll_way           V(0x0025)          /* 0 to the right, 1 to the left */
#define scroll_x             word(0x0210)
#define scroll_y             word(0x0216)
#define vertical_level       V(0x0425)

/* The level: 16 x 16 blocks, one byte each, in screens of 16 columns and 27 rows.  A second map of the
 * same shape says which of them use the other 256 blocks. */
#define LEVEL_MAP            0x2000
#define SECOND_MAP           0x2000             /* from a block to its entry there */
#endif
