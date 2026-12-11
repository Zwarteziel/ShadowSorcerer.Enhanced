/* Shadow Sorcerer Enhanced - emulated PC: memory, timer, keyboard, EGA/VGA,
 * mouse, AdLib, Sound Blaster, MPU-401 and DOS. Derived from BloodNet
 * Enhanced and SWOTL / Blade Warrior Enhanced. GPL-3.0-or-later. */
#ifndef SSE_MACHINE_H
#define SSE_MACHINE_H
#include <stdint.h>
#include <stdio.h>
#include "cpu.h"
#include "../third_party/opl3.h"
#include "music.h"

#define MAX_FILES 64
#define AUDIO_RING 32768
#define MAX_PROCS 8

typedef struct {
    int used;
    FILE *f;
    uint16_t owner;           /* PSP of the program that opened it */
    int refs;                 /* duplicated handles share the file */
    int device;               /* 1 = character device (NUL, CON) */
    char name[160];
    int savegame;             /* a SAVEGAME.* file: its journal goes in a file beside it */
    uint32_t nread, nwritten;
    char host[1024];
} DosFile;

typedef struct {
    uint16_t psp;
    uint16_t ret_ss, ret_sp;  /* the parent's stack inside its EXEC call */
} Proc;

/* sound effects with the MT-32 music (sfx.c) */
enum { SFX_SYNTH = 0, SFX_MT32_KEYS, SFX_AMIGA };
#define SFX_VOICES 6
typedef struct { const int16_t *pcm; int len; double pos, step; } SfxVoice;
enum { AM_NONE = 0, AM_TITLE, AM_OVERWORLD, AM_ENCOUNTER, AM_DUNGEON, AM_TRACKS };

