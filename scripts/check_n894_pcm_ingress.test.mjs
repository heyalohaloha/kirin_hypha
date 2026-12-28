import assert from 'node:assert/strict';
import { spawnSync } from 'node:child_process';
import { mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { test } from 'node:test';

const root = process.env.HYPHA_N894_SOURCE_ROOT
  ?? resolve(dirname(fileURLToPath(import.meta.url)), '..');
const cpp = (name) => readFileSync(join(root, 'juce_shell/src', name), 'utf8');
const rust = (name) => readFileSync(join(root, 'crates/kirin_hypha_ffi/src', name), 'utf8');

test('compiled callback selector: zero-frame bus is a normal heartbeat, not a W5 reservation', () => {
  const selector = cpp('ProcessorAudioCallback.h').match(/const bool watch = ([^;]+);/);
  assert.ok(selector, 'compile the actual selector present in the product source');
  const scratch = mkdtempSync(join(tmpdir(), 'hypha-n894-'));
  try {
    const source = join(scratch, 'route.cpp');
    const exe = join(scratch, process.platform === 'win32' ? 'route.exe' : 'route');
    writeFileSync(source, `#include "HyphaSignalStateContract.h"
#include <cassert>
#include <cstdint>

static bool select(bool pushBuffer, std::uint64_t windowNumFrames, bool recording, bool playing,
                   bool bypassed, bool nonRealtimeMode, int stateCode, int numCh, bool ready) {
    (void) windowNumFrames; // The negative baseline forgot this argument.
    constexpr int KIRIN_SIGNAL_STATE_ACTIVE = 1;
    const auto w5OrdinaryWatch = [ready] { return ready; };
    return ${selector[1]};
}

int main() {
    using Gate = hypha::signal_state_contract::WatchSilenceGate;
    Gate gate;
    assert(gate.observeBlock(true, false, false, 256, 48000.0));
    const bool liveRest = gate.observeBlock(true, false, true, 0, 48000.0);
    assert(liveRest);
    // A VST3 zero-frame event with enabled buses, continuous position and an already
    // admitted Watch must still reach ordinary ingress with zero, not W5.
    assert(!select(true, 0, false, true, false, false, liveRest, 2, true));
    assert(select(true, 256, false, true, false, false, 1, 2, true));
    assert(select(true, 16, false, true, false, false, 1, 1, true));
    assert(!select(true, 256, true, true, false, false, 1, 2, true));
    assert(!select(true, 256, false, false, false, false, 1, 2, true));
    assert(!select(true, 256, false, true, true, false, 1, 2, true));
    assert(!select(true, 256, false, true, false, true, 1, 2, true));
    assert(!select(true, 256, false, true, false, false, 0, 2, true));
    assert(!select(true, 256, false, true, false, false, 1, 0, true));
    assert(!select(true, 256, false, true, false, false, 1, 3, true));
    assert(!select(true, 256, false, true, false, false, 1, 2, false));
    assert(!select(false, 256, false, true, false, false, 1, 2, true));
}
`);
    const compiler = process.env.CXX ?? (process.platform === 'win32' ? 'cl' : 'c++');
    const args = /(?:^|[\\/])cl(?:\.exe)?$/i.test(compiler)
      ? ['/nologo', '/std:c++17', '/EHsc', '/W4', '/WX', '/I' + join(root, 'juce_shell/src'), source, '/Fe:' + exe]
      : ['-std=c++17', '-Wall', '-Wextra', '-Werror', '-I', join(root, 'juce_shell/src'), source, '-o', exe];
    const build = spawnSync(compiler, args, { cwd: scratch, encoding: 'utf8' });
    assert.equal(build.status, 0, `C++ selector compilation: ${build.error ?? ''} ${build.stdout} ${build.stderr}`);
    const run = spawnSync(exe, [], { cwd: scratch, encoding: 'utf8' });
    assert.equal(run.status, 0, `C++ selector exit ${run.signal ?? ''} ${run.stdout} ${run.stderr}`);
  } finally {
    rmSync(scratch, { recursive: true, force: true });
  }
});

test('positive ordinary PCM is built from prepared scratch, not a host pointer passed to FFI', () => {
  const ingress = cpp('PluginProcessorMeasurementIngress.cpp');
  const format = cpp('PluginProcessorFormat.cpp');
  assert.match(format, /prepareIngressScratch \(interleaveScratch,[^\n]+\);[\s\S]*?scratchCapacitySamples = interleaveScratch\.size\(\);/);
  const window = cpp('HyphaHostMeasurementWindow.h');
  assert.match(window, /frames <= capacity \/ static_cast<std::size_t> \(channels\)/);
  assert.match(window, /const auto\* source = buffer\.getReadPointer \(channel\) \+ start;[\s\S]*?destination\[frame \* static_cast<std::size_t> \(channels\)\] = static_cast<float> \(source\[frame\]\);/);
  assert.match(ingress, /validHostMeasurementWindow \([\s\S]*?copyHostMeasurementWindow \([\s\S]*?interleaveScratch\.data\(\), scratchCapacitySamples\)\)[\s\S]*return kirin_hypha_push_samples \(hyphaHandle, interleaveScratch\.data\(\), \(size_t\) windowNumFrames, \(uint32_t\) numCh\);/);
  assert.match(ingress, /kirin_hypha_push_samples \(hyphaHandle, nullptr, 0, channels\);/);
  assert.match(ingress, /if \(numCh > 0 && windowNumFrames > scratchCapacitySamples \/ static_cast<size_t> \(numCh\)[\s\S]*?kirin_hypha_note_oversized_drop[\s\S]*?feedNoMeasurement \(\(uint32_t\) numCh\);/);
  assert.equal((ingress.match(/\bkirin_hypha_push_samples\s*\(/g) ?? []).length, 2);
});

test('ordinary FFI enters the empty transaction only for true zero frames', () => {
  const ordinary = rust('pcm_push_ffi.rs');
  const w5 = rust('w5_watch_ffi.rs');
  assert.match(ordinary, /if num_frames == 0 \{[\s\S]*?push_samples_transaction\(&\[\], num_channels\)/);
  assert.match(ordinary, /checked_mul\(num_channels as usize\)[\s\S]*?\*len != 0[\s\S]*?!interleaved\.is_null\(\)[\s\S]*?pending_capture_valid\.store\(false[\s\S]*?pending_record_valid\.store\(false[\s\S]*?return false[\s\S]*?slice::from_raw_parts/);
  assert.match(w5, /if frames == 0[\s\S]*?samples\.is_null\(\)[\s\S]*?return false[\s\S]*?engine\.push_audio_with_watch/);
});

test('paired optional analysis receives only the admitted original PCM, independent of output compare', () => {
  const callback = cpp('ProcessorAudioCallback.h');
  const ingress = cpp('PluginProcessorMeasurementIngress.cpp');
  assert.match(callback, /if \(blockAccepted\)[\s\S]*?optionalInputFrames = windowNumFrames;[\s\S]*?if \(!work\.ran\)\s+processComparisonPaths \([^;]+;\s+pushPairedAnalysis \(optionalInputFrames,/);
  assert.match(ingress, /kirin_hypha_push_paired_analysis \(hyphaHandle, capturedFrames != 0 \? interleaveScratch\.data\(\) : nullptr,/);
  assert.match(rust('optional_analysis_clock.rs'), /frames\.swap\(0, Ordering::AcqRel\)[\s\S]*?interleaved\.is_null\(\)[\s\S]*?num_frames == 0[\s\S]*?staged != num_frames as u64[\s\S]*?return false/);
});
