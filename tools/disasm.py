import sys
from capstone import Cs, CS_ARCH_X86, CS_MODE_64

dump = open(r"C:\Users\Administrator\AppData\Local\Temp\sh_dump.bin", "rb").read()

def dis(off, size, base=0):
    md = Cs(CS_ARCH_X86, CS_MODE_64)
    md.detail = False
    for ins in md.disasm(dump[off:off + size], off + base):
        print(f"0x{ins.address:x}:  {ins.mnemonic} {ins.op_str}")

if __name__ == "__main__":
    off = int(sys.argv[1], 16)
    size = int(sys.argv[2], 16) if len(sys.argv) > 2 else 0x100
    start = off - 0x40
    if start < 0:
        start = 0
    dis(start, size)
