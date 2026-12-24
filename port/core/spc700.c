/* The sound CPU (SPC700), its timers and the ports to the main CPU.
 * The games upload their own sound programs; this runs them.  The boot
 * program in the console's sound CPU is replaced by boot_step(), which follows
 * the same upload protocol. */
#include <string.h>
#include "snes.h"

#define SPC_HZ 1025280          /* 32040 samples a second, as snes9x has it */
/* Cycles between this clock and the timers.  This, DSP_PHASE and port_lead()
 * were found by comparing with snes9x: with them every sample is the same. */
#define TIMER_PHASE 2
#define CPU_HZ (apu_pal ? 21281370 : 21477272)

int apu_pal;
u8 apu_ram[0x10000];
static u8 in[4], out[4], dsp_addr, control;
static u8 tm_target[3], tm_count[3], tm_out[3];
static u16 pc;
static u8 a, x, y, sp;
static u32 fc, fz, fn, fv, fh, fp, fb, fi;    /* flags; fz: zero when set */
static u64 now;                               /* SPC cycles run */
static int halted;
static u64 chip_time;                         /* how far timers and DSP are */
static u32 access;                            /* cycle of the instruction's next access */
static u32 last_access;

/* ---------------------------------------------------------------- start-up */
/* What the console's 64-byte start-up program does, one port access per step.
 * boot_lead: as port_lead(), below. */
enum { CLEAR, READY0, READY1, WAIT_CC, GET_DEST, GET_COMMAND, ACK_COMMAND, WAIT_0, WAIT_INDEX,
       GET_DATA, ACK_DATA, CHECK_END };
static const u8 boot_lead[] = {0, 0, 0, 0, 0, 0, 3, 2, 2, 2, 3, 2};
static struct { int on, state; } boot;

static void boot_start(void)
{
    boot.on = 1;
    boot.state = CLEAR;
}

/* Returns the cycles until the next step. */
static int boot_step(void)
{
    u32 dest;
    switch (boot.state) {
    case CLEAR: memset(apu_ram, 0, 0xf0); boot.state = READY0; return 2394;
    case READY0: out[0] = 0xaa; boot.state = READY1; return 5;
    case READY1: out[1] = 0xbb; boot.state = WAIT_CC; return 5;
    case WAIT_CC:
        if (in[0] != 0xcc) return 9;
        boot.state = GET_DEST;
        return 11;
    case GET_DEST: apu_ram[0] = in[2]; apu_ram[1] = in[3]; boot.state = GET_COMMAND; return 10;
    case GET_COMMAND: a = in[0]; x = in[1]; boot.state = ACK_COMMAND; return 5;
    case ACK_COMMAND:
        out[0] = a;
        if (x) { boot.state = WAIT_0; return 12; }
        boot.on = 0;
        pc = (u16)(apu_ram[0] | apu_ram[1] << 8);
        a = y = 0;
        sp = 0xef;
        fp = 0;
        fz = 0;
        return 16;
    case WAIT_0:
        if (in[0]) return 7;
        y = 0;
        boot.state = WAIT_INDEX;
        return 5;
    case WAIT_INDEX:
        if (in[0] == y) { boot.state = GET_DATA; return 5; }
        if ((u8)(y - in[0]) < 0x80) return 11;
        boot.state = CHECK_END;
        return 9;
    case GET_DATA: a = in[1]; boot.state = ACK_DATA; return 3;
    case ACK_DATA:
        out[0] = y;
        dest = (apu_ram[0] | (u32)apu_ram[1] << 8) + y;
        apu_ram[dest & 0xffff] = a;
        boot.state = WAIT_INDEX;
        if (++y) return 17;
        if (++apu_ram[1] < 0x80) return 23;
        boot.state = CHECK_END;
        return 21;
    default:
        boot.state = (u8)(y - in[0]) < 0x80 ? WAIT_INDEX : GET_DEST;
        return boot.state == WAIT_INDEX ? 7 : 5;
    }
}

/* ---------------------------------------------------------------- memory */
static void timer_tick(int n)
{
    if ((control >> n & 1) && ++tm_count[n] == tm_target[n]) {
        tm_count[n] = 0;
        tm_out[n] = (tm_out[n] + 1) & 15;
    }
}

