# SPDX-License-Identifier: Apache-2.0
"""Writes ScriptControls.gen.h from controls.txt: the controls that the resources of FiveM call by their number.

  python controls.py --exe <game exe>    looks for each name in the game and writes the header
  python controls.py --check             the header has the same controls as controls.txt (CI)

The game keeps the hash of the name of each of its controls in one table. A name that is there is a control of this game, and
can be turned off with DisableControlAction. The rest are only a key and a button.
"""
import argparse, os, re, struct, sys

import natives

TABLE = os.path.join(natives.HERE, "controls.txt")
HEADER = os.path.join(natives.NATIVE, "ScriptControls.gen.h")
KEYS = {"MOUSE_LEFT": 1, "MOUSE_RIGHT": 2, "MOUSE_MIDDLE": 4, "BACK": 8, "TAB": 9, "RETURN": 13, "NUMPADENTER": 13, "CAPITAL": 20, "ESCAPE": 27, "SPACE": 32, "PAGEUP": 33, "PAGEDOWN": 34,
        "HOME": 36, "LEFT": 37, "UP": 38, "RIGHT": 39, "DOWN": 40, "INSERT": 45, "DELETE": 46, "ADD": 107, "SUBTRACT": 109, "LSHIFT": 160, "LCONTROL": 162, "LMENU": 164,
        "EQUALS": 187, "COMMA": 188, "MINUS": 189, "PERIOD": 190, "GRAVE": 192, "LBRACKET": 219, "RBRACKET": 221, "IOM_WHEEL_UP": 0x120, "IOM_WHEEL_DOWN": 0x121}
PAD = {"-": 0, "UP": 0x100, "DOWN": 0x101, "LEFT": 0x102, "RIGHT": 0x103, "START": 0x104, "BACK": 0x105, "L3": 0x106, "R3": 0x107, "LB": 0x108, "RB": 0x109, "A": 0x10C, "B": 0x10D, "X": 0x10E, "Y": 0x10F, "LT": 0x110, "RT": 0x111}


def key(name):
    if len(name) == 1 and name.isalnum():
        return ord(name)
    if m := re.fullmatch(r"NUMPAD(\d)", name):
        return 96 + int(m[1])
    if m := re.fullmatch(r"F(\d+)", name):
        return 111 + int(m[1])
    return KEYS[name]


def joaat(text):
    h = 0
    for c in text.lower().encode():
        h = (h + c) & 0xFFFFFFFF
        h = (h + (h << 10)) & 0xFFFFFFFF
        h ^= h >> 6
    h = (h + (h << 3)) & 0xFFFFFFFF
    h ^= h >> 11
    return (h + (h << 15)) & 0xFFFFFFFF


def read():
    rows = []
    for line in open(TABLE, encoding="utf-8"):
        if line.strip() and not line.startswith("#"):
            number, name, keys, pad = line.split()
            if int(number) != len(rows):
                sys.exit(f"control {number} is not in its place")
            rows.append((name, [] if keys == "-" else [key(k) for k in keys.split(",")][:3], PAD[pad]))
    return rows


def table(data, hashes):
    """Where most of the names are together. One of them alone, somewhere else, is only a number that looks like it."""
    places = sorted((m.start(), h) for h in hashes for m in re.finditer(re.escape(struct.pack("<I", h)), data))
    best, group = [], []
    for at, h in places:
        if group and at - group[-1][0] > 256:
            group = []
        group.append((at, h))
        if len(group) > len(best):
            best = group
    return {h for _, h in best}


def write(rows, there):
    out = ["// SPDX-License-Identifier: Apache-2.0", "// Written by tools/natives/controls.py. Do not edit: change controls.txt and run it again.", "#pragma once", "", "#include <cstdint>", "",
           "namespace scarlett::script {", "", "/// One control of FiveM, by its number: the hash of its name, whether this game has it, its keys and its button of the pad.",
           "struct Control { uint32_t name; bool here; uint16_t keys[3]; uint16_t pad; };", f"/// {len(there)} of {len(rows)} are controls of build {natives.BUILD}.", "inline constexpr Control kControls[] = {"]
    for name, keys, pad in rows:
        h = joaat("INPUT_" + name)
        out.append(f"    {{0x{h:08X}u, {'true' if h in there else 'false'}, {{{', '.join(map(str, (keys + [0, 0, 0])[:3]))}}}, {pad}}},  // {name}")
    return "\n".join(out + ["};", "", "}  // namespace scarlett::script", ""])


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--exe")
    p.add_argument("--check", action="store_true")
    a = p.parse_args()
    rows = read()
    if a.check:
        had = open(HEADER, encoding="utf-8").read().replace("\r\n", "\n")
        there = {int(m[1], 16) for m in re.finditer(r"\{0x([0-9A-F]{8})u, true", had)}
        if had != write(rows, there):
            sys.exit("ScriptControls.gen.h is not what controls.txt says: run controls.py --exe")
        print(f"{len(rows)} controls, {len(there)} of the game")
        return
    with open(a.exe, "rb") as f:
        data = f.read()
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    if struct.unpack_from("<I", data, pe + 8)[0] != natives.STAMP:
        sys.exit(f"that executable is not build {natives.BUILD}")
    there = table(data, {joaat("INPUT_" + r[0]) for r in rows})
    with open(HEADER, "w", encoding="utf-8", newline="\n") as f:
        f.write(write(rows, there))
    print(f"{len(rows)} controls, {len(there)} of the game")


main()
