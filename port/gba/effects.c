/* Sound effects of both programs, see sound.h.  An effect takes a voice away from the song while it plays.
 *
 *   port 0      effects on voice 4
 *   port 1      jump and skid or grinder on voice 7; All-Stars: wind on voice 5; World: Yoshi's drums on voice 5
 *   port 3      effects on voice 6 */
#include "sound.h"

/* The two lists of effects.  Everything counts in steps of 9 ms. */
LARGE static struct Effect {
    u8 playing, delay, timer, length;
    const u8 *at;
} effect[2];
LARGE static struct { u8 playing, delay, timer, step; } jump;   /* playing: 1 jump, 4 skid or grinder */
LARGE static struct { u8 playing, delay; } wind;
LARGE static u8 drum_on;

enum { JUMP = 7, WIND = 5 };                    /* their voices */
enum { PAUSE = 0x11, RESUME = 0x12, HURRY = 0x1d };     /* effects that do more than sound */

u32 playing(int port)
{
    if (port == 1) return sound.world ? jump.playing : jump.playing | (u32)wind.playing;
    return effect[port != 0].playing;
}
int wind_blows(void) { return wind.playing; }

void effects_reset(void)
{
    effect[0].playing = effect[1].playing = jump.playing = wind.playing = drum_on = 0;
    effect[0].delay = effect[1].delay = 0;
    sound.taken = 0;
}

/* ---------------------------------------------------------------- a voice for an effect */
static void take_voice(int n)
{
    Voice *v = &sound.voice[n];
    chip(KEY_OFF, 1u << n);
    sound.taken |= (u8)(1 << n);
    v->bend_length = 0;
    if (!sound.world) v->pitch.left = v->tune = v->transpose = 0;
}

static void give_back(int n)
{
    Voice *v = &sound.voice[n];
    sound.taken &= (u8)~(1 << n);
    if (!sound.world) {
        v->pitch.left = 0;
        v->transpose = v->saved_transpose;
        v->tune = v->saved_tune;
    }
    restore_instrument(n);
}

/* The voice's first eight registers and the pitch scale. */
static void effect_instrument(int n, u32 number)
{
    const u8 *from = table.effect_instruments + number * 9;
    for (u32 k = 0; k < 8; k++) chip((u32)n * 16 + k, from[k]);
    sound.voice[n].scale = (u16)(from[8] << 8);
}

static void start_note(int n, u32 note)
{
    play_note(n, note, 0);
    chip(KEY_ON, 1u << n);
}

static void slide(int n, u32 ticks, u32 to)
{
    sound.voice[n].slide_delay = 0;
    sound.voice[n].pitch.left = (u8)ticks;
    set_slide(n, to);
}

static void slide_on(int n)
{
    step_fade(&sound.voice[n].pitch);
    set_pitch(n, sound.voice[n].pitch.now, 0);
}

static void both_volumes(int n, u32 volume)
{
    chip((u32)n * 16 + VOLUME_L, volume);
    chip((u32)n * 16 + VOLUME_R, volume);
}

/* ---------------------------------------------------------------- ports 0 and 3 */
static void end_effect(int k)
{
    int n = 4 + k * 2;
    if (k == 0 && effect[0].playing == PAUSE) {
        sound.stopped = 1;
        if (sound.world) chip(FLAGS, MUTE | NO_ECHO); else chip(KEY_OFF, 0xff);
    }
    effect[k].playing = 0;
    sound.reply[k * 3] = 0;
    if (k == 0 && !sound.world && (sound.saved_echo_voices & 0x10)) {
        sound.echo_voices |= 0x10;
        chip(ECHO, sound.echo_voices);
    }
    if (k) chip(NOISE, sound.noise = 0);
    give_back(n);
}

