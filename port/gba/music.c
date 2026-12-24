/* Songs, as both sound programs of the console play them; see sound.h.  docs/sound.md lists the commands.
 * Those that no song uses (tremolo, vibrato that fades in, some bends) are skipped here.
 *
 * Volumes, slides and speeds have 8 bits and are multiplied in the order of the originals, because every
 * step rounds down.  "World" is the program of Super Mario World, the other one is that of the All-Stars games. */
#include "sound.h"

#define HIGH(a, b) ((u32)(a) * (u32)(b) >> 8)
static int taken(int n) { return sound.taken >> n & 1; }

/* ---------------------------------------------------------------- fades and slides */
void set_fade(Fade *f, u32 target, u32 ticks)
{
    int way = (int)(target & 255) - (int)WHOLE(*f);
    u32 far = (u32)(way < 0 ? -way : way) << 8, step = ticks ? far / ticks : 0;
    f->target = (u8)target;
    f->left = (u8)ticks;
    f->step = (s16)(way < 0 ? 0 - step : step);
}

void step_fade(Fade *f)
{
    if (!f->left) return;
    f->now = (u16)(--f->left ? f->now + f->step : f->target << 8);
}

/* The same for volume and pan.  The All-Stars program means to end at the target, but it loses that flag. */
static void step_level(Fade *f)
{
    if (sound.world) step_fade(f);
    else if (f->left) { f->left--; f->now = (u16)(f->now + f->step); }
}

/* Where it is between two ticks. */
static u32 fade_between(const Fade *f)
{
    u32 step = (u32)(f->step < 0 ? -f->step : f->step), part = step * sound.song_clock >> 8;
    return (f->step < 0 ? f->now - part : f->now + part) & 0xffff;
}

/* The pitch of the note goes to another one; set `left` first. */
void set_slide(int n, u32 target)
{
    set_fade(&sound.voice[n].pitch, target & 0x7f, sound.voice[n].pitch.left);
}

/* ---------------------------------------------------------------- pitch */
/* note / 12 for notes below 128; this CPU has no division. */
static inline u32 octave_of(u32 note) { return note * 43 >> 9; }

/* A note above the table's octave is shifted; the table has the highest one. */
static u32 note_pitch(u32 note)
{
    note &= 0x7f;
    u32 octave = octave_of(note), p = word_at(table.pitches + (note - octave * 12) * 2);
    if (!sound.world) p *= 2;
    return octave <= 6 ? p >> (6 - octave) : 0;
}

/* pitch: a note with fraction.  High notes are made a little higher and low ones a little lower. */
void set_pitch(int n, u32 pitch, int by_song)
{
    u32 note = pitch >> 8, scale = sound.voice[n].scale, p;
    if (note >= 0x34) pitch += note - 0x34;
    else if (note < 0x13) pitch -= (0x13 - note) * 2;
    note = pitch >> 8 & 0xff;
    if (sound.world) {
        p = note_pitch(note);
        p = (p + ((note_pitch(note + 1) - p) * (pitch & 0xff) >> 8)) * (scale >> 8);
    } else {
        u32 octave = octave_of(note &= 0x7f);
        const u8 *t = table.pitches + (note - octave * 12) * 2;
        p = word_at(t);
        p = (p + HIGH(word_at(t + 2) - p, pitch & 0xff)) * 2;
        p = (octave <= 6 ? p >> (6 - octave) : 0) * scale >> 8;
    }
    if (by_song && taken(n)) return;
    chip((u32)n * 16 + PITCH_L, p & 0xff);
    chip((u32)n * 16 + PITCH_H, p >> 8 & 0xff);
}

/* The same with the vibrato at this point of its wave. */
static void set_vibrato(int n, u32 pitch, u32 phase)
{
    u32 depth = sound.voice[n].vibrato, a = phase << 2 & 0xff, more;
    if (phase & 0x40) a ^= 0xff;
    more = depth > 0xf0 ? (depth & 15) * a : HIGH(depth, a);
    set_pitch(n, (phase & 0x80 ? pitch - more : pitch + more) & 0xffff, 1);
}

