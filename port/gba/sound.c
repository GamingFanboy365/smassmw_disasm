/* The console's sound CPU for the GBA build: the ports that the games write their requests to, the uploads
 * of programs, songs and samples, and the clock of the sound programs.  See sound.h. */
#include <string.h>
#include "sound.h"

int apu_pal;
int sound_by_game;                      /* see video.h */
LARGE struct Sound sound;
LARGE struct Tables table;
const Block *sample_block;
volatile u8 sound_in[4];                /* ports: from the game */
static volatile u8 out[4];              /* and to it */
#define NOW __asm__ volatile("" ::: "memory")           /* what stands before it is done before what comes after */
/* For an upload; during one; it is over, but the game hasn't seen the last answer yet; a program runs.
 * ANSWERED is short.  Without it an interrupt could put the program's own answer into port 0 first, and
 * the game would wait for the other one forever. */
static volatile enum { WAITING, LOADING, ANSWERED, PLAYING } state;
static volatile u8 busy;                /* the game itself makes a step */
static u8 from_boot;                    /* the console's boot program waits, not a sound program */

/* ---------------------------------------------------------------- uploads */
/* The bytes that come through the ports are also in the ROM, so only their place is kept: the newest block first. */
enum { MOST = 16 };
LARGE static const Block *loaded[MOST];
static u32 possible, received;          /* blocks (a bit each) that begin like this one; its bytes so far */
static u8 byte_due;                     /* its number has come, the byte itself comes next */

const u8 *sound_at(u32 a)
{
    static const u8 nothing[8];
    for (int k = 0; k < MOST && loaded[k]; k++)
        if (a - loaded[k]->address < loaded[k]->length) return sound_data + loaded[k]->place + (a - loaded[k]->address);
    return nothing;
}

static void add_block(void)
{
    const Block *b = DATA->block;
    int k, to = 1;
    while (possible && !(possible & 1)) { possible >>= 1; b++; }
    if (!possible) return;
    for (; possible; possible >>= 1, b++) if ((possible & 1) && b->length == received) break;
    if (!possible) return;
    const Block *old = loaded[0];
    loaded[0] = b;
    for (k = 1; old && k < MOST; k++) {         /* move the others down, without those that are covered now */
        const Block *next = loaded[k];
        if (old->address < b->address || old->address + old->length > b->address + b->length) loaded[to++] = old;
        old = next;
    }
    while (to < k && to < MOST) loaded[to++] = 0;
    if (b->samples) sample_block = b;
}

static void receive(u32 value)
{
    const Block *b = DATA->block;
    for (u32 k = 0, bits = possible; bits; k++, bits >>= 1)
        if ((bits & 1) && (received >= b[k].length || sound_data[b[k].place + received] != value)) possible &= ~(1u << k);
    received++;
}

static void find_tables(void)
{
    static const u16 world[] = {SMWSnd_QuantizeTable, SMWSnd_NoteVolumeTable, SMWSnd_PanCurve, SMWSnd_EchoFilters, 0, 0, SMWMapSong,
        SMWSnd_Instruments, SMWSnd_Percussion, SMWSnd_SfxInstruments, SMWSnd_Sfx0, SMWSnd_Sfx3, SMWSnd_PitchTable, SMWSnd_CommandLengths};
    static const u16 stars[] = {Snd_QuantizeTable, Snd_NoteVolumeTable, Snd_PanCurve, Snd_EchoFilters, Snd_SkidNotes, Snd_WindInstrument,
        Snd_BootSong, Snd_Instruments, 0, Snd_SfxInstruments, Snd_Sfx0, Snd_Sfx3, Snd_PitchTable, Snd_CommandLengths};
    const u8 **to = (const u8 **)&table;
    for (u32 k = 0; k < sizeof table / sizeof *to; k++) to[k] = sound_at((sound.world ? world : stars)[k]);
}

/* ---------------------------------------------------------------- the programs' clock */
/* In play the programs look at the ports when the mixer wants more sound, which is not as regular as on the console: two frames of the
 * game can pass in between.  So that no request is lost (the last tick of the clock's countdown, which ends the ticking), a value
 * that nobody has seen yet stays, and the one written after it waits for its turn. */
LARGE static volatile u8 unseen[4], waiting[4], next_value[4];

static void exchange(int port, u32 answer)
{
    u8 v = sound_in[port];
    unseen[port] = 0;
    if (waiting[port]) {
        waiting[port] = 0;
        sound_in[port] = next_value[port];
        unseen[port] = 1;
    }
    out[port] = (u8)answer;
    sound.request[port] = v != sound.last[port] ? v : 0;
    sound.last[port] = v;
}

