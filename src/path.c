/* Shadow Sorcerer Enhanced - pathfinding in a site (ini [game] pathfinding).
 * GPL-3.0-or-later.
 *
 * A site (dungeon, town, battlefield) is a grid of 10 x 10 cells of 16 pixels.
 * Actors (16 records of 30 bytes at DS:2968h; 0-3 are the heroes) stand on
 * pixel positions; a cell is a wall when the game's tile flags (DS:10EAh,
 * indexed by the cell's word in the grid at DS:A1C0h) say 1, as its own
 * collision test (tile_property 2E98h) reads them.
 *
 * Original behaviour (GAME.EXE, code offsets from its load segment; addresses
 * from NG's decompilation):
 *   record_head_for 3B42h(actor, goal_x, goal_y): a hero sent somewhere with a
 *     click (and a hero following the leader) takes one of 8 directions
 *     straight at the goal, each turn. It searches no route: against a wall it
 *     slides along it as far as it goes and then stands still.
 *   path_find A7AFh(anchor cell x, y, actor cell x, y): a monster that bumps
 *     into something gets a direction from a breadth-first search over the
 *     cells. That search blocks cells by "value >= 20h", which is not the
 *     game's wall test (cell value 4 is a wall it walks into; values 25h, 2Dh,
 *     35h are open floor it avoids), lets monsters cut wall corners where they
 *     then stick, cannot return direction 0 (north) at its first find, and
 *     returns -1 (no direction: the monster freezes) when nothing is found.
 *
 * pathfinding=smart:
 *   A: at the entry of 3B42h, for heroes only, the goal arguments on the stack
 *      are replaced by a waypoint: the farthest cell centre on the shortest
 *      cell route (8 directions, no cutting of wall corners) that the hero can
 *      reach by the game's own way of walking (other heroes and monsters
 *      that stand still count as obstacles, actors on the move do not). Where the straight walk to the
 *      goal is free, nothing changes. The hero still stops at the clicked
 *      cell, which the game keeps in the actor record (pixel_x/pixel_y).
 *   B: A7AFh is answered here: the same search with the game's wall test, no
 *      corner cutting, actors in the way avoided where possible, and a random
 *      free direction instead of -1 when the target cannot be reached.
 * pathfinding=heroes does only A; pathfinding=original leaves both alone. */
#include "ss.h"
#include <string.h>
#include <stdlib.h>

#define HEAD_FOR_OFF 0x3B42
#define PATH_FIND_OFF 0xA7AF
#define ACTORS 0x2968
#define ACTOR_SIZE 30
#define GRID 0xA1C0
#define TILE_FLAGS 0x10EA

/* entry bytes, checked before hooking: push bp / mov bp,sp / sub sp,8 / push si /
 * mov bx,[bp+4] / mov byte [bx+1],1 (actor->mode = 1), and push bp / mov bp,sp /
 * sub sp,0Ah / push si / mov word [A16Ch],1 (the queue's write index) */
static const uint8_t head_sig[] = {0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x08, 0x56, 0x8B, 0x5E, 0x04, 0xC6, 0x47, 0x01, 0x01};
static const uint8_t find_sig[] = {0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x0A, 0x56, 0xC7, 0x06, 0x6C, 0xA1, 0x01, 0x00};

static const int ddx[8] = {0, 1, 1, 1, 0, -1, -1, -1};
static const int ddy[8] = {-1, -1, 0, 1, 1, 1, 0, -1};

static uint32_t ds_base;
static uint8_t *mem;

static int rw(uint32_t off) { off &= 0xFFFF; return mem[ds_base + off] | mem[ds_base + ((off + 1) & 0xFFFF)] << 8; }
static int sw(uint32_t off) { return (int16_t)rw(off); }

/* the game's own test (tile_property 2E98h) for a pixel point */
static int wall_at(int x, int y) {
    if (x < 0 || y < 0) return 0;
    unsigned cell = (unsigned)((y >> 4) * 10 + (x >> 4)) & 0xFFFF;
    unsigned v = (unsigned)rw(GRID + 2 * cell);
    return (int8_t)mem[ds_base + ((TILE_FLAGS + v) & 0xFFFF)] == 1;
}
static int wall_cell(int i) { return wall_at((i % 10) * 16 + 8, (i / 10) * 16 + 8); }