typedef struct Machine {
    CPU cpu;
    uint8_t *mem;
    int log_level;
    FILE *log;

    /* drive C: = the game folder */
    char hostdir[1024];
    int cur_drive;            /* 2 = C */
    char cwd[26][128];        /* current directory per drive, without the drive or leading '\\' */

    /* time (virtual, microseconds) */
    double time_us;
    double kb_wait_us;        /* last time the game waited for a typed key (INT 16h/00h, DOS input) */
    double clock_base;
    double ips;               /* instructions per microsecond */
    double slice_t0;
    uint64_t slice_ic0;
    int in_slice;
    double slice_deadline;

    /* PIC (master only; IRQ 0-7) */
    uint8_t pic_imr, pic_irr, pic_isr, pic_icw_step;

    /* PIT */
    uint16_t pit_reload[3];
    uint8_t pit_mode[3], pit_rw[3], pit_wstate[3], pit_rstate[3];
    uint16_t pit_latch[3]; int pit_latched[3];
    double pit_start_us[3];
    double next_irq0_us;
    uint8_t port61;

    /* keyboard */
    uint8_t kbq[256]; int kbq_head, kbq_tail;
    uint8_t kb_data;
    double kb_next_us;
    int kb_prefix_e0;

    /* VGA */
    int vmode;
    uint8_t dac[256][3];
    uint8_t dac_widx, dac_ridx, dac_wcomp, dac_rcomp, dac_mask, dac_state;
    uint8_t seq_idx, seq[8];
    uint8_t gc_idx, gc[16];
    uint8_t crtc_idx, crtc[32];
    uint8_t attr_idx, attr[32]; int attr_flip;
    uint8_t misc;
    uint8_t latch[4];
    uint8_t *vram;            /* 4 planes x 64K, used when unchained */
    int planar;
    uint32_t *disp, *disp_work; int disp_w, disp_h, disp_ok;   /* the monitor's last whole picture, the one being scanned */
    uint32_t disp_start; double disp_next_us; int disp_band;
    /* SHADOW.COM's mouse pointer as the monitor showed it (40 x up to 48
     * pixels at ptr_x, ptr_y; alpha 0 = not the pointer), painted again over
     * the host's panels; [0] the frame being scanned, [1] the last whole one */
    uint32_t ptr_px[2][40 * 48]; int ptr_x[2], ptr_y[2], ptr_h[2];
    uint32_t palette_rgba[256];
    double idle_until;
    uint64_t last_3da_ic; int poll_3da_run;
    uint64_t stat_3da, stat_dac, flip_count, retrace_count; int saw_retrace;

    /* mouse */
    int mouse_x, mouse_y, mouse_buttons, mouse_shown;
    int mouse_minx, mouse_maxx, mouse_miny, mouse_maxy;
    int mouse_press_cnt[3], mouse_rel_cnt[3];
    int mouse_press_x[3], mouse_press_y[3], mouse_rel_x[3], mouse_rel_y[3];
    int mouse_mickey_x, mouse_mickey_y;
    int mouse_gx, mouse_gy; double mouse_gfx, mouse_gfy;   /* position on the 320x200 screen (for the mickeys) */
    int mouse_gmax_x, mouse_gmax_y;   /* largest target position: the whole screen, so that pushing against the bottom edge scrolls the New York map */
    int mouse_resync;
    uint16_t mouse_cb_mask, mouse_cb_seg, mouse_cb_off;   /* event handler (INT 33h/0Ch) */
    int mouse_cb_pending, mouse_cb_busy; uint16_t mouse_cb_cond;
    double mouse_last_poll_us;

    /* OPL (AdLib) */
    opl3_chip opl;
    uint8_t opl_index[2];
    uint8_t opl_timer1, opl_timer2, opl_ctrl;
    double opl_t1_start, opl_t2_start;
    int16_t audio_ring[AUDIO_RING * 2];
    uint32_t audio_wpos, audio_rpos;
    double audio_rate;
    double audio_gen_pos;
    int spk_on;

    /* DMA controller (8-bit channels 0-3) */
    uint16_t dma_addr[4], dma_count[4], dma_base_addr[4], dma_base_count[4];
    uint8_t dma_page[4], dma_mode[4], dma_mask, dma_ff;

    /* Sound Blaster (DSP at 220h, IRQ 7, DMA 1) */
    int sb_enabled;
    uint16_t sb_base; int sb_irq, sb_dma;
    uint8_t sb_out[64]; int sb_out_n, sb_out_r;   /* bytes to read from 22Ah */
    uint8_t sb_cmd, sb_args[4]; int sb_nargs, sb_need;
    int sb_reset_state;
    int sb_speaker;
    uint8_t sb_tc;                /* time constant */
    uint32_t sb_block;            /* block length - 1 (for auto-init / DSP 2.x) */
    int sb_dma_on, sb_autoinit, sb_paused, sb_16, sb_stereo;
    uint32_t sb_left;             /* bytes left in the current block */
    double sb_frac;               /* fractional samples */
    int sb_irq_pending;           /* the DSP raised its IRQ; acked by reading 22Eh */
    int16_t sb_last;
    double sb_rate;
    uint8_t sb_mixer_idx, sb_mixer[256];
    uint8_t sb_test;

    /* MPU-401 (UART mode) */
    int mpu_uart; uint8_t mpu_out[16]; int mpu_out_n;
    int mpu_wsd, mpu_param;    /* intelligent mode: "want to send data" (D0h-DFh), a command's parameter byte follows (E0h-EFh) */
    uint8_t midi_msg[520]; int midi_len, midi_need; uint8_t midi_status; int midi_sysex;
    uint64_t midi_count;
    Synth *synth;              /* where the MIDI music goes (NULL = nowhere) */
    Synth *op_synth;           /* a second Munt for our own pieces with music=cm32l/mt32 (sfx.c) */
    int op_tail;               /* samples to keep rendering it after a stop (release tails) */
    int new_music;             /* our own pieces on (Extras > New music; ini new_music) */
    int music_volume;          /* percent, emulated synths */

    /* DOS */
    DosFile files[MAX_FILES];
    Proc procs[MAX_PROCS]; int nprocs;
    uint16_t psp_seg;
    uint16_t dta_seg, dta_off;
    uint16_t last_error;
    uint8_t dos_ext_pending;
    int exited, exit_code;
    uint16_t child_exit;      /* AX for INT 21h/4Dh */
    char find_pattern[64];
    char find_dir[260]; int find_drive;
    int find_index;
    uint8_t find_attr;
    char program[260];        /* first program, for the environment */

    /* stats */
    uint64_t int_count[256];
    uint64_t dos_calls;
    uint64_t typ_dummy;

    /* the journal (journal.c): the entries of the manual the game refers to */
    uint32_t jr_hook_lin;      /* GAME.EXE's text reader (0 = not running) */
    uint32_t jr_menu_lin;      /* GAME.EXE: just after the Options menu returns its choice */
    uint32_t jr_list_lin, jr_bar_lin;   /* the Extras menu: its list of labels is pushed; the menu bar is laid out */
    int jr_auto;               /* show an entry by itself after the game refers to it */
    int journal, jr_entry, jr_page, jr_pages, jr_last;   /* journal: 1 the journal, 2 the spell list, 3 the bestiary */
    int ref_sel, ref_entry, ref_page, ref_pages;   /* the spell list / bestiary: selected row; entry shown (-1: the index) */
    double ref_mx, ref_my;
    uint8_t jr_label_save[160];   /* DS bytes lent to the Extras menu's labels while it is open */
    uint32_t jr_seen, jr_shown;   /* entries referred to (bit n); shown by themselves this session */
    int jr_seen_changed;
    uint32_t jr_legacy;        /* the entries of the ini file of before 0.2.7: for savegames without a journal file */
    int jr_pending, jr_pending_panel, jr_wait_release, jr_swallow_buttons, jr_swallow_key, jr_host_buttons;
    double jr_open_at;
    uint8_t jr_font[96 * 8]; int jr_font_ok;

    /* item information (iteminfo.c): a panel beneath the game's item window */
    int ii_enabled, ii_active;
    uint32_t ii_lin_base, ii_ds_lin;
    uint16_t ii_id; int ii_weight, ii_win_x, ii_win_y;
    int ii_use_kind; uint16_t ii_use_op; uint32_t ii_use_act;   /* an item dropped on a portrait */
    char ii_toast[64]; double ii_toast_until;

    /* spell and monster descriptions (lore.c) */
    int lore_spells, lore_monsters;      /* ini: show them */
    uint32_t lore_base;                  /* GAME.EXE load segment, linear; 0 = not running */
    uint32_t lore_ds;                    /* its data segment, linear */
    int lore_spell;                      /* the spell under the pointer in a menu, -1 none */
    int lore_row_y;                      /* the screen line of that menu row */
    double lore_site_us;                 /* when the site turn loop last ran */
    int lore_open, lore_open_idx, lore_open_y;   /* a text on screen: 1 spell, 2 monster (kind) */
    int lore_actor, lore_page;           /* the monster's actor; page 0 its values, 1 the bestiary */
    /* a hero's values beside the Party list (heroinfo.c) */
    int hi_enabled, hi_active;
    uint32_t hi_base, hi_ds;
    /* movement speed (speed.c): percent of the original, 100 = unchanged */
    int move_speed;
    int map_speed;             /* overland map pace, percent (25-100) */
    uint32_t map_lin;          /* GAME.EXE: the start of each pass of the overland map loop */
    double map_next_us;        /* the earliest time of the next pass */
    uint32_t spd_lin;          /* GAME.EXE: the wait before each turn in a site */
    int spd_acc;               /* frames counted towards the next turn, in hundredths */
    /* pathfinding (path.c): bit 0 heroes, bit 1 monsters; 0 = original */
    int pathfinding;
    uint32_t path_head_lin, path_find_lin, path_tick_lin;
    long path_waypoints, path_monster, path_facing;   /* counters (headless tests) */
    int keep_facing;                     /* heroes keep their direction after a fight */
    int kbd_modern;                      /* keys.c: arrows/keypad move the pointer, Enter/keypad 5/Backspace click */
    int kbm_keys, kbm_click[4], kbm_buttons, kbm_moved, host_buttons;
    double kbm_held_s;
    uint32_t about_entry_lin, about_drawn_lin; int about_active;
    double hx_loop_us; uint32_t hx_loop_lin;
    int hx_top, hx_changed, hx_clock;   /* hx_clock: day and hour on the time bar */   /* hover panel at the top right (else bottom right) */
    int hx_on, hx_open, hx_n, hx_y, hx_prev, hx_swallow, hx_swallow_key, host_shift;   /* terrain panel on the overland map */
    uint32_t hx_ds; char hx_title[40], hx_line[4][40];
    /* spells.c: fireball=target (1) lets a fireball fly past monsters to the chosen point */
    int fireball_target;
    int spell_aim;   /* 1: charm/hold/sleep/web take the clicked target, not the first monster in line */
    uint32_t spell_disturb_lin, spell_launch_lin;
    long spell_passes;   /* counter (headless tests) */

    /* sound effects (sfx.c) */
    int sfx_mode, sfx_volume;
    uint32_t sfx_hook_lin;
    int16_t *sfx_pcm[22]; int sfx_len[22], sfx_rate[22];
    SfxVoice sfx_voice[SFX_VOICES];
    uint8_t sfx_map[128];
    /* music=amiga (sfx.c) */
    int amiga_music, am_volume;
    uint32_t am_seq_hook_lin;
    short *am_pcm[AM_TRACKS]; int am_frames[AM_TRACKS], am_rate[AM_TRACKS], am_ch[AM_TRACKS];
    int am_cur, am_dungeon_pending, am_last_phase, am_last_map;
    /* music=opl3 (sfx.c): the game's AdLib music, and on the overland map
     * our own piece (oplmus.c, its own OPL3) after the game's map tune,
     * and our own site and fight pieces inside the sites */
    int opl3_music, op_last_phase, op_last_map, op_volume;
    int op_cur;                       /* piece playing: 0 overland, 1 site, 2 fight */
    int op_foes, op_foes_seen;        /* foes in the site (debounced) / as last seen */
    double op_hold_us, op_tune_us;    /* a tune of the game plays until op_hold_us */
    double op_foes_since;
    /* the game's map tune when the game itself does not play it (the first
     * map of a new game): a call of driver_play_sequence(6) put in at the
     * start of the map loop, registers kept */
    uint32_t op_loop_lin, op_seq_lin;
    int op_inject;                    /* 1 wanted, 2 call under way */
    double op_inject_at;
    uint32_t op_save_r[8]; uint16_t op_save_es, op_save_fl;
    double op_seq_us[8];              /* length of the game's sequences 1-7 (SSI.DAT) */
    struct OplMusic *op_theme;
    double am_pos;

    /* typematic */
    int typ_code;
    double typ_next_us, typ_rate_hz, typ_delay_us;
} Machine;

