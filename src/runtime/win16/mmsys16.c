/*
 * mmsys16.c - MMSYSTEM for a Win16 game: waveOut, MCI's sequencer, the
 * multimedia timer and mmio, on the core (src/core/audio_core.c).
 *
 * MATE.EXE opens wave out with no callback and polls each buffer's WHDR_DONE
 * (docs/NOTES-MATE.md, "Sound and music"): the flag is set when the core says
 * the buffer's last sample has been heard, so speech and movies keep their
 * real pace. Its music is MCI's sequencer with MCI_NOTIFY: the window is told
 * when a tune ends and starts it again.
 *
 * The timer is what clocks the game: timeSetEvent's callback (TIMECALLBACK,
 * every 125 ms) posts the tick. On Windows it ran at interrupt time; here it
 * runs on the game's own thread, from w16_idle (GetMessage's wait, a spin on
 * GetCurrentTime), on the game's clock, so MADELINE_SPEED speeds it too.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include "win16_rt.h"

#define trace madeline_audio_trace

/* ------------------------------------------------------------- waveOut */
#define H_WAVEOUT       0x0A01u
#define WHDR_DONE       0x01u
#define WHDR_PREPARED   0x02u
#define WHDR_INQUEUE    0x10u
#define MM_WOM_OPEN     0x3BBu
#define MM_WOM_CLOSE    0x3BCu
#define MM_WOM_DONE     0x3BDu
#define CALLBACK_TYPEMASK 0x00070000u
#define CALLBACK_WINDOW   0x00010000u
#define WAVE_FORMAT_QUERY 0x0001u

static struct { uint16_t hwnd; uint32_t cbtype; } g_wave;
static uint32_t hdr_flags(uint32_t flat) { uint32_t v; memcpy(&v, w16->mem + flat + 16, 4); return v; }
static void hdr_set_flags(uint32_t flat, uint32_t v) { memcpy(w16->mem + flat + 16, &v, 4); }
static uint32_t flat_of(uint32_t fp) { uint8_t *p = w16_ptr(fp); return p ? (uint32_t)(p - w16->mem) : 0; }

static void wave_done(uint32_t flat, void *user) {        /* the core: that buffer has been heard */
    (void)user;
    hdr_set_flags(flat, (hdr_flags(flat) & ~WHDR_INQUEUE) | WHDR_DONE);
    if (g_wave.cbtype == CALLBACK_WINDOW && g_wave.hwnd) w16_post(g_wave.hwnd, MM_WOM_DONE, H_WAVEOUT, 0);
}
void MMSYSTEM_WAVEOUTOPEN(CPU *cpu) {           /* (&hwo, device, &WAVEFORMAT, callback, instance, flags) */
    ARGS(22);
    uint32_t out = L(); (void)W(); const uint8_t *fmt = w16_ptr(L()); uint32_t cb = L(); (void)L(); uint32_t flags = L();
    if (!fmt) RET(11u /* MMSYSERR_INVALPARAM */);
    int tag = fmt[0] | fmt[1] << 8, ch = fmt[2] | fmt[3] << 8, bits = fmt[14] | fmt[15] << 8;
    int rate = (int)((uint32_t)fmt[4] | (uint32_t)fmt[5] << 8 | (uint32_t)fmt[6] << 16 | (uint32_t)fmt[7] << 24);
    if (trace()) fprintf(stderr, "[audio] waveOutOpen tag %d, %d Hz, %d ch, %d bit, flags 0x%X\n", tag, rate, ch, bits, flags);
    if (tag != 1 || (bits != 8 && bits != 16) || ch < 1 || ch > 2 || rate < 4000) RET(32u /* WAVERR_BADFORMAT */);
    if (flags & WAVE_FORMAT_QUERY) RET(0);
    if (madeline_wave_open(rate, ch, bits, wave_done, NULL) != 0) RET(4u /* MMSYSERR_ALLOCATED */);
    g_wave.cbtype = flags & CALLBACK_TYPEMASK, g_wave.hwnd = (uint16_t)cb;
    uint8_t *o = w16_ptr(out);
    if (o) o[0] = (uint8_t)H_WAVEOUT, o[1] = (uint8_t)(H_WAVEOUT >> 8);
    if (g_wave.cbtype == CALLBACK_WINDOW && g_wave.hwnd) w16_post(g_wave.hwnd, MM_WOM_OPEN, H_WAVEOUT, 0);
    RET(0);
}
void MMSYSTEM_WAVEOUTPREPAREHEADER(CPU *cpu) {  /* (hwo, &WAVEHDR, size) */
    ARGS(8);
    (void)W(); uint32_t h = flat_of(L()); (void)W();
    if (h) hdr_set_flags(h, (hdr_flags(h) | WHDR_PREPARED) & ~WHDR_DONE);
    RET(0);
}
void MMSYSTEM_WAVEOUTUNPREPAREHEADER(CPU *cpu) {
    ARGS(8);
    (void)W(); uint32_t h = flat_of(L()); (void)W();
    madeline_wave_service();
    if (h && (hdr_flags(h) & WHDR_INQUEUE)) RET(33u /* WAVERR_STILLPLAYING */);
    if (h) hdr_set_flags(h, hdr_flags(h) & ~WHDR_PREPARED);
    RET(0);
}
/* The Win16 WAVEHDR: lpData (far), dwBufferLength, dwBytesRecorded, dwUser,
 * dwFlags (+16), dwLoops, lpNext, reserved: 0x20 bytes. */
