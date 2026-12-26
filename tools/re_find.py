import re

data = open(r"C:\Users\Administrator\AppData\Local\Temp\sh_dump.bin", "rb").read()

print("== SkinId: mov [rbp+x],1.0f ... lea eax,[rsi+disp] ==")
rx = re.compile(rb"\xC7\x45.\x00\x00\x80\x3F.{0,8}\x8D\x86")
for m in rx.finditer(data):
    o = m.start()
    print(hex(o), data[o - 32:o + 44].hex(" "))

print("\n== SkinId: lea rcx,[rdi+disp] ... mov [rbp+x],1.0f ... lea eax,[rsi+disp] ==")
rx2 = re.compile(rb"\x48\x8D\x8F.{4}\xC7\x45.\x00\x00\x80\x3F.{0,4}\x8D\x86")
for m in rx2.finditer(data):
    o = m.start()
    print(hex(o), data[o - 32:o + 48].hex(" "))

print("\n== MatRegistry: call ... mov eax,[rsp+xx] ... xor r9d,r9d ==")
rx3 = re.compile(rb"\xE8.{4}\x8B[\x40-\x4F].\x24.\x45\x33\xC9")
for m in rx3.finditer(data):
    o = m.start()
    print(hex(o), data[o - 8:o + 40].hex(" "))

print("\n== MatRegistry alt: any call then xor r9d,r9d within 12 bytes ==")
rx4 = re.compile(rb"\xE8.{4}.{0,10}\x45\x33\xC9")
seen = set()
for m in rx4.finditer(data):
    o = m.start()
    if o in seen:
        continue
    seen.add(o)
    print(hex(o), data[o:o + 28].hex(" "))
