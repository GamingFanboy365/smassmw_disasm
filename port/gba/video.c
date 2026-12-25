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
struct Mode7 mode7, mode7_now;

static struct {
    u16 oamadd, vmadd, vread, cgadd, ophct, opvct;
    u8 oam_latch, cg_latch, m7_latch, oph_hi, opv_hi, bg_latch, bgh_latch;
} r;

static LineRegs now __attribute__((aligned(4)));                    /* as last written */
LineRegs kept[224] __attribute__((aligned(4), section(".ewram")));
u8 kept_at[224] __attribute__((section(".ewram")));
u8 kept_from[226] __attribute__((section(".ewram")));
u8 place_from[226] __attribute__((section(".ewram")));
u32 new_cgram;
static u32 num_kept;                    /* different sets of line registers in this frame */
static int changed, set_changed;
struct Wave wave __attribute__((section(".ewram")));
RegSet reg_sets[SETS] __attribute__((aligned(4)));
u32 num_sets;

/* ---------------------------------------------------------------- copies that change nothing
 * The games send the same tiles from the cartridge again and again.  These are the last such copies whose bytes are still all
 * there, so that the same one need not even be compared.  No two of them touch the same place in video memory. */
enum { COPIES = 64 };
static struct Copy { const u8 *from; u32 to; } copies[COPIES] __attribute__((section(".ewram")));   /* to: bytes << 16 | place; 0: none */
static u32 copies_in[64] __attribute__((section(".ewram")));     /* for each KB of video memory: bit k if number k or k + 32 may be there */
#define SMALL __attribute__((noinline, target("thumb")))
#define THUMB __attribute__((noinline, target("thumb"), section(".cold")))       /* faster from the cartridge */

/* These bytes change, or belong to another copy now. */
THUMB static void forget_copies(u32 a, u32 bytes)
{
    for (u32 page = a >> 10; page <= (a + bytes - 1) >> 10; page++) {
        u32 left = copies_in[page], stay = left;
        for (u32 k = 0; left; left >>= 1, k++) {
            int here = 0;
            if (!(left & 1)) continue;
            for (struct Copy *c = copies + k; c < copies + COPIES; c += 32) {
                u32 to = c->to & 0xffff, end = to + (c->to >> 16);
                if (a < end && to < a + bytes) c->to = 0;
                else here |= to >> 10 <= page && end > page << 10;
            }
            if (!here) stay &= ~(1u << k);
        }
        copies_in[page] = stay;
    }
}

/* A copy to this place, that is not the remembered one. */
THUMB static void other_copy(struct Copy *c, const u8 *from, u32 a, u32 bytes)
{
    if (!bytes) return;
    if (a + bytes > 0x10000) { forget_copies(0, 0x10000); return; }
    forget_copies(a, bytes);
    if ((u32)from < 0x08000000 || bytes > 0x8000) return;       /* not from the cartridge */
    c->from = from;
    c->to = bytes << 16 | a;
    for (u32 page = a >> 10; page <= (a + bytes - 1) >> 10; page++) copies_in[page] |= 1u << ((c - copies) & 31);
}

static inline u32 has_copies(u32 a) { return copies_in[a >> 10 & 63]; }

THUMB void all_vram_new(void) { memset(vram_new, 0xff, sizeof vram_new); }

COLD void ppu_reset(void)
{
    memset(&ppu, 0, sizeof ppu);
    memset(vram, 0, sizeof vram);
    memset(copies, 0, sizeof copies);
    memset(&now, 0, sizeof now);
    ppu.reg[0] = 0x80;
    num_kept = num_sets = 0;
    changed = set_changed = 1;
    new_cgram = ~0u;
    all_vram_new();
}

void ppu_vblank(void)
{
    if (!(ppu.reg[0] & 0x80)) r.oamadd = ((ppu.reg[2] | ppu.reg[3] << 8) & 0x1ff) << 1;
}

COLD void ppu_latch_counters(u32 dot, u32 line) { r.ophct = (u16)dot; r.opvct = (u16)line; }

