/* Shadow Sorcerer Enhanced - emulated PC hardware and timing.
 * Derived from BloodNet Enhanced (PIC, PIT, keyboard, VGA, mouse, DMA,
 * Sound Blaster, AdLib, MPU-401), which derives from SWOTL / Blade Warrior
 * Enhanced. GPL-3.0-or-later. */
#include "machine.h"
#include "hle.h"
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <math.h>
#include <time.h>

#define PIT_HZ 1193182.0
#define VGA_FRAME_US 14268.0   /* 70.086 Hz */
#define VGA_RETRACE_US 1100.0

static const uint8_t font8x8[256][8] = {
#include "font8x8.inc"
};

static inline double now_us(Machine *m);
void machine_logf(Machine *m, int level, const char *fmt, ...) {
    if (level > m->log_level || !m->log) return;
    va_list ap;
    va_start(ap, fmt);
    fprintf(m->log, "[%9.3f] ", now_us(m) / 1000.0);
    vfprintf(m->log, fmt, ap);
    va_end(ap);
    fflush(m->log);
}

static inline double now_us(Machine *m) {
    if (m->in_slice) return m->slice_t0 + (double)(m->cpu.icount - m->slice_ic0) / m->ips;
    return m->time_us;
}
double machine_now(Machine *m) { return now_us(m); }
/* an ISA bus access takes about a microsecond */
static inline void io_delay(Machine *m, double us) {
    if (m->in_slice) {
        m->slice_t0 += us;
        if (now_us(m) >= m->slice_deadline) m->cpu.stop = 1;
    } else m->time_us += us;
}

/* ------------------------------------------------------------------ PIC */
static void pic_update(Machine *m) {
    uint8_t pend = m->pic_irr & (uint8_t)~m->pic_imr;
    int ok = 0;
    for (int irq = 0; irq < 8; irq++) {
        if (m->pic_isr & (1 << irq)) break;
        if (pend & (1 << irq)) { ok = 1; break; }
    }
    m->cpu.irq_pending = ok || m->mouse_cb_pending;
}
void pic_raise(Machine *m, int irq) { m->pic_irr |= (uint8_t)(1 << irq); pic_update(m); if (m->in_slice) m->cpu.stop = 1; }
static void pic_eoi(Machine *m) {
    for (int i = 0; i < 8; i++)
        if (m->pic_isr & (1 << i)) { m->pic_isr &= (uint8_t)~(1 << i); break; }
    pic_update(m);
}
static void deliver_irq(Machine *m) {
    CPU *c = &m->cpu;
    if (!(c->fl & F_IF)) return;
    uint8_t pend = m->pic_irr & (uint8_t)~m->pic_imr;
    for (int irq = 0; irq < 8 && pend; irq++) {
        if (m->pic_isr & (1 << irq)) break;
        if (pend & (1 << irq)) {
            m->pic_irr &= (uint8_t)~(1 << irq);
            m->pic_isr |= (uint8_t)(1 << irq);
            pic_update(m);
            cpu_interrupt(c, (uint8_t)(8 + irq));
            return;
        }
    }
    /* mouse event handler: called like an interrupt (vector 74h, see hle.c) */
    if (m->mouse_cb_pending && !m->mouse_cb_busy) {
        m->mouse_cb_busy = 1;
        cpu_interrupt(c, 0x74);
    }
}

/* ------------------------------------------------------------------ PIT */
static double pit_period_us(Machine *m, int ch) {
    uint32_t r = m->pit_reload[ch] ? m->pit_reload[ch] : 65536;
    return r * 1e6 / PIT_HZ;
}
static uint16_t pit_count(Machine *m, int ch) {
    uint32_t r = m->pit_reload[ch] ? m->pit_reload[ch] : 65536;
    double ticks = (now_us(m) - m->pit_start_us[ch]) * PIT_HZ / 1e6;
    uint32_t t = (uint32_t)fmod(ticks, (double)r);
    uint32_t v = r - t;
    if (m->pit_mode[ch] == 3) { v = (v * 2) % r; if (!v) v = r; }
    return (uint16_t)v;
}
static void pit_write(Machine *m, int port, uint8_t v) {
    if (port == 0x43) {
        int ch = v >> 6;
        if (ch == 3) return;
        int rwm = (v >> 4) & 3;
        if (rwm == 0) { m->pit_latch[ch] = pit_count(m, ch); m->pit_latched[ch] = 2; m->pit_rstate[ch] = 0; return; }
        m->pit_rw[ch] = (uint8_t)rwm;
        m->pit_mode[ch] = (uint8_t)((v >> 1) & 7);
        if (m->pit_mode[ch] > 5) m->pit_mode[ch] -= 4;
        m->pit_wstate[ch] = 0; m->pit_rstate[ch] = 0;
        return;
    }
    int ch = port - 0x40;
    switch (m->pit_rw[ch]) {
    case 1: m->pit_reload[ch] = v; break;
    case 2: m->pit_reload[ch] = (uint16_t)(v << 8); break;
    default:
        if (m->pit_wstate[ch] == 0) { m->pit_reload[ch] = (uint16_t)((m->pit_reload[ch] & 0xFF00) | v); m->pit_wstate[ch] = 1; return; }
        m->pit_reload[ch] = (uint16_t)((m->pit_reload[ch] & 0x00FF) | (v << 8)); m->pit_wstate[ch] = 0;
        break;
    }
    m->pit_start_us[ch] = now_us(m);
    if (ch == 0) {
        m->next_irq0_us = now_us(m) + pit_period_us(m, 0);
        machine_logf(m, 1, "PIT ch0 reload=%u (%.2f Hz)\n", m->pit_reload[0], 1e6 / pit_period_us(m, 0));
    }
}
static uint8_t pit_read(Machine *m, int ch) {
    uint16_t v = m->pit_latched[ch] ? m->pit_latch[ch] : pit_count(m, ch);
    uint8_t r;
    int rwm = m->pit_rw[ch] ? m->pit_rw[ch] : 3;
    if (rwm == 1) r = (uint8_t)v;
    else if (rwm == 2) r = (uint8_t)(v >> 8);
    else { r = m->pit_rstate[ch] ? (uint8_t)(v >> 8) : (uint8_t)v; m->pit_rstate[ch] ^= 1; }
    if (m->pit_latched[ch]) m->pit_latched[ch]--;
    return r;
}

/* ------------------------------------------------------------------ DMA */
static int dma_read_byte(Machine *m, int ch, uint8_t *out) {
    if (m->dma_mask & (1 << ch)) return 0;
    uint32_t a = ((uint32_t)m->dma_page[ch] << 16) | m->dma_addr[ch];
    *out = mem_rb(&m->cpu, a & 0xFFFFF);
    if (m->dma_mode[ch] & 0x20) m->dma_addr[ch]--; else m->dma_addr[ch]++;
    if (m->dma_count[ch]-- == 0) {   /* terminal count */
        if (m->dma_mode[ch] & 0x10) { m->dma_addr[ch] = m->dma_base_addr[ch]; m->dma_count[ch] = m->dma_base_count[ch]; }
        else { m->dma_mask |= (uint8_t)(1 << ch); m->dma_count[ch] = 0xFFFF; }
    }
    return 1;
}
static void dma_out(Machine *m, uint16_t port, uint8_t v) {
    if (port < 8) {
        int ch = port >> 1;
        uint16_t *reg = (port & 1) ? &m->dma_count[ch] : &m->dma_addr[ch];
        uint16_t *base = (port & 1) ? &m->dma_base_count[ch] : &m->dma_base_addr[ch];
        if (!m->dma_ff) *reg = (uint16_t)((*reg & 0xFF00) | v);
        else *reg = (uint16_t)((*reg & 0x00FF) | (v << 8));
        *base = *reg;
        m->dma_ff ^= 1;
        return;
    }
    switch (port) {
    case 0x0A: if (v & 4) m->dma_mask |= (uint8_t)(1 << (v & 3)); else m->dma_mask &= (uint8_t)~(1 << (v & 3)); break;
    case 0x0B: m->dma_mode[v & 3] = v; break;
    case 0x0C: m->dma_ff = 0; break;
    case 0x0D: m->dma_ff = 0; m->dma_mask = 0x0F; break;
    case 0x0E: m->dma_mask = 0; break;
    case 0x0F: m->dma_mask = v & 0x0F; break;
    case 0x87: m->dma_page[0] = v; break;
    case 0x83: m->dma_page[1] = v; break;
    case 0x81: m->dma_page[2] = v; break;
    case 0x82: m->dma_page[3] = v; break;
    }
}
static uint8_t dma_in(Machine *m, uint16_t port) {
    if (port < 8) {
        int ch = port >> 1;
        uint16_t reg = (port & 1) ? m->dma_count[ch] : m->dma_addr[ch];
        uint8_t r = m->dma_ff ? (uint8_t)(reg >> 8) : (uint8_t)reg;
        m->dma_ff ^= 1;
        return r;
    }
    if (port == 0x08) return 0;
    return 0xFF;
}

