/* Shadow Sorcerer Enhanced - where a fireball bursts (ini [game] fireball).
 * GPL-3.0-or-later.
 *
 * Original behaviour (GAME.EXE, code offsets from its load segment; addresses
 * from NG's decompilation): casting Fire Ball launches a projectile (effect
 * kind 0Ch, effect table DS:9696h) from the caster towards the clicked point,
 * with a countdown of exactly the steps it needs to get there. Each turn
 * effect_tick_all BEA2h calls record_disturb_quads C2B2h(effect), which looks
 * for a monster within 8 pixels of the projectile; the first one it finds
 * makes the fireball burst at once (effect_step_kind C053h). A wall in the way
 * also makes it burst. This is the AD&D 2nd edition rule ("an early impact
 * results in an early detonation").
 *
 * fireball=target: record_disturb_quads returns at once for a fireball, so it
 * flies past monsters and bursts on the clicked point (or on a wall in the
 * way, which the game tests elsewhere). Its blast (radius 38 pixels, the
 * heroes too) and damage stay the game's own.
 *
 * Charm Person and Hold Person (effect kind 0Ah), Sleep (0Bh) and Web (0Dh)
 * fly a fixed 30 steps along the line from the caster through the clicked
 * cell (the launch, hero_window_point_draw 1136h, aims at the cell centre in
 * DS:A9CCh/A9CEh and calls effect_publish BDFAh at 12F4h) and take the first
 * monster they come near. In AD&D 2e the caster picks the creature (Charm,
 * Hold) or the point (Sleep, Web); nothing in the way is hit instead.
 *
 * spell_aim=target: at 12F4h the clicked point is kept for the effect slot
 * that effect_publish will fill (its first free one); record_disturb_quads
 * then returns at once for such a spell as long as it has not come within
 * 10 pixels of that point and is still heading for it, unless the monster
 * that stood on the clicked cell at the cast is in reach (so a monster that
 * walks towards the caster is still hit). From the point on it takes the
 * first monster as before; a click on the floor takes the first monster at
 * or behind that point. */
#include "machine.h"
#include <string.h>

#define DISTURB_OFF 0xC2B2
#define KIND_FIREBALL 0x0C
#define LAUNCH_CALL_OFF 0x12F4
#define EFFECTS 0x9696
#define EFFECT_COUNT 30
#define CURSOR_X 0xA9CC
#define CURSOR_Y 0xA9CE

/* call effect_publish / add sp,14h / mov bx,[bp-0Ah] / mov byte [bx+1],4 */
static const uint8_t launch_sig[] = {0xE8, 0x03, 0xAB, 0x83, 0xC4, 0x14, 0x8B, 0x5E, 0xF6, 0xC6, 0x47, 0x01, 0x04};

#define ACTORS 0x2968
#define ACTOR_SIZE 30

/* per effect slot: the spell, the clicked point and the monster on the
 * clicked cell at the cast (-1: none) */
static struct { uint8_t kind; int16_t x, y; int8_t target; } aim[EFFECT_COUNT];

static int aimed_kind(int k) { return k == 0x0A || k == 0x0B || k == 0x0D; }

/* push bp / mov bp,sp / sub sp,10h / mov bx,[bp+4] / cmp byte [bx],4 */
static const uint8_t disturb_sig[] = {0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x10, 0x8B, 0x5E, 0x04, 0x80, 0x3F, 0x04};

void machine_spells_game_loaded(Machine *m, uint16_t load_seg) {
    uint32_t base = (uint32_t)load_seg << 4;
    m->spell_disturb_lin = m->spell_launch_lin = 0;
    m->cpu.hook_lin[19] = m->cpu.hook_lin[20] = 0;
    memset(aim, 0, sizeof aim);
    machine_logf(m, 0, "spells: fireball %s, charm/hold/sleep/web %s\n",
                 m->fireball_target ? "bursts on the chosen point" : "original",
                 m->spell_aim ? "take the clicked target" : "original");
    if (!m->fireball_target && !m->spell_aim) return;
    if (base + DISTURB_OFF + 16 < MEM_SIZE && !memcmp(m->mem + base + DISTURB_OFF, disturb_sig, sizeof disturb_sig)) {
        m->spell_disturb_lin = m->cpu.hook_lin[19] = base + DISTURB_OFF;
        m->cpu.hook_any = 1;
    } else {
        machine_logf(m, 0, "spells: record_disturb_quads not found; spells as the original\n");
        return;
    }
    if (m->spell_aim) {
        if (!memcmp(m->mem + base + LAUNCH_CALL_OFF, launch_sig, sizeof launch_sig))
            m->spell_launch_lin = m->cpu.hook_lin[20] = base + LAUNCH_CALL_OFF;
        else
            machine_logf(m, 0, "spells: spell launch not found; charm/hold/sleep/web as the original\n");
    }
}

