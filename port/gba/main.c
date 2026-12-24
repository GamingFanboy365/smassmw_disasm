/* The GBA build's main loop.  Without a script it takes the real buttons; with one it plays that and
 * stops, for the tests.  It times every frame either way.  tools/port/gba.py builds it. */
#include "video.h"

extern const u8 rom_image[], rom_end[];
extern const u32 rom_is_pal;            /* the European game */
extern const u16 script[][2];          /* buttons, frames; ends with 0 frames */

/* Read by the test harness: cycles of each frame, for the game and for the picture. */
volatile struct {
    u32 magic, frame, done;            /* frame: how many pictures have been put up */
    u32 time[64][2];
    char error[256];
} mailbox;

/* The tools can give the buttons themselves, one frame at a time: they write TEST to `remote`,
 * then the buttons to `pad` and add one to `go`. */
#define TEST 0x54455354
volatile struct { u32 remote, go, pad; } control __attribute__((section(".not_cleared")));

/* Buttons for the next frame, or -1 at the end of the script. */
static int next_pad(void)
{
    static const u16 (*s)[2] = script;
    static u32 used, gone;
    if (control.remote == TEST) {
        while (control.go == gone) ;
        gone = control.go;
        return (int)control.pad;
    }
    if (!script[0][1]) return real_buttons();
    while ((*s)[1] && used == (*s)[1]) { used = 0; s++; }
    if (!(*s)[1]) return -1;
    used++;
    return (*s)[0];
}

int main(void)
{
    int pad, sixth = 0;
    cart_speed();
    save_load();
    video_start();
    REG16(0x102) = 0x80;                /* timer 0: every cycle; timer 1 counts its overflows */
    REG16(0x106) = 0x84;
    mailbox.magic = 0x534d4153;
    if (snes_init(rom_image, (u32)(rom_end - rom_image), rom_is_pal)) mailbox.done = 2;
    while (!mailbox.done && (pad = next_pad()) >= 0) {
        u32 t0 = clock_now(), k = mailbox.frame & 63;
        if (snes_frame((u16)pad, 0)) {
            const char *e = snes_error();
            for (int n = 0; n < 255 && e[n]; n++) mailbox.error[n] = e[n];
            mailbox.done = 3;
            break;
        }
        mailbox.time[k][0] = clock_now() - t0;
        if (control.remote != TEST && !script[0][1]) hide_control_type();
        mailbox.time[k][1] = video_show();
        /* The European console makes 50 pictures per second, the GBA 60. */
        if (rom_is_pal && control.remote != TEST && !script[0][1] && ++sixth == 5) { sixth = 0; wait_for_blank(); }
        save_step();
        mailbox.frame++;
    }
    if (!mailbox.done) mailbox.done = 1;
    for (;;) ;
}