/* ------------------------------------------------------------------ Sound Blaster */
#define SB_RING 16384
static int16_t sb_ring[SB_RING]; static uint32_t sb_wpos, sb_rpos_i; static double sb_rpos_f;
static double sb_t;      /* time up to which the DSP has played */

static double sb_period_us(Machine *m) {
    double rate = 1e6 / (256 - m->sb_tc);
    if (m->sb_stereo) rate /= 2;
    m->sb_rate = rate;
    return 1e6 / (1e6 / (256 - m->sb_tc));   /* one byte */
}

static void sb_sync(Machine *m) {
    double now = now_us(m);
    if (!m->sb_dma_on || m->sb_paused) { sb_t = now; return; }
    double per = sb_period_us(m);
    while (sb_t + per <= now) {
        sb_t += per;
        uint8_t b = 0x80;
        if (!dma_read_byte(m, m->sb_dma, &b)) { /* DMA masked: the DSP waits */ }
        int16_t s = m->sb_speaker ? (int16_t)((b - 128) << 8) : 0;
        sb_ring[sb_wpos++ % SB_RING] = s;
        if (m->sb_left) m->sb_left--;
        if (!m->sb_left) {
            m->sb_irq_pending = 1;
            pic_raise(m, m->sb_irq);
            machine_logf(m, 2, "SB block end (auto=%d)\n", m->sb_autoinit);
            if (m->sb_autoinit) m->sb_left = m->sb_block + 1;
            else { m->sb_dma_on = 0; break; }
        }
    }
}
static double sb_next_event(Machine *m) {
    if (!m->sb_dma_on || m->sb_paused || !m->sb_left) return 1e300;
    return sb_t + m->sb_left * sb_period_us(m);
}

static void sb_reply(Machine *m, uint8_t v) { if (m->sb_out_n < 64) m->sb_out[(m->sb_out_r + m->sb_out_n++) % 64] = v; }

static void sb_start_dma(Machine *m, uint32_t len, int autoinit) {
    sb_sync(m);
    sb_t = now_us(m);
    m->sb_dma_on = 1; m->sb_paused = 0; m->sb_autoinit = autoinit;
    m->sb_left = len;
    machine_logf(m, 1, "SB DMA %s %u bytes at %.0f Hz, DMA addr %02X%04X count %u\n", autoinit ? "auto" : "single", len,
                 1e6 / (256 - m->sb_tc), m->dma_page[m->sb_dma], m->dma_addr[m->sb_dma], m->dma_count[m->sb_dma] + 1);
}

static void sb_command(Machine *m) {
    uint8_t *a = m->sb_args;
    switch (m->sb_cmd) {
    case 0x10: sb_ring[sb_wpos++ % SB_RING] = (int16_t)((a[0] - 128) << 8); break;
    case 0x14: case 0x16: case 0x17: case 0x74: case 0x75: case 0x76: case 0x77: case 0x91:
        sb_start_dma(m, (uint32_t)(a[0] | (a[1] << 8)) + 1, 0); break;
    case 0x1C: case 0x90: case 0x1F: case 0x7D: case 0x7F: sb_start_dma(m, m->sb_block + 1, 1); break;
    case 0x40: m->sb_tc = a[0]; break;
    case 0x41: case 0x42: { unsigned r = (unsigned)(a[0] << 8) | a[1]; if (r) m->sb_tc = (uint8_t)(256 - 1000000 / r); break; }
    case 0x48: m->sb_block = (uint32_t)(a[0] | (a[1] << 8)); break;
    case 0x80: { /* silence: IRQ after the given time */
        uint32_t n = (uint32_t)(a[0] | (a[1] << 8)) + 1;
        sb_start_dma(m, n, 0);   /* reads no DMA in reality; close enough */
        break;
    }
    case 0xD0: sb_sync(m); m->sb_paused = 1; break;
    case 0xD4: sb_sync(m); m->sb_paused = 0; sb_t = now_us(m); break;
    case 0xD1: m->sb_speaker = 1; break;
    case 0xD3: m->sb_speaker = 0; break;
    case 0xD8: sb_reply(m, m->sb_speaker ? 0xFF : 0x00); break;
    case 0xDA: m->sb_autoinit = 0; break;
    case 0xE0: sb_reply(m, (uint8_t)~a[0]); break;
    case 0xE1: sb_reply(m, 3); sb_reply(m, 2); break;   /* DSP 3.02: Sound Blaster Pro */
    case 0xE4: m->sb_test = a[0]; break;
    case 0xE8: sb_reply(m, m->sb_test); break;
    case 0xF2: m->sb_irq_pending = 1; pic_raise(m, m->sb_irq); break;
    case 0xF8: sb_reply(m, 0); break;
    default: machine_logf(m, 1, "SB DSP command %02X not handled\n", m->sb_cmd); break;
    }
}
static int sb_args_for(uint8_t cmd) {
    switch (cmd) {
    case 0x10: case 0x40: case 0xE0: case 0xE4: case 0x38: return 1;
    case 0x14: case 0x16: case 0x17: case 0x74: case 0x75: case 0x76: case 0x77: case 0x41: case 0x42: case 0x48: case 0x80: case 0x91: return 2;
    default: return 0;
    }
}
static void sb_write(Machine *m, int reg, uint8_t v) {
    switch (reg) {
    case 0x6:
        if (v & 1) m->sb_reset_state = 1;
        else if (m->sb_reset_state) {
            m->sb_reset_state = 0;
            sb_sync(m);
            m->sb_dma_on = 0; m->sb_out_n = 0; m->sb_nargs = m->sb_need = 0; m->sb_cmd = 0;
            m->sb_speaker = 0;
            sb_reply(m, 0xAA);
        }
        break;
    case 0xC:
        if (m->sb_need) {
            m->sb_args[m->sb_nargs++] = v;
            if (m->sb_nargs == m->sb_need) { m->sb_need = 0; sb_command(m); }
        } else {
            m->sb_cmd = v; m->sb_nargs = 0; m->sb_need = sb_args_for(v);
            if (!m->sb_need) sb_command(m);
        }
        break;
    case 0x4: m->sb_mixer_idx = v; break;
    case 0x5: m->sb_mixer[m->sb_mixer_idx] = v; if (m->sb_mixer_idx == 0x0E) m->sb_stereo = (v & 2) != 0; break;
    }
}
static uint8_t sb_read(Machine *m, int reg) {
    switch (reg) {
    case 0xA: {
        if (!m->sb_out_n) return 0xFF;
        uint8_t v = m->sb_out[m->sb_out_r]; m->sb_out_r = (m->sb_out_r + 1) % 64; m->sb_out_n--;
        return v;
    }
    case 0xC: return 0x00;   /* ready for a command */
    case 0xE:
        if (m->sb_irq_pending) m->sb_irq_pending = 0;
        return m->sb_out_n ? 0xFF : 0x7F;
    case 0x5: return m->sb_mixer[m->sb_mixer_idx];
    case 0x4: return m->sb_mixer_idx;
    }
    return 0xFF;
}

