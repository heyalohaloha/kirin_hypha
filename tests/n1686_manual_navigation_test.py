"""N1686: offline documentation checks. No application or host is started."""
import re
import sys
import unittest
from collections import Counter
from pathlib import Path

ROOT = Path(sys.argv.pop(1)).resolve()
MANUAL = ROOT / "docs/manual"
SRC = ROOT / "juce_shell/src"
JA = ("ab_compare", "blind", "installation", "live_compare", "observation_domains",
      "pairing", "record", "screen_and_keys", "watch", "what_it_measures")
INDEX = MANUAL / "user_guide_index.md"
HELP = MANUAL / "troubleshooting.md"
SOURCE = {
    "HyphaReferenceAppButtonText.h": ('"Compare menu"',),
    "HyphaCompareMenuItems.h": ('"Match levels"', '"Choose another app"',
                              '"End comparison (return to DAW)"'),
    "HyphaJapaneseReference.cpp": ('u8"比較メニュー"', 'u8"音量合わせ"',
                                    'u8"比較を終了（DAWに戻る）"'),
    "CandidateCompareMenu.h": ('"START A/B"',),
    "HyphaBlindScreen.h": ('"SOURCE 1"', '"SOURCE 2"', '"REVEAL"'),
    "HyphaLocalBlindComponent.h": ('"SOURCE 1"', '"REVEAL"'),
    "HyphaJapaneseObservatory.cpp": ('u8"結果を保存"', 'u8"Kirin OS で開く"'),
    "PluginEditorOperations.cpp": ('"Save result"', '"Device buffer for AUTO and SIGNAL"',
                                   '"AUTO duration"'),
    "HyphaMeasureOpen.h": ('"Open in Kirin OS"',),
    "PluginEditorInformation.cpp": ('"Release notes"', '"Update information and downloads (English)"',
                                    '"更新情報とダウンロード（日本語）"'),
}
LINK = re.compile(r"\[[^\]]+\]\(([^\s)]+)\)")
HEADING = re.compile(r"^#{1,6}\s+(.+?)\s*#*\s*$", re.M)
HTML_ID = re.compile(r'<a\s+id="([^"]+)">')
EXCLUDED = {"building_from_source.md", "design.md", "release_packaging.md",
            "signal-plan-flow-draft.md", "windows_u07_host_verification.ja.md"}

def read(path):
    return path.read_text(encoding="utf-8")

def slug(text):
    return re.sub(r"[^\w -]", "", text.lower()).replace(" ", "-")

def anchors(content):
    count = Counter()
    result = set(HTML_ID.findall(content))
    for title in HEADING.findall(content):
        name = slug(title)
        result.add(name if not count[name] else f"{name}-{count[name]}")
        count[name] += 1
    return result

def resolve(page, raw):
    name, _, anchor = raw.partition("#")
    target = (page.parent / name).resolve() if name else page.resolve()
    return target, anchor