/* The All-Stars program's random numbers; only the wind needs them.  They also make its sound there. */
static void next_random(void)
{
    u32 r = sound.random;
    sound.random = (u16)((~(r ^ r >> 8) << 6 & 0x80) | (r >> 1 & 0x7f) | (r & 1) << 15 | (r >> 1 & 0x7f00));
}

static void random_sample(void)
{
    u32 r = sound.random;
    for (int k = 0; k < 28; k++) r = r << 1 | ((r >> 14 ^ r >> 13) & 1);
    sound.random = (u16)r;
}

/* The All-Stars program keeps a copy of the chip's registers and writes them in every step. */
static void copy_to_chip(void)
{
    int echo = !(sound.echo_delay_now & 0x80);
    if (sound.key_off) chip(KEY_OFF, sound.key_off);
    chip(NOISE, sound.noise);
    if (sound.key_on) chip(KEY_ON, sound.key_on);
    if (echo) chip(FLAGS, sound.flags);
    if (echo && sound.echo_delay_now == sound.echo_delay) {
        chip(ECHO, sound.echo_voices);
        chip(FEEDBACK, sound.echo_feedback);
        chip(ECHO_R, WHOLE(sound.echo_r));
        chip(ECHO_L, WHOLE(sound.echo_l));
    }
    sound.key_on = sound.key_off = 0;
    next_random();
}

/* What comes after port 1 in a step; it waits until an upload is over. */
static void second_half(u32 time, int effects)
{
    if (effects) {
        effects_port3();
        exchange(3, sound.world ? playing(3) : sound.reply[3]);
        if (!sound.world && sound.echo_delay_now != sound.echo_delay && !(++sound.echo_steps & 1)) sound.echo_delay_now++;
    }
    /* The tempo is added for every 2 ms.  When this overflows, the song goes one tick on. */
    u32 clock = (WHOLE(sound.tempo) * time & 0xff) + sound.song_clock;
    sound.song_clock = (u8)clock;
    if (clock < 256) {
        music_between();
        if (!sound.world && wind_blows()) random_sample();
    } else {
        music_tick();
        exchange(2, sound.world ? sound.song : sound.reply[2]);
    }
    if (!sound.world) copy_to_chip();
}

static void start_program(void)
{
    memset(&sound, 0, sizeof sound);
    memset((void *)sound_in, 0, sizeof sound_in);
    sound.world = loaded[0] && loaded[0]->program == 2;
    find_tables();
    effects_reset();
    if (sound.world) {
        static const u8 start[][2] = {{MAIN_L, 0x7f}, {MAIN_R, 0x7f}, {ECHO_L, 0}, {ECHO_R, 0}, {FLAGS, NO_ECHO | 15}, {FEEDBACK, 0x60},
            {PITCH_MOD, 0}, {NOISE, 0}, {ECHO, 0}, {DIRECTORY, 0x80}, {ECHO_PLACE, 0x60}, {ECHO_DELAY, 2}};
        for (u32 k = sizeof start / 2; k--; ) chip(start[k][0], start[k][1]);
        sound.tempo.now = 0x3600;
    } else {
        sound.random = 1;
        chip(MAIN_L, 0x60);
        chip(MAIN_R, 0x60);
        chip(DIRECTORY, 0x3c);
        sound.tempo.now = 0x1000;
        set_echo_delay(1);
        sound.flags |= NO_ECHO;
        copy_to_chip();
    }
}

static void wait_for_upload(int boot)
{
    if (sound.world && !boot) chip(FLAGS, MUTE | NO_ECHO);
    else { chip(ECHO_L, 0); chip(ECHO_R, 0); }
    chip(KEY_OFF, 0xff);
    from_boot = (u8)boot;
    out[0] = 0xaa;
    out[1] = 0xbb;
    NOW;
    state = WAITING;
}

static void upload_done(void)
{
    if (from_boot) start_program();
    else {
        memset((void *)sound_in, 0, sizeof sound_in);
        find_tables();
        effects_reset();
        sound.boost = 0;
        if (sound.world) {
            sound.song = 0;
            sound.stopped = 0;
            sound.echo_voices = 0;
            chip(FLAGS, NO_ECHO);
        } else {
            sound.fade_out = 0;
            if (!sound.stopped) sound.song = 0;
        }
        exchange(1, playing(1));
        second_half(sound.held_time, 1);
    }
    mixer_uploaded();
    NOW;
    state = ANSWERED;
}

