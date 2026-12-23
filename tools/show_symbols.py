"""Lets other libraries see functions that a static library (64-bit ELF) keeps to
itself. show_symbols.py in.a out.a name..."""
import struct, sys

data = bytearray(open(sys.argv[1], "rb").read())
wanted = {name.encode() for name in sys.argv[3:]}
shown = set()


def objects():
    at = 8  # after "!<arch>\n"
    while at + 60 <= len(data):
        size = int(data[at + 48:at + 58])
        if data[at + 60:at + 64] == b"\x7fELF": yield at + 60
        at += 60 + size + (size & 1)


for start in objects():
    table, = struct.unpack_from("<Q", data, start + 40)
    entry, count = struct.unpack_from("<HH", data, start + 58)
    sections = [struct.unpack_from("<IIQQQQIIQQ", data, start + table + i * entry) for i in range(count)]
    for _, kind, _, _, offset, size, link, _, _, step in sections:
        if kind != 2: continue  # not the symbol table
        names = start + sections[link][4]
        for at in range(start + offset, start + offset + size, step):
            name, _, visibility = struct.unpack_from("<IBB", data, at)
            text = bytes(data[names + name:data.index(0, names + name)])
            if text in wanted:
                data[at + 5] = visibility & ~3
                shown.add(text)
assert shown == wanted, wanted - shown
open(sys.argv[2], "wb").write(data)