static int same_words(const void *a, const void *b, u32 bytes)
{
    typedef u32 __attribute__((may_alias)) Word;
    const Word *p = a, *q = b;
    for (; bytes; bytes -= 4) if (*p++ != *q++) return 0;
    return 1;
}

/* Which set of registers is this? */
COLD static u32 find_set(void)
{
    const u8 *reg = ppu.reg;
    RegSet s __attribute__((aligned(4))) = {(u8)(reg[5] | (reg[0] & 0x80)), {reg[0x23], reg[0x24], reg[0x25]}, {reg[0x2a], reg[0x2b]},
                reg[0x2c], reg[0x2d], reg[0x2e], reg[0x2f], reg[0x30], reg[0x31],
                reg[0] & 15, {0}};
    if (!s.bright) s.mode |= 0x80;
    u32 n = num_sets;
    while (n--) if (same_words(&s, &reg_sets[n], sizeof s)) return n;
    n = num_sets < SETS ? num_sets++ : SETS - 1;
    reg_sets[n] = s;
    return n;
}

SMALL static void wave_goes_on(int first, int last);

static void wave_ends(void)
{
    if (wave.on && now.h[wave.on - 1] & IS_WAVE) now.h[wave.on - 1] = wave.value;
    wave.on = 0;
}

/* The console draws these lines now, with the registers as they are. */
void ppu_render_lines(int first, int last)
{
    if (first == 1) {
        num_kept = num_sets = 0;
        changed = set_changed = 1;
        if (!wave.starts) wave_ends();
        wave.starts = 0;
    }
    if (first <= 112 && last >= 112) memcpy(frame_reg, ppu.reg, sizeof frame_reg);
    if (last > 224) last = 224;
    if (first > last) return;
    if ((ppu.reg[5] & 7) == 7) mode7 = mode7_now;       /* the same in all rows, in the only game that uses it */
    if (set_changed) { now.set = (u8)find_set(); changed = 1; set_changed = 0; }
    if (changed) {
        const LineRegs *last = &kept[num_kept - 1];
        int moved = !num_kept || now.set != last->set || !same_words(&now, last, 12);
        if (moved) {
            if (num_kept) now.place++; else now.place = 0;
            place_from[now.place] = (u8)(first - 1);
            place_from[now.place + 1] = 224;
        }
        if (moved || !same_words(&now, last, sizeof now)) {
            kept_from[num_kept] = (u8)(first - 1);
            kept[num_kept++] = now;
            kept_from[num_kept] = 224;
        }
    }
    changed = 0;
    if (wave.on) wave_goes_on(first, last);
    memset(kept_at + first - 1, (int)num_kept - 1, (u32)(last - first + 1));
}

/* The rows from first - 1 on that have been drawn while there is a wave. */
SMALL static void wave_goes_on(int first, int last)
{
    u32 bg = wave.on - 1, value = now.h[bg];
    if (value & IS_WAVE) { value = wave.value; if (first <= wave.until) first = wave.until + 1; }
    for (u16 *to = wave.h + first - 1, *end = wave.h + last; to < end; ) *to++ = (u16)value;
}

/* The scroll register n gets two bytes before each of `count` lines from row `row` on, which are not drawn yet.
 * Returns 0 if that is not so easy. */
SMALL int ppu_scroll_lines(u32 n, const u8 *from, u32 row, u32 count)
{
    u32 bg = (n - 0x0d) / 2;
    if ((ppu.reg[5] & 7) == 7) return 0;
    if (row + count > 224) count = 224 - row;
    if (!count) return 1;
    if (!row && !wave.starts) {                 /* the first line of a new picture, just before it is drawn */
        wave_ends();
        wave.starts = 1;
    }
    if (!wave.on) { wave.on = (u8)(bg + 1); wave.from = (u8)row; }
    if (wave.on != bg + 1) return 0;
    if (!(now.h[bg] & IS_WAVE)) { now.h[bg] = (u16)(IS_WAVE | from[0] | (from[1] & 3) << 8); changed = 1; }
    wave.until = (u8)(row + count);
    memcpy(wave.h + row, from, 2 * count);
    wave.value = wave.h[row + count - 1];
    r.bg_latch = r.bgh_latch = ppu.reg[n] = from[2 * count - 1];
    return 1;
}

