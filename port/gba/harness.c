/* Runs a GBA ROM in mGBA without a window and collects what main.c measures.
 *   harness ROM MAILBOX_ADDRESS WRAM_ADDRESS TIMES_FILE WRAM_FILE [PROFILE_FILE FIRST COUNT]
 * PROFILE_FILE gets the cycles spent at each address during COUNT game frames.
 * Environment: PICTURES=file gets every new picture (its number, then 240x160 colours of 15 bits),
 * from number FROM on; TEST_VIEW=address and TOP=row ask for a fixed view. */
#include <mgba/core/core.h>
#include <mgba/core/log.h>
#include <mgba/core/timing.h>
#include <stdio.h>
#include <stdlib.h>

static void quiet(struct mLogger *l, int c, enum mLogLevel v, const char *f, va_list a)
{
    (void)l; (void)c; (void)v; (void)f; (void)a;
}

int main(int argc, char **argv)
{
    static struct mLogger logger = {.log = quiet};
    static color_t picture[240 * 160];
    if (argc < 6) return 2;
    uint32_t box = (uint32_t)strtoul(argv[2], NULL, 0), wram = (uint32_t)strtoul(argv[3], NULL, 0);
    mLogSetDefaultLogger(&logger);
    struct mCore *core = mCoreFind(argv[1]);
    if (!core || !core->init(core)) return 2;
    mCoreInitConfig(core, NULL);
    core->setVideoBuffer(core, picture, 240);
    if (!mCoreLoadFile(core, argv[1])) return 2;
    core->reset(core);
    FILE *out = fopen(argv[4], "w");
    const char *e = getenv("PICTURES");
    FILE *pictures = e ? fopen(e, "wb") : NULL;
    uint32_t saved = 0, from_picture = (e = getenv("FROM")) ? (uint32_t)atoi(e) : 0;
    uint32_t test_view = (e = getenv("TEST_VIEW")) ? (uint32_t)strtoul(e, NULL, 0) : 0;
    uint32_t top = (e = getenv("TOP")) ? (uint32_t)atoi(e) : 0;
    uint32_t seen = 0, done = 0, quiet_for = 0;
    uint32_t first = argc > 8 ? (uint32_t)atoi(argv[7]) : ~0u, count = argc > 8 ? (uint32_t)atoi(argv[8]) : 0;
    static uint32_t rom_cycles[0x1000000], ram_cycles[0x4000];
    while (!done) {
        if (seen >= first && seen < first + count) {        /* one instruction at a time */
            uint32_t pc = 0, from = mTimingCurrentTime(core->timing);
            for (int n = 0; n < 100000; n++) {
                core->readRegister(core, "pc", &pc);
                core->step(core);
                uint32_t to = (uint32_t)mTimingCurrentTime(core->timing), at = pc - 4;
                if (at >> 24 == 3) ram_cycles[(at & 0x7fff) / 2] += to - from;
                else if (at >> 24 == 8 || at >> 24 == 9) rom_cycles[(at & 0x1ffffff) / 2] += to - from;
                from = to;
            }
        } else
            core->runFrame(core);       /* ends at the start of the vertical blank */
        if (test_view) { core->busWrite32(core, test_view, 1); core->busWrite32(core, test_view + 4, top); }
        done = core->busRead32(core, box + 8);
        uint32_t now = core->busRead32(core, box + 4);
        if (pictures && now != saved && now >= from_picture) {      /* the picture on screen is number `now` */
            uint16_t row[240];
            fwrite(&now, 4, 1, pictures);
            for (int y = 0; y < 160; y++) {
                for (int x = 0; x < 240; x++) {
                    uint32_t c = picture[y * 240 + x];
                    row[x] = (uint16_t)((c >> 3 & 31) << 10 | (c >> 11 & 31) << 5 | (c >> 19 & 31));
                }
                fwrite(row, 2, 240, pictures);
            }
            saved = now;
        }
        quiet_for = now == seen ? quiet_for + 1 : 0;
        if (quiet_for > 3000) { fprintf(stderr, "nothing happens after frame %u\n", seen); return 1; }
        if (now - seen > 64) { fprintf(stderr, "frames missed\n"); return 1; }
        for (; seen < now; seen++) {
            uint32_t a = box + 12 + (seen & 63) * 8;
            fprintf(out, "%u %u\n", core->busRead32(core, a), core->busRead32(core, a + 4));
        }
    }
    fclose(out);
    if (pictures) fclose(pictures);
    if (count) {
        out = fopen(argv[6], "w");
        for (uint32_t n = 0; n < 0x4000; n++) if (ram_cycles[n]) fprintf(out, "%u %u\n", 0x3000000 + n * 2, ram_cycles[n]);
        for (uint32_t n = 0; n < 0x1000000; n++) if (rom_cycles[n]) fprintf(out, "%u %u\n", 0x8000000 + n * 2, rom_cycles[n]);
        fclose(out);
    }
    if (done != 1) {
        fprintf(stderr, "stopped in frame %u: ", seen);
        for (uint32_t a = box + 12 + 512, c; (c = core->busRead8(core, a)); a++) fputc((int)c, stderr);
        fputc('\n', stderr);
        return 1;
    }
    out = fopen(argv[5], "wb");
    for (uint32_t a = 0; a < 0x20000; a++) fputc((int)core->busRead8(core, wram + a), out);
    fclose(out);
    return 0;
}
