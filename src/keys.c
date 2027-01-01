/* Keyboard play and small fixes of the original controls.
 *
 * The original: SHADOW.COM takes the keypad and arrow keys (scan codes 47h-51h)
 * in its own INT 9 handler. They move the game's pointer 4 pixels per timer
 * tick (18 a second, no acceleration: some 4 seconds across the screen), and
 * only keypad minus and plus click (left and right). Enter and keypad 5 do
 * nothing, and without a keypad there is no click at all.
 *
 * keyboard=modern (ini [input]): the arrows and keypad move the pointer here,
 * slowly at first and faster while held; Enter and keypad 5 are the left
 * button, Backspace the right one (held = held, so dragging works). While the
 * game waits for typed text (a savegame name, the refugees' numbers) Enter and
 * Backspace stay keys. Keypad minus and plus still click as in the original.
 * The 'g' fix below comes with it. keyboard=original leaves all as in 1991.
 *
 * 'g' (give from the backpack) in GAME.EXE's main loop (6D50h) falls through
 * into 'h' (6D68h, the melee order): after the backpack closes the hero also
 * goes to attack. The block is rewritten with a jump to the end of the key
 * switch (6E83h) after the call.
 *
 * Options > About shows message 0 of the table at DS:0D42h ("Shadow Sorceror /
 * Version UK(B) 1.0"); a line with our version is added while it is open: the
 * text is written over the strings after it (not shown meanwhile) on entry of
 * message_box (4918h) and put back once it is drawn (498Ah). */
#include "ss.h"
#include "version.h"
#include <string.h>
#include <math.h>
#include <stdio.h>

void machine_keys_hx_game_loaded(Machine *m, uint16_t load_seg);
int machine_keys_mainloop(Machine *m, CPU *c);
static void g_key_follow(Machine *m);

#define G_KEY_OFF   0x6D50
#define MSGBOX_OFF  0x4918
#define MSGDRAWN_OFF 0x498A
#define DS_PARA     0x0FDD
#define MSG_TABLE   0x0D42
#define ABOUT_OFF   0x0316
#define ABOUT_SAVE  96

static const uint8_t g_key_sig[24] = {
    0x83, 0x3E, 0x60, 0x22, 0x02, 0x75, 0x11, 0xB8, 0x01, 0x00, 0x50, 0x2B,
    0xC0, 0x50, 0xFF, 0x36, 0x2E, 0xA9, 0xE8, 0xE6, 0xDC, 0x83, 0xC4, 0x06};
static const uint8_t g_key_new[24] = {
    0x83, 0x3E, 0x60, 0x22, 0x02,   /* cmp word [2260h],2  (tactical view) */
    0x75, 0x0E,                     /* jne 6D65h */
    0x6A, 0x01, 0x6A, 0x00,         /* push 1 / push 0 */
    0xFF, 0x36, 0x2E, 0xA9,         /* push word [A92Eh]  (the current hero) */
    0xE8, 0xE9, 0xDC,               /* call 4A4Bh  (the backpack window) */
    0x83, 0xC4, 0x06,               /* add sp,6 */
    0xE9, 0x1B, 0x01};              /* jmp 6E83h  (not into the melee order) */
static const uint8_t msgbox_sig[] = {0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x08, 0xB8, 0x00, 0x40};
static const char about_orig[] = "Shadow Sorceror\r\rVersion UK(B) 1.0";
static const char about_new[] = "Shadow Sorceror\r\rVersion UK(B) 1.0\r\rEnhanced " APP_VERSION;

static uint8_t about_saved[ABOUT_SAVE];

