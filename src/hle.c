/* Shadow Sorcerer Enhanced - BIOS, DOS (with EXEC and a resident SHADOW.COM)
 * and mouse driver implemented on the host. Derived from BloodNet Enhanced,
 * SWOTL Enhanced and Blade Warrior Enhanced. GPL-3.0-or-later. */
#define _DEFAULT_SOURCE
#define _POSIX_C_SOURCE 200809L
#include "hle.h"
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <time.h>
#include <dirent.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#include <io.h>
#define mkdir_host(p) _mkdir(p)
#define strcasecmp _stricmp
#define strncasecmp _strnicmp
#else
#include <unistd.h>
#include <strings.h>
#define mkdir_host(p) mkdir(p, 0755)
#endif

#define STUB_TICK  0x0400
#define STUB_KBD   0x0410
#define STUB_EOI   0x0420
#define STUB_IRET  0x0430
#define STUB_MOUSE 0x0500   /* mouse event handler caller (vector 74h) */
#define MOUSE_PTR  0x0540   /* far pointer to the game's handler */
#define FONT_OFF   0xFA6E

#define MCB_FIRST 0x00C0
#define MEM_TOP   0xA000

/* ----------------------------------------------------------- helpers */
static inline uint8_t rd8(Machine *m, uint16_t s, uint16_t o) { return mem_rb(&m->cpu, cpu_lin(&m->cpu, s, o)); }
static inline uint16_t rd16(Machine *m, uint16_t s, uint16_t o) { return (uint16_t)(rd8(m, s, o) | (rd8(m, s, (uint16_t)(o + 1)) << 8)); }
static inline void wr8(Machine *m, uint16_t s, uint16_t o, uint8_t v) { mem_wb(&m->cpu, cpu_lin(&m->cpu, s, o), v); }
static inline void wr16(Machine *m, uint16_t s, uint16_t o, uint16_t v) { wr8(m, s, o, (uint8_t)v); wr8(m, s, (uint16_t)(o + 1), (uint8_t)(v >> 8)); }
static void rom_w8(Machine *m, uint32_t lin, uint8_t v) { m->mem[lin] = v; }
static void rom_w16(Machine *m, uint32_t lin, uint16_t v) { m->mem[lin] = (uint8_t)v; m->mem[lin + 1] = (uint8_t)(v >> 8); }

#define AXw R16(c, AX)
#define BXw R16(c, BX)
#define CXw R16(c, CX)
#define DXw R16(c, DX)
#define SIw R16(c, SI)
#define DIw R16(c, DI)
#define AL get8l(c, AX)
#define AH get8h(c, AX)
#define BL get8l(c, BX)
#define BH get8h(c, BX)
#define CL get8l(c, CX)
#define CH get8h(c, CX)
#define DL get8l(c, DX)
#define DH get8h(c, DX)

/* flags saved on the stack by INT: SS:SP -> IP, CS, FLAGS */
static void stack_flag(Machine *m, uint16_t flag, int on) {
    CPU *c = &m->cpu;
    uint16_t f = rd16(m, c->s[SS], (uint16_t)(c->r[SP] + 4));
    f = on ? (f | flag) : (f & (uint16_t)~flag);
    wr16(m, c->s[SS], (uint16_t)(c->r[SP] + 4), f);
}
static void set_cf(Machine *m, int on) { stack_flag(m, F_CF, on); }
static void dos_error(Machine *m, uint16_t err) { set16(&m->cpu, AX, err); m->last_error = err; set_cf(m, 1); }
/* re-execute the trap later (blocking call) */
static void block_retry(Machine *m) {
    CPU *c = &m->cpu;
    c->ip -= 2;
    c->fl |= F_IF;
    c->halted = 1;
}
static void read_asciiz(Machine *m, uint16_t s, uint16_t o, char *out, size_t n) {
    size_t i = 0;
    for (; i + 1 < n; i++) {
        char ch = (char)rd8(m, s, (uint16_t)(o + i));
        if (!ch) break;
        out[i] = ch;
    }
    out[i] = 0;
}

/* ----------------------------------------------------------- paths and drives */
/* DOS path -> drive and canonical path (upper case, '\\' separated, no
 * leading '\\'). Returns 0, or a DOS error code. */
static int dos_canon(Machine *m, const char *in, int *drive, char *out, size_t n) {
    int d = m->cur_drive;
    const char *p = in;
    while (*p == ' ') p++;
    if (p[0] && p[1] == ':') {
        if (!isalpha((unsigned char)p[0])) return 15;
        d = toupper((unsigned char)p[0]) - 'A'; p += 2;
    }
    if (d != 2) return 15;
    char tmp[300];
    if (*p == '\\' || *p == '/') snprintf(tmp, sizeof tmp, "%s", p + 1);
    else if (m->cwd[d][0]) snprintf(tmp, sizeof tmp, "%s\\%s", m->cwd[d], p);
    else snprintf(tmp, sizeof tmp, "%s", p);
    char comps[16][16]; int nc = 0;
    char *tok = tmp;
    for (;;) {
        char *q = tok;
        while (*q && *q != '\\' && *q != '/') q++;
        char save = *q; *q = 0;
        if (*tok && strcmp(tok, ".")) {
            if (!strcmp(tok, "..")) { if (nc) nc--; }
            else if (nc < 16) {
                int k = 0;
                for (const char *s = tok; *s && k < 15; s++) if (*s != ' ') comps[nc][k++] = (char)toupper((unsigned char)*s);
                comps[nc][k] = 0;
                if (k) nc++;
            }
        }
        if (!save) break;
        tok = q + 1;
    }
    out[0] = 0;
    for (int i = 0; i < nc; i++) {
        size_t l = strlen(out);
        snprintf(out + l, n - l, "%s%s", i ? "\\" : "", comps[i]);
    }
    *drive = d;
    return 0;
}

/* drive C: canonical path -> host path; components are matched without
 * regard to case. *exists = the last component exists. -1 = a directory is missing. */
static int host_path_in(const char *base, const char *canon, char *out, size_t outsz, int *exists, int mk) {
    snprintf(out, outsz, "%s", base);
    if (exists) *exists = 1;
    const char *p = canon;
    while (*p) {
        char comp[64]; int k = 0;
        while (*p && *p != '\\' && k < 63) comp[k++] = *p++;
        comp[k] = 0;
        int last = !*p;
        if (*p == '\\') p++;
        char found[256] = "";
        DIR *dir = opendir(out);
        if (dir) {
            struct dirent *de;
            while ((de = readdir(dir))) if (!strcasecmp(de->d_name, comp)) { snprintf(found, sizeof found, "%s", de->d_name); break; }
            closedir(dir);
        }
        size_t l = strlen(out);
        if (!found[0]) {
            if (exists) *exists = 0;
            snprintf(out + l, outsz - l, "/%s", comp);
            if (!last) {
                if (!mk || mkdir_host(out)) return -1;   /* mk: make missing folders */
                if (exists) *exists = 1;
            }
        } else snprintf(out + l, outsz - l, "/%s", found);
    }
    return 0;
}

/* Drive C: is the game folder. */
static int host_path(Machine *m, const char *canon, char *out, size_t outsz, int *exists) {
    return host_path_in(m->hostdir, canon, out, outsz, exists, 0);
}

static int is_device(const char *canon) {
    const char *b = strrchr(canon, '\\'); b = b ? b + 1 : canon;
    return !strcmp(b, "NUL") || !strcmp(b, "CON");
}

/* ----------------------------------------------------------- files */
static int file_alloc(Machine *m) {
    for (int i = 5; i < MAX_FILES; i++) if (!m->files[i].used) return i;
    return -1;
}

/* open (mode 0 read, 1 write, 2 rw) or create; returns handle or -error */
static int file_open(Machine *m, const char *path, int mode, int create, int excl) {
    int drive; char canon[260];
    int e = dos_canon(m, path, &drive, canon, sizeof canon);
    if (e) return -3;
    int h = file_alloc(m);
    if (h < 0) return -4;
    DosFile *f = &m->files[h];
    memset(f, 0, sizeof *f);
    if (is_device(canon)) {
        f->used = 1; f->device = 1; f->refs = 1; f->owner = m->psp_seg;
        snprintf(f->name, sizeof f->name, "%s", canon);
        machine_logf(m, 1, "open device '%s' -> %d\n", canon, h);
        return h;
    }
    char host[1400]; int exists;
    if (host_path(m, canon, host, sizeof host, &exists)) return -3;
    FILE *fp;
    if (!create) {
        if (!exists) { machine_logf(m, 1, "open '%s' -> not found\n", path); return -2; }
        struct stat st;
        if (!stat(host, &st) && S_ISDIR(st.st_mode)) return -5;
        fp = fopen(host, mode == 0 ? "rb" : "r+b");
        if (!fp && mode != 0) fp = fopen(host, "rb");
    } else {
        if (excl && exists) return -80;
        fp = fopen(host, "w+b");
    }
    if (!fp) return create ? -5 : -2;
    f->used = 1; f->f = fp; f->refs = 1; f->owner = m->psp_seg;
    snprintf(f->name, sizeof f->name, "%c:\\%s", 'A' + drive, canon);
    const char *base = strrchr(canon, '\\') ? strrchr(canon, '\\') + 1 : canon;
    if (strlen(base) == 12 && !strncasecmp(base, "SAVEGAME._", 10) && base[11] == '_') {   /* SAVEGAME._A_ */
        f->savegame = 1; snprintf(f->host, sizeof f->host, "%s", host); }
    machine_logf(m, 1, "%s '%s' -> %d\n", create ? "create" : "open", path, h);
    return h;
}

static void file_close(Machine *m, int h) {
    DosFile *f = &m->files[h];
    if (!f->used) return;
    if (--f->refs <= 0) {
        if (f->f) fclose(f->f);
        if (f->savegame && f->nwritten >= 1024) machine_journal_savegame_written(m, f->host);
        else if (f->savegame && f->nread >= 1024) machine_journal_savegame_read(m, f->host);
        memset(f, 0, sizeof *f);
    }
    else { f->used = 1; }
}

/* handles 0-4 are the standard devices */
static DosFile *file_get(Machine *m, int h) {
    if (h < 0 || h >= MAX_FILES || !m->files[h].used) return NULL;
    return &m->files[h];
}

