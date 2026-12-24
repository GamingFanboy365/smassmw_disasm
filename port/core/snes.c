/* Memory map, DMA, timers and interrupts: what the games see of the console.
 *
 * Time: a scanline is 1364 master cycles, 40 of which the CPU loses to memory
 * refresh.  cpu.cyc counts only cycles the CPU (or DMA) uses, so a line is
 * LINE = 1324 of them.  Events happen at line starts and at the H/V timer. */
#include <stdio.h>
#include <string.h>
#include "snes.h"
#include "gen.h"

#define LINE 1324
#define VBLANK_LINE (ppu.reg[0x33] & 4 ? 240 : 225)
#define RENDER_DOT 128
#define HPOS(dot) ((dot) * 4 * LINE / 1364)

u8 wram[0x20000], sram[0x2000];
Cpu cpu;

const u8 *cart_rom;
static u32 rom_size;
static int is_pal, line_drawn, odd_field, lines, line, frame_done;
static u64 line_start;
static char error[1024];

/* The last byte on the data bus: what a read from an address with nothing behind
 * it returns.  Set by hardware reads and by long pointers (their bank byte). */
u8 open_bus;

static struct {
    u8 nmitimen, wrio;
    u8 nmi_flag, irq_flag, nmi_pending, irq_done;
    u8 hdmaen, wrmpya;
    u16 htime, vtime, dividend, quotient, product, pad_now[2], pad[2], shift[2];
    u8 strobe;
    u32 wmadd;
} io;

static struct Dma {
    u8 ctrl, bbus, abank, ibank, lines, unused;
    u16 aaddr, size, table;
    u8 active, transfer;
} dma[8];

/* ---------------------------------------------------------------- entries */
#define TRAIL 12                     /* entries remembered for the error message */
static const Entry *trail[TRAIL];
static unsigned trail_end;
/* Index into entries[] + 1, by address. */
#ifdef PORT_GBA                      /* in ROM, made by tools/port/gba.py */
extern const u16 port_entry_map[64][0x8000];
static const Entry *find_entry(u32 pc)
{
    unsigned n = (pc >> 16) < 64 && (pc & 0x8000) ? port_entry_map[pc >> 16][pc & 0x7fff] : 0;
    return n ? &entries[n - 1] : NULL;
}
#else
static u16 *entry_map[256];
static const Entry *find_entry(u32 pc)
{
    const u16 *b = entry_map[pc >> 16];
    unsigned n = b ? b[pc & 0xffff] : 0;
    return n ? &entries[n - 1] : NULL;
}
#endif

/* An instruction that should only ever run at one width met the other. */
void bad_width(Cpu *c, u32 pc)
{
    c->pc = pc;
    snprintf(error, sizeof error, "$%06X: unexpected register widths %u", pc, c->mx);
}

void bad_entry(Cpu *c)
{
    snprintf(error, sizeof error, "$%06X: bad entry", c->pc);
}

/* ---------------------------------------------------------------- CPU ports */
/* cyc * 1364 / LINE, which is cyc + cyc * 10 / 331, kept up step by step: a 64-bit
 * division takes long on small machines. */
static struct { u64 cyc, extra; u32 rest; } mc;
static u64 master(void)
{
    u64 d = cpu.cyc - mc.cyc;
    if (d >> 28) {
        mc.extra = cpu.cyc * 10 / 331;
        mc.rest = (u32)(cpu.cyc * 10 % 331);
    } else {
        u32 n = mc.rest + (u32)d * 10;
        mc.extra += n / 331;
        mc.rest = n % 331;
    }
    mc.cyc = cpu.cyc;
    return cpu.cyc + mc.extra;
}

/* A line is drawn some way into it, so that what the games write in the
 * horizontal blank (and shortly after) counts for it, or just before the first
 * register write after that point. */
#define RENDER_AT HPOS(RENDER_DOT)

static void render_due(void)
{
    if (!line_drawn && cpu.cyc - line_start >= RENDER_AT) {
        line_drawn = 1;
        if (line > 0 && line < VBLANK_LINE) ppu_render_line(line);
    }
}

