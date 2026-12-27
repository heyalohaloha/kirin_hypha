// The display checks the block count of the processing time against the length
// Rust counted it over. Both sides must use the whole take, marker included.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import test from 'node:test';

const src = (file) => readFileSync(new URL('../' + file, import.meta.url), 'utf8');
const number = (text, name) => Number(eval(text.match(new RegExp(name + '[^=\\n]*= ([0-9< ]+)'))[1]));

test('the count travels with the length it was counted over', () => {
  const rust = src('crates/kirin_hypha_ffi/src/measure_product_resolve.rs');
  assert.match(rust, /out\.levels\[1\]\[0\] = window as f64;/);
  const rows = src('juce_shell/src/signal/ProductAutoRows.h'), load = src('juce_shell/src/signal/ProductAutoLoad.h');
  assert.match(rows, /autoCpuWindowFrames \(p\.frames, p\.levels\[1\]\[0\]\)/);
  assert.match(load, /autoCpuWindowFrames \(p\.selection\.segments\.front\(\)\.frames, \(\*p\.levels\)\[1\]\[0\]\)/);
  for (const text of [rows, load])
    assert.doesNotMatch(text, /autoCpu(HasExpected|Expected)Blocks \(\s*p\.(frames|selection\.segments\.front\(\)\.frames),/);
});

test('both sides hold the same limits', () => {
  const shell = src('juce_shell/src/signal/AutoCpuWindowCount.h');
  const measure = src('crates/kirin_measure/src/measure_analysis/processing_load.rs');
  assert.equal(number(shell, 'autoCpuMaxBlocks'), number(measure, 'AUTO_CPU_MAX_BLOCKS'));
  assert.equal(number(shell, 'autoCpuMinBlocks'), number(measure, 'AUTO_CPU_MIN_BLOCKS'));
  assert.equal(number(shell, 'autoCpuWarmupBlocks'), number(measure, 'AUTO_CPU_WARMUP_BLOCKS'));
  const marker = number(shell, 'autoCpuSyncMaxFrames');
  assert.equal(marker, number(src('crates/kirin_measure/src/measure_auto_silence.rs'), 'SYNC_MARKER_MAX_FRAMES'));
  assert.equal(marker, number(src('crates/kirin_measure/src/measure_probe_signal.rs'), 'SYNC_FRAMES'));
});

test('a refused item leaves the list as it was, and the last one ends it by name', () => {
  const end = src('juce_shell/src/signal/ProductAutoEnd.h');
  assert.match(end, /commitAuto \(productSnapshot\.automatic, point, host, productSnapshot\.upperBounds\)\) return true;/);
  assert.match(end, /if \(point\.finished\) noteAutoEnd \(static_cast<std::uint8_t> \(Cause::measurementRejected\)\);/);
  assert.match(src('juce_shell/src/signal/ProductController.cpp'), /&& takeAutoPoint \(point, h\)\)/);
  assert.match(src('juce_shell/src/measure/AutoEndCopy.h'), /case Cause::measurementRejected: return AutoEndKind::lastUnread;/);
});
