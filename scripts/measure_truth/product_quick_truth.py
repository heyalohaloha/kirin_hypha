"""Independent answers for the product QUICK reports at a given rate. No product code.

Input: the log of `cargo test --release -p kirin_hypha_ffi --lib auto_truth -- --ignored --nocapture`."""
import sys, cmath, math, ast
FS = int(sys.argv[2]) if len(sys.argv) > 2 else 48000
# The processings keep their 48 kHz coefficients per sample at every rate.
w = lambda f: cmath.exp(-2j * math.pi * f / FS)
def bell(f):
    a = 10 ** (6 / 40); w0 = 2 * math.pi / 48; al = math.sin(w0) * math.sinh(math.log(2) / 2 * 2 * w0 / math.sin(w0))
    z = w(f)
    return ((1 + al * a) - 2 * math.cos(w0) * z + (1 - al * a) * z * z) / ((1 + al / a) - 2 * math.cos(w0) * z + (1 - al / a) * z * z)
def lp(f):
    k = 1 - math.exp(-2 * math.pi * 6000 / 48000)
    return k / (1 - (1 - k) * w(f))
def tanh_h(peak, order, n=20000):
    a = 10 ** (peak / 20)
    s = sum(math.tanh(2 * a * math.sin(t)) / 2 * math.sin(order * t) for t in (2 * math.pi * (i + .5) / n for i in range(n)))
    return 2 * s / n
LINEAR = {"identity": lambda f: 1, "gain_half": lambda f: 0.5, "invert": lambda f: -1, "delay137": lambda f: w(f) ** 137, "bell1k6": bell, "lowpass6k": lp}
FLAT = {"identity": 0.0, "gain_half": 20 * math.log10(.5), "invert": 0.0, "delay137": 0.0}
db = lambda x: 20 * math.log10(abs(x))

def step_truth(chain):
    """Overshoot (%) and settling (ms, within 0.1 dB) of a DC step, by running the difference equation."""
    if chain == "lowpass6k":
        k = 1 - math.exp(-2 * math.pi * 6000 / 48000)
        b, a = [k], [1, -(1 - k)]
    elif chain == "bell1k6":
        g = 10 ** (6 / 40); w0 = 2 * math.pi / 48; al = math.sin(w0) * math.sinh(math.log(2) / 2 * 2 * w0 / math.sin(w0))
        a0 = 1 + al / g
        b = [(1 + al * g) / a0, -2 * math.cos(w0) / a0, (1 - al * g) / a0]
        a = [1, -2 * math.cos(w0) / a0, (1 - al / g) / a0]
    else:  # gain, polarity, delay, mid/side of a mono step, a memoryless curve
        return 0.0, 0.0
    y = []
    for n in range(20000):
        v = sum(c for i, c in enumerate(b) if n - i >= 0) - sum(a[i] * y[n - i] for i in range(1, len(a)) if n - i >= 0)
        y.append(v)
    final = sum(b) / sum(a)
    ratio = [v / final for v in y]
    band = 10 ** (0.1 / 20)
    last = max((i for i, v in enumerate(ratio) if not 1 / band <= v <= band), default=-1)
    return max(0.0, max(ratio) - 1) * 100, (last + 1) * 1000 / FS
reps = {}; rows = []
for line in open(sys.argv[1]):
    p = line.rstrip("\n").split("\t")
    if p[0] == "REP":
        reps[(p[1], int(p[2]))] = dict(kind=int(p[3]), q=int(p[4]), value=float(p[6]), low=float(p[7]), high=float(p[8]), hz=float(p[9]), peak=float(p[10]), levels=ast.literal_eval(p[12]))
    elif p[0] == "ROW":
        rows.append((p[1], int(p[2]), int(p[3]), int(p[4]), ast.literal_eval(p[5])))
out = []
def add(item, chain, peak, hz, truth, how, got, tol, state="値"):
    if got is None:
        out.append([item, str(FS), peak, chain, hz, f"{truth:.6f}", how, state, "", tol, "未（値なし）"]); return
    d = got - truth
    out.append([item, str(FS), peak, chain, hz, f"{truth:.6f}", how, f"{got:.6f}", f"{d:.6f}", tol, "合格" if abs(d) <= float(tol) else "外れ"])
