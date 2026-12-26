/* The picture of the GBA build, see video.c. */
#ifndef PORT_GBA_VIDEO_H
#define PORT_GBA_VIDEO_H
#include "../core/snes.h"

#define REG16(a) (*(volatile u16 *)(0x04000000 + (a)))
#define REG32(a) (*(volatile u32 *)(0x04000000 + (a)))
#define PALETTE ((volatile u16 *)0x05000000)
#define VIDEO16(a) ((volatile u16 *)(0x06000000 + (a)))
#define VIDEO32(a) ((volatile u32 *)(0x06000000 + (a)))
#define SPRITES ((volatile u16 *)0x07000000)
enum { ROWS = 160, COLUMNS = 240 };
/* Not worth a place in the fast memory. */
#define COLD __attribute__((noinline, section(".cold")))

/* Which part of the console's 256x224 picture is on the 240x160 screen.  view.c decides. */
void cart_speed(void);
void save_load(void);
void save_step(void);

/* Parts of a map that are shown elsewhere, in tiles; a list that ends with a height of 0.  Their own place looks like the tile
 * to the left of them (or to the right), and what looks like that in them isn't shown.
 * Rows from 32 on are those of the lower half of the map; it has to be 64 tiles wide.  all: only a copy, of every tile. */
typedef struct { u8 row, column, to_row, to_column, width, height, mirror, from_right, all; } Move;

typedef struct {
    int top;                /* first row */
    int left;               /* first column */
    int bar_rows, bar_from; /* the status bar: this many rows at the top edge show BG3 from row bar_from */
    int low_rows, low_from; /* a status bar at the bottom edge: this many rows show everything from row low_from */
    int high_rows, high_from;   /* the same at the top edge */
    /* Sprites that stay with a status bar: pin_num from number pin_first, if they are above row pin_above.
     * Their row on the screen is pin_up less than on the console, and they are pin_right further to the right. */
    int pin_first, pin_num, pin_above, pin_up, pin_right;
    int sides;              /* so many columns at the left and right edge stay black; only for screens without windows */
    const u8 *rows;         /* if not 0: the console's row for each row, to show more of the picture by leaving some out (menu.c) */
    const Move *move;       /* if not 0 */
    /* The pause menu or a text, a window in the console's rows box_top to box_bottom with box_num sprites from number box_first on:
     * on the screen it is box_up rows higher and box_right columns further to the right.  box 0: none; box_colour: its lines have a
     * colour of their own; box_text: BG3 below the status bar goes with it. */
    int box, box_top, box_bottom, box_first, box_num, box_up, box_right, box_colour, box_text;
    const u8 *text_rows;    /* with box_text: instead, BG3's row for each row */
    u8 bar_text;            /* instead of bar_rows: a status bar of so many rows made of sprites (bar.c), with all layers behind it */
    u8 move_bg;             /* the layer that `move` is for: 0 for BG1 */
    u8 sprites_up;          /* with rows, if not 0: sprites are whole, so many rows higher than on the console; not those of a text (squeeze.c) */
    u8 text_bg, text_from, text_rows_num, text_down;    /* if the last is not 0: these rows of a layer have a text, which is shown so much further down */
    u8 groups;              /* if not 0: these sprites are at other places, see masks.c */
    int year;               /* if not 0: the row on the screen for what the first part in `move` is on the console, as sprites (squeeze.c) */
} View;
enum { KOOPALINGS = 1, BOWSER_ALONE, WORLD_7_TITLE };    /* view.groups */
extern View view;
static inline int console_row(int y)    /* what row y of the screen shows */
{
    if (view.rows) return view.rows[y];
    if (y < view.high_rows) return y + view.high_from;
    if (y >= ROWS - view.low_rows) return y - (ROWS - view.low_rows) + view.low_from;
    return y + view.top;
}
void choose_view(void);
/* For tests: a fixed view without status bar. */
extern volatile struct { u32 on, top; } test_view;

/* The console's video memory as the game wrote it, and which 32-byte pieces are new. */
extern u8 vram[0x10000];
extern u32 vram_new[64];
extern int was_dark;                    /* the screen was black since the last picture, in one that was left out */
void all_vram_new(void);

