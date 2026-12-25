/* Super Mario Bros. 3: enemies, items and other objects.  Eight slots; 0-4 are the ordinary ones. */
#ifndef PORT_SMB3_OBJECTS_H
#define PORT_SMB3_OBJECTS_H
#include "smb3.h"

enum { NUM_OBJECTS = 8, FIRST_SPECIAL = 5 };
#define OBJECT(n)            ((n) + 1)          /* its number in the tables that begin with the player */
#define this_slot            V(0x009B)
#define state(n)             V(0x0661 + (n))
enum { NO_OBJECT = 0, APPEARS = 1, NORMAL = 2, STUNNED = 3, HELD = 4, KICKED = 5, KILLED = 6, SQUASHED = 7, POOF = 8 };
#define kind(n)              V(0x0671 + (n))
#define picture(n)           V(0x0669 + (n))
#define object_facing(n)     V(0x0679 + (n))    /* as in a sprite: bit 6 mirrored, bit 7 upside down */
#define screen_x(n)          V(0x007A + (n))
#define screen_y(n)          V(0x0083 + (n))
#define hidden_columns(n)    V(0x0651 + (n))    /* a bit for each half that is off the screen, from bit 7 on */
#define hidden_rows(n)       V(0x0681 + (n))    /* the same from bit 0 on */
#define touches(n)           V(0x00A7 + (n))    /* what the level stops: 1 right, 2 left, 4 floor, 8 ceiling */
#define contact(n)           V(0x0797 + (n))    /* with the player: 1 the player is at the left, 2 above, 8 hit */
#define in_water(n)          V(0x06B7 + (n))
#define object_palette(n)    V(0x1FE9 + (n))
#define wake_up_time(n)      V(0x06AB + (n))    /* shells tremble before */
#define flash_time(n)        V(0x0769 + (n))
#define first_sprite(n)      word(0x00C6 + (n))
#define tile_group           V(0x00DE)          /* which of five tables has the tiles of this kind */
#define number_in_group      V(0x0418)
#define split_level          V(0x058B)          /* the lower part of the screen does not scroll */

#define object_block         smb3_object_block
#define move_x               smb3_move_x
#define move_y               smb3_move_y
#define move_and_fall        smb3_move_and_fall
#define stand_on_floor       smb3_stand_on_floor
#define touch_level_blocks   smb3_touch_level_blocks
#define hide_columns         smb3_hide_columns
#define hide_rows_of         smb3_hide_rows_of
#define hide_parts           smb3_hide_parts
#define place_on_screen      smb3_place_on_screen
#define player_side          smb3_player_side
#define player_height        smb3_player_height
#define delete_if_far        smb3_delete_if_far
#define an_object_asks_hardware smb3_an_object_asks_hardware
#define turn_others          smb3_turn_others
#define meet_player          smb3_meet_player
#define meet_block_and_player smb3_meet_block_and_player
#define draw_wide            smb3_draw_wide
#define draw_simple          smb3_draw_simple
#define draw_with_top        smb3_draw_with_top
#define find_sprites         smb3_find_sprites
#define move_special_x       smb3_move_special_x
#define move_special_y       smb3_move_special_y
#define update_special       smb3_update_special
#define TABLES               (AT_SMB3_UpdateObjects_ObjOAMPosTable & 0xFF0000)      /* their data bank */

/* smb3_object_blocks.c */
u32 object_block(Cpu *c, u32 n, u32 point);
void move_x(Cpu *c, u32 n);
void move_y(Cpu *c, u32 n);
void move_and_fall(Cpu *c, u32 n);
void stand_on_floor(Cpu *c, u32 n);
void touch_level_blocks(Cpu *c, u32 n);
/* smb3_objects.c */
void hide_columns(Cpu *c, u32 n, u32 columns);
void hide_rows_of(Cpu *c, u32 n, u32 rows);
void hide_parts(Cpu *c, u32 n);                 /* both, with the size of its kind */
void place_on_screen(u32 n);
u32 player_side(Cpu *c, u32 n);                 /* 1: the player is at the left; $0F: how far */
u32 player_height(Cpu *c, u32 n);               /* 1: the player is above; $0F: how far */
void delete_if_far(Cpu *c, u32 n);
int an_object_asks_hardware(void);
void turn_others(Cpu *c, u32 n);
void meet_player(Cpu *c, u32 n);                /* touches, jumps on, is kicked ... */
void meet_block_and_player(Cpu *c, u32 n);
/* smb3_object_draw.c */
void draw_wide(Cpu *c, u32 n);
void draw_simple(Cpu *c, u32 n, u32 above, int alike);
void draw_with_top(Cpu *c, u32 n);
/* smb3_long_objects.c */
u32 find_sprites(Cpu *c, u32 n);
void move_special_x(Cpu *c, u32 n);
void move_special_y(Cpu *c, u32 n);
/* smb3_shots.c */
u32 update_special(Cpu *c, u32 n);              /* DONE, or the rest of it */
#endif
