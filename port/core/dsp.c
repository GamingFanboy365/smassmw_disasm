/* The sound chip (S-DSP): eight voices, noise and echo, mixed to 32000 stereo
 * samples per second.  Written from the hardware documentation in "Fullsnes"
 * (Martin Korth): formulas, tables and the chart of which register is read in
 * which of the 32 cycles of a sample.  dsp_tick() does one such cycle.
 *
 * Samples are kept as 16-bit numbers with bit 0 clear (the chip has 15 bits). */
#include <string.h>
#include "snes.h"

enum { MVOLL = 0x0c, MVOLR = 0x1c, EVOLL = 0x2c, EVOLR = 0x3c, KON = 0x4c, KOFF = 0x5c, FLG = 0x6c,
       ENDX = 0x7c, EFB = 0x0d, PMON = 0x2d, NON = 0x3d, EON = 0x4d, DIR = 0x5d, ESA = 0x6d, EDL = 0x7d };
enum { VOLL, VOLR, PITCHL, PITCHH, SRCN, ADSR1, ADSR2, GAIN, ENVX, OUTX, FIR = 0x0f };
enum { RELEASE, ATTACK, DECAY, SUSTAIN };

#define DSP_PHASE 2             /* cycle of the sample at power-on, see spc700.c */

u8 dsp_regs[128];

static const s16 gauss[512] = {
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    1,1,1,1,1,1,1,1,1,1,1,2,2,2,2,2,
    2,2,3,3,3,3,3,4,4,4,4,4,5,5,5,5,
    6,6,6,6,7,7,7,8,8,8,9,9,9,10,10,10,
    11,11,11,12,12,13,13,14,14,15,15,15,16,16,17,17,
    18,19,19,20,20,21,21,22,23,23,24,24,25,26,27,27,
    28,29,29,30,31,32,32,33,34,35,36,36,37,38,39,40,
    41,42,43,44,45,46,47,48,49,50,51,52,53,54,55,56,
    58,59,60,61,62,64,65,66,67,69,70,71,73,74,76,77,
    78,80,81,83,84,86,87,89,90,92,94,95,97,99,100,102,
    104,106,107,109,111,113,115,117,118,120,122,124,126,128,130,132,
    134,137,139,141,143,145,147,150,152,154,156,159,161,163,166,168,
    171,173,175,178,180,183,186,188,191,193,196,199,201,204,207,210,
    212,215,218,221,224,227,230,233,236,239,242,245,248,251,254,257,
    260,263,267,270,273,276,280,283,286,290,293,297,300,304,307,311,
    314,318,321,325,328,332,336,339,343,347,351,354,358,362,366,370,
    374,378,381,385,389,393,397,401,405,410,414,418,422,426,430,434,
    439,443,447,451,456,460,464,469,473,477,482,486,491,495,499,504,
    508,513,517,522,527,531,536,540,545,550,554,559,563,568,573,577,
    582,587,592,596,601,606,611,615,620,625,630,635,640,644,649,654,
    659,664,669,674,678,683,688,693,698,703,708,713,718,723,728,732,
    737,742,747,752,757,762,767,772,777,782,787,792,797,802,806,811,
    816,821,826,831,836,841,846,851,855,860,865,870,875,880,884,889,
    894,899,904,908,913,918,923,927,932,937,941,946,951,955,960,965,
    969,974,978,983,988,992,997,1001,1005,1010,1014,1019,1023,1027,1032,1036,
    1040,1045,1049,1053,1057,1061,1066,1070,1074,1078,1082,1086,1090,1094,1098,1102,
    1106,1109,1113,1117,1121,1125,1128,1132,1136,1139,1143,1146,1150,1153,1157,1160,
    1164,1167,1170,1174,1177,1180,1183,1186,1190,1193,1196,1199,1202,1205,1207,1210,
    1213,1216,1219,1221,1224,1227,1229,1232,1234,1237,1239,1241,1244,1246,1248,1251,
    1253,1255,1257,1259,1261,1263,1265,1267,1269,1270,1272,1274,1275,1277,1279,1280,
    1282,1283,1284,1286,1287,1288,1290,1291,1292,1293,1294,1295,1296,1297,1297,1298,
    1299,1300,1300,1301,1302,1302,1303,1303,1303,1304,1304,1304,1304,1304,1305,1305,
};

/* Samples per step for each rate, and where in the common counter it steps. */
static const u16 rate_period[32] = {
    0, 2048, 1536, 1280, 1024, 768, 640, 512, 384, 320, 256, 192, 160, 128, 96, 80,
    64, 48, 40, 32, 24, 20, 16, 12, 10, 8, 6, 5, 4, 3, 2, 1};
