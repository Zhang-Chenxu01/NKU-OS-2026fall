#!/usr/bin/env python3
"""Reconstruct the three datasets from the recorded serial streams."""
import argparse
import csv
import hashlib
import json
import re
from collections import defaultdict
from pathlib import Path
from statistics import mean, median, pstdev

from chal_data import RAW, META, NAMES, PROTOCOLS, cases, check, parse_log
from challenge1 import DEFAULT_OUTPUT, write_csv


def read_attempts(root, coefficient):
    rounds = {}
    failures = []
    for line in (root / "attempts.jsonl").read_text().splitlines():
        info = json.loads(line)
        algo, log = info["algo"], info["log"]
        for number, reason in info["errors"].items():
            failures.append([algo, number, log, reason])
        if not info["valid"]:
            continue
        text = (root / log).read_text()
        serial = text.replace("\n", "\r\n").encode()
        check(hashlib.sha256(serial).hexdigest() == info["log_sha256"], "changed serial: " + log)
        scheduler = "RR" if algo == "rr" else algo
        markers = [f"sched class: {scheduler}_scheduler\n", 'kernel_execve: pid = 2, name = "chal1".',
                   "all user-mode processes have quit.", "init check memory pass."]
        check(all(tag in text for tag in markers) and "panic at" not in text, "boot failure: " + log)
        valid, errors = parse_log(text, NAMES.index(algo), coefficient, info["selected"])
        check(sorted(valid) == info["valid"] and {str(k): v for k, v in errors.items()} == info["errors"],
              "manifest disagreement: " + log)
        for number, rows in valid.items():
            key = algo, number
            check(key not in rounds, f"duplicate valid run {key}")
            rounds[key] = rows
    expected = [(a, n) for i, a in enumerate(NAMES) for n, _ in cases(i)]
    missing = set(expected) - rounds.keys()
    check(not missing, f"Missing {len(missing)} rounds: {sorted(missing)[:5]}")
    write_csv(root / "failures.csv", ["algo", "case", "log", "reason"], failures)
    return [rounds[key] for key in expected], len(failures)


def spread(values):
    return max(values) - min(values)


def reduce_round(rows):
    start = min(r["arrival_ms"] for r in rows)
    span = max(r["finish_ms"] for r in rows) - start
    check(span > 0, "invalid observation interval")
    waits = [r["wait_ms"] for r in rows]
    return {
        "response_ms": mean(r["response_ms"] for r in rows),
        "turnaround_ms": mean(r["turnaround_ms"] for r in rows),
        "wait_ms": mean(waits),
        "throughput_per_s": 1000 * len(rows) / span,
        "cpu_ratio": sum(r["burst_ms"] for r in rows) / span,
        "wait_range_ms": spread(waits),
        "wait_sd_ms": pstdev(waits),
        "max_wait_ms": max(waits),
        "arrival_span_ms": spread([r["arrival_ms"] for r in rows]),
        "release_span_ms": spread([r["release_ms"] for r in rows]),
        "max_release_lag_ms": max(r["release_lag_ms"] for r in rows),
    }


def grouped_summary(records, keys, metrics, stats=(median, min, max)):
    groups = defaultdict(list)
    for r in records:
        groups[tuple(r[k] for k in keys)].append(r)
    result = []
    for group, values in groups.items():
        check(sorted(v["run"] for v in values) == [1, 2, 3, 4, 5], f"repetitions: {group}")
        row = dict(zip(keys, group))
        for metric in metrics:
            samples = [r[metric] for r in values]
            for stat in stats:
                row[metric + "_" + stat.__name__] = stat(samples)
        result.append(row)
    return result


def save(path, records, fields=None):
    fields = fields or list(records[0])
    write_csv(path, fields, ([r[k] for k in fields] for r in records))


