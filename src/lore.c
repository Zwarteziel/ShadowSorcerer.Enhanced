/* Shadow Sorcerer Enhanced - the descriptions of the manual for spells and
 * monsters. GPL-3.0-or-later.
 *
 * Spells: a right click on a spell in one of the game's menus (Cast, Memorize)
 * shows the spell's description from the manual (pages 14-15). Monsters: a
 * right click on a monster in a site shows its entry of the bestiary (pages
 * 28-34). A click or a key takes the text away. While a monster's text is on
 * screen the site's next turn waits (the counter of its turn wait, DS:A8A4h,
 * is kept at 0), so the fight stands still while the pointer and the music
 * go on; a spell menu is itself a wait of the game. A text about something in the upper half of the screen is shown in
 * the lower half and the other way round. The game itself is not changed; the
 * panels are drawn over its picture and the right click is kept from it.
 *
 * Where (GAME.EXE, code offsets from its load segment; addresses from Nancy
 * Sadkov's decompilation, checked against the code):
 *   box_menu, the game's list menu. Its labels are DS offsets of
 *   strings (word array at [bp+4]); the row under the pointer is [bp-12h].
 *     B393h  mov ax,[bp-12h]    after the highlight moved to another row
 *     B3B6h  pop si             the common exit (a row chosen, or Esc)
 *   The menu's rows are rectangles at DS:AA00h (10 bytes: state, x, y, w, h),
 *   their number is DS:A998h.
 *   6A9Eh  the wait before each turn of a site (also speed.c): runs over and
 *          over while the site is on screen and no window of the game is open.
 *   The actors: DS:2968h, 16 records of 30 bytes; +0 kind (1-4 heroes, 5-32
 *   monsters), +1 mode (6 = gone), +0Ch x, +10h y. A monster's sprite bank:
 *   segment word DS:A28Ch[kind-5]; the bank's +4 x offset, +6 height.
 *   The pointer: DS:A9C2h / A9C4h. Detect Invisible: DS:9E0Ah.
 *   A monster kind's record (7 bytes at DS:1E50h + 7 * (kind - 5)): +0 hit
 *   dice (d6; 0 = 1d4 of them), +1 hit point bonus, +2/+3 damage (bonus +
 *   0..n-1), +4 armor class (the row of the heroes' to-hit table), +5 flags
 *   (1 = evil: Protection From Evil works, 2 = large: other weapon damage),
 *   +6 attack (its to-hit row against the heroes' armor class; a hit needs
 *   d20 >= table[1F1Eh + row + AC] - 1). The monster's hit points now: the
 *   actor's byte +4. */
#include "machine.h"
#include <stdio.h>
#include <string.h>
#include <ctype.h>

#define MENU_CHANGE  0xB393
#define MENU_EXIT    0xB3B6
#define SITE_WAIT    0x6A9E
#define MENU_RECTS   0xAA00
#define MENU_ROWS    0xA998
#define ACTORS       0x2968
#define BANKS        0xA28C
#define MOUSE_X      0xA9C2
#define MOUSE_Y      0xA9C4
#define DETECT_INVIS 0x9E0A
#define KIND_RECS    0x1E50
#define ATTACK_THR   0x1F1E
#define SITE_ALIVE_US 250000.0  /* the site loop ran this recently: no window of the game open */

static const uint8_t menu_change_sig[] = {0x8B, 0x46, 0xEE, 0x89, 0x46, 0xEC};
static const uint8_t menu_exit_sig[] = {0x5E, 0x8B, 0xE5, 0x5D, 0xC3};
static const uint8_t site_sig[] = {0xA1, 0xA4, 0xA8, 0x39, 0x06, 0x66, 0x22, 0x76};