/* The timers and the sound chip share the sound CPU's clock. */
static void clock_until(u64 t)
{
#ifdef PORT_NO_DSP                      /* nothing to do but the timers, every 16 cycles */
    if (chip_time >= t) return;
    u32 left = (u32)(t - chip_time), at = (u32)chip_time, skip = (0u - (at + TIMER_PHASE)) & 15;
    for (; skip < left; skip += 16) {
        timer_tick(2);
        if (!((at + skip + TIMER_PHASE) & 0x70)) { timer_tick(0); timer_tick(1); }
    }
    chip_time = t;
    return;
#endif
    for (; chip_time < t; chip_time++) {
        dsp_tick();
        if ((chip_time + TIMER_PHASE) & 15) continue;
        timer_tick(2);
        if (!((chip_time + TIMER_PHASE) & 0x70)) { timer_tick(0); timer_tick(1); }
    }
}

static void clock_to_access(void) { clock_until(now + access); }

static u32 rd(u32 ad)
{
    ad &= 0xffff;
    if (ad < 0xf0 || ad > 0xff) return apu_ram[ad];
    if (ad == 0xf3 || ad >= 0xfd) clock_to_access();
    access = last_access;
    switch (ad) {
    case 0xf2: return dsp_addr;
    case 0xf3: return dsp_regs[dsp_addr & 0x7f];
    case 0xf4: case 0xf5: case 0xf6: case 0xf7: return in[ad & 3];
    case 0xf8: case 0xf9: return apu_ram[ad];
    case 0xfd: case 0xfe: case 0xff: {
        u32 v = tm_out[ad - 0xfd];
        tm_out[ad - 0xfd] = 0;
        return v;
    }
    }
    return 0;
}

static void wr(u32 ad, u32 v)
{
    ad &= 0xffff;
    v &= 255;
    apu_ram[ad] = (u8)v;
    if (ad < 0xf0 || ad > 0xff) return;
    switch (ad) {
    case 0xf1:
        clock_to_access();
        for (int n = 0; n < 3; n++)
            if ((v >> n & 1) && !(control >> n & 1)) tm_count[n] = tm_out[n] = 0;
        if (v & 0x10) in[0] = in[1] = 0;
        if (v & 0x20) in[2] = in[3] = 0;
        control = (u8)v;
        break;
    case 0xf2: dsp_addr = (u8)v; break;
    case 0xf3: clock_to_access(); dsp_write(dsp_addr, v); break;
    case 0xf4: case 0xf5: case 0xf6: case 0xf7: out[ad & 3] = (u8)v; break;
    case 0xfa: case 0xfb: case 0xfc: clock_to_access(); tm_target[ad - 0xfa] = (u8)v; break;
    }
}

/* ---------------------------------------------------------------- instructions */
static const u8 cycles[256] = {
    2,8,4,5,3,4,3,6,2,6,5,4,5,4,6,8, 2,8,4,5,4,5,5,6,5,5,6,5,2,2,4,6,
    2,8,4,5,3,4,3,6,2,6,5,4,5,4,5,4, 2,8,4,5,4,5,5,6,5,5,6,5,2,2,3,8,
    2,8,4,5,3,4,3,6,2,6,4,4,5,4,6,6, 2,8,4,5,4,5,5,6,5,5,4,5,2,2,4,3,
    2,8,4,5,3,4,3,6,2,6,4,4,5,4,5,5, 2,8,4,5,4,5,5,6,5,5,5,5,2,2,3,6,
    2,8,4,5,3,4,3,6,2,6,5,4,5,2,4,5, 2,8,4,5,4,5,5,6,5,5,5,5,2,2,12,5,
    3,8,4,5,3,4,3,6,2,6,4,4,5,2,4,4, 2,8,4,5,4,5,5,6,5,5,5,5,2,2,3,4,
    3,8,4,5,4,5,4,7,2,5,6,4,5,2,4,9, 2,8,4,5,5,6,6,7,4,5,5,5,2,2,6,3,
    2,8,4,5,3,4,3,6,2,4,5,3,4,3,4,3, 2,8,4,5,4,5,5,6,3,4,5,4,2,2,4,3};