/* The registers that can change from line to line. */
typedef struct {
    u16 h[3], v[3];         /* scroll positions of BG1 to BG3 */
    union {
        struct { u8 left, right, left2, right2; };      /* windows 1 and 2 */
        u32 windows;
    };
    u16 fixed;              /* the fixed colour */
    u8 set;                 /* which of the sets below */
    u8 place;               /* a number, the same as in the line before if only colour and windows are different */
} LineRegs;
/* A horizontal scroll position for each row, of one layer: a wave.  In the registers below it is always IS_WAVE and the first. */
enum { IS_WAVE = 0x8000 };
extern struct Wave {
    u8 on, from;            /* the layer, 1 to 3, or 0; the first row that has it: all below have it too */
    u8 until;               /* the rows before this one have it already */
    u8 starts;              /* it begins at the top of the picture that has not begun yet */
    u16 value;              /* the last one */
    u16 h[224] __attribute__((aligned(4)));
} wave;
extern LineRegs kept[224];
extern u8 kept_at[224];                 /* which one a row has */
extern u8 kept_from[226];               /* the first row that has it; the next one's is where it ends */
extern u8 place_from[226];              /* the same for `place` */
extern u32 new_cgram;                   /* which of the console's colours have changed: a bit for eight of them */
static inline const LineRegs *line_regs(int row) { return &kept[kept_at[row]]; }   /* row 0 is the first visible one */
/* The registers that say what is shown and how: a picture has only a few different sets of them. */
typedef struct {
    u8 mode;                /* $2105; bit 7: the screen is off */
    u8 windows[3];          /* $2123-$2125: which windows each layer uses */
    u8 logic[2];            /* $212A, $212B: how two windows are combined */
    u8 main, sub, main_windows, sub_windows;    /* $212C-$212F */
    u8 select, math;        /* $2130, $2131 */
    u8 bright, unused[3];   /* 0 to 15 */
} RegSet;
enum { SETS = 8 };
extern RegSet reg_sets[SETS];
extern u32 num_sets;
extern u8 frame_reg[0x40];              /* all registers in the middle of the picture */

/* Values for every line, sent by DMA in the horizontal blank. */
struct LineTable {
    struct Line { u16 control[4]; u32 scroll[4]; } line[ROWS + 1];
    u16 backdrop[ROWS + 1];
    union {                 /* window 1 is enough for most pictures */
        u16 window[ROWS + 1];
        struct Effects { u16 h[2], v[2], in, out, mosaic, none, blend, amounts, fade, none2; } __attribute__((aligned(4))) effects[ROWS + 1];
    };
};
struct LineTable *next_table(void);     /* one that is not on the screen */
void every_line(int channel, const void *from, u32 to, int words, const u8 *lines);
void stop_lines(void);
void on_blank(void);
int on_line(void);
extern volatile u32 picture_waits;      /* one is ready; the next vertical blank puts it up */
void hand_over(void);
void interrupt(void);                   /* mix.s */
void video_start(void);

/* For playing, not in the tests, see controls.c and cast.c. */
void split_last_page(void);
extern u8 bowser_alone;
extern u32 pad_held;                    /* the first player's buttons in this frame, as the console has them */
int real_buttons(void);
void change_window(void);
int shorten_title(void);
void add_advance(const u32 *like);

/* Tiles, colours and sprites, see mode1.c. */
extern u32 spread[256], sprite_list[128][2];
extern u8 sprites_shown[129];           /* the numbers of those that are on the screen; the last one is 255 */
extern u16 colours[384];
extern u8 sprite_depth[4];              /* the GBA's priority for each of the console's */
extern int blend_sprites;               /* those with palettes 4 to 7 are mixed with what is behind them */
void make_spread(void);
u32 tile4(const u16 *from, volatile u32 *to);
u32 sprite_place(u32 offset);
u32 list_sprites(void);
void mask_sprites(u32 seen);            /* masks.c */
void squeeze_sprites(void);             /* squeeze.c */
void bar_sprites(u32 map, u32 tiles, u32 wide, u32 tall, int again);    /* bar.c */
extern struct Spare { u16 colours[16]; int is_new; } spare;     /* a palette for sprites that aren't the console's */
enum { SPARE_PALETTE = 15 };
void spare_colour(u32 n, u32 colour);
void spare_colours(void);
void add_year(u32 map, u32 tiles);
extern u32 rows_made;                  /* goes up when view.rows has other rows */
extern u8 row_place[256];               /* with view.rows: the first line that shows this row of the console's or a later one */
static inline int middle_row(void) { return view.rows ? view.rows[ROWS / 2] : view.top + ROWS / 2; }
void pin_sprites(void);
void move_groups(void);