static const u16 rate_offset[3] = {536, 0, 1040};
#define COUNTER_SPAN 30720                      /* 2048 * 3 * 5: every period divides it */

static struct Voice {
    s16 ring[12];                               /* last decoded samples */
    int ring_pos;                               /* where the next group of 4 goes */
    int pos;                                    /* pitch counter; bit 12 up: sample in the ring */
    u16 block, entry;                           /* BRR block, directory entry */
    int offset;                                 /* next data byte in the block, 1-7 */
    int start;                                  /* samples left before a new note begins */
    int phase, env, env_raw;
    int out;                                    /* after the envelope */
    u8 srcn, adsr1, header, data;
    int pitch;
    int ended;                                  /* reached a last block */
    u8 envx, outx;
} voice[8];

static struct {
    int tick, counter, second;                  /* second: every other sample, KON/KOFF are looked at */
    int noise;
    int kon_new, kon, koff;
    int mix[2], echo_mix[2], fir_out[2], fir_sum[2], echo_out[2];
    s16 fir[2][8];
    int fir_pos;
    u16 echo_addr;
    int echo_index, echo_length;
    u8 edl;                                     /* 0 until the register is written */
    u8 esa, eon, non, pmon, dir, echo_off;
} d;

static s16 samples[DSP_BUFFER][2];
static unsigned sample_count;

static int clamp16(int v) { return v < -32768 ? -32768 : v > 32767 ? 32767 : v; }
static int sreg(int r) { return (int8_t)dsp_regs[r]; }

static int rate_steps(int rate)
{
    return rate && (d.counter + rate_offset[rate % 3]) % rate_period[rate] == 0;
}

/* ---------------------------------------------------------------- voices */
static void decode4(struct Voice *v)
{
    int shift = v->header >> 4, filter = v->header >> 2 & 3;
    unsigned bits = (unsigned)v->data << 8 | apu_ram[(v->block + v->offset + 1) & 0xffff];
    for (int n = 0; n < 4; n++) {
        int s = (int16_t)(bits << (4 * n)) >> 12;
        s = shift <= 12 ? (s * (1 << shift)) >> 1 : s < 0 ? -2048 : 0;
        int old = v->ring[(v->ring_pos + 11) % 12] >> 1, older = v->ring[(v->ring_pos + 10) % 12] >> 1;
        switch (filter) {
        case 1: s += old + ((-old) >> 4); break;
        case 2: s += old * 2 + ((-old * 3) >> 5) - older + (older >> 4); break;
        case 3: s += old * 2 + ((-old * 13) >> 6) - older + ((older * 3) >> 4); break;
        }
        v->ring[v->ring_pos] = (s16)(clamp16(s) * 2);
        v->ring_pos = (v->ring_pos + 1) % 12;
    }
}

static int interpolate(const struct Voice *v)
{
    int i = v->pos >> 4 & 0xff, p = v->ring_pos + (v->pos >> 12);
    int s = gauss[255 - i] * v->ring[p % 12] >> 11;
    s += gauss[511 - i] * v->ring[(p + 1) % 12] >> 11;
    s += gauss[256 + i] * v->ring[(p + 2) % 12] >> 11;
    s = (s16)s + (gauss[i] * v->ring[(p + 3) % 12] >> 11);
    return clamp16(s) & ~1;
}

static void envelope(struct Voice *v, int reg)
{
    int env = v->env, rate, adsr2 = dsp_regs[reg + ADSR2], gain = dsp_regs[reg + GAIN], level = adsr2;
    if (v->phase == RELEASE) {
        v->env = env > 8 ? env - 8 : 0;
        return;
    }
    if (v->adsr1 & 0x80) {
        if (v->phase == ATTACK) {
            rate = (v->adsr1 & 15) * 2 + 1;
            env += rate == 31 ? 1024 : 32;
        } else {
            env -= ((env - 1) >> 8) + 1;
            rate = v->phase == DECAY ? (v->adsr1 >> 4 & 7) * 2 + 16 : adsr2 & 31;
        }
    } else {
        level = gain;
        rate = gain & 31;
        if (!(gain & 0x80)) { env = gain * 16; rate = 31; }
        else switch (gain >> 5 & 3) {
        case 0: env -= 32; break;
        case 1: env -= ((env - 1) >> 8) + 1; break;
        case 2: env += 32; break;
        case 3: env += (unsigned)v->env_raw >= 0x600 ? 8 : 32; break;
        }
    }
    if (v->phase == DECAY && env >> 8 == level >> 5) v->phase = SUSTAIN;
    v->env_raw = env;
    if (env < 0 || env > 0x7ff) {
        env = env < 0 ? 0 : 0x7ff;
        if (v->phase == ATTACK) v->phase = DECAY;
    }
    if (rate_steps(rate)) v->env = env;
}

