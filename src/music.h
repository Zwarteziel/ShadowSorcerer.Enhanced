/* Shadow Sorcerer Enhanced - where the game's MT-32 music goes: an emulated
 * MT-32 (Munt) or a real MIDI port (Windows), e.g. a Roland UM-ONE to a real
 * MT-32. From BloodNet Enhanced. GPL-3.0-or-later. */
#ifndef SSE_MUSIC_H
#define SSE_MUSIC_H
#include <stdint.h>

enum { SYNTH_NONE = 0, SYNTH_MT32EMU, SYNTH_PORT };

typedef struct Synth Synth;

/* Opens a synthesizer. kind SYNTH_*; for SYNTH_MT32EMU 'arg' is the ROM
 * folder, for SYNTH_PORT (part of) the MIDI port's name.
 * rev0: wait after SysEx messages, for a real MT-32 of the first generation.
 * NULL on failure, with the reason in err. */
/* emulated MT-32: 0 = CM-32L ROMs when present, 1 = MT-32 */
void synth_set_mt32_model(int mt32);
Synth *synth_open(int kind, const char *arg, int rate, int rev0, char *err, int errlen);
void synth_close(Synth *s);
int synth_kind(const Synth *s);
const char *synth_name(const Synth *s);
/* a complete MIDI message (short message or SysEx F0..F7), at emulated time t_us */
void synth_msg(Synth *s, const uint8_t *msg, int len, double t_us);
/* emulated synths: add n stereo frames at the output rate to mix */
void synth_render(Synth *s, int32_t *mix, int n, int volume_percent);
/* real ports: the emulated clock now corresponds to the wall clock now */
void synth_sync_clock(Synth *s, double t_us);
/* all notes off (when the program ends) */
void synth_silence(Synth *s, double t_us);

/* MIDI output ports of the system, for the log ("" if none) */
void synth_list_ports(char *out, int outsz);

#endif
