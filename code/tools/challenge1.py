#!/usr/bin/env python3
"""Build on a clean copy and run one RISC-V QEMU instance at a time."""
import argparse
import csv
import fcntl
import hashlib
import json
import os
from pathlib import Path
import re
import selectors
import shutil
import statistics
import subprocess
import tempfile
import time

from chal_data import NAMES, cases, parse_log

CODE = Path(__file__).resolve().parents[1]
DEFAULT_OUTPUT = CODE.parent / "report" / "challenge1"
QEMU = ["qemu-system-riscv64", "-machine", "virt", "-nographic", "-bios", "default",
        "-icount", "shift=1,sleep=off", "-device", "loader,file=bin/ucore.img,addr=0x80200000",
        "-monitor", "none", "-serial", "stdio", "-no-reboot"]


def write_csv(path, fields, rows):
    with path.open("w", newline="", encoding="utf-8") as stream:
        writer = csv.writer(stream, lineterminator="\n")
        writer.writerow(fields)
        writer.writerows(rows)


def environment():
    versions = {}
    for tool in ("riscv64-unknown-elf-gcc", "riscv64-unknown-elf-ld", "qemu-system-riscv64",
                 "python3", "make", "riscv64-unknown-elf-gdb", "bc"):
        if shutil.which(tool):
            versions[tool] = subprocess.check_output([tool, "--version"], text=True).splitlines()[0]
    return {"tools": versions, "qemu": QEMU, "system": os.uname().sysname,
            "build": "make clean && make -j8 LAB6_SCHED=<id> build-<program>",
            "clock_ms": 10, "timeout_s": 240}