typedef struct {
    const char *hostdir;     /* the game folder: SHADOW.COM, GAME.EXE, ... */
    const char *program;     /* "SHADOW.COM" */
    const char *args;
} MachineConfig;

Machine *machine_create(const MachineConfig *cfg);
void machine_destroy(Machine *m);
void machine_run(Machine *m, double us);

void machine_key(Machine *m, int scancode, int ext, int down);
void machine_mouse_move(Machine *m, int dx, int dy);
void machine_mouse_abs(Machine *m, double fx, double fy);
void machine_mouse_buttons(Machine *m, int buttons);

int machine_render(Machine *m, uint32_t *rgba, int *w, int *h);
int machine_audio_pull(Machine *m, int16_t *out, int frames);
void machine_set_audio_rate(Machine *m, int rate);

void machine_logf(Machine *m, int level, const char *fmt, ...);

/* The journal (J): the manual's journal entries, shown after the game
 * refers to one ("Read Journal Entry 2") and on J. */
void machine_journal_game_loaded(Machine *m, uint16_t load_seg);
int machine_journal_open(Machine *m, int entry);   /* entry 0: the last one */
int machine_reference_open(Machine *m, int which);   /* 2 the spell list, 3 the bestiary */
void machine_journal_close(Machine *m);
int machine_journal_active(Machine *m);
void machine_journal_tick(Machine *m);
int machine_journal_input_key(Machine *m, int scancode, int ext, int down);   /* 1 = taken */
int machine_journal_filter_buttons(Machine *m, int buttons);                /* the buttons the game sees */
void machine_journal_render(Machine *m, uint32_t *rgba, int w, int h);
/* The journal of each savegame, in "<savegame>.journal" beside it: written
 * after the game saves, read after the game loads (hle.c). */
