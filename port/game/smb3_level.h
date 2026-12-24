/* Super Mario Bros. 3: the parts of one frame of a level.  Those that return a number return 0, or the
 * address (AT_...) of generated code that has to do the rest. */
#ifndef PORT_SMB3_LEVEL_H
#define PORT_SMB3_LEVEL_H
#include "smb3.h"

#define read_pads            smb3_read_pads
#define control_player       smb3_control_player
#define fill_power_meter     smb3_fill_power_meter
#define touch_level          smb3_touch_level
#define swing_tail           smb3_swing_tail
#define feel_blocks          smb3_feel_blocks
#define choose_special_picture smb3_choose_special_picture
#define follow_player        smb3_follow_player
#define move_with_scrolling  smb3_move_with_scrolling
#define shake_screen         smb3_shake_screen

/* smb3_player.c */
void read_pads(void);
u32 control_player(Cpu *c);
void fill_power_meter(void);
/* smb3_player_blocks.c */
void touch_level(Cpu *c);
void swing_tail(Cpu *c);
int feel_blocks(Cpu *c);                        /* 1: the player goes into a pipe */
/* smb3_player_draw.c */
void choose_special_picture(void);
/* smb3_scroll.c */
void follow_player(void);
void move_with_scrolling(void);
void shake_screen(void);
#endif
