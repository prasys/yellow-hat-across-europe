/*
 * winmm32_shim.c - the game's sound calls: waveOut for speech, effects and
 * the movies' soundtracks, and MCI for the MIDI music.
 *
 * win32hle's waveOut is a silent device and it has no mciSendCommandA, so
 * both are answered here: the game's WAVEFORMATEX, WAVEHDR and MCI_*_PARMS
 * are read out of guest memory and the work is done by the core
 * (src/core/audio_core.c). A buffer is marked WHDR_DONE, and the game's
 * callback called, when the core says its last sample has been played.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "win32_rt.h"

#define trace madeline_audio_trace

/* ------------------------------------------------------------- waveOut */
#define H_WAVEOUT       0x0A0D1001u
#define WHDR_DONE       0x01u
#define WHDR_PREPARED   0x02u
#define WHDR_INQUEUE    0x10u
#define MM_WOM_OPEN     0x3BBu
#define MM_WOM_CLOSE    0x3BCu
#define MM_WOM_DONE     0x3BDu
#define CALLBACK_TYPEMASK 0x00070000u
#define CALLBACK_WINDOW   0x00010000u
#define CALLBACK_FUNCTION 0x00030000u
#define WAVE_FORMAT_QUERY 0x0001u

static struct { uint32_t cb, inst, cbtype; } W;          /* where the game wants to hear of its buffers */

static void wave_notify(uint32_t msg, uint32_t hdr) {
    if (W.cbtype == CALLBACK_WINDOW) hle_post_message(W.cb, msg, H_WAVEOUT, hdr);
    else if (W.cbtype == CALLBACK_FUNCTION && W.cb) {
        uint32_t a[5] = { H_WAVEOUT, msg, W.inst, hdr, 0 };
        hle_call_guest(W.cb, 5, a);
    }
}
static void wave_done(uint32_t hdr, void *user) {        /* the core: that buffer has been heard */
    (void)user;
    MEM32(hdr + 16) = (MEM32(hdr + 16) & ~WHDR_INQUEUE) | WHDR_DONE;
    wave_notify(MM_WOM_DONE, hdr);
}