void machine_journal_savegame_written(Machine *m, const char *savepath);
void machine_journal_savegame_read(Machine *m, const char *savepath);

/* The game's 8x8 font from SHADOW.COM (or the built-in one) in jr_font. */
void machine_font_load(Machine *m);
/* Item information: a panel beneath the game's item window (Take, a hero's
 * items, a chest) with the item's name, what it does and its weight. */
void machine_iteminfo_game_loaded(Machine *m, uint16_t load_seg);
int machine_iteminfo_hook(Machine *m, CPU *c);
void machine_speed_game_loaded(Machine *m, uint16_t load_seg);
void machine_path_game_loaded(Machine *m, uint16_t load_seg);
int machine_path_hook(Machine *m, CPU *c);
void machine_path_turn(Machine *m, CPU *c);   /* at the wait before each site turn */
void machine_spells_game_loaded(Machine *m, uint16_t load_seg);
int machine_spells_hook(Machine *m, CPU *c);
int machine_speed_hook(Machine *m, CPU *c);   /* 1 = one of its addresses */
void machine_numlock_game_loaded(Machine *m, uint16_t load_seg);
/* keys.c: keyboard=modern (pointer by arrows/keypad, Enter/keypad 5/Backspace click), the 'g' fix, the About version line */
void machine_keys_game_loaded(Machine *m, uint16_t load_seg);
int machine_keys_hook(Machine *m, CPU *c);
int machine_keys_key(Machine *m, int sc, int ext, int down);
int machine_keys_tick(Machine *m, double dt);
int machine_keys_buttons(Machine *m, int buttons);
void machine_keys_render(Machine *m, uint32_t *px, int w, int h);   /* skips the NUM LOCK notice */
void machine_iteminfo_render(Machine *m, uint32_t *rgba, int w, int h);
void machine_iteminfo_text(uint16_t id, int weight, char *name, int nsz, char *body, int bsz);
/* The colours of the panels drawn over the game (journal, item, spell and
 * monster texts), ABGR. ini [display] panels=parchment (default) or grey. */
