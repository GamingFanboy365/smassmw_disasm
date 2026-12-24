/* The sound of the GBA build: a player for the console's two sound programs, in C.
 *
 *   sound.c     the ports to the games, uploads, the clock
 *   music.c     songs
 *   effects.c   sound effects
 *   mixer.c     in place of the sound chip: makes the samples that are heard
 *
 * It follows src/spc/smas_boot.asm (the menus and the four All-Stars games) and src/spc/smw.asm (Super
 * Mario World) step by step; docs/sound.md explains the formats.  tools.port.gba_music compares it with them. */
#ifndef PORT_GBA_SOUND_H
#define PORT_GBA_SOUND_H
#include "../core/snes.h"
#include "sound_labels.h"               /* addresses of the programs' tables, by tools/port/gba_sound.py */

typedef int8_t s8;
typedef int32_t s32;
#define LARGE __attribute__((section(".ewram")))        /* the GBA's large, slow memory */
#define FAST __attribute__((noinline, section(".iwram.c")))      /* code in the small, fast one */

/* Registers of the sound chip.  The first group is there for each voice: + 16 * its number. */
enum { VOLUME_L, VOLUME_R, PITCH_L, PITCH_H, SOURCE, ADSR1, ADSR2, GAIN };
enum { MAIN_L = 0x0c, MAIN_R = 0x1c, ECHO_L = 0x2c, ECHO_R = 0x3c, KEY_ON = 0x4c, KEY_OFF = 0x5c, FLAGS = 0x6c,
       FEEDBACK = 0x0d, PITCH_MOD = 0x2d, NOISE = 0x3d, ECHO = 0x4d, DIRECTORY = 0x5d, ECHO_PLACE = 0x6d, ECHO_DELAY = 0x7d,
       FILTER = 0x0f };
enum { MUTE = 0x40, NO_ECHO = 0x20 };   /* in FLAGS; the low five bits are the pitch of the noise */

/* A value with 8 bits of fraction that moves to a whole number in some ticks. */
typedef struct {
    u16 now;
    s16 step;
    u8 target, left;                    /* ticks left */
} Fade;
#define WHOLE(f) ((u32)(f).now >> 8)
void set_fade(Fade *f, u32 target, u32 ticks);
void step_fade(Fade *f);

/* What a song does on one of the 8 voices.  Effects use the pitch part of theirs. */
typedef struct {
    const u8 *at;                       /* next byte of the track; 0: silent */
    const u8 *part, *after;             /* the part that is repeated, and where the track goes on after it */
    u8 repeats, length, held, note_volume, timer, key_off;
    u8 instrument, invert, level;       /* invert: left in bit 7, right in bit 6 */
    u8 vibrato, vibrato_speed, vibrato_delay, vibrato_wait, vibrato_phase;
    Fade volume, pan, pitch;            /* pitch: the note, 0 = C0 */
    u8 slide_delay;
    u8 tune, transpose, saved_tune, saved_transpose;    /* All-Stars; an effect sets the first two to 0 */
    u8 bend_length, bend_delay, bend;   /* World: every note begins this much lower */
    u16 scale;                          /* pitch of the instrument, 256 = as it is */
} Voice;

extern struct Sound {
    int world;                          /* the program of Super Mario World */
    u8 request[4], last[4], reply[4];   /* ports: a new number or 0, the last one, the answer */
    u8 song, song_delay, order_repeats, song_clock, effect_clock;
    u8 key_on, key_off, changed;        /* a bit for each voice: note starts, note ends, volume to be set */
    u8 taken;                           /* voices that effects have */
    u8 noise, flags;                    /* for the chip */
    u8 transpose, drums, boost, fade_out, volume_before_pause, stopped;     /* boost: "hurry up" */
    u8 echo_voices, saved_echo_voices, echo_delay, echo_delay_now, echo_steps, echo_feedback;
    u16 random;
    const u8 *order;                    /* next word of the song's list of phrases */
    Fade tempo, main, echo_l, echo_r;
    Voice voice[8];
    u8 held_time;                       /* of the step in which an upload began */
} sound;

/* The programs' tables, found again after each upload. */
extern struct Tables {
    const u8 *held, *volumes, *pan, *filters, *skid, *wind, *songs, *instruments, *drums, *effect_instruments, *effects[2];
    const u8 *pitches, *lengths;
} table;

/* An address of the sound CPU, in the block that the games uploaded last to it. */
const u8 *sound_at(u32 address);
static inline u32 word_at(const u8 *p) { return p[0] | (u32)p[1] << 8; }

/* music.c */
void music_tick(void);                  /* the song goes one tick on */
void music_between(void);               /* 2 ms in between: smooth slides and vibrato */
void set_tempo(u32 tempo);
void set_instrument(int voice, u32 number, int by_song);
void restore_instrument(int voice);
void play_note(int voice, u32 note, int by_song);
void set_slide(int voice, u32 target);
void set_pitch(int voice, u32 pitch, int by_song);
void set_echo_delay(u32 delay);

/* effects.c */
void effects_reset(void);
void effects_port0(void);
void effects_port1(void);
void effects_port3(void);
int wind_blows(void);
void stop_wind(void);
void check_yoshi_drum(void);            /* Super Mario World's extra drums on voice 5 */
u32 playing(int port);                  /* what the ports send back in Super Mario World, and port 1 */

/* sound.c.  The programs look at their clock every 2 ms; time is how often it ticked, 1 or more. */
void sound_step(u32 time);

/* The chip: mixer.c, or the test */
void chip(u32 reg, u32 value);
extern u8 chip_reg[128];

/* mixer.c */
void mixer_uploaded(void);              /* there are other samples now */
void mix_picture(void);                 /* makes the sound for one more picture */
const s8 *mixer_heard(void);            /* in the vertical blank: the part made last, to be played now */
void sound_picture_step(void);          /* sound.c: the mixer asks for the next 2 ms */

/* sound.bin, by tools/port/gba_sound.py */
typedef struct { u16 address, length; u32 place; u16 sample, samples; u32 program; } Block;    /* program: 1 All-Stars, 2 World */
typedef struct { u32 place, length, repeated, level; } Sample;  /* length: 0 = nothing; level: of 256 */
extern const u8 sound_data[];
void apu_block(const u8 *from, u32 bytes);      /* sound.c: all bytes of a block at once */
typedef struct { u16 blocks, samples; u32 table; Block block[]; } SoundData;
#define DATA ((const SoundData *)sound_data)
extern const Block *sample_block;       /* the directory of the samples in use */
#endif
