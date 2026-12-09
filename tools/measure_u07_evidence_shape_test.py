"""Synthetic shape regressions only; no DAW or acceptance records."""

import io
import unittest

from measure_u07_evidence_shape import AXES, REQUIRED, inspect, inspect_tsv

CANDIDATE = "a" * 40


def fixture():
    rows = []
    for axis, names in AXES.items():
        for ident in sorted(names):
            rows.append({
                "axis": axis, "row": ident, "result": "PASS", "candidate_sha": CANDIDATE,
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
