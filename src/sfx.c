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

/* ------------------------------------------------------------ OPL3 music
 * music=opl3: the game runs as with SHADOW V A (its own AdLib music and
 * effects), and our own pieces fill the silence, on their own emulated OPL3
 * (oplmus.c, own instruments), each looped:
 *  - on the overland map "Shadow over the Lands", once the game's map tune
 *    (sequence 6) is over;
 *  - inside a site "Halls of Shadow"; "Steel and Sorcery" while foes are
 *    alive there (a fight; also after an encounter on the map, once the game's
 *    encounter tune is over) is ready but off for now (OP_FIGHTS).
 * Any tune of the game is heard first: the piece fades out and the right one
 * comes back when that tune is over. Between pieces a short fade. */
#include "oplmus.h"
#include "opl3_theme.inc"

#define OP_ACTORS 0x2968   /* GAME.EXE DS: actor records, 30 bytes; 0-3 heroes, 4-15 others */
#define OP_ACTOR_SIZE 30
#define OP_GAP_US 2.0e6     /* a pause between a tune of the game and our piece */
#define OP_SITE_US 4.5e6    /* entering a site: the map piece fades (1.5 s), then 3 s of quiet */
#define OP_FIGHTS 0        /* 1 = "Steel and Sorcery" while foes are alive in the site */

void machine_opl3_init(Machine *m) {
    m->opl3_music = 1;
    if (!m->op_volume) m->op_volume = 100;
    if (!m->op_theme) m->op_theme = oplmus_open(m->audio_rate > 0 ? m->audio_rate : 44100);
    for (int i = 0; i < 8; i++) m->op_seq_us[i] = 8e6;
    char p[1400]; snprintf(p, sizeof p, "%s/SSI.DAT", m->hostdir);
    FILE *f = fopen(p, "rb");
    if (f) {   /* how long the game's tunes last, from the player's SSI.DAT */
        static uint8_t d[65536]; int len = (int)fread(d, 1, sizeof d, f); fclose(f);
        for (int q = 1; q <= 7; q++) {
            const uint8_t *smf; int sl;
            if (oplmus_ssi_sequence(d, len, q, &smf, &sl)) continue;
            double s = oplmus_smf_seconds(smf, sl);
            if (s > 1 && s < 90) m->op_seq_us[q] = (s + 0.3) * 1e6;
        }
    }
    m->op_tune_us = m->op_seq_us[6];
    m->op_cur = -1;
    machine_logf(m, 0, "OPL3: own pieces for the map (after its tune, %.1f s), the sites and fights\n", m->op_tune_us / 1e6);
}

static void op_fade(Machine *m, double s) {
    if (m->op_theme && oplmus_playing(m->op_theme) && m->op_theme->fade_step == 0) oplmus_fade(m->op_theme, s);
}

void machine_opl3_sequence(Machine *m, int seq) {
    if (!m->opl3_music || seq < 1 || seq > 7) return;
    machine_logf(m, 1, "opl3: sequence %d\n", seq);
    op_fade(m, 0.3);   /* the game's tune first, then a short pause */
    m->op_hold_us = m->time_us + m->op_seq_us[seq] + OP_GAP_US;
    if (seq == 6) m->op_inject = m->op_inject == 2 ? 2 : 0;   /* the game plays it itself */
}

/* foes alive in the site: actors 4-15 that are there, not dead (bit 7) and not retired (mode 6) */
static int op_count_foes(const uint8_t *ds) {
    int n = 0;
    for (int i = 4; i < 16; i++) {
        const uint8_t *a = ds + OP_ACTORS + i * OP_ACTOR_SIZE;
        if (a[0] && !(a[0] & 0x80) && a[1] != 6) n++;
    }
    return n;
}

