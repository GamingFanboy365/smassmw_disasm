/* The GBA build's sound chip.  Takes what the sound programs write to the console's and makes 8-bit samples
 * for the GBA's Direct Sound, 304 for each picture (18157 per second).
 *
 * The console's chip has eight voices: a sample in a loop, a pitch, an envelope, volumes for left and right,
 * and an echo.  tools/port/gba_sound.py has decoded the samples, with three more values between any two, so taking the
 * nearest is as good as calculating them.  Left out: stereo (only one of the GBA's DMA channels is free; the
 * voices have the mean of both volumes), and the echo's filter, which only one song uses. */
#include "sound.h"

enum { GROUPS = 76, SAMPLES = GROUPS * 4 };     /* of one picture; everything goes in groups of 4 samples */
enum { STEP = 594974 };                 /* groups in 2 ms, in 65536ths: 32000 / 64 steps, 18157.16 / 4 groups a second */
enum { MOST_GROUPS = 10 };
enum { LONGEST = 1168 };                /* echo: 64 ms */

typedef struct {
    /* mix_voice() uses these */
    const s8 *at;                       /* in the sample */
    u32 part;                           /* and 14 bits of fraction */
    u32 step;
    s32 volume;                         /* up to 65536 */
    /* and these not */
    const s8 *end;
    u32 repeated;                       /* so far back at the end, or 0 */
    u32 envelope_part;                  /* steps of the envelope, in 65536ths */
    u32 level;                          /* loudness of the sample */
    s16 envelope;                       /* up to 2047 */
    u8 phase, noise;
} Channel;
enum { SILENT, RELEASE, ATTACK, DECAY, SUSTAIN };

LARGE u8 chip_reg[128];
LARGE static Channel channel[8];
static volatile u8 key_on, key_off;     /* since the last look */
LARGE static s16 echo[LONGEST];
static u16 echo_at, echo_length;
LARGE static s8 heard[2][SAMPLES] __attribute__((aligned(4)));  /* one is played while the other is made */
static u8 making;                       /* which */
static u8 groups_left;                  /* until the next step of the sound program */
static u16 groups_part;
static s32 rest;

/* Steps of an envelope for each of the chip's rates while one group plays, in 65536ths: 32000 / (18157.16 / 4)
 * samples of the chip, and 2048, 1536, 1280, 1024 ... 2, 1 of those for one step. */
static const u32 rate[32] = {
    0, 226, 301, 361, 451, 602, 722, 902, 1203, 1444, 1805, 2406, 2887, 3609, 4812, 5775, 7219, 9625, 11550, 14437,
    19250, 23100, 28875, 38500, 46200, 57750, 77000, 92400, 115500, 154000, 230999, 461999};

void chip(u32 reg, u32 value)
{
    chip_reg[reg] = (u8)value;
    if (reg == KEY_ON) key_on |= (u8)value;
    if (reg == KEY_OFF) { key_off |= (u8)value; key_on &= (u8)~value; }
}

/* ---------------------------------------------------------------- the inner loops */
#ifdef PORT_GBA                         /* in mix.s */
void mix_voice(s32 *to, u32 groups, Channel *c, s32 louder);
void mix_echo(s32 *with, s16 *from, u32 samples, u32 feedback, u32 volume);
s32 mix_out(s8 *to, const s32 *from, u32 groups, s32 rest);
#else
/* Adds a voice; its volume changes by `louder` for each group. */
static void mix_voice(s32 *to, u32 groups, Channel *c, s32 louder)
{
    for (; groups; groups--) {
        c->volume += louder;
        for (int k = 0; k < 4; k++) { *to++ += c->at[c->part >> 14] * c->volume; c->part += c->step; }
    }
    c->at += c->part >> 14;
    c->part &= 0x3fff;
}

/* Adds the echo and puts all that is there now, and some of the echo again, in its place. */
static void mix_echo(s32 *with, s16 *from, u32 samples, u32 feedback, u32 volume)
{
    for (; samples; samples--) {
        s32 old = *from, now = (*with + old * (s32)feedback) >> 8;
        *with++ += old * (s32)volume;
        *from++ = (s16)(now > 32767 ? 32767 : now < -32768 ? -32768 : now);
    }
}

