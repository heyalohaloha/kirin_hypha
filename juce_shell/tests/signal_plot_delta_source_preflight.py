"""N1685: stdlib-only source-coupled preflight for the SIGNAL Δ axis.

This checks the real routing expressions and then exercises their small numeric
model. The native rendering contract is separately attached in the patch.
"""
import math
import re
import sys
from pathlib import Path
p = Path(sys.argv[1]) / "juce_shell/src/measure/SignalResultPainter.cpp"
source = p.read_text()
assert "std::isfinite (p.x) && (linear ? std::abs (p.x) <= 1.e8 : p.x >= 20. && p.x <= 20000.)" in source
assert "v && std::isfinite (*v) && std::abs (*v) < 1.e12" in source
new = "bool hasPlottableDelta (const ResultSeries& s, bool linear, bool stems)" in source
if new:
    assert "inRange (p, linear || stems) && (! stems || p.x > 0.)" in source
    assert "return plottableBin (p, linear, stems) && validValue (p.delta)" in source
    assert "deltaVisible = hasPlottableDelta (series, scale.linear, stems)" in source
    assert "if (hasPlottableDelta (s, linear, stems)) label" in source
    assert "if (! plottableBin (p, scale.linear, stems) || ! validValue (p.delta))" in source
    assert "if (! plottableBin (p, linear, stems) || ! validValue (v))" in source
    assert "trend.push_back (plottableBin (row, linear, stems)" in source
else:
    assert "bool hasMeasuredDelta (const ResultSeries& s)" in source
    assert "std::isfinite (p.x) && validValue (p.delta)" in source
    assert "deltaVisible = hasMeasuredDelta (series)" in source
    assert "if (hasMeasuredDelta (s)) label" in source

def visible(bins, linear, stems):
    for x, delta, coherent, missing in bins:
        if not coherent or missing or not math.isfinite(x):
            continue
        if delta is None or not math.isfinite(delta) or abs(delta) >= 1e12:
            continue
        if new and not ((abs(x) <= 1e8 if linear or stems else 20 <= x <= 20000) and (not stems or x > 0)):
            continue
        return True
    return False

pt = lambda x, d=0.1, coherent=True, missing=False: (x, d, coherent, missing)
cases = [
    ("no bins", [], False, False, False),
    ("below 20 Hz only", [pt(19.999)], False, False, False),
    ("above 20 kHz only", [pt(24000)], False, False, False),
    ("exact 20 Hz valid zero", [pt(20, 0.)], False, False, True),
    ("exact 20 kHz measured", [pt(20000)], False, False, True),
    ("all unmeasured", [pt(1000, None)], False, False, False),
    ("incoherent", [pt(1000, coherent=False)], False, False, False),
    ("missing reason", [pt(1000, missing=True)], False, False, False),
    ("invalid coordinates", [pt(math.inf), pt(math.nan)], False, False, False),
    ("invalid differences", [pt(1000, math.nan), pt(1000, 1.e12)], False, False, False),
    ("both outside, one inside", [pt(10), pt(24000), pt(1000, 0.)], False, False, True),
    ("negative time valid", [pt(-0.0625)], True, False, True),
    ("static negative input dBFS valid", [pt(-12)], True, False, True),
    ("linear outside guard", [pt(100000001)], True, False, False),
    ("stems zero or negative not drawn", [pt(0), pt(-60)], True, True, False),
    ("stems >20 kHz positive valid", [pt(41000)], True, True, True),
    ("stems low positive valid", [pt(0.05)], True, True, True),
    ("combined stems limits", [pt(0), pt(100000001)], False, True, False),
]
failures = 0
for name, series, linear, stems, expected in cases:
    actual = visible(series, linear, stems)
    print(f"{'PASS' if actual == expected else 'FAIL'}: {name}: expected={expected} actual={actual}")
    failures += actual != expected
print(f"{len(cases)-failures}/{len(cases)} source model; no vendor host, PCM, or renderer")
sys.exit(bool(failures))