void machine_keys_game_loaded(Machine *m, uint16_t load_seg) {
    uint32_t base = (uint32_t)load_seg << 4;
    S.about_entry_lin = S.about_drawn_lin = 0;
    m->cpu.hook_lin[26] = m->cpu.hook_lin[27] = 0;
    S.about_active = 0;
    S.g_key_lin = 0; S.g_key_done = 0;
    if (base + G_KEY_OFF + sizeof g_key_sig < MEM_SIZE && !memcmp(m->mem + base + G_KEY_OFF, g_key_sig, sizeof g_key_sig)) S.g_key_lin = base + G_KEY_OFF;
    if (S.kbd_modern) {
        uint32_t at = base + G_KEY_OFF;
        S.g_key_done = S.g_key_lin != 0;
        if (at + sizeof g_key_sig < MEM_SIZE && !memcmp(m->mem + at, g_key_sig, sizeof g_key_sig)) {
            memcpy(m->mem + at, g_key_new, sizeof g_key_new);
            machine_logf(m, 0, "keys: 'g' no longer gives the melee order\n");
        } else machine_logf(m, 0, "keys: 'g' code not found; left as it is\n");
    }
    uint32_t ds = base + ((uint32_t)DS_PARA << 4);
    S.hx_open = 0;
    S.hx_ds = ds + 0x2C92 + 700 < MEM_SIZE ? ds : 0;
    machine_keys_hx_game_loaded(m, load_seg);
    if (base + MSGBOX_OFF + sizeof msgbox_sig < MEM_SIZE && !memcmp(m->mem + base + MSGBOX_OFF, msgbox_sig, sizeof msgbox_sig) &&
        ds + ABOUT_OFF + ABOUT_SAVE < MEM_SIZE && m->mem[ds + MSG_TABLE] == (ABOUT_OFF & 0xFF) && m->mem[ds + MSG_TABLE + 1] == (ABOUT_OFF >> 8) &&
        !memcmp(m->mem + ds + ABOUT_OFF, about_orig, sizeof about_orig)) {
        S.about_entry_lin = m->cpu.hook_lin[26] = base + MSGBOX_OFF;
        S.about_drawn_lin = m->cpu.hook_lin[27] = base + MSGDRAWN_OFF;
    } else machine_logf(m, 0, "keys: About text not found; version line left out\n");
}

/* The 'g' key follows keyboard= when that changes in the settings menu: put in
 * at a pass of GAME.EXE's main loop, so never while the code there has a
 * window open. */
static void g_key_follow(Machine *m) {
    if (!S.g_key_lin || S.g_key_done == S.kbd_modern) return;
    const uint8_t *from = S.kbd_modern ? g_key_sig : g_key_new, *to = S.kbd_modern ? g_key_new : g_key_sig;
    if (!memcmp(m->mem + S.g_key_lin, from, sizeof g_key_sig)) memcpy(m->mem + S.g_key_lin, to, sizeof g_key_sig);
    S.g_key_done = S.kbd_modern;
}
/* keyboard= changed: let go of what the keys hold */
void machine_keys_modern(Machine *m, int on) {
    if (S.kbd_modern == on) return;
    S.kbd_modern = on;
    S.kbm_keys = S.kbm_buttons = 0;
    memset(S.kbm_click, 0, sizeof S.kbm_click);
    machine_mouse_buttons(m, S.host_buttons);
}

int machine_keys_hook(Machine *m, CPU *c) {
    if (machine_keys_mainloop(m, c)) return 1;
    uint32_t lin = ((uint32_t)c->s[CS] << 4) + c->ip;
    if (!lin || (lin != S.about_entry_lin && lin != S.about_drawn_lin)) return 0;
    uint32_t ds = (uint32_t)c->s[DS] << 4;
    if (lin == S.about_entry_lin) {
        uint32_t sp = cpu_lin(c, c->s[SS], (uint16_t)c->r[SP]);
        int id = mem_rw(c, sp + 4);
        if (id == 0 && !S.about_active && !memcmp(m->mem + ds + ABOUT_OFF, about_orig, sizeof about_orig)) {
            memcpy(about_saved, m->mem + ds + ABOUT_OFF, ABOUT_SAVE);
            memcpy(m->mem + ds + ABOUT_OFF, about_new, sizeof about_new);
            S.about_active = 1;
        }
        return 1;
    }
    if (S.about_active) {   /* drawn: the strings after it back */
        memcpy(m->mem + ds + ABOUT_OFF, about_saved, ABOUT_SAVE);
        S.about_active = 0;
    }
    return 1;
}

