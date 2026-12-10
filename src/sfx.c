/* Shadow Sorcerer Enhanced - sound effects with the MT-32 music.
 * GPL-3.0-or-later.
 *
 * With SHADOW V R the game asks its sound driver for an effect with
 * driver_resume_and_call(3, request + 30) (GAME.EXE 0D2C7h; requests 1-21 are
 * effects, higher ones music). The driver plays seven of them as notes on the
 * rhythm part (channel 10) above the drum kit - keys 78, 80, 86, 96, 98 and 99 -
 * where the CM-32L and LAPC-I have their sound effect samples. An original
 * MT-32 has nothing there. Two ways to hear effects anyway:
 *  - MT-32 sounds: those keys are played as other keys of the MT-32's drum
 *    kit (sfx_map, set from the ini file);
 *  - the Amiga samples: the player's own sample files (the 'sfx' folder of
 *    shadow-sorcerer-NG, from the Amiga version) for every request, mixed in
 *    with the music; the rhythm keys above the drum kit are then left out.
 * Nothing of the game is shipped with this program. */
#include "machine.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define strcasecmp _stricmp
#else
#include <strings.h>
#endif

/* request -> sample file (the slot map of shadow-sorcerer-NG) */
static const char *const req_file[22] = { NULL,
    "arrow_hit.wav", "menu.wav", "hurt.wav", "death.wav", "footstep.wav", "attack_swing.wav",
    "arrow_hit_plus2.wav", "sling_stone.wav", "fireball.wav", "fireball.wav", "fireball.wav",
    "fireball.wav", "spellcast.wav", "explosion.wav", "explosion.wav", "explosion.wav",
    "explosion.wav", "explosion.wav", "explosion.wav", "explosion.wav", "explosion.wav" };

static int16_t *load_wav(const char *path, int *frames, int *rate) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); long size = ftell(f); fseek(f, 0, SEEK_SET);
    if (size < 44 || size > 4 * 1024 * 1024) { fclose(f); return NULL; }
    uint8_t *d = malloc((size_t)size);
    if (!d || fread(d, 1, (size_t)size, f) != (size_t)size) { fclose(f); free(d); return NULL; }
    fclose(f);
    int16_t *out = NULL;
    if (!memcmp(d, "RIFF", 4) && !memcmp(d + 8, "WAVE", 4)) {
        int ch = 0, bits = 0; long p = 12;
        while (p + 8 <= size) {
            uint32_t len = d[p + 4] | (d[p + 5] << 8) | (d[p + 6] << 16) | ((uint32_t)d[p + 7] << 24);
            const uint8_t *c = d + p + 8;
            if (!memcmp(d + p, "fmt ", 4) && len >= 16) {
                ch = c[2] | (c[3] << 8);
                *rate = (int)(c[4] | (c[5] << 8) | (c[6] << 16) | ((uint32_t)c[7] << 24));
                bits = c[14] | (c[15] << 8);
            } else if (!memcmp(d + p, "data", 4) && ch >= 1 && (bits == 8 || bits == 16) && *rate > 0) {
                if (len > (uint32_t)(size - p - 8)) len = (uint32_t)(size - p - 8);
                int bpf = ch * bits / 8, n = (int)(len / (uint32_t)bpf);
                out = malloc((size_t)(n ? n : 1) * sizeof *out);
                for (int i = 0; out && i < n; i++) {
                    const uint8_t *s = c + i * bpf;   /* first channel */
                    out[i] = bits == 16 ? (int16_t)(s[0] | (s[1] << 8)) : (int16_t)((s[0] - 128) << 8);
                }
                *frames = n;
                break;
            }
            p += 8 + len + (len & 1);
        }
    }
    free(d);
    return out;
}

int machine_sfx_load(Machine *m, const char *dir) {
    int loaded = 0;
    for (int r = 1; r < 22; r++) {
        free(m->sfx_pcm[r]); m->sfx_pcm[r] = NULL;
        /* share the samples that several requests use */
        int same = 0;
        for (int k = 1; k < r; k++) if (!strcmp(req_file[k], req_file[r]) && m->sfx_pcm[k]) { same = k; break; }
        if (same) {
            m->sfx_pcm[r] = malloc((size_t)m->sfx_len[same] * sizeof(int16_t));
            if (m->sfx_pcm[r]) memcpy(m->sfx_pcm[r], m->sfx_pcm[same], (size_t)m->sfx_len[same] * sizeof(int16_t));
            m->sfx_len[r] = m->sfx_len[same]; m->sfx_rate[r] = m->sfx_rate[same];
            continue;
        }
        char path[1400];
        snprintf(path, sizeof path, "%s/%s", dir, req_file[r]);
        m->sfx_pcm[r] = load_wav(path, &m->sfx_len[r], &m->sfx_rate[r]);
        if (m->sfx_pcm[r]) loaded++;
    }
    return loaded;
}

