/* ---- ZWZ.DOS.Enhanced.Core (from BloodNet Enhanced): library interface to the Nuked-SC55 core ----
 * Appended to mcu.cpp (needs its static state). Loads a ROM set from a
 * folder (the layout of DOSBox Staging's soundcanvas-roms: SC-55 files
 * sc55_*.bin, SC-55mk2 files rom1.bin ...), takes MIDI bytes and renders
 * stereo samples at the chip's own rate. */
static short *sc55_out;
static int sc55_out_left, sc55_out_n;
static short sc55_carry[64]; static int sc55_carry_n;

static void sc55_sink(int l, int r)
{
    if (sc55_out_left > 0) {
        sc55_out[sc55_out_n * 2] = (short)l; sc55_out[sc55_out_n * 2 + 1] = (short)r;
        sc55_out_n++; sc55_out_left--;
    } else if (sc55_carry_n < 32) {
        sc55_carry[sc55_carry_n * 2] = (short)l; sc55_carry[sc55_carry_n * 2 + 1] = (short)r;
        sc55_carry_n++;
    }
}

static int sc55_read(const std::string &path, uint8_t *dst, size_t want, size_t *got)
{
    FILE *f = fopen(path.c_str(), "rb");
    if (!f) return 0;
    size_t n = fread(dst, 1, want, f);
    fclose(f);
    if (got) *got = n;
    return got ? n > 0 : n == want;
}

extern "C" int sc55_open(const char *dir, char *err, int errlen)
{
    std::string d(dir);
    std::string p1 = d + "/sc55_rom1.bin";
    FILE *t = fopen(p1.c_str(), "rb");
    int mk1 = t != NULL;
    if (t) fclose(t);
    memset(&mcu, 0, sizeof(mcu_t));
    mcu_mk1 = mk1; mcu_cm300 = 0; mcu_st = 0; mcu_jv880 = 0; mcu_scb55 = 0; mcu_sc155 = 0;
    romset = mk1 ? ROM_SET_MK1 : ROM_SET_MK2;
    const char *n_rom1 = mk1 ? "sc55_rom1.bin" : "rom1.bin", *n_rom2 = mk1 ? "sc55_rom2.bin" : "rom2.bin";
    size_t got = 0;
    if (!sc55_read(d + "/" + n_rom1, rom1, ROM1_SIZE, NULL)) { snprintf(err, errlen, "%s/%s missing", dir, n_rom1); return 0; }
    if (!sc55_read(d + "/" + n_rom2, rom2, ROM2_SIZE, &got) || (got != ROM2_SIZE && got != ROM2_SIZE / 2)) { snprintf(err, errlen, "%s/%s missing", dir, n_rom2); return 0; }
    rom2_mask = (int)got - 1;
    if (mk1) {
        const char *w[3] = {"sc55_waverom1.bin", "sc55_waverom2.bin", "sc55_waverom3.bin"};
        uint8_t *dst[3] = {waverom1, waverom2, waverom3};
        for (int i = 0; i < 3; i++) {
            if (!sc55_read(d + "/" + w[i], tempbuf, 0x100000, NULL)) { snprintf(err, errlen, "%s/%s missing", dir, w[i]); return 0; }
            unscramble(tempbuf, dst[i], 0x100000);
        }
    } else {
        if (!sc55_read(d + "/waverom1.bin", tempbuf, 0x200000, NULL)) { snprintf(err, errlen, "%s/waverom1.bin missing", dir); return 0; }
        unscramble(tempbuf, waverom1, 0x200000);
        if (!sc55_read(d + "/waverom2.bin", tempbuf, 0x100000, NULL)) { snprintf(err, errlen, "%s/waverom2.bin missing", dir); return 0; }
        unscramble(tempbuf, waverom2, 0x100000);
        if (!sc55_read(d + "/rom_sm.bin", sm_rom, ROMSM_SIZE, NULL)) { snprintf(err, errlen, "%s/rom_sm.bin missing", dir); return 0; }
    }
    LCD_Init();
    MCU_Init();
    MCU_PatchROM();
    MCU_Reset();
    SM_Reset();
    PCM_Reset();
    sc55_carry_n = 0;
    return mk1 ? 64000 : 66207;
}

extern "C" void sc55_midi(const unsigned char *b, int n)
{
    for (int i = 0; i < n; i++) MCU_PostUART(b[i]);
}

extern "C" int sc55_render(short *out, int frames)
{
    int n = 0;
    while (sc55_carry_n && n < frames) {
        out[n * 2] = sc55_carry[0]; out[n * 2 + 1] = sc55_carry[1];
        memmove(sc55_carry, sc55_carry + 2, (size_t)(sc55_carry_n - 1) * 2 * sizeof(short));
        sc55_carry_n--; n++;
    }
    sc55_out = out + n * 2; sc55_out_left = frames - n; sc55_out_n = 0;
    while (sc55_out_left > 0) sc55_step();
    return frames;
}