static u32 bbus_read(u32 r)
{
    if (r == 0x37) {
        ppu_latch_counters((u32)((cpu.cyc - line_start) * 1364 / LINE / 4), (u32)line);
        return open_bus;
    }
    if (r < 0x40) {
        u32 v = ppu_read(r, is_pal);
        return v > 255 ? open_bus : v;
    }
    if (r < 0x80) { apu_run(master()); return apu_read(r & 3); }
    if (r == 0x80) {
        u32 v = wram[io.wmadd];
        io.wmadd = (io.wmadd + 1) & 0x1ffff;
        return v;
    }
    return open_bus;
}

static void bbus_write(u32 r, u32 v)
{
    if (r < 0x40) { render_due(); ppu_write(r, v); }
    else if (r < 0x80) { apu_run(master()); apu_write(r & 3, v); }
    else if (r == 0x80) { wram[io.wmadd] = (u8)v; io.wmadd = (io.wmadd + 1) & 0x1ffff; }
    else if (r == 0x81) io.wmadd = (io.wmadd & 0x1ff00) | v;
    else if (r == 0x82) io.wmadd = (io.wmadd & 0x100ff) | v << 8;
    else if (r == 0x83) io.wmadd = (io.wmadd & 0x0ffff) | (v & 1) << 16;
}

static const u8 dma_offset[8][4] = {
    {0, 0, 0, 0}, {0, 1, 0, 1}, {0, 0, 0, 0}, {0, 0, 1, 1},
    {0, 1, 2, 3}, {0, 1, 0, 1}, {0, 0, 0, 0}, {0, 0, 1, 1}};
static const u8 dma_bytes[8] = {1, 2, 2, 4, 4, 4, 2, 4};

static void run_dma(u32 mask)
{
    cpu.cyc += 16;
    for (int n = 0; n < 8; n++) {
        if (!(mask >> n & 1)) continue;
        struct Dma *d = &dma[n];
        u32 left = d->size ? d->size : 0x10000, k = 0;
        int step = d->ctrl & 8 ? 0 : d->ctrl & 0x10 ? -1 : 1;
        cpu.cyc += 8;
        while (left--) {
            u32 a = d->abank << 16 | d->aaddr, b = (d->bbus + dma_offset[d->ctrl & 7][k++ & 3]) & 255;
            cpu.cyc += 8;
            if (d->ctrl & 0x80) mem_write(a, bbus_read(b));
            else bbus_write(b, mem_read(a));
            d->aaddr = (u16)(d->aaddr + step);
        }
        d->size = 0;
    }
    cpu.next = 0;
}

static void hdma_load(struct Dma *d)
{
    d->lines = (u8)mem_read(d->abank << 16 | d->table++);
    cpu.cyc += 8;
    if (d->ctrl & 0x40) {
        d->size = (u16)mem_read(d->abank << 16 | d->table++);
        d->size |= (u16)(mem_read(d->abank << 16 | d->table++) << 8);
        cpu.cyc += 16;
    }
    d->active = d->lines != 0;
    d->transfer = 1;
}

static void hdma_start(void)
{
    if (io.hdmaen) cpu.cyc += 18;
    for (int n = 0; n < 8; n++) {
        dma[n].active = 0;
        if (io.hdmaen >> n & 1) { dma[n].table = dma[n].aaddr; hdma_load(&dma[n]); }
    }
}

static void hdma_line(void)
{
    int any = 0;
    for (int n = 0; n < 8; n++) any |= (io.hdmaen >> n & 1) && dma[n].active;
    if (!any) return;
    cpu.cyc += 18;
    for (int n = 0; n < 8; n++) {
        struct Dma *d = &dma[n];
        if (!(io.hdmaen >> n & 1) || !d->active) continue;
        if (d->transfer)
            for (u32 k = 0; k < dma_bytes[d->ctrl & 7]; k++) {
                u32 a = d->ctrl & 0x40 ? (u32)(d->ibank << 16 | d->size++) : (u32)(d->abank << 16 | d->table++);
                bbus_write((d->bbus + dma_offset[d->ctrl & 7][k]) & 255, mem_read(a));
                cpu.cyc += 8;
            }
        d->lines--;
        d->transfer = d->lines >> 7;
        cpu.cyc += 8;
        if (!(d->lines & 0x7f)) hdma_load(d);
    }
}

