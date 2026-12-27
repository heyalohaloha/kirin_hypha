#!/usr/bin/env python3
"""Offline QA only. No file wire changes or device access.

Input bundle (JSON): build_sha, route, owner, format, clock, onset_ns,
quiet_capture_ref, pulse_ref, capture_ref, sample_encoder_ref,
windows [{"start_ns":.., "end_ns":..}], and frames
[{"frame_id":.., "t_ns":.., "pixel":.., "capture_ref":..}].
clock uses a common validated capture clock with error_ns or independent
calibrations that have already been validated and rendered onto that clock
with evidence (including drift). macOS touch and iPad capture must not use
local wall timestamps or rAF as visible movement. Optional receiver rows
need verified same owner, format, seq, and calibrated clock; missing is unknown.
For physical scoring submit capture_schema=2, full hexadecimal candidate,
surface, fixed viewport_id in every frame, capture_seq, pixel_error_px, and
combined clock/AV uncertainty. Old or partially joined evidence is unknown.
"""
import argparse
import json
import math
import re
from collections import Counter
from pathlib import Path

MS = 1_000_000
SURFACES = {"main_mac_plugin", "new_mac_plugin", "windows_plugin", "ipad_watch", "kirin_os"}
MAX_GAP_NS = 35 * MS

def covered(rows):
    return len(rows) >= 2 and all(
        0 < b[0] - a[0] <= MAX_GAP_NS and b[2] == a[2] + 1
        for a, b in zip(rows, rows[1:])
    )

