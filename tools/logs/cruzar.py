# SPDX-License-Identifier: Apache-2.0
"""Lee como uno solo los registros del mundo de cada juego y del servidor, y dice en que no coincidieron.

  python cruzar.py <zip o carpeta>...                    informe de la partida: los zips de cada PC y el del servidor
  python cruzar.py ... --net E0000123                    toda la vida de un coche o un NPC, contada por todos
  python cruzar.py ... --tag act --desde 21:36:10 --hasta 21:36:40     lo que paso en ese rato
  python cruzar.py ... --por-minuto                      ademas, una linea por minuto

Lee scarlett_world*.jsonl (cada juego) y world-*.jsonl (servidor). Todas las lineas llevan la hora del servidor en "t". Las horas
del informe son UTC. Solo lee: no cambia nada.
"""
import argparse, bisect, collections, datetime, io, json, math, os, re, sys, zipfile

NEAR = 60.0        # metros: lo que pasa a menos de esto se ve bien
COMPARE = 120.0    # metros: hasta aqui se comparan las dos calles
FAST = 25.0        # m/s: 90 km/h, autopista
WORLD = re.compile(r"(scarlett_world[^/\\]*|world-[^/\\]*)\.jsonl$")


def clock(t):
    return datetime.datetime.fromtimestamp(t / 1000, datetime.timezone.utc).strftime("%H:%M:%S.%f")[:-3]


def median(v, q=0.5):
    v = sorted(v)
    return v[min(len(v) - 1, int(len(v) * q))] if v else float("nan")


def spread(v, unit=""):
    return "sin datos" if not v else f"mediana {median(v):.1f}{unit}, p90 {median(v, 0.9):.1f}{unit}, max {max(v):.1f}{unit} ({len(v)})"


def share(part, all_):
    return f"{part} de {all_} ({100.0 * part / all_:.0f}%)" if all_ else "ninguno"


def texts(path):
    """Cada registro del mundo de un zip o de una carpeta: su sitio y su texto."""
    if os.path.isdir(path):
        for folder, _, names in os.walk(path):
            for n in names:
                full = os.path.join(folder, n)
                if WORLD.search(n):
                    with open(full, encoding="utf-8", errors="replace") as f:
                        yield full, f
                elif n.lower().endswith(".zip"):
                    yield from texts(full)
    elif zipfile.is_zipfile(path):
        with zipfile.ZipFile(path) as z:
            for n in z.namelist():
                if WORLD.search(n):
                    with z.open(n) as f:
                        yield f"{path}!{n}", io.TextIOWrapper(f, encoding="utf-8", errors="replace")


