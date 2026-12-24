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
    u32 run_enemy, read_list, hit_block, replace_block, injure;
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
void find_enemy_position(u32 n);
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
void move_enemy(u32 n);
void run_firebar(Cpu *c, u32 n);
void run_cannon_bullet(Cpu *c, u32 n);

/* smb1_enemy_touch.c */
u32 give_points(u32 n, u32 kind);
void make_enemy_box(u32 n);
void enemy_touches_level(u32 n);
void enemies_touch(u32 n);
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

/* level */
#define level_page           V(0x0725)          /* the column that is being made */
#define level_column         V(0x0726)
#define terrain              V(0x0727)          /* shape of ground and ceiling */
#define foreground           V(0x0741)
#define scenery              V(0x0742)
#define cloud_level          V(0x0743)
#define special_colours      V(0x0744)
#define block_in_column(row) V(0x06A1 + (row))
#define columns_left(n)      V(0x1300 + (n))    /* of a level object; above 0x7F: the slot is free */
#define object_start(n)      word(0x1305 + 2 * (n))     /* where it is in the level's data */
/* A byte of the level's data. */
static inline u32 level_byte(u32 n) { return rom8((V(0xFC) << 16 | word(0xFA)) + n); }

/* smb1_level_objects.c: everything takes one of the five slots. */
void run_object(Cpu *c, u32 n, u32 number);
void run_long_object(Cpu *c, u32 n, u32 at);

/* smb1_level.c */
void find_area(void);

/* smb1_level_tiles.c */
void draw_level_column(void);
void next_layer2_columns(void);
void next_ground_column(void);
void reset_block_buffer(void);

/* objects */
enum { BALANCE_PLATFORM = 36, VERTICAL_PLATFORM, BIG_LIFT_UP, BIG_LIFT_DOWN, SIDEWAYS_PLATFORM, FALLING_PLATFORM,
       FLYING_PLATFORM, SMALL_LIFT_UP, SMALL_LIFT_DOWN, VINE = 47 };
#define standing_on(n)       V(0x03A2 + (n))    /* platforms: which one carries the player */
enum { NOBODY = 0xFF };
#define power_up_kind        V(0x020C)          /* 0 mushroom, 1 flower, 2 star, 3 extra life, 4 poison */

#define bowser_slot          V(0x0368)
#define bowser_body          V(0x0363)          /* bit 7: breathes a flame, bit 0: feet */
#define bowser_step          V(0x0364)
#define bowser_home          V(0x0366)          /* the column he walks around */
#define bowser_way           V(0x0365)
#define bowser_health        V(0x0283)
#define bowser_pose          V(0x014B)
#define bowser_pose_time     V(0x0F4C)
#define flame_timer          V(0x079C)
#define new_flame            V(0x0F4E)          /* slot of the flame in his mouth */
#define bridge_piece         V(0x0369)

/* smb1_enemy_start.c */
void start_enemy(Cpu *c, u32 n);
void start_kind(Cpu *c, u32 n);
void start_group(Cpu *c, u32 kind);
void start_podoboo(u32 n);
void start_piranha_plant(u32 n);
void check_maze(void);

/* smb1_enemy_moves.c, smb1_enemy_touch.c: more of them */
u32 clear_slot(u32 n);
void fall(u32 n, u32 pull, u32 highest_speed);
void falls_lightly(u32 n);
void sinks(u32 n);
void walk(u32 n);
int throw_hammer(u32 n);
void swing(u32 n, u32 limit);
void move_in_swing(u32 n);
u32 lakitu_speed(u32 n);
void clip_box(u32 object);
void make_masked_box(u32 n, u32 parts, u32 parts_at_left);
void fireball_hits(u32 fireball);
void jumping_koopa_touches_level(u32 n);
void defeat(u32 n);

/* smb1_bowser.c */
u32 next_flame_time(void);
void draw_bowser(u32 n);
void erase_all_enemies(void);

/* smb1_blocks.c */
void start_power_up(void);
void start_vine(u32 n, u32 from);
void take_power_up(Cpu *c, u32 n);
void run_hammer(Cpu *c, u32 n);
void draw_power_up(void);

/* smb1_effects.c */
void show_hit(u32 n);
int draw_shell(u32 n, u32 sprite);
void draw_podoboo(u32 n);
void draw_podoboo_splash(u32 n);
void draw_bullet(u32 n);
void start_smoke(u32 n, u32 state);
void draw_smoke(u32 n);
void draw_misc_object(u32 n);
void draw_hammer(u32 n);
void draw_vine(u32 part);
void draw_star(u32 k, u32 picture, u32 sprite);
u32 draw_flagpole_flag(u32 n);
void draw_cloud(void);

/* player */
enum { STANDS = 0, JUMPS = 1, FALLS = 2, CLIMBS = 3 };                  /* player_state */
enum { STARTS_LEVEL = 0, GOES_DOWN_PIPE = 3, SLIDES_DOWN = 4, LOSES_LIFE = 6, GROWS = 9, SHRINKS = 10,
       TAKES_FLOWER = 12 };                                             /* more of player_action */
