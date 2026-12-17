/* Shadow Sorcerer Enhanced - the journal: the 21 journal entries of the
 * manual, shown in the game's own font after the game refers to one
 * ("Read Journal Entry 2.") and on J. GPL-3.0-or-later.
 *
 * How the game refers to them: every text of TEXT.DAT is read by one routine
 * of GAME.EXE, text_resource_read(index) at code offset 4771h (push bp /
 * mov bp,sp / sub sp,4 / mov bx,[bp+4] ...). A hook on that address sees the
 * index; the texts that name an entry are listed below. Called from the
 * plain text window (show_text_panel, 47B2h; return address 47BEh) the
 * player dismisses the text with a click or Esc and the entry follows; from
 * anywhere else (the menus of the council and the kings, which ask for a
 * choice) the player's next click or key opens the entry first, and the
 * game's menu is still there when the journal closes. */
#include "ss.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "journal_text.inc"

/* the spell list and the bestiary of the manual (from manual-texts/spells-monsters.md):
 * kind 0 a heading, 1 a heading with a text of its own, 2 an entry */
typedef struct { int kind; const char *name, *text; } RefItem;
#include "reference_text.inc"

#define TEXT_READ_OFF 0x4771
#define PANEL_RET_OFF 0x47BE
/* The Extras menu. The menu bar is 5 records of 10 bytes at DS:0B4Eh (label
 * index into the near pointers at DS:0B20h, x, y, w, h; DS = load segment +
 * 0FDDh). draw_menubar (0D35h) lays out and draws the first 3 (Options, Party,
 * Refugee), each 8 * length + 16 wide; records 3 and 4 ("Spells", "Speed")
 * are left overs with w 0, so the hit test (6CC9h, all 5) never finds them,
 * and menubar_click (59B2h) does nothing for them (jump table at 5B25h).
 * Record 3 becomes "Extras": the bar is laid out with 4 records 8 apart (28
 * columns, up to the time bar), and case 3 of the jump table goes to the
 * Options code at 5A0Fh, which calls menu_select(hit, labels, mode) at 5A19h;
 * at 5A15h the labels (AX = 0B2Ah) are swapped for the list in record 4 (its
 * x and y are then far off screen, so it is still never hit), and at 5A1Ch
 * AX holds the row chosen. The rows' names need more room than the game has
 * free: while the menu is open they are lent the bytes of the About text
 * (DS:0316h, "Shadow Sorceror..Version UK(B) 1.0", 35 bytes) and of the
 * messages after it ("Joystick Calibration:", 22 bytes, and "Ensure NUM LOCK
 * key is on", 26 bytes, which speed.c keeps from being shown); the rows' names
 * and then their near pointers go there, and are put back as soon as
 * menu_select returns. The Options menu is the original. */
#define MENU_RET_OFF 0x5A1C
#define MENU_LIST_OFF 0x5A15
#define BAR_DONE_OFF 0x0DC9
#define BAR_COUNT_OFF 0x0D73      /* cmp word [bp-6],3 */
#define BAR_GAP_OFF 0x0D97        /* add ax,10h */
#define BAR_CASE3_OFF (0x5B25 + 2 * 3)
#define DATA_SEG_OFF 0x0FDD
#define EXTRAS_MENU 3
#define EXTRAS_LABEL_OFF 0x0290   /* "Spells" */
#define LENT_OFF 0x0316           /* the About text */
#define LENT_LEN 35
#define LENT_MENU (35 + 22 + 26 + 52)  /* the About text, "Joystick Calibration:", "Ensure NUM LOCK key is on",
                                       * "WRITE DISK ERROR..." (no disk is written while the menu is open) */
static const char disk_error_text[52] = "WRITE DISK ERROR\r Please check disk\r before retrying";
#define EMPTY_OFF 0x02E7
static const char about_text[LENT_LEN] = "Shadow Sorceror\r\rVersion UK(B) 1.0";
/* Vincent: a line between the windows and the on/off settings */
static const char extras_rows[] = "Journal\0Bestiary\0Spells\0Council\0--------------\0Hex info : off\0Time info: off\0New music: off";   /* 92 bytes with the last 0 */
#define ROWS_LIST (LENT_OFF + 92)  /* the rows' near pointers, then "": 18 bytes, up to LENT_OFF + 110 (of 135) */
enum { ROW_JOURNAL, ROW_BESTIARY, ROW_SPELLS, ROW_COUNCIL, ROW_LINE, ROW_HEXINFO, ROW_TIMEINFO, ROW_NEWMUSIC, EXTRAS_ROWS };

/* TEXT.DAT index -> journal entry */
static const struct { int16_t text; int8_t entry; } refs[] = {
    {1, 2}, {4, 4}, {9, 3}, {36, 17}, {39, 8}, {119, 11}, {139, 19}, {150, 15}, {151, 10}, {152, 1},
    {154, 7}, {163, 5}, {168, 6}, {182, 9}, {183, 20}, {184, 13}, {187, 21}, {190, 14}, {191, 16},
    {192, 18}, {218, 17},
};
static const uint8_t text_read_sig[] = {0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x04, 0x8B, 0x5E, 0x04, 0xD1, 0xE3};

