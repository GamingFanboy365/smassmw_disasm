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

static const u8 *rom;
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
static u16 *entry_map[256];          /* by bank, index into entries[] + 1 */

static const Entry *find_entry(u32 pc)
{
    const u16 *b = entry_map[pc >> 16];
    unsigned n = b ? b[pc & 0xffff] : 0;
    return n ? &entries[n - 1] : NULL;
}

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
static u64 master(void) { return cpu.cyc * 1364 / LINE; }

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
u32 mem_read(u32 a)
{
    u32 bank = a >> 16 & 0x7f, off = a & 0xffff, v;
    if ((a >> 17 & 0x7f) == 0x3f) v = wram[a & 0x1ffff];
    else if (off >= 0x8000) {
        u32 p = bank << 15 | (off & 0x7fff);
        if (p >= rom_size) p = 0x200000 | (p & 0x7ffff);
        v = rom[p];
    } else if (bank < 0x40) {
        if (off < 0x2000) v = wram[off];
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
    c->pc = rom[vector & 0x7fff] | rom[(vector & 0x7fff) + 1] << 8;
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
        routines[e->routine].fn(c);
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
    open_bus = 0;
    memset(dma, 0xff, sizeof dma);
    ppu_reset();
    for (int n = 0; n < 8; n++) dma[n].active = 0;
    cpu.S = 0x1ff;
    cpu.I = 1;
    cpu.Z = 1;
    cpu.mx = 3;
    cpu.pc = rom[0x7ffc] | rom[0x7ffd] << 8;
    line = odd_field = line_drawn = 0;
    line_start = 0;
    lines = is_pal ? 312 : 262;
    error[0] = 0;
    trail_end = 0;
    apu_reset();
}

int snes_init(const u8 *image, u32 size, int pal)
{
    static u16 maps[64][0x10000];
    int used = 0;
    if (size != 0x280000) return -1;
    rom = image;
    rom_size = size;
    is_pal = apu_pal = pal;
    memset(entry_map, 0, sizeof entry_map);
    for (unsigned n = 0; n < num_entries; n++) {
        u32 bank = entries[n].pc >> 16;
        if (!entry_map[bank]) entry_map[bank] = maps[used++];
        entry_map[bank][entries[n].pc & 0xffff] = (u16)(n + 1);
    }
    memset(wram, 0x55, sizeof wram);
    snes_reset();
    return 0;
}
