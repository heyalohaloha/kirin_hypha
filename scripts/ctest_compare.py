#!/usr/bin/env python3
"""Compare saved CTest output without starting CTest or altering either input."""
import argparse
from collections import Counter
from dataclasses import dataclass, field
from decimal import Decimal
from pathlib import Path
import codecs
import csv
import io
import re

START = re.compile(r"^\s*Start\s+\d+:\s*(.+?)\s*$")
CONSOLE = re.compile(
    r"^\s*(\d+)\s*/\s*(\d+)\s+Test\s+#\d+:\s+(.+?)\s*\.{2,}\s*"
    r"\*{0,3}\s*(.+?)\s+(\d+(?:[.,]\d+)?)\s+sec\s*$"
)
SUMMARY = re.compile(r"^\s*(\d+)% tests passed(?:,\s+(\d+) tests? failed)? out of (\d+)\b")
LAST_HEADER = re.compile(r"^\s*\d+/\d+\s+Testing:\s+(.+?)\s*$")
LAST_TIME = re.compile(r'^\s*"(.+?)" time elapsed:\s*(\d+):(\d+):(\d+)\s*$')
LAST_RESULT = re.compile(r"^Test (Passed|Failed|not run)\.?$", re.I)
LAST_END = re.compile(r"^End testing:\s+")
NO_TESTS = re.compile(r"^No tests were found", re.I)
ANSI = re.compile(r"\x1b\[[0-9;]*m")
NOT_RUN = {"Not Run", "Disabled", "Skipped"}


def state_name(text):
    token = " ".join(text.split())
    if token.casefold() == "passed":
        return "Passed"
    if token.casefold() in ("not run (disabled)", "disabled"):
        return "Disabled"
    if token.casefold().startswith("skipped"):
        return "Skipped"
    if token.casefold() == "not run":
        return "Not Run"
    return token


@dataclass(frozen=True)
class Entry:
    state: str
    seconds: Decimal

    @property
    def attempted(self):
        return self.state not in NOT_RUN

    @property
    def failure(self):
        return self.attempted and self.state != "Passed"


@dataclass
class Run:
    entries: dict = field(default_factory=dict)
    ordinal: set = field(default_factory=set)
    repeats: set = field(default_factory=set)
    pending: Counter = field(default_factory=Counter)
    totals: set = field(default_factory=set)
    summaries: list = field(default_factory=list)
    source_format: str = "unknown"
    end_marker: bool = False
    empty: bool = False
    malformed: bool = False

    def put(self, name, entry):
        if name in self.entries:
            self.repeats.add(name)
        else:
            self.entries[name] = entry

    @property
    def complete(self):
        if self.repeats or self.malformed or len(self.totals) > 1:
            return False
        if self.source_format == "console":
            if len(self.summaries) != 1:
                return False
            failed, total = self.summaries[0]
            selected = next(iter(self.totals), 0)
            eligible = [e for e in self.entries.values() if e.state not in {"Disabled", "Skipped"}]
            return (total > 0 and len(eligible) == total and len(self.entries) == selected
                    and len(self.ordinal) == selected and min(self.ordinal, default=0) == 1
                    and max(self.ordinal, default=0) == selected and not self.pending
                    and failed == sum(e.state != "Passed" for e in eligible))
        if self.source_format == "lasttest":
            # A closed LastTest.log may still be a filtered run. The footer is
            # not a per-suite inventory, so no membership is inferred from it.
            return False
        return False

    @property
    def status(self):
        if self.malformed or self.repeats or len(self.totals) > 1:
            return "ambiguous"
        if self.complete:
            return "complete console selection"
        if self.empty and not self.entries:
            return "empty selection"
        if self.source_format == "lasttest" and self.end_marker and not self.pending:
            return "LastTest closed, selection total unverified"
        return "partial or unrecognized"