/* may one step from cell (cx,cy) in direction d: the cell must be free, and a
 * diagonal step may not cut the corner of a wall (cw: the walls alone; an actor
 * on a corner does not count, a walker slides past it as in the original) */
static uint8_t cw[100];
static int step_ok(const uint8_t *blocked, int cx, int cy, int d) {
    int nx = cx + ddx[d], ny = cy + ddy[d];
    if (nx < 0 || nx > 9 || ny < 0 || ny > 9 || blocked[ny * 10 + nx]) return 0;
    if (ddx[d] && ddy[d] && (cw[cy * 10 + nx] || cw[ny * 10 + cx])) return 0;
    return 1;
}

/* breadth-first distances from cell `from` (255 = not reached) */
static void bfs(const uint8_t *blocked, int from, uint8_t *dist) {
    int q[100], r = 0, w = 0;
    memset(dist, 255, 100);
    dist[from] = 0; q[w++] = from;
    while (r < w) {
        int c = q[r++], cx = c % 10, cy = c / 10;
        for (int d = 0; d < 8; d++) {
            if (!step_ok(blocked, cx, cy, d)) continue;
            int n = (cy + ddy[d]) * 10 + cx + ddx[d];
            if (dist[n] != 255) continue;
            dist[n] = dist[c] + 1; q[w++] = n;
        }
    }
}

/* the other actors that stand still (their boxes are solid: rect_separate
 * 3039h stops a walker whose box of 15 pixels would overlap one). Actors on
 * the move are left out: heroes walking together (a group move, following the
 * leader) would otherwise keep stepping aside for each other. A hero stands
 * still when it has no walking order (motion 0), another actor when its
 * velocity is 0 or it idles or waits (mode 0 or 2). */
static int nact, actx[16], acty[16];
static void other_actors(int self, int gx, int gy) {
    nact = 0;
    for (int i = 0; i < 16; i++) {
        uint32_t a = ACTORS + i * ACTOR_SIZE;
        if (i == self || !mem[ds_base + a]) continue;
        if (i < 4 ? mem[ds_base + a + 0x16] != 0
                  : (sw(a + 0x0A) | sw(a + 0x0E)) != 0 && mem[ds_base + a + 1] != 0 && mem[ds_base + a + 1] != 2) continue;
        int ax = sw(a + 0x0C), ay = sw(a + 0x10);
        if (abs(ax - gx) < 15 && abs(ay - gy) < 15) continue;   /* the actor the hero is going for (a melee target, the leader) */
        actx[nact] = ax; acty[nact] = ay; nact++;
    }
}
/* the cells a standing actor makes impassable: every cell whose centre a hero
 * could not stand on without its box overlapping the actor's (an actor off
 * its cell centre takes up to four cells) */
static int actor_cell_mask(uint8_t *blocked, int keep1, int keep2) {
    int n = 0;
    for (int i = 0; i < nact; i++)
        for (int c = 0; c < 100; c++) {
            int cx = (c % 10) * 16 + 8, cy = (c / 10) * 16 + 8;
            if (abs(cx - actx[i]) >= 15 || abs(cy - acty[i]) >= 15) continue;
            if (c != keep1 && c != keep2 && !blocked[c]) { blocked[c] = 1; n++; }
        }
    return n;
}

/* does the game's way of walking (2 pixels a turn on each axis that differs,
 * its probes 7 pixels out) get from (x,y) to (tx,ty) without touching a wall
 * (and, with `actors`, without running into another actor's box) */
static int walk_clear(int x, int y, int tx, int ty, int actors) {
    uint16_t skip = 0;   /* actors already touching at the start do not count */
    if (actors) for (int i = 0; i < nact; i++) if (abs(x - actx[i]) < 15 && abs(y - acty[i]) < 15) skip |= 1u << i;
    for (int n = 0; n < 256 && (x != tx || y != ty); n++) {
        int sx = tx > x ? 2 : tx < x ? -2 : 0, sy = ty > y ? 2 : ty < y ? -2 : 0;
        if (sx > 0 && x + sx > tx) sx = tx - x; else if (sx < 0 && x + sx < tx) sx = tx - x;
        if (sy > 0 && y + sy > ty) sy = ty - y; else if (sy < 0 && y + sy < ty) sy = ty - y;
        x += sx; y += sy;
        if (wall_at(x - 7, y - 7) || wall_at(x + 7, y - 7) || wall_at(x - 7, y + 7) || wall_at(x + 7, y + 7)) return 0;
        if (actors)
            for (int i = 0; i < nact; i++)
                if (!(skip >> i & 1) && abs(x - actx[i]) < 15 && abs(y - acty[i]) < 15) return 0;
    }
    return 1;
}

