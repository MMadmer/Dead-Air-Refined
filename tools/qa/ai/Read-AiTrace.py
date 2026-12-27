#!/usr/bin/env python3
"""Reads the decision traces of the console command ai_trace_all (docs/dead-air/NPC_AI.md, "Console diagnostics").

    Read-AiTrace.py show <trace> [--object <id or part of a name>] [--event <name>] [--limit <n>]
    Read-AiTrace.py compare <trace> <trace> [--time] [--limit <n>]
    Read-AiTrace.py cost <trace> [<trace>]
    Read-AiTrace.py poses <trace> [<trace>]

compare aligns two traces by the object and the order of its own records, because jobs interleave the objects anew in
every run. It names the first record that differs of every object that differs, the earliest first, and ends with 1 when
there is one. --time also compares the time of each record. poses tells by the kind of creature how far standing feet
slide, how far bullets leave from where the barrel and the body point, and how far off a strike is when it is judged.
"""
import argparse
import collections
import struct
import sys

MAGIC, VERSION = 0x54494147, 1
RECORD = struct.Struct("<IIHBBIII")
EVENTS = ("state", "enemy", "danger", "capture", "release", "squad", "motion", "path_asked", "path_built", "action",
          "switch", "alife_release", "alife_update", "cost", "footfall", "shot", "blow", "shaken")
WORK = ("schedule", "frame", "vision", "object_handler", "offline")
COST = EVENTS.index("cost")
SEEN = tuple(EVENTS.index(name) for name in ("footfall", "shot", "blow", "shaken"))
NO_OBJECT = 0xFFFF

Record = collections.namedtuple("Record", "frame time object event aux a b c")


class Trace:
    def __init__(self, path):
        with open(path, "rb") as file:
            data = file.read()
        magic, version, count, self.dropped, names = struct.unpack_from("<5I", data)
        if magic != MAGIC or version != VERSION:
            sys.exit(f"{path}: not a trace of version {VERSION}")
        at, self.names = 20, {}
        for _ in range(names):
            object_id, size = struct.unpack_from("<HH", data, at)
            self.names[object_id] = data[at + 4:at + 4 + size].decode("cp1251", "replace").split("|", 2)
            at += 4 + size
        self.records = [Record(*r) for r in RECORD.iter_unpack(data[at:at + count * RECORD.size])]
        if self.dropped:
            print(f"{path}: {self.dropped} records were dropped", file=sys.stderr)

    def name(self, object_id):
        if object_id == NO_OBJECT:
            return "-"
        return f"#{object_id} {self.names.get(object_id, ('?', '?', '?'))[2]}"

    def kind(self, object_id):
        return self.names.get(object_id, ("?", "?", "?"))[0]


def value(number):
    return "-" if number == 0xFFFFFFFF else str(number)


def line(trace, r):
    event = EVENTS[r.event] if r.event < len(EVENTS) else str(r.event)
    return (f"{r.frame:6} {r.time / 1000:9.3f}  {trace.name(r.object):40} {event:13} "
            f"{value(r.a):>10} {value(r.b):>10} {value(r.c):>10} {r.aux}")


def show(options):
    trace, shown = Trace(options.trace), 0
    for r in trace.records:
        if options.event and (r.event >= len(EVENTS) or EVENTS[r.event] != options.event):
            continue
        if options.object and options.object not in (str(r.object), "") and options.object not in trace.name(r.object):
            continue
        print(line(trace, r))
        shown += 1
        if shown == options.limit:
            break
    return 0


def by_object(trace):
    result = collections.defaultdict(list)
    for r in trace.records:
        if r.event != COST and r.event not in SEEN:
            result[r.object].append(r)
    return result


def compare(options):
    first, second = Trace(options.trace), Trace(options.other)
    a, b = by_object(first), by_object(second)
    fields = (lambda r: r[3:] + (r.frame, r.time)) if options.time else (lambda r: r[3:])
    differences = []
    for object_id in sorted(a.keys() | b.keys()):
        mine, other = a.get(object_id, []), b.get(object_id, [])
        at = next((i for i, (x, y) in enumerate(zip(mine, other)) if fields(x) != fields(y)), None)
        if at is None and len(mine) != len(other):
            at = min(len(mine), len(other))
        if at is not None:
            x, y = (rows[at] if at < len(rows) else None for rows in (mine, other))
            differences.append((min(r.time for r in (x, y) if r), object_id, at, x, y))
    differences.sort(key=lambda d: d[:2])
    for _, object_id, at, x, y in differences[:options.limit]:
        print(f"{first.name(object_id)}: record {at + 1} of {len(a.get(object_id, []))} and {len(b.get(object_id, []))}")
        print("  < " + (line(first, x) if x else "no more records"))
        print("  > " + (line(second, y) if y else "no more records"))
    records = sum(map(len, a.values()))
    print(f"{len(a.keys() | b.keys())} objects, {records} records: {len(differences)} objects differ")
    return 1 if differences else 0