/* ---------------------------------------------------------------- volume */
static void set_volume(int n, u32 pan)
{
    const Voice *v = &sound.voice[n];
    for (u32 side = 0; side < 2; side++, pan = (0x1400 - pan) & 0xffff) {
        const u8 *curve = table.pan + (pan >> 8);
        u32 a = HIGH(curve[0] + HIGH(curve[1] - curve[0], pan & 0xff), v->level);
        if (v->invert << side & 0x80) a = 0 - a;
        if (!taken(n)) chip((u32)n * 16 + side, a & 0xff);
    }
}

static void step_volume(int n)
{
    Voice *v = &sound.voice[n];
    u32 a;
    if (v->volume.left || v->pan.left) sound.changed |= (u8)(1 << n);
    step_level(&v->volume);
    if (sound.world) a = HIGH(HIGH(v->note_volume, WHOLE(v->volume)), WHOLE(sound.main));
    else a = HIGH(HIGH(HIGH(0xff, WHOLE(sound.main)), v->note_volume), WHOLE(v->volume));
    v->level = (u8)HIGH(a, a);
    step_level(&v->pan);
    if (sound.changed >> n & 1) set_volume(n, v->pan.now);
}

/* ---------------------------------------------------------------- notes and instruments */
/* An instrument: source, two envelope bytes, gain, pitch scale (two bytes in the All-Stars program). */
static void load_instrument(int n, const u8 *from, int by_song)
{
    if (by_song && taken(n)) return;
    if (by_song) sound.noise &= (u8)~(1 << n);
    if (sound.world) chip(NOISE, sound.noise);
    for (u32 k = 0; k < 4; k++) chip((u32)n * 16 + SOURCE + k, from[k]);
    sound.voice[n].scale = (u16)(from[4] << 8 | (sound.world ? 0 : from[5]));
}

/* In the All-Stars program, drums are also instruments, by the number of their "note". */
void set_instrument(int n, u32 number, int by_song)
{
    sound.voice[n].instrument = (u8)(sound.world ? number + 1 : number);
    if (sound.world) load_instrument(n, table.instruments + number * 5, by_song);
    else load_instrument(n, table.instruments + (number & 0x80 ? (number - 0xca + sound.drums) & 0xff : number) * 6, by_song);
}

/* When an effect is over: the song's again.  For a drum or none World reads far
 * behind its table, in the memory of the echo.  That can't be heard, every drum sets its own. */
void restore_instrument(int n)
{
    u32 number = sound.voice[n].instrument;
    if (!sound.world) set_instrument(n, number, 0);
    else if (number && number < 0x80) set_instrument(n, number - 1, 0);
}

void play_note(int n, u32 note, int by_song)
{
    Voice *v = &sound.voice[n];
    if (sound.world && note >= 0xd0) {
        const u8 *drum = table.drums + (note - 0xd0) * 6;
        v->instrument = (u8)note;
        load_instrument(n, drum, by_song);
        if (by_song && taken(n)) return;
        note = drum[5];
    } else if (!sound.world && note >= 0xca) {
        set_instrument(n, note, by_song);
        note = 0xa4;
    }
    if (note >= (sound.world ? 0xc6 : 0xc8) || (by_song && taken(n))) return;
    v->pitch.now = (u16)((((note & 0x7f) + sound.transpose + v->transpose) & 0xff) << 8 | v->tune);
    v->vibrato_phase = v->vibrato_wait = 0;
    if (by_song) {
        sound.changed |= (u8)(1 << n);
        sound.key_on |= (u8)(1 << n);
    }
    v->pitch.left = v->bend_length;
    if (v->bend_length) {
        u32 to = WHOLE(v->pitch);
        v->slide_delay = v->bend_delay;
        v->pitch.now = (u16)(v->pitch.now - (v->bend << 8));
        set_slide(n, to);
    }
    set_pitch(n, v->pitch.now, by_song);
}

