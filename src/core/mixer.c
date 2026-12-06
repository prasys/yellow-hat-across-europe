/*
 * mixer.c - the host's own sound out: a few streams of interleaved s16, each
 * at its own rate, mixed onto one SDL audio device.
 *
 * The game's wave-out sound (audio_core.c) is one stream; Linux's FluidSynth
 * music (midi.c) another. Each stream is an SDL_AudioStream that converts its
 * rate and channels to the device's; SDL's audio thread pulls from all of
 * them and adds them up. How much of a stream is still waiting to be heard
 * (madeline_mixer_queued) is what the wave-out device retires its buffers by,
 * so it is counted in the stream's own frames.
 *
 * With no sound card SDL's dummy driver is tried, whose callback still runs
 * in real time, so queued sound still drains and the game is still paced.
 * If even that fails, open returns -1 and the caller keeps time by the clock.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL2/SDL.h>
#include "core.h"

#define OUT_RATE    44100
#define MAX_STREAMS 8

typedef struct {
    int used, rate, channels;
    SDL_AudioStream *conv;              /* stream's frames in, the device's out */
    int64_t pushed, played;             /* in the stream's own frames */
    double frac;                        /* the part of a frame the device's frames have used up */
} stream_t;

static stream_t g_stream[MAX_STREAMS];
static SDL_mutex *g_lock;
static SDL_AudioDeviceID g_dev;
static int g_tried, g_ok;

static void mix(void *ud, Uint8 *out, int len) {
    static int16_t buf[2 * 4096];
    static int32_t acc[2 * 4096];
    int frames = len / 4;
    (void)ud;
    if (frames > 4096) frames = 4096;
    memset(acc, 0, sizeof(int32_t) * 2 * (size_t)frames);
    SDL_LockMutex(g_lock);
    for (int i = 0; i < MAX_STREAMS; i++) {
        stream_t *s = &g_stream[i];
        if (!s->used) continue;
        int got = SDL_AudioStreamGet(s->conv, buf, frames * 4);
        int n = got > 0 ? got / 4 : 0;
        for (int k = 0; k < 2 * n; k++) acc[k] += buf[k];
        /* n of the device's frames heard: as many of the stream's, at its rate */
        s->frac += (double)n * s->rate / OUT_RATE;
        int64_t whole = (int64_t)s->frac;
        s->frac -= (double)whole;
        s->played += whole;
        if (s->played > s->pushed) s->played = s->pushed;
        /* ran dry: what the converter still holds back (a few frames for its
         * filter) waits for more input, but has been as good as heard */
        if (n < frames && SDL_AudioStreamAvailable(s->conv) == 0) s->played = s->pushed, s->frac = 0;
    }
    SDL_UnlockMutex(g_lock);
    int16_t *o = (int16_t *)out;
    for (int k = 0; k < 2 * frames; k++) o[k] = (int16_t)(acc[k] > 32767 ? 32767 : acc[k] < -32768 ? -32768 : acc[k]);
    if (frames * 4 < len) memset(out + frames * 4, 0, (size_t)(len - frames * 4));
}

static int open_device(void) {
    if (g_tried) return g_ok;
    g_tried = 1;
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");      /* SIGINT and SIGTERM end the process, not WM_CLOSE */
    SDL_AudioSpec want, have;
    SDL_zero(want);
    SDL_zero(have);
    want.freq = OUT_RATE, want.format = AUDIO_S16SYS, want.channels = 2, want.samples = 1024, want.callback = mix;
    g_lock = SDL_CreateMutex();
    if (!g_lock) return 0;
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) == 0) g_dev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
    if (!g_dev) {
        fprintf(stderr, "[mixer] no audio device (%s): silent\n", SDL_GetError());
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        SDL_setenv("SDL_AUDIODRIVER", "dummy", 1);
        if (SDL_InitSubSystem(SDL_INIT_AUDIO) == 0) g_dev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
        if (!g_dev) { fprintf(stderr, "[mixer] no audio: %s\n", SDL_GetError()); return 0; }
    }
    SDL_PauseAudioDevice(g_dev, 0);
    if (madeline_audio_trace()) fprintf(stderr, "[mixer] %s, %d Hz\n", SDL_GetCurrentAudioDriver(), have.freq);
    return g_ok = 1;
}

int madeline_mixer_open(int rate, int channels) {
    if (rate <= 0 || channels < 1 || channels > 2 || !open_device()) return -1;
    SDL_AudioStream *conv = SDL_NewAudioStream(AUDIO_S16SYS, (Uint8)channels, rate, AUDIO_S16SYS, 2, OUT_RATE);
    if (!conv) { fprintf(stderr, "[mixer] %s\n", SDL_GetError()); return -1; }
    int id = -1;
    SDL_LockMutex(g_lock);
    for (int i = 0; i < MAX_STREAMS && id < 0; i++)
        if (!g_stream[i].used) {
            id = i;
            memset(&g_stream[i], 0, sizeof g_stream[i]);
            g_stream[i].used = 1, g_stream[i].rate = rate, g_stream[i].channels = channels, g_stream[i].conv = conv;
        }
    SDL_UnlockMutex(g_lock);
    if (id < 0) { SDL_FreeAudioStream(conv); fprintf(stderr, "[mixer] more than %d streams\n", MAX_STREAMS); }
    return id;
}
void madeline_mixer_push(int id, const int16_t *samples, int frames) {
    if (id < 0 || id >= MAX_STREAMS || frames <= 0) return;
    SDL_LockMutex(g_lock);
    stream_t *s = &g_stream[id];
    if (s->used && SDL_AudioStreamPut(s->conv, samples, frames * s->channels * 2) == 0) s->pushed += frames;
    SDL_UnlockMutex(g_lock);
}
int madeline_mixer_queued(int id) {                     /* the stream's frames not yet played */
    if (id < 0 || id >= MAX_STREAMS) return 0;
    SDL_LockMutex(g_lock);
    stream_t *s = &g_stream[id];
    int n = s->used ? (int)(s->pushed - s->played) : 0;
    SDL_UnlockMutex(g_lock);
    return n < 0 ? 0 : n;
}
void madeline_mixer_close(int id) {
    if (id < 0 || id >= MAX_STREAMS) return;
    SDL_LockMutex(g_lock);
    stream_t *s = &g_stream[id];
    if (s->used) SDL_FreeAudioStream(s->conv);
    memset(s, 0, sizeof *s);
    SDL_UnlockMutex(g_lock);
}
