"""Isolated synthetic receipts; no genuine release observations or installer access."""
import copy
import unittest
from hypha_upgrade_receipt import examine


class UpgradeReceipt(unittest.TestCase):
    def setUp(self):
        roles = {"PRE": {"path": "/declared/PRE.component", "sha256": "1" * 64},
                 "POST": {"path": "/declared/POST.component", "sha256": "2" * 64}}
        untouched = {k: "3" * 64 for k in ("project_original", "exported_measure",
                                          "history_example", "app_preferences_file")}
        self.d = dict(platform="macos", format="AU", **{"from": "1.1.59"}, to="1.1.60",
                      candidate_commit="a" * 40, from_installer_sha="4" * 64,
                      candidate_installer_sha="5" * 64, expected_payload=roles,
                      installed_roles=copy.deepcopy(roles), loaded_by_daw=copy.deepcopy(roles),
                      untouched_before=untouched, untouched_after=copy.deepcopy(untouched),
                      au_host_validation="observed_in_same_daw", old_app_session="not_reused")

    def test_consistency_is_not_authentication(self):
        self.assertEqual(examine(self.d)["status"], "consistent_receipt_only")
        self.assertEqual(examine(self.d)["authentication"], "not_checked")

    def test_bundle_on_disk_is_not_a_loaded_host_result(self):
        del self.d["loaded_by_daw"]
        self.assertEqual(examine(self.d)["missing"], ["loaded/POST", "loaded/PRE"])
        self.assertEqual(examine(self.d)["status"], "incomplete")

    def test_cache_stale_same_path_but_old_loaded_sha_and_result_changed(self):
        self.d["au_host_validation"] = "stale"
        self.d["loaded_by_daw"]["POST"]["sha256"] = "0" * 64
        self.d["untouched_after"]["exported_measure"] = "6" * 64
        self.assertEqual(examine(self.d)["mismatches"], [
            "loaded_role_not_exactly_expected/POST", "original_changed/exported_measure",
            "ordinary_au_validation_stale"])

    def test_two_distinct_roles_cannot_be_one_loaded_windows_path(self):
        self.d.update(platform="windows", format="VST3")
        for name in ("expected_payload", "installed_roles", "loaded_by_daw"):
            self.d[name]["PRE"]["path"] = "C:/QA/Plugins/Hypha.vst3"
            self.d[name]["POST"]["path"] = r"c:\qa\plugins\HYPHA.vst3"
        self.assertEqual(examine(self.d)["mismatches"], [
            "same_path_for_two_roles/payload", "same_path_for_two_roles/installed", "same_path_for_two_roles/loaded"])
        self.assertEqual(examine(self.d)["authentication"], "not_checked")

    def test_same_binary_bytes_are_not_assumed_to_be_the_same_role_path(self):
        for name in ("expected_payload", "installed_roles", "loaded_by_daw"):
            self.d[name]["POST"]["sha256"] = self.d[name]["PRE"]["sha256"]
        self.assertEqual(examine(self.d)["status"], "consistent_receipt_only")

    def test_missing_typed_receipt_fields_remain_incomplete(self):
        self.d["loaded_by_daw"]["POST"]["path"] = ["not a path"]
        self.d["untouched_after"] = ["not the four preserved items"]
        result = examine(self.d)
        self.assertIn("loaded/POST", result["missing"])
        self.assertIn("original/project_original", result["missing"])
        self.assertEqual(result["status"], "incomplete")

    def test_unknown_platform_shape_cannot_be_a_consistent_receipt(self):
        self.d["platform"] = ["not a platform"]
        self.assertEqual(examine(self.d)["status"], "invalid_scope")
        self.assertEqual(examine([])["status"], "invalid_scope")

    def test_AAX_is_separate_from_installed_role_paths(self):
        self.d.update(platform="windows", format="AAX")
        self.assertIn("aax_normal_load", examine(self.d)["missing"])
        self.d["old_app_session"] = "implicitly_reused"
        self.assertIn("old_app_session_reused", examine(self.d)["mismatches"])


if __name__ == "__main__":
    unittest.main()
