# SPDX-License-Identifier: Apache-2.0
"""Checks natives.txt, natives_bulk.txt and plugin.txt against the executable of the game and writes their headers for the plugin.

  python natives.py --exe <game exe> [--names <json>] [--dump <json>]   check and write the headers (needs capstone)
  python natives.py --check                                            the headers match the tables (CI)

What is checked for every function, with nothing taken on trust:
  - the hash is written inside the function itself: every handler of this game carries its own;
  - it reads exactly the cells that the table declares, with the same type of register;
  - it gives back the type that the table declares;
  - functions with angles do not convert degrees themselves, so the angles are radians.
"""
import argparse, bisect, collections, hashlib, json, os, re, struct, sys

HERE = os.path.dirname(os.path.abspath(__file__))
TABLE = os.path.join(HERE, "natives.txt")
BULK = os.path.join(HERE, "natives_bulk.txt")  # written by bulk.py
NATIVE = os.path.normpath(os.path.join(HERE, "..", "..", "native", "ScarlettNet"))
HEADER = os.path.join(NATIVE, "ScriptNatives.gen.h")
PLUGIN_TABLE = os.path.join(HERE, "plugin.txt")
# They look like questions and change the game. The plugin asks in every frame, so there they do damage.
NOT_IN_THE_PLUGIN = {0x4BFA2EE339598764: "it takes the weapon out of the hand; to look at it, use GetCurrentPedWeaponEntity"}
PLUGIN_HEADER = os.path.join(NATIVE, "PluginNatives.gen.h")
BUILD = "1.0.2.1"
STAMP = 1794606036  # PE timestamp of that build

KINDS = "evrdskufibhwmpqctEJFVOHIP_xz"
RESULTS = "0evrdgsufibhmn"
Row = collections.namedtuple("Row", "group name hash args result line sure", defaults=(True,))


def read_table(text, file="natives.txt"):
    rows, group, seen = [], "", set()
    for n, raw in enumerate(text.splitlines(), 1):
        line = raw.strip()
        if not line or line.startswith("# ") or line == "#":
            continue
        if re.fullmatch(r"\[\w+\]", line):
            group = line[1:-1]
            continue
        parts = [p.strip() for p in line.split("|")]
        sure = parts[4:] != ["?"]
        if not sure:
            parts.pop()
        if len(parts) != 4 or not re.fullmatch(r"\w+", parts[0]) or not re.fullmatch(r"0x[0-9A-F]{16}", parts[1]):
            sys.exit(f"{file}:{n}: name | hash | arguments | result")
        name, args, result = parts[0], " ".join(parts[2].split()), parts[3]
        for a in args.split():
            if a[0] not in KINDS or not re.fullmatch(r".([=#](-?(0x)?[0-9A-F.]+)?)?", a) or (a[1:] == "#" and a[0] not in "FVOHI"):
                sys.exit(f"{file}:{n}: argument {a}")
        if result not in RESULTS or len(result) != 1:
            sys.exit(f"{file}:{n}: result {result}")
        if name.lower() in seen:
            sys.exit(f"{file}:{n}: {name} is twice")
        seen.add(name.lower())
        rows.append(Row(group, name, int(parts[1], 16), args, result, n, sure))
    return rows


def digest(rows):
    return hashlib.sha256("\n".join(f"{r.name}|{r.hash:016X}|{r.args}|{r.result}{'' if r.sure else '|?'}" for r in rows).encode()).hexdigest()