/* A: the hero's next waypoint; 0 = leave the goal as it is. First with the
 * other actors as obstacles (a hero standing in a doorway), then, if that finds
 * no way, with the walls alone (the others may move on). */
static int route(int x, int y, int gx, int gy, int tcx, int tcy, int actors, int *wx, int *wy) {
    int acx = x >> 4, acy = y >> 4, from = acy * 10 + acx, to = tcy * 10 + tcx;
    uint8_t blocked[100], dist[100];
    for (int i = 0; i < 100; i++) cw[i] = blocked[i] = wall_cell(i);
    if (blocked[to]) return 0;                          /* clicked on a wall: as the original */
    blocked[from] = 0;
    if (actors && !actor_cell_mask(blocked, from, to)) return 0;   /* nobody in the way: the walls-only pass decides */
    if (actors) memcpy(cw, blocked, 100);   /* a hero's box does not pass diagonally beside a standing actor either */
    bfs(blocked, to, dist);
    if (dist[from] == 255) return 0;                    /* no way there */
    /* the route, cell by cell, from the hero to the goal */
    int path[100], n = 0, c = from;
    path[n++] = c;
    while (dist[c] && n < 100) {
        int best = -1, bestd = 0, cx = c % 10, cy = c / 10;
        for (int d = 0; d < 8; d++) {
            if (!step_ok(blocked, cx, cy, d)) continue;
            int nn = (cy + ddy[d]) * 10 + cx + ddx[d];
            if (dist[nn] != dist[c] - 1) continue;
            /* among equal routes prefer the one heading for the goal */
            int dd = (nn % 10 - tcx) * (nn % 10 - tcx) + (nn / 10 - tcy) * (nn / 10 - tcy);
            if (best < 0 || dd < bestd) { best = nn; bestd = dd; }
        }
        if (best < 0) return 0;
        path[n++] = c = best;
    }
    if (walk_clear(x, y, gx, gy, actors)) return 0;
    for (int k = n - 1; k >= 1; k--) {
        int px = (path[k] % 10) * 16 + 8, py = (path[k] / 10) * 16 + 8;
        if (walk_clear(x, y, px, py, actors)) { *wx = px; *wy = py; return 1; }
    }
    /* no cell centre in reach: an L, first along one axis, then the other */
    {
        int lx[2] = {gx, x}, ly[2] = {y, gy};
        for (int i = 0; i < 2; i++)
            if ((lx[i] != x || ly[i] != y) && walk_clear(x, y, lx[i], ly[i], actors) && walk_clear(lx[i], ly[i], gx, gy, actors)) {
                *wx = lx[i]; *wy = ly[i]; return 1;
            }
    }
    /* off centre at a wall corner: centre first. Not for actors in the way:
     * stepping back to the centre and forward again made a hero rock to and fro */
    if (actors) return 0;
    int px = acx * 16 + 8, py = acy * 16 + 8;
    if (px == x && py == y) return 0;
    *wx = px; *wy = py;
    return 1;
}

static int hero_waypoint(int self, int x, int y, int gx, int gy, int *wx, int *wy) {
    if (x < 0 || y < 0 || x > 0x9F || y > 0x9F) return 0;
    int tcx = gx >> 4, tcy = gy >> 4;     /* a goal off the grid is a site exit: aim at its edge cell */
    if (gx < 0) tcx = 0;
    if (tcx > 9) tcx = 9;
    if (gy < 0) tcy = 0;
    if (tcy > 9) tcy = 9;
    if ((y >> 4) * 10 + (x >> 4) == tcy * 10 + tcx) return 0;
    other_actors(self, gx, gy);
    if (walk_clear(x, y, gx, gy, 1)) return 0;          /* the original walk gets there */
    if (route(x, y, gx, gy, tcx, tcy, 1, wx, wy)) return 1;
    if (walk_clear(x, y, gx, gy, 0)) return 0;          /* only actors in the way: as the original */
    return route(x, y, gx, gy, tcx, tcy, 0, wx, wy);
}

