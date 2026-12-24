/* Picture registers of the console, for the GBA.  Writes are only recorded here: video memory
 * as it is, with a note of what is new, and the registers that change from line to line.  When
 * the console's frame is over, one of the picture functions hands it to the GBA's video chip. */
#include <string.h>
#include "video.h"

Ppu ppu;
int ppu_draw;
u8 vram[0x10000] __attribute__((aligned(4), section(".ewram")));
u32 vram_new[64];
u8 frame_reg[0x40];
volatile typeof(test_view) test_view;

static struct {
    u16 oamadd, vmadd, vread, cgadd, m7a, ophct, opvct;
    u8 oam_latch, cg_latch, m7b, m7_latch, oph_hi, opv_hi, bg_latch, bgh_latch;
} r;

static LineRegs now;                    /* as last written */
static LineRegs kept[224] __attribute__((section(".ewram")));
static u8 kept_at[224] __attribute__((section(".ewram")));
static u32 num_kept;                    /* different sets of line registers in this frame */
static int changed;

void all_vram_new(void) { memset(vram_new, 0xff, sizeof vram_new); }

COLD void ppu_reset(void)
{
    memset(&ppu, 0, sizeof ppu);
    memset(vram, 0, sizeof vram);
    memset(&now, 0, sizeof now);
    ppu.reg[0] = 0x80;
    num_kept = 0;
    changed = 1;
    all_vram_new();
}

void ppu_vblank(void)
{
    if (!(ppu.reg[0] & 0x80)) r.oamadd = ((ppu.reg[2] | ppu.reg[3] << 8) & 0x1ff) << 1;
}

void ppu_latch_counters(u32 dot, u32 line) { r.ophct = (u16)dot; r.opvct = (u16)line; }

/* The console draws these lines now, with the registers as they are. */
void ppu_render_lines(int first, int last)
{
    if (first == 1) { num_kept = 0; changed = 1; }
    if (first <= 112 && last >= 112) memcpy(frame_reg, ppu.reg, sizeof frame_reg);
    if (last > 224) last = 224;
    if (first > last) return;
    if (changed) { kept[num_kept++] = now; changed = 0; }
    memset(kept_at + first - 1, (int)num_kept - 1, (u32)(last - first + 1));
}

void ppu_render_line(int line) { ppu_render_lines(line, line); }

const LineRegs *line_regs(int row) { return &kept[kept_at[row]]; }

/* ---------------------------------------------------------------- registers */
static u32 vram_index(void)
{
    u32 a = r.vmadd;
    switch (ppu.reg[0x15] >> 2 & 3) {
    case 1: a = (a & 0xff00) | (a << 3 & 0xf8) | (a >> 5 & 7); break;
    case 2: a = (a & 0xfe00) | (a << 3 & 0x1f8) | (a >> 6 & 7); break;
    case 3: a = (a & 0xfc00) | (a << 3 & 0x3f8) | (a >> 7 & 7); break;
    }
    return a * 2 & 0xffff;
}

static void vram_step(int high)
{
    static const u8 by[4] = {1, 32, 128, 128};
    if ((ppu.reg[0x15] >> 7) == high) r.vmadd += by[ppu.reg[0x15] & 3];
}

static void vram_prefetch(void)
{
    u32 a = vram_index();
    r.vread = *(u16 *)(vram + a);
}

static void vram_store(u32 a, u32 v)
{
    if (vram[a] == v) return;
    vram[a] = (u8)v;
    vram_new[a >> 10] |= 1u << (a >> 5 & 31);
}

/* Whether the colour window lets the fixed colour through in the lines to come.  The games use this
 * window, number 2, for whole lines only. */
static void check_colour_window(void)
{
    const u8 *reg = ppu.reg;
    u32 where = reg[0x30] >> 4 & 3, on = reg[0x25] & 0x80, any = on && reg[0x28] <= reg[0x29];
    u32 all = on && reg[0x28] == 0 && reg[0x29] == 255;
    u32 off = where == 3 || (where == 2 && all) || (where == 1 && !any);
    now.fixed = (u16)((now.fixed & 0x7fff) | off << 15);
    changed = 1;
}

