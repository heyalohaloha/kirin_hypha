"""Check release facts against fixed source inputs, not a live plug-in."""
from pathlib import Path
import re
import unittest

ROOT = Path(__file__).resolve().parents[1]


def read(name):
    return (ROOT / name).read_text(encoding="utf-8")


class DraftEvidence(unittest.TestCase):
    def test_version_follows_manifest_changelog_and_loaded_display(self):
        pre, post = (read(f"crates/hypha_{p}/Cargo.toml") for p in ("pre", "post"))
        versions = [re.search(r'^version = "([\d.]+)"$', text, re.M)[1] for text in (pre, post)]
        self.assertEqual(versions, ["1.1.60", "1.1.60"])
        self.assertIn("## 1.1.60", read("CHANGELOG.md"))
        self.assertIn("../crates/hypha_pre/Cargo.toml", read("juce_shell/CMakeLists.txt"))
        self.assertIn('"Loaded v") + JucePlugin_VersionString', read("juce_shell/src/PluginEditorInformation.cpp"))

    def test_point_counts_match_the_source(self):
        queue = read("crates/kirin_measure/src/measure_auto_refinement.rs")
        elapsed = read("crates/kirin_measure/src/measure_auto_estimate.rs")
        for token in ("AutoPlan::Quick, 34", "AutoPlan::Full, 184"):
            self.assertIn(token, queue)
        for token in ("371.0 / 391.0", "30.0 * 60.0"):
            self.assertIn(token, elapsed)


if __name__ == "__main__":
    unittest.main(verbosity=2)
