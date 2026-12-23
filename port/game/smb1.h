/* Super Mario Bros. and The Lost Levels: variables both games keep at the same place. */
#ifndef PORT_SMB1_H
#define PORT_SMB1_H
#include "game.h"

/* Moving objects share one set of tables.  Object 0 is the player, enemy slot n is
 * object n + 1; after them come fireballs, blocks, bubbles and hammers or coins. */
#define object_page(o)       V(0x0078 + (o))    /* X position: page, pixel, 1/256 */
#define object_x(o)          V(0x0219 + (o))
#define object_x_part(o)     V(0x0401 + (o))
#define object_y_high(o)     V(0x00BB + (o))    /* Y position: 1 on the screen, 0 above, 2 below */
#define object_y(o)          V(0x0237 + (o))
#define object_y_part(o)     V(0x041C + (o))
#define object_x_speed(o)    V(0x005D + (o))    /* pixels per frame * 16, signed */
#define object_y_speed(o)    V(0x00A0 + (o))    /* pixels per frame, signed */
#define object_y_force(o)    V(0x043C + (o))    /* and its fraction */
#define object_box_type(o)   V(0x048F + (o))

/* Position on the screen, by kind of object: 0 the player, 1 enemies, ... */
#define screen_x(k)          V(0x03AD + (k))
#define screen_x_page(k)     V(0x03C1 + (k))
#define screen_y(k)          V(0x03B8 + (k))
#define hidden_parts(k)      V(0x03D0 + (k))    /* bits 0-3 rows, 4-7 columns outside the screen */

/* Rectangles for collisions, four bytes each: left, top, right, bottom. */
#define box_edge(n)          V(0x0F9C + (n))

/* Enemy slots. */
#define enemy_active(n)      V(0x0010 + (n))
#define enemy_id(n)          V(0x001C + (n))
#define enemy_state(n)       V(0x0029 + (n))
#define enemy_page(n)        object_page((n) + 1)
#define enemy_x(n)           object_x((n) + 1)
#define enemy_y_high(n)      object_y_high((n) + 1)
#define enemy_y(n)           object_y((n) + 1)

#define enemy_x_speed(n)     object_x_speed((n) + 1)
#define enemy_y_speed(n)     object_y_speed((n) + 1)
#define enemy_y_force(n)     object_y_force((n) + 1)
#define enemy_y_part(n)      object_y_part((n) + 1)
#define enemy_direction(n)   V(0x0047 + (n))    /* 1 right, 2 left */
#define enemy_look(n)        V(0x0257 + (n))    /* sprite attributes */
#define enemy_timer(n)       V(0x0792 + (n))    /* counts down every frame */
#define enemy_long_timer(n)  V(0x07A2 + (n))    /* counts down much more slowly */
#define enemy_box_hidden(n)  V(0x03D9 + (n))
#define enemy_sprites(n)     V(0x0B46 + (n))    /* where its sprites begin */
#define enemy_random(n)      V(0x07B8 + (n))
enum { EN_TURNED_OVER = 2, EN_WAKING = 3, EN_STOMPED = 4, EN_SPECIAL = 5, EN_KICKED = 6,
       EN_DEFEATED = 0x20, EN_IN_AIR = 0x40, EN_SLIDES = 0x80 };        /* enemy_state */
enum { GREEN_KOOPA = 0, BUZZY_BEETLE = 2, RED_KOOPA = 3, UPSIDE_DOWN_PIRANHA = 4 /* The Lost Levels */,
       HAMMER_BRO = 5, GOOMBA = 6, BLOOBER = 7, BULLET_BILL = 8, SWIMMING_CHEEP_1 = 10, SWIMMING_CHEEP_2 = 11,
       PODOBOO = 12, PIRANHA_PLANT = 13, JUMPING_KOOPA = 14, RED_FLYING_KOOPA = 15, GREEN_FLYING_KOOPA = 16,
       LAKITU = 17, SPINY = 18, FLYING_CHEEP = 20, FIRST_SPECIAL = 21, LONG_FIREBAR = 31, BOWSER = 0x2D,
       POWER_UP = 0x2E, FLAGPOLE = 0x30, STAR_FLAG = 0x31, JUMPSPRING = 0x32, CANNON_BULLET = 0x33,
       RETAINER = 0x35 };

#define frame                V(0x0009)
#define hard_enemies         V(0x06CC)
#define repeated_enemy       V(0x06CB)
#define slot                 V(0x009E)          /* the object being worked on */
#define world                V(0x075F)
#define world_7              6
#define hard_mode            V(0x076A)
#define current_player       V(0x0753)
#define player_state         V(0x0028)          /* 0: on the ground */
#define left_edge_page       V(0x071A)          /* of the screen */
#define left_edge_x          V(0x071C)
#define right_edge_page      V(0x071B)
#define right_edge_x         V(0x071D)
#define scroll_x             word(0x0042)