class ManualNavigation(unittest.TestCase):
    def test_readme_full_manual_entry(self):
        readme = read(ROOT / "README.md")
        section = readme.split("## The full manual", 1)[1]
        self.assertIn("docs/manual/user_guide_index.md", section)
        self.assertIn("利用ガイド", section)

    def test_japanese_companions_match_existing_material(self):
        self.assertTrue(INDEX.is_file(), 'missing user guide index')
        index = read(INDEX)
        for stem in JA:
            with self.subTest(stem=stem):
                page = MANUAL / f"{stem}.ja.md"
                self.assertIn(page.name, index)
                self.assertRegex(read(page), "[ぁ-んァ-ン一-龯]")
                self.assertIn(f"]({stem}.md)", read(page))
                self.assertTrue((MANUAL / f"{stem}.md").is_file())

    def test_index_and_help_use_existing_user_pages_and_anchors(self):
        for page in (INDEX, HELP):
            self.assertTrue(page.is_file(), f'missing {page.name}')
            for raw in LINK.findall(read(page)):
                with self.subTest(page=page.name, link=raw):
                    target, anchor = resolve(page, raw)
                    self.assertEqual(target.parent, MANUAL)
                    self.assertNotIn(target.name, EXCLUDED)
                    self.assertTrue(target.is_file())
                    if anchor:
                        self.assertIn(anchor, anchors(read(target)))

    def test_help_separates_five_symptoms_and_their_evidence(self):
        self.assertTrue(HELP.is_file(), 'missing symptom guide')
        help_text = read(HELP)
        for symptom in ("No sound / 音が出ない", "Cannot start / 始められない",
                        "Cannot find a source / 比較相手が出ない", "Cannot save / 保存できない",
                        "No value / 値が出ない"):
            self.assertIn(symptom, help_text)
        self.assertIn("欠測はゼロではありません", help_text)
        self.assertIn("停止中試験の結果にはなりません", help_text)
        self.assertIn("その同じファイル", help_text)

    def test_ordinary_menus_and_documentation_agree(self):
        for path, names in SOURCE.items():
            for name in names:
                with self.subTest(path=path, name=name):
                    self.assertIn(name, read(SRC / path))
        en = read(MANUAL / "reference.md")
        ja = read(MANUAL / "reference.ja.md")
        for name in ("Match levels", "Choose another app", "End comparison (return to DAW)"):
            self.assertIn(name, en)
        for name in ("比較メニュー", "音量合わせ", "別のアプリを選択", "比較を終了（DAWに戻る）"):
            self.assertIn(name, ja)
        self.assertIn("Save result", read(MANUAL / "screen_and_keys.md"))
        self.assertTrue((MANUAL / "screen_and_keys.ja.md").is_file())
        self.assertIn("結果を保存", read(MANUAL / "screen_and_keys.ja.md"))
        self.assertIn("does not open this file", read(INDEX))
        self.assertNotIn("user_guide_index.md", read(SRC / "PluginEditorInformation.cpp"))

    def test_host_index_points_to_sound_not_pair_setup(self):
        topic = next(s for s in read(MANUAL / "host_feature_index.md").splitlines() if "**SOUND:**" in s)
        self.assertIn("screen_and_keys.md#measure-in-post", topic)
        self.assertIn("screen_and_keys.ja.md", topic)

    def test_no_launch_on_a_b_or_blind_visualization(self):
        self.assertTrue((MANUAL / "ab_compare.ja.md").is_file())
        self.assertTrue((MANUAL / "blind.ja.md").is_file())
        ab = read(MANUAL / "ab_compare.ja.md")
        blind = read(MANUAL / "blind.ja.md")
        self.assertIn("PRE1 → A → PRE2 → B → POST", ab)
        self.assertIn("配置図を見ただけでは比較は始まりません", ab)
        self.assertIn("プロセッサー", ab)
        self.assertIn("音を実際に聴いたこととは別", blind)
        self.assertIn("測定の保存や録音ではありません", blind)

    def test_no_missing_anchor_false_pass(self):
        self.assertIn("measure-in-post", anchors("## MEASURE in POST"))
        self.assertNotIn("measure", anchors("## MEASURE in POST"))
        self.assertEqual(anchors("## EN\n## EN"), {"en", "en-1"})