def parse(lines):
    run = Run()
    active = None
    state = None
    after_output = False

    def choose(kind):
        if run.source_format not in ("unknown", kind):
            run.malformed = True
        else:
            run.source_format = kind

    def pending_result(name, value):
        if run.pending[name] > 1:
            run.pending[name] -= 1
        elif name in run.pending:
            del run.pending[name]
        run.put(name, value)

    for raw in lines:
        line = ANSI.sub("", raw).rstrip()
        if match := CONSOLE.match(line):
            choose("console")
            index, total, name, status, secs = match.groups()
            index, total = int(index), int(total)
            if index in run.ordinal or not 1 <= index <= total:
                run.malformed = True
            run.ordinal.add(index)
            run.totals.add(total)
            pending_result(name, Entry(state_name(status), Decimal(secs.replace(",", "."))))
        elif match := START.match(line):
            choose("console")
            run.pending[match[1]] += 1
        elif match := SUMMARY.match(line):
            choose("console")
            run.summaries.append((int(match[2] or 0), int(match[3])))
        elif match := LAST_HEADER.match(line):
            choose("lasttest")
            active, state, after_output = match[1], None, False
            run.pending[active] += 1
        elif LAST_END.match(line):
            choose("lasttest")
            run.end_marker = True
        elif NO_TESTS.match(line):
            run.empty = True
        elif active is not None:
            if line.strip() == "<end of output>":
                after_output = True
            if after_output and (match := LAST_RESULT.match(line.strip())):
                state = state_name(match[1])
            if after_output and (match := LAST_TIME.match(line)):
                if match[1] == active and state is not None:
                    hh, mm, ss = map(int, match.groups()[1:])
                    pending_result(active, Entry(state, Decimal(hh * 3600 + mm * 60 + ss)))
                    active = None
    return run


def load(path):
    with path.open("rb") as raw:
        starts = raw.peek(4)
        if starts.startswith((codecs.BOM_UTF16_LE, codecs.BOM_UTF16_BE)):
            encoding = "utf-16"
        else:
            encoding = "utf-8-sig"
        with io.TextIOWrapper(raw, encoding=encoding, errors="strict") as file:
            return parse(file)


@dataclass(frozen=True)
class Delta:
    kind: str
    name: str
    before: Entry = None
    after: Entry = None
    evidence: str = ""


def compare(before, after, same_selection=False, evidence=None):
    # A caller must first verify comparable platform, test filters and build
    # kind; no registry claim can be made from counts or names alone.
    member = same_selection and before.complete and after.complete
    evidence = evidence or {}
    rows = []
    labels = {
        "persistent_failure": "persistent failure",
        "new_failure": "new failure",
        "fixed": "fixed",
        "slow_more_than_2x": "more than 2x slower",
        "added": "added to selection",
        "removed": "removed from selection",
        "not_run": "not run/disabled/skipped",
    }
    for name in sorted(before.entries.keys() | after.entries.keys() | before.repeats | after.repeats):
        a = before.entries.get(name)
        b = after.entries.get(name)
        cats = []
        if name in before.repeats or name in after.repeats:
            cats.append("duplicate_needs_review")
        elif a is None or b is None:
            cats.append(("added" if a is None else "removed") if member else
                        ("observed_after_only" if a is None else "observed_before_only"))
            only = b if a is None else a
            if not only.attempted:
                cats.append("not_run")
            elif only.failure:
                # Single-side observation is not a demonstrated regression.
                cats.append("observed_failure_after" if a is None else "observed_failure_before")
        elif not a.attempted or not b.attempted:
            cats.append("not_run")
        elif a.failure and b.failure:
            cats.append("persistent_failure" if same_selection else "failed_in_both_logs")
        elif a.failure:
            cats.append("fixed" if same_selection else "observed_before_failed_after_passed")
        elif b.failure:
            cats.append("new_failure" if same_selection else "observed_before_passed_after_failed")
        elif a.seconds > 0 and b.seconds > a.seconds * 2:
            cats.append("slow_more_than_2x" if same_selection else "observed_more_than_2x")
        for kind in cats:
            rows.append(Delta(kind, name, a, b,
                              evidence.get(name, "") if (
                                kind != "duplicate_needs_review"
                                and ((a and a.failure) or (b and b.failure))
                              ) else ""))
    return sorted(rows, key=lambda d: (list(labels).index(d.kind) if d.kind in labels else 99,
                                       d.kind, d.name))


