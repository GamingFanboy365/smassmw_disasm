/* Super Mario Bros. 3: the interrupt at a line of the picture.  It puts the status bar below the level, and in some
 * levels moves a layer in bands: then each interrupt asks for the next one, further down. */
#include "smb3.h"

#define picture_split        V(0x0101)          /* what happens at the line */
#define step                 V(0x037C)          /* how many interrupts this picture had already */
#define pictures_split       V(0x021C)
enum { BAR_LINE = 0xC0 };                       /* where the status bar begins */
enum { NOTHING_20 = 0x20, NOTHING_80 = 0x80, MAP_LAYER_1 = 0x40, LAYERS_60 = 0x60, LAYER_1 = 0xA0, HALF_SPEED = 0x55,
       HALF_SPEED_TOP = 0x75, FOUR_BANDS = 0x95 };

static void video(u32 reg, u32 v) { mem_write(0x2100 + reg, v); }
static void video_word(u32 reg, u32 v) { video(reg, v & 255); video(reg, v >> 8 & 255); }

static void next_interrupt(u32 at_line)
{
    mem_read(0x4211);
    mem_write(0x4209, at_line);
    mem_write(0x420A, 0);
    mem_write(0x4207, 0);
    mem_write(0x4208, 0);
}

/* The status bar is a picture of its own in the first layer, at the left edge and one screen down. */
static void show_bar(void)
{
    video(0x05, V(0x020E));
    video(0x2C, V(0x020F));
    video_word(0x0D, 0x0100);
    video_word(0x0E, 0x0100);
}
static void no_colour_added(void) { video(0x31, 0x20); }

/* The time that everything around the parts below takes. */
enum { AROUND = 252 + 138 + 62 + 24 + 44 + 42 + 246 };

static void split_picture(Cpu *c)
{
    u32 kind = picture_split, half = word(0x0210) >> 1;
    if (!(mem_read(0x4211) & 0x80) || kind == NOTHING_80 || kind == NOTHING_20) return;
    c->cyc += 200;
    wait_for_gap(c);
    switch (kind) {
    default:
        video(0x00, 0x80);                      /* one line stays black meanwhile */
        mem_write(0x420C, 0);
        video(0x23, 0);
        video(0x24, 0);
        video(0x2F, 0);
        show_bar();
        no_colour_added();
        next_gap(c);
        video(0x00, V(0x16));
        pictures_split++;
        break;
    case MAP_LAYER_1:
    case LAYER_1:
    case HALF_SPEED:
    case HALF_SPEED_TOP:
        if (!step) {
            if (kind == HALF_SPEED || kind == HALF_SPEED_TOP) video_word(0x0D, half);
            if (kind != HALF_SPEED) video_word(0x0E, 0x00EF);
            if (kind == MAP_LAYER_1 || kind == LAYER_1) video_word(0x0D, word(0x0210));
            next_interrupt(BAR_LINE);
            step++;
            c->cyc += 250;
            break;
        }
        show_bar();
        if (kind != MAP_LAYER_1) {
            no_colour_added();
            video(kind == HALF_SPEED_TOP ? 0x24 : 0x23, 0);
            video(0x2F, 0);
        }
        step = 0;
        pictures_split++;
        c->cyc += 330;
        break;
    case FOUR_BANDS:
        if (step < 8) {
            u32 band = step;
            step = (u8)(band + 2);
            video(0x11, V(0x0357 + band));
            video(0x11, V(0x0358 + band) & 1);
            next_interrupt(ROM(IRQ_Mode95_VTIMELTable)[band >> 1]);
            c->cyc += 330;
            break;
        }
        show_bar();
        no_colour_added();
        video(0x24, 0);
        video(0x2F, 0);
        step = 0;
        pictures_split++;
        c->cyc += 330;
    }
}

/* ================================================================ glue */

/* The whole interrupt, also what is common to all five games.  The registers stay as they are, so they need not be saved. */
ROUTINE(IRQ, RTL, 0)
{
    enum { SMB3 = 8, LAST_WORLD = 7 };
    if (beside_emulator() || V(0x1FF00) != SMB3 || picture_split == LAYERS_60
        || (picture_split == MAP_LAYER_1 && !step && world == LAST_WORLD && !V(0x3977))) return GENERATED;
    split_picture(c);
    c->cyc += AROUND;
    return_from_interrupt(c);
    return c->pc;
}
