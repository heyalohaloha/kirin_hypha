#!/usr/bin/env python3
"""Strict source-literal contract. Anything computed is a separate UI review,
not a pass. Run against shipping sources, not screenshots or translated output."""
import ast
from bisect import bisect_right
import collections
import pathlib
import re
import sys

LITERAL = r'(?:u8)?"(?:\\.|[^"\\\n])*"'
STRING = re.compile(LITERAL)
COMMENTS_OR_STRING = re.compile(LITERAL + r'|//[^\n]*|/\*[\s\S]*?\*/')
CALL = re.compile(r'(?<![A-Za-z0-9_])(i18n::tr|setTooltip|setTitle|setButtonText)\s*\(')
ROW = re.compile(r'\{\s*((?:' + LITERAL + r'\s*)+),\s*((?:' + LITERAL + r'\s*)+)\}')
# Public fixed face/marker names. They are not untranslated prose. Extend
# only by explicit product decision, never to hide an unreviewed missing line.
FIXED = {"REF —", "MATCH", "Hybrid VU", "LISTEN", "CUE / SONG", "ANALYSIS", "FREQ"}

def mask_comments(text):
    def replace(m):
        s = m.group()
        return ''.join('\n' if c == '\n' else ' ' for c in s) if s.startswith(("//", "/*")) else s
    return COMMENTS_OR_STRING.sub(replace, text)

def decode(pieces):
    return ''.join(ast.literal_eval(s[s.index('"'):]) for s in pieces)

def literals(text, start):
    result = []
    while True:
        while start < len(text) and text[start].isspace():
            start += 1
        m = STRING.match(text, start)
        if not m:
            return result, start
        result.append(m.group())
        start = m.end()

def scan(source):
    catalogs = collections.defaultdict(list)
    counts = collections.Counter()
    missing = []
    for path in sorted((*source.glob("HyphaJapanese*.cpp"), *source.glob("HyphaJapanese*Entries.h"))):
        text = mask_comments(path.read_text(encoding="utf-8"))
        for m in ROW.finditer(text):
            english, japanese = (decode(STRING.findall(g)) for g in m.groups())
            if japanese and japanese != english:
                catalogs[english].append(japanese)
    for path in sorted(source.rglob("*")):
        if path.suffix not in {".cpp", ".h", ".mm", ".inc"}:
            continue
        text = mask_comments(path.read_text(encoding="utf-8"))
        strings = [m.span() for m in STRING.finditer(text)]
        starts = [start for start, _ in strings]
        for m in CALL.finditer(text):
            at = bisect_right(starts, m.start()) - 1
            if at >= 0 and strings[at][1] > m.start():
                continue
            pieces, end = literals(text, m.end())
            if not pieces or end == len(text) or text[end] != ')':
                counts[(m[1], "computed_unconfirmed")] += 1
                continue
            english = decode(pieces)
            if not re.search(r'[A-Za-z]{2}', english):
                counts[(m[1], "non_prose")] += 1
            elif english in FIXED:
                counts[(m[1], "explicit_face_label")] += 1
            elif english not in catalogs:
                counts[(m[1], "missing")] += 1
                missing.append((path.relative_to(source), text.count('\n', 0, m.start()) + 1, m[1], english))
            else:
                counts[(m[1], "catalog_literal")] += 1
    return counts, missing

if __name__ == "__main__":
    source = pathlib.Path(__file__).resolve().parents[1] / "juce_shell" / "src"
    if not (source / "HyphaJapaneseObservatory.cpp").is_file():
        sys.exit("missing shipping source; do not accept an empty scan")
    counts, missing = scan(source)
    for (kind, result), n in sorted(counts.items()):
        print(f"{kind}\t{result}\t{n}")
    for p, line, surface, text in missing:
        print(f"{p}:{line}\t{surface}\t{text}", file=sys.stderr)
    sys.exit(bool(missing) or not any(status == "catalog_literal" for (_, status) in counts))