/* Goes on in the list, up to the next note or its end. */
static void read_effect(int k)
{
    struct Effect *e = &effect[k];
    int n = 4 + k * 2;
    u32 instrument = sound.world ? 0xda : 0xe0, note_slide = sound.world ? 0xdd : 0xf9, only_slide = sound.world ? 0xeb : 0xf1;
    for (;;) {
        u32 a = *e->at;
        if (!a) { end_effect(k); return; }
        if (a < 0x80) {                         /* length, volume left and perhaps right */
            e->length = (u8)a;
            a = *++e->at;
            if (a < 0x80) {
                u32 right = *++e->at;
                chip((u32)n * 16 + VOLUME_L, a);
                chip((u32)n * 16 + VOLUME_R, right < 0x80 ? right : a);
                a = right < 0x80 ? *++e->at : right;
            }
        }
        if (a == instrument) {
            if (k) chip(NOISE, sound.noise = 0);
            a = *++e->at;
            if (k && a >= 0x80) {               /* noise and its pitch come first */
                sound.flags = (u8)((sound.world ? 0 : sound.flags & NO_ECHO) | (a & 31));
                chip(FLAGS, sound.flags);
                chip(NOISE, sound.noise = 0x40);
                a = *++e->at;
            }
            effect_instrument(n, a);
            e->at++;
            continue;
        }
        if (a == 0xff) {                        /* again: from the start, or only the last note */
            if (k) e->at--;
            else e->at = sound_at(word_at(table.effects[0] + e->playing * 2 - 2));
            continue;
        }
        if (a == note_slide) start_note(n, *++e->at);
        if (a == note_slide || a == only_slide) {
            Voice *v = &sound.voice[n];
            v->slide_delay = e->at[1];          /* only the song looks at it */
            v->pitch.left = e->at[2];
            set_slide(n, e->at[3]);
            e->at += 3;
        } else start_note(n, a);
        e->timer = e->length;
        return;
    }
}

static void start_effect(int k, u32 number)
{
    int n = 4 + k * 2;
    effect[k].playing = (u8)number;
    if (k == 0 && sound.stopped && (sound.world || number == RESUME)) {
        sound.stopped = 0;
        if (sound.world) {
            if (sound.echo_voices) {
                sound.echo_l.now = (u16)((sound.echo_l.now & 0xff) | 0x1600);
                sound.echo_r.now = (u16)((sound.echo_r.now & 0xff) | 0x1600);
                chip(ECHO_L, 0x16);
                chip(ECHO_R, 0x16);
            }
            chip(FLAGS, sound.echo_voices ? 0 : NO_ECHO);
        }
    }
    effect[k].delay = 2;
    if (k == 0 && sound.world && number == PAUSE && sound.echo_voices) {
        sound.echo_l.now = sound.echo_r.now = 0;
        chip(ECHO_L, 0);
        chip(ECHO_R, 0);
        sound.flags = 0;
        chip(FLAGS, NO_ECHO);
    }
    take_voice(n);
    if (k == 0 && !sound.world && (number == 0x3b || number == 0x43)) {         /* without echo */
        sound.echo_voices &= (u8)~0x10;
        chip(ECHO, sound.echo_voices);
    }
}

static void step_effect(int k)
{
    struct Effect *e = &effect[k];
    int n = 4 + k * 2;
    if (e->delay) {
        if (--e->delay) return;
        e->at = sound_at(word_at(table.effects[k] + e->playing * 2 - 2));
        read_effect(k);
    } else {
        if (!e->playing) return;
        if (!--e->timer) {
            e->at++;
            read_effect(k);
        }
    }
    if (!e->playing) return;
    if (sound.voice[n].pitch.left) slide_on(n);
    else if (e->timer == 2) chip(KEY_OFF, 1u << n);
}

/* Time is running out: a faster song and a jingle. */
static void hurry_up(void)
{
    u32 one_more = !sound.world || effect[0].playing >= HURRY;          /* a carry bit that is left over */
    sound.boost = 10;
    set_tempo(WHOLE(sound.tempo) + one_more);
    sound.request[3] = HURRY;
    start_effect(0, HURRY);
}

void effects_port0(void)
{
    u32 a = sound.request[0], now = effect[0].playing;
    int hurry = sound.world ? a >= 0x80 : (a & 0x7f) == 0x7f;
    if (!sound.world && a) sound.reply[0] = (u8)a;
    if (!sound.world) a &= 0x7f;
    if ((now == PAUSE || now == HURRY) && a != PAUSE && a != RESUME && (sound.world || a != 0x43)) a = 0, hurry = 0;
    if (hurry) hurry_up();
    else if (a) start_effect(0, a);
    else step_effect(0);
}

void effects_port3(void)
{
    u32 a = sound.request[3], now = effect[1].playing;
    if (!sound.world) {
        if (a) sound.reply[3] = (u8)a;
        a &= 0x7f;
        if (now == HURRY || (now == 5 && a != 5)) a = 0;
    } else if (now == 0x24 || (a != 0x24 && (now == HURRY || now == 5))) a = 0;
    if (a) start_effect(1, a);
    else step_effect(1);
}

/* ---------------------------------------------------------------- jump, skid, grinder */
static void start_jump(u32 kind)
{
    jump.playing = (u8)kind;
    jump.delay = kind == 1 || sound.world ? 4 : 2;
    take_voice(JUMP);
    if (sound.world) for (int n = 0; n < 8; n++) sound.voice[n].bend_length = sound.voice[n].bend_delay = 0;
}