def duration(entry):
    return str(entry.seconds) if entry else ""


def status(entry):
    return entry.state if entry else ""


def gate(run, want):
    if want is None:
        return "no declared count"
    if not run.complete:
        return f"unverified (declared {want}; no coherent console ending)"
    actual = len(run.entries)
    if actual != want:
        return f"mismatch (declared {want}; recorded {actual})"
    if any(e.state != "Passed" for e in run.entries.values()):
        return f"count matches at {actual}; not all Passed"
    return f"count matches at {actual}; all recorded Passed (selection only)"


def markdown(rows, before, after, expected_before=None, expected_after=None):
    def cell(value):
        return value.replace("\n", " ").replace("|", r"\|")
    out = [
        "# CTest log comparison (observations only)",
        "",
        f"- Before: {before.status}; {len(before.entries)} named result rows; count: {gate(before, expected_before)}.",
        f"- After: {after.status}; {len(after.entries)} named result rows; count: {gate(after, expected_after)}.",
        "- A start line, an absent result, and Not Run are not passes. Differences require scope review; this is not a release decision.",
        "",
        "| Classification | Name | Before | Seconds | After | Seconds | Existing evidence |",
        "| --- | --- | --- | ---: | --- | ---: | --- |",
    ]
    for row in tabular(rows):
        out.append("| " + " | ".join(map(cell, row)) + " |")
    return "\n".join(out) + "\n"


def tabular(rows):
    for d in rows:
        yield (d.kind, d.name, status(d.before), duration(d.before), status(d.after),
               duration(d.after), d.evidence)


def tsv(rows):
    target = io.StringIO(newline="")
    writer = csv.writer(target, dialect="excel-tab", lineterminator="\n")
    writer.writerow(("classification", "name", "before", "before_seconds", "after", "after_seconds", "existing_evidence"))
    writer.writerows(tabular(rows))
    return target.getvalue()


def evidence_map(path):
    if path is None:
        return {}
    with path.open(encoding="utf-8-sig", newline="") as handle:
        rows = csv.reader(handle, dialect="excel-tab")
        if next(rows, None) != ["name", "existing_evidence"]:
            raise ValueError("evidence header must be name and existing_evidence")
        result = {}
        for name, evidence in rows:
            if not name or not evidence or name in result:
                raise ValueError("blank or duplicate evidence row")
            result[name] = evidence
        return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("before", type=Path)
    parser.add_argument("after", type=Path)
    parser.add_argument("--same-selection", action="store_true",
                        help="assert comparable platform, profile and selection rule (verify separately)")
    parser.add_argument("--expected-before", type=int)
    parser.add_argument("--expected-after", type=int)
    parser.add_argument("--evidence-tsv", type=Path,
                        help="optional reviewed test-name to existing source reference; no links inferred")
    parser.add_argument("--format", choices=["md", "tsv"], default="md",
                        help="report to stdout; the tool never writes the input files")
    args = parser.parse_args()
    try:
        if any(value is not None and value < 1 for value in (args.expected_before, args.expected_after)):
            raise ValueError("expected count must be positive")
        before, after = load(args.before), load(args.after)
        rows = compare(before, after, args.same_selection, evidence_map(args.evidence_tsv))
    except (OSError, ValueError) as exc:
        parser.error(str(exc))
    print(tsv(rows) if args.format == "tsv" else markdown(
        rows, before, after, args.expected_before, args.expected_after), end="")


if __name__ == "__main__":
    main()
