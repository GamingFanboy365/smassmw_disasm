/* Helpers used by the generated routines (tools/port/gen.py). */
#ifndef PORT_GEN_H
#define PORT_GEN_H
#include "cpu.h"

void bad_entry(Cpu *c);
void bad_width(Cpu *c, u32 pc);
void skip_turns(Cpu *c, u32 asks, u32 turn);
int block_move(Cpu *c, u32 banks, int up);
void return_from_interrupt(Cpu *c);

/* $0000-$1FFF of banks $00-$3F and $80-$BF is work RAM. */
#define LOWRAM(a) (((a) & 0x40ffff) < 0x1fff)

static inline u32 rd8(u32 a) { return LOWRAM(a) ? wram[a & 0x1fff] : mem_read(a); }
static inline u32 rd16(u32 a)
{
    if (LOWRAM(a)) return wram[a & 0x1fff] | wram[(a & 0x1fff) + 1] << 8;
    return mem_read16(a);
}
static inline void wr8(u32 a, u32 v)
{
    if (LOWRAM(a)) wram[a & 0x1fff] = (u8)v; else mem_write(a, v & 255);
}
static inline void wr16(u32 a, u32 v)
{
    if (LOWRAM(a)) { wram[a & 0x1fff] = (u8)v; wram[(a & 0x1fff) + 1] = (u8)(v >> 8); }
    else mem_write16(a, v);
}
/* Direct page and stack accesses stay in bank 0. */
static inline u32 rd8z(u32 a) { return rd8(a); }
static inline u32 rd16z(u32 a)
{
    if (a < 0x1fff) return wram[a] | wram[a + 1] << 8;
    u32 v = mem_read(a);
    return v | mem_read((a + 1) & 0xffff) << 8;
}
extern u8 open_bus;
static inline u32 rd24z(u32 a) { u32 v = rd16z(a); open_bus = (u8)rd8z((a + 2) & 0xffff); return v | (u32)open_bus << 16; }
static inline void wr8z(u32 a, u32 v) { wr8(a, v); }
static inline void wr16z(u32 a, u32 v)
{
    if (a < 0x1fff) { wram[a] = (u8)v; wram[a + 1] = (u8)(v >> 8); }
    else { mem_write(a, v & 255); mem_write((a + 1) & 0xffff, v >> 8 & 255); }
}
static inline u32 packp(u32 n, u32 v, u32 z, u32 cf, u32 i, u32 mx)
{
    return n << 7 | v << 6 | mx << 4 | i << 2 | (u32)!z << 1 | cf;
}

#define push8(v) (wr8z(S, (v)), S = (S - 1) & 0xffff)
#define push16(v) (e = (v), push8(e >> 8), push8(e))
#define pull8() (S = (S + 1) & 0xffff, rd8z(S))
#define pull16() (S = (S + 2) & 0xffff, rd16z((S - 1) & 0xffff))

#define REGS u32 A, X, Y, D, S, DB, Z, N, V, CF, t, v, q, e; \
    (void)t; (void)v; (void)q; (void)e;
#define LOAD A = c->A; X = c->X; Y = c->Y; D = c->D; S = c->S; DB = c->DB; \
    Z = c->Z; N = c->N; V = c->V; CF = c->CF;
#define SAVE c->A = A; c->X = X; c->Y = Y; c->D = D; c->S = S; c->DB = DB; \
    c->Z = Z; c->N = N; c->V = V; c->CF = CF;
/* Places where the main loop gets control when something is due.  YIELD goes on at once where it began. */
#ifdef PORT_GBA                      /* returning takes long there */
int line_over(Cpu *c, u32 pc);
#define DUE(addr) (c->cyc >= c->next && (c->pc = (addr), line_over(c, addr)))
#else
#define DUE(addr) (c->cyc >= c->next && (c->pc = (addr), 1))
#endif
#define BACK(addr, label) { if (DUE(addr)) goto out; goto label; }
#define YIELD(addr) if (c->pc != (addr) && DUE(addr)) goto out;
#endif