void machine_font_load(Machine *m) {
    if (S.jr_font_ok) return;
    S.jr_font_ok = -1;
    static const char *names[] = {"SHADOW.COM", "shadow.com", "Shadow.com"};
    for (int i = 0; i < 3 && S.jr_font_ok < 0; i++) {
        char path[1200];
        snprintf(path, sizeof path, "%s/%s", m->gamedir, names[i]);
        FILE *f = fopen(path, "rb");
        if (!f) continue;
        uint8_t buf[0x600];
        size_t n = fread(buf, 1, sizeof buf, f);
        fclose(f);
        if (n < 0x2FE + 96 * 8) continue;
        /* the game's 8x8 font, characters 20h-7Fh: a blank space, a filled 'A' */
        const uint8_t *g = buf + 0x2FE;
        int ok = 1;
        for (int r = 0; r < 8; r++) if (g[r]) ok = 0;
        int a = 0;
        for (int r = 0; r < 8; r++) a += g[('A' - 32) * 8 + r] != 0;
        if (ok && a >= 6) { memcpy(S.jr_font, g, sizeof S.jr_font); S.jr_font_ok = 1; }
    }
    if (S.jr_font_ok < 0) memcpy(S.jr_font, machine_font8x8() + 32 * 8, sizeof S.jr_font);
}

static const uint8_t menu_call_sig[] = {0xFF, 0x76, 0x06, 0xB8, 0x2A, 0x0B, 0x50, 0xFF, 0x76, 0x04, 0xE8};

void ss_hook(void *host, CPU *c) {
    Machine *m = (Machine *)host;
    if (machine_opl3_hook(m, c)) return;
    int lore = machine_lore_hook(m, c);
    if (lore == 2) {   /* the wait before a site turn */
        machine_path_turn(m, c);
        if (S.lore_open == 2) {   /* a monster text is open: the turn waits, the pointer and music go on */
            uint32_t ds = (uint32_t)c->s[DS] << 4;
            m->mem[ds + 0xA8A4] = 0; m->mem[ds + 0xA8A5] = 0;
            return;
        }
        machine_speed_hook(m, c);
        return;
    }
    if (lore) return;
    if (machine_council_hook(m, c)) return;
    if (machine_heroinfo_hook(m, c)) return;
    if (machine_keys_hook(m, c)) return;
    if (machine_path_hook(m, c)) return;
    if (machine_spells_hook(m, c)) return;
    if (machine_iteminfo_hook(m, c)) return;
    if (machine_speed_hook(m, c)) return;
    if (((uint32_t)c->s[CS] << 4) + c->ip == S.am_seq_hook_lin) {   /* driver_play_sequence(seq) */
        uint32_t sp = cpu_lin(c, c->s[SS], (uint16_t)c->r[SP]);
        machine_amiga_sequence(m, (int16_t)mem_rw(c, sp + 2));
        machine_opl3_sequence(m, (int16_t)mem_rw(c, sp + 2));
        return;
    }
    if (((uint32_t)c->s[CS] << 4) + c->ip == S.sfx_hook_lin) {   /* driver_resume_and_call(entry, arg) */
        uint32_t sp = cpu_lin(c, c->s[SS], (uint16_t)c->r[SP]);
        machine_sfx_request(m, (int16_t)mem_rw(c, sp + 2), (int16_t)mem_rw(c, sp + 4));
        return;
    }
    uint32_t here = ((uint32_t)c->s[CS] << 4) + c->ip;
    if (S.jr_menu_lin && (here == S.jr_menu_lin || here == S.jr_list_lin || here == S.jr_bar_lin)) {
        uint32_t ds = (uint32_t)c->s[DS] << 4;
        if (here == S.jr_bar_lin) {   /* Extras is as wide as its name: the time bar starts right after it */
            uint32_t w = ds + 0x0B4E + 10 * EXTRAS_MENU + 6;
            m->mem[w] = 6 * 8; m->mem[w + 1] = 0;
            return;
        }
        uint16_t menu = mem_rw(c, cpu_lin(c, c->s[SS], (uint16_t)(c->r[EBP] + 4)));
        if (menu != EXTRAS_MENU) return;
        if (here == S.jr_list_lin) {   /* lend the About text's bytes to the rows' names */
            memcpy(S.jr_label_save, m->mem + ds + LENT_OFF, LENT_MENU);
            memcpy(m->mem + ds + LENT_OFF, extras_rows, sizeof extras_rows);
            uint16_t at = LENT_OFF;
            for (int r = 0; r <= EXTRAS_ROWS; r++) {
                uint16_t p = r < EXTRAS_ROWS ? at : EMPTY_OFF;
                m->mem[ds + ROWS_LIST + 2 * r] = p & 0xFF; m->mem[ds + ROWS_LIST + 2 * r + 1] = p >> 8;
                if (r < EXTRAS_ROWS) {
                    char *s = (char *)m->mem + ds + at;
                    size_t l = strlen(s);
                    if ((r == ROW_HEXINFO && S.hx_on >= 2) || (r == ROW_TIMEINFO && S.hx_clock) || (r == ROW_NEWMUSIC && S.new_music))
                        memcpy(s + l - 3, "on\0", 4);   /* "... off" -> "... on" (one 0 more) */
                    at += (uint16_t)l + 1;
                }
            }
            c->r[EAX] = (c->r[EAX] & 0xFFFF0000u) | ROWS_LIST;
            return;
        }
        memcpy(m->mem + ds + LENT_OFF, S.jr_label_save, LENT_MENU);
        switch ((int16_t)c->r[EAX]) {
        case ROW_JOURNAL: machine_logf(m, 0, "journal: chosen in the Extras menu\n"); machine_journal_open(m, 0); break;
        case ROW_BESTIARY: machine_reference_open(m, 3); break;
        case ROW_SPELLS: machine_reference_open(m, 2); break;
        case ROW_COUNCIL: machine_council_help(m); break;
        case ROW_HEXINFO:   /* the hover panel on the overland map on or off (Shift + left click stays) */
            S.hx_on = S.hx_on >= 2 ? 1 : 2; S.hx_changed = 1;
            machine_logf(m, 0, "keys: hex info %s (Extras menu)\n", S.hx_on >= 2 ? "on" : "off");
            break;
        case ROW_TIMEINFO:   /* the day and the hour on the time bar on or off */
            S.hx_clock = !S.hx_clock; S.hx_changed = 1;
            machine_logf(m, 0, "keys: time info %s (Extras menu)\n", S.hx_clock ? "on" : "off");
            break;
        case ROW_NEWMUSIC:   /* our own pieces on or off (adlib, cm32l/mt32 with Munt) */
            S.new_music = !S.new_music; S.hx_changed = 1;
            machine_logf(m, 0, "music: new music %s (Extras menu)%s\n", S.new_music ? "on" : "off",
                         S.opl3_music ? "" : " - not with this music");
            break;
        }
        c->r[EAX] |= 0xFFFF;   /* none of the Options rows */
        return;
    }
    uint32_t sp = cpu_lin(c, c->s[SS], (uint16_t)c->r[SP]);
    uint16_t ret = mem_rw(c, sp), idx = mem_rw(c, sp + 2);
    for (size_t i = 0; i < sizeof refs / sizeof refs[0]; i++) {
        if (refs[i].text != (int16_t)idx) continue;
        int e = refs[i].entry;
        machine_logf(m, 0, "journal: text %u refers to entry %d (%s)\n", idx, e, ret == PANEL_RET_OFF ? "window" : "menu");
        if (!(S.jr_seen & (1u << e))) { S.jr_seen |= 1u << e; S.jr_seen_changed = 1; }
        S.jr_last = e;
        if (S.jr_auto && !(S.jr_shown & (1u << e))) {
            S.jr_pending = e;
            S.jr_pending_panel = ret == PANEL_RET_OFF;
            S.jr_wait_release = 0;
            S.jr_open_at = 0;
        }
        return;
    }
}