def score(bundle):
    def good(v):
        return isinstance(v, str) and bool(v.strip())
    base = {x: "unknown" for x in ("onset", "movement_rate")}
    base["proof"] = "submitted physical evidence only; not release qualification"
    if not isinstance(bundle, dict) or bundle.get("capture_schema") != 2:
        return dict(base, reason="need v2 physical capture receipt")
    clock = bundle.get("clock")
    build, surface, viewport = [bundle.get(k) for k in ("build_sha", "surface", "viewport_id")]
    if (not good(build) or not re.fullmatch(r"[0-9a-f]{40}|[0-9a-f]{64}", build)
            or surface not in SURFACES or not good(viewport)):
        return dict(base, reason="candidate, surface or stable viewport missing")
    pixel_error = bundle.get("pixel_error_px")
    if (type(pixel_error) not in (int, float) or not math.isfinite(pixel_error)
            or not 0 <= pixel_error <= 0.25):
        return dict(base, reason="calibrated pixel uncertainty missing")
    def moved(a, b):
        return abs(a-b) - 2*pixel_error >= 1
    def still(a, b):
        return abs(a-b) + 2*pixel_error < 1
    if not all(good(bundle.get(k)) for k in ("build_sha", "route", "owner", "pulse_ref", "quiet_capture_ref",
                                            "capture_ref", "sample_encoder_ref")) or type(bundle.get("format")) is not int or bundle["format"] <= 0:
        return dict(base, reason="identity/source/quiet capture missing")
    if (not isinstance(clock, dict) or clock.get("method") not in {"common_capture", "calibrated_monotonic"}
            or not good(clock.get("proof_ref")) or not good(clock.get("capture_clock_id"))):
        return dict(base, reason="calibration missing")
    error = clock.get("error_ns")
    start = bundle.get("onset_ns")
    if type(error) is not int or not 0 <= error <= 50*MS or type(start) is not int or start < error:
        return dict(base, reason="clock uncertainty/onset missing")
    ref = bundle["capture_ref"]
    ids, timed = set(), []
    frames = bundle.get("frames")
    if not isinstance(frames, list):
        return dict(base, reason="missing captured frames")
    for r in frames:
        if not isinstance(r, dict):
            return dict(base, reason="invalid frame")
        t, px, rid, seq = (r.get(k) for k in ("t_ns", "pixel", "frame_id", "capture_seq"))
        if (not good(rid) or rid in ids or r.get("capture_ref") != ref or r.get("viewport_id") != viewport
                or type(t) is not int or t < 0 or type(seq) is not int or seq < 0
                or type(px) not in (int,float) or not math.isfinite(px)
                or (timed and (t <= timed[-1][0] or seq <= timed[-1][2]))):
            return dict(base, reason="mixed/repeated/out of order physical observations")
        ids.add(rid)
        timed.append((t,px,seq))
    pre = [p for p in timed if p[0] < start-error]
    near = [p for p in timed if start-error <= p[0] < start+error]
    after = [p for p in timed if p[0] >= start+error]
    if (len(pre) < 2 or not after or start-pre[-1][0] > MAX_GAP_NS + error
            or not still(pre[-1][1], pre[-2][1])
            or not all(still(x[1], pre[-1][1]) for x in near)):
        return dict(base, reason="need proven quiet pixels immediately before physical onset")
    baseline = pre[-1][1]
    seen_first = next((i for i, (_,px,_) in enumerate(after) if moved(px, baseline)), None)
    if seen_first is not None:
        span = pre[-2:] + near + after[:seen_first+1]
        if covered(span):
            upper = after[seen_first][0]-start+error
            quiet_prefix = []
            for row in after[:seen_first]:
                if not still(row[1],baseline):
                    break
                quiet_prefix.append(row)
            can_bound_late = bundle.get("capture_every_present") is True and quiet_prefix
            lower = max(0,quiet_prefix[-1][0]-start-error) if can_bound_late else 0
            base["onset_delay_bounds_ns"] = [lower,upper]
            base["onset"] = "meets" if upper <= 100*MS else "exceeds" if lower > 100*MS else "uncertain"
        else:
            base["onset_reason"] = "frame gap near onset"
    elif (bundle.get("capture_every_present") is True and covered(pre[-2:] + near + after)
            and all(still(row[1], baseline) for row in after)
            and after[-1][0]-start-error > 100*MS):
        base["onset"] = "exceeds"
        base["onset_delay_lower_ns"] = after[-1][0]-start-error
    windows = bundle.get("windows", [])
    if not isinstance(windows, list) or len(windows) < 2:
        return dict(base, rate_reason="two independent 1 s windows of sustained visible movement required")
    counts = []
    for sample in windows:
        if not isinstance(sample, dict):
            return dict(base, rate_reason="invalid window")
        lo, hi = sample.get("start_ns"), sample.get("end_ns")
        if type(lo) is not int or type(hi) is not int or lo < start+error or hi-lo != 1000*MS or (counts and lo < counts[-1][0]):
            return dict(base, rate_reason="fixed disjoint 1 s windows required")
        prior = [r for r in timed if r[0] < lo-error]
        inside = [r for r in timed if lo-error <= r[0] < hi+error]
        later = [r for r in timed if r[0] >= hi+error]
        if (not prior or not later or lo-prior[-1][0] > MAX_GAP_NS+error
                or later[0][0]-hi > MAX_GAP_NS+error
                or not covered(prior[-1:] + inside + later[:1])):
            return dict(base, rate_reason="incomplete coverage")
        if not inside:
            return dict(base, rate_reason="no in-window presentations")
        # The neighbouring frames prove coverage, not motion in this window.
        # Count changes only with two endpoints in the window.
        last_t, px, _ = inside[0]
        lower, upper = 0, 0
        for t, p, _ in inside[1:]:
            if moved(p, px):
                lower += int(lo+error <= last_t and t < hi-error)
                upper += 1
                px = p
            elif not still(p, px):
                upper += 1
            else:
                # Same pixel within tolerance; narrow the earliest possible
                # time of the next confirmed movement.
                last_t = t
                continue
            last_t = t
        counts.append((hi, lower, upper))
    base["changed_pixels_each_window"] = [v[1:] for v in counts]
    base["movement_rate"] = "meets" if all(v[1] >= 30 for v in counts) else (
        "below" if any(v[2] < 30 for v in counts) and bundle.get("capture_every_present") is True
        and error == 0 and pixel_error == 0 else "uncertain")
    return base

def sender_rows(path, owner, fmt):
    work, delivery, dup = {}, {}, Counter()
    with Path(path).open() as f:
        for ln in f:
            fields = ln.rstrip("\n").split("\t")
            if len(fields) < 5 or fields[1:3] != [owner, str(fmt)]:
                continue
            key = fields[3]
            try:
                seq = int(key)
            except ValueError:
                continue
            if fields[0] == "vu_timing_v1" and len(fields) == 8:
                dup[(fields[0],seq)] += 1
                try:
                    value = list(map(int,fields[4:]))
                except ValueError:
                    continue
                if value[0]>0 and sorted(value)==value:
                    work[seq] = value
            elif fields[0] == "publish_v1" and len(fields) == 5:
                dup[(fields[0],seq)] += 1
                delivery[seq] = fields[4]
    return {seq: {"source_callback_ns":r[0],"worker_age_ns":r[1]-r[0],
                  "preparation_ns":r[2]-r[1],"atomic_io_ns":r[3]-r[2],"publication":delivery[seq]}
            for seq,r in work.items() if delivery.get(seq) in {"sent","not_sent"}
            and all(dup[(stage,seq)]==1 for stage in ("vu_timing_v1","publish_v1"))}