/* ---------------------------------------------------------------- echo and tempo */
/* The All-Stars program lets the old echo run out before the new one is heard. */
void set_echo_delay(u32 delay)
{
    sound.echo_delay = (u8)delay;
    if (chip_reg[ECHO_DELAY] != delay) {
        u32 now = ~(chip_reg[ECHO_DELAY] & 15u);
        if (sound.echo_delay_now & 0x80) now += sound.echo_delay_now;
        sound.echo_delay_now = (u8)now;
        chip(ECHO, 0);
        chip(FEEDBACK, 0);
        chip(ECHO_R, 0);
        chip(ECHO_L, 0);
        chip(FLAGS, sound.flags | NO_ECHO);
        chip(ECHO_DELAY, delay);
    }
    chip(ECHO_PLACE, (0x3c - delay * 8) & 0xff);
}

static void set_echo_volume(void)       /* the other program does it in copy_to_chip() */
{
    if (!sound.world) return;
    chip(ECHO_L, WHOLE(sound.echo_l));
    chip(ECHO_R, WHOLE(sound.echo_r));
}

void set_tempo(u32 tempo) { sound.tempo.now = (u16)((tempo + sound.boost) << 8); }

/* ---------------------------------------------------------------- commands */
enum { INSTRUMENT = 0xe0, PAN, PAN_FADE, VIBRATO, VIBRATO_OFF, MAIN, MAIN_FADE, TEMPO, TEMPO_FADE, TRANSPOSE, TRANSPOSE_VOICE,
       TREMOLO, TREMOLO_OFF, VOLUME, VOLUME_FADE, REPEAT, VIBRATO_FADE, BEND_UP, BEND, BEND_OFF, TUNE, ECHO_ON, ECHO_OFF,
       ECHO_SETUP, ECHO_FADE, SLIDE, DRUMS };
/* The numbers from $DA on in Super Mario World. */
static const u8 world_command[] = {INSTRUMENT, PAN, PAN_FADE, SLIDE, VIBRATO, VIBRATO_OFF, MAIN, MAIN_FADE, TEMPO, TEMPO_FADE,
       TRANSPOSE, TREMOLO, TREMOLO_OFF, VOLUME, VOLUME_FADE, REPEAT, VIBRATO_FADE, BEND_UP, BEND, BEND_OFF, TUNE, ECHO_ON, ECHO_OFF,
       ECHO_SETUP, ECHO_FADE};
#define FIRST_COMMAND (sound.world ? 0xdau : 0xe0u)

/* Bytes of a command with its parameters. */
static u32 command_length(u32 command)
{
    return sound.world ? table.lengths[command - 0xda] : table.lengths[command - 0xe0] + 1u;
}