/* ---------------------------------------------------------------- texts */
/* The manual, pages 14-15. */
static const struct { const char *name, *text; } spells[] = {
    {"Bless", "Improves the attacking abilities of everyone in the heroes' party."},
    {"Cure Light Wounds", "Magically heals wounds which are not of themselves debilitating. After selecting the spell, click on the portrait not the icon of the character you wish to heal."},
    {"Detect Magic", "Reveals the presence of magic. This could be magical items, secret doors or walls, etc."},
    {"Protection From Evil", "Inhibits the attacks of evil creatures. Note: not all creatures you meet are inherently evil, despite the fact that they're trying to destroy you!"},
    {"Find Traps", "Reveals the presence of mechanical traps, making them easier to disarm."},
    {"Hold Person", "Freezes a humanoid creature in its tracks."},
    {"Resist Fire", "Provides a magical resistance to fire attacks, including fireball spells and the breath of red dragons. It can only be cast on one person, however. Protecting two people will require two spells, etc. Its effect lasts 70 minutes."},
    {"Dispel Magic", "Can destroy the effects of enemy magic, including spells in flight!"},
    {"Prayer", "A more substantial version of Bless."},
    {"Cure Serious Wounds", "A more powerful version of Cure Light Wounds."},
    {"Turn Undead", "Can repel or freeze skeletons, mummies and spectres. This is a special ability of Clerics which requires no memorization (it is always available)."},
    {"Burning Hands", "Causes the wizard's hands to burst out in magical flame, which can be used like melee weapons."},
    {"Charm Person", "Makes an enemy believe that the caster is a friend, so they won't attack him."},
    {"Magic Missile", "Fires a burst of magical energy at an enemy. After selecting this spell, use the mouse to select the target."},
    {"Sleep", "Causes weak creatures to fall asleep where they stand."},
    {"Detect Invisible", "Reveals secret doors, hidden items, or invisible creatures."},
    {"Web", "Creates a sticky barrier which is hard to break through; use the pointer to select a target square. Remember that it doesn't work very well on spiders, for obvious reasons!"},
    {"Fireball", "Fires a ball of plasma which explodes violently; the explosion has a large area of effect, so don't choose a target too close to your characters! Fireballs destroy terrain. After the spell explodes, you'll see the area burned by the fireball. You'll also see that fireballs destroy trees and some other types of terrain! The breath of a red dragon is very similar in effect to a fireball spell."},
};

#define T_DRAGONS "Dragons are the greatest threat in Krynn. Any single dragon can wipe out a party with relative ease. Since their return to Krynn, even the stouthearted are afraid to venture out into the wilds. In the past, great wars were fought between the dragons of good and evil, but the last such war appeared to end with the triumph of good."
#define T_DWARVES "This part of Krynn was once ruled by Mountain Dwarves. Though it has been many centuries since they withdrew into the mountains, they left behind other enclaves of dwarves which may be friendly or hostile. Historically, the Neidar were the bravest. Most notorious were the Aghar, well known for being quick-tempered and cruel."

/* The bestiary, pages 28-34, by the game's monster kind (5-32). A kind
 * without an entry of its own shows its name only. */
