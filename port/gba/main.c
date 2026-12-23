/* Speed test: runs the game's code on the GBA with scripted input and no picture or
 * sound, and times every frame.  tools/port/gba.py builds and runs it. */
#include "../core/snes.h"

#define REG16(a) (*(volatile u16 *)(0x04000000 + (a)))

extern const u8 rom_image[], rom_end[];
extern const u16 script[][2];          /* buttons, frames; ends with 0 frames */

/* Read by the test harness: cycles of each frame, all and for the sound CPU only. */
volatile struct {
    u32 magic, frame, done;
    u32 time[64][2];
    char error[256];
} mailbox;

static u32 sound_time;

static u32 clock_now(void)
{
    u32 hi, lo;
    do { hi = REG16(0x104); lo = REG16(0x100); } while (hi != REG16(0x104));
    return hi << 16 | lo;
}

/* The linker sends apu_run() here (--wrap). */
void __real_apu_run(u64 t);
void __wrap_apu_run(u64 t)
{
    u32 t0 = clock_now();
    __real_apu_run(t);
    sound_time += clock_now() - t0;
}

int main(void)
{
    REG16(0x000) = 0x80;                /* screen off: video memory is free to use */
    REG16(0x102) = 0x80;                /* timer 0: every cycle; timer 1 counts its overflows */
    REG16(0x106) = 0x84;
    mailbox.magic = 0x534d4153;
    if (snes_init(rom_image, (u32)(rom_end - rom_image), 0)) mailbox.done = 2;
    for (const u16 (*s)[2] = script; (*s)[1] && !mailbox.done; s++)
        for (u32 n = 0; n < (*s)[1]; n++) {
            u32 t0 = clock_now();
            sound_time = 0;
            if (snes_frame((*s)[0], 0)) {
                const char *e = snes_error();
                for (int k = 0; k < 255 && e[k]; k++) mailbox.error[k] = e[k];
                mailbox.done = 3;
                break;
            }
            u32 k = mailbox.frame & 63;
            mailbox.time[k][0] = clock_now() - t0;
            mailbox.time[k][1] = sound_time;
            mailbox.frame++;
        }
    if (!mailbox.done) mailbox.done = 1;
    for (;;) ;
}