class V90OrdinaryDocumentJoin(unittest.TestCase):
    """v90-only coverage of existing user guides joined to the new index."""
    paths = {
        "no_sound.md": ("no-sound-en", "no-sound-ja"),
        "auto_progress.md": ("auto-progress-en", "auto-progress-ja"),
        "device_buffer_guide.md": ("device-buffer-en", "device-buffer-ja"),
    }

    def test_new_index_and_help_point_to_each_existing_document_in_both_languages(self):
        for page in (INDEX, HELP):
            text = read(page)
            for name, pair in self.paths.items():
                with self.subTest(page=page.name, name=name):
                    en, ja = (f"]({name}#{anchor})" for anchor in pair)
                    # 装置のバッファの案内は「始められない」と「バッファを選ぶ」の 2 行から指す。英と日は必ず同じ数。
                    self.assertIn(text.count(en), (1, 2))
                    self.assertEqual(text.count(ja), text.count(en))
                    if page == INDEX:
                        row = next(line for line in text.splitlines() if en in line)
                        topic, english, japanese = (cell.strip() for cell in row.strip("|").split("|"))
                        self.assertIn(en, english, topic)
                        self.assertIn(ja, japanese, topic)
                    else:
                        self.assertLess(text.index(en), text.index(ja))
                    local_anchors = anchors(read(MANUAL / name))
                    self.assertTrue(set(pair) <= local_anchors)

    def test_host_index_retains_no_sound_and_buffer_but_sends_sound_to_results(self):
        host = read(MANUAL / "host_feature_index.md")
        for path in ("no_sound.md", "device_buffer_guide.md"):
            for anchor in self.paths[path]:
                self.assertIn(f"]({path}#{anchor})", host)
        line = next(s for s in host.splitlines() if s.startswith("- **SOUND:**"))
        self.assertIn("screen_and_keys.md#measure-in-post", line)
        self.assertIn("screen_and_keys.ja.md#measure-sound-ja", line)
        self.assertNotIn("(pairing.md)", line)

    def test_language_links_land_on_their_own_actual_heading(self):
        target = {
            "no_sound.md": ("## When you hear nothing", "## 音が出ないとき"),
            "auto_progress.md": ("## Progress, interruption and saved history", "## 進み方・途中結果・保存済みの履歴"),
            "device_buffer_guide.md": ("## Read the buffer setting in the DAW", "## DAWでオーディオのバッファの値を確認する"),
        }
        for file, headings in target.items():
            for anchor, heading in zip(self.paths[file], headings):
                with self.subTest(file=file, anchor=anchor):
                    self.assertIn(f'<a id="{anchor}"></a>\n{heading}', read(MANUAL / file))
        sound = read(MANUAL / "screen_and_keys.ja.md")
        self.assertIn('<a id="measure-sound-ja"></a>\n## SOUNDの測定と保存', sound)

    def test_no_sound_auto_and_buffer_labels_have_real_localized_sources(self):
        help_text = read(HELP)
        self.assertIn("A changed screen does not prove audio has returned.", help_text)
        reference = read(SRC / "HyphaJapaneseReference.cpp")
        self.assertIn('"Waiting for DAW output", u8"DAW の出力を確認中"', reference)
        measure = read(SRC / "HyphaJapaneseMeasureStops.cpp")
        self.assertIn('"Resume", u8"続きから測定"', measure)
        observations = read(SRC / "HyphaJapaneseObservatory.cpp")
        self.assertIn('"Time left: updating", u8"残り時間更新中"', observations)
        self.assertIn('"Device buffer for AUTO and SIGNAL", u8"AUTO・SIGNALのオーディオのバッファ"', observations)
        english = read(MANUAL / "auto_progress.md")
        self.assertIn("does not resume the measurement", english)
        self.assertIn("比較画面を閉じたり見出しが変わったりしただけでは", read(MANUAL / "no_sound.md"))

    def test_target_specific_guides_do_not_turn_the_previous_or_device_into_a_new_result(self):
        index = read(INDEX)
        for page in ("ableton_measurement_status.md", "ableton_measurement_status.ja.md",
                     "bitwig_measurement_status.md", "bitwig_measurement_status.ja.md"):
            self.assertIn(f"]({page})", index)
        host_buffer = read(MANUAL / "device_buffer_guide.md")
        self.assertIn("not an example, a processing block, or round-trip latency", host_buffer)
        self.assertIn("選んでも、測定の開始やPRE・POSTの処理の一致", host_buffer)
        auto = read(MANUAL / "auto_progress.md")
        self.assertIn("以前の値を今回の測定値に移さず", auto)
        self.assertIn("SOUNDは再生音の測定であり、停止中試験の結果にはなりません", read(HELP))
        self.assertIn("実機合格を示す一覧ではありません", index)


if __name__ == "__main__":
    unittest.main()
