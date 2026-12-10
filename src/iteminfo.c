/* Shadow Sorcerer Enhanced - item information: while the game's item window
 * is open (Take, a hero's own items, a chest's contents), a panel beneath it
 * names the item shown and says what it does. GPL-3.0-or-later.
 *
 * The original game has no item names or descriptions; its data holds only
 * the icon (the low byte of an item's id), a count (the high byte, for
 * arrows and stones) and a weight. The names and descriptions below began
 * with those that Nancy Sadkov wrote for the shadow-sorcerer-NG port, which
 * is dedicated to the public domain (CC0 1.0), and were corrected in 0.4.8
 * against the game's own pictures, item actions and texts.
 *
 * Where the game shows an item (GAME.EXE, code offsets from its load
 * segment; addresses from NG's decompilation, checked against the code):
 *   character_command_panel (4A4Bh), the Take window and a hero's items:
 *     4B42h  mov bx,ax        AX = the item shown (DS offset of its record)
 *     4C3Ch  the item is dragged to a hero: the window is taken away
 *     511Bh  the common exit (pop si / mov sp,bp / pop bp / ret)
 *   player_pick_nearby (1AB6h), what lies in a chest or sack:
 *     1B32h  mov bx,ax        AX = the item shown
 *     1C0Dh  the item is taken: the window is taken away
 *     1E1Bh  the common exit
 * An item record (16 bytes, the site table at DS:2468h): word id, word map,
 * x, y, mode, word weight (+0Ah), child, flags. The window itself: its
 * left edge and top (inside the frame) are the words DS:0C04h and DS:0C06h. */
#include "machine.h"
#include <stdio.h>
#include <string.h>

int machine_panel_parchment = 1;

struct site { uint16_t show, hide, exit; uint8_t sig[2]; };
static const struct site sites[] = {
    {0x4B42, 0x4C3C, 0x511B, {0x8B, 0xD8}},
    {0x1B32, 0x1C0D, 0x1E1B, {0x8B, 0xD8}},
};
#define II_HOOKS 6   /* hook slots 4.. */

/* ---------------------------------------------------------------- texts */
/* Checked against the game itself (0.4.8): the picture VOBJPIC.DAT has for
 * the id, what GAME.EXE's item actions do with it (jump table at 248Eh), the
 * texts it shows (TEXT.DAT) and the bonus labels it keeps per id (DS:0D84h:
 * "+2", "+3W", "AC2", ...). Damage (0.4.9): melee from the table at DS:1FA6h
 * (13 bytes per hand-weapon icon: 9 to-hit modifiers, then bonus + rnd(dice)
 * and, against kinds with flag 2 at DS:1E32h+7*kind (troll, haunt, ghost,
 * lich, dragons: "large"), bonus_alt + rnd(dice_alt); rnd(n) = 0..n-1, code
 * C6EDh-C791h), plus the Strength modifier; missiles from the word per
 * effect kind at DS:1E1Ah (low byte bonus, high byte dice, code C353h-C45Ch).
 * Ids that are only pictures of the map or spell
 * effects, or that have an empty picture, are left out. */
#define D_SCROLL_GM "A scroll.\nOnly Goldmoon can use it."
#define D_SCROLL_RA "A spell scroll.\nOnly Raistlin can use it."
#define D_SCROLL    "A scroll."
#define D_KEY       "A key.\nIt opens a matching lock."
#define D_TREASURE  "A heap of chests and sacks.\nSearch it to see what it holds."

