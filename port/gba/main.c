/* The GBA build's main loop.  Without a script it takes the real buttons; with one it plays that and
 * stops, for the tests.  It times every frame either way.  tools/port/gba.py builds it. */
#include "video.h"

extern const u8 rom_image[], rom_end[];
extern const u32 rom_is_pal;            /* the European game */
extern const u16 script[][2];          /* buttons, frames; ends with 0 frames */

/* Read by the test harness: cycles of each frame, for the game and for the picture. */
volatile struct {
    u32 magic, frame, done;            /* frame: how many frames of the game are over */
    u32 time[64][2];
    char error[256];
    u32 left_out;               /* pictures there was no time for */
} mailbox __attribute__((section(".ewram")));

/* The tools can give the buttons themselves, one frame at a time: they write TEST to `remote`,
 * then the buttons to `pad` and add one to `go`.  Bits 16 to 27 of `pad` are the second controller's
 * bits 4 to 15; bit 28 means that there is no second controller, bit 29 leaves out the picture. */
#define TEST 0x54455354
volatile struct { u32 remote, go, pad; } control __attribute__((section(".not_cleared")));

/* Buttons for the next frame, or -1 at the end of the script. */
u32 pad_held __attribute__((section(".ewram")));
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

/* ---------------------------------------------------------------- time
 * A frame of the game that needs more than one picture of the GBA would halve the speed, because the next picture
 * can only be shown in a vertical blank.  So when the time is short, the game goes on at once and only every second,
 * or at worst every third, frame is shown.  Things that blink are there in every second frame.  So that they
 * don't vanish then, one more frame is left out now and then, which changes between the odd and the even ones. */
enum { LINE = 1232, PICTURE = 228 * LINE };     /* cycles */

static u32 since_blank(void)
{
    u32 line = REG16(6);
    return (line >= ROWS ? line - ROWS : line + 228 - ROWS) * LINE;
}

static int is_dark(void) { return frame_reg[0] & 0x80 || !(frame_reg[0] & 15); }

static void leave_out(void)
{
    choose_view();                      /* it moves a little in each frame */
    if (is_dark()) was_dark = 1;
}

/* Super Mario World unpacks graphics and builds a level or the map for many frames, behind a black screen or one on which
 * nothing moves.  The console needs several frames for some of these steps.  Here such a step is done in one go, and
 * the frames after it have nothing left to do: so the game may catch up on the time it has lost. */
enum { WORLD = 10 };
static int is_loading(void)
{
    enum { MODE = 0x0100, TITLE_DEMO = 7, FILES = 0x0A, MAP = 0x0E, LEVEL = 0x14 };
    u32 mode = wram[MODE];
    return wram[0x1ff00] == WORLD && (is_dark() || (mode < LEVEL && mode != MAP && (mode < TITLE_DEMO || mode > FILES)));
}

/* Shows the picture of this frame, or leaves it out; returns the time that took, 0 if left out.  A picture may come one later than it should: then the game is
 * already busy with the next frame, and no time is lost.  If the game is late by more than that, it catches up later. */
static u32 show_in_time(void)
{
    /* A game that is late by more than a few frames stays late, or it would look like fast motion.  Not so while
     * it loads: then the slow frames and the idle ones after them even out. */
    enum { MOST_LATE = PICTURE, FORGET = 3 * PICTURE, FORGET_LOADING = 120 * PICTURE };
    static u32 due, needs;              /* the vertical blank for this picture; the time it takes to prepare one */
    static int skipped, frames, odd, shown_odd, alike;
    u32 needed;
    int left, loading = is_loading(), forget = loading ? FORGET_LOADING : FORGET;
    odd ^= 1;
    if (!due) due = clock_now() - since_blank();
    due += PICTURE;
    if (rom_is_pal && ++frames == 5) { frames = 0; due += PICTURE; }    /* the European console makes 50 per second */
    while ((left = (int)(due - clock_now())) < -forget) due += PICTURE;                 /* too much to catch up */
    if (left > PICTURE) while (picture_waits) ;             /* the game is early, and the picture before is there soon */
    if (loading && is_dark() && left - (int)needs < -MOST_LATE) {       /* nothing to see: first catch up */
        leave_out();
        mailbox.left_out++;
        return;
    }
    if (skipped < 2 && (picture_waits || left - (int)needs < -MOST_LATE || (skipped && alike >= 3 && odd == shown_odd))) {
        leave_out();
        mailbox.left_out++;
        skipped++;
        return 0;
    }
    skipped = 0;
    alike = odd == shown_odd ? alike + 1 : 0;
    shown_odd = odd;
    while ((int)(due - clock_now()) > PICTURE - LINE) ;                 /* too early */
    needed = video_show();
    /* It changes; be careful.  But one picture that took very long, with all of a level's tiles in it, says little about the next. */
    needs = needed > needs ? needed : needs - needs / 4;
    if (needs > PICTURE) needs = PICTURE;
    return needed;
}

int main(void)
{
    int pad;
    cart_speed();
    save_load();
    video_start();
    REG16(0x10a) = 0x80;                /* timer 2: every cycle; timer 3 counts its overflows.  The sound needs timer 0. */
    REG16(0x10e) = 0x84;
    sound_start();
    mailbox.magic = 0x534d4153;
    if (snes_init(rom_image, (u32)(rom_end - rom_image), rom_is_pal)) mailbox.done = 2;
    while (!mailbox.done && (pad = next_pad()) >= 0) {
        u32 t0 = clock_now(), k = mailbox.frame & 63;
        sound_by_game = script[0][1] || control.remote == TEST;
        pad_held = (u32)pad & 0xffff;
        snes_one_pad = sound_by_game ? pad >> 28 & 1 : 1;
        if (snes_frame((u16)pad, (u16)(pad >> 16 << 4))) {
            const char *e = snes_error();
            for (int n = 0; n < 255 && e[n]; n++) mailbox.error[n] = e[n];
            mailbox.done = 3;
            break;
        }
        if (sound_by_game) sound_frame();
        mailbox.time[k][0] = clock_now() - t0;
        if (control.remote == TEST && pad >> 29 & 1) leave_out();
        else if (sound_by_game) mailbox.time[k][1] = video_show();
        else {
            change_window();
            split_last_page();
            mailbox.time[k][1] = show_in_time();
        }
        save_step();
        mailbox.frame++;
    }
    if (!mailbox.done) mailbox.done = 1;
    for (;;) ;
}