/* ----------------------------------------------------------- memory (MCB) */
static void mcb_set(Machine *m, uint16_t seg, char type, uint16_t owner, uint16_t size) {
    wr8(m, seg, 0, (uint8_t)type); wr16(m, seg, 1, owner); wr16(m, seg, 3, size);
}
static void mcb_coalesce(Machine *m) {
    uint16_t seg = MCB_FIRST;
    for (int guard = 0; guard < 4096; guard++) {
        char type = (char)rd8(m, seg, 0);
        uint16_t owner = rd16(m, seg, 1), size = rd16(m, seg, 3);
        if (type == 'Z') break;
        if (type != 'M') { machine_logf(m, 0, "MCB chain broken at %04X\n", seg); break; }
        uint16_t next = (uint16_t)(seg + size + 1);
        if (!owner && rd16(m, next, 1) == 0 && (rd8(m, next, 0) == 'M' || rd8(m, next, 0) == 'Z')) {
            char ntype = (char)rd8(m, next, 0);
            mcb_set(m, seg, ntype, 0, (uint16_t)(size + rd16(m, next, 3) + 1));
            continue;
        }
        seg = next;
    }
}
static uint16_t mcb_alloc(Machine *m, uint16_t paras, uint16_t owner, uint16_t *largest) {
    mcb_coalesce(m);
    uint16_t seg = MCB_FIRST;
    *largest = 0;
    for (int guard = 0; guard < 4096; guard++) {
        char type = (char)rd8(m, seg, 0);
        uint16_t own = rd16(m, seg, 1), size = rd16(m, seg, 3);
        if (!own) {
            if (size > *largest) *largest = size;
            if (size >= paras) {
                if (size > paras) {
                    uint16_t nseg = (uint16_t)(seg + paras + 1);
                    mcb_set(m, nseg, type, 0, (uint16_t)(size - paras - 1));
                    mcb_set(m, seg, 'M', owner, paras);
                } else mcb_set(m, seg, type, owner, size);
                return (uint16_t)(seg + 1);
            }
        }
        if (type == 'Z') break;
        seg = (uint16_t)(seg + size + 1);
    }
    return 0;
}
static int mcb_free(Machine *m, uint16_t seg) {
    uint16_t mcb = (uint16_t)(seg - 1);
    char t = (char)rd8(m, mcb, 0);
    if (t != 'M' && t != 'Z') return -1;
    wr16(m, mcb, 1, 0);
    mcb_coalesce(m);
    return 0;
}
static void mcb_free_owner(Machine *m, uint16_t owner) {
    uint16_t seg = MCB_FIRST;
    for (int guard = 0; guard < 4096; guard++) {
        char type = (char)rd8(m, seg, 0);
        uint16_t own = rd16(m, seg, 1), size = rd16(m, seg, 3);
        if (own == owner) wr16(m, seg, 1, 0);
        if (type == 'Z') break;
        seg = (uint16_t)(seg + size + 1);
    }
    mcb_coalesce(m);
}
static int mcb_resize(Machine *m, uint16_t seg, uint16_t paras, uint16_t *maxp) {
    uint16_t mcb = (uint16_t)(seg - 1);
    char t = (char)rd8(m, mcb, 0);
    if (t != 'M' && t != 'Z') return 9;
    mcb_coalesce(m);
    uint16_t size = rd16(m, mcb, 3), owner = rd16(m, mcb, 1);
    if (paras <= size) {
        if (paras < size) {
            uint16_t nseg = (uint16_t)(mcb + paras + 1);
            mcb_set(m, nseg, t, 0, (uint16_t)(size - paras - 1));
            mcb_set(m, mcb, 'M', owner, paras);
            mcb_coalesce(m);
        }
        return 0;
    }
    uint16_t avail = size;
    if (t == 'M') {
        uint16_t next = (uint16_t)(mcb + size + 1);
        if (rd16(m, next, 1) == 0) avail = (uint16_t)(size + rd16(m, next, 3) + 1);
    }
    if (paras > avail) { *maxp = avail; return 8; }
    uint16_t next = (uint16_t)(mcb + size + 1);
    char ntype = t == 'M' ? (char)rd8(m, next, 0) : 'Z';
    uint16_t total = avail;
    if (total - paras >= 1) {
        mcb_set(m, mcb, 'M', owner, paras);
        mcb_set(m, (uint16_t)(mcb + paras + 1), ntype, 0, (uint16_t)(total - paras - 1));
    } else mcb_set(m, mcb, ntype, owner, total);
    return 0;
}

/* ----------------------------------------------------------- keyboard */
static const char kb_norm[0x3A] = {
    0, 27, '1','2','3','4','5','6','7','8','9','0','-','=', 8, 9,
    'q','w','e','r','t','y','u','i','o','p','[',']', 13, 0,
    'a','s','d','f','g','h','j','k','l',';','\'','`', 0, '\\',
    'z','x','c','v','b','n','m',',','.','/', 0, '*', 0, ' '};
static const char kb_shift[0x3A] = {
    0, 27, '!','@','#','$','%','^','&','*','(',')','_','+', 8, 0,
    'Q','W','E','R','T','Y','U','I','O','P','{','}', 13, 0,
    'A','S','D','F','G','H','J','K','L',':','"','~', 0, '|',
    'Z','X','C','V','B','N','M','<','>','?', 0, '*', 0, ' '};

static void kb_push(Machine *m, uint16_t code) {
    uint16_t head = rd16(m, 0x40, 0x1A), tail = rd16(m, 0x40, 0x1C);
    uint16_t nt = (uint16_t)(tail + 2);
    if (nt >= 0x3E) nt = 0x1E;
    if (nt == head) return;
    wr16(m, 0x40, tail, code);
    wr16(m, 0x40, 0x1C, nt);
}

static void bios_kbd_irq(Machine *m) {
    uint8_t sc = m->kb_data;
    if (sc == 0xE0) { m->kb_prefix_e0 = 1; return; }
    int ext = m->kb_prefix_e0; m->kb_prefix_e0 = 0;
    int brk = sc & 0x80; uint8_t k = sc & 0x7F;
    uint8_t fl = rd8(m, 0x40, 0x17);
    uint8_t bit = 0;
    switch (k) {
    case 0x2A: if (!ext) bit = 0x02; break;
    case 0x36: bit = 0x01; break;
    case 0x1D: bit = 0x04; break;
    case 0x38: bit = 0x08; break;
    }
    if (bit) { fl = brk ? (uint8_t)(fl & ~bit) : (uint8_t)(fl | bit); wr8(m, 0x40, 0x17, fl); return; }
    if (k == 0x3A || k == 0x45 || k == 0x46) {
        if (!brk) { uint8_t t = k == 0x3A ? 0x40 : (k == 0x45 ? 0x20 : 0x10); wr8(m, 0x40, 0x17, fl ^ t); }
        return;
    }
    if (brk) return;
    int shift = fl & 3, ctrl = fl & 4, alt = fl & 8, caps = fl & 0x40;
    uint8_t ascii = 0, scan = k;
    if (k >= 0x3B && k <= 0x44) {
        if (alt) scan = (uint8_t)(k - 0x3B + 0x68);
        else if (ctrl) scan = (uint8_t)(k - 0x3B + 0x5E);
        else if (shift) scan = (uint8_t)(k - 0x3B + 0x54);
    } else if (k == 0x57 || k == 0x58) {
        scan = (uint8_t)(k == 0x57 ? 0x85 : 0x86);
    } else if (k >= 0x47 && k <= 0x53) {
        if (ext || !(fl & 0x20)) {
            ascii = 0;
            if (!ext && k == 0x4A) ascii = '-';
            else if (!ext && k == 0x4E) ascii = '+';
        } else {
            static const char np[] = "789-456+1230.";
            ascii = (uint8_t)np[k - 0x47];
        }
    } else if (k < 0x3A) {
        if (alt) {
            ascii = 0;
            if (k >= 0x02 && k <= 0x0D) scan = (uint8_t)(k - 0x02 + 0x78);
        } else if (ctrl) {
            char ch = kb_norm[k];
            if (ch >= 'a' && ch <= 'z') ascii = (uint8_t)(ch - 'a' + 1);
            else if (k == 0x1C) ascii = 10;
            else if (k == 0x0E) ascii = 127;
            else if (k == 0x01) ascii = 27;
            else return;
        } else {
            char ch = shift ? kb_shift[k] : kb_norm[k];
            if (caps && isalpha((unsigned char)ch)) ch = (char)(shift ? tolower((unsigned char)ch) : toupper((unsigned char)ch));
            ascii = (uint8_t)ch;
            if (ext && k == 0x35) ascii = '/';
            if (ext && k == 0x1C) ascii = 13;
        }
    } else return;
    kb_push(m, (uint16_t)((scan << 8) | ascii));
}

/* ----------------------------------------------------------- INT 10h */
static void tty_out(Machine *m, uint8_t ch) {
    int col = rd8(m, 0x40, 0x50), row = rd8(m, 0x40, 0x51);
    if (ch == 13) col = 0;
    else if (ch == 10) row++;
    else if (ch == 8) { if (col) col--; }
    else if (ch == 7) {}
    else {
        if (m->vmode < 4 || m->vmode == 7) m->mem[0xB8000 + (row * 80 + col) * 2] = ch;
        else if (m->vmode == 0x13 && !m->planar) {
            const uint8_t *font = machine_font8x8() + ch * 8;
            for (int y = 0; y < 8; y++)
                for (int x = 0; x < 8; x++)
                    m->mem[0xA0000 + (row * 8 + y) * 320 + col * 8 + x] = (font[y] & (0x80 >> x)) ? 15 : 0;
        }
        col++;
        if (col >= (m->vmode == 0x13 ? 40 : 80)) { col = 0; row++; }
    }
    if (row >= 25) {
        row = 24;
        if (m->vmode < 4) {
            memmove(m->mem + 0xB8000, m->mem + 0xB8000 + 160, 160 * 24);
            for (int i = 0; i < 80; i++) { m->mem[0xB8000 + 24 * 160 + i * 2] = ' '; m->mem[0xB8000 + 24 * 160 + i * 2 + 1] = 7; }
        }
    }
    wr8(m, 0x40, 0x50, (uint8_t)col); wr8(m, 0x40, 0x51, (uint8_t)row);
}