/* the game asks the driver for an effect (hook at 0D2C7h) */
void machine_sfx_request(Machine *m, int entry, int arg) {
    if (entry != 3 || m->sfx_mode != SFX_AMIGA) return;
    int r = arg >= 30 ? arg - 30 : arg >= 10 ? arg - 10 : arg;
    if (r < 1 || r > 21 || !m->sfx_pcm[r]) return;
    machine_logf(m, 1, "sfx: request %d\n", r);
    int v = 0;
    for (int i = 0; i < SFX_VOICES; i++) if (!m->sfx_voice[i].pcm) { v = i; break; } else if (m->sfx_voice[i].pos > m->sfx_voice[v].pos) v = i;
    m->sfx_voice[v].pcm = m->sfx_pcm[r];
    m->sfx_voice[v].len = m->sfx_len[r];
    m->sfx_voice[v].step = (double)m->sfx_rate[r] / (m->audio_rate > 0 ? m->audio_rate : 44100);
    m->sfx_voice[v].pos = 0;
}

/* one output frame of the playing samples */
int machine_sfx_frame(Machine *m) {
    int sum = 0;
    for (int i = 0; i < SFX_VOICES; i++) {
        SfxVoice *v = &m->sfx_voice[i];
        if (!v->pcm) continue;
        int k = (int)v->pos;
        if (k >= v->len) { v->pcm = NULL; continue; }
        double f = v->pos - k;
        int a = v->pcm[k], b = k + 1 < v->len ? v->pcm[k + 1] : 0;
        sum += (int)(a + (b - a) * f);
        v->pos += v->step;
    }
    return sum * m->sfx_volume / 100;
}

/* MIDI to the synth: the effect keys of the rhythm part (above the drum kit) */
int machine_sfx_midi(Machine *m, uint8_t *msg, int len) {
    if (len != 3 || (msg[0] & 0x0F) != 9 || (msg[0] & 0xE0) != 0x80 || msg[1] < 77) return 1;
    if (m->sfx_mode == SFX_AMIGA) return 0;   /* the samples play them */
    if (m->sfx_mode == SFX_MT32_KEYS) {
        if (!m->sfx_map[msg[1]]) return 0;
        msg[1] = m->sfx_map[msg[1]];
    }
    return 1;
}

/* "78:41 80:37 ..." */
void machine_sfx_set_map(Machine *m, const char *s) {
    memset(m->sfx_map, 0, sizeof m->sfx_map);
    while (s && *s) {
        char *e;
        long from = strtol(s, &e, 10);
        if (e == s) { s++; continue; }
        s = e;
        if (*s != ':') continue;
        long to = strtol(s + 1, &e, 10);
        s = e;
        if (from >= 0 && from < 128 && to > 0 && to < 128) m->sfx_map[from] = (uint8_t)to;
    }
}

/* ------------------------------------------------------------ Amiga music
 * music=amiga: the game runs as with SHADOW V R, the MIDI goes nowhere, and
 * the music of the Amiga version (the player's own Ogg files, e.g. the music
 * folder of shadow-sorcerer-NG) follows the game as in that port:
 *  - title.ogg while INTRO.EXE runs;
 *  - overworld.ogg (once) for driver_play_sequence(6) (GAME.EXE 0D1DCh) and
 *    when the party is back on the map (DS:2260h phase 1, DS:227Ah map 1);
 *  - encounter.ogg (once) for the sequences 2-5 (monsters, the dragon);
 *  - dungeon.ogg looping while the party is inside a site (phase 2, map not 1),
 *    after an encounter sting has ended. */
#define STB_VORBIS_HEADER_ONLY
#include "../third_party/stb_vorbis.c"

static const char *const am_names[AM_TRACKS] = {NULL, "title.ogg", "overworld.ogg", "encounter.ogg", "dungeon.ogg"};

