"""Compare independent upgrade receipts already captured by the owner.

Never opens plug-ins or a DAW, modifies files, touches settings or rescan
caches, or confers a release verdict. The JSON source must be authenticated
outside this checker: consistency of declared fields is not authentication.
"""
import argparse
import json
import ntpath
import posixpath
import re

SHA = re.compile(r"^[0-9a-f]{64}$")
COMMIT = re.compile(r"^[0-9a-f]{40}$")
FORMATS = {
    "macos": {"AU", "VST3", "AAX"},
    "windows": {"VST3", "AAX"},
}
PREVIOUS = {"1.1.58", "1.1.59"}
ROLES = {"PRE", "POST"}
KEEP = {"project_original", "exported_measure", "history_example", "app_preferences_file"}


def digest(value):
    return isinstance(value, str) and bool(SHA.fullmatch(value))


def mapping(value):
    return value if isinstance(value, dict) else {}


def examine(data):
    lacking, mismatches = [], []
    data = mapping(data)
    platform, fmt = data.get("platform"), data.get("format")
    if not isinstance(platform, str) or not isinstance(fmt, str) or fmt not in FORMATS.get(platform, set()):
        return {"status": "invalid_scope", "missing": [], "mismatches": ["platform_format"],
                "authentication": "not_checked"}
    if not isinstance(data.get("from"), str) or data["from"] not in PREVIOUS or data.get("to") != "1.1.60":
        mismatches.append("release_versions")
    for k in ("from_installer_sha", "candidate_installer_sha"):
        if not digest(data.get(k)):
            lacking.append(k)
    if not isinstance(data.get("candidate_commit"), str) or not COMMIT.fullmatch(data["candidate_commit"]):
        lacking.append("candidate_commit")

    # Obtain these three records via independent artifact, installation and
    # DAW observations. A copied installed value is not a host observation.
    expected = mapping(data.get("expected_payload"))
    installed = mapping(data.get("installed_roles"))
    loaded = mapping(data.get("loaded_by_daw"))
    # Do not use a single loaded entry twice. This is lexical scope only;
    # neither aliases nor actual load/authentication can be verified here.
    for name, records in (("payload", expected), ("installed", installed), ("loaded", loaded)):
        pair = [records.get(role, {}) for role in sorted(ROLES)]
        if not all(isinstance(item, dict) and isinstance(item.get("path"), str) and item["path"] for item in pair):
            continue
        normalize = (lambda p: ntpath.normcase(ntpath.normpath(p))) if platform == "windows" else posixpath.normpath
        if normalize(pair[0]["path"]) == normalize(pair[1]["path"]):
            mismatches.append(f"same_path_for_two_roles/{name}")
    for role in sorted(ROLES):
        entries = []
        for name, records in (("payload", expected), ("installed", installed), ("loaded", loaded)):
            item = records.get(role)
            path = item.get("path") if isinstance(item, dict) else None
            if not isinstance(path, str) or not path.strip() or not digest(item.get("sha256")):
                lacking.append(f"{name}/{role}")
                continue
            entries.append((path, item["sha256"]))
        if len(entries) == 3 and len(set(entries)) != 1:
            mismatches.append(f"loaded_role_not_exactly_expected/{role}")

    before = mapping(data.get("untouched_before"))
    after = mapping(data.get("untouched_after"))
    for k in sorted(KEEP):
        a = before.get(k)
        b = after.get(k)
        if not (digest(a) and digest(b)):
            lacking.append(f"original/{k}")
        elif a != b:
            mismatches.append(f"original_changed/{k}")
    if platform == "macos" and fmt == "AU":
        # Do not read or purge caches. Ask for ordinary host verification and
        # both loaded binary receipts after normal reopen/rescan.
        state = data.get("au_host_validation")
        if state == "stale":
            mismatches.append("ordinary_au_validation_stale")
        elif state != "observed_in_same_daw":
            lacking.append("ordinary_au_validation")
    if fmt == "AAX" and data.get("aax_normal_load") != "observed":
        lacking.append("aax_normal_load")
    # Connection/permission/PID are ephemeral. Persisted preference is only
    # its settings example above; successful reinstatement is not inferred.
    if data.get("old_app_session") == "implicitly_reused":
        mismatches.append("old_app_session_reused")
    elif data.get("old_app_session") != "not_reused":
        lacking.append("old_app_session")
    return {
        "status": "mismatch" if mismatches else "incomplete" if lacking else "consistent_receipt_only",
        "missing": lacking, "mismatches": mismatches, "authentication": "not_checked",
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("receipt", type=argparse.FileType("r", encoding="utf-8"))
    args = parser.parse_args()
    result = examine(json.load(args.receipt))
    print(json.dumps(result, sort_keys=True))
    return 0 if result["status"] == "consistent_receipt_only" else 1


if __name__ == "__main__":
    raise SystemExit(main())