static void int10(Machine *m) {
    CPU *c = &m->cpu;
    machine_logf(m, 2, "int10 AX=%04X BX=%04X\n", AXw, BXw);
    switch (AH) {
    case 0x00: vga_set_mode(m, AL, !(AL & 0x80)); break;
    case 0x01: break;
    case 0x02: wr8(m, 0x40, 0x50, DL); wr8(m, 0x40, 0x51, DH); break;
    case 0x03: set8l(c, DX, rd8(m, 0x40, 0x50)); set8h(c, DX, rd8(m, 0x40, 0x51)); set16(c, CX, 0x0607); break;
    case 0x05: {   /* select the display page: mode 0Dh has eight pages of 2000h bytes */
        uint16_t size = m->vmode == 0x0D ? 0x2000 : m->vmode == 0x0E ? 0x4000 : m->vmode == 0x10 ? 0x8000 : m->vmode < 4 ? 0x1000 : 0;
        if (AL < 8 && size) {
            uint16_t st = (uint16_t)(AL * size / (m->vmode < 4 ? 2 : 1));
            m->crtc[0x0C] = (uint8_t)(st >> 8); m->crtc[0x0D] = (uint8_t)st; m->flip_count++;
            wr8(m, 0x40, 0x62, AL); wr16(m, 0x40, 0x4E, (uint16_t)(AL * size));
        }
        break;
    }
    case 0x06: case 0x07:
        if (m->vmode < 4) {
            int lines = AL, top = CH, left = CL, bot = DH, right = DL; uint8_t attr = BH;
            if (bot > 24) bot = 24;
            if (right > 79) right = 79;
            if (!lines || lines > bot - top) lines = bot - top + 1;
            for (int n = 0; n < lines; n++) {
                if (AH == 6) for (int r = top; r < bot; r++) for (int col = left; col <= right; col++) { m->mem[0xB8000 + (r * 80 + col) * 2] = m->mem[0xB8000 + ((r + 1) * 80 + col) * 2]; m->mem[0xB8000 + (r * 80 + col) * 2 + 1] = m->mem[0xB8000 + ((r + 1) * 80 + col) * 2 + 1]; }
                else for (int r = bot; r > top; r--) for (int col = left; col <= right; col++) { m->mem[0xB8000 + (r * 80 + col) * 2] = m->mem[0xB8000 + ((r - 1) * 80 + col) * 2]; m->mem[0xB8000 + (r * 80 + col) * 2 + 1] = m->mem[0xB8000 + ((r - 1) * 80 + col) * 2 + 1]; }
                int clr = AH == 6 ? bot : top;
                for (int col = left; col <= right; col++) { m->mem[0xB8000 + (clr * 80 + col) * 2] = ' '; m->mem[0xB8000 + (clr * 80 + col) * 2 + 1] = attr; }
            }
        }
        break;
    case 0x08: {
        int col = rd8(m, 0x40, 0x50), row = rd8(m, 0x40, 0x51);
        set16(c, AX, m->vmode < 4 ? rd16(m, 0xB800, (uint16_t)((row * 80 + col) * 2)) : 0);
        break;
    }
    case 0x09: case 0x0A: {
        int col = rd8(m, 0x40, 0x50), row = rd8(m, 0x40, 0x51);
        for (int i = 0; i < CXw && col + i < 80; i++) {
            if (m->vmode < 4) {
                m->mem[0xB8000 + (row * 80 + col + i) * 2] = AL;
                if (AH == 9) m->mem[0xB8000 + (row * 80 + col + i) * 2 + 1] = BL;
            }
        }
        break;
    }
    case 0x0C: if (m->vmode == 0x13 && !m->planar && CXw < 320 && DXw < 200) m->mem[0xA0000 + DXw * 320 + CXw] = AL; break;
    case 0x0D: if (m->vmode == 0x13 && !m->planar && CXw < 320 && DXw < 200) set8l(c, AX, m->mem[0xA0000 + DXw * 320 + CXw]); break;
    case 0x0E: tty_out(m, AL); break;
    case 0x0F: set8l(c, AX, (uint8_t)m->vmode); set8h(c, AX, m->vmode == 0x13 ? 40 : 80); set8h(c, BX, 0); break;
    case 0x10:
        switch (AL) {
        case 0x00: if (BL < 16) m->attr[BL] = BH; break;
        case 0x01: m->attr[0x11] = BH; break;
        case 0x02: for (int i = 0; i < 17; i++) m->attr[i] = rd8(m, c->s[ES], (uint16_t)(DXw + i)); break;
        case 0x03: break;
        case 0x07: set8h(c, BX, m->attr[BL & 31]); break;
        case 0x10: m->stat_dac++; vga_set_dac(m, BL, DH, CH, CL); break;
        case 0x12:
            m->stat_dac++;
            for (int i = 0; i < CXw; i++) {
                uint16_t o = (uint16_t)(DXw + i * 3);
                vga_set_dac(m, (BXw + i) & 255, rd8(m, c->s[ES], o), rd8(m, c->s[ES], (uint16_t)(o + 1)), rd8(m, c->s[ES], (uint16_t)(o + 2)));
            }
            break;
        case 0x15: set8h(c, DX, m->dac[BL][0]); set8h(c, CX, m->dac[BL][1]); set8l(c, CX, m->dac[BL][2]); break;
        case 0x17:
            for (int i = 0; i < CXw; i++) {
                uint16_t o = (uint16_t)(DXw + i * 3);
                int idx = (BXw + i) & 255;
                wr8(m, c->s[ES], o, m->dac[idx][0]); wr8(m, c->s[ES], (uint16_t)(o + 1), m->dac[idx][1]); wr8(m, c->s[ES], (uint16_t)(o + 2), m->dac[idx][2]);
            }
            break;
        case 0x1A: set16(c, BX, 0); break;
        default: machine_logf(m, 1, "int10 AX=%04X unhandled\n", AXw); break;
        }
        break;
    case 0x11:
        if (AL == 0x30) { c->s[ES] = ROM_SEG; set16(c, BP, FONT_OFF); set16(c, CX, 8); set8l(c, DX, 24); }
        break;
    case 0x12:
        if (BL == 0x10) { set8h(c, BX, 0); set8l(c, BX, 3); set16(c, CX, 0x0009); }
        break;
    case 0x1A:
        if (AL == 0) { set8l(c, AX, 0x1A); set16(c, BX, 0x0008); }
        break;
    case 0x1B: case 0x1C: set8l(c, AX, 0); break;
    case 0x4F: set16(c, AX, 0x0100); break;   /* no VESA BIOS */
    default: machine_logf(m, 1, "int10 AH=%02X unhandled\n", AH); break;
    }
}

/* ----------------------------------------------------------- INT 16h */
static void int16(Machine *m) {
    CPU *c = &m->cpu;
    uint16_t head = rd16(m, 0x40, 0x1A), tail = rd16(m, 0x40, 0x1C);
    switch (AH) {
    case 0x00: case 0x10: {
        if (head == tail) { m->kb_wait_us = m->time_us; block_retry(m); return; }
        uint16_t k = rd16(m, 0x40, head);
        head = (uint16_t)(head + 2); if (head >= 0x3E) head = 0x1E;
        wr16(m, 0x40, 0x1A, head);
        if (AH == 0x00 && (k & 0xFF) == 0xE0) k &= 0xFF00;
        set16(c, AX, k);
        break;
    }
    case 0x01: case 0x11:
        if (head == tail) stack_flag(m, F_ZF, 1);
        else { uint16_t k = rd16(m, 0x40, head); if (AH == 1 && (k & 0xFF) == 0xE0) k &= 0xFF00; set16(c, AX, k); stack_flag(m, F_ZF, 0); }
        break;
    case 0x02: case 0x12: set8l(c, AX, rd8(m, 0x40, 0x17)); if (AH == 0x12) set8h(c, AX, 0); break;
    case 0x03: break;
    case 0x05: kb_push(m, CXw); set8l(c, AX, 0); break;
    default: machine_logf(m, 1, "int16 AH=%02X unhandled\n", AH); break;
    }
}

/* ----------------------------------------------------------- INT 33h */
static void int33(Machine *m) {
    CPU *c = &m->cpu;
    uint16_t fn = AXw;
    if (fn == 3 || fn == 5 || fn == 6 || fn == 0x0B) m->mouse_last_poll_us = m->time_us;
    else machine_logf(m, 1, "int33 AX=%04X BX=%04X CX=%04X DX=%04X\n", AXw, BXw, CXw, DXw);
    switch (fn) {
    case 0x00: case 0x21:
        set16(c, AX, 0xFFFF); set16(c, BX, 2);
        m->mouse_shown = 0; m->mouse_minx = 0; m->mouse_maxx = 639; m->mouse_miny = 0; m->mouse_maxy = 199;
        m->mouse_x = 320; m->mouse_y = 100;
        m->mouse_cb_mask = 0; m->mouse_cb_seg = m->mouse_cb_off = 0;
        break;
    case 0x01: if (m->mouse_shown < 0) m->mouse_shown++; if (m->mouse_shown == 0) m->mouse_shown = 1; break;
    case 0x02: m->mouse_shown--; if (m->mouse_shown == 0) m->mouse_shown = -1; break;
    case 0x03: set16(c, BX, (uint16_t)m->mouse_buttons); set16(c, CX, (uint16_t)m->mouse_x); set16(c, DX, (uint16_t)m->mouse_y); break;
    case 0x04: m->mouse_x = (int16_t)CXw; m->mouse_y = (int16_t)DXw; break;
    case 0x05: { int b = BXw & 3; set16(c, AX, (uint16_t)m->mouse_buttons); set16(c, BX, (uint16_t)m->mouse_press_cnt[b]); set16(c, CX, (uint16_t)m->mouse_press_x[b]); set16(c, DX, (uint16_t)m->mouse_press_y[b]); m->mouse_press_cnt[b] = 0; break; }
    case 0x06: { int b = BXw & 3; set16(c, AX, (uint16_t)m->mouse_buttons); set16(c, BX, (uint16_t)m->mouse_rel_cnt[b]); set16(c, CX, (uint16_t)m->mouse_rel_x[b]); set16(c, DX, (uint16_t)m->mouse_rel_y[b]); m->mouse_rel_cnt[b] = 0; break; }
    case 0x07: m->mouse_minx = (int16_t)CXw; m->mouse_maxx = (int16_t)DXw; if (m->mouse_minx > m->mouse_maxx) { int t = m->mouse_minx; m->mouse_minx = m->mouse_maxx; m->mouse_maxx = t; } break;
    case 0x08: m->mouse_miny = (int16_t)CXw; m->mouse_maxy = (int16_t)DXw; if (m->mouse_miny > m->mouse_maxy) { int t = m->mouse_miny; m->mouse_miny = m->mouse_maxy; m->mouse_maxy = t; } break;
    case 0x0B:
        set16(c, CX, (uint16_t)m->mouse_mickey_x); set16(c, DX, (uint16_t)m->mouse_mickey_y); m->mouse_mickey_x = m->mouse_mickey_y = 0;
        if (m->mouse_resync == 2) {   /* now from the corner to the position */
            m->mouse_resync = 0;
            m->mouse_mickey_x = m->mouse_gx; m->mouse_mickey_y = m->mouse_gy;
            m->mouse_cb_cond |= 1; m->mouse_cb_pending = 1;
        }
        break;
    case 0x0C:
        m->mouse_cb_mask = CXw; m->mouse_cb_seg = c->s[ES]; m->mouse_cb_off = DXw;
        if (CXw & 1) { m->mouse_resync = 1; m->mouse_cb_cond |= 1; m->mouse_cb_pending = 1; }
        rom_w16(m, 0xF0000 + MOUSE_PTR, DXw); rom_w16(m, 0xF0000 + MOUSE_PTR + 2, c->s[ES]);
        break;
    case 0x14: {
        uint16_t om = m->mouse_cb_mask, os = m->mouse_cb_seg, oo = m->mouse_cb_off;
        m->mouse_cb_mask = CXw; m->mouse_cb_seg = c->s[ES]; m->mouse_cb_off = DXw;
        rom_w16(m, 0xF0000 + MOUSE_PTR, DXw); rom_w16(m, 0xF0000 + MOUSE_PTR + 2, c->s[ES]);
        set16(c, CX, om); c->s[ES] = os; set16(c, DX, oo);
        break;
    }
    case 0x0F: case 0x13: case 0x1A: case 0x1D: break;
    case 0x15: set16(c, BX, 64); break;
    case 0x24: set16(c, BX, 0x0626); set16(c, CX, 0x0400); break;
    default: machine_logf(m, 1, "int33 AX=%04X unhandled\n", AXw); break;
    }
}