void sound_step(u32 time)
{
    u32 clock = sound.effect_clock + (56 * time & 0xff);
    if (state != PLAYING) return;
    sound.effect_clock = (u8)clock;
    if (clock >= 256) {                         /* every 9 ms */
        effects_port0();
        exchange(0, sound.world ? playing(0) : sound.reply[0]);
        if (sound.request[1] >= 0xf0) {         /* $FF: a new upload; $F0: also a new program */
            sound.held_time = (u8)time;
            wait_for_upload(sound.request[1] != 0xff);
            return;
        }
        effects_port1();
        exchange(1, playing(1));
    }
    second_half(time, clock >= 256);
}

/* ---------------------------------------------------------------- the ports */
static void next_block(void)
{
    if (received) add_block();
    possible = received = 0;
    if (!sound_in[1]) { upload_done(); return; }        /* the last one */
    u32 to = sound_in[2] | (u32)sound_in[3] << 8;
    for (u32 k = 0; k < DATA->blocks; k++) if (DATA->block[k].address == to) possible |= 1u << k;
    state = LOADING;
}

void apu_write(u32 port, u32 v)
{
    int upload = port == 1 && (v == 0xff || v == 0xf0);
    if (state == PLAYING && !sound_by_game && !upload && (unseen[port] || waiting[port])) {
        if (waiting[port] || sound_in[port] != v) {
            next_value[port] = (u8)v;
            waiting[port] = 1;
        }
        return;
    }
    waiting[port] = 0;
    unseen[port] = state == PLAYING && sound_in[port] != v;
    sound_in[port] = (u8)v;
    if (state == ANSWERED) state = PLAYING;
    if (state == PLAYING) {
        if (!upload) return;
        busy = 1; NOW;                          /* the games do nothing but wait for this one: don't let them */
        for (int k = 0; k < 64 && state == PLAYING; k++) sound_step(1);
        NOW; busy = 0;
        return;
    }
    /* The menus ask for an upload and at once for a new program instead, when Super Mario World is chosen.  The console's sound
     * CPU looks at the port too seldom to see the first. */
    if (state == WAITING && !from_boot && port == 1 && v == 0xf0) { wait_for_upload(1); return; }
    if (byte_due && port == 1) { receive(v); byte_due = 0; }
    if (port != 0 || (state == WAITING && v != 0xcc)) return;
    out[0] = (u8)v;
    if (state == WAITING) next_block();
    else if (v == (received & 255)) byte_due = 1;       /* bytes have numbers; any other is a command */
    else next_block();
}

u32 apu_read(u32 port)
{
    u32 v = out[port];
    if (state == ANSWERED && port == 0) { NOW; state = PLAYING; }
    return v;
}

/* All bytes of a block in one go, with the same result as one at a time.  For readable C in port/game. */
void apu_block(const u8 *from, u32 bytes)
{
    const Block *b = DATA->block;
    if (!bytes || state != LOADING) return;
    for (u32 k = 0, bits = possible; bits; k++, bits >>= 1)
        if ((bits & 1) && (b[k].length != bytes || memcmp(sound_data + b[k].place, from, bytes))) possible &= ~(1u << k);
    received = bytes;
    byte_due = 0;
    out[0] = sound_in[0] = (u8)(bytes - 1);
    sound_in[1] = from[bytes - 1];
}

void apu_reset(void)
{
    memset(loaded, 0, sizeof loaded);
    possible = received = 0;
    state = PLAYING;
    wait_for_upload(1);
}

/* Two songs with a high tempo have so much to do that the console's sound CPU comes too late now and then and loses
 * one tick of the song: they are slower than they were written.  Here nothing is late, so slow them down. */
static void be_late(void)
{
    static u8 part;
    u32 tempo = WHOLE(sound.tempo), less;
    if (tempo < 0x40 || (sound.world && sound.song != 8)) return;
    less = tempo * (sound.world ? 18 : 10) + part;      /* of 256; measured */
    if (sound.song_clock < less >> 8) return;
    sound.song_clock = (u8)(sound.song_clock - (less >> 8));
    part = (u8)less;
}

/* The mixer has made the sound for 2 ms; called in the interrupt. */
void sound_picture_step(void)
{
    if (sound_by_game || busy) return;
    be_late();
    sound_step(1);
}

/* For tests: what the programs do in one frame of the game. */
void sound_frame(void)
{
    static u32 rest;
    u32 step = apu_pal ? 42563 : 42955;         /* 2 ms */
    for (rest += (apu_pal ? 312 : 262) * 1364; rest >= step; rest -= step) sound_step(1);
}

void apu_run(u64 t) { (void)t; }        /* nobody has to tell it the time */
void apu_run_to(u64 t) { (void)t; }
