"""U07 evidence-table shape. Hashes only explicitly selected local bytes; never decodes audio or grants approval."""

import argparse
import csv
import hashlib
import json
import re
from collections import Counter
from itertools import islice
from pathlib import Path

AXES = {axis: {f"{axis}{i}" for i in range(rows)} for axis, rows in (("A", 12), ("B", 4), ("M", 4))}
# Scenario names from the official U07 RUN-EVIDENCE-TEMPLATE.tsv.
# An observation for one scenario must not be filed under another row ID.
CASE_BY_ID = {
    "A0": "idle before fresh press",
    "A1": "start playback mid probe",
    "A2": "start recording mid probe",
    "A3": "start offline render mid probe",
    "A4": "start real-time render mid probe",
    "A5": "bypass mid probe",
    "A6": "change buffer mid probe",
    "A7": "unpair mid probe",
    "A8": "attempt press while playing",
    "A9": "attempt press while recording",
    "A10": "attempt press during render",
    "A11": "no auto resume after interruption",
    "B0": "independent downstream baseline",
    "B1": "downstream full measured run and tail",
    "B2": "isolated alternate route with working leak witness",
    "B3": "isolated alternate route without witness; no escalation",
    "M0": "unprocessed time offset",
    "M1": "stock EQ at +6 dB",
    "M2": "stock compressor 4:1 settled",
    "M3": "three runs and spread",
}
ALL_IDS = set(CASE_BY_ID)
SAME = (
    "candidate_sha", "host_and_version", "os_build", "wrapper", "rate_hz",
    "buffer_frames", "channels", "route_id", "clock_sync_reference",
)
REQUIRED = {"axis", "row", "case", "result", "observation_point", "positive_control", "capture_sha256", *SAME}
HEX40 = re.compile(r"[0-9a-f]{40}\Z", re.ASCII)
HEX64 = re.compile(r"[0-9a-f]{64}\Z", re.ASCII)
UINT = re.compile(r"(?:0|[1-9][0-9]{0,8})\Z", re.ASCII)


def inspect(rows, expected_sha):
    """A clean return proves structure only, never source truth or independence."""
    if not HEX40.fullmatch(expected_sha):
        return ["expected candidate SHA must be exactly 40 lowercase hex digits"]
    problems = []
    by_id = {}
    complete = []
    for number, row in enumerate(rows, start=2):
        ident = (row.get("row") or "").strip()
        if (None in row or not REQUIRED.issubset(row)
                or any(row.get(key) is None for key in REQUIRED)):
            problems.append(f"line {number}: missing or extra fields")
            continue
        fields = {key: row[key].strip() for key in REQUIRED}
        if ident not in AXES.get(fields["axis"], ()):
            problems.append(f"line {number}: invalid case/axis")
            continue
        if ident in by_id:
            problems.append(f"{ident}: duplicate")
            continue
        if fields["case"] != CASE_BY_ID[ident]:
            problems.append(f"{ident}: scenario does not match canonical row")
        by_id[ident] = fields
        if fields["result"] != "PASS":
            problems.append(f"{ident}: claimed PASS missing")
            continue
        complete.append(fields)
        if fields["candidate_sha"] != expected_sha:
            problems.append(f"{ident}: candidate SHA mismatch")
        for key in (*SAME, "observation_point", "positive_control"):
            if not fields[key]:
                problems.append(f"{ident}: missing {key}")
        for key, lower, upper in (("rate_hz", 8000, 384000), ("buffer_frames", 1, None), ("channels", 1, 2)):
            number_text = fields[key]
            if (not UINT.fullmatch(number_text) or int(number_text) < lower
                    or (upper is not None and int(number_text) > upper)):
                problems.append(f"{ident}: invalid {key}")
        if not HEX64.fullmatch(fields["capture_sha256"]):
            problems.append(f"{ident}: missing or invalid capture hash")

    for ident in sorted(ALL_IDS - by_id.keys()):
        problems.append(f"{ident}: missing row")
    for key in SAME:
        if len({row[key] for row in complete}) > 1:
            problems.append(f"mixed {key}")
    a = [row for row in complete if row["axis"] == "A"]
    b = [row for row in complete if row["axis"] == "B"]
    for key in ("observation_point", "capture_sha256"):
        if {row[key].casefold() for row in a} & {row[key].casefold() for row in b}:
            problems.append(f"A/B share {key}")
    measurement = {row["capture_sha256"] for row in complete if row["axis"] == "M"}
    safety = {row["capture_sha256"] for row in complete if row["axis"] in ("A", "B")}
    if measurement & safety:
        problems.append("M evidence reused as safety capture")
    return problems


def read_rows(stream):
    reader = csv.DictReader(stream, delimiter="\t")
    header = reader.fieldnames or []
    repeated = [key for key, count in Counter(header).items() if count > 1]
    if repeated or not REQUIRED.issubset(header):
        return [], ["duplicate or missing TSV header"]
    rows = list(islice(reader, len(ALL_IDS) + 1))
    if len(rows) > len(ALL_IDS):
        return [], ["more rows than the canonical evidence table"]
    return rows, []


def inspect_tsv(stream, expected_sha):
    rows, problems = read_rows(stream)
    return problems or inspect(rows, expected_sha)


def inspect_local_fingerprints(rows, named_files):
    """Compare approved explicit files only. Matching bytes do not prove a DAW case."""
    expected = {row["row"].strip(): row["capture_sha256"].strip() for row in rows}
    supplied = {}
    problems = []
    for entry in named_files:
        ident, separator, path_text = entry.partition("=")
        if not separator or ident not in expected or not path_text or ident in supplied:
            problems.append("invalid or duplicate --proof ROW=FILE")
            continue
        supplied[ident] = Path(path_text)

    for ident in sorted(expected.keys() - supplied.keys()):
        problems.append(f"{ident}: proof file not selected")
    if problems:
        return problems

    for ident, path in supplied.items():
        try:
            if path.is_symlink() or not path.is_file():
                problems.append(f"{ident}: regular local proof file required")
                continue
            with path.open("rb") as stream:
                digest = hashlib.sha256()
                for chunk in iter(lambda: stream.read(128 * 1024), b""):
                    digest.update(chunk)
                fingerprint = digest.hexdigest()
        except OSError:
            problems.append(f"{ident}: cannot read selected proof")
            continue
        if fingerprint != expected[ident]:
            problems.append(f"{ident}: selected proof does not match capture hash")
    return problems


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("tsv")
    parser.add_argument("expected_sha")
    parser.add_argument("--proof", action="append", default=[], metavar="ROW=FILE")
    args = parser.parse_args()
    try:
        with open(args.tsv, encoding="utf-8", newline="") as stream:
            rows, problems = read_rows(stream)
    except (OSError, UnicodeError, csv.Error):
        rows, problems = [], ["cannot read a valid UTF-8 evidence table"]
    problems = problems or inspect(rows, args.expected_sha)
    shape_complete = not problems
    if args.proof and shape_complete:
        problems += inspect_local_fingerprints(rows, args.proof)
    print(json.dumps({
        "shape_complete": shape_complete,
        "local_fingerprints": ("MATCH" if not problems else "NOT MATCHED") if args.proof and shape_complete else "NOT CHECKED",
        "real_acceptance": "NOT EVALUATED",
        "issues": problems,
    }))
    return int(bool(problems))


if __name__ == "__main__":
    raise SystemExit(main())
