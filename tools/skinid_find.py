import re

data = open(r"C:\Users\Administrator\AppData\Local\Temp\sh_dump.bin", "rb").read()

# lea r64, [rdi + disp32] variants: 48 8D /r with mod=10 rm=111; then mov dword [rbp+d8], 1.0f
cands = []
for m in re.finditer(rb"\x48\x8D[\x81-\xBF]", data):
    o = m.start()
    if (data[o + 2] & 0xC7) != 0x87:  # mod=10, rm=111 -> rdi base
        continue
    for back in range(0, 24):
        p = o - back
        if p < 0:
            break
        if data[p:p + 3] == b"\xC7\x45" and data[p + 4:p + 8] == b"\x00\x00\x80\x3F":
            cands.append((o, back))
            break

print("== lea r64,[rdi+disp] near mov [rbp+x],1.0f :", len(cands), "==")
for o, back in cands[:40]:
    print(hex(o), "back", back, data[o - 24:o + 40].hex(" "))

# also: any C7 45 x 00 00 80 3F that is followed within 12 bytes by lea r32,[rsi+disp] (8D 86)
print("\n== mov 1.0f ... 8D 86 within 12 ==")
for m in re.finditer(rb"\xC7\x45.\x00\x00\x80\x3F", data):
    o = m.start()
    seg = data[o + 6:o + 6 + 12]
    i = seg.find(b"\x8D\x86")
    if i >= 0:
        print(hex(o), "gap", i, data[o - 24:o + 32].hex(" "))