def derive(root, mode, rounds):
    folder = root / mode
    folder.mkdir(exist_ok=True)
    records, results, shares = [], [], []
    metrics = None
    for batch in rounds:
        if batch[0]["protocol"] != mode:
            continue
        for row in batch:
            row["response_ms"] = row["start_ms"] - row["arrival_ms"]
            row["turnaround_ms"] = row["finish_ms"] - row["arrival_ms"]
            row["release_lag_ms"] = row["release_ms"] - row["arrival_ms"]
            # P4 measures work in a fixed window; it has no fixed service demand.
            row["wait_ms"] = "" if row["workload"] == "P4" else row["turnaround_ms"] - row["burst_ms"]
        records.extend(batch)
        if batch[0]["workload"] == "P4":
            total_work = sum(r["work"] for r in batch)
            total_ticks = sum(r["cpu_ticks"] for r in batch)
            check(total_work > 0 and total_ticks > 0, "empty share window")
            for r in batch:
                shares.append(dict(algo=r["algo"], run=r["run"], priority=r["priority"],
                                   seed=r["seed"], work=r["work"], cpu_ticks=r["cpu_ticks"],
                                   work_share=r["work"] / total_work, tick_share=r["cpu_ticks"] / total_ticks))
        else:
            metrics = reduce_round(batch)
            results.append({**{k: batch[0][k] for k in ("algo", "workload", "run", "seed")}, **metrics})
    check(metrics, "no fixed-demand rounds")
    save(folder / "raw.csv", records, RAW)
    save(folder / "processes.csv", records, RAW + META[1:] + [
        "seed", "base_ms", "case", "release_lag_ms", "response_ms", "turnaround_ms", "wait_ms"])
    save(folder / "rounds.csv", results)
    summary = grouped_summary(results, ["algo", "workload"], list(metrics))
    save(folder / "summary.csv", summary)
    if mode == "special":
        save(folder / "shares.csv", shares)
        save(folder / "share_summary.csv", grouped_summary(
            shares, ["algo", "priority"], ["work_share", "tick_share"], (median, min, max, mean)))
        check(len(records) == 200 and len(results) == 45 and len(shares) == 75, "incomplete probes")
    else:
        check(len(results) == 260 and len(records) == 1820 and len(summary) == 52, "incomplete main data")
        overview = []
        for algo in NAMES:
            selected = [s for s in summary if s["algo"] == algo]
            overview.append({"algo": algo, **{m: mean(s[m + "_median"] for s in selected) for m in metrics}})
        save(folder / "overview.csv", overview)
    w2 = [r["release_lag_ms"] for r in records if r["workload"] == "W2"]
    waits = [r["wait_ms"] for r in records if r["wait_ms"] != ""]
    diagnostic = {
        "rounds": len(results) + len(shares) // 5, "rows": len(records),
        "negative_waits": sum(w < 0 for w in waits), "min_wait_ms": min(waits),
        "utilization_over_100pct": sum(r["cpu_ratio"] > 1 for r in results),
        "max_cpu_ratio": max(r["cpu_ratio"] for r in results),
        "max_release_lag_ms": max(r["release_lag_ms"] for r in records),
    }
    if w2:
        diagnostic.update(w2_jobs=len(w2), w2_lag_min_ms=min(w2), w2_lag_max_ms=max(w2),
                          w2_lag_median_ms=median(w2))
    return diagnostic


