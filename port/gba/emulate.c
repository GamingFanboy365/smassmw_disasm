/* mGBA as a small library for tools/port/gba_levels.py: a GBA without a window. */
#include <mgba/core/blip_buf.h>
#include <mgba/core/core.h>
#include <mgba/core/log.h>
#include <mgba/core/timing.h>
#include <stdio.h>
#include <stdlib.h>

static struct mCore *core;
static color_t picture[240 * 160];

static void quiet(struct mLogger *l, int c, enum mLogLevel v, const char *f, va_list a)
{
    (void)l; (void)c; (void)v; (void)f; (void)a;
}

int gba_open(const char *rom)
{
    static struct mLogger logger = {.log = quiet};
    mLogSetDefaultLogger(&logger);
    core = mCoreFind(rom);
    if (!core || !core->init(core)) return 1;
    mCoreInitConfig(core, NULL);
    core->setVideoBuffer(core, picture, 240);
    if (!mCoreLoadFile(core, rom)) return 1;
    core->reset(core);
    core->setAudioBufferSize(core, 2048);
    for (int k = 0; k < 2; k++) blip_set_rates(core->getAudioChannel(core, k), core->frequency(core), 32768);
    return 0;
}

uint32_t gba_read(uint32_t a) { return core->busRead32(core, a); }
void gba_write(uint32_t a, uint32_t v) { core->busWrite32(core, a, v); }
void gba_write8(uint32_t a, uint32_t v) { core->busWrite8(core, a, (uint8_t)v); }
void gba_change_rom(uint32_t a, uint32_t v) { core->rawWrite8(core, a, -1, (uint8_t)v); }
void gba_keys(uint32_t keys) { core->setKeys(core, keys); }
void gba_block(uint32_t a, uint32_t n, uint8_t *to) { while (n--) *to++ = core->busRead8(core, a++); }

/* Counts the cycles spent at each address while it is on; gba_profile(path) writes them down. */
static uint32_t rom_cycles[0x1000000], ram_cycles[0x4000];
static int profiling;

void gba_profile(const char *path)
{
    profiling = !path;
    if (!path) return;
    FILE *out = fopen(path, "w");
    if (!out) return;
    for (uint32_t n = 0; n < 0x4000; n++) if (ram_cycles[n]) fprintf(out, "%u %u\n", 0x3000000 + n * 2, ram_cycles[n]);
    for (uint32_t n = 0; n < 0x1000000; n++) if (rom_cycles[n]) fprintf(out, "%u %u\n", 0x8000000 + n * 2, rom_cycles[n]);
    fclose(out);
}

static void run_frame(void)
{
    uint32_t frame = core->frameCounter(core), from = (uint32_t)mTimingCurrentTime(core->timing), to, pc = 0;
    if (!profiling) { core->runFrame(core); return; }
    while (core->frameCounter(core) == frame) {
        core->readRegister(core, "pc", &pc);
        core->step(core);
        to = (uint32_t)mTimingCurrentTime(core->timing);
        pc -= 4;
        if (pc >> 24 == 3) ram_cycles[(pc & 0x7fff) / 2] += to - from;
        else if (pc >> 24 == 8 || pc >> 24 == 9) rom_cycles[(pc & 0x1ffffff) / 2] += to - from;
        from = to;
    }
}

/* Runs until the counter at the address has another value, then to the end of the picture
 * that belongs to it.  Returns the number of GBA frames, or 0 if nothing happened for a long time. */
int gba_next(uint32_t counter)
{
    uint32_t was = core->busRead32(core, counter);
    for (int n = 1; n < 3000; n++) {
        run_frame();
        if (core->busRead32(core, counter) != was) return n;
    }
    return 0;
}

void gba_frame(void) { core->runFrame(core); }

/* 0RRRRRGGGGGBBBBB, like the desktop build's picture. */
void gba_picture(uint16_t *to)
{
    for (int k = 0; k < 240 * 160; k++) {
        uint32_t c = picture[k];
        to[k] = (uint16_t)((c >> 3 & 31) << 10 | (c >> 11 & 31) << 5 | (c >> 19 & 31));
    }
}

/* What the loudspeaker played since the last call: pairs of samples, left and right, 32768 a second. */
int gba_sound(int16_t *to, int most)
{
    int n = blip_samples_avail(core->getAudioChannel(core, 0));
    if (n > most) n = most;
    for (int k = 0; k < 2; k++) blip_read_samples(core->getAudioChannel(core, k), to + k, n, 1);
    return n;
}