/* In which cycle an instruction first reads or writes data: the last one,
 * except where it reads and writes, compares and branches, or moves a word. */
static u32 first_access(u32 op)
{
    if ((op & 15) == 2 || (op & 15) == 3) return 2;
    switch (op) {
    case 0x09: case 0x29: case 0x49: case 0x69: case 0x89: case 0xa9:
    case 0x19: case 0x39: case 0x59: case 0x79: case 0x99: case 0xb9:
    case 0x0b: case 0x2b: case 0x4b: case 0x6b: case 0x8b: case 0xab:
    case 0x1a: case 0x3a: case 0x5a: case 0x7a: case 0x9a: case 0xba:
    case 0x2e: case 0x6e: case 0xbf: case 0xfa: return 2;
    case 0x18: case 0x38: case 0x58: case 0x78: case 0x98: case 0xb8:
    case 0x0c: case 0x2c: case 0x4c: case 0x6c: case 0x8c: case 0xac:
    case 0x1b: case 0x3b: case 0x5b: case 0x7b: case 0x9b: case 0xbb:
    case 0x0a: case 0x2a: case 0x4a: case 0x6a: case 0x8a: case 0xaa: case 0xca: case 0xea:
    case 0x0e: case 0x4e: case 0xda: case 0xde: return 3;
    }
    return cycles[op] - 1u;
}

static u32 fetch(void) { return apu_ram[pc++]; }
static u32 fetch16(void) { u32 l = fetch(); return l | fetch() << 8; }
static u32 dp(u32 ad) { return fp << 8 | (ad & 255); }
static u32 rdw(u32 ad) { return rd(ad) | rd(ad + 1) << 8; }
static u32 rdwz(u32 ad) { return rd(dp(ad)) | rd(dp(ad + 1)) << 8; }
static u32 nz(u32 v) { v &= 255; fz = v; fn = v >> 7; return v; }
static void pushb(u32 v) { apu_ram[0x100 | sp--] = (u8)v; }
static u32 popb(void) { return apu_ram[0x100 | ++sp]; }
static u32 psw(void)
{
    return fn << 7 | fv << 6 | fp << 5 | fb << 4 | fh << 3 | fi << 2 | (u32)!fz << 1 | fc;
}
static void set_psw(u32 v)
{
    fn = v >> 7; fv = v >> 6 & 1; fp = v >> 5 & 1; fb = v >> 4 & 1;
    fh = v >> 3 & 1; fi = v >> 2 & 1; fz = !(v & 2); fc = v & 1;
}

static u32 adc(u32 p, u32 q)
{
    u32 t = p + q + fc;
    fh = ((p ^ q ^ t) >> 4) & 1;
    fv = (~(p ^ q) & (p ^ t)) >> 7 & 1;
    fc = t >> 8;
    return nz(t);
}

static void cmp(u32 p, u32 q) { fc = p >= q; nz(p - q); }

/* OR AND EOR CMP ADC SBC, in opcode order */
static u32 alu(int op, u32 p, u32 q)
{
    switch (op) {
    case 0: return nz(p | q);
    case 1: return nz(p & q);
    case 2: return nz(p ^ q);
    case 3: cmp(p, q); return p;
    case 4: return adc(p, q);
    default: return adc(p, q ^ 255);
    }
}

/* ASL ROL LSR ROR DEC INC, in opcode order */
static u32 rmw(int op, u32 v)
{
    u32 c = fc;
    switch (op) {
    case 0: fc = v >> 7; return nz(v << 1);
    case 1: fc = v >> 7; return nz(v << 1 | c);
    case 2: fc = v & 1; return nz(v >> 1);
    case 3: fc = v & 1; return nz(v >> 1 | c << 7);
    case 4: return nz(v - 1);
    default: return nz(v + 1);
    }
}

static int branch(int taken)
{
    int d = (int8_t)fetch();
    if (taken) pc = (u16)(pc + d);
    return taken ? 2 : 0;
}