/* mouse event handler: the ROM stub calls HLE F0 (load registers) before
 * the far call and F1 (done) after it */
static void mouse_cb_enter(Machine *m) {
    CPU *c = &m->cpu;
    uint16_t cond = m->mouse_cb_cond;
    m->mouse_cb_cond = 0; m->mouse_cb_pending = 0;
    machine_logf(m, 2, "mouse handler %04X:%04X cond %02X at %d,%d buttons %d\n", m->mouse_cb_seg, m->mouse_cb_off, cond, m->mouse_x, m->mouse_y, m->mouse_buttons);
    set16(c, AX, cond); set16(c, BX, (uint16_t)m->mouse_buttons);
    set16(c, CX, (uint16_t)m->mouse_x); set16(c, DX, (uint16_t)m->mouse_y);
    /* SI = horizontal, DI = vertical motion (mickeys), as BloodNet reads them.
     * BloodNet's mouse code (the same in all its programs) moves its own
     * pointer by the mickeys and sometimes places it itself. When that code
     * is recognised, the mickeys are the distance from the game's pointer to
     * the Windows pointer, so the two always stay together. */
    int16_t mx = (int16_t)m->mouse_mickey_x, my = (int16_t)m->mouse_mickey_y;
    uint32_t h = ((uint32_t)m->mouse_cb_seg << 4) + m->mouse_cb_off;
    const uint8_t *p = m->mem + h;
    if (h + 0x30 < 0xA0000 && p[0x08] == 0xB8 && p[0x0B] == 0x8E && p[0x0C] == 0xD8 && p[0x24] == 0x9A) {
        uint16_t ds = (uint16_t)(p[0x09] | (p[0x0A] << 8));
        uint32_t t = ((uint32_t)(p[0x27] | (p[0x28] << 8)) << 4) + (uint32_t)(p[0x25] | (p[0x26] << 8));
        const uint8_t *q = m->mem + t;
        if (t + 8 < 0xA0000 && q[0] == 0x03 && q[1] == 0x06 && q[4] == 0x03 && q[5] == 0x16) {
            uint16_t vy = (uint16_t)(q[2] | (q[3] << 8)), vx = (uint16_t)(q[6] | (q[7] << 8));
            int16_t gy = (int16_t)rd16(m, ds, vy), gx = (int16_t)rd16(m, ds, vx);
            mx = (int16_t)(m->mouse_gx - gx); my = (int16_t)(m->mouse_gy - gy);
            m->mouse_resync = 0;
        }
    }
    if (m->mouse_resync == 1) { mx = my = -2000; m->mouse_resync = 2; }
    set16(c, SI, (uint16_t)mx); set16(c, DI, (uint16_t)my);
}

/* ----------------------------------------------------------- find first/next */
static void fill_find(Machine *m, const char *name, uint32_t size, int isdir, uint16_t t, uint16_t d) {
    uint16_t s = m->dta_seg, o = m->dta_off;
    wr8(m, s, (uint16_t)(o + 0x15), isdir ? 0x10 : 0x20);
    wr16(m, s, (uint16_t)(o + 0x16), t);
    wr16(m, s, (uint16_t)(o + 0x18), d);
    wr16(m, s, (uint16_t)(o + 0x1A), (uint16_t)size);
    wr16(m, s, (uint16_t)(o + 0x1C), (uint16_t)(size >> 16));
    int i = 0;
    for (; name[i] && i < 12; i++) wr8(m, s, (uint16_t)(o + 0x1E + i), (uint8_t)toupper((unsigned char)name[i]));
    wr8(m, s, (uint16_t)(o + 0x1E + i), 0);
}

static int match_part(const char *p, const char *n, int len) {
    int pi = 0, ni = 0;
    for (int k = 0; k < len; k++) {
        char pc = p[pi], nc = n[ni];
        if (pc == '*') return 1;
        if (!pc) return nc == 0;
        if (pc == '?') { pi++; if (nc) ni++; continue; }
        if (toupper((unsigned char)pc) != toupper((unsigned char)nc)) return 0;
        pi++; ni++;
    }
    return n[ni] == 0;
}
static int dos_match(const char *pat, const char *name) {
    char pn[16], pe[8], nn[64], ne[64];
    const char *d = strchr(pat, '.');
    if (d) { snprintf(pn, sizeof pn, "%.*s", (int)(d - pat), pat); snprintf(pe, sizeof pe, "%s", d + 1); }
    else { snprintf(pn, sizeof pn, "%s", pat); pe[0] = 0; }
    const char *e = strrchr(name, '.');
    if (e && e != name) { snprintf(nn, sizeof nn, "%.*s", (int)(e - name), name); snprintf(ne, sizeof ne, "%s", e + 1); }
    else { snprintf(nn, sizeof nn, "%s", name); ne[0] = 0; }
    if (strlen(nn) > 8 || strlen(ne) > 3) return 0;
    if (!d && !strcmp(pn, "*")) return 1;
    return match_part(pn, nn, 8) && match_part(pe, ne, 3);
}
static int name_cmp(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

static int find_next(Machine *m) {
    char host[1400]; int exists;
    if (host_path_in(m->hostdir, m->find_dir, host, sizeof host, &exists, 0) || !exists) return 3;
    char *names[1024]; int n = 0;
    DIR *dir = opendir(host);
    if (!dir) return 18;
    struct dirent *de;
    while ((de = readdir(dir)) && n < 1024) {
        if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, "..")) continue;
        if (!dos_match(m->find_pattern, de->d_name)) continue;
        names[n++] = strdup(de->d_name);
    }
    closedir(dir);
    qsort(names, (size_t)n, sizeof names[0], name_cmp);
    int rc = 18;
    while (m->find_index < n) {
        const char *nm = names[m->find_index++];
        char full[1700];
        struct stat st;
        snprintf(full, sizeof full, "%s/%s", host, nm);
        if (stat(full, &st)) continue;
        int isdir = S_ISDIR(st.st_mode);
        if (isdir && !(m->find_attr & 0x10)) continue;
        struct tm *tm = localtime(&st.st_mtime);
        uint16_t t = 0, d = 0x21;
        if (tm) { t = (uint16_t)((tm->tm_hour << 11) | (tm->tm_min << 5) | (tm->tm_sec / 2)); d = (uint16_t)(((tm->tm_year - 80) << 9) | ((tm->tm_mon + 1) << 5) | tm->tm_mday); }
        fill_find(m, nm, (uint32_t)st.st_size, isdir, t, d);
        rc = 0;
        break;
    }
    for (int i = 0; i < n; i++) free(names[i]);
    return rc;
}

static int dos_getch(Machine *m) {
    if (m->dos_ext_pending) { int sc = m->dos_ext_pending; m->dos_ext_pending = 0; return sc; }
    uint16_t head = rd16(m, 0x40, 0x1A), tail = rd16(m, 0x40, 0x1C);
    if (head == tail) return -1;
    uint16_t k = rd16(m, 0x40, head);
    head = (uint16_t)(head + 2); if (head >= 0x3E) head = 0x1E;
    wr16(m, 0x40, 0x1A, head);
    uint8_t ascii = (uint8_t)k;
    if (ascii == 0 || ascii == 0xE0) { m->dos_ext_pending = (uint8_t)(k >> 8); return 0; }
    return ascii;
}

/* ----------------------------------------------------------- program loading */
static uint8_t *read_whole(Machine *m, const char *path, long *size, char *full, size_t fullsz) {
    int drive; char canon[260];
    if (dos_canon(m, path, &drive, canon, sizeof canon)) return NULL;
    snprintf(full, fullsz, "%c:\\%s", 'A' + drive, canon);
    char host[1400]; int exists;
    if (host_path(m, canon, host, sizeof host, &exists) || !exists) return NULL;
    FILE *f = fopen(host, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); *size = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *d = malloc((size_t)*size + 1);
    if (fread(d, 1, (size_t)*size, f) != (size_t)*size) { fclose(f); free(d); return NULL; }
    fclose(f);
    return d;
}

/* load an MZ image or a COM file at load segment; returns 0 */
static void load_image(Machine *m, const uint8_t *data, long size, uint16_t load, uint16_t reloc,
                       uint16_t *cs, uint16_t *ip, uint16_t *ss, uint16_t *sp) {
    if (size > 2 && data[0] == 'M' && data[1] == 'Z') {
        const uint16_t *h = (const uint16_t *)data;
        uint32_t img = (uint32_t)(h[2] - 1) * 512 + (h[1] ? h[1] : 512);
        uint32_t hdr = (uint32_t)h[4] * 16;
        if (img > (uint32_t)size) img = (uint32_t)size;
        uint32_t len = img - hdr;
        memcpy(m->mem + (uint32_t)load * 16, data + hdr, len);
        for (int i = 0; i < h[3]; i++) {
            uint16_t ro = *(const uint16_t *)(data + h[12] + i * 4), rs = *(const uint16_t *)(data + h[12] + i * 4 + 2);
            uint32_t a = ((uint32_t)(rs + load) * 16 + ro) & 0xFFFFF;
            uint16_t v = (uint16_t)(m->mem[a] | (m->mem[a + 1] << 8));
            v += reloc;
            m->mem[a] = (uint8_t)v; m->mem[a + 1] = (uint8_t)(v >> 8);
        }
        if (ss) { *ss = (uint16_t)(h[7] + reloc); *sp = h[8]; *cs = (uint16_t)(h[11] + reloc); *ip = h[10]; }
    } else {
        memcpy(m->mem + (uint32_t)load * 16, data, (size_t)size);
    }
}