/* ------------------------------------------------- the pointer by keyboard */
enum { KD_UP = 1, KD_DOWN = 2, KD_LEFT = 4, KD_RIGHT = 8 };

static int dir_of(int sc) {
    switch (sc) {
    case 0x48: return KD_UP;
    case 0x50: return KD_DOWN;
    case 0x4B: return KD_LEFT;
    case 0x4D: return KD_RIGHT;
    case 0x47: return KD_UP | KD_LEFT;
    case 0x49: return KD_UP | KD_RIGHT;
    case 0x4F: return KD_DOWN | KD_LEFT;
    case 0x51: return KD_DOWN | KD_RIGHT;
    default: return 0;
    }
}

static void step(Machine *m, double dx, double dy) {
    double x = m->mouse_gfx + dx, y = m->mouse_gfy + dy;
    if (x < 0) x = 0; if (x > 319.5) x = 319.5;
    if (y < 0) y = 0; if (y > 199.5) y = 199.5;
    machine_mouse_abs(m, x / 320.0, y / 200.0);
    S.kbm_moved = 1;
}

/* 1 = the key was taken for the pointer */
int machine_keys_key(Machine *m, int sc, int ext, int down) {
    if (S.hx_open && down && sc != 0x2A && sc != 0x36) { S.hx_open = 0; S.hx_swallow_key = sc; return 1; }   /* any key closes the terrain panel */
    if (!down && S.hx_swallow_key == sc) { S.hx_swallow_key = 0; return 1; }
    if (!S.kbd_modern) return 0;
    int d = dir_of(sc);
    if (d) {
        int bit = 1 << ((sc - 0x47) + (ext ? 11 : 0));
        if (down) {
            if (!(S.kbm_keys & bit)) {
                if (!S.kbm_keys) S.kbm_held_s = 0;
                S.kbm_keys |= bit;
                step(m, (d & KD_RIGHT ? 1 : 0) - (d & KD_LEFT ? 1 : 0), (d & KD_DOWN ? 1 : 0) - (d & KD_UP ? 1 : 0));
            }
        } else S.kbm_keys &= ~bit;
        return 1;
    }
    /* the buttons: keypad 5 always; Enter and Backspace unless the game waits for typed text */
    int btn = 0, slot = -1;
    if (sc == 0x4C && !ext) { btn = 1; slot = 0; }
    else if (sc == 0x1C) { btn = 1; slot = ext ? 2 : 1; }
    else if (sc == 0x0E && !ext) { btn = 2; slot = 3; }
    if (!btn) return 0;
    if (down) {
        if (S.kbm_click[slot]) return 1;   /* the BIOS-style repeat of a held key */
        int typing = m->time_us - m->kb_wait_us < 150000.0;
        if (btn && sc != 0x4C && typing) return 0;
        S.kbm_click[slot] = btn;
    } else {
        if (!S.kbm_click[slot]) return 0;
        S.kbm_click[slot] = 0;
    }
    int b = 0;
    for (int i = 0; i < 4; i++) b |= S.kbm_click[i];
    S.kbm_buttons = b;
    machine_mouse_buttons(m, S.host_buttons);
    return 1;
}

