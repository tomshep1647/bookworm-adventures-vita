#!/usr/bin/env python3
"""bench_ab.py A B [rounds]: run two builds of build/vmbench alternately and print the per-row minimum of each (ns per iteration).
Alternating and taking minima is what makes the numbers repeatable on a PC with other load (single runs differ by +-40%)."""
import subprocess, sys
a, b = sys.argv[1], sys.argv[2]
rounds = int(sys.argv[3]) if len(sys.argv) > 3 else 8
best = {}
order = []
for r in range(rounds):
    for which, exe in ((0, a), (1, b)):
        for line in subprocess.run([exe], capture_output=True, text=True).stdout.splitlines()[1:]:
            name, ns = line[:34].strip(), float(line[34:].split()[0])
            if name not in best: best[name] = [1e9, 1e9]; order.append(name)
            best[name][which] = min(best[name][which], ns)
base = best[order[0]]
print(f"{'':34s} {'A ns':>8s} {'B ns':>8s}   B/A   (over the empty loop: A, B)")
for n in order:
    x, y = best[n]
    print(f"{n:34s} {x:8.1f} {y:8.1f}  {y / x:5.2f}   {x - base[0]:6.1f} {y - base[1]:6.1f}")