static void run_command(int n, u32 number)
{
    Voice *v = &sound.voice[n];
    const u8 *p = v->at;
    u32 bit = 1u << n, a = p[0];
    v->at += command_length(number) - 1;
    switch (sound.world ? world_command[number - 0xda] : number) {
    case INSTRUMENT: set_instrument(n, a, 1); break;
    case PAN:
        v->pan.now = (u16)((a & 31) << 8);
        v->invert = a & 0xc0;
        if (sound.world) sound.changed |= (u8)bit;
        break;
    case PAN_FADE: set_fade(&v->pan, p[1], a); break;
    case VIBRATO:
        v->vibrato_delay = (u8)a;
        v->vibrato_speed = p[1];
        v->vibrato = p[2];
        break;
    case VIBRATO_OFF: v->vibrato = 0; break;
    case MAIN:
        if (sound.fade_out || sound.volume_before_pause) break;
        sound.main.now = (u16)(a << 8);
        if (sound.world) sound.changed = 0xff;
        break;
    case MAIN_FADE: set_fade(&sound.main, p[1], a); break;
    /* In World one more, by a carry bit that is left over. */
    case TEMPO: set_tempo(a + (sound.world != 0)); break;
    case TEMPO_FADE: set_fade(&sound.tempo, p[1] + sound.boost + (sound.world != 0), a); break;
    case TRANSPOSE: sound.transpose = (u8)a; break;
    case TRANSPOSE_VOICE:
        v->saved_transpose = (u8)a;
        if (!taken(n)) v->transpose = (u8)a;
        break;
    case VOLUME:
        v->volume.now = (u16)(a << 8);
        if (sound.world) sound.changed |= (u8)bit;
        break;
    case VOLUME_FADE: set_fade(&v->volume, p[1], a); break;
    case REPEAT:
        v->after = v->at;
        v->at = v->part = sound_at(word_at(p));
        v->repeats = p[2];
        break;
    case BEND:
        v->bend_delay = (u8)a;
        v->bend_length = p[1];
        v->bend = p[2];
        break;
    case TUNE:
        v->saved_tune = (u8)a;
        if (!taken(n)) v->tune = (u8)a;
        break;
    case ECHO_ON:
        sound.echo_voices = sound.saved_echo_voices = (u8)a;
        sound.echo_l.now = (u16)(p[1] << 8);
        sound.echo_r.now = (u16)(p[2] << 8);
        if (sound.world) { chip(ECHO, a); chip(FLAGS, 0); }
        else sound.flags &= (u8)~NO_ECHO;
        set_echo_volume();
        break;
    case ECHO_OFF:
        sound.echo_voices = 0;
        sound.echo_l.now = sound.echo_r.now = 0;
        set_echo_volume();
        chip(FLAGS, NO_ECHO);
        break;
    case ECHO_SETUP:
        if (sound.world) { chip(ECHO_DELAY, a); chip(FEEDBACK, p[1]); }
        else { set_echo_delay(a); sound.echo_feedback = p[1]; }
        for (u32 k = 0; k < 8; k++) chip(k * 16 + FILTER, table.filters[p[2] * 8 + k]);
        break;
    case ECHO_FADE:
        set_fade(&sound.echo_l, p[1], a);
        set_fade(&sound.echo_r, p[2], a);
        break;
    case DRUMS: sound.drums = (u8)a; break;
    }
}

/* ---------------------------------------------------------------- tracks */
/* The next note's key goes down only if this one's came up.  So look ahead: a "hold" keeps it down. */
static int held_on(const Voice *v)
{
    const u8 *p = v->at;
    u32 parts = v->repeats;
    for (u32 k = 0; k < 128; ) {
        u32 c = p[k];
        if (!c) {                                   /* the end, or back to the start of a repeated part */
            if (sound.world || !parts) return 0;
            p = --parts ? v->part : v->after;
            k = 0;
        } else if (c < 0x80) {                      /* a length, perhaps with a volume */
            do k++; while (k < 128 && p[k] < 0x80);
        } else if (c == (sound.world ? 0xc6 : 0xc8)) return 1;
        else if (c < FIRST_COMMAND) return 0;
        else if (!sound.world && c == REPEAT) {
            p = sound_at(word_at(p + k + 1));
            k = 0;
        } else k += command_length(c);
    }
    return 0;
}

/* A slide that follows a note bends it: delay, length, note.  Returns 0 if there is none. */
static int check_slide(int n)
{
    Voice *v = &sound.voice[n];
    const u8 *p = v->at;
    if (p[0] != (sound.world ? 0xdd : SLIDE)) return 0;
    v->at += 4;
    if (taken(n)) return 1;
    u32 to = p[3] + sound.transpose;
    if (!sound.world) to = (to & 0xff) + (to >> 8) + v->transpose;      /* the carry bit is added, too */
    v->slide_delay = p[1];
    v->pitch.left = p[2];
    set_slide(n, to);
    return 1;
}

static void update_note(int n)
{
    Voice *v = &sound.voice[n];
    int moves = v->pitch.left != 0, moved = 0;
    if ((sound.world || v->key_off) && (!--v->key_off || v->timer == 2) && !held_on(v) && !taken(n)) chip(KEY_OFF, 1u << n);
    if (sound.world && (!moves || taken(n))) moves = check_slide(n);
    if (moves && v->slide_delay) v->slide_delay--;
    else if (moves && !taken(n)) {
        step_fade(&v->pitch);
        moved = 1;
    }
    if (v->vibrato && v->vibrato_wait++ == v->vibrato_delay) {
        v->vibrato_wait--;
        v->vibrato_phase += v->vibrato_speed;
        set_vibrato(n, v->pitch.now, v->vibrato_phase);
    } else if (moved) set_pitch(n, v->pitch.now, 1);
}