/* every frame: dt in real seconds; 1 = the pointer moved */
int machine_keys_tick(Machine *m, double dt) {
    if (!S.kbd_modern || !S.kbm_keys) return 0;
    int d = 0;
    for (int i = 0; i < 22; i++) if (S.kbm_keys & (1 << i)) d |= dir_of(0x47 + (i % 11));
    S.kbm_held_s += dt;
    /* 50 pixels a second for precise aim, after 0.2 s rising to 400 in 0.6 s */
    double t = S.kbm_held_s - 0.2, v = 50;
    if (t > 0) v += 350 * (t > 0.6 ? 1.0 : t / 0.6);
    double dx = (d & KD_RIGHT ? 1 : 0) - (d & KD_LEFT ? 1 : 0), dy = (d & KD_DOWN ? 1 : 0) - (d & KD_UP ? 1 : 0);
    if (dx && dy) { dx *= 0.7071; dy *= 0.7071; }
    if (!dx && !dy) return 0;
    step(m, dx * v * dt, dy * v * dt);
    return 1;
}

/* ------------------------------------------------- terrain on the overland map
 * terrain_info=hover (default): while the pointer is on a hex of the overland
 * map, a small panel at the top right, under the time bar, tells what lies
 * there and the time the party needs to get there by the game's own rule
 * (party_step_target 738Eh: straight steps, each costing leave[from] +
 * enter[to] minutes from the tables at DS:11BEh and DS:1238h). It only shows
 * while GAME.EXE's main loop runs (hook at 6CE2h, slot 28), so not over its
 * menus and windows. Shift + left click or the middle button (hover and click)
 * opens the same text as a window in the middle. On the time bar the hover
 * panel gives the day and the hour (DS:2284h/2286h/2288h) instead; the game waits until a click
 * or key. Shift + left click is otherwise a plain left click (travel): the game
 * never reads Shift. A plain right click stays the game's own scouting.
 * Data: hex tiles DS:2C92h (20 x 35, bit 80h = revealed, 3Fh = terrain), the
 * party at DS:2B4Ah/2B4Ch, the view phase DS:2260h (1 = overland). */
#define PHASE       0x2260
#define PARTY_X     0x2B4A
#define PARTY_Y     0x2B4C
#define TILES       0x2C92
#define COST_LEAVE  0x11BE
#define COST_ENTER  0x1238
#define MAINLOOP_OFF 0x6CE2
#define DAY         0x2284   /* the game clock (clock_advance 5E1Ah) */
#define HOUR        0x2286
#define MINUTE      0x2288
static const uint8_t mainloop_sig[] = {0xC6, 0x06, 0x60, 0x96, 0x00, 0xE8};

static int rw(Machine *m, uint32_t a) { return (int16_t)(m->mem[a] | m->mem[a + 1] << 8); }

static const char *terrain_name(int t) {
    switch (t) {
    case 0x01: return "Open grassland";
    case 0x02: return "Rough ground";
    case 0x03: return "Marsh";
    case 0x04: return "Forest";
    case 0x05: return "Hills";
    case 0x06: return "Lake";
    case 0x07: case 0x09: return "Mountains";
    case 0x08: return "High mountains";
    case 0x16: return "River";
    case 0x23: return "Snowfield";
    }
    if ((t >= 0x0A && t <= 0x15) || (t >= 0x17 && t <= 0x1C)) return "Road";
    if (t >= 0x1D && t <= 0x22) return "River";
    if (t >= 0x24) return "A place of note";
    return "Nothing";
}

static void game_pointer(Machine *m, int *x, int *y) {
    uint32_t sg = (uint32_t)(m->mem[0xF8 * 4 + 2] | m->mem[0xF8 * 4 + 3] << 8) << 4;
    *x = rw(m, sg + 0x37A); *y = rw(m, sg + 0x37C);
}