/* The journal of each savegame: "<savegame>.journal" beside it, one line
 * "seen=1,2,5". A new game starts with an empty journal; loading a savegame
 * brings back the entries of that game. A savegame of before 0.2.7 (no
 * journal file yet) gets the entries the ini file kept then. */
static void sidecar(const char *savepath, char *out, size_t n) { snprintf(out, n, "%s.journal", savepath); }

void machine_journal_savegame_written(Machine *m, const char *savepath) {
    char path[1100]; sidecar(savepath, path, sizeof path);
    FILE *f = fopen(path, "w");
    if (!f) { machine_logf(m, 0, "journal: cannot write %s\n", path); return; }
    fprintf(f, "; Shadow Sorcerer Enhanced: the journal entries of this savegame\nseen=");
    int k = 0;
    for (int e = 1; e <= 21; e++) if (S.jr_seen & (1u << e)) fprintf(f, k++ ? ",%d" : "%d", e);
    fprintf(f, "\n");
    fclose(f);
    machine_logf(m, 0, "journal: saved %d entries to %s\n", k, path);
}

void machine_journal_savegame_read(Machine *m, const char *savepath) {
    char path[1100]; sidecar(savepath, path, sizeof path);
    uint32_t seen = 0;
    FILE *f = fopen(path, "r");
    if (f) {
        char line[256];
        while (fgets(line, sizeof line, f)) {
            if (strncmp(line, "seen=", 5)) continue;
            for (const char *p = line + 5; *p; ) {
                int e = atoi(p);
                if (e >= 1 && e <= 21) seen |= 1u << e;
                while (*p && *p != ',') p++;
                if (*p) p++;
            }
        }
        fclose(f);
    } else seen = S.jr_legacy;
    S.jr_seen = seen;
    S.jr_shown = seen;      /* entries of this game do not show by themselves again */
    S.jr_last = 0;
    S.jr_pending = 0;
    machine_logf(m, 0, "journal: loaded %s (%s)\n", path, f ? "own file" : "none: entries of the old ini file");
}