void ppu_write(u32 n, u32 v)
{
    static const u8 fixed_at[3] = {0, 5, 10};
    ppu.reg[n] = (u8)v;
    switch (n) {
    case 0x02: case 0x03: r.oamadd = ((ppu.reg[2] | ppu.reg[3] << 8) & 0x1ff) << 1; break;
    case 0x04:
        if (r.oamadd >= 0x200) ppu.oam[0x200 | (r.oamadd & 0x1f)] = (u8)v;
        else if (r.oamadd & 1) {
            ppu.oam[r.oamadd - 1] = r.oam_latch;
            ppu.oam[r.oamadd] = (u8)v;
        } else r.oam_latch = (u8)v;
        r.oamadd = (r.oamadd + 1) & 0x3ff;
        break;
    case 0x0d: case 0x0f: case 0x11:
        now.h[(n - 0x0d) / 2] = (u16)(v << 8 | (r.bg_latch & ~7) | (r.bgh_latch & 7));
        r.bg_latch = r.bgh_latch = (u8)v;
        if (n == 0x0d) r.m7_latch = (u8)v;
        changed = 1;
        break;
    case 0x0e: case 0x10: case 0x12:
        now.v[(n - 0x0e) / 2] = (u16)(v << 8 | r.bg_latch);
        r.bg_latch = (u8)v;
        if (n == 0x0e) r.m7_latch = (u8)v;
        changed = 1;
        break;
    case 0x13: r.bg_latch = r.bgh_latch = (u8)v; break;
    case 0x14: r.bg_latch = (u8)v; break;
    case 0x16: r.vmadd = (u16)((r.vmadd & 0xff00) | v); vram_prefetch(); break;
    case 0x17: r.vmadd = (u16)((r.vmadd & 0xff) | v << 8); vram_prefetch(); break;
    case 0x18: vram_store(vram_index(), v); vram_step(0); break;
    case 0x19: vram_store(vram_index() + 1, v); vram_step(1); break;
    case 0x1b: r.m7a = (u16)(v << 8 | r.m7_latch); r.m7_latch = (u8)v; break;
    case 0x1c: r.m7b = (u8)v; r.m7_latch = (u8)v; break;
    case 0x1d: case 0x1e: case 0x1f: case 0x20: r.m7_latch = (u8)v; break;
    case 0x21: r.cgadd = (u16)(v << 1); break;
    case 0x22:
        if (r.cgadd & 1) {
            ppu.cgram[r.cgadd - 1] = r.cg_latch;
            ppu.cgram[r.cgadd] = v & 0x7f;
        } else r.cg_latch = (u8)v;
        r.cgadd = (r.cgadd + 1) & 0x1ff;
        break;
    case 0x26: now.left = (u8)v; changed = 1; break;
    case 0x27: now.right = (u8)v; changed = 1; break;
    case 0x25: case 0x28: case 0x29: case 0x30: check_colour_window(); break;
    case 0x32:
        for (int k = 0; k < 3; k++)
            if (v >> (5 + k) & 1) now.fixed = (u16)((now.fixed & ~(31 << fixed_at[k])) | (v & 31) << fixed_at[k]);
        changed = 1;
        break;
    }
}

/* Whole blocks from DMA. */
void ppu_dma_vram(const u8 *src, u32 bytes)
{
    if (ppu.reg[0x15] != 0x80 || ((u32)src & 1)) {
        for (; bytes; bytes -= 2, src += 2) { ppu_write(0x18, src[0]); ppu_write(0x19, src[1]); }
        return;
    }
    u32 a = r.vmadd;
    const u16 *from = (const u16 *)src;
    for (u32 n = bytes / 2; n--; a = (a + 1) & 0xffff) {
        u16 *to = (u16 *)(vram + (a * 2 & 0xffff));
        u32 v = *from++;
        if (*to != v) { *to = (u16)v; vram_new[a >> 9 & 63] |= 1u << (a >> 4 & 31); }
    }
    r.vmadd = (u16)a;
}

void ppu_dma_oam(const u8 *src, u32 bytes)
{
    if (!r.oamadd && bytes == 0x220) {
        if ((u32)src & 3) for (u32 n = 0; n < bytes; n++) ppu.oam[n] = src[n];
        else for (u32 n = 0; n < bytes; n += 4) *(u32 *)(ppu.oam + n) = *(const u32 *)(src + n);
        r.oamadd = 0x220;
        r.oam_latch = src[0x1fe];
    } else while (bytes--) ppu_write(4, *src++);
}

void ppu_dma_cgram(const u8 *src, u32 bytes)
{
    if (!(r.cgadd & 1) && !(bytes & 1) && r.cgadd + bytes <= 0x200) {
        u8 *to = ppu.cgram + r.cgadd;
        r.cgadd = (r.cgadd + bytes) & 0x1ff;
        if (!bytes) return;
        for (; bytes; bytes -= 2, src += 2, to += 2) { to[0] = src[0]; to[1] = src[1] & 0x7f; }
        r.cg_latch = src[-2];
    } else while (bytes--) ppu_write(0x22, *src++);
}