/* create a process: environment, PSP, image. Returns PSP or 0 */
static uint16_t create_process(Machine *m, const char *path, const uint8_t *cmdtail, int cmdlen, uint16_t parent_env, uint16_t parent_psp, int *err) {
    long size; char full[300];
    uint8_t *data = read_whole(m, path, &size, full, sizeof full);
    if (!data) { *err = 2; return 0; }
    /* environment: copy the parent's strings, then the program name */
    char envbuf[2048]; int el = 0;
    if (parent_env) {
        for (int i = 0; i < 1800; i++) {
            envbuf[el++] = (char)rd8(m, parent_env, (uint16_t)i);
            if (i && !envbuf[el - 1] && !envbuf[el - 2]) break;
        }
    } else {
        const char *vars[] = {"COMSPEC=C:\\COMMAND.COM", "PATH=C:\\", "BLASTER=A220 I7 D1 T4", NULL};
        for (int i = 0; vars[i]; i++) { int l = (int)strlen(vars[i]) + 1; memcpy(envbuf + el, vars[i], (size_t)l); el += l; }
        envbuf[el++] = 0;
    }
    envbuf[el++] = 1; envbuf[el++] = 0;
    memcpy(envbuf + el, full, strlen(full) + 1); el += (int)strlen(full) + 1;
    uint16_t largest;
    uint16_t env = mcb_alloc(m, (uint16_t)((el + 15) / 16), 0xFFFF, &largest);
    if (!env) { free(data); *err = 8; return 0; }
    for (int i = 0; i < el; i++) wr8(m, env, (uint16_t)i, (uint8_t)envbuf[i]);

    int is_exe = size > 2 && data[0] == 'M' && data[1] == 'Z';
    uint32_t need = 0x10 + (uint32_t)((size + 15) / 16) + 0x10;
    uint32_t want = 0xFFFF;
    if (is_exe) {
        const uint16_t *h = (const uint16_t *)data;
        uint32_t img = (uint32_t)(h[2] - 1) * 512 + (h[1] ? h[1] : 512);
        uint32_t paras = (img - (uint32_t)h[4] * 16 + 15) / 16;
        need = 0x10 + paras + h[5];
        want = h[6] == 0xFFFF ? 0xFFFF : 0x10 + paras + h[6];
        if (want < need) want = need;
    }
    mcb_alloc(m, 0xFFFF, 0, &largest);
    if (largest < need) { mcb_free(m, env); free(data); *err = 8; return 0; }
    uint16_t paras = (uint16_t)(want < largest ? want : largest);
    uint16_t psp = mcb_alloc(m, paras, 0xFFFF, &largest);
    wr16(m, (uint16_t)(psp - 1), 1, psp);
    wr16(m, (uint16_t)(env - 1), 1, psp);
    /* MCB name (DOS 4+) */
    const char *b = strrchr(full, '\\'); b = b ? b + 1 : full;
    for (int i = 0; i < 8; i++) wr8(m, (uint16_t)(psp - 1), (uint16_t)(8 + i), (uint8_t)(b[i] && b[i] != '.' && i < (int)strcspn(b, ".") ? b[i] : 0));

    uint16_t blk = rd16(m, (uint16_t)(psp - 1), 3);
    for (int i = 0; i < 256; i++) wr8(m, psp, (uint16_t)i, 0);
    wr8(m, psp, 0, 0xCD); wr8(m, psp, 1, 0x20);
    wr16(m, psp, 2, (uint16_t)(psp + blk));
    wr8(m, psp, 5, 0x9A);
    wr16(m, psp, 0x0A, rd16(m, 0, 0x22 * 4)); wr16(m, psp, 0x0C, rd16(m, 0, 0x22 * 4 + 2));
    wr16(m, psp, 0x0E, rd16(m, 0, 0x23 * 4)); wr16(m, psp, 0x10, rd16(m, 0, 0x23 * 4 + 2));
    wr16(m, psp, 0x12, rd16(m, 0, 0x24 * 4)); wr16(m, psp, 0x14, rd16(m, 0, 0x24 * 4 + 2));
    wr16(m, psp, 0x16, parent_psp ? parent_psp : psp);
    for (int i = 0; i < 20; i++) wr8(m, psp, (uint16_t)(0x18 + i), (uint8_t)(i < 5 ? i : 0xFF));
    wr16(m, psp, 0x2C, env);
    wr16(m, psp, 0x32, 20); wr16(m, psp, 0x34, 0x18); wr16(m, psp, 0x36, psp);
    wr8(m, psp, 0x50, 0xCD); wr8(m, psp, 0x51, 0x21); wr8(m, psp, 0x52, 0xCB);
    if (cmdlen > 126) cmdlen = 126;
    wr8(m, psp, 0x80, (uint8_t)cmdlen);
    for (int i = 0; i < cmdlen; i++) wr8(m, psp, (uint16_t)(0x81 + i), cmdtail[i]);
    wr8(m, psp, (uint16_t)(0x81 + cmdlen), 0x0D);
    /* the two default FCBs at 5Ch and 6Ch, filled from the first two words of
     * the command tail as COMMAND.COM does (SHADOW.COM reads its options there) */
    {
        int pos = 0;
        for (int fcb = 0; fcb < 2; fcb++) {
            uint16_t base = (uint16_t)(fcb ? 0x6C : 0x5C);
            for (int i = 1; i < 12; i++) wr8(m, psp, (uint16_t)(base + i), ' ');
            while (pos < cmdlen && (cmdtail[pos] == ' ' || cmdtail[pos] == '\t' || cmdtail[pos] == ',' || cmdtail[pos] == ';')) pos++;
            if (pos + 1 < cmdlen && cmdtail[pos + 1] == ':') { wr8(m, psp, base, (uint8_t)(toupper(cmdtail[pos]) - 'A' + 1)); pos += 2; }
            int i = 0, ext = 0;
            while (pos < cmdlen && cmdtail[pos] != ' ' && cmdtail[pos] != '\t' && cmdtail[pos] != ',' && cmdtail[pos] != ';' && cmdtail[pos] != '/') {
                uint8_t ch = (uint8_t)toupper(cmdtail[pos++]);
                if (ch == '.') { ext = 1; i = 0; continue; }
                if (!ext && i < 8) wr8(m, psp, (uint16_t)(base + 1 + i++), ch);
                else if (ext && i < 3) wr8(m, psp, (uint16_t)(base + 9 + i++), ch);
            }
        }
    }

    CPU *c = &m->cpu;
    if (is_exe) {
        uint16_t load = (uint16_t)(psp + 0x10), cs, ip, ss, sp;
        load_image(m, data, size, load, load, &cs, &ip, &ss, &sp);
        c->s[SS] = ss; set16(c, SP, sp); c->s[CS] = cs; c->ip = ip;
        machine_logf(m, 0, "loaded %s: PSP %04X, entry %04X:%04X, block %04X paras\n", full, psp, cs, ip, blk);
    } else {
        memcpy(m->mem + (uint32_t)psp * 16 + 0x100, data, (size_t)size);
        c->s[CS] = c->s[SS] = psp; c->ip = 0x100; set16(c, SP, 0xFFFE);
        wr16(m, psp, 0xFFFE, 0);
        machine_logf(m, 0, "loaded %s: PSP %04X (COM), block %04X paras\n", full, psp, blk);
    }
    free(data);
    c->s[DS] = c->s[ES] = psp;
    c->r[AX] = 0; c->r[BX] = 0; c->r[CX] = 0xFF; c->r[DX] = psp;
    c->r[BP] = 0x091C; c->r[SI] = c->ip; c->r[DI] = R16(c, SP);
    m->psp_seg = psp;
    m->dta_seg = psp; m->dta_off = 0x80;
    *err = 0;
    return psp;
}

static void terminate(Machine *m, int code, int keep_paras) {
    CPU *c = &m->cpu;
    uint16_t psp = m->psp_seg;
    machine_logf(m, 0, "program (PSP %04X) exited with code %d%s\n", psp, code, keep_paras ? " (resident)" : "");
    if (!m->nprocs) {
        m->exited = 1; m->exit_code = code;
        c->halted = 1; c->fl &= ~(uint32_t)F_IF;
        return;
    }
    Proc *p = &m->procs[--m->nprocs];
    /* restore the vectors 22h-24h from the child's PSP */
    for (int v = 0; v < 3; v++) {
        wr16(m, 0, (uint16_t)((0x22 + v) * 4), rd16(m, psp, (uint16_t)(0x0A + v * 4)));
        wr16(m, 0, (uint16_t)((0x22 + v) * 4 + 2), rd16(m, psp, (uint16_t)(0x0C + v * 4)));
    }
    if (keep_paras) {
        uint16_t maxp; mcb_resize(m, psp, (uint16_t)keep_paras, &maxp);
    } else {
        for (int h = 5; h < MAX_FILES; h++) if (m->files[h].used && m->files[h].owner == psp) { m->files[h].refs = 1; file_close(m, h); }
        mcb_free_owner(m, psp);
    }
    m->psp_seg = p->psp;
    m->dta_seg = p->psp; m->dta_off = 0x80;
    m->child_exit = (uint16_t)((keep_paras ? 0x0300 : 0) | (code & 0xFF));
    /* back into the parent's INT 21h call (the IRET of the ROM stub) */
    c->s[SS] = p->ret_ss; set16(c, SP, p->ret_sp);
    c->s[CS] = ROM_SEG; c->ip = (uint16_t)(0x21 * 4 + 2);
    set_cf(m, 0);
}