/* the text for the hex under the pointer; 0 = not on a hex */
static int hx_text(Machine *m, char *title, int tsz, char line[][40], int *n, int full) {
    uint32_t ds = S.hx_ds;
    int mx, my;
    game_pointer(m, &mx, &my);
    if (my <= 8) return 0;
    int px = rw(m, ds + PARTY_X), py = rw(m, ds + PARTY_Y);
    /* the game's own hex under the pointer (world_map_click_view 8659h) */
    int row = py - 6;
    if (row < 0) row = 0;
    if (row > 19) row = 19;
    row += (my - 8) / 12;
    int col = mx;
    if (!(row & 1)) col -= 8;
    if (col < 0 || row < 0 || row >= 35) return 0;
    col >>= 4;
    if (col >= 20) return 0;
    int tile = m->mem[ds + TILES + col + 20 * row];
    *n = 0;
    if (!(tile & 0x80)) {
        if (!full) return 0;   /* hover: nothing on an unexplored hex (Vincent) */
        snprintf(title, tsz, "Unexplored");
        if (full) snprintf(line[(*n)++], 40, "Nobody knows yet what lies here.");
        return 1;
    }
    int t = tile & 0x3F;
    snprintf(title, tsz, "%s", terrain_name(t));
    if (col == px && row == py) { snprintf(line[(*n)++], 40, full ? "Your party is here." : "Your party"); return 1; }
    if (t == 6 || t == 8) { snprintf(line[(*n)++], 40, full ? "The party cannot go there." : "Impassable"); return 1; }
    int x = px, y = py, minutes = 0, blocked = 0;
    for (int guard = 0; guard < 80 && (x != col || y != row); guard++) {
        int dx = x > col ? x - col : col - x, dy = y > row ? y - row : row - y;
        int nx = x, ny = y;
        if (dx) {
            if (col > x) { if (!(y & 1) || !dy) nx = x + 1; }
            else if ((y & 1) || !dy) nx = x - 1;
        }
        if (dy) ny = row > y ? y + 1 : y - 1;
        if (nx == x && ny == y) break;
        int from = m->mem[ds + TILES + x + 20 * y] & 0x3F, to = m->mem[ds + TILES + nx + 20 * ny] & 0x3F;
        if (to == 6 || to == 8) blocked = 1;
        minutes += rw(m, ds + COST_LEAVE + 2 * from) + rw(m, ds + COST_ENTER + 2 * to);
        x = nx; y = ny;
    }
    const char *lead = full ? "Travel time: " : "Travel: ";
    if (blocked) snprintf(line[(*n)++], 40, full ? "The straight way there is blocked." : "Way blocked");
    else if (minutes >= 60) snprintf(line[(*n)++], 40, "%s%d h %02d min", lead, minutes / 60, minutes % 60);
    else snprintf(line[(*n)++], 40, "%s%d min", lead, minutes);
    return 1;
}

static int on_map(Machine *m) {
    return S.hx_on && S.hx_ds && !S.journal && !S.lore_open && m->mem[S.hx_ds + PHASE] == 1;
}

/* GAME.EXE's main loop came by (slot 28) */
int machine_keys_mainloop(Machine *m, CPU *c) {
    uint32_t lin = ((uint32_t)c->s[CS] << 4) + c->ip;
    if (!lin || lin != S.hx_loop_lin) return 0;
    S.hx_loop_us = m->time_us;
    g_key_follow(m);
    return 1;
}

void machine_keys_hx_game_loaded(Machine *m, uint16_t load_seg) {
    uint32_t at = ((uint32_t)load_seg << 4) + MAINLOOP_OFF;
    S.hx_loop_lin = m->cpu.hook_lin[28] = 0;
    S.hx_loop_us = -1e9;
    /* always: Extras can switch Hex info / Time info on later (they were off at the start) */
    if (at + sizeof mainloop_sig < MEM_SIZE && !memcmp(m->mem + at, mainloop_sig, sizeof mainloop_sig)) {
        S.hx_loop_lin = m->cpu.hook_lin[28] = at;
    } else machine_logf(m, 0, "keys: main loop not found; hex and time info on hover off\n");
}