static void stop_song(void)
{
    sound.song = 0;
    if (sound.world) chip(KEY_OFF, (u8)~sound.taken);
    else { sound.key_off |= (u8)~sound.taken; sound.reply[2] = 0; }
}

/* Goes on in the song's list to the next eight tracks.  Returns 0 at the end of the song. */
static int next_phrase(void)
{
    for (;;) {
        u32 a = word_at(sound.order);
        sound.order += 2;
        if (a >= 0x100) {
            const u8 *p = sound_at(a);
            for (int n = 0; n < 8; n++) {
                Voice *v = &sound.voice[n];
                a = word_at(p + n * 2);
                v->at = a >= 0x100 ? sound_at(a) : 0;
                if (v->at && !v->instrument) set_instrument(n, 0, 1);
                if (!sound.world) {
                    v->repeats = 0;
                    if (!taken(n)) v->pan.left = v->volume.left = 0;
                }
                if (v->at || !sound.world) v->timer = 1;
            }
            return 1;
        }
        if (!a) { stop_song(); return 0; }
        if ((--sound.order_repeats) & 0x80) sound.order_repeats = (u8)a;        /* a times back, or for ever */
        if (sound.order_repeats) sound.order = sound_at(word_at(sound.order));
        else sound.order += 2;
    }
}

/* Reads up to the next note.  Returns 0 if the track is over, and with it the phrase. */
static int read_track(int n)
{
    Voice *v = &sound.voice[n];
    for (;;) {
        u32 c = *v->at++;
        if (!c) {
            if (!v->repeats) return 0;
            v->at = --v->repeats ? v->part : v->after;
            continue;
        }
        if (!(c & 0x80)) {
            v->length = (u8)c;
            c = *v->at++;
            if (!(c & 0x80)) {
                v->held = table.held[c >> 4 & 7];
                v->note_volume = table.volumes[c & 15];
                if (sound.world) sound.changed |= (u8)(1 << n);
                c = *v->at++;
            }
        }
        if (c >= FIRST_COMMAND) { run_command(n, c); continue; }
        if (!taken(n)) play_note(n, c, 1);
        v->timer = v->length;
        v->key_off = (u8)HIGH(v->length, v->held);
        if (!v->key_off) v->key_off = 1;
        return 1;
    }
}

static void step_tracks(void)
{
again:
    if (sound.world) sound.key_on = 0; else sound.changed = 0;
    for (int n = 0; n < 8; n++) {
        Voice *v = &sound.voice[n];
        if (!v->at) continue;
        if (--v->timer) update_note(n);
        else if (!read_track(n)) {
            if (!next_phrase()) return;
            goto again;
        }
        if (!sound.world && !v->pitch.left) check_slide(n);
    }
    step_fade(&sound.tempo);
    if (sound.world && sound.echo_l.left == 1)  /* it stops where it is, not at the target */
        sound.echo_l.target = (u8)WHOLE(sound.echo_l), sound.echo_r.target = (u8)WHOLE(sound.echo_r);
    if (sound.echo_l.left) { step_fade(&sound.echo_l); step_fade(&sound.echo_r); set_echo_volume(); }
    if (sound.main.left) { step_fade(&sound.main); sound.changed = 0xff; }
    for (int n = 0; n < 8; n++) if (sound.voice[n].at) step_volume(n);
    if (sound.world) {
        sound.changed = 0;
        if (sound.key_on &= (u8)~sound.taken) chip(KEY_ON, sound.key_on);
    }
}

