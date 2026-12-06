/*
 * audio_core.c - the game's sound, below its API: a wave-out device for
 * speech, effects and the movies' soundtracks, and a sequencer for the MIDI
 * music. The runtime's shims (src/runtime/win32/winmm32_shim.c) read the
 * game's structures and call these; they are told back through plain
 * callbacks.
 *
 * Wave data goes to the mixer as a stream; a buffer is reported done when its
 * last sample has actually been played, because the game times its animation
 * by that (movies and speech would otherwise run at full speed). The music is
 * played by midi.c; when it ends, the game is told, and starts it again.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core.h"

static int g_trace = -1;
int madeline_audio_trace(void) {
    if (g_trace < 0) { const char *e = getenv("MADELINE_AUDIOTRACE"); g_trace = e ? (atoi(e) > 1 ? 2 : 1) : 0; }
    return g_trace;
}
#define trace madeline_audio_trace

/* ------------------------------------------------------------- wave out */
typedef struct pending { uint32_t tag; uint64_t end; struct pending *next; } pending_t;
static struct {
    int open, stream, rate, channels, bits;
    madeline_wave_done_fn done; void *user;
    int16_t *fifo; size_t fifo_n, fifo_cap, fifo_rd;      /* samples waiting to enter the mixer */
    uint64_t written, pushed;                              /* frames the game wrote; frames handed to the mixer */
    uint64_t t0_ns; uint64_t silent_base;                  /* no audio device: time stands in for the play cursor */
    pending_t *head, *tail;
} W;

static uint64_t now_ns(void) { return madeline_clock_ns(); }

/* Frames played so far. */
static uint64_t wave_played(void) {
    if (W.stream < 0) {
        uint64_t f = W.silent_base + (now_ns() - W.t0_ns) * (uint64_t)W.rate / 1000000000ull;
        return f > W.written ? W.written : f;
    }
    return W.pushed - (uint64_t)madeline_mixer_queued(W.stream);
}
static void retire(pending_t *p) {
    uint32_t tag = p->tag;
    free(p);
    if (W.done) W.done(tag, W.user);
}
/* Feed the mixer (about half a second ahead) and retire what has been heard. */
void madeline_wave_service(void) {
    if (!W.open) return;
    if (W.stream >= 0) {
        int room = W.rate / 2 - madeline_mixer_queued(W.stream);
        size_t have = (W.fifo_n - W.fifo_rd) / (size_t)W.channels;
        if (room > 0 && have) {
            size_t n = have < (size_t)room ? have : (size_t)room;
            madeline_mixer_push(W.stream, W.fifo + W.fifo_rd, (int)n);
            W.fifo_rd += n * (size_t)W.channels, W.pushed += n;
            if (W.fifo_rd == W.fifo_n) W.fifo_rd = W.fifo_n = 0;
        }
    }
    uint64_t played = wave_played();
    while (W.head && W.head->end <= played) {
        pending_t *p = W.head;
        W.head = p->next;
        if (!W.head) W.tail = NULL;
        retire(p);
    }
}
void madeline_wave_reset(void) {                         /* everything queued is over, now */
    if (!W.open) return;
    if (W.stream >= 0) { madeline_mixer_close(W.stream); W.stream = madeline_mixer_open(W.rate, W.channels); }   /* empties it */
    W.fifo_rd = W.fifo_n = 0;
    W.pushed = 0, W.written = 0, W.silent_base = 0, W.t0_ns = now_ns();
    while (W.head) {
        pending_t *p = W.head;
        W.head = p->next;
        retire(p);
    }
    W.tail = NULL;
}

int madeline_wave_open(int rate, int channels, int bits, madeline_wave_done_fn done, void *user) {
    if (W.open) return 4;                                /* MMSYSERR_ALLOCATED */
    memset(&W, 0, sizeof W);
    W.open = 1, W.rate = rate, W.channels = channels, W.bits = bits, W.done = done, W.user = user;
    W.stream = madeline_speed() == 1.0 ? madeline_mixer_open(rate, channels) : -1;   /* fast-forward is silent */
    W.t0_ns = now_ns();
    if (W.stream < 0 && trace()) fprintf(stderr, "[audio] no audio device: playing silently, in time\n");
    return 0;
}
int madeline_wave_is_open(void) { return W.open; }