/* ------------------------------------------------------------------ MPU-401 */
static void audio_sync(Machine *m);
static FILE *midi_log_f; static int midi_log_init;
static void midi_send(Machine *m, const uint8_t *msg_in, int len) {
    uint8_t msg[520];
    if (len > (int)sizeof msg) return;
    memcpy(msg, msg_in, (size_t)len);
    if (!machine_sfx_midi(m, msg, len)) return;
    m->midi_count++;
    if (!midi_log_init) { midi_log_init = 1; if (getenv("BNE_MIDILOG")) midi_log_f = fopen(getenv("BNE_MIDILOG"), "w"); }
    if (midi_log_f) { fprintf(midi_log_f, "%10.3f", now_us(m) / 1e6); for (int i = 0; i < len; i++) fprintf(midi_log_f, " %02X", msg[i]); fputc('\n', midi_log_f); fflush(midi_log_f); }
    if (!m->synth) return;
    audio_sync(m);   /* emulated synths: render up to now, so the message plays now */
    synth_msg(m->synth, msg, len, now_us(m));
}
static void midi_byte(Machine *m, uint8_t b) {
    if (b >= 0xF8) { midi_send(m, &b, 1); return; }
    if (m->midi_sysex) {
        if (m->midi_len < (int)sizeof m->midi_msg) m->midi_msg[m->midi_len++] = b;
        if (b == 0xF7) { m->midi_sysex = 0; if (m->midi_len <= 512) midi_send(m, m->midi_msg, m->midi_len); m->midi_len = 0; m->midi_status = 0; }
        else if (b & 0x80) { m->midi_sysex = 0; m->midi_len = 0; }   /* broken SysEx: drop it */
        else return;
        if (!(b & 0x80) || b == 0xF7) return;
    }
    if (b == 0xF0) { m->midi_sysex = 1; m->midi_msg[0] = b; m->midi_len = 1; return; }
    if (b & 0x80) {
        if (b >= 0xF0) { m->midi_status = 0; if (b == 0xF6) midi_send(m, &b, 1); return; }
        m->midi_status = b; m->midi_len = 0;
        m->midi_need = ((b & 0xF0) == 0xC0 || (b & 0xF0) == 0xD0) ? 1 : 2;
        return;
    }
    if (!m->midi_status) return;
    m->midi_msg[1 + m->midi_len++] = b;
    if (m->midi_len == m->midi_need) {
        m->midi_msg[0] = m->midi_status;
        midi_send(m, m->midi_msg, 1 + m->midi_need);
        m->midi_len = 0;   /* running status */
    }
}

/* ------------------------------------------------------------------ audio */
static void audio_sync(Machine *m) {
    sb_sync(m);
    if (m->audio_rate <= 0) { sb_rpos_i = sb_wpos; return; }
    double target = now_us(m) * m->audio_rate / 1e6;
    double step = m->sb_rate > 0 ? m->sb_rate / m->audio_rate : 0.5;
    static int32_t syn[4096 * 2];
    while (m->audio_gen_pos < target) {
        int n = (int)(target - m->audio_gen_pos) + 1;
        if (n > 4096) n = 4096;
        memset(syn, 0, (size_t)n * 2 * sizeof syn[0]);
        if (m->synth) synth_render(m->synth, syn, n, m->music_volume);
        machine_opl3_render(m, syn, n);
        for (int k = 0; k < n; k++) {
            int16_t s[2];
            OPL3_GenerateResampled(&m->opl, s);
            int sbv = 0;
            if (sb_rpos_i != sb_wpos) {
                int16_t s0 = sb_ring[sb_rpos_i % SB_RING];
                int16_t s1 = (sb_rpos_i + 1 != sb_wpos) ? sb_ring[(sb_rpos_i + 1) % SB_RING] : s0;
                sbv = (int)(s0 + (s1 - s0) * sb_rpos_f);
                sb_rpos_f += step;
                while (sb_rpos_f >= 1.0 && sb_rpos_i != sb_wpos) { sb_rpos_f -= 1.0; sb_rpos_i++; }
                if (sb_wpos - sb_rpos_i > SB_RING / 2) sb_rpos_i = sb_wpos - 2048;   /* too far behind */
            }
            uint32_t used = m->audio_wpos - m->audio_rpos;
            if (used >= AUDIO_RING) m->audio_rpos++;
            uint32_t i = (m->audio_wpos % AUDIO_RING) * 2;
            int spk = 0;   /* PC speaker: a square wave at the pitch of timer 2 */
            if (m->spk_on && m->pit_reload[2] >= 20) {
                double f = PIT_HZ / m->pit_reload[2];
                spk = fmod(m->audio_gen_pos * f / m->audio_rate, 1.0) < 0.5 ? 3000 : -3000;
            }
            int fx = machine_sfx_frame(m);
            int l = s[0] + sbv + syn[k * 2] + spk + fx, r = s[1] + sbv + syn[k * 2 + 1] + spk + fx;
            machine_amiga_frame(m, &l, &r);
            if (l > 32767) l = 32767; if (l < -32768) l = -32768;
            if (r > 32767) r = 32767; if (r < -32768) r = -32768;
            m->audio_ring[i] = (int16_t)l; m->audio_ring[i + 1] = (int16_t)r;
            m->audio_wpos++;
            m->audio_gen_pos += 1.0;
        }
    }
}
int machine_audio_pull(Machine *m, int16_t *out, int frames) {
    int n = 0;
    while (n < frames && m->audio_rpos != m->audio_wpos) {
        uint32_t i = (m->audio_rpos % AUDIO_RING) * 2;
        out[n * 2] = m->audio_ring[i]; out[n * 2 + 1] = m->audio_ring[i + 1];
        m->audio_rpos++; n++;
    }
    return n;
}
static uint8_t opl_status(Machine *m) {
    uint8_t st = 0;
    if ((m->opl_ctrl & 1) && !(m->opl_ctrl & 0x40)) {
        double p = (256 - m->opl_timer1) * 80.0;
        if (now_us(m) - m->opl_t1_start >= p) st |= 0x40;
    }
    if ((m->opl_ctrl & 2) && !(m->opl_ctrl & 0x20)) {
        double p = (256 - m->opl_timer2) * 320.0;
        if (now_us(m) - m->opl_t2_start >= p) st |= 0x20;
    }
    if (st) st |= 0x80;
    return st | 0x06;
}
static void opl_write_data(Machine *m, int bank, uint8_t v) {
    uint16_t r = m->opl_index[bank];
    if (!bank) {
        if (r == 2) { m->opl_timer1 = v; return; }
        if (r == 3) { m->opl_timer2 = v; return; }
        if (r == 4) {
            if (v & 0x80) { m->opl_ctrl &= 0x03; m->opl_t1_start = m->opl_t2_start = now_us(m); return; }
            if ((v & 1) && !(m->opl_ctrl & 1)) m->opl_t1_start = now_us(m);
            if ((v & 2) && !(m->opl_ctrl & 2)) m->opl_t2_start = now_us(m);
            m->opl_ctrl = v;
            return;
        }
    }
    audio_sync(m);
    OPL3_WriteReg(&m->opl, (uint16_t)(r | (bank ? 0x100 : 0)), v);
}

/* ------------------------------------------------------------------ VGA */
static uint8_t vga_rd(void *h, uint32_t a);
static void vga_wr(void *h, uint32_t a, uint8_t v);

