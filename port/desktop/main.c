/* Desktop program: window, sound, keyboard and gamepads, save files.  Uses SDL 2. */
#include <SDL.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "snes.h"

#ifdef REGION_EUR
#define REGION "eur"
#define REGION_NAME "European"
#define ROM_CRC 0x303205d8u
#define IS_PAL 1
#define FPS (21281370.0 / (1364 * 312))
#else
#define REGION "usa"
#define REGION_NAME "USA"
#define ROM_CRC 0xf84305b1u
#define IS_PAL 0
#define FPS (21477272.0 / (1364 * 262 - 2))
#endif
#define TITLE "Super Mario All-Stars + Super Mario World"
#define ROM_SIZE 0x280000
#define SOUND_RATE 32040               /* samples a second the sound chip makes */
#define SOUND_AHEAD 1600               /* samples to keep waiting: 50 ms */
#define SAVE_CHECK 30                  /* frames between looks at the save RAM */

static SDL_Window *window;
static SDL_Renderer *renderer;
static SDL_Texture *texture;
static int texture_height, wide_pixels;
static u8 rom[ROM_SIZE + 512], saved[sizeof sram];
static char save_path[1024], keys_path[1024];

static void fail(const char *fmt, ...)
{
    char text[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof text, fmt, ap);
    va_end(ap);
    fprintf(stderr, "%s\n", text);
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, TITLE, text, window);
}

/* ---------------------------------------------------------------- files */
/* Joins $env (or ~/fallback) and smas-smw/name, creating the folders. */
static int user_path(char *out, size_t size, const char *env, const char *fallback, const char *name)
{
    const char *base = getenv(env), *home = getenv("HOME");
    int n;
    if (base && base[0] == '/') n = snprintf(out, size, "%s/smas-smw/%s", base, name);
    else if (home) n = snprintf(out, size, "%s/%s/smas-smw/%s", home, fallback, name);
    else return -1;
    if (n < 0 || (size_t)n >= size) return -1;
    for (char *p = out + 1; *p; p++)
        if (*p == '/') {
            *p = 0;
            if (mkdir(out, 0755) && errno != EEXIST) { *p = '/'; return -1; }
            *p = '/';
        }
    return 0;
}

static u32 crc32(const u8 *p, size_t n)
{
    u32 c = 0xffffffffu;
    while (n--) {
        c ^= *p++;
        for (int k = 0; k < 8; k++) c = c >> 1 ^ (c & 1 ? 0xedb88320u : 0);
    }
    return ~c;
}

static const u8 *load_rom(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) { fail("Can't open the ROM %s: %s", path, strerror(errno)); return NULL; }
    size_t n = fread(rom, 1, sizeof rom, f);
    int more = fgetc(f) != EOF;
    fclose(f);
    const u8 *start = n == ROM_SIZE + 512 ? rom + 512 : rom;     /* skip a copier header */
    if (more || (n != ROM_SIZE && n != ROM_SIZE + 512) || crc32(start, ROM_SIZE) != ROM_CRC) {
        fail("%s is not the ROM this program was made from.\n\n"
             "It needs the " REGION_NAME " version of " TITLE ".", path);
        return NULL;
    }
    return start;
}

/* 0: loaded or no file yet; -1: there is a file but it can't be used. */
static int load_save(void)
{
    FILE *f = fopen(save_path, "rb");
    if (!f) {
        if (errno == ENOENT) return 0;
        fail("Can't read the save file %s: %s", save_path, strerror(errno));
        return -1;
    }
    size_t n = fread(saved, 1, sizeof saved, f);
    int more = fgetc(f) != EOF;
    fclose(f);
    if (n != sizeof saved || more) {
        fail("The save file %s has the wrong size. It was left alone; move it away to start afresh.", save_path);
        return -1;
    }
    memcpy(sram, saved, sizeof sram);
    return 0;
}

/* Writes a new file and then swaps it in, so a crash can't leave half a save. */
static void write_save(void)
{
    static int warned;
    char tmp[sizeof save_path + 8];
    if (!memcmp(saved, sram, sizeof sram)) return;
    snprintf(tmp, sizeof tmp, "%s.new", save_path);
    FILE *f = fopen(tmp, "wb");
    int ok = f && fwrite(sram, 1, sizeof sram, f) == sizeof sram;
    if (f && fclose(f)) ok = 0;
    if (ok && !rename(tmp, save_path)) {
        memcpy(saved, sram, sizeof sram);
        warned = 0;
    } else if (!warned) {
        warned = 1;
        fail("Can't write the save file %s: %s", save_path, strerror(errno));
    }
}