void ppu_render_line(int line) { ppu_render_lines(line, line); }

THUMB u32 ppu_colour_after(u32 values)
{
    u32 colour = now.fixed;
    for (int k = 24; k >= 0; k -= 8) {
        u32 v = values >> k, part = v & 31;
        if (v & 0x20) colour = (colour & ~31u) | part;
        if (v & 0x40) colour = (colour & ~(31u << 5)) | part << 5;
        if (v & 0x80) colour = (colour & ~(31u << 10)) | part << 10;
    }
    return colour;
}

int ppu_new_colour(u32 colour, int set)
{
    if (colour == now.fixed) return 0;
    if (set) { now.fixed = (u16)colour; changed = 1; }
    return 1;
}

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
    if (has_copies(a)) forget_copies(a, 1);
    vram[a] = (u8)v;
    vram_new[a >> 10] |= 1u << (a >> 5 & 31);
}

void ppu_write(u32 n, u32 v)
{
    static const u8 fixed_at[3] = {0, 5, 10};
    ppu.reg[n] = (u8)v;
    switch (n) {
    case 0x00: case 0x05: case 0x23: case 0x24: case 0x25: case 0x2a: case 0x2b: case 0x2c: case 0x2d: case 0x2e:
    case 0x2f: case 0x30: case 0x31: set_changed = 1; break;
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
        if (n == 0x0d) { mode7_now.h = (u16)(v << 8 | r.m7_latch); r.m7_latch = (u8)v; }
        changed = 1;
        break;
    case 0x0e: case 0x10: case 0x12:
        now.v[(n - 0x0e) / 2] = (u16)(v << 8 | r.bg_latch);
        r.bg_latch = (u8)v;
        if (n == 0x0e) { mode7_now.v = (u16)(v << 8 | r.m7_latch); r.m7_latch = (u8)v; }
        changed = 1;
        break;
    case 0x13: r.bg_latch = r.bgh_latch = (u8)v; break;
    case 0x14: r.bg_latch = (u8)v; break;
    case 0x16: r.vmadd = (u16)((r.vmadd & 0xff00) | v); vram_prefetch(); break;
    case 0x17: r.vmadd = (u16)((r.vmadd & 0xff) | v << 8); vram_prefetch(); break;
    case 0x18: vram_store(vram_index(), v); vram_step(0); break;
    case 0x19: vram_store(vram_index() + 1, v); vram_step(1); break;
    case 0x1b: case 0x1c: case 0x1d: case 0x1e: case 0x1f: case 0x20:
        mode7_now.m[n - 0x1b] = (u16)(v << 8 | r.m7_latch);
        r.m7_latch = (u8)v;
        break;
    case 0x21: r.cgadd = (u16)(v << 1); break;
    case 0x22:
        if (r.cgadd & 1) {
            if (ppu.cgram[r.cgadd - 1] != r.cg_latch || ppu.cgram[r.cgadd] != (v & 0x7f)) new_cgram |= 1u << (r.cgadd >> 4);
            ppu.cgram[r.cgadd - 1] = r.cg_latch;
            ppu.cgram[r.cgadd] = v & 0x7f;
        } else r.cg_latch = (u8)v;
        r.cgadd = (r.cgadd + 1) & 0x1ff;
        break;
    case 0x26: now.left = (u8)v; changed = 1; break;
    case 0x27: now.right = (u8)v; changed = 1; break;
    case 0x28: now.left2 = (u8)v; changed = 1; break;
    case 0x29: now.right2 = (u8)v; changed = 1; break;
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
    u32 a = r.vmadd, to = a * 2 & 0xffff;
    const u16 *from = (const u16 *)src;
    u32 n = bytes / 2;
    struct Copy *copy = &copies[(a >> 4 ^ a >> 9) & (COPIES - 1)];
    if ((u32)src >= 0x08000000 && bytes - 1 < 0x8000 && copy->to == (bytes << 16 | to)) {
        if (copy->from == src) { r.vmadd = (u16)(a + n); return; }
        copy->from = src;
    } else if ((u32)src >= 0x08000000 || bytes > 0x400 || has_copies(to) || has_copies(to + bytes - 1)) other_copy(copy, src, to, bytes);
    /* Of others, 16 bytes at a time are looked at first. */
    if (!(((u32)src | a * 2) & 3) && !(a & 7) && (a & 0x7fff) + n <= 0x8000)
        for (; n >= 8; n -= 8, a += 8, from += 8) {
            const u32 *f = (const u32 *)from;
            u32 *to = (u32 *)(vram + (a * 2 & 0xffff));
            u32 v0 = f[0], v1 = f[1], v2 = f[2], v3 = f[3];
            if (!((to[0] ^ v0) | (to[1] ^ v1) | (to[2] ^ v2) | (to[3] ^ v3))) continue;
            to[0] = v0; to[1] = v1; to[2] = v2; to[3] = v3;
            vram_new[a >> 9 & 63] |= 1u << (a >> 4 & 31);
        }
    for (; n--; a = (a + 1) & 0xffff) {
        u16 *to = (u16 *)(vram + (a * 2 & 0xffff));
        u32 v = *from++;
        if (*to != v) { *to = (u16)v; vram_new[a >> 9 & 63] |= 1u << (a >> 4 & 31); }
    }
    r.vmadd = (u16)a;
}

THUMB void ppu_dma_oam(const u8 *src, u32 bytes)
{
    u32 a = r.oamadd, low = a + bytes < 0x200 ? bytes : 0x200 - a;      /* two bytes at a time below 0x200 */
    if (bytes && a + bytes <= 0x220 && (a >= 0x200 || !((a | low) & 1))) {
        memcpy(ppu.oam + a, src, bytes);
        if (a < 0x200) r.oam_latch = src[low - 2];
        r.oamadd = (u16)(a + bytes);
    } else while (bytes--) ppu_write(4, *src++);
}

__attribute__((noinline, target("thumb"))) void ppu_dma_cgram(const u8 *src, u32 bytes)
{
    if (!(r.cgadd & 1) && !(bytes & 1) && r.cgadd + bytes <= 0x200) {
        u16 *to = (u16 *)(ppu.cgram + r.cgadd);
        r.cgadd = (r.cgadd + bytes) & 0x1ff;
        if (!bytes) return;
        while (bytes) {
            if (!(((u32)src | (u32)to) & 3))    /* mostly nothing is new */
                for (; bytes > 4 && !((*(const u32 *)src ^ *(const u32 *)to) & 0x7fff7fff); bytes -= 4) { src += 4; to += 2; }
            u32 v = src[0] | (src[1] & 0x7fu) << 8;
            if (*to != v) { *to = (u16)v; new_cgram |= 1u << (((u8 *)to - ppu.cgram) >> 4); }
            bytes -= 2;
            src += 2;
            to++;
        }
        r.cg_latch = src[-2];
    } else while (bytes--) ppu_write(0x22, *src++);
}

/* A column of a map: 32 words on each time. */
THUMB void ppu_dma_vram_down(const u8 *src, u32 bytes)
{
    u32 a = r.vmadd;
    for (; bytes; bytes -= 2, src += 2, a += 32) {
        u32 at = a * 2 & 0xffff, v = src[0] | (u32)src[1] << 8;
        u16 *to = (u16 *)(vram + at);
        if (*to == v) continue;
        if (has_copies(at)) forget_copies(at, 2);
        *to = (u16)v;
        vram_new[at >> 10] |= 1u << (at >> 5 & 31);
    }
    r.vmadd = (u16)a;
}

/* The same byte to the low or the high bytes of `count` words, from word `a` on, every `step` words. */
THUMB static void fill_half(u32 a, u32 step, u32 high, u32 v, u32 count)
{
    if (!count) return;
    if (has_copies(a * 2) || count > 1) forget_copies(0, 0x10000);
    if (step == 1 && !(a & 1)) {                /* two words at a time */
        u32 both = v * 0x00010001u << 8 * high, keep = high ? 0x00ff00ff : 0xff00ff00;
        for (; count >= 2; count -= 2, a += 2) {
            u32 *to = (u32 *)(vram + (a * 2 & 0xffff)), now = (*to & keep) | both;
            if (*to == now) continue;
            *to = now;
            vram_new[a >> 9 & 63] |= 1u << (a >> 4 & 31);
        }
    }
    for (; count--; a += step) {
        u32 at = (a * 2 & 0xffff) + high;
        if (vram[at] == v) continue;
        vram[at] = (u8)v;
        vram_new[at >> 10] |= 1u << (at >> 5 & 31);
    }
}

/* Only the low or the high bytes of the words, all from one place or from one after the other. */
THUMB void ppu_dma_vram_half(int high, const u8 *src, int step, u32 bytes)
{
    u32 a = (r.vmadd * 2u + (u32)high) & 0xffff, shift = high ? 8 : 0, mask = 0xff00ffu << shift;
    r.vmadd = (u16)(r.vmadd + bytes);
    for (;;) {
        u32 alone = ((0u - (a & 30)) & 30) >> 1;        /* up to the next 16 words of video memory */
        if (bytes < alone + 16) alone = bytes;
        bytes -= alone;
        for (; alone; alone--, a = (a + 2) & 0xffff, src += step) vram_store(a, *src);
        if (!bytes) break;
        do {                                            /* 16 words at once: games clear whole maps this way */
            u32 piece = a & ~31u, *w = (u32 *)(vram + piece), differ = 0;
            if (step) {
                for (u32 *end = w + 8; w < end; w++, src += 2) {
                    u32 old = *w, v = (old & ~mask) | ((u32)src[0] | (u32)src[1] << 16) << shift;
                    if (v != old) { *w = v; differ = 1; }
                }
            } else {
                u32 same = (*src * 0x10001u) << shift;
                for (u32 *end = w + 8; w < end; w++) {
                    u32 old = *w;
                    if ((old & mask) != same) { *w = (old & ~mask) | same; differ = 1; }
                }
            }
            if (differ) {
                if (has_copies(piece)) forget_copies(piece, 32);
                vram_new[piece >> 10] |= 1u << (piece >> 5 & 31);
            }
            a = (a + 32) & 0xffff;
            bytes -= 16;
        } while (bytes >= 16);
    }
}

/* A transfer of one byte, `n` times, to register $2118 or $2119 and the one after it in turn: the games' lists of pieces
 * have such runs.  Returns 0 if $2115 asks for something unusual. */
THUMB int ppu_dma_vram_run(u32 reg, u32 v, u32 n)
{
    static const u8 by[4] = {1, 32, 128, 128};
    u32 mode = ppu.reg[0x15], step = by[mode & 3], a = r.vmadd, first = (n + 1) / 2, second = n / 2;
    if (mode & 0x0c || !n) return 0;
    if (reg == 0x18) {
        fill_half(a, step, 0, v, first);
        if (mode & 0x80) {                      /* on after the high byte */
            fill_half(a, step, 1, v, second);
            r.vmadd = (u16)(a + second * step);
        } else {                                /* on after the low byte: the high byte is that of the next word */
            fill_half(a + step, step, 1, v, second);
            r.vmadd = (u16)(a + first * step);
        }
        ppu.reg[0x18] = (u8)v;
        if (second) ppu.reg[0x19] = (u8)v;
    } else {                                    /* $2119, and $211A, which is not about video memory */
        if (mode & 0x80) {
            fill_half(a, step, 1, v, first);
            r.vmadd = (u16)(a + first * step);
        } else
            fill_half(a, step, 1, v, 1);
        ppu.reg[0x19] = (u8)v;
        if (second) ppu_write(0x1a, v);
    }
    return 1;
}


COLD u32 ppu_read(u32 n, int pal)
{
    u32 v;
    int p = (s16)mode7_now.m[0] * (int8_t)(mode7_now.m[1] >> 8);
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
u8 light[32];
u32 lit = 99;

u32 clock_now(void)
{
    u32 hi, lo;
    do { hi = REG16(0x10c); lo = REG16(0x108); } while (hi != REG16(0x10c));
    return hi << 16 | lo;
}

COLD void video_start(void)
{
    *(void (*volatile *)(void))0x03007ffc = interrupt;
    stop_lines();
    REG16(4) = 8;                       /* interrupts at each vertical blank, and at the lines on_line() asks for */
    REG16(0x200) = 5;
    REG16(0x208) = 1;
}

struct Ready ready __attribute__((section(".ewram")));

u32 *room_for(u32 to, u32 words)
{
    u32 *p = ready.data + ready.words;
    ready.to[ready.num++] = to | words << 20;
    ready.words += words;
    return p;
}

/* In the vertical blank.  All pieces have 8 or 16 words. */
void put_ready(void)
{
    const u32 *from = ready.data;
    for (u32 k = 0; k < ready.num; k++) {
        volatile u32 *to = VIDEO32(ready.to[k] & 0xfffff);
        for (u32 n = ready.to[k] >> 23; n--; )
            __asm__ volatile("ldmia %0!, {r3-r10}\n\tstmia %1!, {r3-r10}" : "+r"(from), "+r"(to)
                             : : "r3", "r4", "r5", "r6", "r7", "r8", "r9", "r10", "memory");
    }
    ready.num = ready.words = 0;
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

volatile u32 picture_waits;
static struct { int done, menu, lit; u32 time; } coming;

/* In the vertical blank. */
THUMB void hand_over(void)
{
    u32 t = clock_now();
    stop_lines();
    if (!coming.done || !coming.lit) nothing();
    REG16(0x50) = 0;                        /* no blending */
    if (coming.done) (coming.menu ? show_menu : show_mode1)(coming.lit);    /* what a game loads behind a black screen, too */
    coming.time = clock_now() - t;
    picture_waits = 0;
}

/* Prepares a picture.  The interrupt at the next vertical blank puts it up, while the game goes on. */
THUMB u32 video_show(void)
{
    static int last_mode;
    while (picture_waits) ;                 /* the last one is still to come */
    u32 bright = frame_reg[0] & 15, t = clock_now(), work;
    int new_light, done = 0, mode = frame_reg[5] & 7;
    if (frame_reg[0] & 0x80) bright = 0;
    affine = 0;
    for (u32 k = 0; k < num_sets && mode != 3; k++) affine |= is_mode7(k);
    if (affine) mode = 1;
    if (mode == 1 || mode == 2) bright = picture_light();
    if ((new_light = bright != lit)) {
        lit = bright;
        for (u32 k = 0; k < 32; k++) light[k] = (u8)((k * bright + 7) / 15);
    }
    choose_view();
    if (test_view.on) { view.top = (int)test_view.top; view.left = 8; view.bar_rows = view.bar_text = view.year = view.low_rows = view.high_rows = view.pin_num = view.box = view.box_text = view.groups = view.sides = 0; view.rows = view.text_rows = 0; view.move = 0; view.sprites_up = view.text_down = 0; }
    if ((mode == 3) != (last_mode == 3)) {            /* the other one used the GBA's video memory differently */
        all_vram_new();
        new_light = 1;
    }
    last_mode = mode;
    if (mode == 1 || mode == 2) done = prepare_mode1(new_light);
    if (mode == 3) done = prepare_menu(new_light);
    coming.done = done;
    coming.menu = mode == 3;
    coming.lit = bright != 0;
    work = clock_now() - t;
    if (done == 1) {
        picture_waits = 1;
        if (sound_by_game) while (picture_waits) ;      /* the tests look at every picture */
        return work + coming.time;
    }
    wait_for_blank();
    hand_over();
    return work + coming.time;
}