FORM = "処理の式（python の別計算）"
for (c, o), r in reps.items():
    k = r["kind"]; pk = f"{r['peak']:g}"; hz = f"{r['hz']:.3f}"
    if k == 10:
        base = 64 + (137 if c == "delay137" else 0)
        if c in FLAT or c == "tanh2_half":
            add("Sync", c, pk, "", base, "試験の道の遅れ 64＋足した遅れ", r["value"], "0.05")
    elif k in (11, 12):
        name = "Gain" if k == 11 else "Static"
        if c in LINEAR:
            add(name, c, pk, hz, db(LINEAR[c](r["hz"])), FORM, r["value"], "0.05")
        elif c == "side_half":
            add(name, c, pk, hz, 0.0, "左右が同じ音は mid だけ", r["value"], "0.05")
        elif c == "tanh2_half":
            add(name, c, pk, hz, db(tanh_h(r["peak"], 1) / 10 ** (r["peak"] / 20)), "tanh(2x)/2 の基本波を数値積分", r["value"], "0.05")
    elif k == 19 and (c in LINEAR or c in ("tanh2_half", "side_half")):
        over, settle = step_truth(c)
        add("Step overshoot %", c, pk, "", over, "差分式の段の応答（python の別計算）", r["value"], "0.5")
        add("Step settling ms", c, pk, "", settle, "差分式の段の応答（python の別計算）", r["levels"][0][1], f"{1000 / FS:.4f}")
    elif k == 13 and (c in LINEAR or c == "side_half"):
        add("Pink γ²", c, pk, "", 1.0, "線形で変わらない処理は入力と出力が完全に一致する", r["value"], "0.001")
    elif k == 40 and c in LINEAR:
        state = r["levels"][0][0]
        shown = "数値を出さない" if state == 0 else f"{r['value']:.3f}"
        out.append(["Smpte", str(FS), pk, c, "", "歪み無し", "線形の処理は混変調を作らない", shown, "", "", "合格" if state == 0 else "外れ"])
    elif k == 42:
        state, reason = r["levels"][0][0], r["levels"][0][1]
        if c == "tanh2_half":
            add("Alias", c, pk, "", db(tanh_h(r["peak"], 3) / tanh_h(r["peak"], 1)), "tanh(2x)/2 の 3 次（折り返す次数、5 次以上は -90 dB より下）", r["value"] if state == 1 else None, "0.1")
        else:
            shown = "数値を出さない" if state == 0 else f"{r['value']:.3f}"
            out.append(["Alias", str(FS), pk, c, "", "折り返し無し", "記憶のない利得・線形の処理は新しい周波数を作らない", shown, "", "", "合格" if state == 0 else "外れ"])
    elif k == 27 and c == "tanh2_half":
        band = [m for m in range(2, 19) if m * r["hz"] <= 20000]
        thd = math.sqrt(sum(tanh_h(r["peak"], m) ** 2 for m in band)) / abs(tanh_h(r["peak"], 1))
        add("Harmonics18", c, pk, hz, db(thd), "tanh(2x)/2 の 2〜18 次を数値積分", r["value"], "0.1")
    elif k in (32, 33, 34, 35):
        name = {32: "Left", 33: "Right", 34: "Mid", 35: "Side"}[k]
        if c in FLAT:
            add(name, c, pk, "", FLAT[c], FORM, r["value"], "0.05")
        elif c == "side_half":
            truth = {32: db(.75), 33: db(.75), 34: 0.0, 35: db(.5)}[k]
            add(name, c, pk, "", truth, "行列 [[.75,.25],[.25,.75]] の式", r["value"], "0.05")
    elif k in (14, 16):
        name = "TruePeak" if k == 14 else "Loudness"
        if c in FLAT:
            add(name, c, pk, "", FLAT[c], FORM, r["value"], "0.2" if k == 14 else "0.1")
    elif k == 21 and c == "tanh2_half":
        out.append(["AttackRelease", str(FS), pk, c, "", "0（時間の動きが無い処理）", "式", f"上限だけ q={r['q']}", "", "0.1", "未（上限）"])
    elif k == 49 and c in LINEAR:
        add("AttackRelease", c, pk, hz, 0.0, "線形の処理は利得が変わらない（dB）", r["value"], "0.1")
    elif k == 37:
        out.append(["Smpte", str(FS), pk, c, "", "", "", f"値なし qualifier={r['q']}（時間で動いた扱い）", "", "0.1", "外れ（測れない）"])
for c, o, k, i, row in rows:
    if k == 25:
        # [flags, Hz, order 2, 3, 4, 5] in dB re the fundamental; 0 = no number.
        hz = f"{row[1]:g}"
        for order in (2, 3, 4, 5):
            got = row[order]
            if c == "tanh2_half" and order in (3, 5):
                truth = db(tanh_h(-18, order) / tanh_h(-18, 1))
                if got != 0:
                    add(f"HarmonicSweep H{order}", c, "-18", hz, truth, "tanh(2x)/2 の数値積分", got, "0.1")
                elif order == 3 and 3 * row[1] < 0.96 * 0.45 * FS:
                    add(f"HarmonicSweep H{order}", c, "-18", hz, truth, "tanh(2x)/2 の数値積分", None, "0.1")
            elif got != 0:
                out.append(["HarmonicSweep H%d" % order, str(FS), "-18", c, hz, "歪み無し", "この処理はこの次数を作らない", f"{got:.6f}", "", "", "外れ"])
    if k == 23 and c in LINEAR and i < 31 and int(row[0]) & 2:
        add("Sweep", c, "-18", f"{row[1]:.3f}", db(LINEAR[c](row[1])), FORM, row[7], "0.05")
    elif k == 23 and c in LINEAR and i < 31 and row[1] > 0.45 * FS:
        out.append(["Sweep", str(FS), "-18", c, f"{row[1]:.3f}", "", "掃引の上限（率の 0.45 倍）より上は測らない", f"値なし flags={row[0]:g}", "", "", "合格"])
    elif k == 23 and c in LINEAR and i < 31:
        out.append(["Sweep", str(FS), "-18", c, f"{row[1]:.3f}", f"{db(LINEAR[c](row[1])):.6f}", FORM, f"値なし flags={row[0]:g}", "", "0.05", "未（値なし）"])
for r in out:
    print("\t".join(map(str, r)))
from collections import Counter
print(Counter(r[-1] for r in out), file=sys.stderr)
print(Counter((r[0], r[-1]) for r in out if r[-1] != "合格"), file=sys.stderr)
for r in out:
    if r[-1] == "外れ": print(r, file=sys.stderr)
