/* Shadow Sorcerer Enhanced - a hero's values beside the Party list.
 * GPL-3.0-or-later.
 *
 * The Party menu lists the heroes (on the overworld map, at the refugees'
 * camp, all heroes who are there; in a site, the four of the party). While
 * the pointer is on a name, a panel beside the list shows that hero's
 * values as the game's own character window does (Str..Cha as bars of 0-20,
 * hit points, armor class, weapons), without the Defaults. The game is not
 * changed; the panel is drawn over its picture.
 *
 * Where (GAME.EXE, code offsets from its load segment; addresses from Nancy
 * Sadkov's decompilation, checked against the code):
 *   menubar_rearrange (5403h), the Party list:
 *     5595h  mov ax,0FFFFh     the list is drawn, its rows' rectangles are set
 *     59ACh  pop si            the common exit (a swap made, Esc, or nothing)
 *   The rows: rectangles at DS:AA00h (10 bytes: state, x, y, w, h), their
 *   number DS:A998h; the pointer DS:A9C2h / A9C4h (as rect_scan, 0CDCh).
 *   Row i shows the hero of slot i: DS:23A0h + 10 * i, low byte = the hero
 *   (0-22, 17h = empty), 4000h = gone. The hero's label ("Tanis 7F"): word
 *   table DS:0E7Ah. The hero's record: word table DS:9416h -> 36 bytes:
 *   +4 hand weapon (icon, flags), +6 ranged weapon, +8 hit points, +0Ah the
 *   most, +11h level, +14h Str Int Wis Con Dex Cha, +1Ah armor class
 *   (signed), +22h action (0Eh arrows, 0Fh arrows +2, 10h sling stones
 *   loaded) and +23h its count. */
#include "machine.h"
#include <stdio.h>
#include <string.h>

#define LIST_READY  0x5595
#define LIST_EXIT   0x59AC
#define MENU_RECTS  0xAA00
#define MENU_ROWS   0xA998
#define MOUSE_X     0xA9C2
#define MOUSE_Y     0xA9C4
#define HERO_SLOTS  0x23A0
#define LABELS      0x0E7A
#define RECORDS     0x9416
#define HOOK_READY  21
#define HOOK_EXIT   22

static const uint8_t ready_sig[] = {0xB8, 0xFF, 0xFF, 0x89, 0x46, 0xD2};
static const uint8_t exit_sig[] = {0x5E, 0x5F, 0x8B, 0xE5, 0x5D, 0xC3};
static const uint8_t entry_sig[] = {0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x36};

static uint16_t rw(Machine *m, uint32_t lin) { return lin + 1 < MEM_SIZE ? (uint16_t)(m->mem[lin] | m->mem[lin + 1] << 8) : 0; }

void machine_heroinfo_game_loaded(Machine *m, uint16_t load_seg) {
    uint32_t base = (uint32_t)load_seg << 4;
    m->hi_base = 0; m->hi_active = 0;
    m->cpu.hook_lin[HOOK_READY] = m->cpu.hook_lin[HOOK_EXIT] = 0;
    if (base + 0x5A00 >= MEM_SIZE ||
        memcmp(m->mem + base + 0x5403, entry_sig, sizeof entry_sig) ||
        memcmp(m->mem + base + LIST_READY, ready_sig, sizeof ready_sig) ||
        memcmp(m->mem + base + LIST_EXIT, exit_sig, sizeof exit_sig)) {
        machine_logf(m, 0, "heroinfo: GAME.EXE not as expected; no hero values at the Party list\n");
        return;
    }
    m->hi_base = base;
    m->hi_ds = (uint32_t)(load_seg + 0x0FDD) << 4;
    m->cpu.hook_lin[HOOK_READY] = base + LIST_READY;
    m->cpu.hook_lin[HOOK_EXIT] = base + LIST_EXIT;
    m->cpu.hook_any = 1;
    machine_logf(m, 0, "heroinfo: hooks at the Party list\n");
}

int machine_heroinfo_hook(Machine *m, CPU *c) {
    if (!m->hi_base) return 0;
    uint32_t lin = ((uint32_t)c->s[CS] << 4) + c->ip;
    if (lin == m->hi_base + LIST_READY) {
        m->hi_active = 1;
        machine_logf(m, 1, "heroinfo: Party list open, %d rows\n", rw(m, m->hi_ds + MENU_ROWS));
        return 1;
    }
    if (lin == m->hi_base + LIST_EXIT) {
        if (m->hi_active) machine_logf(m, 1, "heroinfo: Party list closed\n");
        m->hi_active = 0;
        return 1;
    }
    return 0;
}