/* B: direction for the actor in cell (ax,ay) towards the anchor in (sx,sy) */
static unsigned rng = 12345;
static int monster_dir(int sx, int sy, int ax, int ay) {
    if (sx < 0 || sx > 9 || sy < 0 || sy > 9 || ax < 0 || ax > 9 || ay < 0 || ay > 9) return -1;
    uint8_t walls[100], blocked[100], dist[100];
    int from = ay * 10 + ax, to = sy * 10 + sx;
    for (int i = 0; i < 100; i++) walls[i] = wall_cell(i);
    walls[from] = walls[to] = 0;
    memcpy(cw, walls, 100);
    for (int pass = 0; pass < 2; pass++) {
        memcpy(blocked, walls, 100);
        if (pass == 0)
            for (int i = 0; i < 16; i++) {
                uint32_t a = ACTORS + i * ACTOR_SIZE;
                if (!mem[ds_base + a]) continue;
                int x = sw(a + 0x0C), y = sw(a + 0x10);
                if (x < 0 || y < 0 || x > 0x9F || y > 0x9F) continue;
                int c = (y >> 4) * 10 + (x >> 4);
                if (c != from && c != to) blocked[c] = 1;
            }
        bfs(blocked, to, dist);
        if (dist[from] == 255) continue;
        int best = -1, bestd = 255;
        for (int d = 0; d < 8; d++) {
            if (!step_ok(blocked, ax, ay, d)) continue;
            int n = (ay + ddy[d]) * 10 + ax + ddx[d];
            if (dist[n] < bestd) { best = d; bestd = dist[n]; }
        }
        if (best >= 0) return best;
    }
    /* unreachable: some free direction, as the game's own bump (rnd(8)) */
    int free[8], nf = 0;
    for (int d = 0; d < 8; d++) if (step_ok(walls, ax, ay, d)) free[nf++] = d;
    rng = rng * 1103515245u + 12345u;
    return nf ? free[(rng >> 16) % nf] : (int)((rng >> 16) & 7);
}

/* keep_facing: after a fight the original sometimes turns an idle hero (its
 * direction is set from whatever it last aimed at, which may be nothing). With
 * keep_facing=1, while no hostile actor is left in the site, a hero that does
 * not move keeps the direction it had; it turns again once it walks or a new
 * fight starts. Run at the wait before each site turn (6A9Eh). */
static uint8_t held_dir[4];

/* The cause (record_tick_state 401Dh): a hero with low hit points whose orders
 * say "flee" gets motion 4 (wander), which each turn faces it away from its
 * target (record_direction 3C7Eh) and walks. actor_sweep ends a melee order
 * (motion 2) when choose_target finds no foe, but not the flight: with no foe
 * the target index is FFh, and the hero keeps facing away from actor -1, a
 * meaningless point. At the entry of 401Dh a hero that flees from nobody stops
 * (motion 0), as the melee order does. Hook slot 23. */
#define TICK_STATE_OFF 0x401D
static const uint8_t tick_sig[] = {0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x08, 0x56, 0x8B, 0x5E, 0x04, 0x80, 0x7F, 0x01, 0x01};
static void tick_state_entry(Machine *m, CPU *c, uint32_t sp) {
    int actor = mem_rw(c, sp + 2);
    if (actor < ACTORS || (actor - ACTORS) % ACTOR_SIZE || (actor - ACTORS) / ACTOR_SIZE > 3) return;
    uint32_t a = ds_base + (uint32_t)actor;
    if (mem[a + 0x16] == 4 && mem[a + 0x17] == 0xFF) { mem[a + 0x16] = 0; S.path_facing++; }
}
void machine_path_turn(Machine *m, CPU *c) {
    if (!S.keep_facing) { memset(held_dir, 0xFF, sizeof held_dir); return; }
    mem = m->mem;
    ds_base = (uint32_t)c->s[DS] << 4;
    int foes = 0;
    for (int i = 4; i < 16; i++) {
        uint32_t a = ACTORS + i * ACTOR_SIZE;
        uint8_t st = mem[ds_base + a];
        if (st && !(st & 0x80) && mem[ds_base + a + 1] != 6) foes = 1;   /* alive and not retired (mode 6) */
    }
    for (int i = 0; i < 4; i++) {
        uint32_t a = ACTORS + i * ACTOR_SIZE;
        uint8_t *dir = &mem[ds_base + a + 2];
        int moving = (sw(a + 0x0A) | sw(a + 0x0E)) != 0;
        if (!mem[ds_base + a] || foes || moving || *dir > 7) { held_dir[i] = *dir; continue; }
        if (*dir != held_dir[i] && held_dir[i] <= 7) { *dir = held_dir[i]; S.path_facing++; }
    }
}