static u32 cpu_read(u32 a)
{
    u32 v;
    int n;
    switch (a) {
    case 0x4016: case 0x4017:
        n = a & 1;
        v = io.shift[n] >> 15;
        io.shift[n] = (u16)(io.shift[n] << 1 | 1);
        return v;
    case 0x4210: v = io.nmi_flag << 7 | 2; io.nmi_flag = 0; return v;
    case 0x4211: v = io.irq_flag << 7; io.irq_flag = 0; return v;
    case 0x4212: {
        int vb = VBLANK_LINE;
        u64 h = cpu.cyc - line_start;
        v = (line >= vb) << 7 | (h < (u64)HPOS(1) || h >= (u64)HPOS(274)) << 6;
        return v | ((io.nmitimen & 1) && line >= vb && line < vb + 3);
    }
    case 0x4214: return io.quotient & 255;
    case 0x4215: return io.quotient >> 8;
    case 0x4216: return io.product & 255;
    case 0x4217: return io.product >> 8;
    case 0x4218: case 0x4219: case 0x421a: case 0x421b:
        return io.pad[a >> 1 & 1] >> (a & 1) * 8 & 255;
    case 0x421c: case 0x421d: case 0x421e: case 0x421f: return 0;
    }
    if (a >= 0x4300 && a < 0x4380) {
        struct Dma *d = &dma[a >> 4 & 7];
        switch (a & 15) {
        case 0: return d->ctrl;
        case 1: return d->bbus;
        case 2: return d->aaddr & 255;
        case 3: return d->aaddr >> 8;
        case 4: return d->abank;
        case 5: return d->size & 255;
        case 6: return d->size >> 8;
        case 7: return d->ibank;
        case 8: return d->table & 255;
        case 9: return d->table >> 8;
        case 10: return d->lines;
        case 11: case 15: return d->unused;
        }
    }
    return open_bus;
}

static void cpu_write(u32 a, u32 v)
{
    if (a >= 0x4300 && a < 0x4380) {
        struct Dma *d = &dma[a >> 4 & 7];
        switch (a & 15) {
        case 0: d->ctrl = (u8)v; break;
        case 1: d->bbus = (u8)v; break;
        case 2: d->aaddr = (u16)((d->aaddr & 0xff00) | v); break;
        case 3: d->aaddr = (u16)((d->aaddr & 0xff) | v << 8); break;
        case 4: d->abank = (u8)v; break;
        case 5: d->size = (u16)((d->size & 0xff00) | v); break;
        case 6: d->size = (u16)((d->size & 0xff) | v << 8); break;
        case 7: d->ibank = (u8)v; break;
        case 8: d->table = (u16)((d->table & 0xff00) | v); break;
        case 9: d->table = (u16)((d->table & 0xff) | v << 8); break;
        case 10: d->lines = (u8)v; break;
        case 11: case 15: d->unused = (u8)v; break;
        }
        return;
    }
    switch (a) {
    case 0x4016:
        if (io.strobe && !(v & 1)) { io.shift[0] = io.pad_now[0]; io.shift[1] = io.pad_now[1]; }
        io.strobe = v & 1;
        break;
    case 0x4200:
        if ((v & 0x80) && !(io.nmitimen & 0x80) && io.nmi_flag) io.nmi_pending = 1;
        io.nmitimen = (u8)v;
        if (!(v & 0x30)) io.irq_flag = 0;
        cpu.next = 0;
        break;
    case 0x4201: io.wrio = (u8)v; break;
    case 0x4202: io.wrmpya = (u8)v; break;
    case 0x4203: io.product = (u16)(io.wrmpya * v); io.quotient = (u16)v; break;
    case 0x4204: io.dividend = (u16)((io.dividend & 0xff00) | v); break;
    case 0x4205: io.dividend = (u16)((io.dividend & 0xff) | v << 8); break;
    case 0x4206:
        io.quotient = v ? (u16)(io.dividend / v) : 0xffff;
        io.product = v ? (u16)(io.dividend % v) : io.dividend;
        break;
    case 0x4207: io.htime = (u16)((io.htime & 0x100) | v); io.irq_done = 0; cpu.next = 0; break;
    case 0x4208: io.htime = (u16)((io.htime & 0xff) | (v & 1) << 8); io.irq_done = 0; cpu.next = 0; break;
    case 0x4209: io.vtime = (u16)((io.vtime & 0x100) | v); io.irq_done = 0; cpu.next = 0; break;
    case 0x420a: io.vtime = (u16)((io.vtime & 0xff) | (v & 1) << 8); io.irq_done = 0; cpu.next = 0; break;
    case 0x420b: run_dma(v); break;
    case 0x420c: io.hdmaen = (u8)v; break;
    }
}

