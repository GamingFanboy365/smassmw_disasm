/* For the game code written by hand (docs/ports.md, stage 6).
 *
 * The rules of a game are plain C functions with arguments and results.  As long as some of
 * their callers are generated code, a few lines of "glue" at the end of each file
 * take the arguments out of the CPU's registers and put the results back:
 *
 *     ROUTINE(SMB1_Example, RTS, 300)         name in the disassembly, how it returns, time
 *     {
 *         set_a(c, example(c->X));            example() is the readable part
 *         return DONE;
 *     }
 *
 * The time is what the original takes on average, in master cycles.  Instead of DONE a routine
 * can return an address (AT_...) to go on there, or GENERATED, before it has changed
 * anything, to leave this call to the generated code.
 *
 * tools/port/hand.py compares every call with the generated routine: all memory and
 * the registers that some caller still looks at. */
#ifndef PORT_GAME_H
#define PORT_GAME_H
#include <string.h>
#include "gen.h"
#include "labels.h"

typedef int8_t s8;
extern u8 sram[0x2000];
int only_asked(void);                       /* port/core/snes.c */
void spend_time(Cpu *c, u32 cycles);        /* port/core/snes.c */
/* Runs a routine that is not rewritten yet, up to its RTS or its RTL.  Its arguments go into c before.
 * No interrupts meanwhile, so it must not touch the hardware. */
void call_near(Cpu *c, u32 routine);
void call_far(Cpu *c, u32 routine);
/* For a part of a main loop, which never returns: the check of this call (tools/port/hand.py) ends at the address
 * that the routine gives. */
#ifdef PORT_GBA
#define stays_in_loop() ((void)0)
#else
void stays_in_loop(void);
#endif
/* What the sound program last put into one of its four ports. */
u32 sound_reply(u32 port);

/* Copies words to the picture's memory from the address in $2116 on, which must count up as words are written
 * ($2115: $80). */
void to_picture_memory(const u8 *from, u32 bytes);

/* For an interrupt at a line of the picture.  Waits for the gap after the dots of this line, where the games change what
 * the next lines look like. */
void wait_for_gap(Cpu *c);
/* The next line looks as the registers say now; and then waits for the gap after that one. */
void next_gap(Cpu *c);
#ifdef PORT_GBA
void next_line(Cpu *c);             /* to the start of the next line, with everything that happens there */
#endif
/* When the port runs beside an emulator, an interrupt has to take the original's time to the cycle: then the generated
 * code runs. */
#ifdef PORT_GBA
#define beside_emulator() 0
#else
int beside_emulator(void);
#endif

enum { DONE = 0, GENERATED = 1 };

/* Variables in work RAM: V(0x0754) is a byte, W(0x1032) two bytes, low one first. */
#define V(a) (wram[a])
static inline u32 word(u32 a) { return wram[a] | (u32)wram[a + 1] << 8; }
static inline void set_word(u32 a, u32 v) { wram[a] = (u8)v; wram[a + 1] = (u8)(v >> 8); }

/* A byte of the cartridge by its address in the console. */
static inline u8 rom8(u32 a) { return cart_rom[(a >> 1 & 0x3f8000) | (a & 0x7fff)]; }

/* ---------------------------------------------------------------- glue */
static inline u32 reg_a(const Cpu *c) { return c->A & 255; }
static inline void set_a(Cpu *c, u32 v) { c->A = (c->A & 0xff00) | (v & 255); }
/* The flags the CPU sets from a result, for callers that test them. */
static inline void set_nz(Cpu *c, u32 v) { c->Z = v & 255; c->N = v >> 7 & 1; }

static inline void end_RTS(Cpu *c)
{
    c->pc = (c->pc & 0xff0000) | ((word(c->S + 1) + 1) & 0xffff);
    c->S += 2;
}
static inline void end_RTL(Cpu *c)
{
    c->pc = (u32)wram[c->S + 3] << 16 | ((word(c->S + 1) + 1) & 0xffff);
    c->S += 3;
}

#define ROUTINE(name, end, time) \
    static u32 glue_##name(Cpu *c); \
    void hand_##name(Cpu *c) \
    { \
        u32 to = glue_##name(c); \
        if (to == GENERATED) { if (!only_asked()) name(c); return; } \
        spend_time(c, (time)); \
        if (to) c->pc = to; else end_##end(c); \
    } \
    static u32 glue_##name(Cpu *c __attribute__((unused)))
#endif
