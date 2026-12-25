/* Memory map, DMA, timers and interrupts: what the games see of the console.
 *
 * Time: a scanline is 1364 master cycles, 40 of which the CPU loses to memory
 * refresh.  cpu.cyc counts only cycles the CPU (or DMA) uses, so a line is
 * LINE = 1324 of them.  Events happen at line starts and at the H/V timer.
 *
 * On the GBA this file runs as 32-bit code from the fast memory, except for what is marked COLD. */
#include <stdio.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include "snes.h"
#include "gen.h"

#define LINE 1324
#define VBLANK_LINE (ppu.reg[0x33] & 4 ? 240 : 225)
#define RENDER_DOT 128
#define HPOS(dot) ((Time)(dot) * 4 * LINE / 1364)

#ifdef PORT_GBA                      /* places in port/gba/gba.ld */
#define PLACE(name) __attribute__((section(name)))
#else
#define PLACE(name)
#endif
u8 wram[0x20000] PLACE(".bss.wram"), sram[0x2000] PLACE(".bss.sram");
u32 sram_new[4];
Cpu cpu;

const u8 *cart_rom;
static u32 rom_size;
static int is_pal, odd_field, lines, line, frame_done;
static int short_line;              /* one line of every other NTSC frame is 4 cycles short */
static int lines_drawn;             /* the last line of this frame that has been drawn */
static int plain_until;             /* the lines from here up to this one begin without an event */
static Time line_start;

#ifdef PORT_GBA
#define COLD __attribute__((noinline)) PLACE(".cold")
#define THUMB COLD __attribute__((target("thumb")))      /* faster from the cartridge, whose bus has 16 bits */
#define SMALL __attribute__((noinline, target("thumb"))) /* in fast memory, but half the size */
/* The C library's snprintf() takes 2 KB of the fast memory.  This one knows %s, %u, %d and
 * hexadecimal numbers with leading zeros (%06X); all numbers have 32 bits. */
COLD static int print(char *to, size_t size, const char *f, ...)
{
    size_t n = 0;
    __builtin_va_list ap;
    __builtin_va_start(ap, f);
    for (; *f; f++) {
        char number[12], *d = number + sizeof number;
        const char *text = d;
        *--d = 0;
        if (*f != '%') { *--d = *f; text = d; }
        else {
            u32 width = 0, base;
            while (*++f >= '0' && *f <= '9') width = width * 10 + (u32)(*f - '0');
            if (*f == 's') text = __builtin_va_arg(ap, const char *);
            else {
                u32 v = __builtin_va_arg(ap, u32);
                base = *f == 'X' ? 16 : 10;
                do { *--d = "0123456789ABCDEF"[v % base]; v /= base; } while (v || number + sizeof number - 1 - d < (int)width);
                text = d;
            }
        }
        for (; *text && n + 1 < size; text++) to[n++] = *text;
    }
    __builtin_va_end(ap);
    if (size) to[n] = 0;
    return (int)n;
}
#define snprintf print
#else
#define COLD
#define THUMB
#define SMALL
#endif
#ifdef PORT_GBA
static char error[512] PLACE(".ewram");     /* its large memory is nearly full, and the tools read 255 characters */
#else
static char error[1024];
#endif
static int failed;
/* Stops the main loop; what follows is the message, as for printf(). */
#define fail(...) (failed = 1, (void)snprintf(error, sizeof error, __VA_ARGS__))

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
    u8 transfer, bit;               /* bit: 1 << number of the channel */
} dma[8];

/* ---------------------------------------------------------------- entries */
#define TRAIL 12                     /* entries remembered for the error message */
static const Entry *trail[TRAIL];
static unsigned trail_at;            /* the next one's place */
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
COLD void bad_width(Cpu *c, u32 pc)
{
    c->pc = pc;
    fail("$%06X: unexpected register widths %u", pc, c->mx);
}

COLD void bad_entry(Cpu *c)
{
    fail("$%06X: bad entry", c->pc);
}

/* ---------------------------------------------------------------- CPU ports */
#ifdef PORT_GBA                      /* nothing there needs the time */
#define run_sound() ((void)0)
#else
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
#define run_sound() apu_run(master())
#endif

/* A line is drawn some way into it, so that what the games write in the
 * horizontal blank (and shortly after) counts for it.  This is put off until a register is
 * written, or the last line is over: until then the lines look the same whenever they are drawn. */
#define RENDER_AT HPOS(RENDER_DOT)

#ifndef PORT_GBA
static void ppu_render_lines(int first, int last)
{
    for (; first <= last; first++) ppu_render_line(first);
}
#endif

static __attribute__((noinline)) void draw_until(int last)
{
    if (last <= lines_drawn) return;
    int first = lines_drawn + 1, end = VBLANK_LINE - 1;
    lines_drawn = last;
    if (last > end) last = end;
    if (first <= last) ppu_render_lines(first, last);
}

static inline void render_due(void)
{
    if (line > lines_drawn) draw_until(cpu.cyc - line_start >= RENDER_AT ? line : line - 1);
}

/* Registers that only keep their value: writing the same again changes nothing. */
#define KEEPS_VALUE(r) ((r) < 0x40 && ((r) < 32 ? 0x04001fe3u : 0x000ffff8u) >> ((r) & 31) & 1)

#ifdef PORT_GBA
static u32 sound_answer(u32 port) { return apu_read(port); }
#else
/* The checker of hand-written routines (below) runs each call twice.  What the sound program answers the first time, it
 * answers the second time too, although it has gone on in between. */
static struct Answers { u8 value[4][16], n[4], at[4]; } *first_time, *second_time;
static u32 sound_answer(u32 port)
{
    struct Answers *a = second_time;
    run_sound();
    u32 v = a && a->at[port] < a->n[port] ? a->value[port][a->at[port]++] : apu_read(port);
    if ((a = first_time) && a->n[port] < 16) a->value[port][a->n[port]++] = (u8)v;
    return v;
}
#endif

THUMB static u32 bbus_read(u32 r)
{
    if (r == 0x37) {
        ppu_latch_counters((u32)((cpu.cyc - line_start) * 1364 / LINE / 4), (u32)line);
        return open_bus;
    }
    if (r < 0x40) {
        u32 v = ppu_read(r, is_pal);
        return v > 255 ? open_bus : v;
    }
    if (r < 0x80) return sound_answer(r & 3);
    if (r == 0x80) {
        u32 v = wram[io.wmadd];
        io.wmadd = (io.wmadd + 1) & 0x1ffff;
        return v;
    }
    return open_bus;
}

#ifndef PORT_GBA
/* The checker of hand-written routines (below) compares what is written to the picture's memory by a sum of it. */
struct Sum { u32 bytes, sum; };
static struct Sum picture_sum;
static int summing;                             /* 1: writes count, 2: and are not done */
static void sum_up(u32 v) { picture_sum.bytes++; picture_sum.sum = picture_sum.sum * 0x01000193 + v + 1; }
#endif