static const struct { uint8_t id; const char *name, *desc; } items[] = {
    {0x02, "Staff of Magi", "Melee damage 1-8.\nRaistlin's spell staff."},
    {0x03, "Longbow", "Ranged weapon; needs arrows."},
    {0x04, "Longsword", "Melee damage 1-8 (1-12 vs large).\nNo harm to wights and ghouls."},
    {0x05, "Club +2", "Melee damage 4-13 (4-12 vs large)."},
    {0x06, "Hoopak", "Load sling stones to fire."},
    {0x07, "Hoopak +2", "Melee damage 3-10 (3-8 vs large).\nLoad sling stones to fire."},
    {0x08, "Two-handed sword +3", "Melee damage 4-16 (6-24 vs large)."},
    {0x09, "Spear", "Ranged weapon, damage 0-5;\nthrown, then picked up again."},
    {0x0A, "Longsword +1", "Melee damage 2-10 (2-14 vs large)."},
    {0x0B, "Hand axe +1", "Melee damage 2-10.\nOnly Flint can use it."},
    {0x0C, "Longsword +2", "Melee damage 3-12 (3-16 vs large)."},
    {0x0D, "Staff +2", "Melee damage 3-10.\nThe clerics' weapon."},
    {0x0E, "Arrows", "A bundle of arrows, damage 0-5.\nUse it with a bow to load them."},
    {0x0F, "Arrows +2", "A bundle of +2 arrows, damage 1-6\n(plain arrows 0-5).\nUse it with a bow to load them."},
    {0x10, "Sling stones +1", "A pouch of sling stones, damage 2-6.\nUse with a hoopak to load them."},
    {0x11, "Throwing axe", "Ranged weapon, damage 5-10.\nOnly Flint can use it."},
    {0x12, "Throwing axe +3", "Melee damage 4-14.\nOnly Flint can use it."},
    {0x13, "Wyrmslayer +3", "Melee damage 4-16 (6-24 vs large).\nDouble damage vs dragons\nand draconians."},
    {0x14, "Scroll", D_SCROLL_GM},
    {0x15, "Scroll", D_SCROLL_GM},
    {0x16, "Scroll", D_SCROLL_GM},
    {0x17, "Scroll", D_SCROLL},
    {0x18, "Scroll", D_SCROLL},
    {0x19, "Scroll of Fireball", D_SCROLL_RA},
    {0x1A, "Scroll of Charm", D_SCROLL_RA},
    {0x1B, "Dwarven signet ring", "Runes on it read: 'Wear me, thus\nprotection claim; carry me, and\ngreen dragon tame.'"},
    {0x1C, "Scroll of Detect Magic", D_SCROLL_RA},
    {0x1D, "Spell scroll", D_SCROLL_RA},
    {0x1E, "Scroll", D_SCROLL},
    {0x1F, "Scroll", D_SCROLL},
    {0x20, "Scroll", D_SCROLL},
    {0x21, "Scroll", D_SCROLL},
    {0x22, "Potion", "A flask."},
    {0x23, "Treasure", D_TREASURE},
    {0x24, "Treasure", D_TREASURE},
    {0x26, "Treasure", D_TREASURE},
    {0x27, "Healing potion", "Drink it to heal 1-8 hit points."},
    {0x28, "Brass rod", "Used where the dragon is, it\nsends the dragon off to fight\nEmber, the evil Red Dragon."},
    {0x2B, "Chest", "A container.\nSearch it to see what it holds."},
    {0x2C, "Silver key", D_KEY},
    {0x2D, "Red key", D_KEY},
    {0x2E, "Green key", D_KEY},
    {0x2F, "Golden key", D_KEY},
    {0x30, "Blue key", D_KEY},
    {0x31, "Key ring", "A ring of keys that buzzes\nwith a strange energy."},
    {0x33, "Food", "Eat it to heal 6-26 hit points."},
    {0x34, "Ring of protection +1", "Put it on: armor class -1."},
    {0x35, "Ring of protection +2", "Put it on: armor class -2."},
    {0x36, "Bracers of defense AC 2", "Put them on: armor class 2."},
};
/* the weight of a weapon whose record says 0 (as NG's port) */
static const uint8_t weapon_weight[][2] = {
    {0x02, 8}, {0x03, 8}, {0x04, 8}, {0x05, 4}, {0x06, 4}, {0x07, 4}, {0x08, 12}, {0x09, 8},
    {0x0A, 12}, {0x0B, 5}, {0x0C, 8}, {0x0D, 1}, {0x11, 5}, {0x12, 5}, {0x13, 8},
};