void machine_journal_game_loaded(Machine *m, uint16_t load_seg) {
    S.jr_seen = S.jr_shown = 0; S.jr_last = 0; S.jr_pending = 0;   /* a new game: an empty journal */
    uint32_t lin = ((uint32_t)load_seg << 4) + TEXT_READ_OFF;
    S.jr_hook_lin = 0; S.jr_menu_lin = 0; S.sfx_hook_lin = 0; S.am_seq_hook_lin = 0;
    m->cpu.hook_lin[0] = m->cpu.hook_lin[1] = m->cpu.hook_lin[2] = m->cpu.hook_lin[3] = 0;
    m->cpu.hook_lin[14] = m->cpu.hook_lin[15] = 0; S.jr_list_lin = S.jr_bar_lin = 0;
    machine_iteminfo_game_loaded(m, load_seg);
    machine_speed_game_loaded(m, load_seg);
    machine_path_game_loaded(m, load_seg);
    machine_spells_game_loaded(m, load_seg);
    machine_lore_game_loaded(m, load_seg);
    machine_heroinfo_game_loaded(m, load_seg);
    machine_numlock_game_loaded(m, load_seg);
    machine_keys_game_loaded(m, load_seg);
    machine_opl3_game_loaded(m, load_seg);
    machine_council_game_loaded(m, load_seg);
    if (lin + sizeof text_read_sig >= MEM_SIZE || memcmp(m->mem + lin, text_read_sig, sizeof text_read_sig)) {
        machine_logf(m, 0, "journal: GAME.EXE text reader not found; no journal\n");
        return;
    }
    S.jr_hook_lin = lin;
    m->cpu.hook_lin[0] = lin;
    machine_logf(m, 0, "journal: hook at %05X\n", lin);
    /* the Extras menu: Journal, Bestiary, Spell list */
    {
        uint32_t cs = (uint32_t)load_seg << 4, ds = (uint32_t)(load_seg + DATA_SEG_OFF) << 4;
        uint32_t call = cs + MENU_RET_OFF - 13, table = ds + 0x0B20, rec = ds + 0x0B4E;
        #define W(a) (m->mem[a] | m->mem[(a) + 1] << 8)
        static const uint8_t count_sig[] = {0x83, 0x7E, 0xFA, 0x03}, gap_sig[] = {0x05, 0x10, 0x00};
        if (ds + 0x0B80 < MEM_SIZE && !memcmp(m->mem + call, menu_call_sig, sizeof menu_call_sig) &&
            !memcmp(m->mem + cs + BAR_COUNT_OFF, count_sig, 4) && !memcmp(m->mem + cs + BAR_GAP_OFF, gap_sig, 3) &&
            W(cs + BAR_CASE3_OFF) == 0x5B2F && W(table + 2 * 3) == EXTRAS_LABEL_OFF &&
            !memcmp(m->mem + ds + EXTRAS_LABEL_OFF, "Spells", 7) && !memcmp(m->mem + ds + LENT_OFF, about_text, LENT_LEN) &&
            !memcmp(m->mem + ds + LENT_OFF + LENT_LEN, "Joystick Calibration:", 22) &&
            !memcmp(m->mem + ds + LENT_OFF + LENT_LEN + 22, "Ensure NUM LOCK key is on", 26) &&
            !memcmp(m->mem + ds + LENT_OFF + LENT_LEN + 48, disk_error_text, 52) &&
            m->mem[ds + EMPTY_OFF] == 0 && W(rec + 10 * 3) == 3 && W(rec + 10 * 4) == 4 && W(rec + 10 * 4 + 6) == 0) {
            memcpy(m->mem + ds + EXTRAS_LABEL_OFF, "Extras", 7);
            m->mem[cs + BAR_COUNT_OFF + 3] = 4;
            m->mem[cs + BAR_GAP_OFF + 1] = 8;
            m->mem[cs + BAR_CASE3_OFF] = 0x0F; m->mem[cs + BAR_CASE3_OFF + 1] = 0x5A;
            S.jr_menu_lin = cs + MENU_RET_OFF;
            S.jr_list_lin = cs + MENU_LIST_OFF;
            S.jr_bar_lin = cs + BAR_DONE_OFF;
            m->cpu.hook_lin[1] = S.jr_menu_lin;
            m->cpu.hook_lin[14] = S.jr_list_lin;
            m->cpu.hook_lin[15] = S.jr_bar_lin;
            machine_logf(m, 0, "journal: Extras menu\n");
        }
        #undef W
    }
    /* the sound effects: driver_resume_and_call (0D2C7h: push bp / mov bp,sp / cmp word [9E04h],0) */
    static const uint8_t drv_sig[] = {0x55, 0x8B, 0xEC, 0x83, 0x3E, 0x04, 0x9E, 0x00};
    uint32_t drv = ((uint32_t)load_seg << 4) + 0xD2C7;
    if (drv + sizeof drv_sig < MEM_SIZE && !memcmp(m->mem + drv, drv_sig, sizeof drv_sig)) {
        S.sfx_hook_lin = drv;
        m->cpu.hook_lin[2] = drv;
    }
    /* the music: driver_play_sequence (0D1DCh: push bp / mov bp,sp / sub sp,0Ah / cmp byte [9E0Ch],2) */
    static const uint8_t seq_sig[] = {0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x0A, 0x80, 0x3E, 0x0C, 0x9E, 0x02};
    uint32_t seq = ((uint32_t)load_seg << 4) + 0xD1DC;
    if (seq + sizeof seq_sig < MEM_SIZE && !memcmp(m->mem + seq, seq_sig, sizeof seq_sig)) {
        S.am_seq_hook_lin = seq;
        m->cpu.hook_lin[3] = seq;
    }
}

/* ------------------------------------------------------------- layout */
#define PX 4
#define PY 4
#define PW 312
#define PH 192
#define TX 16           /* text column */
#define COLS 36
#define BODY_Y 37
#define BODY_END 177
#define LINE_H 8
#define PARA_GAP 4

typedef struct { int start, len, y; } Line;
#define MAX_LINES 400