/* ---------------------------------------------------------------- memory map */
static int calling;                             /* hand-written code has called generated code */
#ifdef PORT_GBA
enum { hand_check = 0 };
#else
int hand_check;
#endif
/* The checker runs the generated form of routines that ask the sound chip through sound_reply(). */
#define ASKS_SOUND(off) (hand_check && (off) >= 0x2140 && (off) < 0x2144)

static void hardware_while_calling(u32 a)
{
    if (!error[0]) snprintf(error, sizeof error, "code called by hand-written code used $%04X", a);
}

u32 mem_read(u32 a)
{
    u32 bank = a >> 16 & 0x7f, off = a & 0xffff, v;
    if ((a >> 17 & 0x7f) == 0x3f) v = wram[a & 0x1ffff];
    else if (off >= 0x8000) {
        u32 p = bank << 15 | (off & 0x7fff);
        if (p >= rom_size) p = 0x200000 | (p & 0x7ffff);
        v = cart_rom[p];
    } else if (bank < 0x40) {
        if (off < 0x2000) v = wram[off];
        else if (calling && !ASKS_SOUND(off)) { hardware_while_calling(off); v = 0; }
        else if (off >= 0x2100 && off < 0x2200) v = bbus_read(off & 255);
        else if (off >= 0x4000 && off < 0x4400) v = cpu_read(off);
        else v = open_bus;
    } else if (bank >= 0x70) v = sram[off & 0x1fff];
    else v = open_bus;
    return open_bus = (u8)v;
}

void mem_write(u32 a, u32 v)
{
    u32 bank = a >> 16 & 0x7f, off = a & 0xffff;
    open_bus = (u8)v;
    if ((a >> 17 & 0x7f) == 0x3f) wram[a & 0x1ffff] = (u8)v;
    else if (off >= 0x8000) return;
    else if (bank < 0x40) {
        if (off < 0x2000) wram[off] = (u8)v;
        else if (calling) hardware_while_calling(off);
        else if (off >= 0x2100 && off < 0x2200) bbus_write(off & 255, v);
        else if (off >= 0x4000 && off < 0x4400) cpu_write(off, v);
    } else if (bank >= 0x70) sram[off & 0x1fff] = (u8)v;
}

/* Returns 1 when an event is due before the move is finished. */
int block_move(Cpu *c, u32 banks, int up)
{
    u32 dst = (banks & 255) << 16, src = (banks >> 8) << 16, mask = c->mx & 1 ? 0xff : 0xffff;
    u32 step = up ? 1 : 0xffffffffu;
    do {
        mem_write(dst | c->Y, mem_read(src | c->X));
        c->X = (c->X + step) & mask;
        c->Y = (c->Y + step) & mask;
        c->A = (c->A - 1) & 0xffff;
        c->cyc += 52;
    } while (c->A != 0xffff && c->cyc < c->next);
    c->DB = dst;
    return c->A != 0xffff;
}

/* ---------------------------------------------------------------- interrupts */
static void push(Cpu *c, u32 v)
{
    wram[c->S & 0x1fff] = (u8)v;
    c->S = (c->S - 1) & 0xffff;
}

static u32 pull(Cpu *c)
{
    c->S = (c->S + 1) & 0xffff;
    return wram[c->S & 0x1fff];
}

