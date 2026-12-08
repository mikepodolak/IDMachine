#!/usr/bin/env python3
"""IDMachine PULSE: a packed song (the simulator's songdump: a slot's bytes as idm_song_save wrote them) as
core/demo_song.h, the built-in demo.  python3 tools/song_blob.py song.bin core/demo_song.h"""
import struct
import sys

def main():
    src, dst = sys.argv[1], sys.argv[2]
    b = open(src, "rb").read()
    magic, set_len, trk_len, raw, total, packed, bpm, npat, chain, ver = struct.unpack("<IHHIIIBBBB", b[:24])
    if magic != 0x534D4449 or len(b) != 24 + packed:
        raise SystemExit(f"song_blob: {src}: not a whole song ({len(b)} bytes)")
    rows = ",\n".join(",".join(str(x) for x in b[i:i + 24]) for i in range(0, len(b), 24))
    open(dst, "w").write(
        "/* IDMachine PULSE: the demo song, built in (0.16): a song as idm_song_save packs it, made from the simulator\n"
        " * (tools/demo_song.txt, its songdump) by tools/song_blob.py. "
        f"{bpm} BPM, {npat} patterns, a chain of {chain}: {len(b)} bytes */\n"
        f"static const uint8_t DEMO_SONG[] = {{\n{rows}}};\n")
    print(f"song_blob: {dst}: {len(b)} bytes, {bpm} BPM, {npat} patterns, chain {chain}")

if __name__ == "__main__":
    main()
