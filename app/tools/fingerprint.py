#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The tests' fingerprint: a SHA-256 of everything a host test writes (WAVs, screenshots, MIDI out, its log), so a
change to the sound or the screen that nobody meant shows up.

  fingerprint.py OUT --save app/tests/baseline.sha    record OUT as the baseline
  fingerprint.py OUT --check app/tests/baseline.sha   compare OUT with it (exit 1 on any difference)

OUT holds one directory per test (NAME/) and its log (NAME.log), as ~/WarehouseWork/wp.sh test writes them.
Run the simulator with FM1B_HOST_CPU_PCT set (wp.sh does), or the CPU readout on screen changes the PNGs.
In a log, what measures the host's own time is left out: "host: ... of real time" lines, cycle counts (Mcyc, cyc/sample)."""
import hashlib, os, re, sys


def log_hash(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for line in f:
            if line.startswith(b"host: ") and b"real time" in line:
                continue
            line = re.sub(rb"prof Mcyc:.*?;", b"prof Mcyc: #;", line)          # cpu.txt: the host's cycles
            line = re.sub(rb"\s*[\d.]+\s*(Mcyc|cyc/sample)", rb" # \1", line)   # per node, pdnodes' cost (and its padding)
            h.update(line)
    return h.hexdigest()


def collect(out):
    sums = {}
    for name in sorted(os.listdir(out)):
        p = os.path.join(out, name)
        if name.endswith(".log") and os.path.isfile(p):
            sums[name] = log_hash(p)
        elif os.path.isdir(p):
            for root, _, files in os.walk(p):
                for f in sorted(files):
                    fp = os.path.join(root, f)
                    with open(fp, "rb") as fh:
                        sums[os.path.relpath(fp, out)] = hashlib.sha256(fh.read()).hexdigest()
    return sums


def load(path):
    sums = {}
    with open(path) as f:
        for line in f:
            if line.strip() and not line.startswith("#"):
                h, name = line.rstrip("\n").split("  ", 1)
                sums[name] = h
    return sums


def main():
    if len(sys.argv) != 4 or sys.argv[2] not in ("--save", "--check"):
        sys.exit(__doc__)
    out, mode, base = sys.argv[1:]
    now = collect(out)
    if mode == "--save":
        with open(base, "w") as f:
            f.write("# app/tools/fingerprint.py: the host tests' outputs (wp.sh base to record again)\n")
            for name in sorted(now):
                f.write("%s  %s\n" % (now[name], name))
        print("baseline: %d files -> %s" % (len(now), base))
        return
    was = load(base)
    tests = sorted({n.split("/")[0].removesuffix(".log") for n in now} | {n.split("/")[0].removesuffix(".log") for n in was})
    bad = 0
    for t in tests:
        names = sorted(n for n in set(now) | set(was) if n.split("/")[0].removesuffix(".log") == t)
        diffs = []
        for n in names:
            if n not in was:
                diffs.append("new " + n)
            elif n not in now:
                diffs.append("missing " + n)
            elif now[n] != was[n]:
                diffs.append("changed " + n)
        if diffs:
            bad = 1
            print("DIFF %s: %s" % (t, ", ".join(diffs)))
        else:
            print("same %s" % t)
    sys.exit(bad)


if __name__ == "__main__":
    main()
