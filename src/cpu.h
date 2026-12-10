/* Shadow Sorcerer Enhanced - 80386 real-mode x86 interpreter (integer unit and a
 * small x87 subset). Derived from the 286 interpreter of SWOTL / Blade
 * Warrior Enhanced. GPL-3.0-or-later. */
#ifndef SSE_CPU_H
#define SSE_CPU_H
#include <stdint.h>

enum { EAX, ECX, EDX, EBX, ESP, EBP, ESI, EDI };
enum { AX = EAX, CX = ECX, DX = EDX, BX = EBX, SP = ESP, BP = EBP, SI = ESI, DI = EDI };
enum { ES, CS, SS, DS, FS, GS };

#define F_CF 0x0001
#define F_PF 0x0004
#define F_AF 0x0010
#define F_ZF 0x0040
#define F_SF 0x0080
#define F_TF 0x0100
#define F_IF 0x0200
#define F_DF 0x0400
#define F_OF 0x0800

/* 1 MB + HMA */
#define MEM_SIZE (0x110000 + 16)

typedef struct CPU CPU;

struct CPU {
    uint32_t r[8];
    uint16_t s[6];
    uint16_t ip;
    uint32_t fl;
    uint32_t cr0;
    uint8_t *mem;               /* MEM_SIZE bytes */
    void *host;

    uint8_t (*in8)(void *host, uint16_t port);
    void (*out8)(void *host, uint16_t port, uint8_t v);
    /* HLE trap: opcode F1 nn. */
    void (*hle)(void *host, CPU *c, uint8_t num);
    /* Optional memory hooks for the VGA window (A0000-AFFFF) when planar. */
    int vga_hooked;
    uint8_t (*vga_rd)(void *host, uint32_t addr);
    void (*vga_wr)(void *host, uint32_t addr, uint8_t v);

    /* x87 (only what the game uses; see cpu.c) */
    double fpr[8]; int ftop; uint16_t fsw, fcw, ftw;

    uint64_t icount;            /* instructions executed */
    int halted;
    int inhibit_irq;            /* one-instruction interrupt shadow */
    uint16_t op_cs, op_ip;      /* address of current instruction */
    int a20;                    /* 0 = wrap at 1MB */
    int fault;                  /* set on unimplemented opcode */
    int stop;                   /* host asks cpu_run to return early */
    int irq_pending;            /* host: a deliverable IRQ is waiting */
    uint64_t vram_writes;       /* bytes written to the VGA window */
    uint32_t watch_lin;         /* linear address to count executions of */
    uint64_t watch_hits;
    uint32_t hook_lin[26];      /* linear addresses: call hook before executing them */
    uint32_t hook_any;          /* nonzero when any is set */
    void (*hook)(void *host, CPU *c);
    /* trace ring of recent CS:IP (debugging) */
    uint32_t trace[64]; int trace_pos;
    int trace_cs; long trace_left;   /* debug: log instructions in this CS */
};

void cpu_reset(CPU *c);
/* Execute up to n instructions; returns number executed. */
int cpu_run(CPU *c, int n);
/* Raise a software/hardware interrupt now (pushes flags, cs, ip). */
void cpu_interrupt(CPU *c, uint8_t num);

static inline uint32_t cpu_lin(CPU *c, uint16_t seg, uint32_t off) {
    uint32_t a = ((uint32_t)seg << 4) + off;
    if (!c->a20) a &= 0xFFFFF;
    else if (a >= 0x110000) a &= 0xFFFFF;
    return a;
}
uint8_t  mem_rb(CPU *c, uint32_t a);
uint16_t mem_rw(CPU *c, uint32_t a);
void     mem_wb(CPU *c, uint32_t a, uint8_t v);
void     mem_ww(CPU *c, uint32_t a, uint16_t v);
void cpu_push(CPU *c, uint16_t v);
uint16_t cpu_pop(CPU *c);

/* 16-bit / 8-bit register helpers for the host */
#define R16(c, i) ((uint16_t)(c)->r[i])
static inline void set16(CPU *c, int i, uint16_t v) { c->r[i] = (c->r[i] & 0xFFFF0000u) | v; }
static inline uint8_t get8l(CPU *c, int i) { return (uint8_t)c->r[i]; }
static inline uint8_t get8h(CPU *c, int i) { return (uint8_t)(c->r[i] >> 8); }
static inline void set8l(CPU *c, int i, uint8_t v) { c->r[i] = (c->r[i] & 0xFFFFFF00u) | v; }
static inline void set8h(CPU *c, int i, uint8_t v) { c->r[i] = (c->r[i] & 0xFFFF00FFu) | ((uint32_t)v << 8); }

#endif