static void vga_update_mapping(Machine *m) {
    int unchained = !(m->seq[4] & 0x08);
    int graphics = m->vmode == 0x13 || m->vmode == 0x0D || m->vmode == 0x12 || m->vmode == 0x10 || m->vmode == 0x0E;
    int planar = graphics && (unchained || m->vmode != 0x13);
    if (planar != m->planar) {
        machine_logf(m, 1, "VGA planar mode %s (mode %02X seq4=%02X)\n", planar ? "ON" : "off", m->vmode, m->seq[4]);
        if (planar && m->vmode == 0x13)
            for (uint32_t i = 0; i < 65536; i++) m->vram[(i & 3) * 65536 + (i >> 2)] = m->mem[0xA0000 + i];
        m->planar = planar;
    }
    m->cpu.vga_hooked = planar;
}
static uint8_t vga_rd(void *h, uint32_t a) {
    Machine *m = h;
    uint32_t off = a - 0xA0000;
    for (int p = 0; p < 4; p++) m->latch[p] = m->vram[p * 65536 + off];
    if (m->gc[5] & 0x08) {
        uint8_t res = 0xFF;
        for (int p = 0; p < 4; p++) {
            if (!(m->gc[7] & (1 << p))) continue;
            uint8_t cc = (m->gc[2] & (1 << p)) ? 0xFF : 0x00;
            res &= (uint8_t)~(m->latch[p] ^ cc);
        }
        return res;
    }
    return m->latch[m->gc[4] & 3];
}
static void vga_wr(void *h, uint32_t a, uint8_t v) {
    Machine *m = h;
    uint32_t off = a - 0xA0000;
    uint8_t mask = m->seq[2] & 0x0F;
    int wmode = m->gc[5] & 3;
    int rot = m->gc[3] & 7, func = (m->gc[3] >> 3) & 3;
    uint8_t bm = m->gc[8];
    if (wmode == 0 || wmode == 3) v = (uint8_t)((v >> rot) | (v << (8 - rot)));
    if (wmode == 3) bm &= v;
    for (int p = 0; p < 4; p++) {
        if (!(mask & (1 << p))) continue;
        uint8_t d;
        if (wmode == 1) { m->vram[p * 65536 + off] = m->latch[p]; continue; }
        if (wmode == 0) d = (m->gc[1] & (1 << p)) ? ((m->gc[0] & (1 << p)) ? 0xFF : 0) : v;
        else if (wmode == 2) d = (v & (1 << p)) ? 0xFF : 0;
        else d = (m->gc[0] & (1 << p)) ? 0xFF : 0;
        switch (func) {
        case 1: d &= m->latch[p]; break;
        case 2: d |= m->latch[p]; break;
        case 3: d ^= m->latch[p]; break;
        }
        d = (uint8_t)((d & bm) | (m->latch[p] & ~bm));
        m->vram[p * 65536 + off] = d;
    }
}
static void vga_dac_update(Machine *m, int i) {
    uint8_t r = m->dac[i][0] & 63, g = m->dac[i][1] & 63, b = m->dac[i][2] & 63;
    m->palette_rgba[i] = 0xFF000000u | ((uint32_t)((b << 2) | (b >> 4)) << 16) |
                         ((uint32_t)((g << 2) | (g >> 4)) << 8) | (uint32_t)((r << 2) | (r >> 4));
}
void vga_set_dac(Machine *m, int i, uint8_t r, uint8_t g, uint8_t b) {
    m->dac[i][0] = r; m->dac[i][1] = g; m->dac[i][2] = b;
    vga_dac_update(m, i);
}
static void vga_out(Machine *m, uint16_t port, uint8_t v) {
    switch (port) {
    case 0x3C0:
        if (!m->attr_flip) m->attr_idx = v; else m->attr[m->attr_idx & 0x1F] = v;
        m->attr_flip ^= 1;
        break;
    case 0x3C2: m->misc = v; break;
    case 0x3C4: m->seq_idx = v & 7; break;
    case 0x3C5: m->seq[m->seq_idx] = v; if (m->seq_idx == 4) vga_update_mapping(m); break;
    case 0x3C6: m->dac_mask = v; break;
    case 0x3C7: m->dac_ridx = v; m->dac_rcomp = 0; m->dac_state = 0; break;
    case 0x3C8: m->stat_dac++; m->dac_widx = v; m->dac_wcomp = 0; m->dac_state = 3; break;
    case 0x3C9:
        m->dac[m->dac_widx][m->dac_wcomp] = v & 63;
        if (++m->dac_wcomp == 3) { vga_dac_update(m, m->dac_widx); m->dac_wcomp = 0; m->dac_widx++; }
        break;
    case 0x3CE: m->gc_idx = v & 15; break;
    case 0x3CF: m->gc[m->gc_idx] = v; break;
    case 0x3D4: case 0x3B4: m->crtc_idx = v & 31; break;
    case 0x3D5: case 0x3B5: m->crtc[m->crtc_idx] = v; if (m->crtc_idx == 0x0C) m->flip_count++; break;
    default: break;
    }
}
static uint8_t vga_in(Machine *m, uint16_t port) {
    switch (port) {
    case 0x3C0: return m->attr_idx;
    case 0x3C1: return m->attr[m->attr_idx & 0x1F];
    case 0x3C2: return 0x10;
    case 0x3C4: return m->seq_idx;
    case 0x3C5: return m->seq[m->seq_idx];
    case 0x3C6: return m->dac_mask;
    case 0x3C7: return m->dac_state;
    case 0x3C8: return m->dac_widx;
    case 0x3C9: {
        uint8_t v = m->dac[m->dac_ridx][m->dac_rcomp];
        if (++m->dac_rcomp == 3) { m->dac_rcomp = 0; m->dac_ridx++; }
        return v;
    }
    case 0x3CC: return m->misc;
    case 0x3CE: return m->gc_idx;
    case 0x3CF: return m->gc[m->gc_idx];
    case 0x3D4: return m->crtc_idx;
    case 0x3D5: return m->crtc[m->crtc_idx];
    case 0x3DA: case 0x3BA: {
        m->stat_3da++;
        m->attr_flip = 0;
        double frame = VGA_FRAME_US;
        double now = now_us(m);
        double t = fmod(now, frame);
        uint8_t r = 0;
        int in_retrace = t >= frame - VGA_RETRACE_US;
        if (in_retrace) r |= 0x09;
        if (in_retrace && !m->saw_retrace) m->retrace_count++;
        m->saw_retrace = in_retrace;
        /* a tight loop on this port waits for the retrace: sleep instead */
        if (m->cpu.icount - m->last_3da_ic < 64) m->poll_3da_run++; else m->poll_3da_run = 0;
        m->last_3da_ic = m->cpu.icount;
        if (m->poll_3da_run >= 16 && m->in_slice) {
            double wake = in_retrace ? now + (frame - t) : now + (frame - VGA_RETRACE_US - t);
            if (wake - now > 20.0) {
                m->idle_until = wake;
                m->cpu.halted = 1;
                m->poll_3da_run = 0;
            }
        } else {
            double h = fmod(now, 31.78);
            if (h > 25.4) r |= 0x01;
        }
        return r;
    }
    default: return 0xFF;
    }
}