def score_sender_budget(joined, observation):
    """Score sender commits only. Bounds are independent of receiver paint/acoustic tests."""
    result = {"commit_rate_30hz": "unknown", "callback_to_commit_100ms": "unknown",
              "max_commit_gap_ns": None, "distinct_commits": None}
    if not isinstance(observation, dict) or not isinstance(joined, dict):
        return result
    lo, hi = observation.get("start_ns"), observation.get("end_ns")
    if type(lo) is not int or type(hi) is not int or lo <= 0 or hi - lo != 1_000 * MS:
        return result
    observed = []
    for seq, row in joined.items():
        if type(seq) is not int or seq <= 0 or row.get("publication") != "sent":
            continue
        source, seen, preparation, io = [row.get(k) for k in
            ("source_callback_ns", "worker_age_ns", "preparation_ns", "atomic_io_ns")]
        if any(type(x) is not int for x in (source, seen, preparation, io)):
            continue
        if source <= 0 or min(seen, preparation, io) < 0:
            continue
        delay = seen + preparation + io
        if lo <= source + delay < hi:
            observed.append((source + delay, source, seq, delay))
    observed.sort()
    if any(max_delay > 100 * MS for _, _, _, max_delay in observed):
        result["callback_to_commit_100ms"] = "exceeds"
    # Absence/holes in a truncated trace or an arbitrarily clipped aperture
    # can never be treated as a slow writer or a verified maximum.
    if (observation.get("complete_same_route_clock") is not True or not observed
            or observation.get("capture_event_limit_reached") is True
            or observation.get("dropped_events", 0) != 0):
        return result
    if any(b[0] <= a[0] or b[1] <= a[1] or b[2] <= a[2]
           for a, b in zip(observed, observed[1:])):
        return result
    result["distinct_commits"] = len(observed)
    result["commit_rate_30hz"] = "meets" if len(observed) >= 30 else "below"
    result["max_commit_gap_ns"] = max((b[0] - a[0] for a, b in zip(observed, observed[1:])),
                                      default=None)
    # A burst can average 30 commits/s while leaving most of the observed interval empty.
    # Include both window edges. This is a sender diagnostic, not physical needle motion.
    marks = [lo, *(row[0] for row in observed), hi]
    longest = max(b - a for a, b in zip(marks, marks[1:]))
    result["max_observed_quiet_span_ns"] = longest
    result["sender_gap_over_100ms"] = longest > 100 * MS
    if result["callback_to_commit_100ms"] == "unknown":
        result["callback_to_commit_100ms"] = "meets"
    return result


def main():
    cli=argparse.ArgumentParser()
    cli.add_argument("evidence", type=Path)
    cli.add_argument("--sender-tsv", type=Path)
    args=cli.parse_args()
    with args.evidence.open() as f:
        b=json.load(f)
    result=score(b)
    if not isinstance(b, dict):
        b = {}
    src=sender_rows(args.sender_tsv,b.get("owner"),b.get("format")) if args.sender_tsv else {}
    result["sender_timing"]=src
    if "sender_observation" in b:
        result["sender_budget"] = score_sender_budget(src, b["sender_observation"])
    result["receive_samples"]={}
    receipts = b.get("receiver")
    for row in receipts if isinstance(receipts, list) else []:
        if not isinstance(row, dict):
            continue
        seq=row.get("seq")
        if type(seq) is int and seq in src and src[seq]["publication"]=="sent" and row.get("owner")==b.get("owner") and row.get("format")==b.get("format") and row.get("candidate")==b.get("build_sha") and row.get("observed") is True and type(row.get("t_ns")) is int and row.get("record_ref"):
            if seq in result["receive_samples"]:
                result["receive_samples"][seq]=None  # duplicates are not two receives
            else:
                result["receive_samples"][seq]={"t_ns":row["t_ns"],"clock":row.get("clock"),"receipt":row["record_ref"]}
    result["send_receive_paint_join"] = "unknown unless each stage is joined by raw evidence and calibrated clock"
    print(json.dumps(result,ensure_ascii=False,indent=2))

if __name__=="__main__":
    main()
