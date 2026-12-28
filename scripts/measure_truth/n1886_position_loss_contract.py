"""Source-coupled separation: no native execution."""
from pathlib import Path
import sys
r=Path(sys.argv[1]);d=r/'crates/kirin_measure/src';f=r/'crates/kirin_hypha_ffi/src'
meter=(d/'meter_session.rs').read_text();gap=(d/'meter_session_gap.rs').read_text()
clock=(d/'record_take_clock_capture.rs').read_text();slot=(d/'capture_clock.rs').read_text()
plan=(d/'measure_capture_plan.rs').read_text();feed=(d/'meter_feed_gate.rs').read_text()
engine=(d/'engine_input.rs').read_text();psr=(d/'psr_window.rs').read_text()
push=(f/'audio_push_transaction.rs').read_text();lib=(f/'lib.rs').read_text()
tests={
 'position_only':'self.cut_position_evidence();' in meter,
 'nonfinite_old_guard':'self.cut_nonfinite_span();' in meter,
 'missing_old_guard':'self.cut_measurement_gap();' in gap and 'cut_missing_input' in gap,
 'ordinal':'self.next_capture_frame.zip(start)' in gap and 'accepted_capture_start' in plan,
 'producer_drop':'stage_missing_audio' in push and 'stage_missing_audio' in lib,
 'accepted_span_marker':'let missing_before = self.staged_missing_audio.swap(false' in clock and '|| missing_before' in clock,
 'clock_slot_marker':'missing_before: self.missing_before.load' in slot,
 'first_chunk_only':'missing_before: span.missing_before && span.capture_start_frame == captured_frames' in plan,
 'consumer_at_exact_span':'session.note_capture_chunk(plan.accepted_capture_start' in feed,
 'sample_length_psr':'self.frames<self.width' in psr and 'self.frames=end' in psr and 'psr_window\n                .close' not in engine,
 'bounded_deque':'vec![(0,0.);if width>0 {3001} else {1}].into_boxed_slice()' in psr,
 'old_gap_engine':'self.cut_meter_gap();' in engine,
}
for k,v in tests.items():print(k,'PASS' if v else 'FAIL')
assert all(tests.values())