static int skip_disturb(CPU *c, uint32_t sp) {
    c->ip = mem_rw(c, sp);
    c->r[SP] = (c->r[SP] & 0xFFFF0000u) | (uint16_t)((uint16_t)c->r[SP] + 2);
    c->r[AX] &= 0xFFFF0000u;
    return 1;
}

int machine_spells_hook(Machine *m, CPU *c) {
    uint32_t lin = ((uint32_t)c->s[CS] << 4) + c->ip;
    if (!lin || (lin != m->spell_disturb_lin && lin != m->spell_launch_lin)) return 0;
    uint32_t sp = cpu_lin(c, c->s[SS], (uint16_t)c->r[SP]);
    uint32_t ds = (uint32_t)c->s[DS] << 4;
    const uint8_t *d = m->mem + ds;
    #define W(o) ((int16_t)(d[(o) & 0xFFFF] | d[((o) + 1) & 0xFFFF] << 8))
    if (lin == m->spell_launch_lin) {   /* effect_publish(kind, ...) is about to be called */
        int kind = (int16_t)mem_rw(c, sp);
        if (!aimed_kind(kind)) return 1;
        for (int i = 0; i < EFFECT_COUNT; i++)
            if (!W(EFFECTS + 16 * i)) {   /* the slot effect_publish takes */
                aim[i].kind = (uint8_t)kind; aim[i].x = W(CURSOR_X); aim[i].y = W(CURSOR_Y);
                aim[i].target = -1;
                int best = 1 << 30;
                for (int a = 4; a < 16; a++) {   /* a monster standing on the clicked cell */
                    uint32_t r = ACTORS + ACTOR_SIZE * a;
                    if (d[r] < 5 || d[r + 1] == 6) continue;
                    int mx = W(r + 0x0C), my = W(r + 0x10);
                    if (mx >> 4 != aim[i].x >> 4 || my >> 4 != aim[i].y >> 4) continue;
                    int dd = (mx - aim[i].x) * (mx - aim[i].x) + (my - aim[i].y) * (my - aim[i].y);
                    if (dd < best) { best = dd; aim[i].target = (int8_t)a; }
                }
                break;
            }
        return 1;
    }
    uint16_t eff = mem_rw(c, sp + 2);
    int kind = d[eff];
    if (kind == KIND_FIREBALL && m->fireball_target) { m->spell_passes++; return skip_disturb(c, sp); }
    if (!m->spell_aim || !aimed_kind(kind) || eff < EFFECTS || (eff - EFFECTS) % 16) return 1;
    int i = (eff - EFFECTS) / 16;
    if (i >= EFFECT_COUNT || aim[i].kind != kind) return 1;
    int ex = W(eff + 4), ey = W(eff + 6);
    if (aim[i].target >= 0) {   /* a monster was clicked: it is hit wherever it has walked to */
        uint32_t r = ACTORS + ACTOR_SIZE * aim[i].target;
        int mx = W(r + 0x0C), my = W(r + 0x10);
        if (d[r] < 5 || d[r + 1] == 6) aim[i].target = -1;   /* gone: as for a click on the floor */
        else if (mx > ex - 8 && mx < ex + 8 && my > ey - 8 && my < ey + 8) return 1;   /* in reach: the game takes it */
    }
    int tx = aim[i].x - ex, ty = aim[i].y - ey;
    if (tx * tx + ty * ty <= 100 || tx * W(eff + 10) + ty * W(eff + 12) <= 0) { aim[i].kind = 0; return 1; }   /* there: as the game */
    m->spell_passes++;
    return skip_disturb(c, sp);
    #undef W
}
