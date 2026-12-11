/* Shadow Sorcerer Enhanced - headless test runner: runs the game with a
 * scripted input timeline and writes screenshots as PPM. Usage:
 *   headless <gamedir> <total_ms> <script> [loglevel]
 * Environment: SSE_ARGS (default "v r"), SSE_SYNTH=mt32emu:<romdir>, SSE_OPL3=1 (music=opl3, with SSE_ARGS="V A"),
 * SSE_WAV=<file.wav>, SSE_DUMP=<memory dump at the end>.
 * Script lines:  <ms> key <hex scancode> [ext]   (press, release after 80 ms)
 *                <ms> type <text>
 *                <ms> shot <name>
 *                <ms> mouse <x0..1> <y0..1>
 *                <ms> click <buttons>
 *                <ms> log <level>
 *                <ms> state */
#include "../src/machine.h"
#include "../src/hle.h"
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

typedef struct { double t; char cmd[16]; char arg[128]; } Ev;

static int ascii_to_scan(char ch, int *shift) {
    static const char *row = "\x1b" "1234567890-=\b\tqwertyuiop[]\r\0asdfghjkl;'`\0\\zxcvbnm,./";
    *shift = 0;
    if (isupper((unsigned char)ch)) { *shift = 1; ch = (char)tolower((unsigned char)ch); }
    if (ch == ' ') return 0x39;
    for (int i = 0; i < 0x35; i++) if (row[i] == ch && ch) return i + 1;
    return 0;
}

static void shot(Machine *m, const char *name) {
    static uint32_t buf[640 * 480];
    int w, h;
    machine_render(m, buf, &w, &h);
    char fn[256]; snprintf(fn, sizeof fn, "%s.ppm", name);
    FILE *f = fopen(fn, "wb");
    fprintf(f, "P6 %d %d 255\n", w, h);
    for (int i = 0; i < w * h; i++) { uint32_t p = buf[i]; fputc(p & 255, f); fputc((p >> 8) & 255, f); fputc((p >> 16) & 255, f); }
    fclose(f);
    { long nz=0; for (int i=0;i<4*65536;i++) nz += m->vram && m->vram[i]!=0;
      fprintf(stderr, "[vga] nz=%ld start=%02X%02X attr:", nz, m->crtc[0x0C], m->crtc[0x0D]);
      for (int i=0;i<16;i++) fprintf(stderr," %02X",m->attr[i]);
      fprintf(stderr," dac:"); for (int i=0;i<16;i++) fprintf(stderr," %02X%02X%02X",m->dac[i][0],m->dac[i][1],m->dac[i][2]);
      fprintf(stderr," mask=%02X\n", m->dac_mask);
      fprintf(stderr,"[vga] blocks:"); for (int b=0;b<8;b++){ long k=0; for(int p=0;p<4;p++) for(int i=0;i<0x2000;i++) k+=m->vram[p*65536+b*0x2000+i]!=0; fprintf(stderr," %ld",k);} fprintf(stderr,"\n"); }
    fprintf(stderr, "[shot] %s (%dx%d) mode %02X t=%.0fms CS:IP=%04X:%04X midi=%llu watch=%llu\n", fn, w, h, m->vmode, m->time_us / 1000, m->cpu.s[CS], m->cpu.ip, (unsigned long long)m->midi_count, (unsigned long long)m->cpu.watch_hits);
}

static void state(Machine *m) {
    CPU *c = &m->cpu;
    fprintf(stderr, "[state] t=%.0fms CS:IP=%04X:%04X SS:SP=%04X:%04X EAX=%08X EBX=%08X ECX=%08X EDX=%08X ESI=%08X EDI=%08X DS=%04X ES=%04X FL=%04X halted=%d psp=%04X ips=%.1f\n",
            m->time_us / 1000, c->s[CS], c->ip, c->s[SS], (unsigned)R16(c, SP), c->r[EAX], c->r[EBX], c->r[ECX], c->r[EDX], c->r[ESI], c->r[EDI], c->s[DS], c->s[ES], (unsigned)c->fl, c->halted, m->psp_seg, m->ips);
    fprintf(stderr, "[state] int counts: 08=%llu 10=%llu 16=%llu 21=%llu 2F=%llu 33=%llu 67=%llu; vmode %02X\n",
            (unsigned long long)m->int_count[8], (unsigned long long)m->int_count[0x10], (unsigned long long)m->int_count[0x16], (unsigned long long)m->int_count[0x21],
            (unsigned long long)m->int_count[0x2F], (unsigned long long)m->int_count[0x33], (unsigned long long)m->int_count[0x67], m->vmode);
    fprintf(stderr, "[state] recent:");
    for (int i = 0; i < 16; i++) { uint32_t t = c->trace[(c->trace_pos - 16 + i) & 63]; fprintf(stderr, " %04X:%04X", t >> 16, t & 0xFFFF); }
    fprintf(stderr, "\n");
}