class Side:
    """Lo que escribio un juego, o el servidor."""
    def __init__(self, who):
        self.who, self.rows = who, []

    def sort(self):
        self.rows.sort(key=lambda r: r["t"])
        self.by = collections.defaultdict(list)
        for r in self.rows:
            self.by[r.get("tag"), r.get("ev")].append(r)
        self.views = {r["t"] // 1000: r for r in self.by["me", "view"] + self.by["server", "view"]}

    def of(self, ev, *tags):
        return [r for t in tags or ("car", "npc") for r in self.by[t, ev]]


def load(paths):
    games, server, broken = {}, Side("servidor"), 0
    for path in paths:
        for name, lines in texts(path):
            rows, who = [], None
            for line in lines:
                try:
                    r = json.loads(line)
                    r["t"] = int(r["t"])
                except (ValueError, KeyError, TypeError):
                    broken += 1  # la ultima linea de un juego que se cerro de golpe
                    continue
                if r.get("local"):
                    continue     # escrito antes de saber la hora del servidor
                rows.append(r)
                who = who or (r.get("ev") == "view" and r.get("who"))
            if not rows:
                continue
            if rows[0].get("at") == "server":
                server.rows += rows
            else:
                who = who or os.path.basename(os.path.dirname(name))
                games.setdefault(who, Side(who)).rows += rows
    for s in [*games.values(), server]:
        s.sort()
    if broken: print(f"Lineas cortadas: {broken}")
    return games, server


class Track:
    """Donde estaba alguien en cada momento."""
    def __init__(self, rows):
        self.t = [r["t"] for r in rows]
        self.p = [(r["x"], r["y"], r["z"]) for r in rows]

    def at(self, t, gap=1500):
        i = bisect.bisect(self.t, t)
        if i == 0 or i >= len(self.t):
            return None
        a, b = self.t[i - 1], self.t[i]
        if b - a > gap:
            return None
        k = (t - a) / (b - a) if b > a else 0
        return tuple(self.p[i - 1][j] + (self.p[i][j] - self.p[i - 1][j]) * k for j in range(3))


def flat(a, b):
    return math.hypot(a[0] - b[0], a[1] - b[1])


def summary(games, server):
    print("== Quien escribio")
    for s in [*games.values(), server]:
        if not s.rows:
            print(f"  {s.who}: nada")
            continue
        fps = [r["fps"] for r in s.by["me", "view"]]
        speed = [r.get("v", 0) * 3.6 for r in s.by["me", "view"]]
        print(f"  {s.who}: {clock(s.rows[0]['t'])} a {clock(s.rows[-1]['t'])}, {len(s.rows)} lineas"
              + (f", FPS mediana {median(fps)} y peor decima parte {median(fps, 0.1)}, velocidad maxima {max(speed):.0f} km/h" if fps else ""))


def births(games, server):
    print("\n== Trafico y NPC: quien los trae y quien los quita")
    for g in games.values():
        for tag, name in (("car", "coches"), ("npc", "NPC")):
            ask, no = g.of("registered", tag), g.of("refused", tag)
            made, own = g.of("made", tag), g.of("game+", tag)
            if not (ask or no or made or own):
                continue
            print(f"  {g.who}, {name}: el juego creo {len(own)} y quito {len(g.of('game-', tag))}; registro {len(ask)}; rechazados {len(no)}"
                  f" {dict(collections.Counter(r.get('why') for r in no).most_common(4)) or ''}")
            print(f"    distancia al aparecer {spread([r['d'] for r in own], ' m')}")
            print(f"    distancia al registrarse {spread([r['d'] for r in ask], ' m')}; el servidor contesto en {spread([r['ms'] for r in ask], ' ms')}")
            print(f"    copias de los demas: {len(made)}, a {spread([r['d'] for r in made], ' m')}; hechas en {spread([r['ms'] for r in made], ' ms')}; fallos {len(g.of('failed', tag))}")
            print(f"    borradas aqui: {dict(collections.Counter(r.get('why') for r in g.of('deleted', tag)).most_common(7))}")
            seen = [r for r in g.of("deleted", tag) if r.get("sight") and r["d"] < 100]
            print(f"    desaparecieron a la vista, a menos de 100 m: {len(seen)} {dict(collections.Counter(r.get('why') for r in seen).most_common(4)) or ''}")
    for tag, name in (("car", "coches"), ("npc", "NPC")):
        gone = server.of("despawn", tag)
        if gone:
            print(f"  servidor, {name}: registrados {len(server.of('registered', tag))}, rechazados {len(server.of('refused', tag))}, cambios de dueno {len(server.of('owner', tag))}, "
                  f"finales {dict(collections.Counter(r.get('why') for r in gone).most_common(6))}")


def in_time(games, server):
    """Lo que paso cerca de un jugador y llevaba el otro: estaba ya en su pantalla?"""
    print(f"\n== Lo de los demas que paso a menos de {NEAR:.0f} m: estaba ya?")
    for g in games.values():
        told = {}
        for r in server.of("create"):
            if r.get("who") == g.who: told.setdefault(r["net"], r)
        ready = {}
        for r in g.of("made"): ready.setdefault(r["net"], r)
        # Lo que registro este mismo juego y paso despues a otro ya lo tenia.
        born = {r["net"] for r in g.of("registered")}
        failed = {r["net"] for r in g.of("failed")}
        # Cuando se acerca de verdad, segun el servidor.
        near = {}
        for second, v in sorted(server.views.items()):
            me = next((p for p in v["players"] if p[0] == g.who), None)
            if me is None: continue
            mine = v["owners"].index(g.who) if g.who in v["owners"] else -1
            for tag, key in (("car", "cars"), ("npc", "npcs")):
                for e in v[key]:
                    if e[1] == mine: continue
                    net = "0x%X" % (0xE0000000 | e[0])
                    if net not in born and math.hypot(e[2] - me[1], e[3] - me[2]) <= NEAR:
                        near.setdefault(net, (v["t"], tag, me[4]))
        for tag, name in (("car", "coches"), ("npc", "NPC")):
            for fast in (False, True):
                some = {n: v for n, v in near.items() if v[1] == tag and (v[2] >= FAST) == fast}
                if not some: continue
                ok = [n for n, v in some.items() if n in ready and ready[n]["t"] <= v[0] + 1000]
                late = [n for n, v in some.items() if n in ready and ready[n]["t"] > v[0] + 1000]
                never = [n for n in some if n not in ready]
                print(f"  {g.who}, {name}{' a mas de 90 km/h' if fast else ''}: a tiempo {share(len(ok), len(some))}; tarde {len(late)}; nunca {len(never)}"
                      f" (sin avisar {sum(n not in told for n in never)}, fallo al crear {sum(n in failed for n in never)})")
                wait = [ready[n]["t"] - told[n]["t"] for n in some if n in ready and n in told]
                print(f"    aviso del servidor a {spread([told[n]['d'] for n in some if n in told], ' m')}; del aviso a la copia {spread(wait, ' ms')}")
                for n in (late + never)[:4]: print(f"    por ejemplo {n} a las {clock(some[n][0])}")


def streets(games):
    """Segundo a segundo, lo que habia en las dos pantallas en el mismo sitio."""
    ids = sorted(games)
    for i, a in enumerate(ids):
        for b in ids[i + 1:]:
            A, B = games[a], games[b]
            both = sorted(A.views.keys() & B.views.keys())
            near = [s for s in both if math.hypot(A.views[s]["x"] - B.views[s]["x"], A.views[s]["y"] - B.views[s]["y"]) < COMPARE]
            print(f"\n== La misma calle: {a} y {b}, {len(near)} s a menos de {COMPARE:.0f} m de {len(both)} s juntos")
            if not near: continue
            for key, name in (("cars", "coches"), ("npcs", "NPC")):
                same, missing, alone, off, worst = 0, collections.Counter(), collections.Counter(), [], []
                for s in near:
                    va, vb = A.views[s], B.views[s]
                    # Donde los dos ven bien.
                    close = lambda e: all(math.hypot(e[2] - v["x"], e[3] - v["y"]) < COMPARE for v in (va, vb))
                    la, lb = {e[0]: e for e in va[key]}, {e[0]: e for e in vb[key]}
                    wrong = 0
                    for x, y, who in ((la, lb, b), (lb, la, a)):
                        for n, e in x.items():
                            if e[1] != 1 or not close(e): continue
                            o = y.get(n)
                            if o is None or o[1] == 2:
                                missing[who] += 1
                                wrong += 1
                            else:
                                same += 1
                                off.append(math.hypot(e[2] - o[2], e[3] - o[3]))
                    for v, who in ((va, a), (vb, b)):
                        n = sum(1 for e in v["own"] if (e[0] == 0) == (key == "cars") and close((0, 0, e[1], e[2])))
                        alone[who] += n
                        wrong += n
                    worst.append((wrong, s))
                total = same + sum(missing.values()) + sum(alone.values())
                print(f"  {name}: en las dos pantallas {share(same, total)}; faltan {dict(missing)}; solo los ve su juego {dict(alone)}")
                print(f"    distancia entre el de verdad y su copia: {spread(off, ' m')}")
                bad = [f"{clock(s * 1000)[:8]} ({w})" for w, s in sorted(worst, reverse=True)[:6] if w > 0]
                if bad: print(f"    peores momentos: {', '.join(bad)}")


def rates(games):
    """Con que ritmo de /synchz va mejor: lo mismo, separado por los Hz que habia en cada momento."""
    if not any("hz" in r for g in games.values() for r in g.by["me", "view"]): return
    print("\n== Segun los Hz (a pie, coches, trafico): /synchz")
    print("    Hz            juego          segundos  FPS  retraso de las copias  coche de verdad y copia  NPC de verdad y copia  (solo lo que se mueve)")
    for g in games.values():
        per = collections.defaultdict(lambda: {"fps": [], "delay": [], "cars": [], "npcs": []})
        for s, v in g.views.items():
            if "hz" not in v: continue
            now = per[tuple(v["hz"])]
            now["fps"].append(v["fps"])
            if v.get("delay"): now["delay"].append(v["delay"])
            for other in games.values():
                o = other.views.get(s)
                if other is g or o is None: continue
                past = other.views.get(s - 1)
                if past is None: continue
                for key, step in (("cars", 2.0), ("npcs", 0.5)):
                    # Lo aparcado siempre coincide: solo cuenta lo que se mueve.
                    was = {e[0]: e for e in past[key]}
                    real = {e[0]: e for e in o[key] if e[1] == 1 and e[0] in was and math.hypot(e[2] - was[e[0]][2], e[3] - was[e[0]][3]) > step}
                    now[key] += [math.hypot(e[2] - real[e[0]][2], e[3] - real[e[0]][3]) for e in v[key] if e[1] == 0 and e[0] in real]
        for hz, n in sorted(per.items()):
            far = lambda v: f"{median(v):.2f} m, peor {median(v, 0.9):.2f}" if v else "-"
            print(f"    {'/'.join(map(str, hz)):<13} {g.who:<14} {len(n['fps']):8} {median(n['fps']):4} {(str(median(n['delay'])) + ' ms') if n['delay'] else '-':>22}  {far(n['cars']):>23}  {far(n['npcs']):>21}")


def thefts(server):
    rows = server.of("steal")
    if not rows: return
    print("\n== Coches quitados a otro jugador")
    for r in rows: print(f"  {clock(r['t'])} {r.get('who', '?')} {r.get('net', '')}: {'si' if r.get('why') == 'yes' else 'no, ' + str(r.get('why'))}")


def clothes(games):
    print("\n== Aspecto de los NPC copiados")
    for g in games.values():
        done, made = g.of("dressed", "npc"), {r["net"]: r for r in g.of("made", "npc")}
        if not made: continue
        last = {r["net"]: r for r in done}
        print(f"  {g.who}: vestidos igual {share(sum(r['exact'] for r in last.values()), len(last))} de {len(made)} copias; como: {dict(collections.Counter(r['how'] for r in last.values()))}; en {spread([r['ms'] for r in last.values()], ' ms')}")
        models = {r["net"]: r["m"] for o in games.values() if o is not g for r in o.of("registered", "npc")}
        print(f"    con otro modelo: {sum(n in models and models[n] != r['m'] for n, r in made.items())}")


def players(games):
    print("\n== Jugadores: por donde fueron y por donde se les vio")
    for a in games.values():
        real = Track(a.by["me", "pos"])
        jumps, before = [], None
        for r in a.by["act", "did"]:
            if before is not None and r["jumps"] != before: jumps.append(r["t"])
            before = r["jumps"]
        for b in games.values():
            drawn_rows = [r for r in b.by["peer", "pos"] if r.get("who") == a.who]
            if a is b or not drawn_rows: continue
            drawn = Track(drawn_rows)
            # La copia va un poco por detras: el retraso con el que mejor encaja.
            tries = []
            for lag in range(0, 601, 20):
                off = [flat(p, q) for t, p in zip(drawn.t[::5], drawn.p[::5]) if (q := real.at(t - lag))]
                if off: tries.append((sum(off) / len(off), lag))
            if not tries: continue
            lag = min(tries)[1]
            pairs = [(t, p, q) for t, p in zip(drawn.t, drawn.p) if (q := real.at(t - lag))]
            print(f"  {a.who} en la pantalla de {b.who}: va {lag} ms por detras; se aparta {spread([flat(p, q) for _, p, q in pairs], ' m')}; de alto {spread([abs(p[2] - q[2]) for _, p, q in pairs], ' m')}")
            heard = [r["t"] for r in b.by["act", "heard"] if r.get("who") == a.who]
            for t in jumps:
                own = [q for k in range(0, 1300, 100) if (q := real.at(t + k))]
                seen = [q for k in range(0, 1300, 100) if (q := drawn.at(t + lag + k))]
                if len(own) < 5 or len(seen) < 5: continue
                at = bisect.bisect_left(heard, t)
                print(f"    salto {clock(t)}: el de verdad avanza {max(flat(own[0], q) for q in own):.2f} m y sube {max(q[2] for q in own) - own[0][2]:.2f}; la copia avanza {max(flat(seen[0], q) for q in seen):.2f} m y sube {max(q[2] for q in seen) - seen[0][2]:.2f}"
                      + (f"; llego en {heard[at] - t} ms" if at < len(heard) and heard[at] - t < 3000 else "; no llego"))


def minutes(games, server):
    print("\n== Minuto a minuto")
    for g in games.values():
        print(f"  {g.who}\n    hora   km/h  FPS  suyos  copias  esperan  sin conductor  registra  rechaza  copia  borra  se le pide al juego (coches, NPC)")
        per = collections.defaultdict(collections.Counter)
        for r in g.rows:
            if r["tag"] in ("car", "npc"): per[r["t"] // 60000][r["ev"]] += 1
        looks = collections.defaultdict(list)
        for r in g.by["me", "view"]: looks[r["t"] // 60000].append(r)
        for m, v in sorted(looks.items()):
            mine = [sum(e[1] == 1 for e in r["cars"]) for r in v]
            copies = [sum(e[1] == 0 for e in r["cars"]) for r in v]
            c = per[m]
            print(f"    {clock(m * 60000)[:5]} {median([r.get('v', 0) * 3.6 for r in v]):6.0f} {median([r['fps'] for r in v]):4} {median(mine):6} {median(copies):7} {max(r['waiting'] for r in v):8} {max(r.get('empty', 0) for r in v):14} {c['registered']:9} {c['refused']:8} {c['made']:6} {c['deleted']:6}  {', '.join(f"{min(r['share'][i] for r in v if 'share' in r)} %" for i in (0, 1)) if any('share' in r for r in v) else '-'}")


def tell(rows):
    skip = {"t", "at", "tag", "ev", "net", "x", "y", "z", "from"}
    for r in sorted(rows, key=lambda r: r["t"]):
        rest = " ".join(f"{k}={v}" for k, v in r.items() if k not in skip and not isinstance(v, list))
        place = f"({r['x']}, {r['y']}, {r['z']})" if "x" in r else ""
        print(f"{clock(r['t'])} {r['from']:<9} {r['tag']:<4} {r['ev']:<11} {r.get('net', ''):<11} {place} {rest}")


def main():
    if hasattr(sys.stdout, "reconfigure"): sys.stdout.reconfigure(encoding="utf-8")
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("logs", nargs="+")
    p.add_argument("--net")
    p.add_argument("--tag")
    p.add_argument("--desde", default="00:00:00")
    p.add_argument("--hasta", default="99")
    p.add_argument("--por-minuto", action="store_true")
    a = p.parse_args()
    games, server = load(a.logs)
    if not games and not server.rows: sys.exit("No hay ningun registro del mundo: scarlett_world*.jsonl o world-*.jsonl")
    if a.net or a.tag or a.desde != "00:00:00" or a.hasta != "99":
        rows = [dict(r, **{"from": s.who}) for s in [*games.values(), server] for r in s.rows]
        net = a.net and "0x%X" % int(a.net, 16)
        tell(r for r in rows if (not net or r.get("net") == net or r.get("car") == net) and (not a.tag or r["tag"] == a.tag)
             and r["ev"] != "view" and a.desde <= clock(r["t"]) and clock(r["t"])[:len(a.hasta)] <= a.hasta)
        return
    summary(games, server)
    births(games, server)
    if server.rows: in_time(games, server)
    streets(games)
    rates(games)
    thefts(server)
    clothes(games)
    players(games)
    if a.por_minuto: minutes(games, server)


if __name__ == "__main__":
    main()