static void interrupt(Cpu *c, u32 vector)
{
    push(c, c->pc >> 16);
    push(c, c->pc >> 8 & 255);
    push(c, c->pc & 255);
    push(c, packp(c->N, c->V, c->Z, c->CF, c->I, c->mx));
    c->I = 1;
    c->pc = cart_rom[vector & 0x7fff] | cart_rom[(vector & 0x7fff) + 1] << 8;
    c->cyc += 62;
}

void return_from_interrupt(Cpu *c)
{
    u32 p = pull(c);
    c->N = p >> 7; c->V = p >> 6 & 1; c->mx = p >> 4 & 3; c->I = p >> 2 & 1;
    c->Z = !(p & 2); c->CF = p & 1;
    if (c->mx & 1) { c->X &= 255; c->Y &= 255; }
    u32 lo = pull(c), hi = pull(c);
    c->pc = pull(c) << 16 | hi << 8 | lo;
    c->next = 0;
}

/* ---------------------------------------------------------------- time */
/* NTSC: one line of every other frame is 4 cycles short. */
static u32 line_length(void) { return LINE - (line == 240 && odd_field && !is_pal ? 4 : 0); }

static int irq_time(u64 *t)
{
    int mode = io.nmitimen >> 4 & 3;
    if (!mode || io.irq_done) return 0;
    if ((mode & 2) && line != io.vtime) return 0;
    *t = line_start + (mode & 1 ? HPOS(io.htime) + 14 : 10);
    return 1;
}

static void new_line(void)
{
    if (!line_drawn && line > 0 && line < VBLANK_LINE) ppu_render_line(line);
    line_drawn = 1;                     /* HDMA below is for the next line */
    if (line < VBLANK_LINE) hdma_line();
    line_start += line_length();
    line_drawn = 0;
    io.irq_done = 0;
    if (++line == lines) {
        line = 0;
        odd_field ^= 1;
        io.nmi_flag = 0;
        hdma_start();
    }
    if (line == VBLANK_LINE) {
        frame_done = 1;
        io.nmi_flag = 1;
        if (io.nmitimen & 0x80) io.nmi_pending = 1;
        ppu_vblank();
    }
}

/* SMW_Init builds a routine at $7F8000: LDA #$F0, 128 stores that move every
 * sprite's Y position ($0201, $0205 ... $03FD) off the screen, RTL.  It is
 * also entered at $7F812E, part-way through the stores, with A already set. */
static int run_ram_code(Cpu *c)
{
    u32 off = c->pc - 0x7f8000, first = 0;
    if (off != 0 && off != 0x12e) return 0;
    if (wram[0x18000] != 0xa9 || wram[0x18001] != 0xf0 || wram[0x18182] != 0x6b || !(c->mx & 2)) return 0;
    if (off) first = (off - 2) / 3;
    else {
        c->A = (c->A & 0xff00) | 0xf0;
        c->Z = 0xf0;
        c->N = 1;
        c->cyc += 16;
    }
    for (u32 n = first; n < 128; n++) wram[0x201 + n * 4] = (u8)c->A;
    c->cyc += (128 - first) * 32 + 44;
    u32 lo = pull(c), hi = pull(c);
    c->pc = pull(c) << 16 | (((hi << 8 | lo) + 1) & 0xffff);
    return 1;
}

/* A hand-written routine does its work in one go and then lets the time pass that the original
 * takes.  Interrupts still have to come when they are due, or the parts of the picture they
 * separate would move.  So the time is spent bit by bit, whenever the program is back at
 * the same depth of the stack: what an interrupt does in between comes on top. */
enum { UNFINISHED = 0xffffffff };
static struct { u32 S, cycles; } owed[8];
static unsigned num_owed;
#ifndef PORT_GBA
static u64 called_cycles;
#endif

void spend_time(Cpu *c, u32 cycles)
{
    if (calling || num_owed == 8) { c->cyc += cycles; return; }
    if (num_owed && owed[num_owed - 1].S == UNFINISHED) { owed[num_owed - 1].cycles += cycles; return; }
    owed[num_owed].S = UNFINISHED;              /* until the routine has returned */
    owed[num_owed++].cycles = cycles;
}