/* ------------------------------------------------------------------ ports */
static uint8_t port_in_(Machine *m, uint16_t port);
static uint8_t port_in(void *h, uint16_t port) {
    Machine *m = h;
    io_delay(m, 1.0);
    uint8_t v = port_in_(m, port);
    if (m->log_level >= 5 && port != 0x3DA) machine_logf(m, 5, "in %04X -> %02X @%04X:%04X\n", port, v, m->cpu.op_cs, m->cpu.op_ip);
    return v;
}
static uint8_t port_in_(Machine *m, uint16_t port) {
    if (port <= 0x0F || (port >= 0x80 && port <= 0x8F)) { audio_sync(m); return dma_in(m, port); }
    switch (port) {
    case 0x20: return m->pic_irr;
    case 0x21: return m->pic_imr;
    case 0xA0: case 0xA1: return 0;
    case 0x40: case 0x41: case 0x42: return pit_read(m, port - 0x40);
    case 0x60: return m->kb_data;
    case 0x61: {
        uint8_t v = m->port61 & 0x0F;
        if (fmod(now_us(m), 30.0) < 15.0) v |= 0x10;
        if (m->port61 & 1) {
            double per = pit_period_us(m, 2);
            if (fmod(now_us(m) - m->pit_start_us[2], per) < per / 2) v |= 0x20;
        }
        return v;
    }
    case 0x64: return 0x14;
    case 0x201: return 0xF0;   /* no joystick */
    case 0x388: case 0x38A: return opl_status(m);
    case 0x389: case 0x38B: return 0xFF;
    case 0x330: { if (m->mpu_out_n) { uint8_t v = m->mpu_out[0]; memmove(m->mpu_out, m->mpu_out + 1, 15); m->mpu_out_n--; return v; } return 0xFF; }
    case 0x331: return (uint8_t)(m->mpu_out_n ? 0x3F : 0xBF);   /* bit 6: 0 = ready to write; bit 7: 0 = data waiting */
    case 0x70: case 0x71: return 0;
    }
    if (m->sb_enabled && port >= m->sb_base && port < m->sb_base + 0x10) {
        int reg = port - m->sb_base;
        if (reg == 0 || reg == 2 || reg == 8) return opl_status(m);
        if (reg == 1 || reg == 3 || reg == 9) return 0xFF;
        audio_sync(m);
        return sb_read(m, reg);
    }
    if (port >= 0x3B0 && port <= 0x3DF) return vga_in(m, port);
    machine_logf(m, 2, "IN  %04X\n", port);
    return 0xFF;
}

static void port_out(void *h, uint16_t port, uint8_t v) {
    Machine *m = h;
    io_delay(m, 0.5);
    if (m->log_level >= 5 && (port < 0x3C0 || port > 0x3DF)) machine_logf(m, 5, "out %04X <- %02X @%04X:%04X\n", port, v, m->cpu.op_cs, m->cpu.op_ip);
    if (port <= 0x0F || (port >= 0x80 && port <= 0x8F)) { audio_sync(m); dma_out(m, port, v); return; }
    switch (port) {
    case 0x20:
        if (v & 0x10) { m->pic_icw_step = 1; m->pic_isr = 0; return; }
        if (v == 0x20) pic_eoi(m);
        else if ((v & 0xE0) == 0x60) { m->pic_isr &= (uint8_t)~(1 << (v & 7)); pic_update(m); }
        return;
    case 0x21:
        if (m->pic_icw_step) { if (++m->pic_icw_step > 3) m->pic_icw_step = 0; return; }
        m->pic_imr = v; pic_update(m); return;
    case 0xA0: case 0xA1: return;
    case 0x40: case 0x41: case 0x42: case 0x43: pit_write(m, port, v); return;
    case 0x61: m->port61 = v; m->spk_on = (v & 3) == 3; return;
    case 0x388: m->opl_index[0] = v; return;
    case 0x389: opl_write_data(m, 0, v); return;
    case 0x38A: m->opl_index[1] = v; return;
    case 0x38B: opl_write_data(m, 1, v); return;
    case 0x330:
        /* UART mode, or intelligent mode after "want to send data" (D0h-DFh),
         * which the AIL driver MT32MPU.ADV of the game uses for each message */
        if (m->mpu_uart || m->mpu_wsd) midi_byte(m, v);
        else if (m->mpu_param) m->mpu_param = 0;
        else machine_logf(m, 3, "MPU data %02X while not in UART mode\n", v);
        return;
    case 0x331:
        m->mpu_wsd = m->mpu_param = 0;
        if (v == 0xFF) { m->mpu_uart = 0; m->mpu_out_n = 0; m->mpu_out[m->mpu_out_n++] = 0xFE; }
        else if (m->mpu_uart) return;   /* UART mode: only a reset is a command */
        else if (v == 0x3F) { m->mpu_uart = 1; if (m->mpu_out_n < 16) m->mpu_out[m->mpu_out_n++] = 0xFE; }
        else {
            if (v >= 0xD0 && v <= 0xDF) m->mpu_wsd = 1;
            else if (v >= 0xE0 && v <= 0xEF) m->mpu_param = 1;
            else machine_logf(m, 3, "MPU command %02X\n", v);
            if (m->mpu_out_n < 16) m->mpu_out[m->mpu_out_n++] = 0xFE;
        }
        return;
    case 0x201: case 0x80: return;
    }
    if (m->sb_enabled && port >= m->sb_base && port < m->sb_base + 0x10) {
        int reg = port - m->sb_base;
        if (reg == 0 || reg == 8) { m->opl_index[0] = v; return; }
        if (reg == 1 || reg == 9) { opl_write_data(m, 0, v); return; }
        if (reg == 2) { m->opl_index[1] = v; return; }
        if (reg == 3) { opl_write_data(m, 1, v); return; }
        sb_write(m, reg, v);
        return;
    }
    if (port >= 0x3B0 && port <= 0x3DF) { vga_out(m, port, v); return; }
    machine_logf(m, 2, "OUT %04X,%02X\n", port, v);
}

/* ------------------------------------------------------------------ input */
static void kbq_put(Machine *m, int scancode, int ext, int down) {
    int n = 0;
    uint8_t codes[2];
    if (ext) codes[n++] = 0xE0;
    codes[n++] = (uint8_t)(scancode | (down ? 0 : 0x80));
    for (int i = 0; i < n; i++) {
        if (((m->kbq_tail + 1) & 255) == m->kbq_head) return;
        m->kbq[m->kbq_tail] = codes[i];
        m->kbq_tail = (m->kbq_tail + 1) & 255;
    }
}
void machine_key(Machine *m, int scancode, int ext, int down) {
    if (machine_journal_input_key(m, scancode, ext, down)) return;
    if (machine_keys_key(m, scancode, ext, down)) return;
    int code = scancode | (ext ? 0x100 : 0);
    int modifier = scancode == 0x2A || scancode == 0x36 || scancode == 0x1D || scancode == 0x38 || scancode == 0x3A || scancode == 0x45 || scancode == 0x46;
    if (down && !modifier) { m->typ_code = code; m->typ_next_us = m->time_us + m->typ_delay_us; }
    else if (!down && code == m->typ_code) m->typ_code = 0;
    kbq_put(m, scancode, ext, down);
}

static void mouse_event(Machine *m, uint16_t cond) {
    if (!(m->mouse_cb_mask & cond) || !m->mouse_cb_seg) return;
    m->mouse_cb_cond |= cond;
    m->mouse_cb_pending = 1;
    pic_update(m);
}
static void mouse_clamp(Machine *m) {
    if (m->mouse_x < m->mouse_minx) m->mouse_x = m->mouse_minx;
    if (m->mouse_x > m->mouse_maxx) m->mouse_x = m->mouse_maxx;
    if (m->mouse_y < m->mouse_miny) m->mouse_y = m->mouse_miny;
    if (m->mouse_y > m->mouse_maxy) m->mouse_y = m->mouse_maxy;
}
/* Motion counters (mickeys): BloodNet moves its own pointer one pixel of the
 * 320x200 screen per mickey, so the mickeys follow the position on that
 * screen: the game's pointer then stays under the Windows pointer. */
