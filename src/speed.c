/* Shadow Sorcerer Enhanced - movement speed (ini [game] move_speed).
 * GPL-3.0-or-later.
 *
 * GAME.EXE paces its main loop on a counter that SHADOW.COM raises on each
 * display frame (DS:A8A4h). In a site (dungeon, town, battlefield) a game turn
 * waits until the counter reaches DS:2266h (3 at start; F9/F10 of the original
 * game lower/raise it). Everything that moves in a site (heroes, monsters,
 * missiles, spells) takes one step per turn. The overland map is not paced this
 * way (its party moves by the game clock), so it is left alone.
 *
 * move_speed scales that wait: at 150% a turn waits for 2/3 of the frames. The
 * frames are counted in hundredths, so a fractional wait (e.g. 2.4 frames)
 * alternates between 2 and 3 and keeps the average right. Music, sound effects,
 * text windows and the pointer keep their own timing. */
#include "ss.h"
#include <string.h>

#define SITE_WAIT_OFF 0x6A9E   /* mov ax,[A8A4] / cmp [2266],ax / jbe */
#define COUNTER  0xA8A4
#define TURN_FRAMES 0x2266

#define MAP_LOOP_OFF 0x68E6
static const uint8_t map_sig[] = {0x83, 0x3E, 0x14, 0x9E, 0x20, 0x75};
static const uint8_t site_sig[] = {0xA1, 0xA4, 0xA8, 0x39, 0x06, 0x66, 0x22, 0x76};

void machine_speed_game_loaded(Machine *m, uint16_t load_seg) {
    uint32_t base = (uint32_t)load_seg << 4;
    S.spd_lin = 0;
    m->cpu.hook_lin[10] = 0;
    S.spd_acc = 0;
    S.map_lin = 0; m->cpu.hook_lin[16] = 0; S.map_next_us = 0;
    /* always hooked: both can change at any time in the settings menu */
    if (base + MAP_LOOP_OFF + 6 < MEM_SIZE && !memcmp(m->mem + base + MAP_LOOP_OFF, map_sig, sizeof map_sig)) {
        S.map_lin = m->cpu.hook_lin[16] = base + MAP_LOOP_OFF;
        machine_logf(m, 0, "speed: map_speed %d%%\n", S.map_speed);
    } else machine_logf(m, 0, "speed: GAME.EXE's map loop not found; map_speed not used\n");
    if (base + SITE_WAIT_OFF + 8 >= MEM_SIZE || memcmp(m->mem + base + SITE_WAIT_OFF, site_sig, sizeof site_sig)) {
        machine_logf(m, 0, "speed: GAME.EXE's turn timing not found; move_speed not used\n");
        return;
    }
    S.spd_lin = m->cpu.hook_lin[10] = base + SITE_WAIT_OFF;
    machine_logf(m, 0, "speed: move_speed %d%%\n", S.move_speed);
}

/* map_speed: the overland map's loop (one pass per display frame, 70 a
 * second: the clock moves a minute every 6 passes while the party stands, the
 * other parties move with the clock) is held back at its start (68E6h: cmp
 * word [9E14h],20h, the original's own wait for slow EGA machines) so that
 * passes come at most 70 * map_speed / 100 times a second, as on a slower PC.
 * The CPU idles there (interrupts, the pointer and the music go on). A
 * journey's hops are computed within one pass, so they keep their speed; only
 * the pause after each hop grows. */

static int map_hook(Machine *m, CPU *c) {
    if (S.map_speed >= 100) return 1;
    double period = 1e6 / 70.0 * 100.0 / S.map_speed;
    if (m->time_us < S.map_next_us) {   /* too early: idle until then */
        m->idle_until = S.map_next_us;
        c->halted = 1;
        return 1;
    }
    S.map_next_us += period;
    if (S.map_next_us < m->time_us) S.map_next_us = m->time_us + period;   /* after a long stop: no catching up */
    return 1;
}

int machine_speed_hook(Machine *m, CPU *c) {
    uint32_t lin = ((uint32_t)c->s[CS] << 4) + c->ip;
    if (S.map_lin && lin == S.map_lin) return map_hook(m, c);
    if (!S.spd_lin || lin != S.spd_lin) return 0;
    if (S.move_speed == 100) { S.spd_acc = 0; return 1; }
    uint32_t ds = (uint32_t)c->s[DS] << 4;
    int frames = m->mem[ds + TURN_FRAMES] | m->mem[ds + TURN_FRAMES + 1] << 8;
    if (frames == 0 || frames > 100) return 1;          /* F9 down to 0: no wait at all */
    int count = m->mem[ds + COUNTER] | m->mem[ds + COUNTER + 1] << 8;
    /* take the frames counted so far; let the turn start once enough are in */
    S.spd_acc += count * 100;
    int need = (frames * 10000 + S.move_speed / 2) / S.move_speed;
    int go = S.spd_acc >= need;
    if (go) {
        S.spd_acc -= need;
        if (S.spd_acc > 99) S.spd_acc = 99;   /* after a slow turn no catching up, as the original */
    }
    count = go ? 0x7FFF : 0;
    m->mem[ds + COUNTER] = (uint8_t)count; m->mem[ds + COUNTER + 1] = (uint8_t)(count >> 8);
    return 1;
}

/* ------------------------------------------------- the NUM LOCK notice
 * Right after the title GAME.EXE shows a message box "Ensure NUM LOCK key is
 * on" (0x67FE: push 2 / push 0Dh / call message_box 4918h / add sp,4) and
 * waits for it to be dismissed. The emulated BIOS starts with NUM LOCK on, so
 * the call is replaced by three NOPs; the add sp,4 after it still removes the
 * two arguments. Only done when the bytes are exactly as expected. */
#define NUMLOCK_MSG_OFF 0x67FE
static const uint8_t numlock_sig[] = {0xB8, 0x02, 0x00, 0x50, 0xB8, 0x0D, 0x00, 0x50,
                                      0xE8, 0x0F, 0xE1, 0x83, 0xC4, 0x04};

void machine_numlock_game_loaded(Machine *m, uint16_t load_seg) {
    uint32_t at = ((uint32_t)load_seg << 4) + NUMLOCK_MSG_OFF;
    if (at + sizeof numlock_sig >= MEM_SIZE || memcmp(m->mem + at, numlock_sig, sizeof numlock_sig)) {
        machine_logf(m, 0, "numlock: notice not found; left as it is\n");
        return;
    }
    memset(m->mem + at + 8, 0x90, 3);
    machine_logf(m, 0, "numlock: notice skipped\n");
}
