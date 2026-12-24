/* A stand-in for the sound CPU: it accepts every upload and command and plays nothing.
 * The sound programs answer a command by sending its number back; the games wait for that. */
#include "../core/snes.h"

int apu_pal;
static u8 out[4];
static enum { WAITING, LOADING, PLAYING } state;    /* the boot program before and during an upload; a sound program */

static void ready(void) { out[0] = 0xaa; out[1] = 0xbb; state = WAITING; }

void apu_reset(void) { ready(); }
void apu_run(u64 t) { (void)t; }
void apu_run_to(u64 t) { (void)t; }
int sound_by_game;
void sound_frame(void) {}
void sound_start(void) {}
void sound_blank(void) {}
void sound_line(void) {}
u32 apu_read(u32 port) { return out[port]; }

void apu_write(u32 port, u32 v)
{
    static u8 more;                     /* port 1 before a new block: 0 starts the program instead */
    static u8 last;                     /* number of the last byte */
    if (port == 1) more = v != 0;
    switch (state) {
    case WAITING:                       /* only for this; the last sound commands may still come */
        if (port != 0 || v != 0xcc) return;
        state = LOADING;
        break;
    case LOADING:                       /* bytes are counted from 0; a jump in the numbers is a new block or the end */
        if (port != 0) return;
        if (v && v != (u8)(last + 1) && !more) state = PLAYING;
        break;
    case PLAYING:
        if (port == 1 && (v == 0xff || v == 0xf0)) ready();     /* wants a new upload: a game's, the menus' */
        else out[port] = (u8)v;
        return;
    }
    out[0] = last = (u8)v;
}

/* No sound chip either. */
u8 dsp_regs[128];
void dsp_reset(void) {}
void dsp_tick(void) {}
void dsp_write(u32 reg, u32 v) { dsp_regs[reg & 127] = (u8)v; }
unsigned dsp_samples(const s16 (**data)[2]) { *data = 0; return 0; }