static const struct { const char *name, *text; } monsters[28] = {
    /*  5 */ {"Baaz", "Baaz are at the bottom of the draconian social order: as such, they are typically chaotic in nature. They are the most plentiful draconians, and were the first to appear in Krynn. They are foot soldiers of the draconian threat, and possess no magical abilities. They will typically be led by a draconian of higher status, however, so caution is advised."},
    /*  6 */ {"Bozak", "The Bozak can glide on their leathery wings, but their greatest danger lies in their magical abilities. They are born from bronze dragon eggs, and are quick-witted and shrewd. They stand about six feet tall, and are covered with bronze scales. Because armor limits their maneuverability, they typically wear no more than a helm and leather armor. They typically use their spells to weaken opponents, then rush into combat in a fierce charge."},
    /*  7 */ {"Kapak", "The Kapak are tough fighters who use their own venom on their weapons to poison their opponents. They are derived from copper dragon eggs, average six feet tall, and possess orange-brown eyes and copper skin tinged with green. They are the only draconians to possess acid, and when they are killed their bodies dissolve into pools of acid."},
    /*  8 */ {"Aurak", "Aurak are the cruellest of the draconians, and the most dangerous. They stand over seven feet tall, and give off a foul odor which betrays their heritage. They are the only draconians with no wings, but they are violent, cruel, and have almost a compulsive need to kill. They are spell casters with exceptional combat abilities as well."},
    /*  9 */ {"Sivak", "The Sivak are dangerous foes, possessing advanced fighting abilities. Derived from the eggs of silver dragons, they are second only to auraks in their might. They exceed nine feet in height, and have gleaming silver scales and black eyes. Because they are able to maneuver themselves almost as well as dragons, they are very difficult to surprise or avoid. You will have to run far if you wish to escape this menace!"},
    /* 10 */ {"Giant Spider", "Giant Spiders plague parts of Krynn. They are a nuisance, but only pose a threat in numbers."},
    /* 11 */ {"Hobgoblin", "Compared to the draconians, hobgoblins are a minor menace, but they have raided the villages of Krynn for centuries, and are flourishing in the chaotic times that have come to the world."},
    /* 12 */ {"Skeleton", "When a mage or evil cleric awakens very old corpses, a skeleton is created. It is animated to attack and kill, but beyond that one function it has no will of its own. Skeletons have no musculature or ligaments to keep their bones together; instead, they are held together by the magic which animated them. Once destroyed, the bones will separate and lie scattered."},
    /* 13 */ {"Troll", "The hills and mountains shelter a few of these dreaded beasts, who live in caves or under bridges and come out only to hunt. Their greatest danger lies in the fact that they are usually close to starvation, and are prone to eating anything made of meat which happens by. Trolls are very difficult to kill, since their flesh regenerates from most wounds quickly."},
    /* 14 */ {"Knight Haunt", "A floating suit of Solamnic Armor with a weapon, the Haunt is the embodiment of a Solamnic Knight who fell during battle. The armor is always bright and in perfect condition, and a golden haze is visible to outline the figure of the spirit which still wears the armor. It is a powerful and deadly adversary."},
    /* 15 */ {"Zombie", "Zombies are animated corpses. They appear in various states of decomposition, and may be missing body parts (depending on the nature of their deaths). Because they contain the rotting flesh of their former self, their smell is quite strong and they are terrible to behold. They are mindless and cannot speak, but have been heard to moan a sorrowful wail."},
    /* 16 */ {"Wight", "A Wight is an evil spirit bent on enslaving living souls. They usually inhabit only barrow mounds and catacombs. They are nightmarish creatures, with burning eyes and misshapen bodies."},
    /* 17 */ {"Ghoul", "Ghouls are creatures, once human, who now feed on the flesh of corpses. Although the change from living being to an undead creature has deranged and destroyed their minds, ghouls have a terrible cunning."},
    /* 18 */ {"Ghost", "Among the most feared undead creatures, ghosts are spirits of humans who are bound to the world to seek out the essence of living creatures to sustain their existence. They are usually bound to haunt a specific place to seek revenge or until a proper burial can be obtained."},
    /* 19 */ {"Giant Wasp", "Even though they have grown to fantastic size, these creatures pose little threat individually. Their nests, however, are bound to be heavily infested with soldier wasps. It is rumored that they produce a substance called Royal Jelly, which is of great healing power when properly prepared."},
    /* 20 */ {"Ogre", "Ugly, huge humanoids, these creatures skulk away from settled lands, living by raids and ambushes. They are brutish and cowardly, but their size lends them tremendous power."},
    /* 21 */ {"Aghar", T_DWARVES},
    /* 22 */ {"Dwarf", T_DWARVES},
    /* 23 */ {"Golem", NULL},
    /* 24 */ {"Hydra", NULL},
    /* 25 */ {"Lizard Man", "The marsh-dwelling lizard men have always been shunned by the other races, since they are vile and cruel, and indulge in unspeakable rites in their secret shrines."},
    /* 26 */ {"Slig", "Sligs are distantly related to hobgoblins, but are slightly larger and less intelligent. They hate any sign of weakness, and despise those who show mercy. Their encampments are usually studded with traps."},
    /* 27 */ {"Spectre", NULL},
    /* 28 */ {"Dwarves", T_DWARVES},
    /* 29 */ {"Lich", NULL},
    /* 30 */ {"Red Dragon", T_DRAGONS},
    /* 31 */ {"Black Dragon", T_DRAGONS},
    /* 32 */ {"Green Dragon", T_DRAGONS},
};

/* The game's labels: "   (1) Charm", "   (3) Fire Ball", "   (1) Protection from e"
 * (cut short), "       Turn Undead". A label matches a name when, without its
 * "(level)", spaces and case, it is the name or (5 letters or more) its start. */
