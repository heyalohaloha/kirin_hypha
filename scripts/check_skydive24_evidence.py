"""Inspect a manually selected local evidence set; never judge feature success."""
import argparse, hashlib, json, pathlib, re
hex64 = re.compile(r"[a-f0-9]{64}\Z")
hex40 = re.compile(r"[a-f0-9]{40}\Z")
fields = ("before", "observation", "restoration")
outside = {"S04", "S05", "S06"}

def inspect(root, run, commit, pre, post):
    if not (run and hex40.fullmatch(commit) and hex64.fullmatch(pre) and hex64.fullmatch(post)):
        raise ValueError("require exact run and candidate/PRE/POST SHA")
    root = pathlib.Path(root).resolve(strict=True)
    results = {}
    for i in range(1, 25):
        key = f"S{i:02}"
        if key in outside:
            results[key] = "separate_kirin_os_review"
            continue
        try:
            row = (root / "rows" / f"{key}.json").resolve(strict=True)
            if row.parent != root / "rows" or row.stat().st_size > 1_048_576:
                raise ValueError()
            o = json.loads(row.read_text(encoding="utf-8"))
            if any(o.get(k) != v for k,v in (("id",key),("run",run),("commit",commit),("pre",pre),("post",post))):
                results[key] = "same_run_or_candidate_unproven"
                continue
            seen = set()
            for field in fields:
                item = o[field]
                f = (root / item["path"]).resolve(strict=True)
                # A per-row artifact may not substitute for any other phase.
                if root not in f.parents or f in seen or not f.is_file() or f.stat().st_size == 0:
                    raise ValueError()
                seen.add(f)
                with f.open("rb") as handle:
                    if hashlib.file_digest(handle, "sha256").hexdigest() != item["sha256"]:
                        raise ValueError()
            if not o.get("daw") or not o.get("format") or not o.get("observation_result"):
                raise ValueError()
        except FileNotFoundError:
            results[key] = "unobserved_or_missing_artifact"
        except (OSError, ValueError, KeyError, TypeError, AttributeError):
            results[key] = "unbound_or_incomplete"
        else:
            results[key] = "evidence_present_for_separate_review"
    return results

if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    for name in ("root", "run", "commit", "pre", "post"):
        p.add_argument(name)
    x = p.parse_args()
    print(json.dumps(inspect(x.root, x.run, x.commit, x.pre, x.post), ensure_ascii=False, indent=2))