/* ---------------------------------------------------------------- input */
static struct { const char *name; u16 bit; SDL_Scancode key; SDL_GameControllerButton pad; } buttons[] = {
    /* gamepad buttons by position: SDL's A is the bottom one, the SNES's B */
    {"b", JOY_B, SDL_SCANCODE_Z, SDL_CONTROLLER_BUTTON_A},
    {"a", JOY_A, SDL_SCANCODE_X, SDL_CONTROLLER_BUTTON_B},
    {"y", JOY_Y, SDL_SCANCODE_A, SDL_CONTROLLER_BUTTON_X},
    {"x", JOY_X, SDL_SCANCODE_S, SDL_CONTROLLER_BUTTON_Y},
    {"l", JOY_L, SDL_SCANCODE_Q, SDL_CONTROLLER_BUTTON_LEFTSHOULDER},
    {"r", JOY_R, SDL_SCANCODE_W, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER},
    {"start", JOY_START, SDL_SCANCODE_RETURN, SDL_CONTROLLER_BUTTON_START},
    {"select", JOY_SELECT, SDL_SCANCODE_RSHIFT, SDL_CONTROLLER_BUTTON_BACK},
    {"up", JOY_UP, SDL_SCANCODE_UP, SDL_CONTROLLER_BUTTON_DPAD_UP},
    {"down", JOY_DOWN, SDL_SCANCODE_DOWN, SDL_CONTROLLER_BUTTON_DPAD_DOWN},
    {"left", JOY_LEFT, SDL_SCANCODE_LEFT, SDL_CONTROLLER_BUTTON_DPAD_LEFT},
    {"right", JOY_RIGHT, SDL_SCANCODE_RIGHT, SDL_CONTROLLER_BUTTON_DPAD_RIGHT},
};
#define BUTTONS (sizeof buttons / sizeof *buttons)

static SDL_GameController *pads[2];

/* keys.cfg has lines like "b = Z"; it is written with the defaults at first. */
static void load_keys(void)
{
    char line[256], name[32], key[64];
    FILE *f = fopen(keys_path, "r");
    if (!f) {
        if (errno != ENOENT || !(f = fopen(keys_path, "w"))) return;
        fprintf(f, "# Keyboard for player 1: SNES button = key, by its SDL name\n");
        for (size_t n = 0; n < BUTTONS; n++)
            fprintf(f, "%s = %s\n", buttons[n].name, SDL_GetScancodeName(buttons[n].key));
        fclose(f);
        return;
    }
    while (fgets(line, sizeof line, f)) {
        if (line[0] == '#' || sscanf(line, " %31[a-z] = %63[^\r\n]", name, key) != 2) continue;
        for (size_t n = strlen(key); n && key[n - 1] == ' '; n--) key[n - 1] = 0;
        SDL_Scancode code = SDL_GetScancodeFromName(key);
        size_t n = 0;
        while (n < BUTTONS && strcmp(buttons[n].name, name)) n++;
        if (n == BUTTONS || code == SDL_SCANCODE_UNKNOWN) fprintf(stderr, "%s: ignored: %s", keys_path, line);
        else buttons[n].key = code;
    }
    fclose(f);
}

static void add_pad(int index)
{
    if (!SDL_IsGameController(index)) return;
    for (int n = 0; n < 2; n++)
        if (pads[n] && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pads[n]))
            == SDL_JoystickGetDeviceInstanceID(index)) return;
    for (int n = 0; n < 2; n++)
        if (!pads[n]) {
            if ((pads[n] = SDL_GameControllerOpen(index)))
                printf("Player %d: %s\n", n + 1, SDL_GameControllerName(pads[n]));
            return;
        }
}

static void remove_pad(SDL_JoystickID id)
{
    for (int n = 0; n < 2; n++)
        if (pads[n] && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pads[n])) == id) {
            SDL_GameControllerClose(pads[n]);
            pads[n] = NULL;
        }
}

