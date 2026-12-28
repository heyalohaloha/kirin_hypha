from decimal import Decimal
import contextlib
import importlib.util
import io
from pathlib import Path
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("ctest_compare", ROOT / "scripts/ctest_compare.py")
sut = importlib.util.module_from_spec(spec)
sys.modules[spec.name] = sut
spec.loader.exec_module(sut)


def console(rows, closing=True):
    total = len(rows)
    counted = [x for x in rows if sut.state_name(x[1]) not in {"Disabled", "Skipped"}]
    failed = sum(x[1] != "Passed" for x in counted)
    body = [
        f"{i}/{total} Test #{i+13}: {name} ............ {status} {secs} sec"
        for i, (name, status, secs) in enumerate(rows, 1)
    ]
    if closing:
        body.append(f"50% tests passed, {failed} tests failed out of {len(counted)}")
    return sut.parse(body)


class Comparison(unittest.TestCase):
    def test_seven_classifications(self):
        a = console([("persist", "Failed", "1"), ("regression", "Passed", "1"),
                     ("fixed", "Failed", "1"), ("slower", "Passed", "0.1"),
                     ("removed", "Passed", "0.2"), ("no-run", "Passed", "2")])
        b = console([("persist", "***Timeout", "2"), ("regression", "***Failed", "1"),
                     ("fixed", "Passed", "1"), ("slower", "Passed", "0.201"),
                     ("new", "Passed", "0.2"), ("no-run", "***Not Run", "0.00")])
        self.assertTrue(a.complete and b.complete)
        rows = sut.compare(a, b, True, {"persist": "NOTE.md:419"})
        self.assertEqual({x.kind for x in rows}, {"persistent_failure", "new_failure", "fixed",
                         "slow_more_than_2x", "added", "removed", "not_run"})
        self.assertIn("NOTE.md:419", sut.tsv(rows))
        self.assertIn("not all Passed", sut.markdown(rows, a, b, 6, 6))

    def test_equal_to_2x_and_old_zero_are_not_slow(self):
        a = console([("edge", "Passed", "0.1"), ("zero", "Passed", "0.00")])
        b = console([("edge", "Passed", "0.2"), ("zero", "Passed", "3.00")])
        self.assertEqual(sut.compare(a, b, True), [])

    def test_incomplete_log_does_not_remove_unseen_test(self):
        a = console([("a", "Passed", "1"), ("b", "Passed", "2")])
        b = sut.parse(["1/2 Test #1: a ...... Passed 1.0 sec", "Start 2: b"])
        self.assertFalse(b.complete)
        self.assertEqual(b.pending["b"], 1)
        self.assertEqual([d.kind for d in sut.compare(a, b, True)], ["observed_before_only"])
        self.assertIn("no coherent console ending", sut.gate(b, 2))

    def test_different_platform_or_profile_is_observed_only(self):
        a = console([("similar", "Failed", "1"), ("only_mac", "Passed", "2")])
        b = console([("similar", "Passed", "1"), ("only_win", "Passed", "2")])
        self.assertEqual({d.kind for d in sut.compare(a, b)}, {
            "observed_before_failed_after_passed", "observed_before_only", "observed_after_only"})

    def test_duplicate_result_is_visible_and_never_last_wins(self):
        a = sut.parse(["1/2 Test #1: same ..... Passed 1.0 sec",
                       "2/2 Test #1: same ..... Failed 1.0 sec",
                       "50% tests passed, 1 tests failed out of 2"])
        b = console([("same", "Passed", "1")])
        self.assertEqual(a.status, "ambiguous")
        self.assertEqual([d.kind for d in sut.compare(a, b, True)], ["duplicate_needs_review"])

    def test_old_ctest_red_row_without_padding_after_dots(self):
        a = sut.parse(["Start 499: compact",
                       "1/1 Test #499: compact ........***Failed 0.36 sec",
                       "0% tests passed, 1 tests failed out of 1"])
        self.assertTrue(a.complete)
        self.assertEqual(a.entries["compact"].state, "Failed")
        self.assertFalse(a.pending)

    def test_nonmatching_denominator_invalidates_completion(self):
        a = sut.parse(["1/1 Test #9: qa ..... Passed 1.0 sec",
                       "50% tests passed, 1 tests failed out of 2"])
        self.assertFalse(a.complete)
        self.assertEqual(sut.gate(console([("qa", "Passed", "1")]), 2), "mismatch (declared 2; recorded 1)")

    def test_skipped_and_disabled_remain_nonpasses_outside_ctest_summary_count(self):
        a = sut.parse(["1/3 Test #1: counted..... Passed 1.0 sec",
                       "2/3 Test #2: disabled ..... ***Not Run (Disabled) 0.00 sec",
                       "3/3 Test #3: unready ..... ***Skipped (Resource error) 0.00 sec",
                       "100% tests passed out of 1"])
        self.assertTrue(a.complete)
        self.assertEqual(a.entries["disabled"].state, "Disabled")
        self.assertEqual(a.entries["unready"].state, "Skipped")
        self.assertIn("not all Passed", sut.gate(a, 3))

    def test_windows_boms_crlf_and_decimal_comma(self):
        source = ("1/1 Test #1: 日本語 ..... Passed 1,25 sec\r\n"
                  "100% tests passed, 0 tests failed out of 1\r\n")
        with tempfile.TemporaryDirectory() as folder:
            for encoding in ("utf-8-sig", "utf-16"):
                p = Path(folder) / encoding
                p.write_bytes(source.encode(encoding))
                run = sut.load(p)
                self.assertTrue(run.complete)
                self.assertEqual(run.entries["日本語"].seconds, Decimal("1.25"))

    def test_lasttest_uses_real_end_not_output_text(self):
        a = sut.parse(["1/2 Testing: alpha", "Output:", "Test Failed.",
                       "<end of output>", "Test Passed.", '"alpha" time elapsed: 00:00:02',
                       "2/2 Testing: beta", "Output:", "Test Passed."])
        self.assertNotIn("beta", a.entries)
        self.assertEqual(a.entries["alpha"].state, "Passed")
        self.assertEqual(a.status, "partial or unrecognized")
        b = sut.parse(["1/1 Testing: only", "<end of output>", "Test Failed.",
                       '"only" time elapsed: 00:01:01', "End testing: now"])
        self.assertEqual(b.entries["only"].seconds, Decimal(61))
        self.assertIn("selection total unverified", b.status)

    def test_cli_stdout_ignores_no_tests_and_keeps_inputs(self):
        with tempfile.TemporaryDirectory() as folder:
            p = Path(folder) / "empty"
            p.write_text("No tests were found!!!\n", encoding="utf-8")
            argv = sys.argv
            try:
                sys.argv = ["ctest_compare.py", str(p), str(p), "--expected-after", "2"]
                buffer = io.StringIO()
                with contextlib.redirect_stdout(buffer):
                    sut.main()
                self.assertIn("empty selection", buffer.getvalue())
                self.assertIn("unverified (declared 2", buffer.getvalue())
                self.assertEqual(p.read_text(encoding="utf-8"), "No tests were found!!!\n")
            finally:
                sys.argv = argv


if __name__ == "__main__":
    unittest.main(verbosity=2)
