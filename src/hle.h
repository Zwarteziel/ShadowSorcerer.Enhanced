/* Shadow Sorcerer Enhanced - BIOS, DOS and mouse driver on the host.
 * GPL-3.0-or-later. */
#ifndef SSE_HLE_H
#define SSE_HLE_H
#include "machine.h"

void hle_init(Machine *m);
/* load and start the first program ("SHADOW.COM") */
int hle_start(Machine *m, const char *program, const char *args);

#define ROM_SEG 0xF000

#endif