static void dos_exec(Machine *m) {
    CPU *c = &m->cpu;
    char path[260];
    read_asciiz(m, c->s[DS], DXw, path, sizeof path);
    uint16_t pb_s = c->s[ES], pb_o = BXw;
    machine_logf(m, 0, "EXEC '%s' AL=%d\n", path, AL);
    if (AL == 3) { /* load an overlay (code) */
        long size; char full[300];
        uint8_t *data = read_whole(m, path, &size, full, sizeof full);
        if (!data) { dos_error(m, 2); return; }
        load_image(m, data, size, rd16(m, pb_s, pb_o), rd16(m, pb_s, (uint16_t)(pb_o + 2)), NULL, NULL, NULL, NULL);
        free(data);
        return;
    }
    if (AL != 0) { dos_error(m, 1); return; }
    if (m->nprocs >= MAX_PROCS) { dos_error(m, 8); return; }
    uint16_t env = rd16(m, pb_s, pb_o);
    uint16_t ct_o = rd16(m, pb_s, (uint16_t)(pb_o + 2)), ct_s = rd16(m, pb_s, (uint16_t)(pb_o + 4));
    uint8_t tail[128]; int tl = rd8(m, ct_s, ct_o);
    if (tl > 126) tl = 126;
    for (int i = 0; i < tl; i++) tail[i] = rd8(m, ct_s, (uint16_t)(ct_o + 1 + i));
    if (!env) env = rd16(m, m->psp_seg, 0x2C);
    machine_logf(m, 0, "EXEC tail '%.*s' (from %04X:%04X)\n", tl, (const char *)tail, ct_s, ct_o);
    Proc *p = &m->procs[m->nprocs];
    p->psp = m->psp_seg; p->ret_ss = c->s[SS]; p->ret_sp = R16(c, SP);
    uint32_t save[8]; uint16_t sseg[6]; uint16_t sip = c->ip; uint32_t sfl = c->fl;
    memcpy(save, c->r, sizeof save); memcpy(sseg, c->s, sizeof sseg);
    int err;
    uint16_t psp = create_process(m, path, tail, tl, env, m->psp_seg, &err);
    if (!psp) {
        memcpy(c->r, save, sizeof save); memcpy(c->s, sseg, sizeof sseg); c->ip = sip; c->fl = sfl;
        machine_logf(m, 0, "EXEC '%s' failed: error %d\n", path, err);
        dos_error(m, (uint16_t)err);
        return;
    }
    m->nprocs++;
    c->fl = 0x0202;
    {   /* GAME.EXE: the journal watches its text reader */
        const char *b = path + strlen(path);
        while (b > path && b[-1] != '\\' && b[-1] != '/' && b[-1] != ':') b--;
        if (!strcasecmp(b, "GAME.EXE")) machine_journal_game_loaded(m, (uint16_t)(psp + 0x10));
        machine_amiga_program(m, b);
    }
}

/* ----------------------------------------------------------- INT 21h */
static void set_dos_cwd(Machine *m, int drive, const char *canon) {
    snprintf(m->cwd[drive], sizeof m->cwd[drive], "%s", canon);
}