/* fills name (heading) and body (lines split by \n) for an item id and weight */
void machine_iteminfo_text(uint16_t id, int weight, char *name, int nsz, char *body, int bsz) {
    uint8_t icon = (uint8_t)id;
    /* No bow/spear swap: GAME.EXE's item action table (jump table at 248Eh)
       sends item 03h to 20DAh, which sets the ranged icon to 03h (the bow,
       which takes arrows), and item 09h to 20A7h, ranged icon 09h (the spear,
       recovered after a throw). VOBJPIC.DAT draws 03h as a bow and 09h as a
       spear. (NG's decompilation has the two case labels the other way round.) */
    const char *n = "Unknown item", *d = "A strange object.\nIts purpose is not recorded.";
    for (size_t i = 0; i < sizeof items / sizeof items[0]; i++)
        if (items[i].id == icon) { n = items[i].name; d = items[i].desc; break; }
    int count = id >> 8;
    if (count > 0 && (icon == 0x0E || icon == 0x0F || icon == 0x10)) snprintf(name, nsz, "%s (%d)", n, count);
    else snprintf(name, nsz, "%s", n);
    if (weight <= 0) {
        weight = 1;
        for (size_t i = 0; i < sizeof weapon_weight / sizeof weapon_weight[0]; i++)
            if (weapon_weight[i][0] == icon) weight = weapon_weight[i][1];
    }
    snprintf(body, bsz, "%s\nWeight: %d", d, weight);
}

/* ---------------------------------------------------------------- hooks */
/* An item dropped on a portrait: GAME.EXE's apply_character_action(kind,
 * &item) (2084h, its only caller 4D38h) turns some heroes away without a
 * word. Its entry gives the hero and the item; at its exit (24F6h) the item
 * is unchanged when nothing happened. The rules are the cases' own (jump
 * table 248Eh): bow 03h not for kinds 0,1,2,7,11 and only into an empty
 * ranged slot (20DAh); spear 09h not for 0,2,11, empty slot (20A7h); melee
 * weapons not for 0,3,5,7 (2119h); axes 0Bh/12h Flint (7) only (214Bh);
 * arrows only into a held bow (216Bh), stones into a hoopak (217Eh). */
#define USE_ENTRY 0x2084
#define USE_EXIT  0x24F6
#define HOOK_USE_ENTRY 24
#define HOOK_USE_EXIT  25
static const uint8_t use_entry_sig[] = {0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x06, 0x56};
static const uint8_t use_exit_sig[] = {0x5E, 0x8B, 0xE5, 0x5D, 0xC3};
static const char *hero_name(int kind) {
    static const char *names[] = {"Goldmoon", "Caramon", "Sturm", "Raistlin", "Tanis", "Tasslehoff",
        "Riverwind", "Flint", "Gilthanas", "Laurana", "Tika", "Elistan", "Brookland", "Eben", "Briar", "Locar"};
    return kind >= 0 && kind < 16 ? names[kind] : "This hero";
}
static int barred(uint8_t op, int kind) {
    switch (op) {
    case 0x03: return kind == 0 || kind == 1 || kind == 2 || kind == 7 || kind == 11;
    case 0x09: return kind == 0 || kind == 2 || kind == 11;
    case 0x04: case 0x05: case 0x08: case 0x0A: case 0x0C: case 0x13:
        return kind == 0 || kind == 3 || kind == 5 || kind == 7;
    case 0x0B: case 0x12: return kind != 7;
    }
    return 0;
}
static void use_result(Machine *m, CPU *c) {
    int kind = m->ii_use_kind;
    uint8_t op = (uint8_t)m->ii_use_op;
    int same = mem_rw(c, m->ii_use_act) == m->ii_use_op;
    const char *who = hero_name(kind);
    m->ii_toast[0] = 0;
    if (barred(op, kind)) snprintf(m->ii_toast, sizeof m->ii_toast, "%s can't use this weapon.", who);
    else if ((op == 0x03 || op == 0x09) && same) snprintf(m->ii_toast, sizeof m->ii_toast, "%s already has a ranged weapon.", who);
    else if ((op == 0x0E || op == 0x0F) && same) snprintf(m->ii_toast, sizeof m->ii_toast, "%s has no bow to load.", who);
    else if (op == 0x10 && same) snprintf(m->ii_toast, sizeof m->ii_toast, "%s has no hoopak to load.", who);
    if (m->ii_toast[0]) {
        m->ii_toast_until = m->time_us + 2500000.0;
        machine_logf(m, 0, "iteminfo: %s\n", m->ii_toast);
    }
}