/* $00-$07: every routine's scratch bytes.  Some callers read them, so the values the
 * original leaves there are kept. */
#define scratch(n)           V(n)

/* Sprites as the video chip wants them (X, Y, tile, attributes), and one byte each with
 * the ninth bit of X and the size. */
#define SPRITES              0x0800
#define SPRITE_SIZES         0x0C00
#define SPRITE_BITS          0x0A00
#define OFF_SCREEN_Y         0xF0

/* What differs between the games: some numbers, and where the tables are in the cartridge. */
struct Smb1Tables {
    u32 first_hidden_block, last_hidden_block;
    u32 block_rows_low, block_rows_high, probe_x, probe_y, box_shapes, animation_speed;
    u32 max_speed_left, max_speed_right, friction, friction_luigi;
    u32 level_probes, highest_y, solid_blocks, climb_blocks, exit_time;
    u32 player_tiles, player_tiles_right;
    u32 score_values, score_tiles, score_tiles_right, cannon_odds, hit_effect_sprites;
    struct { u32 coin, axe, pipe_side_1, pipe_side_2, vine, half_pipe_1, half_pipe_2,
                 spring_first, spring_last; } block;    /* numbers of special blocks */
    /* Code that is not rewritten yet. */
    u32 init_enemy, enemy_group, run_enemy, read_list;
    u32 take_coin, touch_axe, climb, stop_player, hit_block, land_on_spring, enter_pipe;
    u32 add_to_score, erase_far_enemy, run_bullet, run_hammer, misc_box, draw_misc, replace_block;
    u32 hit_effect[3], injure, add_digits, print_digits;
};
extern const struct Smb1Tables *tables;
#define lost_levels          (tables == &smbll_tables)
/* The address of a table or a routine in the game that is running. */
#define ROM(name)            (lost_levels ? AT_SMBLL_##name : AT_SMB1_##name)
extern const struct Smb1Tables smb1_tables, smbll_tables;

/* Sound effects to start this frame. */
#define sound_0              V(0x1600)
#define sound_3              V(0x1603)

/* More of the player. */
#define player_action        V(0x000F)          /* what the player's code is doing */
enum { CLIMBS_VINE = 1, ENTERS_PIPE = 2, WALKS_TO_CASTLE = 5, WALKS_IN = 7, IN_CONTROL = 8, DIES = 11 };
#define player_small         V(0x0754)
#define power_up             V(0x0756)
#define crouching            V(0x0714)
#define swimming             V(0x0704)
#define facing               V(0x0046)          /* 1 right, 2 left */
#define walk_direction       V(0x0202)
#define speed_now            V(0x0700)          /* without its direction */
#define area_type            V(0x005C)
enum { UNDER_WATER = 0 };
#define frozen               V(0x0747)          /* while the player changes size */

u32 hidden_columns(u32 object);
u32 hidden_rows(u32 object);
void find_hidden_parts(u32 object, u32 kind);
void find_screen_position(u32 object, u32 kind);
void block_column_address(u32 column);
u32 block_at(u32 object, u32 probe, int from_side);
void make_box(u32 object, u32 kind);
int boxes_touch(u32 a, u32 b);
u32 move_sideways(u32 object);
void move_by_gravity(u32 object, int both_ways);
void change_player_speed(u32 direction);
void draw_sprite_pair(u32 page, u32 sprite);
void hide_all_sprites(void);
void pack_sprite_sizes(void);
void update_top_score(const u8 *score);
void merge_buttons(int bytes);

/* smb1_enemy_moves.c: everything takes an enemy slot. */
int from_player(u32 n);
u32 erase_enemy(u32 n);
void stop_falling(u32 n);
void turn_round(u32 n);
void enemy_falls(u32 n);
void hammer_bro_jumps(u32 n, u32 speed);
void move_enemy(Cpu *c, u32 n);
void run_firebar(Cpu *c, u32 n);

/* smb1_enemy_touch.c */
u32 give_points(u32 n, u32 kind);
void make_enemy_box(u32 n);
void enemy_touches_level(Cpu *c, u32 n);
void enemies_touch(Cpu *c, u32 n);
void touch_player(Cpu *c, u32 n);
void injure_player(Cpu *c);
void erase_if_far(u32 n);

/* smb1_enemy_draw.c */
void draw_enemy(Cpu *c, u32 n);
void finish_enemy_sprites(u32 n, u32 sprite);

/* One routine for both games.  Glue bodies use `c` and the tables of the right game. */
#define BOTH_GAMES(name, end, time) \
    static u32 both_##name(Cpu *c); \
    ROUTINE_IN(SMB1_##name, end, time) { tables = &smb1_tables; return both_##name(c); } \
    ROUTINE_IN(SMBLL_##name, end, time) { tables = &smbll_tables; return both_##name(c); } \
    static u32 both_##name(Cpu *c __attribute__((unused)))
#define ROUTINE_IN(name, end, time) ROUTINE(name, end, time)
#endif