static u32 operand(int column)          /* address for columns 4-7 and 14-17 */
{
    switch (column) {
    case 0x04: return dp(fetch());
    case 0x05: return fetch16();
    case 0x06: return dp(x);
    case 0x07: return rdwz(fetch() + x);
    case 0x14: return dp(fetch() + x);
    case 0x15: return fetch16() + x;
    case 0x16: return fetch16() + y;
    default:   return rdwz(fetch()) + y;
    }
}

static void call(u32 dest) { pushb(pc >> 8); pushb(pc & 255); pc = (u16)dest; }

static int step(void)
{
    u32 op = fetch(), t, v, ad;
    int extra = 0, col = op & 0x1f, row = op >> 5;
    access = first_access(op);
    last_access = cycles[op] - 1u;

    if ((op & 15) == 1) { call(rdw(0xffde - (op >> 4) * 2)); return cycles[op]; }
    if ((op & 15) == 2) {                                   /* SET1 / CLR1 */
        ad = dp(fetch());
        v = rd(ad);
        t = 1u << (op >> 5);
        wr(ad, op & 0x10 ? v & ~t : v | t);
        return cycles[op];
    }
    if ((op & 15) == 3) {                                   /* BBS / BBC */
        v = rd(dp(fetch())) >> (op >> 5) & 1;
        return cycles[op] + branch(op & 0x10 ? !v : v);
    }
    if (row < 6) {
        if ((col & 15) >= 4 && (col & 15) <= 7) { a = (u8)alu(row, a, rd(operand(col))); return cycles[op]; }
        switch (col) {
        case 0x08: a = (u8)alu(row, a, fetch()); return cycles[op];
        case 0x09: v = rd(dp(fetch())); ad = dp(fetch()); v = alu(row, rd(ad), v); if (row != 3) wr(ad, v); return cycles[op];
        case 0x18: v = fetch(); ad = dp(fetch()); v = alu(row, rd(ad), v); if (row != 3) wr(ad, v); return cycles[op];
        case 0x19: v = rd(dp(y)); ad = dp(x); v = alu(row, rd(ad), v); if (row != 3) wr(ad, v); return cycles[op];
        case 0x0b: ad = dp(fetch()); wr(ad, rmw(row, rd(ad))); return cycles[op];
        case 0x0c: ad = fetch16(); wr(ad, rmw(row, rd(ad))); return cycles[op];
        case 0x1b: ad = dp(fetch() + x); wr(ad, rmw(row, rd(ad))); return cycles[op];
        case 0x1c: a = (u8)rmw(row, a); return cycles[op];
        }
    }
    switch (op) {
    case 0x00: break;
    case 0x10: extra = branch(!fn); break;
    case 0x30: extra = branch(fn); break;
    case 0x50: extra = branch(!fv); break;
    case 0x70: extra = branch(fv); break;
    case 0x90: extra = branch(!fc); break;
    case 0xb0: extra = branch(fc); break;
    case 0xd0: extra = branch(fz != 0); break;
    case 0xf0: extra = branch(fz == 0); break;
    case 0x2f: branch(1); break;
    case 0x20: fp = 0; break;
    case 0x40: fp = 1; break;
    case 0x60: fc = 0; break;
    case 0x80: fc = 1; break;
    case 0xa0: fi = 1; break;
    case 0xc0: fi = 0; break;
    case 0xe0: fv = fh = 0; break;
    case 0xed: fc ^= 1; break;
    /* carry and memory bits */
    case 0x0a: case 0x2a: case 0x4a: case 0x6a: case 0x8a: case 0xaa: case 0xca: case 0xea:
        t = fetch16(); ad = t & 0x1fff; t >>= 13; v = rd(ad);
        switch (op >> 5) {
        case 0: fc |= v >> t & 1; break;
        case 1: fc |= !(v >> t & 1); break;
        case 2: fc &= v >> t & 1; break;
        case 3: fc &= !(v >> t & 1); break;
        case 4: fc ^= v >> t & 1; break;
        case 5: fc = v >> t & 1; break;
        case 6: wr(ad, (v & ~(1u << t)) | fc << t); break;
        case 7: wr(ad, v ^ 1u << t); break;
        }
        break;
    /* words */
    case 0x1a: case 0x3a:
        t = fetch(); v = (rdwz(t) + (op == 0x3a ? 1 : 0xffff)) & 0xffff;
        wr(dp(t), v); wr(dp(t + 1), v >> 8); fz = v; fn = v >> 15; break;
    case 0x5a: t = a | y << 8; v = rdwz(fetch()); fc = t >= v; v = (t - v) & 0xffff; fz = v; fn = v >> 15; break;
    case 0x7a: v = rdwz(fetch()); fc = 0; a = (u8)adc(a, v & 255); y = (u8)adc(y, v >> 8); fz = a | y; break;
    case 0x9a: v = rdwz(fetch()) ^ 0xffff; fc = 1; a = (u8)adc(a, v & 255); y = (u8)adc(y, v >> 8); fz = a | y; break;
    case 0xba: v = rdwz(fetch()); a = (u8)v; y = (u8)(v >> 8); fz = v; fn = v >> 15; break;
    case 0xda: t = fetch(); wr(dp(t), a); access = last_access; wr(dp(t + 1), y); break;
    /* stack and calls */
    case 0x0d: pushb(psw()); break;
    case 0x2d: pushb(a); break;
    case 0x4d: pushb(x); break;
    case 0x6d: pushb(y); break;
    case 0x8e: set_psw(popb()); break;
    case 0xae: a = (u8)popb(); break;
    case 0xce: x = (u8)popb(); break;
    case 0xee: y = (u8)popb(); break;
    case 0x3f: t = fetch16(); call(t); break;
    case 0x4f: t = fetch(); call(0xff00 | t); break;
    case 0x6f: t = popb(); pc = (u16)(t | popb() << 8); break;
    case 0x7f: set_psw(popb()); t = popb(); pc = (u16)(t | popb() << 8); break;
    case 0x0f: t = pc; pushb(t >> 8); pushb(t & 255); pushb(psw()); fb = 1; fi = 0; pc = (u16)rdw(0xffde); break;
    case 0x5f: pc = (u16)fetch16(); break;
    case 0x1f: pc = (u16)rdw(fetch16() + x); break;
    /* compare and branch, loops */
    case 0x2e: v = rd(dp(fetch())); extra = branch(a != v); break;
    case 0xde: v = rd(dp(fetch() + x)); extra = branch(a != v); break;
    case 0x6e: ad = dp(fetch()); v = (rd(ad) - 1) & 255; wr(ad, v); extra = branch(v != 0); break;
    case 0xfe: y--; extra = branch(y != 0); break;
    /* X and Y */
    case 0xc8: cmp(x, fetch()); break;
    case 0x3e: cmp(x, rd(dp(fetch()))); break;
    case 0x1e: cmp(x, rd(fetch16())); break;
    case 0xad: cmp(y, fetch()); break;
    case 0x7e: cmp(y, rd(dp(fetch()))); break;
    case 0x5e: cmp(y, rd(fetch16())); break;
    case 0x1d: x = (u8)nz(x - 1); break;
    case 0x3d: x = (u8)nz(x + 1); break;
    case 0xdc: y = (u8)nz(y - 1); break;
    case 0xfc: y = (u8)nz(y + 1); break;
    case 0x5d: x = (u8)nz(a); break;
    case 0x7d: a = (u8)nz(x); break;
    case 0xdd: a = (u8)nz(y); break;
    case 0xfd: y = (u8)nz(a); break;
    case 0x9d: x = (u8)nz(sp); break;
    case 0xbd: sp = x; break;
    case 0xcd: x = (u8)nz(fetch()); break;
    case 0x8d: y = (u8)nz(fetch()); break;
    case 0xf8: x = (u8)nz(rd(dp(fetch()))); break;
    case 0xf9: x = (u8)nz(rd(dp(fetch() + y))); break;
    case 0xe9: x = (u8)nz(rd(fetch16())); break;
    case 0xeb: y = (u8)nz(rd(dp(fetch()))); break;
    case 0xfb: y = (u8)nz(rd(dp(fetch() + x))); break;
    case 0xec: y = (u8)nz(rd(fetch16())); break;
    case 0xd8: wr(dp(fetch()), x); break;
    case 0xd9: wr(dp(fetch() + y), x); break;
    case 0xc9: wr(fetch16(), x); break;
    case 0xcb: wr(dp(fetch()), y); break;
    case 0xdb: wr(dp(fetch() + x), y); break;
    case 0xcc: wr(fetch16(), y); break;
    /* A */
    case 0xe8: a = (u8)nz(fetch()); break;
    case 0xe4: case 0xe5: case 0xe6: case 0xe7: case 0xf4: case 0xf5: case 0xf6: case 0xf7:
        a = (u8)nz(rd(operand(col))); break;
    case 0xc4: case 0xc5: case 0xc6: case 0xc7: case 0xd4: case 0xd5: case 0xd6: case 0xd7:
        wr(operand(col), a); break;
    case 0xbf: a = (u8)nz(rd(dp(x++))); break;
    case 0xaf: wr(dp(x++), a); break;
    case 0x8f: v = fetch(); wr(dp(fetch()), v); break;
    case 0xfa: v = rd(dp(fetch())); wr(dp(fetch()), v); break;
    /* arithmetic */
    case 0xcf: t = y * a; a = (u8)t; y = (u8)(t >> 8); nz(y); break;
    case 0x9e:
        t = y << 8 | a;
        fv = y >= x; fh = (y & 15) >= (x & 15);
        if (y < x * 2u) { v = t / x; y = (u8)(t % x); }
        else { v = 255 - (t - x * 512u) / (256 - x); y = (u8)(x + (t - x * 512u) % (256 - x)); }
        a = (u8)nz(v);
        break;
    case 0x9f: a = (u8)nz(a >> 4 | a << 4); break;
    case 0xdf: if (fc || a > 0x99) { a += 0x60; fc = 1; } if (fh || (a & 15) > 9) a += 6; nz(a); break;
    case 0xbe: if (!fc || a > 0x99) { a -= 0x60; fc = 0; } if (!fh || (a & 15) > 9) a -= 6; nz(a); break;
    case 0x0e: ad = fetch16(); v = rd(ad); nz(a - v); wr(ad, v | a); break;
    case 0x4e: ad = fetch16(); v = rd(ad); nz(a - v); wr(ad, v & ~(u32)a); break;
    case 0xef: case 0xff: halted = 1; break;
    }
    return cycles[op] + extra;
}