/* A column of a map: 32 words on each time. */
void ppu_dma_vram_down(const u8 *src, u32 bytes)
{
    u32 a = r.vmadd;
    for (; bytes; bytes -= 2, src += 2, a += 32) {
        vram_store(a * 2 & 0xffff, src[0]);
        vram_store((a * 2 & 0xffff) + 1, src[1]);
    }
    r.vmadd = (u16)a;
}

/* Only the low or the high bytes of the words, all from one place or from one after the other. */
void ppu_dma_vram_half(int high, const u8 *src, int step, u32 bytes)
{
    for (u32 a = r.vmadd * 2u + (u32)high; bytes--; a += 2, src += step, r.vmadd++) vram_store(a & 0xffff, *src);
}


u32 ppu_read(u32 n, int pal)
{
    u32 v;
    int p = (s16)r.m7a * (int8_t)r.m7b;
    switch (n) {
    case 0x34: case 0x35: case 0x36: return p >> (n - 0x34) * 8 & 255;
    case 0x38:
        v = ppu.oam[r.oamadd < 0x200 ? r.oamadd : 0x200 | (r.oamadd & 0x1f)];
        r.oamadd = (r.oamadd + 1) & 0x3ff;
        return v;
    case 0x39: v = r.vread & 255; if (!(ppu.reg[0x15] & 0x80)) vram_prefetch(); vram_step(0); return v;
    case 0x3a: v = r.vread >> 8; if (ppu.reg[0x15] & 0x80) vram_prefetch(); vram_step(1); return v;
    case 0x3b: v = ppu.cgram[r.cgadd]; r.cgadd = (r.cgadd + 1) & 0x1ff; return v;
    case 0x3c: v = r.oph_hi ? r.ophct >> 8 : r.ophct & 255; r.oph_hi ^= 1; return v;
    case 0x3d: v = r.opv_hi ? r.opvct >> 8 : r.opvct & 255; r.opv_hi ^= 1; return v;
    case 0x3e: return 1;
    case 0x3f: r.oph_hi = r.opv_hi = 0; return pal ? 0x13 : 0x03;
    }
    return 0x100;
}

/* ---------------------------------------------------------------- showing it */
static u8 light[32];                    /* a colour component at the present brightness */
static u32 lit = 99;

u32 dim_colour(u32 c)
{
    return light[c & 31] | (u32)light[c >> 5 & 31] << 5 | (u32)light[c >> 10 & 31] << 10;
}

u32 clock_now(void)
{
    u32 hi, lo;
    do { hi = REG16(0x104); lo = REG16(0x100); } while (hi != REG16(0x104));
    return hi << 16 | lo;
}

COLD void video_start(void)
{
    *(void (*volatile *)(void))0x03007ffc = on_blank;
    REG16(4) = 8;                       /* interrupt at each vertical blank, and only that one */
    REG16(0x200) = 1;
    REG16(0x208) = 1;
}

void wait_for_blank(void)
{
    while (REG16(6) >= ROWS) ;          /* a new one, not the end of this one */
    while (REG16(6) < ROWS) ;
}

static void nothing(void)               /* a black screen; the GBA's own blank is white */
{
    REG16(0) = 0;
    PALETTE[0] = 0;
}

COLD u32 video_show(void)
{
    static int last_mode;
    u32 bright = frame_reg[0] & 15, t = clock_now(), work;
    int new_light, ready = 0, mode = frame_reg[5] & 7;
    if (frame_reg[0] & 0x80) bright = 0;
    if ((new_light = bright != lit)) {
        lit = bright;
        for (u32 k = 0; k < 32; k++) light[k] = (u8)((k * bright + 7) / 15);
    }
    choose_view();
    if (test_view.on) { view.top = (int)test_view.top; view.bar_rows = 0; }
    if (mode != last_mode) {            /* the other one used the GBA's video memory differently */
        last_mode = mode;
        all_vram_new();
        new_light = 1;
    }
    if (mode == 1) ready = prepare_mode1(new_light);
    if (mode == 3) ready = prepare_menu(new_light);
    work = clock_now() - t;
    wait_for_blank();
    t = clock_now();
    stop_lines();
    if (!ready || !bright) nothing();
    REG16(0x50) = 0;                        /* no blending */
    if (ready) (mode == 3 ? show_menu : show_mode1)(bright != 0);   /* what a game loads behind a black screen, too */
    return work + clock_now() - t;
}
