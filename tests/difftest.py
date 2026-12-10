"""Differential test of the 386 real-mode interpreter against Unicorn (QEMU).
Random instructions, random registers and memory; one instruction each.
Usage: python3 -I difftest.py [count] [seed]"""
import ctypes, os, random, sys
from unicorn import *
from unicorn.x86_const import *

lib = ctypes.CDLL(os.path.join(os.path.dirname(os.path.abspath(__file__)), "libcpustep.so"))
MEM = 0x110010
REGS = [UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EDX, UC_X86_REG_EBX, UC_X86_REG_ESP, UC_X86_REG_EBP, UC_X86_REG_ESI, UC_X86_REG_EDI]
SEGS = [UC_X86_REG_ES, UC_X86_REG_CS, UC_X86_REG_SS, UC_X86_REG_DS, UC_X86_REG_FS, UC_X86_REG_GS]
RN = ["EAX", "ECX", "EDX", "EBX", "ESP", "EBP", "ESI", "EDI"]
SN = ["ES", "CS", "SS", "DS", "FS", "GS"]

FL_CF, FL_PF, FL_AF, FL_ZF, FL_SF, FL_OF, FL_DF = 1, 4, 0x10, 0x40, 0x80, 0x800, 0x400
ALLF = FL_CF | FL_PF | FL_AF | FL_ZF | FL_SF | FL_OF | FL_DF

SKIP = set([0x0F01, 0x0F00, 0x0F20, 0x0F21, 0x0F22, 0x0F23, 0x0F06, 0x0F08, 0x0F09, 0x0F0B, 0x0F30, 0x0F31, 0x0F32, 0x0F33, 0x0F34, 0x0F35, 0x0FA2, 0x0F05, 0x0F07, 0x0FAA,
            0x0F02, 0x0F03, 0x0F0D, 0x0F18, 0x0F19, 0x0F1A, 0x0F1B, 0x0F1C, 0x0F1D, 0x0F1E, 0x0F1F, 0x0FFF, 0x0FB9, 0x0FC0, 0x0FC1, 0x0FB0, 0x0FB1, 0x0FC7,
            0x0FA6, 0x0FA7, 0x0FAE])
for op in range(0x0FC8, 0x0FD0): SKIP.add(op)
for op in range(0x0F40, 0x0F50): SKIP.add(op)
for op in range(0x0F10, 0x0F18): SKIP.add(op)
for op in range(0x0F50, 0x0F80): SKIP.add(op)
for op in range(0x0FC2, 0x0FC7): SKIP.add(op)
for op in range(0x0FD0, 0x0FFF): SKIP.add(op)
for op in range(0x0F24, 0x0F30): SKIP.add(op)
for op in range(0x0F36, 0x0F40): SKIP.add(op)
SKIP_1 = set([0xCC, 0xCD, 0xCE, 0xCF, 0xF4, 0xF1, 0xE4, 0xE5, 0xE6, 0xE7, 0xEC, 0xED, 0xEE, 0xEF, 0x6C, 0x6D, 0x6E, 0x6F, 0x62, 0x63,
              0xD8, 0xD9, 0xDA, 0xDB, 0xDC, 0xDD, 0xDE, 0xDF, 0x9B, 0xFA, 0xFB, 0x9D, 0x8E, 0x17, 0x07, 0x1F, 0xC4, 0xC5, 0xD6, 0xF0, 0xC8])


def undefined_flags(op, modrm_reg, data):
    """flags the 386 leaves undefined for this instruction (not compared)"""
    if op in (0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x84, 0x85, 0xA8, 0xA9):
        return FL_AF
    if op in (0x80, 0x81, 0x83) and modrm_reg in (1, 4, 6):
        return FL_AF
    if op in (0xF6, 0xF7):
        if modrm_reg in (0, 1): return FL_AF
        if modrm_reg in (4, 5): return FL_SF | FL_ZF | FL_AF | FL_PF
        if modrm_reg in (6, 7): return ALLF & ~FL_DF
    if op in (0xC0, 0xC1, 0xD0, 0xD1, 0xD2, 0xD3):
        return FL_OF | FL_AF
    if op in (0x69, 0x6B, 0x0FAF):
        return FL_SF | FL_ZF | FL_AF | FL_PF
    if op in (0x0FBC, 0x0FBD):
        return ALLF & ~(FL_ZF | FL_DF)
    if op in (0x0FA3, 0x0FAB, 0x0FB3, 0x0FBB, 0x0FBA):
        return FL_OF | FL_SF | FL_ZF | FL_AF | FL_PF
    if op in (0x0FA4, 0x0FA5, 0x0FAC, 0x0FAD):
        return FL_OF | FL_AF
    if op in (0x27, 0x2F): return FL_OF
    if op in (0x37, 0x3F): return FL_OF | FL_SF | FL_ZF | FL_PF
    if op in (0xD4, 0xD5): return FL_OF | FL_AF | FL_CF
    return 0


def gen(rng):
    pre = []
    for p in (0x66, 0x67):
        if rng.random() < 0.35: pre.append(p)
    if rng.random() < 0.25: pre.append(rng.choice([0x26, 0x2E, 0x36, 0x3E, 0x64, 0x65]))
    pass
    rng.shuffle(pre)
    while True:
        op = rng.randrange(256)
        if op in SKIP_1 or op in (0x26, 0x2E, 0x36, 0x3E, 0x64, 0x65, 0x66, 0x67, 0xF2, 0xF3, 0x0F):
            if op == 0x0F and rng.random() < 0.5:
                op2 = rng.randrange(256)
                if (0x0F00 | op2) in SKIP: continue
                rest = [rng.randrange(256) for _ in range(10)]
                return pre + [0x0F, op2] + rest, 0x0F00 | op2
            continue
        break
    rest = [rng.randrange(256) for _ in range(10)]
    return pre + [op] + rest, op