void machine_path_game_loaded(Machine *m, uint16_t load_seg) {
    memset(held_dir, 0xFF, sizeof held_dir);
    uint32_t base = (uint32_t)load_seg << 4;
    S.path_head_lin = S.path_find_lin = S.path_tick_lin = 0;
    m->cpu.hook_lin[17] = m->cpu.hook_lin[18] = m->cpu.hook_lin[23] = 0;
    /* always hooked: both settings can change at any time in the settings menu */
    if (base + TICK_STATE_OFF + 16 < MEM_SIZE && !memcmp(m->mem + base + TICK_STATE_OFF, tick_sig, sizeof tick_sig)) {
        S.path_tick_lin = m->cpu.hook_lin[23] = base + TICK_STATE_OFF;
    } else machine_logf(m, 0, "path: hero turn state not found; keep_facing partly off\n");
    if (base + HEAD_FOR_OFF + 16 < MEM_SIZE && !memcmp(m->mem + base + HEAD_FOR_OFF, head_sig, sizeof head_sig))
        S.path_head_lin = m->cpu.hook_lin[17] = base + HEAD_FOR_OFF;
    if (base + PATH_FIND_OFF + 16 < MEM_SIZE && !memcmp(m->mem + base + PATH_FIND_OFF, find_sig, sizeof find_sig))
        S.path_find_lin = m->cpu.hook_lin[18] = base + PATH_FIND_OFF;
    machine_logf(m, 0, "path: smart pathfinding (heroes %s, monsters %s)\n",
                 !S.path_head_lin ? "not found" : (S.pathfinding & 1) ? "on" : "off",
                 !S.path_find_lin ? "not found" : (S.pathfinding & 2) ? "on" : "off");
}

int machine_path_hook(Machine *m, CPU *c) {
    uint32_t lin = ((uint32_t)c->s[CS] << 4) + c->ip;
    if (!lin || (lin != S.path_head_lin && lin != S.path_find_lin && lin != S.path_tick_lin)) return 0;
    if (!(lin == S.path_tick_lin ? S.keep_facing : lin == S.path_head_lin ? S.pathfinding & 1 : S.pathfinding & 2)) return 1;
    mem = m->mem;
    ds_base = (uint32_t)c->s[DS] << 4;
    uint32_t sp = cpu_lin(c, c->s[SS], (uint16_t)c->r[SP]);
    if (lin == S.path_tick_lin) { tick_state_entry(m, c, sp); return 1; }
    if (lin == S.path_head_lin) {
        int actor = mem_rw(c, sp + 2);
        int idx = (actor - ACTORS) / ACTOR_SIZE;
        if (actor < ACTORS || (actor - ACTORS) % ACTOR_SIZE || idx > 3) return 1;   /* heroes only */
        int x = sw(actor + 0x0C), y = sw(actor + 0x10);
        int gx = (int16_t)mem_rw(c, sp + 4), gy = (int16_t)mem_rw(c, sp + 6);
        int wx, wy;
        if (hero_waypoint(idx, x, y, gx, gy, &wx, &wy)) {
            mem_ww(c, sp + 4, (uint16_t)wx);
            mem_ww(c, sp + 6, (uint16_t)wy);
            S.path_waypoints++;
        }
        return 1;
    }
    /* path_find: answer it and return to the caller (near cdecl: the caller pops the arguments) */
    int d = monster_dir((int16_t)mem_rw(c, sp + 2), (int16_t)mem_rw(c, sp + 4),
                        (int16_t)mem_rw(c, sp + 6), (int16_t)mem_rw(c, sp + 8));
    if (d < 0) return 1;   /* off the grid: the game's own search */
    c->ip = mem_rw(c, sp);
    c->r[SP] = (c->r[SP] & 0xFFFF0000u) | (uint16_t)((uint16_t)c->r[SP] + 2);
    c->r[AX] = (c->r[AX] & 0xFFFF0000u) | (uint16_t)(int16_t)d;
    S.path_monster++;
    return 1;
}