static void mickeys_to(Machine *m, int gx, int gy) {
    if (gx > m->mouse_gmax_x) gx = m->mouse_gmax_x;
    if (gy > m->mouse_gmax_y) gy = m->mouse_gmax_y;
    m->mouse_mickey_x += gx - m->mouse_gx; m->mouse_mickey_y += gy - m->mouse_gy;
    m->mouse_gx = gx; m->mouse_gy = gy;
}
void machine_mouse_move(Machine *m, int dx, int dy) {
    m->mouse_x += dx; m->mouse_y += dy;
    mouse_clamp(m);
    m->mouse_gfx += dx / 2.0; m->mouse_gfy += dy;
    if (m->mouse_gfx < 0) m->mouse_gfx = 0; if (m->mouse_gfx > 319) m->mouse_gfx = 319;
    if (m->mouse_gfy < 0) m->mouse_gfy = 0; if (m->mouse_gfy > 199) m->mouse_gfy = 199;
    mickeys_to(m, (int)m->mouse_gfx, (int)m->mouse_gfy);
    if (dx || dy) mouse_event(m, 1);
}
void machine_mouse_abs(Machine *m, double fx, double fy) {
    int nx = m->mouse_minx + (int)(fx * (m->mouse_maxx - m->mouse_minx + 1));
    int ny = m->mouse_miny + (int)(fy * (m->mouse_maxy - m->mouse_miny + 1));
    int moved = nx != m->mouse_x || ny != m->mouse_y;
    m->mouse_x = nx; m->mouse_y = ny;
    mouse_clamp(m);
    m->mouse_gfx = fx * 320; m->mouse_gfy = fy * 200;
    int ogx = m->mouse_gx, ogy = m->mouse_gy;
    mickeys_to(m, (int)m->mouse_gfx, (int)m->mouse_gfy);
    if (moved || ogx != m->mouse_gx || ogy != m->mouse_gy) mouse_event(m, 1);
}
void machine_mouse_buttons(Machine *m, int buttons) {
    m->host_buttons = buttons;
    buttons |= m->kbm_buttons;   /* Enter / keypad 5 / Backspace held (keyboard=modern) */
    buttons = machine_keys_buttons(m, buttons);   /* Shift+right / middle: the terrain panel */
    buttons = machine_journal_filter_buttons(m, buttons);
    int old = m->mouse_buttons;
    m->mouse_buttons = buttons;
    uint16_t cond = 0;
    for (int b = 0; b < 3; b++) {
        int was = (old >> b) & 1, is = (buttons >> b) & 1;
        if (is && !was) { m->mouse_press_cnt[b]++; m->mouse_press_x[b] = m->mouse_x; m->mouse_press_y[b] = m->mouse_y; cond |= (uint16_t)(2 << (b * 2)); }
        if (!is && was) { m->mouse_rel_cnt[b]++; m->mouse_rel_x[b] = m->mouse_x; m->mouse_rel_y[b] = m->mouse_y; cond |= (uint16_t)(4 << (b * 2)); }
    }
    if (cond) mouse_event(m, cond);
}

/* ------------------------------------------------------------------ render */
/* Renders lines y0..y1-1 of the picture (all of it: 0, 9999) from the start
 * address 'start' (-1 = the CRTC's current one). */
static int render_lines(Machine *m, uint32_t *rgba, int *w, int *h, int y0, int y1, long start_in) {
    if (m->vmode == 0x13) {
        *w = 320; *h = 200;
        if (!m->planar) {
            const uint8_t *src = m->mem + 0xA0000;
            for (int i = 0; i < 64000; i++) rgba[i] = m->palette_rgba[src[i] & m->dac_mask];
        } else {
            uint32_t start = start_in >= 0 ? (uint32_t)start_in : ((uint32_t)m->crtc[0x0C] << 8) | m->crtc[0x0D];
            uint32_t stride = (uint32_t)m->crtc[0x13] * 2;
            if (!stride) stride = 80;
            int lines = (m->crtc[9] & 0x1F) ? 200 : 400;
            *h = lines;
            if (y1 > lines) y1 = lines;
            for (int y = y0; y < y1; y++)
                for (int x = 0; x < 320; x++) {
                    uint32_t off = (start + y * stride + (x >> 2)) & 0xFFFF;
                    rgba[y * 320 + x] = m->palette_rgba[m->vram[(x & 3) * 65536 + off] & m->dac_mask];
                }
        }
        return 1;
    }
    if (m->vmode == 0x0D || m->vmode == 0x0E || m->vmode == 0x10 || m->vmode == 0x12) {
        int W = m->vmode == 0x0D ? 320 : 640;
        int H = m->vmode == 0x12 ? 480 : (m->vmode == 0x10 ? 350 : 200);
        *w = W; *h = H;
        uint32_t start = start_in >= 0 ? (uint32_t)start_in : ((uint32_t)m->crtc[0x0C] << 8) | m->crtc[0x0D];
        uint32_t stride = W / 8;
        if (y1 > H) y1 = H;
        for (int y = y0; y < y1; y++)
            for (int x = 0; x < W; x++) {
                uint32_t off = (start + y * stride + (x >> 3)) & 0xFFFF;
                int bit = 7 - (x & 7), ci = 0;
                for (int p = 0; p < 4; p++) ci |= ((m->vram[p * 65536 + off] >> bit) & 1) << p;
                rgba[y * W + x] = m->palette_rgba[m->attr[ci] & 0x3F];
            }
        return 1;
    }
    /* text mode 80x25 with the 8x8 font -> 640x200 */
    *w = 640; *h = 200;
    if (y0 > 0) return 1;
    static const uint8_t ega[16][3] = {
        {0,0,0},{0,0,42},{0,42,0},{0,42,42},{42,0,0},{42,0,42},{42,21,0},{42,42,42},
        {21,21,21},{21,21,63},{21,63,21},{21,63,63},{63,21,21},{63,21,63},{63,63,21},{63,63,63}};
    for (int row = 0; row < 25; row++)
        for (int col = 0; col < 80; col++) {
            uint8_t ch = m->mem[0xB8000 + (row * 80 + col) * 2];
            uint8_t at = m->mem[0xB8000 + (row * 80 + col) * 2 + 1];
            for (int yy = 0; yy < 8; yy++) {
                uint8_t bits = font8x8[ch][yy];
                for (int xx = 0; xx < 8; xx++) {
                    int ci = (bits & (0x80 >> xx)) ? (at & 15) : (at >> 4) & 7;
                    rgba[(row * 8 + yy) * 640 + col * 8 + xx] = 0xFF000000u | ((uint32_t)(ega[ci][2] * 4) << 16) | ((uint32_t)(ega[ci][1] * 4) << 8) | (uint32_t)(ega[ci][0] * 4);
                }
            }
        }
    return 1;
}

static int render_now(Machine *m, uint32_t *rgba, int *w, int *h) { return render_lines(m, rgba, w, h, 0, 9999, -1); }

const uint8_t *machine_font8x8(void) { return &font8x8[0][0]; }


/* The picture as a monitor shows it. As on a VGA card, the start address
 * (the page shown) is taken at the start of the vertical retrace; the lines
 * are then read in DISP_BANDS bands at the time the beam passes them. So a
 * page flip only shows from the next frame on, and what the game draws in a
 * page that is being shown (SHADOW.COM puts the mouse pointer in the page it
 * has just shown, after the retrace) is seen in that frame, as on a real PC. */
#define DISP_BANDS 8
/* SHADOW.COM (CS = INT F8h's segment) draws the pointer at 1D17h: it saves
 * 5 bytes x [377h] rows of the page in segment [336h] from offset [374h]
 * (40 bytes a line) to offset 1F40h of that segment, all four planes, sets
 * [376h] = 1 and draws the sprite ([380h]:[37Eh], x [382h], y [384h]);
 * 1DC6h puts the bytes back. The sprite's own mask says which pixels of the
 * page are the pointer. */
