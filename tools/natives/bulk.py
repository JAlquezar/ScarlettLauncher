# SPDX-License-Identifier: Apache-2.0
"""Writes natives_bulk.txt: the functions of the game that have a known name and that nobody has gone over one by one.

  python bulk.py --exe <game exe> --names <json>      needs capstone; then run natives.py --exe

A public list says only the name of each hash and, roughly, what its arguments are. The rest comes from the executable:
how many cells each function reads, with what type of register, and what it gives back. A function enters only if both agree.

It stays out, and the summary says how many, when:
  - it wants the address of some memory: nobody has seen how much of it the game writes;
  - it reads something else than the list says, or none of what the list says;
  - bulk_rules.txt denies it, with the reason;
  - natives.txt already has it.
"""
import argparse, collections, fnmatch, json, os, re, sys

import natives

RULES = os.path.join(natives.HERE, "bulk_rules.txt")
# The list says how sure it is of each name. With any other word than these, only one source gives it.
SURE = ("verified", "corroborated")
INT, FLOAT, WIDE, PAIR = natives.INT, {("float", 4)}, {("int", 8)}, {("pair", 16)}


def read_rules(path=RULES):
    deny, fix, mine = {}, {}, set()
    with open(path, encoding="utf-8") as f:
        for n, raw in enumerate(f, 1):
            line = raw.strip()
            if not line or line.startswith("#"):
                continue
            word, _, rest = line.partition(" ")
            left, _, right = (s.strip() for s in rest.partition("|"))
            if word == "deny" and left and right:
                deny[left] = right
            elif word == "fix" and left and right:
                fix[left] = dict(p.split("=", 1) for p in right.split())
            elif word == "mine" and rest:
                mine.update(rest.split())
            else:
                sys.exit(f"{os.path.basename(path)}:{n}: deny, fix or mine")
    return deny, fix, mine


def denied(name, deny):
    """The reason, or None."""
    return next((why for pattern, why in deny.items() if fnmatch.fnmatchcase(name, pattern)), None)


def letters(params, reads):
    """One letter for each argument of the list, or the reason why it does not agree with the executable."""
    reads, out, cell = dict(reads), [], 0
    if params and not reads:
        return "it reads nothing of what the list says"
    for kind in params:
        if kind in ("entity", "vector3"):
            two = [reads.pop(cell, set()), reads.pop(cell + 1, set())]
            if two not in ([PAIR, set()], [WIDE, WIDE]):
                return f"{kind} is not read as two cells"
            out.append("e" if kind == "entity" else "v=0")
            cell += 2
            continue
        got = reads.pop(cell, set())
        cell += 1
        if not got:
            out.append("z=0")
        elif got <= FLOAT and kind != "bool":
            out.append("f=0")
        elif got <= INT and kind != "float":
            # "w": this game has hashes where FiveM has names, and the list calls both a whole number.
            out.append("b=0" if kind == "bool" else "h=0" if kind == "uint" and got <= natives.FITS["h"] else "w=0")
        elif got == WIDE:
            return "it wants the address of some memory, or a number of 64 bits"
        else:
            return f"{kind} is read as something else"
    return "it reads more than the list says" if reads else out


QUESTION = re.compile(r"(Is|Are|Was|Has|Have|Does|Did|Can|Should|Will)[A-Z]")


def result(name, kind, writes):
    given = {w for w in writes if w != "zero"}
    if kind in ("int", "any") and QUESTION.match(name) and given <= {"int32"} and writes:
        return "b"  # in Lua a 0 is true: a question has to answer false
    if not given:
        return {"bool": "b", "int": "i", "uint": "h", "float": "f"}.get(kind, "0") if writes else "0"
    if given == {"int32"}:
        return {"bool": "b", "uint": "h"}.get(kind, "i")
    if given == {"float"}:
        return "f"
    if given == {"pair"} and kind in ("entity", "vector3"):
        return "e" if kind == "entity" else "v"
    return None


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--exe", required=True)
    p.add_argument("--names", required=True)
    p.add_argument("--why", nargs="*", default=[], help="say why these functions are left out")
    a = p.parse_args()
    deny, fix, mine = read_rules()
    with open(natives.TABLE, encoding="utf-8") as f:
        own = natives.read_table(f.read())
    have, taken = {r.hash for r in own}, {r.name.lower() for r in own}
    with open(a.names, encoding="utf-8") as f:
        known = json.load(f)["natives"]
    game, out, groups = natives.Game(a.exe), collections.Counter(), collections.defaultdict(list)
    used, refused, left = set(), [], {}
    for x in sorted(known, key=lambda x: x["n"]):
        name, hash_ = x["n"], int(x["id"], 16)
        if hash_ in have or name.lower() in taken:
            out["natives.txt already has it"] += 1
            continue
        if (why := denied(name, deny)):
            refused.append(name)
            left[name] = why
            continue
        found = game.find(hash_)
        if len(found) != 1:
            left[name] = "it is not in the executable"
            out[left[name]] += 1
            continue
        try:
            reads, writes = game.use(found[0][0])
        except ValueError:
            left[name] = "the executable is not understood there"
            out[left[name]] += 1
            continue
        args, gives = letters(x["p"], reads), result(name, x["r"], writes)
        if isinstance(args, str) or gives is None:
            left[name] = args if isinstance(args, str) else "what it gives back is not what the list says"
            out[left[name]] += 1
            continue
        if name in mine:
            used.add(name)
            args[0] = {"e": "q", "w=0": "p", "h=0": "p"}.get(args[0]) or sys.exit(f"{name}: its first argument is not a player")
        for at, letter in fix.get(name, {}).items():
            used.add(name)
            if at == "result":
                gives = letter
            elif int(at) > len(args):
                sys.exit(f"{name}: it has no argument {at}")
            else:
                args[int(at) - 1] = letter if letter[0] == "e" else letter + "=0"
        taken.add(name.lower())
        groups[x["ns"].lower()].append(f"{name:<52} | 0x{hash_:016X} | {' '.join(args):<44} | {gives}{'' if x['c'] in SURE else ' | ?'}")
    if (lost := (set(fix) | mine) - used):
        sys.exit(f"bulk_rules.txt talks about functions that are not in the table: {', '.join(sorted(lost))}")
    head = ["# Written by bulk.py from the executable of build 1.0.2.1 and a public list of names. Do not edit: change bulk_rules.txt and run it",
            "# again. The format and the letters are the ones of natives.txt, and natives.py checks every line in the same way. A line that",
            '# ends with "?" has a name that only one source gives: it reads those arguments, but it may do something else.']
    rows = sum(len(v) for v in groups.values())
    with open(natives.BULK, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(head + [line for g in sorted(groups) for line in ["", f"[{g}]"] + groups[g]]) + "\n")
    unsure = sum(line.endswith("| ?") for v in groups.values() for line in v)
    print(f"bulk: {rows} functions, {unsure} with a name that only one source gives; {len(refused)} denied: {', '.join(refused)}")
    for why, n in out.most_common():
        print(f"  {n:5} out: {why}")
    for name in a.why:
        print(f"  {name}: {left.get(name, 'it is in the table, or nobody has published it')}")


if __name__ == "__main__":
    main()