void madeline_wave_write(const uint8_t *data, uint32_t bytes, uint32_t tag) {
    size_t samples = W.bits == 16 ? bytes / 2 : bytes, frames = samples / (size_t)W.channels;
    if (!W.open) return;
    samples = frames * (size_t)W.channels;
    if (W.fifo_n + samples > W.fifo_cap) {
        size_t cap = (W.fifo_n + samples) * 2;
        int16_t *grown = (int16_t *)realloc(W.fifo, cap * sizeof(int16_t));
        if (!grown) { fprintf(stderr, "madeline: out of memory for %zu sound samples\n", cap); abort(); }
        W.fifo = grown, W.fifo_cap = cap;
    }
    if (data) {
        if (W.bits == 16) memcpy(W.fifo + W.fifo_n, data, samples * 2);
        else for (size_t i = 0; i < samples; i++) W.fifo[W.fifo_n + i] = (int16_t)((data[i] - 128) << 8);
    } else memset(W.fifo + W.fifo_n, 0, samples * 2);
    if (W.stream >= 0) W.fifo_n += samples;
    if (!W.head && W.stream < 0) { W.silent_base = W.written; W.t0_ns = now_ns(); }   /* the device was idle: time starts here */
    W.written += frames;
    pending_t *p = (pending_t *)calloc(1, sizeof *p);
    if (!p) { fprintf(stderr, "madeline: out of memory\n"); abort(); }
    p->tag = tag, p->end = W.written;
    if (W.tail) W.tail->next = p; else W.head = p;
    W.tail = p;
    if (trace() > 1) fprintf(stderr, "[audio] waveOutWrite %u bytes\n", bytes);
    madeline_wave_service();
}
void madeline_wave_close(void) {
    if (!W.open) return;
    madeline_wave_reset();
    if (W.stream >= 0) madeline_mixer_close(W.stream);
    free(W.fifo);
    memset(&W, 0, sizeof W);
}

/* ------------------------------------------------------------ sequencer */
static struct { int open, playing; madeline_mci_done_fn finished; void *user; } M;

void madeline_mci_open(const char *host_path) {
    if (M.open) madeline_midi_close();
    M.open = madeline_speed() == 1.0 && madeline_midi_open(host_path), M.playing = 0;
    if (!M.open && trace()) fprintf(stderr, "[audio] no MIDI player here: %s stays silent\n", host_path);
    M.open = 1;                                          /* the game goes on either way */
    M.finished = NULL, M.user = NULL;
}
int  madeline_mci_is_open(void) { return M.open; }
int  madeline_mci_playing(void) { return M.playing; }
void madeline_mci_play(int from_ms, madeline_mci_done_fn finished, void *user) {
    if (!M.open) return;
    madeline_midi_play(from_ms);
    M.playing = 1, M.finished = finished, M.user = user;
}
void madeline_mci_resume(void) { if (M.open) { madeline_midi_play(-1); M.playing = 1; } }
void madeline_mci_seek(int ms) { if (M.open) madeline_midi_seek(ms); }
void madeline_mci_stop(void) {
    if (M.open) madeline_midi_stop();
    M.playing = 0, M.finished = NULL, M.user = NULL;
}
void madeline_mci_close(void) {
    if (M.open) madeline_midi_close();
    memset(&M, 0, sizeof M);
}

/* Called often (from the idle tick): move sound along, and tell the game when the music ends. */
void madeline_audio_tick(void) {
    madeline_wave_service();
    if (M.playing && madeline_midi_finished()) {
        madeline_mci_done_fn f = M.finished;
        void *u = M.user;
        M.playing = 0, M.finished = NULL, M.user = NULL;
        if (trace()) fprintf(stderr, "[audio] MIDI finished\n");
        if (f) f(u);
    }
}
