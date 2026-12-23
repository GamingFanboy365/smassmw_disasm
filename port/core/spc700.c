/* The sound CPU (SPC700), its timers and the ports to the main CPU.
 * The games upload their own sound programs; this runs them.  The boot
 * program in the console's sound CPU is replaced by boot_step(), which follows
 * the same upload protocol.  The DSP only stores its registers so far. */
#include <string.h>
#include "snes.h"

#define SPC_HZ 1025280               /* 32 cycles per sample at 32,040 Hz */
#define CPU_HZ (apu_pal ? 21281370 : 21477272)

int apu_pal;
u8 apu_ram[0x10000];
static u8 in[4], out[4], dsp[128], dsp_addr, control;
static u8 tm_target[3], tm_count[3], tm_out[3];
static u32 tm_div[3];
static u16 pc;
static u8 a, x, y, sp;
static u32 fc, fz, fn, fv, fh, fp, fb, fi;    /* flags; fz: zero when set */
static u64 now;                               /* SPC cycles run */
static int halted;

/* ---------------------------------------------------------------- boot protocol */
static struct { int on, state; u16 dest; u8 index; } boot;

static void boot_start(void)
{
    boot.on = 1;
    boot.state = 0;
    memset(apu_ram, 0, 0xf0);
    out[0] = 0xaa;
    out[1] = 0xbb;
}

static void boot_command(void)
{
    u8 kick = in[0];
    boot.dest = (u16)(in[2] | in[3] << 8);
    out[0] = kick;
    if (in[1]) boot.state = 1;
    else {
        boot.on = 0;
        pc = boot.dest;
        a = x = y = 0;
        sp = 0xef;
        fp = 0;
        fz = 0;
    }
}

static int boot_step(void)
{
    switch (boot.state) {
    case 0:
        if (in[0] == 0xcc) { boot_command(); return 30; }
        return 5;
    case 3:                                  /* the echo follows a little later */
        out[0] = boot.index++;
        boot.state = 2;
        return 13;
    case 1:                                  /* wait for index 0 */
        if (in[0]) return 5;
        boot.index = 0;
        boot.state = 2;
        /* fall through */
    default:
        if (in[0] == boot.index) {
            apu_ram[boot.dest++] = in[1];
            boot.state = 3;
            return 12;
        }
        if ((int8_t)(boot.index - in[0]) < 0) { boot_command(); return 30; }
        return 11;
    }
}

/* ---------------------------------------------------------------- memory */
static u32 rd(u32 ad)
{
    ad &= 0xffff;
    if (ad < 0xf0 || ad > 0xff) return apu_ram[ad];
    switch (ad) {
    case 0xf2: return dsp_addr;
    case 0xf3: return dsp[dsp_addr & 0x7f];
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
        for (int n = 0; n < 3; n++)
            if ((v >> n & 1) && !(control >> n & 1)) tm_count[n] = tm_out[n] = 0;
        if (v & 0x10) in[0] = in[1] = 0;
        if (v & 0x20) in[2] = in[3] = 0;
        control = (u8)v;
        break;
    case 0xf2: dsp_addr = (u8)v; break;
    case 0xf3: if (dsp_addr < 0x80) dsp[dsp_addr] = dsp_addr == 0x7c ? 0 : (u8)v; break;
    case 0xf4: case 0xf5: case 0xf6: case 0xf7: out[ad & 3] = (u8)v; break;
    case 0xfa: case 0xfb: case 0xfc: tm_target[ad - 0xfa] = (u8)v; break;
    }
}

static void timers(u32 cycles)
{
    for (int n = 0; n < 3; n++) {
        u32 period = n == 2 ? 16 : 128;
        tm_div[n] += cycles;
        while (tm_div[n] >= period) {
            tm_div[n] -= period;
            if ((control >> n & 1) && ++tm_count[n] == tm_target[n]) {
                tm_count[n] = 0;
                tm_out[n] = (tm_out[n] + 1) & 15;
            }
        }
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
    case 0xda: t = fetch(); wr(dp(t), a); wr(dp(t + 1), y); break;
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

/* ---------------------------------------------------------------- interface */
void apu_reset(void)
{
    memset(apu_ram, 0, sizeof apu_ram);
    memset(in, 0, sizeof in);
    memset(dsp, 0, sizeof dsp);
    memset(tm_target, 0, sizeof tm_target);
    memset(tm_count, 0, sizeof tm_count);
    memset(tm_out, 0, sizeof tm_out);
    memset(tm_div, 0, sizeof tm_div);
    control = 0x80;
    now = 0;
    halted = 0;
    boot_start();
}

void apu_run(u64 master_cycles)
{
    u64 until = master_cycles * SPC_HZ / CPU_HZ;
    while (now < until) {
        int t;
        if (!boot.on && pc == 0xffc0 && (control & 0x80)) boot_start();
        t = boot.on ? boot_step() : halted ? 16 : step();
        now += (u64)t;
        timers((u32)t);
    }
}

u32 apu_read(u32 port) { return out[port]; }
void apu_write(u32 port, u32 v) { in[port] = (u8)v; }
