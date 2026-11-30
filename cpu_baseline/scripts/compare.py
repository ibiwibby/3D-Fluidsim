"""Compare full population CSV dumps (CPU/GPU or different CPU builds)."""
import argparse
import csv
import math
from itertools import zip_longest

p = argparse.ArgumentParser(description=__doc__)
p.add_argument("reference")
p.add_argument("candidate")
p.add_argument("--atol", type=float, default=1e-12)
p.add_argument("--rtol", type=float, default=1e-10)
a = p.parse_args()
if not all(math.isfinite(v) and v >= 0 for v in (a.atol, a.rtol)):
    p.error("tolerances must be finite and nonnegative")
count = failures = 0
max_abs = squared_error = squared_reference = 0.0
with open(a.reference) as rf, open(a.candidate) as cf:
    for r, c in zip_longest(csv.DictReader(rf), csv.DictReader(cf)):
        if r is None or c is None:
            raise SystemExit("FAIL: unequal row counts")
        if any(r[k] != c[k] for k in ("q", "x", "y", "z")):
            raise SystemExit("FAIL: coordinate/order mismatch")
        x, y = float(r["f"]), float(c["f"])
        if not math.isfinite(x) or not math.isfinite(y):
            raise SystemExit("FAIL: nonfinite population")
        error = abs(x-y)
        max_abs = max(max_abs, error)
        squared_error += error*error
        squared_reference += x*x
        failures += error > a.atol + a.rtol*abs(x)
        count += 1
if not count:
    raise SystemExit("FAIL: empty input")
relative_l2 = math.sqrt(squared_error/squared_reference) if squared_reference else (0 if squared_error == 0 else math.inf)
print(f"populations={count} max_abs={max_abs:.17g} relative_L2={relative_l2:.17g} failures={failures}")
raise SystemExit(1 if failures else 0)