static int same_name(const char *label, const char *name) {
    const char *p = label;
    while (*p == ' ') p++;
    if (*p == '(') { while (*p && *p != ')') p++; if (*p) p++; }
    int n = 0;
    for (;;) {
        while (*p == ' ') p++;
        while (*name == ' ') name++;
        if (!*p) return !*name || n >= 5;
        if (!*name || tolower((unsigned char)*p) != tolower((unsigned char)*name)) return 0;
        p++; name++; n++;
    }
}

/* ---------------------------------------------------------------- hooks */
static uint16_t rw(Machine *m, uint32_t lin) { return lin + 1 < MEM_SIZE ? (uint16_t)(m->mem[lin] | m->mem[lin + 1] << 8) : 0; }

void machine_lore_game_loaded(Machine *m, uint16_t load_seg) {
    uint32_t base = (uint32_t)load_seg << 4;
    m->lore_base = 0; m->lore_spell = -1; m->lore_site_us = -1e18; m->lore_open = 0;
    m->cpu.hook_lin[11] = m->cpu.hook_lin[12] = m->cpu.hook_lin[13] = 0;
    if (base + 0xB400 >= MEM_SIZE ||
        memcmp(m->mem + base + MENU_CHANGE, menu_change_sig, sizeof menu_change_sig) ||
        memcmp(m->mem + base + MENU_EXIT, menu_exit_sig, sizeof menu_exit_sig) ||
        memcmp(m->mem + base + SITE_WAIT, site_sig, sizeof site_sig)) {
        machine_logf(m, 0, "lore: GAME.EXE not as expected; no spell or monster descriptions\n");
        return;
    }
    m->lore_base = base;
    m->lore_ds = (uint32_t)(load_seg + 0x0FDD) << 4;
    m->cpu.hook_lin[11] = base + MENU_CHANGE;
    m->cpu.hook_lin[12] = base + MENU_EXIT;
    m->cpu.hook_lin[13] = base + SITE_WAIT;
    if (m->log_level >= 2) {   /* the game's own names of the monster kinds, for checking the table */
        for (int k = 0; k < 130; k++) {
            uint16_t off = rw(m, m->lore_ds + 0x0D84 + 2 * k);
            machine_logf(m, 2, "lore: name %d = \"%.24s\"\n", k, (const char *)m->mem + m->lore_ds + off);
        }
    }
    machine_logf(m, 0, "lore: hooks at the menus and the sites\n");
}

/* returns 1 when the hook was lore.c's, 2 for the site wait (which speed.c may also want), 0 otherwise */
int machine_lore_hook(Machine *m, CPU *c) {
    if (!m->lore_base) return 0;
    uint32_t lin = ((uint32_t)c->s[CS] << 4) + c->ip;
    if (lin == m->lore_base + SITE_WAIT) { m->lore_site_us = m->time_us; return 2; }
    if (lin == m->lore_base + MENU_EXIT) {
        if (m->lore_spell >= 0) machine_logf(m, 1, "lore: menu closed\n");
        m->lore_spell = -1;
        return 1;
    }
    if (lin != m->lore_base + MENU_CHANGE) return 0;
    uint32_t ss = (uint32_t)c->s[SS] << 4, ds = (uint32_t)c->s[DS] << 4;
    uint16_t bp = (uint16_t)c->r[EBP];
    int16_t cur = (int16_t)mem_rw(c, ss + (uint16_t)(bp - 0x12));
    if (cur == (int16_t)mem_rw(c, ss + (uint16_t)(bp - 0x14))) return 1;   /* the same row as before */
    m->lore_spell = -1;
    if (cur < 0 || cur > 20) return 1;
    uint16_t labels = mem_rw(c, ss + (uint16_t)(bp + 4));
    uint16_t str = mem_rw(c, ds + (uint16_t)(labels + 2 * cur));
    char label[40]; int n = 0;
    while (n < 39 && ds + (uint16_t)(str + n) < MEM_SIZE && m->mem[ds + (uint16_t)(str + n)]) { label[n] = (char)m->mem[ds + (uint16_t)(str + n)]; n++; }
    label[n] = 0;
    for (int i = 0; i < (int)(sizeof spells / sizeof spells[0]); i++)
        if (same_name(label, spells[i].name)) { m->lore_spell = i; break; }
    machine_logf(m, 1, "lore: menu row %d \"%s\"%s\n", cur, label, m->lore_spell >= 0 ? " (spell)" : "");
    if (m->lore_spell >= 0) m->lore_row_y = (int16_t)mem_rw(c, ds + MENU_RECTS + 10 * cur + 4);
    return 1;
}