/* The console's mode 7, see affine.c. */
extern int affine;                      /* some rows of the picture have it */
extern struct Mode7 { u16 h, v, m[6]; } mode7, mode7_now;       /* scroll position, matrix and centre */
static inline int is_mode7(u32 set) { return (reg_sets[set].mode & 7) == 7; }
int affine_pieces(int direct);
u32 affine_control(u32 set);
void show_affine(void);

/* What goes to video memory, converted before the vertical blank. */
enum { ROOM = 5120, AFFINE_ROOM = 2960 };       /* words; mode 7 has other things to copy too */
extern struct Ready { u32 to[ROOM / 8], num, words, data[ROOM]; } ready;
u32 *room_for(u32 to, u32 words);
void put_ready(void);

/* Columns that move on their own, see columns.c. */
int columns_move(int bg);
u32 place_columns(int bg, const u8 *row_at, u32 needed, u32 old);
void map_piece(int bg, const u32 *from, u32 to);        /* 16 entries of a map */

/* How the GBA shows one of the sets of registers, see plan.c. */
typedef struct {
    u8 depth[3][2];         /* priority for BG1 to BG3, for tiles with and without the console's priority */
    u8 adds;                /* the fixed colour is added to the backdrop: bit 0 inside window 1, 1 only in window 2, 2 outside */
    u8 unused;              /* the screen is off */
    u16 show[3];            /* what is seen in these three places, as the GBA's windows want to know it */
    u16 blend, amounts, fade;
} Plan;
extern Plan plans[SETS];
/* The GBA's layers.  One can show a whole layer of the console or only its tiles with or without priority. */
extern struct Layers {
    u8 back[3], front[3];   /* the GBA's layer for all tiles, or for those without priority; for those with it */
    u8 slot[4];             /* where the map of each of the GBA's layers is */
    u8 bg[4];               /* which of the console's it shows; 3: none */
    u8 used, split;         /* the console's layers that are in use, that are in two halves */
} layers;
void make_plans(u32 sprites, const u8 *seen, const int *both, u32 middle);
u32 layers_to_split(u32 used, const int *both);
int layers_before_circle(u32 set);
int mostly_water(void);
extern int plan_faults;                 /* how many things can't get the place they should have */
int window_closes(u32 set);             /* window 1 leaves out a part of the screen in a line with this set */
u32 lamp(const RegSet *r);
int nearly_black(u32 set);
int is_water(const RegSet *r);
u32 picture_light(void);                /* the brightness for the colours; darker parts get it from their plan */

extern u8 light[32];                    /* a colour component at the picture's brightness */
extern u32 lit;
static inline u32 dim_colour(u32 c)
{
    return lit == 15 ? c : light[c & 31] | (u32)light[c >> 5 & 31] << 5 | (u32)light[c >> 10 & 31] << 10;
}
enum { MUST_WAIT = 2 };
/* A way to show pictures.  prepare: get ready while the last picture is still on the screen; returns
 * 0 if this one needs something it can't do, MUST_WAIT if the game may not go on before it is shown.  show: hand it over, in the vertical blank; if not lit,
 * the screen stays black. */
int prepare_mode1(int new_light);
void show_mode1(int lit);
int prepare_menu(int new_light);        /* mode 3, menu.c */
void show_menu(int lit);
/* Waits for the vertical blank and shows the finished picture.  Returns the cycles it worked. */
u32 video_show(void);
u32 clock_now(void);
void wait_for_blank(void);

/* The sound: speaker.c and sound.c, or quiet.c. */
void sound_start(void);
void sound_blank(void);                 /* in the vertical blank: goes on with the next part */
extern int sound_by_game;               /* for tests: the game's frames are the clock, not the GBA's pictures */
void sound_frame(void);                 /* then this has to come after each */
#endif