def build(tree, program, index=0, defines=()):
    env = os.environ.copy()
    env.pop("MAKEFLAGS", None)
    env["DEFS"] = " ".join("-D" + d for d in defines)
    for goal in (["clean"], ["-j8", f"LAB6_SCHED={index}", "build-" + program]):
        result = subprocess.run(["make", *goal], cwd=tree, env=env,
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        if result.returncode:
            errors = [line for line in result.stdout.splitlines() if "error:" in line or "undefined reference" in line]
            raise RuntimeError("\n".join(errors) + "\n" + result.stdout[-1000:])
    return hashlib.sha256((tree / "bin/ucore.img").read_bytes()).hexdigest()


def boot(tree, log, program, algo, timeout=240):
    """Stop after init reaps all children. Keep guest output on timeout or panic."""
    deadline = time.monotonic() + timeout
    buffer = bytearray()
    with subprocess.Popen(QEMU, cwd=tree, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT) as vm, selectors.DefaultSelector() as selector:
        selector.register(vm.stdout, selectors.EVENT_READ)
        try:
            while time.monotonic() < deadline:
                if not selector.select(0.25):
                    continue
                chunk = os.read(vm.stdout.fileno(), 8192)
                if not chunk:
                    break
                buffer.extend(chunk)
                tail = buffer[-512:]
                if b"init check memory pass.\n" in tail or b"init check memory pass.\r\n" in tail:
                    break
                if b"Welcome to the kernel debug monitor!!" in tail:
                    break
        finally:
            if vm.poll() is None:
                vm.terminate()
            try:
                vm.wait(timeout=8)
            except subprocess.TimeoutExpired:
                vm.kill()
                vm.wait()
            log.write_bytes(buffer)
    if time.monotonic() >= deadline and b"init check memory pass." not in buffer:
        raise ValueError(f"QEMU timeout after {timeout}s in {log.name}")
    text = buffer.decode(errors="replace").replace("\r", "")
    scheduler = "RR" if algo == "rr" else algo
    for expected in (f"sched class: {scheduler}_scheduler", f'kernel_execve: pid = 2, name = "{program}".',
                     "all user-mode processes have quit.", "init check memory pass."):
        if expected not in text:
            raise ValueError(f"missing {expected!r} in {log.name}: {text[-350:]}")
    if "panic at" in text or "assertion failed" in text or "FAIL:" in text:
        raise ValueError(f"guest failure in {log.name}")
    return text


def calibrate(tree, out):
    directory = out / "calibration"
    directory.mkdir(exist_ok=True)
    samples = []
    coefficient = None
    for mode in ("fit", "check"):
        flags = [] if mode == "fit" else [f"UNITS_PER_MS={coefficient}u"]
        build(tree, "chal_calib", defines=flags)
        lengths = [0, 0] if mode == "fit" else [100, 150, 200, 250, 300, 400, 500, 600, 800, 1000]
        for run in range(1, 6):
            log = directory / f"{mode}_{run}.serial"
            text = boot(tree, log, "chal_calib", "rr", timeout=35)
            measures = re.findall(r"^CALIB units=(\d+) ms=(\d+)$", text, re.M)
            if len(measures) != len(lengths) or "CALIB DONE" not in text:
                raise ValueError(f"Incomplete {log.name}")
            for duration, (units, elapsed) in zip(lengths, measures):
                units, elapsed = int(units), int(elapsed)
                expected = 200000000 if mode == "fit" else duration * coefficient
                if elapsed <= 0 or units != expected:
                    raise ValueError(f"Invalid calibration {log.name}")
                error = elapsed - duration if duration else ""
                samples.append([mode, run, units, elapsed, duration or "", error])
            print(mode, run, [int(ms) for _, ms in measures], flush=True)
        if mode == "fit":
            coefficient = round(statistics.median(row[2] / row[3] for row in samples))
            print("UNITS_PER_MS", coefficient, flush=True)
    write_csv(directory / "samples.csv",
              ["phase", "boot", "units", "elapsed_ms", "target_ms", "error_ms"], samples)
    (directory / "units_per_ms.txt").write_text(str(coefficient) + "\n")


def collect(tree, out, names):
    coefficient = int((out / "calibration/units_per_ms.txt").read_text())
    if json.loads((out / "environment.json").read_text()) != environment():
        raise SystemExit("Toolchain differs from calibration. Use a new output directory.")
    logs = out / "logs"
    logs.mkdir(exist_ok=True)
    manifest = out / "attempts.jsonl"
    previous = [json.loads(s) for s in manifest.read_text().splitlines()] if manifest.exists() else []
    for algo in dict.fromkeys(names):
        index = NAMES.index(algo)
        remaining = set(dict(cases(index)))
        for entry in previous:
            if entry["algo"] == algo:
                remaining.difference_update(entry["valid"])
        if not remaining:
            print(algo, "already complete")
            continue
        sequence = sum(e["algo"] == algo for e in previous)
        failed = {}
        while remaining:
            selected = 0 if not sequence else min(remaining)
            sequence += 1
            log = logs / f"{algo}_{sequence:02}.serial"
            while log.exists():
                sequence += 1
                log = logs / f"{algo}_{sequence:02}.serial"
            flags = [f"UNITS_PER_MS={coefficient}u", f"CHAL_CASE={selected}"]
            print(f"{algo} case={selected or 'all'} clean build", flush=True)
            entry = dict(algo=algo, selected=selected, defines=flags, log=str(log.relative_to(out)))
            try:
                entry["image_sha256"] = build(tree, "chal1", index, flags)
                text = boot(tree, log, "chal1", algo)
                valid, errors = parse_log(text, index, coefficient, selected)
            except (ValueError, RuntimeError, OSError) as exc:
                valid, errors = {}, {selected: str(exc)}
            if log.exists():
                entry["log_sha256"] = hashlib.sha256(log.read_bytes()).hexdigest()
            entry.update(valid=sorted(valid), errors=errors)
            with manifest.open("a") as stream:
                stream.write(json.dumps(entry, sort_keys=True) + "\n")
            print(algo, "valid", len(valid), "errors", errors, flush=True)
            remaining.difference_update(valid)
            for case in errors:
                failed[case] = failed.get(case, 0) + 1
                if failed[case] >= 2:
                    raise SystemExit(f"Inspect {log} before resuming --only {algo}")
            if not selected and not valid:
                raise SystemExit(f"Inspect {log} before resuming --only {algo}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=["calibrate", "run"])
    parser.add_argument("--out", type=Path, default=DEFAULT_OUTPUT)
    parser.add_argument("--only", choices=NAMES, nargs="+", default=NAMES)
    parser.add_argument("--host-clock", action="store_true", help="pilot calibration without -icount")
    args = parser.parse_args()
    if args.host_clock:
        if args.action != "calibrate":
            parser.error("--host-clock is only used for the calibration pilot")
        pos = QEMU.index("-icount")
        del QEMU[pos:pos + 2]
    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    with open(__file__) as lock, tempfile.TemporaryDirectory(prefix="ucore-chal1-") as tmp:
        try:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            raise SystemExit("A Challenge 1 run is already active.") from None
        tree = Path(tmp) / "code"
        shutil.copytree(CODE, tree, ignore=shutil.ignore_patterns("obj", "bin", "__pycache__"))
        if args.action == "calibrate":
            if (out / "calibration").exists():
                raise SystemExit("Calibration already exists. Use a fresh --out directory.")
            (out / "environment.json").write_text(json.dumps(environment(), indent=2) + "\n")
            calibrate(tree, out)
        else:
            collect(tree, out, args.only)


if __name__ == "__main__":
    main()