def calibration(root):
    path = root / "calibration"
    with (path / "samples.csv").open() as stream:
        samples = list(csv.DictReader(stream))
    fit = [r for r in samples if r["phase"] == "fit"]
    check(len(fit) == 10, "missing calibration data")
    coeff = round(median(int(r["units"]) / int(r["elapsed_ms"]) for r in fit))
    check(coeff == int((path / "units_per_ms.txt").read_text()), "calibration mismatch")
    for phase in ("fit", "check"):
        for boot in range(1, 6):
            log = (path / f"{phase}_{boot}.serial").read_text()
            pairs = [(r["units"], r["elapsed_ms"]) for r in samples
                     if r["phase"] == phase and int(r["boot"]) == boot]
            check("CALIB DONE" in log and "init check memory pass." in log and
                  pairs == re.findall(r"^CALIB units=(\d+) ms=(\d+)$", log, re.M), "calibration log")
    groups = defaultdict(list)
    for r in samples:
        if r["phase"] == "check":
            target = int(r["target_ms"])
            check(int(r["units"]) == target * coeff, "wrong units")
            groups[target].append(int(r["elapsed_ms"]) - target)
    check(len(groups) == 10 and all(len(v) == 5 for v in groups.values()), "missing check data")
    write_csv(path / "errors.csv", ["target_ms", "min_error_ms", "median_error_ms", "max_error_ms"],
              ([t, min(v), median(v), max(v)] for t, v in sorted(groups.items())))
    return coeff


def behavior(rounds):
    """Report every unexpected observation without filtering timing samples."""
    batches = {(b[0]["algo"], b[0]["case"]): b for b in rounds}
    issues = []

    def expect(ok, name, run):
        if not ok:
            issues.append(f"{name} run {run}")

    for run in range(1, 6):
        for algo in ("priority_np", "priority_p", "priority_rr"):
            jobs = batches[algo, 2040 + run]
            first = min(jobs, key=lambda job: job["start_ms"])
            expect(first["job"] == 5 and first["priority"] == 5, f"W4 first choice {algo}", run)
        for algo, order in [("fifo", [1, 2, 3]), ("sjf", [1, 3, 2]), ("srtf", [3, 2, 1])]:
            jobs = sorted(batches[algo, 3010 + run], key=lambda job: job["finish_ms"])
            expect([j["job"] for j in jobs] == order, f"P1 finish order {algo}", run)
        low, a, b = batches["priority_np", 3020 + run]
        expect(low["finish_ms"] <= a["start_ms"] and a["finish_ms"] <= b["start_ms"], "P2 NP", run)
        for algo in ("priority_p", "priority_rr"):
            low, a, b = batches[algo, 3020 + run]
            expect(low["start_ms"] < a["release_ms"] <= a["start_ms"] < low["finish_ms"],
                   f"P2 preemption {algo}", run)
            expect((b["start_ms"] < a["finish_ms"]) == (algo == "priority_rr"),
                   f"P2 equal priority {algo}", run)

        def timings(algo):
            return [(j["response_ms"], j["turnaround_ms"]) for j in batches[algo, 3030 + run]]

        expect(timings("rr") == timings("priority_rr"), "P3 RR comparison", run)
        for algo in ("rr", "stride", "lottery"):
            jobs = batches[algo, 3040 + run]
            expect(sum(j["cpu_ticks"] for j in jobs) == 300, f"P4 tick count {algo}", run)
        job = batches["mlfq", 3050 + run][0]
        expect((job["level1_tick"], job["level2_tick"]) == (2, 7), "P5 demotions", run)
    return {"repetitions": 5, "unexpected": issues}


def analyze(root):
    coefficient = calibration(root)
    if (root / "host-clock-pilot").exists():
        calibration(root / "host-clock-pilot")
    rounds, failures = read_attempts(root, coefficient)
    diagnostics = {mode: derive(root, mode, rounds) for mode in PROTOCOLS}
    diagnostics["behavior"] = behavior(rounds)
    diagnostics["failures"] = failures
    seeds = [batch[0]["seed"] for batch in rounds if batch[0]["algo"] == "lottery"]
    check(len(set(seeds)) == len(seeds), "repeated lottery seed")
    diagnostics["distinct_lottery_seeds"] = len(set(seeds))
    text = json.dumps(diagnostics, indent=2)
    print(text)
    (root / "checks.json").write_text(text + "\n")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, default=DEFAULT_OUTPUT)
    analyze(parser.parse_args().out)
