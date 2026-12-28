import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import test from 'node:test';
const source=p=>readFileSync(new URL('../'+p,import.meta.url),'utf8');
test('only whole eligible large Watch callbacks provide samples before v1',()=>{
  const s=source('juce_shell/src/PluginProcessorMeasurementIngress.cpp');
  assert.match(s,/slices && \(windowNumFrames == 16384 \|\| windowNumFrames == 32768\)[\s\S]+\}, peer, slices && ! recordingForVu\);\s*\/\/[\s\S]*?publishWatchVu49 \(hyphaHandle, peer\);[\s\S]*?kirin_hypha_watch_vu_publish_batch/);
  assert.equal((s.match(/publishWatchVu49 \(hyphaHandle, nullptr\);\s*kirin_hypha_watch_vu_publish/g)||[]).length,2);
  assert.doesNotMatch(s,/observe_live_vu_presentation/);
});
test('large block ABI copies only fixed arrays into preallocated Rust atomics',()=>{
  const r=source('crates/kirin_hypha_ffi/src/watch_fast_vu_ffi.rs').split('fn kirin_hypha_watch_vu_publish_checkpoints(')[1].split('#[cfg(test)]')[0];
  assert.match(r,/\*const \[\[i32; 5\]; 49\]/);
  assert.match(r,/publish_live_vu_checkpoints\(packet.as_ref\(\)\)/);
  assert.doesNotMatch(r,/Box::|Vec::|Mutex|std::fs|observe_live_vu_presentation/);
  const f=source('crates/kirin_measure/src/watch_link/fast_vu_v2_feed.rs');
  assert.match(f,/[.]publish_at_watch_worker\(/);
  assert.match(f,/let proof = slot\s*[.]presented_for\(raw[.]generation, raw[.]callback_ns\)/);
});


test("macOS ordinary PRE reads a bounded complete file snapshot; Windows memory remains separate", () => {
    { const x=readFileSync(new URL("../crates/kirin_measure/src/analysis_exchange_transport.rs",import.meta.url),"utf8"); for (const s of ["#[cfg(not(windows))]", "write_bytes_atomic(fallback_path, bytes)", "file.take(limit).read_to_end", "(bytes.len() as u64 == limit).then_some(bytes)"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../crates/kirin_measure/src/atomic_file_write.rs",import.meta.url),"utf8"); for (const s of ["rename"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../crates/kirin_measure/src/analysis_exchange_protocol.rs",import.meta.url),"utf8"); for (const s of ["read_request", "read_ready"]) assert.ok(x.includes(s), s); }
});
