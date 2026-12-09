"""Synthetic shape regressions only; no DAW or acceptance records."""

import hashlib
import io
import tempfile
import unittest
from pathlib import Path

from measure_u07_evidence_shape import AXES, CASE_BY_ID, REQUIRED, inspect, inspect_local_fingerprints, inspect_tsv

CANDIDATE = "a" * 40


def fixture():
    rows = []
    for axis, names in AXES.items():
        for ident in sorted(names):
            rows.append({
                "axis": axis, "row": ident, "case": CASE_BY_ID[ident],
                "result": "PASS", "candidate_sha": CANDIDATE,
                "host_and_version": "fixture 1", "os_build": "fixture OS", "wrapper": "VST3",
                "rate_hz": "48000", "buffer_frames": "128", "channels": "2", "route_id": "route-1",
                "clock_sync_reference": "shared-marker-1", "observation_point": f"{axis}-probe",
                "positive_control": "fixture only", "capture_sha256": f"{len(rows) + 1:064x}",
            })
    return rows


class StructuralProofTests(unittest.TestCase):
    def test_mix_cannot_be_assembled_from_different_fixture_routes_or_clocks(self):
        rows = fixture()
        self.assertEqual(inspect(rows, CANDIDATE), [])
        rows[-1]["route_id"] = "route-2"
        rows[-2]["clock_sync_reference"] = "other-marker"
        self.assertIn("mixed route_id", inspect(rows, CANDIDATE))
        self.assertIn("mixed clock_sync_reference", inspect(rows, CANDIDATE))

    def test_independent_observation_and_hash_are_both_required(self):
        rows = fixture()
        first_a, first_b = rows[0], rows[12]
        first_b["observation_point"] = f" {first_a['observation_point'].lower()} "
        first_b["capture_sha256"] = first_a["capture_sha256"]
        self.assertIn("A/B share observation_point", inspect(rows, CANDIDATE))
        self.assertIn("A/B share capture_sha256", inspect(rows, CANDIDATE))

    def test_claimed_scenario_cannot_be_swapped_or_use_measurement_as_safety(self):
        rows = fixture()
        by_id = {row["row"]: row for row in rows}
        by_id["A1"]["case"], by_id["A2"]["case"] = by_id["A2"]["case"], by_id["A1"]["case"]
        by_id["M1"]["capture_sha256"] = by_id["B1"]["capture_sha256"]
        issues = inspect(rows, CANDIDATE)
        self.assertIn("A1: scenario does not match canonical row", issues)
        self.assertIn("A2: scenario does not match canonical row", issues)
        self.assertIn("M evidence reused as safety capture", issues)

    def test_explicit_proof_file_matches_bytes_not_its_name(self):
        payload = b"synthetic test evidence"
        rows = [{"row": "A0", "capture_sha256": hashlib.sha256(payload).hexdigest()}]
        with tempfile.TemporaryDirectory() as directory:
            proof = Path(directory) / "capture.bin"
            proof.write_bytes(payload)
            self.assertEqual(inspect_local_fingerprints(rows, [f"A0={proof}"]), [])
            self.assertIn("A0: proof file not selected", inspect_local_fingerprints(rows, []))
            self.assertIn("invalid or duplicate --proof ROW=FILE", inspect_local_fingerprints(rows, [f"A0={proof}"] * 2))
            proof.write_bytes(b"same filename, different content")
            self.assertIn("A0: selected proof does not match capture hash", inspect_local_fingerprints(rows, [f"A0={proof}"]))

    def test_missing_extra_duplicate_or_malformed_fields_never_pass(self):
        rows = fixture()
        rows[0]["rate_hz"] = "NaN"
        rows[1]["candidate_sha"] = "b" * 40
        del rows[2]["rate_hz"]
        rows[3][None] = ["unexpected"]
        rows.append(rows[-1].copy())
        issues = inspect(rows, CANDIDATE)
        self.assertIn("A0: invalid rate_hz", issues)
        self.assertIn("A1: candidate SHA mismatch", issues)
        self.assertIn("line 4: missing or extra fields", issues)
        self.assertIn("line 5: missing or extra fields", issues)
        self.assertIn("M3: duplicate", issues)
        header = "\t".join([*sorted(REQUIRED), "route_id"]) + "\n"
        self.assertEqual(inspect_tsv(io.StringIO(header), CANDIDATE), ["duplicate or missing TSV header"])


if __name__ == "__main__":
    unittest.main()