/* lays the body out in lines with their y on their page; returns the count, sets pages */
static int layout(const char *s, Line *out, int *pages) {
    int n = 0, len = (int)strlen(s), i = 0, y = BODY_Y, page = 0, first_on_page = 1;
    while (i < len && n < MAX_LINES) {
        if (s[i] == '\n') {   /* paragraph break */
            i++;
            if (!first_on_page) y += PARA_GAP;
            continue;
        }
        if (s[i] == '\r') { i++; continue; }   /* a line break (tables) */
        if (s[i] == '\f') { i++; if (!first_on_page) { page++; y = BODY_Y; } first_on_page = 1; continue; }   /* a new page */
        while (i < len && s[i] == ' ') i++;
        int end = i, last_space = -1;
        while (end < len && end - i < COLS && s[end] != '\n' && s[end] != '\r' && s[end] != '\f') { if (s[end] == ' ') last_space = end; end++; }
        if (end < len && end - i >= COLS && s[end] != ' ' && s[end] != '\n' && s[end] != '\r' && s[end] != '\f' && last_space > i) end = last_space;
        int e = end; while (e > i && s[e - 1] == ' ') e--;
        if (y + 8 > BODY_END) { page++; y = BODY_Y; }
        out[n].start = i; out[n].len = e - i; out[n].y = y + page * 1000; n++;
        y += LINE_H; first_on_page = 0;
        i = end;
    }
    *pages = page + 1;
    return n;
}

/* ------------------------------------------------------------- control */
static int next_seen(Machine *m, int from, int dir) {
    for (int k = 1; k <= 21; k++) {
        int e = ((from - 1 + dir * k) % 21 + 21) % 21 + 1;
        if (S.jr_seen & (1u << e)) return e;
    }
    return from;
}
static void show(Machine *m, int entry) {
    Line lines[MAX_LINES];
    S.jr_entry = entry; S.jr_page = 0;
    layout(journal_body[entry], lines, &S.jr_pages);
}

int machine_journal_open(Machine *m, int entry) {
    if (!S.jr_hook_lin) return 0;
    machine_font_load(m);
    if (entry <= 0) entry = S.jr_last ? S.jr_last : (S.jr_seen & ~1u) ? next_seen(m, 21, 1) : 1;
    if (entry <= 0 || entry > 21) entry = 1;
    if (!(S.jr_seen & (1u << entry))) { S.jr_seen |= 1u << entry; S.jr_seen_changed = 1; }
    show(m, entry);
    S.journal = 1;
    S.jr_shown |= 1u << entry;
    S.jr_pending = 0; S.jr_wait_release = 0; S.jr_open_at = 0;
    m->cpu.stop = 1;   /* the game waits from here */
    return 1;
}
void machine_journal_close(Machine *m) { S.journal = 0; }

/* a panel of text of our own (S.journal 4): the council's explanation and its votes */
int machine_text_panel(Machine *m, const char *head, const char *sub, const char *body) {
    if (!S.jr_hook_lin) return 0;
    machine_font_load(m);
    snprintf(S.tp_head, sizeof S.tp_head, "%s", head);
    snprintf(S.tp_sub, sizeof S.tp_sub, "%s", sub);
    snprintf(S.tp_body, sizeof S.tp_body, "%s", body);
    Line lines[MAX_LINES];
    layout(S.tp_body, lines, &S.jr_pages);
    S.jr_page = 0;
    S.journal = 4;
    S.jr_pending = 0; S.jr_wait_release = 0; S.jr_open_at = 0;
    m->cpu.stop = 1;   /* the game waits from here */
    return 1;
}
int machine_journal_active(Machine *m) { return S.journal; }

/* the game's window has gone: open the entry a moment later */
void machine_journal_tick(Machine *m) {
    if (S.jr_open_at > 0 && m->time_us >= S.jr_open_at && !S.journal) {
        int e = S.jr_pending;
        S.jr_open_at = 0;
        if (e) machine_journal_open(m, e);
    }
}

static void page_next(Machine *m) {
    if (S.jr_page + 1 < S.jr_pages) S.jr_page++;
    else machine_journal_close(m);
}


/* ------------------------------------------------------------- the spell list and the bestiary */
#define REF_ROW_H 8
#define REF_TOP 30
typedef struct { int x, y, len; } RefRect;

static const RefItem *ref_items(Machine *m, int *n) {
    if (S.journal == 2) { *n = (int)(sizeof ref_spells / sizeof ref_spells[0]); return ref_spells; }
    *n = (int)(sizeof ref_beasts / sizeof ref_beasts[0]); return ref_beasts;
}
static int ref_selectable(const RefItem *it) { return it->kind != 0; }

/* the index in two columns: the clerics' spells left, the wizards'; the
 * draconians and the undead left, the other creatures right */
static void ref_layout(Machine *m, RefRect *r) {
    int n; const RefItem *it = ref_items(m, &n);
    int y[2] = {REF_TOP, REF_TOP}, col = 0;
    for (int i = 0; i < n; i++) {
        if (it[i].kind != 2) {
            col = S.journal == 2 ? (strncmp(it[i].name, "Wizard", 6) == 0 || (col && strncmp(it[i].name, "Clerical", 8))) :
                                    strcmp(it[i].name, "Other Creatures") == 0;
            if (y[col] > REF_TOP) y[col] += 3;
        }
        r[i].x = col ? 177 : 12; r[i].y = y[col]; r[i].len = (int)strlen(it[i].name);
        y[col] += REF_ROW_H;
    }
}
static int ref_step(Machine *m, int from, int dir) {
    int n; const RefItem *it = ref_items(m, &n);
    for (int k = 1; k <= n; k++) {
        int i = ((from + dir * k) % n + n) % n;
        if (ref_selectable(&it[i])) return i;
    }
    return from;
}
static void ref_show(Machine *m, int i) {
    int n; const RefItem *it = ref_items(m, &n);
    Line lines[MAX_LINES];
    S.ref_sel = i; S.ref_entry = i; S.ref_page = 0;
    layout(it[i].text, lines, &S.ref_pages);
}

