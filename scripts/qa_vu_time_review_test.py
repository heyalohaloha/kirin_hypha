"""Synthetic detached QA scoring only; no audio, wall clock, GUI or device calls."""
import unittest
from qa_vu_time_review import score, score_sender_budget, MS


def fixture(delay, cadence=20, every=True, error=0):
    viewport = "panel.one"
    return dict(capture_schema=2, build_sha="a"*40, surface="windows_plugin",
                route="reference", owner="one", format=1, pulse_ref="pcm-pulse",
                quiet_capture_ref="quiet", capture_ref="video", sample_encoder_ref="cue",
                viewport_id=viewport, clock=dict(method="common_capture", proof_ref="manifest",
                    capture_clock_id="camera", error_ns=error*MS), onset_ns=100*MS, pixel_error_px=0,
                capture_every_present=every,
                windows=[dict(start_ns=i*MS, end_ns=(i+1000)*MS) for i in (300,1300)],
                frames=[dict(t_ns=t*MS, capture_seq=i, frame_id=f"f{i}", capture_ref="video",
                    viewport_id=viewport, pixel=0 if t < 100+delay else ((t-100-delay)//cadence)%5+3)
                    for i,t in enumerate(range(0,2350,10))])


class Review(unittest.TestCase):
    def test_early_and_fast(self):
        got=score(fixture(60))
        self.assertEqual((got["onset"], got["movement_rate"]), ("meets", "meets"))

    def test_late_only_continuous_capture_can_confirm(self):
        self.assertEqual(score(fixture(120))["onset"], "exceeds")
        self.assertEqual(score(fixture(120, every=False))["onset"], "uncertain")

    def test_frame_holes_have_no_false_result(self):
        b=fixture(120)
        del b["frames"][95]
        del b["frames"][14]
        got=score(b)
        self.assertEqual((got["onset"], got["movement_rate"]), ("unknown", "unknown"))

    def test_uncertain_clock_boundary(self):
        self.assertEqual(score(fixture(100, error=8))["onset"], "uncertain")

    def test_outside_baseline_does_not_supply_thirtieth_change(self):
        b = fixture(60)
        for row in b["frames"]:
            t = row["t_ns"] // MS
            if 300 <= t < 1300:
                row["pixel"] = 3 + min(29, (t - 300) // 30)
        got = score(b)
        self.assertEqual(got["changed_pixels_each_window"][0], (29, 29))
        self.assertEqual(got["movement_rate"], "below")

    def test_slow_only_if_full_present_proof(self):
        self.assertEqual(score(fixture(60, cadence=50))["movement_rate"], "below")
        self.assertEqual(score(fixture(60, cadence=50, every=False))["movement_rate"], "uncertain")

    def test_viewport_shift_and_old_schema_stay_unknown(self):
        b=fixture(60); b["frames"][17]["viewport_id"]="moved"
        self.assertEqual(score(b)["onset"], "unknown")
        del b["capture_schema"]
        self.assertEqual(score(b)["movement_rate"], "unknown")


    def test_all_target_surfaces_are_scored_from_own_motion(self):
        # Deliberately synthetic; a common input does not imply a common
        # receiver or that a fast sender/desktop makes an iPad pass.
        examples = [
            ("main_mac_plugin", 40, 20, ("meets", "meets")),
            ("kirin_os", 80, 30, ("meets", "meets")),
            ("ipad_watch", 120, 100, ("exceeds", "below")),
        ]
        for surface, delay, cadence, want in examples:
            stand_in = dict(fixture(delay, cadence), surface=surface)
            got = score(stand_in)
            self.assertEqual((got["onset"], got["movement_rate"]), want)


class SenderBudgetTest(unittest.TestCase):
    def test_ready_cadence_is_not_physical_motion(self):
        lo = 1000 * MS
        obs = {"start_ns": lo, "end_ns": lo + 1000 * MS, "complete_same_route_clock": True}
        rows = {i + 1: dict(source_callback_ns=lo + (i * 32 - 70) * MS,
            worker_age_ns=30 * MS, preparation_ns=10 * MS, atomic_io_ns=30 * MS,
            publication="sent") for i in range(31)}
        measured = score_sender_budget(rows, obs)
        self.assertEqual((measured["commit_rate_30hz"], measured["callback_to_commit_100ms"],
                          measured["max_commit_gap_ns"]), ("meets", "meets", 32 * MS))
        self.assertNotIn("paint_hz", measured)
        for missing in [{"capture_event_limit_reached": True}, {"dropped_events": 1}]:
            self.assertEqual(score_sender_budget(rows, dict(obs, **missing))["commit_rate_30hz"], "unknown")
        invalid = dict(obs, complete_same_route_clock=False)
        self.assertEqual(score_sender_budget(rows, invalid)["commit_rate_30hz"], "unknown")
        self.assertEqual(score_sender_budget({}, obs)["callback_to_commit_100ms"], "unknown")
        rows[31]["publication"] = "not_sent"
        rows[30]["publication"] = "not_sent"
        self.assertEqual(score_sender_budget(rows, obs)["commit_rate_30hz"], "below")
        self.assertEqual(score_sender_budget(rows, obs)["distinct_commits"], 29)

    def test_clustered_writes_report_unobserved_edge_gaps_separately(self):
        lo = 2000 * MS
        obs = dict(start_ns=lo, end_ns=lo+1000*MS, complete_same_route_clock=True)
        rows = {i+1: dict(source_callback_ns=lo+i*MS, worker_age_ns=0,
                          preparation_ns=0, atomic_io_ns=0, publication="sent")
                for i in range(30)}
        result = score_sender_budget(rows, obs)
        self.assertEqual(result["commit_rate_30hz"], "meets")  # count, not continuity
        self.assertEqual(result["max_commit_gap_ns"], MS)
        self.assertEqual(result["max_observed_quiet_span_ns"], 971*MS)
        self.assertTrue(result["sender_gap_over_100ms"])
        self.assertNotIn("movement_rate", result)
        self.assertNotIn("max_observed_quiet_span_ns",
                         score_sender_budget(rows, dict(obs, complete_same_route_clock=False)))

    def test_observed_slow_commit_and_reordered_input(self):
        lo = 1000 * MS
        row = dict(source_callback_ns=lo, worker_age_ns=45 * MS, preparation_ns=4 * MS,
                   atomic_io_ns=52 * MS, publication="sent")
        partial = {"start_ns": lo, "end_ns": lo + 1000 * MS, "complete_same_route_clock": False}
        self.assertEqual(score_sender_budget({1: row}, partial)["callback_to_commit_100ms"],
                         "exceeds")
        complete = dict(partial, complete_same_route_clock=True)
        rolled = {2: row, 1: dict(row, source_callback_ns=lo + 2 * MS)}
        self.assertEqual(score_sender_budget(rolled, complete)["commit_rate_30hz"], "unknown")
        self.assertEqual(score_sender_budget(rolled, complete)["callback_to_commit_100ms"],
                         "exceeds")


if __name__ == "__main__":
    unittest.main()