static uint8_t ega_pixel(Machine *m, uint32_t off, int x) {
    int bit = 7 - (x & 7), ci = 0;
    for (int p = 0; p < 4; p++) ci |= ((m->vram[p * 65536 + (off & 0xFFFF)] >> bit) & 1) << p;
    return (uint8_t)ci;
}
static void pointer_capture(Machine *m, int y0, int y1, int band) {
    if (band == 1) m->ptr_h[0] = 0;
    if (m->vmode != 0x0D) return;
    uint32_t vec = m->mem[0xF8 * 4 + 2] | (m->mem[0xF8 * 4 + 3] << 8);
    const uint8_t *cs = m->mem + (vec << 4);
    static const uint8_t sig[] = {0x2E, 0x83, 0x3E, 0x86, 0x03, 0x00};
    if (vec < 0x50 || (vec << 4) + 0x2000 > 0xA0000 || memcmp(cs + 0x1D17, sig, sizeof sig) || !cs[0x376]) return;
    uint16_t seg = (uint16_t)(cs[0x336] | (cs[0x337] << 8));
    if (seg < 0xA000) return;
    uint32_t page = (uint32_t)(seg - 0xA000) << 4;
    if (page != m->disp_start) return;   /* not in the page on the screen */
    uint32_t at = cs[0x374] | (cs[0x375] << 8);
    int rows = cs[0x377], py = (int)(at / 40), px = (int)(at % 40) * 8;
    if (rows > 48) rows = 48;
    /* the sprite (1D97h -> 0E28h): 16 pixels a row, 8 bytes = 4 planes x 2;
     * a pixel is drawn where any plane has a bit (colour 0 = see-through) */
    int sx = (int16_t)(cs[0x382] | (cs[0x383] << 8));
    uint32_t spr = ((uint32_t)(cs[0x380] | (cs[0x381] << 8)) << 4) + (uint32_t)(cs[0x37E] | (cs[0x37F] << 8));
    if (spr + rows * 8 >= 0xA0000) return;
    uint16_t mask[48];
    for (int r = 0; r < rows; r++) {
        const uint8_t *q = m->mem + spr + r * 8;
        mask[r] = (uint16_t)(((q[0] | q[2] | q[4] | q[6]) << 8) | (q[1] | q[3] | q[5] | q[7]));
    }
    if (!m->ptr_h[0]) {
        memset(m->ptr_px[0], 0, sizeof m->ptr_px[0]);
        m->ptr_x[0] = px; m->ptr_y[0] = py;
    } else if (m->ptr_x[0] != px || m->ptr_y[0] != py) return;
    for (int r = 0; r < rows; r++) {
        int y = py + r;
        if (y < y0 || y >= y1 || y >= 200) continue;
        for (int x = 0; x < 40 && px + x < 320; x++) {
            int i = px + x - sx;   /* column in the 16-pixel sprite */
            if (i < 0 || i > 15 || !((mask[r] << i) & 0x8000)) continue;
            uint8_t now = ega_pixel(m, page + at + r * 40 + (x >> 3), x);
            m->ptr_px[0][r * 40 + x] = m->palette_rgba[m->attr[now] & 0x3F] | 0xFF000000u;
        }
        if (r + 1 > m->ptr_h[0]) m->ptr_h[0] = r + 1;
    }
}
static void pointer_paint(Machine *m, uint32_t *rgba, int w, int h) {
    if (w != 320 || h != 200 || m->journal) return;
    for (int r = 0; r < m->ptr_h[1]; r++)
        for (int x = 0; x < 40; x++) {
            uint32_t c = m->ptr_px[1][r * 40 + x];
            int X = m->ptr_x[1] + x, Y = m->ptr_y[1] + r;
            if (c && X < w && Y < h) rgba[Y * w + X] = c;
        }
}
static void display_band(Machine *m, int band) {
    int w, h;
    {
        int lines = 480;   /* the band's share of whatever height the mode has */
        render_lines(m, m->disp_work, &w, &h, 0, 0, (long)m->disp_start);
        lines = h;
        int y0 = (band - 1) * lines / DISP_BANDS, y1 = band * lines / DISP_BANDS;
        render_lines(m, m->disp_work, &w, &h, y0, y1, (long)m->disp_start);
        pointer_capture(m, y0, y1, band);
        if (band == DISP_BANDS) {
            memcpy(m->ptr_px[1], m->ptr_px[0], sizeof m->ptr_px[0]);
            m->ptr_x[1] = m->ptr_x[0]; m->ptr_y[1] = m->ptr_y[0]; m->ptr_h[1] = m->ptr_h[0];   /* the last line is out: the retrace starts, with the next page */
            memcpy(m->disp, m->disp_work, (size_t)w * (size_t)h * 4);
            m->disp_w = w; m->disp_h = h; m->disp_ok = 1;
            m->disp_start = ((uint32_t)m->crtc[0x0C] << 8) | m->crtc[0x0D];
        }
    }
}
/* time at which band b (1..DISP_BANDS) of frame k has been scanned; the
 * last one ends where the next vertical retrace starts */
static double band_time(int64_t k, int b) {
    return (double)(k + 1) * VGA_FRAME_US + b * (VGA_FRAME_US - VGA_RETRACE_US) / DISP_BANDS;
}
static void display_schedule(Machine *m) {
    /* the next band event after now */
    int64_t k = (int64_t)floor(m->time_us / VGA_FRAME_US) - 1;
    for (;;) {
        for (int b = 1; b <= DISP_BANDS; b++) {
            double t = band_time(k, b);
            if (t > m->time_us) { m->disp_next_us = t; m->disp_band = b; return; }
        }
        k++;
    }
}
int machine_raw_render;   /* tests: show the memory as it is now */
int machine_render(Machine *m, uint32_t *rgba, int *w, int *h) {
    if (!m->disp_ok || machine_raw_render) {
        int r = render_now(m, rgba, w, h);
        if (r) { machine_iteminfo_render(m, rgba, *w, *h); machine_heroinfo_render(m, rgba, *w, *h); machine_lore_render(m, rgba, *w, *h); machine_keys_render(m, rgba, *w, *h); machine_journal_render(m, rgba, *w, *h); }
        return r;
    }
    *w = m->disp_w; *h = m->disp_h;
    memcpy(rgba, m->disp, (size_t)m->disp_w * (size_t)m->disp_h * 4);
    machine_iteminfo_render(m, rgba, *w, *h);
    machine_heroinfo_render(m, rgba, *w, *h);
    machine_lore_render(m, rgba, *w, *h);
    machine_keys_render(m, rgba, *w, *h);
    machine_journal_render(m, rgba, *w, *h);
    pointer_paint(m, rgba, *w, *h);
    return 1;
}
/* ------------------------------------------------------------------ run */
static void service_events(Machine *m) {
    if (m->typ_code && m->time_us >= m->typ_next_us) {
        int queued = (m->kbq_tail - m->kbq_head) & 255;
        if (queued < 4) kbq_put(m, m->typ_code & 0xFF, (m->typ_code & 0x100) != 0, 1);
        m->typ_next_us += 1e6 / m->typ_rate_hz;
        if (m->typ_next_us < m->time_us) m->typ_next_us = m->time_us + 1e6 / m->typ_rate_hz;
    }
    while (m->time_us >= m->next_irq0_us) {
        pic_raise(m, 0);
        m->next_irq0_us += pit_period_us(m, 0);
    }
    if (m->kbq_head != m->kbq_tail && m->time_us >= m->kb_next_us &&
        !(m->pic_irr & 2) && !(m->pic_isr & 2)) {
        m->kb_data = m->kbq[m->kbq_head];
        m->kbq_head = (m->kbq_head + 1) & 255;
        pic_raise(m, 1);
        m->kb_next_us = m->time_us + 1000.0;
    }
    sb_sync(m);
}

