/* Shadow Sorcerer Enhanced - the game profile's state and the functions of
 * its modules (journal, panels, speed, pathfinding, spells, keys, sound).
 * The PC itself is the core's (ZWZ.DOS.Enhanced.Core). GPL-3.0-or-later. */
#ifndef SSE_SS_H
#define SSE_SS_H
#include <stdint.h>
#include <stdio.h>
#include "machine.h"
#include "hle.h"
#include "midi.h"
#include "oplmus.h"

/* sound effects with the MT-32 music (sfx.c) */
enum { SFX_SYNTH = 0, SFX_MT32_KEYS, SFX_AMIGA };
#define SFX_VOICES 6
typedef struct { const int16_t *pcm; int len; double pos, step; } SfxVoice;
enum { AM_NONE = 0, AM_TITLE, AM_OVERWORLD, AM_ENCOUNTER, AM_DUNGEON, AM_TRACKS };

typedef struct SSState {
    /* SHADOW.COM's mouse pointer as the monitor showed it (40 x up to 48
     * pixels at ptr_x, ptr_y; alpha 0 = not the pointer), painted again over
     * the host's panels; [0] the frame being scanned, [1] the last whole one */
    uint32_t ptr_px[2][40 * 48]; int ptr_x[2], ptr_y[2], ptr_h[2];
    Synth *op_synth;           /* a second Munt for our own pieces with music=cm32l/mt32 (sfx.c) */
    int op_tail;               /* samples to keep rendering it after a stop (release tails) */
    int new_music;             /* our own pieces on (Extras > New music; ini new_music) */
    /* the journal (journal.c): the entries of the manual the game refers to */
    uint32_t jr_hook_lin;      /* GAME.EXE's text reader (0 = not running) */
    uint32_t jr_menu_lin;      /* GAME.EXE: just after the Options menu returns its choice */
    uint32_t jr_list_lin, jr_bar_lin;   /* the Extras menu: its list of labels is pushed; the menu bar is laid out */
    int jr_auto;               /* show an entry by itself after the game refers to it */
    int journal, jr_entry, jr_page, jr_pages, jr_last;   /* journal: 1 the journal, 2 the spell list, 3 the bestiary, 4 a text of our own */
    int ref_sel, ref_entry, ref_page, ref_pages;   /* the spell list / bestiary: selected row; entry shown (-1: the index) */
    double ref_mx, ref_my;
    uint8_t jr_label_save[160];   /* DS bytes lent to the Extras menu's labels while it is open */
    uint32_t jr_seen, jr_shown;   /* entries referred to (bit n); shown by themselves this session */
    int jr_seen_changed;
    uint32_t jr_legacy;        /* the entries of the ini file of before 0.2.7: for savegames without a journal file */
    int jr_pending, jr_pending_panel, jr_wait_release, jr_swallow_buttons, jr_swallow_key, jr_host_buttons;
    double jr_open_at;
    uint8_t jr_font[96 * 8]; int jr_font_ok;
    /* a panel of text of our own (journal 4) */
    char tp_head[40], tp_sub[40], tp_body[3000];
    /* the refugee council (council.c) */
    uint32_t cv_func_lin, cv_five_lin, cv_roll_lin, cv_mods_lin, cv_ref_end_lin, cv_fac_end_lin;
    int cv_info, cv_away, cv_five, cv_answer, cv_ent, cv_delta, cv_roll[5], cv_raw[5];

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
    uint32_t g_key_lin; int g_key_done;  /* keys.c: the code of 'g', and whether it is changed */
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

} SSState;
extern SSState S;

/* The journal (J): the manual's journal entries, shown after the game
 * refers to one ("Read Journal Entry 2") and on J. */
void machine_journal_game_loaded(Machine *m, uint16_t load_seg);
int machine_journal_open(Machine *m, int entry);   /* entry 0: the last one */
int machine_reference_open(Machine *m, int which);   /* 2 the spell list, 3 the bestiary */
int machine_text_panel(Machine *m, const char *head, const char *sub, const char *body);   /* 4: our own text */
/* council.c: the refugee council's vote (Extras > Council, and the scores after a vote) */
void machine_council_game_loaded(Machine *m, uint16_t load_seg);
int machine_council_hook(Machine *m, CPU *c);
void machine_council_help(Machine *m);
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
void machine_keys_modern(Machine *m, int on);   /* keyboard= */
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

/* journal.c: the dispatcher of the address hooks (GameInfo.addr_hook) */
void ss_hook(void *host, CPU *c);
#endif