void MMSYSTEM_WAVEOUTWRITE(CPU *cpu) {
    ARGS(8);
    (void)W(); uint32_t h = flat_of(L()); (void)W();
    if (!madeline_wave_is_open() || !h) RET(5u /* MMSYSERR_INVALHANDLE */);
    uint32_t data, len;
    memcpy(&data, w16->mem + h, 4), memcpy(&len, w16->mem + h + 4, 4);
    hdr_set_flags(h, (hdr_flags(h) | WHDR_INQUEUE) & ~WHDR_DONE);   /* queued before the core is told: it may retire it at once */
    if (trace() > 1) fprintf(stderr, "[audio] waveOutWrite %u bytes at %u ms\n", len, w16_now());
    madeline_wave_write(w16_ptr(data), len, h);
    RET(0);
}
void MMSYSTEM_WAVEOUTRESET(CPU *cpu) { ARGS(2); (void)W(); madeline_wave_reset(); RET(0); }
void MMSYSTEM_WAVEOUTCLOSE(CPU *cpu) {
    ARGS(2);
    (void)W();
    if (!madeline_wave_is_open()) RET(5u);
    madeline_wave_close();
    if (g_wave.cbtype == CALLBACK_WINDOW && g_wave.hwnd) w16_post(g_wave.hwnd, MM_WOM_CLOSE, H_WAVEOUT, 0);
    memset(&g_wave, 0, sizeof g_wave);
    RET(0);
}

/* ----------------------------------------------------------------- MCI */
#define MCI_OPEN    0x0803u
#define MCI_CLOSE   0x0804u
#define MCI_PLAY    0x0806u
#define MCI_SEEK    0x0807u
#define MCI_STOP    0x0808u
#define MCI_PAUSE   0x0809u
#define MCI_SET     0x080Du
#define MCI_STATUS  0x0814u
#define MCI_RESUME  0x0855u
#define MCI_NOTIFY          0x0001u
#define MCI_FROM            0x0004u
#define MCI_STATUS_ITEM     0x0100u
#define MCI_OPEN_ELEMENT    0x0200u
#define MCI_SEEK_TO_START   0x0100u
#define MCI_NOTIFY_SUCCESSFUL 1u
#define MCI_MODE_STOP 525u
#define MCI_MODE_PLAY 526u
#define MCI_DEVICE_ID 1u