static u16 read_player(int player)
{
    const Uint8 *keys = SDL_GetKeyboardState(NULL);
    SDL_GameController *pad = pads[player];
    u32 v = 0;
    for (size_t n = 0; n < BUTTONS; n++) {
        if (player == 0 && keys[buttons[n].key]) v |= buttons[n].bit;
        if (pad && SDL_GameControllerGetButton(pad, buttons[n].pad)) v |= buttons[n].bit;
    }
    if (pad) {
        int x = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTX);
        int y = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTY);
        if (x < -16000) v |= JOY_LEFT;
        if (x > 16000) v |= JOY_RIGHT;
        if (y < -16000) v |= JOY_UP;
        if (y > 16000) v |= JOY_DOWN;
    }
    /* The console's pad can't press opposite directions together. */
    if ((v & (JOY_LEFT | JOY_RIGHT)) == (JOY_LEFT | JOY_RIGHT)) v &= ~(u32)(JOY_LEFT | JOY_RIGHT);
    if ((v & (JOY_UP | JOY_DOWN)) == (JOY_UP | JOY_DOWN)) v &= ~(u32)(JOY_UP | JOY_DOWN);
    return (u16)v;
}

/* ---------------------------------------------------------------- picture */
/* The television stretched the pixels to 8:7; F10 switches that on. */
static void set_view(int height)
{
    int w = wide_pixels ? 256 * 8 : 256, h = wide_pixels ? height * 7 : height;
    SDL_RenderSetLogicalSize(renderer, w, h);
    SDL_RenderSetIntegerScale(renderer, wide_pixels ? SDL_FALSE : SDL_TRUE);
}

static int draw(void)
{
    int height = ppu_height();
    if (height != texture_height) {
        if (texture) SDL_DestroyTexture(texture);
        texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB1555, SDL_TEXTUREACCESS_STREAMING, 256, height);
        if (!texture) { fail("Can't create the picture: %s", SDL_GetError()); return -1; }
        SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_NONE);
        texture_height = height;
        set_view(height);
    }
    void *pixels;
    int pitch;
    if (!SDL_LockTexture(texture, NULL, &pixels, &pitch)) {
        for (int y = 0; y < height; y++) {
            u16 *row = (u16 *)((char *)pixels + y * pitch);
            for (int x = 0; x < 256; x++) row[x] = ppu_frame[y][x] | 0x8000;
        }
        SDL_UnlockTexture(texture);
    }
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_RenderClear(renderer);
    SDL_RenderCopy(renderer, texture, NULL, NULL);
    SDL_RenderPresent(renderer);
    return 0;
}

/* ---------------------------------------------------------------- sound */
static SDL_AudioDeviceID speaker;      /* 0: no sound device, the game runs silently */
static int muted;

static void open_sound(void)
{
    SDL_AudioSpec want = {.freq = SOUND_RATE, .format = AUDIO_S16SYS, .channels = 2, .samples = 512};
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) speaker = SDL_OpenAudioDevice(NULL, 0, &want, NULL, 0);
    if (speaker) SDL_PauseAudioDevice(speaker, 0);
    else fprintf(stderr, "No sound: %s\n", SDL_GetError());
}

static int sound_waiting(void) { return (int)(SDL_GetQueuedAudioSize(speaker) / 4); }

/* Takes the frame's samples and says how many there were; they are thrown away
 * when not wanted. */
static int queue_sound(int wanted)
{
    static const s16 silence[SOUND_AHEAD][2];
    const s16 (*data)[2];
    int n = (int)dsp_samples(&data), made = n;
    if (!speaker || !wanted || n <= 0) return n;
    int waiting = sound_waiting();
    if (waiting > SOUND_AHEAD * 4) return n;             /* the device has stopped taking it */
    if (!waiting && n < SOUND_AHEAD) SDL_QueueAudio(speaker, silence, (Uint32)(SOUND_AHEAD - n) * 4);  /* ran dry */
    if (!muted) SDL_QueueAudio(speaker, data, (Uint32)n * 4);
    else for (int k; n > 0; n -= k) {
        k = n < SOUND_AHEAD ? n : SOUND_AHEAD;
        SDL_QueueAudio(speaker, silence, (Uint32)k * 4);
    }
    return made;
}

/* The sound device's clock is never quite the computer's.  Frames are made up
 * to 1% longer or shorter to keep the same amount of sound waiting. */
static double sound_pace(void)
{
    if (!speaker) return 1;
    double off = (double)(sound_waiting() - SOUND_AHEAD) / SOUND_AHEAD;
    return 1 + 0.01 * (off > 1 ? 1 : off);
}

