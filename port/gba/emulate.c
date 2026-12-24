/* mGBA as a small library for tools/port/gba_levels.py: a GBA without a window. */
#include <mgba/core/blip_buf.h>
#include <mgba/core/core.h>
#include <mgba/core/log.h>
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

/* Runs until the counter at the address has another value, then to the end of the picture
 * that belongs to it.  Returns the number of GBA frames, or 0 if nothing happened for a long time. */
int gba_next(uint32_t counter)
{
    uint32_t was = core->busRead32(core, counter);
    for (int n = 1; n < 3000; n++) {
        core->runFrame(core);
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