int machine_amiga_load_music(Machine *m, const char *dir) {
    int n = 0;
    for (int t = 1; t < AM_TRACKS; t++) {
        char path[1400];
        snprintf(path, sizeof path, "%s/%s", dir, am_names[t]);
        int ch = 0, rate = 0;
        short *pcm = NULL;
        int frames = stb_vorbis_decode_filename(path, &ch, &rate, &pcm);
        free(m->am_pcm[t]); m->am_pcm[t] = NULL;
        if (frames <= 0 || !pcm || ch < 1 || ch > 2 || rate <= 0) { free(pcm); continue; }
        m->am_pcm[t] = pcm; m->am_frames[t] = frames; m->am_rate[t] = rate; m->am_ch[t] = ch;
        n++;
    }
    return n;
}

static void am_start(Machine *m, int t) {
    if (t <= 0 || t >= AM_TRACKS || !m->am_pcm[t]) { m->am_cur = 0; return; }
    m->am_cur = t; m->am_pos = 0;
}
static void am_play(Machine *m, int t) {
    if (t == AM_DUNGEON) {
        if (m->am_cur == AM_ENCOUNTER) { m->am_dungeon_pending = 1; return; }   /* after the sting */
        m->am_dungeon_pending = 0;
        am_start(m, t);
        return;
    }
    if (t == AM_TITLE || t == AM_OVERWORLD) m->am_dungeon_pending = 0;
    else if (t == AM_ENCOUNTER && m->am_cur == AM_DUNGEON) m->am_dungeon_pending = 1;
    am_start(m, t);
}

void machine_amiga_sequence(Machine *m, int seq) {
    if (!m->amiga_music) return;
    machine_logf(m, 1, "amiga: sequence %d\n", seq);
    if (seq == 6) am_play(m, AM_OVERWORLD);
    else if (seq >= 2 && seq <= 5) am_play(m, AM_ENCOUNTER);
}

void machine_amiga_program(Machine *m, const char *name) {
    if (!m->amiga_music) return;
    if (!strcasecmp(name, "INTRO.EXE")) am_play(m, AM_TITLE);
    else if (!strcasecmp(name, "GAME.EXE") && m->am_cur == AM_TITLE) m->am_cur = 0;
}

/* the game's state, once in a while: the map or a site */
void machine_amiga_tick(Machine *m) {
    if (!m->amiga_music || !m->jr_hook_lin) return;
    const uint8_t *ds = m->mem + (m->jr_hook_lin - 0x4771 + 0xFDD0);
    int phase = ds[0x2260] | (ds[0x2261] << 8), map = ds[0x227A];
    if (phase == 1 && map == 1 && (m->am_last_phase != 1 || m->am_last_map != 1)) am_play(m, AM_OVERWORLD);
    m->am_last_phase = phase; m->am_last_map = map;
    if (phase == 1 && map == 1) { if (m->am_cur == AM_DUNGEON) m->am_cur = 0; }
    else if (phase == 2 && map != 1 && !m->am_cur) am_play(m, AM_DUNGEON);
}

void machine_amiga_frame(Machine *m, int *l, int *r) {
    if (!m->am_cur) return;
    /* a track that has not begun yet waits for a journal entry the game has
     * just referred to (the new game: entry 1 after the opening text) */
    if (m->am_pos == 0 && (m->journal || (m->jr_pending && m->jr_pending_panel))) return;
    int t = m->am_cur;
    int k = (int)m->am_pos;
    if (k >= m->am_frames[t]) {
        if (t == AM_DUNGEON) { m->am_pos -= m->am_frames[t]; k = (int)m->am_pos; }
        else {
            m->am_cur = 0;
            if (m->am_dungeon_pending) { m->am_dungeon_pending = 0; am_start(m, AM_DUNGEON); }
            return;
        }
    }
    const short *p = m->am_pcm[t];
    int ch = m->am_ch[t], k1 = k + 1 < m->am_frames[t] ? k + 1 : k;
    double f = m->am_pos - k;
    int a0 = p[k * ch], a1 = p[k1 * ch];
    int b0 = ch == 2 ? p[k * ch + 1] : a0, b1 = ch == 2 ? p[k1 * ch + 1] : a1;
    *l += (int)((a0 + (a1 - a0) * f) * m->am_volume / 100);
    *r += (int)((b0 + (b1 - b0) * f) * m->am_volume / 100);
    m->am_pos += (double)m->am_rate[t] / (m->audio_rate > 0 ? m->audio_rate : 44100);
}