/* How far into an instruction the ports are used: a write by the main CPU up to
 * then still counts.  As in snes9x, that is exact for plain loads, stores and
 * short compares (their last cycle) and the start of any other instruction. */
static u32 port_lead(u32 op)
{
    switch (op) {
    case 0xe4: case 0xe5: case 0xeb: case 0xec: case 0xf8: case 0xe9:       /* loads */
    case 0x64: case 0x3e: case 0x7e:                                        /* compares */
    case 0xc4: case 0xc5: case 0xcb: case 0xcc: case 0xd8: case 0xc9:       /* stores */
        return cycles[op] - 1u;
    }
    return 0;
}

/* ---------------------------------------------------------------- interface */
void apu_reset(void)
{
    memset(apu_ram, 0, sizeof apu_ram);
    memset(in, 0, sizeof in);
    dsp_reset();
    chip_time = 0;
    memset(tm_target, 0, sizeof tm_target);
    memset(tm_count, 0, sizeof tm_count);
    memset(tm_out, 0, sizeof tm_out);
    control = 0x80;
    now = 0;
    halted = 0;
    boot_start();
}

void apu_run(u64 master_cycles)
{
    apu_run_to(master_cycles * SPC_HZ / CPU_HZ);
}

/* The same in the sound CPU's own cycles. */
void apu_run_to(u64 until)
{
    for (;;) {
        if (!boot.on && pc == 0xffc0 && (control & 0x80)) boot_start();
        /* Only up to what the main CPU does next: a later access has to see it. */
        u32 lead = boot.on ? boot_lead[boot.state] : halted ? 0 : port_lead(apu_ram[pc]);
        if (now + lead >= until) break;
        now += (u64)(boot.on ? boot_step() : halted ? 16 : step());
        clock_until(now);
    }
}

u32 apu_read(u32 port) { return out[port]; }
void apu_write(u32 port, u32 v) { in[port] = (u8)v; }

/* Tells port/game that a sound CPU is there and needs its time to answer; the GBA build has none. */
const int apu_takes_time = 1;
