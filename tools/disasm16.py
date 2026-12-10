import sys,capstone
mem=open(sys.argv[1],'rb').read()
seg=int(sys.argv[2],16); off=int(sys.argv[3],16); n=int(sys.argv[4]) if len(sys.argv)>4 else 40
md=capstone.Cs(capstone.CS_ARCH_X86,capstone.CS_MODE_16)
base=seg*16+off
for i,ins in enumerate(md.disasm(mem[base:base+n*8],off)):
    if i>=n: break
    print(f"{seg:04X}:{ins.address:04X}  {ins.bytes.hex():<16} {ins.mnemonic} {ins.op_str}")
