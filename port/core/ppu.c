/* The picture: registers $2100-$213F and a renderer that draws one scanline at
 * a time, so that changes made part-way down the screen show where they should.
 *
 * Covers what the five games use: background modes 0-4 and 7, offset-per-tile,
 * sprites with their per-line limits, windows, colour math, mosaic, brightness.
 * The 512-pixel modes 5 and 6 are not drawn. */
#include <string.h>
#include "snes.h"

Ppu ppu;
u16 ppu_frame[240][256];             /* 0RRRRRGGGGGBBBBB, row 0 is line 1 */

static struct {
    u16 vmadd, vread, oamadd, cgadd;
    u8 cg_latch, oam_latch, m7_latch, bg_latch, bgh_latch;
    u16 hofs[4], vofs[4], m7hofs, m7vofs;
    u16 m7[6];                       /* A B C D X Y */
    u8 fixed[3];                     /* fixed colour: red, green, blue */
    u16 ophct, opvct;
    u8 oph_hi, opv_hi;
} r;

int ppu_height(void) { return ppu.reg[0x33] & 4 ? 239 : 224; }

void ppu_reset(void)
{
    memset(&ppu, 0, sizeof ppu);
    memset(&r, 0, sizeof r);
    memset(ppu_frame, 0, sizeof ppu_frame);
}

void ppu_vblank(void)
{
    if (!(ppu.reg[0] & 0x80)) r.oamadd = ((ppu.reg[2] | ppu.reg[3] << 8) & 0x1ff) << 1;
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
    static const u8 step[4] = {1, 32, 128, 128};
    if ((ppu.reg[0x15] >> 7) == high) r.vmadd += step[ppu.reg[0x15] & 3];
}

static void vram_prefetch(void)
{
    u32 a = vram_index();
    r.vread = ppu.vram[a] | ppu.vram[a + 1] << 8;
}

void ppu_write(u32 n, u32 v)
{
    ppu.reg[n] = (u8)v;
    switch (n) {
    case 0x02: case 0x03:
        r.oamadd = ((ppu.reg[2] | ppu.reg[3] << 8) & 0x1ff) << 1;
        break;
    case 0x04:
        if (r.oamadd >= 0x200) ppu.oam[0x200 | (r.oamadd & 0x1f)] = (u8)v;
        else if (r.oamadd & 1) {
            ppu.oam[r.oamadd - 1] = r.oam_latch;
            ppu.oam[r.oamadd] = (u8)v;
        } else r.oam_latch = (u8)v;
        r.oamadd = (r.oamadd + 1) & 0x3ff;
        break;
    case 0x0d: case 0x0f: case 0x11: case 0x13:
        if (n == 0x0d) { r.m7hofs = (u16)(v << 8 | r.m7_latch); r.m7_latch = (u8)v; }
        r.hofs[(n - 0x0d) / 2] = (u16)(v << 8 | (r.bg_latch & ~7) | (r.bgh_latch & 7));
        r.bg_latch = r.bgh_latch = (u8)v;
        break;
    case 0x0e: case 0x10: case 0x12: case 0x14:
        if (n == 0x0e) { r.m7vofs = (u16)(v << 8 | r.m7_latch); r.m7_latch = (u8)v; }
        r.vofs[(n - 0x0e) / 2] = (u16)(v << 8 | r.bg_latch);
        r.bg_latch = (u8)v;
        break;
    case 0x16: r.vmadd = (u16)((r.vmadd & 0xff00) | v); vram_prefetch(); break;
    case 0x17: r.vmadd = (u16)((r.vmadd & 0xff) | v << 8); vram_prefetch(); break;
    case 0x18: ppu.vram[vram_index()] = (u8)v; vram_step(0); break;
    case 0x19: ppu.vram[vram_index() + 1] = (u8)v; vram_step(1); break;
    case 0x1b: case 0x1c: case 0x1d: case 0x1e: case 0x1f: case 0x20:
        r.m7[n - 0x1b] = (u16)(v << 8 | r.m7_latch);
        r.m7_latch = (u8)v;
        break;
    case 0x21: r.cgadd = (u16)(v << 1); break;
    case 0x22:
        if (r.cgadd & 1) {
            ppu.cgram[r.cgadd - 1] = r.cg_latch;
            ppu.cgram[r.cgadd] = v & 0x7f;
        } else r.cg_latch = (u8)v;
        r.cgadd = (r.cgadd + 1) & 0x1ff;
        break;
    case 0x32:
        for (int k = 0; k < 3; k++) if (v >> (5 + k) & 1) r.fixed[k] = v & 31;
        break;
    }
}

