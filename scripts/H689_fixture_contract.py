"""Source-only check: native tests still require supervisor's compiled runtime."""
import pathlib,unittest,sys
ROOT=pathlib.Path(sys.argv.pop(1))
class Fixture(unittest.TestCase):
 def test_stopped_fixture_supplies_all_required_geometry(self):
  s=(ROOT/'juce_shell/tests/StoppedMeasurementScope.h').read_text()
  at=s.index('NativeBlockFacts f {};',s.index('WitnessBank bank;'))
  before=s[at:s.index('bank.observe ({key,3}',at)]
  for field in ('f.wrapper = 1','f.rate = 48000','f.channels = 2','f.precision = 32'):
   self.assertIn(field,before)
 def test_metric_only_does_not_run_measure_suite(self):
  s=(ROOT/'juce_shell/tests/ui_render_contract_test.cpp').read_text()
  main=s[s.index('int main (int argc'):]
  fragment=ROOT/'juce_shell/tests/EarlyUiRenderDispatch.h'
  if fragment.is_file():main=main.replace('#include "EarlyUiRenderDispatch.h"',fragment.read_text())
  p=main.index('HYPHA_METRIC_FACE_ONLY')
  self.assertLess(p,main.index('if (argc == 1'))
  self.assertIn('return 0;',main[p:main.index('if (argc == 1')])
if __name__=='__main__':unittest.main()
