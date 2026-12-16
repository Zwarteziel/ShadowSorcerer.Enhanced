/* ZWZ.DOS.Enhanced.Core - MIDI synthesizers: Munt (MT-32), Nuked-SC55 (Sound
 * Canvas), real MIDI ports (Windows, winmm) and the game's own. From
 * BloodNet Enhanced. GPL-3.0-or-later. */
#include "midi.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef CORE_MT32
#include <mt32emu.h>
#endif
#ifdef _WIN32
#include <windows.h>
#include <mmsystem.h>
#endif

#ifdef CORE_SC55
/* the Nuked-SC55 core (third_party/nuked-sc55, C++ with C linkage) */
int sc55_open(const char *dir, char *err, int errlen);
void sc55_midi(const unsigned char *b, int n);
int sc55_render(short *out, int frames);
#endif

#define QUEUE 4096
typedef struct { double t; int len; uint8_t data[512]; } Event;

struct Synth {
    int kind;
    char name[160];
    int rate;
#ifdef CORE_MT32
    /* Munt */
    mt32emu_context mt;
#endif
    /* SC-55: its own rate, resampled linearly */
    int src_rate; double src_pos; short src_prev[2], src_cur[2];
    int sc55_started;
    /* the game's own */
    SynthGame game; void *game_ctx;
#ifdef _WIN32
    /* real port */
    HMIDIOUT out;
    HANDLE thread; CRITICAL_SECTION lock; volatile int quit;
    Event *q; int q_head, q_tail;
    double emu_ref, wall_ref;     /* emulated us <-> wall ms */
    int rev0; int sysex_delay_ms;
    uint8_t long_buf[1024];
#endif
};

int synth_kind(const Synth *s) { return s ? s->kind : SYNTH_NONE; }
const char *synth_name(const Synth *s) { return s ? s->name : ""; }
void *synth_game_ctx(const Synth *s) { return s && s->kind == SYNTH_GAME ? s->game_ctx : NULL; }

Synth *synth_open_game(const SynthGame *g, void *ctx, const char *name, int rate) {
    Synth *s = calloc(1, sizeof *s);
    s->kind = SYNTH_GAME; s->rate = rate; s->game = *g; s->game_ctx = ctx;
    snprintf(s->name, sizeof s->name, "%s", name ? name : "game synthesizer");
    return s;
}

#ifdef _WIN32
static double wall_ms(void) {
    static LARGE_INTEGER f; LARGE_INTEGER c;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart * 1000.0 / (double)f.QuadPart;
}
static void port_send(Synth *s, const Event *e) {
    if (e->data[0] == 0xF0) {
        MIDIHDR h; memset(&h, 0, sizeof h);
        memcpy(s->long_buf, e->data, (size_t)e->len);
        h.lpData = (LPSTR)s->long_buf; h.dwBufferLength = (DWORD)e->len;
        if (midiOutPrepareHeader(s->out, &h, sizeof h) == MMSYSERR_NOERROR) {
            midiOutLongMsg(s->out, &h, sizeof h);
            for (int i = 0; i < 500 && !(h.dwFlags & MHDR_DONE); i++) Sleep(1);
            midiOutUnprepareHeader(s->out, &h, sizeof h);
        }
        /* a first-generation MT-32 needs time to digest a SysEx message;
         * without it: "Exc. Buffer overflow" and wrong sounds */
        if (s->rev0) Sleep((DWORD)s->sysex_delay_ms);
    } else {
        DWORD m = e->data[0] | (e->len > 1 ? e->data[1] << 8 : 0) | (e->len > 2 ? e->data[2] << 16 : 0);
        midiOutShortMsg(s->out, m);
    }
}
static DWORD WINAPI port_thread(LPVOID arg) {
    Synth *s = arg;
    const double latency = 40.0;   /* ms: smooths out the emulation running in bursts */
    while (!s->quit) {
        EnterCriticalSection(&s->lock);
        if (s->q_head == s->q_tail) { LeaveCriticalSection(&s->lock); Sleep(1); continue; }
        Event e = s->q[s->q_head];
        double due = s->wall_ref + (e.t - s->emu_ref) / 1000.0 + latency;
        double now = wall_ms();
        if (now < due && due - now < 1000.0) { LeaveCriticalSection(&s->lock); Sleep(due - now > 2 ? 2 : 1); continue; }
        s->q_head = (s->q_head + 1) % QUEUE;
        LeaveCriticalSection(&s->lock);
        port_send(s, &e);
    }
    return 0;
}
#endif