#ifndef PORT_GBA
/* Checking the hand-written routines (tools/port/hand.py): each call is made twice from the
 * same state, first by hand and then with the generated code, and what they leave behind is
 * compared.  With 1 the game goes on with the result of the generated code.  With 2 it goes on
 * with the hand-written one, but at the time the original would have taken: that is for
 * comparisons with the emulator, where the exact time decides which line of the picture
 * sees a change. */
struct HandReport {
    u32 calls, wrong, where, frame;      /* where: first different byte (+0x20000: save RAM) */
    u32 regs, wants, gives;              /* registers that ever differed, as bits; values of the byte */
    u64 cycles;                          /* taken by the generated code */
} hand_report[65536];
u32 hand_frame;

static u32 register_bits(const Cpu *a, const Cpu *b)
{
    return ((a->A ^ b->A) & 255 ? 1 : 0) | ((a->A ^ b->A) >> 8 ? 2 : 0) | (a->X != b->X) << 2
        | (a->Y != b->Y) << 3 | (a->CF != b->CF) << 4 | (!a->Z != !b->Z) << 5 | (a->N != b->N) << 6
        | (a->V != b->V) << 7 | (a->D != b->D || a->S != b->S || a->DB != b->DB || a->mx != b->mx || a->I != b->I
                                 || a->pc != b->pc) << 8;
}

#endif

/* When the port is compared with an emulator, a checked routine runs to its end before its time is
 * spent.  One that leaves the work to the generated code says so first, and that then runs as
 * it always does. */
static int asking, left_it;
int only_asked(void)
{
    left_it = 1;
    return asking;
}

/* What stands for a routine when hand-written code calls it. */
static void (*callee(const Entry *e))(Cpu *)
{
    const Routine *r = &routines[e->routine];
#ifndef PORT_GBA
    if (hand_check && r->generated) return r->generated;
#endif
    return r->fn;
}

static void call_code(Cpu *c, u32 routine, u32 bytes)
{
    u32 s = c->S, pc = c->pc;
    u64 began = c->cyc, next = c->next;
    c->S -= bytes;
    for (u32 n = 0; n < bytes; n++) wram[c->S + 1 + n] = (u8)((pc - 1) >> 8 * n);
    c->pc = routine;
    c->next = ~(u64)0;
    calling++;
    while (c->S < s && !error[0]) {
        const Entry *e = find_entry(c->pc);
        if (!e) {
            snprintf(error, sizeof error, "$%06X, called at $%06X, is not a known entry point", c->pc, pc);
            break;
        }
        callee(e)(c);
    }
    calling--;
    if (c->S != s && !error[0])
        snprintf(error, sizeof error, "$%06X, called at $%06X, dropped its caller", routine, pc);
    c->pc = pc;
    c->next = next;
#ifndef PORT_GBA
    called_cycles += c->cyc - began;
#endif
    if (!calling) {
        u32 cycles = (u32)(c->cyc - began);
        c->cyc = began;
        spend_time(c, cycles);
    }
}

void call_near(Cpu *c, u32 routine) { call_code(c, routine, 2); }
void call_far(Cpu *c, u32 routine) { call_code(c, routine, 3); }
u32 sound_reply(u32 port) { apu_run(master()); return apu_read(port & 3); }

#ifndef PORT_GBA
enum { NESTED = 8 };                            /* checks inside checks */
static int check_depth;
static void check_hand(const Routine *r);

/* Goes on with generated code until the routine that began with S = s has returned.  With
 * `check`, the hand-written routines that it calls on the way are checked as well. */
static int run_to_return(u32 s, int check)
{
    for (int n = 0; cpu.S <= s && !error[0]; n++) {
        const Entry *e = find_entry(cpu.pc);
        if (!e || n == 400000) return 0;
        const Routine *r = &routines[e->routine];
        if (r->generated && check && check_depth < NESTED) check_hand(r);
        else (r->generated ? r->generated : r->fn)(&cpu);
    }
    return 1;
}

