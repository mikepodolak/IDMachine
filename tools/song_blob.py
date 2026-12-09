#!/usr/bin/env python3
"""IDMachine PULSE: packed songs (the simulator's songdump: a slot's bytes as idm_song_save wrote them) as
core/demo_song.h, the built-in demos, each given its name.
  python3 tools/song_blob.py core/demo_song.h NAME=song.bin [NAME=song.bin ...]"""
import struct
import sys

def one(name, path):
    b = bytearray(open(path, "rb").read())
    magic, set_len, trk_len, raw, total, packed, bpm, npat, chain, ver = struct.unpack("<IHHIIIBBBB", b[:24])
    head = 36 if ver >= 2 else 24
    if magic != 0x534D4449 or len(b) != head + packed:
        raise SystemExit(f"song_blob: {path}: not a whole song ({len(b)} bytes)")
    nm = name.upper().encode()[:11].ljust(12, b"\0")
    b = b[:23] + bytes([2]) + nm + b[head:]          # (as ver 2, named)
    return bytes(b), bpm, npat, chain

def main():
    dst, songs = sys.argv[1], [a.split("=", 1) for a in sys.argv[2:]]
    out = ["/* IDMachine PULSE: the built-in demo songs (0.16; three, 0.17), each as idm_song_save packs it, made from the",
           " * simulator (tools/demo_song*.py) by tools/song_blob.py. Don't edit: regenerate */",
           f"#define NDEMO {len(songs)}u"]
    names = []
    for i, (name, path) in enumerate(songs):
        b, bpm, npat, chain = one(name, path)
        rows = ",\n".join(",".join(str(x) for x in b[j:j + 24]) for j in range(0, len(b), 24))
        out.append(f"/* {name}: {bpm} BPM, {npat} patterns, a chain of {chain}, {len(b)} bytes */")
        out.append(f"static const uint8_t DEMO_SONG_{i}[] = {{\n{rows}}};")
        names.append(i)
        print(f"song_blob: {name}: {len(b)} bytes, {bpm} BPM, {npat} patterns, chain {chain}")
    out.append("static const uint8_t *const DEMO_SONGS[NDEMO] = {" + ", ".join(f"DEMO_SONG_{i}" for i in names) + "};")
    out.append("static const uint32_t DEMO_LEN[NDEMO] = {" + ", ".join(f"sizeof DEMO_SONG_{i}" for i in names) + "};")
    open(dst, "w").write("\n".join(out) + "\n")

if __name__ == "__main__":
    main()