static void int21(Machine *m) {
    CPU *c = &m->cpu;
    uint8_t ah = AH;
    if (ah != 0x2C && ah != 0x2A && ah != 0x0B && ah != 0x06) m->dos_calls++;
    machine_logf(m, 3, "int21 AX=%04X BX=%04X CX=%04X DX=%04X DS=%04X ES=%04X from %04X:%04X\n", AXw, BXw, CXw, DXw, c->s[DS], c->s[ES],
                 rd16(m, c->s[SS], (uint16_t)(R16(c, SP) + 2)), rd16(m, c->s[SS], R16(c, SP)));
    if (m->log_level >= 4) {
        uint16_t bp = R16(c, BP);
        for (int i = 0; i < 6 && bp; i++) { machine_logf(m, 4, "   frame bp=%04X ret %04X:%04X\n", bp, rd16(m, c->s[SS], (uint16_t)(bp + 4)), rd16(m, c->s[SS], (uint16_t)(bp + 2))); bp = rd16(m, c->s[SS], bp); }
    }
    char path[260];
    set_cf(m, 0);
    switch (ah) {
    case 0x01: case 0x07: case 0x08: {
        int ch = dos_getch(m);
        if (ch < 0) { m->kb_wait_us = m->time_us; block_retry(m); return; }
        set8l(c, AX, (uint8_t)ch);
        break;
    }
    case 0x02: tty_out(m, DL); break;
    case 0x06:
        if (DL == 0xFF) {
            int ch = dos_getch(m);
            if (ch < 0) { set8l(c, AX, 0); stack_flag(m, F_ZF, 1); }
            else { set8l(c, AX, (uint8_t)ch); stack_flag(m, F_ZF, 0); }
        } else tty_out(m, DL);
        break;
    case 0x09:
        for (uint16_t o = DXw;; o++) {
            uint8_t ch = rd8(m, c->s[DS], o);
            if (ch == '$') break;
            tty_out(m, ch);
            fputc(ch, stderr);
        }
        break;
    case 0x0B: {
        uint16_t head = rd16(m, 0x40, 0x1A), tail = rd16(m, 0x40, 0x1C);
        set8l(c, AX, (head == tail && !m->dos_ext_pending) ? 0 : 0xFF);
        break;
    }
    case 0x0C: {
        wr16(m, 0x40, 0x1A, rd16(m, 0x40, 0x1C));
        m->dos_ext_pending = 0;
        uint8_t f = AL;
        if (f == 1 || f == 6 || f == 7 || f == 8 || f == 0x0A) { set8h(c, AX, f); int21(m); }
        break;
    }
    case 0x0D: break;
    case 0x0E:
        if (DL == 2) m->cur_drive = DL;
        set8l(c, AX, 26);
        break;
    case 0x19: set8l(c, AX, (uint8_t)m->cur_drive); break;
    case 0x1A: m->dta_seg = c->s[DS]; m->dta_off = DXw; break;
    case 0x1B: case 0x1C:
        set8l(c, AX, 4); set16(c, CX, 512); set16(c, DX, 0xFFF0);
        c->s[DS] = ROM_SEG; set16(c, BX, 0x0440);
        break;
    case 0x25: wr16(m, 0, (uint16_t)(AL * 4), DXw); wr16(m, 0, (uint16_t)(AL * 4 + 2), c->s[DS]);
        machine_logf(m, 1, "set vector %02X -> %04X:%04X\n", AL, c->s[DS], DXw);
        break;
    case 0x2A: {
        time_t t = (time_t)(m->clock_base + m->time_us / 1e6); struct tm *tm = localtime(&t);
        set16(c, CX, (uint16_t)(tm->tm_year + 1900)); set8h(c, DX, (uint8_t)(tm->tm_mon + 1)); set8l(c, DX, (uint8_t)tm->tm_mday); set8l(c, AX, (uint8_t)tm->tm_wday);
        break;
    }
    case 0x2B: case 0x2D: set8l(c, AX, 0); break;
    case 0x2C: {
        double now = m->clock_base + m->time_us / 1e6;
        time_t t = (time_t)now; struct tm *tm = localtime(&t);
        set8h(c, CX, (uint8_t)tm->tm_hour); set8l(c, CX, (uint8_t)tm->tm_min); set8h(c, DX, (uint8_t)tm->tm_sec);
        set8l(c, DX, (uint8_t)((uint64_t)((now - (double)t) * 100.0) % 100));
        break;
    }
    case 0x2F: c->s[ES] = m->dta_seg; set16(c, BX, m->dta_off); break;
    case 0x30: set16(c, AX, 0x0005); set16(c, BX, 0); set16(c, CX, 0); break;   /* DOS 5.0 */
    case 0x31: terminate(m, AL, DXw < 6 ? 6 : DXw); break;
    case 0x33: if (AL == 0 || AL == 2) set8l(c, DX, 0); else if (AL == 5) set8l(c, DX, 3); else if (AL == 6) { set16(c, BX, 0x0005); set16(c, DX, 0); } break;
    case 0x35: set16(c, BX, rd16(m, 0, (uint16_t)(AL * 4))); c->s[ES] = rd16(m, 0, (uint16_t)(AL * 4 + 2)); break;
    case 0x36: {
        int d = DL ? DL - 1 : m->cur_drive;
        if (d != 2) { set16(c, AX, 0xFFFF); break; }
        set16(c, AX, 32); set16(c, BX, 0x4000); set16(c, CX, 512); set16(c, DX, 0xFFFF);
        break;
    }
    case 0x37: if (AL == 0) set8l(c, DX, '/'); break;
    case 0x38: {
        uint8_t info[34] = {0};
        info[2] = '$'; info[4] = ','; info[6] = '.'; info[8] = '-'; info[10] = ':'; info[15] = 2;
        for (int i = 0; i < 34; i++) wr8(m, c->s[DS], (uint16_t)(DXw + i), info[i]);
        set16(c, BX, 1);
        break;
    }
    case 0x39: case 0x3A: case 0x3B: {
        read_asciiz(m, c->s[DS], DXw, path, sizeof path);
        int drive; char canon[260];
        if (dos_canon(m, path, &drive, canon, sizeof canon)) { dos_error(m, 3); break; }
        char host[1400]; int exists;
        if (ah == 0x39) {
            if (host_path(m, canon, host, sizeof host, &exists) == 0 && exists) { dos_error(m, 5); break; }
            if (host_path_in(m->hostdir, canon, host, sizeof host, &exists, 0)) { dos_error(m, 3); break; }
            if (mkdir_host(host)) dos_error(m, 5);
            break;
        }
        if (host_path(m, canon, host, sizeof host, &exists)) { dos_error(m, 3); break; }
        if (0) { }
        else if (ah == 0x3A) dos_error(m, 5);
        else {
            struct stat st;
            if (canon[0] && (!exists || stat(host, &st) || !S_ISDIR(st.st_mode))) { dos_error(m, 3); break; }
            set_dos_cwd(m, drive, canon);
            machine_logf(m, 1, "chdir %c:\\%s\n", 'A' + drive, canon);
        }
        break;
    }
    case 0x3C: case 0x3D: case 0x5B: {
        read_asciiz(m, c->s[DS], DXw, path, sizeof path);
        int h = file_open(m, path, ah == 0x3D ? (AL & 7) : 2, ah != 0x3D, ah == 0x5B);
        if (h < 0) { dos_error(m, (uint16_t)-h); break; }
        set16(c, AX, (uint16_t)h);
        break;
    }
    case 0x6C: {
        read_asciiz(m, c->s[DS], SIw, path, sizeof path);
        int action = DXw;
        int h = file_open(m, path, BL & 7, 0, 0);
        int how = 1;
        if (h >= 0) {
            if ((action & 0x0F) == 0) { file_close(m, h); dos_error(m, 80); break; }
            if ((action & 0x0F) == 2) { file_close(m, h); h = file_open(m, path, 2, 1, 0); how = 3; }
        } else if (h == -2 && (action & 0xF0) == 0x10) { h = file_open(m, path, 2, 1, 0); how = 2; }
        if (h < 0) { dos_error(m, (uint16_t)-h); break; }
        set16(c, AX, (uint16_t)h); set16(c, CX, (uint16_t)how);
        break;
    }
    case 0x3E: {
        int h = BXw;
        if (h < 5) break;
        if (!file_get(m, h)) { dos_error(m, 6); break; }
        file_close(m, h);
        break;
    }
    case 0x3F: {
        int h = BXw;
        uint16_t n = CXw;
        if (h == 0) { set16(c, AX, 0); break; }
        DosFile *f = file_get(m, h);
        if (!f) { dos_error(m, 6); break; }
        if (f->device) { set16(c, AX, 0); break; }
        static uint8_t buf[65536];
        uint32_t got;
        uint32_t rpos = (uint32_t)ftell(f->f);
        got = (uint32_t)fread(buf, 1, n, f->f);
        f->nread += got;
        machine_logf(m, 3, "fread %s @%u n=%u\n", f->name, rpos, got);
        for (uint32_t i = 0; i < got; i++) wr8(m, c->s[DS], (uint16_t)(DXw + i), buf[i]);
        machine_logf(m, 2, "read h%d %u -> %u at %04X:%04X\n", h, n, got, c->s[DS], DXw);
        set16(c, AX, (uint16_t)got);
        break;
    }
    case 0x40: {
        int h = BXw;
        uint16_t n = CXw;
        if (h == 1 || h == 2) {
            for (uint16_t i = 0; i < n; i++) { uint8_t ch = rd8(m, c->s[DS], (uint16_t)(DXw + i)); tty_out(m, ch); fputc(ch, stderr); }
            set16(c, AX, n); break;
        }
        if (h < 5) { set16(c, AX, n); break; }
        DosFile *f = file_get(m, h);
        if (!f) { dos_error(m, 6); break; }
        if (f->device) { set16(c, AX, n); break; }
        if (n == 0) {
            long pos = ftell(f->f);
            fflush(f->f);
#ifdef _WIN32
            _chsize(_fileno(f->f), pos);
#else
            if (ftruncate(fileno(f->f), pos)) {}
#endif
            set16(c, AX, 0); break;
        }
        static uint8_t buf[65536];
        for (uint16_t i = 0; i < n; i++) buf[i] = rd8(m, c->s[DS], (uint16_t)(DXw + i));
        size_t put = fwrite(buf, 1, n, f->f);
        f->nwritten += (uint32_t)put;
        fflush(f->f);
        set16(c, AX, (uint16_t)put);
        break;
    }
    case 0x41: {
        read_asciiz(m, c->s[DS], DXw, path, sizeof path);
        int drive; char canon[260], host[1400]; int exists;
        if (dos_canon(m, path, &drive, canon, sizeof canon)) { dos_error(m, 5); break; }
        if (host_path(m, canon, host, sizeof host, &exists) || !exists) { dos_error(m, 2); break; }
        if (remove(host)) dos_error(m, 5);
        break;
    }
    case 0x42: {
        int h = BXw;
        DosFile *f = file_get(m, h);
        if (!f) { if (h < 5) { set16(c, AX, 0); set16(c, DX, 0); break; } dos_error(m, 6); break; }
        int32_t off = (int32_t)(((uint32_t)CXw << 16) | DXw);
        long pos;
        if (f->device) pos = 0;
        else {
            int wh = AL == 0 ? SEEK_SET : (AL == 1 ? SEEK_CUR : SEEK_END);
            if (fseek(f->f, off, wh)) { dos_error(m, 25); break; }
            pos = ftell(f->f);
        }
        set16(c, AX, (uint16_t)pos); set16(c, DX, (uint16_t)((uint32_t)pos >> 16));
        break;
    }
    case 0x43: {
        read_asciiz(m, c->s[DS], DXw, path, sizeof path);
        int drive; char canon[260];
        if (dos_canon(m, path, &drive, canon, sizeof canon)) { dos_error(m, 3); break; }
        char host[1400]; int exists;
        if (host_path(m, canon, host, sizeof host, &exists) || !exists) { dos_error(m, 2); break; }
        if (AL == 0) { struct stat st; stat(host, &st); set16(c, CX, S_ISDIR(st.st_mode) ? 0x10 : 0x20); }
        break;
    }
    case 0x44:
        switch (AL) {
        case 0x00: {
            int h = BXw;
            DosFile *f = file_get(m, h);
            uint16_t info;
            if (h < 5 && !f) info = h == 0 ? 0x80D3 : (h <= 2 ? 0x80D3 : 0x80C0);
            else if (!f) { dos_error(m, 6); break; }
            else if (f->device) info = 0x80C0;
            else { int d = f->name[0] - 'A'; info = (uint16_t)(d & 0x1F); }
            set16(c, DX, info); set16(c, AX, info);
            break;
        }
        case 0x01: break;
        case 0x02: { /* read from a device driver: EMMXXXX0 info */
            DosFile *f = file_get(m, BXw);
            if (f && f->device && strstr(f->name, "EMMXXXX0")) {
                for (int i = 0; i < CXw; i++) wr8(m, c->s[DS], (uint16_t)(DXw + i), 0);
                set16(c, AX, CXw);
            } else dos_error(m, 1);
            break;
        }
        case 0x06: set8l(c, AX, 0xFF); break;
        case 0x07: set8l(c, AX, 0xFF); break;
        case 0x08: { int d = BL ? BL - 1 : m->cur_drive; set16(c, AX, d == 2 ? 1 : 0); break; }
        case 0x09: { int d = BL ? BL - 1 : m->cur_drive; set16(c, DX, 0); (void)d; break; }
        case 0x0E: set8l(c, AX, 0); break;
        default: dos_error(m, 1); break;
        }
        break;
    case 0x45: case 0x46: {
        int h = BXw;
        DosFile *f = file_get(m, h);
        if (h < 5 && !f) { set16(c, AX, (uint16_t)h); break; }
        if (!f) { dos_error(m, 6); break; }
        int nh = ah == 0x45 ? file_alloc(m) : CXw;
        if (nh < 0 || nh >= MAX_FILES) { dos_error(m, 4); break; }
        if (ah == 0x46 && m->files[nh].used) file_close(m, nh);
        /* a duplicate handle has its own position on the host: reopen */
        DosFile *n = &m->files[nh];
        *n = *f; n->refs = 1;
        if (f->f) {
            int drive; char canon[260], host[1400]; int exists;
            dos_canon(m, f->name, &drive, canon, sizeof canon);
            host_path(m, canon, host, sizeof host, &exists);
            n->f = fopen(host, "r+b");
            if (!n->f) n->f = fopen(host, "rb");
            if (!n->f) { memset(n, 0, sizeof *n); dos_error(m, 4); break; }
            fseek(n->f, ftell(f->f), SEEK_SET);
        }
        set16(c, AX, (uint16_t)nh);
        break;
    }
    case 0x47: {
        int d = DL ? DL - 1 : m->cur_drive;
        if (d != 2) { dos_error(m, 15); break; }
        const char *s = m->cwd[d];
        for (size_t i = 0; i <= strlen(s); i++) wr8(m, c->s[DS], (uint16_t)(SIw + i), (uint8_t)s[i]);
        set16(c, AX, 0x0100);
        break;
    }
    case 0x48: {
        uint16_t largest;
        uint16_t seg = mcb_alloc(m, BXw, m->psp_seg, &largest);
        machine_logf(m, 1, "alloc %04X paras -> %04X (largest %04X)\n", BXw, seg, largest);
        if (!seg) { set16(c, BX, largest); dos_error(m, 8); break; }
        set16(c, AX, seg);
        break;
    }
    case 0x49:
        machine_logf(m, 1, "free %04X\n", c->s[ES]);
        if (mcb_free(m, c->s[ES])) dos_error(m, 9);
        break;
    case 0x4A: {
        uint16_t maxp = 0;
        int rc = mcb_resize(m, c->s[ES], BXw, &maxp);
        machine_logf(m, 1, "resize %04X to %04X paras -> rc %d (max %04X)\n", c->s[ES], BXw, rc, maxp);
        if (rc) { set16(c, BX, maxp); dos_error(m, (uint16_t)rc); }
        break;
    }
    case 0x4B: dos_exec(m); break;
    case 0x00: terminate(m, 0, 0); break;
    case 0x4C: terminate(m, AL, 0); break;
    case 0x4D: set16(c, AX, m->child_exit); break;
    case 0x4E: case 0x4F: {
        if (ah == 0x4E) {
            read_asciiz(m, c->s[DS], DXw, path, sizeof path);
            int drive; char canon[260];
            if (dos_canon(m, path, &drive, canon, sizeof canon)) { dos_error(m, 3); break; }
            char *bs = strrchr(canon, '\\');
            if (bs) { *bs = 0; snprintf(m->find_pattern, sizeof m->find_pattern, "%s", bs + 1); snprintf(m->find_dir, sizeof m->find_dir, "%s", canon); }
            else { snprintf(m->find_pattern, sizeof m->find_pattern, "%s", canon); m->find_dir[0] = 0; }
            m->find_drive = drive;
            m->find_index = 0;
            m->find_attr = CL;
        }
        int rc = find_next(m);
        machine_logf(m, 1, "find%s '%s' in '%s' -> %d\n", ah == 0x4E ? "first" : "next", m->find_pattern, m->find_dir, rc);
        if (rc) dos_error(m, (uint16_t)(ah == 0x4E && rc != 18 ? rc : (ah == 0x4E ? 2 : 18)));
        break;
    }
    case 0x50: m->psp_seg = BXw; break;
    case 0x51: case 0x62: set16(c, BX, m->psp_seg); break;
    case 0x52: c->s[ES] = ROM_SEG; set16(c, BX, 0x0600); break;   /* list of lists: dummy */
    case 0x54: set8l(c, AX, 0); break;
    case 0x56: {
        char p2[260], h1[1400], h2[1400]; int d1, d2, ex; char c1[260], c2[260];
        read_asciiz(m, c->s[DS], DXw, path, sizeof path);
        read_asciiz(m, c->s[ES], DIw, p2, sizeof p2);
        if (dos_canon(m, path, &d1, c1, sizeof c1) || dos_canon(m, p2, &d2, c2, sizeof c2) || d1 != 2 || d2 != 2) { dos_error(m, 5); break; }
        if (host_path(m, c1, h1, sizeof h1, &ex) || !ex) { dos_error(m, 2); break; }
        if (host_path_in(m->hostdir, c2, h2, sizeof h2, &ex, 0)) { dos_error(m, 3); break; }
        if (rename(h1, h2)) dos_error(m, 5);
        break;
    }
    case 0x57:
        if (AL == 0) { set16(c, CX, 0); set16(c, DX, 0x1C81); }
        break;
    case 0x58: if (AL == 0) set16(c, AX, 0); break;
    case 0x59: set16(c, AX, m->last_error); set16(c, BX, 0x0101); set8h(c, CX, 1); break;
    case 0x29: set8l(c, AX, 0); break;
    case 0x60: {
        read_asciiz(m, c->s[DS], SIw, path, sizeof path);
        int drive; char canon[260];
        if (dos_canon(m, path, &drive, canon, sizeof canon)) { dos_error(m, 3); break; }
        char out[300]; snprintf(out, sizeof out, "%c:\\%s", 'A' + drive, canon);
        for (size_t i = 0; i <= strlen(out); i++) wr8(m, c->s[ES], (uint16_t)(DIw + i), (uint8_t)out[i]);
        break;
    }
    case 0x63: case 0x65: case 0x66: case 0x67: case 0x68: case 0x69: dos_error(m, 1); break;
    default:
        machine_logf(m, 0, "int21 AH=%02X unhandled (AX=%04X)\n", ah, AXw);
        dos_error(m, 1);
        break;
    }
}