static void check_hand(const Routine *r)
{
    static u8 buffers[NESTED][2][0x22000];
    u8 *before = buffers[check_depth][0], *after = buffers[check_depth][1];
    struct HandReport *h = &hand_report[r - routines];
    Cpu start = cpu, hand;
    unsigned waiting = num_owed;
    u32 wmadd = io.wmadd;                       /* writes to work RAM through $2180 go on from there */
    memcpy(before, wram, 0x20000); memcpy(before + 0x20000, sram, 0x2000);
    cpu.next = ~(u64)0;
    called_cycles = 0;
    left_it = 0;
    asking = hand_check == 2 && !check_depth;
    r->fn(&cpu);
    if (asking && left_it) {
        asking = 0;
        cpu = start;
        r->generated(&cpu);
        return;
    }
    asking = 0;
    h->cycles -= called_cycles;                 /* nor what it called */
    num_owed = waiting;
    h->cycles += cpu.cyc;                       /* what it handed over to other code does not count */
    run_to_return(start.S, 0);
    h->cycles -= cpu.cyc;
    hand = cpu;
    memcpy(after, wram, 0x20000); memcpy(after + 0x20000, sram, 0x2000);
    memcpy(wram, before, 0x20000); memcpy(sram, before + 0x20000, 0x2000);
    cpu = start;
    io.wmadd = wmadd;
    cpu.next = ~(u64)0;
    check_depth++;
    r->generated(&cpu);
    int returned = run_to_return(start.S, hand_check == 1);
    check_depth--;
    if (error[0]) return;
    if (!returned && cpu.pc == hand.pc && cpu.S == hand.S && !find_entry(cpu.pc)) {
        snprintf(error, sizeof error, "$%06X is not a known entry point (in %s, S=$%04X)", cpu.pc, r->name, cpu.S);
        return;                                 /* both crash in the same way */
    }
    if (!returned || cpu.pc != hand.pc || cpu.S != hand.S) {
        snprintf(error, sizeof error, "%s returned to $%06X with S=$%04X, should be $%06X, $%04X",
                 r->name, hand.pc, hand.S, cpu.pc, cpu.S);
        return;
    }
    h->calls++;
    h->cycles += cpu.cyc - start.cyc;
    if (!check_depth) {
        spend_time(&cpu, (u32)(cpu.cyc - start.cyc));
        if (num_owed > waiting) { owed[waiting].S = cpu.S; cpu.cyc = start.cyc; }
    }
    h->regs |= register_bits(&cpu, &hand);
    cpu.next = check_depth ? ~(u64)0 : 0;
    /* The part of the stack that is free again does not count. */
    for (u32 a = 0; a < 0x22000; a++) {
        if (a == 0x100) a = cpu.S + 1;
        if (!(a & 7) && a < 0x21ff8 && !memcmp(after + a, (a < 0x20000 ? wram + a : sram + a - 0x20000), 8)) { a += 7; continue; }
        u8 v = a < 0x20000 ? wram[a] : sram[a - 0x20000];
        if (after[a] == v) continue;
        if (!h->wrong++) { h->where = a; h->wants = v; h->gives = after[a]; h->frame = hand_frame; }
        break;
    }
    if (hand_check == 2) {
        u64 time = cpu.cyc, next = cpu.next;
        memcpy(wram, after, 0x20000); memcpy(sram, after + 0x20000, 0x2000);
        cpu = hand;
        cpu.cyc = time;
        cpu.next = next;
    }
}
#endif

static void run_entry(const Entry *e, Cpu *c)
{
#ifndef PORT_GBA
    if (hand_check && routines[e->routine].generated) { check_hand(&routines[e->routine]); return; }
#endif
    unsigned n = num_owed;
    routines[e->routine].fn(c);
    if (num_owed > n) owed[n].S = c->S;
}