/* ---------------------------------------------------------------- drawing */
#define COLS 37

/* word-wraps text into lines of at most COLS columns */
static int wrap(const char *t, const char *ln[], int ll[], int max) {
    int n = 0;
    while (*t && n < max) {
        while (*t == ' ') t++;
        int len = (int)strlen(t);
        if (len <= COLS) { ln[n] = t; ll[n++] = len; break; }
        int cut = COLS;
        while (cut > 0 && t[cut] != ' ') cut--;
        if (cut == 0) cut = COLS;
        ln[n] = t; ll[n++] = cut;
        t += cut;
    }
    return n;
}

static int monster_under_pointer(Machine *m) {
    uint32_t ds = m->lore_ds;
    int mx = (int16_t)rw(m, ds + MOUSE_X), my = (int16_t)rw(m, ds + MOUSE_Y);
    int best = -1, best_bottom = -0x7FFF;
    for (int i = 4; i < 16; i++) {
        uint32_t a = ds + ACTORS + 30 * i;
        int kind = m->mem[a], mode = m->mem[a + 1];
        if (kind < 5 || kind > 32 || mode == 6) continue;
        if (kind == 8 && mode == 1 && rw(m, ds + DETECT_INVIS) == 0) continue;   /* a hidden Aurak */
        int gx = (int16_t)rw(m, a + 0x0C), gy = (int16_t)rw(m, a + 0x10);
        uint32_t bank = (uint32_t)rw(m, ds + BANKS + 2 * (kind - 5)) << 4;
        if (!bank || bank + 8 >= MEM_SIZE) continue;
        int xo = (int16_t)rw(m, bank + 4), yo = (int16_t)rw(m, bank + 6);
        int left = gx + gy - (xo << 3), top = (gy >> 1) - (gx >> 1) + 0x7C - yo;
        if (mx < left || mx >= left + 32 || my < top || my >= top + yo) continue;
        if (top + yo > best_bottom) { best_bottom = top + yo; best = i; }
    }
    return best;
}

/* A right click (the buttons just pressed): 1 when it opened a text, and the
 * game is not to see it. */
int machine_lore_click(Machine *m, int pressed) {
    if (!m->lore_base) return 0;
    if (m->lore_open) {
        if (m->lore_open == 2 && (pressed & 1)) m->lore_page ^= 1;   /* a monster: left click turns the page */
        else if (pressed) m->lore_open = 0;
        return pressed != 0;
    }
    if (!(pressed & 2)) return 0;
    if (m->lore_spell >= 0 && m->lore_spells) {
        m->lore_open = 1; m->lore_open_idx = m->lore_spell; m->lore_open_y = m->lore_row_y;
        machine_logf(m, 1, "lore: spell %s\n", spells[m->lore_spell].name);
        return 1;
    }
    if (m->lore_monsters && m->time_us - m->lore_site_us <= SITE_ALIVE_US && !m->ii_active) {
        int a = monster_under_pointer(m);
        if (a < 0) return 0;
        m->lore_open = 2; m->lore_open_idx = m->mem[m->lore_ds + ACTORS + 30 * a];
        m->lore_actor = a; m->lore_page = 0;
        m->lore_open_y = (int16_t)rw(m, m->lore_ds + MOUSE_Y);
        machine_logf(m, 1, "lore: monster kind %d\n", m->lore_open_idx);
        return 1;
    }
    return 0;
}

/* a key while a text is open: 1 = the game is not to see it */
int machine_lore_key(Machine *m, int sc) {
    if (!m->lore_open) return 0;
    if (m->lore_open == 2 && (sc == 0x4B || sc == 0x4D || sc == 0x39 || sc == 0x1C)) m->lore_page ^= 1;   /* Left, Right, Space, Enter */
    else m->lore_open = 0;
    return 1;
}

