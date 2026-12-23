/* The console around the generated code. */
#ifndef PORT_SNES_H
#define PORT_SNES_H
#include "cpu.h"

/* Joypad bits, as the console returns them: high byte then low byte. */
enum { JOY_R = 0x10, JOY_L = 0x20, JOY_X = 0x40, JOY_A = 0x80, JOY_RIGHT = 0x100,
       JOY_LEFT = 0x200, JOY_DOWN = 0x400, JOY_UP = 0x800, JOY_START = 0x1000,
       JOY_SELECT = 0x2000, JOY_Y = 0x4000, JOY_B = 0x8000 };

typedef struct {
    u8 reg[0x40];              /* last value written to $2100-$213F */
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

extern u8 sram[0x2000];
extern Cpu cpu;

/* rom: headerless LoROM image, kept by reference.  Returns 0 when it is fine. */
int snes_init(const u8 *rom, u32 size, int pal);
void snes_reset(void);
/* Runs to the start of the next vertical blank.  Returns 0, or -1 when the
   game went somewhere that is not in the disassembly (see snes_error()). */
int snes_frame(u16 joy1, u16 joy2);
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
