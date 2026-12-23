"""Serial protocol and workload invariants shared by acquisition and analysis."""
import re

NAMES = "rr stride sjf srtf hrrn edf mlfq mlq fifo priority_np priority_p priority_rr lottery".split()
PROTOCOLS = ("original", "controlled", "special")
BURSTS = {
    "W1": [100, 100, 200, 200, 400, 400, 800],
    "W2": [200, 300, 400, 500, 600],
    "W3": [100] * 7 + [1000],
    "W4": [100, 150, 200, 250, 300, 400, 500, 600],
    "P1": [600, 220, 80], "P2": [600, 150, 150], "P3": [200, 300, 400],
    "P4": [3000] * 5, "P5": [300],
}
PRIORITIES = {"W4": [1, 2, 3, 4, 5, 1, 2, 3], "P2": [1, 5, 5], "P4": [1, 2, 3, 4, 5]}
PROBES = {"P1": (8, 2, 3), "P2": (9, 10, 11), "P3": (0, 11), "P4": (0, 1, 12), "P5": (6,)}
RAW = "algo workload run pid burst_units burst_ms arrival_ms start_ms finish_ms".split()
META = "pid job release_ms priority work cpu_ticks level1_tick level2_tick".split()


def cases(index):
    for mode, protocol in enumerate(PROTOCOLS, 1):
        for name in BURSTS:
            if (name in PROBES) != (mode == 3):
                continue
            if mode == 3 and index not in PROBES[name]:
                continue
            for run in range(1, 6):
                yield mode * 1000 + int(name[1]) * 10 + run, (protocol, name, run)


def check(condition, reason):
    if not condition:
        raise ValueError(reason)


def parse_round(lines, algo, coefficient):
    _, protocol, tag, name, run, seed, base = lines[0].split(",")
    run, seed, base = int(run), int(seed), int(base)
    check(tag == algo and name in BURSTS, "wrong algorithm or workload")
    mode = PROTOCOLS.index(protocol) + 1
    number = mode * 1000 + int(name[1]) * 10 + run
    check(dict(cases(NAMES.index(algo))).get(number) == (protocol, name, run), "unexpected round")
    check(seed == (241156600 + number if algo == "lottery" else 0), "wrong seed")
    bursts = BURSTS[name]
    priorities = PRIORITIES.get(name, [1] * len(bursts))
    check(len(lines) == 1 + 2 * len(bursts), "row count")
    rows = []
    for i, burst in enumerate(bursts):
        prefix, tag, workload, rep, *raw = lines[1 + 2*i].split(",")
        meta_tag, *meta = lines[2 + 2*i].split(",")
        check((prefix, tag, workload, rep, meta_tag) == ("ROW", algo, name, str(run), "META"), "row tags")
        pid, units, ms, arrival, start, finish = map(int, raw)
        meta_pid, job, release, priority, work, ticks, first, second = map(int, meta)
        check(pid > 0 and pid == meta_pid and job == i + 1, "pid or job mismatch")
        check(ms == burst and units == burst * coefficient, "workload mismatch")
        check(priority == priorities[i], "first-enqueue priority")
        check(0 <= base <= arrival <= release <= start <= finish, "time order")
        check(ticks >= 0 and 0 <= first <= ticks and 0 <= second <= ticks, "invalid tick counters")
        check(all(t % 10 == 0 for t in (base, arrival, release, start, finish)), "time granularity")
        if name == "W2":
            check(arrival == base + 100 * job, "W2 release plan")
        elif protocol != "original":
            offset = 100 if name in ("P1", "P2") and i > 0 else 0
            check(arrival == base + 100 + offset, "controlled release plan")
            check(release == arrival, "missed common barrier")
        if name == "P4":
            check(finish >= base + 3100 and work >= 0 and work % 10000 == 0, "share window")
        else:
            check(work == units and finish > start, "incomplete work")
        row = dict(zip(RAW, [algo, name, run, pid, units, ms, arrival, start, finish]))
        row.update(zip(META, map(int, meta)))
        row.update(seed=seed, base_ms=base, protocol=protocol, case=number)
        rows.append(row)
    check(len({r["pid"] for r in rows}) == len(rows), "duplicate pid")
    check([r["arrival_ms"] for r in rows] == sorted(r["arrival_ms"] for r in rows), "arrival order")
    return number, rows


def parse_log(text, index, coefficient, selected=0):
    algo = NAMES[index]
    expected = dict(cases(index))
    if selected:
        expected = {selected: expected[selected]}
    check(f"CHAL1 id={index} units_per_ms={coefficient}\n" in text, "wrong build or calibration")
    check(text.count("CHAL1 DONE\n") == 1, "missing completion")
    valid, errors = {}, {}
    current = None
    # The kernel also prints a heartbeat. Only full, framed records count.
    for line in text.splitlines():
        if line.startswith("BEGIN,"):
            check(current is None, "nested round")
            current = [line]
        elif line.startswith(("META,", "ROW,")):
            check(current is not None, "orphan record")
            current.append(line)
        elif line == "END":
            check(current is not None, "orphan terminator")
            _, protocol, _, name, run, _, _ = current[0].split(",")
            check(name in BURSTS, "unknown workload")
            number = (PROTOCOLS.index(protocol) + 1) * 1000 + int(name[1]) * 10 + int(run)
            check(number in expected, "unexpected round")
            if number in valid or number in errors:
                valid.pop(number, None)
                errors[number] = "duplicate round"
            else:
                try:
                    valid[number] = parse_round(current, algo, coefficient)[1]
                except ValueError as exc:
                    errors[number] = str(exc)
            current = None
    check(current is None, "unterminated round")
    for number in expected.keys() - valid.keys():
        errors.setdefault(number, "missing round")
    return valid, errors
