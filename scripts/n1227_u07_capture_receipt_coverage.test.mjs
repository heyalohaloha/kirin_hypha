import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {test} from 'node:test';
const read = p => readFileSync(new URL('../juce_shell/src/'+p,import.meta.url),'utf8');
test('the saved trial requires the whole PRE interval and keeps incomplete material for review',()=>{
 const report=read('u07q/Evidence.cpp');
 assert.match(report,/save \("M\.f32"[^]+writeText \(directory.getChildFile \("callbacks.csv"\)[^]+capture_receipt::evaluate \(trace, run.binding, openedAt, run.releasedAt.load\(\)\)/);
 assert.match(report,/if \(saved && coverage.state == capture_receipt::State::valid[^]+api.conclude/);
 assert.match(report,/incomplete or interrupted/);
});
test('a capture after the PRE stop stays a capture; it cannot certify output or authorize PRE',()=>{
 const native=read('HyphaSignalNativeCallback.h');
 assert.match(native,/confirmedClear && captured \? native_receipts::Event::postClearAndCaptured[^]+captured \? native_receipts::Event::postCaptured/);
 assert.match(read('u07q/CaptureReceiptCoverage.h'),/r.event != E::postClearAndCaptured/);
});
