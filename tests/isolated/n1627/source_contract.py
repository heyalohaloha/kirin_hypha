"""Validate only ordinary source composition. No device, writer, CMake or executable startup."""
from pathlib import Path
import re,sys,unittest
def read(p):return Path(p).read_text()
base='juce_shell/src/'
p=read(base+'measure/AutoInventoryPainter.cpp')
a=read(base+'measure/AutoResultHeading.h')
c=read(base+'measure/MeasurePlanControlsLayout.h')
j=read(base+'HyphaJapaneseMeasureStops.cpp')
doc=read('docs/manual/measure_stopped.md')
docja=read('docs/manual/measure_stopped.ja.md')
class Contract(unittest.TestCase):
    def test_unknown_aggregate_count_is_named_not_inferred_as_no_subject(self):
        self.assertRegex(p,r'i18n::tr \("Unread items \{count\}"\).replace \("\{count\}", n\)')
        self.assertNotIn('No subject for this measurement',p)
        self.assertIn('a.stage != SessionStage::complete || ! a.status.startsWith ("PARTIAL ")',p)
    def test_finished_title_only_after_incomplete_and_interrupted_cases(self):
        h=p[p.index('const auto stageTitle'):p.index('const auto next')]
        self.assertIn('terminalAutoResultTitleKey',h)
        self.assertLess(h.index('AutoHeading::noResult'),h.index('terminalAutoResultTitleKey'))
        self.assertLess(h.index('AutoHeading::interrupted'),h.index('terminalAutoResultTitleKey'))
        self.assertIn('const bool terminalResult = a.stage == SessionStage::complete && ! view.autoBodyIncomplete;',p)
        self.assertIn('terminalAutoResultTitleKey (true)',p)
        self.assertIn('terminalAutoResultTitleKey',a)
    def test_result_meaning_separate_without_touching_button_silence_guidance(self):
        self.assertIn('const bool showingPriorAutoResult = automatic && previousResult;',c)
        self.assertIn('confirm ? (showingPriorAutoResult ? juce::String {} : guidance)',c)
        self.assertIn('if (! showingPriorAutoResult && (! automatic || ready)',c)
        self.assertIn('const bool ready = eligible && offerMature (autoPresented());',c)
        self.assertIn('unavailable::set (button, ready, guidance);',c)
        self.assertIn('button.setTooltip (guidance);',c)
    def test_cpu_observation_not_cause(self):
        self.assertIn('i18n::tr ("CPU: not enough readings")',p)
        self.assertIn('i18n::tr ("CPU: unread")',p)
        for en,ja in [('Unread items {count}','読めなかった項目 {count}'),
            ('Measurement finished','測定が終わりました'),('Finished','測定終了'),
            ('CPU: not enough readings','CPU：読み取り数が不足'),('CPU: unread','CPU：読み取れませんでした')]:
            self.assertIn('{ "'+en+'", u8"'+ja+'" }',j)
    def test_ordinary_docs_distinguish_partial_gap_unknown_and_no_new_safety_claim(self):
        self.assertIn('Items for which no measurement subject was found',doc)
        self.assertIn('Unread items',doc)
        self.assertIn('A saved interrupted result is not a completed run or a resume offer.',doc)
        self.assertIn('測る物が見つからなかった項目',docja)
        self.assertIn('読めなかった項目',docja)
        self.assertIn('途中の結果を保存できても、その測定は完了していません',docja)
unittest.main(verbosity=2)