extern int machine_panel_parchment;
#define COL_EDGE  (machine_panel_parchment ? 0xFF14283Cu : 0xFF343434u)
#define COL_ROPE1 (machine_panel_parchment ? 0xFFC8E8F5u : 0xFFCDCDCDu)
#define COL_ROPE2 (machine_panel_parchment ? 0xFF325A78u : 0xFF666666u)
#define COL_PANEL (machine_panel_parchment ? 0xFF98C8DEu : 0xFFA2A2A2u)
#define COL_INK   (machine_panel_parchment ? 0xFF0A1428u : 0xFF000000u)
#define COL_HEAD  0xFF000080u   /* dark red */
#define COL_DIM   (machine_panel_parchment ? 0xFF1C3550u : 0xFF505050u)
/* the braided panel of iteminfo.c and the game's font, for other panels */
void machine_panel_frame(uint32_t *px, int w, int h, int X, int Y, int W, int H);
void machine_panel_text(Machine *m, uint32_t *px, int w, int h, int x, int y, const char *s, int len, uint32_t col);
/* spell and monster descriptions of the manual (lore.c) */
void machine_lore_game_loaded(Machine *m, uint16_t load_seg);
/* A hero's values beside the Party list while the pointer is on the name (heroinfo.c). */
void machine_heroinfo_game_loaded(Machine *m, uint16_t load_seg);
int machine_heroinfo_hook(Machine *m, CPU *c);
void machine_heroinfo_render(Machine *m, uint32_t *rgba, int w, int h);
int machine_lore_hook(Machine *m, CPU *c);
void machine_lore_render(Machine *m, uint32_t *rgba, int w, int h);
int machine_lore_click(Machine *m, int pressed);
int machine_lore_key(Machine *m, int sc);

int machine_sfx_load(Machine *m, const char *dir);   /* returns the number of samples found */
void machine_sfx_request(Machine *m, int entry, int arg);
int machine_sfx_frame(Machine *m);
int machine_sfx_midi(Machine *m, uint8_t *msg, int len);   /* 0 = leave the message out */
void machine_sfx_set_map(Machine *m, const char *s);
int machine_amiga_load_music(Machine *m, const char *dir);   /* returns the number of tracks found */
void machine_amiga_sequence(Machine *m, int seq);
void machine_amiga_program(Machine *m, const char *name);
void machine_amiga_tick(Machine *m);
void machine_amiga_frame(Machine *m, int *l, int *r);
void machine_opl3_sequence(Machine *m, int seq);
void machine_opl3_tick(Machine *m);
void machine_opl3_init(Machine *m);   /* music=opl3: needs gamedir for SSI.DAT */
/* the same with an MT-32 (Munt) of its own for our pieces; takes over s */
void machine_mt32_theme_init(Machine *m, Synth *s);
void machine_opl3_render(Machine *m, int32_t *mix, int n);
void machine_opl3_game_loaded(Machine *m, uint16_t load_seg);
int machine_opl3_hook(Machine *m, CPU *c);

/* shared with hle.c */
void vga_set_mode(Machine *m, int mode, int clear);
void vga_set_dac(Machine *m, int i, uint8_t r, uint8_t g, uint8_t b);
const uint8_t *machine_font8x8(void);
void pic_raise(Machine *m, int irq);
double machine_now(Machine *m);
#endif
