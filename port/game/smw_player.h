/* Super Mario World: names that only the player's code uses. */
#ifndef PORT_SMW_PLAYER_H
#define PORT_SMW_PLAYER_H
#include "smw.h"

/* The player's tables have no names, and moved between the regions. */
#if EUROPE
#define PLAYER_TABLE(usa, eur) cart_table(0x300000 | (eur))
#else
#define PLAYER_TABLE(usa, eur) cart_table(0x300000 | (usa))
#endif

#define player_speed_x       word(0x007A)       /* with a fraction: $7A pixels per frame * 4096 */
#define player_blocked       V(0x0077)          /* 1 right, 2 left, 4 ground, 8 above; bit 7: by the screen's side */
#define swims                V(0x0075)
#define slippery             V(0x0086)
#define wall_run             V(0x13E3)          /* 0 or the kind of running up a wall */
#define slides               V(0x13ED)          /* down a slope; bit 7: after a flight */
#define on_slope             V(0x13E1)          /* slope kind * 8 */
#define cape_flight          V(0x1407)          /* 0 or the stage of flying */
#define carries              V(0x148F)
#define goal_time            V(0x1493)
#define player_pose          V(0x13E0)
#define buttons_2_held       V(0x0017)          /* A, X, L, R */
#define buttons_2_new        V(0x0018)
#define spin_steps           V(0x13E2)
#define game_frame           V(0x0014)          /* stands still with the game */
#define game_mode            V(0x0100)
enum { BIG = 1, CAPE = 2, FIRE = 3 };                                           /* power_up */
enum { HELD_UP = 8, HELD_DOWN = 4, HELD_SIDES = 3, BUTTON_RUN = 0x40, BUTTON_JUMP = 0x80 };
enum { JUMPS = 0x0B, JUMPS_FAST = 0x0C, FALLS = 0x24 };                         /* player_in_air */

static inline void set_player_x(u32 x) { set_word(0x94, x); }
static inline void set_player_y(u32 y) { set_word(0x96, y); }
static inline void set_player_speed_x(u32 speed) { set_word(0x7A, speed); }
static inline void set_block_x(u32 x) { set_word(0x9A, x); }
static inline void set_block_y(u32 y) { set_word(0x98, y); }
static inline u32 magnitude(u32 speed) { return speed & 0x80 ? -speed & 0xff : speed; }

/* smw_player_moves.c */
void smw_control_player(void);
void smw_move_player(void);
void smw_choose_player_pose(void);
/* smw_player_draw.c */
void smw_draw_player(void);
/* smw_player_blocks.c */
void smw_player_touches_level(void);
#endif