int machine_reference_open(Machine *m, int which) {
    if (!S.jr_hook_lin) return 0;
    machine_font_load(m);
    if (S.journal != which) { S.ref_sel = -1; }
    S.journal = which;
    if (S.ref_sel < 0) S.ref_sel = ref_step(m, -1, 1);
    S.ref_entry = -1; S.ref_page = 0;
    S.ref_mx = m->mouse_gfx; S.ref_my = m->mouse_gfy;
    S.jr_pending = 0; S.jr_wait_release = 0; S.jr_open_at = 0;
    m->cpu.stop = 1;
    machine_logf(m, 0, "journal: %s opened\n", which == 2 ? "spell list" : "bestiary");
    return 1;
}

/* the row under the pointer, or -1 */
static int ref_hit(Machine *m) {
    int n; const RefItem *it = ref_items(m, &n);
    RefRect r[64];
    ref_layout(m, r);
    double x = m->mouse_gfx, y = m->mouse_gfy;
    for (int i = 0; i < n; i++)
        if (ref_selectable(&it[i]) && y >= r[i].y - 1 && y < r[i].y + REF_ROW_H && x >= r[i].x - 2 && x < r[i].x + r[i].len * 8 + 2) return i;
    return -1;
}

static void reference_key(Machine *m, int sc) {
    int n; const RefItem *it = ref_items(m, &n);
    if (S.ref_entry < 0) {   /* the index */
        RefRect r[64];
        ref_layout(m, r);
        switch (sc) {
        case 0x01: machine_journal_close(m); break;                                     /* Esc */
        case 0x48: S.ref_sel = ref_step(m, S.ref_sel, -1); break;                      /* Up */
        case 0x50: S.ref_sel = ref_step(m, S.ref_sel, 1); break;                       /* Down */
        case 0x4B: case 0x4D: {                                                          /* Left, Right: the other column */
            int best = -1, bd = 1 << 30;
            for (int i = 0; i < n; i++) {
                if (!ref_selectable(&it[i]) || r[i].x == r[S.ref_sel].x) continue;
                int d = abs(r[i].y - r[S.ref_sel].y);
                if (d < bd) { bd = d; best = i; }
            }
            if (best >= 0) S.ref_sel = best;
            break;
        }
        case 0x1C: case 0x39: ref_show(m, S.ref_sel); break;                            /* Enter, Space */
        }
        return;
    }
    switch (sc) {
    case 0x01: case 0x0E: S.ref_entry = -1; break;                                    /* Esc, Backspace: the index */
    case 0x1C: case 0x39: case 0x51: case 0x50:                                         /* Enter, Space, PgDn, Down */
        if (S.ref_page + 1 < S.ref_pages) S.ref_page++; else S.ref_entry = -1;
        break;
    case 0x49: case 0x48: if (S.ref_page > 0) S.ref_page--; break;                    /* PgUp, Up */
    case 0x4B: ref_show(m, ref_step(m, S.ref_entry, -1)); break;                       /* Left */
    case 0x4D: ref_show(m, ref_step(m, S.ref_entry, 1)); break;                        /* Right */
    }
}

static void reference_click(Machine *m, int pressed) {
    if (S.ref_entry < 0) {
        if (pressed & 2) { machine_journal_close(m); return; }
        int i = ref_hit(m);
        if (i >= 0) ref_show(m, i);
        return;
    }
    if (pressed & 2) S.ref_entry = -1;
    else if (S.ref_page + 1 < S.ref_pages) S.ref_page++;
    else S.ref_entry = -1;
}

static int is_modifier(int sc) { return sc == 0x2A || sc == 0x36 || sc == 0x1D || sc == 0x38 || sc == 0x3A || sc == 0x45 || sc == 0x46; }

int machine_journal_input_key(Machine *m, int sc, int ext, int down) {
    if (S.lore_open && down && machine_lore_key(m, sc)) {   /* a spell or monster text (lore.c) */
        S.jr_swallow_key = sc;
        return 1;
    }
    if (S.journal == 2 || S.journal == 3) {
        if (down) { reference_key(m, sc); S.jr_swallow_key = sc; return 1; }
        if (sc == S.jr_swallow_key) { S.jr_swallow_key = 0; return 1; }
        return 0;
    }
    if (S.journal) {
        if (down) {
            switch (sc) {
            case 0x01: case 0x24: machine_journal_close(m); break;              /* Esc, J */
            case 0x1C: case 0x39: case 0x51: case 0x50: page_next(m); break;   /* Enter, Space, PgDn, Down */
            case 0x49: case 0x48: if (S.jr_page > 0) S.jr_page--; break;    /* PgUp, Up */
            case 0x4B: if (S.journal == 1) show(m, next_seen(m, S.jr_entry, -1)); break;          /* Left */
            case 0x4D: if (S.journal == 1) show(m, next_seen(m, S.jr_entry, 1)); break;           /* Right */
            }
            S.jr_swallow_key = sc;
            return 1;
        }
        if (sc == S.jr_swallow_key) { S.jr_swallow_key = 0; return 1; }
        return 0;   /* the release of a key the game saw pressed */
    }
    if (!down && sc == S.jr_swallow_key) { S.jr_swallow_key = 0; return 1; }
    if (!S.jr_hook_lin || is_modifier(sc)) return 0;
    (void)ext;
    if (down && sc == 0x24) {   /* J (the game's joystick calibration, of no use here) */
        if (machine_journal_open(m, 0)) { S.jr_swallow_key = sc; return 1; }
        return 0;
    }
    if (down && S.jr_pending && !S.jr_open_at) {
        if (S.jr_pending_panel) {
            if (sc == 0x01) S.jr_open_at = m->time_us + 150000;   /* Esc closes the game's window */
            return 0;
        }
        machine_journal_open(m, S.jr_pending);
        S.jr_swallow_key = sc;
        return 1;
    }
    return 0;
}

