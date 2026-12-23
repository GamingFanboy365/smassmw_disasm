/* Picture registers for the speed test: they keep their values and the console's video memory is
 * stored in the GBA's, unconverted.  Nothing is drawn. */
#include "../core/snes.h"

Ppu ppu;
int ppu_draw;
static struct {
    u16 oamadd, vmadd, vread, cgadd, m7a, ophct, opvct;
    u8 oam_latch, cg_latch, m7b, m7_latch, oph_hi, opv_hi;
} r;

#define VRAM ((volatile u16 *)0x06000000)      /* no byte writes there */

void ppu_reset(void) { ppu.reg[0] = 0x80; }
void ppu_vblank(void)
{
    if (!(ppu.reg[0] & 0x80)) r.oamadd = ((ppu.reg[2] | ppu.reg[3] << 8) & 0x1ff) << 1;
}
void ppu_render_line(int line) { (void)line; }
void ppu_latch_counters(u32 dot, u32 line) { r.ophct = (u16)dot; r.opvct = (u16)line; }

static u32 vram_word(void)
{
    u32 a = r.vmadd;
    switch (ppu.reg[0x15] >> 2 & 3) {
    case 1: a = (a & 0xff00) | (a << 3 & 0xf8) | (a >> 5 & 7); break;
    case 2: a = (a & 0xfe00) | (a << 3 & 0x1f8) | (a >> 6 & 7); break;
    case 3: a = (a & 0xfc00) | (a << 3 & 0x3f8) | (a >> 7 & 7); break;
    }
    return a & 0x7fff;
}

static void step(int high)
{
    static const u8 by[4] = {1, 32, 128, 128};
    if ((ppu.reg[0x15] >> 7) == high) r.vmadd += by[ppu.reg[0x15] & 3];
}

void ppu_write(u32 n, u32 v)
{
    u32 a;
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
    case 0x16: r.vmadd = (u16)((r.vmadd & 0xff00) | v); r.vread = VRAM[vram_word()]; break;
    case 0x17: r.vmadd = (u16)((r.vmadd & 0xff) | v << 8); r.vread = VRAM[vram_word()]; break;
    case 0x18: a = vram_word(); VRAM[a] = (u16)((VRAM[a] & 0xff00) | v); step(0); break;
    case 0x19: a = vram_word(); VRAM[a] = (u16)((VRAM[a] & 0xff) | v << 8); step(1); break;
    case 0x1b: r.m7a = (u16)(v << 8 | r.m7_latch); r.m7_latch = (u8)v; break;
    case 0x1c: r.m7b = (u8)v; r.m7_latch = (u8)v; break;
    case 0x0d: case 0x0e: case 0x1d: case 0x1e: case 0x1f: case 0x20: r.m7_latch = (u8)v; break;
    case 0x21: r.cgadd = (u16)(v << 1); break;
    case 0x22:
        if (r.cgadd & 1) {
            ppu.cgram[r.cgadd - 1] = r.cg_latch;
            ppu.cgram[r.cgadd] = v & 0x7f;
        } else r.cg_latch = (u8)v;
        r.cgadd = (r.cgadd + 1) & 0x1ff;
        break;
    }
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
    case 0x39: v = r.vread & 255; if (!(ppu.reg[0x15] & 0x80)) r.vread = VRAM[vram_word()]; step(0); return v;
    case 0x3a: v = r.vread >> 8; if (ppu.reg[0x15] & 0x80) r.vread = VRAM[vram_word()]; step(1); return v;
    case 0x3b: v = ppu.cgram[r.cgadd]; r.cgadd = (r.cgadd + 1) & 0x1ff; return v;
    case 0x3c: v = r.oph_hi ? r.ophct >> 8 : r.ophct & 255; r.oph_hi ^= 1; return v;
    case 0x3d: v = r.opv_hi ? r.opvct >> 8 : r.opvct & 255; r.opv_hi ^= 1; return v;
    case 0x3e: return 1;
    case 0x3f: r.oph_hi = r.opv_hi = 0; return pal ? 0x13 : 0x03;
    }
    return 0x100;
}

/* No sound chip in the test. */
u8 dsp_regs[128];
void dsp_reset(void) {}
void dsp_tick(void) {}
void dsp_write(u32 reg, u32 v) { dsp_regs[reg & 127] = (u8)v; }