static void voice_pitch_high(int n)
{
    voice[n].pitch |= (dsp_regs[n * 16 + PITCHH] & 0x3f) << 8;
}

/* The main work, when the block header is read. */
static void voice_run(int n)
{
    struct Voice *v = &voice[n];
    int reg = n * 16, bit = 1 << n, pitch = v->pitch;

    if (d.pmon & bit & 0xfe) pitch += ((voice[n - 1].out >> 5) * pitch) >> 10;

    v->header = apu_ram[v->block];
    v->data = apu_ram[(v->block + v->offset) & 0xffff];

    if (v->start) {                             /* a new note: 5 samples of preparation */
        if (v->start == 5) {
            v->block = v->entry;
            v->offset = 1;
            v->ring_pos = 0;
            v->header = 0;
        }
        v->env = v->env_raw = 0;
        v->pos = --v->start & 3 ? 0x4000 : 0;   /* decodes three groups in advance */
        pitch = 0;
    }

    int s = d.non & bit ? (s16)(d.noise * 2) : interpolate(v);
    v->out = (s * v->env >> 11) & ~1;
    v->envx = (u8)(v->env >> 4);

    if (dsp_regs[FLG] & 0x80 || (v->header & 3) == 1) {
        v->phase = RELEASE;
        v->env = 0;
    }
    if (d.second) {
        if (d.koff & bit) v->phase = RELEASE;
        if (d.kon & bit) {
            v->start = 5;
            v->phase = ATTACK;
        }
    }
    if (!v->start) envelope(v, reg);
    v->pitch = pitch;
}

static void voice_out(int n, int side)
{
    int s = voice[n].out * sreg(n * 16 + side) >> 7;
    d.mix[side] = clamp16(d.mix[side] + s);
    if (d.eon >> n & 1) d.echo_mix[side] = clamp16(d.echo_mix[side] + s);
}

/* Moves on in the sample data. */
static void voice_advance(int n)
{
    struct Voice *v = &voice[n];
    v->ended = 0;
    if (v->pos >= 0x4000) {
        decode4(v);
        if ((v->offset += 2) >= 9) {
            v->block = (u16)(v->block + 9);
            if (v->header & 1) {
                v->block = v->entry;
                v->ended = 1;
            }
            v->offset = 1;
        }
    }
    v->pos = (v->pos & 0x3fff) + v->pitch;
    if (v->pos > 0x7fff) v->pos = 0x7fff;
}

static void voice_endx(int n)
{
    if (voice[n].ended) dsp_regs[ENDX] |= (u8)(1 << n);
    if (voice[n].start == 5) dsp_regs[ENDX] &= (u8)~(1 << n);
    voice[n].outx = (u8)(voice[n].out >> 8);
}

/* Directory entry (start address for a new note, else the loop address), and
 * the registers read with it. */
static void voice_entry(int n)
{
    struct Voice *v = &voice[n];
    u32 a = (u32)d.dir * 256 + v->srcn * 4 + (v->start ? 0 : 2);
    v->entry = (u16)(apu_ram[a & 0xffff] | apu_ram[(a + 1) & 0xffff] << 8);
    v->pitch = dsp_regs[n * 16 + PITCHL];
    v->adsr1 = dsp_regs[n * 16 + ADSR1];
}

/* ---------------------------------------------------------------- echo */
static void echo_read(int side)
{
    u16 a = (u16)(d.echo_addr + side * 2);
    d.fir[side][d.fir_pos] = (s16)((s16)(apu_ram[a] | apu_ram[(a + 1) & 0xffff] << 8) >> 1);
}

static void echo_filter(int from, int to)
{
    for (int side = 0; side < 2; side++)
        for (int n = from; n <= to; n++) {
            int s = d.fir[side][(d.fir_pos + 1 + n) & 7] * sreg(n * 16 + FIR) >> 6;
            if (n < 7) d.fir_sum[side] += s;
            else d.fir_out[side] = clamp16((s16)d.fir_sum[side] + (s16)s) & ~1;
        }
}

static int echo_mixdown(int side)
{
    int s = (s16)(d.mix[side] * sreg(side ? MVOLR : MVOLL) >> 7)
          + (s16)(d.fir_out[side] * sreg(side ? EVOLR : EVOLL) >> 7);
    return clamp16(s);
}

static void echo_write(int side)
{
    u16 a = (u16)(d.echo_addr + side * 2);
    if (!d.echo_off) {
        apu_ram[a] = (u8)d.echo_out[side];
        apu_ram[(a + 1) & 0xffff] = (u8)(d.echo_out[side] >> 8);
    }
    d.echo_mix[side] = 0;
}