void machine_run(Machine *m, double us) {
    if (m->journal || m->hx_open) return;   /* the game waits while the journal or the terrain panel is open */
    double end = m->time_us + us;
    CPU *c = &m->cpu;
    while (m->time_us < end && !m->exited) {
        service_events(m);
        machine_journal_tick(m);
        if (m->journal) break;
        machine_amiga_tick(m);
        machine_opl3_tick(m);
        deliver_irq(m);
        double next = end;
        {   /* the monitor: start address at the retrace, then the lines as the beam passes them */
            if (m->disp_next_us <= 0 || m->disp_next_us > m->time_us + VGA_FRAME_US) display_schedule(m);
            if (m->time_us >= m->disp_next_us) { display_band(m, m->disp_band); display_schedule(m); }
            if (m->disp_next_us < next) next = m->disp_next_us;
        }
        if (m->next_irq0_us < next) next = m->next_irq0_us;
        double sbn = sb_next_event(m);
        if (sbn < next) next = sbn > m->time_us ? sbn : m->time_us + 1;
        if (m->kbq_head != m->kbq_tail && m->kb_next_us < next && m->kb_next_us > m->time_us) next = m->kb_next_us;
        if (!c->halted) m->idle_until = 0;
        if (c->halted && m->idle_until > 0) {
            double w = m->idle_until < next ? m->idle_until : next;
            if (w > m->time_us) m->time_us = w;
            if (m->time_us >= m->idle_until) { m->idle_until = 0; c->halted = 0; }
            continue;
        }
        if (c->halted) {
            if (!(c->fl & F_IF)) { machine_logf(m, 0, "CPU halted with interrupts disabled at %04X:%04X\n", c->s[CS], c->ip); m->exited = 1; break; }
            m->time_us = next > m->time_us ? next : m->time_us + 1;
            continue;
        }
        double span = next - m->time_us;
        int n = (int)(span * m->ips);
        if (n < 16) n = 16;
        if (n > 4000) n = 4000;
        m->slice_t0 = m->time_us; m->slice_ic0 = c->icount; m->in_slice = 1;
        m->slice_deadline = next;
        cpu_run(c, n);
        m->time_us = now_us(m);
        m->in_slice = 0;
        if (c->fault) c->fault = 0;
    }
    audio_sync(m);
}

/* ------------------------------------------------------------------ video mode */
static const uint8_t vga_default_16[16][3] = {
    {0,0,0},{0,0,42},{0,42,0},{0,42,42},{42,0,0},{42,0,42},{42,21,0},{42,42,42},
    {21,21,21},{21,21,63},{21,63,21},{21,63,63},{63,21,21},{63,21,63},{63,63,21},{63,63,63}};

void vga_set_mode(Machine *m, int mode, int clear) {
    m->vmode = mode & 0x7F;
    memset(m->seq, 0, sizeof m->seq);
    memset(m->gc, 0, sizeof m->gc);
    m->seq[2] = 0x0F;
    m->seq[4] = (m->vmode == 0x13) ? 0x0E : 0x06;
    m->gc[5] = (m->vmode == 0x13) ? 0x40 : 0x00;
    m->gc[6] = 0x05; m->gc[7] = 0x0F; m->gc[8] = 0xFF;
    memset(m->crtc, 0, sizeof m->crtc);
    m->crtc[0x13] = 0x28;
    m->crtc[0x09] = (m->vmode == 0x13 || m->vmode == 0x0D) ? 0x41 : 0x4F;
    m->crtc[0x14] = 0x40; m->crtc[0x17] = 0xA3;
    for (int i = 0; i < 16; i++) m->attr[i] = (uint8_t)(i < 8 ? (i == 6 ? 0x14 : i) : i + 0x30);
    m->attr[0x10] = (m->vmode == 0x13) ? 0x41 : 0x01;
    m->dac_mask = 0xFF;
    for (int i = 0; i < 64; i++) {
        int r = ((i >> 2) & 1) * 42 + ((i >> 5) & 1) * 21, g = ((i >> 1) & 1) * 42 + ((i >> 4) & 1) * 21, b = (i & 1) * 42 + ((i >> 3) & 1) * 21;
        vga_set_dac(m, i, (uint8_t)r, (uint8_t)g, (uint8_t)b);
    }
    if (m->vmode == 0x13) {
        for (int i = 0; i < 16; i++) vga_set_dac(m, i, vga_default_16[i][0], vga_default_16[i][1], vga_default_16[i][2]);
        for (int i = 16; i < 32; i++) { uint8_t g = (uint8_t)((i - 16) * 63 / 15); vga_set_dac(m, i, g, g, g); }
        for (int i = 32; i < 256; i++) vga_set_dac(m, i, 0, 0, 0);
    }
    if (clear) {
        if (m->vmode == 0x13 || m->vmode >= 0x0D) { memset(m->mem + 0xA0000, 0, 0x10000); memset(m->vram, 0, 4 * 65536); }
        else for (int i = 0; i < 80 * 25; i++) { m->mem[0xB8000 + i * 2] = ' '; m->mem[0xB8000 + i * 2 + 1] = 7; }
    }
    m->planar = -1;
    vga_update_mapping(m);
    m->mem[0x449] = (uint8_t)m->vmode;
    machine_logf(m, 1, "set video mode %02X\n", mode);
}

/* ------------------------------------------------------------------ create */
Machine *machine_create(const MachineConfig *cfg) {
    Machine *m = calloc(1, sizeof *m);
    m->mem = calloc(1, MEM_SIZE);
    m->vram = calloc(4, 65536);
    m->disp = calloc(640 * 480, 4);
    m->disp_work = calloc(640 * 480, 4);
    snprintf(m->hostdir, sizeof m->hostdir, "%s", cfg->hostdir);
    m->log = stderr;
    m->ips = 25.0;
    m->clock_base = (double)time(NULL);
    m->cpu.mem = m->mem;
    m->cpu.host = m;
    m->cpu.in8 = port_in;
    m->cpu.out8 = port_out;
    m->cpu.vga_rd = vga_rd;
    m->cpu.vga_wr = vga_wr;
    cpu_reset(&m->cpu);
    m->pic_imr = 0x00;
    m->pit_rw[0] = 3; m->pit_mode[0] = 3;
    m->next_irq0_us = pit_period_us(m, 0);
    m->typ_rate_hz = 30.0;
    m->jr_auto = 1;
    m->sfx_volume = 25;
    m->am_volume = 50;
    m->am_last_phase = m->am_last_map = -1;
    m->typ_delay_us = 250000.0;
    m->mouse_maxx = 639; m->mouse_maxy = 199;
    m->mouse_x = 320; m->mouse_y = 100;
    m->mouse_gx = 160; m->mouse_gy = 100; m->mouse_gfx = 160; m->mouse_gfy = 100;
    m->mouse_gmax_x = 319; m->mouse_gmax_y = 199;
    m->sb_enabled = 1; m->sb_base = 0x220; m->sb_irq = 7; m->sb_dma = 1; m->sb_tc = 0xA6;
    m->dma_mask = 0x0F;
    m->music_volume = 100;
    m->move_speed = 100;
    m->map_speed = 100;
    m->pathfinding = 3;
    m->keep_facing = 1;
    OPL3_Reset(&m->opl, 44100);
    m->cur_drive = 2;
    hle_init(m);
    vga_set_mode(m, 3, 1);
    if (hle_start(m, cfg->program, cfg->args) != 0) { machine_destroy(m); return NULL; }
    return m;
}

void machine_set_audio_rate(Machine *m, int rate) {
    m->audio_rate = rate;
    OPL3_Reset(&m->opl, (uint32_t)rate);
    m->audio_gen_pos = m->time_us * rate / 1e6;
}

void machine_destroy(Machine *m) {
    if (!m) return;
    for (int i = 0; i < MAX_FILES; i++) if (m->files[i].f) fclose(m->files[i].f);
    if (m->synth) { synth_silence(m->synth, m->time_us); synth_close(m->synth); }
    if (m->op_synth) synth_close(m->op_synth);
    free(m->vram);
    free(m->disp);
    free(m->disp_work);
    free(m->mem);
    free(m);
}