static void end_jump(void)
{
    jump.playing = 0;
    give_back(JUMP);
}

static void step_jump(void)
{
    if (jump.delay) {
        if (--jump.delay) return;
        jump.timer = 0x30;
        effect_instrument(JUMP, 8);
        play_note(JUMP, 0xb2, 0);
        slide(JUMP, 5, 0xb5);
        both_volumes(JUMP, 0x38);
        chip(KEY_ON, 1u << JUMP);
    } else {
        if (!--jump.timer) { end_jump(); return; }
        if (jump.timer == 0x2a) slide(JUMP, 0x12, 0xb9);
    }
    if (jump.timer == 2) chip(KEY_OFF, 1u << JUMP);
    if (sound.voice[JUMP].pitch.left) slide_on(JUMP);
}

static void step_skid(void)
{
    if (jump.delay) {
        if (--jump.delay) return;
        jump.step = 5;
        jump.timer = 1;
        effect_instrument(JUMP, 1);
        return;
    }
    if (!--jump.timer) {
        jump.timer = 4;
        if (!--jump.step) { end_jump(); return; }
        play_note(JUMP, table.skid[jump.step], 0);
        both_volumes(JUMP, 0x14);
        chip(KEY_ON, 1u << JUMP);
    }
    if (jump.timer == 2) chip(KEY_OFF, 1u << JUMP);
}

static void step_grinder(void)
{
    if (jump.delay) {
        if (--jump.delay) return;
        jump.timer = 0x18;
    } else if (!--jump.timer) { end_jump(); return; }
    if (jump.timer == 0x18 || jump.timer == 0x0c) {
        effect_instrument(JUMP, 7);
        play_note(JUMP, 0xa4, 0);
        both_volumes(JUMP, 0x28);
        chip(KEY_ON, 1u << JUMP);
    }
    if (jump.timer == 2) chip(KEY_OFF, 1u << JUMP);
}

/* ---------------------------------------------------------------- Yoshi's drums */
static int drum_song(void) { return sound.song == 6 || sound.song < 4; }        /* they only fit these songs */

static void switch_yoshi_drum(u32 a)
{
    if (a == 3) drum_on = 0;
    if (a == 2 && drum_song() && !drum_on) {
        effect_instrument(5, 9);
        drum_on = 1;
    }
}

/* The drums are a voice of the songs; it is taken away while nobody rides Yoshi. */
void check_yoshi_drum(void)
{
    if (!sound.song) return;
    if (drum_song() && !drum_on) {
        chip(KEY_OFF, 0x20);
        sound.taken |= 0x20;
    } else sound.taken &= (u8)~0x20;
}

/* ---------------------------------------------------------------- wind */
void stop_wind(void)
{
    chip(KEY_OFF, 1u << WIND);
    if (sound.saved_echo_voices & 0x20) {
        sound.echo_voices |= 0x20;
        chip(ECHO, 0x20);
    }
    wind.playing = wind.delay = 0;
    give_back(WIND);
}

static void step_wind(u32 a)
{
    if (a == 0x20) stop_wind();
    else if (a == 0x10) {
        wind.playing = (u8)a;
        wind.delay = 3;
        take_voice(WIND);
    } else if (wind.delay) {
        if (--wind.delay) return;
        for (u32 k = 0; k < 4; k++) chip(WIND * 16 + SOURCE + k, table.wind[k]);
        sound.voice[WIND].scale = (u16)(table.wind[4] << 8 | table.wind[5]);
        chip(KEY_ON, 1u << WIND);
        sound.echo_voices &= (u8)~0x20;
        chip(ECHO, sound.echo_voices);
        slide(WIND, 1, 0xa4);
    } else if (wind.playing) {
        if (sound.voice[WIND].pitch.left) {
            slide_on(WIND);
            both_volumes(WIND, sound.volume_before_pause ? 10 : 24);
        } else slide(WIND, 0x80, (sound.random & 3) | 0xa4);         /* wanders between four notes */
    }
}

/* ---------------------------------------------------------------- port 1 */
void effects_port1(void)
{
    u32 a = sound.request[1];
    if (sound.world) switch_yoshi_drum(a);
    if (!sound.world) a &= 15;
    if (a == 1 || (a == 4 && jump.playing != 1)) start_jump(a);
    else if (jump.playing == 1) step_jump();
    else if (jump.playing == 4) (sound.world ? step_grinder : step_skid)();
    if (!sound.world) step_wind(sound.request[1] & 0xf0);
}
