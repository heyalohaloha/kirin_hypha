import pathlib,sys,unittest
p=pathlib.Path(sys.argv.pop(1));src=p/'crates/kirin_measure/src'; ffi=p/'crates/kirin_hypha_ffi/src';
class Fold(unittest.TestCase):
 def test_generator_and_exact_phase(self):
  self.assertIn('fold_margin::append_period(&mut data, segment.samples(), rate)',(src/'measure_stimulus_segments.rs').read_text())
  s=(src/'measure_fold_margin.rs').read_text();self.assertIn('period[(i + shift) % FFT_FRAMES]',s);self.assertIn('let shift = (FFT_FRAMES - lead % FFT_FRAMES) % FFT_FRAMES',s)
 def test_analysis_and_uncertainty_share_window(self):
  s=(ffi/'measure_external_reference.rs').read_text();self.assertIn('fold_margin::read_window(rate, i)?',s);self.assertIn('a.source().get(range.clone())?',s);self.assertIn('uncertainty(&double(t.post.get(range.clone())?)',s);self.assertIn('ReadMethod::SettledMargins',s)
 def test_ui_frame_gate(self):
  s=(p/'juce_shell/src/signal/ProductResidualSeries.h').read_text();self.assertIn('fold ? foldBodyFrames (fs) : fs',s);self.assertIn('foldBodyFrames (48000) == 323072ULL',s)
 def test_extra_budget_distinct_from_fixed(self):
  s=(src/'measure_auto_estimate.rs').read_text();self.assertIn('FULL_LIMIT_SECONDS: f64 = 30.0 * 60.0',s);self.assertIn('FIXED_LIST_LIMIT_SECONDS: f64 = 1815.0',s);self.assertIn('total <= FULL_LIMIT_SECONDS - RESERVE_SECONDS',s);self.assertIn('quick <= 390.0',s)
 def test_label_half_round(self):
  s=(ffi/'measure_product_status.rs').read_text();self.assertIn('auto_plan_label_minutes(seconds: f64)',s)
  self.assertIn('(seconds / 300.0).round() as u32 * 5',s)
 def test_old_shape_not_rewritten_and_docs(self):
  s=(src/'measure_stimulus_segments.rs').read_text();self.assertIn('alias/16-margin',s);self.assertIn('LegacyNoMargins',(src/'measure_fold_margin.rs').read_text());self.assertIn('鳴り始めの0.15秒と終わりの0.1秒は読まず',(p/'docs/manual/measure_stopped.ja.md').read_text());self.assertIn('skips the first 0.15 s and the last 0.1 s',(p/'docs/manual/measure_stopped.md').read_text())
unittest.main()