/* ---------------------------------------------------------------- songs */
static void reset_voices(void)
{
    for (int n = 0; n < 8; n++) {
        Voice *v = &sound.voice[n];
        if (!sound.world && n == 5 && taken(5)) continue;               /* the wind goes on */
        v->volume.now |= 0xff00;
        v->pan.now = sound.world ? (v->pan.now & 0xff) | 0xa00 : 0xa00;
        v->tune = v->vibrato = v->instrument = 0;
        if (sound.world) v->pan.left = v->volume.left = v->repeats = v->bend_length = v->bend_delay = 0;
        else v->invert = v->transpose = v->saved_tune = v->saved_transpose = 0;
    }
    sound.main.left = sound.echo_l.left = sound.tempo.left = sound.transpose = 0;
    sound.main.now = (u16)((sound.main.now & 0xff) | 0xc000);
    sound.tempo.now = (u16)((sound.tempo.now & 0xff) | (sound.world ? 0x3600 : 0x2000));
    if (!sound.world) sound.order_repeats = sound.drums = 0;
}

static void start_song(u32 song)
{
    u32 list = word_at(table.songs + song * 2 - 2);
    /* "Hurry up" stays on in these songs. */
    int keep = sound.world ? song != 0x16 && song != 0x10 && song != 0x0f && (song < 9 || song >= 0x0d)
             : song == 0x12 || (song < 9 && song != 7) || song == 0x0d || song == 0x11 || song == 0x14;
    if (!keep) {
        sound.boost = 0;
        if (!sound.world && wind_blows()) stop_wind();
    }
    sound.fade_out = sound.volume_before_pause = 0;
    sound.song = (u8)song;
    if (!sound.world && list < 0x100) { sound.song = 0; return; }
    sound.order = sound_at(list);
    sound.song_delay = 2;
    if (sound.world) {
        reset_voices();
        chip(KEY_OFF, (u8)~sound.taken);
    } else sound.key_off |= (u8)~sound.taken;
}

/* Returns 1 if the song is to go on in this tick. */
static int song_request(u32 a)
{
    if (sound.world) {
        if (a >= 0x80) { set_fade(&sound.main, 0, 0xf0); return 1; }
        start_song(a);
        return 0;
    }
    sound.stopped = 0;
    sound.reply[2] = (u8)a;
    switch (a) {
    case 0xf0: stop_song(); return 0;
    case 0xf1:                          /* pause: only softer */
        sound.fade_out = sound.main.left = 0;
        if (sound.volume_before_pause) return 0;
        sound.volume_before_pause = (u8)WHOLE(sound.main);
        sound.main.now = (u16)((sound.main.now & 0xff) | 0x7000);
        return 1;
    case 0xf2:
        if (!sound.volume_before_pause) return 0;
        sound.main.now = (u16)((sound.main.now & 0xff) | sound.volume_before_pause << 8);
        sound.volume_before_pause = 0;
        return 1;
    }
    if (a >= 0x80 && a <= 0xf3) {
        if (a == 0xf3) sound.boost = 0;
        if (wind_blows()) stop_wind();
        sound.fade_out = 0x90;
        set_fade(&sound.main, 0, 0x90);
        return 1;
    }
    if (a < 0x19) start_song(a);
    return 0;
}

void music_tick(void)
{
    if (sound.world && sound.stopped) return;
    if (sound.world) check_yoshi_drum();
    if (sound.request[2] && !song_request(sound.request[2])) return;
    if ((!sound.world && sound.stopped) || !sound.song) return;
    if (sound.fade_out && !--sound.fade_out) { stop_song(); return; }
    if (sound.song_delay) {
        if (--sound.song_delay) { if (!sound.world) reset_voices(); return; }
        if (!next_phrase()) return;
    }
    step_tracks();
}

void music_between(void)
{
    if (!sound.song) return;
    for (int n = 0; n < 8; n++) {
        Voice *v = &sound.voice[n];
        if (!v->at) continue;
        if (v->pan.left) set_volume(n, fade_between(&v->pan));
        int moves = v->pitch.left && !v->slide_delay;
        u32 pitch = moves ? fade_between(&v->pitch) : v->pitch.now;
        if (v->vibrato && v->vibrato_wait == v->vibrato_delay)
            set_vibrato(n, pitch, v->vibrato_phase + HIGH(v->vibrato_speed, sound.song_clock));
        else if (moves) set_pitch(n, pitch, 1);
    }
}