static void bbus_write(u32 r, u32 v)
{
#ifndef PORT_GBA
    if (summing && (r & ~1u) == 0x18) sum_up(v);
#endif
    if (r < 0x40) {
        if (r == 0x33) plain_until = 0;         /* may move the vertical blank */
        render_due();
        ppu_write(r, v);
    } else if (r < 0x80) { run_sound(); apu_write(r & 3, v); }
    else if (r == 0x80) { wram[io.wmadd] = (u8)v; io.wmadd = (io.wmadd + 1) & 0x1ffff; }
    else if (r == 0x81) io.wmadd = (io.wmadd & 0x1ff00) | v;
    else if (r == 0x82) io.wmadd = (io.wmadd & 0x100ff) | v << 8;
    else if (r == 0x83) io.wmadd = (io.wmadd & 0x0ffff) | (v & 1) << 16;
}

static const u8 dma_offset[8][4] = {
    {0, 0, 0, 0}, {0, 1, 0, 1}, {0, 0, 0, 0}, {0, 0, 1, 1},
    {0, 1, 2, 3}, {0, 1, 0, 1}, {0, 0, 0, 0}, {0, 0, 1, 1}};
static const u8 dma_bytes[8] = {1, 2, 2, 4, 4, 4, 2, 4};

/* `bytes` bytes from this address on, if they are plain memory without a gap in between; else NULL. */
static u8 *work_ram_at(u32 a, u32 bytes)
{
    u32 off = a & 0xffff;
    if (off + bytes > 0x10000) return NULL;
    if ((a >> 17 & 0x7f) == 0x3f) return wram + (a & 0x1ffff);
    return !(a & 0x400000) && off + bytes <= 0x2000 ? wram + off : NULL;
}

static const u8 *memory_at(u32 a, u32 bytes)
{
    u32 off = a & 0xffff, p = (a >> 1 & 0x3f8000) | (a & 0x7fff);
    if (off < 0x8000 || (a >> 17 & 0x7f) == 0x3f) return work_ram_at(a, bytes);
    return off + bytes <= 0x10000 && p + bytes <= rom_size ? cart_rom + p : NULL;
}

#ifdef PORT_GBA
/* Whole transfers at once, where nothing can happen in between.  Returns 0 if this is not one of them. */
typedef struct { u32 w[8]; } Block;

static void copy(u8 *to, const u8 *from, u32 n)
{
    if (!(((u32)to | (u32)from) & 3))
        for (; n >= sizeof(Block); n -= sizeof(Block), to += sizeof(Block), from += sizeof(Block))
            *(Block *)to = *(const Block *)from;
    while (n--) *to++ = *from++;
}

static void fill(u8 *to, u32 v, u32 n)
{
    v *= 0x01010101;
    for (; n && (u32)to & 3; n--) *to++ = (u8)v;
    const Block b = {{v, v, v, v, v, v, v, v}};
    for (; n >= sizeof b; n -= sizeof b, to += sizeof b) *(Block *)to = b;
    while (n--) *to++ = (u8)v;
}

/* Which of the fast copies does it, if any; the copies themselves are in the fast memory. */
COLD static int dma_at_once(const struct Dma *d, u32 n)
{
    u32 a = d->abank << 16 | d->aaddr, mode = d->ctrl & 7, r = d->bbus;
    int fixed = d->ctrl & 8, single = mode == 0 || mode == 2;
    if (d->ctrl & 0x80) {
        /* Reading the result of the PPU's multiplication: the games clear work RAM that way. */
        u8 *to = work_ram_at(a, n);
        if (r < 0x34 || r > 0x36 || !single || fixed || d->ctrl & 0x10 || !to) return 0;
        fill(to, open_bus = (u8)bbus_read(r), n);
        return 1;
    }
    if (d->ctrl & 0x10 && !fixed) return 0;
    const u8 *from = memory_at(a, fixed ? 1 : n);
    if (!from) return 0;
    if (r == 0x80) {
        if (!single || io.wmadd + n > 0x20000 || (a & 0xffff) < 0x8000 || (a >> 17 & 0x7f) == 0x3f) return 0;
        if (fixed) fill(wram + io.wmadd, *from, n); else copy(wram + io.wmadd, from, n);
        io.wmadd = (io.wmadd + n) & 0x1ffff;
    } else if (r < 0x34) {
        if (r != 0x18 && !(single && (r == 0x04 || r == 0x19 || r == 0x22)) && !(r == 0x19 && fixed && mode == 1)) return 0;
        if (mode > 2) return 0;
        /* A line that falls due half-way through has to see only the first part. */
        render_due();
        if (line > lines_drawn && line < VBLANK_LINE && !(ppu.reg[0] & 0x80)
            && cpu.cyc + n * 8 - line_start >= RENDER_AT) return 0;
        if (r == 0x04 && single && !fixed) ppu_dma_oam(from, n);
        else if (r == 0x22 && single && !fixed) ppu_dma_cgram(from, n);
        else if (r == 0x18 && mode == 1 && ppu.reg[0x15] == 0x80 && !(n & 1)) {
            if (!fixed) ppu_dma_vram(from, n);
            else {
                u32 same[16], left = n, k;
                fill((u8 *)same, *from, sizeof same);
                for (; left; left -= k) {
                    k = left < sizeof same ? left : sizeof same;
                    ppu_dma_vram((const u8 *)same, k);
                }
            }
        } else if (ppu_dma_vram_run && fixed && mode == 1 && (r == 0x18 || r == 0x19) && ppu_dma_vram_run(r, *from, n))
            ;
        else if (ppu_dma_vram_down && r == 0x18 && mode == 1 && ppu.reg[0x15] == 0x81 && !(n & 1) && !fixed)
            ppu_dma_vram_down(from, n);
        else if (ppu_dma_vram_half && single && ((r == 0x18 && ppu.reg[0x15] == 0) || (r == 0x19 && ppu.reg[0x15] == 0x80)))
            ppu_dma_vram_half(r == 0x19, from, !fixed, n);
        else {
            const u8 *order = dma_offset[mode];
            int by = !fixed;
            for (u32 k = 0; k < n; k++, from += by) ppu_write(r + order[k & 3], *from);
            from -= by * (int)n;
        }
    } else return 0;
    open_bus = from[fixed ? 0 : n - 1];
    return 1;
}
#else
static int dma_at_once(const struct Dma *d, u32 n) { (void)d; (void)n; return 0; }
#endif