void machine_iteminfo_game_loaded(Machine *m, uint16_t load_seg) {
    m->ii_active = 0;
    for (int i = 0; i < II_HOOKS; i++) m->cpu.hook_lin[4 + i] = 0;
    m->ii_lin_base = ((uint32_t)load_seg << 4);
    int k = 4;
    for (size_t s = 0; s < sizeof sites / sizeof sites[0]; s++) {
        uint32_t show = m->ii_lin_base + sites[s].show;
        if (show + 2 >= MEM_SIZE || memcmp(m->mem + show, sites[s].sig, 2)) {
            machine_logf(m, 0, "iteminfo: item window %u not found\n", (unsigned)s);
            continue;
        }
        m->cpu.hook_lin[k++] = show;
        m->cpu.hook_lin[k++] = m->ii_lin_base + sites[s].hide;
        m->cpu.hook_lin[k++] = m->ii_lin_base + sites[s].exit;
    }
    m->ii_ds_lin = ((uint32_t)(load_seg + 0x0FDD) << 4);
    m->cpu.hook_lin[HOOK_USE_ENTRY] = m->cpu.hook_lin[HOOK_USE_EXIT] = 0;
    m->ii_use_act = 0; m->ii_toast_until = 0;
    if (m->ii_lin_base + USE_EXIT + 8 < MEM_SIZE &&
        !memcmp(m->mem + m->ii_lin_base + USE_ENTRY, use_entry_sig, sizeof use_entry_sig) &&
        !memcmp(m->mem + m->ii_lin_base + USE_EXIT, use_exit_sig, sizeof use_exit_sig)) {
        m->cpu.hook_lin[HOOK_USE_ENTRY] = m->ii_lin_base + USE_ENTRY;
        m->cpu.hook_lin[HOOK_USE_EXIT] = m->ii_lin_base + USE_EXIT;
    } else machine_logf(m, 0, "iteminfo: item use not found\n");
    if (k > 4) machine_logf(m, 0, "iteminfo: hooks at the item windows\n");
}

int machine_iteminfo_hook(Machine *m, CPU *c) {
    uint32_t lin = ((uint32_t)c->s[CS] << 4) + c->ip;
    if (!m->ii_lin_base || lin < m->ii_lin_base) return 0;
    uint32_t off = lin - m->ii_lin_base;
    if (off == USE_ENTRY || off == USE_EXIT) {
        if (!m->ii_enabled) return 1;
        uint32_t sp = cpu_lin(c, c->s[SS], (uint16_t)c->r[SP]);
        if (off == USE_ENTRY) {   /* [sp] return, [sp+2] hero kind, [sp+4] &item */
            m->ii_use_kind = (int16_t)mem_rw(c, sp + 2);
            m->ii_use_act = ((uint32_t)c->s[DS] << 4) + mem_rw(c, sp + 4);
            m->ii_use_op = mem_rw(c, m->ii_use_act);
            machine_logf(m, 1, "iteminfo: use %04X on hero kind %d\n", m->ii_use_op, m->ii_use_kind);
        } else if (m->ii_use_act) {
            use_result(m, c);
            m->ii_use_act = 0;
        }
        return 1;
    }
    for (size_t s = 0; s < sizeof sites / sizeof sites[0]; s++) {
        if (off == sites[s].show) {
            uint32_t rec = ((uint32_t)c->s[DS] << 4) + (uint16_t)c->r[EAX];
            uint32_t ds = (uint32_t)c->s[DS] << 4;
            m->ii_id = mem_rw(c, rec);
            m->ii_weight = (int16_t)mem_rw(c, rec + 0x0A);
            m->ii_win_x = (int16_t)mem_rw(c, ds + 0x0C04);
            m->ii_win_y = (int16_t)mem_rw(c, ds + 0x0C06);
            m->ii_active = m->ii_enabled;
            if (m->ii_active) machine_logf(m, 1, "iteminfo: item %04X weight %d at %d,%d\n", m->ii_id, m->ii_weight, m->ii_win_x, m->ii_win_y);
            return 1;
        }
        if (off == sites[s].hide || off == sites[s].exit) {
            if (m->ii_active) machine_logf(m, 1, "iteminfo: %s\n", off == sites[s].hide ? "item taken up" : "window closed");
            m->ii_active = 0;
            return 1;
        }
    }
    return 0;
}

/* ---------------------------------------------------------------- drawing */

static void put(uint32_t *px, int w, int h, int x, int y, uint32_t c) { if (x >= 0 && y >= 0 && x < w && y < h) px[y * w + x] = c; }