void ppu_latch_counters(u32 dot, u32 line)
{
    r.ophct = (u16)dot;
    r.opvct = (u16)line;
}

/* Returns 0x100 for registers that drive nothing onto the bus. */
u32 ppu_read(u32 n, int pal)
{
    u32 v;
    int p = (int16_t)r.m7[0] * (int8_t)(r.m7[1] >> 8);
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

/* ---------------------------------------------------------------- layers */
enum { BG1, BG2, BG3, BG4, OBJ, BACKDROP };

typedef struct { u16 color; u8 depth, layer, math; } Pixel;
static Pixel screen[2][256];                   /* main, sub */

/* One layer's line before windows and priorities: palette index 0 = clear. */
typedef struct { u8 index[256], prio[256]; u16 direct[256]; int is_direct; } Line;

static u32 cg(u32 i) { return ppu.cgram[i * 2] | ppu.cgram[i * 2 + 1] << 8; }
static u32 vram16(u32 a) { a &= 0xfffe; return ppu.vram[a] | ppu.vram[a + 1] << 8; }

/* Map entry for a tile position; map is $2107-$210A. */
static u32 map_entry(u32 map, u32 tx, u32 ty)
{
    u32 a = (map & 0xfc) << 9;
    a += (ty & 31) << 6 | (tx & 31) << 1;
    if ((map & 1) && (tx & 32)) a += 0x800;
    if ((map & 2) && (ty & 32)) a += map & 1 ? 0x1000 : 0x800;
    return vram16(a);
}

/* Eight pixels of one tile row as indexes, left to right. */
static void tile_row(u32 addr, int bpp, int xflip, u8 *out)
{
    u8 plane[8];
    for (int k = 0; k < bpp; k += 2) {
        u32 a = addr + (u32)k * 8;
        plane[k] = ppu.vram[a & 0xffff];
        plane[k + 1] = ppu.vram[(a + 1) & 0xffff];
    }
    for (int x = 0; x < 8; x++) {
        int bit = xflip ? x : 7 - x, v = 0;
        for (int k = 0; k < bpp; k++) v |= (plane[k] >> bit & 1) << k;
        out[x] = (u8)v;
    }
}

static void bg_line(Line *l, int bg, int mode, int line)
{
    static const u8 depth[5][4] = {{2, 2, 2, 2}, {4, 4, 2, 0}, {4, 4, 0, 0}, {8, 4, 0, 0}, {8, 2, 0, 0}};
    int bpp = depth[mode][bg], big = ppu.reg[5] >> (4 + bg) & 1;
    int mosaic = ppu.reg[6] >> bg & 1 ? (ppu.reg[6] >> 4) + 1 : 1;
    int opt = mode == 2 || mode == 4;
    u32 map = ppu.reg[7 + bg], chr = (u32)(ppu.reg[0x0b + bg / 2] >> (bg & 1) * 4 & 15) << 13;
    u32 y0 = (u32)(line - (line - 1) % mosaic), last = ~0u;
    int size = big ? 16 : 8;
    u8 row[8];
    u32 entry = 0;

    l->is_direct = bpp == 8 && (ppu.reg[0x30] & 1);
    for (int x = 0; x < 256; x++) {
        if (x % mosaic) {
            l->index[x] = l->index[x - 1];
            l->prio[x] = l->prio[x - 1];
            l->direct[x] = l->direct[x - 1];
            continue;
        }
        u32 h = r.hofs[bg], v = r.vofs[bg];
        if (opt) {                              /* BG3 holds scroll values per column */
            int col = (x + (int)(h & 7)) >> 3;
            if (col) {
                u32 bit = bg ? 0x4000 : 0x2000, tx = (u32)(col - 1) + ((r.hofs[2] & 0x3ff) >> 3);
                u32 ty = (r.vofs[2] & 0x3ff) >> 3;
                u32 a = map_entry(ppu.reg[9], tx, ty);
                if (mode == 2) {
                    u32 b = map_entry(ppu.reg[9], tx, ty + 1);
                    if (a & bit) h = (a & 0x3f8) | (h & 7);
                    if (b & bit) v = b & 0x3ff;
                } else if (a & bit) {
                    if (a & 0x8000) v = a & 0x3ff; else h = (a & 0x3f8) | (h & 7);
                }
            }
        }
        u32 px = ((u32)x + h) & 0x3ff, py = (y0 + v) & 0x3ff;
        u32 key = (px >> 3) << 16 | py;
        if (key != last) {
            last = key;
            entry = map_entry(map, px / (u32)size, py / (u32)size);
            u32 fx = entry >> 14 & 1, fy = entry >> 15, n = entry & 0x3ff;
            if (big) n += ((px >> 3 & 1) ^ fx) + ((py >> 3 & 1) ^ fy) * 16;
            u32 fine = fy ? 7 - (py & 7) : py & 7;
            tile_row(chr + (n & 0x3ff) * (u32)bpp * 8 + fine * 2, bpp, (int)fx, row);
        }
        u32 c = row[px & 7], pal = entry >> 10 & 7;
        l->prio[x] = entry >> 13 & 1;
        if (l->is_direct)
            l->direct[x] = (u16)((c & 7) << 2 | (pal & 1) << 1 | (c & 0x38) << 4 | (pal & 2) << 5
                                 | (c & 0xc0) << 7 | (pal & 4) << 10);
        if (!c || bpp == 8) l->index[x] = (u8)c;
        else l->index[x] = (u8)(c + (pal << bpp) + (mode == 0 ? (u32)bg * 32 : 0));
    }
}

static int sign13(u32 v) { return (int)(v << 19) >> 19; }
static int clip10(int v) { return v & 0x2000 ? v | ~0x3ff : v & 0x3ff; }

static void mode7_line(Line *l, Line *ext, int line)
{
    int sel = ppu.reg[0x1a], a = (int16_t)r.m7[0], b = (int16_t)r.m7[1];
    int c = (int16_t)r.m7[2], d = (int16_t)r.m7[3], cx = sign13(r.m7[4]), cy = sign13(r.m7[5]);
    int mosaic = ppu.reg[6] & 1 ? (ppu.reg[6] >> 4) + 1 : 1;
    int y = line - (line - 1) % mosaic;
    if (sel & 2) y = 255 - y;
    int h = clip10(sign13(r.m7hofs) - cx), v = clip10(sign13(r.m7vofs) - cy);
    int px = ((a * h) & ~63) + ((b * v) & ~63) + ((b * y) & ~63) + cx * 256;
    int py = ((c * h) & ~63) + ((d * v) & ~63) + ((d * y) & ~63) + cy * 256;

    l->is_direct = ppu.reg[0x30] & 1;
    ext->is_direct = 0;
    for (int x = 0; x < 256; x++) {
        int sx = x - x % mosaic;
        if (sel & 1) sx = 255 - sx;
        int tx = (px + a * sx) >> 8, ty = (py + c * sx) >> 8, tile;
        u8 p = 0;
        int outside = (tx | ty) & ~1023;
        if (outside && (sel >> 6) == 2) tile = -1;
        else if (outside && (sel >> 6) == 3) tile = 0;
        else tile = ppu.vram[(ty >> 3 & 127) * 256 + (tx >> 3 & 127) * 2];
        if (tile >= 0) p = ppu.vram[tile * 128 + (ty & 7) * 16 + (tx & 7) * 2 + 1];
        l->index[x] = p;
        l->prio[x] = 0;
        l->direct[x] = (u16)((p & 7) << 2 | (p & 0x38) << 4 | (p & 0xc0) << 7);
        ext->index[x] = p & 127;
        ext->prio[x] = p >> 7;
    }
}

static void obj_line(Line *l, int line)
{
    static const u8 sizes[8][4] = {{8, 8, 16, 16}, {8, 8, 32, 32}, {8, 8, 64, 64}, {16, 16, 32, 32},
                                   {16, 16, 64, 64}, {32, 32, 64, 64}, {16, 32, 32, 64}, {16, 32, 32, 32}};
    const u8 *sz = sizes[ppu.reg[1] >> 5];
    u32 base = (u32)(ppu.reg[1] & 7) << 14, gap = ((u32)(ppu.reg[1] >> 3 & 3) + 1) << 13;
    int first = ppu.reg[3] & 0x80 ? ppu.reg[2] >> 1 : 0, y = line - 1, found = 0, tiles = 0;
    u8 list[32], row[8];

    memset(l->index, 0, sizeof l->index);
    l->is_direct = 0;
    for (int k = 0; k < 128 && found < 32; k++) {
        int n = (first + k) & 127, hi = ppu.oam[0x200 + n / 4] >> (n & 3) * 2;
        int w = sz[hi & 2], ht = sz[(hi & 2) + 1];
        int x = ppu.oam[n * 4] - (hi & 1) * 256;
        if (((y - ppu.oam[n * 4 + 1]) & 255) < ht && (x > -w || x == -256)) list[found++] = (u8)n;
    }
    while (found--) {                           /* the last one found is drawn first */
        int n = list[found], hi = ppu.oam[0x200 + n / 4] >> (n & 3) * 2;
        int w = sz[hi & 2], ht = sz[(hi & 2) + 1];
        int x = ppu.oam[n * 4] - (hi & 1) * 256, at = ppu.oam[n * 4 + 3];
        int dy = (y - ppu.oam[n * 4 + 1]) & 255;
        if (at & 0x80) dy = w == ht ? ht - 1 - dy : dy < w ? w - 1 - dy : w + (w - 1) - (dy - w);
        u32 name = ppu.oam[n * 4 + 2], table = at & 1 ? base + gap : base;
        for (int col = 0; col < w / 8; col++) {
            int left = x + col * 8;
            if (left <= -8 || left >= 256) continue;
            if (++tiles > 34) return;
            u32 c = (u32)(at & 0x40 ? w / 8 - 1 - col : col);
            u32 t = ((name + c) & 15) | ((name + ((u32)dy >> 3) * 16) & 0xf0);
            tile_row(table + t * 32 + ((u32)dy & 7) * 2, 4, at >> 6 & 1, row);
            for (int k = 0; k < 8; k++)
                if (row[k] && left + k >= 0 && left + k < 256) {
                    l->index[left + k] = (u8)(128 + (at >> 1 & 7) * 16 + row[k]);
                    l->prio[left + k] = at >> 4 & 3;
                }
        }
    }
}

/* ---------------------------------------------------------------- windows */
/* Fills out[] with 1 where a layer's (or the colour) window applies. */
static void window_mask(int sel, int logic, u8 *out)
{
    for (int x = 0; x < 256; x++) {
        int w1 = x >= ppu.reg[0x26] && x <= ppu.reg[0x27], w2 = x >= ppu.reg[0x28] && x <= ppu.reg[0x29];
        w1 ^= sel & 1;
        w2 ^= sel >> 2 & 1;
        switch (sel & 10) {
        case 0: out[x] = 0; break;
        case 2: out[x] = (u8)w1; break;
        case 8: out[x] = (u8)w2; break;
        default: out[x] = (u8)(logic == 0 ? w1 | w2 : logic == 1 ? w1 & w2 : logic == 2 ? w1 ^ w2 : !(w1 ^ w2));
        }
    }
}

static void put_layer(const Line *l, int layer, const u8 *depth)
{
    int sel = ppu.reg[0x23 + layer / 2] >> (layer & 1) * 4 & 15;
    int logic = layer == OBJ ? ppu.reg[0x2b] & 3 : ppu.reg[0x2a] >> layer * 2 & 3;
    int have = 0, math = ppu.reg[0x31] >> layer & 1;
    u8 mask[256];

    for (int s = 0; s < 2; s++) {
        if (!(ppu.reg[0x2c + s] >> layer & 1)) continue;
        int use = ppu.reg[0x2e + s] >> layer & 1;
        if (use && !have) { window_mask(sel, logic, mask); have = 1; }
        for (int x = 0; x < 256; x++) {
            u32 i = l->index[x];
            Pixel *p = &screen[s][x];
            if (!i || (use && mask[x]) || depth[l->prio[x]] <= p->depth) continue;
            p->color = l->is_direct ? l->direct[x] : (u16)cg(i);
            p->depth = depth[l->prio[x]];
            p->layer = (u8)layer;
            p->math = (u8)(math && (layer != OBJ || i >= 192));
        }
    }
}

/* ---------------------------------------------------------------- one line */
/* For the comparison tools: make two roundings as snes9x does.  The console
 * dims the finished picture, snes9x the colours before it adds them.  And
 * snes9x's green has a sixth bit, a copy of the top one, that can carry when two
 * colours are averaged. */
int ppu_like_snes9x;

static u32 blend(u32 a, u32 b, int sub, int half, int most)
{
    u32 out = 0;
    for (int k = 0; k < 15; k += 5) {
        int p = a >> k & 31, q = b >> k & 31, v = sub ? p - q : p + q;
        if (v < 0) v = 0;
        if (half) v = (v + (ppu_like_snes9x && k == 5 && !sub && p & q & 16 ? 1 : 0)) >> 1;
        if (v > most) v = most;
        out |= (u32)v << k;
    }
    return out;
}

int ppu_draw = 1;                                 /* 0: leave the picture out, for speed */

static u32 dim(u32 c, u32 bright)
{
    if (bright == 15) return c;
    return ((c & 31) * bright + 7) / 15 | ((c >> 5 & 31) * bright + 7) / 15 << 5
        | ((c >> 10 & 31) * bright + 7) / 15 << 10;
}

void ppu_render_line(int line)
{
    if (!ppu_draw) return;
    /* Depth of each layer by priority bit; larger is nearer. */
    static const u8 obj_depth[4] = {3, 6, 9, 12};
    static const u8 low[4][2] = {{8, 11}, {7, 10}, {2, 5}, {1, 4}};     /* modes 0 and 1 */
    static const u8 high[2][2] = {{5, 11}, {2, 8}};                     /* modes 2 to 4 */
    static const u8 bg3_front[2] = {2, 13}, seven[2] = {4, 4}, seven_ext[2] = {2, 8};
    u16 *out = ppu_frame[line - 1];
    int bright = ppu.reg[0] & 15, mode = ppu.reg[5] & 7;
    u8 any = ppu.reg[0x2c] | ppu.reg[0x2d];
    Line l, ext;

    if (ppu.reg[0] & 0x80 || !bright) { memset(out, 0, sizeof ppu_frame[0]); return; }

    u32 fixed = r.fixed[0] | (u32)r.fixed[1] << 5 | (u32)r.fixed[2] << 10;
    for (int x = 0; x < 256; x++) {
        screen[0][x] = (Pixel){(u16)cg(0), 0, BACKDROP, ppu.reg[0x31] >> 5 & 1};
        screen[1][x] = (Pixel){(u16)fixed, 0, BACKDROP, 0};
    }
    if (mode == 7) {
        if (any & 3) {
            mode7_line(&l, &ext, line);
            if (any & 1) put_layer(&l, BG1, seven);
            if ((any & 2) && (ppu.reg[0x33] & 0x40)) put_layer(&ext, BG2, seven_ext);
        }
    } else if (mode < 5) {
        int layers = mode == 0 ? 4 : mode == 1 ? 3 : 2;
        for (int bg = 0; bg < layers; bg++) {
            if (!(any >> bg & 1)) continue;
            bg_line(&l, bg, mode, line);
            put_layer(&l, bg, mode > 1 ? high[bg] : mode == 1 && bg == BG3 && (ppu.reg[5] & 8) ? bg3_front : low[bg]);
        }
    }
    if (any & 0x10) { obj_line(&l, line); put_layer(&l, OBJ, obj_depth); }

    u8 cwin[256];
    int sel = ppu.reg[0x30], op = ppu.reg[0x31];
    window_mask(ppu.reg[0x25] >> 4, ppu.reg[0x2b] >> 2 & 3, cwin);
    for (int x = 0; x < 256; x++) {
        static const u8 region[4][2] = {{0, 0}, {1, 0}, {0, 1}, {1, 1}};    /* never, outside, inside, always */
        int black = region[sel >> 6][cwin[x]], skip = region[sel >> 4 & 3][cwin[x]];
        const Pixel *m = &screen[0][x], *s = &screen[1][x];
        u32 c = black ? 0 : m->color, other = sel & 2 ? s->color : fixed;
        if (ppu_like_snes9x) { c = dim(c, (u32)bright); other = dim(other, (u32)bright); }
        if (m->math && !skip) {
            int from_sub = sel & 2, half = (op & 0x40) && !black && !(from_sub && s->layer == BACKDROP);
            c = blend(c, other, op >> 7, half, ppu_like_snes9x ? (int)dim(31, (u32)bright) : 31);
        }
        if (!ppu_like_snes9x) c = dim(c, (u32)bright);
        out[x] = (u16)((c & 31) << 10 | (c & 0x3e0) | c >> 10);
    }
}