/* the hero (0-22) of the row under the pointer, or -1 */
static int hero_under_pointer(Machine *m, int *list_x, int *list_w, int *list_y, int *list_h) {
    uint32_t ds = m->hi_ds;
    int n = rw(m, ds + MENU_ROWS);
    if (n < 1 || n > 20) return -1;
    int mx = (int16_t)rw(m, ds + MOUSE_X), my = (int16_t)rw(m, ds + MOUSE_Y);
    uint32_t r0 = ds + MENU_RECTS;
    *list_x = (int16_t)rw(m, r0 + 2); *list_y = (int16_t)rw(m, r0 + 4);
    *list_w = (int16_t)rw(m, r0 + 6); *list_h = 8 * n;
    for (int i = 0; i < n; i++) {
        uint32_t r = r0 + 10 * i;
        int dx = mx - (int16_t)rw(m, r + 2), dy = my - (int16_t)rw(m, r + 4);
        if (dx < 0 || dy < 0 || dx > (int16_t)rw(m, r + 6) || dy > (int16_t)rw(m, r + 8)) continue;
        int kind = rw(m, ds + HERO_SLOTS + 10 * i) & 0xFF;
        return kind <= 0x16 ? kind : -1;
    }
    return -1;
}

/* a weapon's name, short enough for the panel (13 columns) */
static void weapon_name(uint8_t icon, char *out, int sz) {
    static const struct { uint8_t id; const char *name; } shorter[] = {
        {0x06, "Hoopak"}, {0x08, "2-h sword +3"}, {0x11, "Throwing axe"}, {0x12, "Thr. axe +3"},
    };
    for (size_t i = 0; i < sizeof shorter / sizeof shorter[0]; i++)
        if (shorter[i].id == icon) { snprintf(out, sz, "%s", shorter[i].name); return; }
    /* an item and the weapon it becomes in a hero's hand have the same id */
    uint8_t id = icon;
    char body[160];
    machine_iteminfo_text(id, 1, out, sz, body, sizeof body);
    if ((int)strlen(out) > 13) out[13] = 0;
}

/* "Tanis 7F" -> name "Tanis", classes "Fighter 7"; "Gilthanas 5F/4M" -> "Ftr 5/Mage 4" */
static void split_label(const char *label, char *name, int nsz, char *cls, int csz) {
    const char *sp = strrchr(label, ' ');
    int nl = sp ? (int)(sp - label) : (int)strlen(label);
    snprintf(name, nsz, "%.*s", nl, label);
    cls[0] = 0;
    if (!sp) return;
    const char *p = sp + 1;
    int parts = 1;
    for (const char *q = p; *q; q++) if (*q == '/') parts++;
    int len = 0;
    while (*p && len < csz - 1) {
        int lvl = 0;
        while (*p >= '0' && *p <= '9') lvl = lvl * 10 + (*p++ - '0');
        char c = *p ? *p++ : '?';
        const char *full = c == 'F' ? "Fighter" : c == 'M' ? "Mage" : c == 'C' ? "Cleric" : c == 'R' ? "Ranger" : c == 'T' ? "Thief" : "?";
        const char *abbr = c == 'F' ? "Ftr" : c == 'M' ? "Mage" : c == 'C' ? "Clr" : c == 'R' ? "Rgr" : c == 'T' ? "Thf" : "?";
        len += snprintf(cls + len, csz - len, "%s%s %d", len ? "/" : "", parts > 1 ? abbr : full, lvl);
        if (len >= csz) { cls[csz - 1] = 0; break; }
        if (*p == '/') p++;
    }
}

#define W_PANEL 128
static void fill(uint32_t *px, int w, int h, int x, int y, int fw, int fh, uint32_t c) {
    for (int j = y; j < y + fh; j++)
        for (int i = x; i < x + fw; i++)
            if (i >= 0 && j >= 0 && i < w && j < h) px[j * w + i] = c;
}