/* To 8 bits.  What is lost goes to the next sample: that makes a softer and higher noise. */
static s32 mix_out(s8 *to, const s32 *from, u32 groups, s32 rest)
{
    for (u32 k = 0; k < groups * 4; k++) {
        s32 v = from[k] + rest, out = v >> 14;
        rest = v & 0x3fff;
        to[k] = (s8)(out > 127 ? 127 : out < -128 ? -128 : out);
    }
    return rest;
}
#endif

/* ---------------------------------------------------------------- voices */
static void start_voice(int n, Channel *c)
{
    u32 source = chip_reg[n * 16 + SOURCE];
    const Sample *s = (const Sample *)(sound_data + DATA->table);
    c->phase = SILENT;
    if (source == 0x20) s += DATA->samples - 1;         /* the wind */
    else if (sample_block && source < sample_block->samples) s += sample_block->sample + source;
    else return;
    c->noise = chip_reg[NOISE] >> n & 1;
    if (c->noise) s = (const Sample *)(sound_data + DATA->table);
    c->at = (const s8 *)sound_data + s->place;
    c->end = c->at + s->length;
    c->repeated = s->repeated;
    c->level = s->level;
    if (c->noise) {                                     /* on the console it goes on all the time */
        static u32 from;
        from = (from + 9973) & 0x3fff;
        c->at += from;
    }
    c->part = c->envelope_part = 0;
    c->volume = 0;
    c->envelope = 0;
    c->phase = ATTACK;
}

/* The envelope after this many groups. */
static void step_envelope(int n, Channel *c, u32 groups)
{
    u32 adsr1 = chip_reg[n * 16 + ADSR1], adsr2 = chip_reg[n * 16 + ADSR2], steps;
    s32 e = c->envelope;
    if (c->phase == RELEASE) {
        e -= (s32)(groups * rate[31] >> 13);            /* 8 for each sample */
        if (e <= 0) { e = 0; c->phase = SILENT; }
        c->envelope = (s16)e;
        return;
    }
    if (!(adsr1 & 0x80)) {                              /* the games use this only with a fixed level */
        c->envelope = (s16)((chip_reg[n * 16 + GAIN] & 0x7f) * 16);
        if (c->phase == ATTACK) c->volume = -1;
        c->phase = SUSTAIN;
        return;
    }
    if (c->phase == ATTACK) {
        if ((adsr1 & 15) == 15) { e = 2047; c->volume = -1; }           /* at once */
        else {
            c->envelope_part += rate[(adsr1 & 15) * 2 + 1] * groups;
            e += (s32)(c->envelope_part >> 16) * 32;
            c->envelope_part &= 0xffff;
        }
        if (e >= 2047) { e = 2047; c->phase = DECAY; }
        c->envelope = (s16)e;
        return;
    }
    if (c->phase == DECAY && (u32)e >> 8 <= adsr2 >> 5) c->phase = SUSTAIN;
    c->envelope_part += rate[c->phase == DECAY ? (adsr1 >> 4 & 7) * 2 + 16 : adsr2 & 31] * groups;
    steps = c->envelope_part >> 16;
    c->envelope_part &= 0xffff;
    while (steps && e > 0) {                            /* a 256th less in each; the same for up to 256 values */
        s32 less = ((e - 1) >> 8) + 1, same = ((e - 1) & 0xff) / less + 1;
        if (same > (s32)steps) same = (s32)steps;
        e -= less * same;
        steps -= (u32)same;
        if (c->phase == DECAY && (u32)e >> 8 <= adsr2 >> 5) break;
    }
    c->envelope = (s16)(e > 0 ? e : 0);
}

static u32 both(u32 left, u32 right)    /* a pair of volumes, 0-256 */
{
    s32 l = (s8)chip_reg[left], r = (s8)chip_reg[right];
    return (u32)((l < 0 ? -l : l) + (r < 0 ? -r : r));
}