static uint16_t g_notify_hwnd;
static void mci_finished(void *user) {
    (void)user;
    if (g_notify_hwnd) w16_post(g_notify_hwnd, MM_MCINOTIFY, MCI_NOTIFY_SUCCESSFUL, MCI_DEVICE_ID);
    g_notify_hwnd = 0;
}
static uint32_t rd32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
void MMSYSTEM_MCISENDCOMMAND(CPU *cpu) {        /* (device, message, flags, parms) */
    ARGS(12);
    uint16_t dev = W(), msg = W(); uint32_t flags = L(); uint8_t *p = w16_ptr(L());
    uint32_t rc = 0;
    switch (msg) {
    case MCI_OPEN: {                                     /* MCI_OPEN_PARMS: callback, id (word), type, element, alias */
        const char *type = p && rd32(p + 8) > 0xFFFFu ? w16_str(rd32(p + 8)) : "";
        const char *name = p && (flags & MCI_OPEN_ELEMENT) && rd32(p + 12) ? w16_str(rd32(p + 12)) : NULL;
        char host[PATH_MAX + 64];
        if (trace()) fprintf(stderr, "[audio] MCI open type \"%s\" file \"%s\"\n", type ? type : "", name ? name : "");
        if (!name || !w16_host_path(name, host, sizeof host, 0)) { rc = 275u /* MCIERR_FILE_NOT_FOUND */; break; }
        madeline_mci_open(host);
        g_notify_hwnd = 0;
        p[4] = (uint8_t)MCI_DEVICE_ID, p[5] = 0;
        break;
    }
    case MCI_PLAY:                                       /* MCI_PLAY_PARMS: callback (the window), from, to */
        if (trace()) fprintf(stderr, "[audio] MCI play flags 0x%X\n", flags);
        if (!madeline_mci_is_open()) { rc = 263u /* MCIERR_INVALID_DEVICE_ID */; break; }
        g_notify_hwnd = (flags & MCI_NOTIFY) && p ? (uint16_t)rd32(p) : 0;
        madeline_mci_play((flags & MCI_FROM) && p ? (int)rd32(p + 4) : -1, mci_finished, NULL);
        break;
    case MCI_SEEK:
        madeline_mci_seek((flags & MCI_SEEK_TO_START) || !p ? 0 : (int)rd32(p + 4));
        break;
    case MCI_STOP: case MCI_PAUSE:
        if (trace()) fprintf(stderr, "[audio] MCI stop\n");
        madeline_mci_stop();
        g_notify_hwnd = 0;
        break;
    case MCI_RESUME: madeline_mci_resume(); break;
    case MCI_CLOSE:
        if (trace()) fprintf(stderr, "[audio] MCI close\n");
        madeline_mci_close();
        g_notify_hwnd = 0;
        break;
    case MCI_STATUS:                                     /* MCI_STATUS_PARMS: callback, return, item, track */
        if (p && (flags & MCI_STATUS_ITEM)) {
            uint32_t v = rd32(p + 8) == 4u /* MCI_STATUS_MODE */ ? (madeline_mci_playing() ? MCI_MODE_PLAY : MCI_MODE_STOP) : 0;
            memcpy(p + 4, &v, 4);
        }
        break;
    case MCI_SET: break;
    default:
        if (trace()) fprintf(stderr, "[audio] MCI message 0x%X (device %u) not answered\n", msg, dev);
        break;
    }
    RET(rc);
}