void synth_list_ports(char *out, int outsz) {
    out[0] = 0;
#ifdef _WIN32
    UINT n = midiOutGetNumDevs();
    int o = 0;
    for (UINT i = 0; i < n; i++) {
        MIDIOUTCAPSA caps;
        if (midiOutGetDevCapsA(i, &caps, sizeof caps) == MMSYSERR_NOERROR)
            o += snprintf(out + o, (size_t)(outsz - o > 0 ? outsz - o : 0), "%s\"%s\"", o ? ", " : "", caps.szPname);
    }
#endif
}

static int contains_ci(const char *hay, const char *needle) {
    size_t n = strlen(needle);
    for (; *hay; hay++) {
        size_t i = 0;
        while (i < n && hay[i] && ((hay[i] | 32) == (needle[i] | 32))) i++;
        if (i == n) return 1;
    }
    return 0;
}

static int mt32_model_pref;   /* 0 = CM-32L if present, 1 = MT-32 */
void synth_set_mt32_model(int mt32) { mt32_model_pref = mt32 ? 1 : 0; }

Synth *synth_open(int kind, const char *arg, int rate, int rev0, char *err, int errlen) {
    Synth *s = calloc(1, sizeof *s);
    s->kind = kind; s->rate = rate;
    err[0] = 0;
    if (kind == SYNTH_MT32EMU) {
#ifndef CORE_MT32
        snprintf(err, (size_t)errlen, "MT-32 emulation not built in (CORE_SOUND mt32)"); free(s); return NULL;
#else
        mt32emu_report_handler_i rh = {0};
        s->mt = mt32emu_create_context(rh, NULL);
        char p[1200];
        int ok = 1;
        /* a matching pair: CM-32L (= LAPC-I, what most games were written for) or MT-32 */
        static const char *sets[2][4] = {
            {"CM32L_CONTROL.ROM", "cm32l_control.rom", "CM32L_PCM.ROM", "cm32l_pcm.rom"},
            {"MT32_CONTROL.ROM", "mt32_control.rom", "MT32_PCM.ROM", "mt32_pcm.rom"}};
        int have_c = 0, have_p = 0;
        for (int k = 0; k < 2 && !(have_c && have_p); k++) {
            const char **set = sets[mt32_model_pref == 1 ? 1 - k : k];
            FILE *f; char c[1200] = "", q[1200] = "";
            for (int i = 0; i < 2 && !c[0]; i++) { snprintf(p, sizeof p, "%s/%s", arg, set[i]); if ((f = fopen(p, "rb"))) { fclose(f); strcpy(c, p); } }
            for (int i = 2; i < 4 && !q[0]; i++) { snprintf(p, sizeof p, "%s/%s", arg, set[i]); if ((f = fopen(p, "rb"))) { fclose(f); strcpy(q, p); } }
            if (!c[0] || !q[0]) continue;
            if (have_c || have_p) { mt32emu_free_context(s->mt); s->mt = mt32emu_create_context(rh, NULL); }
            have_c = mt32emu_add_rom_file(s->mt, c) == MT32EMU_RC_ADDED_CONTROL_ROM;
            have_p = mt32emu_add_rom_file(s->mt, q) == MT32EMU_RC_ADDED_PCM_ROM;
        }
        if (!have_c || !have_p) { snprintf(err, (size_t)errlen, "MT-32 ROMs not found in %s", arg); ok = 0; }
        if (ok) {
            mt32emu_set_stereo_output_samplerate(s->mt, rate);
            mt32emu_set_samplerate_conversion_quality(s->mt, MT32EMU_SRCQ_GOOD);
            if (mt32emu_open_synth(s->mt) != MT32EMU_RC_OK) { snprintf(err, (size_t)errlen, "MT-32 emulation could not start"); ok = 0; }
        }
        if (!ok) { mt32emu_free_context(s->mt); free(s); return NULL; }
        mt32emu_rom_info ri; mt32emu_get_rom_info(s->mt, &ri);
        const char *rd = ri.control_rom_description ? ri.control_rom_description : "MT-32";
        snprintf(s->name, sizeof s->name, "%s emulation (Munt, %s)", ri.control_rom_id && strstr(ri.control_rom_id, "cm32l") ? "CM-32L" : "MT-32", rd);
        return s;
#endif
    }
    if (kind == SYNTH_SC55) {
#ifndef CORE_SC55
        snprintf(err, (size_t)errlen, "Sound Canvas emulation not built in (CORE_SOUND sc55)"); free(s); return NULL;
#else
        static int sc55_in_use;
        if (sc55_in_use) { snprintf(err, (size_t)errlen, "Sound Canvas emulation already in use"); free(s); return NULL; }
        s->src_rate = sc55_open(arg, err, errlen);
        if (!s->src_rate) { free(s); return NULL; }
        sc55_in_use = 1;
        const char *b = strrchr(arg, '/'); const char *b2 = strrchr(arg, '\\');
        if (b2 > b) b = b2;
        snprintf(s->name, sizeof s->name, "Sound Canvas emulation (Nuked-SC55, %s)", b ? b + 1 : arg);
        return s;
#endif
    }
#ifdef _WIN32
    if (kind == SYNTH_PORT) {
        UINT n = midiOutGetNumDevs(), id = (UINT)-1;
        for (UINT i = 0; i < n; i++) {
            MIDIOUTCAPSA caps;
            if (midiOutGetDevCapsA(i, &caps, sizeof caps) == MMSYSERR_NOERROR && contains_ci(caps.szPname, arg)) {
                id = i; snprintf(s->name, sizeof s->name, "MIDI port \"%s\"", caps.szPname); break;
            }
        }
        if (id == (UINT)-1) { snprintf(err, (size_t)errlen, "MIDI port \"%s\" not found", arg); free(s); return NULL; }
        if (midiOutOpen(&s->out, id, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) { snprintf(err, (size_t)errlen, "MIDI port \"%s\" could not be opened (in use?)", arg); free(s); return NULL; }
        s->rev0 = rev0; s->sysex_delay_ms = 40;
        s->q = calloc(QUEUE, sizeof(Event));
        InitializeCriticalSection(&s->lock);
        s->wall_ref = wall_ms(); s->emu_ref = 0;
        s->thread = CreateThread(NULL, 0, port_thread, s, 0, NULL);
        return s;
    }
#else
    (void)contains_ci; (void)rev0;
    (void)mt32_model_pref;
    if (kind == SYNTH_PORT) { snprintf(err, (size_t)errlen, "MIDI ports are only available on Windows"); free(s); return NULL; }
#endif
    snprintf(err, (size_t)errlen, "no synthesizer");
    free(s);
    return NULL;
}

void synth_msg(Synth *s, const uint8_t *msg, int len, double t_us) {
    if (!s || len <= 0) return;
    switch (s->kind) {
#ifdef CORE_MT32
    case SYNTH_MT32EMU:
        if (msg[0] == 0xF0) mt32emu_play_sysex(s->mt, msg, (mt32emu_bit32u)len);
        else mt32emu_play_msg(s->mt, (mt32emu_bit32u)(msg[0] | (len > 1 ? msg[1] << 8 : 0) | (len > 2 ? msg[2] << 16 : 0)));
        break;
#endif
#ifdef CORE_SC55
    case SYNTH_SC55:
        sc55_midi(msg, len);
        break;
#endif
    case SYNTH_GAME:
        if (s->game.msg) s->game.msg(s->game_ctx, msg, len, t_us);
        break;
#ifdef _WIN32
    case SYNTH_PORT: {
        if (len > 512) return;
        EnterCriticalSection(&s->lock);
        int nt = (s->q_tail + 1) % QUEUE;
        if (nt != s->q_head) {
            Event *e = &s->q[s->q_tail];
            e->t = t_us; e->len = len; memcpy(e->data, msg, (size_t)len);
            s->q_tail = nt;
        }
        LeaveCriticalSection(&s->lock);
        break;
    }
#endif
    default: (void)t_us; break;
    }
}

void synth_render(Synth *s, int32_t *mix, int n, int vol) {
    if (!s || n <= 0) return;
    if (s->kind == SYNTH_GAME) { if (s->game.render) s->game.render(s->game_ctx, mix, n, vol); return; }
#ifdef CORE_MT32
    static short buf[8192 * 2];
    if (s->kind == SYNTH_MT32EMU) {
        while (n > 0) {
            int k = n > 8192 ? 8192 : n;
            mt32emu_render_bit16s(s->mt, buf, (mt32emu_bit32u)k);
            for (int i = 0; i < k * 2; i++) mix[i] += buf[i] * vol / 100;
            mix += k * 2; n -= k;
        }
        return;
    }
#endif
#ifdef CORE_SC55
    if (s->kind == SYNTH_SC55) {
        double step = (double)s->src_rate / s->rate;
        for (int i = 0; i < n; i++) {
            s->src_pos += step;
            while (s->src_pos >= 1.0) {
                s->src_pos -= 1.0;
                s->src_prev[0] = s->src_cur[0]; s->src_prev[1] = s->src_cur[1];
                sc55_render(s->src_cur, 1);
            }
            double f = s->src_pos;
            int l = (int)(s->src_prev[0] + (s->src_cur[0] - s->src_prev[0]) * f);
            int r = (int)(s->src_prev[1] + (s->src_cur[1] - s->src_prev[1]) * f);
            mix[i * 2] += l * vol / 100; mix[i * 2 + 1] += r * vol / 100;
        }
    }
#endif
}

void synth_sync_clock(Synth *s, double t_us) {
#ifdef _WIN32
    if (s && s->kind == SYNTH_PORT) {
        EnterCriticalSection(&s->lock);
        s->emu_ref = t_us; s->wall_ref = wall_ms();
        LeaveCriticalSection(&s->lock);
    }
#else
    (void)s; (void)t_us;
#endif
}

void synth_silence(Synth *s, double t_us) {
    if (!s) return;
    for (int ch = 0; ch < 16; ch++) {
        uint8_t m1[3] = {(uint8_t)(0xB0 | ch), 123, 0}, m2[3] = {(uint8_t)(0xB0 | ch), 120, 0};
        synth_msg(s, m1, 3, t_us); synth_msg(s, m2, 3, t_us);
    }
}

void synth_close(Synth *s) {
    if (!s) return;
#ifdef CORE_MT32
    if (s->kind == SYNTH_MT32EMU) { mt32emu_close_synth(s->mt); mt32emu_free_context(s->mt); }
#endif
    if (s->kind == SYNTH_GAME && s->game.close) s->game.close(s->game_ctx);
#ifdef _WIN32
    if (s->kind == SYNTH_PORT) {
        for (int i = 0; i < 300 && s->q_head != s->q_tail; i++) Sleep(1);   /* let the last messages go out */
        s->quit = 1;
        WaitForSingleObject(s->thread, 1000);
        midiOutReset(s->out);
        midiOutClose(s->out);
        DeleteCriticalSection(&s->lock);
        free(s->q);
    }
#endif
    free(s);
}