/* the buttons the game is to see */
int machine_journal_filter_buttons(Machine *m, int buttons) {
    int pressed = buttons & ~S.jr_host_buttons;
    S.jr_host_buttons = buttons;
    if (machine_lore_click(m, pressed)) {
        S.jr_swallow_buttons |= pressed;
    } else if (S.journal == 2 || S.journal == 3) {
        if (pressed) reference_click(m, pressed);
        S.jr_swallow_buttons |= pressed;
    } else if (S.journal) {
        if (pressed & 2) machine_journal_close(m);
        else if (pressed & 1) page_next(m);
        S.jr_swallow_buttons |= pressed;
    } else if (S.jr_pending && !S.jr_open_at) {
        if (S.jr_pending_panel) {   /* the click closes the game's window; the entry follows */
            if (pressed) S.jr_wait_release = 1;
            else if (S.jr_wait_release && !buttons) { S.jr_wait_release = 0; S.jr_open_at = m->time_us + 150000; }
        } else if (pressed) {        /* a menu waits for a choice: the entry first */
            machine_journal_open(m, S.jr_pending);
            S.jr_swallow_buttons |= pressed;
        }
    }
    S.jr_swallow_buttons &= buttons;
    return buttons & ~S.jr_swallow_buttons;
}

/* ------------------------------------------------------------- drawing */

static void put(uint32_t *px, int w, int h, int x, int y, uint32_t c) { if (x >= 0 && y >= 0 && x < w && y < h) px[y * w + x] = c; }

static void text(Machine *m, uint32_t *px, int w, int h, int x, int y, const char *s, int len, uint32_t col) {
    for (int i = 0; i < len; i++, x += 8) {
        int ch = (unsigned char)s[i];
        if (ch < 32 || ch > 127) ch = '?';
        const uint8_t *g = S.jr_font + (ch - 32) * 8;
        for (int r = 0; r < 8; r++)
            for (int b = 0; b < 8; b++)
                if (g[r] & (0x80 >> b)) put(px, w, h, x + b, y + r, col);
    }
}
static void centred(Machine *m, uint32_t *px, int w, int h, int y, const char *s, uint32_t col) {
    int len = (int)strlen(s);
    text(m, px, w, h, PX + PW / 2 - len * 4, y, s, len, col);
}

/* a braided border in the manner of the game's windows */
static void border(uint32_t *px, int w, int h) {
    for (int y = PY; y < PY + PH; y++)
        for (int x = PX; x < PX + PW; x++) {
            int dx = x - PX, dy = y - PY, ex = PX + PW - 1 - x, ey = PY + PH - 1 - y;
            int d = dx < dy ? dx : dy; if (ex < d) d = ex; if (ey < d) d = ey;
            if (d >= 8) { put(px, w, h, x, y, COL_PANEL); continue; }
            uint32_t c = COL_EDGE;
            int horiz = (dy < 8 || ey < 8) && dx >= 8 && ex >= 8;
            int vert = (dx < 8 || ex < 8) && dy >= 8 && ey >= 8;
            int u = horiz ? dx : vert ? dy : -1, v = horiz ? (dy < 8 ? dy : ey) : vert ? (dx < 8 ? dx : ex) : -1;
            if (u >= 0) {   /* two strands crossing every 8 pixels */
                int k = u & 7, a = 2 + (k < 4 ? k : 7 - k) * 4 / 4, b = 5 - (k < 4 ? k : 7 - k) * 4 / 4;
                if (v == a || v == b) c = (k < 4) == (v == a) ? COL_ROPE1 : COL_ROPE2;
                if (v == 7) c = COL_ROPE2;
            } else {        /* corner studs */
                int cx = dx < 8 ? dx : ex, cy = dy < 8 ? dy : ey;
                if (cx >= 2 && cx <= 5 && cy >= 2 && cy <= 5) c = (cx == 2 || cy == 2) ? COL_ROPE1 : COL_ROPE2;
            }
            put(px, w, h, x, y, c);
        }
}