void machine_panel_text(Machine *m, uint32_t *px, int w, int h, int x, int y, const char *s, int len, uint32_t col) {
    for (int i = 0; i < len; i++, x += 8) {
        int ch = (unsigned char)s[i];
        if (ch < 32 || ch > 127) ch = '?';
        const uint8_t *g = m->jr_font + (ch - 32) * 8;
        for (int r = 0; r < 8; r++)
            for (int b = 0; b < 8; b++)
                if (g[r] & (0x80 >> b)) put(px, w, h, x + b, y + r, col);
    }
}

/* the braided frame of the journal, for any rectangle */
void machine_panel_frame(uint32_t *px, int w, int h, int X, int Y, int W, int H) {
    for (int y = Y; y < Y + H; y++)
        for (int x = X; x < X + W; x++) {
            int dx = x - X, dy = y - Y, ex = X + W - 1 - x, ey = Y + H - 1 - y;
            int d = dx < dy ? dx : dy; if (ex < d) d = ex; if (ey < d) d = ey;
            if (d >= 8) { put(px, w, h, x, y, COL_PANEL); continue; }
            uint32_t c = COL_EDGE;
            int horiz = (dy < 8 || ey < 8) && dx >= 8 && ex >= 8;
            int vert = (dx < 8 || ex < 8) && dy >= 8 && ey >= 8;
            int u = horiz ? dx : vert ? dy : -1, v = horiz ? (dy < 8 ? dy : ey) : vert ? (dx < 8 ? dx : ex) : -1;
            if (u >= 0) {
                int k = u & 7, a = 2 + (k < 4 ? k : 7 - k), b = 5 - (k < 4 ? k : 7 - k);
                if (v == a || v == b) c = (k < 4) == (v == a) ? COL_ROPE1 : COL_ROPE2;
                if (v == 7) c = COL_ROPE2;
            } else {
                int cx = dx < 8 ? dx : ex, cy = dy < 8 ? dy : ey;
                if (cx >= 2 && cx <= 5 && cy >= 2 && cy <= 5) c = (cx == 2 || cy == 2) ? COL_ROPE1 : COL_ROPE2;
            }
            put(px, w, h, x, y, c);
        }
}

static void toast_render(Machine *m, uint32_t *px, int w, int h) {
    if (m->ii_toast_until <= m->time_us || !m->ii_toast[0]) return;
    int len = (int)strlen(m->ii_toast); if (len > 37) len = 37;
    int W = len * 8 + 20, H = 28, X = (320 - W) / 2, Y = 30;
    machine_panel_frame(px, w, h, X, Y, W, H);
    machine_panel_text(m, px, w, h, X + 10, Y + 10, m->ii_toast, len, COL_HEAD);
}

void machine_iteminfo_render(Machine *m, uint32_t *px, int w, int h) {
    if (w != 320 || h != 200) return;
    machine_font_load(m);
    toast_render(m, px, w, h);
    if (!m->ii_active) return;
    char name[48], body[256];
    machine_iteminfo_text(m->ii_id, m->ii_weight, name, sizeof name, body, sizeof body);
    /* the lines and the widest */
    const char *ln[8]; int ll[8], n = 0, cols = (int)strlen(name);
    for (const char *p = body; *p && n < 8; ) {
        const char *e = strchr(p, '\n'); if (!e) e = p + strlen(p);
        ln[n] = p; ll[n] = (int)(e - p); if (ll[n] > cols) cols = ll[n];
        n++; p = *e ? e + 1 : e;
    }
    if (cols > 37) cols = 37;
    int W = cols * 8 + 20, H = (n + 1) * 8 + 4 + 20;
    /* beneath the item window (whose frame ends 30 lines below its inner top),
       centred on it, kept on the screen */
    int wx = m->ii_win_x - 8, wy = m->ii_win_y - 8;   /* the window's outer corner */
    int X = wx + 24 - W / 2, Y = wy + 42;
    if (X < 2) X = 2;
    if (X + W > 318) X = 318 - W;
    if (Y + H > 198) Y = 198 - H;
    machine_panel_frame(px, w, h, X, Y, W, H);
    int len = (int)strlen(name); if (len > cols) len = cols;
    machine_panel_text(m, px, w, h, X + W / 2 - len * 4, Y + 10, name, len, COL_HEAD);
    for (int i = 0; i < n; i++) {
        int l = ll[i] > cols ? cols : ll[i];
        machine_panel_text(m, px, w, h, X + 10, Y + 10 + 12 + i * 8, ln[i], l, COL_INK);
    }
}