void machine_opl3_tick(Machine *m) {
    if (!m->opl3_music || !m->op_theme || !m->jr_hook_lin) return;
    const uint8_t *ds = m->mem + (m->jr_hook_lin - 0x4771 + 0xFDD0);
    int phase = ds[0x2260] | (ds[0x2261] << 8);
    if (phase != m->op_last_phase) {
        machine_logf(m, 1, "opl3: phase %d\n", phase);
        /* onto the map: the game plays its map tune (sequence 6) when coming
         * from a site; the first map of a game gets it from us */
        if (phase == 1 && m->time_us >= m->op_hold_us) {
            m->op_hold_us = m->time_us + m->op_tune_us + OP_GAP_US;
            if (m->op_last_phase != 2 && m->op_loop_lin && m->new_music) {   /* off: as the original, no tune here */
                m->op_inject = 1; m->op_inject_at = m->time_us + 0.5e6;
                if (m->op_synth) m->op_hold_us += 1.5e6;   /* the MT-32 driver first sends its setup */
            }
        }
        /* into a site: a moment of quiet first */
        if (phase == 2 && m->op_hold_us < m->time_us + OP_SITE_US) m->op_hold_us = m->time_us + OP_SITE_US;
        m->op_last_phase = phase;
    }
    /* foes, steady for a second (no flapping while monsters appear or die) */
    int foes = phase == 2 ? op_count_foes(ds) > 0 : 0;
    if (foes != m->op_foes_seen) { m->op_foes_seen = foes; m->op_foes_since = m->time_us; }
    if (foes != m->op_foes && m->time_us - m->op_foes_since >= 1e6) {
        m->op_foes = foes;
        machine_logf(m, 1, "opl3: %s\n", foes ? "foes in the site" : "no foes left");
    }
    /* the fight piece is off for now (Vincent, 2026-12-11): set OP_FIGHTS to 1 */
    int want = !m->new_music ? -1 : phase == 1 ? 0 : phase == 2 ? (OP_FIGHTS && m->op_foes ? 2 : 1) : -1;
    int playing = oplmus_playing(m->op_theme), fading = playing && m->op_theme->fade_step > 0;
    if (want < 0) { op_fade(m, 1.5); return; }
    if (playing && m->op_cur == want && !fading) return;
    if (playing && !fading) { op_fade(m, want == 2 ? 0.6 : 1.5); return; }   /* the other piece out at once */
    if (fading) return;
    if (m->time_us < m->op_hold_us) return;               /* a tune of the game, or the pause */
    static const uint8_t *const smf[2][3] = {{opl3_overworld, opl3_site, opl3_battle}, {mt32_overworld, mt32_site, mt32_battle}};
    static const int len[2][3] = {{sizeof opl3_overworld, sizeof opl3_site, sizeof opl3_battle},
                                  {sizeof mt32_overworld, sizeof mt32_site, sizeof mt32_battle}};
    static const char *const name[3] = {"map", "site", "fight"};
    int mt = m->op_synth != NULL;
    oplmus_play(m->op_theme, smf[mt][want], len[mt][want], 1);
    m->op_cur = want;
    machine_logf(m, 1, "opl3: %s piece\n", name[want]);
}

#define OP_MAP_LOOP 0x68E6   /* GAME.EXE: start of the map loop (cmp word [9E14h],20h) */
#define OP_PLAY_SEQ 0xD1DC   /* driver_play_sequence(seq), near, C */
void machine_opl3_game_loaded(Machine *m, uint16_t load_seg) {
    static const uint8_t loop_sig[] = {0x83, 0x3E, 0x14, 0x9E, 0x20, 0x75};
    static const uint8_t seq_sig[] = {0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x0A, 0x80, 0x3E, 0x0C, 0x9E, 0x02};
    uint32_t base = (uint32_t)load_seg << 4;
    m->op_loop_lin = m->op_seq_lin = 0; m->cpu.hook_lin[29] = 0; m->op_inject = 0;
    if (!m->opl3_music) return;
    if (base + OP_PLAY_SEQ + 16 < MEM_SIZE && !memcmp(m->mem + base + OP_MAP_LOOP, loop_sig, sizeof loop_sig)
        && !memcmp(m->mem + base + OP_PLAY_SEQ, seq_sig, sizeof seq_sig)) {
        m->op_loop_lin = m->cpu.hook_lin[29] = base + OP_MAP_LOOP;
        m->op_seq_lin = base + OP_PLAY_SEQ;
        m->cpu.hook_any = 1;
    }
}