/* the buttons the game is to see (before the journal's filter) */
int machine_keys_buttons(Machine *m, int buttons) {
    int pressed = buttons & ~S.hx_prev;
    S.hx_prev = buttons;
    if (S.hx_open) {
        if (pressed) { S.hx_open = 0; S.hx_swallow |= pressed; }
    } else if (on_map(m) && ((pressed & 4) || ((pressed & 1) && S.host_shift))) {
        if (hx_text(m, S.hx_title, sizeof S.hx_title, S.hx_line, &S.hx_n, 1)) {
            int mx; game_pointer(m, &mx, &S.hx_y);
            S.hx_open = 1;
            S.hx_swallow |= pressed & 5;
            machine_logf(m, 1, "terrain: %s / %s\n", S.hx_title, S.hx_n ? S.hx_line[0] : "");
        }
    }
    S.hx_swallow &= buttons;
    return buttons & ~S.hx_swallow;
}

void machine_keys_render(Machine *m, uint32_t *px, int w, int h) {
    if (w != 320 || h != 200) return;
    if (S.hx_open) {
        machine_font_load(m);
        int cols = (int)strlen(S.hx_title);
        for (int i = 0; i < S.hx_n; i++) if ((int)strlen(S.hx_line[i]) > cols) cols = (int)strlen(S.hx_line[i]);
        if (cols > 36) cols = 36;
        int W = cols * 8 + 20, H = 8 + 20 + 4 + S.hx_n * 8;
        int X = (320 - W) / 2, Y = S.hx_y < 104 ? 196 - H : 12;   /* in the half away from the hex */
        machine_panel_frame(px, w, h, X, Y, W, H);
        int len = (int)strlen(S.hx_title);
        machine_panel_text(m, px, w, h, X + W / 2 - len * 4, Y + 10, S.hx_title, len, COL_HEAD);
        for (int i = 0; i < S.hx_n; i++) {
            int l = (int)strlen(S.hx_line[i]);
            machine_panel_text(m, px, w, h, X + 10, Y + 22 + i * 8, S.hx_line[i], l > cols ? cols : l, COL_INK);
        }
        return;
    }
    /* hover: bottom right (or top right, under the time bar) */
    if (!on_map(m) || m->time_us - S.hx_loop_us > 300000.0) return;
    char title[40], line[2][40]; int n;
    int mx0, my0; game_pointer(m, &mx0, &my0);
    int clock = my0 <= 8 && mx0 >= 224;   /* on the time bar (224-319, 4 px an hour): the day and the hour */
    if (clock ? !S.hx_clock : S.hx_on < 2) return;   /* Time info / Hex info, each on its own */
    if (clock) {
        int day = rw(m, S.hx_ds + DAY), hour = rw(m, S.hx_ds + HOUR), min = rw(m, S.hx_ds + MINUTE);
        snprintf(title, sizeof title, "Day %d", day + 1);
        snprintf(line[0], sizeof line[0], hour >= 20 || hour <= 3 ? "%02d:%02d, night" : "%02d:%02d", hour, min);
        n = 1;
    } else if (!hx_text(m, title, sizeof title, line, &n, 0)) return;
    machine_font_load(m);
    /* a fixed size, room for the longest text ("Travel: 12 h 30 min"), so the panel
     * does not change size from hex to hex */
    enum { COLS = 19 };
    int W = COLS * 8 + 12, H = 8 + 12 + 8 + 4;
    int X = 318 - W, Y = S.hx_top ? 10 : 198 - H;
    int mx, my; game_pointer(m, &mx, &my);
    if (!clock && mx >= X - 8 && my >= Y - 8 && my < Y + H + 8) X = 2;   /* the pointer is there: the other corner */
    machine_panel_frame(px, w, h, X, Y, W, H);
    int len = (int)strlen(title); if (len > COLS) len = COLS;
    for (int i = 0; i < n; i++) if ((int)strlen(line[i]) > COLS) line[i][COLS] = 0;
    machine_panel_text(m, px, w, h, X + W / 2 - len * 4, Y + (n ? 8 : 12), title, len, COL_HEAD);   /* title alone: in the middle */
    for (int i = 0; i < n; i++) {
        int l = (int)strlen(line[i]);
        machine_panel_text(m, px, w, h, X + W / 2 - l * 4, Y + 17 + i * 8, line[i], l, COL_INK);
    }
}
