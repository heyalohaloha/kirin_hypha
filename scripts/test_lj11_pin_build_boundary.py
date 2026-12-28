"""Static L-043 guard: keep shared audio paths, exclude the retired PIN-only path."""
from pathlib import Path
import re
import unittest


class PinBuildBoundary(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        root = Path(__file__).resolve().parents[1] / "juce_shell"
        cmake = (root / "CMakeLists.txt").read_text()
        blocks = re.findall(
            r"(?m)^\s*target_sources\(\$\{TARGET\} PRIVATE\s*([^)]*)\)", cmake
        )
        source_sets = [set(block.split()) for block in blocks]
        marker = "src/PluginProcessor.cpp"
        product_sources = [sources for sources in source_sets if marker in sources]
        if len(product_sources) != 1:
            raise AssertionError("could not uniquely locate the product source list")
        cls.product_sources = product_sources[0]
        cls.processor_api = (root / "src/live_compare/LiveCompareProcessorApi.h").read_text()
        cls.test_cmake = (root / "cmake/ProductTestClock.cmake").read_text()
        cls.local_blind_cmake = (root / "cmake/LocalBlind.cmake").read_text()
        cls.shared_cmake = (root / "cmake/LiveCompare.cmake").read_text()
        cls.release_gate = (root.parent / "scripts/test_release_source.sh").read_text()
        cls.windows_gate = (root.parent / ".github/workflows/ci.yml").read_text()

    def test_common_live_compare_stays_in_product(self):
        shared_sources = {
            "src/PluginProcessorLiveBlind.cpp",
            "src/live_compare/LiveCompareSharedRing.cpp",
            "src/live_compare/LiveCompareMatch.cpp",
            "src/live_compare/LiveCompareOffset.cpp",
        }
        self.assertFalse(shared_sources - self.product_sources)

    def test_retired_pin_is_not_linked_into_product(self):
        pin_only = {
            "src/PluginProcessorLiveComparePin.cpp",
            "src/live_compare/LiveComparePin.cpp",
        }
        with self.subTest(boundary="product source list"):
            self.assertFalse(pin_only & self.product_sources)
        with self.subTest(boundary="processor API"):
            without_test_api, count = re.subn(
                r"(?m)^#ifdef KIRIN_HYPHA_TEST_WALL_CLOCK\n[^\n]*pinLiveCompareForBlind[^\n]*\n#endif$",
                "",
                self.processor_api,
            )
            self.assertEqual(count, 1)
            self.assertNotRegex(without_test_api, r"\bpinLiveCompareForBlind\b")
        with self.subTest(boundary="retain dedicated regression"):
            test_sources = re.search(
                r"(?m)^target_sources\(KirinNativeTestProcessor PRIVATE\s*([^)]*)\)", self.test_cmake
            )
            self.assertIsNotNone(test_sources)
            self.assertTrue(pin_only <= set(test_sources.group(1).split()))
            self.assertIn("KirinLiveComparePinProductTests", self.test_cmake)
            self.assertIn("add_test(NAME kirin_live_compare_pin_product", self.local_blind_cmake)

    def test_native_fixture_exports_matching_api_and_preserves_shared_ring_regressions(self):
        self.assertIn(
            "target_compile_definitions(KirinNativeTestProcessor PUBLIC KIRIN_HYPHA_TEST_WALL_CLOCK=1)",
            self.test_cmake,
            "test header users and the linking library must see the same processor class definition",
        )
        self.assertRegex(
            self.test_cmake,
            r'list\(TRANSFORM links REPLACE "\^KirinHyphaPOST\$" "KirinNativeTestProcessor"\)',
        )
        for test, target in (
            ("kirin_live_compare_session", "KirinLiveCompareSessionTests"),
            ("kirin_live_compare_match", "KirinLiveCompareMatchTests"),
        ):
            with self.subTest(target=target):
                source_set = re.search(r"add_executable\(" + target + r"\s*([^)]*)\)", self.shared_cmake)
                self.assertIsNotNone(source_set)
                self.assertIn("src/live_compare/LiveComparePin.cpp", source_set.group(1).split())
                self.assertIn(f"add_test(NAME {test} COMMAND {target}", self.shared_cmake)
        self.assertIn("KirinLiveComparePinProductTests", self.windows_gate)
        self.assertIn("KirinLiveComparePinProductTests", self.release_gate)
        self.assertIn("kirin_live_compare_pin_product", self.release_gate)


if __name__ == "__main__":
    unittest.main()