int snes_frame(u16 joy1, u16 joy2)
{
    Cpu *c = &cpu;
    io.pad_now[0] = joy1;
    io.pad_now[1] = joy2;
    if (line >= VBLANK_LINE && (io.nmitimen & 1)) {
        io.pad[0] = joy1;
        io.pad[1] = joy2;
        io.shift[0] = io.shift[1] = 0xffff;     /* the automatic read used up the bits */
    }
    frame_done = 0;
    while (!error[0]) {
        if (c->cyc >= c->next) {
            u64 t;
            if (irq_time(&t) && c->cyc >= t) { io.irq_done = 1; io.irq_flag = 1; }
            if (c->cyc >= line_start + line_length()) { new_line(); continue; }
            /* After a DMA longer than a frame, several vertical blanks count as one. */
            if (frame_done) { c->next = 0; apu_run(master()); return 0; }
            if (io.nmi_pending) { io.nmi_pending = 0; interrupt(c, 0xffea); }
            else if (io.irq_flag && !c->I) interrupt(c, 0xffee);
            c->next = line_start + line_length();
            if (irq_time(&t) && t < c->next) c->next = t;
        }
        while (num_owed && owed[num_owed - 1].S < c->S) num_owed--;     /* the stack was cut off */
        if (num_owed && owed[num_owed - 1].S == c->S) {
            if (c->cyc >= c->next) continue;
            u32 t = owed[num_owed - 1].cycles;
            if (c->next - c->cyc < t) t = (u32)(c->next - c->cyc);
            c->cyc += t;
            if (!(owed[num_owed - 1].cycles -= t)) num_owed--;
            continue;
        }
        const Entry *e = find_entry(c->pc);
        if (!e) {
            if (run_ram_code(c)) continue;
            snprintf(error, sizeof error, "$%06X is not a known entry point (line %d, S=$%04X)",
                     c->pc, line, c->S);
            break;
        }
        if ((e->mx ^ c->mx) & e->need) {
            snprintf(error, sizeof error, "$%06X (%s): register widths %u, expected %u",
                     c->pc, routines[e->routine].name, c->mx, e->mx);
            break;
        }
        trail[trail_end++ % TRAIL] = e;
        if (e->idle && c->cyc < c->next) {
            /* One turn of the wait loop, then straight to the next event. */
            u64 until = c->next;
            c->next = 1;
            routines[e->routine].fn(c);
            if (c->next) {
                c->next = until;
                if (c->pc == e->pc && c->cyc < until)
                    c->cyc += ((u32)(until - c->cyc) + e->idle - 1) / e->idle * e->idle;
            }
        } else
            run_entry(e, c);
        if (error[0]) break;
    }
    /* Name the way here, newest first. */
    for (unsigned n = 1; n <= TRAIL && n <= trail_end; n++) {
        const Entry *e = trail[(trail_end - n) % TRAIL];
        size_t used = strlen(error);
        snprintf(error + used, sizeof error - used, "\n  after $%06X %s", e->pc, routines[e->routine].name);
    }
    return -1;
}

const char *snes_error(void) { return error; }

void snes_reset(void)
{
    memset(&cpu, 0, sizeof cpu);
    memset(&io, 0, sizeof io);
    memset(&mc, 0, sizeof mc);
    num_owed = 0;
    open_bus = 0;
    memset(dma, 0xff, sizeof dma);
    ppu_reset();
    for (int n = 0; n < 8; n++) dma[n].active = 0;
    cpu.S = 0x1ff;
    cpu.I = 1;
    cpu.Z = 1;
    cpu.mx = 3;
    cpu.pc = cart_rom[0x7ffc] | cart_rom[0x7ffd] << 8;
    line = odd_field = line_drawn = 0;
    line_start = 0;
    lines = is_pal ? 312 : 262;
    error[0] = 0;
    trail_end = 0;
    apu_reset();
}

int snes_init(const u8 *image, u32 size, int pal)
{
    if (size != 0x280000) return -1;
    cart_rom = image;
    rom_size = size;
    is_pal = apu_pal = pal;
#ifndef PORT_GBA
    static u16 maps[64][0x10000];
    int used = 0;
    memset(entry_map, 0, sizeof entry_map);
    for (unsigned n = 0; n < num_entries; n++) {
        u32 bank = entries[n].pc >> 16;
        if (!entry_map[bank]) entry_map[bank] = maps[used++];
        entry_map[bank][entries[n].pc & 0xffff] = (u16)(n + 1);
    }
#endif
    memset(wram, 0x55, sizeof wram);
    snes_reset();
    return 0;
}