static void reference_render(Machine *m, uint32_t *px, int w, int h);
void machine_journal_render(Machine *m, uint32_t *px, int w, int h) {
    if (!S.journal) return;
    if (S.journal == 2 || S.journal == 3) { reference_render(m, px, w, h); return; }
    if (w != 320 || h != 200) {   /* not the game's 320x200 picture: a plain background */
        for (int i = 0; i < w * h; i++) px[i] = 0xFF000000u;
    }
    /* the game behind it, darkened */
    for (int i = 0; i < w * h; i++) px[i] = 0xFF000000u | ((px[i] >> 2) & 0x3F3F3Fu);
    border(px, w, h);
    char head[48];
    if (S.journal == 4) snprintf(head, sizeof head, "%s", S.tp_head);
    else snprintf(head, sizeof head, "Journal Entry %d", S.jr_entry);
    centred(m, px, w, h, 12, head, COL_HEAD);
    centred(m, px, w, h, 22, S.journal == 4 ? S.tp_sub : journal_title[S.jr_entry], COL_INK);
    for (int x = TX; x < TX + COLS * 8; x++) put(px, w, h, x, 32, COL_DIM);
    static Line lines[MAX_LINES];
    const char *s = S.journal == 4 ? S.tp_body : journal_body[S.jr_entry];
    int pages, n = layout(s, lines, &pages);
    for (int i = 0; i < n; i++)
        if (lines[i].y / 1000 == S.jr_page) text(m, px, w, h, TX, lines[i].y % 1000, s + lines[i].start, lines[i].len, COL_INK);
    for (int x = TX; x < TX + COLS * 8; x++) put(px, w, h, x, 178, COL_DIM);
    char foot[64];
    int nseen = 0;
    for (int e = 1; e <= 21; e++) nseen += (S.jr_seen >> e) & 1;
    int more = S.jr_page + 1 < pages;
    int k = 0;
    if (pages > 1) k += snprintf(foot + k, sizeof foot - k, "Page %d/%d  ", S.jr_page + 1, pages);
    k += snprintf(foot + k, sizeof foot - k, more ? "Click: more" : "Click: close");
    if (nseen > 1 && S.journal == 1) snprintf(foot + k, sizeof foot - k, pages > 1 ? "  </>: other" : "  </>: other entries");
    centred(m, px, w, h, 180, foot, COL_DIM);
}

/* the host's pointer (the game's own stands still while the panel is open) */
static void pointer(Machine *m, uint32_t *px, int w, int h) {
    static const char *arrow[] = {
        "X", "XX", "X.X", "X..X", "X...X", "X....X", "X.....X", "X..XXXX", "X.X", "XX", "X",
    };
    int x0 = (int)m->mouse_gfx, y0 = (int)m->mouse_gfy;
    for (int r = 0; r < 11; r++)
        for (int k = 0; arrow[r][k]; k++)
            if (arrow[r][k] != ' ') put(px, w, h, x0 + k, y0 + r, arrow[r][k] == 'X' ? 0xFF000000u : 0xFFFFFFFFu);
}

static void reference_render(Machine *m, uint32_t *px, int w, int h) {
    if (w != 320 || h != 200) for (int i = 0; i < w * h; i++) px[i] = 0xFF000000u;
    for (int i = 0; i < w * h; i++) px[i] = 0xFF000000u | ((px[i] >> 2) & 0x3F3F3Fu);
    border(px, w, h);
    int n; const RefItem *it = ref_items(m, &n);
    const char *title = S.journal == 2 ? "Spell List" : "Bestiary";
    if (S.ref_entry < 0) {
        RefRect r[64];
        ref_layout(m, r);
        if (m->mouse_gfx != S.ref_mx || m->mouse_gfy != S.ref_my) {   /* the pointer moved: it selects */
            S.ref_mx = m->mouse_gfx; S.ref_my = m->mouse_gfy;
            int i = ref_hit(m);
            if (i >= 0) S.ref_sel = i;
        }
        centred(m, px, w, h, 12, title, COL_HEAD);
        for (int x = TX; x < TX + COLS * 8; x++) put(px, w, h, x, 24, COL_DIM);
        for (int i = 0; i < n; i++) {
            uint32_t col = it[i].kind == 2 ? COL_INK : COL_HEAD;
            if (i == S.ref_sel) {
                for (int y = r[i].y - 1; y < r[i].y + 8; y++)
                    for (int x = r[i].x - 2; x < r[i].x + r[i].len * 8 + 2; x++) put(px, w, h, x, y, col);
                col = COL_PANEL;
            }
            text(m, px, w, h, r[i].x, r[i].y, it[i].name, r[i].len, col);
        }
        for (int x = TX; x < TX + COLS * 8; x++) put(px, w, h, x, 178, COL_DIM);
        centred(m, px, w, h, 180, "Click: read  R-click: close", COL_DIM);
    } else {
        const RefItem *e = &it[S.ref_entry];
        const char *group = NULL;
        for (int i = S.ref_entry; i >= 0 && !group; i--) if (it[i].kind != 2) group = it[i].name;
        centred(m, px, w, h, 12, e->name, COL_HEAD);
        centred(m, px, w, h, 22, e->kind == 2 && group ? group : title, COL_INK);
        for (int x = TX; x < TX + COLS * 8; x++) put(px, w, h, x, 32, COL_DIM);
        static Line lines[MAX_LINES];
        int pages, k = layout(e->text, lines, &pages);
        for (int i = 0; i < k; i++)
            if (lines[i].y / 1000 == S.ref_page) text(m, px, w, h, TX, lines[i].y % 1000, e->text + lines[i].start, lines[i].len, COL_INK);
        for (int x = TX; x < TX + COLS * 8; x++) put(px, w, h, x, 178, COL_DIM);
        char foot[64]; int f = 0;
        if (pages > 1) f += snprintf(foot + f, sizeof foot - f, "Page %d/%d  ", S.ref_page + 1, pages);
        snprintf(foot + f, sizeof foot - f, S.ref_page + 1 < pages ? "Click: more  </>: other" : "Click: back  </>: other entries");
        centred(m, px, w, h, 180, foot, COL_DIM);
    }
    pointer(m, px, w, h);
}