static void voice(int n, s32 *sum, u32 groups)
{
    static const u16 part[MOST_GROUPS + 1] = {0, 16384, 8192, 5461, 4096, 3277, 2731, 2341, 2048, 1820, 1638};
    Channel *c = &channel[n];
    if (c->phase == SILENT) return;
    step_envelope(n, c, groups);
    u32 pitch = chip_reg[n * 16 + PITCH_L] | (chip_reg[n * 16 + PITCH_H] & 0x3fu) << 8;
    s32 volume = (s32)(((both((u32)n * 16, (u32)n * 16 + 1) * chip_reg[MAIN_L] * c->level >> 8) * (u32)c->envelope) >> 10);
    c->step = c->noise ? rate[chip_reg[FLAGS] & 31] / 16 : pitch * 28875 >> 10;         /* 32000 / 18157.16 */
    if (c->volume < 0) c->volume = volume;              /* no way there, it begins like this */
    if (volume | c->volume) mix_voice(sum, groups, c, (volume - c->volume) * part[groups] >> 14);
    else {
        c->part += c->step * groups * 4;
        c->at += c->part >> 14;
        c->part &= 0x3fff;
    }
    c->volume = volume;
    while (c->at >= c->end) {
        if (!c->repeated) { c->phase = SILENT; c->envelope = 0; return; }
        c->at -= c->repeated;
    }
}

/* ---------------------------------------------------------------- a part of the sound */
static void echoes(s32 *with, u32 samples)
{
    u32 feedback = chip_reg[FEEDBACK] * 2, volume = both(ECHO_L, ECHO_R) * 128 / chip_reg[MAIN_L];
    while (samples) {
        u32 n = echo_length - echo_at;
        if (n > samples) n = samples;
        mix_echo(with, echo + echo_at, n, feedback, volume);
        with += n;
        samples -= n;
        echo_at = (u16)(echo_at + n);
        if (echo_at >= echo_length) echo_at = 0;
    }
}

static void mix(s8 *to, u32 groups)
{
    s32 sum[MOST_GROUPS * 4];           /* on the stack, which is in the fast memory */
    u32 with_echo = chip_reg[ECHO], delay = chip_reg[ECHO_DELAY] & 15, length = (delay * 2324 + 4) / 8;
    for (u32 k = 0; k < groups * 4; k++) sum[k] = 0;
    if (length > LONGEST) length = LONGEST;
    if (chip_reg[FLAGS] & NO_ECHO) length = 0;
    if (length != echo_length) {
        for (u32 k = echo_length = (u16)length; k--; ) echo[k] = 0;
        echo_at = 0;
    }
    if (length) {
        for (int n = 0; n < 8; n++) if (with_echo >> n & 1) voice(n, sum, groups);
        echoes(sum, groups * 4);
    } else with_echo = 0;
    for (int n = 0; n < 8; n++) if (!(with_echo >> n & 1)) voice(n, sum, groups);
    if (chip_reg[FLAGS] & MUTE) for (u32 k = 0; k < groups * 4; k++) sum[k] = 0;
    rest = mix_out(to, sum, groups, rest);
}

static void keys(void)
{
    u32 off = key_off, on;
    key_off = 0;
    on = key_on;
    key_on = 0;
    for (int n = 0; n < 8; n++) {
        if ((off >> n & 1) && channel[n].phase != SILENT) channel[n].phase = RELEASE;
        if (on >> n & 1) start_voice(n, &channel[n]);
    }
}

void mixer_uploaded(void)
{
    for (int n = 0; n < 8; n++) channel[n].phase = SILENT;
}

/* The sound for the picture after the next. */
void mix_picture(void)
{
    s8 *to = heard[making];
    for (u32 left = GROUPS, now; left; left -= now, to += now * 4) {
        if (!groups_left) {
            sound_picture_step();
            keys();
            u32 more = groups_part + (u32)STEP;
            groups_left = (u8)(more >> 16);
            groups_part = (u16)more;
        }
        now = groups_left < left ? groups_left : left;
        mix(to, now);
        groups_left = (u8)(groups_left - now);
    }
}

const s8 *mixer_heard(void)             /* the part that is ready; the other one is made next */
{
    const s8 *h = heard[making];
    making ^= 1;
    return h;
}