/* ------------------------------------------------------------- the timer */
#define MAX_TIMERS 8
static struct { int on, periodic; uint32_t delay, next, proc, user; } g_t[MAX_TIMERS];
void MMSYSTEM_TIMEBEGINPERIOD(CPU *cpu) { ARGS(2); (void)W(); RET(0); }
void MMSYSTEM_TIMEENDPERIOD(CPU *cpu) { ARGS(2); (void)W(); RET(0); }
void MMSYSTEM_TIMESETEVENT(CPU *cpu) {          /* (delay, resolution, callback, user, TIME_PERIODIC 1) -> id */
    ARGS(14);
    uint16_t delay = W(); (void)W(); uint32_t proc = L(), user = L(); uint16_t kind = W();
    if (!proc || !delay) RET(0);
    for (int i = 0; i < MAX_TIMERS; i++) if (!g_t[i].on) {
        g_t[i].on = 1, g_t[i].periodic = kind & 1, g_t[i].delay = delay, g_t[i].next = w16_now() + delay, g_t[i].proc = proc, g_t[i].user = user;
        if (trace()) fprintf(stderr, "[audio] timeSetEvent every %u ms (%s) = %d\n", delay, kind & 1 ? "periodic" : "once", i + 1);
        RET(i + 1);
    }
    RET(0);
}
void MMSYSTEM_TIMEKILLEVENT(CPU *cpu) {
    ARGS(2);
    uint16_t id = W();
    if (id < 1 || id > MAX_TIMERS || !g_t[id - 1].on) RET(97u /* TIMERR_NOCANDO */);
    g_t[id - 1].on = 0;
    RET(0);
}
int w16_timers_active(void) { for (int i = 0; i < MAX_TIMERS; i++) if (g_t[i].on) return 1; return 0; }
/* TIMECALLBACK(id, msg, user, dw1, dw2), PASCAL. A timer that has fallen
 * behind (the game busy loading) fires once and starts again from now. */
void w16_timers_run(uint32_t now) {
    static int running;
    if (running) return;
    running = 1;
    for (int i = 0; i < MAX_TIMERS; i++) {
        if (!g_t[i].on || (int32_t)(now - g_t[i].next) < 0) continue;
        g_t[i].next = (int32_t)(now - g_t[i].next) >= (int32_t)g_t[i].delay ? now + g_t[i].delay : g_t[i].next + g_t[i].delay;
        if (!g_t[i].periodic) g_t[i].on = 0;
        uint16_t words[8] = { (uint16_t)(i + 1), 0, (uint16_t)(g_t[i].user >> 16), (uint16_t)g_t[i].user, 0, 0, 0, 0 };
        w16_call_far((uint16_t)(g_t[i].proc >> 16), (uint16_t)g_t[i].proc, words, 8);
    }
    running = 0;
}

/* ------------------------------------------------------------- mmio */
/* The game reads its .MAV sounds and .DAT scenes with mmioOpen/mmioSeek/
 * mmioRead by name, relative to the current folder; the handle is a file. */
#define HMMIO_BASE 0x4000u
void MMSYSTEM_MMIOOPEN(CPU *cpu) {              /* (name, MMIOINFO far *, flags) -> HMMIO */
    ARGS(12);
    const char *name = w16_str(L()); uint8_t *info = w16_ptr(L()); uint32_t flags = L();
    int h = name ? w16_file_open(name, (int)(flags & 3)) : -2;
    if (h < 0) {
        if (info) info[12] = 2, info[13] = 1;            /* wErrorRet: MMIOERR_CANNOTOPEN (257) */
        RET(0);
    }
    RET(HMMIO_BASE + (uint32_t)h);
}
void MMSYSTEM_MMIOREAD(CPU *cpu) {              /* (hmmio, huge buffer, long n) -> bytes or -1 */
    ARGS(10);
    uint16_t h = W(); uint32_t buf = L(), n = L();
    RET((uint32_t)(h >= HMMIO_BASE ? w16_file_read((uint16_t)(h - HMMIO_BASE), w16_ptr(buf), n) : -1));
}
void MMSYSTEM_MMIOSEEK(CPU *cpu) {              /* (hmmio, long offset, origin) -> where, or -1 */
    ARGS(8);
    uint16_t h = W(); int32_t off = (int32_t)L(); int16_t whence = SW();
    RET((uint32_t)(h >= HMMIO_BASE ? w16_file_seek((uint16_t)(h - HMMIO_BASE), off, whence) : -1));
}
void MMSYSTEM_MMIOCLOSE(CPU *cpu) {             /* (hmmio, flags) */
    ARGS(4);
    uint16_t h = W(); (void)W();
    RET(h >= HMMIO_BASE && w16_file_close((uint16_t)(h - HMMIO_BASE)) == 0 ? 0 : 0x0105u /* MMIOERR_CANNOTCLOSE */);
}