SMALL static void run_dma(u32 mask)
{
    cpu.cyc += 16;
    for (int n = 0; n < 8; n++) {
        if (!(mask >> n & 1)) continue;
        struct Dma *d = &dma[n];
        u32 left = d->size ? d->size : 0x10000, k = 0;
        int step = d->ctrl & 8 ? 0 : d->ctrl & 0x10 ? -1 : 1;
        cpu.cyc += 8;
        if (dma_at_once(d, left)) {
            cpu.cyc += left * 8;
            d->aaddr = (u16)(d->aaddr + step * (int)left);
            left = 0;
        }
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

static u8 hdma_active;              /* the channels with lines left, as bits */
static struct Dma *running[9];      /* those of them that are switched on, then NULL */
/* While all of these only count lines, `count_only` more ends of lines cost `count_time` each, and
 * `counted` of them have passed that d->lines does not know of yet. */
static u32 count_only, count_time, counted;

#ifdef PORT_GBA
static int only_colours;            /* all of them write the fixed colour from tables in low work RAM, or the second window
                                     * from the cartridge: hdma_colours() */
/* Beside these, and not in the list: a channel that gives a scroll position to each line.  The picture gets a whole entry of
 * its table at once; then `wave_left` more ends of lines, with that of the entry, only cost `wave_time` each. */
static struct Dma *wave;
static u32 wave_left, wave_time;
static inline u16 *data_of(struct Dma *d) { return d->ctrl & 0x40 ? &d->size : &d->table; }
#else
#define wave ((struct Dma *)0)
#endif

static void hdma_lines_counted(void)
{
    for (struct Dma **p = running; counted && *p; p++) (*p)->lines = (u8)((*p)->lines - counted);
    count_only = counted = 0;
}

static void hdma_settle(void)
{
    hdma_lines_counted();
#ifdef PORT_GBA
    if (wave_left && wave_time > 8) { u16 *at = data_of(wave); *at = (u16)(*at - 2 * wave_left); }
    wave_left = 0;
#endif
}

THUMB static void hdma_list(void)
{
    int k = 0;
#ifdef PORT_GBA
    int simple = 1;
    wave = NULL;
#endif
    for (int n = 0; n < 8; n++) if (io.hdmaen & hdma_active & dma[n].bit) {
#ifdef PORT_GBA
        const struct Dma *d = &dma[n];
        if (!wave && (d->ctrl & 7) == 2 && (d->bbus == 0x0d || d->bbus == 0x0f || d->bbus == 0x11)) { wave = &dma[n]; continue; }
        if (!(d->ctrl == 0x40 && d->bbus == 0x32 && !((d->abank | d->ibank) & 0x7f))
            && !(d->ctrl == 0x41 && d->bbus == 0x28 && d->abank && d->abank < 0x40 && d->ibank == d->abank && d->aaddr >= 0x8000)) simple = 0;
#endif
        running[k++] = &dma[n];
    }
    running[k] = NULL;
#ifdef PORT_GBA
    only_colours = simple && k && k <= 4;
#endif
}

#ifdef PORT_GBA
static struct Step *new_step;               /* see below */
/* No more of the short ways: a register of a running channel is written. */
COLD static void hdma_general(void)
{
    int k = 0;
    hdma_settle();
    only_colours = 0;
    new_step = 0;
    if (!wave) return;
    while (running[k]) k++;
    running[k++] = wave;
    running[k] = NULL;
    wave = NULL;
}
#endif

static void hdma_load(struct Dma *d)
{
    u32 bytes = d->ctrl & 0x40 ? 3 : 1;
    const u8 *from = memory_at(d->abank << 16 | d->table, bytes);
    u8 slow[3];
    if (from) d->table = (u16)(d->table + bytes);
    else {
        for (u32 k = 0; k < bytes; k++) slow[k] = (u8)mem_read(d->abank << 16 | d->table++);
        from = slow;
    }
    d->lines = from[0];
    if (bytes == 3) d->size = (u16)(from[1] | from[2] << 8);
    open_bus = from[bytes - 1];
    cpu.cyc += 8 * bytes;
    d->transfer = 1;
}

#ifdef PORT_GBA
/* The gradient behind most levels of three games: channels that only write the fixed colour, now and then.  It is mostly
 * the same as in the last frame.  So the first time its steps are written down, and later they are only repeated, as long
 * as the tables have not changed. */
enum { STEPS = 80, SPAN = 64 };
static struct {
    struct Step { u16 time, colour, window; u8 count, count_time, on, windows; } step[STEPS];
    struct { u16 table, values; u8 table_bytes, value_bytes; u32 is[SPAN / 2]; } copy[4];
    u32 channels, from, steps;              /* from: the colour before; steps: 0 for no recording */
} gradient PLACE(".ewram");
static const struct Step *next_step;        /* while it is repeated */

/* The words from `at` on in work RAM are the same as these; or make them the same. */
THUMB static int same_span(u32 at, u32 bytes, u32 *is, int store)
{
    const u32 *from = (const u32 *)(const void *)(wram + (at & ~3u)), *end = (const u32 *)(const void *)(wram + at + bytes);
    if (store) while (from < end) *is++ = *from++;
    else while (from < end) if (*is++ != *from++) return 0;
    return 1;
}

/* At the start of a frame.  The channels have already read the first entries of their tables. */
THUMB static void start_colours(void)
{
    u32 channels = 0, from = ppu_colour_after(0), k = 0;
    struct Dma *d;
    if (new_step) gradient.steps = (u32)(new_step - gradient.step);
    new_step = 0;
    next_step = 0;
    if (!only_colours) return;
    for (struct Dma **p = running; *p; p++) channels = channels << 8 | (*p)->bit;
    if (gradient.steps && gradient.channels == channels && gradient.from == from) {
        for (; (d = running[k]); k++)
            if (gradient.copy[k].table != d->aaddr || (d->abank && gradient.copy[k].values != d->abank)
                || (!d->abank && (!same_span(gradient.copy[k].table, gradient.copy[k].table_bytes, gradient.copy[k].is, 0)
                || !same_span(gradient.copy[k].values, gradient.copy[k].value_bytes, gradient.copy[k].is + SPAN / 4, 0)))) break;
        if (!d) { next_step = gradient.step; return; }
    }
    gradient.steps = 0;
    gradient.channels = channels;
    gradient.from = from;
    for (k = 0; (d = running[k]); k++) {
        u32 at = d->aaddr, low = 0xffff, high = 0;
        if (d->abank) {                         /* does not change */
            gradient.copy[k].table = d->aaddr;
            gradient.copy[k].values = d->abank;
            continue;
        }
        for (; at < 0x1ffd && wram[at] && at - d->aaddr < SPAN; at += 3) {
            u32 v = wram[at + 1] | (u32)wram[at + 2] << 8;
            if (v < low) low = v;
            if (v > high) high = v;
        }
        at -= d->aaddr;
        if (d->aaddr >= 0x1ffd - SPAN || at > SPAN - 4 || high - low > SPAN - 4 || high > 0x1fff) return;
        gradient.copy[k].table = d->aaddr;
        gradient.copy[k].values = (u16)low;
        gradient.copy[k].table_bytes = (u8)(at + 1);
        gradient.copy[k].value_bytes = (u8)(high - low + 1);
        same_span(d->aaddr, at + 1, gradient.copy[k].is, 1);
        same_span(low, high - low + 1, gradient.copy[k].is + SPAN / 4, 1);
    }
    new_step = gradient.step;
}

COLD static void second_window(u32 v)
{
    if ((ppu.reg[0x28] | (u32)ppu.reg[0x29] << 8) == v) return;
    draw_until(line);
    ppu_write(0x28, v & 255);
    ppu_write(0x29, v >> 8);
}

/* The end of one line for the wave. */
SMALL static void wave_line(struct Dma *w)
{
    if (!wave_left) {
        u32 num = w->lines > 0x80 ? w->lines & 0x7f : 1;        /* $80: 128 lines, with one value */
        u16 *at = data_of(w);
        const u8 *from;
        if (!w->transfer) {
            wave_left = w->lines & 0x7f;
            wave_time = 8;
        } else {
            draw_until(line);
            if ((from = memory_at((u32)(w->ctrl & 0x40 ? w->ibank : w->abank) << 16 | *at, 2 * num)) && ppu_scroll_lines(w->bbus, from, (u32)line, num)) {
                wave_left = num;
                *at = (u16)(*at + 2 * num);
            } else {
                hdma_general();
                return;
            }
            wave_time = 24;
        }
    }
    cpu.cyc += wave_time;
    wave_left--;
    w->lines--;
    w->transfer = w->lines >> 7;
    if (w->lines & 0x7f) return;
    wave_left = 0;
    hdma_load(w);
    if (!w->lines) { hdma_active &= (u8)~w->bit; wave = NULL; }
}

/* hdma_line() for these channels, a step at a time.  Returns 0 for tables somewhere else. */
THUMB static int work_out_colours(void)
{
    struct Dma *d;
    u32 rest = 0x80, count = 18, time = 0, colours = 0, ended = 0, windows = 0, window = 0;
    for (struct Dma **p = running; (d = *p); p++) if (!d->abank && (d->table > 0x1ffd || d->size > 0x1fff)) { hdma_general(); return 0; }
    for (struct Dma **p = running; (d = *p); p++) {
        u32 left = (d->lines - counted - 1) & 0xff;
        count += 8;
        if (d->transfer) {
            if (d->abank) {
                const u8 *from = memory_at((u32)d->ibank << 16 | d->size, 2);
                if (from) { windows = 1; window = from[0] | (u32)(open_bus = from[1]) << 8; }
                d->size = (u16)(d->size + 2);
                time += 16;
            } else {
                colours = colours << 8 | (open_bus = wram[d->size++]);
                time += 8;
            }
        }
        d->transfer = (u8)(left >> 7);
        if (!(left & 0x7f)) {
            const u8 *from = d->abank ? memory_at((u32)d->abank << 16 | d->table, 3) : wram + d->table;
            d->table = (u16)(d->table + 3);
            left = from[0];
            d->size = (u16)(from[1] | from[2] << 8);
            open_bus = from[2];
            time += 24;
            d->transfer = 1;
            if (!left) { hdma_active &= (u8)~d->bit; ended = 1; }
        }
        d->lines = (u8)left;
        if (d->transfer) rest = 1;
        else if ((left & 0x7f) < rest) rest = left & 0x7f;
    }
    cpu.cyc += count + time;
    u32 colour = ppu_colour_after(colours);
    if (ppu_new_colour(colour, 0)) { draw_until(line); ppu_new_colour(colour, 1); }
    if (windows) second_window(window);
    counted = 0;
    count_only = rest - 1;
    count_time = count;
    if (ended) hdma_list();
    if (new_step) {
        if (new_step == gradient.step + STEPS) new_step = 0;
        else {
            *new_step++ = (struct Step){(u16)(count + time), (u16)colour, (u16)window, (u8)count_only, (u8)count, only_colours != 0, (u8)windows};
            if (!only_colours) { gradient.steps = (u32)(new_step - gradient.step); new_step = 0; }
        }
    }
    return 1;
}

static int hdma_colours(void)
{
    const struct Step *s = next_step;
    if (!s) return work_out_colours();
    cpu.cyc += s->time;
    if (ppu_new_colour(s->colour, 0)) { draw_until(line); ppu_new_colour(s->colour, 1); }
    if (s->windows) second_window(s->window);
    counted = 0;
    count_only = s->count;
    count_time = s->count_time;
    if (s->on) next_step++;
    else { next_step = 0; hdma_active = wave ? wave->bit : 0; hdma_list(); }
    return 1;
}
#endif

static void hdma_start(void)
{
    hdma_settle();
    hdma_active = 0;
    if (io.hdmaen) {
        cpu.cyc += 18;
        for (int n = 0; n < 8; n++) {
            if (!(io.hdmaen >> n & 1)) continue;
            dma[n].table = dma[n].aaddr;
            hdma_load(&dma[n]);
            if (dma[n].lines) hdma_active |= dma[n].bit;
        }
    }
    hdma_list();
#ifdef PORT_GBA
    start_colours();
#endif
}

/* At the end of a line, after it has been drawn: the registers for the next one. */
static void hdma_line(void)
{
    struct Dma *d;
    u32 rest = 0x80, time = 18, ended = 0;
#ifdef PORT_GBA
    if (wave) {
        wave_line(wave);
        if (!running[0]) { cpu.cyc += 18; return; }
    }
#endif
    if (!running[0]) return;
    if (count_only) { count_only--; counted++; cpu.cyc += count_time; return; }
#ifdef PORT_GBA
    if (only_colours && hdma_colours()) return;
#endif
    if (counted) hdma_lines_counted();
    cpu.cyc += 18;
    for (struct Dma **p = running; (d = *p); p++) {
        if (d->transfer) {
            u32 bytes = dma_bytes[d->ctrl & 7], a;
            const u8 *order = dma_offset[d->ctrl & 7], *from;
            if (d->ctrl & 0x40) { a = d->ibank << 16 | d->size; d->size = (u16)(d->size + bytes); }
            else { a = d->abank << 16 | d->table; d->table = (u16)(d->table + bytes); }
            from = memory_at(a, bytes);
            for (u32 k = 0; k < bytes; k++) {
                u32 r = (d->bbus + order[k]) & 255;
                u32 v = from ? open_bus = from[k] : mem_read((a & 0xff0000) | ((a + k) & 0xffff));
                if (r < 0x40) {
                    if (KEEPS_VALUE(r) && ppu.reg[r] == v) continue;
                    draw_until(line);
                }
                bbus_write(r, v);
            }
            cpu.cyc += 8 * bytes;
        }
        u32 lines_left = (u32)(d->lines - 1) & 0xff;
        d->lines = (u8)lines_left;
        d->transfer = lines_left >> 7;
        cpu.cyc += 8;
        time += 8;
        lines_left &= 0x7f;
        if (!lines_left) {
            hdma_load(d);
            if (!d->lines) { hdma_active &= (u8)~d->bit; ended = 1; }
        }
        if (d->transfer) rest = 1;
        else if (lines_left < rest) rest = lines_left;
    }
    count_only = rest - 1;
    count_time = time;
    if (ended) hdma_list();
}

/* How many of the next `most` lines end without a change by HDMA, and the time it takes
 * at the end of each of them. */
static u32 hdma_same(u32 most, u32 *each)
{
    const struct Dma *d;
    u32 time = 18;
    *each = 0;
#ifdef PORT_GBA
    if (wave) {
        if (wave_left < 2) return 0;
        if (wave_left - 1 < most) most = wave_left - 1;
        *each = wave_time;
        if (!running[0]) { *each += 18; return most; }
        time += wave_time;
    }
#endif
    if (!running[0]) return most;
    if (count_only) { *each += count_time; return count_only < most ? count_only : most; }
#ifdef PORT_GBA
    if (only_colours) return 0;
#endif
    if (counted) hdma_lines_counted();
    for (struct Dma **p = running; (d = *p); p++) {
        u32 left = d->lines & 0x7f, k = 0, bytes, r = d->bbus;
        if (d->transfer && !(d->lines & 0x80)) return 0;
        if (left < 2) return 0;                 /* a new entry of the table */
        if (left - 1 < most) most = left - 1;
        time += 8;
        if (!d->transfer) continue;
        bytes = dma_bytes[d->ctrl & 7];
        if (bytes > 2 || !KEEPS_VALUE(r)) return 0;
        time += 8 * bytes;
        const u8 *from = memory_at(d->ctrl & 0x40 ? (u32)(d->ibank << 16 | d->size)
                                                  : (u32)(d->abank << 16 | d->table), bytes * most);
        if (!from) return 0;
        u32 v = ppu.reg[r], w;
        if (bytes == 1) while (k < most && from[k] == v) k++;
        else {
            if ((d->ctrl & 7) != 1 || !KEEPS_VALUE(r + 1)) return 0;
            w = ppu.reg[r + 1];
            if ((uintptr_t)from & 1) while (k < most && from[0] == v && from[1] == w) { k++; from += 2; }
            else {
                const u16 *two = (const u16 *)(const void *)from;
                v |= w << 8;
                w = v | v << 16;
                if (((uintptr_t)two & 2) && *two == v) { two++; k++; }
                if (!((uintptr_t)two & 2)) for (; k + 8 <= most; k += 8, two += 8) {      /* eight lines at once */
                    const u32 *f = (const u32 *)(const void *)two;
                    if (((f[0] ^ w) | (f[1] ^ w) | (f[2] ^ w) | (f[3] ^ w))) break;
                }
                for (; k < most && *two == v; two++) k++;
            }
        }
        most = k;
        if (!most) return 0;
    }
    *each = time;
    return most;
}

/* Passes over that many ends of lines. */
static void hdma_pass(u32 count)
{
    struct Dma *d;
#ifdef PORT_GBA
    if (wave) { wave_left -= count; wave->lines = (u8)(wave->lines - count); }
#endif
    if (count_only) { count_only -= count; counted += count; return; }
    for (struct Dma **p = running; (d = *p); p++) {
        d->lines = (u8)(d->lines - count);
        if (!d->transfer) continue;
        u32 bytes = dma_bytes[d->ctrl & 7];
        u16 *at = d->ctrl & 0x40 ? &d->size : &d->table;
        *at = (u16)(*at + bytes * count);
        open_bus = ppu.reg[d->bbus + bytes - 1];
    }
}

THUMB static __attribute__((noinline)) u32 cpu_read(u32 a)
{
    u32 v;
    int n;
    switch (a) {
    case 0x4016: case 0x4017:
        n = a & 1;
        v = io.shift[n] >> 15;
        io.shift[n] = (u16)(io.shift[n] << 1 | !(n && snes_one_pad));
        return v;
    case 0x4210: v = io.nmi_flag << 7 | 2; io.nmi_flag = 0; return v;
    case 0x4211: v = io.irq_flag << 7; io.irq_flag = 0; return v;
    case 0x4212: {
        int vb = VBLANK_LINE;
        Time h = cpu.cyc - line_start;
        v = (line >= vb) << 7 | (h < HPOS(1) || h >= HPOS(274)) << 6;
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
        case 10: hdma_settle(); return d->lines;
        case 11: case 15: return d->unused;
        }
    }
    return open_bus;
}

SMALL static void cpu_write(u32 a, u32 v)
{
    if (a >= 0x4300 && a < 0x4380) {
        struct Dma *d = &dma[a >> 4 & 7];
#ifdef PORT_GBA
        if (hdma_active & io.hdmaen & d->bit) hdma_general();
#endif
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
        case 10: hdma_settle(); d->lines = (u8)v; break;
        case 11: case 15: d->unused = (u8)v; break;
        }
        return;
    }
    switch (a) {
    case 0x4016:
        if (io.strobe && !(v & 1)) { io.shift[0] = io.pad_now[0]; io.shift[1] = snes_one_pad ? 0 : io.pad_now[1]; }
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
    case 0x420c:
        if (v == io.hdmaen) break;
        hdma_settle();
        io.hdmaen = (u8)v;
        hdma_list();
#ifdef PORT_GBA
        if (line < VBLANK_LINE) new_step = 0;
#endif
        break;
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

/* Hardware whose answer depends on the time; multiplying and dividing doesn't, and nothing is at the other addresses. */
static inline int needs_time(u32 off)
{
    return (off >= 0x2100 && off < 0x2184) || ((off & 0xfc00) == 0x4000 && !(off >= 0x4202 && off < 0x4207) && !(off >= 0x4214 && off < 0x4218));
}

/* A game that stops would be worse than a picture with a mistake: it goes on, and the tests look at this (the last address).
 * Some levels have an enemy that writes to a random address.  Only the checker of the routines stops here. */
u32 used_while_calling;
static u32 cpu_read(u32 a);
static void cpu_write(u32 a, u32 v);
COLD static void write_while_calling(u32 a, u32 v)
{
    used_while_calling = a;
    if (hand_check && !failed) fail("code called by hand-written code used $%04X", a);
    if (a < 0x2200) bbus_write(a & 255, v); else cpu_write(a, v);
}
/* No time passes here, so what waits for a change has to get one. */
COLD static u32 read_while_calling(u32 a)
{
    static u32 other;
    used_while_calling = a;
    if (hand_check && !failed) fail("code called by hand-written code used $%04X", a);
    if (a == 0x4210 || a == 0x4211 || a == 0x4212) return other ^= 0xC1;
    return a < 0x2200 ? bbus_read(a & 255) : cpu_read(a);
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
        else if (calling && needs_time(off) && !ASKS_SOUND(off)) v = read_while_calling(off);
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
        else if (calling && needs_time(off)) write_while_calling(off, v);
        else if (off >= 0x2100 && off < 0x2200) bbus_write(off & 255, v);
        else if (off >= 0x4000 && off < 0x4400) cpu_write(off, v);
    } else if (bank >= 0x70) {
        off &= 0x1fff;
        sram[off] = (u8)v;
        sram_new[off >> 11] |= 1u << (off >> 6 & 31);
    }
}

/* Two bytes, the low one first. */
u32 mem_read16(u32 a)
{
    const u8 *p = memory_at(a, 2);
    if (p) return p[0] | (u32)(open_bus = p[1]) << 8;
    u32 v = mem_read(a);
    return v | mem_read(a + 1) << 8;
}

void mem_write16(u32 a, u32 v)
{
    u8 *p = work_ram_at(a, 2);
    if (p) { p[0] = (u8)v; p[1] = open_bus = (u8)(v >> 8); return; }
    mem_write(a, v & 255);
    mem_write(a + 1, v >> 8 & 255);
}

/* Returns 1 when an event is due before the move is finished. */
THUMB int block_move(Cpu *c, u32 banks, int up)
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

THUMB static void interrupt(Cpu *c, u32 vector)
{
    push(c, c->pc >> 16);
    push(c, c->pc >> 8 & 255);
    push(c, c->pc & 255);
    push(c, packp(c->N, c->V, c->Z, c->CF, c->I, c->mx));
    c->I = 1;
    c->pc = cart_rom[vector & 0x7fff] | cart_rom[(vector & 0x7fff) + 1] << 8;
    c->cyc += 62;
}

THUMB void return_from_interrupt(Cpu *c)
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
/* Time that hand-written routines still have to spend, see spend_time(). */
enum { UNFINISHED = 0xffffffff };
static struct { u32 S, cycles; } owed[8];
static unsigned num_owed;

static inline u32 line_length(void) { return LINE - (line == short_line ? 4 : 0); }

static int irq_time(Time *t)
{
    int mode = io.nmitimen >> 4 & 3;
    if (!mode || io.irq_done) return 0;
    if ((mode & 2) && line != io.vtime) return 0;
    *t = line_start + (mode & 1 ? HPOS(io.htime) + 14 : 10);
    return 1;
}

/* The next line that begins with an event or has one in it.  Until then lines can be passed
 * without a look at anything but HDMA.  Holds until a register that matters is written. */
static int next_event_line(void)
{
    int to = line < VBLANK_LINE ? VBLANK_LINE : lines, mode = io.nmitimen >> 4 & 3;
    if (io.irq_flag || io.nmi_pending || frame_done) return 0;
    if (!mode) return to;
    if (mode == 1 || (line == io.vtime && !io.irq_done)) return 0;
    return line < io.vtime && io.vtime < to ? io.vtime : to;
}

/* The end of a line before plain_until - 1. */
static inline void plain_line(void)
{
    if (line < VBLANK_LINE && (running[0] || wave)) hdma_line();
    line_start += line_length();
    io.irq_done = 0;
    line++;
}

static void new_line(void)
{
    if (line < VBLANK_LINE) { draw_until(line); hdma_line(); }
    line_start += line_length();
    io.irq_done = 0;
    if (++line == lines) {
        line = lines_drawn = 0;
        odd_field ^= 1;
        short_line = odd_field && !is_pal ? 240 : -1;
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

/* n / by, rounded up, for n below 2^20 and by below 2^8.  Mostly by the same number again. */
static u32 turns(u32 n, u32 by)
{
    static u32 last, inverse;
    if (by == 1) return n;
    if (by != last) { last = by; inverse = 0xffffffffu / by + 1; }
    return (u32)((u64)(n + by - 1) * inverse >> 32);
}

/* Lets time pass until the next event, in steps of `turn` cycles, for a loop that waits; or
 * in single cycles, at most `most`.  Called before c->next.  Returns the steps left.
 *
 * On the way it goes over the ends of plain lines.  What HDMA takes there comes on top of the
 * steps.  It is always less than a line, so the number of steps up to an end of a line is the time up to
 * there less what HDMA took before, divided by `turn` and rounded up: one division for
 * the last of these lines is enough. */
static u32 pass_time(Cpu *c, u32 turn, u32 most)
{
    Time end = line_start + line_length();
    u32 n, fill = 0;                            /* cycles up to the last end so far */
    if (c->next == end && line + 1 < plain_until) {
        do {
            /* c->cyc: where it was, and what HDMA took since */
            u32 now = (u32)(end - c->cyc), each = 0, count = (u32)(plain_until - 1 - line);
            if (now > most) break;
            if (line < VBLANK_LINE) count = hdma_same(count, &each);
            if (turn == 1 && count && (count - 1) * LINE > most - now) count = (most - now) / LINE + 1;
            if (line <= short_line && line + (int)count > short_line) count = (u32)(short_line - line);
            if (count) {
                fill = now + (count - 1) * (LINE - each);
                c->cyc += count * each;
                if (each) hdma_pass(count);
                io.irq_done = 0;
                line += (int)count;
                line_start += count * LINE;
            } else {
                fill = now;
                plain_line();
            }
            end = line_start + line_length();
        } while (line + 1 < plain_until);
        c->next = end;
        n = turns(fill, turn);
        c->cyc += n * turn;
        most -= n;
    }
    n = turns((u32)(c->next - c->cyc), turn);
    if (n > most) n = most;
    c->cyc += n * turn;
    return most - n;
}

/* For hand-written interrupts, see port/game/game.h. */
COLD void wait_for_gap(Cpu *c)
{
    enum { LOOK = 40 };                         /* the games notice it a bit later */
    if (c->cyc - line_start < HPOS(274)) c->cyc = line_start + HPOS(274) + LOOK;
}
COLD void next_gap(Cpu *c)
{
    draw_until(line + 1);
    c->cyc = line_start + line_length();
    c->cyc += HPOS(274) + 40;
}

#ifdef PORT_GBA
COLD void next_line(Cpu *c)
{
    c->cyc = line_start + line_length();
    new_line();
    plain_until = 0;
    c->next = 0;
}
#endif

/* A loop that asks $4212 again and again until the line's dots are over, `asks` cycles into each turn: passes the turns
 * that find nothing. */
COLD void skip_turns(Cpu *c, u32 asks, u32 turn)
{
    u32 at = (u32)(c->cyc - line_start) + asks, turns;
    if (c->cyc >= c->next || at < HPOS(1) || at >= HPOS(274)) return;
    turns = (HPOS(274) - at + turn - 1) / turn;
    if (turns * turn >= c->next - c->cyc) turns = (u32)(c->next - c->cyc - 1) / turn;       /* something is due before */
    c->cyc += turns * turn;
}

#ifdef PORT_GBA
/* Generated code asks here at the end of a line whether the main loop has to do something before it
 * goes on at `pc`.  Mostly nothing happens but the next line. */
int line_over(Cpu *c, u32 pc)
{
    const Entry *e;
    if (num_owed || c->next != line_start + line_length() || line + 1 >= plain_until) return 1;
    e = find_entry(pc);
    if (!e || e->need & WAITS || routines[e->routine].generated) return 1;
    do {
        plain_line();
        c->next = line_start + line_length();
        if (c->cyc < c->next) return 0;
    } while (line + 1 < plain_until);
    return 1;
}
#endif

/* Every fourth byte. */
static __attribute__((noinline)) void hide_sprites(u8 *to, u32 num, u32 y)
{
    for (; num >= 8; num -= 8, to += 32) to[0] = to[4] = to[8] = to[12] = to[16] = to[20] = to[24] = to[28] = (u8)y;
    for (; num; num--, to += 4) *to = (u8)y;
}

/* SMW_Init builds a routine at $7F8000: LDA #$F0, 128 stores that move every
 * sprite's Y position ($0201, $0205 ... $03FD) off the screen, RTL.  It is
 * also entered at $7F812E, part-way through the stores, with A already set. */
COLD static int run_ram_code(Cpu *c)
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
    hide_sprites(wram + 0x201 + first * 4, 128 - first, c->A);
    c->cyc += (128 - first) * 32 + 44;
    u32 lo = pull(c), hi = pull(c);
    c->pc = pull(c) << 16 | (((hi << 8 | lo) + 1) & 0xffff);
    return 1;
}

/* A hand-written routine does its work in one go and then lets the time pass that the original
 * takes.  Interrupts still have to come when they are due, or the parts of the picture they
 * separate would move.  So the time is spent bit by bit, whenever the program is back at
 * the same depth of the stack: what an interrupt does in between comes on top. */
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
/* For long tests: check the first `hand_sample` calls of each routine, then one in 16.  0: every call. */
u32 hand_sample;
static u32 hand_seen[65536];
static int skipped(const Routine *r)
{
    u32 n = hand_seen[r - routines]++;
    return hand_sample && hand_check == 1 && n >= hand_sample && n % 16;
}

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
#ifndef PORT_GBA
int beside_emulator(void) { return hand_check == 2; }
#endif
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
    Time began = c->cyc, next = c->next;
    c->S -= bytes;
    for (u32 n = 0; n < bytes; n++) wram[c->S + 1 + n] = (u8)((pc - 1) >> 8 * n);
    c->pc = routine;
    c->next = NEVER;
    calling++;
#ifndef PORT_GBA
    u32 rounds = 0;
#endif
    while (c->S < s && !failed) {
        const Entry *e = find_entry(c->pc);
        if (!e) {
            if (run_ram_code(c)) continue;
            fail("$%06X, called at $%06X, is not a known entry point", c->pc, pc);
            break;
        }
        callee(e)(c);
#ifndef PORT_GBA
        if (hand_check && ++rounds == 400000) fail("$%06X, called at $%06X, does not end", routine, pc);
#endif
    }
    calling--;
    if (c->S != s && !failed)
        fail("$%06X, called at $%06X, dropped its caller", routine, pc);
    c->pc = pc;
    c->next = c->next == NEVER ? next : 0;      /* a register changed when the next event is */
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
COLD void to_picture_memory(const u8 *from, u32 bytes)
{
#ifdef PORT_GBA
    render_due();
    ppu_dma_vram(from, bytes);
#else
    for (u32 k = 0; k < bytes; k++)
        if (summing == 2) sum_up(from[k]);
        else bbus_write(0x18 + (k & 1), from[k]);
#endif
}
u32 sound_reply(u32 port) { return sound_answer(port & 3); }

#ifndef PORT_GBA
enum { NESTED = 8 };                            /* checks inside checks */
static int check_depth;
static void check_hand(const Routine *r);

static int in_loop;
void stays_in_loop(void) { in_loop = 1; }

/* Goes on with generated code until the routine that began with S = s has returned, or to `end`, if that is
 * not 0, at the same depth of the stack.  With `check`, the hand-written routines that it calls on the way are checked
 * as well. */
static int run_to_return(u32 s, u32 end, int check)
{
    Time began = cpu.cyc;
    for (int n = 0; cpu.S <= s && !failed && !(end && cpu.pc == end && cpu.S == s); n++) {
        const Entry *e = find_entry(cpu.pc);
        if (!e && run_ram_code(&cpu)) continue;
        if (!e || n == 400000 || cpu.cyc - began > 60000000) return 0;    /* 170 frames: it hangs */
        const Routine *r = &routines[e->routine];
        if (r->generated && check && check_depth < NESTED && !skipped(r)) check_hand(r);
        else (r->generated ? r->generated : r->fn)(&cpu);
    }
    return 1;
}

#include "shake.h"

static void check_hand(const Routine *r)
{
    static u8 buffers[NESTED][2][0x22000], halfway[0x22000];
    u8 *before = buffers[check_depth][0], *after = buffers[check_depth][1];
    struct HandReport *h = &hand_report[r - routines];
    struct Answers answers = {0}, *outer_first = first_time, *outer_second = second_time;
    first_time = second_time = NULL;
    if (hand_check == 1) { shake(r); ppu_read(0x3f, is_pal); }  /* $213C gives the low or high half in turn */
    Cpu start = cpu, hand;
    unsigned waiting = num_owed;
    u32 wmadd = io.wmadd;                       /* writes to work RAM through $2180 go on from there */
    u8 irq_flag = io.irq_flag;                  /* reading clears it */
    memcpy(before, wram, 0x20000); memcpy(before + 0x20000, sram, 0x2000);
    cpu.next = ~(u64)0;
    called_cycles = 0;
    left_it = in_loop = 0;
    asking = 1;
    first_time = &answers;
    second_time = outer_second;
    struct Sum outer = picture_sum, by_hand;
    int outer_summing = summing;
    picture_sum = (struct Sum){0, 0};
    summing = 2;
    r->fn(&cpu);
    if (asking && left_it) {
        asking = 0;
        summing = outer_summing;
        picture_sum = outer;
        first_time = outer_first;
        cpu = start;
        r->generated(&cpu);
        return;
    }
    asking = 0;
    Time by_hand_time = cpu.cyc - start.cyc;
    for (unsigned n = waiting; n < num_owed; n++) by_hand_time += owed[n].cycles;
    u32 end = in_loop ? cpu.pc : 0;
    h->cycles -= called_cycles;                 /* nor what it called */
    /* Code it hands over to runs after the time it takes: it may ask the sound chip. */
    if (cpu.S <= start.S) for (unsigned n = waiting; n < num_owed; n++) cpu.cyc += owed[n].cycles;
    num_owed = waiting;
    /* With 2 a routine that hands over to generated code stops there, so that interrupts in
     * between see what they should. */
    int hands_over = hand_check == 2 && !check_depth && cpu.S <= start.S;
    Cpu then = cpu;
    if (hands_over) { memcpy(halfway, wram, 0x20000); memcpy(halfway + 0x20000, sram, 0x2000); }
    h->cycles += cpu.cyc;                       /* what it handed over to other code does not count */
    if (cpu.S <= start.S && !end) summing = 1;  /* generated code goes on */
    if (!end) run_to_return(start.S, 0, 0);
    Time rest = hands_over ? cpu.cyc - then.cyc : 0;
    h->cycles -= cpu.cyc;
    by_hand = picture_sum;
    picture_sum = (struct Sum){0, 0};
    summing = 1;
    hand = cpu;
    memcpy(after, wram, 0x20000); memcpy(after + 0x20000, sram, 0x2000);
    memcpy(wram, before, 0x20000); memcpy(sram, before + 0x20000, 0x2000);
    cpu = start;
    io.wmadd = wmadd;
    io.irq_flag = irq_flag;
    if (hand_check == 1) ppu_read(0x3f, is_pal);
    cpu.next = ~(u64)0;
    first_time = outer_first;
    second_time = &answers;
    check_depth++;
    r->generated(&cpu);
    /* A routine can also end by taking more from the stack: what its caller had put there. */
    int returned = run_to_return(hand.S > start.S + 3 ? hand.S - 1 : start.S, end, hand_check == 1);
    check_depth--;
    second_time = outer_second;
    int same_picture = by_hand.bytes == picture_sum.bytes && by_hand.sum == picture_sum.sum;
    summing = outer_summing;
    for (u32 n = picture_sum.bytes; n--; ) outer.sum *= 0x01000193;
    picture_sum.sum += outer.sum;
    picture_sum.bytes += outer.bytes;
    if (failed) return;
    if (!returned && cpu.pc == hand.pc && cpu.S == hand.S && !find_entry(cpu.pc)) {
        fail("$%06X is not a known entry point (in %s, S=$%04X)", cpu.pc, r->name, cpu.S);
        return;                                 /* both crash in the same way */
    }
    if (!returned || cpu.pc != hand.pc || cpu.S != hand.S) {
        fail("%s returned to $%06X with S=$%04X, should be $%06X, $%04X",
                 r->name, hand.pc, hand.S, cpu.pc, cpu.S);
        return;
    }
    h->calls++;
    h->cycles += cpu.cyc - start.cyc;
    /* PORT_HAND_TIMES=SMW_LoadLevel,... lists the calls of these routines that don't take the original's time. */
    {
        static const char *listed;
        size_t length = strcspn(r->name, " ");
        if (!listed && !(listed = getenv("PORT_HAND_TIMES"))) listed = "";
        for (const char *l = listed; *l; l += strcspn(l, ","), l += *l == ',')
            if (strcspn(l, ",") == length && !memcmp(l, r->name, length) && by_hand_time != cpu.cyc - start.cyc)
                fprintf(stderr, "%.*s: frame %u, takes %llu, by hand %llu\n", (int)length, r->name, hand_frame,
                        (unsigned long long)(cpu.cyc - start.cyc), (unsigned long long)by_hand_time);
    }
    if (!check_depth) {
        spend_time(&cpu, (u32)(cpu.cyc - start.cyc - rest));
        if (num_owed > waiting) { owed[waiting].S = hands_over ? then.S : cpu.S; cpu.cyc = start.cyc; }
    }
    h->regs |= register_bits(&cpu, &hand) & (end ? 0x100 : ~0u);        /* a main loop loads them again */
    cpu.next = check_depth ? ~(u64)0 : 0;
    /* The part of the stack that is free again does not count. */
    for (u32 a = 0; a < 0x22000; a++) {
        if (a == 0x100) a = cpu.S + 1;
        if (!(a & 7) && a < 0x21ff8 && !memcmp(after + a, (a < 0x20000 ? wram + a : sram + a - 0x20000), 8)) { a += 7; continue; }
        u8 v = a < 0x20000 ? wram[a] : sram[a - 0x20000];
        if (after[a] == v) continue;
        if (hand_check == 1) shake_dump(r->name, before, wram, after);
        if (!h->wrong++) { h->where = a; h->wants = v; h->gives = after[a]; h->frame = hand_frame; }
        break;
    }
    if (!same_picture && !h->wrong++) { h->where = 0x22118; h->wants = h->gives = 0; h->frame = hand_frame; }
    if (hand_check == 2) {
        u64 time = cpu.cyc, next = cpu.next;
        if (hands_over) { after = halfway; hand = then; }
        memcpy(wram, after, 0x20000); memcpy(sram, after + 0x20000, 0x2000);
        cpu = hand;
        cpu.cyc = time;
        cpu.next = next;
    }
}
#endif

static void run_routine(const Routine *r, Cpu *c)
{
#ifndef PORT_GBA
    if (hand_check && r->generated) {
        if (skipped(r)) r->generated(c); else check_hand(r);
        return;
    }
#endif
    unsigned n = num_owed;
    r->fn(c);
    if (num_owed > n) owed[n].S = c->S;
}

int snes_one_pad;

int snes_frame(u16 joy1, u16 joy2)
{
    Cpu *c = &cpu;
    if (snes_one_pad) joy2 = 0;
    io.pad_now[0] = joy1;
    io.pad_now[1] = joy2;
    if (line >= VBLANK_LINE && (io.nmitimen & 1)) {
        io.pad[0] = joy1;
        io.pad[1] = joy2;
        io.shift[0] = 0xffff;                   /* the automatic read used up the bits */
        io.shift[1] = snes_one_pad ? 0 : 0xffff;
    }
#ifdef PORT_GBA
    c->cyc -= line_start;                       /* next is 0 here */
    line_start = 0;
#endif
    frame_done = 0;
    while (!failed) {
        while (c->cyc >= c->next) {
            Time t;
            if (line + 1 < plain_until && c->next) {
                plain_line();
                c->next = line_start + line_length();
                continue;
            }
            if (irq_time(&t) && c->cyc >= t) { io.irq_done = 1; io.irq_flag = 1; }
            if (c->cyc >= line_start + line_length()) { new_line(); plain_until = 0; continue; }
            /* After a DMA longer than a frame, several vertical blanks count as one. */
            if (frame_done) { c->next = 0; run_sound(); return 0; }
            if (io.nmi_pending) { io.nmi_pending = 0; interrupt(c, 0xffea); }
            else if (io.irq_flag && !c->I) interrupt(c, 0xffee);
            c->next = line_start + line_length();
            if (irq_time(&t) && t < c->next) c->next = t;
            plain_until = next_event_line();
            break;
        }
        while (num_owed && owed[num_owed - 1].S < c->S) num_owed--;     /* the stack was cut off */
        if (num_owed && owed[num_owed - 1].S == c->S) {
            if (c->cyc >= c->next) continue;
            if (!(owed[num_owed - 1].cycles = pass_time(c, 1, owed[num_owed - 1].cycles))) num_owed--;
            continue;
        }
        const Entry *e = find_entry(c->pc);
        if (!e) {
            if (run_ram_code(c)) continue;
            fail("$%06X is not a known entry point (line %d, S=$%04X)", c->pc, line, c->S);
            break;
        }
        /* routine, mx and need at once: the table is in slow memory on the GBA */
        u32 what;
        memcpy(&what, &e->routine, 4);
        _Static_assert(offsetof(Entry, need) == offsetof(Entry, routine) + 3 && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__,
                       "taken apart below");
        const Routine *r = &routines[what & 0xffff];
        if (((what >> 16 ^ c->mx) & what >> 24) & 3) {
            fail("$%06X (%s): register widths %u, expected %u",
                 c->pc, r->name, c->mx, e->mx);
            break;
        }
        trail[trail_at] = e;
        if (++trail_at == TRAIL) trail_at = 0;
        if (what >> 24 & WAITS && c->cyc < c->next) {
            /* One turn of the wait loop, then straight to the next event. */
            Time until = c->next;
            c->next = 1;
            r->fn(c);
            if (c->next) {
                c->next = until;
                if (c->pc == e->pc && c->cyc < until) pass_time(c, e->idle, 0xffffffff);
            }
        } else
            run_routine(r, c);
        if (failed) break;
    }
    /* Name the way here, newest first. */
    for (unsigned n = 1; n <= TRAIL; n++) {
        const Entry *e = trail[(trail_at + TRAIL - n) % TRAIL];
        if (!e) break;
        size_t used = strlen(error);
        snprintf(error + used, sizeof error - used, "\n  after $%06X %s", e->pc, routines[e->routine].name);
    }
    return -1;
}

COLD const char *snes_error(void) { return error; }

COLD void snes_reset(void)
{
    memset(&cpu, 0, sizeof cpu);
    memset(&io, 0, sizeof io);
#ifndef PORT_GBA
    memset(&mc, 0, sizeof mc);
#endif
    num_owed = 0;
    open_bus = 0;
    memset(dma, 0xff, sizeof dma);
    ppu_reset();
    hdma_active = 0;
    for (int n = 0; n < 8; n++) dma[n].bit = (u8)(1 << n);
    io.hdmaen = 0;
    count_only = counted = 0;
    running[0] = NULL;
    cpu.S = 0x1ff;
    cpu.I = 1;
    cpu.Z = 1;
    cpu.mx = 3;
    cpu.pc = cart_rom[0x7ffc] | cart_rom[0x7ffd] << 8;
    line = odd_field = lines_drawn = plain_until = 0;
    short_line = -1;
    line_start = 0;
    lines = is_pal ? 312 : 262;
    error[0] = 0;
    failed = 0;
    memset(trail, 0, sizeof trail);
    trail_at = 0;
    apu_reset();
}

COLD int snes_init(const u8 *image, u32 size, int pal)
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
