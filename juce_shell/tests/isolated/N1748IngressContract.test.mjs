import {test} from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
const read=n=>readFileSync('crates/kirin_hypha_ffi/src/'+n,'utf8');
test('W5 malformed invocation retires the two staged descriptors before returning',()=>{
 const s=read('w5_watch_ffi.rs').split('pub unsafe extern "C" fn kirin_hypha_push_w5(')[1].split('#[cfg(test)]')[0];
 assert.match(s,/run\.is_none\(\)/);assert.match(s,/pending_capture_valid\.store\(false/);
 assert.match(s,/pending_record_valid\.store\(false/);
});
test('ordinary PCM geometry is aligned before slice creation',()=>{
 const s=read('pcm_push_ffi.rs').split('pub unsafe extern "C" fn kirin_hypha_push_samples(')[1].split('#[cfg(test)]')[0];
 assert.ok(s.indexOf('interleaved.is_aligned()')>=0 && s.indexOf('interleaved.is_aligned()')<s.indexOf('from_raw_parts'));
});
test('optional paired analysis geometry is aligned before slice creation',()=>{
 const s=read('optional_analysis_clock.rs').split('pub unsafe extern "C" fn kirin_hypha_push_paired_analysis(')[1].split('/// Compatibility entry')[0];
 assert.ok(s.indexOf('interleaved.is_aligned()')>=0 && s.indexOf('interleaved.is_aligned()')<s.indexOf('from_raw_parts'));
});
