import re
import unittest
from pathlib import Path

DOC = Path(__file__).resolve().parents[2] / "docs" / "manual"

class BufferGuide(unittest.TestCase):
    def test_every_host_is_in_each_language(self):
        text = (DOC / "device_buffer_guide.md").read_text(encoding="utf-8")
        for part in text.split('<a id="device-buffer-')[1:]:
            for host in ("Cubase","Studio Pro / Studio One","Cakewalk/Sonar","Live","Bitwig","Pro Tools"):
                self.assertRegex(part, rf"(?m)^\| {re.escape(host)}")
            self.assertEqual(len(re.findall(r"(?m)^\|.+https://",part)), 6)

    def test_the_device_setting_is_not_actual_processing_or_start(self):
        text = (DOC / "device_buffer_guide.md").read_text(encoding="utf-8")
        for statement in ("Selecting a value does not start", "値を選んでも、測定の開始",
                          "milliseconds", "256サンプルは読み方の例"):
            self.assertIn(statement,text)
        index = (DOC / "host_feature_index.md").read_text(encoding="utf-8")
        self.assertIn("device_buffer_guide.md#device-buffer-ja",index)

if __name__ == "__main__":
    unittest.main()
