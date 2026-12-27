import {readFileSync} from 'node:fs';
import assert from 'node:assert/strict';
import {test} from 'node:test';

const read = p => readFileSync(new URL('../' + p, import.meta.url), 'utf8');
test('configured device and callback frames match ABI and product bounds', () => {
  const f = read('crates/kirin_hypha_ffi/src/measure_signal_rt_ffi.rs');
  const r = read('crates/kirin_measure/src/measure_probe_qualification_format.rs');
  const c = read('juce_shell/src/signal/HostBuffer.h');
  assert.match(f, /buffer_frames: self\.buffer_frames,\s+callback_frames: self\.frames/);
  assert.match(r, /\(1\.\.=4096\).contains\(&self\.buffer_frames\)/);
  assert.match(r, /\(1\.\.=4096\).contains\(&self\.callback_frames\)/);
  assert.match(c, /e.frames && e.frames <= 4096/);
  assert.match(read('scripts/test_lightweight_contract.sh'), /n1212_stopped_rust_grid/);
});