int main(int argc, char **argv) {
    if (argc < 4) { fprintf(stderr, "usage: headless <gamedir> <ms> <script> [loglevel]\n"); return 1; }
    MachineConfig cfg = {0};
    cfg.hostdir = argv[1];
    cfg.program = "SHADOW.COM";
    cfg.args = getenv("SSE_ARGS") ? getenv("SSE_ARGS") : "v r";
    Machine *m = machine_create(&cfg);
    if (!m) return 1;
    if (argc > 4) m->log_level = atoi(argv[4]);
    m->hx_on = getenv("SSE_TERRAIN") ? atoi(getenv("SSE_TERRAIN")) : 2;
    m->hx_clock = getenv("SSE_CLOCK") ? atoi(getenv("SSE_CLOCK")) : 1;
    m->hx_top = getenv("SSE_PANEL_TOP") ? atoi(getenv("SSE_PANEL_TOP")) : 0;
    m->ii_enabled = 1; m->lore_spells = m->lore_monsters = 1; m->hi_enabled = 1;
    if (getenv("SSE_SPEED")) m->move_speed = atoi(getenv("SSE_SPEED"));
    m->pathfinding = getenv("SSE_PATH") ? atoi(getenv("SSE_PATH")) : 3;
    m->fireball_target = getenv("SSE_FIREBALL") ? atoi(getenv("SSE_FIREBALL")) : 0;
    m->spell_aim = getenv("SSE_AIM") ? atoi(getenv("SSE_AIM")) : 1;
    if (getenv("SSE_FACING")) m->keep_facing = atoi(getenv("SSE_FACING"));
    m->kbd_modern = getenv("SSE_KBD") ? atoi(getenv("SSE_KBD")) : 1;
    m->map_speed = getenv("SSE_MAPSPEED") ? atoi(getenv("SSE_MAPSPEED")) : 100;
    if (!m->log) m->log = stderr;
    if (getenv("SSE_TRACE_CS")) { m->cpu.trace_cs = (int)strtol(getenv("SSE_TRACE_CS"), NULL, 16); m->cpu.trace_left = getenv("SSE_TRACE_N") ? atol(getenv("SSE_TRACE_N")) : 2000; }
    if (getenv("SSE_CLOCK")) m->clock_base = atof(getenv("SSE_CLOCK"));
    if (getenv("SSE_SYNTH")) {   /* mt32emu:<romdir> */
        char err[256]; const char *sy = getenv("SSE_SYNTH");
        synth_set_mt32_model(getenv("SSE_MT32MODEL") && !strcmp(getenv("SSE_MT32MODEL"), "mt32"));
        int kind = !strncmp(sy, "mt32emu:", 8) ? SYNTH_MT32EMU : SYNTH_NONE;
        m->synth = synth_open(kind, strchr(sy, ':') ? strchr(sy, ':') + 1 : "", 44100, 0, err, sizeof err);
        fprintf(stderr, "synth: %s %s\n", synth_name(m->synth), m->synth ? "" : err);
    }
    m->new_music = getenv("SSE_NEWMUSIC") ? atoi(getenv("SSE_NEWMUSIC")) : 1;
    if (getenv("SSE_OPL3")) machine_opl3_init(m);
    if (getenv("SSE_MT32THEME") && getenv("SSE_SYNTH")) {   /* our pieces on a second Munt, as with music=mt32 */
        char err[256];
        Synth *ts = synth_open(SYNTH_MT32EMU, strchr(getenv("SSE_SYNTH"), ':') + 1, 44100, 0, err, sizeof err);
        if (ts) machine_mt32_theme_init(m, ts);
    }
    if (getenv("SSE_SFX")) {   /* amiga:<dir> or keys:<map> */
        const char *v = getenv("SSE_SFX");
        if (!strncmp(v, "amiga:", 6)) { m->sfx_mode = SFX_AMIGA; fprintf(stderr, "sfx: %d samples\n", machine_sfx_load(m, v + 6)); }
        else if (!strncmp(v, "keys:", 5)) { m->sfx_mode = SFX_MT32_KEYS; machine_sfx_set_map(m, v + 5); }
        else if (!strncmp(v, "amigamusic:", 11)) {   /* <NG folder> with music and sfx */
            char d[1200]; m->amiga_music = 1; m->sfx_mode = SFX_AMIGA;
            snprintf(d, sizeof d, "%s/sfx", v + 11); fprintf(stderr, "sfx: %d samples\n", machine_sfx_load(m, d));
            snprintf(d, sizeof d, "%s/music", v + 11); fprintf(stderr, "music: %d tracks\n", machine_amiga_load_music(m, d));
        }
    }
    double total = atof(argv[2]);
    FILE *wav = NULL; long wav_frames = 0;
    if (getenv("SSE_WAV")) { wav = fopen(getenv("SSE_WAV"), "wb"); machine_set_audio_rate(m, 44100); fseek(wav, 44, SEEK_SET); }
    Ev ev[512]; int nev = 0;
    FILE *sf = fopen(argv[3], "r");
    char line[256];
    while (sf && fgets(line, sizeof line, sf) && nev < 512) {
        if (line[0] == '#' || line[0] == '\n') continue;
        Ev *e = &ev[nev];
        e->arg[0] = 0;
        int n = 0;
        if (sscanf(line, "%lf %15s %n", &e->t, e->cmd, &n) >= 2) {
            snprintf(e->arg, sizeof e->arg, "%s", line + n);
            size_t l = strlen(e->arg); while (l && (e->arg[l - 1] == '\n' || e->arg[l - 1] == '\r')) e->arg[--l] = 0;
            nev++;
        }
    }
    if (sf) fclose(sf);
    int ei = 0;
    double step = 5.0;
    for (double t = 0; t < total && !m->exited; t += step) {
        while (ei < nev && ev[ei].t <= t) {
            Ev *e = &ev[ei++];
            if (!strcmp(e->cmd, "shot")) shot(m, e->arg);
            else if (!strcmp(e->cmd, "state")) state(m);
            else if (!strcmp(e->cmd, "shift")) m->host_shift = atoi(e->arg);
            else if (!strcmp(e->cmd, "dspeek") && m->jr_hook_lin) {   /* <offset hex> <bytes> in GAME.EXE's DS */
                unsigned off = 0; int n = 16; sscanf(e->arg, "%x %d", &off, &n);
                uint32_t ds = m->jr_hook_lin - 0x4771 + 0xFDD0;
                fprintf(stderr, "[ds %04X]", off); for (int i = 0; i < n; i++) fprintf(stderr, " %02X", m->mem[ds + off + i]); fprintf(stderr, "\n");
            }
            else if (!strcmp(e->cmd, "ptr")) {   /* the game's pointer (SHADOW.COM, INT F8h segment, 37Ah/37Ch) */
                uint32_t sg = (uint32_t)(m->mem[0xF8 * 4 + 2] | m->mem[0xF8 * 4 + 3] << 8) << 4;
                fprintf(stderr, "[ptr] %s x=%d y=%d host=%.1f,%.1f buttons=%d\n", e->arg, m->mem[sg + 0x37A] | m->mem[sg + 0x37B] << 8,
                        m->mem[sg + 0x37C] | m->mem[sg + 0x37D] << 8, m->mouse_gfx, m->mouse_gfy, m->mouse_buttons);
            }
            else if (!strcmp(e->cmd, "dump")) { FILE *f = fopen(e->arg, "wb"); fwrite(m->mem, 1, 0x110000, f); fclose(f); }
            else if (!strcmp(e->cmd, "log")) m->log_level = atoi(e->arg);
            else if (!strcmp(e->cmd, "iteminfo")) {   /* <id hex> <weight> <win x> <win y>: show the panel as if the game did */
                unsigned id = 0; int wt = 0, x = 200, y = 88;
                sscanf(e->arg, "%x %d %d %d", &id, &wt, &x, &y);
                m->ii_id = (uint16_t)id; m->ii_weight = wt; m->ii_win_x = x; m->ii_win_y = y; m->ii_active = 1;
            }
            else if (!strcmp(e->cmd, "noiteminfo")) m->ii_active = 0;
            else if (!strcmp(e->cmd, "dspoke") && m->jr_hook_lin) {   /* <offset hex> <word hex> in GAME.EXE's DS (load + 0FDDh) */
                unsigned o, v; sscanf(e->arg, "%x %x", &o, &v);
                uint32_t a = m->jr_hook_lin - 0x4771 + 0xFDD0 + o;
                m->mem[a] = (uint8_t)v; m->mem[a + 1] = (uint8_t)(v >> 8);
            }
            else if (!strcmp(e->cmd, "key")) {
                unsigned sc; int x = 0;
                sscanf(e->arg, "%x %d", &sc, &x);
                machine_key(m, (int)sc, x, 1); machine_run(m, 80000); machine_key(m, (int)sc, x, 0);
            } else if (!strcmp(e->cmd, "hold")) {   /* <scan hex> <ext> <ms>: held key, the pointer ticks each 10 ms */
                unsigned sc; int x = 0, ms = 500;
                sscanf(e->arg, "%x %d %d", &sc, &x, &ms);
                machine_key(m, (int)sc, x, 1);
                for (int k = 0; k < ms / 10; k++) { machine_keys_tick(m, 0.01); machine_run(m, 10000); }
                machine_key(m, (int)sc, x, 0);
            } else if (!strcmp(e->cmd, "type")) {
                for (const char *p = e->arg; *p; p++) {
                    int sh, sc = ascii_to_scan(*p, &sh);
                    if (!sc) continue;
                    if (sh) machine_key(m, 0x2A, 0, 1);
                    machine_key(m, sc, 0, 1); machine_run(m, 60000); machine_key(m, sc, 0, 0);
                    if (sh) machine_key(m, 0x2A, 0, 0);
                    machine_run(m, 60000);
                }
            } else if (!strcmp(e->cmd, "mouse")) {
                double x, y; sscanf(e->arg, "%lf %lf", &x, &y); machine_mouse_abs(m, x, y);
            } else if (!strcmp(e->cmd, "press")) {   /* <buttons> <ms>: a longer press than click */
                int b = 0, ms = 300; sscanf(e->arg, "%d %d", &b, &ms);
                machine_mouse_buttons(m, b); machine_run(m, ms * 1000.0); machine_mouse_buttons(m, 0);
            } else if (!strcmp(e->cmd, "buttons")) {   /* <buttons>: hold (drag) until the next buttons 0 */
                machine_mouse_buttons(m, atoi(e->arg));
            } else if (!strcmp(e->cmd, "click")) {
                int b = atoi(e->arg); machine_mouse_buttons(m, b); machine_run(m, 100000); machine_mouse_buttons(m, 0);
            }
        }
        if (getenv("SSE_WATCH") && m->jr_hook_lin && !m->cpu.watch_lin)   /* an offset in GAME.EXE's code */
            m->cpu.watch_lin = m->jr_hook_lin - 0x4771 + (uint32_t)strtol(getenv("SSE_WATCH"), NULL, 16);
        double tgt = (t + step) * 1000;
        if (tgt > m->time_us) machine_run(m, tgt - m->time_us);
        if (wav) { int16_t ab[4096 * 2]; int n; while ((n = machine_audio_pull(m, ab, 4096)) > 0) { fwrite(ab, 4, (size_t)n, wav); wav_frames += n; } }
    }
    state(m);
    if (getenv("SSE_DUMP")) { FILE *f = fopen(getenv("SSE_DUMP"), "wb"); fwrite(m->mem, 1, 0x110000, f); fclose(f); }
    if (wav) {
        uint32_t data = (uint32_t)(wav_frames * 4);
        fseek(wav, 0, SEEK_SET);
        uint8_t h[44] = "RIFF....WAVEfmt ";
        uint32_t v;
        v = 36 + data; memcpy(h + 4, &v, 4);
        v = 16; memcpy(h + 16, &v, 4);
        uint16_t s = 1; memcpy(h + 20, &s, 2); s = 2; memcpy(h + 22, &s, 2);
        v = 44100; memcpy(h + 24, &v, 4); v = 44100 * 4; memcpy(h + 28, &v, 4);
        s = 4; memcpy(h + 32, &s, 2); s = 16; memcpy(h + 34, &s, 2);
        memcpy(h + 36, "data", 4); memcpy(h + 40, &data, 4);
        fwrite(h, 1, 44, wav); fclose(wav);
    }
    fprintf(stderr, "path: waypoints=%ld monster_searches=%ld facing_kept=%ld\n", m->path_waypoints, m->path_monster, m->path_facing);
    fprintf(stderr, "spells: passes=%ld\n", m->spell_passes);
    fprintf(stderr, "exited=%d code=%d midi messages=%llu\n", m->exited, m->exit_code, (unsigned long long)m->midi_count);
    machine_destroy(m);
    return 0;
}