/* ---------------------------------------------------------------- main */
static void toggle_fullscreen(void)
{
    int on = !(SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN_DESKTOP);
    SDL_SetWindowFullscreen(window, on ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
    SDL_ShowCursor(on ? SDL_DISABLE : SDL_ENABLE);
}

static void play(void)
{
    Uint64 hz = SDL_GetPerformanceFrequency(), next = SDL_GetPerformanceCounter();
    int paused = 0, away = 0, frames = 0, silent = 0;
    double frame_time = hz / FPS;

    for (;;) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) switch (ev.type) {
        case SDL_QUIT: return;
        case SDL_CONTROLLERDEVICEADDED: add_pad(ev.cdevice.which); break;
        case SDL_CONTROLLERDEVICEREMOVED: remove_pad(ev.cdevice.which); break;
        case SDL_WINDOWEVENT:
            if (ev.window.event == SDL_WINDOWEVENT_FOCUS_LOST) away = 1;
            if (ev.window.event == SDL_WINDOWEVENT_FOCUS_GAINED) away = 0;
            break;
        case SDL_KEYDOWN:
            if (ev.key.repeat) break;
            switch (ev.key.keysym.scancode) {
            case SDL_SCANCODE_ESCAPE: return;
            case SDL_SCANCODE_F11: toggle_fullscreen(); break;
            case SDL_SCANCODE_F10: wide_pixels ^= 1; set_view(texture_height); break;
            case SDL_SCANCODE_P: paused ^= 1; break;
            case SDL_SCANCODE_M: muted ^= 1; break;
            default: break;
            }
            break;
        }
        int fast = SDL_GetKeyboardState(NULL)[SDL_SCANCODE_TAB] && !paused && !away;
        if (silent != (paused || away)) {
            silent ^= 1;
            if (speaker) SDL_PauseAudioDevice(speaker, silent);
        }
        if (!silent) {
            for (int n = fast ? 4 : 1; n--;) {
                ppu_draw = !n;
                snes_one_pad = !pads[1];
                if (snes_frame(read_player(0), read_player(1))) {
                    write_save();
                    fail("The game stopped: %s", snes_error());
                    return;
                }
                /* When fast, one frame in four is heard.  The sound also tells how
                 * long the frame was: some last longer while a game loads. */
                int made = queue_sound(!n);
                frame_time = made > 0 ? (double)hz * made / SOUND_RATE : hz / FPS;
                if (++frames % SAVE_CHECK == 0) write_save();
            }
        }
        if (draw()) return;

        /* The console's own frame rate, whatever the monitor's is. */
        next += (Uint64)(frame_time * (silent ? 1 : sound_pace()));
        Uint64 now = SDL_GetPerformanceCounter();
        if (now > next + hz / 10) next = now;
        while (now < next) {
            Uint32 ms = (Uint32)((next - now) * 1000 / hz);
            if (ms > 1) SDL_Delay(ms - 1);
            now = SDL_GetPerformanceCounter();
        }
    }
}

int main(int argc, char **argv)
{
    const char *path = argc > 1 ? argv[1] : "baserom_" REGION ".sfc";
    if (argc > 2 || path[0] == '-') {
        printf("usage: %s [ROM]\n\nKeys (change them in keys.cfg):\n", argv[0]);
        for (size_t n = 0; n < BUTTONS; n++)
            printf("  %-7s %s\n", buttons[n].name, SDL_GetScancodeName(buttons[n].key));
        printf("  P pause, M mute, Tab fast, F10 TV pixel shape, F11 full screen, Esc quit\n");
        return argc > 2;
    }
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER)) {
        fprintf(stderr, "SDL: %s\n", SDL_GetError());
        return 1;
    }
    int status = 1;
    const u8 *image = load_rom(path);
    if (!image) goto done;
    if (user_path(save_path, sizeof save_path, "XDG_DATA_HOME", ".local/share", REGION ".srm")
        || user_path(keys_path, sizeof keys_path, "XDG_CONFIG_HOME", ".config", "keys.cfg")) {
        fail("Can't create the folder for saves and settings.");
        goto done;
    }
    if (load_save()) goto done;
    load_keys();
    if (snes_init(image, ROM_SIZE, IS_PAL)) { fail("The ROM can't be used."); goto done; }

    window = SDL_CreateWindow(TITLE, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                              256 * 3, (IS_PAL ? 239 : 224) * 3, SDL_WINDOW_RESIZABLE);
    if (window) renderer = SDL_CreateRenderer(window, -1, 0);
    if (!renderer) { fail("Can't open the window: %s", SDL_GetError()); goto done; }
    open_sound();
    printf("Saves: %s\nKeys:  %s\n", save_path, keys_path);
    fflush(stdout);
    play();
    write_save();
    status = snes_error()[0] != 0;
done:
    SDL_Quit();
    return status;
}