static void lines_panel(Machine *m, uint32_t *px, int w, int h, const char *name, const char **ln, const int *ll, int n, int away_y) {
    int cols = (int)strlen(name);
    for (int i = 0; i < n; i++) if (ll[i] > cols) cols = ll[i];
    if (cols > COLS) cols = COLS;
    int W = cols * 8 + 20, H = 8 + 20 + (n ? 4 + n * 8 : 0);
    int X = (320 - W) / 2, Y = away_y < 100 ? 198 - H : 2;   /* in the half away from the spell row or monster */
    machine_panel_frame(px, w, h, X, Y, W, H);
    int len = (int)strlen(name);
    machine_panel_text(m, px, w, h, X + W / 2 - len * 4, Y + 10, name, len, COL_HEAD);
    for (int i = 0; i < n; i++) machine_panel_text(m, px, w, h, X + 10, Y + 22 + i * 8, ln[i], ll[i] > cols ? cols : ll[i], COL_INK);
}

/* the monster's own values, from the game's tables */
static int monster_stats(Machine *m, char buf[][40], int kind) {
    uint32_t r = m->lore_ds + KIND_RECS + 7 * (kind - 5);
    int dice = (int8_t)m->mem[r], bonus = (int8_t)m->mem[r + 1], dmg_n = (int8_t)m->mem[r + 2], dmg_b = (int8_t)m->mem[r + 3];
    int ac = (int8_t)m->mem[r + 4], flags = m->mem[r + 5], row = (int8_t)m->mem[r + 6];
    uint32_t act = m->lore_ds + ACTORS + 30 * m->lore_actor;
    int alive = m->mem[act] == kind && m->mem[act + 1] != 6;
    int hp = (int8_t)m->mem[act + 4];
    char hd[16];
    if (dice == 0) snprintf(hd, sizeof hd, "1d4 x d6");
    else if (bonus) snprintf(hd, sizeof hd, "%dd6%+d", dice, bonus);
    else snprintf(hd, sizeof hd, "%dd6", dice);
    int n = 0;
    if (alive) snprintf(buf[n++], 40, "Hit points   %d  (%s)", hp < 0 ? 0 : hp, hd);
    else snprintf(buf[n++], 40, "Hit points   -  (%s)", hd);
    snprintf(buf[n++], 40, "Armor class  %d", ac);
    int idx = row;   /* to hit armor class 0 */
    if (idx < 0) idx = 0;
    if (idx > 23) idx = 23;
    snprintf(buf[n++], 40, "THAC0        %d", (int8_t)m->mem[m->lore_ds + ATTACK_THR + idx] - 1);
    if (dmg_n > 1) snprintf(buf[n++], 40, "Damage       %d-%d", dmg_b, dmg_b + dmg_n - 1);
    else snprintf(buf[n++], 40, "Damage       %d", dmg_b);
    snprintf(buf[n++], 40, "Size         %s", flags & 2 ? "Large" : "Man-sized");
    snprintf(buf[n++], 40, "Evil         %s", flags & 1 ? "Yes" : "No");
    buf[n][0] = 0; n++;
    snprintf(buf[n++], 40, "L-click or </>: info  R-click: exit");
    return n;
}

void machine_lore_render(Machine *m, uint32_t *px, int w, int h) {
    if (!m->lore_open || w != 320 || h != 200) return;
    machine_font_load(m);
    const char *ln[16]; int ll[16], n;
    if (m->lore_open == 1) {
        n = wrap(spells[m->lore_open_idx].text, ln, ll, 16);
        lines_panel(m, px, w, h, spells[m->lore_open_idx].name, ln, ll, n, m->lore_open_y);
        return;
    }
    int kind = m->lore_open_idx;
    if (m->lore_page == 0) {
        static char buf[12][40];
        n = monster_stats(m, buf, kind);
        for (int i = 0; i < n; i++) { ln[i] = buf[i]; ll[i] = (int)strlen(buf[i]); }
    } else {
        const char *text = monsters[kind - 5].text;
        n = text ? wrap(text, ln, ll, 14) : 0;
        if (!text) { ln[n] = "The manual has no entry for it."; ll[n] = (int)strlen(ln[n]); n++; }
        ln[n] = ""; ll[n++] = 0;
        ln[n] = "L-click or </>: info  R-click: exit"; ll[n] = (int)strlen(ln[n]); n++;
    }
    lines_panel(m, px, w, h, monsters[kind - 5].name, ln, ll, n, m->lore_open_y);
}