void machine_heroinfo_render(Machine *m, uint32_t *px, int w, int h) {
    if (!m->hi_active || !m->hi_enabled || !m->hi_base || w != 320 || h != 200) return;
    int lx, lw, ly, lh;
    int kind = hero_under_pointer(m, &lx, &lw, &ly, &lh);
    if (kind < 0) return;
    uint32_t ds = m->hi_ds;
    uint16_t rec_off = rw(m, ds + RECORDS + 2 * kind);
    uint32_t rec = ds + rec_off;
    if (!rec_off || rec + 36 >= MEM_SIZE) return;
    char label[24] = "", name[24], cls[24];
    uint16_t lab = rw(m, ds + LABELS + 2 * kind);
    for (int i = 0; i < 23 && ds + (uint16_t)(lab + i) < MEM_SIZE && m->mem[ds + (uint16_t)(lab + i)]; i++) { label[i] = (char)m->mem[ds + (uint16_t)(lab + i)]; label[i + 1] = 0; }
    split_label(label, name, sizeof name, cls, sizeof cls);

    /* the lines below the bars */
    char lines[4][24]; int nl = 0;
    int hp = (int16_t)rw(m, rec + 8), hpmax = (int16_t)rw(m, rec + 0x0A), ac = (int8_t)m->mem[rec + 0x1A];
    if (hp < 0) hp = 0;
    snprintf(lines[nl++], 24, "HP %d/%d AC %d", hp, hpmax, ac);
    uint8_t hand = m->mem[rec + 4], ranged = m->mem[rec + 6];
    if (hand) weapon_name(hand, lines[nl++], 24);
    if (ranged) weapon_name(ranged, lines[nl++], 24);
    int act = m->mem[rec + 0x22], count = (int8_t)m->mem[rec + 0x23];
    if (ranged && count > 0 && (act == 0x0E || act == 0x0F || act == 0x10))
        snprintf(lines[nl++], 24, "%s %d", act == 0x0E ? "Arrows" : act == 0x0F ? "Arrows+2" : "Stones", count);

    int H = 10 + 8 + 2 + (cls[0] ? 8 : 0) + 6 + 6 * 10 + 2 + nl * 9 + 8;
    int W = W_PANEL;
    /* beside the list (its frame is 8 pixels wide), on the side with room */
    int left_room = lx - 8, right_room = 320 - (lx + lw + 8);
    int X;
    if (right_room >= W + 2) X = lx + lw + 8 + 2;
    else if (left_room >= W + 2) X = lx - 8 - 2 - W;
    else X = right_room >= left_room ? 320 - W : 0;
    int Y = ly < 9 ? 9 : ly;   /* below the menu bar */
    if (Y + H > 199) Y = 199 - H;
    if (Y < 0) Y = 0;
    machine_font_load(m);
    machine_panel_frame(px, w, h, X, Y, W, H);
    int y = Y + 10;
    int len = (int)strlen(name);
    machine_panel_text(m, px, w, h, X + W / 2 - len * 4, y, name, len, COL_HEAD);
    y += 10;
    if (cls[0]) {
        len = (int)strlen(cls); if (len > 13) len = 13;
        machine_panel_text(m, px, w, h, X + W / 2 - len * 4, y, cls, len, COL_INK);
        y += 8;
    }
    y += 6;
    /* the record's order is Str Int Wis Con Dex Cha; shown in the manual's */
    static const char *names[6] = {"Str", "Int", "Wis", "Dex", "Con", "Cha"};
    static const int at[6] = {0, 1, 2, 4, 3, 5};
    for (int i = 0; i < 6; i++, y += 10) {
        int v = (int8_t)m->mem[rec + 0x14 + at[i]];
        machine_panel_text(m, px, w, h, X + 10, y, names[i], 3, COL_INK);
        int bx = X + 10 + 28, bw = 60;
        fill(px, w, h, bx, y, bw, 8, 0xFF000000u);
        int f = v < 0 ? 0 : v > 20 ? 20 : v;   /* the game's bars: 0-20, 10 cells of 2 */
        fill(px, w, h, bx + 1, y + 1, f * 3 - (f == 20 ? 2 : 0), 6, 0xFF20A030u);
        char num[8]; snprintf(num, sizeof num, "%2d", v);
        machine_panel_text(m, px, w, h, bx + bw + 6, y, num, 2, COL_INK);
    }
    y += 2;
    for (int i = 0; i < nl; i++, y += 9) {
        len = (int)strlen(lines[i]); if (len > 13) len = 13;
        machine_panel_text(m, px, w, h, X + 10, y, lines[i], len, i == 0 ? COL_INK : COL_DIM);
    }
}