/* ---------------------------------------------------------------- one cycle */
void dsp_tick(void)
{
    static s16 left;
    int t = d.tick;
    d.tick = (t + 1) & 31;

    /* Voice n uses cycles 3n-6 (source number) to 3n+3 (OUTX). */
    if (t <= 24) {
        int n = t / 3;
        switch (t % 3) {
        case 0:
            if (n < 8) { voice_out(n, 0); voice_advance(n); }
            if (n) dsp_regs[n * 16 - 16 + OUTX] = voice[n - 1].outx;
            break;
        case 1: voice_out(n, 1); voice_endx(n); break;
        case 2: dsp_regs[n * 16 + ENVX] = voice[n].envx; break;
        }
    }
    if (t < 18 && t % 3 == 0) voice[t / 3 + 2].srcn = dsp_regs[(t / 3 + 2) * 16 + SRCN];
    if (t < 21 && t % 3 == 1) voice_entry(t / 3 + 1);
    if (t < 21 && t % 3 == 2) { voice_pitch_high(t / 3 + 1); voice_run(t / 3 + 1); }

    switch (t) {
    case 18: voice[0].srcn = dsp_regs[SRCN]; break;
    case 21: voice[1].srcn = dsp_regs[16 + SRCN]; break;
    case 22:
        voice_entry(0);
        break;
    case 23:
        voice_pitch_high(0);
        d.fir_pos = (d.fir_pos + 1) & 7;
        d.echo_addr = (u16)(d.esa * 256 + d.echo_index);
        echo_read(0);
        d.fir_sum[0] = d.fir_sum[1] = 0;
        echo_filter(0, 0);
        break;
    case 24: echo_read(1); echo_filter(1, 2); break;
    case 25: echo_filter(3, 5); break;
    case 26: echo_filter(6, 7); break;
    case 27:
        left = (s16)echo_mixdown(0);
        for (int side = 0; side < 2; side++)
            d.echo_out[side] = clamp16(d.echo_mix[side] + (s16)(d.fir_out[side] * sreg(EFB) >> 7)) & ~1;
        break;
    case 28: {
        s16 right = (s16)echo_mixdown(1);
        if (dsp_regs[FLG] & 0x40) left = right = 0;
        if (sample_count < DSP_BUFFER) {
            samples[sample_count][0] = left;
            samples[sample_count++][1] = right;
        }
        d.mix[0] = d.mix[1] = 0;
        d.pmon = dsp_regs[PMON];
        break;
    }
    case 29:
        d.non = dsp_regs[NON];
        d.eon = dsp_regs[EON];
        d.dir = dsp_regs[DIR];
        d.echo_off = dsp_regs[FLG] & 0x20;
        d.second ^= 1;
        if (d.second) d.kon_new &= ~d.kon;      /* those have been started */
        break;
    case 30:
        if (!d.echo_index) d.echo_length = (d.edl & 15) * 2048;
        d.esa = dsp_regs[ESA];
        d.echo_index += 4;
        if (d.echo_index >= d.echo_length) d.echo_index = 0;
        echo_write(0);
        d.echo_off = dsp_regs[FLG] & 0x20;
        break;
    case 31:
        echo_write(1);
        if (d.second) {
            d.kon = d.kon_new;
            d.koff = dsp_regs[KOFF];
        }
        if (--d.counter < 0) d.counter = COUNTER_SPAN - 1;
        if (rate_steps(dsp_regs[FLG] & 31))
            d.noise = d.noise >> 1 | ((d.noise ^ d.noise >> 1) & 1) << 14;
        voice_run(0);
        break;
    }
}

/* ---------------------------------------------------------------- interface */
void dsp_write(u32 reg, u32 v)
{
    if (reg > 0x7f) return;
    dsp_regs[reg] = (u8)v;
    if (reg == KON) d.kon_new = (int)v;
    if (reg == ENDX) dsp_regs[ENDX] = 0;
    if (reg == EDL) d.edl = (u8)v;
}

void dsp_reset(void)
{
    memset(dsp_regs, 0, sizeof dsp_regs);
    memset(voice, 0, sizeof voice);
    memset(&d, 0, sizeof d);
    dsp_regs[FLG] = 0xe0;
    /* Undefined on the console, but the sound program reads it before setting it
     * and times its first echo by it.  This is what snes9x returns; its
     * echo buffer still stands at the start until the first write. */
    dsp_regs[EDL] = 0x4e;
    d.noise = 0x4000;
    d.second = 1;
    d.tick = DSP_PHASE;
    d.echo_off = 0x20;
    for (int n = 0; n < 8; n++) voice[n].offset = 1;
    sample_count = 0;
}

/* The sound made since the last call: a number of left/right pairs. */
unsigned dsp_samples(const s16 (**data)[2])
{
    unsigned n = sample_count;
    *data = (const s16 (*)[2])samples;
    sample_count = 0;
    return n;
}
