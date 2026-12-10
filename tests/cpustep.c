/* test helper: run one instruction of the interpreter on a given state */
#include "../src/cpu.h"
#include <string.h>
static uint8_t in8(void *h, uint16_t p) { (void)h; (void)p; return 0xFF; }
static void out8(void *h, uint16_t p, uint8_t v) { (void)h; (void)p; (void)v; }
int cpu_test_step(uint32_t *regs, uint16_t *segs, uint16_t *ip, uint32_t *fl, uint8_t *mem) {
    static CPU c;
    memset(&c, 0, sizeof c);
    c.mem = mem; c.in8 = in8; c.out8 = out8; c.a20 = 0;
    cpu_reset(&c);
    memcpy(c.r, regs, 32); memcpy(c.s, segs, 12); c.ip = *ip; c.fl = *fl;
    cpu_run(&c, 1);
    memcpy(regs, c.r, 32); memcpy(segs, c.s, 12); *ip = c.ip; *fl = c.fl;
    return c.fault;
}
