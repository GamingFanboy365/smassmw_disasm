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

typedef struct {
    int top;                /* first row */
    int left;               /* first column */
    int bar_rows, bar_from; /* the status bar: this many rows at the top edge show BG3 from row bar_from */
} View;
extern View view;
void choose_view(void);
/* For tests: a fixed view without status bar. */
extern volatile struct { u32 on, top; } test_view;

/* The console's video memory as the game wrote it, and which 32-byte pieces are new. */
extern u8 vram[0x10000];
extern u32 vram_new[64];
void all_vram_new(void);

/* The registers that can change from line to line. */
typedef struct {
    u16 h[3], v[3];         /* scroll positions of BG1 to BG3 */
    u16 fixed;              /* the fixed colour; bit 15: not added in this line */
    u8 left, right;         /* window 1 */
} LineRegs;
const LineRegs *line_regs(int row);     /* row 0 is the first visible one */
extern u8 frame_reg[0x40];              /* all registers in the middle of the picture */

/* Values for every line, sent by DMA in the horizontal blank. */
struct LineTable {
    struct Line { u16 control[4]; u32 scroll[4]; } line[ROWS + 1];
    u16 backdrop[ROWS + 1], window[ROWS + 1];
};
struct LineTable *next_table(void);     /* one that is not on the screen */
void every_line(int channel, const void *from, u32 to, int words);
void stop_lines(void);
void on_blank(void);
void interrupt(void);                   /* mix.s */
void video_start(void);

/* For playing, not in the tests, see controls.c. */
int real_buttons(void);
void hide_control_type(void);

/* Tiles, colours and sprites, see mode1.c. */
extern u32 spread[256], sprite_list[128][2];
extern u16 colours[384];
void make_spread(void);
void tile4(const u16 *from, volatile u32 *to);
u32 sprite_place(u32 offset);
int colours_changed(void);
void list_sprites(void);

u32 dim_colour(u32 colour);             /* at the picture's brightness */
/* A way to show pictures.  prepare: get ready while the last picture is still on the screen; returns
 * 0 if this one needs something it can't do.  show: hand it over, in the vertical blank; if not lit,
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