def main():
    n = int(sys.argv[1]) if len(sys.argv) > 1 else 20000
    seed = int(sys.argv[2]) if len(sys.argv) > 2 else 1
    rng = random.Random(seed)
    mem = (ctypes.c_uint8 * MEM)()
    fails = {}
    tested = 0
    for it in range(n):
        code, op = gen(rng)
        # address-size 32 with random registers points far away: keep regs small then
        regs = [rng.choice([rng.randrange(0x10000), rng.randrange(1 << 32), rng.randrange(0x100)]) for _ in range(8)]
        a32 = 0x67 in code[:4]
        if a32:
            regs = [r & 0xFFFF if rng.random() < 0.9 else r & 0x3FFFF for r in regs]
        regs[4] = (regs[4] & 0xFFFF0000) | rng.randrange(0x100, 0xFFF0, 2)
        segs = [rng.randrange(0x1000, 0x8000) for _ in range(6)]
        ip = rng.randrange(0x100, 0xFF00)
        fl = 0x0002 | (rng.randrange(0x10000) & 0x0CD5)
        buf = bytearray(rng.getrandbits(8) for _ in range(256))
        # random memory where data accesses go: fill 0x10000-0x9FFFF pseudo-randomly (cheap pattern)
        base = rng.randrange(256)
        pat = bytes((i * 7 + base) & 255 for i in range(256)) * (0x90000 // 256)
        ctypes.memset(mem, 0, MEM)
        ctypes.memmove(ctypes.addressof(mem) + 0x10000, pat, len(pat))
        cs_lin = segs[1] * 16 + ip
        ctypes.memmove(ctypes.addressof(mem) + cs_lin, bytes(code), len(code))
        # unicorn
        uc = Uc(UC_ARCH_X86, UC_MODE_16)
        uc.mem_map(0, 0x110000 + 0x10000)
        uc.mem_write(0, bytes(mem)[:0x110000])
        for i, r in enumerate(REGS): uc.reg_write(r, regs[i])
        for i, s in enumerate(SEGS): uc.reg_write(s, segs[i])
        uc.reg_write(UC_X86_REG_EFLAGS, fl)
        try:
            uc.emu_start(cs_lin, cs_lin + 32, count=1)
        except UcError as e:
            continue
        u_regs = [uc.reg_read(r) for r in REGS]
        u_segs = [uc.reg_read(s) for s in SEGS]
        u_ip = (uc.reg_read(UC_X86_REG_EIP) - 0) & 0xFFFF
        u_eip = uc.reg_read(UC_X86_REG_EIP)
        u_fl = uc.reg_read(UC_X86_REG_EFLAGS)
        # ours
        r_ = (ctypes.c_uint32 * 8)(*regs)
        s_ = (ctypes.c_uint16 * 6)(*segs)
        ip_ = ctypes.c_uint16(ip)
        fl_ = ctypes.c_uint32(fl)
        fault = lib.cpu_test_step(r_, s_, ctypes.byref(ip_), ctypes.byref(fl_), mem)
        tested += 1
        modrm_reg = None
        # find modrm reg field (approximate): byte after opcode(s)
        k = 0
        while code[k] in (0x66, 0x67, 0x26, 0x2E, 0x36, 0x3E, 0x64, 0x65, 0xF2, 0xF3): k += 1
        k += 2 if code[k] == 0x0F else 1
        modrm_reg = (code[k] >> 3) & 7
        mask = ALLF & ~undefined_flags(op, modrm_reg, code)
        diffs = []
        for i in range(8):
            if list(r_)[i] != u_regs[i]: diffs.append(f"{RN[i]} {list(r_)[i]:08X} vs {u_regs[i]:08X}")
        for i in range(6):
            if list(s_)[i] != u_segs[i]: diffs.append(f"{SN[i]} {list(s_)[i]:04X} vs {u_segs[i]:04X}")
        # unicorn returns linear EIP in some cases: compare against CS:IP
        exp_ip = u_eip & 0xFFFF
        if ip_.value != exp_ip and (u_eip - u_segs[1] * 16) & 0xFFFF != ip_.value:
            diffs.append(f"IP {ip_.value:04X} vs {u_eip:X}")
        if (fl_.value & mask) != (u_fl & mask): diffs.append(f"FL {fl_.value & mask:04X} vs {u_fl & mask:04X} (x{(fl_.value ^ u_fl) & mask:04X})")
        u_mem = uc.mem_read(0, 0xA0000)
        o_mem = bytes(mem)[:0xA0000]
        if u_mem != o_mem:
            idx = next(i for i in range(0xA0000) if u_mem[i] != o_mem[i])
            diffs.append(f"MEM @{idx:05X} {o_mem[idx]:02X} vs {u_mem[idx]:02X}")
        if fault: diffs.append("FAULT(unimpl)")
        if diffs:
            key = op
            fails.setdefault(key, []).append((bytes(code[:12]).hex(), diffs, [f"{x:08X}" for x in regs], f"{fl:04X}"))
    print(f"tested {tested}, failing opcodes {len(fails)}")
    for k in sorted(fails):
        v = fails[k]
        print(f"op {k:04X}: {len(v)} fails, e.g. {v[0][0]} regs {' '.join(v[0][2])} fl {v[0][3]}: {'; '.join(v[0][1])}")


main()