enum { RIGHT = 1, LEFT = 2, DOWN = 4, UP = 8, START = 0x10, SELECT = 0x20, B_BUTTON = 0x40, A_BUTTON = 0x80 };
#define buttons_now          V(0x000A)          /* A and B */
#define buttons_before       V(0x000D)
#define pressed_up_down      V(0x000B)
#define pressed_sideways     V(0x000C)
#define sound_1              V(0x1601)
#define music                V(0x1602)
#define player_look          V(0x0256)          /* sprite attributes */
#define player_screen_x      V(0x0755)
#define PLAYER_COLOURS       0x11E0
#define leg_timer            V(0x0789)          /* counts down to the next picture */
#define leg_time             V(0x070C)
#define leg_position         V(0x070D)          /* which picture */
#define size_changes         V(0x070B)
#define picture_instead      V(0x03CE)          /* in front of a castle door */
#define star_time            V(0x07AF)
#define scroll_locked        V(0x0723)
#define ignore_level         V(0x0716)          /* the player goes through all blocks */
#define scene_frozen         V(0x0E67)          /* sprites stay as they are; $7F: enemies have stopped */

/* smb1_game.c */
void follow_player(void);
void leave_by_vine(Cpu *c);

/* smb1_player_moves.c */
void control_player(Cpu *c);
void press_buttons(Cpu *c, u32 buttons);
void draw_wind(void);

/* smb1_player_blocks.c */
void take_coin(Cpu *c, u32 x);
void touch_axe(Cpu *c);
void climb_block(Cpu *c, u32 block);
void land_on_spring(void);
void enter_pipe(void);
void stop_player(void);

/* smb1_player_draw.c, smb1_fireballs.c */
void draw_player(Cpu *c);
void run_fireballs(Cpu *c);
void run_whirlpools(void);

/* smb1_player.c, smb1_objects.c, smb1_enemy_touch.c */
void touch_level(Cpu *c);
void choose_speed_limits(int is_lost_levels);
void draw_player_rows(Cpu *c);
void show_points(u32 n);
void show_hits(void);
void run_clock(Cpu *c);
void update_hit_blocks(Cpu *c);
void choose_animation_speed(void);
int stops_enemies(u32 block);

/* modes */
/* The same table, or the same routine, where the disassembly has two names for it. */
#define EITHER(smb1, lost)   (lost_levels ? AT_SMBLL_##lost : AT_SMB1_##smb1)
#define SAME_IN_BOTH(smb1, lost, end, time) \
    static u32 same_##smb1(Cpu *c); \
    ROUTINE_IN(SMB1_##smb1, end, time) { tables = &smb1_tables; return same_##smb1(c); } \
    ROUTINE_IN(SMBLL_##lost, end, time) { tables = &smbll_tables; return same_##smb1(c); } \
    static u32 same_##smb1(Cpu *c __attribute__((unused)))
static inline u32 rom_word(u32 a) { return rom8(a) | (u32)rom8(a + 1) << 8; }

/* The game as a whole. */
#define game_mode            V(0x0770)
enum { TITLE = 0, PLAYING = 1, WORLD_CLEARED = 2, GAME_IS_OVER = 3 };
#define mode_step            V(0x0772)          /* each mode, and the building of a screen, */
#define screen_step          V(0x073C)          /* goes step by step */
#define level_number         V(0x075C)          /* as shown: 0-3 */
#define level_part           V(0x0760)          /* as the cartridge counts them */
#define lives_left           V(0x075A)
#define coin_count           V(0x075E)
#define other_lives          V(0x0761)          /* of the player who waits */
#define two_players          V(0x077A)
#define second_quest         V(0x07FC)          /* SMB1: a star next to the world */
#define letter_world         V(0x07FB)          /* The Lost Levels: worlds A to D */
#define area_id              V(0x00DB)
#define buttons_held(pad)    V(0x0FF4 + (pad))  /* B, Y, Select, Start, directions */
#define buttons_new(pad)     V(0x0FF6 + (pad))
#define menu_choice          V(0x0F06)
#define menu_blink           V(0x0B78)
#define screen_fade          V(0x0E7F)          /* 1: out, 2: in */

/* Text and tiles for the background, sent to the video chip at the next frame. */
#define screen_list_end      V(0x1700)
#define screen_list(n)       V(0x1702 + (n))
#define ready_list           V(0x0773)          /* or a list from the cartridge, by number */

/* 256 colours, two bytes each. */
static inline void set_colour(u32 n, u32 v) { set_word(0x1000 + 2 * n, v); }
#define send_colours         V(0x1200)

/* smb1_screens.c */
void add_digits(u32 last);
void print_digits(u32 which);
void print_digits_x(Cpu *c, u32 which);
void print_score(u32 which);
void print_own_score(void);
void add_to_score(void);
void take_one_coin(void);
void gain_life(void);
void write_text(Cpu *c, u32 kind);

/* smb1_modes.c */
int change_players(void);
void continue_game(void);
void load_progress(void);
void load_top_score(void);
void clear_memory(u32 last);

/* smb1_menus.c */
void draw_mushroom(void);
void title_again(void);

/* smb1_colours.c */
void load_player_colours(void);
void cycle_title_colours(void);

/* smb1_scenes.c */
void load_waiting_retainer(void);
void load_scene_pictures(void);
void load_next_ending_picture(void);
void prepare_ending(void);
u32 ending_buttons(void);
void send_mushroom(void);
void move_princess(void);
#define circle               V(0x0B9A)          /* the radius of the opening ending */
enum { CIRCLE_OPEN = 0x30 };
void run_ending_scene(void);
#endif
