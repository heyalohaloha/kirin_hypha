import pathlib,sys,unittest
p=pathlib.Path(sys.argv.pop(1)); o=p/'crates/kirin_measure/src/measure_offline'; f=p/'crates/kirin_hypha_ffi/src/measure_tone_group.rs';
class Guard(unittest.TestCase):
 def test_harmonic_start_and_count(self):
  s=(o/'harmonic_temporal.rs').read_text();self.assertIn('frames.checked_sub(tail + temporal_lead_samples(fs))?',s);self.assertIn('let first = temporal_lead_samples(fs);',s);self.assertIn('(fs * 0.15).ceil() as usize',s)
 def test_harmonic_window_consumer(self):
  s=(o/'harmonic_steady.rs').read_text();self.assertEqual(s.count('temporal_window_count(post.len(), fs, w)?'),2);self.assertIn('temporal_window_count(',f.read_text());self.assertNotIn('checked_sub(2 * tail)',f.read_text())
 def test_imd_window_consumer(self):
  s=(o/'imd_temporal.rs').read_text();self.assertIn('temporal_window_count(frames, fs, w).unwrap_or(0)',s);self.assertIn('checked_sub', (o/'harmonic_temporal.rs').read_text())
 def test_short_signal_no_full_mean(self):
  self.assertIn('if start < (0.15 * rate).ceil() as usize', (o/'gain_windows.rs').read_text());self.assertIn('point.gain = Repeatability::NotMeasured;', (o/'gain_judgement.rs').read_text())
unittest.main()