static void a_waveOutOpen(void) {                        /* (&hwo, device, &WAVEFORMATEX, callback, instance, flags) */
    uint32_t out = A32(0), fmt = A32(2), flags = A32(5);
    int tag = MEM16(fmt), ch = MEM16(fmt + 2), rate = (int)MEM32(fmt + 4), bits = MEM16(fmt + 14);
    if (trace()) fprintf(stderr, "[audio] waveOutOpen tag %d, %d Hz, %d ch, %d bit, flags 0x%X\n", tag, rate, ch, bits, flags);
    if (tag != 1 || (bits != 8 && bits != 16) || ch < 1 || ch > 2 || rate < 4000) RET(32u /* WAVERR_BADFORMAT */, 6);
    if (flags & WAVE_FORMAT_QUERY) RET(0, 6);
    if (madeline_wave_open(rate, ch, bits, wave_done, NULL) != 0) RET(4u /* MMSYSERR_ALLOCATED */, 6);
    W.cb = A32(3), W.inst = A32(4), W.cbtype = flags & CALLBACK_TYPEMASK;
    if (out) MEM32(out) = H_WAVEOUT;
    wave_notify(MM_WOM_OPEN, 0);
    RET(0, 6);
}
static void a_waveOutPrepareHeader(void)   { if (A32(1)) MEM32(A32(1) + 16) = (MEM32(A32(1) + 16) | WHDR_PREPARED) & ~WHDR_DONE; RET(0, 3); }
static void a_waveOutUnprepareHeader(void) {
    madeline_wave_service();
    uint32_t h = A32(1);
    if (h && (MEM32(h + 16) & WHDR_INQUEUE)) RET(33u /* WAVERR_STILLPLAYING */, 3);
    if (h) MEM32(h + 16) &= ~WHDR_PREPARED;
    RET(0, 3);
}
static void a_waveOutWrite(void) {                       /* (hwo, &WAVEHDR, size) */
    uint32_t h = A32(1);
    if (!madeline_wave_is_open() || !h) RET(5u /* MMSYSERR_INVALHANDLE */, 3);
    /* in the queue before the core is told: it may retire the buffer at once */
    MEM32(h + 16) = (MEM32(h + 16) | WHDR_INQUEUE) & ~WHDR_DONE;
    madeline_wave_write((const uint8_t *)hle_ptr(MEM32(h)), MEM32(h + 4), h);
    RET(0, 3);
}
static void a_waveOutReset(void) { madeline_wave_reset(); RET(0, 1); }
static void a_waveOutClose(void) {
    if (!madeline_wave_is_open()) RET(5u, 1);
    madeline_wave_close();
    wave_notify(MM_WOM_CLOSE, 0);
    memset(&W, 0, sizeof W);
    RET(0, 1);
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
#define MM_MCINOTIFY        0x03B9u
#define MCI_NOTIFY_SUCCESSFUL 1u
#define MCI_MODE_STOP 525u
#define MCI_MODE_PLAY 526u
#define MCI_DEVICE_ID 1u

static uint32_t g_notify_hwnd;                           /* MCI_NOTIFY's window for the play now going */
static void mci_finished(void *user) {
    (void)user;
    if (g_notify_hwnd) hle_post_message(g_notify_hwnd, MM_MCINOTIFY, MCI_NOTIFY_SUCCESSFUL, MCI_DEVICE_ID);
    g_notify_hwnd = 0;
}

static void a_mciSendCommandA(void) {                    /* (device, message, flags, &parms) */
    uint32_t dev = A32(0), msg = A32(1), flags = A32(2), p = A32(3);
    uint32_t rc = 0;
    switch (msg) {
    case MCI_OPEN: {                                     /* MCI_OPEN_PARMS: callback, id, type, element, alias */
        const char *type = p && MEM32(p + 8) > 0xFFFF ? (const char *)hle_ptr(MEM32(p + 8)) : "";
        const char *name = p && (flags & MCI_OPEN_ELEMENT) && MEM32(p + 12) ? (const char *)hle_ptr(MEM32(p + 12)) : NULL;
        char host[1024];
        if (trace()) fprintf(stderr, "[audio] MCI open type \"%s\" file \"%s\"\n", type, name ? name : "");
        if (!name || !hle_host_path(name, host, sizeof host)) { rc = 275u /* MCIERR_FILE_NOT_FOUND */; break; }
        madeline_mci_open(host);
        g_notify_hwnd = 0;
        MEM32(p + 4) = MCI_DEVICE_ID;
        break;
    }
    case MCI_PLAY:                                       /* MCI_PLAY_PARMS: callback, from, to */
        if (trace()) fprintf(stderr, "[audio] MCI play flags 0x%X\n", flags);
        if (!madeline_mci_is_open()) { rc = 263u /* MCIERR_INVALID_DEVICE_ID */; break; }
        g_notify_hwnd = (flags & MCI_NOTIFY) && p ? MEM32(p) & 0xFFFFu ? MEM32(p) : 0 : 0;
        madeline_mci_play((flags & MCI_FROM) && p ? (int)MEM32(p + 4) : -1, mci_finished, NULL);
        break;
    case MCI_SEEK:
        madeline_mci_seek((flags & MCI_SEEK_TO_START) || !p ? 0 : (int)MEM32(p + 4));
        break;
    case MCI_STOP: case MCI_PAUSE:
        if (trace()) fprintf(stderr, "[audio] MCI stop\n");
        madeline_mci_stop();
        g_notify_hwnd = 0;
        break;
    case MCI_RESUME:
        madeline_mci_resume();
        break;
    case MCI_CLOSE:
        if (trace()) fprintf(stderr, "[audio] MCI close\n");
        madeline_mci_close();
        g_notify_hwnd = 0;
        break;
    case MCI_STATUS:                                     /* MCI_STATUS_PARMS: callback, return, item, track */
        if (p && (flags & MCI_STATUS_ITEM)) MEM32(p + 4) = MEM32(p + 8) == 4u /* MCI_STATUS_MODE */ ? (madeline_mci_playing() ? MCI_MODE_PLAY : MCI_MODE_STOP) : 0;
        break;
    case MCI_SET:
        break;
    default:
        if (trace()) fprintf(stderr, "[audio] MCI message 0x%X (device %u) not answered\n", msg, dev);
        break;
    }
    RET(rc, 4);
}

const win32hle_shim madeline_winmm32_shims[] = {
    { "waveOutOpen", a_waveOutOpen }, { "waveOutClose", a_waveOutClose }, { "waveOutReset", a_waveOutReset },
    { "waveOutPrepareHeader", a_waveOutPrepareHeader }, { "waveOutUnprepareHeader", a_waveOutUnprepareHeader },
    { "waveOutWrite", a_waveOutWrite }, { "mciSendCommandA", a_mciSendCommandA },
    { 0, 0 }
};