/* at the start of a map loop pass: call driver_play_sequence(6) and come
 * back here with every register as it was */
int machine_opl3_hook(Machine *m, CPU *c) {
    if (!m->op_loop_lin) return 0;
    uint32_t lin = ((uint32_t)c->s[CS] << 4) + c->ip;
    if (lin != m->op_loop_lin) return 0;
    if (m->op_inject == 2) {   /* back from the call: drop its argument, restore */
        m->op_inject = 0;
        for (int i = 0; i < 8; i++) c->r[i] = m->op_save_r[i];
        c->s[ES] = m->op_save_es; c->fl = m->op_save_fl;
        return 0;
    }
    if (m->op_inject != 1 || m->time_us < m->op_inject_at || m->journal) return 0;
    if (((uint32_t)c->s[CS] << 4) + OP_PLAY_SEQ != m->op_seq_lin) { m->op_inject = 0; return 0; }
    for (int i = 0; i < 8; i++) m->op_save_r[i] = c->r[i];
    m->op_save_es = c->s[ES]; m->op_save_fl = (uint16_t)c->fl;
    uint16_t sp = (uint16_t)c->r[SP];
    sp -= 2; mem_ww(c, cpu_lin(c, c->s[SS], sp), 6);         /* the argument */
    sp -= 2; mem_ww(c, cpu_lin(c, c->s[SS], sp), c->ip);     /* returns here */
    c->r[SP] = (c->r[SP] & 0xFFFF0000u) | sp;
    c->ip = OP_PLAY_SEQ;
    m->op_inject = 2;
    machine_logf(m, 1, "opl3: the map tune for the first map\n");
    return 1;
}

static void op_synth_out(void *ctx, const uint8_t *msg, int len) { synth_msg((Synth *)ctx, msg, len, 0); }

void machine_mt32_theme_init(Machine *m, Synth *s) {
    machine_opl3_init(m);
    m->op_synth = s;
    if (s && m->op_theme) { m->op_theme->ext = op_synth_out; m->op_theme->ext_ctx = s; }
    machine_logf(m, 0, "MT-32: our own pieces on a second %s\n", s ? synth_name(s) : "(none)");
}

void machine_opl3_render(Machine *m, int32_t *mix, int n) {
    if (m->op_synth) {   /* the sequencer drives the MT-32; its sound, at the fade level */
        static int32_t tmp[64 * 2]; int16_t dummy[64 * 2];
        while (n > 0) {
            int k = n > 64 ? 64 : n;
            int was = m->op_theme && oplmus_playing(m->op_theme);
            if (was) oplmus_render(m->op_theme, dummy, k);
            float g = m->op_theme ? oplmus_level(m->op_theme) : 0;
            if (was && !oplmus_playing(m->op_theme)) m->op_tail = 44100;   /* let the notes die away unheard */
            if (was || m->op_tail > 0) {
                memset(tmp, 0, sizeof(int32_t) * 2 * (size_t)k);
                synth_render(m->op_synth, tmp, k, 100);
                for (int i = 0; i < k * 2; i++) mix[i] += (int32_t)(tmp[i] * g) * m->op_volume / 100;
                if (!was) m->op_tail -= k;
            }
            mix += k * 2; n -= k;
        }
        return;
    }
    if (!m->op_theme || !oplmus_playing(m->op_theme)) return;
    static int16_t buf[4096 * 2];
    while (n > 0) {
        int k = n > 4096 ? 4096 : n;
        oplmus_render(m->op_theme, buf, k);
        for (int i = 0; i < k * 2; i++) mix[i] += buf[i] * m->op_volume / 100;
        mix += k * 2; n -= k;
    }
}
