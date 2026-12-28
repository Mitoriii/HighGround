#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Write src/game/ps2_buttons.inc: the PlayStation 2 game's own button pictures, for the button prompts.

    python tools/ps2_buttons.py <PS2 disc image .iso> [out .inc]

Reads the ISO 9660 image: ENGINE\\PS2PAK.HSH lists the files inside ENGINE\\PS2PAK_0.PK2 ("path archive size offset");
the level PAKs there hold interfc\\hud_tutorialtipbuttons\\ps2tipbutton-NN.st2 and the main menu's the menus' four
(interfc\\front_end\\s_main_xbutton...), inline (entries as in the Xbox PAKs, see
docs/modding/file-formats.md). An ST2 picture: width +0xC, height +0x10, 256 colours at 0xB4 (R G B A, alpha 0-0x80, in
the GS's CSM1 order), then the pixels as they are sent to the GS: 8 bits (a 16x16 PSMCT32 transfer read as PSMT8) or
4 bits (a 16x16 PSMCT16 transfer read as PSMT4).
"""
import os
import re
import struct
import sys

SECTOR = 2048
# (the name prompts.cpp uses, the picture): the tips' and the HUD's buttons, then the menus' four
TIPS = "interfc\\hud_tutorialtipbuttons\\ps2tipbutton-"
MENUS = "interfc\\front_end\\"
PICTURES = [("cross", TIPS + "97"), ("circle", TIPS + "98"), ("square", TIPS + "99"), ("triangle", TIPS + "100"),
            ("l1", TIPS + "101"), ("r1", TIPS + "102"), ("l2", TIPS + "115"), ("r2", TIPS + "116"),
            ("l3", TIPS + "new-l3"), ("r3", TIPS + "new-r3"), ("menu_cross", MENUS + "s_main_xbutton"),
            ("menu_circle", MENUS + "s_main_circlebutton"), ("menu_square", MENUS + "s_load_squarebutton"),
            ("menu_triangle", MENUS + "s_main_trianglebutton")]


def directory(iso, sector, size):
    """{name: (sector, size)} of an ISO 9660 directory."""
    iso.seek(sector * SECTOR)
    data, out, at = iso.read(size), {}, 0
    while at < len(data):
        length = data[at]
        if not length:  # entries do not cross sectors
            at = (at // SECTOR + 1) * SECTOR
            continue
        name = data[at + 33:at + 33 + data[at + 32]].decode("latin1").split(";")[0].upper()
        out[name] = struct.unpack_from("<I", data, at + 2)[0], struct.unpack_from("<I", data, at + 10)[0]
        at += length
    return out


def pictures(iso):
    """{name: ST2 file} from the PAKs (the menus' are in the main menu's, the others in the levels')."""
    iso.seek(16 * SECTOR)
    volume = iso.read(SECTOR)
    if volume[1:6] != b"CD001":
        sys.exit("not an ISO 9660 disc image")
    root = directory(iso, struct.unpack_from("<I", volume, 158)[0], struct.unpack_from("<I", volume, 166)[0])
    if "ENGINE" not in root:
        sys.exit("not the PlayStation 2 disc of the game (no ENGINE folder)")
    engine = directory(iso, *root["ENGINE"])
    iso.seek(engine["PS2PAK.HSH"][0] * SECTOR)
    listing = iso.read(engine["PS2PAK.HSH"][1]).decode("latin1")
    base = engine["PS2PAK_0.PK2"][0] * SECTOR
    found = {}
    for path, size, offset in re.findall(r"(?m)^(\S+\.pak) 0 (\d+) (\d+)", listing):
        iso.seek(base + int(offset))
        pak = iso.read(int(size))
        for name, picture in PICTURES:
            if name in found:
                continue
            for m in re.finditer(re.escape((picture + ".st2").encode()), pak, re.IGNORECASE):
                header = m.start() - 24
                if header < 0 or struct.unpack_from("<I", pak, header + 4)[0] != header:
                    continue  # a mention of the name, not its entry
                raw, length = struct.unpack_from("<I", pak, header + 12)[0], struct.unpack_from("<I", pak, header + 20)[0]
                at = header + 24 + length + 24
                found[name] = pak[at:at + raw]
                print(name, "from", path)
                break
        if len(found) == len(PICTURES):
            return found
    sys.exit("the button pictures are not on this disc")


def indices8(data):
    """32x32 PSMT8 pixels sent as a 16x16 PSMCT32 rectangle."""
    out = []
    for y in range(32):
        for x in range(32):
            block = (y & ~15) * 32 + (x & ~15) * 2
            swap = (((y + 2) >> 2) & 1) * 4
            row = (((y & ~3) >> 1) + (y & 1)) & 7
            out.append(data[block + row * 64 + ((x + swap) & 7) * 4 + ((y >> 1) & 1) + ((x >> 2) & 2)])
    return out


# where a PSMCT16 column's pixels are in GS memory (in 16-bit units), and a PSMT4 column's first 8 (in 4-bit units)
COLUMN16 = [[0, 2, 8, 10, 16, 18, 24, 26, 1, 3, 9, 11, 17, 19, 25, 27],
            [4, 6, 12, 14, 20, 22, 28, 30, 5, 7, 13, 15, 21, 23, 29, 31]]
COLUMN4 = [[0, 8, 32, 40, 64, 72, 96, 104], [16, 24, 48, 56, 80, 88, 112, 120],
           [65, 73, 97, 105, 1, 9, 33, 41], [81, 89, 113, 121, 17, 25, 49, 57]]


def indices4(data):
    """32x32 PSMT4 pixels sent as a 16x16 PSMCT16 rectangle."""
    memory = bytearray(512)
    for y in range(16):
        for x in range(16):
            to, at = (y >> 3) * 256 + (((y & 7) >> 1) * 32 + COLUMN16[y & 1][x]) * 2, (y * 16 + x) * 2
            memory[to:to + 2] = data[at:at + 2]
    out = []
    for y in range(32):
        for x in range(32):
            column, row = divmod(y & 15, 4)
            nibble = column * 128 + COLUMN4[row][(x & 7) ^ (4 if column & 1 else 0)] + 2 * (x >> 3)
            byte = memory[(y >> 4) * 256 + nibble // 2]
            out.append(byte >> 4 if nibble & 1 else byte & 15)
    return out


def decode(st2):
    """The picture's 32x32 pixels as 0xRRGGBBAA."""
    if st2[:3] != b"ST2" or struct.unpack_from("<II", st2, 0xC) != (32, 32):
        sys.exit("a button picture is not as expected")
    pixels = st2[0xB4 + 1024:]
    indices = indices8(pixels) if len(pixels) == 1024 else indices4(pixels)
    out = []
    for i in indices:
        i = (i & ~0x18) | ((i & 8) << 1) | ((i & 16) >> 1)  # CSM1
        r, g, b, a = st2[0xB4 + i * 4:0xB4 + i * 4 + 4]
        a = min(255, (a * 255 + 64) // 128)
        out.append((r << 24 | g << 16 | b << 8 | a) if a else 0)
    return out


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    default = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "src", "game", "ps2_buttons.inc")
    with open(sys.argv[1], "rb") as iso:
        found = pictures(iso)
    lines = ["// The PlayStation 2 game's own button pictures (32x32), as numbers: made by tools/ps2_buttons.py from the game's",
             "// disc. They are game art, (c) Lucasfilm Entertainment Company Ltd., not under this project's licence",
             "// (THIRD_PARTY_NOTICES.md). Each: its colours (0xRRGGBBAA), then a colour's number for each pixel.", ""]
    for name, _ in PICTURES:
        pixels = decode(found[name])
        colours = sorted(set(pixels))
        lines.append("constexpr uint32_t kPs2Colours_%s[] = {" % name)
        for i in range(0, len(colours), 9):
            lines.append("    " + " ".join("0x%08X," % c for c in colours[i:i + 9]))
        lines += ["};", "constexpr uint8_t kPs2Pixels_%s[32 * 32] = {" % name]
        for y in range(32):
            lines.append("    " + ",".join(str(colours.index(p)) for p in pixels[y * 32:y * 32 + 32]) + ",")
        lines += ["};", ""]
    lines.append("constexpr Ps2Picture kPs2Pictures[] = {")
    lines += ['    { "%s", kPs2Colours_%s, kPs2Pixels_%s },' % (n, n, n) for n, _ in PICTURES] + ["};"]
    with open(sys.argv[2] if len(sys.argv) > 2 else default, "w", encoding="utf-8", newline="\n") as out:
        out.write("\n".join(lines) + "\n")


if __name__ == "__main__":
    main()