/* ----------------------------------------------------------- INT 2Fh (multiplex: nothing installed) */
static void int2f(Machine *m) {
    CPU *c = &m->cpu;
    switch (AXw) {
    case 0x1600: set8l(c, AX, 0); break;
    case 0x4300: set8l(c, AX, 0); break;
    default: machine_logf(m, 1, "int2f AX=%04X unhandled\n", AXw); break;
    }
}

/* ----------------------------------------------------------- misc INTs */
static void int15(Machine *m) {
    CPU *c = &m->cpu;
    switch (AH) {
    case 0x86: break;
    case 0x88: set16(c, AX, 0); break;
    case 0x4F: set_cf(m, 1); return;
    case 0x90: case 0x91: set8h(c, AX, 0); break;
    case 0xC0: set8h(c, AX, 0x86); set_cf(m, 1); return;
    default: set8h(c, AX, 0x86); set_cf(m, 1); return;
    }
    set_cf(m, 0);
}

static void int1a(Machine *m) {
    CPU *c = &m->cpu;
    switch (AH) {
    case 0x00: set16(c, CX, rd16(m, 0x40, 0x6E)); set16(c, DX, rd16(m, 0x40, 0x6C)); set8l(c, AX, rd8(m, 0x40, 0x70)); wr8(m, 0x40, 0x70, 0); break;
    case 0x01: wr16(m, 0x40, 0x6E, CXw); wr16(m, 0x40, 0x6C, DXw); break;
    case 0x02: case 0x04: {
        time_t t = (time_t)(m->clock_base + m->time_us / 1e6); struct tm *tm = localtime(&t);
#define BCD(x) (uint8_t)((((x) / 10) << 4) | ((x) % 10))
        if (AH == 2) { set8h(c, CX, BCD(tm->tm_hour)); set8l(c, CX, BCD(tm->tm_min)); set8h(c, DX, BCD(tm->tm_sec)); set8l(c, DX, 0); }
        else { set8h(c, CX, BCD((tm->tm_year + 1900) / 100)); set8l(c, CX, BCD(tm->tm_year % 100)); set8h(c, DX, BCD(tm->tm_mon + 1)); set8l(c, DX, BCD(tm->tm_mday)); }
        set_cf(m, 0);
        break;
    }
    default: break;
    }
}

static void hle_dispatch(void *host, CPU *c, uint8_t num) {
    Machine *m = host;
    m->int_count[num]++;
    switch (num) {
    case 0x08: {
        uint32_t t = (uint32_t)rd16(m, 0x40, 0x6C) | ((uint32_t)rd16(m, 0x40, 0x6E) << 16);
        t++;
        if (t >= 0x1800B0) { t = 0; wr8(m, 0x40, 0x70, 1); }
        wr16(m, 0x40, 0x6C, (uint16_t)t); wr16(m, 0x40, 0x6E, (uint16_t)(t >> 16));
        break;
    }
    case 0x09: bios_kbd_irq(m); break;
    case 0x10: int10(m); break;
    case 0x11: set16(c, AX, rd16(m, 0x40, 0x10)); break;
    case 0x12: set16(c, AX, 640); break;
    case 0x13: if (AH == 0) { set8h(c, AX, 0); set_cf(m, 0); } else { set8h(c, AX, 1); set_cf(m, 1); } break;
    case 0x14: case 0x17: set8h(c, AX, 0); break;
    case 0x15: int15(m); break;
    case 0x16: int16(m); break;
    case 0x1A: int1a(m); break;
    case 0x20: terminate(m, 0, 0); break;
    case 0x21: int21(m); break;
    case 0x27: terminate(m, 0, (DXw + 15) / 16); break;
    case 0x2F: int2f(m); break;
    case 0x33: int33(m); break;
    case 0xF0: mouse_cb_enter(m); break;
    case 0xF1: m->mouse_cb_busy = 0; break;
    case 0x00: machine_logf(m, 0, "divide error at %04X:%04X\n", rd16(m, c->s[SS], (uint16_t)(c->r[SP] + 2)), rd16(m, c->s[SS], (uint16_t)c->r[SP])); break;
    case 0x06: {
        uint16_t ip = rd16(m, c->s[SS], (uint16_t)c->r[SP]), cs = rd16(m, c->s[SS], (uint16_t)(c->r[SP] + 2));
        machine_logf(m, 0, "invalid opcode at %04X:%04X\n", cs, ip);
        m->exited = 1; c->halted = 1;
        break;
    }
    default:
        machine_logf(m, 1, "unhandled int %02X AX=%04X\n", num, AXw);
        break;
    }
}

/* ----------------------------------------------------------- init */
void hle_init(Machine *m) {
    CPU *c = &m->cpu;
    c->hle = hle_dispatch;
    uint8_t *rom = m->mem + 0xF0000;
    for (int n = 0; n < 256; n++) {
        rom[n * 4] = 0xF1; rom[n * 4 + 1] = (uint8_t)n; rom[n * 4 + 2] = 0xCF; rom[n * 4 + 3] = 0x90;
        uint16_t off = (uint16_t)(n * 4);
        if (n == 0x08) off = STUB_TICK;
        else if (n == 0x09) off = STUB_KBD;
        else if ((n >= 0x0A && n <= 0x0F) || (n >= 0x70 && n <= 0x73) || (n >= 0x75 && n <= 0x77)) off = STUB_EOI;
        else if (n == 0x74) off = STUB_MOUSE;
        else if (n == 0x1C || n == 0x1B || n == 0x23 || n == 0x24 || (n >= 0x34 && n <= 0x3F) || n == 0x05 || n == 0x22) off = STUB_IRET;
        wr16(m, 0, (uint16_t)(n * 4), off);
        wr16(m, 0, (uint16_t)(n * 4 + 2), ROM_SEG);
    }
    static const uint8_t tick[] = {0xF1, 0x08, 0xCD, 0x1C, 0x50, 0xB0, 0x20, 0xE6, 0x20, 0x58, 0xCF};
    static const uint8_t kbd[] = {0xF1, 0x09, 0x50, 0xB0, 0x20, 0xE6, 0x20, 0x58, 0xCF};
    static const uint8_t eoi[] = {0x50, 0xB0, 0x20, 0xE6, 0x20, 0x58, 0xCF};
    /* mouse handler caller: pusha, push ds/es, load regs, call far [cs:MOUSE_PTR], done, pop, iret */
    static const uint8_t mouse[] = {0x60, 0x1E, 0x06, 0xF1, 0xF0, 0x2E, 0xFF, 0x1E, MOUSE_PTR & 0xFF, MOUSE_PTR >> 8,
                                    0xF1, 0xF1, 0x07, 0x1F, 0x61, 0xCF};
    memcpy(rom + STUB_TICK, tick, sizeof tick);
    memcpy(rom + STUB_KBD, kbd, sizeof kbd);
    memcpy(rom + STUB_EOI, eoi, sizeof eoi);
    memcpy(rom + STUB_MOUSE, mouse, sizeof mouse);
    rom[STUB_IRET] = 0xCF;
    rom[0x0440] = 0xF8;
    memcpy(rom + FONT_OFF, machine_font8x8(), 128 * 8);
    memcpy(rom + 0xF000, machine_font8x8() + 128 * 8, 128 * 8);
    wr16(m, 0, 0x1F * 4, 0xF000); wr16(m, 0, 0x1F * 4 + 2, ROM_SEG);
    memcpy(rom + 0xFFF5, "01/01/94", 8);
    rom[0xFFFE] = 0xFC;
    /* BIOS data area */
    wr16(m, 0, 0x410, 0x0063 | 0x0020 | 0x0002); /* 1 floppy, 80x25 colour */
    wr16(m, 0x40, 0x13, 640);
    wr16(m, 0x40, 0x1A, 0x1E); wr16(m, 0x40, 0x1C, 0x1E);
    wr16(m, 0x40, 0x80, 0x1E); wr16(m, 0x40, 0x82, 0x3E);
    wr8(m, 0x40, 0x49, 3); wr16(m, 0x40, 0x4A, 80);
    wr16(m, 0x40, 0x63, 0x3D4);
    wr8(m, 0x40, 0x84, 24);
    wr16(m, 0x40, 0x85, 8);
    wr8(m, 0x40, 0x96, 0x10);
    wr8(m, 0x40, 0x17, 0x20);   /* NUM LOCK on, as the game asks */
    mcb_set(m, MCB_FIRST, 'Z', 0, (uint16_t)(MEM_TOP - MCB_FIRST - 1));
}

int hle_start(Machine *m, const char *program, const char *args) {
    char tail[128];
    snprintf(tail, sizeof tail, "%s%s", args && *args ? " " : "", args ? args : "");
    int err;
    uint16_t psp = create_process(m, program, (const uint8_t *)tail, (int)strlen(tail), 0, 0, &err);
    if (!psp) { machine_logf(m, 0, "cannot start %s (error %d)\n", program, err); return -1; }
    m->cpu.fl = 0x0202;
    return 0;
}