class Game:
    """The executable: where each function is and what it reads."""

    def __init__(self, path):
        import capstone
        self.x = capstone.x86
        self.md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
        self.md.detail = True
        with open(path, "rb") as f:
            self.m = f.read()
        pe = struct.unpack_from("<I", self.m, 0x3C)[0]
        count, stamp = struct.unpack_from("<HI", self.m, pe + 6)
        if stamp != STAMP:
            sys.exit(f"that executable is not build {BUILD}")
        at = pe + 24 + struct.unpack_from("<H", self.m, pe + 20)[0]
        self.sections = []
        for i in range(count):
            name = self.m[at + 40 * i:at + 40 * i + 8].rstrip(b"\0").decode()
            size, rva, raw_size, raw = struct.unpack_from("<IIII", self.m, at + 40 * i + 8)
            self.sections.append((name, rva, size, raw, raw_size))
        _, _, size, raw, _ = next(s for s in self.sections if s[0] == ".pdata")
        self.functions = sorted((a, b) for a, b, _ in struct.iter_unpack("<III", self.m[raw:raw + size // 12 * 12]) if a)
        self.starts = [a for a, _ in self.functions]

    def offset(self, rva):
        for _, at, size, raw, raw_size in self.sections:
            if at <= rva < at + min(size, raw_size):
                return raw + rva - at
        return None

    def end(self, rva):
        i = bisect.bisect_right(self.starts, rva) - 1
        return self.functions[i][1] if i >= 0 and rva < self.functions[i][1] else rva + 64

    def code(self, rva, limit=8000):
        at, size = self.offset(rva), min(self.end(rva) - rva, limit)
        return [] if at is None else list(self.md.disasm(self.m[at:at + size], rva))

    def find(self, hash_):
        """The function that carries this hash, and how far in it is."""
        found, want, i = [], struct.pack("<Q", hash_), -1
        name, at, size, raw, raw_size = self.sections[0]
        while (i := self.m.find(want, i + 1, raw + min(size, raw_size))) >= 0:
            if i < raw:
                continue
            rva = i - raw + at
            k = bisect.bisect_right(self.starts, rva) - 1
            start, end = self.functions[k]
            # cmp dword [rcx+0x10], 0: every handler begins by looking at the number of arguments
            if start <= rva < end and b"\x83\x79\x10\x00" in self.m[self.offset(start):self.offset(start) + 24]:
                found.append((start, rva - start))
        return found

    def reg(self, r):
        n = self.md.reg_name(r) if r else None
        if n is None:
            return None
        if re.fullmatch(r"r\d+[dwb]?", n):
            return n.rstrip("dwb")
        base = re.sub(r"^[er]", "", n)
        base = {"al": "ax", "ah": "ax", "bl": "bx", "cl": "cx", "dl": "dx", "sil": "si", "dil": "di", "bpl": "bp"}.get(base, base)
        return "r" + base if base in ("ax", "bx", "cx", "dx", "si", "di", "bp", "sp") else n

    def use(self, rva):
        """What the function reads of its arguments, {cell: {(kind, bytes)}}, and how it writes its result."""
        x, regs, reads, writes = self.x, {"rcx": "ctx"}, collections.defaultdict(set), []
        code = self.code(rva)
        for k, i in enumerate(code):
            ops = i.operands
            for j, o in enumerate(ops):
                if o.type != x.X86_OP_MEM or o.mem.index:
                    continue
                what = regs.get(self.reg(o.mem.base))
                store = j == 0 and i.mnemonic.startswith(("mov", "vmov"))
                if what == "args" and not store:
                    if i.mnemonic == "lea" or o.mem.disp % 8:
                        raise ValueError(f"cell {o.mem.disp / 8} is read in a way that is not understood")
                    kind = "float" if i.mnemonic == "vmovss" else "pair" if o.size == 16 else "cmp" if i.mnemonic in ("cmp", "test") else "int" if i.mnemonic == "mov" else i.mnemonic
                    reads[o.mem.disp // 8].add((kind, o.size))
                if what == "ret" and store:
                    if o.mem.disp:
                        raise ValueError("the result does not start at the beginning")
                    src = ops[1]
                    kind = "zero" if src.type == x.X86_OP_IMM and src.imm == 0 else "float" if i.mnemonic == "vmovss" else "pair" if o.size == 16 else "int"
                    if kind == "int" and o.size == 8 and src.type == x.X86_OP_REG:
                        kind = self.width(code[:k], self.reg(src.reg))
                    if kind == "int" and (src.type == x.X86_OP_IMM or o.size == 4 and writes[-1:] == ["zero"]):
                        kind = "int32"  # always the same number; or the eight bytes to zero, and then the four of the number
                    writes.append(kind)
            if i.mnemonic == "call":
                for r in ("rax", "rcx", "rdx", "r8", "r9", "r10", "r11"):
                    regs.pop(r, None)
                continue
            new = None
            if i.mnemonic == "mov" and ops[0].type == x.X86_OP_REG and ops[0].size == 8:
                if ops[1].type == x.X86_OP_REG:
                    new = regs.get(self.reg(ops[1].reg))
                elif ops[1].type == x.X86_OP_MEM and regs.get(self.reg(ops[1].mem.base)) == "ctx":
                    new = {0: "args", 8: "ret"}.get(ops[1].mem.disp)
            for r in i.regs_access()[1]:
                regs.pop(self.reg(r), None)
            if new:
                regs[self.reg(ops[0].reg)] = new
        return dict(reads), writes

    def width(self, before, reg):
        """Whether the whole register or only its low 32 bits were the result."""
        for i in reversed(before):
            if i.mnemonic == "cdqe" and reg == "rax":
                return "int32"
            if i.mnemonic == "call":
                return "int64" if reg == "rax" else "int"
            if i.operands and i.operands[0].type == self.x.X86_OP_REG and self.reg(i.operands[0].reg) == reg:
                if i.operands[0].size < 8 or i.mnemonic.startswith(("movzx", "movsx", "set")):
                    return "int32"
                if i.mnemonic == "mov" and i.operands[1].type == self.x.X86_OP_REG:
                    reg = self.reg(i.operands[1].reg)
                    continue
                return "int64"
        return "int"

    def converts_degrees(self, rva, depth=1, seen=None):
        seen = set() if seen is None else seen
        if rva in seen or self.offset(rva) is None:
            return False
        seen.add(rva)
        end = self.end(rva)
        for i in self.code(rva):
            for o in i.operands:
                if o.type == self.x.X86_OP_MEM and self.md.reg_name(o.mem.base) == "rip" and i.mnemonic.startswith("v"):
                    at = self.offset(i.address + i.size + o.mem.disp)
                    if at is not None and any(abs(struct.unpack_from("<f", self.m, at)[0] / v - 1) < 1e-5 for v in (57.29577951, 0.01745329252)):
                        return True
                if o.type == self.x.X86_OP_IMM and i.mnemonic in ("call", "jmp") and depth and not rva <= o.imm < end:
                    if self.converts_degrees(o.imm, depth - 1, seen):
                        return True
        return False


INT = {("int", 1), ("int", 4), ("cmp", 4), ("cmp", 1)}
FITS = {"f": {("float", 4)}, "d": {("float", 4)}, "s": {("float", 4)}, "k": {("float", 4)}, "u": {("float", 4)}, "i": INT, "b": INT, "w": INT, "h": {("int", 4)}, "m": {("int", 8)}, "p": INT, "c": {("vmovsd", 8)}}
FITS.update({k: {("int", 8)} for k in "EJFVOHIP"})
GIVES = {"e": {"pair"}, "v": {"pair"}, "r": {"pair"}, "f": {"float"}, "d": {"float"}, "s": {"float"}, "u": {"float"}, "g": {"float"}, "n": {"float"},
         "i": {"int32"}, "b": {"int32"}, "h": {"int32"}, "m": {"int64"}, "0": set()}


def check(game, row):
    """Returns (rva, mark), or the reason why the line is wrong."""
    found = game.find(row.hash)
    if len(found) != 1:
        return f"its hash is in {len(found)} functions"
    rva, mark = found[0]
    try:
        reads, writes = game.use(rva)
    except ValueError as e:
        return str(e)
    cell = 0
    for a in row.args.split():
        k = a[0]
        if k == "_":
            continue
        if k in "xz":
            if reads.pop(cell, None):
                return f"cell {cell} is read"
            cell += 1
            continue
        if k in "evrq":
            two = [reads.pop(cell, set()), reads.pop(cell + 1, set())]
            if two != [{("pair", 16)}, set()] and two != [{("int", 8)}, {("int", 8)}]:
                return f"cells {cell} and {cell + 1} are not read as {a}: {two}"
            cell += 2
            continue
        if k == "t":
            if reads.pop(cell, set()) != {("int", 8)} or reads.pop(cell + 1, None):
                return f"cells {cell} and {cell + 1} are not read as {a}"
            cell += 2
            continue
        got = reads.pop(cell, set())
        if not got or not got <= FITS[k]:
            return f"cell {cell} is not read as {a}: {got}"
        cell += 1
    if reads:
        return f"it also reads {reads}"
    given = {w for w in writes if w != "zero"}
    # Some functions of this game are empty and always answer 0.
    if row.result != "0" and given != GIVES[row.result] and not (row.result in "ibh" and set(writes) == {"zero"}):
        return f"its result is not {row.result}: {writes}"
    if row.result == "0" and given:
        return f"it gives a result that the table does not say: {writes}"
    if (any(a[0] in "dr" for a in row.args.split()) or row.result in "drg") and game.converts_degrees(rva):
        return "it converts degrees: the angles may not be radians"
    return rva, mark


def write_header(rows, places, first):
    """The first ones are those of natives.txt; the ones of the bulk go behind."""
    out = ["// SPDX-License-Identifier: Apache-2.0",
           "// Written by tools/natives/natives.py. Do not edit: change natives.txt and run it again.",
           f"// Table {digest(rows)}", "#pragma once", "", "namespace scarlett::script {", "",
           f"/// {len(rows)} functions, {len({r.hash for r in rows})} different in the game. Build {BUILD}. From row {first} on nobody has gone over them one by one.",
           f"inline constexpr size_t kFirstOfBulk = {first};", "inline constexpr Native kNatives[] = {"]
    for r in rows:
        rva, mark = places[r.name]
        out.append(f'    {{"{r.name}", 0x{r.hash:016X}ull, 0x{rva:08X}u, {mark}, "{r.args}", \'{r.result}\'{"" if r.sure else ", false"}}},')
    out += ["};", "", "}  // namespace scarlett::script", ""]
    with open(HEADER, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(out))


CPP = {"e": ("abi::NativeHandle", "E"), "v": ("const abi::Vec3&", "V"), "r": ("const abi::Vec3&", "V"), "f": ("float", "F"), "d": ("float", "F"), "i": ("int32_t", "I"),
       "b": ("bool", "B"), "h": ("uint32_t", "H"), "m": ("uint64_t", "M"), "P": ("const void*", "P"),
       "c": ("uint64_t", "M")}
CPP_RESULT = {"0": ("void", ""), "e": ("abi::NativeHandle", ".E()"), "v": ("abi::Vec3", ".V()"), "f": ("float", ".F()"), "d": ("float", ".F()"),
              "i": ("int32_t", ".I()"), "b": ("bool", ".B()"), "h": ("uint32_t", ".H()"), "m": ("uint64_t", ".M()")}


def write_plugin_header(rows, places):
    """One typed function for each row, so that the compiler sees a wrong argument."""
    out = ["// SPDX-License-Identifier: Apache-2.0",
           "// Written by tools/natives/natives.py. Do not edit: change plugin.txt and run it again.",
           f"// Table {digest(rows)}", "#pragma once", "", "namespace scarlett::game {", "", "enum class Fn : uint16_t {"]
    out += [f"    {r.name}," for r in rows]
    out += ["};", "", f"/// {len(rows)} functions. Build {BUILD}.", "inline constexpr Row kRows[] = {"]
    for r in rows:
        rva, mark = places[r.name]
        out.append(f'    {{"{r.name}", 0x{r.hash:016X}ull, 0x{rva:08X}u, {mark}}},  // {r.args} -> {r.result}')
    out += ["};", ""]
    for r in rows:
        params, body, n = ["uintptr_t base"], [], 0
        for a in r.args.split():
            if a[0] == "x":
                body.append("a.Skip();")
                continue
            if a[0] not in CPP or "=" in a:
                sys.exit(f"plugin.txt:{r.line}: argument {a} has no C++ type")
            kind, put = CPP[a[0]]
            if "#" in a:
                body.append("a.E(abi::NativeHandle{});" if a == "e#0" else f"a.{put}({a[2:]});")
                continue
            n += 1
            params.append(f"{kind} p{n}")
            body.append(f"a.{put}(p{n});")
        kind, take = CPP_RESULT[r.result]
        call = f"Ask(base, Fn::{r.name}, a){take};"
        out.append(f"inline {kind} {r.name}({', '.join(params)}) {{ Args a; {' '.join(body)} {'' if r.result == '0' else 'return '}{call} }}")
    out += ["", "}  // namespace scarlett::game", ""]
    with open(PLUGIN_HEADER, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(out))


def check_plugin_header(rows):
    with open(PLUGIN_HEADER, encoding="utf-8") as f:
        text = f.read()
    lines = re.findall(r'^    \{"(\w+)", 0x([0-9A-F]{16})ull, 0x[0-9A-F]{8}u, \d+\},  // (.*) -> (.)$', text, re.M)
    if f"// Table {digest(rows)}\n" not in text or lines != [(r.name, f"{r.hash:016X}", r.args, r.result) for r in rows]:
        sys.exit("PluginNatives.gen.h does not match plugin.txt: run natives.py --exe")


def check_names(rows, path):
    """The names come from public databases: which ones agree on each."""
    with open(path, encoding="utf-8") as f:
        known = {int(x["id"], 16): x for x in json.load(f)["natives"]}
    out = {}
    for r in rows:
        x = known.get(r.hash)
        out[r.name] = (x["g"], x["c"]) if x else ("", "missing")
    return out


def check_bulk(bulk, own):
    """No line of the bulk is one that bulk_rules.txt denies, also by its hash."""
    import bulk as tool
    deny, _, _ = tool.read_rules()
    for r in bulk:
        why = tool.denied(r.name, deny) or (r.hash in {o.hash for o in own} and "natives.txt has it")
        if why:
            sys.exit(f"natives_bulk.txt:{r.line}: {r.name}: {why}")


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--exe")
    p.add_argument("--names")
    p.add_argument("--plugin", default=os.path.join(os.path.dirname(HEADER), "GameAbi.h"))
    p.add_argument("--dump", help="writes what is known of each function, for the report")
    p.add_argument("--check", action="store_true")
    a = p.parse_args()
    with open(TABLE, encoding="utf-8") as f:
        rows = read_table(f.read())
    first = len(rows)
    with open(BULK, encoding="utf-8") as f:
        rows += read_table(f.read(), "natives_bulk.txt")
    if len({r.name.lower() for r in rows}) != len(rows):
        sys.exit("natives_bulk.txt has names that natives.txt also has: run bulk.py")
    with open(PLUGIN_TABLE, encoding="utf-8") as f:
        own = read_table(f.read(), "plugin.txt")
    for r in own:
        if r.hash in NOT_IN_THE_PLUGIN:
            sys.exit(f"plugin.txt:{r.line}: {r.name}: {NOT_IN_THE_PLUGIN[r.hash]}")
    if a.check:
        with open(HEADER, encoding="utf-8") as f:
            text = f.read()
        lines = re.findall(r'^    \{"(\w+)", 0x([0-9A-F]{16})ull, 0x[0-9A-F]{8}u, \d+, "([^"]*)", \'(.)\'(, false)?\},$', text, re.M)
        if (f"// Table {digest(rows)}\n" not in text or f"kFirstOfBulk = {first};" not in text
                or lines != [(r.name, f"{r.hash:016X}", r.args, r.result, "" if r.sure else ", false") for r in rows]):
            sys.exit("ScriptNatives.gen.h does not match natives.txt and natives_bulk.txt: run natives.py --exe")
        check_bulk(rows[first:], rows[:first])
        check_plugin_header(own)
        print(f"natives: {len(rows)} functions for scripts ({len(rows) - first} of the bulk, {sum(not r.sure for r in rows)} with a name to be reviewed) and {len(own)} for the plugin, the headers match the tables")
        return
    if not a.exe:
        p.error("--exe or --check")
    game, places, own_places, bad = Game(a.exe), {}, {}, []
    for file, table, put in (("natives.txt", rows[:first], places), ("natives_bulk.txt", rows[first:], places), ("plugin.txt", own, own_places)):
        for r in table:
            got = check(game, r)
            if isinstance(got, str):
                bad.append(f"{file}:{r.line}: {r.name}: {got}")
            else:
                put[r.name] = got
    names = check_names(rows, a.names) if a.names else {}
    with open(a.plugin, encoding="utf-8") as f:
        used = {int(v, 16) for v in re.findall(r"0x([0-9A-Fa-f]{8})ULL", f.read())}
    for r in rows[:first]:
        if r.name in places and names and names[r.name][1] not in ("verified", "corroborated") and places[r.name][0] not in used:
            bad.append(f"natives.txt:{r.line}: {r.name}: only one source gives that name ({names[r.name][1]})")
    if bad:
        sys.exit("\n".join(bad) + f"\n{len(bad)} of {len(rows)} wrong: nothing written")
    check_bulk(rows[first:], rows[:first])
    write_header(rows, places, first)
    write_plugin_header(own, own_places)
    if a.dump:
        with open(a.dump, "w", encoding="utf-8") as f:
            json.dump([dict(r._asdict(), rva=places[r.name][0], game=names.get(r.name, ("", ""))[0], source=names.get(r.name, ("", ""))[1],
                            plugin=places[r.name][0] in used) for r in rows], f, indent=0)
    print(f"natives: {len(rows)} functions for scripts ({len(rows) - first} of the bulk) and {len(own)} for the plugin checked against the executable, 0 wrong")


if __name__ == "__main__":
    main()
