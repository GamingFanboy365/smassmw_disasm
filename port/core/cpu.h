/* CPU state and memory access shared by the runtime and the generated code. */
#ifndef PORT_CPU_H
#define PORT_CPU_H
#include <stdint.h>

typedef uint32_t u32;
typedef uint16_t u16;
typedef uint8_t u8;
typedef int16_t s16;
typedef uint64_t u64;

/* A point in time, in master cycles.  Small machines count from the start of each frame. */
#ifdef PORT_GBA
typedef u32 Time;
#else
typedef u64 Time;
#endif
#define NEVER (~(Time)0)

typedef struct Cpu {
    u32 A, X, Y, D, S;
    u32 DB;              /* data bank << 16 */
    u32 pc;              /* 24-bit address of the next instruction */
    u32 Z, N, V, CF, I;  /* Z holds a value that is 0 when the flag is set */
    u32 mx;              /* bit 1: 8-bit A, bit 0: 8-bit X/Y */
    Time cyc;            /* CPU time in master cycles, see snes.c */
    Time next;           /* time at which the main loop needs control again */
} Cpu;

/* generated: for a routine rewritten by hand (port/game), the code it replaces. */
typedef struct { void (*fn)(Cpu *); const char *name; void (*generated)(Cpu *); } Routine;
/* mx: register widths the code was translated for (as Cpu.mx).
   need: which of them it relies on before setting them itself, and WAITS if idle is not 0.
   idle: cycles of one turn, if this is a loop that only waits for an interrupt. */
typedef struct { u32 pc; u16 routine; u8 mx, need; u8 idle; } Entry;
enum { WAITS = 4 };
extern const Routine routines[];
extern const Entry entries[];
extern const unsigned num_entries;

extern u8 wram[0x20000];
extern const u8 *cart_rom;                /* the game, as in the file */
u32 mem_read(u32 a);
void mem_write(u32 a, u32 v);
u32 mem_read16(u32 a);
void mem_write16(u32 a, u32 v);
#endif
