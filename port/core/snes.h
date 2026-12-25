/* The console around the generated code. */
#ifndef PORT_SNES_H
#define PORT_SNES_H
#include "cpu.h"

/* Joypad bits, as the console returns them: high byte then low byte. */
enum { JOY_R = 0x10, JOY_L = 0x20, JOY_X = 0x40, JOY_A = 0x80, JOY_RIGHT = 0x100,
       JOY_LEFT = 0x200, JOY_DOWN = 0x400, JOY_UP = 0x800, JOY_START = 0x1000,
       JOY_SELECT = 0x2000, JOY_Y = 0x4000, JOY_B = 0x8000 };

typedef struct {
    u8 reg[0x40] __attribute__((aligned(4)));  /* last value written to $2100-$213F */
#ifndef PORT_GBA               /* there it is in the real video memory */
    u8 vram[0x10000];
#endif
    u8 cgram[0x200], oam[0x220];
} Ppu;
extern Ppu ppu;
/* Picture, ppu.c */
extern u16 ppu_frame[240][256];    /* last picture, 0RRRRRGGGGGBBBBB */
int ppu_height(void);              /* rows in use: 224 or 239 */
void ppu_reset(void);
void ppu_vblank(void);
void ppu_render_line(int line);    /* 1 is the first visible line */
extern int ppu_draw;
void ppu_write(u32 reg, u32 v);    /* reg: $00-$3F of $21xx */
u32 ppu_read(u32 reg, int pal);
void ppu_latch_counters(u32 dot, u32 line);
#ifdef PORT_GBA                    /* many at once, port/gba/video.c */
void ppu_render_lines(int first, int last);
int ppu_scroll_lines(u32 n, const u8 *from, u32 row, u32 count);       /* only on the GBA */
u32 ppu_colour_after(u32 values);              /* the same: the fixed colour after up to four writes to $2132, the last one lowest */
int ppu_new_colour(u32 colour, int set);       /* the same: sets it, or only tells whether it is new */
void ppu_dma_vram(const u8 *src, u32 bytes);   /* alternating writes to $2118/$2119 with $2115 = $80 */
void ppu_dma_oam(const u8 *src, u32 bytes);    /* writes to $2104 */
void ppu_dma_cgram(const u8 *src, u32 bytes);  /* writes to $2122 */
/* These two may be missing: then the bytes are written one by one. */
void ppu_dma_vram_down(const u8 *src, u32 bytes) __attribute__((weak));   /* the same with $2115 = $81: 32 words on each time */
/* Writes to $2118 with $2115 = $00, or (high) to $2119 with $2115 = $80, of the bytes from src on, or
 * of the same one (step 0) */
void ppu_dma_vram_half(int high, const u8 *src, int step, u32 bytes) __attribute__((weak));
/* One byte `n` times to $2118 or $2119 (`reg`) and the register after it in turn.  Returns 0 if it leaves that to single writes. */
int ppu_dma_vram_run(u32 reg, u32 v, u32 n) __attribute__((weak));
#endif

extern u8 sram[0x2000];
extern u32 sram_new[4];                 /* a bit for each 64 bytes that were written */
extern Cpu cpu;

/* rom: headerless LoROM image, kept by reference.  Returns 0 when it is fine. */
int snes_init(const u8 *rom, u32 size, int pal);
void snes_reset(void);
/* Runs to the start of the next vertical blank.  Returns 0, or -1 when the
   game went somewhere that is not in the disassembly (see snes_error()). */
int snes_frame(u16 joy1, u16 joy2);
/* Set it if there is no second controller.  The games ask for it when they start, and then let two players share the first one. */
extern int snes_one_pad;
const char *snes_error(void);

/* Sound CPU, spc700.c */
void apu_reset(void);
void apu_run(u64 master_cycles);
void apu_run_to(u64 sound_cycles);
u32 apu_read(u32 port);
void apu_write(u32 port, u32 v);
extern int apu_pal;
extern u8 apu_ram[0x10000];

/* Sound chip, dsp.c */
#define DSP_BUFFER 4096                  /* samples kept if nobody takes them */
extern u8 dsp_regs[128];
void dsp_reset(void);
void dsp_tick(void);                     /* one of the 32 cycles of a sample */
void dsp_write(u32 reg, u32 v);
unsigned dsp_samples(const s16 (**data)[2]);
#endif