def cost_table(trace):
    table = collections.defaultdict(list)
    for r in trace.records:
        if r.event == COST:
            table[trace.kind(r.object), WORK[r.aux] if r.aux < len(WORK) else str(r.aux)].append(r.a)
    return table


def poses(options):
    for path in options.traces:
        trace = Trace(path)
        rows = collections.defaultdict(list)
        for r in trace.records:
            if r.event in SEEN:
                rows[trace.kind(r.object), r.event, EVENTS[r.event] == "shot" and r.aux == 1].append(r)
        print(path)
        for (kind, event, dying), records in sorted(rows.items()):
            def spread(values):
                values = sorted(values)
                return " / ".join(f"{values[int((len(values) - 1) * share)]:7.1f}" for share in (0.5, 0.9, 1.0))
            print(f"  {kind:24} {'last shot' if dying else EVENTS[event]:9} {len(records):6}", end="  ")
            if EVENTS[event] == "footfall":
                print(f"slid, mm: {spread([r.a for r in records])}   stood, ms: {spread([r.b for r in records])}")
            elif EVENTS[event] == "shot":
                print(f"off the barrel, deg: {spread([r.a / 100 for r in records])}   off the body: "
                      f"{spread([r.b / 100 for r in records])}   from the muzzle, mm: {spread([r.c for r in records])}")
            elif EVENTS[event] == "shaken":
                print(f"off the point, deg: {spread([r.a / 100 for r in records])}   "
                      f"for, ms: {spread([r.b for r in records])}")
            else:
                hits = [r.c for r in records if r.aux == 1]
                print(f"hit {len(hits)}", end="")
                print(f", away then, mm: {spread(hits)}" if hits else "")


def cost(options):
    traces = [Trace(options.trace)] + ([Trace(options.other)] if options.other else [])
    tables = [cost_table(t) for t in traces]
    frames = [max((r.frame for r in t.records), default=0) + 1 for t in traces]
    head = "".join(f" {'updates':>9} {'mean us':>9} {'p99 us':>9} {'max us':>9} {'us/frame':>9}" for _ in traces)
    print(f"{'class':10} {'work':15}{head}")
    keys = {key for table in tables for key in table}
    for key in sorted(keys, key=lambda k: -sum(tables[0].get(k, [0]))):
        row = f"{key[0]:10} {key[1]:15}"
        for table, count in zip(tables, frames):
            samples = sorted(table.get(key, []))
            if not samples:
                row += f" {0:9} {'-':>9} {'-':>9} {'-':>9} {'-':>9}"
                continue
            total = sum(samples) / 1000
            row += (f" {len(samples):9} {total / len(samples):9.2f} {samples[len(samples) * 99 // 100] / 1000:9.2f}"
                    f" {samples[-1] / 1000:9.2f} {total / count:9.2f}")
        print(row)
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(required=True)
    command = commands.add_parser("show")
    command.add_argument("trace")
    command.add_argument("--object")
    command.add_argument("--event", choices=EVENTS)
    command.add_argument("--limit", type=int, default=200)
    command.set_defaults(run=show)
    command = commands.add_parser("compare")
    command.add_argument("trace")
    command.add_argument("other")
    command.add_argument("--time", action="store_true")
    command.add_argument("--limit", type=int, default=20)
    command.set_defaults(run=compare)
    command = commands.add_parser("cost")
    command.add_argument("trace")
    command.add_argument("other", nargs="?")
    command.set_defaults(run=cost)

    command = commands.add_parser("poses")
    command.add_argument("traces", nargs="+")
    command.set_defaults(run=poses)
    options = parser.parse_args()
    return options.run(options)


if __name__ == "__main__":
    sys.exit(main())
