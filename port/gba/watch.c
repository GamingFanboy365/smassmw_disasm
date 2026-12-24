/* For tools/port/gba_music.py: what a sound program does to the sound chip, step by step.
 * With -DORIGINAL it is the console's program on the port's sound CPU, without it the GBA's player. */
#include <string.h>

typedef struct { unsigned char what, a, b; } Event;     /* 'c': chip register, value; 'i': port, value read */
Event events[65536];
int event_count;

static void note(int what, unsigned a, unsigned b)
{
    if (event_count < 65536) events[event_count++] = (Event){(unsigned char)what, (unsigned char)a, (unsigned char)b};
}

#ifdef ORIGINAL
#include "../core/spc700.c"
u8 dsp_regs[128];
void dsp_reset(void) { memset(dsp_regs, 0, sizeof dsp_regs); dsp_regs[0x7d] = 0x4e; }
void dsp_tick(void) {}
void dsp_write(u32 reg, u32 v) { dsp_regs[reg & 127] = (u8)v; note('c', reg, v); }

/* Runs until the program sees that its clock (timer 0) went on and returns by how much, or 0 if it waits for an upload. */
int next_step(void)
{
    for (int n = 0; n < 4000000; n++) {
        if (!boot.on && pc == 0xffc0) { apu_run_to(now + 3000); return 0; }
        u32 code = apu_ram[pc] | (u32)apu_ram[pc + 1] << 8 | (u32)apu_ram[pc + 2] << 16;
        now += (u64)step();
        clock_until(now);
        if (code == 0x00fdec && y) return y;
        if (code == 0x00f4f5) note('i', x, a);
        if ((code & 0xffff) == 0xcc68 && out[0] == 0xaa && out[1] == 0xbb) return 0;
    }
    return -1;
}

static void give(u32 port, u32 v, u32 answer)
{
    apu_write(port, v);
    if (port == 0) while (out[0] != answer) apu_run_to(now + 8);
}
#else
#include "sound.h"
u8 chip_reg[128];
void chip_reset(void) { memset(chip_reg, 0, sizeof chip_reg); chip_reg[ECHO_DELAY] = 0x4e; }
void chip(u32 reg, u32 v) { chip_reg[reg] = (u8)v; note('c', reg, v); }
void mixer_uploaded(void) {}
extern volatile u8 sound_in[4];
void set_port(int port, int v) { sound_in[port] = (u8)v; }
static void give(u32 port, u32 v, u32 answer) { (void)answer; apu_write(port, v); }
#endif

int lost_answers;                       /* the game would wait forever */

/* An upload as the games do it.  A block that was split is given in one piece. */
void upload(const unsigned char *p)
{
    u32 number = 0xcc, n;
    do {
        n = p[0] | (u32)p[1] << 8;
        give(2, p[2], 0);
        give(3, p[3], 0);
        give(1, n != 0, 0);
        give(0, number, number);
#ifndef ORIGINAL                        /* interrupts at the worst moment: before the game sees the answer */
        for (u32 k = 0; k < 64; k++) sound_step(1);
        lost_answers += apu_read(0) != number;
#endif
        p += 4;
#ifndef ORIGINAL                        /* readable C gives whole blocks: do that every other time */
        static u32 turn;
        if (n && ++turn & 1) { apu_block(p, n); p += n; } else
#endif
        for (u32 k = 0; k < n; k++) {
#ifdef ORIGINAL                         /* the games write both at once; here the byte must not come too late */
            apu_write(1, *p++);
            give(0, k & 255, k & 255);
#else
            give(0, k & 255, 0);
            give(1, *p++, 0);
#endif
        }
        number = (n + 3) & 255;
        if (!number) number = 3;
    } while (n);
}
